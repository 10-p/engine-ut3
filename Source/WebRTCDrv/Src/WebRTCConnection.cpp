/*=============================================================================
	WebRTCConnection.cpp: a WebRTC data channel as a UNetConnection (after UTcpipConnection,
	IpDrv/Src/TcpNetDriver.cpp).
=============================================================================*/

#include "WebRTCDrv.h"

// The datagram size the engine fills, as UTcpipConnection's WINSOCK_MAX_PACKET: the data channel carries one
// engine packet per message, well under the message size every browser accepts.
#define WEBRTC_MAX_PACKET_SIZE	512

void UWebRTCConnection::InitWebRTCConnection( UNetDriver* InDriver, INT InWebRTCConnId, EConnectionState InState, UBOOL InOpenedLocally, const FURL& InURL )
{
	WebRTCConnId = InWebRTCConnId;
	OpenedLocally = InOpenedLocally;
	URL = InURL;
	StatUpdateTime = InDriver->Time;
	LastReceiveTime = InDriver->Time;
	LastSendTime = InDriver->Time;
	LastTickTime = InDriver->Time;
	Super::InitConnection( InDriver, InState, InURL );
	MaxPacket = WEBRTC_MAX_PACKET_SIZE;
	// (no header of ours in the rate accounting, as on the siblings)
	PacketOverhead = 0;
	InitOut();
	debugf( TEXT("[WebRTC] Connection created: connId=%i state=%s openedLocally=%i MaxPacket=%i"), WebRTCConnId,
		State==USOCK_Pending ? TEXT("Pending") : State==USOCK_Open ? TEXT("Open") : TEXT("Other"), (INT)OpenedLocally, (INT)MaxPacket );
}

void UWebRTCConnection::CleanUp()
{
	// A guest the engine lets go itself (timed out, kicked, refused) is said here, since the engine says it under
	// DevNet, which the game's ini suppresses; and its pipe is closed, so that the glue does not keep it for a
	// reconnect the engine would not know. A pipe the remote closed was said by the driver's tick.
	if( !OpenedLocally && WebRTCConnId >= 0 && ue_net_get_connection_state( WebRTCConnId ) != UE_NET_STATE_CLOSED )
	{
		debugf( TEXT("[WebRTC] client connId=%i connection dropped by the engine (timed out, kicked or refused): its pipe is closed"), WebRTCConnId );
		ue_net_close( WebRTCConnId );
	}
	Super::CleanUp();
}

void UWebRTCConnection::LowLevelSend( void* Data, INT Count )
{
	// As UTcpipConnection: send whatever the engine's state. A client's server connection stays Pending through
	// the whole join (the welcome opens it), so a state gate here would stop the join. The glue drops a datagram
	// until the pipe is open; the engine's reliability resends what matters, as over UDP. A detached connection
	// (connId -1, see UWebRTCNetDriver::InitConnect) no longer owns the wire.
	if( State == USOCK_Closed || WebRTCConnId < 0 )
	{
		return;
	}
	CLOCK_CYCLES(Driver->SendCycles);
	ue_net_send( WebRTCConnId, Data, Count );
	UNCLOCK_CYCLES(Driver->SendCycles);
}

FString UWebRTCConnection::LowLevelGetRemoteAddress()
{
	// One pseudo-address per peer: nothing in the join path parses it as an IP.
	return FString::Printf( TEXT("webrtc:%i"), WebRTCConnId );
}

FString UWebRTCConnection::LowLevelDescribe()
{
	return FString::Printf( TEXT("%s webrtc:%i state: %s"), *URL.Host, WebRTCConnId,
			State==USOCK_Pending	?	TEXT("Pending")
		:	State==USOCK_Open		?	TEXT("Open")
		:	State==USOCK_Closed		?	TEXT("Closed")
		:								TEXT("Invalid") );
}

IMPLEMENT_CLASS(UWebRTCConnection);
