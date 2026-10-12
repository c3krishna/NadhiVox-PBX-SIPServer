/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// sipgw_app.cpp — SIP B2BUA between Service Provider and Application / virtual SBC.
//
// Topology (no UNS UDP control plane):
//
//   Service Provider  <--- SIP + RTP --->  SIPGW  <--- SIP + RTP --->  App / Telco SBC
//                                              ^
//                                              | optional WSS + WebRTC
//                                           Browser
//
// Run: ./sipgw_app [gateway.ini] [gw_name]

#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <sstream>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <cctype>
#include <cstdio>
#include <netdb.h>
#include <arpa/inet.h>
#include <srtp2/srtp.h>

#include <nitro/IOService.hpp>
#include <nitro/Timer.hpp>
#include <nitro/UDPSocket.hpp>
#include <telephony/SIPAgent.hpp>
#include <telephony/IniConfigLoader.hpp>
#include <telephony/Registrar.hpp>
#include <telephony/RegistrationManager.hpp>
#include <telephony/WSSignalingServer.hpp>
#include <telephony/CallBridge.hpp>
#include <telephony/WebRTCSDPBuilder.hpp>
#include <telephony/RouteSelect.hpp>
#include <telephony/PgDatabase.hpp>
#include <telephony/PbxStore.hpp>
#include <telephony/ExtensionRouter.hpp>
#include <telephony/SipTrunkProfile.hpp>
#include <telephony/MediaApps.hpp>
#include <misc/Helpers.hpp>

using namespace nitro;
using namespace telephony;
using namespace util;

// ---- helpers -------------------------------------------------------------
static std::string br_str(const ByteRange &br) {
    return std::string((const char *)br.begin(), (const char *)br.end());
}

static std::string extract_body(const std::string &msg) {
    size_t p = msg.find("\r\n\r\n");
    return p == std::string::npos ? std::string() : msg.substr(p + 4);
}

static std::string raw_hdr(const std::string &raw, const char *name) {
    return sipgw::raw_header_value(raw, name);
}

static std::string make_tag() {
    char b[16]; snprintf(b, sizeof(b), "%08x", (unsigned)rand());
    return b;
}

static std::string u16_str(unsigned short v) {
    char b[16]; snprintf(b, sizeof(b), "%u", (unsigned)v); return b;
}

static bool resolve_host(const std::string &host, IPAddress &out) {
    struct in_addr a;
    if (inet_pton(AF_INET, host.c_str(), &a) == 1)
        return IPAddress::parse_string(host, out);
    struct hostent *he = gethostbyname(host.c_str());
    if (he && he->h_addr_list[0]) {
        char buf[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, he->h_addr_list[0], buf, sizeof(buf));
        return IPAddress::parse_string(buf, out);
    }
    return false;
}

static std::string build_sip_response(const SIPRequest &req, int code,
                                      const char *reason,
                                      const std::string &extra_headers,
                                      const std::string &body,
                                      const std::string &to_tag) {
    std::ostringstream os;
    os << "SIP/2.0 " << code << " " << reason << "\r\n";
    for (uint32_t i = 0; i < req.via_count; ++i)
        os << "Via: " << br_str(req.via[i]) << "\r\n";
    os << "From: <";
    req.tagged_from.uri.write_without_display_name(os);
    os << ">";
    if (req.tagged_from.tag.begin() != req.tagged_from.tag.end())
        os << ";tag=" << br_str(req.tagged_from.tag);
    os << "\r\nTo: <";
    req.tagged_to.uri.write_without_display_name(os);
    os << ">";
    if (req.tagged_to.tag.begin() != req.tagged_to.tag.end())
        os << ";tag=" << br_str(req.tagged_to.tag);
    else if (!to_tag.empty())
        os << ";tag=" << to_tag;
    os << "\r\nCall-ID: " << br_str(req.call_id) << "\r\n"
       << "CSeq: " << br_str(req.cseq) << "\r\n" << extra_headers;
    if (!body.empty()) os << "Content-Type: application/sdp\r\n";
    os << "Content-Length: " << body.size() << "\r\n\r\n" << body;
    return os.str();
}

static std::string build_ws_invite(const std::string &request_uri,
                                   const std::string &from_user,
                                   const std::string &from_host,
                                   const std::string &to_user,
                                   const std::string &to_host,
                                   const std::string &call_id,
                                   const std::string &from_tag,
                                   const std::string &contact_host,
                                   unsigned short contact_port,
                                   const std::string &sdp) {
    std::ostringstream os;
    os << "INVITE " << request_uri << " SIP/2.0\r\n"
       << "Via: SIP/2.0/WSS " << contact_host << ";branch=z9hG4bK"
       << make_tag() << ";rport\r\n"
       << "From: <sip:" << from_user << "@" << from_host
       << ">;tag=" << from_tag << "\r\n"
       << "To: <sip:" << to_user << "@" << to_host << ">\r\n"
       << "Call-ID: " << call_id << "\r\n"
       << "CSeq: 1 INVITE\r\n"
       << "Contact: <sip:" << from_user << "@" << contact_host << ":"
       << contact_port << ";transport=ws>\r\n"
       << "Content-Type: application/sdp\r\n"
       << "Content-Length: " << sdp.size() << "\r\n\r\n" << sdp;
    return os.str();
}

static std::string build_ws_bye(const std::string &request_uri,
                                const std::string &from, const std::string &to,
                                const std::string &call_id, int cseq,
                                const std::string &host) {
    std::ostringstream os;
    os << "BYE " << request_uri << " SIP/2.0\r\n"
       << "Via: SIP/2.0/WSS " << host << ";branch=z9hG4bK" << make_tag()
       << "\r\nFrom: " << from << "\r\nTo: " << to << "\r\n"
       << "Call-ID: " << call_id << "\r\nCSeq: " << cseq
       << " BYE\r\nContent-Length: 0\r\n\r\n";
    return os.str();
}

static std::string build_ws_ack(const std::string &request_uri,
                                const std::string &from, const std::string &to,
                                const std::string &call_id,
                                const std::string &host) {
    std::ostringstream os;
    os << "ACK " << request_uri << " SIP/2.0\r\n"
       << "Via: SIP/2.0/WSS " << host << ";branch=z9hG4bK" << make_tag()
       << "\r\nFrom: " << from << "\r\nTo: " << to << "\r\n"
       << "Call-ID: " << call_id << "\r\nCSeq: 1 ACK\r\n"
       << "Content-Length: 0\r\n\r\n";
    return os.str();
}

// ---- B2BUA pair (provider <-> application/SBC) ---------------------------
struct B2BPair {
    std::string inbound_id;   // leg that received INVITE
    std::string outbound_id;  // leg we dialed
    bool answered;

    // SIPGW-PBX forwarding context.
    // Extension NAMES are stored, never PbxExtension pointers: the store
    // swaps its maps wholesale on every refresh, so a pointer held across
    // the life of a call would dangle. Every hop re-reads from the store,
    // which also means a forward target edited mid-call takes effect.
    std::string caller;                  // original calling party
    std::string original_called;         // what the caller actually dialled
    std::string current_ext;             // extension currently being rung
    std::string counted_ext;             // extension whose busy counter we hold
    std::vector<std::string> visited;    // loop guard
    int hops;
    Timer::Pointer no_answer_timer;
    std::string ivr_name;
    std::string queue_name;
    bool in_queue;
    size_t queue_idx;
    time_t queue_start;
    int dtmf_feat;           // 0 idle, 1 saw *, 2 xfer, 3 conf, 4 consult dest
    std::string dtmf_buf;
    bool cdr_open;
    std::string conf_id;
    std::string conf_pending;
    std::string consult_id;
    std::string consult_from;
    int tenant_id;

    B2BPair() : answered(false), hops(0), in_queue(false), queue_idx(0),
                queue_start(0), dtmf_feat(0), cdr_open(false), tenant_id(0) {}
};

static const int PBX_MAX_FORWARD_HOPS = 5;

// ============================================================================
struct App {
    IOService::Pointer io;
    sipgw::Config cfg;
    sipgw::Registrar *registrar;
    SIPAgent::Pointer agent;
    std::vector<sipgw::RegistrationManager::Pointer> reg_mgrs;
    sipgw::WSSignalingServer *wss;
    Timer::Pointer expiry_timer;

    // SIPGW-PBX: DB-backed subscriber layer
    sipgw::PgDatabase       *db;
    sipgw::PbxStore          store;
    sipgw::ExtensionRouter  *router;
    sipgw::MediaApps         media;
    Timer::Pointer           refresh_timer;
    Timer::Pointer           qualify_timer;
    unsigned int             options_cseq;

    struct MwiSub {
        std::string mailbox, call_id, from_uri, from_tag, to_tag, contact;
        std::string ip;
        unsigned short port;
        unsigned cseq;
        time_t expiry;
        MwiSub() : port(0), cseq(1), expiry(0) {}
    };
    std::map<std::string, MwiSub> mwi_sub;

    std::map<uint64_t, std::string> ws_conn_aor;
    std::map<uint64_t, std::pair<std::string, unsigned short> > ws_conn_src;   // socket -> source of its REGISTER
    // Browser INVITEs still waiting for their final response (keyed by the browser's Call-ID). The browser hears
    // 180 when the far end rings and 200 + SDP only when it answers; a failure is relayed with its SIP code.
    struct WsPendingInvite {
        uint64_t conn_id;
        std::string raw;        // the INVITE as received (re-parsed to build each response)
        std::string to_tag, contact, answer_sdp;
        bool ringing;
    };
    std::map<std::string, WsPendingInvite> ws_pending;
    // In-dialog details of each browser leg, so the gateway can send it BYE / CANCEL, and the browser leg it is
    // bridged to (browser <-> browser calls between extensions, media relayed bridge to bridge on loopback).
    struct WsDialog {
        uint64_t conn_id;
        bool uac;               // true: we sent the INVITE (callee leg); false: the browser did (caller leg)
        std::string ruri;       // remote target for in-dialog requests
        std::string from, to;   // header values for requests WE send (our tag in From, theirs in To)
        std::string branch;     // our INVITE's Via branch (CANCEL must reuse it)
        std::string invite_to;  // To of our INVITE (no tag), for CANCEL
        std::string peer;       // browser Call-ID of the other leg
        bool answered;
    };
    std::map<std::string, WsDialog> ws_dialog;
    std::map<std::string, uint64_t> aor_ws_conn;
    unsigned short next_webrtc_port;
    unsigned short next_hairpin_port;

    std::map<std::string, sipgw::CallBridge::Pointer> bridge_by_browser;
    std::map<std::string, sipgw::CallBridge::Pointer> bridge_by_sip;

    // SIP-SIP B2BUA: call-id -> peer call-id
    std::map<std::string, std::string> b2b_peer;
    std::map<std::string, B2BPair*> b2b_by_id;
    std::map<std::string, int> ext_active;   // concurrent calls per extension

    App()
        : registrar(NULL), wss(NULL),
          next_webrtc_port(0), next_hairpin_port(40000),
          db(NULL), router(NULL), options_cseq(1) {}
};
static App app;

static void b2b_unlink(const std::string &id) {
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(id);
    if (it == app.b2b_by_id.end()) return;
    B2BPair *p = it->second;
    if (p->no_answer_timer) p->no_answer_timer->cancel();
    if (!p->counted_ext.empty()) {
        std::map<std::string, int>::iterator ci =
            app.ext_active.find(p->counted_ext);
        if (ci != app.ext_active.end() && ci->second > 0) --ci->second;
        p->counted_ext.clear();
    }
    app.b2b_by_id.erase(p->inbound_id);
    if (!p->outbound_id.empty()) app.b2b_by_id.erase(p->outbound_id);
    if (!p->conf_id.empty()) app.b2b_by_id.erase(p->conf_id);
    if (!p->conf_pending.empty()) app.b2b_by_id.erase(p->conf_pending);
    if (!p->consult_id.empty()) app.b2b_by_id.erase(p->consult_id);
    app.media.stop_conference(p->inbound_id);
    app.b2b_peer.erase(p->inbound_id);
    if (!p->outbound_id.empty()) app.b2b_peer.erase(p->outbound_id);
    if (!p->consult_id.empty()) app.b2b_peer.erase(p->consult_id);
    delete p;
}

// Detach only the outbound leg, keeping the pair and the inbound leg alive.
// This is what makes forwarding possible: the caller stays connected while
// we abandon one destination and dial the next.
static void b2b_detach_outbound(B2BPair *p) {
    if (p->outbound_id.empty()) return;
    app.b2b_by_id.erase(p->outbound_id);
    app.b2b_peer.erase(p->outbound_id);
    app.b2b_peer.erase(p->inbound_id);
    p->outbound_id.clear();
    if (!p->counted_ext.empty()) {
        std::map<std::string, int>::iterator ci =
            app.ext_active.find(p->counted_ext);
        if (ci != app.ext_active.end() && ci->second > 0) --ci->second;
        p->counted_ext.clear();
    }
}

static void b2b_attach_outbound(B2BPair *p, const std::string &oid) {
    p->outbound_id = oid;
    app.b2b_by_id[oid] = p;
    app.b2b_peer[p->inbound_id] = oid;
    app.b2b_peer[oid] = p->inbound_id;
}

static void destroy_bridge(sipgw::CallBridge::Pointer b) {
    if (!b) return;
    if (!b->browser_call_id().empty())
        app.bridge_by_browser.erase(b->browser_call_id());
    if (!b->sip_call_id().empty())
        app.bridge_by_sip.erase(b->sip_call_id());
}

static std::string pending_browser_cid(const std::string &sip_call_id) {
    std::map<std::string, sipgw::CallBridge::Pointer>::iterator it = app.bridge_by_sip.find(sip_call_id);
    if (it == app.bridge_by_sip.end()) return std::string();
    std::string bcid = it->second->browser_call_id();
    return app.ws_pending.count(bcid) ? bcid : std::string();
}

static const char *sip_reason(int code) {
    switch (code) {
    case 180: return "Ringing";
    case 183: return "Session Progress";
    case 200: return "OK";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 408: return "Request Timeout";
    case 480: return "Temporarily Unavailable";
    case 486: return "Busy Here";
    case 487: return "Request Terminated";
    case 488: return "Not Acceptable Here";
    case 500: return "Server Internal Error";
    case 503: return "Service Unavailable";
    case 600: return "Busy Everywhere";
    case 603: return "Decline";
    default:  return code >= 600 ? "Global Failure" : code >= 500 ? "Server Error" : "Request Failed";
    }
}

// Answer a held browser INVITE: provisional (1xx) keeps it pending, a final code (>= 200) completes it.
static void ws_pending_reply(const std::string &browser_cid, int code) {
    std::map<std::string, App::WsPendingInvite>::iterator it = app.ws_pending.find(browser_cid);
    if (it == app.ws_pending.end()) return;
    App::WsPendingInvite &pi = it->second;
    if (code < 200 && pi.ringing) return;
    SIPRequest req; SIPError err;
    if (app.wss && parse_sip_request(misc::string_to_bytes(pi.raw), req, err)) {
        bool ok = (code == 200);
        app.wss->send(pi.conn_id, build_sip_response(req, code, sip_reason(code),
            ok ? pi.contact : std::string(), ok ? pi.answer_sdp : std::string(), pi.to_tag));
    }
    if (code < 200) pi.ringing = true;
    else app.ws_pending.erase(it);
    if (code == 200) {
        std::map<std::string, App::WsDialog>::iterator d = app.ws_dialog.find(browser_cid);
        if (d != app.ws_dialog.end()) d->second.answered = true;
    }
}

static void ws_send_in_dialog(const std::string &bcid, const char *method, const std::string &branch, int cseq) {
    std::map<std::string, App::WsDialog>::iterator it = app.ws_dialog.find(bcid);
    if (it == app.ws_dialog.end() || !app.wss) return;
    const App::WsDialog &d = it->second;
    std::string host = telephony::advertise(app.cfg.local_sip_ip);
    bool cancel = (std::string(method) == "CANCEL");
    std::ostringstream os;
    os << method << " " << d.ruri << " SIP/2.0\r\n"
       << "Via: SIP/2.0/WSS " << host << ";branch=" << (branch.empty() ? "z9hG4bK" + make_tag() : branch) << "\r\n"
       << "Max-Forwards: 70\r\n"
       << "From: " << d.from << "\r\n"
       << "To: " << (cancel ? d.invite_to : d.to) << "\r\n"
       << "Call-ID: " << bcid << "\r\n"
       << "CSeq: " << cseq << " " << method << "\r\n"
       << "Content-Length: 0\r\n\r\n";
    app.wss->send(d.conn_id, os.str());
}

