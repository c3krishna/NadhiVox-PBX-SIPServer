/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// Registrar.hpp — in-memory SIP registrar (no database).
// Accounts loaded from INI via Config; contact bindings live in process memory.

#ifndef __SIPGW_REGISTRAR_HPP
#define __SIPGW_REGISTRAR_HPP

#include <string>
#include <map>
#include <vector>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cctype>
#include <iterator>
#include <iostream>
#include <sstream>
#include <openssl/evp.h>
#include <boost/function.hpp>
#include <telephony/SIPURI.hpp>
#include <telephony/SIPRequest.hpp>
#include <telephony/Config.hpp>
#include <telephony/PbxStore.hpp>

namespace sipgw {

inline std::string md5_hex(const std::string &in) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int dlen = 0;
    EVP_Digest(in.data(), in.size(), digest, &dlen, EVP_md5(), NULL);
    char out[33];
    for (unsigned int i = 0; i < 16 && i < dlen; ++i)
        sprintf(out + i * 2, "%02x", digest[i]);
    out[32] = 0;
    return out;
}

inline std::string auth_param(const std::string &hdr, const std::string &key) {
    // Match the key only at a parameter boundary. A bare find() of
    // "nonce=" also matches inside "cnonce=", so an endpoint that orders
    // cnonce before nonce would have its nonce parsed as the cnonce and
    // fail digest auth. RFC 7616 places no ordering constraint on these
    // parameters, so ordering must not change the outcome.
    std::string needle = key + "=";
    size_t p = std::string::npos;
    for (size_t at = hdr.find(needle); at != std::string::npos;
         at = hdr.find(needle, at + 1)) {
        if (at == 0) { p = at; break; }
        char prev = hdr[at - 1];
        if (prev == ',' || prev == ' ' || prev == '\t' ||
            prev == ';' || prev == '"') {
            p = at;
            break;
        }
    }
    if (p == std::string::npos) return "";
    p += key.size() + 1;
    if (p < hdr.size() && hdr[p] == '"') {
        size_t e = hdr.find('"', p + 1);
        if (e == std::string::npos) return "";
        return hdr.substr(p + 1, e - p - 1);
    }
    size_t e = hdr.find_first_of(", \r\n", p);
    return hdr.substr(p, e == std::string::npos ? std::string::npos : e - p);
}

inline std::string raw_header_value(const std::string &raw, const char *name) {
    std::string lname(name);
    for (size_t i = 0; i < lname.size(); ++i)
        lname[i] = (char)tolower(lname[i]);
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t eol = raw.find("\r\n", pos);
        if (eol == std::string::npos) eol = raw.size();
        size_t colon = raw.find(':', pos);
        if (colon != std::string::npos && colon < eol) {
            std::string h = raw.substr(pos, colon - pos);
            for (size_t i = 0; i < h.size(); ++i)
                h[i] = (char)tolower(h[i]);
            while (!h.empty() && (h[h.size()-1] == ' ' || h[h.size()-1] == '\t'))
                h.erase(h.size() - 1);
            if (h == lname) {
                size_t v = colon + 1;
                while (v < eol && (raw[v] == ' ' || raw[v] == '\t')) ++v;
                return raw.substr(v, eol - v);
            }
        }
        if (raw.compare(eol, 4, "\r\n\r\n") == 0) break;
        pos = eol + 2;
    }
    return "";
}

class Registrar {
public:
    struct Account {
        unsigned int account_id;
        std::string  username;
        std::string  domain;
        std::string  realm;
        std::string  ha1;
        bool         enabled;
        unsigned int max_contacts;
        bool         webrtc_allowed;
    };

    struct Binding {
        std::string contact_uri;
        std::string transport;
        std::string source_ip;
        unsigned short source_port;
        std::string call_id;
        unsigned int cseq;
        time_t      expires_at;
        std::string user_agent;
    };

    struct RegisterResult {
        int         code;
        std::string response;
    };

    Registrar(unsigned int default_expires = 3600,
              unsigned int min_expires = 60)
        : default_expires_(default_expires), min_expires_(min_expires)
    {
        srand((unsigned)time(NULL) ^ (unsigned)(size_t)this);
    }

