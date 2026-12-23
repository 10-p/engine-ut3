/*=============================================================================
	FFileManagerUnix.cpp: Unreal Unix OS based file manager.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "CorePrivate.h"

#if PLATFORM_UNIX

#include "FFileManagerUnix.h"
#include <pthread.h>

static void NoteUnixFileMade( const char* Path );

/*-----------------------------------------------------------------------------
	FArchiveFileReaderUnix implementation
-----------------------------------------------------------------------------*/

FArchiveFileReaderUnix::FArchiveFileReaderUnix( int InHandle, INT InStatsHandle, const TCHAR* InFilename, FOutputDevice* InError, INT InSize )
:   Handle          ( InHandle )
,	StatsHandle		( InStatsHandle )
,	Filename		( InFilename )
,   Error           ( InError )
,   Size            ( InSize )
,   Pos             ( 0 )
,   BufferBase      ( 0 )
,   BufferCount     ( 0 )
{
	ArIsLoading = ArIsPersistent = 1;
}

FArchiveFileReaderUnix::~FArchiveFileReaderUnix()
{
	FILE_IO_STATS_CLOSE_HANDLE( StatsHandle );
	Close();
}

UBOOL FArchiveFileReaderUnix::InternalPrecache( INT PrecacheOffset, INT PrecacheSize )
{
	// Only precache at current position and avoid work if precaching same offset twice.
	if( Pos == PrecacheOffset && (!BufferBase || !BufferCount || BufferBase != Pos) )
	{
		BufferBase = Pos;
		BufferCount = Min( Min( PrecacheSize, (INT)(ARRAY_COUNT(Buffer) - (Pos&(ARRAY_COUNT(Buffer)-1))) ), Size-Pos );
		ssize_t Count = 0;

		// Read data from device via POSIX read() API.
		{
			SCOPED_FILE_IO_READ_STATS( StatsHandle, BufferCount, Pos );
			Count = ::read( Handle, Buffer, BufferCount );
		}

		if( Count!=((ssize_t)BufferCount) )
		{
			ArIsError = 1;
			Error->Logf( TEXT("ReadFile failed: Count=%i BufferCount=%i Error=%s"), (INT) Count, BufferCount, appGetSystemErrorMessage() );
		}
	}
	return TRUE;
}

void FArchiveFileReaderUnix::Seek( INT InPos )
{
	check(InPos>=0);
	check(InPos<=Size);
	if( ::lseek( Handle, InPos, SEEK_SET )==-1 )
	{
		ArIsError = 1;
		Error->Logf( TEXT("SetFilePointer Failed %i/%i: %i %s"), InPos, Size, Pos, appGetSystemErrorMessage() );
	}
	Pos         = InPos;
	BufferBase  = Pos;
	BufferCount = 0;
}

INT FArchiveFileReaderUnix::Tell()
{
	return Pos;
}

INT FArchiveFileReaderUnix::TotalSize()
{
	return Size;
}

UBOOL FArchiveFileReaderUnix::Close()
{
	if( Handle != -1)
	{
		close( Handle );
	}
	Handle = -1L;
	return !ArIsError;
}

void FArchiveFileReaderUnix::Serialize( void* V, INT Length )
{
	while( Length>0 )
	{
		INT Copy = Min( Length, BufferBase+BufferCount-Pos );
		if( Copy<=0 )
		{
			if( Length >= ARRAY_COUNT(Buffer) )
			{
				ssize_t Count = 0;
				// Read data from device via POSIX read() API.
				{
					SCOPED_FILE_IO_READ_STATS( StatsHandle, Length, Pos );
					Count = ::read( Handle, V, Length );
				}
				if( Count!=((ssize_t) Length) )
				{
					ArIsError = 1;
					Error->Logf( TEXT("ReadFile failed: Count=%i Length=%i Error=%s"), (INT) Count, Length, appGetSystemErrorMessage() );
				}
				Pos += Length;
				BufferBase += Length;
				return;
			}
			InternalPrecache( Pos, MAXINT );
			Copy = Min( Length, BufferBase+BufferCount-Pos );
			if( Copy<=0 )
			{
				ArIsError = 1;
				Error->Logf( TEXT("ReadFile beyond EOF %i+%i/%i"), Pos, Length, Size );
			}
			if( ArIsError )
			{
				return;
			}
		}
		appMemcpy( V, Buffer+Pos-BufferBase, Copy );
		Pos       += Copy;
		Length    -= Copy;
		V          = (BYTE*)V + Copy;
	}
}



/*-----------------------------------------------------------------------------
	FArchiveFileWriterUnix implementation
-----------------------------------------------------------------------------*/

FArchiveFileWriterUnix::FArchiveFileWriterUnix( int InHandle, INT InStatsHandle, const TCHAR* InFilename, FOutputDevice* InError, INT InPos )
:   Handle      ( InHandle )
,	StatsHandle		( InStatsHandle )
,	Filename	( InFilename )
,   Error       ( InError )
,   Pos         ( InPos )
,   BufferCount ( 0 )
{
	ArIsSaving = ArIsPersistent = 1;
}

FArchiveFileWriterUnix::~FArchiveFileWriterUnix()
{
	FILE_IO_STATS_CLOSE_HANDLE( StatsHandle );
	Close();
}

void FArchiveFileWriterUnix::Seek( INT InPos )
{
	Flush();
	if( ::lseek( Handle, InPos, SEEK_SET ) == -1 )
	{
		ArIsError = 1;
		Error->Logf( *LocalizeError("SeekFailed",TEXT("Core")) );
	}
	Pos = InPos;
}
	
INT FArchiveFileWriterUnix::Tell()
{
	return Pos;
}

UBOOL FArchiveFileWriterUnix::Close()
{
	Flush();
	if( (Handle != -1) && (close(Handle) == -1) )
	{
		ArIsError = 1;
		Error->Logf( *LocalizeError("WriteFailed",TEXT("Core")) );
	}
	Handle = -1;
	return !ArIsError;
}

void FArchiveFileWriterUnix::Serialize( void* V, INT Length )
{
	Pos += Length;
	INT Copy;
	while( Length > (Copy=ARRAY_COUNT(Buffer)-BufferCount) )
	{
		appMemcpy( Buffer+BufferCount, V, Copy );
		BufferCount += Copy;
		Length      -= Copy;
		V            = (BYTE*)V + Copy;
		Flush();
	}
	if( Length )
	{
		appMemcpy( Buffer+BufferCount, V, Length );
		BufferCount += Length;
	}
}

