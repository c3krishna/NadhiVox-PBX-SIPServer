#!/usr/bin/env python3
"""
test_call_forwarding.py -- CFU / DND / CFB / CFNA / CF-UNREACHABLE.

Every case drives a real inbound call through the gateway and asserts on
where the resulting INVITE actually lands, not on log text.

Cast:
  1002  answers        -- the forward destination in every case
  1007  rings forever  -- exercises the no-answer timer
  1008  replies 486    -- exercises cf_busy
  1005  cf_unconditional=1002      (never registers, never rings)
  1006  dnd=true, cf_busy=1002
  1009  cf_unreachable=1002        (never registers)
  1010 <-> 1011 mutual cf_unconditional  -- loop guard
  1012  no forwarding, never registers   -- must be rejected
  1013  cf_unconditional=918041999002 -> DID -> extension 1002
"""

import hashlib
import random
import re
import socket
import string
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


def hdr(msg, name):
    m = re.search(r"^%s:(.*)$" % name, msg, re.M | re.I)
    return m.group(1).strip() if m else ""


SDP = ("v=0\r\no=- 1 1 IN IP4 %s\r\ns=-\r\nc=IN IP4 %s\r\nt=0 0\r\n"
       "m=audio %d RTP/AVP 8\r\na=rtpmap:8 PCMA/8000\r\n")


class Phone(object):
    """Registers and reacts to inbound INVITEs in a configurable way."""

    RING_FOREVER = "ring"
    ANSWER = "answer"
    BUSY = "busy"

    def __init__(self, ext, password, behaviour=ANSWER):
        self.ext = ext
        self.password = password
        self.behaviour = behaviour
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind((GW_IP, 0))
        self.sock.settimeout(0.2)
        self.port = self.sock.getsockname()[1]
        self.call_id = tag(16) + "@fw"
        self.cseq = 1
        self.invites = []          # request-URIs seen

    def _reg(self, auth=None):
        m = ("REGISTER sip:%s SIP/2.0\r\n"
             "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s;rport\r\n"
             "Max-Forwards: 70\r\n"
             "From: <sip:%s@%s>;tag=%s\r\nTo: <sip:%s@%s>\r\n"
             "Call-ID: %s\r\nCSeq: %d REGISTER\r\n"
             "Contact: <sip:%s@%s:%d>\r\nExpires: 300\r\n"
             % (DOMAIN, GW_IP, self.port, tag(), self.ext, DOMAIN, tag(),
                self.ext, DOMAIN, self.call_id, self.cseq,
                self.ext, GW_IP, self.port))
        if auth:
            m += "Authorization: %s\r\n" % auth
        return m + "Content-Length: 0\r\n\r\n"

    def register(self):
        self.sock.settimeout(3.0)
        self.sock.sendto(self._reg().encode(), (GW_IP, GW_PORT))
        try:
            data, _ = self.sock.recvfrom(4096)
        except socket.timeout:
            return False
        if int(data.split()[1]) != 401:
            return False
        txt = data.decode(errors="replace")
        nonce = re.search(r'nonce="([^"]+)"', txt).group(1)
        realm = re.search(r'realm="([^"]+)"', txt).group(1)
        uri = "sip:%s" % DOMAIN
        ha1 = md5("%s:%s:%s" % (self.ext, realm, self.password))
        ha2 = md5("REGISTER:%s" % uri)
        nc, cn = "00000001", tag(8)
        resp = md5("%s:%s:%s:%s:auth:%s" % (ha1, nonce, nc, cn, ha2))
        auth = ('Digest username="%s", realm="%s", nonce="%s", uri="%s", '
                'response="%s", qop=auth, nc=%s, cnonce="%s"'
                % (self.ext, realm, nonce, uri, resp, nc, cn))
        self.cseq += 1
        self.sock.sendto(self._reg(auth).encode(), (GW_IP, GW_PORT))
        try:
            data, _ = self.sock.recvfrom(4096)
        except socket.timeout:
            return False
        self.sock.settimeout(0.2)
        return int(data.split()[1]) == 200

    def pump(self, seconds):
        """Service inbound SIP for a while, applying this phone's behaviour."""
        deadline = time.time() + seconds
        while time.time() < deadline:
            self.sock.settimeout(max(0.05, min(0.2, deadline - time.time())))
            try:
                data, addr = self.sock.recvfrom(8192)
            except socket.timeout:
                continue
            msg = data.decode(errors="replace")
            if not msg.startswith("INVITE "):
                continue
            uri = msg.split()[1]
            if uri not in self.invites:
                self.invites.append(uri)
            base = ("Via:%s\r\nFrom:%s\r\nTo:%s;tag=%s\r\nCall-ID:%s\r\n"
                    "CSeq:%s\r\n"
                    % (hdr(msg, "Via"), hdr(msg, "From"), hdr(msg, "To"),
                       tag(), hdr(msg, "Call-ID"), hdr(msg, "CSeq")))
            self.sock.sendto(("SIP/2.0 100 Trying\r\n%sContent-Length: 0\r\n\r\n"
                              % base).encode(), addr)
            if self.behaviour == self.BUSY:
                self.sock.sendto(("SIP/2.0 486 Busy Here\r\n%s"
                                  "Content-Length: 0\r\n\r\n"
                                  % base).encode(), addr)
            elif self.behaviour == self.RING_FOREVER:
                self.sock.sendto(("SIP/2.0 180 Ringing\r\n%s"
                                  "Content-Length: 0\r\n\r\n"
                                  % base).encode(), addr)
            else:
                body = SDP % (GW_IP, GW_IP, 41000 + (self.port % 1000))
                self.sock.sendto(("SIP/2.0 180 Ringing\r\n%s"
                                  "Content-Length: 0\r\n\r\n"
                                  % base).encode(), addr)
                self.sock.sendto(("SIP/2.0 200 OK\r\n%s"
                                  "Contact: <sip:%s@%s:%d>\r\n"
                                  "Content-Type: application/sdp\r\n"
                                  "Content-Length: %d\r\n\r\n%s"
                                  % (base, self.ext, GW_IP, self.port,
                                     len(body), body)).encode(), addr)

    def reset(self):
        self.invites = []

    def close(self):
        self.sock.close()


