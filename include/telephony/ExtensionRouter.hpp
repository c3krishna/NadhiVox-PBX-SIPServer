/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// ExtensionRouter.hpp -- turns a called number into a concrete destination.
//
// THE GAP THIS CLOSES:
//   Before this, incoming_call() consulted registrar->lookup() only to test
//   for a WS/WSS binding, then fell through to start_b2bua(), which dials a
//   STATICALLY CONFIGURED peer by IP. Nothing ever built an INVITE toward a
//   registered contact. A UDP softphone could register, get its 200 OK, and
//   never receive a call. Extension-to-extension was impossible and
//   DID-per-extension could not work at all.
//
// EVALUATION ORDER (first match wins):
//   1. bare extension           -- "1001"      -> registered contact
//   2. DID mapped in pbx_did    -- "918041..." -> extension | app | provider
//   3. no match                 -> caller falls back to existing INI routing
//
// NAT:
//   The dialable target is built from the binding's OBSERVED source address
//   (source_ip:source_port), not the Contact header, whenever the extension
//   has nat_use_source_addr set. A phone behind NAT advertises a private
//   address in Contact; honouring it sends the INVITE into a black hole.
//   The Contact user part is preserved so the request-URI stays meaningful
//   to the endpoint.

#ifndef __SIPGW_EXTENSION_ROUTER_HPP
#define __SIPGW_EXTENSION_ROUTER_HPP

#include <string>
#include <vector>
#include <sstream>
#include <cstdlib>
#include <telephony/PbxStore.hpp>
#include <telephony/Registrar.hpp>

namespace sipgw {

struct ContactTarget {
    std::string  aor;
    std::string  user;          // user part for the request-URI
    std::string  host;          // dialable host (observed source when NAT'd)
    unsigned short port;
    std::string  transport;     // UDP | TCP | WS | WSS
    std::string  contact_uri;   // original Contact, kept for reference/logging

    ContactTarget() : port(5060) {}

    bool is_webrtc() const { return transport == "WS" || transport == "WSS"; }

    std::string uri() const {
        std::ostringstream os;
        os << "sip:" << user << "@" << host;
        if (port && port != 5060) os << ":" << port;
        return os.str();
    }
};

struct RouteResult {
    enum Kind {
        NONE,           // no PBX route -- caller should fall back to INI routing
        EXTENSION,      // ring registered contacts
        EXTENSION_OFFLINE,  // extension exists but has no live binding
        APPLICATION,    // named [application.*] peer
        PROVIDER,       // named [provider.*] peer
        VOICEMAIL,
        VM_RETRIEVE,
        VOICEBOT,
        IVR,
        QUEUE,
        FEATURE
    };

    Kind kind;
    const PbxExtension *extension;      // set for EXTENSION / EXTENSION_OFFLINE
    std::string peer_name;              // set for APPLICATION / PROVIDER
    std::string mailbox;                // set for VOICEMAIL
    std::string bot_name;               // set for VOICEBOT
    std::string ivr_name;               // set for IVR
    std::string queue_name;             // set for QUEUE
    std::vector<ContactTarget> targets; // set for EXTENSION
    std::string matched_did;            // non-empty when a DID rule matched

    RouteResult() : kind(NONE), extension(NULL) {}
};

inline std::string pbx_sip_unescape(const std::string &in) {
    std::string o;
    o.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            int h = -1, l = -1;
            char a = in[i + 1], b = in[i + 2];
            if (a >= '0' && a <= '9') h = a - '0';
            else if (a >= 'A' && a <= 'F') h = a - 'A' + 10;
            else if (a >= 'a' && a <= 'f') h = a - 'a' + 10;
            if (b >= '0' && b <= '9') l = b - '0';
            else if (b >= 'A' && b <= 'F') l = b - 'A' + 10;
            else if (b >= 'a' && b <= 'f') l = b - 'a' + 10;
            if (h >= 0 && l >= 0) {
                o.push_back((char)((h << 4) | l));
                i += 2;
                continue;
            }
        }
        o.push_back(in[i]);
    }
    while (!o.empty() && (o[o.size() - 1] == '#' || o[o.size() - 1] == ';'))
        o.erase(o.size() - 1);
    return o;
}

class ExtensionRouter {
public:
    ExtensionRouter(const PbxStore &store, Registrar &registrar)
        : store_(store), registrar_(registrar) {}