void FArchiveFileWriterUnix::Flush()
{
	if( BufferCount )
	{
		SCOPED_FILE_IO_WRITE_STATS( StatsHandle, BufferCount, Pos );

		const ssize_t Result = ::write( Handle, Buffer, BufferCount );
		if(Result != BufferCount)
		{
			ArIsError = 1;
			Error->Logf( *LocalizeError("WriteFailed",TEXT("Core")) );
		}
	}
	BufferCount = 0;
}


/*-----------------------------------------------------------------------------
	FFileManagerUnix implementation
-----------------------------------------------------------------------------*/


/**
 * Converts passed in filename to use an absolute path.
 *
 * @param	Filename	filename to convert to use an absolute path, safe to pass in already using absolute path
 * 
 * @return	filename using absolute path
 */
FString FFileManagerUnix::ConvertToAbsolutePath( const TCHAR* Filename )
{
	FString AbsolutePath = ConvertToUnixPath(Filename);

	// See whether it is a relative path.
	if( AbsolutePath.StartsWith( TEXT("../") ) )
	{
		// And if that's the case append the base dir.
		AbsolutePath = FString(appBaseDir()) + AbsolutePath;
	}

	return AbsolutePath;
}

/**
 * Converts a path pointing into the installed directory (C:\Program Files\MyGame\ExampleGame\Config\ExampleEngine.ini)
 * to a path that a least-privileged user can write to (C:\<UserDir>\MyGame\ExampleGame\Config\ExampleEngine.ini)
 *
 * @param AbsolutePath Source path to convert
 *
 * @return Path to the user directory
 */
/** A relative path with "." and "folder/.." taken out by name ("Binaries/../UTGame/Logs" is "UTGame/Logs"). */
static FString CollapseParentFolders( const FString& RelativePath )
{
	TArray<FString> Folders;
	FString Folder;
	for( const TCHAR* Ptr = *RelativePath; ; Ptr++ )
	{
		if( *Ptr == 0 || *Ptr == '/' )
		{
			if( Folder == TEXT("..") && Folders.Num() > 0 && Folders.Last() != TEXT("..") )
			{
				Folders.Pop();
			}
			else if( Folder.Len() > 0 && Folder != TEXT(".") )
			{
				Folders.AddItem( Folder );
			}
			Folder = TEXT("");
			if( *Ptr == 0 )
			{
				break;
			}
		}
		else
		{
			Folder += FString::Chr(*Ptr);
		}
	}
	FString Result;
	for( INT FolderIndex = 0; FolderIndex < Folders.Num(); FolderIndex++ )
	{
		Result += FolderIndex > 0 ? FString(TEXT("/")) + Folders(FolderIndex) : Folders(FolderIndex);
	}
	if( RelativePath.Len() > 0 && RelativePath[RelativePath.Len() - 1] == '/' && Result.Len() > 0 )
	{
		Result += TEXT("/");
	}
	return Result;
}

FString FFileManagerUnix::ConvertAbsolutePathToUserPath(const TCHAR* AbsolutePath)
{
	// a path that is in the user directory already stays (the directory may lie inside the install: -USERDIR=)
	if (UnixUserDir.Len() > 0 && appStrncmp(AbsolutePath, *UnixUserDir, UnixUserDir.Len()) == 0)
	{
		return AbsolutePath;
	}

	// if the user directory has been setup, use it
	if (UnixUserDir.Len() > 0)
	{
		// The user's packages live under Published (Unpublished for the editor and the cooker), as on Windows:
		// that is where a mod is installed.
		const UBOOL bUseUnpublished = GIsEditor
			|| (appStristr(appCmdLine(), TEXT("Editor")) != NULL)
			|| (appStristr(appCmdLine(), TEXT("CookPackages")) != NULL)
			|| (appStristr(appCmdLine(), TEXT("UseUnpublished")) != NULL);

		const TCHAR* ReplaceBit;
		const TCHAR* UnpublishedPath;
		const TCHAR* PublishedPath;

		FString UserContentPath(AbsolutePath);
		for (INT Path = 0; Path < 2; Path++)
		{
			if (Path == 0)
			{
				ReplaceBit = TEXT("/CookedPC/");
				UnpublishedPath = TEXT("/Unpublished/CookedPC/");
				PublishedPath = TEXT("/Published/CookedPC/");
			}
			else
			{
				ReplaceBit = TEXT("/Content/");
				UnpublishedPath = TEXT("/Unpublished/Content/");
				PublishedPath = TEXT("/Published/Content/");
			}

			// make sure we aren't using one of the special paths
			if (UserContentPath.InStr(UnpublishedPath, FALSE, TRUE) == INDEX_NONE && UserContentPath.InStr(PublishedPath, FALSE, TRUE) == INDEX_NONE)
			{
				UserContentPath = UserContentPath.Replace(ReplaceBit, bUseUnpublished ? UnpublishedPath : PublishedPath);
			}
		}

		// replace /usr/local/mygame/Binaries with /home/username/.mygame/Binaries
		const FString UserPath = UserContentPath.Replace(*UnixRootDir, *UnixUserDir);
		// (the part under the user's folder is read as Windows reads a path, "Binaries/../UTGame" as "UTGame": Unix
		// walks a ".." through the folders that are there, and the user's folder has no Binaries)
		if( appStrncmp(*UserPath, *UnixUserDir, UnixUserDir.Len()) == 0 )
		{
			return UnixUserDir + CollapseParentFolders( UserPath.Mid(UnixUserDir.Len()) );
		}
		return UserPath;
	}
	else
	{
		// in the non-installed (dev) case, just return the original path in all cases
		return AbsolutePath;
	}
}

