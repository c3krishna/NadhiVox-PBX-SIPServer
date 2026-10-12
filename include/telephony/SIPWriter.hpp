#ifndef __TELEPHONY_SIP_WRITER_HPP
#define __TELEPHONY_SIP_WRITER_HPP

#include <cstring>
#include <cctype>
#include <string>
#include <util/WritableBuffer.hpp>
#include <misc/Helpers.hpp>

#include "telephony/BaseWriter.hpp"
#include "telephony/SIPURI.hpp"
#include "telephony/SDPWriter.hpp"
#define SHARING_GW 	1
#define TATA_SIP	2
#define RELIANCE_SIP	3
#define VODAFONE_SIP	4
#define AIRTEL_SIP 	5
#define BSNL_SIP        6
#define UPDATE_HEALTH_MSG	1
#define INVITE_HEALTH_MSG	2
#define WITH_SDP	0
#define WITHOUT_SDP	1
extern int SIP_GW_TYPE;
extern int UPDATE_OK_RSP_SDP_FLAG;
extern int Default_DTMF_Payload;
extern int DTMF_Payload1;
extern int DTMF_Payload2;
extern int Default_RTP_Payload;
extern std::string SIP_CODEC_PREFS;
extern int Health_chk_min_se_in_sec_;
extern int Health_chk_Session_Expires_duration_in_sec_;
extern int Health_chk_msg_header_;
extern int Send_SDP;

//extern std::string Pivotno ;//= "66976700";
//extern std::string Reg_Domain_ip;
namespace telephony {

using namespace util;


//
// SIPWriter
//

class SIPWriter : public BaseWriter {
public :
    SIPWriter(std::ostream &out)
        : BaseWriter(out)
    {}

    static bool pref_has(const char *name) {
        std::string p = SIP_CODEC_PREFS;
        for (size_t i = 0; i < p.size(); ++i)
            p[i] = (char)tolower((unsigned char)p[i]);
        std::string n(name);
        for (size_t i = 0; i < n.size(); ++i)
            n[i] = (char)tolower((unsigned char)n[i]);
        return p.find(n) != std::string::npos;
    }

    void write_extra_codec_rtpmaps(SDPWriter &sdp) {
        if (pref_has("g722"))
            sdp.begin('a').param("rtpmap:9").param("G722/8000").end();
        if (pref_has("opus"))
            sdp.begin('a').param("rtpmap:111").param("opus/48000/2").end();
    }

    void write_request_line(const char *method, const SIPURI &target_uri) {
        write_string(method);
        write_space();
        target_uri.write_without_display_name(out());
        write_string(" SIP/2.0");
        write_crlf();
    }
    void write_request_line_with_header_string(const char *method, const SIPURI &target_uri,const ByteRange &header_string) {
        write_string(method);
        write_space();
        target_uri.write_without_display_name(out());
	out() << header_string;
        write_string(" SIP/2.0");
        write_crlf();
    }

    void write_response_line(unsigned int response_code, const char *message) {
        write_string("SIP/2.0 ");
        out() << response_code;
        write_space();
        write_string(message);
        write_crlf();
    }

    void write_header_name(const ByteRange &name) {
        out() << name;
        out().write(": ", 2);
    }

    void write_header_name(const char *name) {
        write_header_name(ByteRange(name, std::strlen(name)));
    }

    void write_header(const char *name, const ByteRange &value) {
        write_header_name(name);
        out() << value;
        write_crlf();
    }

    void write_header(
        const char *name,
        const SIPURI &uri,
        const ByteRange &tag
    ) {
        write_header_name(name);
        out() << uri;
        write_string(";tag=");
        write_bytes(tag);
        write_crlf();
    }

    void write_header(const char *name, const SIPURI &uri) {
        write_header_name(name);
        out() << uri;
        write_crlf();
    }

    void write_header(const char *name, const char *value) {
        ByteRange bytes(value, std::strlen(value));
        write_header(name, bytes);
    }

    void write_header(const char *name, unsigned int value) {
        write_header_name(name);
        out() << value;
        write_crlf();
    }