    bool load_accounts(const std::vector<SipAccountConfig> &cfg_accounts) {
        accounts_.clear();
        for (size_t i = 0; i < cfg_accounts.size(); ++i) {
            const SipAccountConfig &c = cfg_accounts[i];
            if (!c.enabled) continue;
            Account a;
            a.account_id     = c.account_id;
            a.username       = c.username;
            a.domain         = c.domain;
            a.realm          = c.realm.empty() ? c.domain : c.realm;
            a.ha1            = c.ha1;
            a.enabled        = true;
            a.max_contacts   = c.max_contacts ? c.max_contacts : 3;
            a.webrtc_allowed = c.webrtc_allowed;
            if (a.ha1.empty() && !c.password.empty())
                a.ha1 = md5_hex(a.username + ":" + a.realm + ":" + c.password);
            accounts_[a.username + "@" + a.domain] = a;
        }
        std::cout << "\nRegistrar: loaded " << accounts_.size()
                  << " accounts (INI)" << std::flush;
        return true;
    }

    // -----------------------------------------------------------------
    // SIPGW-PBX: load accounts from the PostgreSQL-backed PbxStore.
    // Additive -- load_accounts(INI) above is untouched, so db_enabled=0
    // keeps the previous behaviour exactly.
    // -----------------------------------------------------------------
    bool load_extensions(const std::vector<PbxExtension> &exts) {
        accounts_.clear();
        for (size_t i = 0; i < exts.size(); ++i) {
            const PbxExtension &e = exts[i];
            if (!e.enabled) continue;
            Account a;
            a.account_id     = (unsigned int)e.extension_id;
            a.username       = e.extension;
            a.domain         = e.sip_domain;
            a.realm          = e.realm.empty() ? e.sip_domain : e.realm;
            a.ha1            = e.ha1;
            a.enabled        = true;
            a.max_contacts   = e.max_contacts ? e.max_contacts : 3;
            a.webrtc_allowed = e.webrtc_allowed;
            accounts_[a.username + "@" + a.domain] = a;
        }
        std::cout << "\nRegistrar: loaded " << accounts_.size()
                  << " extensions (DB)" << std::flush;
        return true;
    }

    // Fired whenever a binding is created, refreshed or removed, so the
    // caller can persist it asynchronously. Never called from inside a
    // database callback, so it cannot re-enter the query queue.
    typedef boost::function<void(const std::string &aor,
                                 const Binding &b,
                                 bool removed)> BindingChangeHandler;
    void set_binding_change_handler(const BindingChangeHandler &h) {
        on_binding_change_ = h;
    }

    // Re-seed a binding read back from pbx_binding at startup, so a process
    // restart does not silently deregister every phone until each one
    // happens to re-REGISTER.
    void restore_binding(const std::string &aor, const Binding &b) {
        if (b.expires_at <= time(NULL)) return;
        bindings_.insert(std::make_pair(aor, b));
    }

    size_t binding_count() const { return bindings_.size(); }

    // A browser's WebSocket closed (tab closed, signed out, network gone): its binding goes now instead of at expiry,
    // so the extension shows offline at once. The socket is identified by its source address.
    size_t remove_bindings_from(const std::string &aor, const std::string &ip, unsigned short port) {
        size_t n = 0;
        std::pair<BindingMap::iterator, BindingMap::iterator> range = bindings_.equal_range(aor);
        for (BindingMap::iterator it = range.first; it != range.second;) {
            if ((it->second.transport == "WSS" || it->second.transport == "WS") &&
                it->second.source_ip == ip && it->second.source_port == port) {
                Binding gone = it->second;
                bindings_.erase(it++);
                ++n;
                if (on_binding_change_) on_binding_change_(aor, gone, true);
            } else {
                ++it;
            }
        }
        return n;
    }

