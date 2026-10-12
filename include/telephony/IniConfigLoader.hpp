/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// IniConfigLoader.hpp — load ALL gateway configuration from an INI file.
// Replaces DBConfigLoader / MySQL. Missing required keys => fatal for caller.

#ifndef __SIPGW_INI_CONFIG_LOADER_HPP
#define __SIPGW_INI_CONFIG_LOADER_HPP

#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iostream>
#include <openssl/evp.h>
#include "Config.hpp"

namespace sipgw {

class IniConfigLoader {
public:
    explicit IniConfigLoader(const std::string &path) : path_(path) {}

    const std::string &last_error() const { return error_; }

    bool load_all(const std::string &gw_name_filter, Config &out) {
        error_.clear();
        std::map<std::string, std::map<std::string, std::string> > ini;
        if (!parse_file(path_, ini)) return false;

        if (!load_gateway(ini, gw_name_filter, out)) return false;
        if (!load_providers(ini, out)) return false;
        if (!load_applications(ini, out)) return false;
        if (!load_routes(ini, out)) return false;
        if (!load_accounts(ini, out)) return false;
        load_webrtc(ini, out);   // optional
        return true;
    }

private:
    static std::string trim(const std::string &s) {
        size_t a = 0, b = s.size();
        while (a < b && std::isspace((unsigned char)s[a])) ++a;
        while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
        return s.substr(a, b - a);
    }

    static std::string lower(std::string s) {
        for (size_t i = 0; i < s.size(); ++i)
            s[i] = (char)std::tolower((unsigned char)s[i]);
        return s;
    }

    static bool starts_with(const std::string &s, const std::string &p) {
        return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
    }

    static std::string get(const std::map<std::string, std::string> &sec,
                           const std::string &key,
                           const std::string &def = "") {
        std::map<std::string, std::string>::const_iterator it = sec.find(key);
        return it == sec.end() ? def : it->second;
    }

    static unsigned int getu(const std::map<std::string, std::string> &sec,
                             const std::string &key, unsigned int def) {
        std::string v = get(sec, key);
        if (v.empty()) return def;
        return (unsigned int)strtoul(v.c_str(), NULL, 10);
    }

    static bool getb(const std::map<std::string, std::string> &sec,
                     const std::string &key, bool def) {
        std::string v = lower(get(sec, key));
        if (v.empty()) return def;
        return v == "1" || v == "true" || v == "yes" || v == "on";
    }

    static std::vector<std::string> split_csv(const std::string &s) {
        std::vector<std::string> out;
        std::string cur;
        for (size_t i = 0; i <= s.size(); ++i) {
            if (i == s.size() || s[i] == ',') {
                std::string t = trim(cur);
                if (!t.empty()) out.push_back(t);
                cur.clear();
            } else {
                cur.push_back(s[i]);
            }
        }
        return out;
    }

    static std::string md5_hex(const std::string &in) {
        unsigned char digest[EVP_MAX_MD_SIZE];
        unsigned int dlen = 0;
        EVP_Digest(in.data(), in.size(), digest, &dlen, EVP_md5(), NULL);
        char out[33];
        for (unsigned int i = 0; i < 16 && i < dlen; ++i)
            sprintf(out + i * 2, "%02x", digest[i]);
        out[32] = 0;
        return out;
    }

    bool parse_file(const std::string &path,
                    std::map<std::string, std::map<std::string, std::string> > &ini) {
        std::ifstream in(path.c_str());
        if (!in) {
            error_ = "cannot open INI file: " + path;
            return false;
        }
        std::string section;
        std::string line;
        int lineno = 0;
        while (std::getline(in, line)) {
            ++lineno;
            if (!line.empty() && line[line.size() - 1] == '\r')
                line.erase(line.size() - 1);
            std::string t = trim(line);
            if (t.empty() || t[0] == '#' || t[0] == ';') continue;
            if (t[0] == '[') {
                size_t end = t.find(']');
                if (end == std::string::npos) {
                    error_ = "bad section at line " + itoa_(lineno);
                    return false;
                }
                section = trim(t.substr(1, end - 1));
                continue;
            }
            size_t eq = t.find('=');
            if (eq == std::string::npos) {
                error_ = "bad key=value at line " + itoa_(lineno);
                return false;
            }
            if (section.empty()) {
                error_ = "key outside section at line " + itoa_(lineno);
                return false;
            }
            std::string key = trim(t.substr(0, eq));
            std::string val = trim(t.substr(eq + 1));
            // strip optional quotes
            if (val.size() >= 2 &&
                ((val[0] == '"' && val[val.size()-1] == '"') ||
                 (val[0] == '\'' && val[val.size()-1] == '\'')))
                val = val.substr(1, val.size() - 2);
            ini[section][key] = val;
        }
        return true;
    }

