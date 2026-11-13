/**
 *
 * Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
 */

#include "GameFramework.h"


IMPLEMENT_CLASS(AGamePlayerController);


void AGamePlayerController::GetChapterStrings( int eChapter, FString& ChapterName,FString& ActName )
{
	UDataStoreClient* DataStoreClient = UUIInteraction::GetDataStoreClient(); 

	if( DataStoreClient != NULL ) 
	{ 
// 		INT MapIdx = eChapter;
// 
// 		UUIDataStore_WarfareGameResource* WarfareDataStore = Cast<UUIDataStore_WarfareGameResource>(DataStoreClient->FindDataStore(FName(TEXT("WarfareGameResources")))); 
// 
// 		if(WarfareDataStore) 
// 		{ 
// 			TArray<UUIResourceDataProvider*> Providers;
// 			WarfareDataStore->ListElementProviders.MultiFind(TEXT("WarfareMaps"), Providers);
// 
// 			if(Providers.IsValidIndex(MapIdx))
// 			{
// 				UUIDataProvider_WarfareMaps* Map = (UUIDataProvider_WarfareMaps*)Providers(MapIdx);
// 
// 				ChapterName=Map->FriendlyName;
// 
// 				switch(Map->Filter)
// 				{
// 				case 0:
// 					ActName=Localize(TEXT("ContinueCampaignMenu"),TEXT("Act1_GameName"),TEXT("warfaregame"));
// 					break;
// 				case 1:
// 					ActName=Localize(TEXT("ContinueCampaignMenu"),TEXT("Act2_GameName"),TEXT("warfaregame"));
// 					break;
// 				case 2:
// 					ActName=Localize(TEXT("ContinueCampaignMenu"),TEXT("Act3_GameName"),TEXT("warfaregame"));
// 					break;
// 				case 3:
// 					ActName=Localize(TEXT("ContinueCampaignMenu"),TEXT("Act4_GameName"),TEXT("warfaregame"));
// 					break;
// 				case 4:
// 					ActName=Localize(TEXT("ContinueCampaignMenu"),TEXT("Act5_GameName"),TEXT("warfaregame"));
// 					break;
// 				}
// 			}
// 		} 
	}
}



