/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// IceLiteAgent.hpp
//
// Minimal ICE-lite implementation (RFC 8445 §2.5) — the piece that removes
// the libjuice/libnice dependency entirely. Because SIPGW sits on a public
// IP, it never gathers candidates or initiates connectivity checks. It only:
//   1. Advertises ONE host candidate + a=ice-lite in SDP.
//   2. Answers STUN Binding Requests (RFC 5389) from the browser with
//      XOR-MAPPED-ADDRESS + MESSAGE-INTEGRITY (short-term credential =
//      our ice-pwd) + FINGERPRINT.
//   3. Latches the remote address of the first authenticated check as the
//      peer for RTP/DTLS (standard ICE-lite "selected pair" behavior).
//
// Feed it packets whose first byte is 0..3 (see WebRTCMediaSession::
// handle_packet demux, RFC 7983). It returns the response to send back
// to the same source address.
//
// Dependencies: OpenSSL (HMAC-SHA1), zlib (crc32).
// Compile: -lssl -lcrypto -lz

#ifndef __SIPGW_ICE_LITE_AGENT_HPP
#define __SIPGW_ICE_LITE_AGENT_HPP

#include <string>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <arpa/inet.h>
#include <openssl/hmac.h>
#include <zlib.h>

namespace sipgw {

#define STUN_MAGIC_COOKIE   0x2112A442u
#define STUN_BINDING_REQ    0x0001
#define STUN_BINDING_RESP   0x0101
#define ATTR_USERNAME       0x0006
#define ATTR_MSG_INTEGRITY  0x0008
#define ATTR_XOR_MAPPED     0x0020
#define ATTR_USE_CANDIDATE  0x0025
#define ATTR_FINGERPRINT    0x8028

class IceLiteAgent {
public:
    IceLiteAgent() : peer_latched_(false), peer_port_(0) {
        local_ufrag_ = random_token(8);
        local_pwd_   = random_token(24);
    }

    // Values for the SDP: a=ice-lite / a=ice-ufrag / a=ice-pwd
    const std::string &ufrag() const { return local_ufrag_; }
    const std::string &pwd()   const { return local_pwd_; }

    // From the browser's SDP answer (a=ice-ufrag / a=ice-pwd)
    void set_remote(const std::string &ufrag, const std::string &pwd) {
        remote_ufrag_ = ufrag; remote_pwd_ = pwd;
    }

    bool peer_selected() const { return peer_latched_; }
    const std::string &peer_ip() const { return peer_ip_; }
    unsigned short peer_port() const { return peer_port_; }

