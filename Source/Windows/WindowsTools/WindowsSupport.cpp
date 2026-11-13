/*=============================================================================
	WindowsTools/WindowsSupport.cpp: Windows platform support.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/ 

#define NON_UE3_APPLICATION

#include "Common.h"
#include "StringUtils.h"
#include "../../IpDrv/Inc/GameType.h"
#include "../../IpDrv/Inc/DebugServerDefs.h"
#include "ByteStreamConverter.h"
#include "WindowsTarget.h"
#include "CriticalSection.h"
#include "NetworkManager.h"

//forward declaration
void DebugOutput(const char* Buffer);

/**
 *	Simplified Windows support to be used for sending and receiving messages.
 *	Used for Debug Channel for PC.
 */
class CWindowsSupport
#ifndef TESTING_WINDOWS_TOOLS
	: public FConsoleSupport
#endif
{
protected:
	FNetworkManager NetworkManager;

public:
	CWindowsSupport()
	{
	}

	inline void SetTTYCallBack(TTYEventCallbackPtr Callback) { NetworkManager.SetTTYCallback(Callback); }

	void Initialize(const wchar_t* /*GameName*/, const wchar_t* /*Configuration*/)
	{
		// Do nothing
	}

	const wchar_t* GetConsoleName()
	{
		return L"PC";
	}

	unsigned int GetIPAddress(int TargetIndex)
	{
		TargetPtr Target = NetworkManager.GetTargetByIndex(TargetIndex);
		if (!Target)
		{
			return 0;
		}

		return Target->UDPClient.GetIP();
	}
	
	bool GetIntelByteOrder()
	{
		return true;
	}

	int GetNumTargets()
	{
		// Do the network initialization (if needed)
		NetworkManager.Initialize();

		// Search for available targets
		NetworkManager.DetermineTargets();

		return NetworkManager.GetNumberOfTargets();
	}

	const wchar_t* GetTargetName(int TargetIndex)
	{
		TargetPtr Target = NetworkManager.GetTargetByIndex(TargetIndex);
		if(!Target)
		{
			return NULL;
		}

		return Target->Name.c_str();
	}

	const wchar_t* GetTargetComputerName(int TargetIndex)
	{
		TargetPtr Target = NetworkManager.GetTargetByIndex(TargetIndex);
		
		if(!Target)
		{
			return NULL;
		}

		return Target->ComputerName.c_str();
	}

	const wchar_t* GetTargetGameName(int TargetIndex)
	{
		TargetPtr Target = NetworkManager.GetTargetByIndex(TargetIndex);
		
		if(!Target)
		{
			return NULL;
		}

		return Target->GameName.c_str();
	}

	const wchar_t* GetTargetGameType(int TargetIndex)
	{
		TargetPtr Target = NetworkManager.GetTargetByIndex(TargetIndex);
		
		if(!Target)
		{
			return NULL;
		}

		return Target->GameTypeName.c_str();
	}

	bool PlatformNeedsToCopyFiles()
	{
		return false;
	}

	int ConnectToTarget(const wchar_t* TargetName)
	{
		return NetworkManager.ConnectToTarget(TargetName);
	}

	void DisconnectFromTarget(int TargetIndex)
	{
		NetworkManager.DisconnectTargetByIndex(TargetIndex);
	}

	bool Reboot(int /*TargetIndex*/)
	{
		return false;
	}

	bool RebootAndRun(int /*TargetIndex*/, const wchar_t* /*Configuration*/, const wchar_t* /*BaseDirectory*/, const wchar_t* /*GameName*/, const wchar_t* /*URL*/)
	{
		return false;
	}

	bool RunGame(const wchar_t* /*MapName*/, const wchar_t* /*URL*/, wchar_t* /*OutputConsoleCommand*/, int /*CommandBufferSize*/)
	{
		return false;
	}

#ifndef TESTING_WINDOWS_TOOLS
	EConsoleState GetConsoleState(int TargetIndex)
	{
		TargetPtr Target = NetworkManager.GetTargetByIndex(TargetIndex);

		if(!Target)
		{
			return CS_NotRunning;
		}

		return CS_Running;
	}
#endif
	void ResolveAddressToString(unsigned int Address, wchar_t* OutString, int OutLength)
	{
		swprintf_s(OutString, OutLength, L"%s", ToWString(inet_ntoa(*(in_addr*) &Address)).c_str());
	}

	/** TargetIndex is currently disregarded and CurrentTarget is used instead. */
	void SendConsoleCommand(int TargetIndex, const wchar_t* Command)
	{
		if(!Command || wcslen(Command) == 0)
		{
			return;
		}

		TargetPtr Target = NetworkManager.GetCurrentTarget();

		if(Target)
		{
			NetworkManager.SendToConsole(Target->TargetIndex, EDebugServerMessageType_ClientText, ToString(Command));
		}
	}

#ifndef TESTING_WINDOWS_TOOLS
	FConsoleSoundCooker* GetGlobalSoundCooker()
	{
		return NULL;
	}

	FConsoleTextureCooker* GetGlobalTextureCooker()
	{
		return NULL;
	}
#endif
};

/// Output used for debugging WindowsTools only
#ifdef TESTING_WINDOWS_TOOLS
void DebugOutput(const char* Buffer)
{
	static FILE* DebugFile = NULL;

	OutputDebugString(Buffer);

	const errno_t Result = fopen_s(&DebugFile, "WindowsTools Debug Log.txt", !DebugFile ? "w" : "a");
	if (Result != 0)
	{
		return;
	}

	fprintf(DebugFile, Buffer);
	fclose(DebugFile);
}
#else
void DebugOutput(const char*) {}
#endif

CWindowsSupport WindowsSupport;
CONSOLETOOLS_API FConsoleSupport* GetConsoleSupport()
{
	return &WindowsSupport;
}

/**
 * Sets the event handler for TTY output events.
 *
 * @param	Callback	The pointer to the function that will receive the event notifications.
 */
CONSOLETOOLS_API void SetTTYCallBack(TTYEventCallbackPtr Callback)
{
	WindowsSupport.SetTTYCallBack(Callback);
}
