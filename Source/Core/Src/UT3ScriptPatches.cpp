/*=============================================================================
	UT3ScriptPatches.cpp: script patches from files (UT3ScriptPatches.h).

	A patch file, as tools/scripts/scriptpatch.py writes it (integers little endian, a string as its length and
	UTF-8 text):
		"U3SP", version (1)
		the package's name, its GUID, its name, import and export counts, the sets the patch was made from
		names to add:      count, strings
		imports to add:    count, {object name, class name, class package, outer index}
		function scripts:  count, {path name, function name, size, bytecode}
		class defaults:    count, {default object's name, size, net index and tagged properties}
		enums:             count, {enum name, path name, count, value names}
	The bytecode and the properties refer to names and objects by the package's own indices; the added names and
	imports take the indices after the package's.
=============================================================================*/

#include "CorePrivate.h"
#include "UnScriptPatcher.h"
#include "UT3ScriptPatches.h"

/** A patch read from a file, with what the file says about the package it fits. */
struct FUT3FilePatch
{
	FLinkerPatchData*	Patch;
	FGuid				Guid;
	FString				Sets;
	UBOOL				bRefusalLogged;
};

static TArray<FUT3FilePatch> GUT3FilePatches;

/** A reader over a patch file's bytes; bError once anything was read past the end. */
struct FUT3PatchFileReader
{
	const TArray<BYTE>&	Bytes;
	INT					Offset;
	UBOOL				bError;

	FUT3PatchFileReader( const TArray<BYTE>& InBytes )
	:	Bytes(InBytes), Offset(0), bError(FALSE)
	{}

	const BYTE* Raw( INT Count )
	{
		if( Count < 0 || Offset + Count > Bytes.Num() )
		{
			bError = TRUE;
			return NULL;
		}
		const BYTE* Result = Bytes.GetTypedData() + Offset;
		Offset += Count;
		return Result;
	}

	INT Int()
	{
		const BYTE* Data = Raw( 4 );
		return Data ? (INT)( Data[0] | (Data[1] << 8) | (Data[2] << 16) | ((DWORD)Data[3] << 24) ) : 0;
	}

	FString String()
	{
		const INT Length = Int();
		const BYTE* Data = Raw( Length );
		if( !Data )
		{
			return FString();
		}
		TArray<ANSICHAR> Text;
		Text.Add( Length + 1 );
		appMemcpy( Text.GetTypedData(), Data, Length );
		Text( Length ) = 0;
		return FString( UTF8_TO_TCHAR( Text.GetTypedData() ) );
	}

	/** Size and bytes, into a patch's data. */
	void Data( FPatchData& Patch )
	{
		Patch.Size = Int();
		const BYTE* Source = Raw( Patch.Size );
		Patch.Data = NULL;
		if( Source )
		{
			Patch.Data = (BYTE*)appMalloc( Max( Patch.Size, 1 ) );
			appMemcpy( Patch.Data, Source, Patch.Size );
		}
	}
};

/** The patch a file holds, or NULL with the reason in the log. */
static UBOOL ReadPatchFile( const FString& Filename, FUT3FilePatch& Out )
{
	TArray<BYTE> Bytes;
	if( !appLoadFileToArray( Bytes, *Filename ) )
	{
		debugf( NAME_Warning, TEXT("Script patch %s: cannot be read"), *Filename );
		return FALSE;
	}
	FUT3PatchFileReader Reader( Bytes );
	const BYTE* Magic = Reader.Raw( 4 );
	const INT Version = Reader.Int();
	if( !Magic || Magic[0] != 'U' || Magic[1] != '3' || Magic[2] != 'S' || Magic[3] != 'P' || Version != 1 )
	{
		debugf( NAME_Warning, TEXT("Script patch %s: not a script patch of this version"), *Filename );
		return FALSE;
	}

	FLinkerPatchData* Patch = new FLinkerPatchData;
	Patch->PackageName = FName( *Reader.String() );
	const BYTE* Guid = Reader.Raw( 16 );
	if( Guid )
	{
		appMemcpy( &Out.Guid, Guid, 16 );
	}
	Reader.Int(); Reader.Int(); Reader.Int();
	Out.Sets = Reader.String();

	// (a name of a package's table is taken whole: a number at its end is part of it)
	for( INT Count = Reader.Int(); Count > 0 && !Reader.bError; Count-- )
	{
		new(Patch->Names) FName( *Reader.String(), 0, FNAME_Add );
	}
	for( INT Count = Reader.Int(); Count > 0 && !Reader.bError; Count-- )
	{
		const FString ObjectName = Reader.String(), ClassName = Reader.String(), ClassPackage = Reader.String();
		const INT OuterIndex = Reader.Int();
		new(Patch->Imports) FObjectImport( FLinkerPatchData::BuildImport( FName(*ObjectName), FName(*ClassName), FName(*ClassPackage), OuterIndex, INDEX_NONE ) );
	}
	for( INT Count = Reader.Int(); Count > 0 && !Reader.bError; Count-- )
	{
		FScriptPatchData* Script = new FScriptPatchData;
		Script->DataName = Reader.String();
		Script->StructName = FName( *Reader.String() );
		Reader.Data( *Script );
		Patch->ScriptPatches.AddItem( Script );
	}
	for( INT Count = Reader.Int(); Count > 0 && !Reader.bError; Count-- )
	{
		FPatchData* Defaults = new FPatchData;
		Defaults->DataName = Reader.String();
		Reader.Data( *Defaults );
		Patch->ModifiedClassDefaultObjects.AddItem( Defaults );
	}
	for( INT Count = Reader.Int(); Count > 0 && !Reader.bError; Count-- )
	{
		FEnumPatchData* Enum = new FEnumPatchData;
		Enum->EnumName = FName( *Reader.String() );
		Enum->EnumPathName = Reader.String();
		for( INT Values = Reader.Int(); Values > 0 && !Reader.bError; Values-- )
		{
			new(Enum->EnumValues) FName( *Reader.String() );
		}
		Patch->ModifiedEnums.AddItem( Enum );
	}
	if( Reader.bError || Reader.Offset != Bytes.Num() )
	{
		debugf( NAME_Warning, TEXT("Script patch %s: damaged (read %i of %i bytes)"), *Filename, Reader.Offset, Bytes.Num() );
		return FALSE;
	}
	Out.Patch = Patch;
	Out.bRefusalLogged = FALSE;
	debugf( NAME_Init, TEXT("Script patch %s: for %s, sets %s: %i functions, %i class defaults, %i enums, %i names and %i imports added"),
		*Filename, *Patch->PackageName.ToString(), *Out.Sets, Patch->ScriptPatches.Num(), Patch->ModifiedClassDefaultObjects.Num(),
		Patch->ModifiedEnums.Num(), Patch->Names.Num(), Patch->Imports.Num() );
	return TRUE;
}

