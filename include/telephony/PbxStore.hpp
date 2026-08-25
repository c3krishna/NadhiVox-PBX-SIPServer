/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// PbxStore.hpp -- read-through cache of subscriber config (extensions, DIDs).
//
// Loaded once at startup with a blocking query, then refreshed on a timer
// using the async path. The call path only ever touches the in-memory maps,
// so a slow or briefly-unavailable database can never stall SIP or RTP.
//
// Refresh is atomic by swap: a failed refresh leaves the previous snapshot
// intact rather than emptying the PBX. That matters -- a transient DB blip
// must not deregister every phone on the system.

#ifndef __SIPGW_PBX_STORE_HPP
#define __SIPGW_PBX_STORE_HPP

#include <string>
#include <map>
#include <vector>
#include <iostream>
#include <cstdio>
#include <openssl/evp.h>
#include <boost/bind.hpp>
#include <telephony/PgDatabase.hpp>
#include <telephony/Config.hpp>

namespace sipgw {

// Local MD5 helper (Registrar.hpp has its own; this header must be
// includable on its own).
inline std::string pbx_md5_hex(const std::string &in) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int dlen = 0;
    EVP_Digest(in.data(), in.size(), digest, &dlen, EVP_md5(), NULL);
    char out[33];
    for (unsigned int i = 0; i < 16 && i < dlen; ++i)
        sprintf(out + i * 2, "%02x", digest[i]);
    out[32] = 0;
    return out;
}

struct PbxExtension {
    long         extension_id;
    int          tenant_id;
    std::string  extension;
    std::string  sip_domain;
    std::string  display_name;
    std::string  realm;
    std::string  ha1;
    bool         enabled;
    unsigned int max_contacts;
    bool         webrtc_allowed;
    bool         nat_use_source_addr;
    int          qualify_seconds;
    int          no_answer_seconds;
    std::string  outbound_cli;
    int          call_limit;
    // Phase 2 fields -- populated from DB, not yet acted on.
    bool         dnd;
    std::string  cf_unconditional;
    std::string  cf_busy;
    std::string  cf_no_answer;
    std::string  cf_unreachable;
    bool         vm_enabled;
    bool         record_calls;
    std::string  agent_label;

    PbxExtension()
        : extension_id(0), tenant_id(0), enabled(false), max_contacts(3),
          webrtc_allowed(false), nat_use_source_addr(true),
          qualify_seconds(30), no_answer_seconds(20), call_limit(2),
          dnd(false), vm_enabled(false), record_calls(false) {}

    std::string aor() const { return extension + "@" + sip_domain; }
};

struct PbxDid {
    long        did_id;
    int         tenant_id;
    std::string did;
    std::string destination_type;   // extension|application|provider|voicemail|voicebot
    std::string destination;
    std::string match_from;
    std::string match_to;
    bool        enabled;

    PbxDid() : did_id(0), tenant_id(0), enabled(false) {}
};

struct PbxTenant {
    int         tenant_id;
    std::string tenant_name;
    std::string sip_domain;
    int         max_agents;
    int         max_trunks;
    bool        enabled;
    PbxTenant() : tenant_id(0), max_agents(50), max_trunks(5), enabled(true) {}
};

struct PbxVoicebot {
    long        bot_id;
    int         tenant_id;
    std::string name;
    std::string stt_url, tts_url, llm_url;
    std::string match_from, match_to;
    bool        enabled;
    PbxVoicebot() : bot_id(0), tenant_id(0), enabled(false) {}
};

struct PbxGwSettings {
    bool sip_log, sip_debug;
    std::string rtp_record_dir, media_dir, admin_token;
    PbxGwSettings() : sip_log(true), sip_debug(false),
        rtp_record_dir("/var/lib/sipgw/recordings"),
        media_dir("/var/lib/sipgw/media") {}
};

class PbxStore {
public:
    PbxStore() : loaded_(false) {}

