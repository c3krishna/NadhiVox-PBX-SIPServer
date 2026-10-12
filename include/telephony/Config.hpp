/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// Config.hpp — shared configuration types (INI-backed, no database).

#ifndef __SIPGW_CONFIG_HPP
#define __SIPGW_CONFIG_HPP

#include <string>
#include <vector>

namespace sipgw {

struct ServiceProviderConfig {
    unsigned int sp_id;
    std::string  sp_name;
    std::string  sip_proxy_host;
    unsigned short sip_proxy_port;
    std::string  sip_domain;
    std::string  outbound_proxy_host;
    unsigned short outbound_proxy_port;
    bool         register_required;
    std::string  auth_username;
    std::string  auth_password;
    std::string  auth_realm;
    unsigned int register_expires;
    unsigned int reregister_interval_min;
    std::string  pivot_number;
    std::string  rtp_ip;
    unsigned int rtp_port_start;
    unsigned int rtp_port_end;
    std::string  codec_prefs;
    bool         send_sdp_in_ringing;
    bool         health_check_enabled;
    unsigned int health_check_interval_sec;
    std::vector<std::string> register_dids;
    std::string  profile;          // generic|airtel|tata|reliance|vodafone|bsnl
    int          sip_gw_type;      // 0 = derive from profile / gateway default
    int          tenant_id;

    ServiceProviderConfig()
        : sp_id(0), sip_proxy_port(5060), outbound_proxy_port(0),
          register_required(true), register_expires(3600),
          reregister_interval_min(10), rtp_port_start(10000),
          rtp_port_end(20000), send_sdp_in_ringing(false),
          health_check_enabled(false), health_check_interval_sec(60),
          sip_gw_type(0), tenant_id(0) {}
};

struct WebRTCConfig {
    bool         present;
    std::string  ws_listen_ip;
    std::string  media_ip;      // browser-facing media bind (empty: local_sip_ip when public_ip is set, else local_media_ip)
    unsigned short ws_listen_port;
    std::string  tls_cert_path, tls_key_path;
    std::string  dtls_cert_path, dtls_key_path;
    std::string  stun_server;
    std::string  turn_server;
    std::string  turn_transport;
    std::string  turn_username, turn_password;
    bool         turn_use_rest_auth;
    std::string  turn_rest_secret;
    bool         ice_lite;
    unsigned int rtp_port_start, rtp_port_end;
    bool         opus_enabled;
    bool         g722_enabled;

    WebRTCConfig()
        : present(false), ws_listen_port(8089), turn_use_rest_auth(false),
          ice_lite(true), rtp_port_start(20000), rtp_port_end(30000),
          opus_enabled(true), turn_transport("udp"), g722_enabled(true) {}
};

struct SipAccountConfig {
    unsigned int account_id;
    std::string  username;
    std::string  domain;
    std::string  realm;
    std::string  password;
    std::string  ha1;
    bool         enabled;
    unsigned int max_contacts;
    bool         webrtc_allowed;

    SipAccountConfig()
        : account_id(0), enabled(true), max_contacts(3), webrtc_allowed(true) {}
};

// Application / telco virtual-SBC / custom SIPGW peer.
struct ApplicationPeerConfig {
    bool         present;
    std::string  name;             // key used in routes (e.g. "vsbc1")
    std::string  host;
    unsigned short port;
    std::string  domain;
    std::string  outbound_host;
    unsigned short outbound_port;
    std::vector<std::string> allowed_ips;
    int          priority;         // lower = preferred when multiple match

    ApplicationPeerConfig()
        : present(false), port(5060), outbound_port(0), priority(100) {}
};

// Route rule: match called number (exact or prefix*) → peer.
// target_kind: "application" | "provider"
struct RouteRule {
    std::string name;
    std::string match;             // "9180411*" or exact DID or "*" / "default"
    std::string target_kind;       // application | provider
    std::string target_name;       // application name or provider sp_name
    int         priority;          // lower wins among matches
    bool        enabled;

    RouteRule() : priority(100), enabled(true) {}
};

struct Config {
    unsigned int  gw_id;
    std::string   gw_name;
    std::string   local_sip_ip;
    unsigned short local_sip_port;
    std::string   local_media_ip;
    std::string   public_ip;        // 1:1 NAT: address written into SIP/SDP instead of local_sip_ip (empty = none)
    unsigned int  channel_offset;
    unsigned int  capacity;
    int           sip_gw_type;

    unsigned int  registrar_default_expires;
    unsigned int  registrar_min_expires;

    // SIPGW-PBX: PostgreSQL-backed subscriber data.
    // db_enabled=0 keeps the legacy INI-only behaviour byte-for-byte.
    bool          db_enabled;
    std::string   db_conninfo;
    unsigned int  pbx_refresh_seconds;   // cache refresh cadence
    unsigned int  pbx_qualify_seconds;   // OPTIONS keepalive cadence
    bool          pbx_persist_bindings;  // write registrations to pbx_binding
    int           rtp_latch_mode;        // 0=off 1=latch-once 2=re-latch
    bool          sip_log;
    bool          sip_debug;
    std::string   rtp_record_dir;
    std::string   media_dir;
    std::string   admin_token;

    // Defaults used when no [route.*] matches
    std::string   default_application;   // application name
    std::string   default_provider;      // provider sp_name

    std::vector<ServiceProviderConfig> providers;
    std::vector<ApplicationPeerConfig> applications;
    std::vector<RouteRule> routes;
    std::vector<SipAccountConfig> accounts;
    WebRTCConfig webrtc;

    Config()
        : gw_id(1), local_sip_port(5060),
          channel_offset(0), capacity(100),
          sip_gw_type(5),
          registrar_default_expires(3600), registrar_min_expires(60),
          db_enabled(false), pbx_refresh_seconds(60),
          pbx_qualify_seconds(30), pbx_persist_bindings(true),
          rtp_latch_mode(1), sip_log(true), sip_debug(false),
          rtp_record_dir("/var/lib/sipgw/recordings"),
          media_dir("/var/lib/sipgw/media") {}

    bool has_applications() const { return !applications.empty(); }

    const ApplicationPeerConfig *find_application(const std::string &name) const {
        for (size_t i = 0; i < applications.size(); ++i)
            if (applications[i].name == name) return &applications[i];
        return NULL;
    }

    const ServiceProviderConfig *find_provider(const std::string &name) const {
        for (size_t i = 0; i < providers.size(); ++i)
            if (providers[i].sp_name == name) return &providers[i];
        return NULL;
    }
};

} // namespace sipgw

#endif // __SIPGW_CONFIG_HPP