// End one browser leg from the gateway side: a held caller INVITE gets `code`, an unanswered callee INVITE a
// CANCEL, an answered leg a BYE. The bridge and dialog are dropped.
static void ws_end_leg(const std::string &bcid, int code) {
    if (app.ws_pending.count(bcid)) ws_pending_reply(bcid, code);
    std::map<std::string, App::WsDialog>::iterator it = app.ws_dialog.find(bcid);
    if (it != app.ws_dialog.end()) {
        if (it->second.answered) ws_send_in_dialog(bcid, "BYE", "", 2);
        else if (it->second.uac) ws_send_in_dialog(bcid, "CANCEL", it->second.branch, 1);
        app.ws_dialog.erase(bcid);
    }
    std::map<std::string, sipgw::CallBridge::Pointer>::iterator b = app.bridge_by_browser.find(bcid);
    if (b != app.bridge_by_browser.end()) destroy_bridge(b->second);
}

// The browser leg `bcid` is gone (BYE / CANCEL / error / socket closed): end the leg it was bridged to.
static void ws_end_peer_of(const std::string &bcid, int code) {
    std::map<std::string, App::WsDialog>::iterator it = app.ws_dialog.find(bcid);
    if (it == app.ws_dialog.end()) return;
    std::string peer = it->second.peer;
    app.ws_dialog.erase(it);
    if (!peer.empty()) ws_end_leg(peer, code);
}

// SIP final code for a call that ended before it was answered
static int code_for_cause(const std::string &cause, const std::string &text) {
    std::string t = cause + " " + text;
    for (size_t i = 0; i + 3 <= t.size(); ++i) {
        if (isdigit((unsigned char)t[i]) && isdigit((unsigned char)t[i + 1]) && isdigit((unsigned char)t[i + 2]) &&
            (i == 0 || !isdigit((unsigned char)t[i - 1])) && (i + 3 == t.size() || !isdigit((unsigned char)t[i + 3]))) {
            int c = atoi(t.substr(i, 3).c_str());
            if (c >= 400 && c < 700) return c;
        }
    }
    return 480;
}

// Browser-facing media socket. Under 1:1 NAT (public_ip set) it must bind the real interface address
// local_sip_ip (local_media_ip is the internal hairpin address, e.g. 127.0.0.1); peers are told advertise(...).
static std::string webrtc_media_bind_ip() {
    if (!app.cfg.webrtc.media_ip.empty()) return app.cfg.webrtc.media_ip;
    if (!app.cfg.public_ip.empty()) return app.cfg.local_sip_ip;
    return app.cfg.local_media_ip.empty() ? app.cfg.local_sip_ip : app.cfg.local_media_ip;
}

static sipgw::CallBridge::Pointer alloc_bridge(uint64_t ws_conn) {
    if (!app.cfg.webrtc.present) return sipgw::CallBridge::Pointer();
    if (app.next_webrtc_port < (unsigned short)app.cfg.webrtc.rtp_port_start)
        app.next_webrtc_port = (unsigned short)app.cfg.webrtc.rtp_port_start;
    if (app.next_webrtc_port >= (unsigned short)app.cfg.webrtc.rtp_port_end)
        app.next_webrtc_port = (unsigned short)app.cfg.webrtc.rtp_port_start;

    unsigned short wport = app.next_webrtc_port;
    app.next_webrtc_port = (unsigned short)(app.next_webrtc_port + 2);
    unsigned short hport = app.next_hairpin_port++;

    std::string bind_ip = webrtc_media_bind_ip();
    sipgw::CallBridge::Pointer b =
        new sipgw::CallBridge(app.io, app.cfg.webrtc, bind_ip, wport, hport);
    if (!b->open()) return sipgw::CallBridge::Pointer();
    b->set_ws_conn(ws_conn);
    return b;
}

static bool peer_from_application(const sipgw::ApplicationPeerConfig &ap,
                                  IPAddress &out_ip, unsigned short &out_port,
                                  std::string &domain) {
    std::string host = ap.outbound_host.empty() ? ap.host : ap.outbound_host;
    out_port = ap.outbound_port ? ap.outbound_port : ap.port;
    domain = ap.domain.empty() ? host : ap.domain;
    return resolve_host(host, out_ip);
}

static bool peer_from_provider(const sipgw::ServiceProviderConfig &sp,
                               IPAddress &out_ip, unsigned short &out_port,
                               std::string &domain) {
    std::string host = sp.outbound_proxy_host.empty()
                     ? sp.sip_proxy_host : sp.outbound_proxy_host;
    out_port = sp.outbound_proxy_host.empty()
             ? sp.sip_proxy_port : sp.outbound_proxy_port;
    domain = sp.sip_domain.empty() ? host : sp.sip_domain;
    return resolve_host(host, out_ip);
}

static bool resolve_provider(IPAddress &out_ip, unsigned short &out_port,
                             std::string &domain) {
    sipgw::RouteDecision d = sipgw::select_route(app.cfg, "", "provider");
    if (!d.ok || !d.provider) return false;
    return peer_from_provider(*d.provider, out_ip, out_port, domain);
}

static bool resolve_application(IPAddress &out_ip, unsigned short &out_port,
                                std::string &domain) {
    sipgw::RouteDecision d = sipgw::select_route(app.cfg, "", "application");
    if (!d.ok || !d.app) return false;
    return peer_from_application(*d.app, out_ip, out_port, domain);
}

// Place outbound SIP INVITE toward a peer; RTP relay = inbound leg inject.
static std::string dial_sip_peer(const IPAddress &peer_ip,
                                 unsigned short peer_port,
                                 const std::string &domain,
                                 const std::string &called,
                                 const std::string &caller,
                                 const EndPoint &rtp_relay_toward_inbound,
                                 const sipgw::ServiceProviderConfig *sp = NULL) {
    if (sp)
        sipgw::apply_trunk_globals(*sp, app.cfg.sip_gw_type);
    static std::string scheme = "sip";
    static std::string called_s, caller_s, domain_s, host_s;
    called_s = called;
    caller_s = caller.empty() ? "sipgw" : caller;
    domain_s = domain;
    host_s = telephony::advertise(app.cfg.local_sip_ip);

    SIPURI remote_uri(misc::string_to_bytes(scheme),
                      misc::string_to_bytes(called_s),
                      misc::string_to_bytes(domain_s), 0, ByteRange());
    SIPURI local_uri(misc::string_to_bytes(scheme),
                     misc::string_to_bytes(caller_s),
                     misc::string_to_bytes(domain_s), 0, ByteRange());
    SIPURI contact_uri(misc::string_to_bytes(scheme),
                       misc::string_to_bytes(caller_s),
                       misc::string_to_bytes(host_s), 0, ByteRange());

    return app.agent->make_call(EndPoint(peer_ip, peer_port),
                                remote_uri, local_uri,
                                rtp_relay_toward_inbound, contact_uri);
}

// ---- SIPGW-PBX: call forwarding ------------------------------------------
//
// Order of evaluation for an inbound call to an extension:
//   DND            -> treated as busy, follows cf_busy
//   cf_unconditional -> forwarded immediately, phone is never rung
//   no binding     -> cf_unreachable
//   at call_limit  -> cf_busy
//   otherwise      -> ring, arm the no-answer timer
//
// Then, driven by what the endpoint does:
//   486/600/603    -> cf_busy
//   408/480/503/other 4xx-6xx -> cf_unreachable
//   timer expiry   -> CANCEL the leg, then cf_no_answer
//
// Guards: at most PBX_MAX_FORWARD_HOPS hops, and a target already visited
// on this call is refused. Two extensions forwarding to each other is a
// configuration people really do create by accident, and without both
// guards it becomes an unbounded INVITE loop.

struct CfTargets {
    bool        found;
    bool        dnd;
    std::string cfu, cfb, cfna, cfun;
    int         no_answer_seconds;
    int         call_limit;
    CfTargets() : found(false), dnd(false),
                  no_answer_seconds(20), call_limit(0) {}
};

// Always re-read from the store; never cache a PbxExtension pointer.
static CfTargets cf_for(const std::string &ext) {
    CfTargets t;
    if (!app.store.loaded()) return t;
    const sipgw::PbxExtension *e = app.store.find_by_extension(ext);
    if (!e) return t;
    t.found = true;
    t.dnd   = e->dnd;
    t.cfu   = e->cf_unconditional;
    t.cfb   = e->cf_busy;
    t.cfna  = e->cf_no_answer;
    t.cfun  = e->cf_unreachable;
    t.no_answer_seconds = e->no_answer_seconds;
    t.call_limit = e->call_limit;
    return t;
}

static bool pbx_dial_target(B2BPair *p, const std::string &target);
static bool pbx_try_forward(B2BPair *p, const std::string &target,
                            const char *reason, bool cancel_current = true);
static void pbx_no_answer_expired(std::string inbound_id);
static bool pbx_queue_ring(B2BPair *p);
static void pbx_queue_retry(std::string inbound_id);
static bool pbx_blind_transfer(const std::string &from_leg, const std::string &target);
static bool pbx_conference_invite(const std::string &from_leg, const std::string &target);
static bool pbx_attended_start(const std::string &from_leg, const std::string &target);
static bool pbx_attended_complete(const std::string &from_leg);
static bool pbx_attended_cancel(const std::string &from_leg);
static bool pbx_attended_from_refer(const std::string &from_leg,
                                    const std::string &refer_to);
static void pbx_send_mwi(const std::string &mailbox);
static void pbx_on_vm_file(const std::string &mailbox, const std::string &path,
                           bool added);
static bool on_subscribe(const SIPRequest &request, const ByteRange &raw,
                         const EndPoint &from, std::string &response_out);
static void pbx_maybe_record(B2BPair *p, const std::string &called);
static bool pbx_apply_feature(const std::string &ext, const std::string &action,
                              const std::string &dest);
static void pbx_cdr_start(B2BPair *p);
static void pbx_maybe_record(B2BPair *p, const std::string &called) {
    if (!p) return;
    const sipgw::PbxExtension *callee = app.store.find_by_extension(called);
    const sipgw::PbxExtension *caller = app.store.find_by_extension(p->caller);
    if (!(callee && callee->record_calls) && !(caller && caller->record_calls))
        return;
    int tid = 1;
    if (callee) tid = callee->tenant_id;
    else if (caller) tid = caller->tenant_id;
    app.media.start_recording(p->inbound_id, tid, p->caller, called);
}
static void pbx_cdr_end(const std::string &call_id, const char *disp);
static void pbx_webhook_enqueue(const char *ev,
                                const std::string &call_id,
                                const std::string &caller,
                                const std::string &callee,
                                const char *disp,
                                const std::string &rec_path);

static void pbx_arm_no_answer(B2BPair *p, int seconds) {
    if (seconds <= 0) return;
    if (!p->no_answer_timer) p->no_answer_timer = new Timer(app.io);
    p->no_answer_timer->expires_from_now(Timing::seconds(seconds));
    p->no_answer_timer->wait(boost::bind(&pbx_no_answer_expired,
                                         p->inbound_id));
}

static bool pbx_try_forward(B2BPair *p, const std::string &target,
                            const char *reason, bool cancel_current)
{
    if (target.empty()) return false;
    if (p->hops >= PBX_MAX_FORWARD_HOPS) {
        std::cerr << "\n[PBX] " << reason << " to " << target
                  << " refused: hop limit (" << PBX_MAX_FORWARD_HOPS
                  << ") reached" << std::flush;
        return false;
    }
    for (size_t i = 0; i < p->visited.size(); ++i) {
        if (p->visited[i] == target) {
            std::cerr << "\n[PBX] " << reason << " to " << target
                      << " refused: forwarding loop detected" << std::flush;
            return false;
        }
    }

    // Abandon whatever we were ringing. Detaching before end_call() means
    // the resulting failure/ended callbacks find no pair for that leg and
    // therefore cannot tear down the inbound caller we are still holding.
    if (!p->outbound_id.empty()) {
        std::string old_leg = p->outbound_id;
        b2b_detach_outbound(p);
        // Only CANCEL a leg that is still alive. A leg that just returned
        // a 4xx final is already tearing itself down, and ending it twice
        // walks a session that has left its state machine.
        if (cancel_current) app.agent->end_call(old_leg);
    }
    if (p->no_answer_timer) p->no_answer_timer->cancel();

    p->hops++;
    p->visited.push_back(target);
    std::cout << "\n[PBX] " << reason << ": " << p->original_called
              << " -> " << target << " (hop " << p->hops << ")" << std::flush;
    return pbx_dial_target(p, target);
}

// Dial one destination for this call. Returns false when nothing could be
// reached and no further forward applies -- the caller then releases.
static bool pbx_dial_target(B2BPair *p, const std::string &target) {
    if (!app.router || !app.store.loaded()) return false;

    EndPoint inj_in = app.agent->app_inject_rtp_end_point(p->inbound_id);
    if (inj_in.port() == 0) {
        std::cerr << "\n[PBX] inbound RTP inject unavailable" << std::flush;
        return false;
    }

    sipgw::RouteResult rr = app.router->route(target, "");

    // ---- extension destinations, with feature evaluation ----
    if (rr.kind == sipgw::RouteResult::EXTENSION ||
        rr.kind == sipgw::RouteResult::EXTENSION_OFFLINE) {

        std::string ext = rr.extension->extension;
        CfTargets t = cf_for(ext);

        if (t.dnd) {
            std::cout << "\n[PBX] " << ext << " is DND" << std::flush;
            return pbx_try_forward(p, t.cfb, "CFB(dnd)");
        }
        if (!t.cfu.empty())
            return pbx_try_forward(p, t.cfu, "CFU");

        if (rr.kind == sipgw::RouteResult::EXTENSION_OFFLINE) {
            std::cout << "\n[PBX] " << ext << " has no live binding"
                      << std::flush;
            return pbx_try_forward(p, t.cfun, "CF-UNREACHABLE");
        }
        if (t.call_limit > 0 && app.ext_active[ext] >= t.call_limit) {
            std::cout << "\n[PBX] " << ext << " at call limit ("
                      << t.call_limit << ")" << std::flush;
            return pbx_try_forward(p, t.cfb, "CFB(limit)");
        }

        const sipgw::ContactTarget *pick = NULL;
        for (size_t i = 0; i < rr.targets.size(); ++i)
            if (!rr.targets[i].is_webrtc()) { pick = &rr.targets[i]; break; }
        if (!pick) return pbx_try_forward(p, t.cfun, "CF-UNREACHABLE");

        IPAddress peer_ip;
        if (!resolve_host(pick->host, peer_ip))
            return pbx_try_forward(p, t.cfun, "CF-UNREACHABLE");

        std::string oid = dial_sip_peer(peer_ip, pick->port, pick->host,
                                        pick->user, p->caller, inj_in);
        if (oid.empty())
            return pbx_try_forward(p, t.cfun, "CF-UNREACHABLE");

        b2b_attach_outbound(p, oid);
        p->current_ext = ext;
        p->counted_ext = ext;
        app.ext_active[ext] += 1;
        pbx_arm_no_answer(p, t.no_answer_seconds);

        std::cout << "\n[PBX] " << p->inbound_id << " -> extension "
                  << pick->aor << " via " << pick->host << ":" << pick->port
                  << " (" << pick->transport << ") call=" << oid << std::flush;
        return true;
    }

    // ---- DID mapped to a configured peer ----
    if (rr.kind == sipgw::RouteResult::APPLICATION ||
        rr.kind == sipgw::RouteResult::PROVIDER) {
        bool to_app = (rr.kind == sipgw::RouteResult::APPLICATION);
        const sipgw::ApplicationPeerConfig *ap =
            to_app ? app.cfg.find_application(rr.peer_name) : NULL;
        const sipgw::ServiceProviderConfig *sp =
            to_app ? NULL : app.cfg.find_provider(rr.peer_name);
        if (!sp && !to_app && app.store.loaded())
            sp = app.store.find_provider_by_name(rr.peer_name);
        if (!ap && !sp) return false;
        IPAddress peer_ip; unsigned short peer_port = 5060; std::string dom;
        bool ok = to_app ? peer_from_application(*ap, peer_ip, peer_port, dom)
                         : peer_from_provider(*sp, peer_ip, peer_port, dom);
        if (!ok) return false;
        std::string oid = dial_sip_peer(peer_ip, peer_port, dom,
                                        target, p->caller, inj_in, sp);
        if (oid.empty()) return false;
        b2b_attach_outbound(p, oid);
        p->current_ext.clear();
        std::cout << "\n[PBX] " << p->inbound_id << " -> "
                  << (to_app ? "application:" : "provider:") << rr.peer_name
                  << " call=" << oid << std::flush;
        return true;
    }

    if (rr.kind == sipgw::RouteResult::VOICEMAIL) {
        return app.media.start_voicemail(p->inbound_id,
            rr.extension ? rr.extension->tenant_id : 1,
            rr.mailbox.empty() ? target : rr.mailbox, p->caller, !p->answered);
    }
    if (rr.kind == sipgw::RouteResult::VM_RETRIEVE) {
        std::string mb = rr.mailbox.empty() ? p->caller : rr.mailbox;
        const sipgw::PbxVmBox *box = app.store.find_vm_box(mb);
        return app.media.start_vm_retrieve(p->inbound_id, 1, mb,
            box ? box->pin : "1234",
            box ? box->paths : std::vector<std::string>(),
            box ? box->message_ids : std::vector<long>(), !p->answered);
    }
    if (rr.kind == sipgw::RouteResult::VOICEBOT) {
        const sipgw::PbxVoicebot *bot = app.store.find_voicebot_by_name(rr.bot_name);
        return app.media.start_voicebot(p->inbound_id, bot ? bot->tenant_id : 1,
            rr.bot_name, bot ? bot->stt_url : "", bot ? bot->tts_url : "",
            p->caller, target, !p->answered);
    }
    if (rr.kind == sipgw::RouteResult::IVR) {
        p->ivr_name = rr.ivr_name;
        const sipgw::PbxIvrMenu *m = app.store.find_ivr(rr.ivr_name);
        return app.media.start_ivr(p->inbound_id, m ? m->tenant_id : 1,
            rr.ivr_name, m ? m->timeout_seconds : 12, !p->answered,
            m ? m->prompt_path : "");
    }
    if (rr.kind == sipgw::RouteResult::QUEUE) {
        p->queue_name = rr.queue_name;
        p->in_queue = true;
        p->answered = true;
        p->queue_start = time(NULL);
        const sipgw::PbxQueue *q = app.store.find_queue(rr.queue_name);
        int to = q ? q->timeout_seconds : 60;
        app.media.start_moh(p->inbound_id, to, !p->answered);
        return pbx_queue_ring(p) || true; // stay on MOH even if nobody is free
    }

    // ---- external number: tenant SIP trunk (admin panel), not INI ----
    const sipgw::ServiceProviderConfig *sp = NULL;
    if (app.store.loaded())
        sp = app.store.pick_trunk(p->tenant_id, target);
    if (!sp) {
        sipgw::RouteDecision d = sipgw::select_route(app.cfg, target, "provider");
        if (d.ok) sp = d.provider;
    }
    if (!sp) return false;
    IPAddress peer_ip; unsigned short peer_port = 5060; std::string dom;
    if (!peer_from_provider(*sp, peer_ip, peer_port, dom)) return false;
    std::string oid = dial_sip_peer(peer_ip, peer_port, dom,
                                    target, p->caller, inj_in, sp);
    if (oid.empty()) return false;
    b2b_attach_outbound(p, oid);
    p->current_ext.clear();
    std::cout << "\n[PBX] " << p->inbound_id << " -> external " << target
              << " via provider:" << sp->sp_name << " call=" << oid << std::flush;
    return true;
}

