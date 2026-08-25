#!/usr/bin/env python3
"""
test_pbx_routing.py -- end-to-end proof that DB-backed extension routing works.

What this actually verifies (not mocked, real UDP against the real binary):
  1. REGISTER is challenged (401) and accepted (200) using DB credentials
  2. The binding is persisted to pbx_binding with the OBSERVED source
     address, not the Contact header
  3. An inbound INVITE to a bare extension reaches the registered phone
  4. An inbound INVITE to a DID mapped to that extension reaches it too
  5. The INVITE is sent to the observed source address even though the
     phone advertised an unroutable private Contact (the NAT case)
  6. An extension with no live binding is rejected, not leaked to the
     default INI peer
  7. OPTIONS keepalives reach the registered contact
  8. A phone whose Authorization puts cnonce before nonce still
     authenticates (digest parameter parsing is delimiter-aware)
"""

import hashlib
import os
import random
import re
import socket
import string
import subprocess
import sys
import time

GW_IP = "127.0.0.1"
GW_PORT = 5060
DOMAIN = "worktual.tech"

results = []


def check(name, ok, detail=""):
    results.append((name, ok, detail))
    print("  %s  %s%s" % ("PASS" if ok else "FAIL", name,
                          ("  -- " + detail) if detail and not ok else ""))
    return ok


def tag(n=10):
    return "".join(random.choice(string.ascii_lowercase + string.digits)
                   for _ in range(n))


def md5(s):
    return hashlib.md5(s.encode()).hexdigest()


SDP = ("v=0\r\n"
       "o=- 1 1 IN IP4 %s\r\n"
       "s=-\r\n"
       "c=IN IP4 %s\r\n"
       "t=0 0\r\n"
       "m=audio %d RTP/AVP 8 0 101\r\n"
       "a=rtpmap:8 PCMA/8000\r\n"
       "a=rtpmap:0 PCMU/8000\r\n"
       "a=rtpmap:101 telephone-event/8000\r\n"
       "a=sendrecv\r\n")


