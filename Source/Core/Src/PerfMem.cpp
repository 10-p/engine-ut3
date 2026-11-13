/**
 * PerfMem
 *
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */


#include "CorePrivate.h"
#include "PerfMem.h"

MemRunDatum::MemRunDatum( FString InLevelName, INT InBuiltFromChangelist, PerfMemRunResult InRunResult ):
LevelName(InLevelName), BuiltFromChangelist(InBuiltFromChangelist), RunResult(InRunResult)
{
	Prefix = TEXT( "sqlcmd -S DB-02 -d \"PerfMem\" -E -Q " );
}

FString MemRunDatum::GetInsertSQLOld() const
{
	FString Retval;

	//const FString SQLCommand = FString::Printf( TEXT( "\"INSERT INTO MemRuns SELECT ID, %d, %f, %f, %f FROM Levels WHERE '%s'=LevelName\"    " ), BuiltFromChangelist, Audio, Physical, Virtual, *LevelName );

//	const FString SQLCommand = FString::Printf( TEXT( "\"INSERT INTO MemRuns ( LevelID, BuiltFromChangelist, Audio, Virtual, Physical, cock smack thirty ) SELECT ID, %d, %f, %f, %f, 8 FROM Levels WHERE '%s'=LevelName\"    " ), BuiltFromChangelist, Audio, Physical, Virtual, *LevelName );

//	Retval = Prefix + SQLCommand;

	return Retval;
}



FString MemRunDatum::GetInsertSQL() const
{
	FString Retval;

	FString SQLCommand = FString::Printf( TEXT( "\"INSERT INTO MemRuns ( LevelID, BuiltFromChangelist, RunResult" ) ); 

#if STATS
	// get all of the column names
	const FStatGroup* MemGroup = GStatManager.GetGroup( STATGROUP_Memory );

	const FMemoryCounter* Curr = MemGroup->FirstMemoryCounter;

	FString StatNames;
	FString StatValues;

	while( Curr != NULL )
	{
		const EMemoryStats CurrStat = static_cast<EMemoryStats>(Curr->StatId);

		StatNames += FString::Printf( TEXT( ", [%s]"), GStatManager.GetStatName( Curr->StatId ) ); 
		StatValues += FString::Printf( TEXT( ", %.2f"), Curr->Value/1024.0f ); 

		Curr = (const FMemoryCounter*)Curr->Next;
	}

	SQLCommand += StatNames;
	SQLCommand += FString::Printf( TEXT( " ) SELECT LevelName, %d, '%s'"), BuiltFromChangelist, *RunResultValues[RunResult] );
	SQLCommand += StatValues;


	SQLCommand += FString::Printf( TEXT( " FROM Levels WHERE '%s'=LevelName\""), *LevelName );


	Retval = Prefix + SQLCommand;

#endif // STATS

	return Retval;
}



void MemRunDatum::WriteToBatFile()
{
#if !PS3
	// Create folder for Memory chart data.
	const FString OutputDir = appGameDir() + TEXT("Logs") + PATH_SEPARATOR;
	GFileManager->MakeDirectory( *OutputDir );

	// Create archive for log data.
	FArchive* OutputFile = GFileManager->CreateFileWriter( *FString(OutputDir + TEXT( "SQLCmds.bat" )), FILEWRITE_Append );

	if( OutputFile != NULL )
	{
		OutputFile->Logf( *GetInsertSQL() );


		OutputFile->Logf( LINE_TERMINATOR LINE_TERMINATOR LINE_TERMINATOR );

		// Flush, close and delete.
		delete OutputFile;
	}

#endif // !PS3
}