static bool pbx_apply_ivr_dest(B2BPair *p, const std::string &dtype,
                               const std::string &dest) {
    if (!p || dest.empty()) return false;
    p->answered = true;
    if (dtype == "voicemail")
        return app.media.start_voicemail(p->inbound_id, 1, dest, p->caller, false);
    if (dtype == "ivr") {
        p->ivr_name = dest;
        const sipgw::PbxIvrMenu *m = app.store.find_ivr(dest);
        return app.media.start_ivr(p->inbound_id, m ? m->tenant_id : 1, dest,
                                   m ? m->timeout_seconds : 12, false,
                                   m ? m->prompt_path : "");
    }
    return pbx_dial_target(p, dest);
}

static bool pbx_apply_feature(const std::string &ext, const std::string &action,
                             const std::string &dest) {
    if (ext.empty() || action.empty()) return false;
    bool ok = false;
    if (action == "dnd_on") ok = app.store.patch_dnd(ext, true);
    else if (action == "dnd_off") ok = app.store.patch_dnd(ext, false);
    else if (action == "rec_on") ok = app.store.patch_record(ext, true);
    else if (action == "rec_off") ok = app.store.patch_record(ext, false);
    else if (action == "cfu_off") ok = app.store.patch_cf(ext, "cfu", "");
    else if (action == "cfb_off") ok = app.store.patch_cf(ext, "cfb", "");
    else if (action == "cfna_off") ok = app.store.patch_cf(ext, "cfna", "");
    else if (action == "cfu" || action == "cfb" || action == "cfna")
        ok = app.store.patch_cf(ext, action.c_str(), dest);
    if (!ok) return false;
    std::cout << "\n[FEATURE] " << ext << " " << action;
    if (!dest.empty()) std::cout << " dest=" << dest;
    std::cout << std::flush;
    if (!app.db) return true;
    std::string e = app.db->quote(ext);
    std::string d = app.db->quote(dest);
    char sql[1024];
    sql[0] = 0;
    if (action == "dnd_on")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET dnd = TRUE WHERE extension = %s", e.c_str());
    else if (action == "dnd_off")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET dnd = FALSE WHERE extension = %s", e.c_str());
    else if (action == "rec_on")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET record_calls = TRUE WHERE extension = %s",
            e.c_str());
    else if (action == "rec_off")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET record_calls = FALSE WHERE extension = %s",
            e.c_str());
    else if (action == "cfu_off")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET cf_unconditional = '' WHERE extension = %s",
            e.c_str());
    else if (action == "cfb_off")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET cf_busy = '' WHERE extension = %s", e.c_str());
    else if (action == "cfna_off")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET cf_no_answer = '' WHERE extension = %s",
            e.c_str());
    else if (action == "cfu")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET cf_unconditional = %s WHERE extension = %s",
            d.c_str(), e.c_str());
    else if (action == "cfb")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET cf_busy = %s WHERE extension = %s",
            d.c_str(), e.c_str());
    else if (action == "cfna")
        snprintf(sql, sizeof(sql),
            "UPDATE pbx_extension SET cf_no_answer = %s WHERE extension = %s",
            d.c_str(), e.c_str());
    if (sql[0]) app.db->exec_async(sql);
    return true;
}

static void on_media_app_done(const std::string &call_id,
                              const std::string &action,
                              const std::string &target) {
    if (action == "hangup") {
        if (app.agent) app.agent->end_call(call_id);
        return;
    }
    if (action == "cfu" || action == "cfb" || action == "cfna") {
        std::map<std::string, B2BPair*>::iterator fit = app.b2b_by_id.find(call_id);
        if (fit == app.b2b_by_id.end()) return;
        B2BPair *fp = fit->second;
        if (!pbx_apply_feature(fp->caller, action, target)) {
            if (app.agent) app.agent->end_call(call_id);
            return;
        }
        app.media.start_feature(call_id, fp->caller, action, target, false);
        return;
    }
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(call_id);
    if (it == app.b2b_by_id.end()) return;
    B2BPair *p = it->second;
    if (action == "queue_overflow") {
        p->in_queue = false;
        const sipgw::PbxQueue *q = app.store.find_queue(p->queue_name);
        std::string dtype = q ? q->overflow_dest_type : "voicemail";
        std::string dest = q ? q->overflow_dest : std::string("1001");
        std::cout << "\n[QUEUE] overflow " << p->queue_name << " -> "
                  << dtype << ":" << dest << std::flush;
        if (!pbx_apply_ivr_dest(p, dtype, dest) && app.agent)
            app.agent->end_call(call_id);
        return;
    }
    const sipgw::PbxIvrMenu *m = app.store.find_ivr(p->ivr_name);
    std::string dtype, dest;
    if (action == "digit") {
        char d = target.empty() ? 0 : target[0];
        const sipgw::PbxIvrOption *o = m ? m->option_for(d) : NULL;
        if (!o) {
            std::cout << "\n[IVR] unknown digit '" << target << "' on "
                      << p->ivr_name << std::flush;
            if (m)
                app.media.start_ivr(call_id, m->tenant_id, p->ivr_name,
                                    m->timeout_seconds, false, m->prompt_path);
            return;
        }
        dtype = o->dest_type;
        dest = o->dest;
        std::cout << "\n[IVR] " << call_id << " digit=" << target
                  << " -> " << dtype << ":" << dest << std::flush;
    } else if (action == "timeout") {
        if (!m) {
            if (app.agent) app.agent->end_call(call_id);
            return;
        }
        dtype = m->timeout_dest_type;
        dest = m->timeout_dest;
        std::cout << "\n[IVR] " << call_id << " timeout -> " << dtype
                  << ":" << dest << std::flush;
    } else {
        return;
    }
    if (!pbx_apply_ivr_dest(p, dtype, dest)) {
        if (app.agent) app.agent->end_call(call_id);
    }
}

static void pbx_cdr_start(B2BPair *p) {
    if (!p || !app.db || p->cdr_open) return;
    p->cdr_open = true;
    std::string cid = app.db->quote(p->inbound_id);
    std::string from = app.db->quote(p->caller);
    std::string to = app.db->quote(p->original_called);
    char sql[1024];
    snprintf(sql, sizeof(sql),
        "INSERT INTO pbx_cdr (tenant_id, call_id, caller, callee, disposition) "
        "VALUES (1, %s, %s, %s, 'trying')",
        cid.c_str(), from.c_str(), to.c_str());
    app.db->exec_async(sql);
    pbx_webhook_enqueue("call.start", p->inbound_id, p->caller,
                        p->original_called, "trying", "");
}

static void pbx_cdr_end(const std::string &call_id, const char *disp) {
    if (!app.db) return;
    std::string cid = app.db->quote(call_id);
    std::string d = app.db->quote(disp ? disp : "ended");
    char sql[1024];
    snprintf(sql, sizeof(sql),
        "UPDATE pbx_cdr SET ended_at = now(), "
        "duration_sec = GREATEST(0, EXTRACT(EPOCH FROM (now() - started_at))::int), "
        "disposition = %s WHERE call_id = %s AND ended_at IS NULL",
        d.c_str(), cid.c_str());
    app.db->exec_async(sql);
}

static void pbx_webhook_enqueue(const char *ev,
                                const std::string &call_id,
                                const std::string &caller,
                                const std::string &callee,
                                const char *disp,
                                const std::string &rec_path) {
    if (!app.db || !ev) return;
    std::string et = app.db->quote(ev);
    std::string cid = app.db->quote(call_id);
    std::string from = app.db->quote(caller);
    std::string to = app.db->quote(callee);
    std::string d = app.db->quote(disp ? disp : "");
    std::string rec = app.db->quote(rec_path);
    char sql[2048];
    snprintf(sql, sizeof(sql),
        "INSERT INTO pbx_webhook_event "
        "(event_type, call_id, caller, callee, disposition, recording_path) "
        "VALUES (%s, %s, %s, %s, %s, %s)",
        et.c_str(), cid.c_str(), from.c_str(), to.c_str(), d.c_str(), rec.c_str());
    app.db->exec_async(sql);
}

static std::string refer_to_user(const std::string &h) {
    std::string s = h;
    size_t a = s.find('<');
    size_t b = s.find('>');
    if (a != std::string::npos && b != std::string::npos && b > a)
        s = s.substr(a + 1, b - a - 1);
    size_t sc = s.find(';');
    if (sc != std::string::npos) s = s.substr(0, sc);
    size_t col = s.find(':');
    if (col != std::string::npos &&
        (s.compare(0, col, "sip") == 0 || s.compare(0, col, "sips") == 0))
        s = s.substr(col + 1);
    size_t at = s.find('@');
    if (at != std::string::npos) s = s.substr(0, at);
    while (!s.empty() && (s[0] == ' ' || s[0] == '\t')) s.erase(0, 1);
    return sipgw::pbx_sip_unescape(s);
}

static std::string refer_replaces_cid(const std::string &h) {
    std::string s = sipgw::pbx_sip_unescape(h);
    size_t p = s.find("Replaces=");
    if (p == std::string::npos) p = s.find("replaces=");
    if (p == std::string::npos) return "";
    s = s.substr(p + 9);
    size_t e = s.find_first_of(">& \t,");
    if (e != std::string::npos) s = s.substr(0, e);
    size_t sc = s.find(';');
    if (sc != std::string::npos) s = s.substr(0, sc);
    return s;
}

static B2BPair *pbx_pair(const std::string &id) {
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(id);
    return it == app.b2b_by_id.end() ? NULL : it->second;
}

static bool pbx_blind_transfer(const std::string &from_leg, const std::string &target) {
    if (target.empty() || !app.agent) return false;
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(from_leg);
    if (it == app.b2b_by_id.end()) return false;
    B2BPair *p = it->second;
    if (!p->answered) return false;
    if (from_leg == p->inbound_id && !p->outbound_id.empty()) {
        std::string a = p->inbound_id, b = p->outbound_id;
        p->inbound_id = b;
        p->outbound_id = a;
    }
    std::string xfer = p->outbound_id;
    if (xfer.empty()) return false;
    b2b_detach_outbound(p);
    app.agent->end_call(xfer);
    p->answered = true;
    p->in_queue = false;
    app.media.stop_app(p->inbound_id);
    std::cout << "\n[XFER] " << from_leg << " blind -> " << target << std::flush;
    return pbx_dial_target(p, target);
}

static void pbx_restore_hairpin(B2BPair *p) {
    if (!p || !app.agent || p->inbound_id.empty() || p->outbound_id.empty()) return;
    EndPoint inj_out = app.agent->app_inject_rtp_end_point(p->outbound_id);
    EndPoint inj_in = app.agent->app_inject_rtp_end_point(p->inbound_id);
    if (inj_out.port() != 0) app.agent->set_rtp_relay(p->inbound_id, inj_out);
    if (inj_in.port() != 0) app.agent->set_rtp_relay(p->outbound_id, inj_in);
}

static std::string pbx_other_leg(B2BPair *p, const std::string &leg) {
    if (!p) return "";
    if (leg == p->inbound_id) return p->outbound_id;
    if (leg == p->outbound_id) return p->inbound_id;
    return "";
}

static bool pbx_attended_start(const std::string &from_leg, const std::string &target) {
    if (target.empty() || !app.agent || !app.router) return false;
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(from_leg);
    if (it == app.b2b_by_id.end()) return false;
    B2BPair *p = it->second;
    if (!p->answered || p->outbound_id.empty()) return false;
    if (!p->consult_id.empty() || !p->conf_id.empty() || !p->conf_pending.empty())
        return false;
    sipgw::RouteResult rr = app.router->route(target, "");
    if (rr.kind != sipgw::RouteResult::EXTENSION || rr.targets.empty()) return false;
    const sipgw::ContactTarget *pick = NULL;
    for (size_t i = 0; i < rr.targets.size(); ++i)
        if (!rr.targets[i].is_webrtc()) { pick = &rr.targets[i]; break; }
    if (!pick) return false;
    IPAddress peer_ip;
    if (!resolve_host(pick->host, peer_ip)) return false;
    std::string held = pbx_other_leg(p, from_leg);
    if (!held.empty()) {
        app.agent->set_rtp_relay(held, EndPoint());
        app.media.start_moh(held, 120, false);
    }
    app.agent->set_rtp_relay(from_leg, EndPoint());
    EndPoint inj = app.agent->app_inject_rtp_end_point(from_leg);
    std::string oid = dial_sip_peer(peer_ip, pick->port, pick->host,
                                    pick->user, p->caller, inj);
    if (oid.empty()) {
        if (!held.empty()) {
            app.media.stop_app(held);
            pbx_restore_hairpin(p);
        }
        return false;
    }
    p->consult_id = oid;
    p->consult_from = from_leg;
    app.b2b_by_id[oid] = p;
    std::cout << "\n[XFER] attended consult " << from_leg << " -> " << target
              << " call=" << oid << std::flush;
    return true;
}

