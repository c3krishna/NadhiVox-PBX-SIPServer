#!/usr/bin/env python3
"""
P0: inbound INVITE 200 Contact is a real sip:user@ip:port, ACK is accepted,
and the dialog is not torn down by the INCOMING_ACCEPTED ACK timer (cause 150).
"""
import os
import random
import re
import socket
import string
import sys
import time

GW_IP = os.environ.get("SIPGW_TEST_IP", "127.0.0.1")
GW_PORT = int(os.environ.get("SIPGW_TEST_PORT", "5060"))
DOMAIN = os.environ.get("SIPGW_TEST_DOMAIN", "worktual.tech")


def tag(n=10):
    return "".join(random.choice(string.ascii_lowercase + string.digits) for _ in range(n))


def recv_until(sock, want, timeout=4.0):
    sock.settimeout(timeout)
    deadline = time.time() + timeout
    buf = []
    while time.time() < deadline:
        try:
            data, _ = sock.recvfrom(8192)
        except socket.timeout:
            break
        text = data.decode("utf-8", "replace")
        buf.append(text)
        first = text.split("\r\n", 1)[0]
        if want in first or want in text:
            return text, buf
    return None, buf


def contact_uri(msg):
    m = re.search(r"(?im)^Contact:\s*(.+)$", msg)
    if not m:
        return ""
    return m.group(1).strip()


def parse_contact_host_port(contact):
    m = re.search(r"sip:([^@>;]+)@([^:;>]+)(?::(\d+))?", contact, re.I)
    if not m:
        return "", 5060
    host = m.group(2)
    port = int(m.group(3) or 5060)
    return host, port


def main():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((GW_IP, 0))
    port = sock.getsockname()[1]
    cid = tag(16) + "@p0"
    from_tag = tag()
    sdp = ("v=0\r\n"
           "o=- 1 1 IN IP4 %s\r\n"
           "s=-\r\n"
           "c=IN IP4 %s\r\n"
           "t=0 0\r\n"
           "m=audio 41000 RTP/AVP 0 8 101\r\n"
           "a=rtpmap:0 PCMU/8000\r\n"
           "a=rtpmap:8 PCMA/8000\r\n"
           "a=rtpmap:101 telephone-event/8000\r\n"
           "a=sendrecv\r\n") % (GW_IP, GW_IP)
    invite = ("INVITE sip:0@%s SIP/2.0\r\n"
              "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s;rport\r\n"
              "Max-Forwards: 70\r\n"
              "From: <sip:p0caller@%s>;tag=%s\r\n"
              "To: <sip:0@%s>\r\n"
              "Call-ID: %s\r\n"
              "CSeq: 1 INVITE\r\n"
              "Contact: <sip:p0caller@%s:%d>\r\n"
              "Content-Type: application/sdp\r\n"
              "Content-Length: %d\r\n\r\n%s"
              % (DOMAIN, GW_IP, port, tag(), DOMAIN, from_tag, DOMAIN, cid,
                 GW_IP, port, len(sdp), sdp))
    sock.sendto(invite.encode(), (GW_IP, GW_PORT))

    ok_msg = None
    deadline = time.time() + 8
    while time.time() < deadline:
        got, _ = recv_until(sock, "SIP/2.0 200", max(0.2, deadline - time.time()))
        if not got:
            continue
        if got.startswith("SIP/2.0 200"):
            ok_msg = got
            break

    if not ok_msg:
        print("FAIL  no 200 OK for inbound INVITE")
        return 1

    contact = contact_uri(ok_msg)
    print("200 Contact:", contact)
    host, cport = parse_contact_host_port(contact)
    garbage = (not host) or (" " in host) or host.startswith(".") or not re.match(r"^[\w.:-]+$", host)
    if garbage:
        print("FAIL  Contact host is not a usable IP/hostname: %r" % contact)
        return 1
    if "sip:" not in contact.lower():
        print("FAIL  Contact is not a SIP URI: %r" % contact)
        return 1
    print("PASS  200 Contact is sip:...@%s:%d" % (host, cport))

    to_hdr = ""
    tm = re.search(r"(?im)^To:\s*(.+)$", ok_msg)
    if tm:
        to_hdr = tm.group(1).strip()
    to_tag = ""
    tgm = re.search(r"tag=([^;>\s]+)", to_hdr)
    if tgm:
        to_tag = tgm.group(1)
    if "tag=" not in to_hdr.lower() and to_tag:
        to_hdr = to_hdr.rstrip() + ";tag=" + to_tag
    ack_ruri = "sip:0@%s" % DOMAIN
    cm = re.search(r"<(sip:[^>]+)>", contact, re.I)
    if cm:
        ack_ruri = cm.group(1)
    ack = ("ACK %s SIP/2.0\r\n"
           "Via: SIP/2.0/UDP %s:%d;branch=z9hG4bK%s;rport\r\n"
           "Max-Forwards: 70\r\n"
           "From: <sip:p0caller@%s>;tag=%s\r\n"
           "To: %s\r\n"
           "Call-ID: %s\r\n"
           "CSeq: 1 ACK\r\n"
           "Content-Length: 0\r\n\r\n"
           % (ack_ruri, GW_IP, port, tag(), DOMAIN, from_tag, to_hdr, cid))
    dest = (host if host not in ("0.0.0.0", "") else GW_IP, cport)
    try:
        sock.sendto(ack.encode(), dest)
    except OSError:
        sock.sendto(ack.encode(), (GW_IP, GW_PORT))
    sock.sendto(ack.encode(), (GW_IP, GW_PORT))

    # Cause 150 fires ~7s after 200 if ACK was not accepted.
    sock.settimeout(8.5)
    end = time.time() + 8.5
    bye = False
    while time.time() < end:
        try:
            data, _ = sock.recvfrom(8192)
        except socket.timeout:
            break
        text = data.decode("utf-8", "replace")
        if text.startswith("BYE ") or "\r\nBYE " in text:
            bye = True
            break
    sock.close()
    if bye:
        print("FAIL  BYE arrived within ACK timer window (dialog dropped)")
        return 1
    print("PASS  dialog stayed up past the ACK timer")
    return 0


if __name__ == "__main__":
    sys.exit(main())
