/*=============================================================================
	SDLDrv.cpp: Unreal SDL viewport and platform driver.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "SDLDrv.h"

/**
 * Initialize registrants, basically calling StaticClass() to create the class and also 
 * populating the lookup table.
 *
 * @param	Lookup	current index into lookup table
 */
void AutoInitializeRegistrantsSDLDrv( INT& Lookup )
{
	USDLClient::StaticClass();
}

/**
 * Auto generates names.
 */
void AutoRegisterNamesSDLDrv()
{
}

/*-----------------------------------------------------------------------------
	The End.
-----------------------------------------------------------------------------*/