    void write_register_request(
        const SIPURI &header_uri,
        const SIPURI &contact_uri,
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &from_tag,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value,
        const EndPoint &local_rtp_end_point,
        bool auth_flag,
        const ByteRange &authorization_,
        const SIPURI &route_uri,
	const std::string &Pivotno,
	const std::string &Reg_Domain_ip,//,const SIPURI &header_uri1
	uint32_t expires

    ) {
    boost::posix_time::ptime timeLocal = boost::posix_time::second_clock::local_time();
    	std::cout<<"\n" << timeLocal << "\t Register Request \n";
        using namespace misc;
	if(SIP_GW_TYPE == TATA_SIP)
	{
		std::cout<<"\nExpires value is :"<<expires;
	        //std::string expires="3600";
        	write_request_line("REGISTER", header_uri);
	//write_request_line_with_header_string("REGISTER", to_uri,header_byte_string);
	        write_header_name("Via");

        	write_string("SIP/2.0/UDP ");
	        out() << advertise(local_end_point);
        	write_crlf();

	        write_header_name("From");
        	out() << from_uri;
	        write_string(";tag=");
        	write_bytes(from_tag);
	        write_crlf();

        	write_header_name("To");
	        out() << to_uri;
        	write_crlf();

	        write_header_name("CSeq");
        	out() << cseq_value  << " REGISTER";
	        write_crlf();

        	write_header("Call-ID", call_id);

	        write_header_name("Contact");
        	out() << contact_uri;
	        write_crlf();

        	write_header_name("Expires");
	        out() << expires;
        	write_crlf();

	        write_header_name("User-Agent");
        	write_string("QumulusV3 SIPServer");
	        write_crlf();

        	write_header("Max-Forwards", "70");

	        write_header_name("Allow");
        	write_string("INVITE, ACK, CANCEL, OPTIONS, BYE, REFER, NOTIFY, MESSAGE, SUBSCRIBE, INFO, UPDATE, PRACK");
	        write_crlf();
        	if(auth_flag)
	        {
        	        printf("\n auth_flag :%d\n",auth_flag);
                	write_header_name("Authorization");
	                out() << authorization_;
        	        write_crlf();
	        }
        	write_header_name("Route");
	        out() << route_uri;
        	write_crlf();
	
        	write_header("Content-Length", "0");
	        write_crlf();
	}
	else if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
	        using namespace misc;
		std::cout<<"\n header_uri1 "<<header_uri;
	        write_request_line("REGISTER",header_uri);
        	write_header_name("Via");

	        write_string("SIP/2.0/UDP ");
        	out() << advertise(local_end_point);
	        write_crlf();

        	write_header_name("From");
	        //write_string("\"+914438416000\"");
	        out() << Pivotno;
	        out() << from_uri;
        	write_string(";tag=");
	        write_bytes(from_tag);
        	write_crlf();

		write_header_name("To");
//	        write_string("\"+914438416000\"");
	        out() << Pivotno;
	        out() << to_uri;
	        write_crlf();

        	write_header_name("CSeq");
	        out() << cseq_value  << " REGISTER";
        	write_crlf();

	        write_header("Call-ID", call_id);

        	write_header_name("Contact");
	        out() << contact_uri;
        	write_crlf();
	        write_header_name("Expires");
		if(SIP_GW_TYPE == AIRTEL_SIP)
		{
        		std::string airtel_expires="3600";
			std::cout<<"\nExpires value is :"<<airtel_expires;
       		 	out() << airtel_expires;
		}
		else if(SIP_GW_TYPE == BSNL_SIP)
		{
        		std::string airtel_expires="1800";
			std::cout<<"\nExpires value is :"<<airtel_expires;
       		 	out() << airtel_expires;
		}else
		{
			std::cout<<"\nExpires value is :"<<expires;
       		 	out() << expires;
		}
	        write_crlf();

        	write_header_name("User-Agent");
	        write_string("QumulusV3 SIPServer");
        	write_crlf();
	        write_header("Max-Forwards", "70");

        	write_header_name("Allow");
	        write_string("INVITE, ACK, CANCEL, OPTIONS, BYE, REFER, NOTIFY, MESSAGE, SUBSCRIBE, INFO");
        	write_crlf();
	        if(auth_flag)
        	{
	                printf("\n auth_flag :%d\n",auth_flag);
        	        write_header_name("Authorization");
                	out() << authorization_;
	                write_crlf();
        	}
	        write_header_name("Route");
        	//write_string("<sip:bangalore.relianceims.in>");
        	write_string("<sip:");
		out() << Reg_Domain_ip <<">";
	        write_crlf();

        	write_header("Content-Length", "0");
	        write_crlf();
	}
	

    }
    void write_health_check_request(
        const SIPURI &to_uri,
        const ByteRange &to_tag,
        const SIPURI &from_uri,
        const ByteRange &from_tag,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value,
        const EndPoint &local_rtp_end_point,
        const SIPURI &contact_uri,
        const SIPURI &header_uri,
        const ByteRange &header_string
	)
	{
		if(SIP_GW_TYPE == SHARING_GW)
		{
       	        	write_request_line("UPDATE", to_uri);
	                write_header_name("Via");
	
        	        write_string("SIP/2.0/UDP ");
	                out() << advertise(local_end_point);
        	        write_crlf();

                	write_header("Max-Forwards", "70");
	                write_header("To", to_uri,to_tag);
        	        write_header("From", from_uri, from_tag);
                	write_header("Contact", from_uri);
	                write_header("Call-ID", call_id);

        	        write_header_name("CSeq");
	                out() << cseq_value << " UPDATE";
	                write_crlf();
			write_header_name("Session-Expires");
			out() << Health_chk_Session_Expires_duration_in_sec_;
			write_crlf();


        	        write_header("Content-Type", "application/sdp");
                	write_header("Content-Length", "0");
	                write_crlf();


		}
		else if(SIP_GW_TYPE == TATA_SIP)
		{
       	        	write_request_line("UPDATE", to_uri);
        		write_header_name("Via");
		        write_string("SIP/2.0/UDP ");
        		out() << advertise(local_end_point);
	        	write_string(";branch=z9hG4bK");
	        	write_bytes(from_tag);
		        write_string("dsnlq100");
        		write_crlf();
		        write_header("From", from_uri, from_tag);
        		write_header("To", to_uri,to_tag);
	        	write_header("Contact", contact_uri);
	        	write_header("Call-ID", call_id);
		        write_header_name("CSeq");
                	out() << cseq_value << " UPDATE";
		        write_crlf();
        		write_header_name("User-Agent");
		        write_string("QumulusV3 SIPServer");
		        write_crlf();
        		write_header("Max-Forwards", "70");
			write_header_name("Session-Expires");
			out() << Health_chk_Session_Expires_duration_in_sec_;
			write_crlf();



		        write_header_name("Allow");
        		write_string("INVITE,ACK,CANCEL,BYE,NOTIFY,REFER,OPTIONS,INFO,SUBSCRIBE,UPDATE,PRACK,MESSAGE");
	        	write_crlf();
	                write_header("Content-Type", "application/sdp");
        	        write_header("Content-Length", "0");
	                write_crlf();
        	}
	        else if(SIP_GW_TYPE == VODAFONE_SIP)
        	{
       	        	write_request_line("UPDATE", to_uri);
	        	write_header_name("Via");
	        	write_string("SIP/2.0/UDP ");
		        out() << advertise(local_end_point);
        		write_string(";branch=z9hG4bK");
		        write_bytes(from_tag);
        		write_string("dsnlq100");
	        	write_crlf();
	        	write_header("From", from_uri, from_tag);
		        write_header("To", to_uri,to_tag);
	        	write_header("Contact", contact_uri);
		        write_header("Call-ID", call_id);
	        	write_header_name("CSeq");
                        out() << cseq_value << " UPDATE";

        		write_crlf();
			write_header_name("User-Agent");
        		write_string("QumulusV3 SIPServer");
	        	write_crlf();
	        	write_header("Max-Forwards", "70");
			write_header_name("Session-Expires");
			out() << Health_chk_Session_Expires_duration_in_sec_;
			write_crlf();

			write_header_name("Allow");
			write_string("INVITE,ACK,OPTIONS,BYE,CANCEL,REGISTER,INFO,PRACK,SUBSCRIBE,NOTIFY,UPDATE,MESSAGE,REFER");
			write_crlf();
	        	write_header("Content-Type", "application/sdp");
	        	write_header("Content-Length", "0");
		        write_crlf();
		}
		else if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
		{
	        	write_request_line_with_header_string("UPDATE", header_uri,header_string);

                	write_header_name("Via");

	                write_string("SIP/2.0/UDP ");
        	        out() << advertise(local_end_point);
                	write_crlf();

	                write_header("Max-Forwards", "70");
        	        write_header("To", to_uri,to_tag);
                	write_header("From", from_uri, from_tag);
	                write_header("Contact", from_uri);
        	        write_header("Call-ID", call_id);

                	write_header_name("CSeq");
                        out() << cseq_value << " UPDATE";
        	        write_crlf();

                	write_header("Content-Type", "application/sdp");
			write_header_name("Session-Expires");
			out() << Health_chk_Session_Expires_duration_in_sec_;
			write_crlf();

	                write_header_name("Allow");
        	        write_string("INVITE, ACK, CANCEL, OPTIONS, BYE, REFER, NOTIFY, MESSAGE, SUBSCRIBE, INFO");
                	write_crlf();
	                write_header("Content-Length", "0");
                	write_crlf();

		}

	}



