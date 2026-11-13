/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "OnlineSubsystemLive.h"

#if WITH_UE3_NETWORKING

FSocketSubsystemLive SocketSubsystem;

#if !WITH_PANORAMA
/** Starts up the socket subsystem */
void appSocketInit(void)
{
	GSocketSubsystem = &SocketSubsystem;
	FString Error;
	if (GSocketSubsystem->Initialize(Error) == FALSE)
	{
		debugf(NAME_Init,TEXT("Failed to initialize socket subsystem: (%s)"),*Error);
	}
}
#endif

/**
 * Does Xenon platform initialization of the sockets library
 *
 * @param Error a string that is filled with error information
 *
 * @return TRUE if initialized ok, FALSE otherwise
 */
UBOOL FSocketSubsystemLive::Initialize(FString& Error)
{
	if (bTriedToInit == FALSE)
	{
		bTriedToInit = TRUE;
		// Determine if we should use VDP or not
#if	!FINAL_RELEASE
		if (GConfig != NULL)
		{
			// Figure out if VDP is enabled or not
			GConfig->GetBool(SOCKET_API,TEXT("bUseVDP"),bUseVDP,GEngineIni);
			// Figure out if secure connection is enabled or not
			GConfig->GetBool(SOCKET_API,TEXT("bUseSecureConnections"),bUseSecureConnections,GEngineIni);
		}
#else
		#pragma message("Forcing VDP packets to on")
		// Force encryption and voice packets being appended without it
		bUseVDP = TRUE;
		bUseSecureConnections = TRUE;
#endif
		XNetStartupParams XNParams;
		appMemzero(&XNParams,sizeof(XNetStartupParams));
		XNParams.cfgSizeOfStruct = sizeof(XNetStartupParams);
#if	!FINAL_RELEASE && !WITH_PANORAMA// The final library should enforce this, but to be sure...
		if (bUseSecureConnections == FALSE)
		{
			XNParams.cfgFlags = XNET_STARTUP_BYPASS_SECURITY;
		}
#else
		#pragma message("Using secure socket layer")
		#pragma message("This means a Live client cannot talk to a non-Live server/client that isn't using LSP")
#endif
		// Don't cause runtime allocations
		XNParams.cfgFlags |= XNET_STARTUP_ALLOCATE_MAX_DGRAM_SOCKETS |
			XNET_STARTUP_ALLOCATE_MAX_STREAM_SOCKETS;
		if (GConfig != NULL)
		{
			// Read the values from the INI file
			INT Value;
			if (GConfig->GetInt(SOCKET_API,TEXT("MaxDgramSockets"),Value,GEngineIni))
			{
				XNParams.cfgSockMaxDgramSockets = (BYTE)Clamp(Value,0,256);
			}
			if (GConfig->GetInt(SOCKET_API,TEXT("MaxStreamSockets"),Value,GEngineIni))
			{
				XNParams.cfgSockMaxStreamSockets = (BYTE)Clamp(Value,0,256);
			}
			if (GConfig->GetInt(SOCKET_API,TEXT("DefaultRecvBufsizeInK"),Value,GEngineIni))
			{
				XNParams.cfgSockDefaultRecvBufsizeInK = (BYTE)Clamp(Value,0,256);
			}
			if (GConfig->GetInt(SOCKET_API,TEXT("DefaultSendBufsizeInK"),Value,GEngineIni))
			{
				XNParams.cfgSockDefaultSendBufsizeInK = (BYTE)Clamp(Value,0,256);
			}
		}
		// Do the Xenon preinitialization
		INT ErrorCode = XNetStartup(&XNParams);
		if (ErrorCode == 0)
		{
			WSADATA WSAData;
			// Init WinSock
			if (WSAStartup(0x0101,&WSAData) == 0)
			{
				// Now init Live
				DWORD LiveInit = XOnlineStartup();
				if (LiveInit == ERROR_SUCCESS)
				{
					GIpDrvInitialized = TRUE;
					debugf(NAME_Init,
						TEXT("%s: version %i.%i (%i.%i), MaxSocks=%i, MaxUdp=%i"),
						SOCKET_API,
						WSAData.wVersion >> 8,WSAData.wVersion & 0xFF,
						WSAData.wHighVersion >> 8,WSAData.wHighVersion & 0xFF,
						WSAData.iMaxSockets,WSAData.iMaxUdpDg);
				}
				else
				{
					Error = FString::Printf(TEXT("XOnlineStartup() failed with 0x%X"),LiveInit);
					debugf(NAME_Init,*Error);
				}
			}
		}
		else
		{
			Error = FString::Printf(TEXT("XNetStartup() failed with 0x%X"),GetLastError());
			debugf(NAME_Init,*Error);
		}
	}
	return GIpDrvInitialized;
}

