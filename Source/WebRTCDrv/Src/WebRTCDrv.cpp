/*=============================================================================
	WebRTCDrv.cpp: the WebRTC network driver package (web build only).
=============================================================================*/

#include "WebRTCDrv.h"

/**
 * Initialize registrants, basically calling StaticClass() to create the class and also
 * populating the lookup table.
 *
 * @param	Lookup	current index into lookup table
 */
void AutoInitializeRegistrantsWebRTCDrv( INT& Lookup )
{
	UWebRTCConnection::StaticClass();
	UWebRTCNetDriver::StaticClass();
	WebRTCLanRegister();
}

/**
 * Auto generates names.
 */
void AutoRegisterNamesWebRTCDrv()
{
}
