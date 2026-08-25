#!/usr/bin/env python3
"""
test_rtp_latching.py -- proves the media path works for a NAT'd endpoint.

This drives a COMPLETE call through the gateway with real RTP:

    carrier --INVITE--> [ SIPGW ] --INVITE--> registered phone (1002)
                                <--200 OK----
            <--200 OK--
            ---ACK---->
    carrier <==== RTP ====> [ SIPGW ] <==== RTP ====> phone

The phone answers with SDP advertising an UNROUTABLE private address
(192.168.99.99:40404) while actually sending and receiving on its real
socket. That is exactly what a softphone behind NAT does.

Without symmetric latching the gateway believes the SDP and sends
carrier-bound audio to 192.168.99.99 -- the caller hears silence while
signalling looks perfectly healthy. This is the classic one-way-audio
failure.

Run with --expect-fail to assert the pre-latch behaviour (rtp_latch_mode=0),
which is what makes this an A/B proof rather than a single green run.
"""

import argparse
import random
import re
import socket
import string
import struct
import sys
import time

GW_IP = "127.0.0.1"
GW_PORT = 5060
DOMAIN = "worktual.tech"

FAKE_MEDIA_HOST = "192.168.99.99"
FAKE_MEDIA_PORT = 40404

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
    import hashlib
    return hashlib.md5(s.encode()).hexdigest()


def rtp_packet(seq, ts, ssrc, payload=b"\xd5" * 160, pt=8):
    """A real RTP v2 header + G.711A payload."""
    return struct.pack("!BBHII", 0x80, pt, seq & 0xFFFF,
                       ts & 0xFFFFFFFF, ssrc) + payload


def sdp(host, port):
    return ("v=0\r\n"
            "o=- 1 1 IN IP4 %s\r\n"
            "s=-\r\n"
            "c=IN IP4 %s\r\n"
            "t=0 0\r\n"
            "m=audio %d RTP/AVP 8 101\r\n"
            "a=rtpmap:8 PCMA/8000\r\n"
            "a=rtpmap:101 telephone-event/8000\r\n"
            "a=sendrecv\r\n" % (host, host, port))


def hdr(msg, name):
    m = re.search(r"^%s:(.*)$" % name, msg, re.M | re.I)
    return m.group(1).strip() if m else ""


def sdp_media_port(msg):
    m = re.search(r"^m=audio (\d+)", msg, re.M)
    return int(m.group(1)) if m else 0


def sdp_conn_host(msg):
    m = re.search(r"^c=IN IP4 ([0-9.]+)", msg, re.M)
    return m.group(1) if m else ""


class Endpoint(object):
    """A SIP endpoint with a real RTP socket."""

    def __init__(self, name):
        self.name = name
        self.sip = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sip.bind((GW_IP, 0))
        self.sip.settimeout(3.0)
        self.sip_port = self.sip.getsockname()[1]

        self.rtp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.rtp.bind((GW_IP, 0))
        self.rtp.settimeout(0.3)
        self.rtp_port = self.rtp.getsockname()[1]

    def close(self):
        self.sip.close()
        self.rtp.close()

    def recv_sip(self, timeout=4.0):
        self.sip.settimeout(timeout)
        try:
            data, addr = self.sip.recvfrom(8192)
            return data.decode(errors="replace"), addr
        except socket.timeout:
            return None, None

    def send_rtp_burst(self, dest, count=25, ssrc=0x11223344):
        for i in range(count):
            self.rtp.sendto(rtp_packet(i, i * 160, ssrc), dest)
            time.sleep(0.005)

    def drain_rtp(self, seconds=1.0):
        """Collect RTP packets, returning (count, distinct_ssrcs)."""
        got, ssrcs = 0, set()
        deadline = time.time() + seconds
        while time.time() < deadline:
            self.rtp.settimeout(max(0.05, deadline - time.time()))
            try:
                data, _ = self.rtp.recvfrom(2048)
            except socket.timeout:
                continue
            if len(data) >= 12 and (data[0] >> 6) == 2:
                got += 1
                ssrcs.add(struct.unpack("!I", data[8:12])[0])
        return got, ssrcs