static bool pbx_attended_complete(const std::string &from_leg) {
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(from_leg);
    if (it == app.b2b_by_id.end()) return false;
    B2BPair *p = it->second;
    if (p->consult_id.empty()) return false;
    std::string xfer = p->consult_from.empty() ? from_leg : p->consult_from;
    std::string held = pbx_other_leg(p, xfer);
    std::string consult = p->consult_id;
    app.media.stop_app(held);
    app.media.stop_app(xfer);
    p->consult_id.clear();
    p->consult_from.clear();
    app.b2b_by_id.erase(xfer);
    app.b2b_peer.erase(xfer);
    if (!held.empty()) app.b2b_peer.erase(held);
    app.b2b_peer.erase(consult);
    p->inbound_id = held.empty() ? p->inbound_id : held;
    p->outbound_id = consult;
    app.b2b_by_id[p->inbound_id] = p;
    app.b2b_by_id[consult] = p;
    app.b2b_peer[p->inbound_id] = consult;
    app.b2b_peer[consult] = p->inbound_id;
    if (app.agent) {
        EndPoint inj_c = app.agent->app_inject_rtp_end_point(consult);
        EndPoint inj_h = app.agent->app_inject_rtp_end_point(p->inbound_id);
        if (inj_c.port() != 0) app.agent->set_rtp_relay(p->inbound_id, inj_c);
        if (inj_h.port() != 0) app.agent->set_rtp_relay(consult, inj_h);
        app.agent->end_call(xfer);
    }
    std::cout << "\n[XFER] attended complete " << p->inbound_id << " <-> "
              << consult << std::flush;
    return true;
}

static bool pbx_attended_cancel(const std::string &from_leg) {
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(from_leg);
    if (it == app.b2b_by_id.end()) return false;
    B2BPair *p = it->second;
    if (p->consult_id.empty()) return false;
    std::string consult = p->consult_id;
    std::string held = pbx_other_leg(p, p->consult_from);
    p->consult_id.clear();
    p->consult_from.clear();
    app.b2b_by_id.erase(consult);
    if (app.agent) app.agent->end_call(consult);
    if (!held.empty()) app.media.stop_app(held);
    pbx_restore_hairpin(p);
    std::cout << "\n[XFER] attended cancel; restored 2-way" << std::flush;
    return true;
}

static bool pbx_attended_from_refer(const std::string &from_leg,
                                    const std::string &refer_to) {
    std::string repl = refer_replaces_cid(refer_to);
    if (repl.empty()) return false;
    B2BPair *p = pbx_pair(from_leg);
    if (!p) return false;
    if (!p->consult_id.empty() &&
        (repl == p->consult_id || from_leg == p->consult_from ||
         repl == p->inbound_id || repl == p->outbound_id))
        return pbx_attended_complete(from_leg);

    B2BPair *q = pbx_pair(repl);
    if (!q) {
        if (!p->consult_id.empty()) return pbx_attended_complete(from_leg);
        return false;
    }
    if (q == p) {
        if (!p->consult_id.empty()) return pbx_attended_complete(from_leg);
        return false;
    }

    std::string held = pbx_other_leg(p, from_leg);
    std::string xfer_consult = (q->outbound_id == repl) ? q->outbound_id
                                                       : q->inbound_id;
    std::string target = (xfer_consult == q->inbound_id) ? q->outbound_id
                                                        : q->inbound_id;
    if (held.empty() || target.empty() || held == target) return false;

    app.media.stop_app(held);
    app.media.stop_app(from_leg);
    app.media.stop_app(xfer_consult);
    app.b2b_by_id.erase(q->inbound_id);
    if (!q->outbound_id.empty()) app.b2b_by_id.erase(q->outbound_id);
    app.b2b_peer.erase(q->inbound_id);
    if (!q->outbound_id.empty()) app.b2b_peer.erase(q->outbound_id);
    app.b2b_by_id.erase(from_leg);
    app.b2b_peer.erase(from_leg);
    p->consult_id.clear();
    p->consult_from.clear();
    p->inbound_id = held;
    p->outbound_id = target;
    app.b2b_by_id[held] = p;
    app.b2b_by_id[target] = p;
    app.b2b_peer[held] = target;
    app.b2b_peer[target] = held;
    pbx_restore_hairpin(p);
    if (app.agent) {
        app.agent->end_call(from_leg);
        if (xfer_consult != from_leg) app.agent->end_call(xfer_consult);
    }
    delete q;
    std::cout << "\n[XFER] attended REFER Replaces " << held << " <-> "
              << target << std::flush;
    return true;
}

static void pbx_on_vm_file(const std::string &mailbox, const std::string &path,
                           bool added) {
    if (mailbox.empty() || path.empty()) return;
    if (added) app.store.note_new_vm(mailbox, path);
    else app.store.drop_vm_path(mailbox, path);
}

static std::string pbx_mwi_body(const std::string &mailbox, const std::string &domain) {
    const sipgw::PbxVmBox *box = app.store.find_vm_box(mailbox);
    int neu = box ? (int)box->paths.size() : 0;
    std::ostringstream body;
    body << "Messages-Waiting: " << (neu > 0 ? "yes" : "no") << "\r\n"
         << "Message-Account: sip:" << mailbox << "@" << domain << "\r\n"
         << "Voice-Message: " << neu << "/0\r\n";
    return body.str();
}

static void pbx_send_mwi(const std::string &mailbox) {
    if (mailbox.empty() || !app.agent || !app.router) return;
    const sipgw::PbxExtension *e = app.store.find_by_extension(mailbox);
    if (!e) return;
    std::string host = telephony::advertise(app.cfg.local_sip_ip);
    std::string domain = e->sip_domain.empty() ? std::string("worktual.tech") : e->sip_domain;
    std::string b = pbx_mwi_body(mailbox, domain);
    time_t now = time(NULL);
    bool via_sub = false;
    for (std::map<std::string, App::MwiSub>::iterator it = app.mwi_sub.begin();
         it != app.mwi_sub.end(); ) {
        if (it->second.expiry && it->second.expiry < now) {
            app.mwi_sub.erase(it++);
            continue;
        }
        if (it->second.mailbox != mailbox) { ++it; continue; }
        App::MwiSub &s = it->second;
        unsigned left = s.expiry > now ? (unsigned)(s.expiry - now) : 0;
        IPAddress ip;
        if (!IPAddress::parse_string(s.ip, ip)) { ++it; continue; }
        std::string ruri = s.contact.empty() ? ("sip:" + mailbox + "@" + s.ip) : s.contact;
        std::ostringstream os;
        os << "NOTIFY " << ruri << " SIP/2.0\r\n"
           << "Via: SIP/2.0/UDP " << host << ":" << app.cfg.local_sip_port
           << ";branch=z9hG4bK" << make_tag() << ";rport\r\n"
           << "Max-Forwards: 70\r\n"
           << "From: <sip:" << mailbox << "@" << domain << ">;tag=" << s.to_tag << "\r\n"
           << "To: " << s.from_uri << ";tag=" << s.from_tag << "\r\n"
           << "Call-ID: " << s.call_id << "\r\n"
           << "CSeq: " << s.cseq++ << " NOTIFY\r\n"
           << "Contact: <sip:sipgw@" << host << ":" << app.cfg.local_sip_port << ">\r\n"
           << "Event: message-summary\r\n"
           << "Subscription-State: active;expires=" << left << "\r\n"
           << "Content-Type: application/simple-message-summary\r\n"
           << "Content-Length: " << b.size() << "\r\n\r\n" << b;
        app.agent->send_raw(EndPoint(ip, s.port), os.str());
        via_sub = true;
        ++it;
    }
    if (!via_sub) {
        std::vector<sipgw::ContactTarget> t = app.router->contacts_for(*e);
        for (size_t i = 0; i < t.size(); ++i) {
            if (t[i].is_webrtc()) continue;
            IPAddress ip;
            if (!resolve_host(t[i].host, ip)) continue;
            std::ostringstream os;
            os << "NOTIFY " << t[i].uri() << " SIP/2.0\r\n"
               << "Via: SIP/2.0/UDP " << host << ":" << app.cfg.local_sip_port
               << ";branch=z9hG4bK" << make_tag() << ";rport\r\n"
               << "Max-Forwards: 70\r\n"
               << "From: <sip:" << mailbox << "@" << domain << ">;tag=" << make_tag() << "\r\n"
               << "To: <" << t[i].uri() << ">\r\n"
               << "Call-ID: mwi-" << make_tag() << "@" << host << "\r\n"
               << "CSeq: " << app.options_cseq++ << " NOTIFY\r\n"
               << "Contact: <sip:sipgw@" << host << ":" << app.cfg.local_sip_port << ">\r\n"
               << "Event: message-summary\r\n"
               << "Subscription-State: active;expires=3600\r\n"
               << "Content-Type: application/simple-message-summary\r\n"
               << "Content-Length: " << b.size() << "\r\n\r\n" << b;
            app.agent->send_raw(EndPoint(ip, t[i].port), os.str());
        }
    }
    std::cout << "\n[MWI] NOTIFY mailbox=" << mailbox << std::flush;
}

static bool pbx_conference_invite(const std::string &from_leg, const std::string &target) {
    if (target.empty() || !app.agent || !app.router) return false;
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(from_leg);
    if (it == app.b2b_by_id.end()) return false;
    B2BPair *p = it->second;
    if (!p->answered || p->outbound_id.empty()) return false;
    if (!p->conf_id.empty() || !p->conf_pending.empty()) {
        std::cout << "\n[CONF] already at cap (3) or ringing" << std::flush;
        return false;
    }
    sipgw::RouteResult rr = app.router->route(target, "");
    if (rr.kind != sipgw::RouteResult::EXTENSION || rr.targets.empty()) {
        std::cout << "\n[CONF] " << target << " not a live extension" << std::flush;
        return false;
    }
    const sipgw::ContactTarget *pick = NULL;
    for (size_t i = 0; i < rr.targets.size(); ++i)
        if (!rr.targets[i].is_webrtc()) { pick = &rr.targets[i]; break; }
    if (!pick) return false;
    IPAddress peer_ip;
    if (!resolve_host(pick->host, peer_ip)) return false;
    EndPoint inj_in = app.agent->app_inject_rtp_end_point(p->inbound_id);
    std::string oid = dial_sip_peer(peer_ip, pick->port, pick->host,
                                    pick->user, p->caller, inj_in);
    if (oid.empty()) return false;
    p->conf_pending = oid;
    app.b2b_by_id[oid] = p;
    std::cout << "\n[CONF] " << from_leg << " adding " << target
              << " call=" << oid << std::flush;
    return true;
}

static void pbx_queue_retry(std::string inbound_id) {
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(inbound_id);
    if (it == app.b2b_by_id.end()) return;
    B2BPair *p = it->second;
    if (!p->in_queue) return;
    if (!pbx_queue_ring(p) && p->no_answer_timer) {
        p->no_answer_timer->expires_from_now(Timing::seconds(5));
        p->no_answer_timer->wait(boost::bind(&pbx_queue_retry, p->inbound_id));
    }
}

static bool pbx_queue_ring(B2BPair *p) {
    if (!p || p->queue_name.empty() || !app.router) return false;
    const sipgw::PbxQueue *q = app.store.find_queue(p->queue_name);
    if (!q || q->members.empty()) return false;
    for (size_t n = 0; n < q->members.size(); ++n) {
        size_t i = (p->queue_idx + n) % q->members.size();
        const std::string &ext = q->members[i];
        sipgw::RouteResult rr = app.router->route(ext, "");
        if (rr.kind != sipgw::RouteResult::EXTENSION) continue;
        p->queue_idx = (i + 1) % q->members.size();
        std::cout << "\n[QUEUE] " << p->queue_name << " ringing " << ext
                  << std::flush;
        if (!pbx_dial_target(p, ext)) continue;
        if (p->no_answer_timer) p->no_answer_timer->cancel();
        pbx_arm_no_answer(p, q->ring_seconds);
        return true;
    }
    if (!p->no_answer_timer) p->no_answer_timer = new Timer(app.io);
    p->no_answer_timer->expires_from_now(Timing::seconds(5));
    p->no_answer_timer->wait(boost::bind(&pbx_queue_retry, p->inbound_id));
    return false;
}

static void pbx_on_feature_dtmf(const std::string &call_id, char digit) {
    std::map<std::string, B2BPair*>::iterator it = app.b2b_by_id.find(call_id);
    if (it == app.b2b_by_id.end()) return;
    B2BPair *p = it->second;
    if (!p->answered) return;
    if (app.media.in_conference(call_id)) return;
    if (app.media.in_collect_app(call_id)) return;
    if (digit == '*') { p->dtmf_feat = 1; p->dtmf_buf.clear(); return; }
    if (p->dtmf_feat == 1) {
        if (digit == '1') {
            p->dtmf_feat = 0;
            if (app.media.is_recording(p->inbound_id)) {
                app.media.stop_recording(p->inbound_id);
                std::cout << "\n[FEATURE] rec off " << p->inbound_id << std::flush;
            } else {
                const sipgw::PbxExtension *ce =
                    app.store.find_by_extension(p->caller);
                int tid = ce ? ce->tenant_id : 1;
                app.media.start_recording(p->inbound_id, tid, p->caller,
                                           p->original_called);
                std::cout << "\n[FEATURE] rec on " << p->inbound_id << std::flush;
            }
            return;
        }
        if (digit == '2') { p->dtmf_feat = 2; p->dtmf_buf.clear(); return; }
        if (digit == '3') { p->dtmf_feat = 3; p->dtmf_buf.clear(); return; }
        if (digit == '4') { p->dtmf_feat = 4; p->dtmf_buf.clear(); return; }
        if (digit == '5') { p->dtmf_feat = 0; pbx_attended_complete(call_id); return; }
        if (digit == '6') { p->dtmf_feat = 0; pbx_attended_cancel(call_id); return; }
        p->dtmf_feat = 0;
        return;
    }
    if (p->dtmf_feat == 2 || p->dtmf_feat == 3 || p->dtmf_feat == 4) {
        int kind = p->dtmf_feat;
        if (digit == '#') {
            std::string dest = p->dtmf_buf;
            p->dtmf_feat = 0;
            p->dtmf_buf.clear();
            if (kind == 2) pbx_blind_transfer(call_id, dest);
            else if (kind == 3) pbx_conference_invite(call_id, dest);
            else pbx_attended_start(call_id, dest);
            return;
        }
        if (digit >= '0' && digit <= '9') {
            p->dtmf_buf.push_back(digit);
            if (p->dtmf_buf.size() >= 4) {
                std::string dest = p->dtmf_buf;
                p->dtmf_feat = 0;
                p->dtmf_buf.clear();
                if (kind == 2) pbx_blind_transfer(call_id, dest);
                else if (kind == 3) pbx_conference_invite(call_id, dest);
                else pbx_attended_start(call_id, dest);
            }
        }
    }
}

static void pbx_release_call(B2BPair *p) {
    std::string in = p->inbound_id;
    std::string out = p->outbound_id;
    std::string conf = p->conf_id.empty() ? p->conf_pending : p->conf_id;
    b2b_unlink(in);
    if (!out.empty()) app.agent->end_call(out);
    if (!conf.empty()) app.agent->end_call(conf);
    app.agent->end_call(in);
}

static void pbx_no_answer_expired(std::string inbound_id) {
    std::map<std::string, B2BPair*>::iterator it =
        app.b2b_by_id.find(inbound_id);
    if (it == app.b2b_by_id.end()) return;
    B2BPair *p = it->second;
    if (p->answered && !p->in_queue) return;
    if (p->in_queue) {
        std::cout << "\n[QUEUE] no answer, hunting next in "
                  << p->queue_name << std::flush;
        if (!p->outbound_id.empty()) {
            std::string old = p->outbound_id;
            b2b_detach_outbound(p);
            app.agent->end_call(old);
        }
        const sipgw::PbxQueue *q = app.store.find_queue(p->queue_name);
        int left = q ? q->timeout_seconds : 60;
        if (p->queue_start)
            left -= (int)(time(NULL) - p->queue_start);
        if (left < 5) left = 5;
        app.media.start_moh(p->inbound_id, left, false);
        pbx_queue_retry(p->inbound_id);
        return;
    }

    CfTargets t = cf_for(p->current_ext);
    std::cout << "\n[PBX] no answer from " << p->current_ext
              << " after " << t.no_answer_seconds << "s" << std::flush;
    if (!pbx_try_forward(p, t.cfna, "CFNA"))
        pbx_release_call(p);
}

