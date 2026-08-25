/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// RegistrationManager.hpp
//
// Requirement #8 (part 2): outbound registration retry policy.
//   Attempt REGISTER -> on failure retry after 1s, 2s, 4s, 8s, 16s.
//   After the 16s retry also fails (i.e. 6 total attempts), exit the
//   process so systemd / your watchdog restarts it (or ops is alerted).
//
// Wraps your existing SIPAgent::Register_request(...) and plugs into the
// response path where you already handle REGISTER_REQUEST responses in
// SIPSession::process_response (SIPAgent.hpp ~line 1442).
//
// Integration:
//   1. Construct one RegistrationManager per service provider after
//      IniConfigLoader::load_all() succeeds.
//   2. Call start(). It issues the first REGISTER for each DID.
//   3. From your SIPAgentCallback / response handling, forward the final
//      REGISTER outcome:
//        - 200 OK              -> reg_mgr->on_register_success(did);
//        - 401/407 handled internally by SIPAgent auth resend; only call
//          on_register_failure(did, code) for terminal failures
//          (403, 404, 5xx, or transaction timeout).
//   4. On success the manager schedules re-registration at
//      reregister_interval_min (your REGISTER_TIME_INTERVAL_IN_MIN).

#ifndef __SIPGW_REGISTRATION_MANAGER_HPP
#define __SIPGW_REGISTRATION_MANAGER_HPP

#include <string>
#include <map>
#include <cstdlib>
#include <iostream>
#include <boost/bind.hpp>
#include <boost/date_time/posix_time/posix_time.hpp>
#include <nitro/IOService.hpp>
#include <nitro/Timer.hpp>
#include <telephony/SIPAgent.hpp>
#include <telephony/SIPURI.hpp>
#include <telephony/SipTrunkProfile.hpp>
#include <misc/Helpers.hpp>
#include <netdb.h>
#include <arpa/inet.h>
#include "Config.hpp"

namespace sipgw {

using namespace nitro;
using namespace telephony;

class RegistrationManager : public util::SharedObject {
public:
    typedef boost::intrusive_ptr<RegistrationManager> Pointer;

    // Backoff schedule in seconds: 1 + 2 + 4 + 8 + 16 (then exit).
    static const int MAX_RETRIES = 5;

    RegistrationManager(
        const IOService::Pointer &io_service,
        const SIPAgent::Pointer  &agent,
        const ServiceProviderConfig &sp,
        const std::string &local_sip_ip,
        unsigned short local_sip_port
    )
        : io_service_(io_service), agent_(agent), sp_(sp),
          local_sip_ip_(local_sip_ip), local_sip_port_(local_sip_port)
    {}

    void start() {
        if (!sp_.register_required) {
            log("register_required=0, skipping registration for " + sp_.sp_name);
            return;
        }
        for (size_t i = 0; i < sp_.register_dids.size(); ++i) {
            DIDState &st = dids_[sp_.register_dids[i]];
            st.did = sp_.register_dids[i];
            st.retry_count = 0;
            attempt_register(st);
        }
    }

    // ---- called from your SIP response path -----------------------------

    void on_register_success(const std::string &did) {
        std::map<std::string, DIDState>::iterator it = dids_.find(did);
        if (it == dids_.end()) return;
        DIDState &st = it->second;
        st.retry_count = 0;                       // reset backoff on success
        cancel_timer(st);
        log("REGISTERED " + did + " @ " + sp_.sp_name);
        schedule_reregister(st);
    }

    // Terminal failure only (403/404/5xx/timeout). 401/407 stays inside
    // SIPAgent's digest-auth resend logic exactly as today.
    void on_register_failure(const std::string &did, int code) {
        std::map<std::string, DIDState>::iterator it = dids_.find(did);
        if (it == dids_.end()) return;
        DIDState &st = it->second;

        if (st.retry_count >= MAX_RETRIES) {
            // 1+2+4+8+16 exhausted -> requirement: exit the process.
            std::cerr << "\nFATAL: registration for DID " << did
                      << " on provider " << sp_.sp_name
                      << " failed after " << (MAX_RETRIES + 1)
                      << " attempts (last code " << code
                      << "). Exiting process.\n" << std::flush;
            ::exit(EXIT_FAILURE);
        }

        int delay = 1 << st.retry_count;          // 1, 2, 4, 8, 16
        st.retry_count++;
        log("REGISTER failed for " + did + " (code " + itoa_(code)
            + "), retry #" + itoa_(st.retry_count) + " in "
            + itoa_(delay) + "s");

        if (!st.timer) st.timer = new Timer(io_service_);
        st.timer->expires_from_now(Timing::seconds(delay));
        st.timer->wait(boost::bind(&RegistrationManager::attempt_register_cb,
                                   Pointer(this), st.did));
    }

