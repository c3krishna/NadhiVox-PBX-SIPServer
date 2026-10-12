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
#include <set>
#include <cstdio>
#include <ctime>
#include <openssl/evp.h>
#include <boost/bind.hpp>
#include <boost/function.hpp>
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
    std::string destination_type;   // extension|application|provider|voicemail|voicebot|ivr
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

struct PbxIvrOption {
    char        digit;
    std::string dest_type;   // extension|voicemail|ivr|application|provider
    std::string dest;
    PbxIvrOption() : digit(0) {}
};

struct PbxIvrMenu {
    long        menu_id;
    int         tenant_id;
    std::string name;
    int         timeout_seconds;
    std::string timeout_dest_type, timeout_dest;
    int         dow_mask, start_minute, end_minute;
    std::string closed_dest_type, closed_dest;
    std::string prompt_text, prompt_path;
    std::vector<PbxIvrOption> options;

    PbxIvrMenu()
        : menu_id(0), tenant_id(0), timeout_seconds(12),
          dow_mask(127), start_minute(0), end_minute(0) {}

    const PbxIvrOption *option_for(char d) const {
        for (size_t i = 0; i < options.size(); ++i)
            if (options[i].digit == d) return &options[i];
        return NULL;
    }

    bool is_open_now() const;
};

struct PbxTimeRoute {
    std::string match_did;
    int         dow_mask, start_minute, end_minute, priority;
    std::string dest_type, dest;
    bool        holiday_only;
    PbxTimeRoute()
        : dow_mask(127), start_minute(0), end_minute(1440), priority(0),
          holiday_only(false) {}
};

struct PbxQueue {
    long        queue_id;
    int         tenant_id;
    std::string name;
    int         timeout_seconds;
    int         ring_seconds;
    std::string overflow_dest_type, overflow_dest;
    std::vector<std::string> members;
    PbxQueue() : queue_id(0), tenant_id(0), timeout_seconds(60), ring_seconds(15) {}
};

// Local clock window. dow_mask bit0=Sun .. bit6=Sat. start==end means
// the window is ignored (always matches the day bits).
inline bool pbx_time_window_hit(int dow_mask, int start_minute, int end_minute) {
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    int mask = dow_mask ? dow_mask : 127;
    if ((mask & (1 << t.tm_wday)) == 0) return false;
    if (start_minute == end_minute) return true;
    int mins = t.tm_hour * 60 + t.tm_min;
    if (start_minute < end_minute)
        return mins >= start_minute && mins < end_minute;
    return mins >= start_minute || mins < end_minute;
}

inline bool PbxIvrMenu::is_open_now() const {
    return pbx_time_window_hit(dow_mask ? dow_mask : 127, start_minute, end_minute);
}

struct PbxVmBox {
    std::string mailbox, pin;
    std::vector<std::string> paths;
    std::vector<long> message_ids;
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
        PgResult ivr = db.exec_sync(ivr_sql());
        if (ivr.ok()) load_ivr(ivr);
        else
            std::cerr << "\n[PbxStore] pbx_ivr_menu not loaded: " << ivr.error()
                      << " -- auto-attendant disabled until schema is applied"
                      << std::flush;
        PgResult tro = db.exec_sync(time_sql());
        if (tro.ok()) load_time_routes(tro);
        PgResult hol = db.exec_sync(holiday_sql());
        if (hol.ok()) load_holidays(hol);
        PgResult q = db.exec_sync(queue_sql());
        if (q.ok()) load_queues(q);
        PgResult vm = db.exec_sync(vm_box_sql());
        if (vm.ok()) load_vm_boxes(vm);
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

