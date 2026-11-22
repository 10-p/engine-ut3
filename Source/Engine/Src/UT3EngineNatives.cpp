/*=============================================================================
	UT3EngineNatives.cpp: Engine natives that retail UT3 2.1 script declares
	and Epic's main line of January 2008 does not have. Written from the
	script declarations and their use in retail script.
=============================================================================*/

#include "EnginePrivate.h"
#include "UnNet.h"
#include "EngineUserInterfaceClasses.h"
#include "EngineUIPrivateClasses.h"
#include "ProfileDefaults.h"

/*-----------------------------------------------------------------------------
	Canvas.
-----------------------------------------------------------------------------*/

/** DrawTile for any kind of texture (a ScriptedTexture, a render target). */
void UCanvas::execDrawTileNew( FFrame& Stack, RESULT_DECL )
{
	P_GET_OBJECT(UTexture,Tex);
	P_GET_FLOAT(XL);
	P_GET_FLOAT(YL);
	P_GET_FLOAT(U);
	P_GET_FLOAT(V);
	P_GET_FLOAT(UL);
	P_GET_FLOAT(VL);
	P_FINISH;
	if( !Tex )
	{
		return;
	}

	const FLOAT X = OrgX + CurX;
	const FLOAT Y = OrgY + CurY;
	const FLOAT SizeX = Tex->GetSurfaceWidth();
	const FLOAT SizeY = Tex->GetSurfaceHeight();
	if ( Canvas != NULL && XL > 0.f && YL > 0.f && SizeX > 0.f && SizeY > 0.f )
	{
		// clip to the canvas the way DrawTile does
		const FLOAT MyClipX = OrgX + ClipX;
		const FLOAT MyClipY = OrgY + ClipY;
		const FLOAT w = X + XL > MyClipX ? MyClipX - X : XL;
		const FLOAT h = Y + YL > MyClipY ? MyClipY - Y : YL;
		::DrawTile( Canvas, X, Y, w, h, U/SizeX, V/SizeY, UL/SizeX * w/XL, VL/SizeY * h/YL, DrawColor, Tex->Resource );
	}
	CurX += XL;
	CurYL = Max(CurYL,YL);
}
IMPLEMENT_FUNCTION( UCanvas, INDEX_NONE, execDrawTileNew );

/** The inverse of Project: canvas pixel X and Y with the depth Project returns in Z, to a world position. */
void UCanvas::execDeProject( FFrame& Stack, RESULT_DECL )
{
	P_GET_VECTOR(Location);
	P_FINISH;

	FVector WorldPoint(0,0,0);
	if ( SceneView != NULL && ClipX > 0.f && ClipY > 0.f )
	{
		const FVector4 ScreenPoint(
			(Location.X - ClipX/2.f) / (ClipX/2.f),
			-(Location.Y - ClipY/2.f) / (ClipY/2.f),
			Location.Z,
			1.f );
		const FVector4 Homogeneous = SceneView->InvViewProjectionMatrix.TransformFVector4(ScreenPoint);
		if ( Abs(Homogeneous.W) > SMALL_NUMBER )
		{
			WorldPoint = FVector(Homogeneous.X, Homogeneous.Y, Homogeneous.Z) / Homogeneous.W;
		}
	}
	*(FVector*)Result = WorldPoint;
}
IMPLEMENT_FUNCTION( UCanvas, INDEX_NONE, execDeProject );