// Decide which forward applies to a failure response from the endpoint.
static void pbx_on_outbound_failure(B2BPair *p, uint32_t code) {
    if (p->in_queue) {
        std::cout << "\n[QUEUE] member failed " << code << std::flush;
        if (!p->outbound_id.empty()) {
            std::string old = p->outbound_id;
            b2b_detach_outbound(p);
            app.agent->end_call(old);
        }
        pbx_queue_retry(p->inbound_id);
        return;
    }
    CfTargets t = cf_for(p->current_ext);
    bool busy = (code == 486 || code == 600 || code == 603);
    const std::string &target = busy ? t.cfb : t.cfun;
    const char *reason = busy ? "CFB" : "CF-UNREACHABLE";
    if (!pbx_try_forward(p, target, reason, false))
        pbx_release_call(p);
}

// This stack delivers final failure responses on an outgoing INVITE through
// proceeding_status(), not outgoing_call_status() -- established from a real
// 486 trace, where the sequence was "proceeding 486" then "ended". Both
// callbacks are hooked so the behaviour does not depend on that detail.
static bool pbx_handle_failure_code(const std::string &call_id, uint32_t code) {
    if (code < 400) return false;
    std::map<std::string, B2BPair*>::iterator bit = app.b2b_by_id.find(call_id);
    if (bit == app.b2b_by_id.end()) return false;
    B2BPair *p = bit->second;
    if (call_id != p->outbound_id) return false;
    if (p->in_queue) {
        pbx_on_outbound_failure(p, code);
        return true;
    }
    if (p->answered || p->current_ext.empty())
        return false;
    pbx_on_outbound_failure(p, code);
    return true;
}

// ---- SIPGW-PBX: dial a REGISTERED contact ---------------------------------
// This is the path that did not exist before: an INVITE built toward a
// location-service binding rather than a statically configured peer.
static bool start_b2bua_to_contact(const std::string &inbound_id,
                                   const sipgw::ContactTarget &target,
                                   const SIPURI &remote_uri,
                                   const std::string &caller_override = "")
{
    EndPoint inj_in = app.agent->app_inject_rtp_end_point(inbound_id);
    if (inj_in.port() == 0) {
        std::cerr << "\n[PBX] inbound RTP inject unavailable" << std::flush;
        return false;
    }

    IPAddress peer_ip;
    if (!resolve_host(target.host, peer_ip)) {
        std::cerr << "\n[PBX] cannot resolve contact host " << target.host
                  << std::flush;
        return false;
    }

    std::string caller = caller_override.empty() ? br_str(remote_uri.user)
                                                 : caller_override;
    if (caller.empty()) caller = "anonymous";

    // domain = the dialable host, so the request-URI matches where the
    // packet is actually sent. Endpoints behind NAT reject a request-URI
    // naming a domain they do not recognise.
    std::string outbound_id = dial_sip_peer(peer_ip, target.port, target.host,
                                            target.user, caller, inj_in);
    if (outbound_id.empty()) return false;

    B2BPair *pair = new B2BPair();
    pair->inbound_id = inbound_id;
    pair->outbound_id = outbound_id;
    app.b2b_by_id[inbound_id] = pair;
    app.b2b_by_id[outbound_id] = pair;
    app.b2b_peer[inbound_id] = outbound_id;
    app.b2b_peer[outbound_id] = inbound_id;

    std::cout << "\n[PBX] " << inbound_id << " -> extension " << target.aor
              << " via " << target.host << ":" << target.port
              << " (" << target.transport << ") call=" << outbound_id
              << std::flush;
    return true;
}

static bool start_b2bua(const std::string &inbound_id,
                        const SIPURI &local_uri,
                        const SIPURI &remote_uri,
                        bool dial_application,
                        const std::string &called_override = "") {
    EndPoint inj_in = app.agent->app_inject_rtp_end_point(inbound_id);
    if (inj_in.port() == 0) {
        std::cerr << "\n[B2BUA] inbound RTP inject unavailable" << std::flush;
        return false;
    }

    std::string called = called_override.empty()
                       ? br_str(local_uri.user) : called_override;
    std::string caller = br_str(remote_uri.user);
    if (called.empty()) called = "unknown";
    if (caller.empty()) caller = "anonymous";

    sipgw::RouteDecision route = sipgw::select_route(
        app.cfg, called, dial_application ? "application" : "provider");
    if (!route.ok) {
        std::cerr << "\n[B2BUA] no route for called=" << called
                  << " kind=" << (dial_application ? "application" : "provider")
                  << std::flush;
        return false;
    }

    IPAddress peer_ip;
    unsigned short peer_port = 5060;
    std::string domain;
    if (route.kind == "application") {
        if (!peer_from_application(*route.app, peer_ip, peer_port, domain))
            return false;
    } else {
        if (!peer_from_provider(*route.provider, peer_ip, peer_port, domain))
            return false;
    }

    std::string outbound_id = dial_sip_peer(peer_ip, peer_port, domain,
                                            called, caller, inj_in,
                                            route.kind == "provider" ? route.provider : NULL);
    if (outbound_id.empty()) return false;

    B2BPair *pair = new B2BPair();
    pair->inbound_id = inbound_id;
    pair->outbound_id = outbound_id;
    app.b2b_by_id[inbound_id] = pair;
    app.b2b_by_id[outbound_id] = pair;
    app.b2b_peer[inbound_id] = outbound_id;
    app.b2b_peer[outbound_id] = inbound_id;

    std::cout << "\n[B2BUA] " << inbound_id << " -> " << route.kind << ":"
              << route.name << " (" << peer_ip << ":" << peer_port
              << ") call=" << outbound_id << " called=" << called << std::flush;
    return true;
}

// ============================================================================
class GatewayCallback : public SIPAgentCallback {
public:
    SIPAgent::Pointer agent;

    virtual void incoming_call(const std::string &call_id,
                               const SIPURI &local_uri,
                               const SIPURI &remote_uri,
                               const EndPoint &from_end_point,
                               int channel_id) {
        std::string from_ip = from_end_point.ip_address().to_string();
        std::cout << "\n[CALL] incoming sip_id=" << call_id
                  << " ch=" << channel_id << " src=" << from_ip
                  << " from=" << remote_uri << " to=" << local_uri << std::flush;

        std::string user = br_str(local_uri.user);
        std::string domain = br_str(local_uri.host);
        std::string aor = user + "@" + domain;

        // 0) SIPGW-PBX: DB-backed extension / DID routing.
        //    Runs first because it is the only path that can reach a
        //    registered endpoint. Falls through untouched when the PBX
        //    layer is disabled or yields no match, so db_enabled=0
        //    preserves the previous behaviour exactly.
        if (app.router && app.store.loaded()) {
            sipgw::RouteResult rr = app.router->route(user, domain, br_str(remote_uri.user));

            if (rr.kind == sipgw::RouteResult::EXTENSION ||
                rr.kind == sipgw::RouteResult::EXTENSION_OFFLINE) {

                // A live WebRTC-only binding still belongs to the existing
                // WSS path, which owns its own media bridge.
                bool all_webrtc = !rr.targets.empty();
                for (size_t i = 0; i < rr.targets.size(); ++i)
                    if (!rr.targets[i].is_webrtc()) { all_webrtc = false; break; }

                if (!all_webrtc) {
                    if (!rr.matched_did.empty())
                        std::cout << "\n[PBX] DID " << rr.matched_did
                                  << " -> extension "
                                  << rr.extension->extension << std::flush;

                    std::string caller = br_str(remote_uri.user);
                    if (caller.empty()) caller = "anonymous";

                    // The pair is registered before dialling so the
                    // no-answer timer and failure handlers can find it even
                    // if the very first dial attempt forwards immediately.
                    B2BPair *p = new B2BPair();
                    p->inbound_id = call_id;
                    p->caller = caller;
                    p->original_called = user;
                    p->visited.push_back(user);
                    p->tenant_id = rr.extension->tenant_id;
                    app.b2b_by_id[call_id] = p;
                    pbx_cdr_start(p);
                    pbx_maybe_record(p, user);

                    if (!pbx_dial_target(p, user)) {
                        b2b_unlink(call_id);
                        agent->end_call(call_id);
                    }
                    return;
                }
                // All bindings are WebRTC -- fall through to the WSS path.
            }
            else if (rr.kind == sipgw::RouteResult::APPLICATION ||
                     rr.kind == sipgw::RouteResult::PROVIDER) {
                // DID mapped to a configured peer: honour the DB decision,
                // but reuse the existing peer transport config from the INI.
                bool to_app = (rr.kind == sipgw::RouteResult::APPLICATION);
                const sipgw::ApplicationPeerConfig *ap =
                    to_app ? app.cfg.find_application(rr.peer_name) : NULL;
                const sipgw::ServiceProviderConfig *sp =
                    to_app ? NULL : app.cfg.find_provider(rr.peer_name);
                if (!sp && !to_app && app.store.loaded())
                    sp = app.store.find_provider_by_name(rr.peer_name);
                if (ap || sp) {
                    IPAddress peer_ip; unsigned short peer_port = 5060;
                    std::string pdomain;
                    bool ok = to_app ? peer_from_application(*ap, peer_ip, peer_port, pdomain)
                                     : peer_from_provider(*sp, peer_ip, peer_port, pdomain);
                    EndPoint inj_in = agent->app_inject_rtp_end_point(call_id);
                    if (ok && inj_in.port() != 0) {
                        std::string caller = br_str(remote_uri.user);
                        if (caller.empty()) caller = "anonymous";
                        std::string oid = dial_sip_peer(peer_ip, peer_port, pdomain,
                                                        user, caller, inj_in);
                        if (!oid.empty()) {
                            B2BPair *pr = new B2BPair();
                            pr->inbound_id = call_id;
                            pr->outbound_id = oid;
                            app.b2b_by_id[call_id] = pr;
                            app.b2b_by_id[oid] = pr;
                            app.b2b_peer[call_id] = oid;
                            app.b2b_peer[oid] = call_id;
                            std::cout << "\n[PBX] DID " << rr.matched_did
                                      << " -> " << (to_app ? "application:" : "provider:")
                                      << rr.peer_name << " call=" << oid << std::flush;
                            return;
                        }
                    }
                    std::cerr << "\n[PBX] DID peer " << rr.peer_name
                              << " unreachable -- falling back to INI routing"
                              << std::flush;
                } else {
                    std::cerr << "\n[PBX] DID names unknown peer '"
                              << rr.peer_name << "' -- falling back to INI routing"
                              << std::flush;
                }
            }
            else if (rr.kind == sipgw::RouteResult::VOICEMAIL) {
                app.media.start_voicemail(call_id, 1,
                    rr.mailbox.empty() ? user : rr.mailbox,
                    br_str(remote_uri.user));
                return;
            }
            else if (rr.kind == sipgw::RouteResult::VM_RETRIEVE) {
                std::string mb = rr.mailbox.empty() ? br_str(remote_uri.user) : rr.mailbox;
                if (mb.empty()) {
                    agent->end_call(call_id);
                    return;
                }
                const sipgw::PbxVmBox *box = app.store.find_vm_box(mb);
                B2BPair *p = new B2BPair();
                p->inbound_id = call_id;
                p->caller = mb;
                p->original_called = user;
                p->answered = true;
                app.b2b_by_id[call_id] = p;
                std::cout << "\n[VM] retrieve mailbox=" << mb << std::flush;
                app.media.start_vm_retrieve(call_id, 1, mb,
                    box ? box->pin : "1234",
                    box ? box->paths : std::vector<std::string>(),
                    box ? box->message_ids : std::vector<long>(), true);
                pbx_cdr_start(p);
                return;
            }
            else if (rr.kind == sipgw::RouteResult::IVR) {
                std::string caller = br_str(remote_uri.user);
                if (caller.empty()) caller = "anonymous";
                B2BPair *p = new B2BPair();
                p->inbound_id = call_id;
                p->caller = caller;
                p->original_called = user;
                p->ivr_name = rr.ivr_name;
                p->answered = true;
                app.b2b_by_id[call_id] = p;
                const sipgw::PbxIvrMenu *m = app.store.find_ivr(rr.ivr_name);
                std::cout << "\n[IVR] " << call_id << " menu=" << rr.ivr_name
                          << " did=" << rr.matched_did << std::flush;
                app.media.start_ivr(call_id, m ? m->tenant_id : 1, rr.ivr_name,
                                    m ? m->timeout_seconds : 12, true,
                                    m ? m->prompt_path : "");
                pbx_cdr_start(p);
                return;
            }
            else if (rr.kind == sipgw::RouteResult::QUEUE) {
                std::string caller = br_str(remote_uri.user);
                if (caller.empty()) caller = "anonymous";
                B2BPair *p = new B2BPair();
                p->inbound_id = call_id;
                p->caller = caller;
                p->original_called = user;
                p->queue_name = rr.queue_name;
                p->answered = true;
                p->in_queue = true;
                p->queue_start = time(NULL);
                app.b2b_by_id[call_id] = p;
                const sipgw::PbxQueue *q = app.store.find_queue(rr.queue_name);
                int to = q ? q->timeout_seconds : 60;
                std::cout << "\n[QUEUE] " << call_id << " queue=" << rr.queue_name
                          << std::flush;
                app.media.start_moh(call_id, to, true);
                pbx_cdr_start(p);
                pbx_queue_ring(p);
                return;
            }
            else if (rr.kind == sipgw::RouteResult::VOICEBOT) {
                const sipgw::PbxVoicebot *bot =
                    app.store.find_voicebot_by_name(rr.bot_name);
                app.media.start_voicebot(call_id, bot ? bot->tenant_id : 1,
                    rr.bot_name, bot ? bot->stt_url : "",
                    bot ? bot->tts_url : "",
                    br_str(remote_uri.user), user);
                return;
            }
            else if (rr.kind == sipgw::RouteResult::FEATURE) {
                const sipgw::PbxExtension *caller_ext =
                    app.router->identify_caller(br_str(remote_uri.user),
                                                br_str(remote_uri.host));
                if (!caller_ext) {
                    agent->end_call(call_id);
                    return;
                }
                std::string ext = caller_ext->extension;
                std::string action = rr.bot_name;
                std::string dest = rr.mailbox;
                bool needs_dest = dest.empty() &&
                    (action == "cfu" || action == "cfb" || action == "cfna");
                B2BPair *p = new B2BPair();
                p->inbound_id = call_id;
                p->caller = ext;
                p->original_called = user;
                p->answered = true;
                p->tenant_id = caller_ext->tenant_id;
                app.b2b_by_id[call_id] = p;
                if (!needs_dest && !pbx_apply_feature(ext, action, dest)) {
                    b2b_unlink(call_id);
                    agent->end_call(call_id);
                    return;
                }
                app.media.start_feature(call_id, ext, action, dest, true);
                pbx_cdr_start(p);
                return;
            }

            // Registered extension dialling a PSTN / external number:
            // identify the caller and send the call out a SIP trunk.
            const sipgw::PbxExtension *caller_ext =
                app.router->identify_caller(br_str(remote_uri.user),
                                            br_str(remote_uri.host));
            if (caller_ext && rr.kind == sipgw::RouteResult::NONE) {
                std::string cli = caller_ext->outbound_cli.empty()
                                ? caller_ext->extension : caller_ext->outbound_cli;
                std::cout << "\n[PBX] extension " << caller_ext->extension
                          << " -> PSTN " << user << " cli=" << cli << std::flush;
                B2BPair *p = new B2BPair();
                p->inbound_id = call_id;
                p->caller = cli;
                p->original_called = user;
                p->tenant_id = caller_ext->tenant_id;
                app.b2b_by_id[call_id] = p;
                pbx_cdr_start(p);
                pbx_maybe_record(p, user);
                if (!pbx_dial_target(p, user)) {
                    b2b_unlink(call_id);
                    agent->end_call(call_id);
                }
                return;
            }
        }

        const sipgw::ServiceProviderConfig *from_trunk =
            app.store.loaded() ? app.store.find_trunk_by_source_ip(from_ip) : NULL;
        if (from_trunk) {
            std::cerr << "\n[PBX] unknown DID " << user
                      << " from trunk " << from_trunk->sp_name
                      << " — map it under admin DIDs" << std::flush;
            agent->end_call(call_id);
            return;
        }

        // 1) Optional WebRTC browser target
        std::vector<sipgw::Registrar::Binding> binds = app.registrar->lookup(aor);
        uint64_t ws_conn = 0;
        std::map<std::string, uint64_t>::iterator wit = app.aor_ws_conn.find(aor);
        if (wit != app.aor_ws_conn.end()) ws_conn = wit->second;
        bool webrtc_target = false;
        for (size_t i = 0; i < binds.size(); ++i) {
            if (binds[i].transport == "WSS" || binds[i].transport == "WS") {
                webrtc_target = true; break;
            }
        }
        if (webrtc_target && app.wss && ws_conn != 0 && app.cfg.webrtc.present) {
            sipgw::CallBridge::Pointer b = alloc_bridge(ws_conn);
            if (!b) { agent->end_call(call_id); return; }
            b->set_direction(sipgw::CallBridge::CARRIER_ORIGINATED);
            b->set_sip_call_id(call_id);
            std::string bcid = std::string("wrtc-") + call_id;
            b->set_browser_call_id(bcid);
            app.bridge_by_sip[call_id] = b;
            app.bridge_by_browser[bcid] = b;
            std::string pub = telephony::advertise(webrtc_media_bind_ip());
            std::string sdp = b->build_local_sdp(pub, false);
            std::string from_user = br_str(remote_uri.user);
            std::string from_host = br_str(remote_uri.host);
            app.wss->send(ws_conn, build_ws_invite(
                std::string("sip:") + user + "@" + domain,
                from_user.empty() ? "carrier" : from_user,
                from_host.empty() ? domain : from_host,
                user, domain, bcid, make_tag(), pub,
                app.cfg.local_sip_port, sdp));
            std::cout << "\n[WebRTC] offered to WSS conn=" << ws_conn << std::flush;
            return;
        }

        // 2) Legacy INI application/SBC hairpin (optional; PBX uses trunks+DIDs).
        if (!app.cfg.has_applications()) {
            std::cerr << "\n[CALL] no PBX route and no [application.*] peer — rejecting"
                      << std::flush;
            agent->end_call(call_id);
            return;
        }

        const sipgw::ApplicationPeerConfig *src_app =
            sipgw::find_application_by_source_ip(app.cfg, from_ip);
        bool from_app = (src_app != NULL);
        // from app  => dial provider (route by called); else dial application
        if (!start_b2bua(call_id, local_uri, remote_uri, !from_app)) {
            agent->end_call(call_id);
        } else if (from_app) {
            std::cout << "\n[B2BUA] source app=" << src_app->name << std::flush;
        }
    }

