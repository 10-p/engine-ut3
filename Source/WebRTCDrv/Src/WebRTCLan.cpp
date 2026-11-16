/*=============================================================================
	WebRTCLan.cpp: UT3's LAN game search on the web (web build only).

	UT3 finds LAN games with IpDrv's FLanBeacon: a searching game broadcasts a query (header and nonce) on
	LanAnnouncePort, and every game that hosts broadcasts an answer (header, the searcher's nonce, its address and its
	game settings). A browser has no broadcast, so FLanBeacon hands its packets to this transport
	(GLanBeaconTransport) and Epic's packet code runs as it is:
	- a hosting page answers a query of its own about once a second (UOnlineGameInterfaceImpl::TickLanTasks); the
	  answer is kept here and the driver pushes it with the listen status, in the game-type field after " lan:" in
	  base64 (the sibling engines carry their beacon text in that field too);
	- a searching page's query starts the glue's discovery (the broker's peers in the page's room, each asked for
	  its status); every server whose status carries an answer is handed back as that answer, with the searcher's
	  nonce, and with a synthetic address 10.199.0.N in place of the host's own. N counts an append-only table of
	  join keys, so that the join (a travel to "10.199.0.N:7777") is turned back into the room by
	  UWebRTCNetDriver::InitConnect.
	Every ue_net_* call is a synchronous call on the browser's main thread: they are made from Receive (the online
	subsystem's tick), never from Broadcast (reached from script), and discovery runs at most every
	LAN_DISCOVERY_MIN_INTERVAL.
=============================================================================*/

#include "WebRTCDrv.h"
#include "UnIpDrv.h"

// 10.199.0.0/16: private, far from anything a real LAN hands out (the sibling engines use the same block).
#define LAN_ADDR_BASE				0x0AC70000u
#define LAN_ADDR_MASK				0xFFFF0000u
// The answer's address: four bytes after the header (FNboSerializeToBuffer, most significant byte first).
#define LAN_ANSWER_ADDR_OFFSET		LAN_BEACON_PACKET_HEADER_SIZE
// A discovery is a broker request and a status ping per server: not more often than this. A search that comes
// sooner is answered from the last list.
#define LAN_DISCOVERY_MIN_INTERVAL	4.0
// How often a pending discovery is polled.
#define LAN_PUMP_INTERVAL			0.25
// A host's answer older than this is not pushed (a full game stops answering, as on a real LAN).
#define LAN_HOST_ANSWER_LIFETIME	3.0
// What precedes the answer in the status's game-type field.
#define LAN_STATUS_TAG				TEXT(" lan:")

/*-----------------------------------------------------------------------------
	Base64 (the status fields are text).
-----------------------------------------------------------------------------*/

static const ANSICHAR GBase64Chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static FString Base64Encode( const TArray<BYTE>& Bytes )
{
	FString Out;
	for( INT Index = 0; Index < Bytes.Num(); Index += 3 )
	{
		const DWORD B0 = Bytes(Index);
		const DWORD B1 = Index + 1 < Bytes.Num() ? Bytes(Index + 1) : 0;
		const DWORD B2 = Index + 2 < Bytes.Num() ? Bytes(Index + 2) : 0;
		const DWORD Triple = (B0 << 16) | (B1 << 8) | B2;
		TCHAR Chunk[5];
		Chunk[0] = GBase64Chars[(Triple >> 18) & 63];
		Chunk[1] = GBase64Chars[(Triple >> 12) & 63];
		Chunk[2] = Index + 1 < Bytes.Num() ? GBase64Chars[(Triple >> 6) & 63] : '=';
		Chunk[3] = Index + 2 < Bytes.Num() ? GBase64Chars[Triple & 63] : '=';
		Chunk[4] = 0;
		Out += Chunk;
	}
	return Out;
}

