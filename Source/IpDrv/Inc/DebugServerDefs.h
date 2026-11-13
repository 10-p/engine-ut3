/*=============================================================================
	DebugServerDefs.h: wire constants of the debug channel between the engine and the Unreal Console tool.

	Epic's file is not part of the source drop. The names are the ones the engine and Windows/WindowsTools use;
	the port numbers and message tags here are this port's own.
=============================================================================*/

#ifndef __DEBUGSERVERDEFS_H__
#define __DEBUGSERVERDEFS_H__

/** UDP port the engine listens on for console announcements and connection requests. */
const int DefaultDebugChannelReceivePort = 13500;
/** UDP port the console listens on for the engine's answers. */
const int DefaultDebugChannelSendPort = 13501;
/** TCP port the engine listens on for a console's commands. */
const int DefaultDebugChannelListenPort = 13502;
/** UDP port the console listens on for the engine's log output. */
const int DefaultDebugChannelTrafficPort = 13503;

/** Every message starts with a tag of this many characters. */
const int DebugServerMessageTypeNameLength = 2;

enum EDebugServerMessageType
{
	EDebugServerMessageType_Unknown = 0,
	EDebugServerMessageType_ServerAnnounce,
	EDebugServerMessageType_ServerResponse,
	EDebugServerMessageType_ServerDisconnect,
	EDebugServerMessageType_ServerTransmission,
	EDebugServerMessageType_ClientConnect,
	EDebugServerMessageType_ClientDisconnect,
	EDebugServerMessageType_ClientText,
	EDebugServerMessageType_Max
};

inline const char* ToString( const EDebugServerMessageType Type )
{
	switch( Type )
	{
	case EDebugServerMessageType_ServerAnnounce:		return "SA";
	case EDebugServerMessageType_ServerResponse:		return "SR";
	case EDebugServerMessageType_ServerDisconnect:		return "SD";
	case EDebugServerMessageType_ServerTransmission:	return "ST";
	case EDebugServerMessageType_ClientConnect:			return "CC";
	case EDebugServerMessageType_ClientDisconnect:		return "CD";
	case EDebugServerMessageType_ClientText:			return "CT";
	default:											return "UN";
	}
}

inline EDebugServerMessageType ToDebugServerMessageType( const char* Tag )
{
	for( int Type=EDebugServerMessageType_Unknown+1; Type<EDebugServerMessageType_Max; Type++ )
	{
		const char* Name = ToString( (EDebugServerMessageType)Type );
		if( Tag[0] == Name[0] && Tag[1] == Name[1] )
		{
			return (EDebugServerMessageType)Type;
		}
	}
	return EDebugServerMessageType_Unknown;
}

#endif
