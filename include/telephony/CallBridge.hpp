/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// CallBridge.hpp — WebRTC media endpoint + UDP hairpin into SIPSession RTP relay.
//
// SIPSession (carrier trunk mode) expects an "app" RTP peer:
//   * carrier → app  : UDP packets arrive at relay_rtp_local (our hairpin port)
//   * app → carrier  : UDP send to session remote RTP bind (local_media_ip:rtp_port)
//
// WebRTCMediaSession sits in the middle (DTLS-SRTP ↔ plain G.711 RTP).

#ifndef __SIPGW_CALL_BRIDGE_HPP
#define __SIPGW_CALL_BRIDGE_HPP

#include <string>
#include <cstring>
#include <map>
#include <boost/bind.hpp>
#include <boost/intrusive_ptr.hpp>
#include <nitro/IOService.hpp>
#include <nitro/UDPSocket.hpp>
#include <nitro/IPAddress.hpp>
#include <nitro/EndPoint.hpp>
#include <util/SharedObject.hpp>
#include <util/SharedBuffer.hpp>
#include <telephony/Config.hpp>
#include <telephony/WebRTCMediaSession.hpp>
#include <telephony/WebRTCSDPBuilder.hpp>

namespace sipgw {

using namespace nitro;
using namespace util;

class CallBridge : public SharedObject {
public:
    typedef boost::intrusive_ptr<CallBridge> Pointer;

    enum Direction {
        BROWSER_ORIGINATED,   // WSS INVITE → make_call to provider
        CARRIER_ORIGINATED    // UDP INVITE → WSS INVITE to browser
    };

    CallBridge(const IOService::Pointer &io,
               const WebRTCConfig &wcfg,
               const std::string &media_bind_ip,
               unsigned short webrtc_port,
               unsigned short hairpin_port)
        : io_(io),
          webrtc_sock_(new UDPSocket(io)),
          hairpin_sock_(new UDPSocket(io)),
          media_(wcfg.dtls_cert_path, wcfg.dtls_key_path),
          media_bind_ip_(media_bind_ip),
          webrtc_port_(webrtc_port),
          hairpin_port_(hairpin_port),
          offer_opus_(wcfg.opus_enabled),
          offer_g722_(wcfg.g722_enabled),
          ws_conn_id_(0),
          direction_(BROWSER_ORIGINATED),
          answered_(false)
    {
        media_.set_callbacks(&CallBridge::net_out_cb, this,
                             &CallBridge::rtp_out_cb, this);
    }

    bool open() {
        SystemError e;
        IPAddress ip;
        if (!IPAddress::parse_string(media_bind_ip_, ip)) return false;
        if (!webrtc_sock_->open(e) || !webrtc_sock_->bind(EndPoint(ip, webrtc_port_), e))
            return false;
        // Hairpin always on loopback so SIPSession can reach us locally.
        IPAddress loop; IPAddress::parse_string("127.0.0.1", loop);
        if (!hairpin_sock_->open(e) ||
            !hairpin_sock_->bind(EndPoint(loop, hairpin_port_), e))
            return false;
        begin_webrtc_recv();
        begin_hairpin_recv();
        return media_.ok();
    }

    WebRTCMediaSession &media() { return media_; }
    unsigned short webrtc_port() const { return webrtc_port_; }
    unsigned short hairpin_port() const { return hairpin_port_; }
    EndPoint hairpin_end_point() const {
        IPAddress loop; IPAddress::parse_string("127.0.0.1", loop);
        return EndPoint(loop, hairpin_port_);
    }

    void set_inject_target(const EndPoint &ep) { inject_ep_ = ep; }
    void set_ws_conn(uint64_t id) { ws_conn_id_ = id; }
    uint64_t ws_conn() const { return ws_conn_id_; }
    void set_direction(Direction d) { direction_ = d; }
    Direction direction() const { return direction_; }
    void set_sip_call_id(const std::string &id) { sip_call_id_ = id; }
    const std::string &sip_call_id() const { return sip_call_id_; }
    void set_browser_call_id(const std::string &id) { browser_call_id_ = id; }
    const std::string &browser_call_id() const { return browser_call_id_; }
    void set_answered(bool v) { answered_ = v; }
    bool answered() const { return answered_; }

