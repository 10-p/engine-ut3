/*=============================================================================
	WebPlay.cpp: Play in a page. The page keeps the player's files in its browser storage and plays a map in a tab
	of its own; the editor saves the map and hands its file to the page.
=============================================================================*/

#include "UnrealEd.h"
#include "FileHelpers.h"
#include <emscripten/emscripten.h>
#include <emscripten/threading.h>

/** The folder the page keeps saved maps in (the page's user files): Save As starts there. */
#define WEB_EDITOR_MAP_FOLDER	TEXT("..\\UTGame\\CookedPC\\CustomMaps")
/** The game's maps: File > Open starts there until a map is opened or saved (then in that map's folder). */
#define WEB_EDITOR_GAME_MAPS	TEXT("..\\UTGame\\CookedPC\\Maps")

void appWebEditorMapFolder()
{
	GFileManager->MakeDirectory( WEB_EDITOR_MAP_FOLDER, TRUE );
	GApp->LastDir[LD_UNR] = WEB_EDITOR_GAME_MAPS;
}

wxString appWebEditorSaveFolder()
{
	return WEB_EDITOR_MAP_FOLDER;
}

/**
 * Saves the level when it has changes or no file yet (Save As for a new map), then asks the page to play its file:
 * the page's hook (Module.ufrontEditorPlay: the file, the map, whether it was written now) keeps the file and opens
 * one tab of its own on the map, which a later Play reloads. Without the hook the page itself is opened on the map
 * in that tab.
 */
void appWebPlayLevel()
{
	if( !GWorld || !GWorld->PersistentLevel )
	{
		return;
	}
	FFilename Filename = FEditorFileUtils::GetLevelFilename( GWorld );
	const UBOOL bSave = !Filename.Len() || GWorld->GetOutermost()->IsDirty();
	if( bSave )
	{
		if( !FEditorFileUtils::SaveLevel( GWorld->PersistentLevel ) )
		{
			return;
		}
		Filename = FEditorFileUtils::GetLevelFilename( GWorld );
		if( !Filename.Len() )
		{
			return;
		}
	}
	// (the path as the page's file system names it: from its root, "folder/.." taken out)
	TArray<FString> Parts, Folders;
	GFileManager->ConvertToAbsolutePath( *Filename ).Replace( TEXT("\\"), TEXT("/") ).ParseIntoArray( &Parts, TEXT("/"), TRUE );
	for( INT PartIndex = 0; PartIndex < Parts.Num(); PartIndex++ )
	{
		if( Parts(PartIndex) == TEXT("..") )
		{
			if( Folders.Num() )
			{
				Folders.Remove( Folders.Num() - 1 );
			}
		}
		else if( Parts(PartIndex) != TEXT(".") )
		{
			Folders.AddItem( Parts(PartIndex) );
		}
	}
	FString PagePath;
	for( INT FolderIndex = 0; FolderIndex < Folders.Num(); FolderIndex++ )
	{
		PagePath += FString(TEXT("/")) + Folders(FolderIndex);
	}
	const FString MapName = Filename.GetBaseFilename();
	debugf( TEXT("Play in a page: %s (%s)"), *MapName, *PagePath );

	// 0: the page plays the file; 1: the page does not keep files in that folder (a reload would lose the map)
	const INT Answer = MAIN_THREAD_EM_ASM_INT({
		var file = UTF8ToString($0);
		var map = UTF8ToString($1);
		if (typeof Module.ufrontEditorPlay === 'function') return Module.ufrontEditorPlay(file, map, $2) ? 0 : 1;
		window.open(window.location.pathname + '?map=' + encodeURIComponent(map), 'ufront-play');
		return 0;
	}, TCHAR_TO_UTF8( *PagePath ), TCHAR_TO_UTF8( *MapName ), bSave ? 1 : 0 );
	if( Answer == 1 )
	{
		appMsgf( AMT_OK, TEXT("This page keeps the maps saved in %s only. Save the map there (File, Save As) to play it in a tab of its own."), WEB_EDITOR_MAP_FOLDER );
	}
}