UBOOL FFileManagerUnix::GetBasePrefPath(FString &RetVal)
{
#if PLATFORM_MACOSX
	// Done in a separate .cpp file that doesn't conflict with Mac Carbon headers...
	extern char *appMacGetBasePrefPath();
	char *Path = appMacGetBasePrefPath();
	const UBOOL Found = (Path != NULL);
	if (Found)
	{
		RetVal = FString(UTF8_TO_TCHAR(Path));
		delete[] Path;
	}
	return Found;
#else
	// A more Unix/POSIX approach...
	const char *Path = getenv("HOME");
	if ( Path == NULL )
	{
		uid_t Uid = getuid();
		struct passwd *pwd;
    
#if PLATFORM_ANDROID
		// (bionic has no getpwent before Android 8; the app sets HOME)
		pwd = getpwuid( Uid );
		Path = pwd ? pwd->pw_dir : NULL;
#else
		setpwent();
		while( (Path != NULL) && (pwd = getpwent()) != NULL )
		{
			if( pwd->pw_uid == Uid )
			{
				Path = pwd->pw_dir;
			}
		}
		endpwent();
#endif
	}

	const UBOOL Found = (Path != NULL);
	if (Found)
	{
		RetVal = FString(UTF8_TO_TCHAR(Path));
	}
	return Found;
#endif
}

/*-----------------------------------------------------------------------------
	Public interface
-----------------------------------------------------------------------------*/

void FFileManagerUnix::Init(UBOOL Startup)
{
	// a shipped PC game will always run as if installed
#if SHIPPING_PC_GAME
	bIsRunningInstalled = TRUE;
#else
	// The game keeps everything it writes in its own folder; -USEHOMEDIR (or Epic's -installed) uses the user's
	// preference folder instead, which is retail's default. See FFileManagerWindows::Init.
	bIsRunningInstalled = ParseParam(appCmdLine(),TEXT("USEHOMEDIR")) || ParseParam(appCmdLine(),TEXT("INSTALLED"));
#endif
	if( bIsRunningInstalled )
	{
		debugf( TEXT( " ... running in INSTALLED mode" ) );
	}

	// This is a legacy command line from UE2 on Unix. People will still want it.
	const UBOOL bNoHomeDir = ParseParam(appCmdLine(),TEXT("NOHOMEDIR"));
	if (bNoHomeDir)
	{
		bIsRunningInstalled = FALSE;
	}

	// -USERDIR=<folder> runs installed with that folder as the user's (where mods, inis and saves go) instead of
	// the preference folder; a relative folder is relative to Binaries.
	FString UserDirOverride;
	if( Parse(appCmdLine(),TEXT("USERDIR="),UserDirOverride) && UserDirOverride.Len() )
	{
		bIsRunningInstalled = TRUE;
	}

	if (bIsRunningInstalled)
	{
		FString UserPath;
		if (!GetBasePrefPath(UserPath) && !UserDirOverride.Len())
		{
			// appMsgf won't write to a log if GWarn is NULL, which it should be at this point
			appMsgf(AMT_OK, TEXT("Failed to determine preference path. Force quitting."));
			exit(1);
			return;
		}

		if (UserPath.Right(1) != TEXT("/"))
		{
			UserPath += TEXT("/");
		}

		// !!! FIXME: this is a cut and paste from the Windows implementation with some improvements.
		// !!! FIXME:  Should probably change this so that FFileManagerGeneric handles this and
		// !!! FIXME:  the Unix/Windows implementations just give it a "prefpath", which is the base
		// !!! FIXME:  directory where the current user may write files.

		// get the per-game directory name to use inside the My Documents directory
		FString DefaultIniContents;
		// load the DefaultEngine.ini config file into a string for later parsing (ConvertAbsolutePathToUserPath will use
		// original location since UnixUserDir hasn't been set yet)
		if (!appLoadFileToString(DefaultIniContents, GDefaultEngineIni, this))
		{
			// appMsgf won't write to a log if GWarn is NULL, which it should be at this point
			appMsgf(AMT_OK, TEXT("Failed to find default engine .ini file to retrieve prefpath subdirectory to use. Force quitting."));
			exit(1);
			return;
		}

		#define MYDOC_KEY_NAME TEXT("MyDocumentsSubDirName=")

		// find special key in the .ini file (can't use GConfig because it can't be used yet until after filemanager is made)
		// !!! FIXME: this could match ";MyDocumentsSubDirName=SomethingCommentedOut", right?
		INT KeyLocation = DefaultIniContents.InStr(MYDOC_KEY_NAME, FALSE, TRUE);
		if (KeyLocation == INDEX_NONE)
		{
			// appMsgf won't write to a log if GWarn is NULL, which it should be at this point
			appMsgf(AMT_OK, TEXT("Failed to find %s key in DefaultEngine.ini. Force quitting."), MYDOC_KEY_NAME);
			exit(1);
			return;
		}

		// skip over the key to get the value (skip key and = sign) and everything after it
		FString Value = DefaultIniContents.Mid(KeyLocation + appStrlen(MYDOC_KEY_NAME));

		// Trim to any newlines, handling Unix, Windows, and Mac styles.
		const INT CarriageReturnLocation = Value.InStr(TEXT("\r"), FALSE, TRUE);
		if (CarriageReturnLocation != INDEX_NONE)
		{
			Value = Value.Mid(0, CarriageReturnLocation);
		}
		const INT NewLineLocation = Value.InStr(TEXT("\n"), FALSE, TRUE);
		if (NewLineLocation != INDEX_NONE)
		{
			Value = Value.Mid(0, NewLineLocation);
		}

		// make the base user dir path
		#if !PLATFORM_MACOSX
		// We want a hidden directory: something like "/home/username/.My Unreal Game" ...
		//  Mac OS X puts this somewhere that doesn't want that: "/Users/username/Library/Application Support/My Unreal Game" ...
		UserPath += TEXT(".");
		#endif

		UnixUserDir = UserPath + Value + TEXT("/");

		// Make sure path is cleaned up correctly.
		UnixUserDir = ConvertToUnixPath(*UnixUserDir);

		if( UserDirOverride.Len() )
		{
			UnixUserDir = ConvertToAbsolutePath(*UserDirOverride);
			if( UnixUserDir.Right(1) != TEXT("/") )
			{
				UnixUserDir += TEXT("/");
			}
		}

		// find out our executable path
		UnixRootDir = appBaseDir();
		// strip off the Binaries directory
		UnixRootDir = UnixRootDir.Left(UnixRootDir.InStr(TEXT("/Binaries/"), TRUE) + 1);
	}
}

UBOOL FFileManagerUnix::SetDefaultDirectory()
{
	return chdir(TCHAR_TO_UTF8(appBaseDir())) != -1;
}


// !!! FIXME: all of this should happen in the base class, since it's all the same on Windows...
// !!! FIXME:  (maybe there should be a FFileManagerPC class above us, so consoles don't get this?)