    void write_invite_request(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &from_tag,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value,
        const EndPoint &local_rtp_end_point,
        const SIPURI &contact_uri,
	const std::string &prefered_identity
    ) {
        using namespace misc;
        WritableBuffer<512> sdp_buffer;
        SDPWriter sdp(sdp_buffer.stream());
        sdp.begin('v').param("0").end();
        sdp.begin('o').param("DSNL")
            //.param(ntp_timestamp()).param(ntp_timestamp())
            .param(cseq_value).param(cseq_value)
            .param("IN").param("IP4")
            .param(local_end_point.ip_address()).end();

	if(SIP_GW_TYPE == SHARING_GW)
	{
	        sdp.begin('s').param("PhoneCall").end();
        	sdp.begin('c').param("IN").param("IP4")
	            .param(local_rtp_end_point.ip_address()).end();
        	sdp.begin('t').param("0").param("0").end();
	        sdp.begin('m').param("audio")
        	    .param(local_rtp_end_point.port())
	            .param("RTP/AVP").param(Default_RTP_Payload);
                if (pref_has("g722")) sdp.param("9");
                sdp.param(Default_DTMF_Payload).end();
        	sdp.begin('a').param("rtpmap:").param_without_space(Default_RTP_Payload).param("PCMA/8000").end();
	        sdp.begin('a').param("rtpmap:").param_without_space(Default_DTMF_Payload).param("telephone-event/8000").end();
                write_extra_codec_rtpmaps(sdp);
        	sdp.begin('a').param("ptime:20").end();
	        sdp.begin('a').param("fmtp:").param_without_space(Default_DTMF_Payload).param(" 0-15").end();
       	   //sdp.begin('a').param("sendrecv").end();
   //    sdp.begin('a').param("direction:both").end();
       /*     .param("RTP/AVP").param("8").param("96").end();
        sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
        sdp.begin('a').param("rtpmap:96").param("telephone-event/8000").end();
        sdp.begin('a').param("rtpmap:0").param("PCMU/8000").end();
        sdp.begin('a').param("rtpmap:18").param("G729/8000").end();
       // sdp.begin('a').param("fmtp:101 0-11").end();
       // sdp.begin('a').param("ptime:20").end();  */
        	ByteRange sdp_bytes = sdp_buffer.written_bytes();

	        write_request_line("INVITE", to_uri);
        	write_header_name("Via");

	        write_string("SIP/2.0/UDP ");
	        out() << advertise(local_end_point);
        	write_crlf();

	        write_header("Max-Forwards", "70");
        	write_header("To", to_uri);
	        write_header("From", from_uri, from_tag);
        	write_header("Contact", from_uri);
	        write_header("Call-ID", call_id);

	        write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
	        write_crlf();

		write_header_name("Min-SE");
		out() << Health_chk_min_se_in_sec_;
		write_crlf();
		
		write_header_name("Session-Expires");
		out() << Health_chk_Session_Expires_duration_in_sec_;
		write_crlf();

        	write_header("Content-Type", "application/sdp");
	        write_header("Content-Length", sdp_bytes.size());
        	write_crlf();
        	write_bytes(sdp_bytes);
	}
	else if(SIP_GW_TYPE == TATA_SIP)
	{
	        sdp.begin('s').param("phone-call").end();
	        sdp.begin('c').param("IN").param("IP4")
        	    .param(local_rtp_end_point.ip_address()).end();
	        sdp.begin('t').param("0").param("0").end();
        	sdp.begin('m').param("audio")
	            .param(local_rtp_end_point.port())
		    .param("RTP/AVP").param("8").param("0").param("97").param("101").end();
		sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
		sdp.begin('a').param("rtpmap:0").param("PCMU/8000").end();
		 sdp.begin('a').param("fmtp:97 0-15").end();
	        sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
	        sdp.begin('a').param("ptime:20").end();
	        sdp.begin('a').param("fmtp:101 0-15").end();
        	sdp.begin('a').param("sendrecv").end();
	        ByteRange sdp_bytes = sdp_buffer.written_bytes();
	        write_request_line("INVITE", to_uri);
        	write_header_name("Via");
	        write_string("SIP/2.0/UDP ");
        	out() << advertise(local_end_point);
	        write_string(";branch=z9hG4bK");
        	write_bytes(from_tag);
	        write_string("dsnlq100");
        	write_crlf();
	        write_header("From", from_uri, from_tag);
        	write_header("To", to_uri);
	        write_header("Contact", contact_uri);
        	write_header("Call-ID", call_id);
	        write_header_name("CSeq");
        	out() << cseq_value << " INVITE";
	        write_crlf();
        	write_header_name("User-Agent");
	        write_string("QumulusV3 SIPServer");
	        write_crlf();
        	write_header("Max-Forwards", "70");


		write_header_name("Min-SE");
		out() << Health_chk_min_se_in_sec_;
		write_crlf();
		
		write_header_name("Session-Expires");
		out() << Health_chk_Session_Expires_duration_in_sec_;
		write_crlf();


	        write_header_name("Allow");
        	write_string("INVITE,ACK,CANCEL,BYE,NOTIFY,REFER,OPTIONS,INFO,SUBSCRIBE,UPDATE,PRACK,MESSAGE");
	        write_crlf();
        	write_header("Content-Type", "application/sdp");
	        write_header("Content-Length", sdp_bytes.size());
	        write_header("P-Preferred-Identity",string_to_bytes(prefered_identity));
		write_crlf();
        	write_bytes(sdp_bytes);
	}
	else if(SIP_GW_TYPE == VODAFONE_SIP)
	{
		sdp.begin('s').param("Sip Call").end();
		sdp.begin('c').param("IN").param("IP4")
		            .param(local_rtp_end_point.ip_address()).end();
	        sdp.begin('t').param("0").param("0").end();
        	/*sdp.begin('m').param("audio")
	            .param(local_rtp_end_point.port())
	     	    .param("RTP/AVP").param("8").param("101").end();
	        sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
        	sdp.begin('a').param("rtpmap:97").param("telephone-event/8000").end();
		sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
	        sdp.begin('a').param("fmtp:97 0-15").end();
        	sdp.begin('a').param("fmtp:101 0-15").end();*/

		sdp.begin('m').param("audio")
                    .param(local_rtp_end_point.port())
                    .param("RTP/AVP").param(Default_RTP_Payload).param(Default_DTMF_Payload).end();
                sdp.begin('a').param("rtpmap:").param_without_space(Default_RTP_Payload).param("PCMA/8000").end();
                sdp.begin('a').param("rtpmap:").param_without_space(DTMF_Payload1).param("telephone-event/8000").end();
                sdp.begin('a').param("rtpmap:").param_without_space(DTMF_Payload2).param("telephone-event/8000").end();
                sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload1).param("0-15").end();
                sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload2).param("0-15").end();

