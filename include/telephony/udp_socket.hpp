/********************** Version >>> Q100_V1.1_R1.0  <<< ***********************/
#ifndef __UDP__CONNECT_HPP
#define __UDP__CONNECT_HPP

#include <vector>
#include <util/IntTypes.hpp>
#include <util/SharedObject.hpp>
#include <util/ByteRange.hpp>
#include <nitro/Serialization.hpp>
#include <util/SharedBuffer.hpp>
#include <nitro/UDPSocket.hpp>
#include <nitro/IOService.hpp>


//UDPConnection::Pointer udp_conn=NULL;

class  UDPConnection : public util::SharedObject
{
	public :
		typedef boost::intrusive_ptr<UDPConnection> Pointer;

		nitro::UDPSocket::Pointer udp_socket;
	private :
		nitro::IOService::Pointer io_service_;
	public : 
		UDPConnection(
				const nitro::IOService::Pointer &io_service
			) :
			udp_socket(new nitro::UDPSocket(io_service)),
			io_service_(io_service)
		{
		}
	public :
		void send_UDP_message(char *msg,int length,const nitro::EndPoint &remote_end_point,int toModule,int MsgSeqno,int type,int LocationId)
		{
			send_message(
					io_service_,
					udp_socket,
					msg,
					length,
					remote_end_point,
					toModule,
					MsgSeqno,
					type,
					LocationId
				   );	
		}
		void startConnection()
		{
			if( startUDPConnection(io_service_,udp_socket)!=-1)
				std::cout<<"Successfully created UDP connection "<<"\n";
			else
			       std::cout<<"Failed to connect UDP "<<"\n";
		}
	void send_message(
	const nitro::IOService::Pointer &io_service,
	const nitro::UDPSocket::Pointer &udp_socket,
	char *msg,
	int length,
	const nitro::EndPoint &remote_end_point,
	int toModule,
	int MsgSeqno,
	int type,
	int LocationId);
	
	int startUDPConnection(
	const nitro::IOService::Pointer &io_service,
	const nitro::UDPSocket::Pointer &udp_socket
	);
        void send_notification(const nitro::UDPSocket::Pointer &udp_socket,
			       const nitro::EndPoint &remote_end_point,
			       char *msg,
				int length);
	
};


#endif