FString FFileManagerUnix::GetCurrentDirectory()
{
	return FString(appBaseDir());
}

FArchive* FFileManagerUnix::CreateFileReader( const TCHAR* InFilename, DWORD Flags, FOutputDevice* Error )
{
	// first look in User Directory
	FArchive* ReturnValue = InternalCreateFileReader( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(InFilename)), Flags, Error );

	// if not found there, then look in the install directory
	if (ReturnValue == NULL)
	{
		ReturnValue = InternalCreateFileReader( *ConvertToAbsolutePath(InFilename), Flags, Error );
	}

	return ReturnValue;
}

FArchive* FFileManagerUnix::CreateFileWriter( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error, INT MaxFileSize )
{
	return InternalCreateFileWriter( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Filename)), Flags, Error );
}

INT FFileManagerUnix::FileSize( const TCHAR* Filename )
{
	// try user directory first
	INT ReturnValue = InternalFileSize( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Filename)) );
	if (ReturnValue == -1)
	{
		ReturnValue = InternalFileSize( *ConvertToAbsolutePath(Filename) );
	}
	return ReturnValue;
}

DWORD FFileManagerUnix::Copy( const TCHAR* DestFile, const TCHAR* SrcFile, UBOOL ReplaceExisting, UBOOL EvenIfReadOnly, UBOOL Attributes, FCopyProgress* Progress )
{
	// we can only write to user directory, but source may be user or install (try user first)
	DWORD ReturnValue = InternalCopy( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(DestFile)), *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(SrcFile)), ReplaceExisting, EvenIfReadOnly, Attributes, Progress );
	if (ReturnValue != COPY_OK)
	{
		ReturnValue = InternalCopy( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(DestFile)), *ConvertToAbsolutePath(SrcFile), ReplaceExisting, EvenIfReadOnly, Attributes, Progress );
	}

	return ReturnValue;
}

UBOOL FFileManagerUnix::Delete( const TCHAR* Filename, UBOOL RequireExists, UBOOL EvenReadOnly )
{
	// we can only delete from user directory
	return InternalDelete( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Filename)), RequireExists, EvenReadOnly );
}

UBOOL FFileManagerUnix::IsReadOnly( const TCHAR* Filename )
{
	return InternalIsReadOnly( *ConvertToAbsolutePath(Filename) );
}

UBOOL FFileManagerUnix::Move( const TCHAR* Dest, const TCHAR* Src, UBOOL Replace, UBOOL EvenIfReadOnly, UBOOL Attributes )
{
	// we can only write to user directory, but source may be user or install (try user first)
	UBOOL ReturnValue = InternalMove( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Dest)), *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Src)), Replace, EvenIfReadOnly, Attributes );
	if (ReturnValue == FALSE)
	{
		ReturnValue = InternalMove( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Dest)), *ConvertToAbsolutePath(Src), Replace, EvenIfReadOnly, Attributes );
	}

	return ReturnValue;
}

UBOOL FFileManagerUnix::MakeDirectory( const TCHAR* Path, UBOOL Tree )
{
	return InternalMakeDirectory( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Path)), Tree );
}

UBOOL FFileManagerUnix::DeleteDirectory( const TCHAR* Path, UBOOL RequireExists, UBOOL Tree )
{
	// !!! FIXME: user path?
	return InternalDeleteDirectory( *ConvertToAbsolutePath(Path), RequireExists, Tree );
}

void FFileManagerUnix::FindFiles( TArray<FString>& Result, const TCHAR* Filename, UBOOL Files, UBOOL Directories )
{
	// first perform the find in the User directory
	TArray<FString> UserDirResults;
	InternalFindFiles( Result, *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Filename)), Files, Directories );
	
	// now do the find in the install directory
	TArray<FString> InstallDirResults;
	InternalFindFiles( InstallDirResults, *ConvertToAbsolutePath(Filename), Files, Directories );

	// now add any new files to the results (so that user dir files override install dir files)
	for (INT InstallFileIndex = 0; InstallFileIndex < InstallDirResults.Num(); InstallFileIndex++)
	{
		Result.AddUniqueItem(*InstallDirResults(InstallFileIndex));
	}
}

DOUBLE FFileManagerUnix::GetFileAgeSeconds( const TCHAR* Filename )
{
	// first look for the file in the user dir
	DOUBLE ReturnValue = InternalGetFileAgeSeconds( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Filename)) );
	// then look in install dir if it failed to be found
	if (ReturnValue == -1.0)
	{
		ReturnValue = InternalGetFileAgeSeconds( *ConvertToAbsolutePath(Filename) );
	}

	return ReturnValue;
}

DOUBLE FFileManagerUnix::GetFileTimestamp( const TCHAR* Filename )
{
	// first look for the file in the user dir
	DOUBLE ReturnValue = InternalGetFileTimestamp( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Filename)) );
	// then look in install dir if it failed to be found
	if (ReturnValue == -1.0)
	{
		ReturnValue = InternalGetFileTimestamp( *ConvertToAbsolutePath(Filename) );
	}

	return ReturnValue;
}

UBOOL FFileManagerUnix::GetTimestamp( const TCHAR* Filename, timestamp& Timestamp )
{
	// first look for the file in the user dir
	UBOOL ReturnValue = InternalGetTimestamp( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Filename)), Timestamp );
	// then look in install dir if it failed to be found
	if (ReturnValue == FALSE)
	{
		ReturnValue = InternalGetTimestamp( *ConvertToAbsolutePath(Filename), Timestamp );
	}

	return ReturnValue;
}


/**
 * Updates the modification time of the file on disk to right now, just like the unix touch command
 * @param Filename Path to the file to touch
 * @return TRUE if successful
 */
UBOOL FFileManagerUnix::TouchFile(const TCHAR* Filename)
{
	// first look for the file in the user dir
	UBOOL ReturnValue = InternalTouchFile( *ConvertAbsolutePathToUserPath(*ConvertToAbsolutePath(Filename)) );
	// then look in install dir if it failed to be found
	if (ReturnValue == FALSE)
	{
		ReturnValue = (InternalGetFileTimestamp( *ConvertToAbsolutePath(Filename) ) == -1.0);
	}

	return ReturnValue;
}

/*-----------------------------------------------------------------------------
	Internal interface
-----------------------------------------------------------------------------*/

