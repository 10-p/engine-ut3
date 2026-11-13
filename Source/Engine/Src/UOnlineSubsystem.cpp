/**
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "EnginePrivate.h"
#include "DownloadableContent.h"


IMPLEMENT_CLASS(UOnlineSubsystem);
IMPLEMENT_CLASS(UOnlineGameSettings);
IMPLEMENT_CLASS(UOnlineGameSearch);

void UOnlineSubsystem::execUniqueNetIdToString( FFrame& Stack, RESULT_DECL )
{
	P_GET_STRUCT_REF(FUniqueNetId,IdToConvert);
	P_FINISH;
	*(FString*)Result=UniqueNetIdToString(IdToConvert);
}
void UOnlineSubsystem::execStringToUniqueNetId( FFrame& Stack, RESULT_DECL )
{
	P_GET_STR(UniqueNetIdString);
	P_GET_STRUCT_REF(FUniqueNetId,out_UniqueId);
	P_FINISH;
	*(UBOOL*)Result=StringToUniqueNetId(UniqueNetIdString,out_UniqueId);
}

/**
 * Generates a string representation of a UniqueNetId struct.
 *
 * @param	IdToConvert		the unique net id that should be converted to a string.
 *
 * @return	the specified UniqueNetId represented as a string.
 */
FString UOnlineSubsystem::UniqueNetIdToString( const FUniqueNetId& IdToConvert )
{
#if !XBOX
	return FString::Printf(TEXT("%d"), IdToConvert.ToDWORD());
#else
	return FString();
#endif
}

/**
 * Converts a string representing a UniqueNetId into a UniqueNetId struct.
 *
 * @param	UniqueNetIdString	the string containing the text representation of the unique id.
 * @param	out_UniqueId		will receive the UniqueNetId generated from the string.
 *
 * @return	TRUE if the string was successfully converted into a UniqueNetId; FALSE if the string was not a valid UniqueNetId.
 */
UBOOL UOnlineSubsystem::StringToUniqueNetId( const FString& UniqueNetIdString, FUniqueNetId& out_UniqueId )
{
#if !XBOX
	out_UniqueId = (DWORD)appAtoi(*UniqueNetIdString);
	return TRUE;
#else
	return FALSE;
#endif
}

/**
 * Handle downloaded content in a platform-independent way
 *
 * @param Content The content descriptor that describes the downloaded content files
 *
 * @param return TRUE is successful
 */
UBOOL UOnlineSubsystem::ProcessDownloadedContent(const FOnlineContent& Content)
{
	// use engine DLC function
	GDownloadableContent->InstallDownloadableContent(*Content.FriendlyName, Content.ContentPackages, Content.ContentFiles, Content.UserIndex);

	return TRUE;
}

/**
 * Flush downloaded content for all users, making the engine stop using the content
 *
 * @param MaxNumUsers Platform specific max number of users to flush (this will iterate over all users from 0 to MaxNumUsers, as well as NO_USER 
 */
void UOnlineSubsystem::FlushAllDownloadedContent(INT MaxNumUsers)
{
	GDownloadableContent->RemoveAllDownloadableContent(MaxNumUsers);
}