/*-----------------------------------------------------------------------------
	ScriptedTexture. Epic's, from the main line of May 2009, where the class
	and its script are the same as in retail UT3.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(UScriptedTexture);

TArray<UScriptedTexture*> UScriptedTexture::GScriptedTextures;

UScriptedTexture::UScriptedTexture()
{
	if (!IsTemplate())
	{
		GScriptedTextures.AddItem(this);
	}
}

void UScriptedTexture::BeginDestroy()
{
	GScriptedTextures.RemoveItem(this);

	Super::BeginDestroy();
}

void UScriptedTexture::UpdateResource()
{
	Super::UpdateResource();

	bNeedsUpdate = TRUE;
}

void UScriptedTexture::CheckUpdate()
{
	if (bNeedsUpdate)
	{
		// reset bNeedsUpdate first so that the Render() call can request a subsequent update by setting the flag TRUE again
		bNeedsUpdate = FALSE;

		// construct and initialize a Canvas if necessary
		UCanvas* CanvasObject = (UCanvas*)StaticFindObjectFast(UCanvas::StaticClass(), UObject::GetTransientPackage(), FName(TEXT("CanvasObject")));
		if (CanvasObject == NULL)
		{
			CanvasObject = ConstructObject<UCanvas>(UCanvas::StaticClass(), UObject::GetTransientPackage(), TEXT("CanvasObject"));
			CanvasObject->AddToRoot();
		}
		
		CanvasObject->Init();
		CanvasObject->SizeX = SizeX;
		CanvasObject->SizeY = SizeY;
		CanvasObject->Update();

		// skip the clear if we are told to
		if (bSkipNextClear)
		{
			// set the render target, but don't clear
			ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER(
							SkipClearTextureRTCommand,
							FTextureRenderTarget2DResource*, TextureRenderTarget, (FTextureRenderTarget2DResource*)GetRenderTargetResource(),
						{
							RHISetRenderTarget(TextureRenderTarget->GetRenderTargetSurface(), FSurfaceRHIRef());
							RHISetViewport(0, 0, 0.0f, TextureRenderTarget->GetSizeX(), TextureRenderTarget->GetSizeY(), 1.0f);
						});

			// reset the skip clear flag each frame
			bSkipNextClear = FALSE;
		}
		else
		{
			// clear the texture
			ENQUEUE_UNIQUE_RENDER_COMMAND_TWOPARAMETER(
							ClearTextureRTCommand,
							FTextureRenderTarget2DResource*, TextureRenderTarget, (FTextureRenderTarget2DResource*)GetRenderTargetResource(),
							FLinearColor, TextureClearColor, ClearColor,
						{
							RHISetRenderTarget(TextureRenderTarget->GetRenderTargetSurface(), FSurfaceRHIRef());
							RHISetViewport(0, 0, 0.0f, TextureRenderTarget->GetSizeX(), TextureRenderTarget->GetSizeY(), 1.0f);
							RHIClear(TRUE, TextureClearColor, FALSE, 0.f, FALSE, 0);
						});
		}

		// render to the texture resource
		FCanvas InternalCanvas(GetRenderTargetResource(), NULL);
		CanvasObject->Canvas = &InternalCanvas;
		Render(CanvasObject);
		CanvasObject->Canvas = NULL;
		InternalCanvas.Flush();
		ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER(
						ResolveCanvasRTCommand,
						FRenderTarget*, CanvasRenderTarget, GetRenderTargetResource(),
					{
						RHICopyToResolveTarget(CanvasRenderTarget->GetRenderTargetSurface(), FALSE, FResolveParams());
					});
	}
}

void UScriptedTexture::Render(UCanvas* C)
{
	// only allow script to be called during gameplay
	if (GWorld != NULL && GWorld->HasBegunPlay())
	{
		delegateRender(C);
	}
}

/*-----------------------------------------------------------------------------
	Actor, Engine, WorldInfo.
-----------------------------------------------------------------------------*/

/** The flag of the red or the blue team. The engine knows flags only by name: the nearest thing to UTGame's flag base class. */
AActor* AActor::GetUTFlag(UBOOL bIsRed)
{
	static FName NAME_UTCTFFlag(TEXT("UTCTFFlag"));
	for ( FActorIterator It; It; ++It )
	{
		AActor* Candidate = *It;
		if ( Candidate->GetTeamNum() != (bIsRed ? 0 : 1) )
		{
			continue;
		}
		for ( UClass* TestClass = Candidate->GetClass(); TestClass != NULL; TestClass = TestClass->GetSuperClass() )
		{
			if ( TestClass->GetFName() == NAME_UTCTFFlag )
			{
				return Candidate;
			}
		}
	}
	return NULL;
}

/** A cheat stops award progress for the session (Core's award lock). */
void UEngine::CheatWasEnabled()
{
	appCheatWasEnabled();
}

