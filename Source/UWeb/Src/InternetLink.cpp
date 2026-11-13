/*=============================================================================
	InternetLink.cpp: Unreal Internet Connection Superclass
	Copyright 1998-2011 Epic Games, Inc. All Rights Reserved.

	AInternetLink of Epic's main line of May 2011 (IpDrv/Src/InternetLink.cpp),
	adapted to the retail script of the UWeb package and to this tree's
	FResolveInfo.
=============================================================================*/

/*-----------------------------------------------------------------------------
	Includes.
-----------------------------------------------------------------------------*/

#include "UWeb.h"

#if WITH_UE3_NETWORKING

/*-----------------------------------------------------------------------------
	AInternetLink implementation.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(AInternetLink);

/**
 * Lets go of a host name lookup. It is deleted once its worker thread is done with it;
 * one still being worked on is abandoned and left to the worker.
 */
static void ReleaseResolveInfo( FResolveInfo*& ResolveInfo )
{
	if( ResolveInfo != NULL )
	{
		if( ResolveInfo->Resolved() )
		{
			delete ResolveInfo;
		}
		else
		{
			ResolveInfo->Abandon();
		}
		ResolveInfo = NULL;
	}
}

//
// Constructor.
//
AInternetLink::AInternetLink()
{
	//Socket Init now handled by Subsystem::Initialize()
	LinkMode     = MODE_Text;
	ReceiveMode  = RMODE_Event;
	DataPending  = 0;
	Port         = 0;
	Socket       = NULL;
	RemoteSocket = NULL;
}

//
// Destroy.
//
void AInternetLink::BeginDestroy()
{
	if( Socket != NULL )
	{
		GSocketSubsystem->DestroySocket(Socket);
		Socket = NULL;
	}
	if( RemoteSocket != NULL )
	{
		GSocketSubsystem->DestroySocket(RemoteSocket);
		RemoteSocket = NULL;
	}
	ReleaseResolveInfo( GetResolveInfo() );
	Super::BeginDestroy();
}

//
// Time passing.
//
UBOOL AInternetLink::Tick( FLOAT DeltaTime, enum ELevelTick TickType )
{
	UBOOL Result = Super::Tick( DeltaTime, TickType );

	if( GetResolveInfo() && GetResolveInfo()->Resolved() )
	{
		// The lookup is taken off the link before the script events, which may start another one.
		FResolveInfo* ResolveInfo = GetResolveInfo();
		GetResolveInfo() = NULL;

		// GetHostByName returns the platform's error code, which FResolveInfo does not always turn into an error string.
		if( ResolveInfo->GetError() || ResolveInfo->ErrorCode != SE_NO_ERROR )
		{
			// AInternetLink name resolution just now failed.
			debugf( NAME_Log, TEXT("AInternetLink Resolve failed: %s"),
				ResolveInfo->GetError() ? ResolveInfo->GetError() : GSocketSubsystem->GetSocketError(ResolveInfo->ErrorCode) );
			delete ResolveInfo;
			eventResolveFailed();
		}
		else
		{
			// Host name resolution just now succeeded.
			FIpAddr ResolvedAddr(ResolveInfo->GetAddr());
			debugf( TEXT("Resolved %s (%s)"), *ResolveInfo->GetHostName(), *ResolvedAddr.ToString(TRUE) );
			delete ResolveInfo;
			eventResolved( ResolvedAddr );
		}
	}

	return Result;
}

//
// IsDataPending: Returns true if data is pending.
//
UBOOL AInternetLink::IsDataPending()
{
	if ( DataPending ) {

		return TRUE;
	}

	return FALSE;
}

//
// ParseURL: Parses an Unreal URL into its component elements.
// Returns false if the URL was invalid.
//
UBOOL AInternetLink::ParseURL(const FString& URL,FString& Addr,INT& PortNum,FString& LevelName,FString& EntryName)
{
	FURL TheURL( 0, *URL, TRAVEL_Absolute );
	Addr   = TheURL.Host;
	// As in retail: the URL's port goes to the link's Port member, and PortNum is left as the caller passed it.
	Port   = TheURL.Port;
	LevelName = TheURL.Map;
	EntryName = TheURL.Portal;

	return TRUE;
}

//
// Resolve a domain or dotted IP.
// Nonblocking operation.
// Triggers Resolved event if successful.
// Triggers ResolveFailed event if unsuccessful.
//
void AInternetLink::Resolve(const FString& Domain)
{
	// If not, start asynchronous name resolution.
	UBOOL bIsValidIp = FALSE;
	// See if the IP needs a DNS look up or not
	FInternetIpAddr Result;
	Result.SetIp(*Domain,bIsValidIp);
	// If the IP address was valid we don't need to resolve
	if (bIsValidIp)
	{
		// Resolve info is not needed here
		ReleaseResolveInfo( GetResolveInfo() );

		// Immediate success.
		Result.SetPort(0);
		eventResolved( Result.GetAddress() );
	}
	// The broadcast address reads as an invalid one and is not a host name either; a name FResolveInfo has no room for cannot be looked up.
	else if( Domain == TEXT("255.255.255.255") || Domain.Len() >= (INT)ARRAY_COUNT(((FResolveInfo*)NULL)->HostName) )
	{
		// Immediate failure.
		eventResolveFailed();
	}
	else
	{
		// Otherwise kick off a DNS lookup (async), in place of any lookup still pending.
		// Success or failure will be called from Tick().
		ReleaseResolveInfo( GetResolveInfo() );
		GetResolveInfo() = new FResolveInfo( *Domain );
		debugf(NAME_DevNet,TEXT("Performing DNS lookup for %s"),*Domain);
	}
}

//
// Convert IP address to string.
//
FString AInternetLink::IpAddrToString(FIpAddr Arg)
{
	return Arg.ToString(TRUE);
}

//
// Convert string to an IP address.
//
UBOOL AInternetLink::StringToIpAddr(const FString& Str,FIpAddr& Addr)
{
	UBOOL bIsValidIp = FALSE;
	FInternetIpAddr Result;
	Result.SetIp(*Str,bIsValidIp);
	if (bIsValidIp)
	{
		// The port comes back as 0.
		Result.SetPort(0);
		Addr = Result.GetAddress();
	}
	return bIsValidIp;
}

//
// Return most recent Winsock error.
//
INT AInternetLink::GetLastError()
{
	return GSocketSubsystem->GetLastErrorCode();
}


//
// Return the local IP address
//
void AInternetLink::GetLocalIP(FIpAddr& Arg)
{
	FInternetIpAddr LocalAddr;

	GSocketSubsystem->GetLocalHostAddr( *GLog, LocalAddr );
	Arg = LocalAddr.GetAddress();
}

#endif	//#if WITH_UE3_NETWORKING