/** Whether script patches are applied in this run. */
static UBOOL ScriptPatchesEnabled()
{
	// The script compiler and the patch maker work on packages as they are.
	if( GIsUCCMake || GIsScriptPatcherActive || ParseParam( appCmdLine(), TEXT("NOSCRIPTPATCH") ) )
	{
		return FALSE;
	}
	UBOOL bEnabled = TRUE;
	if( GConfig )
	{
		GConfig->GetBool( TEXT("ScriptPatches"), TEXT("Enabled"), bEnabled, GEngineIni );
	}
	return bEnabled;
}

void UT3BuildScriptPatchList( TArray<FLinkerPatchData*>& PackagePatches )
{
	if( !ScriptPatchesEnabled() )
	{
		return;
	}
	const FString Folder = appGameDir() * TEXT("ScriptPatches");
	TArray<FString> Files;
	GFileManager->FindFiles( Files, *(Folder * TEXT("*.bin")), TRUE, FALSE );
	for( INT FileIndex = 0; FileIndex < Files.Num(); FileIndex++ )
	{
		FUT3FilePatch FilePatch;
		if( ReadPatchFile( Folder * Files(FileIndex), FilePatch ) )
		{
			GUT3FilePatches.AddItem( FilePatch );
			PackagePatches.AddItem( FilePatch.Patch );
		}
	}
}

UBOOL UT3ScriptPatchFits( FLinkerPatchData* Patch, const FGuid& PackageGuid )
{
	for( INT Index = 0; Index < GUT3FilePatches.Num(); Index++ )
	{
		FUT3FilePatch& FilePatch = GUT3FilePatches(Index);
		if( FilePatch.Patch == Patch )
		{
			if( FilePatch.Guid == PackageGuid )
			{
				return TRUE;
			}
			if( !FilePatch.bRefusalLogged )
			{
				FilePatch.bRefusalLogged = TRUE;
				debugf( NAME_Warning, TEXT("Script patch for %s (sets %s) is left out: it was made for another build of the package (GUID %s, this one's is %s)"),
					*Patch->PackageName.ToString(), *FilePatch.Sets, *FilePatch.Guid.String(), *PackageGuid.String() );
			}
			return FALSE;
		}
	}
	// (a patch compiled into the program, as Epic's were)
	return TRUE;
}

/*-----------------------------------------------------------------------------
	A patch's localized text.
-----------------------------------------------------------------------------*/

UBOOL UT3ScriptPatchLocalizedText( const TCHAR* Package, const TCHAR* Section, const TCHAR* Key, const TCHAR* LangExt, FString& OutText )
{
	// The localization files the patches bring, found once: asking the file system at every lookup would cost.
	static UBOOL bLooked = FALSE;
	static TArray<FString> Files;
	static FString Folder;
	if( !bLooked )
	{
		if( !GConfig || !GFileManager || !GIsStarted )
		{
			return FALSE;
		}
		bLooked = TRUE;
		if( ScriptPatchesEnabled() )
		{
			Folder = appGameDir() * TEXT("ScriptPatches") * TEXT("Localization");
			TArray<FString> Languages;
			GFileManager->FindFiles( Languages, *(Folder * TEXT("*")), FALSE, TRUE );
			for( INT LanguageIndex = 0; LanguageIndex < Languages.Num(); LanguageIndex++ )
			{
				TArray<FString> Found;
				GFileManager->FindFiles( Found, *(Folder * Languages(LanguageIndex) * TEXT("*.*")), TRUE, FALSE );
				for( INT FileIndex = 0; FileIndex < Found.Num(); FileIndex++ )
				{
					new(Files) FString( (Languages(LanguageIndex) * Found(FileIndex)).ToUpper() );
					debugf( NAME_Init, TEXT("Script patch localization: %s"), *(Folder * Languages(LanguageIndex) * Found(FileIndex)) );
				}
			}
		}
	}
	if( Files.Num() == 0 )
	{
		return FALSE;
	}
	if( LangExt == NULL )
	{
		LangExt = UObject::GetLanguage();
	}
	// the language's file, then INT's
	for( INT Try = 0; Try < 2; Try++ )
	{
		const TCHAR* Language = Try == 0 ? LangExt : TEXT("INT");
		if( Try == 1 && appStricmp( LangExt, TEXT("INT") ) == 0 )
		{
			break;
		}
		const FString Relative = FString(Language) * FString::Printf( TEXT("%s.%s"), Package, Language );
		if( Files.ContainsItem( Relative.ToUpper() ) && GConfig->GetString( Section, Key, OutText, *(Folder * Relative) ) )
		{
			return TRUE;
		}
	}
	return FALSE;
}