/**
 * Performs Xenon & Live specific socket subsystem clean up
 */
void FSocketSubsystemLive::Destroy(void)
{
	// Shut Live down first
	XOnlineCleanup();
	// Then the sockets layer
	WSACleanup();
	// Finally the secure layer
	XNetCleanup();
	GIpDrvInitialized = FALSE;
}

/**
 * Creates a data gram socket. Creates either a UDP or VDP socket based
 * upon the INI configuration
 *
 * @param bForceUDP overrides any platform specific protocol with UDP instead
 *
 * @return the new socket or NULL if failed
 */
FSocket* FSocketSubsystemLive::CreateDGramSocket(UBOOL bForceUDP)
{
	INT Protocol = bUseVDP == TRUE && bForceUDP == FALSE ? IPPROTO_VDP : IPPROTO_UDP;
	// Create a socket with the configured protocol support
	SOCKET Socket = socket(AF_INET,SOCK_DGRAM,Protocol);
	return Socket != INVALID_SOCKET ? new FSocketWin(Socket,SOCKTYPE_Datagram) : NULL;
}

/**
 * Does a DNS look up of a host name
 *
 * @param HostName the name of the host to look up
 * @param Addr the address to copy the IP address to
 */
INT FSocketSubsystemLive::GetHostByName(ANSICHAR* HostName,FInternetIpAddr& Addr)
{
	appMemzero(&Addr,sizeof(in_addr));
	XNDNS* Xnds = NULL;
	// Kick off a DNS lookup. This is non-blocking
	INT ErrorCode = XNetDnsLookup(HostName,NULL,&Xnds);
	if (ErrorCode == 0 && Xnds != NULL)
	{
		// While we are waiting for the results to come back, sleep to let
		// other threads run
		while (Xnds->iStatus == WSAEINPROGRESS)
		{
			appSleep(0.1f);
		}
		// It's done with the look up, so validate the results
		if (Xnds->iStatus == 0)
		{
			// Make sure it found some entries
			if (Xnds->cina > 0)
			{
				// Copy the address
				Addr.SetIp(Xnds->aina[0]);
			}
			else
			{
				ErrorCode = WSAHOST_NOT_FOUND;
			}
		}
		// Free the dns structure
		XNetDnsRelease(Xnds);
	}
	return ErrorCode;
}

/**
 * Determines the name of the local machine
 *
 * @param HostName the string that receives the data
 *
 * @return TRUE if successful, FALSE otherwise
 */
UBOOL FSocketSubsystemLive::GetHostName(FString& HostName)
{
	HostName = appComputerName();
	return TRUE;
}

/**
 * Uses the secure libs to look up the host address
 *
 * @param Out the output device to log messages to
 * @param HostAddr the out param receiving the host address
 *
 * @return always TRUE
 */
UBOOL FSocketSubsystemLive::GetLocalHostAddr(FOutputDevice& Out,
	FInternetIpAddr& HostAddr)
{
	XNADDR XnAddr;
	appMemzero(&XnAddr,sizeof(XNADDR));
	while (XNetGetTitleXnAddr(&XnAddr) == XNET_GET_XNADDR_PENDING)
	{
		appSleep(0.1f);
	}
	HostAddr.SetIp(XnAddr.ina);
	static UBOOL First = TRUE;
	if (First)
	{
		First = FALSE;
		debugf(NAME_Init, TEXT("%s: I am %s (%s)"), SOCKET_API, appComputerName(), *HostAddr.ToString(TRUE) );
	}
	return TRUE;
}

#endif	//#if WITH_UE3_NETWORKING
