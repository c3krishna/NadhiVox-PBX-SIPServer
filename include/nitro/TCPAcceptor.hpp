#ifndef __NITRO_TCP_ACCEPTOR_HPP
#define __NITRO_TCP_ACCEPTOR_HPP

#include <boost/function.hpp>
#include <boost/bind.hpp>
#include <boost/asio.hpp>

#include <util/IntTypes.hpp>
#include <util/SharedObject.hpp>

#include "nitro/SystemError.hpp"
#include "nitro/IOService.hpp"
#include "nitro/EndPoint.hpp"
#include "nitro/TCPSocket.hpp"


namespace nitro {

using namespace util;

class TCPAcceptor : public SharedObject {
public :
    typedef boost::intrusive_ptr<TCPAcceptor> Pointer;
    typedef boost::function<void (const TCPSocket::Pointer &)> Handler;

private :
    IOService::Pointer io_service_;
    int listen_backlog_;
    Handler handler_;

    boost::asio::ip::tcp::acceptor inner_;

public :
    TCPAcceptor(
        const IOService::Pointer &io_service,
        int listen_backlog = 50
    )
        :
        io_service_(io_service),
        listen_backlog_(listen_backlog),
        inner_(io_service_->inner())
    {}

    void set_handler(const Handler &handler) {
        handler_ = handler;
    }

    bool listen(
        const EndPoint &end_point,
        SystemError &error,
        bool also_start = true
    ) {
        inner_.open(boost::asio::ip::tcp::v4(), error.inner());
        if (error)
            return false;
        inner_.set_option(boost::asio::ip::tcp::acceptor::reuse_address(true));
        boost::asio::ip::tcp::endpoint boost_end_point(
            boost::asio::ip::address(end_point.ip_address().inner()),
            end_point.port()
        );
        inner_.bind(boost_end_point, error.inner());
        if (error) {
            SystemError error2;
            inner_.close(error2.inner());
            return false;
        }
        inner_.listen(listen_backlog_, error.inner());
        if (error) {
            SystemError error2;
            inner_.close(error2.inner());
            return false;
        }

        if (also_start)
            start();
        return true;
    }

    bool close(SystemError &error) {
        inner_.close(error.inner());
        if (error)
            return false;
        return true;
    }

    void start() {
        intrusive_ptr_add_ref(this);
        start_accept();
    }

    void stop() {
        inner_.cancel();
    }

private :
    void start_accept() {
        TCPSocket::Pointer socket = new TCPSocket(io_service_);
        inner_.async_accept(
            socket->inner(),
            boost::bind(
                &TCPAcceptor::accept_handler,
                this,
                boost::asio::placeholders::error,
                socket
            )
        );
    }

    void accept_handler(
        const boost::system::error_code &error,
        const TCPSocket::Pointer &socket
    ) {
        if (error == boost::asio::error::operation_aborted) {
            intrusive_ptr_release(this);
            return;
        }
        start_accept();
        if (error) {
            std::cerr << "error in accept: " << error.message() << "\n";
        }
        else {
            socket->set_as_newly_accepted();
            handler_(socket);
        }
    }
};

} // namespace nitro

#endif
