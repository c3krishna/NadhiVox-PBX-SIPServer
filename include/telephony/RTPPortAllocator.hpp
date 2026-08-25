#ifndef __TELEPHONY_RTP_PORT_ALLOCATOR_HPP
#define __TELEPHONY_RTP_PORT_ALLOCATOR_HPP

#include <deque>
#include <util/IntTypes.hpp>
#include <nitro/IOService.hpp>
#include <nitro/UDPSocket.hpp>


namespace telephony {

using namespace util;
using namespace nitro;


class RTPPortAllocator {
    std::deque<uint16_t> free_ports_;

public :
    RTPPortAllocator(uint16_t port_begin, uint16_t port_end) {
        for (uint16_t p = port_begin; p < port_end; p += 2)
            free_ports_.push_back(p);
    }

    // return 0 means failed
    uint16_t allocate_port(
        const IOService::Pointer &io_service,
        const IPAddress &local_ip_address,
        UDPSocket::Pointer &socket
    ) {
        while (free_ports_.size() > 0) {
            uint16_t port = free_ports_.front();
            free_ports_.pop_front();
            UDPSocket::Pointer sock = new UDPSocket(io_service);
            EndPoint end_point(local_ip_address, port);
            SystemError error;
            bool result = sock->open(error) && sock->bind(end_point, error);
            if (result) {
                socket = sock;
                return port;
            }
            sock->close_ignoring_errors();
        }
        return 0;
    }

    void deallocate_port(uint16_t port) {
        free_ports_.push_back(port);
    }
};


} // namespace telephony

#endif