    // -----------------------------------------------------------------
    // Main entry. 'called' is the user part of the request-URI / To.
    // 'domain' is the host part, used only to disambiguate AoRs.
    // -----------------------------------------------------------------
    RouteResult route(const std::string &called, const std::string &domain,
                      const std::string &from = "") const {
        RouteResult r;
        if (called.empty()) return r;

        std::string user = pbx_sip_unescape(called);
        std::string caller = pbx_sip_unescape(from);
        if (user == "*97" || user == "97" || user == "5000") {
            r.kind = RouteResult::VM_RETRIEVE;
            r.mailbox = caller;
            return r;
        }
        if (!user.empty() && user[0] == '*' && user.size() >= 3) {
            std::string code = user.substr(0, 3);
            std::string dest = user.size() > 3 ? user.substr(3) : std::string();
            r.kind = RouteResult::FEATURE;
            r.mailbox = dest;
            if (code == "*78") r.bot_name = "dnd_on";
            else if (code == "*79") r.bot_name = "dnd_off";
            else if (code == "*73") r.bot_name = "cfu_off";
            else if (code == "*91") r.bot_name = "cfb_off";
            else if (code == "*93") r.bot_name = "cfna_off";
            else if (code == "*72") r.bot_name = "cfu";
            else if (code == "*90") r.bot_name = "cfb";
            else if (code == "*92") r.bot_name = "cfna";
            else if (code == "*70") r.bot_name = "rec_on";
            else if (code == "*71") r.bot_name = "rec_off";
            else r.kind = RouteResult::NONE;
            if (r.kind == RouteResult::FEATURE) return r;
        }

        int tenant_id = 0;
        const PbxTenant *tn = store_.find_tenant_by_domain(domain);
        if (tn) tenant_id = tn->tenant_id;

        // 1. Direct extension dial ------------------------------------
        const PbxExtension *e = NULL;
        if (!domain.empty()) e = store_.find_by_aor(user + "@" + domain);
        if (!e && tenant_id) e = store_.find_by_extension(user, tenant_id);
        if (!e) e = store_.find_by_extension(user);
        if (e) return build_extension_result(*e);

        // 2. DID mapping ----------------------------------------------
        const PbxDid *d = store_.find_did(user);
        if (d) {
            bool from_ok = d->match_from.empty() || caller.empty() || d->match_from == caller;
            bool to_ok = d->match_to.empty() || d->match_to == user;
            if (from_ok && to_ok) {
            r.matched_did = d->did;
            std::string dtype = d->destination_type;
            std::string dest = d->destination;
            bool holiday = store_.is_holiday(d->tenant_id);
            const PbxTimeRoute *tr = store_.find_active_time_route(d->did, holiday);
            if (tr) {
                dtype = tr->dest_type;
                dest = tr->dest;
            }
            return apply_destination(dtype, dest, d->did, holiday, d->tenant_id);
            } // from_ok && to_ok
        }

        const PbxVoicebot *bot = store_.find_voicebot(caller, user);
        if (bot) {
            r.kind = RouteResult::VOICEBOT;
            r.bot_name = bot->name;
            return r;
        }

        // 3. Nothing matched -- INI routing still owns this call.
        return r;
    }

    // Is this caller one of our own registered extensions? Used to decide
    // whether an outbound call is an internal subscriber (apply CLI, permit
    // checks) or a trunk peer.
    const PbxExtension *identify_caller(const std::string &user,
                                        const std::string &domain) const {
        if (user.empty()) return NULL;
        const PbxExtension *e = NULL;
        if (!domain.empty()) e = store_.find_by_aor(user + "@" + domain);
        if (!e) e = store_.find_by_extension(user);
        return e;
    }

