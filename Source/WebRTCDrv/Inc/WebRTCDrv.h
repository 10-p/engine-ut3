/*=============================================================================
	WebRTCDrv.h: the browser's network driver (web build only). Engine packets travel over the front end's WebRTC
	data channels, which the glue opens reliable and ordered: a packet is lost only while a pipe is down and the
	glue reconnects, and the engine's own acks and resends run on top of it. The transport lives in the front end
	(@ufront/glue); the engine reaches it through the ue_net_* imports of vendor/glue/ue_abi.h, which
	vendor/glue/net-shim.js forwards. The design is engine-uc2's and engine-ut2004's WebRTCDrv, on UE3's net driver.
=============================================================================*/

#ifndef _INC_WEBRTCDRV
#define _INC_WEBRTCDRV

#include "Engine.h"
#include "UnNet.h"

#ifndef __EMSCRIPTEN__
#error WebRTCDrv is built for the web only (Source/WebRTCDrv/CMakeLists.txt); native builds use IpDrv.TcpNetDriver.
#endif

// The frozen C ABI (the front end's docs/02-abi-contract.md), version 2: ue_net_init_listen takes
// "<room>/<server name>", ue_net_connect "<peerPrefix>-<room>_<serverSlug>-srv".
#include "ue_abi.h"

/*-----------------------------------------------------------------------------
	UWebRTCConnection: one data channel (a glue connection id) as a UNetConnection.
-----------------------------------------------------------------------------*/

class UWebRTCConnection : public UNetConnection
{
	DECLARE_CLASS(UWebRTCConnection,UNetConnection,CLASS_Config|CLASS_Transient|CLASS_Intrinsic,WebRTCDrv)

	/** The glue's connection id; -1 = detached (a newer client driver owns the one client slot). */
	INT		WebRTCConnId;
	UBOOL	OpenedLocally;

	/** As UTcpipConnection's, without an address: the glue's connection id names the peer. */
	void InitWebRTCConnection( UNetDriver* InDriver, INT InWebRTCConnId, EConnectionState InState, UBOOL InOpenedLocally, const FURL& InURL );

	// UNetConnection interface.
	virtual void CleanUp();
	virtual void LowLevelSend( void* Data, INT Count );
	virtual FString LowLevelGetRemoteAddress();
	virtual FString LowLevelDescribe();
};

/*-----------------------------------------------------------------------------
	UWebRTCNetDriver.
-----------------------------------------------------------------------------*/

class UWebRTCNetDriver : public UNetDriver
{
	DECLARE_CLASS(UWebRTCNetDriver,UNetDriver,CLASS_Transient|CLASS_Config|CLASS_Intrinsic,WebRTCDrv)

	FString		RoomName;			// client: the join key it dialled; listen server: the room= option
	FString		ServerName;			// listen server: the name the peer id is built from
	UBOOL		bIsListenServer;
	UBOOL		bDetached;			// a newer client driver took the one client transport slot
	TArray<INT>	ParkedAccepts;		// incoming pipes the world told us to IGNORE (not refuse)
	DOUBLE		LastStatusPush;
	FString		LastStatusSaid;		// the status as last logged (logged when it changes)

	// UNetDriver interface.
	virtual UBOOL InitConnect( FNetworkNotify* InNotify, const FURL& ConnectURL, FString& Error );
	virtual UBOOL InitListen( FNetworkNotify* InNotify, FURL& LocalURL, FString& Error );
	virtual void TickDispatch( FLOAT DeltaTime );
	virtual FString LowLevelGetNetworkNumber();
	virtual void LowLevelDestroy();

	// UWebRTCNetDriver interface.
	UWebRTCConnection* GetServerConnection();
	void NormalizeConfigDefaults( const TCHAR* Context );
	void PushListenStatus();
};

/*-----------------------------------------------------------------------------
	The LAN search (WebRTCLan.cpp).
-----------------------------------------------------------------------------*/

/** Gives IpDrv's FLanBeacon this package's transport. */
void WebRTCLanRegister();
/** Hosting: " lan:<the game's LAN answer in base64>" for the status's game-type field, or empty. */
FString WebRTCLanHostStatus();
/** The join key behind a synthetic LAN address the search handed out ("10.199.0.N"). */
UBOOL WebRTCLanJoinKey( const FString& Host, FString& JoinKey );

#endif // _INC_WEBRTCDRV
