#ifndef __TELEPHONY_SIP_AGENT_HPP
#define __TELEPHONY_SIP_AGENT_HPP

#include <iostream>
#include <string>
#include <cassert>

#include <boost/function.hpp>
#include <boost/bind.hpp>
#include <boost/unordered_map.hpp>

#include <util/SharedBuffer.hpp>
#include <util/BufferWriter.hpp>
#include <util/Random.hpp>
#include <nitro/IOService.hpp>
#include <nitro/UDPSocket.hpp>
#include <nitro/Timer.hpp>
#include "telephony/SIPError.hpp"
#include "telephony/SIPURI.hpp"
#include "telephony/SIPRequest.hpp"
#include "telephony/SDPData.hpp"
#include "telephony/SIPWriter.hpp"
#include "telephony/SIPResponse.hpp"
#include "telephony/md5.hpp"
#include "telephony/md5global.hpp"
#include "telephony/IdAllocator.hpp"

#define HASHLEN 16
typedef unsigned char HASH[HASHLEN];
#define HASHHEXLEN 32
typedef unsigned char HASHHEX[HASHHEXLEN+1];
static char _int2hex_lookup[] = { '0', '1', '2', '3', '4', '5', '6' , '7', '8', '9','A','B','C','D','E','F' };
static char _int2hex_lookup_l[] = { '0', '1', '2', '3', '4', '5', '6' , '7', '8', '9','a','b','c','d','e','f' };

static char _int2str_lookup[] = { '0', '1', '2', '3', '4', '5', '6' , '7', '8', '9' };
uint32_t seq_value=10000;
/*-------------------------- Changed during Reliance Load test - 13Sep2017 ------------------------ */

#define MAX_PORTS  5001	//2501	//2001	// 1000	//For Testing Purpose 21	//Tesing Ports: 21, For Live Ports : 451
#define IDLE	0
#define BUSY	1
#define SHARING_GW 	1
#define TATA_SIP	2
#define RELIANCE_SIP	3
#define VODAFONE_SIP	4
#define AIRTEL_SIP	5
#define BSNL_SIP	6
#define MAX_RANGE_OF_31_BIT_NUM 2147483648
#define UPDATE_HEALTH_MSG	1
#define INVITE_HEALTH_MSG	2
#define DIAL_IN_CALL		0
#define DIALOUT_CALL		1
#define HEALTH_CHK_ON		1
#define HEALTH_CHK_OFF		0

#define WITH_SDP	0
#define WITHOUT_SDP	1
#define REGISTRATION_ENABLED    1
/* Alert Notification Changes Start*/
#define ON	1
#define OFF 	0
#define TIMEOUT_ALERT	1
#define REGISTRATION_ALERT 2
#define OUTGOING_BARRED_ALERT 3
#define GW_TO_SMS 6
#define GW_TO_EMAIL 5
#define SIP_REUEST_TIMEOUT 1
#define SIP_REUEST_TIMEOUT_ISSUE_RECITIFIED 2
#define REGISTRATION_FAILURE		3
#define REGISTRATION_FAILURE_ISSUE_RECIFIED 4
#define OUTGOING_BARRED			5
#define OUTGOING_BARRED_ISSUE_RECIFIED		6
/* Alert Notification Changes End*/

int SIP_GW_TYPE=0;
bool SIP_AGENT_DEBUG = false;
bool SIP_LOG_ENABLED = true;
std::string SIP_CODEC_PREFS = "PCMA,PCMU,G722";
typedef void (*RtpTapFn)(const std::string &call_id, int direction,
                         const uint8_t *payload, size_t len, uint8_t pt);
RtpTapFn g_rtp_tap = NULL;
int SIP_LISTEN_PORT=0;
uint32_t capacity=0;
int portnumber[MAX_PORTS];
int UPDATE_OK_RSP_SDP_FLAG=0;
int Default_DTMF_Payload=101;
int  DTMF_Payload1=97;
int DTMF_Payload2=101;
int Default_RTP_Payload=8;
int Health_chk_option_flg_=HEALTH_CHK_ON;
int Health_chk_msg_header_=UPDATE_HEALTH_MSG;
int Health_chk_interval_in_sec_=300;
int Health_chk_min_se_in_sec_ = 90;
int Health_chk_Session_Expires_duration_in_sec_=1800;
int Send_SDP=0;
/* SIPGW-PBX: symmetric RTP latching.
   0 = off (legacy: relay destination comes only from SDP)
   1 = latch on the first valid RTP packet, then lock (default)
   2 = latch and allow re-latch when the peer's source address changes */
int RTP_LATCH_MODE=1;
int Registration_Status=0;
/* Alert Notification Changes Start*/
int DialoutUserResponseWaitTimeInSec=180;
std::string EMAIL_Alert_TO_MailId="";
std::string EMAIL_Alert_CC_MailId="";
int SMS_Alert_Phoneno_Len=0;
int EMAIL_Alert_TO_MailId_Len=0;
int EMAIL_Alert_CC_MailId_Len=0;
std::string SubjectForSIPRequestTimeout="";
std::string SubjectForSIPRequestTimeoutIssueRecified="";
std::string SubjectForRegistrationFailure="";
std::string SubjectForRegistrationFailureIssueRecified="";
std::string SubjectForOutgoingBarred="";
std::string SubjectForOutgoingBarredIssueRecified="";
std::string EmailMessage="";
int EmailMessage_Length=0;
int SubjectForSIPRequestTimeout_Length=0;
int SubjectForSIPRequestTimeoutIssueRecified_Length=0;
int SubjectForRegistrationFailure_Length=0;
int SubjectForRegistrationFailureIssueRecified_Length=0;
int SubjectForOutgoingBarred_Length=0;
int SubjectForOutgoingBarredIssueRecified_Length=0;
nitro::EndPoint EMAIL_ENGINE_END_POINT;
nitro::EndPoint SMS_ENGINE_END_POINT;
int Timeout_AlertNotification_ = OFF;
int Registration_AlertNotification_ = OFF;
int OutgoingBarred_AlertNotification_ = OFF;
std::vector<std::string> SMSPhoneNos;
int Register_Authentication_Count=0;

std::string Outgoing_barred_cause_="21";
std::string Outgoing_barred_text_="Call rejected";
int SMS_Alert = 0;
int EMAIL_Alert = 0;
int Registration_Fail_notify = 0;
int TimeOut_notify = 0;
int Outgoing_barred_notify = 0;
int SIPResponseNotificationWaitTimeInSec=180;
std::string DIALOUT_RTP_IP = "22.8.168.192";
int DIALOUT_RTP_PORT = 3800;

/* Alert Notification Changes End*/
namespace telephony {
using namespace util;
using namespace nitro;
using namespace misc;

using std::string;
uint32_t dialoutcallcount=0;
uint32_t incomingcallcount=0;
uint32_t call_id_value= 0;
uint32_t seq_value=0;
static unsigned int _s_rand=0;
string int2str(int val);
string find_cause(ByteRange str);
string find_text(ByteRange str);
std::string Pivotno ;//= "66976700";
std::string DID ;//= "66976700";
std::string Reg_ip;//("10.0.53.2");
std::string local_ip;//("10.0.53.50");
int LocationId=0;
std::string Reg_Domain_ip="";
std::string Reg_UserName="";
std::string Reg_PassWord="";


void init_random()
{
  int seed=0;
  FILE* fp_rand = fopen("/dev/urandom","r");
  if(fp_rand){
    if (fread(&seed,sizeof(int),1,fp_rand) != 1) {
      std::cout<<"/dev/urandom could not be read, rng probably not initialized.\n";
    }
    fclose(fp_rand);
  }
  seed += getpid();
  seed += time(0);
  _s_rand = seed;
}
   unsigned int get_random()
   {
        unsigned int r = rand_r(&_s_rand);
        return r;
    } 
/*-------------------------- Changed during Reliance Load test - 13Sep2017 ------------------------ */


//
// helpers
//

inline
std::string uri_to_string(const SIPURI &uri) {
    WritableBuffer<64> buffer;
    buffer.stream() << uri;
    return bytes_to_string(buffer.written_bytes());
}

inline
SIPURI string_to_uri(const std::string &s) {
    SIPURI uri;
    SIPError error;
    if (!parse_uri(string_to_bytes(s), uri, error))
	{
        //assert(false);
	}
    return uri;
}


//
// SIPSessionCallback
//

class SIPSession;

class SIPSessionCallback {
public :
    virtual ~SIPSessionCallback() {}

    virtual void session_send_packet(
        SIPSession *session,
        const EndPoint &remote_end_point,
        const ByteRange &bytes,
        const SharedObject::Pointer &owner
    ) = 0;

    virtual void session_proceeding_status(
        SIPSession *session,
        uint32_t code
    ) = 0;
    virtual void session_reinvite_status(
        SIPSession *session,
        uint32_t code
    ) = 0;

    virtual void session_outgoing_status(
        SIPSession *session,
        uint32_t code,
        const ByteRange &reason
    ) = 0;

    virtual void session_connected(
        SIPSession *session,
        const EndPoint &remote_rtp_end_point
    ) = 0;

    virtual void session_ended(SIPSession *session ,const string &cause,const string &text) = 0;
    virtual void session_release(SIPSession *session) = 0;
    virtual void session_disconnected(SIPSession *session,const string &cause,const string &text) = 0;
    
    virtual void session_bye_response_status(
        SIPSession *session,
        uint32_t code
    ) = 0;

    virtual void session_ready_for_removal(SIPSession *session) = 0;
      virtual void set_authorization_value(SIPSession *session) =0;
    virtual void set_register_cseq_value(SIPSession *session) =0;
   virtual void SendSMSAlert(int type)=0;
   virtual void SendEmailAlert(int type)=0;
   virtual void CallSIPTimeOutNotificationStartAction() = 0;
   /* SIPGW-EXT: outbound REGISTER final outcome (200 / 403 / 4xx/5xx / 408 timeout).
      401/407 digest challenges must NOT call this. */
   virtual void notify_register_outcome(SIPSession *session, int code) {
       (void)session; (void)code;
   }

};


//
// SIPSession
//

class SIPSession : public SharedObject {
public :
    typedef boost::intrusive_ptr<SIPSession> Pointer;

    enum State {
        INITIAL,
        OUTGOING,
        REINVITE,
        INCOMING_RECEIVED,
        INCOMING_ACCEPTED,
        CONNECTED,
        END_INITIATED,
        ENDED,
	REGISTER_REQUEST,
	OUTGOING_CANCELLED,
	WAIT_FOR_RELEASE

    };

private :
    IOService::Pointer io_service_;

    State state_;

    // 'invite_request_' is only valid in the INCOMING_RECEIVED state
    SIPRequest invite_request_;
    SharedObject::Pointer invite_request_owner_;

    SIPRequest bye_request_;
    SharedObject::Pointer bye_request_owner_;

    EndPoint local_end_point_;
    EndPoint remote_end_point_;

    std::string remote_uri_string_;
    SIPURI remote_uri_;
    std::string local_uri_string_;
    SIPURI local_uri_;


	/*Merge*/
    SIPURI header_uri_;
    std::string contact_uri_string_;
    SIPURI contact_uri_;
    std::string realm_;
    std::string nonce_;
    std::string opaque_;
    std::string algorithm_;
    std::string qop_;
    std::string authorization_;
    std::string authorization_result;
    bool auth_flag;
    EndPoint relay_rtp_local_end_point_;
    EndPoint relay_rtp_remote_end_point_;
    /* SIPGW-PBX: symmetric RTP latch state for the PEER-facing socket. */
    bool     rtp_latched_ = false;
    EndPoint rtp_latched_from_;
    UDPSocket::Pointer udp_socket_rtp_local_;
    UDPSocket::Pointer udp_socket_rtp_remote_;
    std::string header_string_;

    SIPURI reg_route_uri_;
	/*Merger*/


    std::string remote_tag_;
    std::string local_tag_;
    std::string call_id_;
    EndPoint remote_rtp_end_point_;
    EndPoint local_rtp_end_point_;

    //
    // retry activtiy in all the states:
    //    no-retry: INITIAL
    // maybe-retry: OUTGOING  (cancel retry upon 1xx response)
    //    no-retry: INCOMING_RECEIVED
    //       retry: INCOMING_ACCEPTED
    //    no-retry: CONNECTED
    //       retry: END_INITIATED
    //    no-retry: ENDED
    //
    bool retrying_send_;
    ByteRange retry_bytes_;
    ByteRange resReason_;
    SharedObject::Pointer retry_owner_;
    Timer::Pointer retry_timer_;
    uint32_t retry_timeout_seconds_;

    // removal_timer_ is valid only in ENDED state
    Timer::Pointer removal_timer_;

    SIPSessionCallback *callback_;
    uint32_t rtp_port_;
    uint32_t cseq_value;
    std::string pivotNumber_;
    uint32_t Expires_;

    /*-------------------------- Changed during Reliance Load test - 13Sep2017 ------------------------ */
	uint32_t sip_call_id_value;
	/*-------------------------- Changed during Reliance Load test - 13Sep2017 ------------------------ */
	
    std::string cause_;
  std::string text_;

 /***** Health Check *****/
  uint8_t CallType;
  uint8_t health_chk_started_status_;
  Timer::Pointer health_chk_timer_;
  Timer::Pointer dialoutUserResponse_Wait_timer_;
 /***** Health Check *****/
  int session_gw_type_;
  std::string session_codec_prefs_;
    bool offer_pcmu_;
    bool offer_pcma_;
    int answer_pt_;
    uint32_t invite_cseq_;
    uint32_t via_store_count_;
    std::string via_store_[5];
    std::string dialog_contact_str_;

public :
    SIPSession(
        const IOService::Pointer &io_service,
        SIPSessionCallback *callback,
        const uint32_t rtp_port,/*Merge*/
	const string &pivotNumber /*Merge*/
    )
        :
        io_service_(io_service),
        state_(INITIAL),
        retrying_send_(false),
        callback_(callback),
        rtp_port_(rtp_port),/*Merge*/
	cseq_value(0),
        pivotNumber_(pivotNumber), /*Merge*/
	Expires_(0),
	CallType(DIAL_IN_CALL), /*Dialin*/
	health_chk_started_status_(0),
        session_gw_type_(SIP_GW_TYPE),
        session_codec_prefs_(SIP_CODEC_PREFS),
        offer_pcmu_(false),
        offer_pcma_(false),
        answer_pt_(8),
        invite_cseq_(0),
        via_store_count_(0)
    {}

    const std::string &call_id() const {
        return call_id_;
    }

    void activate_profile() {
        SIP_GW_TYPE = session_gw_type_;
        if (!session_codec_prefs_.empty())
            SIP_CODEC_PREFS = session_codec_prefs_;
    }

    const SIPURI &remote_uri() const {
        return remote_uri_;
    }

    const SIPURI &local_uri() const {
        return local_uri_;
    }

    EndPoint get_local_rtp_end_point() {
        return local_rtp_end_point_;
    }

    void set_local_rtp_end_point(EndPoint value) {
        local_rtp_end_point_ = value;
    }
	/*Merge*/
     const std::string get_authorization_value()
	{
		return authorization_;
	}
	uint32_t get_rtp_port()
    {
	    return rtp_port_;
    }
    void set_remote_rtp_end_point(EndPoint value)
    {
	    remote_rtp_end_point_ = value;
    }
    void set_relay_rtp_local_end_point(EndPoint value) {
	 relay_rtp_local_end_point_= value;
	}
	void set_relay_rtp_remote_end_point(EndPoint value) {
	 relay_rtp_remote_end_point_ = value;
	}
	void close()
	{
		udp_socket_rtp_local_->close_ignoring_errors();
		udp_socket_rtp_remote_->close_ignoring_errors();
	}
    bool Initialize_Local_RTP()
 	{
		udp_socket_rtp_local_ = new UDPSocket(io_service_);
		SystemError error3;
		if(!udp_socket_rtp_local_->open(error3))
		{
			std::cout<<" Initialize_Local_RTP error "<<error3.message()<<"\n";
			return false;	
		}
		if(!udp_socket_rtp_local_->bind(local_rtp_end_point_,error3))
		{
			std::cout<<"Initialize_Local_RTP error1 "<<error3.message()<<local_rtp_end_point_<<"\n";
			return false;	
		}
		begin_receive_rtp_local();
		return true;
	}
	 bool Initialize_Remote_RTP()
 	{
		udp_socket_rtp_remote_ = new UDPSocket(io_service_);
		SystemError error4;
		if(!udp_socket_rtp_remote_->open(error4))
		{
			std::cout<<"Initialize_Remote_RTP error "<<error4.message()<<remote_rtp_end_point_<<"\n";;
			return false;	
		}
		if(!udp_socket_rtp_remote_->bind(remote_rtp_end_point_,error4))
		{
			std::cout<<"Initialize_Remote_RTP error 1"<<error4.message()<<remote_rtp_end_point_<<"\n";
			return false;	
		}
	begin_receive_rtp_remote();
		return true;
	}

    int negotiated_pt() const { return answer_pt_; }

    // Play RTP toward the peer (caller) from a local media app (VM / bot).
    void inject_peer_rtp(const SharedBuffer::Pointer &buffer, size_t n) {
        if (!udp_socket_rtp_local_ || n == 0) return;
        send_rtp_packet(relay_rtp_remote_end_point_,
                        buffer->bytes().subrange_to(n), buffer,
                        udp_socket_rtp_local_);
    }
	void begin_receive_rtp_local()
	{
		if( (state_ == ENDED) || (state_ == END_INITIATED) )
		{
			std::cout<<"\n begin_receive_rtp_local ENDED state_ / END_INITIATED \n"<<this;
			return;
		}
		if(udp_socket_rtp_local_ != NULL)
		{
			SharedBuffer::Pointer buffer = new SharedBuffer(2048);
			udp_socket_rtp_local_->receive(
					buffer->bytes(),
					buffer,
					boost::bind(&SIPSession::handle_receive_rtp_local,
					this,
					buffer,
					_1, _2, _3));
		}
		else
		{
			std::cout<<"\n begin_receive_rtp_local udp_socket_rtp_local_  NULL : \n";
		}

	}
	void begin_receive_rtp_remote()
	{
		if( (state_ == ENDED) || (state_ == END_INITIATED) )
		{
			std::cout<<"\n begin_receive_rtp_local ENDED state_ / END_INITIATED \n"<<this;
			return;
		}
		if(udp_socket_rtp_remote_ != NULL)
		{
			SharedBuffer::Pointer buffer = new SharedBuffer(2048);
			udp_socket_rtp_remote_->receive(
					buffer->bytes(),
					buffer,
					boost::bind(&SIPSession::handle_receive_rtp_remote,
					this,				
					buffer,
					_1,_2,_3)
					);
		}
		else
		{
			std::cout<<"\n begin_receive_rtp_remote udp_socket_rtp_remote_ is NULL : \n";

		}
	}
	/* SIPGW-PBX: symmetric RTP (RFC 4961 style latching).

	   Only ever applied to relay_rtp_remote_end_point_, which is the
	   destination for traffic arriving on the APP-facing socket -- i.e.
	   the address we send peer-bound audio to. relay_rtp_local_end_point_
	   is the other B2BUA leg's inject address, which we set ourselves and
	   which no remote party can influence, so it is never latched.

	   Guards, in order:
	     - mode 0 disables it entirely (legacy SDP-only behaviour)
	     - runt packets cannot be RTP
	     - RTP version must be 2, which rejects STUN and stray scanner
	       traffic that would otherwise redirect the stream
	     - in mode 1 the first latch wins and locks, so a later attacker
	       spraying packets at the port cannot steal the media path
	*/
	bool endpoints_equal(const EndPoint &a, const EndPoint &b) const {
		return a.port() == b.port() &&
		       a.ip_address().to_string() == b.ip_address().to_string();
	}

