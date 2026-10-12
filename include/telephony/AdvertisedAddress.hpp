#ifndef __TELEPHONY_ADVERTISED_ADDRESS_HPP
#define __TELEPHONY_ADVERTISED_ADDRESS_HPP

// AdvertisedAddress — 1:1 NAT support (e.g. an AWS Elastic IP).
//
// The host can only bind its private address, but phones, trunks and browsers must be told the public one.
// With [gateway] public_ip=<ip>, every address the gateway writes into SIP (Via, Contact) or SDP (o=, c=,
// ICE candidate) that equals the bind address local_sip_ip is replaced by public_ip. Sockets still bind
// local_sip_ip. Empty public_ip = no translation (previous behaviour).

#include <string>
#include "nitro/IPAddress.hpp"
#include "nitro/EndPoint.hpp"

namespace telephony {

struct AdvertisedAddress {
    std::string bind_ip;     // local_sip_ip (what the sockets bind)
    std::string public_ip;   // what peers are told

    static AdvertisedAddress &instance() {
        static AdvertisedAddress a;
        return a;
    }
    bool active() const { return !public_ip.empty() && !bind_ip.empty() && public_ip != bind_ip; }
};

inline std::string advertise(const std::string &ip) {
    const AdvertisedAddress &a = AdvertisedAddress::instance();
    return (a.active() && ip == a.bind_ip) ? a.public_ip : ip;
}

inline nitro::IPAddress advertise(const nitro::IPAddress &ip) {
    const AdvertisedAddress &a = AdvertisedAddress::instance();
    if (!a.active() || ip.to_string() != a.bind_ip) return ip;
    nitro::IPAddress pub;
    return nitro::IPAddress::parse_string(a.public_ip, pub) ? pub : ip;
}

inline nitro::EndPoint advertise(const nitro::EndPoint &ep) {
    return nitro::EndPoint(advertise(ep.ip_address()), ep.port());
}

} // namespace telephony

#endif