    RegisterResult process_register(
        const telephony::SIPRequest &req,
        const std::string &raw_authorization,
        const std::string &raw_contact,
        const std::string &raw_expires,
        const std::string &raw_user_agent,
        const std::string &source_ip,
        unsigned short source_port,
        const std::string &transport)
    {
        RegisterResult r;
        std::string user   = to_string(req.tagged_to.uri.user);
        std::string domain = to_string(req.tagged_to.uri.host);
        std::string aor    = user + "@" + domain;

        std::map<std::string, Account>::iterator ai = accounts_.find(aor);
        // Phones often put the gateway IP in the To-URI (sip:1001@192.168.x.x)
        // while the account is stored as 1001@sip_domain. Accept a unique
        // username match and persist the binding under the canonical AoR so
        // later INVITEs still find the contact.
        if (ai == accounts_.end() && !user.empty()) {
            std::map<std::string, Account>::iterator found = accounts_.end();
            for (std::map<std::string, Account>::iterator it = accounts_.begin();
                 it != accounts_.end(); ++it) {
                if (it->second.username != user) continue;
                if (found != accounts_.end()) {
                    found = accounts_.end();
                    break;
                }
                found = it;
            }
            ai = found;
        }
        if (ai == accounts_.end()) {
            r.code = 403;
            r.response = build_response(req, 403, "Forbidden", "", 0);
            return r;
        }
        Account &acct = ai->second;
        aor = acct.username + "@" + acct.domain;

        if ((transport == "WS" || transport == "WSS") && !acct.webrtc_allowed) {
            r.code = 403;
            r.response = build_response(req, 403, "WebRTC Not Allowed", "", 0);
            return r;
        }

        if (raw_authorization.empty()) {
            r.code = 401;
            r.response = build_challenge(req, acct.realm);
            return r;
        }
        if (!verify_digest(raw_authorization, acct, req)) {
            r.code = 401;
            r.response = build_challenge(req, acct.realm);
            return r;
        }

        unsigned int expires = default_expires_;
        if (!raw_expires.empty())
            expires = (unsigned)strtoul(raw_expires.c_str(), NULL, 10);
        std::string cexp = auth_param(raw_contact, "expires");
        if (!cexp.empty())
            expires = (unsigned)strtoul(cexp.c_str(), NULL, 10);

        if (expires > 0 && expires < min_expires_) {
            char hdr[64];
            snprintf(hdr, sizeof(hdr), "Min-Expires: %u\r\n", min_expires_);
            r.code = 423;
            r.response = build_response(req, 423, "Interval Too Brief", hdr, 0);
            return r;
        }

        std::string call_id = to_string(req.call_id);

        if (raw_contact == "*" || expires == 0) {
            if (on_binding_change_) {
                Binding gone;
                gone.contact_uri = extract_contact_uri(raw_contact);
                gone.source_ip = source_ip;
                gone.source_port = source_port;
                on_binding_change_(aor, gone, true);
            }
            remove_bindings(aor);
            r.code = 200;
            r.response = build_response(req, 200, "OK", "", 0);
            return r;
        }

        Binding b;
        b.contact_uri = extract_contact_uri(raw_contact);
        b.transport   = transport;
        b.source_ip   = source_ip;
        b.source_port = source_port;
        b.call_id     = call_id;
        b.cseq        = req.cseq_value;
        b.expires_at  = time(NULL) + expires;
        b.user_agent  = raw_user_agent;
        upsert_binding(acct, aor, b);
        if (on_binding_change_) on_binding_change_(aor, b, false);

        char extra[768];
        snprintf(extra, sizeof(extra),
                 "Contact: %s;expires=%u\r\nDate: %s\r\n"
                 "Allow-Events: message-summary\r\n",
                 raw_contact.c_str(), expires, http_date().c_str());
        r.code = 200;
        r.response = build_response(req, 200, "OK", extra, 0);
        return r;
    }

    std::vector<Binding> lookup(const std::string &aor) {
        std::vector<Binding> out;
        time_t now = time(NULL);
        std::pair<BindingMap::iterator, BindingMap::iterator> range =
            bindings_.equal_range(aor);
        for (BindingMap::iterator it = range.first; it != range.second; ++it)
            if (it->second.expires_at > now)
                out.push_back(it->second);
        return out;
    }

    void expire_bindings() {
        time_t now = time(NULL);
        for (BindingMap::iterator it = bindings_.begin();
             it != bindings_.end(); ) {
            if (it->second.expires_at <= now) {
                if (on_binding_change_)
                    on_binding_change_(it->first, it->second, true);
                bindings_.erase(it++);
            }
            else ++it;
        }
    }

private:
    typedef std::multimap<std::string, Binding> BindingMap;

    bool verify_digest(const std::string &auth, const Account &acct,
                       const telephony::SIPRequest & /*req*/)
    {
        std::string username = auth_param(auth, "username");
        std::string realm    = auth_param(auth, "realm");
        std::string nonce    = auth_param(auth, "nonce");
        std::string uri      = auth_param(auth, "uri");
        std::string response = auth_param(auth, "response");
        std::string qop      = auth_param(auth, "qop");
        std::string nc       = auth_param(auth, "nc");
        std::string cnonce   = auth_param(auth, "cnonce");

        if (username != acct.username || realm != acct.realm) return false;
        if (!nonce_valid(nonce)) return false;

        std::string ha1 = acct.ha1;
        std::string ha2 = md5_hex("REGISTER:" + uri);
        std::string expected;
        if (qop == "auth")
            expected = md5_hex(ha1 + ":" + nonce + ":" + nc + ":" +
                               cnonce + ":auth:" + ha2);
        else
            expected = md5_hex(ha1 + ":" + nonce + ":" + ha2);

        return !response.empty() && response == expected;
    }