	void maybe_latch_rtp(const EndPoint &from,
			const ByteRange &bytes,
			size_t bytes_received)
	{
		if(RTP_LATCH_MODE == 0) return;
		if(bytes_received < 12) return;
		if(from.port() == 0) return;
		const uint8_t *p = (const uint8_t *)bytes.begin();
		if((p[0] >> 6) != 2) return;

		if(rtp_latched_)
		{
			if(RTP_LATCH_MODE == 1) return;
			if(endpoints_equal(from, rtp_latched_from_)) return;
		}
		if(endpoints_equal(from, relay_rtp_remote_end_point_))
		{
			rtp_latched_ = true;
			rtp_latched_from_ = from;
			return;
		}

		std::cout<<"\n[RTP-LATCH] call_id="<<call_id_
			 <<" advertised="<<relay_rtp_remote_end_point_
			 <<" observed="<<from<<" -- latching return path"
			 <<std::flush;
		relay_rtp_remote_end_point_ = from;
		rtp_latched_ = true;
		rtp_latched_from_ = from;
	}

	void handle_receive_rtp_local(const SharedBuffer::Pointer &buffer,
				const SystemError &error,
				const EndPoint &from_end_point,
				size_t bytes_received
				)
	{
		if( (state_ == ENDED) || (state_ == END_INITIATED) )
		{
			std::cout<<"\n handle_receive_rtp_local ENDED state_ / END_INITIATED \n"<<this;
			return;
		}
		ByteRange bytes = buffer->bytes().subrange_to(bytes_received);
		/* SIPGW-PBX: this socket faces the PEER (carrier or registered
		   endpoint). The source address of what actually arrives here is
		   ground truth; the address the peer advertised in SDP is not,
		   because anything behind NAT advertises its private address.
		   Latch the return path onto the observed source. */
		maybe_latch_rtp(from_end_point, bytes, bytes_received);
		if (g_rtp_tap && bytes_received > 12)
			g_rtp_tap(call_id_, 0, (const uint8_t *)bytes.begin() + 12,
			          bytes_received - 12, ((const uint8_t *)bytes.begin())[1] & 0x7f);
		if (relay_rtp_local_end_point_.port() != 0)
			send_rtp_packet(relay_rtp_local_end_point_,bytes,buffer,udp_socket_rtp_remote_);

		begin_receive_rtp_local();
	}
	void handle_receive_rtp_remote(const SharedBuffer::Pointer &buffer,
				const SystemError &error,
				const EndPoint &from_end_point,
				size_t bytes_received
				)
	{
		if( (state_ == ENDED) || (state_ == END_INITIATED) )
		{
			std::cout<<"\n handle_receive_rtp_remote ENDED state_ / END_INITIATED \n"<<this;
			return;
		}
		ByteRange bytes = buffer->bytes().subrange_to(bytes_received);
		if (g_rtp_tap && bytes_received > 12)
			g_rtp_tap(call_id_, 1, (const uint8_t *)bytes.begin() + 12,
			          bytes_received - 12, ((const uint8_t *)bytes.begin())[1] & 0x7f);
		if (relay_rtp_remote_end_point_.port() != 0)
			send_rtp_packet(relay_rtp_remote_end_point_,bytes,buffer,udp_socket_rtp_local_);
		begin_receive_rtp_remote();
	}
	void send_rtp_packet(
			const EndPoint &remote_end_point,
			const ByteRange &bytes,
			const SharedObject::Pointer &owner,
			const UDPSocket::Pointer &rtp_udp_socket_
			)
	{
		if(rtp_udp_socket_ != NULL)
		{
			rtp_udp_socket_->send(
					remote_end_point,
					bytes,
					NULL,	
					boost::bind(&SIPSession::handle_send_rtp,
					this,
					_1)
					);
		}
		else
		{
			std::cout<<"\n send_rtp_packet rtp_udp_socket_ is NULL : \n";

		}
	}
	void handle_send_rtp(const SystemError &error)
	{
		if(error)
		{
			if(error.message() == "Invalid argument")
			{
				//std::cout<<"Rtp Send Error :1111" << error.message()<<"\n";
				return;
			}
			std::cout<<"Rtp Send Error :" << error.message()<<"\n";
			return;
		}
//		std::cout<<"Send Completed"<<"\n";
	}
       

	uint32_t get_cseq_value()
	{
		return cseq_value;
	}

    bool incoming_call(
        const EndPoint &local_end_point,
        const EndPoint &remote_end_point,
        const SIPRequest &invite_request,
        const SharedObject::Pointer &owner,
        SIPError &error
    ) {

        const SIPRequest &request = invite_request;
    	boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<"\t Incoming Call State  : "<<state_<<std::flush<<"\n";
        //assert(state_ == INITIAL);
        if(state_ != INITIAL)
	{
		std::cout<<"\n incoming call is not in the INITIAL state. so send delined response message to sip trunk\n";
	        send_invite_declined_response(invite_request);

		return 0;
	}


        if (request.content_type != "application/sdp") {
            error.stream(SIP_PARSE_ERROR)
                << "invalid content_type in INVITE: '"
                << request.content_type << "'";
            return false;
        }
        if (request.contact.empty()) {
            error.stream(SIP_PARSE_ERROR)
                << "Contact header not found in INVITE";
            return false;
        }

        if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP))
	{
		header_string_ = bytes_to_string(request.contact.display_name);
	}

        local_end_point_ = local_end_point;
        remote_end_point_ = remote_end_point;

        remote_uri_string_ = uri_to_string(request.tagged_from.uri);
	ByteRange remote_uri_bytes = string_to_bytes(remote_uri_string_);
        if (!parse_uri(remote_uri_bytes, remote_uri_, error))
            return false;

        local_uri_string_ = uri_to_string(request.tagged_to.uri);
	ByteRange local_uri_bytes = string_to_bytes(local_uri_string_);
        if (!parse_uri(local_uri_bytes, local_uri_, error))
            return false;
	//std::cout<<"\n remote_uri_ :"<<remote_uri_<<",local_uri_:"<<local_uri_;

	std::cout<<"\n"<<timeLocal<<"\t remote_uri_ :"<<remote_uri_<<",local_uri_:"<<local_uri_;

	if((SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) )
	{
		contact_uri_string_ = uri_to_string(request.target_uri);
		ByteRange contact_uri_bytes = string_to_bytes(contact_uri_string_);
		if (!parse_uri(contact_uri_bytes,contact_uri_,error))
			return false;
		std::cout<<"\n contact_uri_ "<<contact_uri_;
	}
	if(SIP_GW_TYPE == AIRTEL_SIP)
	{
	}


        remote_tag_ = bytes_to_string(request.tagged_from.tag);

        // generate local tag
        uint8_t local_tag_data[8];
        ByteRange local_tag_bytes(local_tag_data, sizeof(local_tag_data));
        random_alpha_numeric(local_tag_bytes);
        local_tag_ = bytes_to_string(local_tag_bytes);

        call_id_ = bytes_to_string(request.call_id);

        if (!process_remote_sdp(request.content_type, request.body, error))
            return false;

        state_ = INCOMING_RECEIVED;
        invite_cseq_ = request.cseq_value;
        via_store_count_ = request.via_count;
        if (via_store_count_ > 5) via_store_count_ = 5;
        for (uint32_t i = 0; i < via_store_count_; ++i)
            via_store_[i] = bytes_to_string(request.via[i]);
        send_invite_ringing_response(invite_request);

        invite_request_ = invite_request;
        invite_request_owner_ = owner;

