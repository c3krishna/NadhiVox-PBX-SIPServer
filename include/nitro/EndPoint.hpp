#ifndef __NITRO_END_POINT_HPP
#define __NITRO_END_POINT_HPP

#include <iostream>

#include <util/IntTypes.hpp>

#include "nitro/IPAddress.hpp"

namespace nitro {

class EndPoint {
    IPAddress ip_address_;
    uint16_t port_;

public :
    EndPoint()
        : port_(0)
    {}

    EndPoint(IPAddress ip_address, uint16_t port)
        : ip_address_(ip_address), port_(port)
    {}

    EndPoint(uint16_t port)
        : port_(port)
    {}

    const IPAddress &ip_address() const {
        return ip_address_;
    }

    uint16_t port() const {
        return port_;
    }
};

inline
std::ostream &operator<<(std::ostream &out, const EndPoint &end_point) {
    out << end_point.ip_address() << ":" << end_point.port();
    return out;
}


} // namespace nitro

#endif