class Phone(Endpoint):
    """Registers, then answers an inbound call with a NAT'd SDP."""

    def __init__(self, ext, password):
        Endpoint.__init__(self, ext)
        self.ext = ext
        self.password = password
        self.call_id = tag(16) + "@test"
        self.cseq = 1

    def _reg_msg(self, auth=None):
        m = ("REGISTER sip:%s SIP/2.0\r\n"
             "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s;rport\r\n"
             "Max-Forwards: 70\r\n"
             "From: <sip:%s@%s>;tag=%s\r\n"
             "To: <sip:%s@%s>\r\n"
             "Call-ID: %s\r\n"
             "CSeq: %d REGISTER\r\n"
             "Contact: <sip:%s@%s:%d>\r\n"
             "Expires: 300\r\n"
             % (DOMAIN, GW_IP, self.sip_port, tag(), self.ext, DOMAIN, tag(),
                self.ext, DOMAIN, self.call_id, self.cseq,
                self.ext, FAKE_MEDIA_HOST, FAKE_MEDIA_PORT))
        if auth:
            m += "Authorization: %s\r\n" % auth
        return m + "Content-Length: 0\r\n\r\n"

    def register(self):
        self.sip.sendto(self._reg_msg().encode(), (GW_IP, GW_PORT))
        data, _ = self.recv_sip()
        if not data or int(data.split()[1]) != 401:
            return False
        nonce = re.search(r'nonce="([^"]+)"', data).group(1)
        realm = re.search(r'realm="([^"]+)"', data).group(1)
        uri = "sip:%s" % DOMAIN
        ha1 = md5("%s:%s:%s" % (self.ext, realm, self.password))
        ha2 = md5("REGISTER:%s" % uri)
        nc, cn = "00000001", tag(8)
        resp = md5("%s:%s:%s:%s:auth:%s" % (ha1, nonce, nc, cn, ha2))
        auth = ('Digest username="%s", realm="%s", nonce="%s", uri="%s", '
                'response="%s", qop=auth, nc=%s, cnonce="%s"'
                % (self.ext, realm, nonce, uri, resp, nc, cn))
        self.cseq += 1
        self.sip.sendto(self._reg_msg(auth).encode(), (GW_IP, GW_PORT))
        data, _ = self.recv_sip()
        return bool(data) and int(data.split()[1]) == 200

    def answer_inbound(self):
        """Wait for INVITE, reply 100/180/200-with-NAT'd-SDP. Returns gw media."""
        deadline = time.time() + 6.0
        while time.time() < deadline:
            msg, addr = self.recv_sip(max(0.3, deadline - time.time()))
            if not msg or not msg.startswith("INVITE "):
                continue
            body = sdp(FAKE_MEDIA_HOST, FAKE_MEDIA_PORT)
            base = ("Via:%s\r\nFrom:%s\r\nTo:%s;tag=%s\r\nCall-ID:%s\r\nCSeq:%s\r\n"
                    % (hdr(msg, "Via"), hdr(msg, "From"), hdr(msg, "To"),
                       tag(), hdr(msg, "Call-ID"), hdr(msg, "CSeq")))
            for code, reason in ((100, "Trying"), (180, "Ringing")):
                self.sip.sendto(("SIP/2.0 %d %s\r\n%sContent-Length: 0\r\n\r\n"
                                 % (code, reason, base)).encode(), addr)
            ok = ("SIP/2.0 200 OK\r\n%s"
                  "Contact: <sip:%s@%s:%d>\r\n"
                  "Content-Type: application/sdp\r\n"
                  "Content-Length: %d\r\n\r\n%s"
                  % (base, self.ext, FAKE_MEDIA_HOST, FAKE_MEDIA_PORT,
                     len(body), body))
            self.sip.sendto(ok.encode(), addr)
            # The gateway's INVITE told us where it wants our audio.
            return (sdp_conn_host(msg), sdp_media_port(msg))
        return (None, 0)