        return true;
    }

    void accept_call(const EndPoint &local_rtp_end_point) 
    {
	
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<"\t Accept Call State  : "<<state_<<std::flush<<"\n";
        // A second 200 (IVR already answered, queue agent answers, etc.)
        // clears INVITE and restarts the ACK timer. Update SDP bind only.
        if(state_ == INCOMING_ACCEPTED)
	{
	        if (local_rtp_end_point.port() != 0)
	            local_rtp_end_point_ = local_rtp_end_point;
                return;
	}
        if(state_ == INCOMING_RECEIVED)
	{
        	state_ = INCOMING_ACCEPTED;
	        if (local_rtp_end_point.port() != 0)
	            local_rtp_end_point_ = local_rtp_end_point;
        	send_invite_ok_response(invite_request_);
	        invite_request_ = SIPRequest();
	        invite_request_owner_ = NULL;
	}
	else if(state_ == OUTGOING)
	{
		std::cout<<"\n Do Nothing "<<std::flush;
	    	return;
	} 
	else
	{

	        local_rtp_end_point_ = local_rtp_end_point;
		std::cout<<"\ninside else accept_call not in the INCOMING_RECEIVED state:"<<state_<<"\t local_rtp_end_point_:"<<local_rtp_end_point_<<"\n"<<std::flush;
        	set_ended_state();
	        send_invite_declined_response(invite_request_);
        	invite_request_ = SIPRequest();
	        invite_request_owner_ = NULL;
		return;
	}

    }

    void decline_call() {
        //assert(state_ == INCOMING_RECEIVED);
        if(state_ != INCOMING_RECEIVED)
	{
		//std::cout<<"\ninside decline call not in the INCOMING RECEIVED state \n";
		return;
	}
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<"\t Decline Call - State :"<<state_<<std::flush<<"\n";
       // set_ended_state();
        send_invite_declined_response(invite_request_);
        invite_request_ = SIPRequest();
        invite_request_owner_ = NULL;
	callback_->session_release(this);
	set_ended_state();
    }

    void Register_call(
        const SIPURI &contact_uri,
        const EndPoint &local_end_point,
        const EndPoint &remote_end_point,
        const SIPURI &remote_uri,
        const SIPURI &local_uri,
        const EndPoint &local_rtp_end_point,
        const ByteRange &authorization_bytes,
        const std::string &call_id,
        const std::string &local_tag,
        const std::string &header,
        uint32_t Register_Cseq_Value,
	uint32_t expiresValue

    ) {
        if(state_ != INITIAL)
        {
                std::cout<<"\ninside Register call not in the INITIAL state \n";
                return;
        }



        local_end_point_ = local_end_point;
        remote_end_point_ = remote_end_point;

        SIPError error;
        remote_uri_string_ = uri_to_string(remote_uri);
        ByteRange remote_uri_bytes = string_to_bytes(remote_uri_string_);
        if (!parse_uri(remote_uri_bytes, remote_uri_, error))
        {
	          return;
        }

        local_uri_string_ = uri_to_string(local_uri);
        ByteRange local_uri_bytes = string_to_bytes(local_uri_string_);
        if (!parse_uri(local_uri_bytes, local_uri_, error))
        {
		  return;
        }

        contact_uri_string_ = uri_to_string(contact_uri);
        ByteRange contact_uri_bytes = string_to_bytes(contact_uri_string_);
        if (!parse_uri(contact_uri_bytes, contact_uri_, error))
        {
		  return;
        }


        local_tag_ = local_tag;
        call_id_ = call_id;
        local_rtp_end_point_ = local_rtp_end_point;
        cseq_value = Register_Cseq_Value;

        header_string_ = header;


        ByteRange header_byte_string_ = string_to_bytes(header_string_);
        if(!parse_uri(header_byte_string_,header_uri_,error))
        {
	    return;
        }

        ByteRange reg_route_byte_string_ = string_to_bytes(header_string_);
        if(!parse_uri(reg_route_byte_string_,reg_route_uri_,error))
        {
	     return;
        }

        state_ = REGISTER_REQUEST;
	Expires_ = expiresValue;
	std::cout<<"\n In Register Call " <<Expires_;
        if(authorization_bytes.size() == 0)
        {
                auth_flag=0;
                send_register_request();
                callback_->set_authorization_value(this);
                callback_->set_register_cseq_value(this);
        }
        else
        {
            authorization_ = bytes_to_string(authorization_bytes);
            realm_ = find_attribute("realm", authorization_);
            nonce_ = find_attribute("nonce", authorization_);
            opaque_ = find_attribute("opaque", authorization_);
            algorithm_ = find_attribute("algorithm", authorization_);
            qop_ = find_attribute("qop", authorization_);
	    do_auth();
            auth_flag=1;
            send_register_request();
            callback_->set_authorization_value(this);
            callback_->set_register_cseq_value(this);
        }
    }




    void make_call(
        const EndPoint &local_end_point,
        const EndPoint &remote_end_point,
        const SIPURI &remote_uri,
        const SIPURI &local_uri,
        const EndPoint &local_rtp_end_point,
	const SIPURI &contact_uri
    ) {

	    /*-------------------------- Changed during Reliance Load test - 13Sep2017 -------------------- */
        //assert(state_ == INITIAL);
        if(state_ != INITIAL)
	{
		std::cout<<"\ninside make_call not in the INITIAL state\n";
		return;
	}

        uint8_t local_tag_data[8];
        ByteRange local_tag_bytes(local_tag_data, sizeof(local_tag_data));
        random_alpha_numeric(local_tag_bytes);
/*
        uint8_t call_id_data[20];
        ByteRange call_id_bytes(call_id_data, sizeof(call_id_data));
        random_alpha_numeric(call_id_bytes);
*/

	call_id_value=call_id_value+1;
	sip_call_id_value=(call_id_value%10000000)+12345;


        local_end_point_ = local_end_point;
        remote_end_point_ = remote_end_point;

        SIPError error;
        remote_uri_string_ = uri_to_string(remote_uri);
	ByteRange remote_uri_bytes = string_to_bytes(remote_uri_string_);
        if (!parse_uri(remote_uri_bytes, remote_uri_, error))
	{
            //assert(false);
	    return;
	}
        
	local_uri_string_ = uri_to_string(local_uri);
	ByteRange local_uri_bytes = string_to_bytes(local_uri_string_);
        if (!parse_uri(local_uri_bytes, local_uri_, error))
	{
            //assert(false);
	    return;
	}
	 contact_uri_string_ = uri_to_string(contact_uri);
	 ByteRange contact_uri_bytes = string_to_bytes(contact_uri_string_);
        if (!parse_uri(contact_uri_bytes, contact_uri_, error))
	{
            //assert(false);
            return;
	}

        local_tag_ = bytes_to_string(local_tag_bytes);
        //call_id_ = bytes_to_string(call_id_bytes);
        call_id_ = int2str(sip_call_id_value);
	/*-------------------------- Changed during Reliance Load test - 13Sep2017 ------------------------ */
	if(SIP_GW_TYPE == SHARING_GW)
	{
        	local_rtp_end_point_ = local_rtp_end_point;
	}
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<"\t Make Call URI :"<<remote_uri_string_<<", Local URI:"<<local_uri_string_<<"\t Call Id :"<<call_id_<<"\n";
        state_ = OUTGOING;
	CallType = DIALOUT_CALL;	
        send_invite_request();
    }

    void reply_method(const SIPRequest &request, unsigned int code,
                      const char *phrase, const char *method) {
        send_method_response(request, code, phrase, method);
    }

    bool process_request(
        const SIPRequest &request,
        const SharedObject::Pointer &owner,
        SIPError &error
    ) 
    {

    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<"\t Process Request STATE :"<<state_<<"\t Request Method:"<<request.method<<"\t Request CseqNo :"<<request.cseq_value<<" \t session cseq value:"<<cseq_value<<"\t Request call_id:"<<request.call_id<<"\t Request reason:"<<request.reason<<"\n";
	if((request.method == "BYE") || (request.method == "CANCEL"))
	{
		resReason_  = request.reason;
	}
	switch (state_) {
        case INITIAL :
		std::cout<<"\n INITIAL STATE :"<<state_<<"\n";
            //assert(false);
            break;
        case OUTGOING :
            error.stream(SIP_PROTOCOL_ERROR)
                << "unexpected request in OUTGOING state: "
                << request.method;
            return false;
        case REINVITE :
            error.stream(SIP_PROTOCOL_ERROR)
                << "unexpected request in REINVITE state: "
                << request.method;
            return false;
        case INCOMING_RECEIVED :
            if (request.method == "INVITE") {
                // support for remote retry
                send_invite_ringing_response(request);
            }
	    else if(request.method == "CANCEL")
	    {
		std::cout<<"Inside Request method is CANCEL state as :"<<INCOMING_RECEIVED<<"\n";
                send_cancel_ok_response(request);
		cause_ = "151";
		text_ = "cancelincomingreceived";
                callback_->session_ended(this,cause_,text_);
                set_ended_state();
	    }
		else if(request.method == "BYE")
		{
               // send_bye_ok_response(request);
               	bye_request_ = request;
        	bye_request_owner_ = owner;
		state_ = WAIT_FOR_RELEASE;
		cause_ = find_cause(resReason_);
		//std::cout<<"Cause :\t"<<cause_<<"\n";
		text_ = find_text(resReason_);
		//std::cout<<"Text :\t"<<text_<<"\n";
		callback_->session_disconnected(this,cause_,text_);
                //callback_->session_ended(this);
               // set_ended_state();
	
		}
	    else
	    {
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected request in INCOMING_RECEIVED state: "
                    << request.method;
                return false;
		
            }
            break;
        case INCOMING_ACCEPTED :
		   // std::cout<<"Inside Request method is INCOMING_ACCEPTED and state as :"<<INCOMING_ACCEPTED<<"\n";
		   // std::cout<<"Request method "<<request.method<<"\n";
            if (request.method == "ACK") {
                cancel_retry();
                state_ = CONNECTED;
                callback_->session_connected(this, remote_rtp_end_point_);
            }
            else if (request.method == "INVITE") {
                // support for remote retry
                send_invite_ok_response(request);
            }
	    else if(request.method == "CANCEL")
	    {
		    //std::cout<<"Inside Request method is CANCEL state as :"<<INCOMING_ACCEPTED<<"\n";
                send_cancel_ok_response(request);
		cause_ = "151";
		text_ = "cancelincomingaccepted";
                //std::cout<<"Cause :\t"<<cause_<<"\n";
		//std::cout<<"Text :\t"<<text_<<"\n";
	       	callback_->session_ended(this,cause_,text_);
                set_ended_state();
	    }
		
            else if(request.method == "BYE")
		{
                //send_bye_ok_response(request);
               	bye_request_ = request;
        	bye_request_owner_ = owner;
		state_ = WAIT_FOR_RELEASE;
		cause_ = find_cause(resReason_);
		//std::cout<<"Cause :\t"<<cause_<<"\n";
		text_ = find_text(resReason_);
		//std::cout<<"Text :\t"<<text_<<"\n";

		callback_->session_disconnected(this,cause_,text_);
                //callback_->session_ended(this);
                //set_ended_state();
		}
		else
		{
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected request in INCOMING_ACCEPTED state: "
                    << request.method;
                return false;
            }
            break;
        case CONNECTED :
		std::cout<<"\n"<<timeLocal<<"\t Inside Request method is CONNECTED and  state as :"<<CONNECTED<<"\t"<<request.method<<"\n";
            if (request.method == "BYE") 
		{
                //send_bye_ok_response(request);
               	bye_request_ = request;
        	bye_request_owner_ = owner;
		state_ = WAIT_FOR_RELEASE;
		cause_ = find_cause(resReason_);
		//std::cout<<"Cause :\t"<<cause_<<"\n";
		text_ = find_text(resReason_);
		//std::cout<<"Text :\t"<<text_<<"\n";
		callback_->session_disconnected(this,cause_,text_);
                //callback_->session_ended(this);
                //set_ended_state();
            }
	    else if(request.method == "INVITE")
		{
			//std::cout<<"\n ignore invite in connected state ";
	           if( (CallType == DIALOUT_CALL) && (health_chk_started_status_==1))
        	    {
                	        std::cout<<"\n"<<timeLocal<<"\t Health Check Request message Timeout - INVITE"<<std::flush;;
	                        start_health_timer();
        	    }
		    send_invite_ok_response(request);
		}
		else if(request.method == "UPDATE")
		{
			std::cout<<"\n ignore update in connected state ";
	           	if( (CallType == DIALOUT_CALL) && (health_chk_started_status_==1))
        	    	{
                	        std::cout<<"\n"<<timeLocal<<"\t Health Check Request message Timeout - UPDATE "<<std::flush;;
	                        start_health_timer();
        	    	}
			send_update_ok_response(request);
		}
	    else if (request.method == "ACK") {

                	cancel_retry();
			std::cout<<"\n ACK in connected state ";
			
					
		}	
	    else if(request.method == "CANCEL")
	    {
		std::cout<<"Inside Request method is CANCEL state as  CONNECTED:"<<CONNECTED<<"\n";
                send_cancel_ok_response(request);
		cause_ = "151";
		text_ = "cancelconnected";
		//std::cout<<"Cause :\t"<<cause_<<"\n";
                //std::cout<<"Text :\t"<<text_<<"\n";
                callback_->session_ended(this,cause_,text_);
                set_ended_state();
	    }
            else {
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected request in CONNECTED state: "
                    << request.method;
                return false;
            }
            break;
        case END_INITIATED :
		std::cout<<"Inside Request method is END INITIATED state as :"<<END_INITIATED<<"\n";
            if (request.method == "BYE") {
		std::cout<<"\n Wrong Bye, state is already end initiated ";
                cancel_retry();
                send_bye_ok_response(request);
		callback_->session_release(this);
                set_ended_state();
            }
	    else if(request.method == "CANCEL")
	    {
		std::cout<<"Inside Request method is CANCEL state as :"<<END_INITIATED<<"\n";
                send_cancel_ok_response(request);
               	cause_ = "151";
		text_ = "endinitiated";
		//std::cout<<"Cause :\t"<<cause_<<"\n";
                //std::cout<<"Text :\t"<<text_<<"\n";

		callback_->session_ended(this,cause_,text_);
                set_ended_state();
	    }
            else {
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected request in END_INITIATED state: "
                    << request.method;
                return false;
            }
            break;
        case ENDED :
		//std::cout<<"Inside Request method is state as ENDED :"<<ENDED<<"\n";
            if (request.method == "BYE") {
                // support for remote retry
                send_bye_ok_response(request);
            }
	    else if(request.method == "CANCEL")
	    {
		    std::cout<<"Inside Request method is CANCEL state as ENDED  :"<<ENDED<<"\n";
                send_cancel_ok_response(request);
	    }
            else if(request.method == "ACK")
		{
			/* send release complete for future by krishna */
		    std::cout<<"Inside Request method is ACK state as ENDED  :"<<ENDED<<"\n";
		}
		else
		{
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected request in END state: "
                    << request.method;
                return false;
            }
            break;
	case REGISTER_REQUEST:
		break;
	case OUTGOING_CANCELLED:
		std::cout<<"Inside Request method is BYE state as Outgoing Cancelled  :"<<OUTGOING_CANCELLED<<"\n";
		
                cancel_retry();
                set_ended_state();
		break;
	case WAIT_FOR_RELEASE:
		cancel_retry();
		callback_->session_release(this);
               	set_ended_state();
		
		break;
	default:
		std::cout<<"\nProcess Request Default Case :"<<state_<<"\n";

		break;
        }
        return true;
    }

    bool process_response(
        const SIPResponse &response,
        const SharedObject::Pointer &owner,
        SIPError &error
    ) {

    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<"\t Process Response State :"<<state_<<"\t Response Code :"<<response.code<<"\t CallSeqValue : "<<response.cseq_value<<"\t Response Reason : "<<response.h_reason<<"\n";
        switch (state_) {
        case INITIAL :
		if(response.code == 404)
		{
                	save_remote_tag(response);
               		send_ack_request(response.cseq_value);
			
		}
           // assert(false);
	       return false;
            break;
        case OUTGOING :
            if (response.cseq_value != cseq_value) {
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected response in OUTGOING state: "
                    << response.code << " (CSeq: '" << response.cseq_value << "')";
                save_remote_tag(response);
            	send_cancel_request(response.cseq_value);
               	cause_ = "152";
		text_ = "canceloutgoing";
                callback_->session_ended(this,cause_,text_);
                set_ended_state();
                return false;
            }
           // if (response.code < 200) {
            if ((response.cseq_value == cseq_value) && (response.code < 200)) {
                // informational
                cancel_retry();
		if(response.code == 180 || response.code == 183)
		{
			if(response.h_reason.size() > 0)
			{
				cause_ = find_cause(response.h_reason);
				text_ = find_text(response.h_reason);
				std::cout<<"\n"<<"cause_"<<cause_<<"text_"<<text_<<std::flush;
				if( ( cause_ == Outgoing_barred_cause_) && (text_ == Outgoing_barred_text_) )
				{
					if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (Outgoing_barred_notify == ON))
					{
						if(OutgoingBarred_AlertNotification_ == OFF)
						{
							callback_->SendSMSAlert(OUTGOING_BARRED_ALERT);
							callback_->SendEmailAlert(OUTGOING_BARRED_ALERT);
							OutgoingBarred_AlertNotification_ = ON;
						}
					}
				}
			}
			else
			{
				if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (Outgoing_barred_notify == ON))
				{
					if(OutgoingBarred_AlertNotification_ == ON)
					{
						callback_->SendSMSAlert(OUTGOING_BARRED_ALERT);
						callback_->SendEmailAlert(OUTGOING_BARRED_ALERT);
						OutgoingBarred_AlertNotification_ = OFF;
					}
				}
			}
			
			std::cout<<"\n"<<timeLocal<<"\t Ringing for Dialout ..."<<std::flush;
                	save_remote_tag(response);
                	callback_->session_outgoing_status(
                    		this, response.code, response.reason
                		);
                		callback_->session_proceeding_status(this, response.code); 
		}
		else if(response.code == 100)
		{
			std::cout<<"\n"<<timeLocal<<"\t Dialout Trying ...Callid:"<<call_id_<<std::flush;
                		save_remote_tag(response);
                		callback_->session_proceeding_status(this, response.code); 
			start_dialoutUserResponse_Wait_timer();	
		}
                else
                {
                        /* -------------Print out added for dialout response code less than 200 date at 09Nov2017 by krishna ------*/
                        std::cout<<"\n Dialout Call  Response code in else case less than 200 :"<<response.code<<"\n";
                }

/*                header_byte_string_ = response.contact.display_name;
		std::cout<<"\n header_byte_string_ "<<header_byte_string_<<",r.contact.display_name"<<response.contact.display_name;	
		if (!parse_uri(header_byte_string_, header_uri_, error))
			return false;*/
            }
            else if ((response.cseq_value == cseq_value) && (response.code == 200)) {
                cancel_retry();
                save_remote_tag(response);
                const SIPResponse &r = response;
                if (!process_remote_sdp(r.content_type, r.body, error)) {
                    std::cout << "\n 200 OK SDP parse failed; answering caller anyway: "
                              << error.message() << std::flush;
                }
               header_string_ = bytes_to_string(r.contact.display_name);
                send_ack_request(response.cseq_value);
		printf("\n SendACKRequestFor200OK \n");
                state_ = CONNECTED;
                callback_->session_connected(this, remote_rtp_end_point_);
		if(Health_chk_option_flg_ == HEALTH_CHK_ON)
		{
			std::cout<<"\n  Initial Call Connected Response received Health_chk_option_flg_ "<<Health_chk_option_flg_<<std::flush;
			start_health_timer();
		}
		if(dialoutUserResponse_Wait_timer_)
		{
			 std::cout<<"\n Dialout Wait TImer is ON Call connected  Callid:"<<call_id_<<std::flush;;
			 cancel_dialoutUserResponse_Wait_timer();
		}
            }
            else {
                // call failed , when user cut / disconnect the call in ringing state , receiving 480 temporarily unavilable message we should send ACK response message.
                
		std::cout<<"\n Inside Else OUTGOING From Process Response message ResponseCode:"<<response.code<<"\n"<<std::flush;
                cancel_retry();
		if(dialoutUserResponse_Wait_timer_)
		{
			 std::cout<<"\n User Cut the call Dialout Wait TImer is ON Callid:"<<call_id_<<std::flush;;
			 cancel_dialoutUserResponse_Wait_timer();
		}
                save_remote_tag(response);
                send_ack_request(response.cseq_value);
		//send_cancel_request(response.cseq_value);
                callback_->session_proceeding_status(this, response.code); 
        /* if user disconnect and failed the OUTGOING State receiving 4xx ,should send ack request at date 09Nov2017 by krishna*/
            //    callback_->session_ended(this);
              //  set_ended_state();
              if(response.h_reason.size() > 0)
	      {	      
                cause_ = find_cause(response.h_reason);
		text_ = find_text(response.h_reason);
		//std::cout<<"\n Cause : \t"<<cause_<<"\n";
		//std::cout<<"\n Text : \t"<<text_<<"\n";
	      }
	      else
	      {
		      cause_ = "130";
		      text_  = "No reason";
	      }
		callback_->session_disconnected(this,cause_,text_);
		
            }
            break;
        case REINVITE :
            if (response.cseq_value != cseq_value) {
		std::cout<<"\n REINVITE "<< cseq_value<<"error"<<"\n";
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected response in REINVITE state: "
                    << response.code << " (CSeq: '" << response.cseq_value << "')";
		if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
		{
			save_remote_tag(response);
        	    	send_cancel_request(response.cseq_value);
                	set_ended_state();
	                return false;
		}
            }

            if (response.code < 200) {
                // informational
		std::cout<<"\n REINVITE Trying response.code"<<response.code<<"\n";
                cancel_retry();
                save_remote_tag(response);
		if(SIP_GW_TYPE == SHARING_GW)
		{
                	callback_->session_reinvite_status(this, response.code); 
		}
                // callback_->session_outgoing_status(
                //     this, response.code, response.reason
                // );
            }
            else if (response.code == 200) {
                // success
                // parse sdp
		std::cout<<"\n REINVITE Connected response.code"<<response.code<<"\n";
                cancel_retry();
                save_remote_tag(response);
                const SIPResponse &r = response;
                if (!process_remote_sdp(r.content_type, r.body, error))
                    return false;
                //send_ack_request(70000);
                send_ack_request(response.cseq_value);
		if(SIP_GW_TYPE == SHARING_GW)
		{
                	callback_->session_reinvite_status(this, response.code); 
		}
                state_ = CONNECTED;
                // callback_->session_connected(this, remote_rtp_end_point_);
            }
            else {
                std::cout<<"CALL FAILED\n" << response.cseq << "\n";
		std::cout<<"\n REINVITE response.code"<<response.code<<response.cseq<<"\n";
                // call failed
                cancel_retry();
		cause_ = "152";
                text_ = "callfailed";
  		callback_->session_ended(this,cause_,text_);
                set_ended_state();
            }
            break;
        case INCOMING_RECEIVED :
            error.stream(SIP_PROTOCOL_ERROR)
                << "unexpected response in INCOMING_RECEIVED state: "
                << response.code << " (CSeq: '" << response.cseq_value << "')";
            return false;
        case INCOMING_ACCEPTED :
            error.stream(SIP_PROTOCOL_ERROR)
                << "unexpected response in INCOMING_ACCEPTED state: "
                << response.code << " (CSeq: '" << response.cseq_value << "')";
            return false;
        case CONNECTED :
            if ((response.cseq_value == cseq_value) && (response.code == 200)) {
		
                // support for remote retry
                //send_ack_request(1);
                cancel_retry();
                save_remote_tag(response);
                send_ack_request(response.cseq_value);
		if( (CallType == DIALOUT_CALL) && (Health_chk_option_flg_ == HEALTH_CHK_ON) )
		{
			std::cout<<"\n  Update Response received Health_chk_option_flg_ "<<Health_chk_option_flg_<<std::flush;
			start_health_timer();
		}
            }
	    if((response.cseq_value == cseq_value) && (response.code != 200))
		{
			std::cout<<"\n  Update Response received In Connected state with code "<<response.code<<std::flush;
			cancel_retry();
			save_remote_tag(response);
			send_ack_request(response.cseq_value);
			cause_ = "152";
	                text_ = "callfailed";
  			callback_->session_ended(this,cause_,text_);
                	set_ended_state();
					
		}
            else {
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected response in CONNECTED state: "
                    << response.code << " (CSeq: '" << response.cseq_value << "')";
                return false;
            }
            break;
        case END_INITIATED :
	 	std::cout<<"\n"<<timeLocal<<"\tProcess Response State as END INITIATED  --- Case Response code :"<<response.code<<std::flush;
            if ( (response.cseq_value == cseq_value) && (response.code == 200) ){
		/* received response for dialout invite message and call send message to UNS thru UDP  */ 
                cancel_retry();
		std::cout<<"\n"<<timeLocal<<"\tEND INITIATED From Process Response message after Timeout or call connected BYE - VALID DISCONNECT \n"<<std::flush;
                save_remote_tag(response);
                callback_->session_bye_response_status(this, response.code); 
                send_ack_request(response.cseq_value);
                set_ended_state();
            }
            else if( (response.cseq_value == cseq_value) && (response.code != 200)) {
		std::cout<<"\n else END INITIATED From Process Response message after Timeout or call connected BYE - INVALID DISCONNECT \n"<<std::flush;
                cancel_retry();
                save_remote_tag(response);
                callback_->session_bye_response_status(this, response.code); 
                send_ack_request(response.cseq_value);
                set_ended_state();
		}
		else
		{

                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected response in END_INITIATED state: "
                    << response.code << " (CSeq: '" << response.cseq_value << "')";
                return false;
            }
            break;
        case ENDED :