UBOOL AWorldInfo::MapExists(const FString& MapName)
{
	// the name may carry URL options ("WAR-Torlan?LinkSetup=...")
	const FURL MapURL(NULL, *MapName, TRAVEL_Absolute);
	FString PackageFilename;
	return GPackageFileCache->FindPackageFile(*MapURL.Map, NULL, PackageFilename);
}

/*-----------------------------------------------------------------------------
	Player: the files a client downloads from the server it is joining.
-----------------------------------------------------------------------------*/

/** The connection to the server being joined, if a join is pending. */
static UNetConnection* GetPendingServerConnection()
{
	UGameEngine* GameEngine = Cast<UGameEngine>(GEngine);
	if ( GameEngine != NULL && GameEngine->GPendingLevel != NULL && GameEngine->GPendingLevel->NetDriver != NULL )
	{
		return GameEngine->GPendingLevel->NetDriver->ServerConnection;
	}
	return NULL;
}

UBOOL UPlayer::IsDownloading()
{
	UNetConnection* Connection = GetPendingServerConnection();
	return Connection != NULL && Connection->Download != NULL;
}

void UPlayer::SkipDownload()
{
	UNetConnection* Connection = GetPendingServerConnection();
	if ( Connection != NULL && Connection->Download != NULL )
	{
		Connection->Download->TrySkipFile();
	}
}

void UPlayer::execGetDownloadListInfo( FFrame& Stack, RESULT_DECL )
{
	P_GET_TARRAY_OPTX_REF(FName,DownloadList,TArray<FName>());
	P_GET_TARRAY_OPTX_REF(FGuid,GUIDList,TArray<FGuid>());
	P_FINISH;

	DownloadList.Empty();
	GUIDList.Empty();

	UNetConnection* Connection = GetPendingServerConnection();
	if ( Connection != NULL && Connection->PackageMap != NULL )
	{
		for ( INT PackageIndex = 0; PackageIndex < Connection->PackageMap->List.Num(); PackageIndex++ )
		{
			const FPackageInfo& Info = Connection->PackageMap->List(PackageIndex);
			if ( Info.PackageFlags & PKG_Need )
			{
				DownloadList.AddItem(Info.PackageName);
				GUIDList.AddItem(Info.Guid);
			}
		}
	}
	*(INT*)Result = DownloadList.Num();
}

void UPlayer::execGetDownloadStatus( FFrame& Stack, RESULT_DECL )
{
	P_GET_NAME_OPTX_REF(File,NAME_None);
	P_GET_INT_OPTX_REF(Size,0);
	P_GET_INT_OPTX_REF(NumReceived,0);
	P_GET_BYTE_OPTX_REF(Optional,0);
	P_FINISH;

	FLOAT Percent = 0.f;
	UNetConnection* Connection = GetPendingServerConnection();
	if ( Connection != NULL && Connection->Download != NULL )
	{
		UDownload* Download = Connection->Download;
		if ( Download->Info != NULL )
		{
			File = Download->Info->PackageName;
			Optional = (Download->Info->PackageFlags & PKG_ClientOptional) ? 1 : 0;
		}
		Size = Download->FileSize;
		NumReceived = Download->Transfered;
		if ( Download->FileSize > 0 )
		{
			Percent = 100.f * FLOAT(Download->Transfered) / FLOAT(Download->FileSize);
		}
	}
	*(FLOAT*)Result = Percent;
}

/*-----------------------------------------------------------------------------
	Settings: access by name to the properties marked databinding.
-----------------------------------------------------------------------------*/

/** Whether a databinding property can be read and written as text: no objects, delegates, arrays or structs. */
static UBOOL IsTextDataBindingProperty( UProperty* Property )
{
	return (Property->PropertyFlags & CPF_DataBinding) != 0
		&&	Property->ArrayDim == 1
		&&	Cast<UObjectProperty>(Property,CLASS_IsAUObjectProperty) == NULL
		&&	Cast<UDelegateProperty>(Property) == NULL
		&&	Cast<UArrayProperty>(Property) == NULL
		&&	Cast<UStructProperty>(Property,CLASS_IsAUStructProperty) == NULL;
}