    // Apply ICE credentials from browser SDP (offer or answer).
    void apply_remote_sdp(const std::string &sdp) {
        std::string ufrag = WebRTCSDPBuilder::get_attr(sdp, "ice-ufrag");
        std::string pwd   = WebRTCSDPBuilder::get_attr(sdp, "ice-pwd");
        if (!ufrag.empty() || !pwd.empty())
            media_.ice().set_remote(ufrag, pwd);
#ifdef SIPGW_WITH_OPUS
        media_.enable_opus(WebRTCSDPBuilder::remote_prefers_opus(sdp), true);
#endif
        (void)offer_opus_;
    }

    std::string build_local_sdp(const std::string &public_ip, bool as_answer) {
        WebRTCSDPBuilder::Params p;
        p.public_ip = public_ip;
        p.rtp_port = webrtc_port_;
        p.ice_ufrag = media_.ice().ufrag();
        p.ice_pwd = media_.ice().pwd();
        p.dtls_fp_sha256 = media_.fingerprint_sha256();
        p.dtls_server = true;          // a=setup:passive
        p.offer_opus = offer_opus_;
        p.offer_g722 = offer_g722_;
        (void)as_answer;
        return WebRTCSDPBuilder::build(p);
    }

private:
    void begin_webrtc_recv() {
        SharedBuffer::Pointer buf = new SharedBuffer(2048);
        webrtc_sock_->receive(buf->bytes(), buf,
            boost::bind(&CallBridge::on_webrtc_recv, Pointer(this),
                        buf, _1, _2, _3));
    }
    void on_webrtc_recv(const SharedBuffer::Pointer &buf,
                        const SystemError &error,
                        const EndPoint &from, size_t n) {
        if (!error && n > 0)
            media_.handle_packet(buf->bytes().begin(), n,
                                 from.ip_address().to_string(), from.port());
        begin_webrtc_recv();
    }

    void begin_hairpin_recv() {
        SharedBuffer::Pointer buf = new SharedBuffer(2048);
        hairpin_sock_->receive(buf->bytes(), buf,
            boost::bind(&CallBridge::on_hairpin_recv, Pointer(this),
                        buf, _1, _2, _3));
    }
    void on_hairpin_recv(const SharedBuffer::Pointer &buf,
                         const SystemError &error,
                         const EndPoint & /*from*/, size_t n) {
        // Carrier → browser (plain G.711 RTP from SIPSession relay)
        if (!error && n > 0)
            media_.send_rtp(buf->bytes().begin(), n);
        begin_hairpin_recv();
    }

    static void handle_send(const SystemError &) {}

    static void net_out_cb(void *user, const uint8_t *d, size_t n,
                           const std::string &ip, unsigned short port) {
        CallBridge *self = (CallBridge *)user;
        IPAddress dst; IPAddress::parse_string(ip, dst);
        SharedBuffer::Pointer b = new SharedBuffer(n);
        memcpy(b->bytes().begin(), d, n);
        self->webrtc_sock_->send(EndPoint(dst, port),
                                 b->bytes().subrange_to(n), b,
                                 boost::bind(&CallBridge::handle_send, _1));
    }

    static void rtp_out_cb(void *user, const uint8_t *rtp, size_t n) {
        // Browser → carrier: inject into SIPSession remote RTP bind
        CallBridge *self = (CallBridge *)user;
        if (self->inject_ep_.port() == 0 || n == 0) return;
        SharedBuffer::Pointer b = new SharedBuffer(n);
        memcpy(b->bytes().begin(), rtp, n);
        self->hairpin_sock_->send(self->inject_ep_,
                                  b->bytes().subrange_to(n), b,
                                  boost::bind(&CallBridge::handle_send, _1));
    }

    IOService::Pointer io_;
    UDPSocket::Pointer webrtc_sock_;
    UDPSocket::Pointer hairpin_sock_;
    WebRTCMediaSession media_;
    std::string media_bind_ip_;
    unsigned short webrtc_port_;
    unsigned short hairpin_port_;
    bool offer_opus_;
    bool offer_g722_;
    EndPoint inject_ep_;
    uint64_t ws_conn_id_;
    Direction direction_;
    std::string sip_call_id_;
    std::string browser_call_id_;
    bool answered_;
};

} // namespace sipgw

#endif // __SIPGW_CALL_BRIDGE_HPP