    // Exposed for the qualify (OPTIONS keepalive) timer.
    std::vector<ContactTarget> contacts_for(const PbxExtension &e) const {
        return build_targets(e);
    }

private:
    RouteResult apply_destination(const std::string &dtype,
                                  const std::string &dest,
                                  const std::string &matched_did,
                                  bool holiday = false,
                                  int tenant_id = 0) const {
        RouteResult r;
        r.matched_did = matched_did;
        if (dtype == "extension") {
            const PbxExtension *de = store_.find_by_extension(dest, tenant_id);
            if (!de) de = store_.find_by_extension(dest);
            if (de) {
                RouteResult er = build_extension_result(*de);
                er.matched_did = matched_did;
                return er;
            }
            r.kind = RouteResult::NONE;
            return r;
        }
        if (dtype == "application") {
            r.kind = RouteResult::APPLICATION;
            r.peer_name = dest;
            return r;
        }
        if (dtype == "provider") {
            r.kind = RouteResult::PROVIDER;
            r.peer_name = dest;
            return r;
        }
        if (dtype == "voicemail") {
            r.kind = RouteResult::VOICEMAIL;
            r.mailbox = dest;
            return r;
        }
        if (dtype == "voicebot") {
            r.kind = RouteResult::VOICEBOT;
            r.bot_name = dest;
            return r;
        }
        if (dtype == "ivr") {
            const PbxIvrMenu *m = store_.find_ivr(dest);
            if (m && (holiday || !m->is_open_now()) && !m->closed_dest.empty())
                return apply_destination(m->closed_dest_type, m->closed_dest,
                                         matched_did, holiday, tenant_id);
            r.kind = RouteResult::IVR;
            r.ivr_name = dest;
            return r;
        }
        if (dtype == "queue") {
            r.kind = RouteResult::QUEUE;
            r.queue_name = dest;
            return r;
        }
        return r;
    }

    RouteResult build_extension_result(const PbxExtension &e) const {
        RouteResult r;
        r.extension = &e;
        r.targets = build_targets(e);
        r.kind = r.targets.empty() ? RouteResult::EXTENSION_OFFLINE
                                   : RouteResult::EXTENSION;
        return r;
    }

    std::vector<ContactTarget> build_targets(const PbxExtension &e) const {
        std::vector<ContactTarget> out;
        std::vector<Registrar::Binding> binds = registrar_.lookup(e.aor());
        for (size_t i = 0; i < binds.size(); ++i) {
            const Registrar::Binding &b = binds[i];
            ContactTarget t;
            t.aor         = e.aor();
            t.transport   = b.transport;
            t.contact_uri = b.contact_uri;
            t.user        = uri_user(b.contact_uri);
            if (t.user.empty()) t.user = e.extension;

            if (e.nat_use_source_addr && !b.source_ip.empty()) {
                t.host = b.source_ip;
                t.port = b.source_port ? b.source_port : 5060;
            } else {
                t.host = uri_host(b.contact_uri);
                t.port = uri_port(b.contact_uri);
                if (t.host.empty()) {
                    t.host = b.source_ip;
                    t.port = b.source_port ? b.source_port : 5060;
                }
            }
            if (t.host.empty()) continue;
            out.push_back(t);
        }
        return out;
    }

    // ---- minimal SIP URI field extraction ---------------------------
    // Contact values reach us as raw text; this pulls out user/host/port
    // without dragging in the full parser (which wants a ByteRange owned
    // by a live buffer).
    static std::string strip_uri(const std::string &c) {
        std::string s = c;
        size_t a = s.find('<');
        size_t b = s.find('>');
        if (a != std::string::npos && b != std::string::npos && b > a)
            s = s.substr(a + 1, b - a - 1);
        size_t sc = s.find(';');
        if (sc != std::string::npos) s = s.substr(0, sc);
        size_t colon = s.find(':');
        if (colon != std::string::npos &&
            (s.compare(0, colon, "sip") == 0 || s.compare(0, colon, "sips") == 0))
            s = s.substr(colon + 1);
        return s;
    }
    static std::string uri_user(const std::string &c) {
        std::string s = strip_uri(c);
        size_t at = s.find('@');
        return at == std::string::npos ? std::string() : s.substr(0, at);
    }
    static std::string uri_host(const std::string &c) {
        std::string s = strip_uri(c);
        size_t at = s.find('@');
        if (at != std::string::npos) s = s.substr(at + 1);
        size_t colon = s.rfind(':');
        return colon == std::string::npos ? s : s.substr(0, colon);
    }
    static unsigned short uri_port(const std::string &c) {
        std::string s = strip_uri(c);
        size_t at = s.find('@');
        if (at != std::string::npos) s = s.substr(at + 1);
        size_t colon = s.rfind(':');
        if (colon == std::string::npos) return 5060;
        unsigned long p = strtoul(s.c_str() + colon + 1, NULL, 10);
        return p ? (unsigned short)p : 5060;
    }

    const PbxStore &store_;
    Registrar &registrar_;
};

} // namespace sipgw

#endif // __SIPGW_EXTENSION_ROUTER_HPP