class Carrier(Endpoint):
    def __init__(self):
        Endpoint.__init__(self, "carrier")
        self.call_id = tag(16) + "@carrier"

    def invite(self, called):
        body = sdp(GW_IP, self.rtp_port)
        self.branch = tag()
        self.ftag = tag()
        msg = ("INVITE sip:%s@%s SIP/2.0\r\n"
               "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s;rport\r\n"
               "Max-Forwards: 70\r\n"
               "From: <sip:919000000001@%s>;tag=%s\r\n"
               "To: <sip:%s@%s>\r\n"
               "Call-ID: %s\r\n"
               "CSeq: 1 INVITE\r\n"
               "Contact: <sip:919000000001@%s:%d>\r\n"
               "Content-Type: application/sdp\r\n"
               "Content-Length: %d\r\n\r\n%s"
               % (called, DOMAIN, GW_IP, self.sip_port, self.branch,
                  DOMAIN, self.ftag, called, DOMAIN, self.call_id,
                  GW_IP, self.sip_port, len(body), body))
        self.sip.sendto(msg.encode(), (GW_IP, GW_PORT))

    def wait_answer(self, timeout=8.0):
        """Wait for the 200 OK, ACK it, return the gateway's media endpoint."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            msg, addr = self.recv_sip(max(0.3, deadline - time.time()))
            if not msg or not msg.startswith("SIP/2.0"):
                continue
            code = int(msg.split()[1])
            if code < 200:
                continue
            if code != 200:
                return None
            ack = ("ACK sip:gw@%s SIP/2.0\r\n"
                   "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s\r\n"
                   "Max-Forwards: 70\r\n"
                   "From:%s\r\nTo:%s\r\nCall-ID:%s\r\n"
                   "CSeq: 1 ACK\r\nContent-Length: 0\r\n\r\n"
                   % (GW_IP, GW_IP, self.sip_port, tag(),
                      hdr(msg, "From"), hdr(msg, "To"), hdr(msg, "Call-ID")))
            self.sip.sendto(ack.encode(), addr)
            return (sdp_conn_host(msg), sdp_media_port(msg))
        return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--expect-fail", action="store_true",
                    help="assert the PRE-latch behaviour (rtp_latch_mode=0)")
    args = ap.parse_args()

    mode = "latching OFF (expecting one-way audio)" if args.expect_fail \
           else "latching ON"
    print("\n=== RTP media path test -- %s ===\n" % mode)

    phone = Phone("1002", "secret1002")
    check("phone registers", phone.register())

    carrier = Carrier()
    carrier.invite("1002")

    gw_to_phone = phone.answer_inbound()
    check("phone received INVITE and answered 200 OK",
          gw_to_phone[1] != 0, "no INVITE/SDP from gateway")

    gw_to_carrier = carrier.wait_answer()
    check("carrier received 200 OK for the inbound leg",
          gw_to_carrier is not None and gw_to_carrier[1] != 0,
          "gateway never answered the inbound leg")

    if not gw_to_phone[1] or not gw_to_carrier:
        phone.close(); carrier.close()
        return summarise()

    phone_media = (gw_to_phone[0], gw_to_phone[1])
    carrier_media = (gw_to_carrier[0], gw_to_carrier[1])
    print("    gateway media: phone-leg %s:%d  carrier-leg %s:%d"
          % (phone_media[0], phone_media[1],
             carrier_media[0], carrier_media[1]))

    # Phone speaks first, from its REAL socket. This is what latches the
    # gateway's return path onto the observed source.
    phone.send_rtp_burst(phone_media, count=30, ssrc=0xAAAA0001)
    time.sleep(0.3)

    got_c, ssrc_c = carrier.drain_rtp(1.0)
    check("phone -> carrier audio arrives", got_c > 0,
          "carrier received no RTP")
    check("carrier sees the phone's stream", 0xAAAA0001 in ssrc_c,
          "wrong or missing SSRC: %r" % ssrc_c)

    # Now the return direction -- the one that depends entirely on latching.
    carrier.send_rtp_burst(carrier_media, count=30, ssrc=0xBBBB0002)
    time.sleep(0.3)
    got_p, ssrc_p = phone.drain_rtp(1.0)

    if args.expect_fail:
        check("WITHOUT latching, carrier -> phone audio is LOST "
              "(one-way audio reproduced)",
              got_p == 0,
              "phone unexpectedly received %d packets -- the pre-latch "
              "failure did not reproduce, so the ON result proves nothing"
              % got_p)
    else:
        check("carrier -> phone audio arrives despite NAT'd SDP", got_p > 0,
              "phone received no RTP; return path still pointed at %s:%d"
              % (FAKE_MEDIA_HOST, FAKE_MEDIA_PORT))
        check("phone sees the carrier's stream", 0xBBBB0002 in ssrc_p,
              "wrong or missing SSRC: %r" % ssrc_p)

        # --- anti-hijack: once latched in mode 1, the return path locks ---
        # An attacker who finds the media port and sprays valid RTP must not
        # be able to redirect the peer-bound stream to itself. (A relay will
        # still forward the attacker's packets onward -- that needs SSRC
        # filtering, which is a separate control. What is tested here is
        # that the RETURN path cannot be stolen.)
        attacker = Endpoint("attacker")
        attacker.send_rtp_burst(phone_media, count=20, ssrc=0xDEAD0003)
        time.sleep(0.3)
        attacker.drain_rtp(0.3)

        carrier.send_rtp_burst(carrier_media, count=30, ssrc=0xCCCC0004)
        time.sleep(0.3)
        got_hijack, ssrc_hijack = attacker.drain_rtp(1.0)
        got_still, ssrc_still = phone.drain_rtp(1.0)

        check("latch is locked: attacker cannot steal the return path",
              got_hijack == 0,
              "attacker received %d packets (ssrcs %r)"
              % (got_hijack, ssrc_hijack))
        check("legitimate phone still receives audio after the attack",
              0xCCCC0004 in ssrc_still,
              "phone got %d packets, ssrcs %r" % (got_still, ssrc_still))
        attacker.close()

    phone.close()
    carrier.close()
    return summarise()


def summarise():
    print("\n" + "=" * 62)
    passed = sum(1 for _, ok, _ in results if ok)
    print("  %d/%d checks passed" % (passed, len(results)))
    print("=" * 62 + "\n")
    return 0 if passed == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
