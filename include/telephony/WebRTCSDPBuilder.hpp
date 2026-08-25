/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// WebRTCSDPBuilder.hpp
//
// Builds the SDP offer/answer for the browser leg. This is where most
// first-attempt Chrome/Firefox interop failures happen; the attribute set
// below is the minimum Chrome accepts for an audio-only ICE-lite gateway:
// BUNDLE + mid, ice-lite/ufrag/pwd, DTLS fingerprint + setup, rtcp-mux,
// host candidate, Opus 111 + PCMA 8 + PCMU 0 + telephone-event 101.
//
// Your existing SDPWriter/SDPData stays untouched for the carrier leg.

#ifndef __SIPGW_WEBRTC_SDP_BUILDER_HPP
#define __SIPGW_WEBRTC_SDP_BUILDER_HPP

#include <string>
#include <cstdio>
#include <ctime>

namespace sipgw {

class WebRTCSDPBuilder {
public:
    struct Params {
        std::string public_ip;        // gateway public/media IP
        unsigned short rtp_port;      // single mux'd port for RTP+RTCP+STUN+DTLS
        std::string ice_ufrag;        // from IceLiteAgent
        std::string ice_pwd;          // from IceLiteAgent
        std::string dtls_fp_sha256;   // "AA:BB:..." from WebRTCMediaSession
        bool dtls_server;             // true => a=setup:passive (recommended)
        bool offer_opus;              // include PT 111
        bool offer_g722;              // include PT 9
        Params() : rtp_port(0), dtls_server(true), offer_opus(false), offer_g722(false) {}
    };

    static std::string build(const Params &p) {
        char buf[2048];
        std::string sdp;
        sdp.reserve(1600);

        snprintf(buf, sizeof(buf),
            "v=0\r\n"
            "o=- %ld 2 IN IP4 %s\r\n"
            "s=SIPGW\r\n"
            "t=0 0\r\n"
            "a=ice-lite\r\n"
            "a=group:BUNDLE 0\r\n"
            "a=msid-semantic: WMS sipgw\r\n",
            (long)time(NULL), p.public_ip.c_str());
        sdp += buf;

        // m-line: list Opus first when offered so browsers prefer it
        snprintf(buf, sizeof(buf),
            "m=audio %u UDP/TLS/RTP/SAVPF %s%s8 0 101\r\n"
            "c=IN IP4 %s\r\n"
            "a=rtcp:%u IN IP4 %s\r\n",
            p.rtp_port, p.offer_opus ? "111 " : "",
            p.offer_g722 ? "9 " : "",
            p.public_ip.c_str(), p.rtp_port, p.public_ip.c_str());
        sdp += buf;

        snprintf(buf, sizeof(buf),
            "a=ice-ufrag:%s\r\n"
            "a=ice-pwd:%s\r\n"
            "a=fingerprint:sha-256 %s\r\n"
            "a=setup:%s\r\n"
            "a=mid:0\r\n"
            "a=sendrecv\r\n"
            "a=rtcp-mux\r\n",
            p.ice_ufrag.c_str(), p.ice_pwd.c_str(),
            p.dtls_fp_sha256.c_str(),
            p.dtls_server ? "passive" : "actpass");
        sdp += buf;

        if (p.offer_opus)
            sdp += "a=rtpmap:111 opus/48000/2\r\n"
                   "a=fmtp:111 minptime=10;useinbandfec=1;stereo=0\r\n";
        if (p.offer_g722)
            sdp += "a=rtpmap:9 G722/8000\r\n";
        sdp += "a=rtpmap:8 PCMA/8000\r\n"
               "a=rtpmap:0 PCMU/8000\r\n"
               "a=rtpmap:101 telephone-event/8000\r\n"
               "a=fmtp:101 0-16\r\n"
               "a=ptime:20\r\n";

        // Single host candidate (ICE-lite): foundation 1, component 1 (RTP;
        // rtcp-mux means no component 2), priority per RFC 8445 formula.
        snprintf(buf, sizeof(buf),
            "a=candidate:1 1 udp 2130706431 %s %u typ host\r\n"
            "a=end-of-candidates\r\n",
            p.public_ip.c_str(), p.rtp_port);
        sdp += buf;

        return sdp;
    }

    // Tiny helpers to pull what we need from the browser's SDP answer.
    static std::string get_attr(const std::string &sdp,
                                const std::string &attr) {
        std::string key = "a=" + attr + ":";
        size_t p = sdp.find(key);
        if (p == std::string::npos) return "";
        p += key.size();
        size_t e = sdp.find_first_of("\r\n", p);
        return sdp.substr(p, e == std::string::npos ? std::string::npos
                                                    : e - p);
    }
    static bool remote_prefers_opus(const std::string &sdp) {
        size_t m = sdp.find("m=audio");
        if (m == std::string::npos) return false;
        size_t eol = sdp.find("\r\n", m);
        std::string mline = sdp.substr(m, eol - m);
        size_t p111 = mline.find(" 111");
        size_t p8   = mline.find(" 8");
        return p111 != std::string::npos &&
               (p8 == std::string::npos || p111 < p8);
    }
};

} // namespace sipgw

#endif // __SIPGW_WEBRTC_SDP_BUILDER_HPP
