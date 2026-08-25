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
#include <openssl/evp.h>
#include <boost/bind.hpp>
#include <telephony/PgDatabase.hpp>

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

    PbxExtension()
        : extension_id(0), tenant_id(0), enabled(false), max_contacts(3),
          webrtc_allowed(false), nat_use_source_addr(true),
          qualify_seconds(30), no_answer_seconds(20), call_limit(2),
          dnd(false), vm_enabled(false) {}

    std::string aor() const { return extension + "@" + sip_domain; }
};

struct PbxDid {
    long        did_id;
    int         tenant_id;
    std::string did;
    std::string destination_type;   // extension|application|provider|voicemail
    std::string destination;
    bool        enabled;

    PbxDid() : did_id(0), tenant_id(0), enabled(false) {}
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

        std::map<std::string, PbxExtension> by_aor;
        std::map<std::string, PbxExtension> by_ext;
        std::map<std::string, PbxDid>       by_did;
        build(ext, did, by_aor, by_ext, by_did);
        by_aor_.swap(by_aor);
        by_ext_.swap(by_ext);
        by_did_.swap(by_did);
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

    // ------------------------------------------------------------------
    // Call-path lookups -- pure memory, no I/O.
    // ------------------------------------------------------------------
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
               "vm_enabled FROM pbx_extension WHERE enabled = TRUE";
    }
    static const char *did_sql() {
        return "SELECT did_id, tenant_id, did, destination_type, destination, "
               "enabled FROM pbx_did WHERE enabled = TRUE";
    }

    void build(const PgResult &ext, const PgResult &did,
               std::map<std::string, PbxExtension> &by_aor,
               std::map<std::string, PbxExtension> &by_ext,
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

            // Derive ha1 when only a plaintext password is seeded.
            if (e.ha1.empty()) {
                const std::string &pw = ext.get(r, "password");
                if (!pw.empty())
                    e.ha1 = pbx_md5_hex(e.extension + ":" + e.realm + ":" + pw);
            }
            if (e.extension.empty() || e.sip_domain.empty()) continue;
            by_aor[e.aor()] = e;
            // First writer wins on a bare-extension collision across
            // domains; the AoR map stays authoritative for auth.
            if (by_ext.find(e.extension) == by_ext.end())
                by_ext[e.extension] = e;
        }

        for (int r = 0; r < did.rows(); ++r) {
            PbxDid d;
            d.did_id           = did.get_long(r, "did_id");
            d.tenant_id        = (int)did.get_long(r, "tenant_id");
            d.did              = did.get(r, "did");
            d.destination_type = did.get(r, "destination_type");
            d.destination      = did.get(r, "destination");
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
        std::map<std::string, PbxDid>       by_did;
        build(pending_ext_, did, by_aor, by_ext, by_did);
        by_aor_.swap(by_aor);
        by_ext_.swap(by_ext);
        by_did_.swap(by_did);
        loaded_ = true;
    }

    std::map<std::string, PbxExtension> by_aor_;
    std::map<std::string, PbxExtension> by_ext_;
    std::map<std::string, PbxDid>       by_did_;
    PgResult pending_ext_;
    bool loaded_;
};

} // namespace sipgw

#endif // __SIPGW_PBX_STORE_HPP
