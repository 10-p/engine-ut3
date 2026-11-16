/*=============================================================================
	WebRTCNetDriver.cpp: the browser's network driver (web build only), after UTcpNetDriver
	(IpDrv/Src/TcpNetDriver.cpp) and the siblings' WebRTCDrv (engine-uc2, engine-ut2004).

	- A listen server registers with the glue as "<room>/<server name>"; the glue builds the peer id
	  <peerPrefix>-<room>_<serverSlug>-srv from it, and pushes the server's status (name, map, players) to browsing
	  peers.
	- A client dials that peer id: the URL's host is the join key "<room>_<serverSlug>" (UGameEngine::Browse turns
	  the front end's "<key>?connect" into a network URL with that host).
	- The client has one transport slot (the glue gives every client connect connection id 0): a server travel calls
	  InitConnect for the pending level while the old level's driver still ticks, so the new driver takes the slot and
	  detaches the old one.
	- No sleep while waiting for a pipe: the engine runs on a worker and returns to its event loop every frame, and
	  the transport lives on the main thread.
	- The driver's events are logged under Log, not DevNet: the game's ini suppresses DevNet, as retail's does.
=============================================================================*/

#include "WebRTCDrv.h"

// The peer-id namespace of this game: the front end's targets/ut3/target.json network.peerPrefix.
#define WEBRTC_PEER_PREFIX		TEXT("ut3")

// The server name when the ini has none: the front end's targets/ut3/target.json network.defaultServerName.
#define WEBRTC_DEFAULT_SERVER_NAME	TEXT("UT3 Server")

// Receive buffer: as UTcpNetDriver's NETWORK_MAX_PACKET.
#define WEBRTC_RECV_BUFFER		576

static UWebRTCNetDriver* GClientDriver = NULL;

/*-----------------------------------------------------------------------------
	Config defaults.

	UNetDriver's config properties are read from [WebRTCDrv.WebRTCNetDriver], which no shipped ini has: each one is
	then zero, and zeroes are wrong (ConnectionTimeout 0 drops every connection at once, RelevantTimeout 0 closes an
	actor channel a tick after it opens, MaxClientRate 0 clamps every client's rate to nothing). The game's own
	values are those of [IpDrv.TcpNetDriver]; they are taken for anything not positive, and what was taken is said.
	The initial connect gets at least 300 s: a page may still be downloading the packages of the server's map.
-----------------------------------------------------------------------------*/

