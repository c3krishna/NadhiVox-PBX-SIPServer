#ifndef __NITRO_TCP_SOCKET_HPP
#define __NITRO_TCP_SOCKET_HPP

#include <cassert>

#include <boost/function.hpp>
#include <boost/bind.hpp>
#include <boost/asio.hpp>

#include <util/SharedObject.hpp>
#include <util/ByteRange.hpp>

#include "nitro/SystemError.hpp"
#include "nitro/IOService.hpp"
#include "nitro/EndPoint.hpp"


namespace nitro {

using namespace util;

enum ShutdownType {
    SHUTDOWN_READ,
    SHUTDOWN_WRITE,
    SHUTDOWN_BOTH
};

class TCPSocket : public SharedObject {
public :
    typedef boost::intrusive_ptr<TCPSocket> Pointer;
    typedef boost::asio::ip::tcp::socket::native_handle_type Handle;

    typedef boost::function<void (const SystemError &error)> ConnectHandler;

    typedef boost::function<
        void (const SystemError &error, size_t size)
    > WriteSomeHandler;
    typedef boost::function<void (const SystemError &error)> WriteHandler;

    typedef boost::function<
        void (const SystemError &error, size_t size)
    > ReadSomeHandler;
    typedef boost::function<void (const SystemError &error)> ReadHandler;

private :
    IOService::Pointer io_service_;
    boost::asio::ip::tcp::socket inner_;
    bool closed_;

public :
    TCPSocket(const IOService::Pointer &io_service)
        :
        io_service_(io_service),
        inner_(io_service_->inner()),
        closed_(true)
    {}

    TCPSocket(const IOService::Pointer &io_service, Handle handle)
        :
        io_service_(io_service),
        inner_(
            io_service_->inner(),
            boost::asio::ip::tcp::v4(),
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

    boost::asio::ip::tcp::socket &inner() {
        return inner_;
    }

    const boost::asio::ip::tcp::socket &inner() const {
        return inner_;
    }

    void set_as_newly_accepted() {
        closed_ = false;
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
        inner_.open(boost::asio::ip::tcp::v4() , error.inner());
        if (error)
            return false;
        closed_ = false;
        return true;
    }

    bool shutdown(ShutdownType what, SystemError &error) {
        boost::asio::socket_base::shutdown_type st;
        switch (what) {
        case SHUTDOWN_READ :
            st = boost::asio::socket_base::shutdown_receive;
            break;
        case SHUTDOWN_WRITE :
            st = boost::asio::socket_base::shutdown_send;
            break;
        case SHUTDOWN_BOTH :
            st = boost::asio::socket_base::shutdown_both;
            break;
        default :
            assert(false);
        }
        inner_.shutdown(st, error.inner());
        if (error)
            return false;
        return true;
    }

    void connect(
        const EndPoint &end_point,
        const ConnectHandler &handler
    ) {
        boost::asio::ip::tcp::endpoint boost_end_point(
            boost::asio::ip::address(end_point.ip_address().inner()),
            end_point.port()
        );

        intrusive_ptr_add_ref(this);
        inner_.async_connect(
            boost_end_point,
            boost::bind(
                &TCPSocket::handle_connect,
                this,
                boost::asio::placeholders::error,
                handler
            )
        );
    }

    bool local_end_point(EndPoint &end_point, SystemError &error) {
        boost::asio::ip::tcp::endpoint ep;
        ep = inner_.local_endpoint(error.inner());
        if (error)
            return false;
        end_point = EndPoint(
            IPAddress(ep.address().to_v4()),
            ep.port()
        );
        return true;
    }

    bool remote_end_point(EndPoint &end_point, SystemError &error) {
        boost::asio::ip::tcp::endpoint ep;
        ep = inner_.remote_endpoint(error.inner());
        if (error)
            return false;
        end_point = EndPoint(
            IPAddress(ep.address().to_v4()),
            ep.port()
        );
        return true;
    }

    void write_some(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner,
        const WriteSomeHandler &handler
    ) {
        intrusive_ptr_add_ref(this);
        inner_.async_send(
            boost::asio::buffer(bytes.begin(), bytes.size()),
            boost::bind(
                &TCPSocket::handle_write_some,
                this,
                boost::asio::placeholders::error,
                boost::asio::placeholders::bytes_transferred,
                owner,
                handler
            )
        );
    }

    void write(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner,
        const WriteHandler &handler
    ) {
        intrusive_ptr_add_ref(this);
        boost::asio::async_write(
            inner_,
            boost::asio::buffer(bytes.begin(), bytes.size()),
            boost::bind(
                &TCPSocket::handle_write,
                this,
                boost::asio::placeholders::error,
                boost::asio::placeholders::bytes_transferred,
                owner,
                handler
            )
        );
    }

    void read_some(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner,
        const ReadSomeHandler &handler
    ) {
        intrusive_ptr_add_ref(this);
        inner_.async_receive(
            boost::asio::buffer(bytes.begin(), bytes.size()),
            boost::bind(
                &TCPSocket::handle_read_some,
                this,
                boost::asio::placeholders::error,
                boost::asio::placeholders::bytes_transferred,
                owner,
                handler
            )
        );
    }

    void read(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner,
        const ReadHandler &handler
    ) {
        intrusive_ptr_add_ref(this);
        boost::asio::async_read(
            inner_,
            boost::asio::buffer(bytes.begin(), bytes.size()),
            boost::bind(
                &TCPSocket::handle_read,
                this,
                boost::asio::placeholders::error,
                boost::asio::placeholders::bytes_transferred,
                owner,
                handler
            )
        );
    }

private :
    void handle_connect(
        const boost::system::error_code &error,
        const ConnectHandler &handler
    ) {
        Pointer self = this;
        intrusive_ptr_release(this);
        if (closed_)
            return;
        if (error == boost::asio::error::operation_aborted)
            return;
        handler(SystemError(error));
    }

    void handle_write_some(
        const boost::system::error_code &error,
        size_t bytes_transferred,
        const SharedObject::Pointer &owner,
        const WriteSomeHandler &handler
    ) {
        Pointer self = this;
        intrusive_ptr_release(this);
        if (closed_)
            return;
        if (error == boost::asio::error::operation_aborted)
            return;
        handler(SystemError(error), bytes_transferred);
    }

    void handle_write(
        const boost::system::error_code &error,
        size_t bytes_transferred,
        const SharedObject::Pointer &owner,
        const WriteHandler &handler
    ) {
        Pointer self = this;
        intrusive_ptr_release(this);
        if (closed_)
            return;
        if (error == boost::asio::error::operation_aborted)
            return;
        handler(SystemError(error));
    }

    void handle_read_some(
        const boost::system::error_code &error,
        size_t bytes_transferred,
        const SharedObject::Pointer &owner,
        const ReadSomeHandler &handler
    ) {
        Pointer self = this;
        intrusive_ptr_release(this);
        if (closed_)
            return;
        if (error == boost::asio::error::operation_aborted)
            return;
        if (error == boost::asio::error::eof) {
            assert(bytes_transferred == 0);
            handler(SystemError(), 0);
            return;
        }
        handler(SystemError(error), bytes_transferred);
    }

    void handle_read(
        const boost::system::error_code &error,
        size_t bytes_transferred,
        const SharedObject::Pointer &owner,
        const ReadHandler &handler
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