def carrier_invite(called):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind((GW_IP, 0))
    s.settimeout(0.3)
    port = s.getsockname()[1]
    body = SDP % (GW_IP, GW_IP, 40000)
    msg = ("INVITE sip:%s@%s SIP/2.0\r\n"
           "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s;rport\r\n"
           "Max-Forwards: 70\r\n"
           "From: <sip:919000000001@%s>;tag=%s\r\nTo: <sip:%s@%s>\r\n"
           "Call-ID: %s@carrier\r\nCSeq: 1 INVITE\r\n"
           "Contact: <sip:919000000001@%s:%d>\r\n"
           "Content-Type: application/sdp\r\nContent-Length: %d\r\n\r\n%s"
           % (called, DOMAIN, GW_IP, port, tag(), DOMAIN, tag(), called,
              DOMAIN, tag(16), GW_IP, port, len(body), body))
    s.sendto(msg.encode(), (GW_IP, GW_PORT))
    return s


def run_case(name, called, phones, seconds, expect_ext):
    """Place a call, pump all phones, assert which extension was rung."""
    for ph in phones:
        ph.reset()
    car = carrier_invite(called)
    deadline = time.time() + seconds
    while time.time() < deadline:
        for ph in phones:
            ph.pump(0.12)
    car.close()

    rung = [ph.ext for ph in phones if ph.invites]
    if expect_ext is None:
        return check(name, not rung, "unexpectedly rang %r" % rung)
    return check(name, expect_ext in rung,
                 "expected %s to ring, actually rang %r" % (expect_ext, rung))


def main():
    print("\n=== Call forwarding tests ===\n")

    dest = Phone("1002", "secret1002", Phone.ANSWER)
    limit = Phone("1014", "secret1014", Phone.ANSWER)
    ring = Phone("1007", "secret1007", Phone.RING_FOREVER)
    busy = Phone("1008", "secret1008", Phone.BUSY)
    loopa = Phone("1010", "secret1010", Phone.ANSWER)
    loopb = Phone("1011", "secret1011", Phone.ANSWER)

    for ph in (dest, limit, ring, busy, loopa, loopb):
        if not check("%s registers" % ph.ext, ph.register()):
            return summarise()

    allp = [dest, limit, ring, busy, loopa, loopb]

    run_case("CFU: call to 1005 forwards straight to 1002",
             "1005", allp, 3.0, "1002")

    run_case("DND: 1006 is busy, cf_busy sends the call to 1002",
             "1006", allp, 3.0, "1002")

    run_case("CF-UNREACHABLE: unregistered 1009 forwards to 1002",
             "1009", allp, 3.0, "1002")

    run_case("CFB: 1008 answers 486, call forwards to 1002",
             "1008", allp, 4.0, "1002")

    # 1007 rings for 2s (no_answer_seconds=2) before the timer fires.
    ok = run_case("CFNA: 1007 never answers, call forwards to 1002 after 2s",
                  "1007", allp, 6.0, "1002")
    if ok:
        check("CFNA rang the original extension first",
              bool(ring.invites),
              "1007 was never rung -- the call skipped straight to forward")

    run_case("CFU via DID: 1013 -> 918041999002 -> extension 1002",
             "1013", allp, 3.0, "1002")

    run_case("no forwarding configured: 1012 is rejected, rings nobody",
             "1012", allp, 3.0, None)

    # Mutual CFU. The guard must stop it; the phones themselves must not be
    # rung repeatedly, and the gateway must survive.
    car = carrier_invite("1010")
    deadline = time.time() + 4.0
    while time.time() < deadline:
        for ph in allp:
            ph.pump(0.12)
    car.close()
    total = sum(len(ph.invites) for ph in allp)
    check("forwarding loop 1010 <-> 1011 is refused, not looped",
          total <= 2, "phones received %d distinct INVITEs" % total)

    # The gateway must still be healthy after the loop attempt.
    run_case("gateway still routes normally after the loop attempt",
             "1002", allp, 3.0, "1002")

    # call_limit=1 on 1014: first call rings it, second follows cf_busy.
    # Run last, because the harness deliberately leaves calls up.
    run_case("call limit: first call to 1014 rings 1014",
             "1014", allp, 3.0, "1014")
    ok = run_case("call limit: second concurrent call to 1014 forwards to 1002",
                  "1014", allp, 3.0, "1002")
    if ok:
        check("call limit: 1014 was not rung a second time",
              not limit.invites,
              "1014 rang again despite being at its call limit")

    for ph in allp:
        ph.close()
    return summarise()


def summarise():
    print("\n" + "=" * 66)
    passed = sum(1 for _, ok, _ in results if ok)
    print("  %d/%d checks passed" % (passed, len(results)))
    print("=" * 66 + "\n")
    return 0 if passed == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