/*		std::cout<<"\n ENDED  Process Response message after Timeout or call connected END INITIATED \n"<<std::flush;
            if ( (response.cseq_value != cseq_value)&& (response.code != 200) ){
                error.stream(SIP_PROTOCOL_ERROR)
                    << "unexpected response in END_INITIATED state: "
                    << response.code << " (CSeq: '" << response.cseq_value << "')";
                save_remote_tag(response);
            	send_cancel_request(response.cseq_value);
                return false;
            }*/
            break;
	case REGISTER_REQUEST:
		cancel_retry();
		std::cout<<"\n"<<timeLocal<<"\tReceived REGISTER_REQUEST response"<<response.code<<"\n";
		std::cout<<"\n Register_Authentication_Count :"<<Register_Authentication_Count<<",Registration_AlertNotification_:"<<Registration_AlertNotification_;
	   if(response.code == 200)
	    {
		  //printf("\n In Register state 200 received\n");
		    //std::cout<<"Received Ok response"<<response.code<<"\n";
		    set_ended_state();
			/* SIPGW-EXT: notify RegistrationManager of outbound REGISTER success */
			callback_->notify_register_outcome(this, 200);
			if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (Registration_Fail_notify == ON))
			{
		        	if(Registration_AlertNotification_ == ON)
				{
					callback_->SendSMSAlert(REGISTRATION_ALERT);
					callback_->SendEmailAlert(REGISTRATION_ALERT);
					Registration_AlertNotification_ = OFF;
				}
				Register_Authentication_Count =0;
			}
	    }
	    else if(response.code == 401)
	    {
		 // printf("\n In Register state 401 received\n");
		 std::cout<<"Received 401 response"<<response.code<<"\n";
		if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
		{
			if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (Registration_Fail_notify == ON))
			{
				if(Register_Authentication_Count == MAX_RANGE_OF_31_BIT_NUM) Register_Authentication_Count = 0;
				Register_Authentication_Count = Register_Authentication_Count + 1 ;
				if(Register_Authentication_Count == 2) 
				{
					if(Registration_AlertNotification_ == OFF)
					{
						callback_->SendSMSAlert(REGISTRATION_ALERT);
						callback_->SendEmailAlert(REGISTRATION_ALERT);
						Registration_AlertNotification_ = ON;
					}
				}
			}
			send_register_with_auth(response);
		    	auth_flag=0;
		}
	    }

	 else if(response.code == 403) 	
	{
		std::cout<<"\nReceived 403 response"<<response.code<<"\n";
		set_ended_state();
		/* SIPGW-EXT */
		callback_->notify_register_outcome(this, 403);
		if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (Registration_Fail_notify == ON))
		{
			if(Registration_AlertNotification_ == OFF)
			{
				callback_->SendSMSAlert(REGISTRATION_ALERT);
				callback_->SendEmailAlert(REGISTRATION_ALERT);
				Registration_AlertNotification_ = ON;
			}
		}
	}
	else
	{
		/* SIPGW-EXT: terminal failure (not 401/407 digest challenge) */
		if (response.code != 407) {
			set_ended_state();
			callback_->notify_register_outcome(this, (int)response.code);
		}
		if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (Registration_Fail_notify == ON))
		{
			if(Registration_AlertNotification_ == OFF)
			{
				callback_->SendSMSAlert(REGISTRATION_ALERT);
				callback_->SendEmailAlert(REGISTRATION_ALERT);
				Registration_AlertNotification_ = ON;
			}
		}
	}

	    break;
	case OUTGOING_CANCELLED:
	     cancel_retry();
		
		//std::cout<<"\n Out going call cancelled  - Response code "<<response.code<<std::flush;
	    if((response.cseq_value == cseq_value) && (response.code != 200)) // In this state , receiving 200 OK message for the CANCEL request, we should not any ACK message for the OK message.After receiving 487 Request terminated message, we should send ACK response.Otherthan 200 we should send  ACK response.
	    {
		   // send_ack_request(1);
		std::cout<<"\n Out going call cancelled  - Invalid Response code \n"<<response.code<<std::flush;
                save_remote_tag(response);
                callback_->session_bye_response_status(this, response.code); 
                    send_ack_request(response.cseq_value);
		    set_ended_state();
	    }
	    else if((response.cseq_value == cseq_value) && (response.code == 200))
		{
		std::cout<<"\n Out going call cancelled  - Response message ResponseCode:"<<response.code<<"\n"<<std::flush;
                save_remote_tag(response);
                callback_->session_bye_response_status(this, response.code); 
                send_ack_request(response.cseq_value);
		set_ended_state();
			
		}
		else
		{
			std::cout<<"inside else ignore OUTGOING_CANCELLED state";
		}
	    break;
	default:
		std::cout<<"\nProcess Response Default Case :"<<state_<<"\n";
	    break;
        }
        return true;
    }

    void end_call(uint32_t cseqno) {

	//std::cout<<"Inside End Call state as :"<<state_<<"\n";
        switch (state_) {
        case INITIAL :
            //assert(false);
	    return;
            break;
        case INCOMING_RECEIVED :
            decline_call();
            break;
        case OUTGOING:
	    //std::cout<<"Inside End Call state as :"<<OUTGOING<<"\n";
	    state_ = OUTGOING_CANCELLED;
    	    std::cout<<"\n Application Disconnect in Not answered Call ";
	    cancel_dialoutUserResponse_Wait_timer();
            send_cancel_request(cseqno);
	    break;
        case REINVITE :
        case INCOMING_ACCEPTED :
        case CONNECTED :
	    //std::cout<<"\n App End Call Connected state as :"<<state_<<"\n";
            state_ = END_INITIATED;
            send_bye_request();
            break;
        case END_INITIATED :
            //assert(false);
	    return ;
            break;
        case ENDED :
            break;
	case REGISTER_REQUEST:
		break;
	case OUTGOING_CANCELLED:
		std::cout<<"Inside end call process -- outgoing cancelled \n";
		break;
	case WAIT_FOR_RELEASE:
		std::cout<<"\n Inside end call in WAIT FOR RELEASE state\n";
		break;
        }
    }

    void release_call(uint32_t cseqno)
	{
		switch (state_) 
		{
			case INITIAL:
				break;
			case INCOMING_RECEIVED:
				break;
			case OUTGOING:
				callback_->session_release(this);
				set_ended_state();
				break;
			case REINVITE:
				break;
			case INCOMING_ACCEPTED:
				break;
			case CONNECTED:
				break;
			case END_INITIATED:
				callback_->session_release(this);
				set_ended_state();
				break;
			case ENDED:
				break;
			case OUTGOING_CANCELLED:
				break;
			case REGISTER_REQUEST:
				break;
			case WAIT_FOR_RELEASE:
				send_bye_ok_response(bye_request_);
        			bye_request_ = SIPRequest();
	        		bye_request_owner_ = NULL;
				callback_->session_release(this);
				set_ended_state();
				break;
		}
	}

    EndPoint remote_rtp_end_point() {
        return remote_rtp_end_point_;
    }

    void send_reinvite() {
        state_ = REINVITE;
        send_reinvite_request();
    }

private :
    bool process_remote_sdp(
        const ByteRange &content_type,
        const ByteRange &body,
        SIPError &error
    ) {
        if (content_type != "application/sdp") {
            error.stream(SIP_PARSE_ERROR) << "SDP not found";
            return false;
        }
        SDPData sdp_data;
        if (!parse_sdp_data(body, sdp_data, error))
            return false;
        offer_pcmu_ = sdp_data.is_pcmu_supported;
        offer_pcma_ = sdp_data.is_pcma_supported;
        // Prefer G.722 (PT 9, 16 kHz HD) when the UAC offered it. G.711
        // remains the default answer when the offer is narrowband-only.
        if (sdp_data.is_g722_supported && SIPWriter::pref_has("g722"))
            answer_pt_ = 9;
        else if (offer_pcma_) answer_pt_ = 8;
        else if (offer_pcmu_) answer_pt_ = 0;
        else answer_pt_ = Default_RTP_Payload;
        if (sdp_data.is_amr_supported || sdp_data.is_amrwb_supported)
            std::cout << "\n[CODEC] AMR offered (not selected; G.722/G.711 only)"
                      << std::flush;
        if (answer_pt_ == 9)
            std::cout << "\n[CODEC] answer PT 9 G.722 (HD)" << std::flush;
	if(SIP_GW_TYPE == SHARING_GW)
	{
	        remote_rtp_end_point_ = EndPoint(
        	    sdp_data.media_ip_address,
	            sdp_data.media_port
        	);
	}
	else if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP)  || (SIP_GW_TYPE == BSNL_SIP))
	{
		set_relay_rtp_remote_end_point(EndPoint(sdp_data.media_ip_address,sdp_data.media_port));
	}
        return true;
    }


    void save_remote_tag(const SIPResponse &response) {
        if (remote_tag_.size() == 0) {
            remote_tag_ = bytes_to_string(response.tagged_to.tag);
        }
    }
    void send_register_with_auth(const SIPResponse &response)
    {
            authorization_ = bytes_to_string(response.authorization);
            if(response.authorization.size() == 0) return;
            realm_ = find_attribute("realm", authorization_);
            nonce_ = find_attribute("nonce", authorization_);
            opaque_ = find_attribute("opaque", authorization_);
            algorithm_ = find_attribute("algorithm", authorization_);
            qop_ = find_attribute("qop", authorization_);
	    /*  std::cout<<"realm_="<<realm_<<"nonce_"<<nonce_<<"opaque_"<<opaque_<<"algorithm_"<<algorithm_<<"qop_"<<qop_;
    	      printf("\n realm_ :%s\n",realm_.c_str());
                printf("\n nonce_ :%s\n",nonce_.c_str());
                printf("\n opaque_ :%s\n",opaque_.c_str());
                printf("\n algorithm :%s\n",algorithm_.c_str());
                printf("\n qop :%s\n",qop_.c_str());*/
            do_auth();
            auth_flag=1;
            send_register_request();
	    callback_->set_authorization_value(this);
	    callback_->set_register_cseq_value(this);
    }
    void do_auth()
    {
        string result;
        if(realm_.length() && nonce_.length())
        {
                HASHHEX ha1;
                HASHHEX ha2;
                HASHHEX hentity;
                HASHHEX response;
                bool    qop_auth=false;
                bool    qop_auth_int=false;
                string  cnonce;
                string  qop_value;
                 uint32_t nonce_count_ =1;
		if(SIP_GW_TYPE == TATA_SIP)
		{
			//if(!qop_.empty())
                	{
                    qop_auth = key_in_list(qop_,"auth");
                    qop_auth_int = key_in_list(qop_,"auth-int");
                    if(qop_auth || qop_auth_int)
                    {
                             cnonce = int2hex(get_random(),true);
                              if(qop_auth_int)
                              {
                                string body_str;
                                uac_calc_hentity(body_str,hentity);
                                qop_value = "auth-int";
                              }
                              else
                                qop_value = "auth";
                    }
                    uac_calc_HA1( cnonce, ha1);
                    uac_calc_HA2( qop_auth_int ? hentity : NULL, ha2,"REGISTER",remote_uri_string_/*"sip:10.0.53.2"*/);
                    uac_calc_response( ha1, ha2, cnonce,nonce_count_, qop_value, response);
                    std::cout<<"calculated response "<< response<<"\n";
		    // compile auth response
                    authorization_result ="";
                    std::string username = pivotNumber_;
		    authorization_result += "Digest username=\"" + username + "\","
                            "realm=\"" + realm_ + "\","
                            "nonce=\"" + nonce_ + "\","
                            "uri=\"" + remote_uri_string_ + "\", ";
		    //"uri=\"" + "sip:10.0.53.2" + "\",";
		     if (opaque_.length())
                     authorization_result += "opaque=\"" + opaque_ + "\",";

                  if (!qop_value.empty())
                    authorization_result += "qop=" + qop_value + ","
                      "cnonce=\"" + cnonce + "\","
                      "nc=" + int2hex(nonce_count_,true) + ",";

                  authorization_result += "response=\"" + string((char*)response) + "\",algorithm=MD5";
                 }
		}
		else if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP))
		{
	                if(!qop_.empty())
	                {
        	            qop_auth = key_in_list(qop_,"auth");
                	    qop_auth_int = key_in_list(qop_,"auth-int");
	                    if(qop_auth || qop_auth_int)
        	            {
                	             cnonce = int2hex(get_random(),true);
                        	      if(qop_auth_int)
	                              {	
        	                        string body_str;
                	                uac_calc_hentity(body_str,hentity);
                        	        qop_value = "auth-int";
                              		}
	                              else
        	                        qop_value = "auth";
                	    }
                    	    uac_calc_HA1( cnonce, ha1);
			    std::string str_remote_string ="sip:" + Reg_Domain_ip;
			    //uac_calc_HA2( qop_auth_int ? hentity : NULL, ha2,"REGISTER",/*remote_uri_string_*/"sip:bangalore.relianceims.in");
			    uac_calc_HA2( qop_auth_int ? hentity : NULL, ha2,"REGISTER",str_remote_string);
                            uac_calc_response( ha1, ha2, cnonce,nonce_count_, qop_value, response);
			    authorization_result ="";
			    std::string username = Reg_UserName;
                            authorization_result += "Digest username=\"" + username + "\","
                            "realm=\"" + realm_ + "\","
                            "nonce=\"" + nonce_ + "\","
				"uri=\"" + str_remote_string + "\",";
                            if (opaque_.length())
                                authorization_result += "opaque=\"" + opaque_ + "\",";

           		   if (!qop_value.empty())
		                    authorization_result += "qop=" + qop_value + ","
                		      "cnonce=\"" + cnonce + "\","
		                      "nc=" + int2hex(nonce_count_,true) + ",";

                	  authorization_result += "response=\"" + string((char*)response) + "\",algorithm=MD5";
                 }
		}
        }
   }
    void uac_calc_hentity( const string& body, HASHHEX hentity )
    {
          MD5_CTX Md5Ctx;
          HASH    h;

          MD5Init(&Md5Ctx);
          w_MD5Update(&Md5Ctx, body);
          MD5Final(h, &Md5Ctx);
          cvt_hex(h,hentity);
    }
    void cvt_hex(HASH bin, HASHHEX hex)
   {
          unsigned short i;
          unsigned char j;

          for (i = 0; i<HASHLEN; i++)
            {
              j = (bin[i] >> 4) & 0xf;
              if (j <= 9)
                {
                  hex[i * 2] = (j + '0');
                } else {
                  hex[i * 2] = (j + 'a' - 10);
                }

              j = bin[i] & 0xf;

              if (j <= 9)
                {
                  hex[i * 2 + 1] = (j + '0');
                } else {
                  hex[i * 2 + 1] = (j + 'a' - 10);
                }
            };

          hex[HASHHEXLEN] = '\0';
     }
void uac_calc_HA1(const string &cnonce,HASHHEX sess_key)
{
  MD5_CTX Md5Ctx;
  HASH HA1;

  MD5Init(&Md5Ctx);
  w_MD5Update(&Md5Ctx, Reg_UserName);
   w_MD5Update(&Md5Ctx, ":");
// use realm from challenge
  w_MD5Update(&Md5Ctx, realm_);
  w_MD5Update(&Md5Ctx, ":");
  //w_MD5Update(&Md5Ctx, "1234");
  w_MD5Update(&Md5Ctx, Reg_PassWord);
  MD5Final(HA1, &Md5Ctx);
  cvt_hex(HA1, sess_key);
}
/*
 *  * calculate H(A2)
 *   */

void uac_calc_HA2(HASHHEX hentity,HASHHEX HA2Hex,const string &method,const string &remote_uri_string_ )
{
  unsigned char hc[1]; hc[0]=':';
  MD5_CTX Md5Ctx;
  HASH HA2;

  MD5Init(&Md5Ctx);
  w_MD5Update(&Md5Ctx, method);
  MD5Update(&Md5Ctx, hc, 1);
  w_MD5Update(&Md5Ctx, remote_uri_string_);

  if ( hentity != 0 )
    {
      MD5Update(&Md5Ctx, hc, 1);
      MD5Update(&Md5Ctx, hentity, HASHHEXLEN);
    };

  MD5Final(HA2, &Md5Ctx);
  cvt_hex(HA2, HA2Hex);
}

/*
 *  * calculate request-digest/response-digest as per HTTP Digest spec
 *   */

void uac_calc_response(HASHHEX ha1, HASHHEX ha2,
                                 const string& cnonce,uint32_t nonce_count_,
                                const string& qop_value, HASHHEX response)
{
  unsigned char hc[1]; hc[0]=':';
  MD5_CTX Md5Ctx;
  HASH RespHash;

  MD5Init(&Md5Ctx);
  MD5Update(&Md5Ctx, ha1, HASHHEXLEN);
  MD5Update(&Md5Ctx, hc, 1);
  w_MD5Update(&Md5Ctx, nonce_);
  MD5Update(&Md5Ctx, hc, 1);

  if (!qop_value.empty()) {

    w_MD5Update(&Md5Ctx, int2hex(nonce_count_,true));
    MD5Update(&Md5Ctx, hc, 1);
    w_MD5Update(&Md5Ctx, cnonce);
    MD5Update(&Md5Ctx, hc, 1);
    w_MD5Update(&Md5Ctx, qop_value);
    MD5Update(&Md5Ctx, hc, 1);
  };

  MD5Update(&Md5Ctx, ha2, HASHHEXLEN);
  MD5Final(RespHash, &Md5Ctx);
  cvt_hex(RespHash, response);
}

 const std::string find_attribute(const string &name,const string &auth_str)
    {
         std::string res;
         size_t pos1 = auth_str.find(name);
         if (pos1!=std::string::npos)
         {
            pos1+=name.length();
            pos1 = auth_str.find_first_not_of(" =\"", pos1);
            if (pos1 != std::string::npos)
            {
              size_t pos2 = auth_str.find_first_of(",\"", pos1);
              if (pos2 != std::string::npos)
              {
                res = auth_str.substr(pos1, pos2-pos1);
              }
            }
          }
          return res;
    }
bool key_in_list(const string& s_list, const string& key)
{
  size_t pos = 0;
  size_t pos2 = 0;
  size_t pos_n = 0;
  while (pos < s_list.length()) {
    pos_n = pos2 = s_list.find(',', pos);
    if (pos2==string::npos)
      pos2 = s_list.length()-1;
    while ((pos2>0)&&
           ((s_list[pos2] == ' ')||(s_list[pos2] == ',')
            ||(s_list[pos2] == '\n')))
      pos2--;
    if (s_list.substr(pos, pos2-pos+1)==key)
      return true;
    if (pos_n == string::npos)
      return false;
    while ((pos_n<s_list.length()) &&
           ((s_list[pos_n] == ' ')||(s_list[pos_n] == ',')||
            (s_list[pos_n] == '\n')))
      pos_n++;
    if (pos_n == s_list.length())
      return false;
    pos = pos_n;
  }
  return false;
}

void w_MD5Update(MD5_CTX *ctx, const string& s) {
  unsigned char a[255];
  if (s.length()>255) {
    std::cout<<"string too long"<<"\n";
    return;
  }
  memcpy(a, s.c_str(), s.length());
  MD5Update(ctx, a, s.length());
}