static UBOOL Base64Decode( const TCHAR* Text, TArray<BYTE>& Out )
{
	Out.Empty();
	DWORD Accumulator = 0;
	INT Bits = 0;
	for( const TCHAR* Char = Text; *Char && *Char != '='; Char++ )
	{
		INT Value;
		if( *Char >= 'A' && *Char <= 'Z' )			Value = *Char - 'A';
		else if( *Char >= 'a' && *Char <= 'z' )		Value = *Char - 'a' + 26;
		else if( *Char >= '0' && *Char <= '9' )		Value = *Char - '0' + 52;
		else if( *Char == '+' )						Value = 62;
		else if( *Char == '/' )						Value = 63;
		else if( *Char == ' ' )						break;
		else										return FALSE;
		Accumulator = (Accumulator << 6) | Value;
		Bits += 6;
		if( Bits >= 8 )
		{
			Bits -= 8;
			Out.AddItem( (BYTE)((Accumulator >> Bits) & 0xFF) );
		}
	}
	return TRUE;
}

/*-----------------------------------------------------------------------------
	FWebRTCLanTransport.
-----------------------------------------------------------------------------*/

struct FWebRTCLanServer
{
	FString			JoinKey;
	FString			Name;
	TArray<BYTE>	Answer;		// the host's own answer (its nonce and address are replaced per search)
};

struct FWebRTCLanPacket
{
	TArray<BYTE>	Bytes;
};

class FWebRTCLanTransport : public FLanBeaconTransport
{
public:
	/** Append-only: an address handed out keeps meaning its join key. */
	TArray<FString>				JoinKeys;
	/** The last finished discovery. */
	TArray<FWebRTCLanServer>	Servers;
	/** Answers waiting for the beacon. */
	TArray<FWebRTCLanPacket>	Pending;
	/** The searching beacon's last query (its nonce goes into every answer). */
	BYTE						Query[LAN_BEACON_PACKET_HEADER_SIZE];
	UBOOL						bQueryPending;
	UBOOL						bWantDiscovery;
	UBOOL						bDiscoveryPending;
	DOUBLE						LastDiscoveryTime;
	DOUBLE						LastPumpTime;
	/** Hosting: this page's answer and when it was given. */
	TArray<BYTE>				HostAnswer;
	DOUBLE						HostAnswerTime;
	UBOOL						bSaidHostAnswer;

	FWebRTCLanTransport()
	:	bQueryPending( FALSE )
	,	bWantDiscovery( FALSE )
	,	bDiscoveryPending( FALSE )
	,	LastDiscoveryTime( -1000.0 )
	,	LastPumpTime( 0.0 )
	,	HostAnswerTime( -1000.0 )
	,	bSaidHostAnswer( FALSE )
	{
		appMemzero( Query, sizeof(Query) );
	}

	INT JoinKeyIndex( const FString& JoinKey )
	{
		for( INT Index = 0; Index < JoinKeys.Num(); Index++ )
		{
			if( appStricmp( *JoinKeys(Index), *JoinKey ) == 0 )
			{
				return Index;
			}
		}
		return JoinKeys.AddItem( JoinKey );
	}

	/** The synthetic address of a join key: 10.199.0.1 for the first one seen. */
	DWORD AddressFor( const FString& JoinKey )
	{
		return LAN_ADDR_BASE | (DWORD)((JoinKeyIndex( JoinKey ) + 1) & 0xFFFF);
	}

	static FString AddressString( DWORD Address )
	{
		return FString::Printf( TEXT("%i.%i.%i.%i"), (Address >> 24) & 0xFF, (Address >> 16) & 0xFF, (Address >> 8) & 0xFF, Address & 0xFF );
	}

	// FLanBeaconTransport interface.

	virtual UBOOL Init( INT Port )
	{
		debugf( TEXT("[WebRTC-LAN] beacon on port %i: no broadcast in a browser, the page's network driver carries it"), Port );
		return TRUE;
	}