    static std::string itoa_(int v) {
        char b[16]; snprintf(b, sizeof(b), "%d", v); return b;
    }

    bool load_gateway(
        const std::map<std::string, std::map<std::string, std::string> > &ini,
        const std::string &gw_name_filter, Config &out)
    {
        std::map<std::string, std::map<std::string, std::string> >::const_iterator
            it = ini.find("gateway");
        if (it == ini.end()) {
            error_ = "missing [gateway] section";
            return false;
        }
        const std::map<std::string, std::string> &g = it->second;
        out.gw_name = get(g, "gw_name", "sipgw-01");
        if (!gw_name_filter.empty() && out.gw_name != gw_name_filter) {
            error_ = "gateway gw_name '" + out.gw_name +
                     "' does not match requested '" + gw_name_filter + "'";
            return false;
        }
        out.gw_id          = getu(g, "gw_id", 1);
        out.local_sip_ip   = get(g, "local_sip_ip");
        out.local_sip_port = (unsigned short)getu(g, "local_sip_port", 5060);
        out.local_media_ip = get(g, "local_media_ip", out.local_sip_ip);
        out.public_ip      = get(g, "public_ip");
        out.channel_offset = getu(g, "channel_offset", 0);
        out.capacity       = getu(g, "capacity", 100);
        out.sip_gw_type    = (int)getu(g, "sip_gw_type", 5); // legacy default AIRTEL
        out.sip_log              = getb(g, "sip_log", true);
        out.sip_debug            = getb(g, "sip_debug", false);
        out.rtp_record_dir       = get(g, "rtp_record_dir", "/var/lib/sipgw/recordings");
        out.media_dir            = get(g, "media_dir", "/var/lib/sipgw/media");
        out.admin_token          = get(g, "admin_token");
        out.registrar_default_expires = getu(g, "registrar_default_expires", 3600);
        out.registrar_min_expires     = getu(g, "registrar_min_expires", 60);
        out.db_enabled           = getu(g, "db_enabled", 0) != 0;
        out.db_conninfo          = get(g, "db_conninfo");
        out.pbx_refresh_seconds  = getu(g, "pbx_refresh_seconds", 60);
        out.pbx_qualify_seconds  = getu(g, "pbx_qualify_seconds", 30);
        out.pbx_persist_bindings = getu(g, "pbx_persist_bindings", 1) != 0;
        out.rtp_latch_mode       = (int)getu(g, "rtp_latch_mode", 1);
        out.default_application = get(g, "default_application");
        out.default_provider    = get(g, "default_provider");

        if (out.local_sip_ip.empty()) {
            error_ = "[gateway] local_sip_ip is required";
            return false;
        }
        return true;
    }

    static ApplicationPeerConfig parse_application_section(
        const std::string &section_name,
        const std::map<std::string, std::string> &a,
        const std::string &default_name)
    {
        ApplicationPeerConfig ap;
        ap.present = true;
        ap.name = get(a, "name", default_name);
        if (ap.name.empty()) {
            if (starts_with(section_name, "application."))
                ap.name = section_name.substr(12);
            else if (starts_with(section_name, "sbc."))
                ap.name = section_name.substr(4);
            else
                ap.name = "app1";
        }
        ap.host = get(a, "host");
        ap.port = (unsigned short)getu(a, "port", 5060);
        ap.domain = get(a, "domain", ap.host);
        ap.outbound_host = get(a, "outbound_host", ap.host);
        ap.outbound_port =
            (unsigned short)getu(a, "outbound_port", ap.port);
        ap.allowed_ips = split_csv(get(a, "allowed_ips"));
        if (ap.allowed_ips.empty() && !ap.host.empty())
            ap.allowed_ips.push_back(ap.host);
        ap.priority = (int)getu(a, "priority", 100);
        return ap;
    }

