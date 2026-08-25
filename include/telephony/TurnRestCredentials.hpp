/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// TurnRestCredentials.hpp
//
// Requirement #6: TURN server communication. The gateway (ICE-lite, public
// IP) never allocates TURN relays itself — the *browser* does. SIPGW's job
// is to hand the browser time-limited TURN credentials at agent login,
// using coturn's REST API auth scheme (matches turn_use_rest_auth /
// turn_rest_secret in webrtc_config):
//
//   username = "<unix_expiry>:<agent_id>"
//   password = base64( HMAC-SHA1( shared_secret, username ) )
//
// Return these from your agent-console login API along with the ICE server
// list, e.g.:
//   { "iceServers": [
//       { "urls": "stun:turn.worktual.tech:3478" },
//       { "urls": "turn:turn.worktual.tech:3478?transport=udp",
//         "username": "...", "credential": "..." } ] }
//
// Compile: -lssl -lcrypto

#ifndef __SIPGW_TURN_REST_CREDENTIALS_HPP
#define __SIPGW_TURN_REST_CREDENTIALS_HPP

#include <string>
#include <ctime>
#include <cstdio>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <openssl/bio.h>
#include <openssl/buffer.h>

namespace sipgw {

class TurnRestCredentials {
public:
    struct Creds {
        std::string username;
        std::string password;
        time_t      expires_at;
    };

    // ttl_sec: how long the browser may use the relay (e.g. one shift = 8h)
    static Creds generate(const std::string &shared_secret,
                          const std::string &agent_id,
                          unsigned int ttl_sec = 8 * 3600)
    {
        Creds c;
        c.expires_at = time(NULL) + ttl_sec;
        char user[128];
        snprintf(user, sizeof(user), "%ld:%s",
                 (long)c.expires_at, agent_id.c_str());
        c.username = user;

        unsigned char mac[20];
        unsigned int maclen = 20;
        HMAC(EVP_sha1(),
             shared_secret.data(), (int)shared_secret.size(),
             (const unsigned char*)c.username.data(),
             (int)c.username.size(), mac, &maclen);
        c.password = b64(mac, maclen);
        return c;
    }

private:
    static std::string b64(const unsigned char *in, size_t len) {
        BIO *b64f = BIO_new(BIO_f_base64());
        BIO_set_flags(b64f, BIO_FLAGS_BASE64_NO_NL);
        BIO *mem = BIO_new(BIO_s_mem());
        b64f = BIO_push(b64f, mem);
        BIO_write(b64f, in, (int)len);
        BIO_flush(b64f);
        BUF_MEM *bptr = NULL;
        BIO_get_mem_ptr(b64f, &bptr);
        std::string out(bptr->data, bptr->length);
        BIO_free_all(b64f);
        return out;
    }
};

} // namespace sipgw

#endif // __SIPGW_TURN_REST_CREDENTIALS_HPP
