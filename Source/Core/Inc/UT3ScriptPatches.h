/*=============================================================================
	UT3ScriptPatches.h: script patches from files (patches/README.md).

	Epic's script patcher changes a script package in memory as it is loaded: other bytecode for a function,
	other defaults for a class, other names for an enum (ULinkerLoad::IntegrateScriptPatches). Epic compiled its
	patches into the program (ScriptPatches.h). Here they are files: <game>/ScriptPatches/<Package>.bin, one for
	each package, made by tools/scripts/scriptbuild.py from the patch sets of patches/. A package on disk stays as
	it is; without the file, with [ScriptPatches] Enabled=False in the engine ini, or with -NOSCRIPTPATCH, the game
	runs the script the package holds. A patch names the package it was made for by its GUID and is left out for
	any other.

	A set can bring localized text with it: <game>/ScriptPatches/Localization/<LANG>/<Package>.<lang>, in the form
	of the game's own localization files, holding only the keys the set adds or replaces. A key found there is used
	in place of the game's (the current language's file, then INT's).
=============================================================================*/

#ifndef _INC_UT3SCRIPTPATCHES
#define _INC_UT3SCRIPTPATCHES

struct FLinkerPatchData;

/** Reads the script patch files into the patcher's list (once, when the first package is loaded). */
void UT3BuildScriptPatchList( TArray<FLinkerPatchData*>& PackagePatches );

/** Whether a patch of the list was made for the package with this GUID; says so in the log, once, when it was not. */
UBOOL UT3ScriptPatchFits( FLinkerPatchData* Patch, const FGuid& PackageGuid );

/**
 * The text a script patch's localization gives a key, if it gives one.
 * @param Package - the localization file's name without extension (UTGame); LangExt - the language (NULL: the game's)
 */
UBOOL UT3ScriptPatchLocalizedText( const TCHAR* Package, const TCHAR* Section, const TCHAR* Key, const TCHAR* LangExt, FString& OutText );

#endif