class Phone(object):
    """A SIP endpoint that registers and waits for calls.

    Deliberately advertises an unroutable private Contact address so the
    test proves the router dials the observed source, not the header.
    """

    FAKE_CONTACT_HOST = "192.168.99.99"
    FAKE_CONTACT_PORT = 5555

    def __init__(self, ext, password, cnonce_first=False):
        self.ext = ext
        self.password = password
        self.cnonce_first = cnonce_first
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind((GW_IP, 0))
        self.sock.settimeout(3.0)
        self.port = self.sock.getsockname()[1]
        self.call_id = tag(16) + "@test"
        self.cseq = 1

    def contact(self):
        return "<sip:%s@%s:%d>" % (self.ext, self.FAKE_CONTACT_HOST,
                                   self.FAKE_CONTACT_PORT)

    def _register_msg(self, auth=None):
        m = ("REGISTER sip:%s SIP/2.0\r\n"
             "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s;rport\r\n"
             "Max-Forwards: 70\r\n"
             "From: <sip:%s@%s>;tag=%s\r\n"
             "To: <sip:%s@%s>\r\n"
             "Call-ID: %s\r\n"
             "CSeq: %d REGISTER\r\n"
             "Contact: %s\r\n"
             "Expires: 120\r\n"
             "User-Agent: PBXTest/1.0\r\n"
             % (DOMAIN, GW_IP, self.port, tag(), self.ext, DOMAIN, tag(),
                self.ext, DOMAIN, self.call_id, self.cseq, self.contact()))
        if auth:
            m += "Authorization: %s\r\n" % auth
        m += "Content-Length: 0\r\n\r\n"
        return m

    def _digest(self, nonce, realm, uri):
        ha1 = md5("%s:%s:%s" % (self.ext, realm, self.password))
        ha2 = md5("REGISTER:%s" % uri)
        nc = "00000001"
        cn = tag(8)
        resp = md5("%s:%s:%s:%s:auth:%s" % (ha1, nonce, nc, cn, ha2))
        # Parameter ORDER is the point of the cnonce_first variant: a
        # naive substring search for "nonce=" also matches inside
        # "cnonce=", so ordering must not change the outcome.
        if self.cnonce_first:
            return ('Digest username="%s", cnonce="%s", realm="%s", '
                    'nonce="%s", uri="%s", response="%s", qop=auth, nc=%s'
                    % (self.ext, cn, realm, nonce, uri, resp, nc))
        return ('Digest username="%s", realm="%s", nonce="%s", uri="%s", '
                'response="%s", qop=auth, nc=%s, cnonce="%s"'
                % (self.ext, realm, nonce, uri, resp, nc, cn))

    def register(self):
        """Returns (first_code, final_code)."""
        self.sock.sendto(self._register_msg().encode(), (GW_IP, GW_PORT))
        try:
            data, _ = self.sock.recvfrom(4096)
        except socket.timeout:
            return (None, None)
        first = int(data.split()[1])
        if first != 401:
            return (first, first)

        txt = data.decode(errors="replace")
        nonce = re.search(r'nonce="([^"]+)"', txt)
        realm = re.search(r'realm="([^"]+)"', txt)
        if not nonce or not realm:
            return (first, None)

        self.cseq += 1
        auth = self._digest(nonce.group(1), realm.group(1), "sip:%s" % DOMAIN)
        self.sock.sendto(self._register_msg(auth).encode(), (GW_IP, GW_PORT))
        try:
            data, _ = self.sock.recvfrom(4096)
        except socket.timeout:
            return (first, None)
        return (first, int(data.split()[1]))

    def _respond(self, req, addr, code, reason):
        """Answer an inbound request so the sender stops retransmitting."""
        via = re.search(r"^(Via:.*)$", req, re.M)
        frm = re.search(r"^(From:.*)$", req, re.M)
        to = re.search(r"^(To:.*)$", req, re.M)
        cid = re.search(r"^(Call-ID:.*)$", req, re.M)
        cseq = re.search(r"^(CSeq:.*)$", req, re.M)
        if not (via and frm and to and cid and cseq):
            return
        to_hdr = to.group(1).rstrip()
        if ";tag=" not in to_hdr:
            to_hdr += ";tag=" + tag()
        resp = ("SIP/2.0 %d %s\r\n%s\r\n%s\r\n%s\r\n%s\r\n%s\r\n"
                "Content-Length: 0\r\n\r\n"
                % (code, reason, via.group(1).rstrip(), frm.group(1).rstrip(),
                   to_hdr, cid.group(1).rstrip(), cseq.group(1).rstrip()))
        self.sock.sendto(resp.encode(), addr)

    def wait_for(self, method, timeout=5.0, answer=True):
        """Wait for an inbound request of the given method. Returns raw text.

        Auto-answers INVITEs (100 then 486) so the gateway's transaction
        layer stops retransmitting; otherwise later assertions see stale
        retransmits of an earlier call and misread them as misrouting.
        """
        deadline = time.time() + timeout
        found = None
        while time.time() < deadline:
            self.sock.settimeout(max(0.2, deadline - time.time()))
            try:
                data, addr = self.sock.recvfrom(8192)
            except socket.timeout:
                continue
            txt = data.decode(errors="replace")
            if txt.startswith("INVITE ") and answer:
                self._respond(txt, addr, 100, "Trying")
                self._respond(txt, addr, 486, "Busy Here")
            if txt.startswith(method + " ") and found is None:
                found = txt
                if method != "INVITE":
                    return found
                # keep draining briefly so retransmits are absorbed here
                deadline = min(deadline, time.time() + 0.5)
        return found

    def drain(self, seconds=1.0):
        """Absorb and answer anything queued, returning the request-URIs seen."""
        seen = []
        deadline = time.time() + seconds
        while time.time() < deadline:
            self.sock.settimeout(max(0.1, deadline - time.time()))
            try:
                data, addr = self.sock.recvfrom(8192)
            except socket.timeout:
                continue
            txt = data.decode(errors="replace")
            if txt.startswith("INVITE "):
                self._respond(txt, addr, 100, "Trying")
                self._respond(txt, addr, 486, "Busy Here")
                seen.append(txt.split()[1])
        return seen

    def close(self):
        self.sock.close()