    bool load_applications(
        const std::map<std::string, std::map<std::string, std::string> > &ini,
        Config &out)
    {
        out.applications.clear();

        // Named peers: [application.NAME] or [sbc.NAME]
        for (std::map<std::string, std::map<std::string, std::string> >::const_iterator
                 it = ini.begin(); it != ini.end(); ++it) {
            if (!starts_with(it->first, "application.") &&
                !starts_with(it->first, "sbc."))
                continue;
            if (it->first == "application" || it->first == "sbc") continue;
            const std::map<std::string, std::string> &a = it->second;
            if (!getb(a, "enabled", true)) continue;
            ApplicationPeerConfig ap = parse_application_section(
                it->first, a, "");
            if (ap.host.empty()) {
                error_ = "[" + it->first + "] host is required";
                return false;
            }
            out.applications.push_back(ap);
        }

        // Legacy single [application] / [sbc]
        std::map<std::string, std::map<std::string, std::string> >::const_iterator
            single = ini.find("application");
        if (single == ini.end()) single = ini.find("sbc");
        if (single != ini.end() && getb(single->second, "enabled", true)) {
            ApplicationPeerConfig ap = parse_application_section(
                single->first, single->second, "app1");
            if (ap.host.empty()) {
                error_ = "[" + single->first + "] host is required";
                return false;
            }
            // Avoid duplicate if also listed as application.name
            bool exists = false;
            for (size_t i = 0; i < out.applications.size(); ++i)
                if (out.applications[i].name == ap.name) exists = true;
            if (!exists) out.applications.push_back(ap);
        }

        if (out.default_application.empty() && !out.applications.empty())
            out.default_application = out.applications[0].name;
        if (out.default_provider.empty() && !out.providers.empty())
            out.default_provider = out.providers[0].sp_name;
        return true;
    }

    bool load_routes(
        const std::map<std::string, std::map<std::string, std::string> > &ini,
        Config &out)
    {
        out.routes.clear();
        for (std::map<std::string, std::map<std::string, std::string> >::const_iterator
                 it = ini.begin(); it != ini.end(); ++it) {
            if (!starts_with(it->first, "route.")) continue;
            const std::map<std::string, std::string> &r = it->second;
            if (!getb(r, "enabled", true)) continue;

            RouteRule rule;
            rule.name = get(r, "name", it->first.substr(6));
            rule.match = get(r, "match", "*");
            rule.target_kind = lower(get(r, "target_kind", "application"));
            if (rule.target_kind == "app" || rule.target_kind == "sbc")
                rule.target_kind = "application";
            if (rule.target_kind == "sp" || rule.target_kind == "itsp")
                rule.target_kind = "provider";
            rule.target_name = get(r, "target");
            if (rule.target_name.empty())
                rule.target_name = get(r, "target_name");
            rule.priority = (int)getu(r, "priority", 100);
            rule.enabled = true;

            if (rule.target_name.empty()) {
                error_ = "[" + it->first + "] target is required "
                         "(application or provider name)";
                return false;
            }
            if (rule.target_kind != "application" &&
                rule.target_kind != "provider") {
                error_ = "[" + it->first +
                         "] target_kind must be application or provider";
                return false;
            }
            out.routes.push_back(rule);
        }
        return true;
    }

    bool load_providers(
        const std::map<std::string, std::map<std::string, std::string> > &ini,
        Config &out)
    {
        out.providers.clear();
        unsigned int auto_id = 1;
        for (std::map<std::string, std::map<std::string, std::string> >::const_iterator
                 it = ini.begin(); it != ini.end(); ++it) {
            if (!starts_with(it->first, "provider.")) continue;
            const std::map<std::string, std::string> &p = it->second;
            if (!getb(p, "enabled", true)) continue;

            ServiceProviderConfig sp;
            sp.sp_name = get(p, "sp_name", it->first.substr(9));
            sp.sp_id   = getu(p, "sp_id", auto_id++);
            sp.sip_proxy_host      = get(p, "sip_proxy_host");
            sp.sip_proxy_port      = (unsigned short)getu(p, "sip_proxy_port", 5060);
            sp.sip_domain          = get(p, "sip_domain", sp.sip_proxy_host);
            sp.outbound_proxy_host = get(p, "outbound_proxy_host");
            sp.outbound_proxy_port = (unsigned short)getu(p, "outbound_proxy_port", 0);
            sp.register_required   = getb(p, "register_required", true);
            sp.auth_username       = get(p, "auth_username");
            sp.auth_password       = get(p, "auth_password");
            sp.auth_realm          = get(p, "auth_realm", sp.sip_domain);
            sp.register_expires    = getu(p, "register_expires", 3600);
            sp.reregister_interval_min = getu(p, "reregister_interval_min", 10);
            sp.pivot_number        = get(p, "pivot_number");
            sp.rtp_ip              = get(p, "rtp_ip");
            sp.rtp_port_start      = getu(p, "rtp_port_start", 10000);
            sp.rtp_port_end        = getu(p, "rtp_port_end", 20000);
            sp.codec_prefs         = get(p, "codec_prefs", "PCMA,PCMU");
            sp.send_sdp_in_ringing = getb(p, "send_sdp_in_ringing", false);
            sp.health_check_enabled = getb(p, "health_check_enabled", false);
            sp.health_check_interval_sec = getu(p, "health_check_interval_sec", 60);
            sp.register_dids       = split_csv(get(p, "register_dids"));
            sp.profile             = get(p, "profile");
            sp.sip_gw_type         = (int)getu(p, "sip_gw_type", 0);
            if (sp.profile.empty() && sp.sip_gw_type == 0)
                sp.profile = "airtel";

            if (sp.sip_proxy_host.empty()) {
                error_ = "[" + it->first + "] sip_proxy_host is required";
                return false;
            }
            if (out.providers.size() >= 5) {
                error_ = "at most 5 [provider.*] trunks are allowed "
                         "(skip extra section [" + it->first + "])";
                return false;
            }
            out.providers.push_back(sp);
        }
        return true;
    }

