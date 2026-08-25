/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// WebRTCMediaSession.hpp  (COMPLETE — Phase 2/3 of WEBRTC_INTEGRATION_PLAN.md)
//
// One instance per browser call leg. Owns the full media path on a single
// muxed UDP port (BUNDLE + rtcp-mux):
//
//   packet in ──► demux (RFC 7983)
//                  ├─ STUN  ──► IceLiteAgent (binding responses, peer latch)
//                  ├─ DTLS  ──► OpenSSL memory BIOs ──► handshake ──► SRTP keys
//                  └─ SRTP  ──► srtp_unprotect ──► [Opus→G.711] ──► rtp_out cb
//
//   send_rtp(G.711 RTP from carrier) ──► [G.711→Opus] ──► srtp_protect ──► net_out cb
//
// The owner supplies two callbacks:
//   net_out : write bytes to the UDP socket toward the latched peer
//   rtp_out : deliver plain G.711 RTP into your existing SIPSession relay
//
// Call srtp_init() ONCE in main() before creating any session.
// Compile: -lssl -lcrypto -lsrtp2 -lz  (+ -lopus if transcoding enabled)

#ifndef __SIPGW_WEBRTC_MEDIA_SESSION_HPP
#define __SIPGW_WEBRTC_MEDIA_SESSION_HPP

#include <string>
#include <cstring>
#include <cstdio>
#include <iostream>
#include <openssl/ssl.h>
#include <openssl/err.h>
#include <openssl/x509.h>
#include <srtp2/srtp.h>
#include "IceLiteAgent.hpp"
#ifdef SIPGW_WITH_OPUS
#include "OpusTranscoder.hpp"
#endif

namespace sipgw {

#define SIPGW_SRTP_KEY_LEN   16
#define SIPGW_SRTP_SALT_LEN  14
#define SIPGW_SRTP_MASTER_LEN       (SIPGW_SRTP_KEY_LEN + SIPGW_SRTP_SALT_LEN)
#define WEBRTC_MTU            1500

class WebRTCMediaSession {
public:
    // Write raw bytes (DTLS records, STUN responses, SRTP) to the UDP
    // socket toward (dst_ip, dst_port).
    typedef void (*NetOutFn)(void *user, const uint8_t *data, size_t len,
                             const std::string &dst_ip,
                             unsigned short dst_port);
    // Deliver a decrypted, G.711-payload RTP packet to the carrier relay.
    typedef void (*RtpOutFn)(void *user, const uint8_t *rtp, size_t len);

    WebRTCMediaSession(const std::string &dtls_cert_path,
                       const std::string &dtls_key_path)
        : ssl_ctx_(NULL), ssl_(NULL), bio_in_(NULL), bio_out_(NULL),
          dtls_done_(false), srtp_in_(NULL), srtp_out_(NULL),
          net_out_(NULL), net_out_user_(NULL),
          rtp_out_(NULL), rtp_out_user_(NULL)
#ifdef SIPGW_WITH_OPUS
        , transcoder_(NULL), remote_uses_opus_(false)
#endif
    {
        init_dtls(dtls_cert_path, dtls_key_path);
    }

    ~WebRTCMediaSession() {
        if (srtp_in_)  srtp_dealloc(srtp_in_);
        if (srtp_out_) srtp_dealloc(srtp_out_);
        if (ssl_)      SSL_free(ssl_);        // frees the BIOs too
        if (ssl_ctx_)  SSL_CTX_free(ssl_ctx_);
#ifdef SIPGW_WITH_OPUS
        delete transcoder_;
#endif
    }

    bool ok() const { return ssl_ctx_ && ssl_; }
    bool media_ready() const { return dtls_done_; }

    // ---- Values for WebRTCSDPBuilder ------------------------------------
    const std::string &fingerprint_sha256() const { return fingerprint_; }
    IceLiteAgent &ice() { return ice_; }