INT FFileManagerUnix::GetUnixFileSize(int Handle)
{
	struct stat StatBuf;
	if (::fstat(Handle, &StatBuf) == -1)
	{
		return -1;
	}
	if (S_ISREG(StatBuf.st_mode) == 0)  // not a regular file?
	{
		return -1;
	}
	if (StatBuf.st_size > 0x7FFFFFFF)  // bigger than largest positive value that fits in an INT?
	{
		return -1;
	}
	return (INT) StatBuf.st_size;
}

FArchive* FFileManagerUnix::InternalCreateFileReader( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error )
{
	INT StatsHandle = FILE_IO_STATS_GET_HANDLE( Filename );
	SCOPED_FILE_IO_READ_OPEN_STATS( StatsHandle );

	const int Handle = ::open(TCHAR_TO_UTF8(Filename), O_RDONLY);
	if( Handle == -1 )
	{
		if( Flags & FILEREAD_NoFail )
		{
			appErrorf( TEXT("Failed to read file: %s"), Filename );
		}
		return NULL;
	}

	const INT FileSize = GetUnixFileSize(Handle);
	if( FileSize < 0)
	{
		::close(Handle);
		if( Flags & FILEREAD_NoFail )
		{
			appErrorf( TEXT("Failed to read file: %s"), Filename );
		}
		return NULL;
	}

	return new FArchiveFileReaderUnix(Handle,StatsHandle,Filename,Error,FileSize);
}

FArchive* FFileManagerUnix::InternalCreateFileWriter( const TCHAR* Filename, DWORD Flags, FOutputDevice* Error )
{
	INT StatsHandle = FILE_IO_STATS_GET_HANDLE( Filename );
	SCOPED_FILE_IO_WRITE_OPEN_STATS( StatsHandle );

	MakeDirectory(*FFilename(Filename).GetPath(), TRUE);

	int UnixFlags = O_WRONLY | O_CREAT;  // open for writing, create if doesn't exist.
	if (Flags & FILEWRITE_NoReplaceExisting)
	{
		UnixFlags |= O_EXCL;
	}

	if (Flags & FILEWRITE_Append)
	{
		UnixFlags |= O_APPEND; // put file pointer at end of existing file.
	}
	else
	{
		UnixFlags |= O_TRUNC;  // truncate existing file to zero bytes.
	}

#if !PLATFORM_WEB	// (no such thing there, and under Node a file asked for with it is not opened at all)
	if (Flags & FILEWRITE_Unbuffered)
	{
		UnixFlags |= O_SYNC;
	}
#endif

	int Handle = ::open(TCHAR_TO_UTF8(Filename), UnixFlags, 0600);
	if (Handle != -1)
	{
		NoteUnixFileMade(TCHAR_TO_UTF8(Filename));
	}
	if ( (Handle == -1) && (errno == EACCES) && (errno == (Flags & FILEWRITE_EvenIfReadOnly)) )
	{
		struct stat StatBuf;
		if (::stat(TCHAR_TO_UTF8(Filename), &StatBuf) != -1)
		{
			StatBuf.st_mode |= S_IWUSR;
			if (::chmod(TCHAR_TO_UTF8(Filename), StatBuf.st_mode) != -1)
			{
				Handle = ::open(TCHAR_TO_UTF8(Filename), UnixFlags, 0600);
			}
		}
	}

	INT Pos = 0;
	if ( (Handle != -1) && (Flags & FILEWRITE_Append) )
	{
		off_t SeekPos = ::lseek(Handle, 0, SEEK_END);
		if (SeekPos > 0x7FFFFFFF)  // Larger positive value than an INT can hold?
		{
			::close(Handle);
			Handle = -1;  // let this pass through the NoFail check coming up.
		}
		else
		{
			Pos = (INT) SeekPos;
		}
	}

	if (Handle == -1)
	{
		if( Flags & FILEWRITE_NoFail )
		{
			appErrorf( TEXT("Failed to create file: %s"), Filename );
		}
		return NULL;
	}

	return new FArchiveFileWriterUnix(Handle,StatsHandle,Filename,Error,Pos);
}

INT FFileManagerUnix::InternalFileSize( const TCHAR* Filename )
{
	struct stat StatBuf;
	if (::stat(TCHAR_TO_UTF8(Filename), &StatBuf) == -1)
	{
		return -1;
	}
	if (S_ISREG(StatBuf.st_mode) == 0)  // not a regular file?
	{
		return -1;
	}
	if (StatBuf.st_size > 0x7FFFFFFF)  // bigger than largest positive value that fits in an INT?
	{
		return -1;
	}

	return (INT) StatBuf.st_size;
}

DWORD FFileManagerUnix::InternalCopy( const TCHAR* DestFile, const TCHAR* SrcFile, UBOOL ReplaceExisting, UBOOL EvenIfReadOnly, UBOOL Attributes, FCopyProgress* Progress )
{
	DWORD Result = FFileManagerGeneric::Copy( DestFile, SrcFile, ReplaceExisting, EvenIfReadOnly, Attributes, Progress );
	return Result;
}

UBOOL FFileManagerUnix::InternalDelete( const TCHAR* Filename, UBOOL RequireExists, UBOOL EvenReadOnly )
{
	// You can delete files in Unix if you don't have write permission to them
	//  (the question is whether you have write access to its parent dir), but
	//  in the spirit of what the Windows codebase probably wants, we'll just
	//  ignore EvenReadOnly here.

	// (a failure is -1; a missing file is no failure unless it was required)
	if( ::unlink(TCHAR_TO_UTF8(Filename)) == -1 )
	{
		if ( (!RequireExists) && ((errno == ENOENT) || (errno == ENOTDIR)) )
		{
			return TRUE;  // we'll call that success.
		}
		debugf( NAME_Error, TEXT("Error deleting file '%s' (errno: %d)"), Filename, errno );
		return FALSE;
	}
	return TRUE;
}

UBOOL FFileManagerUnix::InternalIsReadOnly( const TCHAR* Filename )
{
	if (::access(TCHAR_TO_UTF8(Filename), F_OK) == -1)
	{
		return FALSE;  // The Windows codepath returns 0 here too...
	}

	if (::access(TCHAR_TO_UTF8(Filename), W_OK) == -1)
	{
		if (errno != EACCES)
		{
			debugf( NAME_Error, TEXT("Error reading attributes for '%s'"), Filename );
			return FALSE;  // The Windows codepath returns 0 here too...
		}
		return TRUE;  // it's read only.
	}
	return FALSE;  // it exists and we can write to it.
}