	        sdp.begin('a').param("ptime:20").end();
        	ByteRange sdp_bytes = sdp_buffer.written_bytes();
		write_request_line("INVITE", to_uri);
	        write_header_name("Via");
        	write_string("SIP/2.0/UDP ");
	        out() << advertise(local_end_point);
        	write_string(";branch=z9hG4bK");
	        write_bytes(from_tag);
        	write_string("dsnlq100");
	        write_crlf();
        	write_header("From", from_uri, from_tag);
	        write_header("To", to_uri);
        	write_header("Contact", contact_uri);
	        write_header("Call-ID", call_id);
        	write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
        	write_crlf();
		write_header_name("User-Agent");
        	write_string("QumulusV3 SIPServer");
	        write_crlf();
        	write_header("Max-Forwards", "70");

		write_header_name("Min-SE");
		out() << Health_chk_min_se_in_sec_;
		write_crlf();
		
		write_header_name("Session-Expires");
		out() << Health_chk_Session_Expires_duration_in_sec_;
		write_crlf();

		write_header_name("Allow");
		write_string("INVITE,ACK,OPTIONS,BYE,CANCEL,REGISTER,INFO,PRACK,SUBSCRIBE,NOTIFY,UPDATE,MESSAGE,REFER");
		write_crlf();
	        write_header("Content-Type", "application/sdp");
        	write_header("Content-Length", sdp_bytes.size());
	        write_crlf();
        	write_bytes(sdp_bytes);
	}
	else if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
		sdp.begin('s').param("PhoneCall").end();
		sdp.begin('c').param("IN").param("IP4")
	            .param(local_rtp_end_point.ip_address()).end();
        	sdp.begin('t').param("0").param("0").end();
	        sdp.begin('m').param("audio")
        	    .param(local_rtp_end_point.port())
	        /*    .param("RTP/AVP").param("8").param("101").end();
        	sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
	        sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
        	sdp.begin('a').param("ptime:20").end();
	        sdp.begin('a').param("fmtp:101 0-15").end();*/
		     .param("RTP/AVP").param(Default_RTP_Payload);
                if (pref_has("g722")) sdp.param("9");
                sdp.param(Default_DTMF_Payload).end();
		sdp.begin('a').param("rtpmap:").param_without_space(Default_RTP_Payload).param("PCMA/8000").end();
                sdp.begin('a').param("rtpmap:").param_without_space(Default_DTMF_Payload).param("telephone-event/8000").end();
                write_extra_codec_rtpmaps(sdp);
                sdp.begin('a').param("ptime:20").end();
                sdp.begin('a').param("fmtp:").param_without_space(Default_DTMF_Payload).param("0-15").end();


	       ByteRange sdp_bytes = sdp_buffer.written_bytes();

	        write_request_line("INVITE", to_uri);
        	write_header_name("Via");

	        write_string("SIP/2.0/UDP ");
        	out() << advertise(local_end_point);
		write_string(";branch=z9hG4bK");
	        write_bytes(from_tag);
        	write_string("dsnlq100");
	        write_crlf();

        	write_header("Max-Forwards", "70");
	        write_header("To", to_uri);
        	write_header("From", from_uri, from_tag);
	        write_header("Contact", contact_uri);
        	write_header("Call-ID", call_id);

	        write_header_name("CSeq");
        	out() << cseq_value << " INVITE";
	        write_crlf();

        	write_header("Content-Type", "application/sdp");

		write_header_name("Min-SE");
		out() << Health_chk_min_se_in_sec_;
		write_crlf();
		
		write_header_name("Session-Expires");
		out() << Health_chk_Session_Expires_duration_in_sec_;
		write_crlf();

	        write_header_name("Allow");
        	write_string("INVITE, ACK, CANCEL, OPTIONS, BYE, REFER, NOTIFY, MESSAGE, SUBSCRIBE, INFO");
	        write_crlf();
        	write_header("Content-Length", sdp_bytes.size());
	        write_header("P-Preferred-Identity",from_uri);
        	write_crlf();
		write_bytes(sdp_bytes);

	}

    }

    void write_reinvite_request(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value,
        const EndPoint &local_rtp_end_point,
        const SIPURI &header_uri,
        const ByteRange &header_string
    ) {
        using namespace misc;
        WritableBuffer<512> sdp_buffer;
        SDPWriter sdp(sdp_buffer.stream());
        sdp.begin('v').param("0").end();
        sdp.begin('o').param("DSNL")
            .param(cseq_value).param(cseq_value)
            .param("IN").param("IP4")
            .param(local_end_point.ip_address()).end();
	if(SIP_GW_TYPE == SHARING_GW)
	{
	        sdp.begin('s').param("PhoneCall").end();
	        sdp.begin('c').param("IN").param("IP4")
        	    .param(local_rtp_end_point.ip_address()).end();
	        sdp.begin('t').param("0").param("0").end();
        	sdp.begin('m').param("audio")
	            .param(local_rtp_end_point.port())
        /*	    .param("RTP/AVP").param("8").param("101").end();
	        sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
        	sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
	        sdp.begin('a').param("ptime:20").end();
        	sdp.begin('a').param("fmtp:101 0-15").end();*/
		 .param("RTP/AVP").param(Default_RTP_Payload).param(Default_DTMF_Payload).end();
		sdp.begin('a').param("rtpmap:").param_without_space(Default_RTP_Payload).param("PCMA/8000").end();
		sdp.begin('a').param("rtpmap:").param_without_space(Default_DTMF_Payload).param("telephone-event/8000").end();
		sdp.begin('a').param("ptime:20").end();
		sdp.begin('a').param("fmtp:").param_without_space(Default_DTMF_Payload).param("0-15").end();
	        ByteRange sdp_bytes = sdp_buffer.written_bytes();

        	write_request_line("INVITE", to_uri);
	        write_header_name("Via");

        	write_string("SIP/2.0/UDP ");
	        out() << advertise(local_end_point);
        	write_crlf();

	        write_header("Max-Forwards", "70");
        	write_header("To", to_uri, to_tag);
	        write_header("From", from_uri, from_tag);
        	write_header("Contact", from_uri);
	        write_header("Call-ID", call_id);

        	write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
        	write_crlf();
		
		write_header_name("Min-SE");
		out() << Health_chk_min_se_in_sec_;
		write_crlf();
		
		write_header_name("Session-Expires");
		out() << Health_chk_Session_Expires_duration_in_sec_;
		write_crlf();

	        write_header("Content-Type", "application/sdp");
        	write_header("Content-Length", sdp_bytes.size());
	        write_crlf();
        	write_bytes(sdp_bytes);	
	}
	else if(SIP_GW_TYPE == TATA_SIP)
	{
	       sdp.begin('s').param("phone-call").end();
        	sdp.begin('c').param("IN").param("IP4")
	            .param(local_rtp_end_point.ip_address()).end();
        	sdp.begin('t').param("0").param("0").end();
	        sdp.begin('m').param("audio")
        	    .param(local_rtp_end_point.port())
	              .param("RTP/AVP").param("8").param("101").end();
        	sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
	        sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
        	sdp.begin('a').param("ptime:20").end();
	        sdp.begin('a').param("fmtp:101 0-15").end();
        	ByteRange sdp_bytes = sdp_buffer.written_bytes();
		write_request_line("INVITE", to_uri);
		// write_request_line("INVITE", header_invite);
	       write_header_name("Via");
	       write_string("SIP/2.0/UDP ");
               out() << advertise(local_end_point);
	       //write_string("10.0.53.50:5060;branch=z9hG4bK");
		write_string(";branch=z9hG4bK");
	        write_bytes(from_tag);
        	write_string("dsnlq100");
		//write_string("dsnlq100;rport");
		        write_crlf();
	        write_header("From", from_uri, from_tag);
        	write_header("To", to_uri, to_tag);
        	write_header("Contact", from_uri);
	        write_header("Call-ID", call_id);
        	write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
        	write_crlf();
	        write_header_name("User-Agent");
	       	write_string("QumulusV3 SIPServer");
        	write_crlf();
	        write_header("Max-Forwards", "70");


		write_header_name("Min-SE");
		out() << Health_chk_min_se_in_sec_;
		write_crlf();
		
		write_header_name("Session-Expires");
		out() << Health_chk_Session_Expires_duration_in_sec_;
		write_crlf();

        	write_header_name("Allow");
	        write_string("INVITE,ACK,CANCEL,BYE,NOTIFY,REFER,OPTIONS,INFO,SUBSCRIBE,UPDATE,PRACK,MESSAGE");
        	write_crlf();
	        write_header("Content-Type", "application/sdp");
        	write_header("Content-Length", sdp_bytes.size());
	        write_header("P-Preferred-Identity",from_uri);
        	write_crlf();
        	write_bytes(sdp_bytes);	
	}
	else if(SIP_GW_TYPE == VODAFONE_SIP)
	{
		sdp.begin('s').param("Sip Call").end();
	        sdp.begin('c').param("IN").param("IP4")
        	    .param(local_rtp_end_point.ip_address()).end();
	        sdp.begin('t').param("0").param("0").end();
        	sdp.begin('m').param("audio")
	            .param(local_rtp_end_point.port())
        	/*      .param("RTP/AVP").param("8").param("97").end();
	        sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
        	sdp.begin('a').param("rtpmap:97").param("telephone-event/8000").end(); 
	        sdp.begin('a').param("fmtp:97 0-15").end();*/
		.param("RTP/AVP").param(Default_RTP_Payload).param(DTMF_Payload1).end();
		 sdp.begin('a').param("rtpmap:").param_without_space(Default_RTP_Payload).param("PCMA/8000").end();
		 sdp.begin('a').param("rtpmap:").param_without_space(DTMF_Payload1).param("telephone-event/8000").end();
		 sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload1).param("0-15").end();

        	sdp.begin('a').param("ptime:20").end();
	        ByteRange sdp_bytes = sdp_buffer.written_bytes();

        	write_request_line("INVITE", to_uri);
		write_header_name("Via");
	        write_string("SIP/2.0/UDP ");
        	out() << advertise(local_end_point);
		write_string(";branch=z9hG4bK");
	        write_bytes(from_tag);
        	write_string("dsnlq100");
		write_crlf();
	        write_header("From", from_uri, from_tag);
        	write_header("To", to_uri, to_tag);
        	write_header("Contact", from_uri);
	        write_header("Call-ID", call_id);
        	write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
        	write_crlf();
		write_header_name("User-Agent");
        	write_string("QumulusV3 SIPServer");
	        write_crlf();
        	write_header("Max-Forwards", "70");

		write_header_name("Min-SE");
		out() << Health_chk_min_se_in_sec_;
		write_crlf();
		
		write_header_name("Session-Expires");
		out() << Health_chk_Session_Expires_duration_in_sec_;
		write_crlf();


		write_header_name("Allow");
		write_string("INVITE,ACK,OPTIONS,BYE,CANCEL,REGISTER,INFO,PRACK,SUBSCRIBE,NOTIFY,UPDATE,MESSAGE,REFER");
		 write_crlf();
        	write_header("Content-Type", "application/sdp");
	        write_header("Content-Length", sdp_bytes.size());
        	write_crlf();
	        write_bytes(sdp_bytes);
	}
	else if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
	        sdp.begin('s').param("PhoneCall").end();
        	sdp.begin('c').param("IN").param("IP4")
	            .param(local_rtp_end_point.ip_address()).end();
        	sdp.begin('t').param("0").param("0").end();
	        sdp.begin('m').param("audio")
        	    .param(local_rtp_end_point.port())
	        /*    .param("RTP/AVP").param("8").param("101").end();
        	sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
	        sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
        	sdp.begin('a').param("ptime:20").end();
	        sdp.begin('a').param("fmtp:101 0-15").end();*/

			.param("RTP/AVP").param(Default_RTP_Payload).param(Default_DTMF_Payload).end();
		sdp.begin('a').param("rtpmap:").param_without_space(Default_RTP_Payload).param("PCMA/8000").end();
		sdp.begin('a').param("rtpmap:").param_without_space(Default_DTMF_Payload).param("telephone-event/8000").end();
		sdp.begin('a').param("ptime:20").end();
		sdp.begin('a').param("fmtp:").param_without_space(Default_DTMF_Payload).param("0-15").end();

        	ByteRange sdp_bytes = sdp_buffer.written_bytes();

	        write_request_line_with_header_string("INVITE", header_uri,header_string);
        	write_header_name("Via");


	        write_string("SIP/2.0/UDP ");
        	out() << advertise(local_end_point);
		write_string(";branch=z9hG4bK");
	        write_bytes(from_tag);
        	write_string("dsnlq100");
	        write_crlf();

        	write_header("Max-Forwards", "70");
	        write_header("To", to_uri, to_tag);
        	write_header("From", from_uri, from_tag);
	        write_header("Contact", from_uri);
        	write_header("Call-ID", call_id);
		
		write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
        	write_crlf();

		write_header_name("Min-SE");
		out() << Health_chk_min_se_in_sec_;
		write_crlf();
		
		write_header_name("Session-Expires");
		out() << Health_chk_Session_Expires_duration_in_sec_;
		write_crlf();


	        write_header("Content-Type", "application/sdp");
        	write_header("Content-Length", sdp_bytes.size());
	        write_crlf();

        	write_bytes(sdp_bytes);
	}
    }

    void write_invite_ringing_response(
	const SIPURI &contact_uri,
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
        const ByteRange &call_id,
        uint32_t cseq_value,
        const EndPoint &local_end_point
    ) {
        using namespace misc;

        write_response_line(180, "Ringing");

        for (uint32_t i = 0; i < via_count; ++i)
            write_header("Via", via[i]);
	if( (SIP_GW_TYPE == SHARING_GW) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
        	write_header("Max-Forwards", "70");
	}
        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        // RFC 3261: Contact is the dialog URI of this UAS, never To/From.
        write_header("Contact", contact_uri);
        write_header("Call-ID", call_id);

        write_header_name("CSeq");
        out() << cseq_value << " INVITE";
        write_crlf();
	if((SIP_GW_TYPE == SHARING_GW) || (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{	
	        write_header("Content-Length", "0");
        	write_crlf();
	}
	else if(SIP_GW_TYPE == VODAFONE_SIP && Send_SDP == WITH_SDP)
	{
        	int x = rand() % 40000 + 15000;
	       	WritableBuffer<1024> sdp_buffer;
	        SDPWriter sdp(sdp_buffer.stream());
	 	sdp.begin('v').param("0").end();
        	sdp.begin('o').param("DSNL")
		        .param(cseq_value).param(cseq_value)
	                .param("IN").param("IP4")
		        .param(local_end_point.ip_address()).end();
	        sdp.begin('s').param("Sip Call").end();
       		sdp.begin('c').param("IN").param("IP4")
		            .param(local_end_point.ip_address()).end();
	        sdp.begin('t').param("0").param("0").end();
        	sdp.begin('m').param("audio")
		          .param(x)/* this is incoming call rtp port */
			/*	.param("RTP/AVP").param("8").param("97").param("101").end();
        		sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
	        	sdp.begin('a').param("rtpmap:97").param("telephone-event/8000").end();
	        	sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
		        sdp.begin('a').param("fmtp:97 0-15").end();
        		sdp.begin('a').param("fmtp:101 0-15").end();*/
			.param("RTP/AVP").param(Default_RTP_Payload).param(DTMF_Payload1).param(DTMF_Payload2).end();
		sdp.begin('a').param("rtpmap:").param_without_space(Default_RTP_Payload).param("PCMA/8000").end();
               	sdp.begin('a').param("rtpmap:").param_without_space(DTMF_Payload1).param("telephone-event/8000").end();
                sdp.begin('a').param("rtpmap:").param_without_space(DTMF_Payload2).param("telephone-event/8000").end();
       	        sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload1).param(" 0-15").end();
                sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload2).param(" 0-15").end();
		sdp.begin('a').param("ptime:20").end();
        	ByteRange sdp_bytes = sdp_buffer.written_bytes();
	       	
		write_header("Content-Type", "application/sdp");
	        write_header("Content-Length", sdp_bytes.size());
		write_crlf();
        	write_bytes(sdp_bytes);
	}
    }

    void write_invite_declined_response(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
        const ByteRange &call_id,
        uint32_t cseq_value
    ) {
        using namespace misc;
        
        write_response_line(603, "Declined");

        for (uint32_t i = 0; i < via_count; ++i)
            write_header("Via", via[i]);

        write_header("Max-Forwards", "70");
        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        write_header("Contact", from_uri);
        write_header("Call-ID", call_id);

        write_header_name("CSeq");
        out() << cseq_value << " INVITE";
        write_crlf();

        write_header("Content-Length", "0");
        write_crlf();
    }

    void write_invite_ok_response(
	const SIPURI &contact_uri,
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value,
        const EndPoint &local_rtp_end_point,
        int answer_pt = -1
    ) {
        using namespace misc;
        int pt = (answer_pt == 0 || answer_pt == 8 || answer_pt == 9)
               ? answer_pt : Default_RTP_Payload;
        const char *codec_name = (pt == 0) ? "PCMU/8000"
                               : (pt == 9) ? "G722/8000"
                               : "PCMA/8000";

        WritableBuffer<512> sdp_buffer;
        SDPWriter sdp(sdp_buffer.stream());
        sdp.begin('v').param("0").end();
        sdp.begin('o').param("DSNL")
            .param(cseq_value).param(cseq_value)
            .param("IN").param("IP4")
            .param(local_end_point.ip_address()).end();
	if(SIP_GW_TYPE == SHARING_GW)
	{
	        sdp.begin('s').param("PhoneCall").end();
        	sdp.begin('c').param("IN").param("IP4")
	            .param(local_rtp_end_point.ip_address()).end();
        	sdp.begin('t').param("0").param("0").end();
	        sdp.begin('m').param("audio")
        	    .param(local_rtp_end_point.port())
	            .param("RTP/AVP").param(pt).param(Default_DTMF_Payload).end();
        	sdp.begin('a').param("rtpmap:").param_without_space(pt).param(codec_name).end();
	        sdp.begin('a').param("rtpmap:").param_without_space(Default_DTMF_Payload).param("telephone-event/8000").end();
        	sdp.begin('a').param("ptime:20").end();

	        ByteRange sdp_bytes = sdp_buffer.written_bytes();

        	write_response_line(200, "OK");

	        for (uint32_t i = 0; i < via_count; ++i)
        	    write_header("Via", via[i]);

	        write_header("Max-Forwards", "70");
        	write_header("To", to_uri, to_tag);
	        write_header("From", from_uri, from_tag);
        	write_header("Contact", contact_uri);
	        write_header("Call-ID", call_id);

        	write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
        	write_crlf();

	        write_header("Content-Type", "application/sdp");
        	write_header("Content-Length", sdp_bytes.size());
	        write_crlf();
       		write_bytes(sdp_bytes);
	}
	else if(SIP_GW_TYPE == TATA_SIP)
	{
	        sdp.begin('s').param("SipCall").end();
	        sdp.begin('c').param("IN").param("IP4")
        	    .param(local_rtp_end_point.ip_address()).end();
	        sdp.begin('t').param("0").param("0").end();
        	sdp.begin('m').param("audio")
	            .param(local_rtp_end_point.port())
        	    .param("RTP/AVP").param(pt).param("101").end();
	        sdp.begin('a').param("rtpmap:").param_without_space(pt).param(codec_name).end();
        	sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
	        sdp.begin('a').param("fmtp:101 0-15").end();
        	sdp.begin('a').param("ptime:20").end();

	        ByteRange sdp_bytes = sdp_buffer.written_bytes();

        	write_response_line(200, "OK");

	        for (uint32_t i = 0; i < via_count; ++i)
        	    write_header("Via", via[i]);

		//write_header("Max-Forwards", "70");
		        write_header("To", to_uri, to_tag);
	        write_header("From", from_uri, from_tag);
        	write_header("Contact", contact_uri);
	        write_header("Call-ID", call_id);

        	write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
        	write_crlf();

	        write_header("Content-Type", "application/sdp");
        	write_header("Content-Length", sdp_bytes.size());
	        write_crlf();
       		write_bytes(sdp_bytes);
	}
	else if(SIP_GW_TYPE == VODAFONE_SIP)
	{
		sdp.begin('s').param("SipCall").end();
	        sdp.begin('c').param("IN").param("IP4")
        	    .param(local_rtp_end_point.ip_address()).end();
	        sdp.begin('t').param("0").param("0").end();
	        sdp.begin('m').param("audio")
        	    .param(local_rtp_end_point.port())
	          /*  .param("RTP/AVP").param("8").param("97").param("101").end();
        	sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
	        sdp.begin('a').param("rtpmap:97").param("telephone-event/8000").end();
        	sdp.begin('a').param("fmtp:97 0-15").end();
	        sdp.begin('a').param("fmtp:101 0-15").end();*/
			.param("RTP/AVP").param(pt).param(DTMF_Payload1).param(DTMF_Payload2).end();
		 sdp.begin('a').param("rtpmap:").param_without_space(pt).param(codec_name).end();
                sdp.begin('a').param("rtpmap:").param_without_space(DTMF_Payload1).param("telephone-event/8000").end();
                sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload1).param("0-15").end();
                sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload2).param("0-15").end();
        	sdp.begin('a').param("ptime:20").end();

	        ByteRange sdp_bytes = sdp_buffer.written_bytes();

        	write_response_line(200, "OK");

	        for (uint32_t i = 0; i < via_count; ++i)
        	    write_header("Via", via[i]);		
		write_header("To", to_uri, to_tag);
	        write_header("From", from_uri, from_tag);
        	write_header("Contact", contact_uri);
	        write_header("Call-ID", call_id);

        	write_header_name("CSeq");
	        out() << cseq_value << " INVITE";
        	write_crlf();

	        write_header("Content-Type", "application/sdp");
        	write_header("Content-Length", sdp_bytes.size());
	        write_crlf();

        	write_bytes(sdp_bytes);

	}
	else if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
	        sdp.begin('s').param("PhoneCall").end();
	        sdp.begin('c').param("IN").param("IP4")
        	    .param(local_rtp_end_point.ip_address()).end();
	        sdp.begin('t').param("0").param("0").end();
        	sdp.begin('m').param("audio")
	            .param(local_rtp_end_point.port())
        	  /* .param("RTP/AVP").param("8").param("101").end();
	        sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
        	sdp.begin('a').param("rtpmap:101").param("telephone-event/8000").end();
	        sdp.begin('a').param("ptime:20").end();*/
		.param("RTP/AVP").param(pt).param(Default_DTMF_Payload).end();
		 sdp.begin('a').param("rtpmap:").param_without_space(pt).param(codec_name).end();
		 sdp.begin('a').param("rtpmap:").param_without_space(Default_DTMF_Payload).param("telephone-event/8000").end();
		  sdp.begin('a').param("ptime:20").end();


        	ByteRange sdp_bytes = sdp_buffer.written_bytes();

	        write_response_line(200, "OK");

        	for (uint32_t i = 0; i < via_count; ++i)
	            write_header("Via", via[i]);

        	write_header("Max-Forwards", "70");
	        write_header("To", to_uri, to_tag);
        	write_header("From", from_uri, from_tag);
	        //write_header("Contact", to_uri);
        	write_header("Contact", contact_uri);
        	write_header("Call-ID", call_id);

	       write_header_name("CSeq");
	       out() << cseq_value << " INVITE";
	       write_crlf();

               write_header("Content-Type", "application/sdp");
	       write_header("Content-Length", sdp_bytes.size());
               write_crlf();

	       write_bytes(sdp_bytes);
	}
    }
  void write_update_ok_response(
        const SIPURI &contact_uri,
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value,
        const EndPoint &local_rtp_end_point
    ) {
        using namespace misc;
	std::cout<<"\n write_update_ok_response ";

	if(UPDATE_OK_RSP_SDP_FLAG == 0)
	{
	             write_response_line(200, "OK");

        	     for (uint32_t i = 0; i < via_count; ++i)
                	    write_header("Via", via[i]);
	              write_header("To", to_uri, to_tag);
        	      write_header("From", from_uri, from_tag);
                      write_header("Contact", contact_uri);
	              write_header("Call-ID", call_id);

        	      write_header_name("CSeq");
                      out() << cseq_value << " UPDATE";
	              write_crlf();

        	      write_header("Content-Type", "application/sdp");
        	      write_header("Content-Length", "0");
	              write_crlf();
	}
	else
	{

	        WritableBuffer<512> sdp_buffer;
        	SDPWriter sdp(sdp_buffer.stream());
	        	sdp.begin('v').param("0").end();
	        	sdp.begin('o').param("DSNL")
        		    .param(cseq_value).param(cseq_value)
		            .param("IN").param("IP4")
		            .param(local_end_point.ip_address()).end();
                	sdp.begin('s').param("SipCall").end();
	                sdp.begin('c').param("IN").param("IP4")
        	            .param(local_rtp_end_point.ip_address()).end();
                	sdp.begin('t').param("0").param("0").end();
	                sdp.begin('m').param("audio")
        	            .param(local_rtp_end_point.port())
                	    /*.param("RTP/AVP").param("8").param("97").param("101").end();
	                sdp.begin('a').param("rtpmap:8").param("PCMA/8000").end();
        	        sdp.begin('a').param("rtpmap:97").param("telephone-event/8000").end();
                	sdp.begin('a').param("fmtp:97 0-15").end();
	                sdp.begin('a').param("fmtp:101 0-15").end();*/
			.param("RTP/AVP").param(Default_RTP_Payload).param(DTMF_Payload1).param(DTMF_Payload2).end();
			sdp.begin('a').param("rtpmap:").param_without_space(Default_RTP_Payload).param("PCMA/8000").end();
			sdp.begin('a').param("rtpmap:").param_without_space(DTMF_Payload1).param("telephone-event/8000").end();
			sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload1).param("0-15").end();
			sdp.begin('a').param("fmtp:").param_without_space(DTMF_Payload2).param("0-15").end();
			
        	        sdp.begin('a').param("ptime:20").end();

                	ByteRange sdp_bytes = sdp_buffer.written_bytes();

	                write_response_line(200, "OK");

        	        for (uint32_t i = 0; i < via_count; ++i)
                	    write_header("Via", via[i]);
	                write_header("To", to_uri, to_tag);
        	        write_header("From", from_uri, from_tag);
                	write_header("Contact", contact_uri);
	                write_header("Call-ID", call_id);

        	        write_header_name("CSeq");
                	out() << cseq_value << " UPDATE";
	                write_crlf();

        	        write_header("Content-Type", "application/sdp");
	                write_header("Content-Length", sdp_bytes.size());
	                write_crlf();

        	        write_bytes(sdp_bytes);

		}	
	}

    void write_ack_request(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value,
	const SIPURI &header_uri,
	const ByteRange &header_string
    ) {
        using namespace misc;

	if(SIP_GW_TYPE == SHARING_GW)
	{
	        write_request_line("ACK", to_uri);
	}
	else if((SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
		write_request_line_with_header_string("ACK", header_uri,header_string);
	}
        write_header_name("Via");

        write_string("SIP/2.0/UDP ");
        out() << advertise(local_end_point);
	if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
	        write_string(";branch=z9hG4bK");
	        write_bytes(from_tag);
        	write_string("dsnlq100");
	}
        write_crlf();

        write_header("Max-Forwards", "70");
        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        write_header("Contact", from_uri);
        write_header("Call-ID", call_id);

        write_header_name("CSeq");
        out() << cseq_value << " ACK";
        write_crlf();

        write_header("Content-Length", "0");
        write_crlf();
    }

    void write_bye_request(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value,
        const SIPURI &contact_uri,
        const SIPURI &header_uri,
        const ByteRange &header_string
    ) {
        using namespace misc;
	if( (SIP_GW_TYPE == SHARING_GW) || (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) )
	{
	        write_request_line("BYE", to_uri);
        	write_header_name("Via");

	        write_string("SIP/2.0/UDP ");
        	out() << advertise(local_end_point);
	        write_crlf();

        	write_header("Max-Forwards", "70");
	        write_header("To", to_uri, to_tag);
        	write_header("From", from_uri, from_tag);
	        write_header("Contact", from_uri);
        	write_header("Call-ID", call_id);

	        write_header_name("CSeq");
        	out() << cseq_value << " BYE";
	        write_crlf();

        	write_header("Content-Length", "0");
	        write_crlf();
	}
	else if( (SIP_GW_TYPE == RELIANCE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP) || (SIP_GW_TYPE == BSNL_SIP) )
	{
	        write_request_line_with_header_string("BYE", header_uri,header_string);
        	write_header_name("Via");

	        write_string("SIP/2.0/UDP ");
        	out() << advertise(local_end_point);
	        write_crlf();

        	write_header("Max-Forwards", "70");
	        write_header("To", to_uri, to_tag);
	        write_header("From", from_uri, from_tag);
        	write_header("Contact", contact_uri);
	        write_header("Call-ID", call_id);

        	write_header_name("CSeq");
	        out() << cseq_value << " BYE";
        	write_crlf();
	        write_header("Content-Length", "0");
	        write_crlf();
	}
    }
    void write_cancel_request(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value
    ) {
        using namespace misc;

        write_request_line("CANCEL", to_uri);
        write_header_name("Via");

        write_string("SIP/2.0/UDP ");
        out() << advertise(local_end_point);
	
	if( (SIP_GW_TYPE == TATA_SIP) || (SIP_GW_TYPE == VODAFONE_SIP) || (SIP_GW_TYPE == AIRTEL_SIP))  
	{
        	write_string(";branch=z9hG4bK");
		write_bytes(from_tag);
	        write_string("dsnlq100");
	}
        write_crlf();

        write_header("Max-Forwards", "70");
        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        write_header("Contact", from_uri);
        write_header("Call-ID", call_id);

        write_header_name("CSeq");
        out() << cseq_value << " CANCEL";
        write_crlf();

        write_header("Content-Length", "0");
        write_crlf();
  }

    void write_bye_ok_response(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
        const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value
    ) {
        using namespace misc;

        write_response_line(200, "OK");

        for (uint32_t i = 0; i < via_count; ++i)
            write_header("Via", via[i]);

        write_header("Max-Forwards", "70");
        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        write_header("Contact", to_uri);
        write_header("Call-ID", call_id);

        write_header_name("CSeq");
        out() << cseq_value << " BYE";
        write_crlf();

        write_header("Content-Length", "0");
        write_crlf();
    }

    void write_method_response(
        unsigned int code,
        const char *phrase,
        const char *method,
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
        const ByteRange &call_id,
        uint32_t cseq_value
    ) {
        using namespace misc;
        write_response_line(code, phrase);
        for (uint32_t i = 0; i < via_count; ++i)
            write_header("Via", via[i]);
        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        write_header("Call-ID", call_id);
        write_header_name("CSeq");
        out() << cseq_value << " " << method;
        write_crlf();
        write_header("Content-Length", "0");
        write_crlf();
    }

