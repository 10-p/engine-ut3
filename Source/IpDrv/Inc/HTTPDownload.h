/*=============================================================================
	HTTPDownload.h: HTTP downloading support functions
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#ifndef UHTTPDownload_H
#define UHTTPDownload_H

#if WITH_UE3_NETWORKING

enum EHTTPState
{
	HTTP_Error,
	HTTP_Initialized,
	HTTP_Resolving,
	HTTP_Resolved,
	HTTP_Connecting,
	HTTP_ReceivingHeader,
	HTTP_ParsingHeader,
	HTTP_ReceivingData,
	HTTP_Closed
};

#define HTTP_GET_COMMAND TEXT("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: UE3-%s\r\nConnection: close\r\n\r\n")
#define HTTP_BUFFER_SIZE 1024
/** The longest header an answer may have */
#define HTTP_MAX_HEADER_SIZE 16384

/**
 * Class for GET-ing a file via HTTP and writing the results into an archive
 */
class FHttpDownload
{
	/** Buffer that we'll read data into */
	TArray<BYTE> ReadBuffer;
	/** How long to wait before bailing out on a connection */
	FLOAT ConnectionTimeout;
	/** The maximum number of redirects to follow before generating an error */
	INT MaxRedirects;
	/** The number of redirects to left before generating an error */
	INT RemainingRedirects;
	/** The current state of the HTTP connection */
	EHTTPState HttpState;
	/** The socket connected to the server we are downloading from */
	FSocket* ServerSocket;
	/** Address that we are connecting to */
	FInternetIpAddr ServerAddr;
	/** An optional override port to use (ignores URL and/or default ports) */
	INT OverrideHttpPort;
	/** DNS resolution of host name if needed */
	FResolveInfo* ResolveInfo;
	/** The set of HTTP headers returned by the server */
	TArray<FString>	Headers;
	/** The time the connection was started */
	FLOAT ConnectionStartTime;
	/** The URL to download from */
	FURL RequestUrl;
	/** The archive to write the downloaded data to */
	FArchive* Archive;
	/** The amount of data left to read for the file */
	INT SizeRemaining;
	/** the wrapper handling package downloading (NULL if not downloading a package) */
	UDownload* PackageDownload;

	/**
	 * Handle resolving an address
	 */
	void StateResolving(void);

	/**
	 * Handle when the address was resolved
	 */
	void StateResolved(void);

	/**
	 * Handle connecting to a server
	 */
	void StateConnecting(void);

	/**
	 * Handle receiving the header after connecting
	 */
	void StateReceivingHeader(void);

	/**
	 * Handle parsing the header after having read the them
	 */
	void StateParsingHeader(void);

	/**
	 * Handle receiving data
	 */
	void StateReceivingData(void);

	/**
	 * Handle the session being closed
	 */
	void StateClosed(void);

	/**
	 * Handle the session having an error
	 */
	void StateError(void);

	/**
	 * Formats a get request and sends it to the web server for processing
	 */
	void SendGetCommand(void);

	/**
	 * Resolves the IP address for the specified host and changes the internal state
	 */
	void ResolveHostIp(void);

	/**
	 * Sets the port based off of the URL or overrides
	 */
	void ResolveHostPort(void);

	/**
	 * Cleans up any outstanding resources
	 */
	void Cleanup(void);

public:
	/**
	 * Sets the vars that control connections for this object
	 *
	 * @param InConnectionTimeout how long to wait for a connection
	 * @param InMaxRedirects the maximum number of redirects to follow
	 * @param InPackageDownload wrapper for downloading a package file (may be NULL)
	 */
	FHttpDownload(FLOAT InConnectionTimeout, INT InMaxRedirects, UDownload* InPackageDownload);

	/**
	 * Cleans up any outstanding resources
	 */
	~FHttpDownload(void)
	{
		Cleanup();
	}

	/**
	 * Starts a download of a file specified by URL. The file is written to the
	 * specified archive as data is received
	 *
	 * @param URL the path to the file to download
	 * @param Ar the archive to write the received data to
	 * @param HttpPort used to specify a port that overrides what is in the URL
	 */
	void DownloadUrl(FURL& Url,FArchive* Ar,INT HttpPort = 0);

	/**
	 * Allows the object to service its state machine and/or network connection
	 *
	 * @param DeltaTime the amount of time that has passed since the last tick
	 */
	void Tick(FLOAT DeltaTime);

	/** @return Gets the current HTTP state of this object */
	inline EHTTPState GetHttpState(void)
	{
		return HttpState;
	}
};

/**
 * Plug-in for the download manage to use when downloading via HTTP
 */
class UHTTPDownload : public UDownload
{
	DECLARE_CLASS(UHTTPDownload,UDownload,CLASS_Transient|CLASS_Config|CLASS_Intrinsic,IpDrv);

#if !XBOX
	// Config.
	FStringNoInit	ProxyServerHost;
	INT				ProxyServerPort;
	INT				MaxRedirection;
	FLOAT			ConnectionTimeout;

	// Variables.
	DOUBLE			LastTickTime;
	FURL			DownloadURL;
	/** Object responsible for downloading files via HTTP */
	FHttpDownload*	Downloader;
	/** Holds the temporary data that is read each tick */
	FBufferArchive	MemoryBuffer;

	// Constructors.
	void StaticConstructor();
	UHTTPDownload();

	// UObject interface.
	void FinishDestroy();
	void Serialize( FArchive& Ar );

	// UDownload Interface.
	virtual void ReceiveFile( UNetConnection* InConnection, INT PackageIndex, const TCHAR *Params, UBOOL InCompression );
	UBOOL TrySkipFile();

	/**
	 * Tick the connection
	 */
	void Tick(void);

#endif
};

#endif	//#if WITH_UE3_NETWORKING

#endif