    virtual void incoming_refer(const std::string &call_id,
                                const std::string &refer_to) {
        std::string dest = refer_to_user(refer_to);
        std::cout << "\n[XFER] REFER on " << call_id << " dest=" << dest
                  << " replaces=" << refer_replaces_cid(refer_to) << std::flush;
        if (pbx_attended_from_refer(call_id, refer_to)) return;
        if (!dest.empty() && !pbx_blind_transfer(call_id, dest))
            std::cerr << "\n[XFER] transfer failed" << std::flush;
    }

    virtual void incoming_info(const std::string &call_id,
                               const std::string &body) {
        char digit = 0;
        size_t p = body.find("Signal=");
        if (p == std::string::npos) p = body.find("signal=");
        if (p != std::string::npos) {
            p += 7;
            while (p < body.size() && (body[p] == ' ' || body[p] == '\t')) ++p;
            if (p < body.size()) digit = body[p];
        }
        if (!digit) return;
        if (!((digit >= '0' && digit <= '9') || digit == '*' || digit == '#'))
            return;
        if (app.media.in_collect_app(call_id))
            app.media.inject_digit(call_id, digit);
        else
            pbx_on_feature_dtmf(call_id, digit);
    }

    virtual void proceeding_status(const std::string &call_id, uint32_t code) {
        std::cout << "\n[CALL] proceeding " << call_id << " code=" << code
                  << std::flush;
        if (code == 180 || code == 183) {
            std::string bcid = pending_browser_cid(call_id);
            if (!bcid.empty()) ws_pending_reply(bcid, 180);
        }
        if (pbx_handle_failure_code(call_id, code)) return;
    }
    virtual void reinvite_response_status(const std::string &call_id,
                                          uint32_t code) {
        std::cout << "\n[CALL] reinvite " << call_id << " code=" << code
                  << std::flush;
    }
    virtual void outgoing_call_status(const std::string &call_id,
                                      uint32_t code, const ByteRange &reason) {
        std::cout << "\n[CALL] outgoing " << call_id << " code=" << code
                  << " " << br_str(reason) << std::flush;
        if (code >= 400) {
            std::string bcid = pending_browser_cid(call_id);
            if (!bcid.empty()) ws_pending_reply(bcid, (int)code);
        }
        // Failure on outbound B2B leg → try call forwarding, else tear down
        if (code >= 400) {
            if (pbx_handle_failure_code(call_id, code)) return;
            std::map<std::string, std::string>::iterator pit =
                app.b2b_peer.find(call_id);
            if (pit != app.b2b_peer.end()) {
                std::string other = pit->second;
                b2b_unlink(call_id);
                agent->end_call(other);
            }
        }
    }

    virtual void call_connected(const std::string &call_id,
                                const EndPoint &remote_rtp_end_point) {
        std::cout << "\n[CALL] connected " << call_id
                  << " rtp=" << remote_rtp_end_point << std::flush;

        // WebRTC inject target
        std::map<std::string, sipgw::CallBridge::Pointer>::iterator wit =
            app.bridge_by_sip.find(call_id);
        if (wit != app.bridge_by_sip.end()) {
            EndPoint inj = agent->app_inject_rtp_end_point(call_id);
            if (inj.port() != 0) wit->second->set_inject_target(inj);
            wit->second->set_answered(true);
            if (app.ws_pending.count(wit->second->browser_call_id()))
                ws_pending_reply(wit->second->browser_call_id(), 200);
        }

        // B2BUA: when outbound answers, accept inbound and cross-connect RTP
        std::map<std::string, B2BPair*>::iterator bit = app.b2b_by_id.find(call_id);
        if (bit != app.b2b_by_id.end()) {
            B2BPair *p = bit->second;
            if (call_id == p->consult_id) {
                EndPoint inj_c = agent->app_inject_rtp_end_point(p->consult_id);
                EndPoint inj_f = agent->app_inject_rtp_end_point(p->consult_from);
                if (inj_c.port() != 0)
                    agent->set_rtp_relay(p->consult_from, inj_c);
                if (inj_f.port() != 0)
                    agent->set_rtp_relay(p->consult_id, inj_f);
                std::cout << "\n[XFER] attended consult answered "
                          << p->consult_from << " <-> " << p->consult_id
                          << std::flush;
                return;
            }
            if (call_id == p->conf_pending) {
                p->conf_id = call_id;
                p->conf_pending.clear();
                std::vector<std::string> legs;
                legs.push_back(p->inbound_id);
                legs.push_back(p->outbound_id);
                legs.push_back(p->conf_id);
                app.media.start_conference(legs);
                std::cout << "\n[CONF] 3-way mixed "
                          << p->inbound_id << " + " << p->outbound_id
                          << " + " << p->conf_id << std::flush;
                return;
            }
            if (call_id == p->outbound_id) {
                if (p->in_queue) {
                    app.media.stop_app(p->inbound_id);
                    p->in_queue = false;
                }
                if (p->no_answer_timer) p->no_answer_timer->cancel();
                EndPoint inj_out = agent->app_inject_rtp_end_point(p->outbound_id);
                if (inj_out.port() != 0)
                    agent->set_rtp_relay(p->inbound_id, inj_out);
                if (!p->answered) {
                    EndPoint peer_sdp = agent->peer_rtp_end_point(p->inbound_id);
                    EndPoint sdp = peer_sdp.port() != 0 ? peer_sdp : inj_out;
                    agent->accept_call(p->inbound_id, sdp);
                    p->answered = true;
                } else {
                    EndPoint inj_in = agent->app_inject_rtp_end_point(p->inbound_id);
                    if (inj_in.port() != 0)
                        agent->set_rtp_relay(p->outbound_id, inj_in);
                }
                std::cout << "\n[B2BUA] answered; cross-connected RTP "
                          << p->inbound_id << " <-> " << p->outbound_id
                          << std::flush;
            }
        }
    }

    virtual void call_ended(const std::string &call_id,
                            const std::string &cause,
                            const std::string &reason) {
        std::cout << "\n[CALL] ended " << call_id << " cause=" << cause
                  << " " << reason << std::flush;
        app.media.on_call_ended(call_id);

        std::map<std::string, B2BPair*>::iterator qit = app.b2b_by_id.find(call_id);
        if (qit != app.b2b_by_id.end()) {
            B2BPair *qp = qit->second;
            if (call_id == qp->consult_id) {
                std::string held = (qp->consult_from == qp->inbound_id)
                    ? qp->outbound_id : qp->inbound_id;
                qp->consult_id.clear();
                qp->consult_from.clear();
                app.b2b_by_id.erase(call_id);
                if (!held.empty()) app.media.stop_app(held);
                pbx_restore_hairpin(qp);
                std::cout << "\n[XFER] consult ended; 2-way restored" << std::flush;
                return;
            }
            if (call_id == qp->conf_pending || call_id == qp->conf_id) {
                bool was_mixed = !qp->conf_id.empty();
                qp->conf_pending.clear();
                qp->conf_id.clear();
                app.b2b_by_id.erase(call_id);
                app.media.stop_conference(qp->inbound_id);
                if (was_mixed) pbx_restore_hairpin(qp);
                std::cout << "\n[CONF] third party left; 2-way restored"
                          << std::flush;
                return;
            }
            if (qp->in_queue && call_id == qp->outbound_id) {
                b2b_detach_outbound(qp);
                pbx_queue_retry(qp->inbound_id);
                return;
            }
            const char *disp = qp->answered ? "answered" : "noanswer";
            pbx_cdr_end(qp->inbound_id, disp);
            pbx_webhook_enqueue("call.end", qp->inbound_id, qp->caller,
                                qp->original_called, disp, "");
            qp->cdr_open = false;
        }

        std::map<std::string, std::string>::iterator pit = app.b2b_peer.find(call_id);
        if (pit != app.b2b_peer.end()) {
            std::string other = pit->second;
            std::string extra;
            std::map<std::string, B2BPair*>::iterator xp = app.b2b_by_id.find(call_id);
            if (xp != app.b2b_by_id.end()) {
                extra = xp->second->conf_id.empty() ? xp->second->conf_pending
                                                    : xp->second->conf_id;
            }
            b2b_unlink(call_id);
            agent->end_call(other);
            if (!extra.empty() && extra != other) agent->end_call(extra);
        } else if (app.b2b_by_id.find(call_id) != app.b2b_by_id.end()) {
            b2b_unlink(call_id);
        }

        std::map<std::string, sipgw::CallBridge::Pointer>::iterator it =
            app.bridge_by_sip.find(call_id);
        if (it != app.bridge_by_sip.end()) {
            sipgw::CallBridge::Pointer b = it->second;
            if (app.ws_pending.count(b->browser_call_id()) || app.ws_dialog.count(b->browser_call_id())) {
                ws_end_leg(b->browser_call_id(), code_for_cause(cause, reason));
            } else if (app.wss && b->ws_conn() != 0 && !b->browser_call_id().empty()) {
                std::string host = telephony::advertise(app.cfg.local_sip_ip);
                app.wss->send(b->ws_conn(),
                    build_ws_bye("sip:end@" + host,
                                 "<sip:gw@" + host + ">",
                                 "<sip:agent@" + host + ">",
                                 b->browser_call_id(), 2, host));
            }
            destroy_bridge(b);
        }
    }
    virtual void bye_response_status(const std::string &, uint32_t) {}
    virtual void call_release(const std::string &call_id) {
        std::map<std::string, std::string>::iterator pit = app.b2b_peer.find(call_id);
        if (pit != app.b2b_peer.end()) {
            std::string other = pit->second;
            b2b_unlink(call_id);
            agent->end_call(other);
        } else if (app.b2b_by_id.find(call_id) != app.b2b_by_id.end()) {
            b2b_unlink(call_id);
        }
        std::map<std::string, sipgw::CallBridge::Pointer>::iterator it =
            app.bridge_by_sip.find(call_id);
        if (it != app.bridge_by_sip.end())
            destroy_bridge(it->second);
    }
    virtual void call_disconnected(const std::string &call_id,
                                   const std::string &cause,
                                   const std::string &text) {
        call_ended(call_id, cause, text);
    }
    virtual void call_sms_notification(int) {}
    virtual void call_email_notification(int) {}
};
static GatewayCallback g_callback;

// ---- Registrar / REGISTER outcome ----------------------------------------
static bool on_register(const SIPRequest &request, const ByteRange &raw,
                        const EndPoint &from, std::string &response_out) {
    std::string raw_msg = misc::bytes_to_string(raw);
    sipgw::Registrar::RegisterResult r = app.registrar->process_register(
        request,
        sipgw::raw_header_value(raw_msg, "Authorization"),
        sipgw::raw_header_value(raw_msg, "Contact"),
        sipgw::raw_header_value(raw_msg, "Expires"),
        sipgw::raw_header_value(raw_msg, "User-Agent"),
        from.ip_address().to_string(), from.port(), "UDP");
    // a refused REGISTER that carried credentials is a wrong password (fail2ban counts these); a 401 without them is
    // just the normal digest challenge
    bool had_auth = !sipgw::raw_header_value(raw_msg, "Authorization").empty();
    std::cout << "\n[REGISTRAR] " << from << " -> " << r.code
              << ((r.code == 401 || r.code == 403) && had_auth ? " bad-credentials" : (r.code == 403 ? " refused" : ""))
              << std::flush;
    response_out = r.response;
    return true;
}

static bool on_subscribe(const SIPRequest &request, const ByteRange &raw,
                         const EndPoint &from, std::string &response_out) {
    std::string raw_msg = misc::bytes_to_string(raw);
    std::string event = sipgw::raw_header_value(raw_msg, "Event");
    for (size_t i = 0; i < event.size(); ++i)
        event[i] = (char)tolower(event[i]);
    if (event.find("message-summary") == std::string::npos) {
        response_out = build_sip_response(request, 489, "Bad Event",
            "Allow-Events: message-summary\r\n", "", make_tag());
        return true;
    }
    std::string expires_h = sipgw::raw_header_value(raw_msg, "Expires");
    int expires = expires_h.empty() ? 3600 : atoi(expires_h.c_str());
    if (expires < 0) expires = 0;
    if (expires > 86400) expires = 86400;
    std::string mailbox = sipgw::pbx_sip_unescape(br_str(request.tagged_to.uri.user));
    if (mailbox == "*97" || mailbox == "5000" || mailbox == "97")
        mailbox = sipgw::pbx_sip_unescape(br_str(request.tagged_from.uri.user));
    std::string cid = br_str(request.call_id);
    std::string to_tag = make_tag();
    if (expires == 0) {
        app.mwi_sub.erase(cid);
        response_out = build_sip_response(request, 200, "OK",
            "Expires: 0\r\nAllow-Events: message-summary\r\n", "", to_tag);
        return true;
    }
    App::MwiSub s;
    s.mailbox = mailbox;
    s.call_id = cid;
    {
        std::ostringstream fu;
        fu << "<";
        request.tagged_from.uri.write_without_display_name(fu);
        fu << ">";
        s.from_uri = fu.str();
    }
    s.from_tag = br_str(request.tagged_from.tag);
    s.to_tag = to_tag;
    s.contact = sipgw::raw_header_value(raw_msg, "Contact");
    size_t a = s.contact.find('<'), b = s.contact.find('>');
    if (a != std::string::npos && b != std::string::npos && b > a)
        s.contact = s.contact.substr(a + 1, b - a - 1);
    s.ip = from.ip_address().to_string();
    s.port = from.port();
    s.cseq = 1;
    s.expiry = time(NULL) + expires;
    app.mwi_sub[cid] = s;
    char extra[256];
    snprintf(extra, sizeof(extra),
             "Expires: %d\r\nAllow-Events: message-summary\r\n"
             "Contact: <sip:sipgw@%s:%u>\r\n",
             expires, telephony::advertise(app.cfg.local_sip_ip).c_str(),
             (unsigned)app.cfg.local_sip_port);
    response_out = build_sip_response(request, 200, "OK", extra, "", to_tag);
    std::cout << "\n[MWI] SUBSCRIBE mailbox=" << mailbox
              << " expires=" << expires << std::flush;
    pbx_send_mwi(mailbox);
    return true;
}