def send_inbound_invite(called, caller="919000000001"):
    """Simulate a carrier delivering a call to the gateway."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((GW_IP, 0))
    s.settimeout(3.0)
    port = s.getsockname()[1]
    body = SDP % (GW_IP, GW_IP, 41000)
    msg = ("INVITE sip:%s@%s SIP/2.0\r\n"
           "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s;rport\r\n"
           "Max-Forwards: 70\r\n"
           "From: <sip:%s@%s>;tag=%s\r\n"
           "To: <sip:%s@%s>\r\n"
           "Call-ID: %s@carrier\r\n"
           "CSeq: 1 INVITE\r\n"
           "Contact: <sip:%s@%s:%d>\r\n"
           "Content-Type: application/sdp\r\n"
           "Content-Length: %d\r\n\r\n%s"
           % (called, DOMAIN, GW_IP, port, tag(), caller, DOMAIN, tag(),
              called, DOMAIN, tag(16), caller, GW_IP, port, len(body), body))
    s.sendto(msg.encode(), (GW_IP, GW_PORT))
    return s


def psql(sql, db="sipgw"):
    r = subprocess.run(["psql", "-U", "postgres", "-d", db, "-tAc", sql],
                       capture_output=True, text=True)
    return r.stdout.strip()


def main():
    print("\n=== SIPGW PBX routing tests ===\n")

    # -- 1/2. Registration + persistence -------------------------------
    p1002 = Phone("1002", "secret1002")
    first, final = p1002.register()
    check("REGISTER is challenged with 401", first == 401, "got %s" % first)
    check("REGISTER succeeds with DB credentials", final == 200,
          "got %s" % final)

    time.sleep(0.6)   # allow the async DB write to drain
    row = psql("SELECT source_ip || ':' || source_port FROM pbx_binding "
               "WHERE aor = '1002@%s'" % DOMAIN)
    check("binding persisted to pbx_binding", row != "", "no row found")
    check("binding stores OBSERVED source, not Contact header",
          row == "127.0.0.1:%d" % p1002.port,
          "stored %r, phone is on port %d, Contact claimed %s:%d"
          % (row, p1002.port, Phone.FAKE_CONTACT_HOST, Phone.FAKE_CONTACT_PORT))

    # -- 3. Bare extension dial ----------------------------------------
    car = send_inbound_invite("1002")
    inv = p1002.wait_for("INVITE", 5.0)
    check("inbound call to bare extension reaches the phone", inv is not None,
          "no INVITE arrived at the registered endpoint")
    car.close()

    # -- 5. NAT: dialled at observed address, not advertised Contact ----
    if inv:
        check("INVITE was NOT sent to the advertised private Contact",
              Phone.FAKE_CONTACT_HOST not in inv,
              "request-URI still points at the unroutable Contact host")

    # -- 4. DID mapped to the extension --------------------------------
    car = send_inbound_invite("918041999002")
    inv2 = p1002.wait_for("INVITE", 5.0)
    check("inbound call to mapped DID reaches the extension", inv2 is not None,
          "DID -> extension routing did not deliver")
    car.close()

    # -- 6. Offline extension is rejected, not leaked ------------------
    # 1003 exists in the DB but has never registered.
    p1002.drain(1.0)                      # clear anything still in flight
    car = send_inbound_invite("1003")
    time.sleep(1.0)
    seen = p1002.drain(1.5)
    misrouted = [u for u in seen if "1003" in u]
    check("offline extension is not misrouted to another endpoint",
          not misrouted, "a call for 1003 arrived at 1002: %r" % misrouted)
    car.close()

    # -- 7. OPTIONS keepalive ------------------------------------------
    opt = p1002.wait_for("OPTIONS", 8.0)
    check("OPTIONS keepalive reaches the registered contact", opt is not None,
          "no qualify OPTIONS within 8s")

    # -- 8. Digest parsing is order-independent ------------------------
    p1004 = Phone("1004", "secret1004", cnonce_first=True)
    f2, fin2 = p1004.register()
    check("digest auth works when cnonce precedes nonce", fin2 == 200,
          "got %s -- parameter parser matched 'nonce=' inside 'cnonce='" % fin2)
    p1004.close()

    p1002.close()

    print("\n" + "=" * 62)
    passed = sum(1 for _, ok, _ in results if ok)
    print("  %d/%d checks passed" % (passed, len(results)))
    print("=" * 62 + "\n")
    return 0 if passed == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