UBOOL FFileManagerUnix::InternalMove( const TCHAR* Dest, const TCHAR* Src, UBOOL Replace, UBOOL EvenIfReadOnly, UBOOL Attributes )
{
	int Result = ::rename(TCHAR_TO_UTF8(Src), TCHAR_TO_UTF8(Dest));
	if( Result == -1)
	{
		// !!! FIXME: do a copy and delete the original if errno==EXDEV
		debugf( NAME_Error, TEXT("Error moving file '%s' to '%s' (errno: %d)"), Src, Dest, errno );
	}
	return Result==0;
}

UBOOL FFileManagerUnix::InternalMakeDirectory( const TCHAR* Path, UBOOL Tree )
{
	if( Tree )
	{
		// The path's folders as the system reads them ("." and "folder/.." taken out: Binaries/../UTGame is UTGame),
		// then each in turn as it stands. FFileManagerGeneric's loop hands each partial path to MakeDirectory, which
		// takes a folder of the install into the user's folder again: a stray Binaries folder there, or nothing made
		// at all while the user's folder is not there yet.
		TArray<FString> Folders;
		FString Folder;
		for( const TCHAR* Ptr = Path; ; Ptr++ )
		{
			if( *Ptr == 0 || appIsPathSeparator(*Ptr) )
			{
				if( Folder == TEXT("..") && Folders.Num() > 0 && Folders.Last().Len() > 0 && Folders.Last() != TEXT("..") )
				{
					Folders.Pop();
				}
				else if( Folder != TEXT(".") && (Folder.Len() > 0 || Folders.Num() == 0) )
				{
					Folders.AddItem( Folder );
				}
				Folder = TEXT("");
				if( *Ptr == 0 )
				{
					break;
				}
			}
			else
			{
				Folder += FString::Chr(*Ptr);
			}
		}
		FString Prefix;
		UBOOL bMade = FALSE;
		for( INT FolderIndex = 0; FolderIndex < Folders.Num(); FolderIndex++ )
		{
			Prefix += FolderIndex > 0 ? FString(PATH_SEPARATOR) + Folders(FolderIndex) : Folders(FolderIndex);
			if( Prefix.Len() && !IsDrive(*Prefix) )
			{
				if( !InternalMakeDirectory( *Prefix, FALSE ) )
				{
					return FALSE;
				}
				bMade = TRUE;
			}
		}
		return bMade;
	}
	// (mkdir gives 0 when it made the directory; one that is there already is as good)
	return (mkdir(TCHAR_TO_UTF8(Path), 0766) == 0 || (errno == EEXIST));
}

UBOOL FFileManagerUnix::InternalDeleteDirectory( const TCHAR* Path, UBOOL RequireExists, UBOOL Tree )
{
	if( Tree )
		return FFileManagerGeneric::DeleteDirectory( Path, RequireExists, TRUE );
	return ( (rmdir(TCHAR_TO_UTF8(Path)) != -1) || ((errno==ENOENT) && (!RequireExists)) );
}

static inline UBOOL WildcardMatch(const TCHAR *Str, const TCHAR *Pattern)
{
	TCHAR SourceChar = *(Str++);
	while (TRUE)
	{
		const TCHAR PatternChar = *(Pattern++);
		if (PatternChar == TEXT('?'))
		{
			if ((SourceChar == TEXT('\0')) || (SourceChar == TEXT('/')))
			{
				return FALSE;
			}
			SourceChar = *(Str++);
		}

		else if (PatternChar == TEXT('*'))
		{
			const TCHAR NextPatternChar = *Pattern;
			if ((NextPatternChar != TEXT('?')) && (NextPatternChar != TEXT('*')))
			{
				while ((SourceChar != TEXT('\0')) && (SourceChar != NextPatternChar))
				{
					SourceChar = *(Str++);
				}
			}
		}

		else
		{
			if (PatternChar != SourceChar)
			{
				return FALSE;
			}
			else if (PatternChar == TEXT('\0'))
			{
				return TRUE;
			}
			SourceChar = *(Str++);
		}
	}

	return TRUE;   // shouldn't hit this.
}


void FFileManagerUnix::InternalFindFiles( TArray<FString>& Result, const TCHAR* Filename, UBOOL Files, UBOOL Directories )
{
	// Separate path and filename.
	FFilename FileParts(Filename);
	FString FileNameStr = FileParts.GetCleanFilename();
	FString DirStr = FileParts.GetPath();

	// Check for empty path.
	if (DirStr.Len() == 0)
	{
		DirStr = TEXT(".");
	}

	// Open directory, get first entry.
	DIR *Dirp = ::opendir(TCHAR_TO_UTF8(*DirStr));
	if (Dirp != NULL)
	{
		const UBOOL bMatchStarDotStar = (FileNameStr == TEXT("*.*"));
		const UBOOL bMatchWildcard = ( (FileNameStr.InStr(TEXT("*")) != INDEX_NONE) ||
		                               (FileNameStr.InStr(TEXT("?")) != INDEX_NONE) );
		const UBOOL bMatchAllTypes = (Files && Directories);

		// Check each entry.
		struct dirent *Direntp;
		while( (Direntp = ::readdir(Dirp)) != NULL )
		{
			const FString Entry(UTF8_TO_TCHAR(Direntp->d_name));
			UBOOL bIsMatch = FALSE;

			if ( (Entry == TEXT(".")) || (Entry == TEXT("..")) )
			{
				bIsMatch = FALSE;  // never return current/parent dir entries.
			}
			else if (bMatchStarDotStar)  // match everything, like Windows expects.
			{
				bIsMatch = TRUE;
			}
			else if (bMatchWildcard)  // can't avoid the pattern match?
			{
				bIsMatch = WildcardMatch(*Entry, *FileNameStr);
			}
			else  // fast path if there aren't any wildcard chars...
			{
				bIsMatch = (FileNameStr == Entry);
			}

			if ((bIsMatch) && (!bMatchAllTypes))  // can avoid the stat()?
			{
				bIsMatch = FALSE;  // reset this in case of failure...
				FString FullPath(DirStr);
				FullPath += TEXT("/");
				FullPath += Entry;
				struct stat StatBuf;
				if (::stat(TCHAR_TO_UTF8(*FullPath), &StatBuf) != -1)
				{
					if ( ((Directories) && (S_ISDIR(StatBuf.st_mode))) ||
					     ((Files) && (S_ISREG(StatBuf.st_mode))) )
					{
						bIsMatch = TRUE;
					}
				}
			}

			if (bIsMatch)
			{
				new(Result)FString(Entry);
			}

		}

		::closedir( Dirp );
	}
}