void UWebRTCNetDriver::NormalizeConfigDefaults( const TCHAR* Context )
{
	FString Taken;
	#define WEBRTC_NETCFG_FLOAT( Field, Default ) \
		if( Field <= 0 ) \
		{ \
			FLOAT Value = Default; \
			GConfig->GetFloat( TEXT("IpDrv.TcpNetDriver"), TEXT(#Field), Value, GEngineIni ); \
			Field = Value > 0 ? Value : Default; \
			Taken += FString::Printf( TEXT(" %s=%g"), TEXT(#Field), (DOUBLE)Field ); \
		}
	#define WEBRTC_NETCFG_INT( Field, Default ) \
		if( Field <= 0 ) \
		{ \
			INT Value = Default; \
			GConfig->GetInt( TEXT("IpDrv.TcpNetDriver"), TEXT(#Field), Value, GEngineIni ); \
			Field = Value > 0 ? Value : Default; \
			Taken += FString::Printf( TEXT(" %s=%i"), TEXT(#Field), Field ); \
		}
	WEBRTC_NETCFG_FLOAT( ConnectionTimeout,		60.f	)
	WEBRTC_NETCFG_FLOAT( InitialConnectTimeout,	60.f	)
	WEBRTC_NETCFG_FLOAT( KeepAliveTime,			0.2f	)
	WEBRTC_NETCFG_FLOAT( RelevantTimeout,		5.f		)
	WEBRTC_NETCFG_FLOAT( SpawnPrioritySeconds,	1.f		)
	WEBRTC_NETCFG_FLOAT( ServerTravelPause,		4.f		)
	WEBRTC_NETCFG_INT( MaxClientRate,			15000	)
	WEBRTC_NETCFG_INT( MaxInternetClientRate,	10000	)
	WEBRTC_NETCFG_INT( NetServerMaxTickRate,	30		)
	#undef WEBRTC_NETCFG_FLOAT
	#undef WEBRTC_NETCFG_INT
	InitialConnectTimeout = Max( InitialConnectTimeout, 300.f );

	debugf( TEXT("[WebRTC] %s: net config ConnectionTimeout=%.1f InitialConnectTimeout=%.1f KeepAliveTime=%.2f RelevantTimeout=%.1f SpawnPrioritySeconds=%.1f ServerTravelPause=%.1f MaxClientRate=%i MaxInternetClientRate=%i NetServerMaxTickRate=%i%s%s%s"),
		Context, ConnectionTimeout, InitialConnectTimeout, KeepAliveTime, RelevantTimeout, SpawnPrioritySeconds,
		ServerTravelPause, MaxClientRate, MaxInternetClientRate, NetServerMaxTickRate,
		Taken.Len() ? TEXT(" [from IpDrv.TcpNetDriver:") : TEXT(" [all from ini]"), *Taken, Taken.Len() ? TEXT(" ]") : TEXT("") );
}

/*-----------------------------------------------------------------------------
	UWebRTCNetDriver.
-----------------------------------------------------------------------------*/

// Read and drop every datagram queued on the client slot (glue connection 0).
static void DiscardQueuedClientData()
{
	BYTE Data[WEBRTC_RECV_BUFFER];
	INT Discarded = 0;
	while( ue_net_recv( 0, Data, sizeof(Data) ) > 0 )
	{
		Discarded++;
	}
	if( Discarded )
	{
		debugf( TEXT("[WebRTC] InitConnect: discarded %i datagram(s) queued for the previous client connection"), Discarded );
	}
}

UBOOL UWebRTCNetDriver::InitConnect( FNetworkNotify* InNotify, const FURL& ConnectURL, FString& Error )
{
	NetConnectionClass = UWebRTCConnection::StaticClass();
	if( !Super::InitConnect( InNotify, ConnectURL, Error ) )
	{
		return FALSE;
	}
	NormalizeConfigDefaults( TEXT("InitConnect") );

	RoomName = ConnectURL.Host;
	bIsListenServer = FALSE;
	if( !RoomName.Len() )
	{
		Error = TEXT("WebRTC: no room to connect to");
		return FALSE;
	}
	// A game from the LAN search is reached by the address the search gave it.
	FString LanJoinKey;
	if( WebRTCLanJoinKey( RoomName, LanJoinKey ) )
	{
		debugf( TEXT("[WebRTC] InitConnect: LAN address %s is join key '%s'"), *RoomName, *LanJoinKey );
		RoomName = LanJoinKey;
	}
	const FString ServerPeerId = FString::Printf( TEXT("%s-%s-srv"), WEBRTC_PEER_PREFIX, *RoomName );
	debugf( TEXT("[WebRTC] InitConnect: room key '%s', server peer '%s'"), *RoomName, *ServerPeerId );

	// Take the one client slot. The previous level's connection is detached, not closed: closed would read as
	// "connection lost" and end the travel; its LowLevelDestroy must then leave the transport alone.
	bDetached = FALSE;
	if( GClientDriver && GClientDriver != this && GClientDriver->GetServerConnection() )
	{
		debugf( TEXT("[WebRTC] InitConnect: detaching the previous client connection (one transport slot)") );
		GClientDriver->GetServerConnection()->WebRTCConnId = -1;
		GClientDriver->bDetached = TRUE;
	}
	GClientDriver = this;
	ue_net_connect( TCHAR_TO_UTF8(*ServerPeerId) );
	// The new pipe opens later, so whatever is queued on the client slot belongs to an earlier connection.
	DiscardQueuedClientData();

	// The server connection, pending until the welcome opens it (as UTcpNetDriver's), and channel 0.
	UWebRTCConnection* Connection = ConstructObject<UWebRTCConnection>( NetConnectionClass );
	Connection->InitWebRTCConnection( this, 0, USOCK_Pending, TRUE, ConnectURL );
	ServerConnection = Connection;
	ServerConnection->CreateChannel( CHTYPE_Control, 1, 0 );
	return TRUE;
}

UBOOL UWebRTCNetDriver::InitListen( FNetworkNotify* InNotify, FURL& LocalURL, FString& Error )
{
	NetConnectionClass = UWebRTCConnection::StaticClass();
	if( !Super::InitListen( InNotify, LocalURL, Error ) )
	{
		return FALSE;
	}
	NormalizeConfigDefaults( TEXT("InitListen") );

	// The room: the launcher's listen URL carries room=<room>; a game hosted from the game's own menus has none,
	// and the glue then uses the room the launcher keeps.
	RoomName = LocalURL.GetOption( TEXT("room="), TEXT("default") );
	// The server name is half of the peer id: ?ServerName= wins, else the config value.
	ServerName = LocalURL.GetOption( TEXT("ServerName="), TEXT("") );
	if( !ServerName.Len() )
	{
		GConfig->GetString( TEXT("Engine.GameReplicationInfo"), TEXT("ServerName"), ServerName, GGameIni );
	}
	// The game ships it empty (its LAN session is then named after the player); the peer id needs a name, the
	// target's default (targets/ut3 network.defaultServerName).
	if( !ServerName.Len() )
	{
		ServerName = WEBRTC_DEFAULT_SERVER_NAME;
	}
	bIsListenServer = TRUE;
	LastStatusPush = 0.0;

	// "<room>/<server name>": the glue slugs the name (a '/' since a name may hold anything).
	const FString ListenKey = RoomName + TEXT("/") + ServerName;
	debugf( TEXT("[WebRTC] InitListen: room '%s' server name '%s'"), *RoomName, *ServerName );
	ue_net_init_listen( TCHAR_TO_UTF8(*ListenKey) );
	return TRUE;
}

void UWebRTCNetDriver::TickDispatch( FLOAT DeltaTime )
{
	Super::TickDispatch( DeltaTime );

	// Incoming connections (listen server). ACCEPTC_Ignore is not a refusal: the world answers it during a
	// server travel. Over UDP that drops one connect packet and the client retries; a pipe closed here would make
	// the guest reconnect, be ignored again and livelock. So the pipe is parked and offered again on a later tick,
	// the parked ones before new arrivals.
	TArray<INT> Incoming = ParkedAccepts;
	ParkedAccepts.Empty();
	INT NewConnId;
	while( (NewConnId = ue_net_accept_connection()) > 0 )
	{
		Incoming.AddItem( NewConnId );
	}
	for( INT IncomingIndex = 0; IncomingIndex < Incoming.Num(); IncomingIndex++ )
	{
		const INT ConnId = Incoming(IncomingIndex);
		if( ue_net_get_connection_state( ConnId ) == UE_NET_STATE_CLOSED )
		{
			continue;
		}
		const EAcceptConnection AcceptResult = Notify->NotifyAcceptingConnection();
		if( AcceptResult == ACCEPTC_Accept )
		{
			UWebRTCConnection* Connection = ConstructObject<UWebRTCConnection>( NetConnectionClass );
			Connection->InitWebRTCConnection( this, ConnId, USOCK_Open, FALSE, FURL() );
			Connection->URL.Host = FString::Printf( TEXT("webrtc:%i"), ConnId );
			Notify->NotifyAcceptedConnection( Connection );
			ClientConnections.AddItem( Connection );
			debugf( TEXT("[WebRTC] TickDispatch: ACCEPTED connection %i (total clients: %i)"), ConnId, ClientConnections.Num() );
		}
		else if( AcceptResult == ACCEPTC_Ignore )
		{
			ParkedAccepts.AddItem( ConnId );
		}
		else
		{
			debugf( TEXT("[WebRTC] TickDispatch: REFUSED connection %i (policy %i)"), ConnId, (INT)AcceptResult );
			ue_net_close( ConnId );
		}
	}

	// Client connections (listen server): packets in, and a pipe the remote closed is a dropped player at once
	// (UTcpNetDriver gets the same from ICMP port unreachable; otherwise only ConnectionTimeout would end it).
	BYTE Data[WEBRTC_RECV_BUFFER];
	for( INT ConnectionIndex = 0; ConnectionIndex < ClientConnections.Num(); ConnectionIndex++ )
	{
		UWebRTCConnection* Connection = (UWebRTCConnection*)ClientConnections(ConnectionIndex);
		if( Connection->State != USOCK_Open && Connection->State != USOCK_Pending )
		{
			continue;
		}
		INT Size;
		CLOCK_CYCLES(RecvCycles);
		while( (Size = ue_net_recv( Connection->WebRTCConnId, Data, sizeof(Data) )) > 0 )
		{
			Connection->ReceivedRawPacket( Data, Size );
		}
		UNCLOCK_CYCLES(RecvCycles);
		if( ue_net_get_connection_state( Connection->WebRTCConnId ) == UE_NET_STATE_CLOSED && Connection->State != USOCK_Closed )
		{
			debugf( TEXT("[WebRTC] TickDispatch: client connId=%i connection CLOSED by remote"), Connection->WebRTCConnId );
			Connection->State = USOCK_Closed;
		}
	}

	// The server connection (client). A detached one (connId -1) no longer owns the slot: asking the glue about an
	// id given away would report closed and call the departing level's connection lost. The engine's state is left
	// to the join (Pending until the welcome); only a dead pipe makes a closed connection, which the engine reports
	// as a lost connection.
	UWebRTCConnection* Server = GetServerConnection();
	if( Server && Server->WebRTCConnId >= 0 )
	{
		if( ue_net_get_connection_state( Server->WebRTCConnId ) == UE_NET_STATE_CLOSED && Server->State != USOCK_Closed )
		{
			debugf( TEXT("[WebRTC] TickDispatch: server connection CLOSED by remote (connId=%i)"), Server->WebRTCConnId );
			Server->State = USOCK_Closed;
		}
		if( Server->State == USOCK_Open || Server->State == USOCK_Pending )
		{
			INT Size;
			CLOCK_CYCLES(RecvCycles);
			while( (Size = ue_net_recv( Server->WebRTCConnId, Data, sizeof(Data) )) > 0 )
			{
				Server->ReceivedRawPacket( Data, Size );
			}
			UNCLOCK_CYCLES(RecvCycles);
		}
	}

	if( bIsListenServer )
	{
		PushListenStatus();
	}
}

/** The game class part of the status's game-type field (before the LAN answer). */
static FString StatusGameClass( const FString& GameType )
{
	const INT TagAt = GameType.InStr( TEXT(" lan:") );
	return TagAt >= 0 ? GameType.Left( TagAt ) : GameType;
}

/**
 * Listen server: name, map, players and game type about once a second; the glue answers the status pings of
 * browsing peers with it (their server rows).
 */
void UWebRTCNetDriver::PushListenStatus()
{
	const DOUBLE Now = appSeconds();
	if( Now - LastStatusPush < 1.0 )
	{
		return;
	}
	LastStatusPush = Now;

	FString Name = ServerName, MapName = TEXT("?"), GameType;
	INT Players = 0, MaxPlayers = 0;
	UWorld* World = Notify ? Notify->NotifyGetWorld() : NULL;
	if( World )
	{
		if( World->URL.Map.Len() )
		{
			MapName = World->URL.Map;
		}
		AWorldInfo* Info = World->GetWorldInfo();
		AGameInfo* Game = Info ? Info->Game : NULL;
		if( Game )
		{
			Players = Game->NumPlayers;
			MaxPlayers = Game->MaxPlayers;
			GameType = Game->GetClass()->GetPathName();
			if( !Name.Len() && Game->GameReplicationInfo )
			{
				Name = Game->GameReplicationInfo->ServerName;
			}
		}
	}
	if( !Name.Len() )
	{
		Name = WEBRTC_DEFAULT_SERVER_NAME;
	}
	// The game's LAN answer, when it hosts a LAN session: the searching pages list it as the game does natively.
	GameType += WebRTCLanHostStatus();
	const FString Said = FString::Printf( TEXT("'%s' on %s, %i/%i players, %s%s"), *Name, *MapName, Players, MaxPlayers,
		*StatusGameClass( GameType ), GameType.InStr( TEXT(" lan:") ) >= 0 ? TEXT(", with its LAN answer") : TEXT("") );
	if( Said != LastStatusSaid )
	{
		LastStatusSaid = Said;
		debugf( TEXT("[WebRTC] listen status: %s"), *Said );
	}
	ue_net_set_listen_status( TCHAR_TO_UTF8(*Name), TCHAR_TO_UTF8(*MapName), Players, MaxPlayers, TCHAR_TO_UTF8(*GameType) );
}

FString UWebRTCNetDriver::LowLevelGetNetworkNumber()
{
	return RoomName.Len() ? RoomName : FString(TEXT("webrtc"));
}

void UWebRTCNetDriver::LowLevelDestroy()
{
	if( HasAnyFlags(RF_ClassDefaultObject) )
	{
		return;
	}
	debugf( TEXT("[WebRTC] LowLevelDestroy: room '%s', %i client connection(s)%s"), *RoomName, ClientConnections.Num(),
		bDetached ? TEXT(" (detached: transport left to the newer driver)") : TEXT("") );
	ParkedAccepts.Empty();
	if( GClientDriver == this )
	{
		GClientDriver = NULL;
	}
	// ue_net_destroy is global. On a client the old level's driver dies after the pending level's InitConnect, so
	// a detached driver must not tear down the newer one's transport. A listen server's old driver dies before the
	// next InitListen.
	if( !bDetached )
	{
		ue_net_destroy();
	}
}

UWebRTCConnection* UWebRTCNetDriver::GetServerConnection()
{
	return (UWebRTCConnection*)ServerConnection;
}

IMPLEMENT_CLASS(UWebRTCNetDriver);