void write_options_ok_response(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
        const ByteRange &call_id,
        uint32_t cseq_value
    ) {
        using namespace misc;

        write_response_line(200, "OK");

        for (uint32_t i = 0; i < via_count; ++i)
            write_header("Via", via[i]);

        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        write_header("Contact", to_uri);
        write_header("Call-ID", call_id);

        write_header_name("CSeq");
        out() << cseq_value << " OPTIONS";
        write_crlf();

        write_header("Content-Length", "0");
        write_crlf();
    }
    void write_notify_ok_response(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
    const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value
    ) {
        using namespace misc;

        write_response_line(200, "OK");

        for (uint32_t i = 0; i < via_count; ++i)
            write_header("Via", via[i]);

        write_header("Max-Forwards", "70");
        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        write_header("Contact", to_uri);
        write_header("Call-ID", call_id);

        write_header_name("CSeq");
        out() << cseq_value << " NOTIFY";
        write_crlf();

        write_header("Content-Length", "0");
        write_crlf();
    }
    void write_cancel_ok_response(
        const SIPURI &to_uri,
        const SIPURI &from_uri,
        const ByteRange &to_tag,
        const ByteRange &from_tag,
        uint32_t via_count,
        const ByteRange *via,
    const EndPoint &local_end_point,
        const ByteRange &call_id,
        uint32_t cseq_value
    ) {
        using namespace misc;

        write_response_line(200, "OK");

        for (uint32_t i = 0; i < via_count; ++i)
            write_header("Via", via[i]);

        write_header("Max-Forwards", "70");
        write_header("To", to_uri, to_tag);
        write_header("From", from_uri, from_tag);
        write_header("Contact", to_uri);
        write_header("Call-ID", call_id);

        write_header_name("CSeq");
        out() << cseq_value << " CANCEL";
        write_crlf();

        write_header("Content-Length", "0");
        write_crlf();
    }
};


} // namespace telephony

#endif