string int2hex(unsigned int val, bool lowercase)
{
  unsigned int digit=0;

  char buffer[2*sizeof(int)+1] = {0};
  int i,j=0;

  for(i=0; i<int(2*sizeof(int)); i++){
    digit = val >> 4*(2*sizeof(int)-1);
    val = val << 4;
    buffer[j++] = lowercase ?
      _int2hex_lookup_l[(unsigned char)digit] : _int2hex_lookup[(unsigned char)digit];
  }

  return string((char*)buffer);
}

     void send_register_request() {
        activate_profile();
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
	cseq_value = ++seq_value;
       /* cseq_value = seq_value+1;
        cseq_value = seq_value%10000;
        cseq_value = (cseq_value+1)%10000;*/
	if(seq_value >= MAX_RANGE_OF_31_BIT_NUM)
	{
		std::cout<<"\n Register request seq_value"<<seq_value<<"\n";
		seq_value = 0;
		cseq_value = ++seq_value;
	}
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
        std::cout<<"\n"<<timeLocal<<"\t send_register_request cseq_value :"<<cseq_value<< "\tHeader String "<< header_uri_ <<"\tExpires "<<Expires_<<"\n";
	//printf("\n authorization_result :%s\n",authorization_result.c_str());
	  sip_writer.write_register_request(header_uri_,contact_uri_,
            remote_uri_, local_uri_, string_to_bytes(local_tag_),
            local_end_point_, string_to_bytes(call_id_),
            cseq_value, local_rtp_end_point_,auth_flag,string_to_bytes(authorization_result.c_str()),reg_route_uri_,Pivotno,Reg_Domain_ip,Expires_//,header_uri1
        );
        ByteRange sip_data = buffer_writer.written_bytes();
        send_with_retry(sip_data, buffer);
	//printf("\n SIP Agent send_register_request \n");
   }

    void send_invite_request() {
        activate_profile();
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
	string str_preferred_identity="";
//        uint32_t cseq_value = 1;
	cseq_value = cseq_value+1;
	if(cseq_value >= MAX_RANGE_OF_31_BIT_NUM)
	{
		std::cout<<"\n invite request cseq_value "<<cseq_value<<"\n";
		cseq_value=0;
	}
	/*seq_value = seq_value+1;
	cseq_value = seq_value%10000;
	cseq_value = (cseq_value+1)%10000;*/
	//std::cout<<"send_invite_request cseq_value :"<<cseq_value<<"\n";
	if(SIP_GW_TYPE == TATA_SIP)
	{
		str_preferred_identity = "<sip:"+pivotNumber_+"@"+remote_end_point_.ip_address().to_string()+">";
	}	
        sip_writer.write_invite_request(
            remote_uri_, local_uri_, string_to_bytes(local_tag_),
            local_end_point_, string_to_bytes(call_id_),
            cseq_value, local_rtp_end_point_,contact_uri_,str_preferred_identity
        );
        ByteRange sip_data = buffer_writer.written_bytes();
/*  Sharing SIP Gateway Not Required for sending retry, commented with retry . so adding without retry by krishna at date 26Oct2017 */
	if(SIP_GW_TYPE == SHARING_GW)
	{
        	send_without_retry(sip_data, buffer);
	}
	else if((SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP)  || (SIP_GW_TYPE == AIRTEL_SIP)  || (SIP_GW_TYPE == BSNL_SIP))
	{
       		 send_with_retry(sip_data, buffer);
	}
    }
	void send_health_check_request()
	{
		SharedBuffer::Pointer buffer = new SharedBuffer(2048);
		BufferWriter buffer_writer(buffer->bytes());
		SIPWriter sip_writer(buffer_writer.stream());
		cseq_value = cseq_value+1;
	        if(cseq_value >= MAX_RANGE_OF_31_BIT_NUM)
	        {
        	        std::cout<<"\n invite request cseq_value "<<cseq_value<<"\n"<<std::flush;;
	                cseq_value=0;
        	}
		if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP))
		{ 
		        std::string str_sip_to_uri = "" ;

		        std::string Number = "" ;
        		std::string target_uri_string = uri_to_string(remote_uri_);

		        std::size_t idx1 = target_uri_string.find_first_of(":");
        		std::size_t idx2 = target_uri_string.find_first_of("@>");
	        	Number = target_uri_string.substr(idx1+1, idx2-(idx1+1));//In dialout case , target uri format <sip:xxxxxxxxxxx@bangalore.relianceims.in>.In Dial in case , target uri format <sip:xxxxxxxxx>.Get Number from target uri.
//		 str_sip_to_uri +=  "sip:"+Number+"@bangalore.relianceims.in";
			 str_sip_to_uri +=  "sip:"+Number+"@" + Reg_Domain_ip;
		        util::ByteRange to_uri_bytes(str_sip_to_uri.data(),str_sip_to_uri.size());
			std::string str_sip_contact_uri = "" ;
			 //str_sip_contact_uri +=  "sip:+914438416000@10.16.81.133:5060";
			 str_sip_contact_uri +=  "sip:"+pivotNumber_+"@"+local_ip+":5060";
			 util::ByteRange contact_uri_bytes(str_sip_contact_uri.data(),str_sip_contact_uri.size());


		        SIPError error;
		        SIPURI to_uri;
        		if (!parse_uri(to_uri_bytes, to_uri, error))
		        {
        		        std::cout<<"\n 111111111111111 \n";
			 }

		        SIPURI contact_uri;
        		if (!parse_uri(contact_uri_bytes, contact_uri, error))
	
        		{
	        		std::cout<<"\n 222222222222222 \n";
			 }
		        ByteRange header_byte_string = string_to_bytes(header_string_);
        		if (!parse_uri(header_byte_string,header_uri_, error))
		        {
				std::cout<<"\n 333333333333333 header_byte_string_"<<header_byte_string<<",header_uri_:"<<header_uri_;
			}
			   std::string local_header_string="";
        	        idx1 = header_string_.find_first_of(";");
			if(idx1 != std::string::npos)
			{	
        	        	idx2 = header_string_.find_first_of(">");
				if(idx2 != std::string::npos)
				{
                			local_header_string  = header_string_.substr(idx1,(idx2-(idx1)));;// header byte string value format <sip:xxx.xxx.xxx.xxx:5060;b_p=DIAG_1_0_0114af14;zte-did=1-1-20481-9008-12-661.Get b_p value from header_byte_string_.For dialout call Ringing and 200 OK message header_byte_string_ value will be updated.For Dial in call INVITE message header_byte_string_ value will be updated.
				}
			}
			 sip_writer.write_health_check_request(
	        	    remote_uri_, string_to_bytes(remote_tag_),local_uri_, string_to_bytes(local_tag_),
		            local_end_point_, string_to_bytes(call_id_),
        		    cseq_value, local_rtp_end_point_,contact_uri_,header_uri_,string_to_bytes(local_header_string)
	        	);
		}
		else if( (SIP_GW_TYPE == SHARING_GW) || (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) )
		{
			std::string dummy_local_header_string_="";
			 sip_writer.write_health_check_request(
	        	    remote_uri_, string_to_bytes(remote_tag_),local_uri_, string_to_bytes(local_tag_),
		            local_end_point_, string_to_bytes(call_id_),
        		    cseq_value, local_rtp_end_point_,contact_uri_,header_uri_,string_to_bytes(dummy_local_header_string_)
	        	);
			
		}
		ByteRange sip_data = buffer_writer.written_bytes();
		if(SIP_GW_TYPE == SHARING_GW)
		{
			send_without_retry(sip_data,buffer);
		}
		else if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
		{

			send_with_retry(sip_data, buffer);
		}
	}
	

    void send_reinvite_request() {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
//        uint32_t cseq_value = 70000;
	//cseq_value = cseq_value+1;
	//cseq_value = (cseq_value+1)%10000;
	/*seq_value = seq_value+1;
	cseq_value = seq_value%10000;
	cseq_value = (cseq_value+1)%10000;*/
	cseq_value = cseq_value+1;
	if(cseq_value >= MAX_RANGE_OF_31_BIT_NUM)
	{
		std::cout<<" reinvite request cseq_value"<<cseq_value<<"\n";
		cseq_value=0;
	}
	std::cout<<"\nsend_reinvite_request cseq_value :"<<cseq_value<<"\n";
	if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE==BSNL_SIP) )
	{
		        std::string str_sip_to_uri = "" ;

		        std::string Number = "" ;
        		std::string target_uri_string = uri_to_string(remote_uri_);

		        std::size_t idx1 = target_uri_string.find_first_of(":");
        		std::size_t idx2 = target_uri_string.find_first_of("@>");
	        	Number = target_uri_string.substr(idx1+1, idx2-(idx1+1));//In dialout case , target uri format <sip:xxxxxxxxxxx@bangalore.relianceims.in>.In Dial in case , target uri format <sip:xxxxxxxxx>.Get Number from target uri.
//		 str_sip_to_uri +=  "sip:"+Number+"@bangalore.relianceims.in";
			 str_sip_to_uri +=  "sip:"+Number+"@" + Reg_Domain_ip;
		        util::ByteRange to_uri_bytes(str_sip_to_uri.data(),str_sip_to_uri.size());
			std::string str_sip_contact_uri = "" ;
			 //str_sip_contact_uri +=  "sip:+914438416000@10.16.81.133:5060";
			 str_sip_contact_uri +=  "sip:"+pivotNumber_+"@"+local_ip+":5060";
			 util::ByteRange contact_uri_bytes(str_sip_contact_uri.data(),str_sip_contact_uri.size());


		        SIPError error;
		        SIPURI to_uri;
        		if (!parse_uri(to_uri_bytes, to_uri, error))
		        {
        		        std::cout<<"\n 111111111111111 \n";
			 }

		        SIPURI contact_uri;
        		if (!parse_uri(contact_uri_bytes, contact_uri, error))
	
        		{
	        		std::cout<<"\n 222222222222222 \n";
			 }
		        ByteRange header_byte_string = string_to_bytes(header_string_);
        		if (!parse_uri(header_byte_string,header_uri_, error))
		        {
				std::cout<<"\n 333333333333333 header_byte_string_"<<header_byte_string<<",header_uri_:"<<header_uri_;
			}
			   std::string local_header_string="";
        	        idx1 = header_string_.find_first_of(";");
			if(idx1 != std::string::npos)
			{	
        	        	idx2 = header_string_.find_first_of(">");
				if(idx2 != std::string::npos)
				{
                			local_header_string  = header_string_.substr(idx1,(idx2-(idx1)));;// header byte string value format <sip:xxx.xxx.xxx.xxx:5060;b_p=DIAG_1_0_0114af14;zte-did=1-1-20481-9008-12-661.Get b_p value from header_byte_string_.For dialout call Ringing and 200 OK message header_byte_string_ value will be updated.For Dial in call INVITE message header_byte_string_ value will be updated.
				}
			}
        	sip_writer.write_reinvite_request(
	            remote_uri_, local_uri_, 
        	    string_to_bytes(remote_tag_),
	            string_to_bytes(local_tag_), 
        	    local_end_point_, string_to_bytes(call_id_),
	            cseq_value, local_rtp_end_point_,header_uri_,string_to_bytes(local_header_string)
        	);
	}
	else if( (SIP_GW_TYPE==SHARING_GW) || (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) )
	{
		 std::string local_header_string="";
		sip_writer.write_reinvite_request(
                    remote_uri_, local_uri_,
                    string_to_bytes(remote_tag_),
                    string_to_bytes(local_tag_),
                    local_end_point_, string_to_bytes(call_id_),
                    cseq_value, local_rtp_end_point_,header_uri_,string_to_bytes(local_header_string)
                );

	}
        ByteRange sip_data = buffer_writer.written_bytes();
	if(SIP_GW_TYPE == SHARING_GW)
	{
        	send_without_retry(sip_data, buffer);
	}
	else if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
        	send_with_retry(sip_data, buffer);
       	}
    }

    void send_invite_ringing_response(const SIPRequest &request) {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
        sip_writer.write_invite_ringing_response(dialog_contact_uri(),
            local_uri_, remote_uri_,
            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
            request.via_count, request.via,
            string_to_bytes(call_id_), request.cseq_value,
		 local_end_point_
        );
        ByteRange sip_data = buffer_writer.written_bytes();
        send_without_retry(sip_data, buffer);
    }

    void send_invite_declined_response(const SIPRequest &request) {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
        sip_writer.write_invite_declined_response(
            local_uri_, remote_uri_,
            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
            request.via_count, request.via,
            string_to_bytes(call_id_), request.cseq_value
        );
        ByteRange sip_data = buffer_writer.written_bytes();
        send_without_retry(sip_data, buffer);
    }

     void send_update_ok_response(const SIPRequest &request) {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
	if(SIP_GW_TYPE == AIRTEL_SIP)
	{
		std::string str_sip_to_uri = "" ;

		std::string Number = "" ;
        	std::string target_uri_string = uri_to_string(remote_uri_);
	        std::size_t idx1 = target_uri_string.find_first_of(":");
      		std::size_t idx2 = target_uri_string.find_first_of("@");
	        Number = target_uri_string.substr(idx1+1, idx2-(idx1+1));

	        std::string contact_ = "sip:"+Number+"@"+local_ip;
		ByteRange contact_byte_string = string_to_bytes(contact_);

		SIPURI contact_uri1;
		SIPError error;
	
	        if (!parse_uri(contact_byte_string, contact_uri1, error))
        	    return;
		std::cout<<"\n contact_ "<<contact_<<"URI"<<contact_uri1;
        	sip_writer.write_update_ok_response(contact_uri_,
        	    local_uri_, remote_uri_,
	            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
        	    request.via_count, request.via,
	            local_end_point_, string_to_bytes(call_id_), request.cseq_value,
        	    local_rtp_end_point_
       		 );
		std::cout<<"\nparameters when sending ok for update"<<" contact_uri1_:"<<contact_uri1<<"local_uri:"<<local_uri_<<"remote_uri:"<<remote_uri_<<"csq value"<<request.cseq_value<<"local_rtp_end_point_"<<local_rtp_end_point_<<"\n";
	}
	else if(SIP_GW_TYPE == BSNL_SIP)
	{
		std::string str_sip_to_uri = "" ;

		std::string Number = "" ;
        	std::string target_uri_string = uri_to_string(remote_uri_);
	        std::size_t idx1 = target_uri_string.find_first_of(":");
      		std::size_t idx2 = target_uri_string.find_first_of("@");
	        Number = target_uri_string.substr(idx1+1, idx2-(idx1+1));

	        std::string contact_ = "sip:"+Number+"@"+local_ip;
		ByteRange contact_byte_string = string_to_bytes(contact_);

		SIPURI contact_uri1;
		SIPError error;
	
	        if (!parse_uri(contact_byte_string, contact_uri1, error))
        	    return;
		std::cout<<"\n contact_ "<<contact_<<"URI"<<contact_uri1;
        	sip_writer.write_update_ok_response(contact_uri_,
        	    local_uri_, remote_uri_,
	            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
        	    request.via_count, request.via,
	            local_end_point_, string_to_bytes(call_id_), request.cseq_value,
        	    local_rtp_end_point_
       		 );
		std::cout<<"\nparameters when sending ok for update"<<" contact_uri1_:"<<contact_uri1<<"local_uri:"<<local_uri_<<"remote_uri:"<<remote_uri_<<"csq value"<<request.cseq_value<<"local_rtp_end_point_"<<local_rtp_end_point_<<"\n";
	}
	else
	{
        	sip_writer.write_update_ok_response(contact_uri_,
         	   local_uri_, remote_uri_,
	            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
        	    request.via_count, request.via,
	            local_end_point_, string_to_bytes(call_id_), request.cseq_value,
        	    local_rtp_end_point_
	        );
	}
	ByteRange sip_data = buffer_writer.written_bytes();
        send_without_retry(sip_data, buffer);
	}

    // RFC 3261: ACK for 2xx is sent to the Contact of the 200 OK.
    // parse_uri() stores ByteRanges into its input, so the string must
    // outlive the SIPURI — keep it on the session.
    SIPURI dialog_contact_uri() {
        SIPURI u;
        SIPError err;
        std::string user = bytes_to_string(local_uri_.user);
        if (user.empty()) user = "gw";
        std::string host = advertise(local_end_point_.ip_address().to_string());
        if (host.empty() || host == "0.0.0.0") host = local_ip;
        unsigned short p = local_end_point_.port();
        if (p == 0) p = 5060;
        dialog_contact_str_ = "sip:" + user + "@" + host + ":" + int2str((int)p);
        if (!parse_uri(string_to_bytes(dialog_contact_str_), u, err))
            u = local_uri_;
        return u;
    }

    void send_invite_ok_response(const SIPRequest &request) {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
        SIPURI ok_contact = dialog_contact_uri();
        ByteRange vias[5];
        uint32_t nvia = via_store_count_;
        if (nvia == 0 && request.via_count > 0) {
            nvia = request.via_count;
            if (nvia > 5) nvia = 5;
            for (uint32_t i = 0; i < nvia; ++i)
                vias[i] = request.via[i];
        } else {
            if (nvia > 5) nvia = 5;
            for (uint32_t i = 0; i < nvia; ++i)
                vias[i] = string_to_bytes(via_store_[i]);
        }
        uint32_t cseq = invite_cseq_ ? invite_cseq_ : request.cseq_value;
        std::cout << "\n 200 OK Contact=" << dialog_contact_str_
                  << " rtp=" << local_rtp_end_point_
                  << " pt=" << answer_pt_
                  << " vias=" << nvia
                  << " cseq=" << cseq << std::flush;
        sip_writer.write_invite_ok_response(ok_contact,
            local_uri_, remote_uri_,
            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
            nvia, vias,
            local_end_point_, string_to_bytes(call_id_), cseq,
            local_rtp_end_point_, answer_pt_
        );
        ByteRange sip_data = buffer_writer.written_bytes();
        send_with_retry(sip_data, buffer);
    }

    void send_cancel_ok_response(const SIPRequest &request) {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
        sip_writer.write_cancel_ok_response(
            local_uri_, remote_uri_,
            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
            request.via_count, request.via,
            local_end_point_, string_to_bytes(call_id_),
            request.cseq_value
        );
        ByteRange sip_data = buffer_writer.written_bytes();
        send_without_retry(sip_data, buffer);
    }

    void send_ack_request(uint32_t cseq_value) {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
	if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP))
	{
		if(state_ == CONNECTED)
		{
			std::string local_header_string="";
			std::size_t idx1 = header_string_.find_first_of(";");
			if(idx1 != std::string::npos)
			{
				std::size_t idx2 = header_string_.find_first_of(">");
				if(idx2 != std::string::npos)
				{
					local_header_string  = header_string_.substr(idx1,(idx2-(idx1)));
				}
			}
			 sip_writer.write_ack_request(
		   	   remote_uri_, local_uri_,
		              string_to_bytes(remote_tag_), string_to_bytes(local_tag_),
			      local_end_point_, string_to_bytes(call_id_),
	        	    cseq_value,local_uri_,string_to_bytes(local_header_string)
			 );
		}
		else
		{
		
			header_uri_ = local_uri_;
			std::string dummy_value = "";
        		sip_writer.write_ack_request(
	        	    remote_uri_, local_uri_,
	        	    string_to_bytes(remote_tag_), string_to_bytes(local_tag_),
		            local_end_point_, string_to_bytes(call_id_),
        		    cseq_value,remote_uri_,string_to_bytes(dummy_value)
		        );
		}
	}
	else
	{

		header_uri_ = local_uri_;
		std::string dummy_value = "";
        	sip_writer.write_ack_request(
	            remote_uri_, local_uri_,
        	    string_to_bytes(remote_tag_), string_to_bytes(local_tag_),
	            local_end_point_, string_to_bytes(call_id_),
        	    cseq_value,remote_uri_,string_to_bytes(dummy_value)
	        );
	}
        ByteRange sip_data = buffer_writer.written_bytes();
        send_without_retry(sip_data, buffer);
    }
    void send_cancel_request(uint32_t cseqno) 
    {
	    SharedBuffer::Pointer buffer = new SharedBuffer(2048);
	    BufferWriter buffer_writer(buffer->bytes());
	    SIPWriter sip_writer(buffer_writer.stream());
	    sip_writer.write_cancel_request(
			    remote_uri_, local_uri_,
			    string_to_bytes(remote_tag_), string_to_bytes(local_tag_),
			    local_end_point_, string_to_bytes(call_id_),
			    cseqno
			    );
        	ByteRange sip_data = buffer_writer.written_bytes();
		if(SIP_GW_TYPE == SHARING_GW)
		{
			send_without_retry(sip_data, buffer);
		}
		else if((SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) ) 
		{
			send_with_retry(sip_data, buffer);
		}
    }

    void send_bye_request() {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
	/*seq_value = seq_value+1;
	cseq_value = seq_value%10000;
	cseq_value = (cseq_value+1)%10000;*/
	cseq_value = cseq_value+1;
	if(cseq_value >= MAX_RANGE_OF_31_BIT_NUM)
	{
		std::cout<<"\n bye request cseq_value "<<cseq_value<<"\n";
		cseq_value=0;
	}
	/*-------------------------- Changed during Reliance Load test - 13Sep2017 ------------------------ */

	std::cout<<"send_bye_request cseq_value :"<<cseq_value<<"\n";

        if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
	        std::string str_sip_to_uri = "" ;

	        std::string Number = "" ;
        	std::string target_uri_string = uri_to_string(remote_uri_);

	        std::size_t idx1 = target_uri_string.find_first_of(":");
        	std::size_t idx2 = target_uri_string.find_first_of("@>");
	        Number = target_uri_string.substr(idx1+1, idx2-(idx1+1));//In dialout case , target uri format <sip:xxxxxxxxxxx@bangalore.relianceims.in>.In Dial in case , target uri format <sip:xxxxxxxxx>.Get Number from target uri.
//		 str_sip_to_uri +=  "sip:"+Number+"@bangalore.relianceims.in";
		 str_sip_to_uri +=  "sip:"+Number+"@" + Reg_Domain_ip;
	        util::ByteRange to_uri_bytes(str_sip_to_uri.data(),str_sip_to_uri.size());
		std::string str_sip_contact_uri = "" ;
		 //str_sip_contact_uri +=  "sip:+914438416000@10.16.81.133:5060";
		 str_sip_contact_uri +=  "sip:"+pivotNumber_+"@"+local_ip+":5060";
		 util::ByteRange contact_uri_bytes(str_sip_contact_uri.data(),str_sip_contact_uri.size());


	        SIPError error;
	        SIPURI to_uri;
        	if (!parse_uri(to_uri_bytes, to_uri, error))
	        {
        	        std::cout<<"\n 111111111111111 \n";
		 }

	        SIPURI contact_uri;
        	if (!parse_uri(contact_uri_bytes, contact_uri, error))

        	{
	        	std::cout<<"\n 222222222222222 \n";
		 }
	        ByteRange header_byte_string = string_to_bytes(header_string_);
        	if (!parse_uri(header_byte_string,header_uri_, error))
	        {
			std::cout<<"\n 333333333333333 header_byte_string_"<<header_byte_string<<",header_uri_:"<<header_uri_;
		}
		   std::string local_header_string="";
                idx1 = header_string_.find_first_of(";");
		if(idx1 != std::string::npos)
		{
                	idx2 = header_string_.find_first_of(">");
			if(idx2 != std::string::npos)
			{
                		local_header_string  = header_string_.substr(idx1,(idx2-(idx1)));;// header byte string value format <sip:xxx.xxx.xxx.xxx:5060;b_p=DIAG_1_0_0114af14;zte-did=1-1-20481-9008-12-661.Get b_p value from header_byte_string_.For dialout call Ringing and 200 OK message header_byte_string_ value will be updated.For Dial in call INVITE message header_byte_string_ value will be updated.
			}
		}
	        sip_writer.write_bye_request(
	            to_uri, local_uri_,
        	    string_to_bytes(remote_tag_), string_to_bytes(local_tag_),
	            local_end_point_, string_to_bytes(call_id_),
        	    cseq_value,contact_uri,header_uri_,string_to_bytes(local_header_string)
	        );
	}
	else if((SIP_GW_TYPE == SHARING_GW) || (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP))
	{
	        SIPError error;
	        SIPURI contact_uri;
		std::string str_sip_contact_uri = "";
		 util::ByteRange contact_uri_bytes(str_sip_contact_uri.data(),str_sip_contact_uri.size());
        	if (!parse_uri(contact_uri_bytes, contact_uri, error))
        	{
	        	std::cout<<"\n 222222222222222 \n";
		 }
	        ByteRange header_byte_string = string_to_bytes(header_string_);
        	if (!parse_uri(header_byte_string,header_uri_, error))
	        {
			std::cout<<"\n 333333333333333 header_byte_string_"<<header_byte_string<<",header_uri_:"<<header_uri_;
		}
		   std::string local_header_string="";
	        sip_writer.write_bye_request(
        	    remote_uri_, local_uri_,
	            string_to_bytes(remote_tag_), string_to_bytes(local_tag_),
        	    local_end_point_, string_to_bytes(call_id_),
	            cseq_value,contact_uri,header_uri_,string_to_bytes(local_header_string)
        	);
	}
        ByteRange sip_data = buffer_writer.written_bytes();
        send_with_retry(sip_data, buffer);
    }

    void send_bye_ok_response(const SIPRequest &request) {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
        sip_writer.write_bye_ok_response(
            local_uri_, remote_uri_,
            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
            request.via_count, request.via,
            local_end_point_, string_to_bytes(call_id_),
            request.cseq_value
        );
        ByteRange sip_data = buffer_writer.written_bytes();
        send_without_retry(sip_data, buffer);
    }

    void send_method_response(const SIPRequest &request, unsigned int code,
                              const char *phrase, const char *method) {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        BufferWriter buffer_writer(buffer->bytes());
        SIPWriter sip_writer(buffer_writer.stream());
        sip_writer.write_method_response(
            code, phrase, method,
            local_uri_, remote_uri_,
            string_to_bytes(local_tag_), string_to_bytes(remote_tag_),
            request.via_count, request.via,
            string_to_bytes(call_id_),
            request.cseq_value
        );
        ByteRange sip_data = buffer_writer.written_bytes();
        send_without_retry(sip_data, buffer);
    }

    void cancel_retry() {
        if (!retrying_send_)
            return;
        retrying_send_ = false;
        retry_timer_->cancel();
        retry_bytes_ = ByteRange();
        retry_owner_ = NULL;
    }

    void cancel_health_timer()
	{
		//std::cout<<"\n cancel_health_timer"<<std::flush;
		if(health_chk_timer_)
			health_chk_timer_->cancel();
	}
    void start_health_timer()
	{
	 /* boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
          std::cout<<"\n"<<timeLocal <<"\t  start_health_timer "<<"\t CallId"<<call_id_<<std::flush;*/
		if(!health_chk_timer_)
		{
//			std::cout<<"\n Start Health Check Timer"<<std::flush;
			health_chk_started_status_=1;
			health_chk_timer_ = new Timer(io_service_);	
		}
//		std::cout<<" \n Update Timer Started "<<Health_chk_interval_in_sec_<<std::flush;
		health_chk_timer_->expires_from_now(Timing::seconds(Health_chk_interval_in_sec_));
		health_chk_timer_->wait(boost::bind(&SIPSession::handle_health_chk_timeout,this));
	}
	void handle_health_chk_timeout()
	{
	  	//boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	        //std::cout<<"\n"<<timeLocal <<"\t  handle_health_chk_timeout"<<Health_chk_msg_header_<<std::flush;
		if(Health_chk_msg_header_ == UPDATE_HEALTH_MSG)
		{
			send_health_check_request();		
		}
		else if(Health_chk_msg_header_ == INVITE_HEALTH_MSG)
		{
			send_reinvite_request();
		}
	}
       void cancel_dialoutUserResponse_Wait_timer()
	{
		std::cout<<"\n cancel_dialoutUserResponse_Wait_timer :Callid:"<<call_id_<<std::flush;
		if(dialoutUserResponse_Wait_timer_)
		{
			dialoutUserResponse_Wait_timer_->cancel();
		}
	}
        void start_dialoutUserResponse_Wait_timer()
	{
		if(!dialoutUserResponse_Wait_timer_)
		{
			std::cout<<"\n start_dialoutUserResponse_Wait_timer :Callid:"<<call_id_<<std::flush;
			dialoutUserResponse_Wait_timer_ =  new Timer(io_service_);	
		}
		dialoutUserResponse_Wait_timer_->expires_from_now(Timing::seconds(DialoutUserResponseWaitTimeInSec));
		dialoutUserResponse_Wait_timer_->wait(boost::bind(&SIPSession::handle_dialout_user_response_wait_timeout,this));
	}
	void handle_dialout_user_response_wait_timeout()
	{
		std::cout<<"\n handle_dialout_user_response_wait_timeout Callid:"<<call_id_<<std::flush;
                state_ = END_INITIATED;
		cause_ = "153";
	        text_ = "timeout";
	       	callback_->session_ended(this,cause_,text_);
		set_ended_state();
		callback_->CallSIPTimeOutNotificationStartAction();	
		/*if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON))
		{
			if(Timeout_AlertNotification_ == OFF)
			{
				std::cout<<"\n SIP Timeout Dialout User Respone "<<Timeout_AlertNotification_<<std::flush;
			        callback_->SendSMSAlert(TIMEOUT_ALERT);
				callback_->SendEmailAlert(TIMEOUT_ALERT);
				Timeout_AlertNotification_ = ON;
			}
		}*/
	}

    void send_without_retry(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner
    ) {
        cancel_retry();
	if(state_ == ENDED) return;
        callback_->session_send_packet(
            this, remote_end_point_, bytes, owner
        );
    }

    void send_with_retry(
        const ByteRange &bytes,
        const SharedObject::Pointer &owner
    ) {
        cancel_retry();
	if(state_ == ENDED) return;
        retrying_send_ = true;
        retry_bytes_ = bytes;
        retry_owner_ = owner;
        if (!retry_timer_)
            retry_timer_ = new Timer(io_service_);
        retry_timeout_seconds_ = 1;
        send_with_retry_internal();
    }

    void send_with_retry_internal() {
        retry_timer_->expires_from_now(
            Timing::seconds(retry_timeout_seconds_)
        );
        retry_timer_->wait(boost::bind(
            &SIPSession::handle_retry_timer, this
        ));
        callback_->session_send_packet(
            this, remote_end_point_, retry_bytes_, retry_owner_
        );
    }

    void handle_retry_timer() {
        uint32_t dialout_timeout =408;
	    if (retry_timeout_seconds_ == 16) 
	    {
	
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
		std::cout<<"\n" <<timeLocal<<"\t Timeout Value 16 Reached State:"<<state_<<"\tCallid:"<<call_id_;
		
	   	 //std::cout<<"\n handle_retry_timer inside retry_timeout_seconds_  :"<<retry_timeout_seconds_<<"\n";
	            cancel_retry();
		   // std::cout<<"\nhandle timeout ....A\n";
	            handle_timeout();
		   // std::cout<<"\nhandle timeout ....B\n";
        	    return;
        	}
	    /*-------------------------- Changed during Reliance Load test - 13Sep2017 ---------------- */
	else if(retry_timeout_seconds_ ==  4)
	{
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
		std::cout<<"\n"<<timeLocal<<"\tTimeout Value 4 Reached State:"<<state_<<"\tCallid:"<<call_id_;
		if(state_ == OUTGOING)
		{
	    		//std::cout<<"\nhandle timeout OUTGOING State....B\n";
	            	cancel_retry();
                	callback_->session_proceeding_status(this, dialout_timeout); 
                        //state_ = END_INITIATED;
                        state_ = OUTGOING_CANCELLED;
			/* adding send cancel request for outgoing call timeout by krishna at date 26Oct2017 */
            		send_cancel_request(cseq_value);
			cause_ = "153";
	                text_ = "timeout";
			callback_->session_ended(this,cause_,text_);
			set_ended_state();
			callback_->CallSIPTimeOutNotificationStartAction();	
			/*if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON))
        		{
				if(Timeout_AlertNotification_ == OFF)
				{
					std::cout<<"\n SIP Timeout :"<<Timeout_AlertNotification_<<std::flush;
					callback_->SendSMSAlert(TIMEOUT_ALERT);
			                callback_->SendEmailAlert(TIMEOUT_ALERT);
					Timeout_AlertNotification_ = ON;
				}
			}*/
			/* adding send cancel request for outgoing call timeout by krishna at date 26Oct2017 */
			return;
		}
		//else if(state_ == END_INITIATED)
		else if(state_ == OUTGOING_CANCELLED)
		{
	    		//std::cout<<"\nhandle timeout OUTGOING CANCELLED State....B\n";
        		//retry_timeout_seconds_= 2;
        		cancel_retry();
			handle_timeout();
		}
		else if(state_ == INCOMING_RECEIVED)
		{
                        state_ = END_INITIATED;
			cause_ = "153";
	                text_ = "timeout";
	            	callback_->session_ended(this,cause_,text_);
			set_ended_state();
			callback_->CallSIPTimeOutNotificationStartAction();	
			/*if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON))
        		{
				if(Timeout_AlertNotification_ == OFF)
				{
					std::cout<<"\n SIP Timeout :"<<Timeout_AlertNotification_<<std::flush;
					callback_->SendSMSAlert(TIMEOUT_ALERT);
			                callback_->SendEmailAlert(TIMEOUT_ALERT);
					Timeout_AlertNotification_ = ON;
				}
			}*/
		}
		else if(state_ == INCOMING_ACCEPTED)
		{
	    		std::cout<<"\n handle_timeout INCOMING_ACCEPTED :"<<state_<<"\n";
	            	cancel_retry();
                        state_ = END_INITIATED;
			cause_ = "150";
			text_ = "timeout";
			//std::cout<<"\n Cause : \t"<<cause_<<"\n";
			//std::cout<<"\n Text : \t"<<text_<<"\n";
		
	            	callback_->session_disconnected(this,cause_ , text_);
			callback_->CallSIPTimeOutNotificationStartAction();	
			/*if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON))
			{
        			if(Timeout_AlertNotification_ == OFF)
				{
					std::cout<<"\n SIP Timeout :"<<Timeout_AlertNotification_<<std::flush;
					callback_->SendSMSAlert(TIMEOUT_ALERT);
			                callback_->SendEmailAlert(TIMEOUT_ALERT);
					Timeout_AlertNotification_ = ON;
				}
			}*/
			//set_ended_state();
		}
		else
		{
			std::cout<<"\n Inside Timeout Else case ...State as :"<<state_<<std::flush;
		}

	}

	/*-------------------------- Changed during Reliance Load test - 13Sep2017 ---------------- */
	
        retry_timeout_seconds_ *= 2;
        send_with_retry_internal();
    }

    void handle_timeout() 
    {
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<"\t handle timeout() Received state :"<<state_<<std::flush;
	callback_->CallSIPTimeOutNotificationStartAction();	
	/*if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON))
	{
        	if(Timeout_AlertNotification_ == OFF)
		{
			std::cout<<"\n SIP Timeout :"<<Timeout_AlertNotification_<<std::flush;
			callback_->SendSMSAlert(TIMEOUT_ALERT);
        	        callback_->SendEmailAlert(TIMEOUT_ALERT);
			Timeout_AlertNotification_ = ON;
		}
	}*/
        switch (state_) {
        case INITIAL :
	    //std::cout<<"\n handle_timeout INITIAL :"<<state_<<"\n";
            //assert(false);
	    return;
            break;
        case OUTGOING :
	    //std::cout<<"\n handle_timeout OUTGOING:"<<state_<<"\n";
            cause_ = "153";
            text_ = "timeoutoutgoing";
    	    callback_->session_ended(this,cause_,text_);
            set_ended_state();
            break;
        case REINVITE :
	    //std::cout<<"\n handle_timeout REINVITE:"<<state_<<"\n";
            set_ended_state();
            cause_ = "153";
            text_ = "timeoutreinvite";
            callback_->session_ended(this,cause_,text_);
            break;
        case INCOMING_RECEIVED :
	    //std::cout<<"\n handle_timeout INCOMING_RECEIVED:"<<state_<<"\n";
            //assert(false);
	    return;
            break;
        case INCOMING_ACCEPTED :
	    //std::cout<<"\n handle_timeout INCOMING_ACCEPTED :"<<state_<<"\n";
	    cause_ = "153";
            text_ = "timeoutincomingaccepted";
            callback_->session_ended(this,cause_,text_);
            set_ended_state();
            break;
        case CONNECTED :
	    //std::cout<<"\n handle_timeout CONNECTED:"<<state_<<"\n";
            //assert(false);
            if( (CallType == DIALOUT_CALL) && (health_chk_started_status_==1))
	    {
  	                std::cout<<"\n"<<timeLocal<<"\t Health Check Request message Timeout "<<std::flush;;
			start_health_timer();
	    }
	    cause_ = "153";
	    text_ = "timeoutcallconnected";
	    callback_->session_ended(this,cause_,text_);
	    set_ended_state();
	    return;
            break;
        case END_INITIATED :
	   // std::cout<<"\n handle_timeout END_INITIATED :"<<state_<<"\n";
//            callback_->session_ended(this);
  	    callback_->session_release(this);
            set_ended_state();
            break;
        case ENDED :
	   // std::cout<<"\n handle_timeout ENDED:"<<state_<<"\n";
            //assert(false);
	    return;
            break;
	case REGISTER_REQUEST:
	    std::cout<<"\n"<<timeLocal<<"\t handle_timeout REGISTER_REQUEST :"<<state_<<"\n";
	//cancel_retry();
		/* SIPGW-EXT: treat timeout as failure code 408 */
		callback_->notify_register_outcome(this, 408);
		set_ended_state();
	    break;
	case OUTGOING_CANCELLED:
	    //std::cout<<"\n handle_timeout OUTGOING_CANCELLED:"<<state_<<"\n";
            //callback_->session_ended(this);
            callback_->session_release(this);
            set_ended_state();
	    break;
	default:
		//std::cout<<"\n Default case in handle_timeout :"<<state_<<"\n";
		break;
        }
    }

    void set_ended_state() {
        //assert(state_ != ENDED);
        if(state_ == ENDED)
	{
		std::cout<<"\ninside set_ended_state is  already ENDED state "<<this<<std::flush<<"\n";
		return;
	}
//	std::cout<<"\n Call set ended state : as current state : "<<state_<<"\t this current session:"<<this<<std::flush<<"\n";
        state_ = ENDED;
//	callback_->session_ready_for_removal(this);
	if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) ||(SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
		if(get_rtp_port() > 0)
		{
			close();
		}
	}
	cancel_retry();
	
	cancel_health_timer();
	cancel_dialoutUserResponse_Wait_timer();
	
        removal_timer_ = new Timer(io_service_, Timing::seconds(1));
        if (SIP_AGENT_DEBUG) {
            //std::cout << "SESSION  REMOVE TIMER started \n";
        }
        removal_timer_->wait(boost::bind(
            &SIPSession::handle_removal_timer, this
        ));  
    }

    void handle_removal_timer() {
        removal_timer_ = NULL;
        callback_->session_ready_for_removal(this);
    }

};