	// Reached from script (FindOnlineGames) and from the host's tick: records only, no call to the glue.
	virtual UBOOL Broadcast( const BYTE* Packet, INT Length )
	{
		if( Length >= LAN_BEACON_PACKET_HEADER_SIZE
		&&	Packet[LAN_BEACON_PACKETTYPE1_OFFSET] == LAN_SERVER_QUERY1 && Packet[LAN_BEACON_PACKETTYPE2_OFFSET] == LAN_SERVER_QUERY2 )
		{
			appMemcpy( Query, Packet, LAN_BEACON_PACKET_HEADER_SIZE );
			bQueryPending = TRUE;
			bWantDiscovery = TRUE;
		}
		else if( Length > LAN_ANSWER_ADDR_OFFSET + 8
		&&	Packet[LAN_BEACON_PACKETTYPE1_OFFSET] == LAN_SERVER_RESPONSE1 && Packet[LAN_BEACON_PACKETTYPE2_OFFSET] == LAN_SERVER_RESPONSE2 )
		{
			HostAnswer.Empty( Length );
			HostAnswer.Add( Length );
			appMemcpy( HostAnswer.GetData(), Packet, Length );
			HostAnswerTime = appSeconds();
			if( !bSaidHostAnswer )
			{
				bSaidHostAnswer = TRUE;
				debugf( TEXT("[WebRTC-LAN] hosting: the game's LAN answer (%i bytes) goes out with the listen status"), Length );
			}
		}
		return TRUE;
	}

	// The online subsystem's tick: discovery is started and polled here.
	virtual INT Receive( BYTE* PacketData, INT BufferSize )
	{
		Pump();
		if( Pending.Num() == 0 )
		{
			return 0;
		}
		const INT Length = Min( Pending(0).Bytes.Num(), BufferSize );
		appMemcpy( PacketData, Pending(0).Bytes.GetData(), Length );
		Pending.Remove( 0 );
		return Length;
	}

	virtual void Close()
	{
		Pending.Empty();
		bQueryPending = FALSE;
		bWantDiscovery = FALSE;
		HostAnswer.Empty();
		HostAnswerTime = -1000.0;
		bSaidHostAnswer = FALSE;
	}

	// Discovery.

	void Pump()
	{
		const DOUBLE Now = appSeconds();
		if( bWantDiscovery && !bDiscoveryPending )
		{
			bWantDiscovery = FALSE;
			if( Now - LastDiscoveryTime >= LAN_DISCOVERY_MIN_INTERVAL )
			{
				LastDiscoveryTime = Now;
				bDiscoveryPending = TRUE;
				// "" = the room this page is on (the glue knows it)
				ue_net_discover_servers( "" );
			}
			else
			{
				AnswerQuery();
			}
		}
		if( bDiscoveryPending && Now - LastPumpTime >= LAN_PUMP_INTERVAL )
		{
			LastPumpTime = Now;
			if( ue_net_is_discovery_done() )
			{
				bDiscoveryPending = FALSE;
				ReadServers();
				AnswerQuery();
			}
		}
	}

	void ReadServers()
	{
		FString Before;
		for( INT Index = 0; Index < Servers.Num(); Index++ )
		{
			Before += Servers(Index).JoinKey + TEXT("|") + Servers(Index).Name + FString::Printf( TEXT("|%i\n"), Servers(Index).Answer.Num() );
		}
		Servers.Empty();
		const INT Count = ue_net_get_server_count();
		INT Skipped = 0;
		for( INT Index = 0; Index < Count; Index++ )
		{
			ANSICHAR NameBuffer[256], JoinKeyBuffer[256], GameTypeBuffer[2048];
			appMemzero( NameBuffer, sizeof(NameBuffer) );
			appMemzero( JoinKeyBuffer, sizeof(JoinKeyBuffer) );
			appMemzero( GameTypeBuffer, sizeof(GameTypeBuffer) );
			if( !ue_net_get_server_info( Index, NameBuffer, sizeof(NameBuffer), JoinKeyBuffer, sizeof(JoinKeyBuffer) ) || !JoinKeyBuffer[0] )
			{
				continue;
			}
			ue_net_get_server_gametype( Index, GameTypeBuffer, sizeof(GameTypeBuffer) );
			const FString GameType = ANSI_TO_TCHAR(GameTypeBuffer);
			const INT TagAt = GameType.InStr( LAN_STATUS_TAG );
			FWebRTCLanServer Server;
			Server.JoinKey = UTF8_TO_TCHAR(JoinKeyBuffer);
			Server.Name = UTF8_TO_TCHAR(NameBuffer);
			// A server without an answer is a game that did not create a LAN session (a URL with ?listen and no
			// online game, or a full one): a real LAN would not list it either.
			if( TagAt < 0 || !Base64Decode( *GameType + TagAt + appStrlen(LAN_STATUS_TAG), Server.Answer ) || Server.Answer.Num() <= LAN_ANSWER_ADDR_OFFSET + 8 )
			{
				Skipped++;
				continue;
			}
			Servers.AddItem( Server );
		}
		FString After;
		for( INT Index = 0; Index < Servers.Num(); Index++ )
		{
			After += Servers(Index).JoinKey + TEXT("|") + Servers(Index).Name + FString::Printf( TEXT("|%i\n"), Servers(Index).Answer.Num() );
		}
		if( After != Before )
		{
			for( INT Index = 0; Index < Servers.Num(); Index++ )
			{
				const FWebRTCLanServer& Server = Servers(Index);
				debugf( TEXT("[WebRTC-LAN] server '%s' join key %s -> %s (answer %i bytes)"), *Server.Name, *Server.JoinKey,
					*AddressString( AddressFor( Server.JoinKey ) ), Server.Answer.Num() );
			}
			debugf( TEXT("[WebRTC-LAN] discovery done: %i LAN game(s), %i other server(s) without a LAN session"), Servers.Num(), Skipped );
		}
	}