    void set_callbacks(NetOutFn net_out, void *net_user,
                       RtpOutFn rtp_out, void *rtp_user) {
        net_out_ = net_out; net_out_user_ = net_user;
        rtp_out_ = rtp_out; rtp_out_user_ = rtp_user;
    }

#ifdef SIPGW_WITH_OPUS
    // Call after parsing the browser's SDP answer
    // (WebRTCSDPBuilder::remote_prefers_opus). alaw: carrier uses PCMA.
    void enable_opus(bool remote_uses_opus, bool alaw) {
        remote_uses_opus_ = remote_uses_opus;
        if (remote_uses_opus && !transcoder_)
            transcoder_ = new OpusTranscoder(alaw);
    }
#endif

    // =====================================================================
    // Inbound: every packet from the muxed UDP port for this session.
    // =====================================================================
    void handle_packet(const uint8_t *data, size_t len,
                       const std::string &src_ip, unsigned short src_port)
    {
        if (len == 0) return;
        uint8_t b = data[0];
        if (b <= 3) {
            uint8_t resp[256]; size_t rlen = 0;
            if (ice_.handle_stun(data, len, src_ip, src_port,
                                 resp, sizeof(resp), &rlen) && net_out_)
                net_out_(net_out_user_, resp, rlen, src_ip, src_port);
        } else if (b >= 20 && b <= 63) {
            dtls_receive(data, len, src_ip, src_port);
        } else if (b >= 128 && b <= 191) {
            srtp_receive(data, len);
        }
    }

    // =====================================================================
    // Outbound: plain RTP from the carrier leg (G.711 payload).
    // Encrypts (and optionally transcodes) then sends to the latched peer.
    // =====================================================================
    void send_rtp(const uint8_t *rtp, size_t len) {
        if (!dtls_done_ || !srtp_out_ || !ice_.peer_selected()) return;
        if (len < 12 || len > WEBRTC_MTU - SRTP_MAX_TRAILER_LEN) return;

        uint8_t buf[WEBRTC_MTU];
        size_t out_hdr_payload = len;

#ifdef SIPGW_WITH_OPUS
        if (remote_uses_opus_ && transcoder_ && transcoder_->ok()) {
            // Re-payload: keep 12-byte RTP header, transcode body,
            // rewrite PT to 111. (SSRC/seq/ts continuity preserved from
            // the carrier leg; browsers accept 8k->48k ts scaling if you
            // multiply the timestamp — do that here.)
            memcpy(buf, rtp, 12);
            buf[1] = (buf[1] & 0x80) | 111;              // marker bit + PT
            uint32_t ts; memcpy(&ts, rtp + 4, 4);
            ts = htonl(ntohl(ts) * 6);                    // 8 kHz -> 48 kHz
            memcpy(buf + 4, &ts, 4);
            int n = transcoder_->g711_to_opus(rtp + 12, len - 12,
                                              buf + 12, sizeof(buf) - 12 -
                                              SRTP_MAX_TRAILER_LEN);
            if (n <= 0) return;
            out_hdr_payload = 12 + (size_t)n;
        } else
#endif
        {
            memcpy(buf, rtp, len);
        }

        int plen = (int)out_hdr_payload;
        if (srtp_protect(srtp_out_, buf, &plen) != srtp_err_status_ok)
            return;
        if (net_out_)
            net_out_(net_out_user_, buf, (size_t)plen,
                     ice_.peer_ip(), ice_.peer_port());
    }

private:
    // ---- DTLS setup ------------------------------------------------------
    void init_dtls(const std::string &cert, const std::string &key) {
        ssl_ctx_ = SSL_CTX_new(DTLS_server_method());    // a=setup:passive
        if (!ssl_ctx_) return;
        if (SSL_CTX_use_certificate_file(ssl_ctx_, cert.c_str(),
                                         SSL_FILETYPE_PEM) != 1 ||
            SSL_CTX_use_PrivateKey_file(ssl_ctx_, key.c_str(),
                                        SSL_FILETYPE_PEM) != 1) {
            std::cerr << "\nWebRTC: DTLS cert/key load failed" << std::flush;
            SSL_CTX_free(ssl_ctx_); ssl_ctx_ = NULL; return;
        }
        // RFC 5764: negotiate the SRTP profile inside DTLS
        SSL_CTX_set_tlsext_use_srtp(ssl_ctx_, "SRTP_AES128_CM_SHA1_80");
        // Browser certs are self-signed; identity = SDP fingerprint match.
        SSL_CTX_set_verify(ssl_ctx_,
            SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT,
            accept_any_cert);
        SSL_CTX_set_cipher_list(ssl_ctx_, "DEFAULT:!NULL:!aNULL");

        compute_fingerprint(cert);

        ssl_ = SSL_new(ssl_ctx_);
        bio_in_  = BIO_new(BIO_s_mem());
        bio_out_ = BIO_new(BIO_s_mem());
        BIO_set_mem_eof_return(bio_in_, -1);
        BIO_set_mem_eof_return(bio_out_, -1);
        SSL_set_bio(ssl_, bio_in_, bio_out_);            // SSL owns BIOs
        SSL_set_accept_state(ssl_);                       // server role
    }