//
// SIPAgentCallback
//

class SIPAgentCallback {
public :
    virtual ~SIPAgentCallback() {}

    virtual void incoming_call(
        const std::string &call_id,
        const SIPURI &local_uri,
        const SIPURI &remote_uri,
        const EndPoint &from_end_point,
	int channel_id
    ) = 0;
    virtual void proceeding_status(
        const std::string &call_id,
        uint32_t code
    ) = 0;
    virtual void reinvite_response_status(
        const std::string &call_id,
        uint32_t code
    ) = 0;
    virtual void outgoing_call_status(
        const std::string &call_id,
        uint32_t code,
        const ByteRange &reason
    ) = 0;

    virtual void call_connected(
        const std::string &call_id,
        const EndPoint &remote_rtp_end_point
    ) = 0;

    virtual void call_ended(
        const std::string &call_id ,const std::string &cause ,const std::string &reason
    ) = 0;
    virtual void bye_response_status(
        const std::string &call_id,
        uint32_t code
    ) = 0;
    virtual void call_release(const std::string &call_id
    ) = 0;
   virtual void call_disconnected(const std::string &call_id ,const string &cause,const string &text
    ) = 0;
    virtual void call_sms_notification(int type) = 0;
    virtual void call_email_notification(int type) = 0;
    virtual void incoming_refer(const std::string &call_id,
                                const std::string &refer_to) {
        (void)call_id; (void)refer_to;
    }
    virtual void incoming_info(const std::string &call_id,
                               const std::string &body) {
        (void)call_id; (void)body;
    }


};


