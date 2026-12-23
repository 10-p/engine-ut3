/*============================================================================
	UnSocket.cpp: Common interface for WinSock and BSD sockets.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
============================================================================*/

#include "UnIpDrv.h"

#if WITH_UE3_NETWORKING

/** The global socket subsystem pointer */
FSocketSubsystem* GSocketSubsystem = NULL;

/*----------------------------------------------------------------------------
	Resolve.
----------------------------------------------------------------------------*/

FResolveInfo::FResolveInfo(const TCHAR* InHostName) :
	Error(NULL),
	ErrorCode(0),
    bWasResolved(FALSE),
	bShouldAbandon(FALSE)
{
	ErrorBuffer[0] = '\0';
	// A name longer than any DNS name is cut, and does not resolve.
	const INT NameLen = Min<INT>(appStrlen(InHostName), ARRAY_COUNT(HostName) - 1);
	appMemcpy(HostName, TCHAR_TO_ANSI(InHostName), NameLen);
	HostName[NameLen] = 0;
	if (GThreadPool != NULL)
	{
		// Queue this to our worker thread(s) for resolving
		GThreadPool->AddQueuedWork(this);
	}
}

/**
 * Called by a thread from the thread pool. Does host name resolution asynchronously
 */
void FResolveInfo::DoWork(void)
{
	Addr.SetIp(0);
	INT AttemptCount = 0;
	// Make up to 3 attempts to resolve it
	do 
	{
		ErrorCode = GSocketSubsystem->GetHostByName(HostName,Addr);
		if (IsSocketError(ErrorCode))
		{
			if (ErrorCode == SE_HOST_NOT_FOUND || ErrorCode == SE_NO_DATA)
			{
				// Force a failure
				AttemptCount = 3;
			}
		}
	}
	while (IsSocketError(ErrorCode) && AttemptCount < 3 && bShouldAbandon == FALSE);
}

/**
 * Tells the consumer thread that the resolve is done
 */ 
void FResolveInfo::Dispose(void)
{
	if (IsSocketError(ErrorCode))
	{
		appSprintf(ErrorBuffer, TEXT("Can't find host %s (%s)"), ANSI_TO_TCHAR(HostName),GSocketSubsystem->GetSocketError(ErrorCode));
		// Allow other threads to see this buffer in an atomic operation
		appInterlockedCompareExchangePointer((void**)&Error,ErrorBuffer,NULL);
	}

	// Atomicly update our "done" flag
	appInterlockedExchange((INT*)&bWasResolved,TRUE);
}

//
// FSocketData functions
//

FString FSocketData::GetString( UBOOL bAppendPort )
{
	return Addr.ToString(bAppendPort);
}

void FSocketData::UpdateFromSocket(void)
{
	if (Socket != NULL)
	{
		Addr = Socket->GetAddress();
		Addr.GetPort(Port);
	}
}

//
// FIpAddr functions
//

/**
 * Constructs an ip address from an internet ip address
 *
 * @param InternetIpAddr the ip address to get host order info from
 */
FIpAddr::FIpAddr(const FInternetIpAddr& SockAddr)
{
	const FIpAddr New = SockAddr.GetAddress();
	Addr = New.Addr;
	Port = New.Port;
}

/**
 * Converts this address into string form. Optionally including the port info
 *
 * @param bShowPort whether to append the port number or not
 *
 * @return A new string object with the ip address data in it
 */
FString FIpAddr::ToString( UBOOL bAppendPort ) const
{
	// Get the individual bytes
	const INT A = (Addr >> 24) & 0xFF;
	const INT B = (Addr >> 16) & 0xFF;
	const INT C = (Addr >> 8) & 0xFF;
	const INT D = Addr & 0xFF;
	if (bAppendPort)
	{
		return FString::Printf(TEXT("%i.%i.%i.%i:%i"),A,B,C,D,Port);
	}
	else
	{
		return FString::Printf(TEXT("%i.%i.%i.%i"),A,B,C,D);
	}
}

/**
 * Builds an internet address from this host ip address object
 */
FInternetIpAddr FIpAddr::GetSocketAddress(void) const
{
	FInternetIpAddr Result;
	Result.SetIp(Addr);
	Result.SetPort(Port);
	return Result;
}

#endif	//#if WITH_UE3_NETWORKING