    // ------------------------------------------------------------------
    // Blocking initial load. Startup only.
    // ------------------------------------------------------------------
    bool load(PgDatabase &db, std::string &err) {
        PgResult ext = db.exec_sync(extension_sql());
        if (!ext.ok()) { err = "pbx_extension: " + ext.error(); return false; }
        PgResult did = db.exec_sync(did_sql());
        if (!did.ok()) { err = "pbx_did: " + did.error(); return false; }
        PgResult ten = db.exec_sync(tenant_sql());
        PgResult bot = db.exec_sync(bot_sql());
        PgResult set = db.exec_sync(settings_sql());
        PgResult trk = db.exec_sync(trunk_sql());

        std::map<std::string, PbxExtension> by_aor;
        std::map<std::string, PbxExtension> by_ext;
        std::map<std::string, PbxExtension> by_ext_tenant;
        std::map<std::string, PbxDid>       by_did;
        build(ext, did, by_aor, by_ext, by_ext_tenant, by_did);
        by_aor_.swap(by_aor);
        by_ext_.swap(by_ext);
        by_ext_tenant_.swap(by_ext_tenant);
        by_did_.swap(by_did);
        load_tenants(ten);
        load_bots(bot);
        load_settings(set);
        load_trunks(trk);
        loaded_ = true;
        return true;
    }

    // ------------------------------------------------------------------
    // Non-blocking refresh. Safe to call on a timer while calls are up.
    // Two chained async queries; the swap happens only if both succeed.
    // ------------------------------------------------------------------
    void refresh(PgDatabase &db) {
        db.exec_async(extension_sql(),
                      boost::bind(&PbxStore::on_extensions, this,
                                  boost::ref(db), _1));
    }

    bool loaded() const { return loaded_; }
    size_t extension_count() const { return by_aor_.size(); }
    size_t did_count() const { return by_did_.size(); }
    size_t tenant_count() const { return tenants_.size(); }

    const PbxTenant *find_tenant(int id) const {
        std::map<int, PbxTenant>::const_iterator i = tenants_.find(id);
        return i == tenants_.end() ? NULL : &i->second;
    }
    const PbxTenant *find_tenant_by_domain(const std::string &d) const {
        std::map<std::string, int>::const_iterator i = tenant_by_domain_.find(d);
        if (i == tenant_by_domain_.end()) return NULL;
        return find_tenant(i->second);
    }
    const PbxExtension *find_by_extension(const std::string &ext, int tenant_id) const {
        if (tenant_id <= 0) return find_by_extension(ext);
        std::string key = tenant_key(tenant_id, ext);
        std::map<std::string, PbxExtension>::const_iterator i = by_ext_tenant_.find(key);
        return i == by_ext_tenant_.end() ? NULL : &i->second;
    }
    const PbxVoicebot *find_voicebot(const std::string &from, const std::string &to) const {
        for (size_t i = 0; i < bots_.size(); ++i) {
            const PbxVoicebot &b = bots_[i];
            if (!b.enabled) continue;
            bool to_ok = b.match_to.empty() || b.match_to == to;
            bool from_ok = b.match_from.empty() || b.match_from == from;
            if (to_ok && from_ok) return &b;
        }
        return NULL;
    }
    const PbxVoicebot *find_voicebot_by_name(const std::string &name) const {
        for (size_t i = 0; i < bots_.size(); ++i)
            if (bots_[i].name == name) return &bots_[i];
        return NULL;
    }
    const PbxGwSettings &settings() const { return settings_; }
    const std::vector<PbxVoicebot> &voicebots() const { return bots_; }
    const std::vector<ServiceProviderConfig> &db_trunks() const { return trunks_; }

