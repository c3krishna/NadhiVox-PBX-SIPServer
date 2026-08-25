#ifndef __NITRO_IP_ADDRESS_HPP
#define __NITRO_IP_ADDRESS_HPP

#include <cassert>
#include <string>
#include <iostream>
#include <boost/asio/ip/address_v4.hpp>

#include <util/ByteRange.hpp>
#include "nitro/SystemError.hpp"

namespace nitro {

using namespace util;


class IPAddress {
    boost::asio::ip::address_v4 inner_;

public :
    IPAddress() {}

    IPAddress(const boost::asio::ip::address_v4 &inner)
        : inner_(inner)
    {}

    IPAddress(uint32_t addr)
        : inner_(addr)
    {}

    boost::asio::ip::address_v4 &inner() {
        return inner_;
    }

    const boost::asio::ip::address_v4 &inner() const {
        return inner_;
    }

    uint32_t to_uint32() const {
        return inner_.to_ulong();
    }

    std::string to_string() const {
        return inner_.to_string();
    }

    static bool parse_string(const ByteRange &bytes, IPAddress &ip_address) {
        std::string s(bytes.begin(), bytes.end());
        return parse_string(s, ip_address);
    }

    static bool parse_string(const char *s, IPAddress &ip_address) {
        SystemError error;
        boost::asio::ip::address_v4 addr =
            boost::asio::ip::address_v4::from_string(s, error.inner());
        if (error)
            return false;
        ip_address = addr;
        return true;
    }

    static bool parse_string(const std::string &s, IPAddress &ip_address) {
        SystemError error;
        boost::asio::ip::address_v4 addr =
            boost::asio::ip::address_v4::from_string(s, error.inner());
        if (error)
            return false;
        ip_address = addr;
        return true;
    }

    static IPAddress any() {
        return IPAddress(boost::asio::ip::address_v4::any());
    }

    static IPAddress broadcast() {
        return IPAddress(boost::asio::ip::address_v4::broadcast());
    }

    static IPAddress loopback() {
        return IPAddress(boost::asio::ip::address_v4::loopback());
    }

    bool operator==(const IPAddress &other) const {
        return inner_ == other.inner_;
    }

    bool operator!=(const IPAddress &other) const {
        return inner_ != other.inner_;
    }

    bool operator<(const IPAddress &other) const {
        return inner_ < other.inner_;
    }
};

inline std::ostream &operator<<(std::ostream &out, const IPAddress &a) {
    out << a.to_string();
    return out;
}


} // namespace nitro

#endif
