#ifndef __NITRO_UDP_SOCKET_HPP
#define __NITRO_UDP_SOCKET_HPP

#include <cassert>

#include <boost/function.hpp>
#include <boost/bind.hpp>
#include <boost/asio.hpp>

#include <util/SharedBuffer.hpp>
#include <util/ByteRange.hpp>

#include "nitro/SystemError.hpp"
#include "nitro/IOService.hpp"
#include "nitro/EndPoint.hpp"

namespace nitro {

using namespace util;

class UDPSocket : public SharedObject {
public :
    typedef boost::intrusive_ptr<UDPSocket> Pointer;
    typedef boost::asio::ip::udp::socket::native_handle_type Handle;

    typedef boost::function<
        void (
            const SystemError &error,
            const EndPoint &from_end_point,
            size_t size
        )
    > ReceiveHandler;

    typedef boost::function<void (const SystemError &error)> SendHandler;

private :
    IOService::Pointer io_service_;
    boost::asio::ip::udp::socket inner_;
    bool closed_;
    boost::asio::ip::udp::endpoint receive_end_point_;

public :
    UDPSocket(const IOService::Pointer &io_service)
        :
        io_service_(io_service),
        inner_(io_service_->inner()),
        closed_(true)
    {}

    UDPSocket(const IOService::Pointer &io_service, Handle handle)
        :
        io_service_(io_service),
        inner_(
            io_service_->inner(),
            boost::asio::ip::udp::v4(),
            handle
        ),
        closed_(false)
    {}

    const IOService::Pointer &io_service() const {
        return io_service_;
    }

    Handle handle() {
        return inner_.native_handle();
    }

    boost::asio::ip::udp::socket &inner() {
        return inner_;
    }

    const boost::asio::ip::udp::socket &inner() const {
        return inner_;
    }

    bool close(SystemError &error) {
        closed_ = true;
        inner_.close(error.inner());
        if (error)
            return false;
        return true;
    }

    void close_ignoring_errors() {
        SystemError error;
        close(error);
    }

    bool open(SystemError &error) {
        inner_.open(boost::asio::ip::udp::v4() , error.inner());
        if (error)
            return false;
        closed_ = false;
        return true;
    }

    bool bind(const EndPoint &end_point, SystemError &error) {
        boost::asio::ip::udp::endpoint boost_end_point(
            boost::asio::ip::address(end_point.ip_address().inner()),
            end_point.port()
        );
        inner_.bind(boost_end_point, error.inner());
        if (error)
            return false;
        return true;
    }

    bool local_end_point(EndPoint &end_point, SystemError &error) {
        boost::asio::ip::udp::endpoint ep;
        ep = inner_.local_endpoint(error.inner());
        if (error)
            return false;
        end_point = EndPoint(
            IPAddress(ep.address().to_v4()),
            ep.port()
        );
        return true;
    }

    void receive(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner,
        const ReceiveHandler &handler
    ) {
        intrusive_ptr_add_ref(this);
        inner_.async_receive_from(
            boost::asio::buffer(bytes.begin(), bytes.size()),
            receive_end_point_,
            boost::bind(
                &UDPSocket::handle_receive,
                this,
                boost::asio::placeholders::error,
                boost::asio::placeholders::bytes_transferred,
                owner,
                handler
            )
        );
    }

    void send(
        const EndPoint &to_end_point,
        const ByteRange &bytes,
        const SharedObject::Pointer &owner,
        const SendHandler &handler
    ) {
        intrusive_ptr_add_ref(this);
        boost::asio::ip::udp::endpoint boost_end_point(
            boost::asio::ip::address(to_end_point.ip_address().inner()),
            to_end_point.port()
        );
        inner_.async_send_to(
            boost::asio::buffer(bytes.begin(), bytes.size()),
            boost_end_point,
            boost::bind(
                &UDPSocket::handle_send,
                this,
                boost::asio::placeholders::error,
                owner,
                handler
            )
        );
    }

private :
    void handle_receive(
        const boost::system::error_code &error,
        size_t bytes_received,
        const SharedObject::Pointer &owner,
        const ReceiveHandler &handler
    ) {
        Pointer self = this;
        intrusive_ptr_release(this);
        if (closed_)
            return;
        if (error == boost::asio::error::operation_aborted)
            return;
        SystemError error2(error);
        if (error2) {
            handler(error2, EndPoint(), 0);
            return;
        }
        EndPoint from_end_point(
            IPAddress(receive_end_point_.address().to_v4()),
            receive_end_point_.port()
        );
        handler(error2, from_end_point, bytes_received);
    }

    void handle_send(
        const boost::system::error_code &error,
        const SharedObject::Pointer &owner,
        const SendHandler &handler
    ) {
        Pointer self = this;
        intrusive_ptr_release(this);
        if (closed_)
            return;
        if (error == boost::asio::error::operation_aborted)
            return;
        handler(SystemError(error));
    }
};


} // namespace nitro

#endif
