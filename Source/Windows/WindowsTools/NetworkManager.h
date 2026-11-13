/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#ifndef _NETWORKMANAGER_H_
#define _NETWORKMANAGER_H_

#include <map>
#include "Common.h"
#include "CriticalSection.h"
#include "Socket.h"
#include "WindowsTarget.h"

//forward declarations
enum EDebugServerMessageType;

typedef FReferenceCountPtr<CWindowsTarget> TargetPtr;
typedef map<unsigned int, TargetPtr> TargetMap;

/**
 * This class contains all of the network code for interacting with windows targets.
 */
class FNetworkManager
{
public:
	FNetworkManager();
	~FNetworkManager();

	/**
	 * Initalizes winsock and the FNetworkManager instance.
	 */
	void Initialize();

	/**
	 * Cleans up winsock and all of the resources allocated by the FNetworkManager instance.
	 */
	void Cleanup();

	/**
	 * Retrieves a target with the specified IP Address.
	 *
	 * @param	Address		The address of the target to retrieve.
	 * @return	NULL if the target could not be found, otherwise a valid reference pointer.
	 */
	TargetPtr GetTarget(const sockaddr_in &Address);

	/**
	 * Retrieves a target with the specified IP Address.
	 *
	 * @param	Address		The address of the target to retrieve.
	 * @return	NULL if the target could not be found, otherwise a valid reference pointer.
	 */
	TargetPtr GetTarget(const unsigned int Address);

	/**
	 * Retrieves a target at the specified index in TargetsArray.
	 *
	 * @param	Index		The index of the target to retrieve.
	 * @return	NULL if the target could not be found, otherwise a valid reference pointer.
	 */
	TargetPtr GetTargetByIndex(int Index);

	/**
	 * Connects to the target with the specified name.
	 *
	 * @param	TargetName		The name of the target to connect to.
	 * @return	The index of the target that was connected to or -1 to indicate failure.
	 *			Presently 0 is the only value ever returned as CurrentTarget points to the currently connected target and the index is only to maintain compatability with UnrealConsole.
	 */
	int ConnectToTarget(const wchar_t* TargetName);

	/**
	 * Returns the number of targets available.
	 */
	int GetNumberOfTargets();

	/**
	 * Exists for compatability with UnrealConsole. Index is disregarded and CurrentTarget is disconnected if it contains a valid pointer.
	 *
	 * @param	Index		Currently not used.
	 */
	void DisconnectTargetByIndex(int Index);
	
	/**
	 *	Sends message using given UDP client.
	 *	@param TargetIndex client to send message to
	 *	@param MessageType sent message type
	 *	@param Message actual text of the message
	 *	@return true on success, false otherwise
	 */
	bool SendToConsole(int TargetIndex, const EDebugServerMessageType MessageType, const string& Message = "");

	/**
	 *	Attempts to determine available targets.
	 */
	void DetermineTargets();

	// accessors
	inline TargetPtr GetCurrentTarget() { return CurrentTarget; }
	inline void SetTTYCallback(TTYEventCallbackPtr Callback) { TTYCallback = Callback; }

private:
	/**
	 * The callback for IOCP worker threads. Handles IO events for the targets.
	 *
	 * @param	Data	A pointer to the owning FNetworkManager instance.
	 */
	static unsigned int __stdcall WorkerThreadProc(void *Data);

	/**
	 * Adds a target to the list of targets.
	 *
	 * @param	Address		The address of the target being added.
	 * @return	A reference pointer to the new target.
	 */
	TargetPtr AddTarget(const sockaddr_in& Address);

	/**
	 * Removes the target with the specified address.
	 *
	 * @param	Address		The address of the target to be removed.
	 */
	void RemoveTarget(u_long Address);

	/**
	 * Removes the target with the index in TargetsArray.
	 *
	 * @param	Index		The index of the target to be removed.
	 */
	void RemoveTargetByIndex(int Index);

	/**
	 * Removes the targets that have not been active for a period of time.
	 */
	void RemoveTimeExpiredTargets();

	/**
	 * Triggers the TTY callback for outputting a message.
	 *
	 * @param	Data	The message to be output.
	 * @param	Length	The size in bytes of the buffer pointed to by Data.
	 */
	void NotifyTTYCallback(BYTE* Data, int Length);

	/**
	 * Triggers the TTY callback for outputting a message.
	 *
	 * @param	Channel	The channel the message is occuring on.
	 * @param	Text	The message to be displayed.
	 */
	void NotifyTTYCallback(const string &Channel, const string &Text);

	/**
	 * Handles a packet.
	 *
	 * @param	Data				The packet data.
	 * @param	BytesRecv			The size of the packet data.
	 * @param	Target				The target that received the packet.
	 */
	void HandlePacket(char* Data, const int BytesRecv, TargetPtr& Target);

	/**
	 * Parses packet data for a message.
	 *
	 * @param	TCPData				The packet data.
	 * @param	TCPDataSize			The size of the packet data.
	 * @param	ChannelEnum			Receives the channel the packet is operating on.
	 * @param	Text				Receives the text of the message.
	 * @param	NumBytesConsumed	The number of bytes read.
	 */
	bool CheckForCompleteMessage(char* TCPData, const int TCPDataSize, int& ChannelEnum, string& Text, int& NumBytesConsumed) const;

	/**
	 *	Attempts to receive (and dispatch) messages from given client.
	 *	@param Client client to attempt to receive message from
	 *	@param AttemptsCount no. attempts (between each fixed miliseconds waiting happens)
	 */
	void ReceiveMessages(FSocket& UDPClient, int AttemptsCount);

	/**
	 *	Attempts to receive message from given UDP client.
	 *	@param Client client to receive message from
	 *	@param MessageType received message type
	 *	@param Data received message data
	 *	@param DataSize received message size
	 *	@return true on success, false otherwise
	 */
	bool ReceiveFromConsole(FSocket& Client, EDebugServerMessageType& MessageType, char*& Data, int& DataSize, sockaddr_in& SenderAddress);

	/**
	 *	Sends message using given UDP client.
	 *	@param Client client to send message to
	 *	@param MessageType sent message type
	 *	@param Message actual text of the message
	 *	@return true on success, false otherwise
	 */
	bool SendToConsole(FSocket& Client, const EDebugServerMessageType MessageType, const string& Message = "");

	/** Handle to the IO completion port. */
	HANDLE IOCompletionPort;
	/** Handle for triggering the cleanup event for IOCP worker threads. */
	HANDLE ThreadCleanupEvent;
	/** True if the FNetworkManager instance has been initialized. */
	bool bInitialized;
	/** Information about the system. */
	SYSTEM_INFO SysInfo;
	/** The currently active target. */
	TargetPtr CurrentTarget;
	/** The callback for TTY notifications. */
	TTYEventCallbackPtr TTYCallback;
	/** A map of targets. */
	TargetMap Targets;
	/** A list of targets. */
	vector<TargetPtr> TargetsArray;
	/** Synch object for accessing the target map/list. */
	FCriticalSection TargetsLock;
	/** Array of handles to IOCP worker threads. */
	vector<HANDLE> WorkerThreads;

	/** Used to broadcast 'server announce' message. */
	FSocket Broadcaster;
	/** Used to receive 'server response' from server. */
	FSocket ServerResponseListener;
	/** Used to receive messages from server. */
	FSocket MessageReceiver;
};

#endif