    // SIPGW-EXT: called from SIPAgent register-outcome hook.
    // Prefer call_id match; fall back to DID (local URI user).
    bool on_register_outcome(const std::string &call_id,
                             const std::string &did, int code) {
        std::map<std::string, DIDState>::iterator it = dids_.end();
        if (!call_id.empty()) {
            for (std::map<std::string, DIDState>::iterator i = dids_.begin();
                 i != dids_.end(); ++i) {
                if (i->second.call_id == call_id) { it = i; break; }
            }
        }
        if (it == dids_.end() && !did.empty())
            it = dids_.find(did);
        if (it == dids_.end()) return false;
        if (code == 200) on_register_success(it->second.did);
        else on_register_failure(it->second.did, code);
        return true;
    }

private:
    struct DIDState {
        std::string    did;
        int            retry_count;
        std::string    call_id;                   // stable across re-REGISTERs
        Timer::Pointer timer;
        DIDState() : retry_count(0) {}
    };

    void attempt_register_cb(std::string did) {   // by value: timer callback
        std::map<std::string, DIDState>::iterator it = dids_.find(did);
        if (it != dids_.end()) attempt_register(it->second);
    }

    void attempt_register(DIDState &st) {
        log("REGISTERING " + st.did);
        sipgw::apply_trunk_globals(sp_, SIP_GW_TYPE);

        // Build URIs over persistent DIDState/config strings (SIPURI holds
        // ByteRanges, so the backing strings must outlive the call).
        static const std::string scheme_sip = "sip";
        SIPURI local_uri(misc::string_to_bytes(scheme_sip),
                         misc::string_to_bytes(st.did),
                         misc::string_to_bytes(sp_.sip_domain),
                         0, ByteRange());
        SIPURI remote_uri = local_uri;
        SIPURI contact_uri(misc::string_to_bytes(scheme_sip),
                           misc::string_to_bytes(st.did),
                           misc::string_to_bytes(local_sip_ip_),
                           0, ByteRange());

        std::string proxy_host = sp_.outbound_proxy_host.empty()
                               ? sp_.sip_proxy_host : sp_.outbound_proxy_host;
        unsigned short proxy_port = sp_.outbound_proxy_host.empty()
                               ? sp_.sip_proxy_port : sp_.outbound_proxy_port;

        IPAddress proxy_ip, local_ip;
        if (!IPAddress::parse_string(resolve_ipv4(proxy_host), proxy_ip)) {
            log("cannot resolve proxy host '" + proxy_host + "'");
            on_register_failure(st.did, 0);
            return;
        }
        IPAddress::parse_string(local_sip_ip_, local_ip);
        EndPoint remote_ep(proxy_ip, proxy_port);
        EndPoint local_rtp_ep(local_ip, 0);

        // Reuse Call-ID across re-REGISTER (RFC 3261 §10.2 recommends same
        // Call-ID with increasing CSeq for refreshes; SIPAgent increments
        // Register_CSeq_Value_).
        std::string header = "";                  // extra headers if needed
        std::string local_tag = "";               // let session generate

        st.call_id = agent_->Register_request(
            contact_uri, remote_ep, remote_uri, local_uri,
            local_rtp_ep, st.call_id, local_tag, header,
            sipgw::profile_expires_override(
                sipgw::profile_to_gw_type(sp_.profile, SIP_GW_TYPE),
                sp_.register_expires));
    }

    void schedule_reregister(DIDState &st) {
        if (!st.timer) st.timer = new Timer(io_service_);
        st.timer->expires_from_now(
            Timing::seconds(sp_.reregister_interval_min * 60));
        st.timer->wait(boost::bind(&RegistrationManager::attempt_register_cb,
                                   Pointer(this), st.did));
    }

    void cancel_timer(DIDState &st) {
        if (st.timer) st.timer->cancel();
    }

    // Resolve hostname to dotted IPv4 (returns input if already an IP)
    static std::string resolve_ipv4(const std::string &host) {
        struct in_addr a;
        if (inet_pton(AF_INET, host.c_str(), &a) == 1) return host;
        struct hostent *he = gethostbyname(host.c_str());
        if (he && he->h_addrtype == AF_INET && he->h_addr_list[0]) {
            char buf[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, he->h_addr_list[0], buf, sizeof(buf));
            return buf;
        }
        return host;
    }

    static std::string itoa_(int v) {
        char b[16]; snprintf(b, sizeof(b), "%d", v); return b;
    }

    void log(const std::string &msg) {
        boost::posix_time::ptime t =
            boost::posix_time::second_clock::local_time();
        std::cout << "\n" << t << "\t[RegMgr:" << sp_.sp_name << "] "
                  << msg << std::flush;
    }

    IOService::Pointer io_service_;
    SIPAgent::Pointer  agent_;
    ServiceProviderConfig sp_;
    std::string        local_sip_ip_;
    unsigned short     local_sip_port_;
    std::map<std::string, DIDState> dids_;
};

} // namespace sipgw

#endif // __SIPGW_REGISTRATION_MANAGER_HPP