    // Process an incoming STUN packet. On success fills resp/resp_len with
    // the Binding Response to send back to (src_ip, src_port) and latches
    // the peer. Returns false if the packet is not a valid, authenticated
    // Binding Request (drop silently).
    bool handle_stun(const uint8_t *pkt, size_t len,
                     const std::string &src_ip, unsigned short src_port,
                     uint8_t *resp, size_t resp_cap, size_t *resp_len)
    {
        if (len < 20) return false;
        uint16_t type  = (pkt[0] << 8) | pkt[1];
        uint16_t mlen  = (pkt[2] << 8) | pkt[3];
        uint32_t magic = ntohl(*(const uint32_t*)(pkt + 4));
        if (type != STUN_BINDING_REQ || magic != STUN_MAGIC_COOKIE ||
            (size_t)(20 + mlen) > len)
            return false;
        const uint8_t *txid = pkt + 8;                    // 12 bytes

        // Verify MESSAGE-INTEGRITY with our ice-pwd (short-term cred).
        // Find the M-I attribute; HMAC covers the header+attrs before it,
        // with the header length field adjusted to end at M-I (RFC 5389 §15.4).
        size_t off = 20;
        bool integrity_ok = false;
        while (off + 4 <= (size_t)20 + mlen) {
            uint16_t at = (pkt[off] << 8) | pkt[off + 1];
            uint16_t al = (pkt[off + 2] << 8) | pkt[off + 3];
            size_t vend = off + 4 + al;
            if (vend > len) break;
            if (at == ATTR_MSG_INTEGRITY && al == 20) {
                uint8_t hdr[20 + 4096];
                size_t covered = off;                      // bytes before M-I
                if (covered > sizeof(hdr)) break;
                memcpy(hdr, pkt, covered);
                uint16_t adj = (uint16_t)(off - 20 + 24);  // incl. M-I attr
                hdr[2] = adj >> 8; hdr[3] = adj & 0xff;
                uint8_t mac[20]; unsigned int maclen = 20;
                HMAC(EVP_sha1(), local_pwd_.data(),
                     (int)local_pwd_.size(), hdr, covered, mac, &maclen);
                integrity_ok = (memcmp(mac, pkt + off + 4, 20) == 0);
                break;
            }
            off = vend + ((4 - (al & 3)) & 3);             // 32-bit padding
        }
        if (!integrity_ok) return false;

        // Latch peer (first authenticated check wins; USE-CANDIDATE from
        // the controlling browser confirms it — ICE-lite may accept either).
        if (!peer_latched_) {
            peer_ip_ = src_ip; peer_port_ = src_port; peer_latched_ = true;
        }

        return build_response(txid, src_ip, src_port,
                              resp, resp_cap, resp_len);
    }

private:
    bool build_response(const uint8_t *txid,
                        const std::string &src_ip, unsigned short src_port,
                        uint8_t *out, size_t cap, size_t *out_len)
    {
        if (cap < 128) return false;
        uint8_t *p = out;
        // Header (length patched later)
        p[0] = STUN_BINDING_RESP >> 8; p[1] = STUN_BINDING_RESP & 0xff;
        p[2] = 0; p[3] = 0;
        uint32_t magic = htonl(STUN_MAGIC_COOKIE);
        memcpy(p + 4, &magic, 4);
        memcpy(p + 8, txid, 12);
        size_t off = 20;

        // XOR-MAPPED-ADDRESS (IPv4)
        struct in_addr a;
        if (inet_pton(AF_INET, src_ip.c_str(), &a) != 1) return false;
        uint16_t xport = htons(src_port) ^ htons(STUN_MAGIC_COOKIE >> 16);
        uint32_t xaddr = a.s_addr ^ htonl(STUN_MAGIC_COOKIE);
        p[off]   = ATTR_XOR_MAPPED >> 8; p[off+1] = ATTR_XOR_MAPPED & 0xff;
        p[off+2] = 0; p[off+3] = 8;
        p[off+4] = 0; p[off+5] = 0x01;                    // family IPv4
        memcpy(p + off + 6, &xport, 2);
        memcpy(p + off + 8, &xaddr, 4);
        off += 12;

        // MESSAGE-INTEGRITY (key = our ice-pwd)
        uint16_t adj = (uint16_t)(off - 20 + 24);
        p[2] = adj >> 8; p[3] = adj & 0xff;
        uint8_t mac[20]; unsigned int maclen = 20;
        HMAC(EVP_sha1(), local_pwd_.data(), (int)local_pwd_.size(),
             p, off, mac, &maclen);
        p[off] = ATTR_MSG_INTEGRITY >> 8; p[off+1] = ATTR_MSG_INTEGRITY & 0xff;
        p[off+2] = 0; p[off+3] = 20;
        memcpy(p + off + 4, mac, 20);
        off += 24;

        // FINGERPRINT (CRC32 ^ 0x5354554e over everything before it)
        adj = (uint16_t)(off - 20 + 8);
        p[2] = adj >> 8; p[3] = adj & 0xff;
        uint32_t crc = (uint32_t)crc32(0L, p, (uInt)off) ^ 0x5354554eu;
        uint32_t ncrc = htonl(crc);
        p[off] = (uint8_t)(ATTR_FINGERPRINT >> 8);
        p[off+1] = ATTR_FINGERPRINT & 0xff;
        p[off+2] = 0; p[off+3] = 4;
        memcpy(p + off + 4, &ncrc, 4);
        off += 8;

        p[2] = (uint8_t)((off - 20) >> 8); p[3] = (uint8_t)((off - 20) & 0xff);
        *out_len = off;
        return true;
    }

    static std::string random_token(size_t n) {
        static const char cs[] =
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
        std::string s; s.reserve(n);
        for (size_t i = 0; i < n; ++i) s += cs[rand() % (sizeof(cs) - 1)];
        return s;
    }

    std::string local_ufrag_, local_pwd_;
    std::string remote_ufrag_, remote_pwd_;
    bool peer_latched_;
    std::string peer_ip_;
    unsigned short peer_port_;
};

} // namespace sipgw

#endif // __SIPGW_ICE_LITE_AGENT_HPP