DOUBLE FFileManagerUnix::InternalGetFileAgeSeconds( const TCHAR* Filename )
{
	struct stat FileInfo;
	if (stat(TCHAR_TO_UTF8(Filename), &FileInfo) != -1)
	{
		// to the nanosecond, as Windows gives it to 100 ns: a file written this second is not 0 seconds old (make
		// takes an age of 0 for a missing source)
		struct timespec CurrentTime;
		clock_gettime( CLOCK_REALTIME, &CurrentTime );
		return (DOUBLE)(CurrentTime.tv_sec - FileInfo.st_mtim.tv_sec) + (CurrentTime.tv_nsec - FileInfo.st_mtim.tv_nsec) / 1e9;
	}
	return -1.0;
}

DOUBLE FFileManagerUnix::InternalGetFileTimestamp( const TCHAR* Filename )
{
	struct stat FileInfo;
	if (stat(TCHAR_TO_UTF8(Filename), &FileInfo) != -1)
	{
		return (DOUBLE) FileInfo.st_mtime;
	}
	return -1.0;
}

UBOOL FFileManagerUnix::InternalGetTimestamp( const TCHAR* Filename, timestamp& Timestamp )
{
	appMemzero( &Timestamp, sizeof(Timestamp) );
	struct stat FileInfo;
	if (stat(TCHAR_TO_UTF8(Filename), &FileInfo) != -1)
	{
		time_t FileTime = FileInfo.st_mtime;
		struct tm Time;
		gmtime_r(&FileTime, &Time);
		Timestamp.Day       = Time.tm_mday;
		Timestamp.Month     = Time.tm_mon;
		Timestamp.DayOfWeek = Time.tm_wday;
		Timestamp.DayOfYear = Time.tm_yday;
		Timestamp.Hour      = Time.tm_hour;
		Timestamp.Minute    = Time.tm_min;
		Timestamp.Second    = Time.tm_sec;
		Timestamp.Year      = Time.tm_year + 1900;
		return TRUE;
	}
	return FALSE;
}

/**
 * Updates the modification time of the file on disk to right now, just like the unix touch command
 * @param Filename Path to the file to touch
 * @return TRUE if successful
 */
UBOOL FFileManagerUnix::InternalTouchFile(const TCHAR* Filename)
{
	// Passing a NULL sets file access/mod time to current system time.
	return (utimes(TCHAR_TO_UTF8(Filename), NULL) == 0);
}


// A folder's names as readdir() gave them, kept while the folder's modification time is the one they were read at:
// a name that is not on disk as it is spelled then costs a stat() and not a listing. A listing is slow on Android's
// shared storage (a FUSE file system), and long in a folder that gains a file at a time (the OpenGL renderer's
// encoded textures, GLCache/Encoded).
struct FUnixFolderListing
{
	FString					Folder;		// (as the path names it, compared exactly)
	struct timespec			ModifiedTime;
	TArray<FString>			Names;
};
static pthread_mutex_t GUnixFolderListingsLock = PTHREAD_MUTEX_INITIALIZER;
// (the engine's containers: its headers put operator new and delete on its allocator, which the C++ library's
// containers do not all go through. Never freed: file names are looked up until the program ends.)
static TArray<FUnixFolderListing>* GUnixFolderListings = NULL;

/** Whether two modification times are one. */
static UBOOL SameModifiedTime( const struct timespec& A, const struct timespec& B )
{
	return A.tv_sec == B.tv_sec && A.tv_nsec == B.tv_nsec;
}

/** A folder's kept listing, or NULL. (With the lock held.) */
static FUnixFolderListing* FindUnixFolderListing( const FString& Folder )
{
	if( !GUnixFolderListings )
	{
		GUnixFolderListings = new TArray<FUnixFolderListing>;
	}
	for( INT Index = 0; Index < GUnixFolderListings->Num(); Index++ )
	{
		if( appStrcmp(*(*GUnixFolderListings)(Index).Folder,*Folder) == 0 )
		{
			return &(*GUnixFolderListings)(Index);
		}
	}
	return NULL;
}

/** Reads a folder's names into a listing. */
static UBOOL ReadUnixFolder( const char* Folder, TArray<FString>& Names )
{
	DIR* Dir = ::opendir(Folder);
	if( !Dir )
	{
		return FALSE;
	}
	struct dirent* Entry;
	while( (Entry = ::readdir(Dir)) != NULL )
	{
		new(Names) FString(UTF8_TO_TCHAR(Entry->d_name));
	}
	::closedir(Dir);
	return TRUE;
}

/** Keeps a folder's listing, in place of the one it had. (With the lock held.) */
static void KeepUnixFolderListing( const FString& Folder, const struct timespec& ModifiedTime, TArray<FString>& Names )
{
	FUnixFolderListing* Listing = FindUnixFolderListing(Folder);
	if( !Listing )
	{
		const INT Index = GUnixFolderListings->AddZeroed();
		Listing = &(*GUnixFolderListings)(Index);
		Listing->Folder = Folder;
	}
	Listing->ModifiedTime = ModifiedTime;
	Exchange( Listing->Names, Names );
}

/**
 * Looks a name up in a folder as the engine compares names (appStricmp), the first in the folder's order as readdir()
 * gives it. Found gets the folder's spelling.
 */