    const PbxExtension *find_by_aor(const std::string &aor) const {
        std::map<std::string, PbxExtension>::const_iterator i = by_aor_.find(aor);
        return i == by_aor_.end() ? NULL : &i->second;
    }
    // Domain-agnostic lookup: a phone dialling "1001" gives us no domain.
    const PbxExtension *find_by_extension(const std::string &ext) const {
        std::map<std::string, PbxExtension>::const_iterator i = by_ext_.find(ext);
        return i == by_ext_.end() ? NULL : &i->second;
    }
    const PbxDid *find_did(const std::string &did) const {
        std::map<std::string, PbxDid>::const_iterator i = by_did_.find(did);
        if (i != by_did_.end()) return &i->second;
        // Carriers deliver the same DID with and without a leading '+'
        // or country code depending on trunk config; try the obvious
        // normalisations rather than silently failing to route.
        if (!did.empty() && did[0] == '+') {
            i = by_did_.find(did.substr(1));
            if (i != by_did_.end()) return &i->second;
        } else {
            i = by_did_.find("+" + did);
            if (i != by_did_.end()) return &i->second;
        }
        return NULL;
    }

    std::vector<PbxExtension> all_extensions() const {
        std::vector<PbxExtension> out;
        for (std::map<std::string, PbxExtension>::const_iterator i = by_aor_.begin();
             i != by_aor_.end(); ++i)
            out.push_back(i->second);
        return out;
    }

private:
    static const char *extension_sql() {
        return "SELECT extension_id, tenant_id, extension, sip_domain, "
               "display_name, realm, COALESCE(ha1,'') AS ha1, "
               "COALESCE(password,'') AS password, enabled, max_contacts, "
               "webrtc_allowed, nat_use_source_addr, qualify_seconds, "
               "no_answer_seconds, outbound_cli, call_limit, dnd, "
               "cf_unconditional, cf_busy, cf_no_answer, cf_unreachable, "
               "vm_enabled, record_calls, agent_label FROM pbx_extension WHERE enabled = TRUE";
    }
    static const char *did_sql() {
        return "SELECT did_id, tenant_id, did, destination_type, destination, "
               "enabled, match_from, match_to FROM pbx_did WHERE enabled = TRUE";
    }
    static const char *tenant_sql() {
        return "SELECT tenant_id, tenant_name, sip_domain, max_agents, max_trunks, enabled "
               "FROM pbx_tenant WHERE enabled = TRUE";
    }
    static const char *bot_sql() {
        return "SELECT bot_id, tenant_id, name, stt_url, tts_url, llm_url, "
               "match_from, match_to, enabled FROM pbx_voicebot WHERE enabled = TRUE";
    }
    static const char *settings_sql() {
        return "SELECT sip_log_enabled, sip_debug, rtp_record_dir, media_dir, admin_token "
               "FROM pbx_gateway_settings WHERE settings_id = 1";
    }
    static const char *trunk_sql() {
        return "SELECT tenant_id, name, sip_proxy_host, sip_proxy_port, sip_domain, "
               "outbound_proxy_host, outbound_proxy_port, register_required, "
               "auth_username, auth_password, auth_realm, register_expires, "
               "pivot_number, profile, codec_prefs, register_dids, enabled "
               "FROM pbx_sip_trunk WHERE enabled = TRUE ORDER BY trunk_id";
    }

    static std::string tenant_key(int tid, const std::string &ext) {
        char b[32]; snprintf(b, sizeof(b), "%d|", tid);
        return std::string(b) + ext;
    }

