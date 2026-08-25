/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// WSSignalingServer.hpp
//
// SIP over Secure WebSocket (RFC 7118) — Phase 1 of the WebRTC plan.
// Accepts WSS connections from browser softphones (sip.js / JsSIP),
// negotiates the "sip" subprotocol, and delivers each WebSocket text/binary
// frame (one complete SIP message per frame, per RFC 7118 §4) to a callback
// so it can be fed into your existing SIPParser.
//
// Dependencies: Boost >= 1.70 (Beast, Asio), OpenSSL.
// Runs on its own boost::asio::io_context thread; hand-off to your nitro
// IOService thread is done by the owner via the callback (post work into
// nitro if you need strict single-threaded session access).
//
// Responses toward a WebSocket client MUST go back over the SAME WebSocket
// connection (RFC 7118 §5.2) — never over UDP. Use the send() method with
// the connection id stored in the registrar binding.

#ifndef __SIPGW_WS_SIGNALING_SERVER_HPP
#define __SIPGW_WS_SIGNALING_SERVER_HPP

#include <string>
#include <map>
#include <memory>
#include <functional>
#include <iostream>
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace sipgw {

namespace beast = boost::beast;
namespace websocket = beast::websocket;
namespace net = boost::asio;
namespace ssl = net::ssl;
using tcp = net::ip::tcp;

class WSSignalingServer {
public:
    // conn_id, sip_message, source_ip, source_port
    typedef std::function<void(uint64_t, const std::string &,
                               const std::string &, unsigned short)>
            MessageHandler;
    typedef std::function<void(uint64_t)> CloseHandler;

    // SINGLE-THREADED: pass nitro's io_context (IOService::inner()) so all
    // WSS I/O runs on the same event loop as SIP/UDP — no extra threads.
    WSSignalingServer(net::io_context &shared_ioc,
                      const std::string &listen_ip, unsigned short port,
                      const std::string &cert_path,
                      const std::string &key_path)
        : ioc_(shared_ioc),
          ssl_ctx_(ssl::context::tls_server),
          acceptor_(ioc_),
          listen_ip_(listen_ip), port_(port), next_id_(1)
    {
        ssl_ctx_.set_options(ssl::context::default_workarounds |
                             ssl::context::no_sslv2 | ssl::context::no_sslv3 |
                             ssl::context::no_tlsv1 | ssl::context::no_tlsv1_1);
        ssl_ctx_.use_certificate_chain_file(cert_path);
        ssl_ctx_.use_private_key_file(key_path, ssl::context::pem);
    }

    void set_handlers(MessageHandler on_msg, CloseHandler on_close) {
        on_message_ = on_msg;
        on_close_   = on_close;
    }

    // Non-blocking: registers the acceptor on the shared loop and returns.
    // The owner's io_service->run() drives everything.
    bool start() {
        beast::error_code ec;
        tcp::endpoint ep(net::ip::make_address(listen_ip_), port_);
        acceptor_.open(ep.protocol(), ec);
        acceptor_.set_option(net::socket_base::reuse_address(true), ec);
        acceptor_.bind(ep, ec);
        acceptor_.listen(net::socket_base::max_listen_connections, ec);
        if (ec) {
            std::cerr << "\nWSS: listen failed: " << ec.message() << std::flush;
            return false;
        }
        std::cout << "\nWSS: listening on " << listen_ip_ << ":" << port_
                  << " (SIP over WebSocket, RFC 7118)" << std::flush;
        do_accept();
        return true;
    }

    void stop() { beast::error_code ec; acceptor_.close(ec); sessions_.clear(); }

    // Send a SIP message to a connected client (thread-safe via post).
    void send(uint64_t conn_id, const std::string &sip_message) {
        net::post(ioc_, [this, conn_id, sip_message]() {
            std::map<uint64_t, SessionPtr>::iterator it =
                sessions_.find(conn_id);
            if (it == sessions_.end()) return;
            it->second->queue_write(sip_message);
        });
    }

private:
    struct Session : public std::enable_shared_from_this<Session> {
        websocket::stream<beast::ssl_stream<beast::tcp_stream> > ws;
        beast::flat_buffer buffer;
        std::vector<std::string> write_q;
        bool writing;
        uint64_t id;
        std::string peer_ip;
        unsigned short peer_port;
        WSSignalingServer *owner;

        Session(tcp::socket &&sock, ssl::context &ctx,
                uint64_t id_, WSSignalingServer *o)
            : ws(std::move(sock), ctx), writing(false), id(id_), owner(o) {}

        void start() {
            beast::error_code ec;
            tcp::endpoint ep =
                beast::get_lowest_layer(ws).socket().remote_endpoint(ec);
            if (!ec) {
                peer_ip = ep.address().to_string();
                peer_port = ep.port();
            }
            // Long-lived signaling connection: disable Beast timeouts,
            // rely on WS ping/pong (browsers + sip.js keepalive with CRLF).
            beast::get_lowest_layer(ws).expires_never();
            ws.set_option(websocket::stream_base::timeout::suggested(
                beast::role_type::server));

            std::shared_ptr<Session> self = shared_from_this();
            ws.next_layer().async_handshake(ssl::stream_base::server,
                [self](beast::error_code ec) {
                    if (ec) return;
                    self->accept_ws();
                });
        }

        void accept_ws() {
            std::shared_ptr<Session> self = shared_from_this();
            // RFC 7118 §3: server must advertise the "sip" subprotocol.
            ws.set_option(websocket::stream_base::decorator(
                [](websocket::response_type &res) {
                    res.set(beast::http::field::sec_websocket_protocol, "sip");
                }));
            ws.async_accept([self](beast::error_code ec) {
                if (ec) return;
                self->do_read();
            });
        }

        void do_read() {
            std::shared_ptr<Session> self = shared_from_this();
            ws.async_read(buffer,
                [self](beast::error_code ec, std::size_t) {
                    if (ec) { self->owner->drop(self->id); return; }
                    std::string msg = beast::buffers_to_string(
                        self->buffer.data());
                    self->buffer.consume(self->buffer.size());
                    // CRLF keepalive frames — ignore (RFC 5626 style)
                    if (msg != "\r\n\r\n" && msg != "\r\n" &&
                        self->owner->on_message_)
                        self->owner->on_message_(self->id, msg,
                                                 self->peer_ip,
                                                 self->peer_port);
                    self->do_read();
                });
        }

        void queue_write(const std::string &msg) {
            write_q.push_back(msg);
            if (!writing) do_write();
        }

        void do_write() {
            if (write_q.empty()) { writing = false; return; }
            writing = true;
            std::shared_ptr<Session> self = shared_from_this();
            ws.text(true);
            ws.async_write(net::buffer(write_q.front()),
                [self](beast::error_code ec, std::size_t) {
                    if (ec) { self->owner->drop(self->id); return; }
                    self->write_q.erase(self->write_q.begin());
                    self->do_write();
                });
        }
    };
    typedef std::shared_ptr<Session> SessionPtr;

    void do_accept() {
        acceptor_.async_accept(
            [this](beast::error_code ec, tcp::socket sock) {
                if (!ec) {
                    uint64_t id = next_id_++;
                    SessionPtr s(new Session(std::move(sock), ssl_ctx_,
                                             id, this));
                    sessions_[id] = s;
                    s->start();
                }
                do_accept();
            });
    }

    void drop(uint64_t id) {
        sessions_.erase(id);
        if (on_close_) on_close_(id);
    }

    net::io_context &ioc_;
    ssl::context ssl_ctx_;
    tcp::acceptor acceptor_;
    std::string listen_ip_;
    unsigned short port_;
    uint64_t next_id_;
    std::map<uint64_t, SessionPtr> sessions_;
    MessageHandler on_message_;
    CloseHandler on_close_;
    friend struct Session;
};

} // namespace sipgw

#endif // __SIPGW_WS_SIGNALING_SERVER_HPP