static UBOOL FindInUnixFolder( const char* Folder, const char* Name, FString& Found )
{
	struct stat FolderStat;
	if( ::stat(Folder,&FolderStat) != 0 )
	{
		return FALSE;
	}
	// (a folder changed within the last two seconds could change again within the same time: times are whole seconds
	// where a folder was unpacked, milliseconds in a page. Such a listing is not kept; any later change gives an older
	// folder a new time.)
	struct timespec Now;
	clock_gettime( CLOCK_REALTIME, &Now );
	const UBOOL bKeep = FolderStat.st_mtim.tv_sec + 2 <= Now.tv_sec;
	const FString FolderName = UTF8_TO_TCHAR(Folder);
	const FString Wanted = UTF8_TO_TCHAR(Name);
	UBOOL bFound = FALSE;

	pthread_mutex_lock(&GUnixFolderListingsLock);
	TArray<FString> Fresh;
	const TArray<FString>* Names = NULL;
	FUnixFolderListing* Kept = FindUnixFolderListing(FolderName);
	if( Kept && SameModifiedTime(Kept->ModifiedTime,FolderStat.st_mtim) )
	{
		Names = &Kept->Names;
	}
	else if( ReadUnixFolder(Folder,Fresh) && bKeep )
	{
		KeepUnixFolderListing(FolderName,FolderStat.st_mtim,Fresh);
		Names = &FindUnixFolderListing(FolderName)->Names;
	}
	else
	{
		Names = &Fresh;
	}
	for( INT Index = 0; Index < Names->Num(); Index++ )
	{
		if( appStricmp(*(*Names)(Index),*Wanted) == 0 )
		{
			Found = (*Names)(Index);
			bFound = TRUE;
			break;
		}
	}
	pthread_mutex_unlock(&GUnixFolderListingsLock);
	return bFound;
}

/**
 * A file the file manager has just made: its folder's listing has it, and the folder's new time, so a folder that
 * gains a file at a time keeps its listing (the change is the file manager's own: a file another program makes there
 * in the same instant is missed until the folder changes again).
 */
static void NoteUnixFileMade( const char* Path )
{
	const char* Slash = ::strrchr(Path,'/');
	if( !Slash || Slash == Path )
	{
		return;
	}
	const FString PathName = UTF8_TO_TCHAR(Path);
	const INT SlashIndex = PathName.InStr(TEXT("/"),TRUE);
	if( SlashIndex <= 0 )
	{
		return;
	}
	const FString FolderName = PathName.Left(SlashIndex);
	const FString Name = PathName.Mid(SlashIndex + 1);
	struct stat FolderStat;
	const UBOOL bStat = ::stat(TCHAR_TO_UTF8(*FolderName),&FolderStat) == 0;
	pthread_mutex_lock(&GUnixFolderListingsLock);
	FUnixFolderListing* Kept = FindUnixFolderListing(FolderName);
	if( !bStat )
	{
		if( Kept )
		{
			GUnixFolderListings->Remove(Kept - GUnixFolderListings->GetTypedData());
		}
	}
	else if( Kept )
	{
		UBOOL bListed = FALSE;
		for( INT Index = 0; Index < Kept->Names.Num() && !bListed; Index++ )
		{
			bListed = appStrcmp(*Kept->Names(Index),*Name) == 0;
		}
		if( !bListed )
		{
			new(Kept->Names) FString(Name);
		}
		Kept->ModifiedTime = FolderStat.st_mtim;
	}
	else
	{
		TArray<FString> Names;
		if( ReadUnixFolder(TCHAR_TO_UTF8(*FolderName),Names) )
		{
			KeepUnixFolderListing(FolderName,FolderStat.st_mtim,Names);
		}
	}
	pthread_mutex_unlock(&GUnixFolderListingsLock);
}

// See if file specified by (Path) exists with a different case. This
//  assumes that the directories specified exist with the given case, and
//  only looks at the file part of the path. The first file found via
//  readdir() is the one picked, which may not be the first in ASCII order.
//  If a file is found, (Path) is overwritten to reflect the new case, and
//  (true) is returned. If no file is found, (Path) is untouched, and (false)
//  is returned.
//
// Path must be in UTF-8 format! We will be writing to this string, so you
//  must own the buffer.
UBOOL FFileManagerUnix::FindAlternateFileCase(char *Path)
{
	// do insensitive check only if the current path doesn't exist...
	if (::access(Path, F_OK) == 0)
	{
		return TRUE;
	}

	UBOOL retval = FALSE;
	char *ptr = ::strrchr(Path, TEXT('/'));
	char *filename = (ptr != NULL) ? ptr + 1 : Path;
	char *basedir = (ptr != NULL) ? Path : ((char *) ".");

	if (ptr != NULL)
		*ptr = '\0';  // separate dir and filename.

	// fast rejection: only check this if there's no wildcard in filename.
	if (::strchr(filename, '*') == NULL)
	{
		FString Found;
		if (FindInUnixFolder(basedir, filename, Found))
		{
			::strcpy(filename, TCHAR_TO_UTF8(*Found));  // overwrite with new case.
			retval = TRUE;
		}
	}

	if (ptr != NULL)
		*ptr = '/';  // recombine dir and filename into one path.

	return retval;
}


FString FFileManagerUnix::ConvertToUnixPath(const TCHAR *WinPath)
{
	FString RetVal(WinPath);

	// Convert dir separators.
	RetVal = RetVal.Replace(TEXT("\\"), TEXT("/"));

	char *Scratch = new char[(RetVal.Len() + 1) * 6];
	strcpy(Scratch, TCHAR_TO_UTF8(*RetVal));

	// fast rejection: only check this if the current path doesn't exist...
	char *LastSlash = ::strrchr(Scratch, '/');
	if (::access(Scratch, F_OK) == 0)
	{
	}
	else if (LastSlash != NULL && LastSlash != Scratch && (*LastSlash = '\0', ::access(Scratch, F_OK) == 0))
	{
		// (the folder is there as it is spelled, as it mostly is: only the file's name is looked for)
		*LastSlash = '/';
		FindAlternateFileCase(Scratch);
		RetVal = UTF8_TO_TCHAR(Scratch);
	}
	else
	{
		if (LastSlash != NULL)
		{
			*LastSlash = '/';
		}
		char *Cur = Scratch;
		if (*Cur == '/')
		{
			Cur++;
		}

		UBOOL KeepLooking = TRUE;
		while (KeepLooking)
		{
			Cur = ::strchr(Cur, TEXT('/'));
			if (Cur != NULL)
			{
				*Cur = '\0';  // null-terminate so we have this chunk of path.
			}

			KeepLooking = FindAlternateFileCase(Scratch);

			if (Cur == NULL)
			{
				KeepLooking = FALSE;
			}
			else
			{
				*Cur = '/';   // reset string for next check.
				Cur++;
			}
		}
		RetVal = UTF8_TO_TCHAR(Scratch);
	}

	delete[] Scratch;
	return RetVal;
}

#endif