    void build(const PgResult &ext, const PgResult &did,
               std::map<std::string, PbxExtension> &by_aor,
               std::map<std::string, PbxExtension> &by_ext,
               std::map<std::string, PbxExtension> &by_ext_tenant,
               std::map<std::string, PbxDid> &by_did) const
    {
        for (int r = 0; r < ext.rows(); ++r) {
            PbxExtension e;
            e.extension_id        = ext.get_long(r, "extension_id");
            e.tenant_id           = (int)ext.get_long(r, "tenant_id");
            e.extension           = ext.get(r, "extension");
            e.sip_domain          = ext.get(r, "sip_domain");
            e.display_name        = ext.get(r, "display_name");
            e.realm               = ext.get(r, "realm");
            if (e.realm.empty()) e.realm = e.sip_domain;
            e.ha1                 = ext.get(r, "ha1");
            e.enabled             = ext.get_bool(r, "enabled");
            e.max_contacts        = (unsigned)ext.get_long(r, "max_contacts");
            if (e.max_contacts == 0) e.max_contacts = 3;
            e.webrtc_allowed      = ext.get_bool(r, "webrtc_allowed");
            e.nat_use_source_addr = ext.get_bool(r, "nat_use_source_addr");
            e.qualify_seconds     = (int)ext.get_long(r, "qualify_seconds");
            e.no_answer_seconds   = (int)ext.get_long(r, "no_answer_seconds");
            e.outbound_cli        = ext.get(r, "outbound_cli");
            e.call_limit          = (int)ext.get_long(r, "call_limit");
            e.dnd                 = ext.get_bool(r, "dnd");
            e.cf_unconditional    = ext.get(r, "cf_unconditional");
            e.cf_busy             = ext.get(r, "cf_busy");
            e.cf_no_answer        = ext.get(r, "cf_no_answer");
            e.cf_unreachable      = ext.get(r, "cf_unreachable");
            e.vm_enabled          = ext.get_bool(r, "vm_enabled");
            e.record_calls        = ext.get_bool(r, "record_calls");
            e.agent_label         = ext.get(r, "agent_label");

            // Derive ha1 when only a plaintext password is seeded.
            if (e.ha1.empty()) {
                const std::string &pw = ext.get(r, "password");
                if (!pw.empty())
                    e.ha1 = pbx_md5_hex(e.extension + ":" + e.realm + ":" + pw);
            }
            if (e.extension.empty() || e.sip_domain.empty()) continue;
            by_aor[e.aor()] = e;
            if (by_ext.find(e.extension) == by_ext.end())
                by_ext[e.extension] = e;
            by_ext_tenant[tenant_key(e.tenant_id, e.extension)] = e;
        }

        for (int r = 0; r < did.rows(); ++r) {
            PbxDid d;
            d.did_id           = did.get_long(r, "did_id");
            d.tenant_id        = (int)did.get_long(r, "tenant_id");
            d.did              = did.get(r, "did");
            d.destination_type = did.get(r, "destination_type");
            d.destination      = did.get(r, "destination");
            d.match_from       = did.get(r, "match_from");
            d.match_to         = did.get(r, "match_to");
            d.enabled          = did.get_bool(r, "enabled");
            if (d.did.empty()) continue;
            by_did[d.did] = d;
        }
    }

    void on_extensions(PgDatabase &db, const PgResult &ext) {
        if (!ext.ok()) {
            std::cerr << "\n[PbxStore] refresh: extension query failed ("
                      << ext.error() << ") -- keeping previous snapshot"
                      << std::flush;
            return;
        }
        pending_ext_ = ext;
        db.exec_async(did_sql(),
                      boost::bind(&PbxStore::on_dids, this, _1));
    }

    void on_dids(const PgResult &did) {
        if (!did.ok()) {
            std::cerr << "\n[PbxStore] refresh: did query failed ("
                      << did.error() << ") -- keeping previous snapshot"
                      << std::flush;
            return;
        }
        std::map<std::string, PbxExtension> by_aor;
        std::map<std::string, PbxExtension> by_ext;
        std::map<std::string, PbxExtension> by_ext_tenant;
        std::map<std::string, PbxDid>       by_did;
        build(pending_ext_, did, by_aor, by_ext, by_ext_tenant, by_did);
        by_aor_.swap(by_aor);
        by_ext_.swap(by_ext);
        by_ext_tenant_.swap(by_ext_tenant);
        by_did_.swap(by_did);
        loaded_ = true;
    }