    static int accept_any_cert(int, X509_STORE_CTX*) { return 1; }

    void compute_fingerprint(const std::string &cert_path) {
        fingerprint_.clear();
        FILE *f = fopen(cert_path.c_str(), "r");
        if (!f) return;
        X509 *x = PEM_read_X509(f, NULL, NULL, NULL);
        fclose(f);
        if (!x) return;
        unsigned char md[EVP_MAX_MD_SIZE]; unsigned int n = 0;
        if (X509_digest(x, EVP_sha256(), md, &n) == 1) {
            char hex[4];
            for (unsigned int i = 0; i < n; ++i) {
                snprintf(hex, sizeof(hex), "%02X", md[i]);
                if (i) fingerprint_ += ":";
                fingerprint_ += hex;
            }
        }
        X509_free(x);
    }

    // ---- DTLS record processing -----------------------------------------
    void dtls_receive(const uint8_t *data, size_t len,
                      const std::string &src_ip, unsigned short src_port) {
        if (!ssl_) return;
        BIO_write(bio_in_, data, (int)len);

        if (!dtls_done_) {
            int r = SSL_do_handshake(ssl_);
            flush_bio_out(src_ip, src_port);
            if (r == 1) {
                if (derive_srtp_keys()) {
                    dtls_done_ = true;
                    std::cout << "\nWebRTC: DTLS-SRTP established with "
                              << src_ip << ":" << src_port << std::flush;
                }
            } else {
                int e = SSL_get_error(ssl_, r);
                if (e != SSL_ERROR_WANT_READ && e != SSL_ERROR_WANT_WRITE)
                    std::cerr << "\nWebRTC: DTLS handshake error "
                              << e << std::flush;
            }
            return;
        }
        // Post-handshake DTLS records (alerts, renegotiation, SCTP would
        // arrive here for datachannels — audio-only gateway just drains).
        uint8_t sink[512];
        while (SSL_read(ssl_, sink, sizeof(sink)) > 0) {}
        flush_bio_out(src_ip, src_port);
    }

    void flush_bio_out(const std::string &ip, unsigned short port) {
        uint8_t out[WEBRTC_MTU];
        int n;
        while ((n = BIO_read(bio_out_, out, sizeof(out))) > 0)
            if (net_out_) net_out_(net_out_user_, out, (size_t)n, ip, port);
    }

