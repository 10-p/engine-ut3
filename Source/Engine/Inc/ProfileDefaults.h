/*=============================================================================
	ProfileDefaults.h: a profile's default settings from the game ini.
=============================================================================*/

#ifndef _INC_PROFILEDEFAULTS
#define _INC_PROFILEDEFAULTS

//
// A profile class lists its settings' defaults in script (OnlineProfileSettings.DefaultSettings), which is no config
// variable. [ufront.ProfileDefaults] of the game ini gives them other values, by setting name:
//
//   [ufront.ProfileDefaults]
//   MouseSmoothing=0
//
// A key is a setting's name as the class maps it (ProfileMappings, the names the menus' <OnlinePlayerData:
// ProfileData.Name> markup uses), the value is read in the default's own type: an id-mapped setting takes its value's
// id (0 is No and 1 is Yes for UTProfileSettings' switches). The defaults list is changed wherever a profile takes
// its defaults: SetToDefaults (a new profile, an unreadable one or one of another version), ReconcileProfileSettings
// (a setting a saved profile lacks) and UTProfileSettings.ResetToDefault (the menus' "reset to defaults"). A value a
// saved profile holds is the player's and is never changed. The first profile to take them says them in the log
// ("ufront: profile defaults of <class> ..."), with each key the class has no default for marked ignored.
//
void ufrontApplyProfileDefaults( class UOnlineProfileSettings* Profile );

#endif