    std::string make_nonce() {
        char ts[24]; snprintf(ts, sizeof(ts), "%ld", (long)time(NULL));
        return md5_hex(nonce_secret() + ":" + ts) + "." + ts;
    }
    bool nonce_valid(const std::string &nonce, int max_age_sec = 300) {
        size_t dot = nonce.rfind('.');
        if (dot == std::string::npos) return false;
        std::string ts = nonce.substr(dot + 1);
        long t = strtol(ts.c_str(), NULL, 10);
        if (t == 0 || (time(NULL) - t) > max_age_sec) return false;
        return nonce.substr(0, dot) == md5_hex(nonce_secret() + ":" + ts);
    }
    static const std::string &nonce_secret() {
        static std::string s = md5_hex("sipgw-nonce-seed" +
            std::string(1, (char)('A' + rand() % 26)) +
            std::string(1, (char)('A' + rand() % 26)));
        return s;
    }

    void upsert_binding(const Account &acct, const std::string &aor,
                        const Binding &b)
    {
        std::pair<BindingMap::iterator, BindingMap::iterator> range =
            bindings_.equal_range(aor);
        for (BindingMap::iterator it = range.first; it != range.second; ++it) {
            if (it->second.contact_uri == b.contact_uri) {
                it->second = b;
                return;
            }
        }
        size_t count = (size_t)std::distance(range.first, range.second);
        if (count >= acct.max_contacts && range.first != range.second)
            bindings_.erase(range.first);
        bindings_.insert(std::make_pair(aor, b));
    }

    void remove_bindings(const std::string &aor) {
        bindings_.erase(aor);
    }


    std::string build_challenge(const telephony::SIPRequest &req,
                                const std::string &realm) {
        char extra[512];
        snprintf(extra, sizeof(extra),
            "WWW-Authenticate: Digest realm=\"%s\", nonce=\"%s\", "
            "algorithm=MD5, qop=\"auth\"\r\n",
            realm.c_str(), make_nonce().c_str());
        return build_response(req, 401, "Unauthorized", extra, 0);
    }

    std::string build_response(const telephony::SIPRequest &req,
                               int code, const char *reason,
                               const std::string &extra_headers,
                               unsigned int content_length)
    {
        std::string resp;
        resp.reserve(1024);
        char line[300];
        snprintf(line, sizeof(line), "SIP/2.0 %d %s\r\n", code, reason);
        resp += line;
        for (uint32_t i = 0; i < req.via_count; ++i)
            resp += "Via: " + to_string(req.via[i]) + "\r\n";
        resp += "From: " + tagged_uri_string(req.tagged_from) + "\r\n";
        resp += "To: "   + tagged_uri_string(req.tagged_to)
              + (req.tagged_to.tag.begin() == req.tagged_to.tag.end()
                    ? ";tag=" + make_to_tag() : "") + "\r\n";
        resp += "Call-ID: " + to_string(req.call_id) + "\r\n";
        resp += "CSeq: " + to_string(req.cseq) + "\r\n";
        resp += extra_headers;
        snprintf(line, sizeof(line), "Content-Length: %u\r\n\r\n",
                 content_length);
        resp += line;
        return resp;
    }

    static std::string to_string(const util::ByteRange &br) {
        return std::string((const char*)br.begin(), (const char*)br.end());
    }
    static std::string tagged_uri_string(const telephony::SIPTaggedURI &t) {
        std::ostringstream os;
        os << "<";
        t.uri.write_without_display_name(os);
        os << ">";
        if (t.tag.begin() != t.tag.end())
            os << ";tag=" << to_string(t.tag);
        return os.str();
    }
    static std::string extract_contact_uri(const std::string &contact) {
        size_t a = contact.find('<');
        size_t b = contact.find('>');
        if (a != std::string::npos && b != std::string::npos && b > a)
            return contact.substr(a + 1, b - a - 1);
        size_t sc = contact.find(';');
        return sc == std::string::npos ? contact : contact.substr(0, sc);
    }
    static std::string make_to_tag() {
        char b[16]; snprintf(b, sizeof(b), "%08x", (unsigned)rand());
        return b;
    }
    static std::string http_date() {
        char buf[64]; time_t now = time(NULL);
        struct tm g;
#if defined(_WIN32)
        gmtime_s(&g, &now);
#else
        gmtime_r(&now, &g);
#endif
        strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", &g);
        return buf;
    }

    BindingChangeHandler on_binding_change_;
    unsigned int default_expires_, min_expires_;
    std::map<std::string, Account> accounts_;
    BindingMap bindings_;
};

} // namespace sipgw

#endif // __SIPGW_REGISTRAR_HPP