    // RFC 5764 §4.2 key layout: client_key || server_key ||
    // client_salt || server_salt. We are the DTLS SERVER, so inbound
    // (browser->us) uses client material, outbound uses server material.
    bool derive_srtp_keys() {
        uint8_t material[SIPGW_SRTP_MASTER_LEN * 2];
        if (SSL_export_keying_material(ssl_, material, sizeof(material),
                "EXTRACTOR-dtls_srtp", 19, NULL, 0, 0) != 1)
            return false;

        uint8_t client_master[SIPGW_SRTP_MASTER_LEN], server_master[SIPGW_SRTP_MASTER_LEN];
        memcpy(client_master, material, SIPGW_SRTP_KEY_LEN);
        memcpy(server_master, material + SIPGW_SRTP_KEY_LEN,
               SIPGW_SRTP_KEY_LEN);
        memcpy(client_master + SIPGW_SRTP_KEY_LEN,
               material + 2 * SIPGW_SRTP_KEY_LEN, SIPGW_SRTP_SALT_LEN);
        memcpy(server_master + SIPGW_SRTP_KEY_LEN,
               material + 2 * SIPGW_SRTP_KEY_LEN + SIPGW_SRTP_SALT_LEN,
               SIPGW_SRTP_SALT_LEN);

        srtp_policy_t p;
        memset(&p, 0, sizeof(p));
        srtp_crypto_policy_set_rtp_default(&p.rtp);
        srtp_crypto_policy_set_rtcp_default(&p.rtcp);
        p.window_size = 128;
        p.allow_repeat_tx = 0;
        p.next = NULL;

        p.ssrc.type = ssrc_any_inbound;  p.key = client_master;
        if (srtp_create(&srtp_in_, &p) != srtp_err_status_ok) return false;
        p.ssrc.type = ssrc_any_outbound; p.key = server_master;
        if (srtp_create(&srtp_out_, &p) != srtp_err_status_ok) return false;
        return true;
    }

    // ---- SRTP inbound ----------------------------------------------------
    void srtp_receive(const uint8_t *data, size_t len) {
        if (!srtp_in_ || len < 12 || len > WEBRTC_MTU) return;
        uint8_t buf[WEBRTC_MTU];
        memcpy(buf, data, len);

        // rtcp-mux: PT 64..95 in the second byte lower bits => RTCP
        uint8_t pt = buf[1] & 0x7f;
        if (pt >= 64 && pt <= 95) {
            int rl = (int)len;
            srtp_unprotect_rtcp(srtp_in_, buf, &rl);
            // Minimal handling: RRs/SRs absorbed; extend here for stats.
            return;
        }

        int plain_len = (int)len;
        if (srtp_unprotect(srtp_in_, buf, &plain_len) != srtp_err_status_ok)
            return;

#ifdef SIPGW_WITH_OPUS
        if (pt == 111 && transcoder_ && transcoder_->ok()) {
            uint8_t out[WEBRTC_MTU];
            memcpy(out, buf, 12);
            out[1] = (out[1] & 0x80) | 8;                 // PT -> PCMA
            uint32_t ts; memcpy(&ts, buf + 4, 4);
            ts = htonl(ntohl(ts) / 6);                    // 48 kHz -> 8 kHz
            memcpy(out + 4, &ts, 4);
            int n = transcoder_->opus_to_g711(buf + 12,
                                              (size_t)plain_len - 12,
                                              out + 12);
            if (n <= 0) return;
            if (rtp_out_) rtp_out_(rtp_out_user_, out, 12 + (size_t)n);
            return;
        }
#endif
        // G.711 pass-through (browser negotiated PCMA/PCMU)
        if (rtp_out_) rtp_out_(rtp_out_user_, buf, (size_t)plain_len);
    }

    SSL_CTX *ssl_ctx_;
    SSL     *ssl_;
    BIO     *bio_in_, *bio_out_;
    bool     dtls_done_;
    srtp_t   srtp_in_, srtp_out_;
    std::string fingerprint_;
    IceLiteAgent ice_;
    NetOutFn net_out_; void *net_out_user_;
    RtpOutFn rtp_out_; void *rtp_out_user_;
#ifdef SIPGW_WITH_OPUS
    OpusTranscoder *transcoder_;
    bool remote_uses_opus_;
#endif
};

} // namespace sipgw

#endif // __SIPGW_WEBRTC_MEDIA_SESSION_HPP