static void on_register_outcome(const std::string &call_id,
                                const std::string &did, int code) {
    std::cout << "\n[RegOutcome] call_id=" << call_id << " did=" << did
              << " code=" << code << std::flush;
    for (size_t i = 0; i < app.reg_mgrs.size(); ++i) {
        if (app.reg_mgrs[i]->on_register_outcome(call_id, did, code))
            return;
    }
}

// ---- Optional WebRTC (browser) path --------------------------------------
static void handle_ws_invite(uint64_t conn_id, const std::string &msg,
                             const SIPRequest &request) {
    // Only a connection that has registered may place calls, and it calls as the extension it registered:
    // the From header of a browser INVITE is not trusted (no digest challenge on this path).
    std::map<uint64_t, std::string>::iterator rit = app.ws_conn_aor.find(conn_id);
    if (rit == app.ws_conn_aor.end()) {
        app.wss->send(conn_id,
            build_sip_response(request, 403, "Forbidden", "", "", ""));
        std::cerr << "\n[WebRTC] INVITE on an unregistered connection refused" << std::flush;
        return;
    }
    std::string reg_aor = rit->second;
    size_t at = reg_aor.find('@');
    std::string caller = reg_aor.substr(0, at);
    std::string caller_domain = at == std::string::npos ? std::string() : reg_aor.substr(at + 1);

    std::string body = extract_body(msg);
    if (body.empty()) {
        app.wss->send(conn_id,
            build_sip_response(request, 488, "Not Acceptable Here", "", "", ""));
        return;
    }
    sipgw::CallBridge::Pointer b = alloc_bridge(conn_id);
    if (!b) {
        app.wss->send(conn_id,
            build_sip_response(request, 500, "Server Internal Error", "", "", ""));
        return;
    }
    b->set_direction(sipgw::CallBridge::BROWSER_ORIGINATED);
    b->apply_remote_sdp(body);
    std::string browser_cid = br_str(request.call_id);
    b->set_browser_call_id(browser_cid);
    app.bridge_by_browser[browser_cid] = b;

    std::string pub = telephony::advertise(webrtc_media_bind_ip());
    App::WsPendingInvite pi;
    pi.conn_id = conn_id;
    pi.raw = msg;
    pi.to_tag = make_tag();
    pi.answer_sdp = b->build_local_sdp(pub, true);
    pi.contact = "Contact: <sip:gw@" + pub + ":" +
        u16_str(app.cfg.local_sip_port) + ";transport=ws>\r\n";
    pi.ringing = false;
    app.ws_pending[browser_cid] = pi;
    app.wss->send(conn_id, build_sip_response(request, 100, "Trying", "", "", ""));

    std::string called = br_str(request.target_uri.user);
    if (called.empty()) called = br_str(request.tagged_to.uri.user);

    IPAddress peer_ip; unsigned short peer_port = 5060; std::string domain;
    std::string via;
    // the caller's own dialog (we are its UAS): needed to send it BYE later
    {
        App::WsDialog d;
        d.conn_id = conn_id;
        d.uac = false;
        std::string ct = raw_hdr(msg, "Contact");
        size_t lt = ct.find('<'), gt = ct.find('>');
        d.ruri = (lt != std::string::npos && gt != std::string::npos && gt > lt) ? ct.substr(lt + 1, gt - lt - 1)
                                                                                   : ("sip:" + caller + "@" + caller_domain);
        d.from = raw_hdr(msg, "To") + ";tag=" + pi.to_tag;
        d.to = raw_hdr(msg, "From");
        d.answered = false;
        app.ws_dialog[browser_cid] = d;
    }

    sipgw::RouteResult rr;
    if (app.router && app.store.loaded()) rr = app.router->route(called, caller_domain, caller);
    if (rr.kind == sipgw::RouteResult::EXTENSION || rr.kind == sipgw::RouteResult::EXTENSION_OFFLINE) {
        std::string aor = rr.extension ? rr.extension->extension + "@" + rr.extension->sip_domain
                                       : called + "@" + caller_domain;
        std::map<std::string, uint64_t>::iterator wit = app.aor_ws_conn.find(aor);
        if (wit != app.aor_ws_conn.end() && app.cfg.webrtc.present) {
            // browser -> browser: a second bridge toward the callee's socket; media bridge <-> bridge on loopback
            sipgw::CallBridge::Pointer cb = alloc_bridge(wit->second);
            if (!cb) { ws_pending_reply(browser_cid, 503); ws_end_leg(browser_cid, 503); return; }
            cb->set_direction(sipgw::CallBridge::CARRIER_ORIGINATED);
            std::string ccid = "wrtc-" + make_tag() + make_tag();
            cb->set_browser_call_id(ccid);
            app.bridge_by_browser[ccid] = cb;
            b->set_inject_target(cb->hairpin_end_point());
            cb->set_inject_target(b->hairpin_end_point());

            std::string host = telephony::advertise(app.cfg.local_sip_ip);
            std::string cdom = rr.extension ? rr.extension->sip_domain : caller_domain;
            std::string from_tag = make_tag();
            App::WsDialog d;
            d.conn_id = wit->second;
            d.uac = true;
            d.ruri = "sip:" + called + "@" + cdom;
            d.from = "<sip:" + caller + "@" + caller_domain + ">;tag=" + from_tag;
            d.invite_to = "<sip:" + called + "@" + cdom + ">";
            d.to = d.invite_to;
            d.branch = "z9hG4bK" + make_tag();
            d.peer = browser_cid;
            d.answered = false;
            app.ws_dialog[ccid] = d;
            app.ws_dialog[browser_cid].peer = ccid;

            std::string sdp = cb->build_local_sdp(pub, false);
            std::ostringstream os;
            os << "INVITE " << d.ruri << " SIP/2.0\r\n"
               << "Via: SIP/2.0/WSS " << host << ";branch=" << d.branch << ";rport\r\n"
               << "Max-Forwards: 70\r\n"
               << "From: " << d.from << "\r\n"
               << "To: " << d.invite_to << "\r\n"
               << "Call-ID: " << ccid << "\r\n"
               << "CSeq: 1 INVITE\r\n"
               << "Contact: <sip:" << caller << "@" << host << ":" << app.cfg.local_sip_port << ";transport=ws>\r\n"
               << "Content-Type: application/sdp\r\n"
               << "Content-Length: " << sdp.size() << "\r\n\r\n" << sdp;
            app.wss->send(wit->second, os.str());
            std::cout << "\n[WebRTC] browser " << reg_aor << " -> browser " << aor
                      << " (" << browser_cid << " <-> " << ccid << ")" << std::flush;
            return;
        }
        // a desk phone / softphone over UDP: dial its registered contact
        const sipgw::ContactTarget *t = NULL;
        for (size_t i = 0; i < rr.targets.size(); ++i)
            if (!rr.targets[i].is_webrtc()) { t = &rr.targets[i]; break; }
        if (!t || !resolve_host(t->host, peer_ip)) {
            std::cout << "\n[WebRTC] browser " << reg_aor << " -> " << aor << ": not reachable" << std::flush;
            ws_end_leg(browser_cid, 480);
            return;
        }
        peer_port = t->port;
        domain = t->host;
        called = t->user.empty() ? called : t->user;
        via = "extension " + aor;
    } else if (rr.kind != sipgw::RouteResult::NONE) {
        // DIDs, IVR, queues, voicebots from a browser are not wired yet
        std::cout << "\n[WebRTC] browser " << reg_aor << " -> " << called << ": PBX route kind "
                  << (int)rr.kind << " not supported from browsers" << std::flush;
        ws_end_leg(browser_cid, 404);
        return;
    } else {
        // no PBX route: application / SBC by called number, else provider
        sipgw::RouteDecision route =
            sipgw::select_route(app.cfg, called, "application");
        if (!route.ok)
            route = sipgw::select_route(app.cfg, called, "provider");
        bool routed = route.ok;
        if (routed) {
            routed = (route.kind == "application")
                ? peer_from_application(*route.app, peer_ip, peer_port, domain)
                : peer_from_provider(*route.provider, peer_ip, peer_port, domain);
        }
        if (!routed) {
            std::cerr << "\n[WebRTC] no SIP peer to dial for " << called << std::flush;
            ws_end_leg(browser_cid, 404);
            return;
        }
        via = route.kind + ":" + route.name;
    }

    std::string sip_cid = dial_sip_peer(peer_ip, peer_port, domain,
                                        called, caller, b->hairpin_end_point());
    if (sip_cid.empty()) {
        ws_end_leg(browser_cid, 503);
        return;
    }
    b->set_sip_call_id(sip_cid);
    app.bridge_by_sip[sip_cid] = b;
    EndPoint inj = app.agent->app_inject_rtp_end_point(sip_cid);
    if (inj.port() != 0) b->set_inject_target(inj);
    std::cout << "\n[WebRTC] browser " << reg_aor << " -> " << called << " via " << via
              << " call_id=" << sip_cid << std::flush;
}

static void handle_ws_ack_or_bye(uint64_t conn_id, const std::string &msg,
                                 const SIPRequest &request) {
    std::string method = br_str(request.method);
    std::string cid = br_str(request.call_id);
    std::map<std::string, sipgw::CallBridge::Pointer>::iterator it =
        app.bridge_by_browser.find(cid);
    if (it == app.bridge_by_browser.end()) return;
    sipgw::CallBridge::Pointer b = it->second;

    if (method == "ACK") {
        std::string body = extract_body(msg);
        if (!body.empty()) b->apply_remote_sdp(body);
        if (b->direction() == sipgw::CallBridge::CARRIER_ORIGINATED &&
            !b->answered() && !b->sip_call_id().empty()) {
            app.agent->accept_call(b->sip_call_id(), b->hairpin_end_point());
            EndPoint inj = app.agent->app_inject_rtp_end_point(b->sip_call_id());
            if (inj.port() != 0) b->set_inject_target(inj);
            b->set_answered(true);
        }
        return;
    }
    if (method == "BYE") {
        app.wss->send(conn_id, build_sip_response(request, 200, "OK", "", "", ""));
        if (!b->sip_call_id().empty()) app.agent->end_call(b->sip_call_id());
        destroy_bridge(b);
        ws_end_peer_of(cid, 480);
    }
}

static void handle_ws_response(uint64_t conn_id, const std::string &msg) {
    size_t sp1 = msg.find(' ');
    size_t sp2 = msg.find(' ', sp1 == std::string::npos ? 0 : sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) return;
    int code = atoi(msg.substr(sp1 + 1, sp2 - sp1 - 1).c_str());
    std::string cid = raw_hdr(msg, "Call-ID");
    if (cid.empty()) cid = raw_hdr(msg, "Call-Id");
    if (raw_hdr(msg, "CSeq").find("INVITE") == std::string::npos) return;   // 200 to our BYE / CANCEL
    std::map<std::string, sipgw::CallBridge::Pointer>::iterator it =
        app.bridge_by_browser.find(cid);
    if (it == app.bridge_by_browser.end()) return;
    sipgw::CallBridge::Pointer b = it->second;
    std::map<std::string, App::WsDialog>::iterator dlg = app.ws_dialog.find(cid);
    std::string peer = dlg != app.ws_dialog.end() ? dlg->second.peer : std::string();

    if (code == 180 || code == 183) {
        if (!peer.empty()) ws_pending_reply(peer, 180);
        return;
    }
    if (code >= 200 && code < 300) {
        std::string body = extract_body(msg);
        if (!body.empty()) b->apply_remote_sdp(body);
        std::string host = telephony::advertise(app.cfg.local_sip_ip);
        // The ACK goes to the Contact of the 200 (RFC 3261 13.2.2.4). A browser (JsSIP) silently drops an ACK whose
        // Request-URI is not its own Contact / AOR - it then ends the call after 32 s with "No ACK".
        std::string ack_ruri = "sip:agent@" + host;
        {
            std::string ct = raw_hdr(msg, "Contact");
            size_t lt = ct.find('<'), gt = ct.find('>');
            if (lt != std::string::npos && gt != std::string::npos && gt > lt) ack_ruri = ct.substr(lt + 1, gt - lt - 1);
            else if (!ct.empty()) ack_ruri = ct.substr(0, ct.find(';'));
        }
        app.wss->send(conn_id, build_ws_ack(ack_ruri, raw_hdr(msg, "From"), raw_hdr(msg, "To"), cid, host));
        if (dlg != app.ws_dialog.end()) {
            dlg->second.to = raw_hdr(msg, "To");
            dlg->second.ruri = ack_ruri;
            dlg->second.answered = true;
        }
        if (!peer.empty()) {
            b->set_answered(true);
            std::map<std::string, sipgw::CallBridge::Pointer>::iterator pb = app.bridge_by_browser.find(peer);
            if (pb != app.bridge_by_browser.end()) pb->second->set_answered(true);
            ws_pending_reply(peer, 200);
        }
        if (b->direction() == sipgw::CallBridge::CARRIER_ORIGINATED &&
            !b->answered() && !b->sip_call_id().empty()) {
            app.agent->accept_call(b->sip_call_id(), b->hairpin_end_point());
            EndPoint inj = app.agent->app_inject_rtp_end_point(b->sip_call_id());
            if (inj.port() != 0) b->set_inject_target(inj);
            b->set_answered(true);
        }
    } else if (code >= 400) {
        if (!b->sip_call_id().empty()) app.agent->end_call(b->sip_call_id());
        destroy_bridge(b);
        if (dlg != app.ws_dialog.end()) {
            app.ws_dialog.erase(dlg);
            if (!peer.empty()) ws_end_leg(peer, (int)code);
        }
    }
}

static void on_ws_message(uint64_t conn_id, const std::string &msg,
                          const std::string &ip, unsigned short port) {
    if (msg.compare(0, 7, "SIP/2.0") == 0) {
        handle_ws_response(conn_id, msg);
        return;
    }
    SIPRequest request; SIPError err;
    if (!parse_sip_request(misc::string_to_bytes(msg), request, err)) return;
    std::string method = br_str(request.method);

    if (method == "REGISTER") {
        sipgw::Registrar::RegisterResult r = app.registrar->process_register(
            request,
            sipgw::raw_header_value(msg, "Authorization"),
            sipgw::raw_header_value(msg, "Contact"),
            sipgw::raw_header_value(msg, "Expires"),
            sipgw::raw_header_value(msg, "User-Agent"),
            ip, port, "WSS");
        app.wss->send(conn_id, r.response);
        if (r.code == 200) {
            std::string aor = br_str(request.tagged_to.uri.user) + "@" +
                              br_str(request.tagged_to.uri.host);
            std::string expires = sipgw::raw_header_value(msg, "Expires");
            if (expires == "0") {
                app.ws_conn_aor.erase(conn_id);
                app.ws_conn_src.erase(conn_id);
                app.aor_ws_conn.erase(aor);
            } else {
                app.ws_conn_aor[conn_id] = aor;
                app.ws_conn_src[conn_id] = std::make_pair(ip, port);
                app.aor_ws_conn[aor] = conn_id;
            }
        }
        return;
    }
    if (method == "INVITE") { handle_ws_invite(conn_id, msg, request); return; }
    if (method == "CANCEL") {
        std::string cid = br_str(request.call_id);
        app.wss->send(conn_id, build_sip_response(request, 200, "OK", "", "", ""));
        std::map<std::string, sipgw::CallBridge::Pointer>::iterator it =
            app.bridge_by_browser.find(cid);
        ws_pending_reply(cid, 487);
        ws_end_peer_of(cid, 487);
        if (it != app.bridge_by_browser.end()) {
            if (!it->second->sip_call_id().empty())
                app.agent->end_call(it->second->sip_call_id());
            destroy_bridge(it->second);
        }
        return;
    }
    if (method == "ACK" || method == "BYE") {
        handle_ws_ack_or_bye(conn_id, msg, request);
        return;
    }
    if (method == "OPTIONS") {
        app.wss->send(conn_id, build_sip_response(request, 200, "OK",
            "Allow: INVITE,ACK,BYE,CANCEL,OPTIONS,REGISTER\r\n", "", ""));
    }
}