    bool load_accounts(
        const std::map<std::string, std::map<std::string, std::string> > &ini,
        Config &out)
    {
        out.accounts.clear();
        unsigned int auto_id = 1;
        for (std::map<std::string, std::map<std::string, std::string> >::const_iterator
                 it = ini.begin(); it != ini.end(); ++it) {
            if (!starts_with(it->first, "account.")) continue;
            const std::map<std::string, std::string> &a = it->second;
            if (!getb(a, "enabled", true)) continue;

            SipAccountConfig acct;
            acct.account_id    = getu(a, "account_id", auto_id++);
            acct.username      = get(a, "username", it->first.substr(8));
            acct.domain        = get(a, "domain");
            acct.realm         = get(a, "realm", acct.domain);
            acct.password      = get(a, "password");
            acct.ha1           = get(a, "ha1");
            acct.max_contacts  = getu(a, "max_contacts", 3);
            acct.webrtc_allowed = getb(a, "webrtc_allowed", true);
            acct.enabled       = true;

            if (acct.domain.empty()) {
                error_ = "[" + it->first + "] domain is required";
                return false;
            }
            if (acct.ha1.empty()) {
                if (acct.password.empty()) {
                    error_ = "[" + it->first + "] password or ha1 is required";
                    return false;
                }
                acct.ha1 = md5_hex(acct.username + ":" + acct.realm + ":" +
                                   acct.password);
            }
            out.accounts.push_back(acct);
        }
        return true;
    }

    void load_webrtc(
        const std::map<std::string, std::map<std::string, std::string> > &ini,
        Config &out)
    {
        std::map<std::string, std::map<std::string, std::string> >::const_iterator
            it = ini.find("webrtc");
        if (it == ini.end()) {
            out.webrtc.present = false;
            return;
        }
        const std::map<std::string, std::string> &w = it->second;
        if (!getb(w, "enabled", true)) {
            out.webrtc.present = false;
            return;
        }
        WebRTCConfig &cfg = out.webrtc;
        cfg.present         = true;
        cfg.ws_listen_ip    = get(w, "ws_listen_ip", "0.0.0.0");
        cfg.media_ip        = get(w, "media_ip");
        cfg.ws_listen_port  = (unsigned short)getu(w, "ws_listen_port", 8089);
        cfg.tls_cert_path   = get(w, "tls_cert_path");
        cfg.tls_key_path    = get(w, "tls_key_path");
        cfg.dtls_cert_path  = get(w, "dtls_cert_path", cfg.tls_cert_path);
        cfg.dtls_key_path   = get(w, "dtls_key_path", cfg.tls_key_path);
        cfg.stun_server     = get(w, "stun_server");
        cfg.turn_server     = get(w, "turn_server");
        cfg.turn_transport  = get(w, "turn_transport", "udp");
        cfg.turn_username   = get(w, "turn_username");
        cfg.turn_password   = get(w, "turn_password");
        cfg.turn_use_rest_auth = getb(w, "turn_use_rest_auth", false);
        cfg.turn_rest_secret= get(w, "turn_rest_secret");
        cfg.ice_lite        = getb(w, "ice_lite", true);
        cfg.rtp_port_start  = getu(w, "rtp_port_start", 20000);
        cfg.rtp_port_end    = getu(w, "rtp_port_end", 30000);
        cfg.opus_enabled    = getb(w, "opus_enabled", true);
        cfg.g722_enabled    = getb(w, "g722_enabled", true);
    }

    std::string path_;
    std::string error_;
};

} // namespace sipgw

#endif // __SIPGW_INI_CONFIG_LOADER_HPP