    void load_tenants(const PgResult &r) {
        tenants_.clear(); tenant_by_domain_.clear();
        if (!r.ok()) return;
        for (int i = 0; i < r.rows(); ++i) {
            PbxTenant t;
            t.tenant_id = (int)r.get_long(i, "tenant_id");
            t.tenant_name = r.get(i, "tenant_name");
            t.sip_domain = r.get(i, "sip_domain");
            t.max_agents = (int)r.get_long(i, "max_agents");
            t.max_trunks = (int)r.get_long(i, "max_trunks");
            if (t.max_trunks <= 0 || t.max_trunks > 5) t.max_trunks = 5;
            t.enabled = r.get_bool(i, "enabled");
            tenants_[t.tenant_id] = t;
            tenant_by_domain_[t.sip_domain] = t.tenant_id;
        }
    }
    void load_bots(const PgResult &r) {
        bots_.clear();
        if (!r.ok()) return;
        for (int i = 0; i < r.rows(); ++i) {
            PbxVoicebot b;
            b.bot_id = r.get_long(i, "bot_id");
            b.tenant_id = (int)r.get_long(i, "tenant_id");
            b.name = r.get(i, "name");
            b.stt_url = r.get(i, "stt_url");
            b.tts_url = r.get(i, "tts_url");
            b.llm_url = r.get(i, "llm_url");
            b.match_from = r.get(i, "match_from");
            b.match_to = r.get(i, "match_to");
            b.enabled = r.get_bool(i, "enabled");
            bots_.push_back(b);
        }
    }
    void load_settings(const PgResult &r) {
        if (!r.ok() || r.rows() < 1) return;
        settings_.sip_log = r.get_bool(0, "sip_log_enabled");
        settings_.sip_debug = r.get_bool(0, "sip_debug");
        settings_.rtp_record_dir = r.get(0, "rtp_record_dir");
        settings_.media_dir = r.get(0, "media_dir");
        settings_.admin_token = r.get(0, "admin_token");
    }
    void load_trunks(const PgResult &r) {
        trunks_.clear();
        if (!r.ok()) return;
        for (int i = 0; i < r.rows(); ++i) {
            if (trunks_.size() >= 5) break;
            ServiceProviderConfig sp;
            sp.tenant_id = (int)r.get_long(i, "tenant_id");
            sp.sp_name = r.get(i, "name");
            sp.sip_proxy_host = r.get(i, "sip_proxy_host");
            sp.sip_proxy_port = (unsigned short)r.get_long(i, "sip_proxy_port");
            sp.sip_domain = r.get(i, "sip_domain");
            sp.outbound_proxy_host = r.get(i, "outbound_proxy_host");
            sp.outbound_proxy_port = (unsigned short)r.get_long(i, "outbound_proxy_port");
            sp.register_required = r.get_bool(i, "register_required");
            sp.auth_username = r.get(i, "auth_username");
            sp.auth_password = r.get(i, "auth_password");
            sp.auth_realm = r.get(i, "auth_realm");
            sp.register_expires = (unsigned)r.get_long(i, "register_expires");
            sp.pivot_number = r.get(i, "pivot_number");
            sp.profile = r.get(i, "profile");
            sp.codec_prefs = r.get(i, "codec_prefs");
            std::string dids = r.get(i, "register_dids");
            std::string cur;
            for (size_t k = 0; k <= dids.size(); ++k) {
                if (k == dids.size() || dids[k] == ',') {
                    if (!cur.empty()) sp.register_dids.push_back(cur);
                    cur.clear();
                } else if (dids[k] != ' ') cur.push_back(dids[k]);
            }
            trunks_.push_back(sp);
        }
    }

    std::map<std::string, PbxExtension> by_aor_;
    std::map<std::string, PbxExtension> by_ext_;
    std::map<std::string, PbxExtension> by_ext_tenant_;
    std::map<std::string, PbxDid>       by_did_;
    std::map<int, PbxTenant>            tenants_;
    std::map<std::string, int>          tenant_by_domain_;
    std::vector<PbxVoicebot>            bots_;
    std::vector<ServiceProviderConfig>  trunks_;
    PbxGwSettings                       settings_;
    PgResult pending_ext_;
    bool loaded_;
};

} // namespace sipgw

#endif // __SIPGW_PBX_STORE_HPP