    // Called after each successful extension / DID swap: consumers of the snapshot (the registrar) must reload
    // here, not right after refresh() returns - refresh() is asynchronous.
    boost::function<void()> on_snapshot;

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
    const PbxIvrMenu *find_ivr(const std::string &name) const {
        std::map<std::string, PbxIvrMenu>::const_iterator i = ivr_by_name_.find(name);
        return i == ivr_by_name_.end() ? NULL : &i->second;
    }
    const PbxTimeRoute *find_active_time_route(const std::string &did,
                                               bool holiday = false) const {
        const PbxTimeRoute *best = NULL;
        for (size_t i = 0; i < time_routes_.size(); ++i) {
            const PbxTimeRoute &r = time_routes_[i];
            if (!r.match_did.empty() && r.match_did != did) continue;
            if (holiday) {
                if (!r.holiday_only) continue;
            } else {
                if (r.holiday_only) continue;
                if (!pbx_time_window_hit(r.dow_mask, r.start_minute, r.end_minute))
                    continue;
            }
            if (!best || r.priority > best->priority) best = &r;
        }
        return best;
    }
    bool is_holiday(int tenant_id) const {
        time_t now = time(NULL);
        struct tm t;
        localtime_r(&now, &t);
        char buf[40];
        snprintf(buf, sizeof(buf), "%d|%04d-%02d-%02d", tenant_id,
                 t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
        return holidays_.find(buf) != holidays_.end();
    }
    const PbxQueue *find_queue(const std::string &name) const {
        std::map<std::string, PbxQueue>::const_iterator i = queues_.find(name);
        return i == queues_.end() ? NULL : &i->second;
    }
    const PbxVmBox *find_vm_box(const std::string &mailbox) const {
        std::map<std::string, PbxVmBox>::const_iterator i = vm_boxes_.find(mailbox);
        return i == vm_boxes_.end() ? NULL : &i->second;
    }
    void note_new_vm(const std::string &mailbox, const std::string &path) {
        if (mailbox.empty() || path.empty()) return;
        PbxVmBox &b = vm_boxes_[mailbox];
        b.mailbox = mailbox;
        b.paths.insert(b.paths.begin(), path);
        b.message_ids.insert(b.message_ids.begin(), 0);
        if (b.paths.size() > 20) {
            b.paths.pop_back();
            if (!b.message_ids.empty()) b.message_ids.pop_back();
        }
    }
    void drop_vm_path(const std::string &mailbox, const std::string &path) {
        std::map<std::string, PbxVmBox>::iterator i = vm_boxes_.find(mailbox);
        if (i == vm_boxes_.end()) return;
        PbxVmBox &b = i->second;
        for (size_t k = 0; k < b.paths.size(); ++k) {
            if (b.paths[k] != path) continue;
            b.paths.erase(b.paths.begin() + k);
            if (k < b.message_ids.size())
                b.message_ids.erase(b.message_ids.begin() + k);
            return;
        }
    }

    bool patch_dnd(const std::string &ext, bool on) {
        PbxExtension e;
        if (!copy_ext(ext, e)) return false;
        e.dnd = on;
        commit_ext(e);
        return true;
    }
    bool patch_cf(const std::string &ext, const char *which, const std::string &dest) {
        PbxExtension e;
        if (!copy_ext(ext, e)) return false;
        std::string w(which ? which : "");
        if (w == "cfu") e.cf_unconditional = dest;
        else if (w == "cfb") e.cf_busy = dest;
        else if (w == "cfna") e.cf_no_answer = dest;
        else if (w == "cfur") e.cf_unreachable = dest;
        else return false;
        commit_ext(e);
        return true;
    }
    bool patch_record(const std::string &ext, bool on) {
        PbxExtension e;
        if (!copy_ext(ext, e)) return false;
        e.record_calls = on;
        commit_ext(e);
        return true;
    }
    const PbxGwSettings &settings() const { return settings_; }
    const std::vector<PbxVoicebot> &voicebots() const { return bots_; }
    const std::vector<ServiceProviderConfig> &db_trunks() const { return trunks_; }

    // Outbound: prefer a trunk whose register_dids prefix matches `called`,
    // else the first enabled trunk for the tenant (or any trunk if tenant=0).
    const ServiceProviderConfig *pick_trunk(int tenant_id,
                                              const std::string &called) const {
        const ServiceProviderConfig *first_tenant = NULL;
        const ServiceProviderConfig *first_any = NULL;
        const ServiceProviderConfig *did_hit = NULL;
        for (size_t i = 0; i < trunks_.size(); ++i) {
            const ServiceProviderConfig &sp = trunks_[i];
            if (!first_any) first_any = &sp;
            if (tenant_id && sp.tenant_id != tenant_id) continue;
            if (!first_tenant) first_tenant = &sp;
            for (size_t d = 0; d < sp.register_dids.size(); ++d) {
                const std::string &pat = sp.register_dids[d];
                if (pat.empty()) continue;
                if (called == pat ||
                    (called.size() >= pat.size() &&
                     called.compare(0, pat.size(), pat) == 0)) {
                    did_hit = &sp;
                    break;
                }
            }
            if (did_hit) return did_hit;
        }
        if (first_tenant) return first_tenant;
        return first_any;
    }

    const ServiceProviderConfig *find_trunk_by_source_ip(const std::string &ip) const {
        if (ip.empty()) return NULL;
        for (size_t i = 0; i < trunks_.size(); ++i) {
            const ServiceProviderConfig &sp = trunks_[i];
            if (sp.sip_proxy_host == ip) return &sp;
            if (!sp.outbound_proxy_host.empty() && sp.outbound_proxy_host == ip)
                return &sp;
        }
        return NULL;
    }

    const ServiceProviderConfig *find_provider_by_name(const std::string &name) const {
        for (size_t i = 0; i < trunks_.size(); ++i)
            if (trunks_[i].sp_name == name) return &trunks_[i];
        return NULL;
    }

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

    bool copy_ext(const std::string &ext, PbxExtension &e) const {
        std::map<std::string, PbxExtension>::const_iterator i = by_ext_.find(ext);
        if (i == by_ext_.end()) return false;
        e = i->second;
        return true;
    }
    void commit_ext(const PbxExtension &e) {
        by_ext_[e.extension] = e;
        by_aor_[e.aor()] = e;
        by_ext_tenant_[tenant_key(e.tenant_id, e.extension)] = e;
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
    static const char *ivr_sql() {
        return "SELECT m.menu_id, m.tenant_id, m.name, m.timeout_seconds, "
               "m.timeout_dest_type, m.timeout_dest, m.dow_mask, "
               "m.start_minute, m.end_minute, m.closed_dest_type, m.closed_dest, "
               "COALESCE(m.prompt_text,'') AS prompt_text, "
               "COALESCE(m.prompt_path,'') AS prompt_path, "
               "COALESCE(o.digit,'') AS digit, "
               "COALESCE(o.dest_type,'') AS opt_dest_type, "
               "COALESCE(o.destination,'') AS opt_dest "
               "FROM pbx_ivr_menu m "
               "LEFT JOIN pbx_ivr_option o ON o.menu_id = m.menu_id "
               "WHERE m.enabled = TRUE";
    }
    static const char *time_sql() {
        return "SELECT match_did, dow_mask, start_minute, end_minute, "
               "dest_type, dest, priority, holiday_only FROM pbx_time_route "
               "WHERE enabled = TRUE ORDER BY priority DESC";
    }
    static const char *holiday_sql() {
        return "SELECT tenant_id, holiday_date::text AS holiday_date FROM pbx_holiday";
    }
    static const char *queue_sql() {
        return "SELECT q.queue_id, q.tenant_id, q.name, q.timeout_seconds, "
               "q.overflow_dest_type, q.overflow_dest, q.ring_seconds, "
               "COALESCE(m.extension,'') AS member_ext "
               "FROM pbx_queue q "
               "LEFT JOIN pbx_queue_member m ON m.queue_id = q.queue_id "
               "WHERE q.enabled = TRUE";
    }
    static const char *vm_box_sql() {
        return "SELECT b.mailbox, COALESCE(b.pin_hash,'') AS pin, "
               "COALESCE(m.audio_path,'') AS audio_path, "
               "COALESCE(m.message_id,0) AS message_id "
               "FROM pbx_voicemail_box b "
               "LEFT JOIN pbx_voicemail_message m ON m.box_id = b.box_id "
               "AND m.is_new = TRUE "
               "ORDER BY b.mailbox, m.created_at DESC NULLS LAST";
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
                      boost::bind(&PbxStore::on_dids, this,
                                  boost::ref(db), _1));
    }

    void on_dids(PgDatabase &db, const PgResult &did) {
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
        if (on_snapshot) on_snapshot();
        db.exec_async(trunk_sql(),
                      boost::bind(&PbxStore::on_trunks, this,
                                  boost::ref(db), _1));
    }

    void on_trunks(PgDatabase &db, const PgResult &trk) {
        if (trk.ok()) load_trunks(trk);
        db.exec_async(ivr_sql(),
                      boost::bind(&PbxStore::on_ivr, this,
                                  boost::ref(db), _1));
    }

    void on_ivr(PgDatabase &db, const PgResult &ivr) {
        if (ivr.ok()) load_ivr(ivr);
        db.exec_async(time_sql(),
                      boost::bind(&PbxStore::on_time_routes, this,
                                  boost::ref(db), _1));
    }

    void on_time_routes(PgDatabase &db, const PgResult &r) {
        if (r.ok()) load_time_routes(r);
        db.exec_async(holiday_sql(),
                      boost::bind(&PbxStore::on_holidays, this,
                                  boost::ref(db), _1));
    }

    void on_holidays(PgDatabase &db, const PgResult &r) {
        if (r.ok()) load_holidays(r);
        db.exec_async(queue_sql(),
                      boost::bind(&PbxStore::on_queues, this,
                                  boost::ref(db), _1));
    }

    void on_queues(PgDatabase &db, const PgResult &r) {
        if (r.ok()) load_queues(r);
        db.exec_async(vm_box_sql(),
                      boost::bind(&PbxStore::on_vm_boxes, this, _1));
    }

    void on_vm_boxes(const PgResult &r) {
        if (r.ok()) load_vm_boxes(r);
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

    void load_ivr(const PgResult &r) {
        ivr_by_name_.clear();
        if (!r.ok()) return;
        for (int i = 0; i < r.rows(); ++i) {
            std::string name = r.get(i, "name");
            if (name.empty()) continue;
            PbxIvrMenu &m = ivr_by_name_[name];
            if (m.name.empty()) {
                m.menu_id = r.get_long(i, "menu_id");
                m.tenant_id = (int)r.get_long(i, "tenant_id");
                m.name = name;
                m.timeout_seconds = (int)r.get_long(i, "timeout_seconds");
                if (m.timeout_seconds <= 0) m.timeout_seconds = 12;
                m.timeout_dest_type = r.get(i, "timeout_dest_type");
                m.timeout_dest = r.get(i, "timeout_dest");
                m.dow_mask = (int)r.get_long(i, "dow_mask");
                m.start_minute = (int)r.get_long(i, "start_minute");
                m.end_minute = (int)r.get_long(i, "end_minute");
                m.closed_dest_type = r.get(i, "closed_dest_type");
                m.closed_dest = r.get(i, "closed_dest");
                m.prompt_text = r.get(i, "prompt_text");
                m.prompt_path = r.get(i, "prompt_path");
            }
            std::string digit = r.get(i, "digit");
            if (digit.empty()) continue;
            PbxIvrOption o;
            o.digit = digit[0];
            o.dest_type = r.get(i, "opt_dest_type");
            o.dest = r.get(i, "opt_dest");
            m.options.push_back(o);
        }
    }

    void load_time_routes(const PgResult &r) {
        time_routes_.clear();
        if (!r.ok()) return;
        for (int i = 0; i < r.rows(); ++i) {
            PbxTimeRoute t;
            t.match_did = r.get(i, "match_did");
            t.dow_mask = (int)r.get_long(i, "dow_mask");
            t.start_minute = (int)r.get_long(i, "start_minute");
            t.end_minute = (int)r.get_long(i, "end_minute");
            t.dest_type = r.get(i, "dest_type");
            t.dest = r.get(i, "dest");
            t.priority = (int)r.get_long(i, "priority");
            t.holiday_only = r.get_bool(i, "holiday_only");
            time_routes_.push_back(t);
        }
    }

    void load_holidays(const PgResult &r) {
        holidays_.clear();
        if (!r.ok()) return;
        for (int i = 0; i < r.rows(); ++i) {
            char buf[40];
            snprintf(buf, sizeof(buf), "%ld|%s",
                     r.get_long(i, "tenant_id"),
                     r.get(i, "holiday_date").c_str());
            holidays_.insert(buf);
        }
    }

    void load_queues(const PgResult &r) {
        queues_.clear();
        if (!r.ok()) return;
        for (int i = 0; i < r.rows(); ++i) {
            std::string name = r.get(i, "name");
            if (name.empty()) continue;
            PbxQueue &q = queues_[name];
            if (q.name.empty()) {
                q.queue_id = r.get_long(i, "queue_id");
                q.tenant_id = (int)r.get_long(i, "tenant_id");
                q.name = name;
                q.timeout_seconds = (int)r.get_long(i, "timeout_seconds");
                if (q.timeout_seconds <= 0) q.timeout_seconds = 60;
                q.ring_seconds = (int)r.get_long(i, "ring_seconds");
                if (q.ring_seconds <= 0) q.ring_seconds = 15;
                q.overflow_dest_type = r.get(i, "overflow_dest_type");
                q.overflow_dest = r.get(i, "overflow_dest");
            }
            std::string mem = r.get(i, "member_ext");
            if (!mem.empty()) q.members.push_back(mem);
        }
    }

    void load_vm_boxes(const PgResult &r) {
        vm_boxes_.clear();
        if (!r.ok()) return;
        for (int i = 0; i < r.rows(); ++i) {
            std::string mb = r.get(i, "mailbox");
            if (mb.empty()) continue;
            PbxVmBox &b = vm_boxes_[mb];
            b.mailbox = mb;
            if (b.pin.empty()) b.pin = r.get(i, "pin");
            std::string path = r.get(i, "audio_path");
            long mid = r.get_long(i, "message_id");
            if (!path.empty() && b.paths.size() < 20) {
                b.paths.push_back(path);
                b.message_ids.push_back(mid);
            }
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
    std::map<std::string, PbxIvrMenu>   ivr_by_name_;
    std::vector<PbxTimeRoute>           time_routes_;
    std::set<std::string>               holidays_;
    std::map<std::string, PbxQueue>     queues_;
    std::map<std::string, PbxVmBox>     vm_boxes_;
    PbxGwSettings                       settings_;
    PgResult pending_ext_;
    bool loaded_;
};

} // namespace sipgw

#endif // __SIPGW_PBX_STORE_HPP
