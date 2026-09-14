/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// SipTrunkProfile.hpp — per-trunk dialect instead of a process-wide SIP_GW_TYPE.

#ifndef __SIPGW_TRUNK_PROFILE_HPP
#define __SIPGW_TRUNK_PROFILE_HPP

#include <string>
#include <cctype>
#include "Config.hpp"

#ifndef SHARING_GW
#define SHARING_GW      1
#define TATA_SIP        2
#define RELIANCE_SIP    3
#define VODAFONE_SIP    4
#define AIRTEL_SIP      5
#define BSNL_SIP        6
#endif

namespace sipgw {

static const unsigned int MAX_SIP_TRUNKS = 5;

inline std::string profile_lower(std::string s) {
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = (char)std::tolower((unsigned char)s[i]);
    return s;
}

inline int profile_to_gw_type(const std::string &profile, int fallback = AIRTEL_SIP) {
    std::string n = profile_lower(profile);
    if (n.empty()) return fallback;
    if (n == "generic" || n == "sharing" || n == "rfc" || n == "rfc3261")
        return SHARING_GW;
    if (n == "tata") return TATA_SIP;
    if (n == "reliance") return RELIANCE_SIP;
    if (n == "vodafone" || n == "voda") return VODAFONE_SIP;
    if (n == "airtel") return AIRTEL_SIP;
    if (n == "bsnl") return BSNL_SIP;
    if (n.size() == 1 && n[0] >= '1' && n[0] <= '6')
        return n[0] - '0';
    return fallback;
}

inline const char *gw_type_to_profile(int t) {
    switch (t) {
    case SHARING_GW:   return "generic";
    case TATA_SIP:     return "tata";
    case RELIANCE_SIP: return "reliance";
    case VODAFONE_SIP: return "vodafone";
    case AIRTEL_SIP:   return "airtel";
    case BSNL_SIP:     return "bsnl";
    default:           return "airtel";
    }
}

inline unsigned int profile_expires_override(int gw_type, unsigned int configured) {
    if (gw_type == AIRTEL_SIP) return configured ? configured : 3600;
    if (gw_type == BSNL_SIP) return configured ? configured : 1800;
    return configured ? configured : 3600;
}

inline bool codec_pref_has(const std::string &prefs, const char *name) {
    std::string p = profile_lower(prefs);
    std::string n = profile_lower(name);
    if (p.empty()) p = "pcma,pcmu";
    size_t at = 0;
    while (at < p.size()) {
        size_t comma = p.find(',', at);
        if (comma == std::string::npos) comma = p.size();
        std::string tok = p.substr(at, comma - at);
        while (!tok.empty() && tok[0] == ' ') tok.erase(0, 1);
        while (!tok.empty() && tok[tok.size() - 1] == ' ') tok.erase(tok.size() - 1);
        if (tok == n) return true;
        at = comma + 1;
    }
    return false;
}

} // namespace sipgw

extern int SIP_GW_TYPE;
extern std::string Reg_UserName;
extern std::string Reg_PassWord;
extern std::string Pivotno;
extern std::string SIP_CODEC_PREFS;
extern bool SIP_AGENT_DEBUG;
extern bool SIP_LOG_ENABLED;

namespace sipgw {

inline void apply_trunk_globals(const ServiceProviderConfig &sp, int gateway_fallback) {
    int gw = profile_to_gw_type(sp.profile, sp.sip_gw_type ? sp.sip_gw_type : gateway_fallback);
    ::SIP_GW_TYPE = gw;
    if (!sp.auth_username.empty()) telephony::Reg_UserName = sp.auth_username;
    if (!sp.auth_password.empty()) telephony::Reg_PassWord = sp.auth_password;
    if (!sp.pivot_number.empty()) telephony::Pivotno = sp.pivot_number;
    ::SIP_CODEC_PREFS = sp.codec_prefs.empty() ? "PCMA,PCMU,G722" : sp.codec_prefs;
}

} // namespace sipgw

#endif