void USettings::GetDataBindingProperties(TArray<FName>& DataBindingProperties)
{
	DataBindingProperties.Empty();
	for ( TFieldIterator<UProperty,CLASS_IsAUProperty> It(GetClass()); It; ++It )
	{
		if ( IsTextDataBindingProperty(*It) )
		{
			DataBindingProperties.AddItem(It->GetFName());
		}
	}
}

UBOOL USettings::GetDataBindingValue(FName Property,FString& Value,UBOOL bIgnoreDefaults)
{
	UProperty* Prop = FindField<UProperty>(GetClass(), Property);
	if ( Prop == NULL || !IsTextDataBindingProperty(Prop) )
	{
		return FALSE;
	}
	if ( bIgnoreDefaults && Prop->Identical((BYTE*)this + Prop->Offset, (BYTE*)GetClass()->GetDefaultObject() + Prop->Offset) )
	{
		return FALSE;
	}
	Value = TEXT("");
	Prop->ExportTextItem(Value, (BYTE*)this + Prop->Offset, NULL, this, 0);
	return TRUE;
}

UBOOL USettings::SetDataBindingValue(FName Property,const FString& Value)
{
	UProperty* Prop = FindField<UProperty>(GetClass(), Property);
	if ( Prop == NULL || !IsTextDataBindingProperty(Prop) )
	{
		return FALSE;
	}
	return Prop->ImportText(*Value, (BYTE*)this + Prop->Offset, 0, this) != NULL;
}

/*-----------------------------------------------------------------------------
	Online: profile settings, auto login, search results, player ranking.
-----------------------------------------------------------------------------*/

/** Gives every setting the defaults list has an entry in the profile; entries the profile already has keep their values. */
void UOnlineProfileSettings::ReconcileProfileSettings()
{
	// the game ini's [ufront.ProfileDefaults] first (ProfileDefaults.h)
	ufrontApplyProfileDefaults(this);
	for ( INT DefaultIndex = 0; DefaultIndex < DefaultSettings.Num(); DefaultIndex++ )
	{
		const FOnlineProfileSetting& DefaultSetting = DefaultSettings(DefaultIndex);
		UBOOL bFound = FALSE;
		for ( INT SettingIndex = 0; SettingIndex < ProfileSettings.Num(); SettingIndex++ )
		{
			if ( ProfileSettings(SettingIndex).ProfileSetting.PropertyId == DefaultSetting.ProfileSetting.PropertyId )
			{
				bFound = TRUE;
				break;
			}
		}
		if ( !bFound )
		{
			ProfileSettings.AddItem(DefaultSetting);
		}
	}
}

/** Whether the command line names an account to log in with (-Login= and -Password=). */
void UOnlineSubsystem::execCanAutoLogin( FFrame& Stack, RESULT_DECL )
{
	P_FINISH;
	FString Login, Password;
	*(UBOOL*)Result = Parse(appCmdLine(), TEXT("Login="), Login) && Parse(appCmdLine(), TEXT("Password="), Password)
		&& Login.Len() > 0 && Password.Len() > 0;
}

/**
 * Placeholders for servers that a search did not return (history, favorites): a result with the server's last known
 * name and, where one is known, its address, which the browser connects to when the result is chosen.
 */
static void AddPlaceholderServer( UUIDataStore_OnlineGameSearch* DataStore, const FString& ServerName, const FString& ServerIP )
{
	UOnlineGameSearch* Search = DataStore->eventGetCurrentGameSearch();
	if( Search == NULL )
	{
		return;
	}
	// (not twice, and not beside the same server found by the search itself)
	for( INT ResultIndex=0; ResultIndex<Search->Results.Num(); ResultIndex++ )
	{
		const UOnlineGameSettings* Existing = Search->Results(ResultIndex).GameSettings;
		if( Existing && ((ServerIP.Len() && Existing->ServerIP == ServerIP) || (!ServerIP.Len() && Existing->OwningPlayerName == ServerName)) )
		{
			return;
		}
	}
	UClass* SettingsClass = Search->GameSettingsClass ? Search->GameSettingsClass : UOnlineGameSettings::StaticClass();
	UOnlineGameSettings* Settings = ConstructObject<UOnlineGameSettings>( SettingsClass );
	Settings->OwningPlayerName = ServerName;
	Settings->ServerIP = ServerIP;
	const INT NewIndex = Search->Results.AddZeroed();
	Search->Results(NewIndex).GameSettings = Settings;
	Search->Results(NewIndex).PlatformData = NULL;
}