	/** Every known server's answer, with the searcher's nonce and the server's synthetic address. */
	void AnswerQuery()
	{
		if( !bQueryPending )
		{
			return;
		}
		bQueryPending = FALSE;
		for( INT Index = 0; Index < Servers.Num(); Index++ )
		{
			const FWebRTCLanServer& Server = Servers(Index);
			FWebRTCLanPacket Packet;
			Packet.Bytes = Server.Answer;
			appMemcpy( &Packet.Bytes(LAN_BEACON_NONCE_OFFSET), &Query[LAN_BEACON_NONCE_OFFSET], 8 );
			const DWORD Address = AddressFor( Server.JoinKey );
			Packet.Bytes(LAN_ANSWER_ADDR_OFFSET + 0) = (Address >> 24) & 0xFF;
			Packet.Bytes(LAN_ANSWER_ADDR_OFFSET + 1) = (Address >> 16) & 0xFF;
			Packet.Bytes(LAN_ANSWER_ADDR_OFFSET + 2) = (Address >> 8) & 0xFF;
			Packet.Bytes(LAN_ANSWER_ADDR_OFFSET + 3) = Address & 0xFF;
			Pending.AddItem( Packet );
		}
	}
};

static FWebRTCLanTransport GWebRTCLan;

void WebRTCLanRegister()
{
	GLanBeaconTransport = &GWebRTCLan;
}

FString WebRTCLanHostStatus()
{
	if( GWebRTCLan.HostAnswer.Num() == 0 || appSeconds() - GWebRTCLan.HostAnswerTime > LAN_HOST_ANSWER_LIFETIME )
	{
		return FString();
	}
	return FString(LAN_STATUS_TAG) + Base64Encode( GWebRTCLan.HostAnswer );
}

UBOOL WebRTCLanJoinKey( const FString& Host, FString& JoinKey )
{
	TArray<FString> Parts;
	Host.ParseIntoArray( &Parts, TEXT("."), FALSE );
	if( Parts.Num() != 4 )
	{
		return FALSE;
	}
	DWORD Address = 0;
	for( INT PartIndex = 0; PartIndex < 4; PartIndex++ )
	{
		if( !Parts(PartIndex).IsNumeric() || appAtoi( *Parts(PartIndex) ) < 0 || appAtoi( *Parts(PartIndex) ) > 255 )
		{
			return FALSE;
		}
		Address = (Address << 8) | (DWORD)appAtoi( *Parts(PartIndex) );
	}
	const INT Index = (INT)(Address & ~LAN_ADDR_MASK) - 1;
	if( (Address & LAN_ADDR_MASK) != LAN_ADDR_BASE || Index < 0 || Index >= GWebRTCLan.JoinKeys.Num() )
	{
		return FALSE;
	}
	JoinKey = GWebRTCLan.JoinKeys(Index);
	return TRUE;
}