//
// SIPAgent
//

class SIPAgent : public SharedObject, private SIPSessionCallback {
public :
    typedef boost::intrusive_ptr<SIPAgent> Pointer;

private :
    IOService::Pointer io_service_;
    UDPSocket::Pointer udp_socket_;
    IPAddress local_ip_address_;

    typedef boost::unordered_map<std::string, SIPSession::Pointer> SessionMap;
    SessionMap sessions_;

    SIPAgentCallback *callback_;
    IdAllocator rtp_port_allocator_;

    IPAddress local_ip_address1_;
    std::string authorization_;
public :
    /* SIPGW-EXT: inbound REGISTRAR hook. If set, REGISTER requests are
       handed to this callback (raw message + parsed request); the callback
       fills response_out with a full SIP response to send back to the
       observed source, and REGISTER never creates a SIPSession. */
    typedef boost::function<
        bool (const SIPRequest &request,
              const ByteRange &raw,
              const EndPoint &from_end_point,
              std::string &response_out)
    > RegisterHandler;
    void set_register_handler(const RegisterHandler &h) {
        register_handler_ = h;
    }
    typedef RegisterHandler SubscribeHandler;
    void set_subscribe_handler(const SubscribeHandler &h) {
        subscribe_handler_ = h;
    }
    /* SIPGW-EXT: outbound REGISTER outcome → RegistrationManager */
    typedef boost::function<void(const std::string &call_id,
                                 const std::string &did,
                                 int code)> RegisterOutcomeHandler;
    void set_register_outcome_handler(const RegisterOutcomeHandler &h) {
        register_outcome_handler_ = h;
    }
private :
    RegisterHandler register_handler_;
    SubscribeHandler subscribe_handler_;
    RegisterOutcomeHandler register_outcome_handler_;
    uint32_t Register_CSeq_Value_;
    std::string pivotNumber_;
    Timer::Pointer SIPResponseNotification_Wait_timer_;
    uint32_t SIPTimeoutTimerStatus;

public :
    SIPAgent(
        const IOService::Pointer &io_service,
        const IPAddress &local_ip_address,
        SIPAgentCallback *callback,
	const uint32_t channel_offset,
	const uint32_t capacity,
        const IPAddress &local_ip_address1,
	const string &pivotNumber
    )
        :
        io_service_(io_service),
        udp_socket_(new UDPSocket(io_service_)),
        local_ip_address_(local_ip_address),
        callback_(callback),
	rtp_port_allocator_(10000,(10000+(capacity*2))),
        local_ip_address1_(local_ip_address1),
	pivotNumber_(pivotNumber)
    {
	init_random();	
	authorization_="";
	Register_CSeq_Value_ =50;
	SIPTimeoutTimerStatus=0;
	}

    EndPoint local_end_point() const {
        return EndPoint(local_ip_address_, 5060);
    }


    bool bind(SIPError &error) {
        SystemError error2;
        if (!udp_socket_->open(error2)) {
            error.set_system_error(error2);
            return false;
        }
        if (!udp_socket_->bind(local_end_point(), error2)) {
            error.set_system_error(error2);
            return false;
        }
        begin_receive();
        return true;
    }

    uint32_t Allocate_RTP_Port()
    {
	return rtp_port_allocator_.allocate_id();
    }

    void send_reinvite_request(const std::string &call_id) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end())
	{
           // assert(false);
		std::cout<<"\ninside send_reinvite_request session is ended\n";
		return;
	}
        SIPSession::Pointer session = si->second;
        session->send_reinvite();
    }
 const std::string &Register_request(
        const SIPURI &contact_uri,
        const EndPoint &remote_end_point,
        const SIPURI &remote_uri,
        const SIPURI &local_uri,
        const EndPoint &local_rtp_end_point,
	const string &call_id,
	const string &local_tag,
	const string &header,
	const uint32_t expiresValue

    ) {
        SIPSession::Pointer session = new SIPSession(io_service_, this,0,pivotNumber_);
	std::string auth_value = authorization_;
        std::cout<<"\n !!!!!!!!!!!!! expireValue_value "<<expiresValue<<"\n";
       session->Register_call(
	    contact_uri,
            local_end_point(), remote_end_point,
            remote_uri, local_uri,
            local_rtp_end_point,string_to_bytes(auth_value),call_id,local_tag,header,Register_CSeq_Value_,expiresValue
        );
        sessions_[session->call_id()] = session;
        return session->call_id();
    }

    const std::string &make_call(
        const EndPoint &remote_end_point,
        const SIPURI &remote_uri,
        const SIPURI &local_uri,
        const EndPoint &local_rtp_end_point,
	const SIPURI &contact_uri
    ) {
	uint32_t rtp_port=0;

	if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP)  || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
		rtp_port = Allocate_RTP_Port();
		if(rtp_port == 0)
		{
			std::cout<<"\n inside make_cal rtp port is 0\n";
			//return;
		}
	}
	dialoutcallcount++;
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<"\t Dialout Call Count :"<<dialoutcallcount<<"\t RTP Port:"<<rtp_port<<std::flush;
        SIPSession::Pointer session = new SIPSession(io_service_, this,rtp_port,pivotNumber_);
	if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
                if((local_rtp_end_point.ip_address().to_string() == DIALOUT_RTP_IP) && (local_rtp_end_point.port() == DIALOUT_RTP_PORT))
                {
                    //    std::cout<<"\nDIALOUT_RTP_IP"<<local_rtp_end_point.ip_address().to_string()<<std::flush;
                    //If IP and port is Invalid , do not send any packet to target. Issue leased line the switch broad cast the Invalid IP , port message to all connected ports.
                }
                else
                {
                      //  std::cout<<"\nset_relay_rtp_local_end_point"<<local_rtp_end_point<<std::flush;
                        session->set_relay_rtp_local_end_point(local_rtp_end_point);
                }
		session->set_local_rtp_end_point(EndPoint (local_ip_address_,session->get_rtp_port()));
		session->set_remote_rtp_end_point(EndPoint(local_ip_address1_,session->get_rtp_port()));
		session->Initialize_Local_RTP();
		session->Initialize_Remote_RTP();
		session->make_call(
          	  local_end_point(), remote_end_point,
	            remote_uri, local_uri,
        	    session->get_local_rtp_end_point(),contact_uri
	        );
	}
	else if(SIP_GW_TYPE == SHARING_GW)
	{
	        session->make_call(
        	    local_end_point(), remote_end_point,
	            remote_uri, local_uri,
        	    local_rtp_end_point,contact_uri
	        );
	}
        sessions_[session->call_id()] = session;
        return session->call_id();
    }

    void accept_call(
        const std::string &call_id,
        const EndPoint &local_rtp_end_point
    ) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end())
	{
		std::cout<<"\ninside accept_call call id session is ended\n";
		return;
            //assert(false);
	}
        SIPSession::Pointer session = si->second;
	if(SIP_GW_TYPE == SHARING_GW)
	{
	        session->accept_call(local_rtp_end_point);
	}
	else if((SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP))
	{
		session->set_relay_rtp_local_end_point(local_rtp_end_point); 
		EndPoint local_rtp_end_point_1 = EndPoint(local_ip_address_,session->get_rtp_port());
        	session->accept_call(local_rtp_end_point_1);
	}

    }

    EndPoint remote_rtp_end_point(
        const std::string &call_id
    ) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end())
	{
		std::cout<<"\ninside remote_rtp_end_point call id session is ended\n";
            //assert(false);
	    return 0;
	}
        SIPSession::Pointer session = si->second;
        return session->remote_rtp_end_point();
    }

    void set_local_rtp_end_point(
        const std::string &call_id,
        const EndPoint &local_rtp_end_point
    ) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end())
	{
		std::cout<<"\ninside set_local_rtp_end_point call id session is ended\n";
         //   assert(false);
		return;
	}
        SIPSession::Pointer session = si->second;
	if(SIP_GW_TYPE == SHARING_GW)
	{
        	session->set_local_rtp_end_point(local_rtp_end_point);
	}
	else if((SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP)  || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
		session->set_relay_rtp_local_end_point(local_rtp_end_point);
	}
    }

    EndPoint get_local_rtp_end_point(
        const std::string &call_id,
        const EndPoint &local_rtp_end_point
    ) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end())
	{
		//std::cout<<"\ninside get_local_rtp_end_point call id session is ended\n";
//            assert(false);
		return 0;
	}
        SIPSession::Pointer session = si->second;
        return session->get_local_rtp_end_point();
    }

    void decline_call(const std::string &call_id) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end())
	{
		//std::cout<<"\ninside decline_call call id session is ended\n";
           // assert(false);
	   return;
	}
        SIPSession::Pointer session = si->second;
        session->decline_call();
    }

    void end_call(const std::string &call_id) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end())
	{
		std::cout<<"\ninside end_call call id session is already ended\n";
            //assert(false);
	    return;
	}
        SIPSession::Pointer session = si->second;
        session->end_call(session->get_cseq_value());
    }

    void release_call(const std::string &call_id) 
	{
		SessionMap::iterator si = sessions_.find(call_id);
		if (si == sessions_.end())
	        {
                	std::cout<<"\ninside rlease_call call id session is already released\n";
			return ;
		}
		SIPSession::Pointer session = si->second;
		session->release_call(session->get_cseq_value());
	
	}

    /* SIPGW-EXT: RTP endpoints for WebRTC hairpin bridge (public API) */
    uint32_t rtp_port_for_call(const std::string &call_id) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end()) return 0;
        return si->second->get_rtp_port();
    }
    EndPoint app_inject_rtp_end_point(const std::string &call_id) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end()) return EndPoint();
        // App injects toward the session's remote RTP bind (local_ip_address1_:port)
        return EndPoint(local_ip_address1_, si->second->get_rtp_port());
    }
    EndPoint peer_rtp_end_point(const std::string &call_id) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end()) return EndPoint();
        return si->second->get_local_rtp_end_point();
    }
    void set_rtp_relay(const std::string &call_id, const EndPoint &ep) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end()) return;
        si->second->set_relay_rtp_local_end_point(ep);
    }

    /* SIPGW-PBX: send a pre-built SIP message from the agent's own 5060
       socket. Needed for out-of-dialog requests that never create a
       SIPSession -- OPTIONS keepalives toward registered contacts. Kept
       deliberately narrow: it does not touch session state. */
    void send_raw(const EndPoint &to, const std::string &msg) {
        SharedBuffer::Pointer buffer = new SharedBuffer(msg.size());
        memcpy(buffer->bytes().begin(), msg.data(), msg.size());
        send_packet(to, buffer->bytes(), buffer);
    }

    void set_rtp_tap(RtpTapFn fn) { g_rtp_tap = fn; }

    bool inject_peer_rtp(const std::string &call_id,
                         const SharedBuffer::Pointer &buffer, size_t n) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end()) return false;
        si->second->inject_peer_rtp(buffer, n);
        return true;
    }

    int negotiated_pt(const std::string &call_id) {
        SessionMap::iterator si = sessions_.find(call_id);
        if (si == sessions_.end()) return 8;
        return si->second->negotiated_pt();
    }