void UUIDataStore_OnlineGameSearch::AddOfflineServer(const FString& OwningPlayerId,const FString& ServerName)
{
	AddPlaceholderServer( this, ServerName, FString() );
}

void UUIDataStore_OnlineGameSearch::AddJoinableOfflineServer(const FString& OwningPlayerId,const FString& ServerName,const FString& ServerIP)
{
	AddPlaceholderServer( this, ServerName, ServerIP );
}

/** Takes the player's rating from the first row of a finished stats read: the last integer column. */
void UUIDataStore_OnlinePlayerData::StorePlayerRankingQueryValue(class UOnlineStatsRead* RankingQuery)
{
	if ( RankingQuery != NULL && RankingQuery->Rows.Num() > 0 )
	{
		const FOnlineStatsRow& Row = RankingQuery->Rows(0);
		for ( INT ColumnIndex = Row.Columns.Num() - 1; ColumnIndex >= 0; ColumnIndex-- )
		{
			INT Value = 0;
			if ( Row.Columns(ColumnIndex).StatValue.Type == SDT_Int32 )
			{
				Row.Columns(ColumnIndex).StatValue.GetData(Value);
				PlayerRanking = Value;
				PlayerRankingLastQueryTime = GWorld != NULL ? GWorld->GetRealTimeSeconds() : 0.f;
				break;
			}
		}
	}
}

/*-----------------------------------------------------------------------------
	UI: styles and the mouse bounds of a scene.
-----------------------------------------------------------------------------*/

void UUIObject::execResolveStyles( FFrame& Stack, RESULT_DECL )
{
	P_GET_UBOOL_OPTX(bClearExistingValue,FALSE);
	P_FINISH;
	*(UBOOL*)Result = ResolveStyles(bClearExistingValue);
}

void UUIScene::SetMouseBounds(BYTE Face,FLOAT Value,UBOOL bPixelValue,class UUIObject* BoundaryObject)
{
	if ( Face < UIFACE_MAX )
	{
		// an object, if given, takes the place of the value for this face
		MouseBounds.BoundaryObject[Face] = BoundaryObject;
		if ( BoundaryObject == NULL )
		{
			MouseBounds.Value[Face] = Value;
			MouseBounds.bPixelValue[Face] = bPixelValue ? 1 : 0;
		}
		bMouseBoundsSet = TRUE;
	}
}

void UUIScene::ResetMouseBounds()
{
	const UUIScene* DefaultScene = GetClass()->GetDefaultObject<UUIScene>();
	MouseBounds = DefaultScene->MouseBounds;
	bMouseBoundsSet = FALSE;
}

/*-----------------------------------------------------------------------------
	GameInfo.
-----------------------------------------------------------------------------*/

/** Players that count for the server's listing: humans, those still travelling included. */
INT AGameInfo::CurrentPlayerCount()
{
	return NumPlayers + NumTravellingPlayers;
}

/** The next player id no player info is using. Player infos outlive a seamless map change, so an id can be taken already. */
INT AGameInfo::GetNextPlayerID()
{
	for ( ;; )
	{
		const INT Candidate = CurrentID++;
		UBOOL bInUse = FALSE;
		if ( GameReplicationInfo != NULL )
		{
			for ( INT PRIIndex = 0; PRIIndex < GameReplicationInfo->PRIArray.Num(); PRIIndex++ )
			{
				APlayerReplicationInfo* PRI = GameReplicationInfo->PRIArray(PRIIndex);
				if ( PRI != NULL && PRI->PlayerID == Candidate )
				{
					bInUse = TRUE;
					break;
				}
			}
		}
		if ( !bInUse )
		{
			return Candidate;
		}
	}
}