static void on_ws_close(uint64_t conn_id) {
    std::map<uint64_t, std::string>::iterator it = app.ws_conn_aor.find(conn_id);
    if (it != app.ws_conn_aor.end()) {
        // the browser is gone: drop its registration now (offline in the admin, calls go to forwarding / voicemail)
        std::map<uint64_t, std::pair<std::string, unsigned short> >::iterator src = app.ws_conn_src.find(conn_id);
        if (src != app.ws_conn_src.end()) {
            size_t n = app.registrar->remove_bindings_from(it->second, src->second.first, src->second.second);
            if (n) std::cout << "\n[REGISTRAR] " << it->second << " browser socket closed -> unregistered" << std::flush;
            app.ws_conn_src.erase(src);
        }
        std::map<std::string, uint64_t>::iterator back = app.aor_ws_conn.find(it->second);
        if (back != app.aor_ws_conn.end() && back->second == conn_id) app.aor_ws_conn.erase(back);
        app.ws_conn_aor.erase(it);
    }
    std::vector<sipgw::CallBridge::Pointer> doomed;
    for (std::map<std::string, sipgw::CallBridge::Pointer>::iterator bi =
             app.bridge_by_browser.begin();
         bi != app.bridge_by_browser.end(); ++bi) {
        if (bi->second->ws_conn() == conn_id) doomed.push_back(bi->second);
    }
    for (size_t i = 0; i < doomed.size(); ++i) {
        if (!doomed[i]->sip_call_id().empty())
            app.agent->end_call(doomed[i]->sip_call_id());
        destroy_bridge(doomed[i]);
        ws_end_peer_of(doomed[i]->browser_call_id(), 480);
    }
    for (std::map<std::string, App::WsPendingInvite>::iterator pi = app.ws_pending.begin();
         pi != app.ws_pending.end();) {
        if (pi->second.conn_id == conn_id) app.ws_pending.erase(pi++);
        else ++pi;
    }
}

// ---- SIPGW-PBX: persist bindings asynchronously ---------------------------
static void on_binding_change(const std::string &aor,
                              const sipgw::Registrar::Binding &b,
                              bool removed)
{
    if (!app.db || !app.db->connected() || !app.cfg.pbx_persist_bindings) return;

    std::ostringstream sql;
    if (removed) {
        sql << "DELETE FROM pbx_binding WHERE aor = " << app.db->quote(aor);
        if (!b.contact_uri.empty())
            sql << " AND contact_uri = " << app.db->quote(b.contact_uri);
    } else {
        sql << "INSERT INTO pbx_binding (aor, contact_uri, transport, source_ip,"
               " source_port, call_id, cseq, user_agent, expires_at, updated_at)"
               " VALUES ("
            << app.db->quote(aor) << ", "
            << app.db->quote(b.contact_uri) << ", "
            << app.db->quote(b.transport) << ", "
            << app.db->quote(b.source_ip) << ", "
            << (int)b.source_port << ", "
            << app.db->quote(b.call_id) << ", "
            << (long)b.cseq << ", "
            << app.db->quote(b.user_agent) << ", "
            << "to_timestamp(" << (long)b.expires_at << "), now())"
               " ON CONFLICT (aor, contact_uri) DO UPDATE SET"
               " transport = EXCLUDED.transport,"
               " source_ip = EXCLUDED.source_ip,"
               " source_port = EXCLUDED.source_port,"
               " call_id = EXCLUDED.call_id,"
               " cseq = EXCLUDED.cseq,"
               " user_agent = EXCLUDED.user_agent,"
               " expires_at = EXCLUDED.expires_at,"
               " updated_at = now()";
    }
    // Fire-and-forget: registration churn must never block the event loop,
    // and the in-memory binding is already authoritative for routing.
    app.db->exec_async(sql.str());
}

// ---- SIPGW-PBX: refresh the subscriber cache ------------------------------
static void pbx_refresh_tick() {
    if (app.db && app.db->connected()) {
        // the registrar reloads in store.on_snapshot, once this asynchronous refresh has completed
        app.store.refresh(*app.db);
        if (!app.store.db_trunks().empty()) {
            app.cfg.providers = app.store.db_trunks();
            if (app.cfg.default_provider.empty() && !app.cfg.providers.empty())
                app.cfg.default_provider = app.cfg.providers[0].sp_name;
        }
    }
    app.refresh_timer->expires_from_now(
        Timing::seconds(app.cfg.pbx_refresh_seconds));
    app.refresh_timer->wait(boost::bind(&pbx_refresh_tick));
}

// ---- SIPGW-PBX: OPTIONS keepalive toward registered contacts --------------
// Two jobs at once: proves the endpoint is still alive, and refreshes the
// NAT pinhole on the router in front of it. Without this a phone behind NAT
// stays "registered" for the full expiry interval while being completely
// unreachable, because the mapping the REGISTER created has already timed
// out on the CPE.
static void pbx_qualify_tick() {
    if (app.router && app.store.loaded() && app.agent) {
        std::vector<sipgw::PbxExtension> exts = app.store.all_extensions();
        for (size_t i = 0; i < exts.size(); ++i) {
            std::vector<sipgw::ContactTarget> t = app.router->contacts_for(exts[i]);
            for (size_t j = 0; j < t.size(); ++j) {
                if (t[j].is_webrtc()) continue;   // WSS liveness is the socket
                IPAddress ip;
                if (!resolve_host(t[j].host, ip)) continue;
                std::ostringstream os;
                std::string host = telephony::advertise(app.cfg.local_sip_ip);
                os << "OPTIONS " << t[j].uri() << " SIP/2.0\r\n"
                   << "Via: SIP/2.0/UDP " << host << ":" << app.cfg.local_sip_port
                   << ";branch=z9hG4bK" << make_tag() << ";rport\r\n"
                   << "Max-Forwards: 70\r\n"
                   << "From: <sip:sipgw@" << host << ">;tag=" << make_tag() << "\r\n"
                   << "To: <" << t[j].uri() << ">\r\n"
                   << "Call-ID: qualify-" << make_tag() << "@" << host << "\r\n"
                   << "CSeq: " << app.options_cseq++ << " OPTIONS\r\n"
                   << "Contact: <sip:sipgw@" << host << ":"
                   << app.cfg.local_sip_port << ">\r\n"
                   << "User-Agent: SIPGW-PBX\r\n"
                   << "Content-Length: 0\r\n\r\n";
                app.agent->send_raw(EndPoint(ip, t[j].port), os.str());
            }
        }
    }
    app.qualify_timer->expires_from_now(
        Timing::seconds(app.cfg.pbx_qualify_seconds));
    app.qualify_timer->wait(boost::bind(&pbx_qualify_tick));
}

static void on_rtp_tap(const std::string &call_id, int direction,
                       const uint8_t *payload, size_t len, uint8_t pt) {
    app.media.on_rtp(call_id, direction, payload, len, pt);
    if (direction == 0) {
        std::map<std::string, std::string>::iterator pit = app.b2b_peer.find(call_id);
        if (pit != app.b2b_peer.end())
            app.media.on_rtp(pit->second, 1, payload, len, pt);
    }
    if (app.media.has_app(call_id)) return;
    char digit = 0;
    if (app.media.dtmf_digit(call_id, pt, payload, len, digit))
        pbx_on_feature_dtmf(call_id, digit);
}

static void expire_tick() {
    app.registrar->expire_bindings();
    app.expiry_timer->expires_from_now(Timing::seconds(30));
    app.expiry_timer->wait(boost::bind(&expire_tick));
}

// ============================================================================
int main(int argc, char *argv[]) {
    const char *ini_path = "gateway.ini";
    std::string gw_name_filter;
    if (argc >= 2) ini_path = argv[1];
    if (argc >= 3) gw_name_filter = argv[2];
    if (argc > 3 || (argc == 2 && std::string(argv[1]) == "-h")) {
        std::cerr << "usage: sipgw_app [gateway.ini] [gw_name]\n";
        return 1;
    }

    sipgw::IniConfigLoader loader(ini_path);
    if (!loader.load_all(gw_name_filter, app.cfg)) {
        std::cerr << "FATAL: INI config load failed: "
                  << loader.last_error() << "\n";
        return 1;
    }

    SIP_GW_TYPE = app.cfg.sip_gw_type;
    SIP_AGENT_DEBUG = app.cfg.sip_debug;
    SIP_LOG_ENABLED = app.cfg.sip_log;
    RTP_LATCH_MODE = app.cfg.rtp_latch_mode;
    capacity = app.cfg.capacity;
    memset(portnumber, 0, sizeof(portnumber));
    // Ensure UNS / dialout-RTP placeholders are inert (no control UDP peer)
    DIALOUT_RTP_IP = "0.0.0.0";
    DIALOUT_RTP_PORT = 0;
    SMS_Alert = 0;
    EMAIL_Alert = 0;

    std::cout << "Config: gw=" << app.cfg.gw_name
              << " sip=" << app.cfg.local_sip_ip << ":" << app.cfg.local_sip_port
              << " gw_type=" << SIP_GW_TYPE
              << " providers=" << app.cfg.providers.size()
              << " applications=" << app.cfg.applications.size()
              << " routes=" << app.cfg.routes.size()
              << " webrtc=" << (app.cfg.webrtc.present ? "yes" : "no")
              << "\n" << std::flush;

    if (!app.cfg.has_applications() && !app.cfg.webrtc.present &&
        !app.cfg.db_enabled) {
        std::cerr << "WARN: neither [application.*]/SBC nor [webrtc] enabled;"
                     " inbound calls will be rejected\n";
    }

    srtp_init();

    // The io_service must exist before anything that registers a
    // descriptor with it -- PgDatabase does, on its first async query.
    app.io = new IOService();

    app.registrar = new sipgw::Registrar(app.cfg.registrar_default_expires,
                                         app.cfg.registrar_min_expires);
    if (!app.registrar->load_accounts(app.cfg.accounts)) return 1;

    // ---- SIPGW-PBX: PostgreSQL subscriber layer --------------------------
    // Blocking work is confined to this startup block. Once io->run() is
    // entered, every database interaction goes through exec_async().
    if (app.cfg.db_enabled) {
        app.db = new sipgw::PgDatabase(app.io);
        std::string dberr;
        if (!app.db->connect(app.cfg.db_conninfo, dberr)) {
            std::cerr << "\nFATAL: database connect failed: " << dberr
                      << std::flush;
            return 1;
        }
        if (!app.store.load(*app.db, dberr)) {
            std::cerr << "\nFATAL: PBX config load failed: " << dberr
                      << std::flush;
            return 1;
        }
        // DB extensions replace INI [account.*] when db_enabled=1, so there
        // is exactly one source of truth for who may register.
        app.registrar->load_extensions(app.store.all_extensions());
        app.registrar->set_binding_change_handler(&on_binding_change);
        app.store.on_snapshot = []() {
            if (app.registrar) app.registrar->load_extensions(app.store.all_extensions());
        };
        app.router = new sipgw::ExtensionRouter(app.store, *app.registrar);
        if (!app.store.db_trunks().empty()) {
            app.cfg.providers = app.store.db_trunks();
            if (app.cfg.default_provider.empty())
                app.cfg.default_provider = app.cfg.providers[0].sp_name;
            std::cout << "\nPBX: using " << app.cfg.providers.size()
                      << " SIP trunks from database" << std::flush;
        }
        SIP_AGENT_DEBUG = app.store.settings().sip_debug;
        SIP_LOG_ENABLED = app.store.settings().sip_log;
        if (!app.store.settings().rtp_record_dir.empty())
            app.cfg.rtp_record_dir = app.store.settings().rtp_record_dir;
        if (!app.store.settings().media_dir.empty())
            app.cfg.media_dir = app.store.settings().media_dir;

        // Restore surviving bindings so a restart does not black-hole every
        // phone until its next REGISTER.
        sipgw::PgResult br = app.db->exec_sync(
            "SELECT aor, contact_uri, transport, source_ip, source_port, "
            "call_id, cseq, user_agent, "
            "EXTRACT(EPOCH FROM expires_at)::bigint AS exp_epoch "
            "FROM pbx_binding WHERE expires_at > now()");
        unsigned restored = 0;
        for (int i = 0; i < br.rows(); ++i) {
            sipgw::Registrar::Binding b;
            b.contact_uri = br.get(i, "contact_uri");
            b.transport   = br.get(i, "transport");
            b.source_ip   = br.get(i, "source_ip");
            b.source_port = (unsigned short)br.get_long(i, "source_port");
            b.call_id     = br.get(i, "call_id");
            b.cseq        = (unsigned int)br.get_long(i, "cseq");
            b.user_agent  = br.get(i, "user_agent");
            b.expires_at  = (time_t)br.get_long(i, "exp_epoch");
            app.registrar->restore_binding(br.get(i, "aor"), b);
            ++restored;
        }
        std::cout << "\nPBX: " << app.store.extension_count()
                  << " extensions, " << app.store.did_count()
                  << " DIDs, " << restored << " bindings restored"
                  << std::flush;
    }


    telephony::AdvertisedAddress::instance().bind_ip = app.cfg.local_sip_ip;
    telephony::AdvertisedAddress::instance().public_ip = app.cfg.public_ip;
    if (telephony::AdvertisedAddress::instance().active())
        std::cout << "\n[NAT] binding " << app.cfg.local_sip_ip << ", advertising public_ip "
                  << app.cfg.public_ip << " in SIP / SDP" << std::flush;

    IPAddress sip_ip, media_ip;
    IPAddress::parse_string(app.cfg.local_sip_ip, sip_ip);
    IPAddress::parse_string(app.cfg.local_media_ip.empty()
                            ? app.cfg.local_sip_ip
                            : app.cfg.local_media_ip, media_ip);

    app.agent = new SIPAgent(app.io, sip_ip, &g_callback,
                             app.cfg.channel_offset, app.cfg.capacity,
                             media_ip,
                             app.cfg.providers.empty() ? ""
                                 : app.cfg.providers[0].pivot_number);
    local_ip = telephony::advertise(app.cfg.local_sip_ip);   // header-only (Contact)
    g_callback.agent = app.agent;
    app.agent->set_register_handler(&on_register);
    app.agent->set_subscribe_handler(&on_subscribe);
    app.agent->set_register_outcome_handler(&on_register_outcome);
    app.agent->set_rtp_tap(&on_rtp_tap);
    app.media.init(app.io, app.agent.get(), app.db,
                   app.cfg.rtp_record_dir, app.cfg.media_dir);
    app.media.set_bot_done_handler(&on_media_app_done);
    app.media.set_mwi_handler(&pbx_send_mwi);
    app.media.set_vm_file_handler(&pbx_on_vm_file);
    if (!app.cfg.providers.empty())
        sipgw::apply_trunk_globals(app.cfg.providers[0], app.cfg.sip_gw_type);

    SIPError bind_err;
    if (!app.agent->bind(bind_err)) {
        std::cerr << "FATAL: SIP bind failed: " << bind_err.message() << "\n";
        return 1;
    }
    std::cout << "SIP/UDP listening on " << app.cfg.local_sip_ip
              << ":" << app.cfg.local_sip_port
              << " (B2BUA provider <-> application/SBC)\n" << std::flush;

    for (size_t i = 0; i < app.cfg.providers.size(); ++i) {
        sipgw::RegistrationManager::Pointer m =
            new sipgw::RegistrationManager(app.io, app.agent,
                                           app.cfg.providers[i],
                                           app.cfg.local_sip_ip,
                                           app.cfg.local_sip_port);
        m->start();
        app.reg_mgrs.push_back(m);
    }

    if (app.cfg.webrtc.present) {
        app.next_webrtc_port = (unsigned short)app.cfg.webrtc.rtp_port_start;
        app.wss = new sipgw::WSSignalingServer(
            app.io->inner(),
            app.cfg.webrtc.ws_listen_ip, app.cfg.webrtc.ws_listen_port,
            app.cfg.webrtc.tls_cert_path, app.cfg.webrtc.tls_key_path);
        app.wss->set_handlers(&on_ws_message, &on_ws_close);
        if (!app.wss->start())
            std::cerr << "WARN: WSS disabled (listen failed)\n";
    }

    app.expiry_timer = new Timer(app.io);
    app.expiry_timer->expires_from_now(Timing::seconds(30));
    app.expiry_timer->wait(boost::bind(&expire_tick));

    if (app.cfg.db_enabled) {
        app.refresh_timer = new Timer(app.io);
        app.refresh_timer->expires_from_now(
            Timing::seconds(app.cfg.pbx_refresh_seconds));
        app.refresh_timer->wait(boost::bind(&pbx_refresh_tick));

        app.qualify_timer = new Timer(app.io);
        app.qualify_timer->expires_from_now(
            Timing::seconds(app.cfg.pbx_qualify_seconds));
        app.qualify_timer->wait(boost::bind(&pbx_qualify_tick));
    }

    std::cout << "sipgw_app running (SIP B2BUA; UNS UDP removed)\n" << std::flush;
    app.io->run();
    return 0;
}
