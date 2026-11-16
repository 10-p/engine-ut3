/*=============================================================================
	SDL2Drv.cpp: Unreal viewport and platform driver on SDL 2.
=============================================================================*/

#include "SDL2Drv.h"

/**
 * Initialize registrants, basically calling StaticClass() to create the class and also 
 * populating the lookup table.
 *
 * @param	Lookup	current index into lookup table
 */
void AutoInitializeRegistrantsSDL2Drv( INT& Lookup )
{
	USDL2Client::StaticClass();
	USDL2ForceFeedbackManager::StaticClass();
}

/**
 * Auto generates names.
 */
void AutoRegisterNamesSDL2Drv()
{
}