private :
    void session_send_packet(
        SIPSession *session,
        const EndPoint &remote_end_point,
        const ByteRange &bytes,
        const SharedObject::Pointer &owner
    ) {
	   // std::cout<<"\n inside session_send_packet  for retrying message : "<<"\n";
        send_packet(remote_end_point, bytes, owner);
    }
    
    void session_proceeding_status(
        SIPSession *session,
        uint32_t code
    ) {
        callback_->proceeding_status(
            session->call_id(), code
        );
    }
    void session_reinvite_status(
        SIPSession *session,
        uint32_t code
    ) {
        callback_->reinvite_response_status(
            session->call_id(), code
        );
    }
    void session_outgoing_status(
        SIPSession *session,
        uint32_t code,
        const ByteRange &reason
    ) {
        callback_->outgoing_call_status(
            session->call_id(), code, reason
        );
    }

    void session_connected(
        SIPSession *session,
        const EndPoint &remote_rtp_end_point
    ) {
        callback_->call_connected(session->call_id(), remote_rtp_end_point);
    }

    void session_ended(SIPSession *session,const string &cause ,const string &text) 
    {
	//boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	//std::cout<<"\n"<<timeLocal<<"\tsession for call ended:"<<session->call_id()<<std::flush;
	 callback_->call_ended(session->call_id(),cause , text);
    }
	void session_disconnected(SIPSession *session ,const string &cause ,const string &text)
	{
		//boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
		//std::cout<<"\n"<<timeLocal<<"\tsession for call disconnected \n"<<session->call_id()<<std::flush;
		callback_->call_disconnected(session->call_id(),cause , text);
	}
    void session_release(SIPSession *session)
	{
		//boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
		//std::cout<<"\n"<<timeLocal<<"\t session for call release\n"<<session->call_id()<<std::flush;
		callback_->call_release(session->call_id());
	}
    void session_bye_response_status(
        SIPSession *session,
        uint32_t code
    ) {
        callback_->bye_response_status(
            session->call_id(), code
        );
    }

    void session_ready_for_removal(SIPSession *session) {
        if (SIP_AGENT_DEBUG) {
            //std::cout << "SESSION READY FOR REMOVAL\n";
        }
        int count=0;
	if ( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
		if(session->get_rtp_port() > 0)
		{
			//std::cout<<"\ndeallocate call id :"<<session->call_id()<<"\t and rtp port "<<session->get_rtp_port()<<std::flush<<"\n";
			rtp_port_allocator_.deallocate_id(session->get_rtp_port());	
		}
	}
        sessions_.erase(session->call_id());
        int portIndex=0;
	for(portIndex=(capacity-1);portIndex > 0;portIndex--)
        {
		if(portnumber[portIndex] == 1)
		{
		//	std::cout<<"\n Port Number"<<portIndex<<"is busy";
			count++;
		}
	} 
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	std::cout<<"\n"<<timeLocal<<" \tUsed Count :"<<count<<"#######\n";
//	std::cout<<"\n ######### Used Count :"<<count<<"#######\n";
    }
    void set_authorization_value(SIPSession *session) 
     {
	if (SIP_AGENT_DEBUG)
	{
		//std::cout<<"\n set_authorization_value \n";
	}
	authorization_ = session->get_authorization_value();
      }
	void set_register_cseq_value(SIPSession *session)
	{
		Register_CSeq_Value_ = session->get_cseq_value();
	}
    /* SIPGW-EXT */
    void notify_register_outcome(SIPSession *session, int code) {
        if (!register_outcome_handler_ || !session) return;
        std::string did = bytes_to_string(session->local_uri().user);
        register_outcome_handler_(session->call_id(), did, code);
    }

    void send_packet(
        const EndPoint &remote_end_point,
        const ByteRange &bytes,
        const SharedObject::Pointer &owner
    ) {
        if (SIP_AGENT_DEBUG) {
            /*std::cout << "SENDING PACKET:\n";
            std::cout << bytes << "\n";*/
        }
        udp_socket_->send(
            remote_end_point,
            bytes, owner,
            boost::bind(
                &SIPAgent::handle_send,
                this, _1
            )
        );
    }

    void handle_send(const SystemError &error) {
        if (error) {
            if (SIP_AGENT_DEBUG) {
                std::cout << "SEND ERROR: " << error.message() << "\n";
            }
            return;
        }
        if (SIP_AGENT_DEBUG) {
            //std::cout << "SEND COMPLETED\n";
        }
    }

    void begin_receive() {
        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
        udp_socket_->receive(
            buffer->bytes(),
            buffer,
            boost::bind(
                &SIPAgent::handle_receive,
                this,
                buffer,
                _1, _2, _3
            )
        );
    }

    void handle_receive(
        const SharedBuffer::Pointer &buffer,
        const SystemError &error,
        const EndPoint &from_end_point,
        size_t bytes_received
    ) {
        ByteRange bytes = buffer->bytes().subrange_to(bytes_received);
        if (SIP_AGENT_DEBUG) {
            /*std::cout << "SIP PACKET RECEIVED. SIZE = " << bytes.size() << '\n';
            std::cout << "SIP DATA:\n";
	   std::cout << bytes << '\n';*/
        }
	//std::cout<<"handle_receive:"<<from_end_point<<"\n";

        dispatch_message(from_end_point, bytes, buffer);
        begin_receive();
    }

    void dispatch_message(
        const EndPoint &from_end_point,
        const ByteRange &bytes,
        const SharedObject::Pointer &owner
    ) {
	/*if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON))
	{
		if(Timeout_AlertNotification_ == ON) 
		{
			std::cout<<"\n Message Received from Target IP Timeout_AlertNotification_ :"<<Timeout_AlertNotification_<<std::flush;
			SendSMSAlert(TIMEOUT_ALERT);
			SendEmailAlert(TIMEOUT_ALERT);
			Timeout_AlertNotification_ = OFF;
		}
	}*/
	CallSIPTimeOutNotificationStopAction();
        if (starts_with(bytes, "SIP/2.0")) {
            SIPResponse response;
            SIPError error;
            if (SIP_AGENT_DEBUG) {
             //   std::cout << "PARSING SIP RESPONSE...\n";
            }
            if (!parse_sip_response(bytes, response, error)) {
                if (SIP_AGENT_DEBUG) {
                    std::cout << "SIP ERROR: " << error.message() << "\n";
                }
                return;
            }
            if (SIP_AGENT_DEBUG) {
                //std::cout << "PARSED SIP RESPONSE\n";
            }

            std::string call_id = bytes_to_string(response.call_id);
            SessionMap::iterator si = sessions_.find(call_id);
            if (si == sessions_.end()) {
                if (SIP_AGENT_DEBUG) {
                   // std::cout << "IGNORED RESPONSE\n";
		/*----------------- Adding send cancel request from 40x and 50x received response code  date at 16Sep2017 ------------------------------------------ */
			if(response.code != 200)
			{
				std::cout<<"inside ignore 40xxx response \n";
	    			SharedBuffer::Pointer buffer = new SharedBuffer(2048);
			  	 BufferWriter buffer_writer(buffer->bytes());
			        SIPWriter sip_writer(buffer_writer.stream());
 /*--- Adding send ack and followed cancel request from 40x and 50x received response code  date at 09Nov2017 ------------------------------------ */
                                std::string dummy_value = "";
                                sip_writer.write_ack_request(
                                      response.tagged_to.uri,response.tagged_from.uri,
                                      response.tagged_to.tag, response.tagged_from.tag,
                                      from_end_point,response.call_id,
                                        response.cseq_value,response.tagged_to.uri,string_to_bytes(dummy_value)
                                         );
                                ByteRange sip_data = buffer_writer.written_bytes();
                                send_packet(from_end_point, sip_data,buffer); 
				return;
			}
			else
			{
				std::cout<<"\ninside else response  code is :"<<response.code<<"\n";
	    			SharedBuffer::Pointer buffer = new SharedBuffer(2048);
			  	 BufferWriter buffer_writer(buffer->bytes());
			        SIPWriter sip_writer(buffer_writer.stream());
                                std::string dummy_value = "";
                                sip_writer.write_ack_request(
                                      response.tagged_to.uri,response.tagged_from.uri,
                                      response.tagged_to.tag, response.tagged_from.tag,
                                      from_end_point,response.call_id,
                                        response.cseq_value,response.tagged_to.uri,string_to_bytes(dummy_value)
                                         );
                                ByteRange sip_data = buffer_writer.written_bytes();
                                send_packet(from_end_point, sip_data,buffer);
				
                		return;

			}
		/* ----------------------------------   Adding send cancel request from 40x and 50x received response code  date at 16Sep2017 -----------------------*/
		}
                return;
            } 
            SIPSession::Pointer session = si->second;
            if (!session->process_response(response, owner, error)) {
                if (SIP_AGENT_DEBUG) {
                    std::cout << "SIP ERROR: " << error.message() << "\n";
                }
                return;
            }
        }
        else {
            SIPRequest request;
            SIPError error;
            if (SIP_AGENT_DEBUG) {
                //std::cout << "PARSING SIP REQUEST...\n";
            }
            if (!parse_sip_request(bytes, request, error)) {
                if (SIP_AGENT_DEBUG) {
                    std::cout << "SIP ERROR: " << error.message() << "\n";
                }
                return;
            }
            if (SIP_AGENT_DEBUG) {
                //std::cout << "PARSED SIP REQUEST\n";
            }
            /* SIPGW-EXT: registrar intercept — handle REGISTER before any
               session lookup; REGISTER is not dialog-creating here. */
            if (register_handler_ && request.method == "REGISTER") {
                std::string resp;
                if (register_handler_(request, bytes, from_end_point, resp)
                    && !resp.empty()) {
                    SharedBuffer::Pointer rb = new SharedBuffer(resp.size());
                    memcpy(rb->bytes().begin(), resp.data(), resp.size());
                    send_packet(from_end_point,
                                rb->bytes().subrange_to(resp.size()), rb);
                }
                return;
            }
            if (subscribe_handler_ && request.method == "SUBSCRIBE") {
                std::string resp;
                if (subscribe_handler_(request, bytes, from_end_point, resp)
                    && !resp.empty()) {
                    SharedBuffer::Pointer rb = new SharedBuffer(resp.size());
                    memcpy(rb->bytes().begin(), resp.data(), resp.size());
                    send_packet(from_end_point,
                                rb->bytes().subrange_to(resp.size()), rb);
                }
                return;
            }
            std::string call_id = bytes_to_string(request.call_id);
	    //std::cout<<"\nReceived Call Id :"<<call_id<<std::flush;
            SessionMap::iterator si = sessions_.find(call_id);
            if (si == sessions_.end()) {
                // NEW INVITE
                if (request.method != "INVITE") {
			 if(request.method == "OPTIONS")
                        {
				 uint8_t local_tag_data[8];
                                ByteRange local_tag_bytes(local_tag_data, sizeof(local_tag_data));
                                random_alpha_numeric(local_tag_bytes);
                              SharedBuffer::Pointer buffer = new SharedBuffer(2048);
                                BufferWriter buffer_writer(buffer->bytes());
                                SIPWriter sip_writer(buffer_writer.stream());
                                sip_writer.write_options_ok_response(
                                    request.tagged_to.uri, request.tagged_from.uri,
                                        local_tag_bytes,request.tagged_from.tag,
                                    request.via_count, request.via,
                                     request.call_id,
                                    request.cseq_value
                                );
                                ByteRange sip_data = buffer_writer.written_bytes();
                                send_packet(from_end_point, sip_data,buffer);
                                return;
				
			}

                    if (SIP_AGENT_DEBUG) {
			
                        std::cout << "\nUNEXPECTED REQUEST: "<< request.method << "\n";
			if(request.method == "BYE")
			{

 			        SharedBuffer::Pointer buffer = new SharedBuffer(2048);
			        BufferWriter buffer_writer(buffer->bytes());
			        SIPWriter sip_writer(buffer_writer.stream());
			        sip_writer.write_bye_ok_response(
			            request.tagged_from.uri, request.tagged_to.uri,
			            request.tagged_from.tag, request.tagged_to.tag,
			            request.via_count, request.via,
			            from_end_point, request.call_id,
			            request.cseq_value
				        );
			        ByteRange sip_data = buffer_writer.written_bytes();
				send_packet(from_end_point, sip_data,buffer);
				return;
			        //send_without_retry(sip_data, buffer);
			        //cancel_retry();
				//send_packet(from_end_point, bytes, owner);
			}
			if(request.method == "CANCEL")
			{
				std::cout<<"\n un expected cancel received \n";
        			SharedBuffer::Pointer buffer = new SharedBuffer(2048);
			        BufferWriter buffer_writer(buffer->bytes());
			        SIPWriter sip_writer(buffer_writer.stream());
			        sip_writer.write_cancel_ok_response(
			            request.tagged_from.uri,request.tagged_to.uri,
			            request.tagged_from.tag, request.tagged_to.tag,
			            request.via_count, request.via,
			            from_end_point,request.call_id,
			            request.cseq_value
        			);
			        ByteRange sip_data = buffer_writer.written_bytes();
			        //send_without_retry(sip_data, buffer);
				send_packet(from_end_point, sip_data,buffer);
				return;
				
			}
			if(request.method == "NOTIFY")
			{
				std::cout<<"\n Notify Message received \n";
        			SharedBuffer::Pointer buffer = new SharedBuffer(2048);
			        BufferWriter buffer_writer(buffer->bytes());
			        SIPWriter sip_writer(buffer_writer.stream());
			        sip_writer.write_notify_ok_response(
			            request.tagged_from.uri,request.tagged_to.uri,
			            request.tagged_from.tag, request.tagged_to.tag,
			            request.via_count, request.via,
			            from_end_point,request.call_id,
			            request.cseq_value
        			);
			        ByteRange sip_data = buffer_writer.written_bytes();
			        //send_without_retry(sip_data, buffer);
				send_packet(from_end_point, sip_data,buffer);
				return;
				
			}
                    }
                    return;
                }
/* if the invite is a repeat one (callid exists) then send the current response(ringing or 200 ok whichever was sent lose). else follow this exists */

/* When incoming received get available channel id; if not available then declined the call - date 16Mar2018*/
		int channel_id = -1;
	        int portIndex=0;
    	boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
	        for(portIndex=(capacity-1);portIndex > 0;portIndex--)
        	{
		
	        //	std::cout << "portIndex =" << portIndex << "\n";
        	        if(portnumber[portIndex]== 0)
                	{
                        	portnumber[portIndex]= 1;
	                        channel_id = portIndex;
        	                break;
                	}
	        }
		if(channel_id == -1)
		{
			std::cout<<"\n"<<timeLocal<<"\t No  channel id available \n";
        		SharedBuffer::Pointer buffer = new SharedBuffer(2048);
		        BufferWriter buffer_writer(buffer->bytes());
		        SIPWriter sip_writer(buffer_writer.stream());
        		sip_writer.write_invite_declined_response(
					request.tagged_from.uri,request.tagged_to.uri,
				        request.tagged_from.tag, request.tagged_to.tag,
            				request.via_count, request.via,
            				request.call_id,request.cseq_value );
		        		ByteRange sip_data = buffer_writer.written_bytes();
			send_packet(from_end_point, sip_data,buffer);
			return;
		}
		uint32_t rtp_port=0;
		if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
		{
			rtp_port = Allocate_RTP_Port();
			if(rtp_port ==0)
			{	
				std::cout<<"\n"<<timeLocal<<"\t inside incoming rtp_port allocation. rtp port value is 0\n";
				portnumber[portIndex]=0;
				return;
			}
		}

		
		incomingcallcount++;
		std::cout<<"\n"<<timeLocal<<"\t Incoming Call Count:"<<incomingcallcount<<"\t channel Id :"<<channel_id<<std::flush;
                SIPSession::Pointer session = new SIPSession(io_service_, this,rtp_port,pivotNumber_);
                bool result = session->incoming_call(
                    local_end_point(), from_end_point,
                    request, owner, error
                );
                if (!result) {
                    if (SIP_AGENT_DEBUG) {
                        std::cout << "\nSIP ERROR: " << error.message() << "\n";
                    }
			if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
			{
				rtp_port_allocator_.deallocate_id(rtp_port);	
			}
	                    portnumber[portIndex]= 0;
        	            return;
                }
		if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP)  )
		{
			session->set_local_rtp_end_point(EndPoint(local_ip_address_,session->get_rtp_port()));
			session->set_remote_rtp_end_point(EndPoint(local_ip_address1_,session->get_rtp_port()));
			session->Initialize_Local_RTP();
			session->Initialize_Remote_RTP();			
		}
                sessions_[call_id] = session;
                callback_->incoming_call(
                    session->call_id(),
                    session->local_uri(),
                    session->remote_uri(),
                    from_end_point,
		    channel_id
                );
            }
            else {
                SIPSession::Pointer session = si->second;
                if (request.method == "REFER") {
                    session->reply_method(request, 202, "Accepted", "REFER");
                    std::string raw((const char *)bytes.begin(),
                                    (const char *)bytes.end());
                    std::string refer_to;
                    size_t p = raw.find("Refer-To:");
                    if (p == std::string::npos) p = raw.find("refer-to:");
                    if (p != std::string::npos) {
                        size_t e = raw.find("\r\n", p);
                        if (e == std::string::npos) e = raw.size();
                        refer_to = raw.substr(p + 9, e - (p + 9));
                        while (!refer_to.empty() && (refer_to[0] == ' ' || refer_to[0] == '\t'))
                            refer_to.erase(0, 1);
                    }
                    std::cout << "\n[SIP] REFER " << session->call_id()
                              << " -> " << refer_to << std::flush;
                    callback_->incoming_refer(session->call_id(), refer_to);
                    return;
                }
                if (request.method == "INFO") {
                    session->reply_method(request, 200, "OK", "INFO");
                    callback_->incoming_info(session->call_id(),
                        std::string((const char *)request.body.begin(),
                                    (const char *)request.body.end()));
                    return;
                }
                if (!session->process_request(request, owner, error)) {
                    if (SIP_AGENT_DEBUG) {
                        std::cout << "\nSIP ERROR: " << error.message() << "\n";
                    }
                    return;
                }
            }
        }
    }
    void SendSMSAlert(int type)
	{
		if(SMS_Alert == ON)
		{
			callback_->call_sms_notification(type);
		}
	}
    void SendEmailAlert(int type)
	{
		if(EMAIL_Alert == ON)
		{
			callback_->call_email_notification(type);
		}
	}
    void CallSIPTimeOutNotificationStartAction()
	{
		std::cout<<"\n CallSIPTimeOutNotificationStartAction SIPTimeoutTimerStatus :" <<SIPTimeoutTimerStatus <<" , SMS_Alert :"<<SMS_Alert<<",EMAIL_Alert : "<<EMAIL_Alert<<", TimeOut_notify : "<<TimeOut_notify<<std::flush;
		if(((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON))
		{
			//std::cout<<"\n SIPTimeoutTimerStatus"<<SIPTimeoutTimerStatus<<std::flush;
			if(SIPTimeoutTimerStatus == OFF)
			{
				Start_SIPResponseTimeout_Notification_Wait_Timer();
				SIPTimeoutTimerStatus = ON;
			}
		}
	}
       void cancel_SIPResponseTimeout_Notification_Wait_Timer()
	{
		std::cout<<"\n cancel_SIPResponseTimeout_Notification_Wait_Timer SIPTimeoutTimerStatus :" <<SIPTimeoutTimerStatus <<std::flush;
		if(SIPResponseNotification_Wait_timer_)
		{
			SIPResponseNotification_Wait_timer_->cancel();
			SIPTimeoutTimerStatus = OFF;
		}
	}
        void Start_SIPResponseTimeout_Notification_Wait_Timer()
	{
		if(!SIPResponseNotification_Wait_timer_)
		{
			std::cout<<"\n Start_SIPResponseTimeout_Notification_Wait_Timer "<<std::flush;
			SIPResponseNotification_Wait_timer_ =  new Timer(io_service_);	
		}
		SIPResponseNotification_Wait_timer_->expires_from_now(Timing::seconds(SIPResponseNotificationWaitTimeInSec));
		SIPResponseNotification_Wait_timer_->wait(boost::bind(&SIPAgent::handle_sip_response_notification_wait_timeout,this));
	}
	void handle_sip_response_notification_wait_timeout()
	{
		if( ((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON) )
		{
			std::cout<<"\n handle_sip_response_notification_wait_timeout " <<std::flush;
			if( (Timeout_AlertNotification_ == OFF) && (SIPTimeoutTimerStatus == ON) )
	                {
        	             std::cout<<"\n SIP Timeout Notification ON :"<<Timeout_AlertNotification_<<std::flush;
                	     SendSMSAlert(TIMEOUT_ALERT);
	                     SendEmailAlert(TIMEOUT_ALERT);
        	             Timeout_AlertNotification_ = ON;
                	}
		}
	}
	void CallSIPTimeOutNotificationStopAction()
	{
		if( ((SMS_Alert == ON) || (EMAIL_Alert == ON)) && (TimeOut_notify == ON) )
		{
			if(SIPTimeoutTimerStatus == ON)
			{
				cancel_SIPResponseTimeout_Notification_Wait_Timer();
				if(Timeout_AlertNotification_ == ON)
				{
					std::cout<<"\n SIP Timeout Notification OFF "<<Timeout_AlertNotification_<<std::flush;
					SendSMSAlert(TIMEOUT_ALERT);
					SendEmailAlert(TIMEOUT_ALERT);
					Timeout_AlertNotification_ = OFF;
				}
			}
		}
	}
};

string int2str(int val)
{
	char buffer[64] = {0};
	int i=62;
	div_t d;
	d.quot = val;
	do{
		d = div(d.quot,10);
		buffer[i] = _int2str_lookup[d.rem];
	}while(--i && d.quot);
	return string((char*)(buffer+i+1));
}
string find_cause(ByteRange str)
{
	uint8_t *ptr = str.begin();
	uint8_t *end = str.end();
	char cause_buf[4] = {'\0'};
	int indx = 0;
	//int len =0;
	//size_t len = str.size();
	//std::cout<<"Length of the Reason"<<len<<"\n";
	ptr = find_byte(ptr,end,'=');
	if(ptr == end)
		return "130";
	ptr++;
	//if(*ptr == ' ')       // From Reliance SIP we receive the  cause code format ----> cause= 17;text="user busy" . It differs from other Service provider.
	//{
	//	ptr++;
	//}
	while((*ptr != ';') && (ptr != end))
	{ 		// Allow the space in the cause code becoz JIO and RELIANCE service provider include the spave in the cause code format in BYE request.
	       if((isdigit(*ptr) == 0) && (*ptr != ' '))  
		{
			return "130";	       
		}
	       else if(*ptr != ' ')
		{
		cause_buf[indx++] = *ptr ;
		}
		ptr++;
	}

	return string((char*) cause_buf);
}	
string find_text(ByteRange str)
{
	uint8_t *ptr = str.begin();
	uint8_t *end = str.end();
	char cause_buf[100] = {'\0'};
	//ByteRange Cause_buf;
	int indx = 0;
	//size_t len = str.size();
        //std::cout<<"Length of the Reason"<<len<<"\n";
	ptr = find_byte(ptr,end,'=');
	if(ptr == end)
		return "No reason";

	ptr = find_byte(ptr+1,end,'=');
	if(ptr == end)
		return "No reason";
	ptr = find_byte(ptr,end,'"');
	ptr++;
	if(ptr == end)
                return "No reason";
	while((*ptr != '"') && (ptr !=end))
	{
		cause_buf[indx++] = *ptr ; 
		ptr++;
	}
//	std::cout<<"disconnect reason text "<<cause_buf<<"\n";
	return string((char*) cause_buf);

}

} // namespace telephony

#endif
