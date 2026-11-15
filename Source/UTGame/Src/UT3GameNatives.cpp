/*=============================================================================
	UT3GameNatives.cpp: UTGame natives and native classes that retail UT3 2.1
	script declares and Epic's main line of January 2008 does not have.
	Written from the script declarations and their use in retail script.
=============================================================================*/

#include "UTGame.h"
#include "EngineAnimClasses.h"
#include "EngineMaterialClasses.h"
#include "EngineSoundClasses.h"
#include "EngineSoundNodeClasses.h"
#include "UTGamevehicleClasses.h"
#include "UTGameUIClasses.h"
#include "UTGameUIFrontEndClasses.h"

/*-----------------------------------------------------------------------------
	UUTUIDataStore_2DStringList: named tables of strings for UILists. A field
	is a table, a list of the field is a column, a string of a list is a row.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(UUTUIDataStore_2DStringList);

INT UUTUIDataStore_2DStringList::GetFieldIndex(FName FieldName)
{
	for ( INT FieldIndex = 0; FieldIndex < ListData.Num(); FieldIndex++ )
	{
		if ( ListData(FieldIndex).Tag == FieldName )
		{
			return FieldIndex;
		}
	}
	return INDEX_NONE;
}

const FSAEditorData* UUTUIDataStore_2DStringList::FindEditorListData( FName FieldName ) const
{
	for ( INT DataIndex = 0; DataIndex < EditorListData.Num(); DataIndex++ )
	{
		if ( EditorListData(DataIndex).Tag == FieldName )
		{
			return &EditorListData(DataIndex);
		}
	}
	for ( INT DataIndex = 0; DataIndex < ConstEditorListData.Num(); DataIndex++ )
	{
		if ( ConstEditorListData(DataIndex).Tag == FieldName )
		{
			return &ConstEditorListData(DataIndex);
		}
	}
	return NULL;
}

/* === UIListElementProvider === */

TArray<FName> UUTUIDataStore_2DStringList::GetElementProviderTags()
{
	TArray<FName> Result;
	for ( INT FieldIndex = 0; FieldIndex < ListData.Num(); FieldIndex++ )
	{
		Result.AddUniqueItem(ListData(FieldIndex).Tag);
	}

	// in the editor the fields exist only as column sets
	if ( GIsEditor && !GIsGame )
	{
		for ( INT DataIndex = 0; DataIndex < EditorListData.Num(); DataIndex++ )
		{
			Result.AddUniqueItem(EditorListData(DataIndex).Tag);
		}
		for ( INT DataIndex = 0; DataIndex < ConstEditorListData.Num(); DataIndex++ )
		{
			Result.AddUniqueItem(ConstEditorListData(DataIndex).Tag);
		}
	}
	return Result;
}

INT UUTUIDataStore_2DStringList::GetElementCount( FName FieldName )
{
	const INT FieldIndex = GetFieldIndex(FieldName);
	return ListData.IsValidIndex(FieldIndex) ? ListData(FieldIndex).RowStates.Num() : 0;
}

UBOOL UUTUIDataStore_2DStringList::GetListElements( FName FieldName, TArray<INT>& out_Elements )
{
	const INT FieldIndex = GetFieldIndex(FieldName);
	if ( ListData.IsValidIndex(FieldIndex) )
	{
		for ( INT RowIndex = 0; RowIndex < ListData(FieldIndex).RowStates.Num(); RowIndex++ )
		{
			out_Elements.AddUniqueItem(RowIndex);
		}
		return TRUE;
	}
	return FALSE;
}

UBOOL UUTUIDataStore_2DStringList::IsElementEnabled( FName FieldName, INT CollectionIndex )
{
	const INT FieldIndex = GetFieldIndex(FieldName);
	if ( ListData.IsValidIndex(FieldIndex) && ListData(FieldIndex).RowStates.IsValidIndex(CollectionIndex) )
	{
		return ListData(FieldIndex).RowStates(CollectionIndex) != 0;
	}
	return TRUE;
}

TScriptInterface<class IUIListElementCellProvider> UUTUIDataStore_2DStringList::GetElementCellSchemaProvider( FName FieldName )
{
	if ( ListData.IsValidIndex(GetFieldIndex(FieldName)) || FindEditorListData(FieldName) != NULL )
	{
		return TScriptInterface<IUIListElementCellProvider>(this);
	}
	return TScriptInterface<IUIListElementCellProvider>();
}

TScriptInterface<class IUIListElementCellProvider> UUTUIDataStore_2DStringList::GetElementCellValueProvider( FName FieldName, INT ListIndex )
{
	if ( ListData.IsValidIndex(GetFieldIndex(FieldName)) )
	{
		return TScriptInterface<IUIListElementCellProvider>(this);
	}
	return TScriptInterface<IUIListElementCellProvider>();
}

TScriptInterface<class IUIListElementProvider> UUTUIDataStore_2DStringList::ResolveListElementProvider( const FString& PropertyName )
{
	return TScriptInterface<IUIListElementProvider>(this);
}

/* === UIListElementCellProvider === */

void UUTUIDataStore_2DStringList::GetElementCellTags( FName FieldName, TMap<FName,FString>& out_CellTags )
{
	out_CellTags.Empty();

	const INT FieldIndex = GetFieldIndex(FieldName);
	if ( ListData.IsValidIndex(FieldIndex) )
	{
		const TArray<FSAListData>& Lists = ListData(FieldIndex).Lists;
		for ( INT ListIndex = 0; ListIndex < Lists.Num(); ListIndex++ )
		{
			const FSAListData& List = Lists(ListIndex);
			out_CellTags.Set( List.ListTag, List.ColumnHeader.Len() > 0 ? *List.ColumnHeader : *List.ListTag.ToString() );
		}
	}
	else if ( const FSAEditorData* EditorData = FindEditorListData(FieldName) )
	{
		for ( INT TagIndex = 0; TagIndex < EditorData->ListTags.Num(); TagIndex++ )
		{
			out_CellTags.Set( EditorData->ListTags(TagIndex), *EditorData->ListTags(TagIndex).ToString() );
		}
	}
}

UBOOL UUTUIDataStore_2DStringList::GetCellFieldType( FName FieldName, const FName& CellTag, BYTE& out_CellFieldType )
{
	out_CellFieldType = DATATYPE_Property;
	return TRUE;
}

UBOOL UUTUIDataStore_2DStringList::GetCellFieldValue( FName FieldName, const FName& CellTag, INT ListIndex, struct FUIProviderFieldValue& out_FieldValue, INT ArrayIndex )
{
	const INT FieldIndex = GetFieldIndex(FieldName);
	if ( !ListData.IsValidIndex(FieldIndex) )
	{
		return FALSE;
	}

	const TArray<FSAListData>& Lists = ListData(FieldIndex).Lists;
	for ( INT ColumnIndex = 0; ColumnIndex < Lists.Num(); ColumnIndex++ )
	{
		if ( Lists(ColumnIndex).ListTag == CellTag )
		{
			out_FieldValue.PropertyTag = CellTag;
			out_FieldValue.PropertyType = DATATYPE_Property;
			out_FieldValue.StringValue = Lists(ColumnIndex).Strings.IsValidIndex(ListIndex) ? Lists(ColumnIndex).Strings(ListIndex) : FString(TEXT(""));
			return TRUE;
		}
	}
	return FALSE;
}

/* === UIDataProvider interface === */

void UUTUIDataStore_2DStringList::GetSupportedDataFields( TArray<struct FUIDataProviderField>& out_Fields )
{
	const TArray<FName> Tags = GetElementProviderTags();
	for ( INT TagIndex = 0; TagIndex < Tags.Num(); TagIndex++ )
	{
		new(out_Fields) FUIDataProviderField( Tags(TagIndex), DATATYPE_Collection );
	}
}

UBOOL UUTUIDataStore_2DStringList::GetFieldValue( const FString& FieldName, struct FUIProviderFieldValue& out_FieldValue, INT ArrayIndex )
{
	// a field is a whole table: it has no single value
	return FALSE;
}

/*-----------------------------------------------------------------------------
	Native classes of the Titan Pack. What their native side did beyond the
	functions below is not known.
-----------------------------------------------------------------------------*/

IMPLEMENT_CLASS(AUTBetrayalGRI);
IMPLEMENT_CLASS(AUTBetrayalPRI);
IMPLEMENT_CLASS(AUTBetrayalPawn);
IMPLEMENT_CLASS(AUTLinkGenerator);
IMPLEMENT_CLASS(AUTSlowField);
IMPLEMENT_CLASS(AUTVehicle_Eradicator);
IMPLEMENT_CLASS(AUTProj_TransDisc);
IMPLEMENT_CLASS(UUTUIDynamicOptionList);

/** The Betrayal player info of a pawn, a controller or a player info. */
AUTBetrayalPRI* AUTBetrayalGRI::GetBetrayalPRIFor(AActor* A)
{
	if ( A == NULL )
	{
		return NULL;
	}
	if ( AUTBetrayalPRI* PRI = Cast<AUTBetrayalPRI>(A) )
	{
		return PRI;
	}
	if ( APawn* P = A->GetAPawn() )
	{
		return Cast<AUTBetrayalPRI>(P->PlayerReplicationInfo);
	}
	if ( AController* C = A->GetAController() )
	{
		return Cast<AUTBetrayalPRI>(C->PlayerReplicationInfo);
	}
	// anything else (a projectile, a vehicle weapon) answers through who instigated it
	return A->Instigator != NULL ? Cast<AUTBetrayalPRI>(A->Instigator->PlayerReplicationInfo) : NULL;
}

/** In Betrayal two players are on the same team while they are members of the same alliance. */
UBOOL AUTBetrayalGRI::OnSameTeam(AActor* A, AActor* B)
{
	AUTBetrayalPRI* PRIA = GetBetrayalPRIFor(A);
	AUTBetrayalPRI* PRIB = GetBetrayalPRIFor(B);
	if ( PRIA == NULL || PRIB == NULL )
	{
		return FALSE;
	}
	return PRIA == PRIB || (PRIA->CurrentTeam != NULL && PRIA->CurrentTeam == PRIB->CurrentTeam);
}

/** Betrayal has no fixed teams: a pawn has no team number. */
BYTE AUTBetrayalPawn::GetTeamNum()
{
	return 255;
}

FVector AUTVehicle_Eradicator::GetTargetLocation(AActor* RequestedBy, UBOOL bRequestAlternateLoc)
{
	// like the SPMA: the alternate target is the camera of the cannon while it is deployed
	if ( bRequestAlternateLoc )
	{
		for ( INT SeatIndex = 0; SeatIndex < Seats.Num(); SeatIndex++ )
		{
			AUTVWeap_SPMACannon* Gun = Cast<AUTVWeap_SPMACannon>(Seats(SeatIndex).Gun);
			if ( Gun != NULL && Gun->RemoteCamera != NULL && Gun->RemoteCamera->bDeployed )
			{
				return Gun->RemoteCamera->GetTargetLocation(RequestedBy, FALSE);
			}
		}
	}
	return Super::GetTargetLocation(RequestedBy, bRequestAlternateLoc);
}

/*-----------------------------------------------------------------------------
	UTGame, UTPawn, UTVehicle, UTPlayerController.
-----------------------------------------------------------------------------*/

/** Players that count for the server's listing: humans, those still travelling included. */
INT AUTGame::CurrentPlayerCount()
{
	return Super::CurrentPlayerCount();
}

/** Whether this is the low gore edition of the game. No such edition is built from this source; -lowgore asks for it. */
UBOOL AUTGame::IsLowGoreVersion()
{
	static const UBOOL bLowGore = ParseParam(appCmdLine(), TEXT("lowgore"));
	return bLowGore;
}

/** Whether a pawn would fit where it stands with a cylinder of another size, standing on the same floor. */
UBOOL AUTPawn::HeroFits(AUTPawn* P, FLOAT NewRadius, FLOAT NewHeight)
{
	if ( P == NULL || P->CylinderComponent == NULL )
	{
		return FALSE;
	}
	const FVector NewLocation = P->Location + FVector(0.f, 0.f, NewHeight - P->CylinderComponent->CollisionHeight);
	FCheckResult Hit(1.f);
	return !GWorld->EncroachingWorldGeometry(Hit, NewLocation, FVector(NewRadius, NewRadius, NewHeight));
}

void AUTPawn::SetMaxStepHeight(FLOAT NewMaxStepHeight)
{
	MaxStepHeight = NewMaxStepHeight;
}

/**
 * The engine sound's attenuation node is handed over to have its radius corrected, as retail's exe does it: in
 * the node's table of largest radii 3,500 becomes 9,500, and 3,000 and 3,100 become 15,000 (the hover vehicles'
 * engines carry further than their sound cues were saved with).
 */
/** (a distribution keeps its table to itself and its descendants) */
struct FUT3DistributionTable : public FRawDistribution
{
	static TArrayNoInit<FLOAT>& Of( FRawDistribution& Distribution )
	{
		return Distribution.*(&FUT3DistributionTable::LookupTable);
	}
};

void AUTVehicle::SetMaxRadius(USoundNodeAttenuation* Node)
{
	if ( Node == NULL )
	{
		return;
	}
	TArrayNoInit<FLOAT>& Table = FUT3DistributionTable::Of( Node->MaxRadius );
	for ( INT i = 0; i < Table.Num(); i++ )
	{
		FLOAT& Radius = Table(i);
		if ( Radius == 3500.f )
		{
			Radius = 9500.f;
		}
		else if ( Radius == 3100.f || Radius == 3000.f )
		{
			Radius = 15000.f;
		}
	}
}

/** Where a vehicle's picture is in the HUD's texture of the 2.x patches, and where its seats' marks go on it. */
struct FUT3VehicleHudFix
{
	const TCHAR*	ClassName;
	FLOAT			U, UL, V, VL;
	FLOAT			SeatIconPos[5][2];
};

/** Retail's exe carries this table (the packages still have the coordinates of the texture as it first shipped). */
static const FUT3VehicleHudFix GUT3VehicleHudFixes[] =
{
	{ TEXT("UTVehicle_Hoverboard"),					0, 0, 0, 0,			{ {0,0} } },
	{ TEXT("UTVehicle_HellBender_Content"),			877, 79, 9, 119,	{ {0.45f,0.46f}, {0.45f,0.75f} } },
	{ TEXT("UTVehicle_Darkwalker_Content"),			584, 99, 131, 127,	{ {0.54f,0.25f}, {0.54f,0.5f} } },
	{ TEXT("UTVehicle_Paladin"),					798, 84, 147, 125,	{ {0.54f,0.48f} } },
	{ TEXT("UTVehicle_Raptor_Content"),				796, 76, 6, 131,	{ {0.48f,0.46f} } },
	{ TEXT("UTVehicle_Fury_Content"),				643, 146, 4, 119,	{ {0.53f,0.5f} } },
	{ TEXT("UTVehicle_SPMA_Content"),				363, 80, 262, 130,	{ {0.54f,0.3f}, {0.54f,0.7f} } },
	{ TEXT("UTVehicle_Eradicator_Content"),			363, 80, 262, 130,	{ {0.54f,0.7f} } },
	{ TEXT("UTVehicle_Scorpion_Content"),			358, 81, 130, 119,	{ {0.47f,0.44f} } },
	{ TEXT("UTVehicle_Goliath_Content"),			259, 86, 127, 119,	{ {0.31f,0.35f}, {0.48f,0.69f} } },
	{ TEXT("UTVehicle_Scavenger_Content"),			451, 121, 132, 119,	{ {0.46f,0.46f} } },
	{ TEXT("UTVehicle_Manta_Content"),				292, 118, 4, 119,	{ {0.47f,0.42f} } },
	{ TEXT("UTVehicle_Nemesis"),					257, 90, 261, 135,	{ {0.47f,0.46f} } },
	{ TEXT("UTVehicle_Viper_Content"),				453, 73, 264, 122,	{ {0.515f,0.55f} } },
	{ TEXT("UTVehicle_Nightshade_Content"),			695, 91, 152, 119,	{ {0.46f,0.46f} } },
	{ TEXT("UTVehicle_Cicada_Content"),				529, 106, 3, 119,	{ {0.47f,0.25f}, {0.47f,0.58f} } },
	{ TEXT("UTVehicle_ShieldedTurret"),				413, 110, 4, 119,	{ {0.48f,0.65f} } },
	{ TEXT("UTVehicle_ShieldedTurret_Rocket"),		413, 110, 4, 119,	{ {0.48f,0.65f} } },
	{ TEXT("UTVehicle_ShieldedTurret_Shock"),		413, 110, 4, 119,	{ {0.48f,0.65f} } },
	{ TEXT("UTVehicle_ShieldedTurret_Stinger"),		413, 110, 4, 119,	{ {0.48f,0.65f} } },
	{ TEXT("UTVehicle_Turret"),						413, 110, 4, 119,	{ {0.48f,0.65f} } },
	{ TEXT("UTVehicle_Leviathan_Content"),			895, 97, 146, 126,	{ {0.5f,0.45f}, {0.29f,0.17f}, {0.71f,0.17f}, {0.29f,0.81f}, {0.71f,0.81f} } },
	{ TEXT("UTVehicle_StealthBenderGold_Content"),	877, 79, 9, 119,	{ {0.45f,0.48f} } },
	{ TEXT("UTVehicle_StealthBender_Content"),		877, 79, 9, 119,	{ {0.45f,0.48f} } },
};

/**
 * Sets the vehicle's place in the HUD's texture and its seats' marks from the table above, by the class's name,
 * as retail's exe does when a vehicle is made: a class the table does not know gets no picture.
 */
void AUTVehicle::VehicleHudCoordsFixup()
{
	const FName ClassName = GetClass()->GetFName();
	if ( ClassName == FName(TEXT("UTVehicle_Paladin")) )
	{
		// (where the Paladin's charge bar sits on its picture)
		ChargeBarPosX = 2.5f;
		ChargeBarPosY = 4.0f;
	}
	for ( INT i = 0; i < ARRAY_COUNT(GUT3VehicleHudFixes); i++ )
	{
		const FUT3VehicleHudFix& Fix = GUT3VehicleHudFixes[i];
		if ( ClassName == FName(Fix.ClassName) )
		{
			HudCoords.U = Fix.U;
			HudCoords.V = Fix.V;
			HudCoords.UL = Fix.UL;
			HudCoords.VL = Fix.VL;
			for ( INT Seat = 0; Seat < Seats.Num() && Seat < 5; Seat++ )
			{
				Seats(Seat).SeatIconPOS.X = Fix.SeatIconPos[Seat][0];
				Seats(Seat).SeatIconPOS.Y = Fix.SeatIconPos[Seat][1];
			}
			return;
		}
	}
	HudCoords.U = HudCoords.V = HudCoords.UL = HudCoords.VL = 0.f;
}

/** Sets a config option of the running game type by name; only the logged-in admin may. */
void AUTPlayerController::ServerAdminChangeOption(const FString& Option, const FString& Value)
{
	AUTGame* Game = Cast<AUTGame>(WorldInfo->Game);
	if ( Game == NULL || PlayerReplicationInfo == NULL || !PlayerReplicationInfo->bAdmin )
	{
		return;
	}

	UProperty* Property = FindField<UProperty>(Game->GetClass(), *Option);
	if ( Property == NULL || (Property->PropertyFlags & CPF_Config) == 0 || Property->ArrayDim != 1 )
	{
		debugf(NAME_Warning, TEXT("ServerAdminChangeOption: '%s' is not a config option of %s"), *Option, *Game->GetClass()->GetName());
		return;
	}

	if ( Property->ImportText(*Value, (BYTE*)Game + Property->Offset, 0, Game) != NULL )
	{
		Game->bAdminModifiedOptions = TRUE;
		Game->SaveConfig();
	}
}

/*-----------------------------------------------------------------------------
	UTProfileSettings: achievements kept in the profile. An achievement's
	value is a count, a mask of things done, or four byte-sized counts.
-----------------------------------------------------------------------------*/

/** Bit of a map, game type, vehicle or mutator in an achievement mask. Retail shifts on x86, where the count wraps at 32. */
static inline DWORD AchievementBit(INT Index)
{
	return 1u << (Index & 31);
}

UBOOL UUTProfileSettings::GetAchievementUnlockType(INT AchievementId, INT& UnlockType)
{
	for ( INT Idx = 0; Idx < AchievementsArray.Num(); Idx++ )
	{
		if ( AchievementId == AchievementsArray(Idx).Id )
		{
			UnlockType = AchievementsArray(Idx).UnlockType;
			return TRUE;
		}
	}
	return FALSE;
}

/** Adds each byte of Value to the matching byte-sized count; unlocked once every count the criteria asks for is reached. */
UBOOL UUTProfileSettings::UpdateAchievementByteCount(INT AchievementId, INT Value)
{
	INT Current = 0;
	INT UnlockCriteria = 0;
	if ( !GetAchievementValue(AchievementId, Current) || !GetAchievementUnlockCriteria(AchievementId, UnlockCriteria) )
	{
		warnf(TEXT("Failed to get achievement count for %d"), AchievementId);
		return FALSE;
	}

	DWORD NewValue = 0;
	UBOOL bUnlocked = TRUE;
	for ( INT ByteIndex = 0; ByteIndex < 4; ByteIndex++ )
	{
		const INT Shift = ByteIndex * 8;
		const DWORD Count = Min<DWORD>(255, ((DWORD(Current) >> Shift) & 0xFF) + ((DWORD(Value) >> Shift) & 0xFF));
		const DWORD Needed = (DWORD(UnlockCriteria) >> Shift) & 0xFF;
		NewValue |= Count << Shift;
		if ( Count < Needed )
		{
			bUnlocked = FALSE;
		}
	}
	return SetAchievementValue(AchievementId, INT(NewValue)) && bUnlocked;
}

INT UUTProfileSettings::CountBits64InAchivementValue(INT AchievementId)
{
	INT Value = 0;
	INT Count = 0;
	if ( GetAchievementValue(AchievementId, Value) )
	{
		for ( DWORD Bits = DWORD(Value); Bits != 0; Bits &= Bits - 1 )
		{
			Count++;
		}
	}
	return Count;
}

/** Whether a bit of an achievement mask is set. */
static UBOOL CheckAchievementBit(UUTProfileSettings* Profile, INT AchievementId, INT Index)
{
	INT Value = 0;
	return Profile->GetAchievementValue(AchievementId, Value) && (DWORD(Value) & AchievementBit(Index)) != 0;
}

UBOOL UUTProfileSettings::UpdateLikeTheBackOfMyHand(INT MapContextId)
{
	return UpdateAchievementBitMask(EUTA_EXPLORE_AllPowerups, INT(AchievementBit(MapContextId)));
}

UBOOL UUTProfileSettings::CheckLikeTheBackOfMyHandMap(INT MapContextId)
{
	return CheckAchievementBit(this, EUTA_EXPLORE_AllPowerups, MapContextId);
}

UBOOL UUTProfileSettings::CheckAroundTheWorldMap(INT MapContextId)
{
	return CheckAchievementBit(this, EUTA_VERSUS_AroundTheWorld, MapContextId);
}

/** The achievement a "mix it up" kind stands for: 1 is instant action, 2 is online play. */
static INT MixItUpAchievement(INT AchievementType)
{
	return AchievementType == 1 ? EUTA_IA_EveryGameMode : (AchievementType == 2 ? EUTA_VERSUS_GetItOn : INDEX_NONE);
}

UBOOL UUTProfileSettings::IncrementMixItUp(INT GameType, INT AchievementType)
{
	const INT AchievementId = MixItUpAchievement(AchievementType);
	if ( AchievementId == INDEX_NONE )
	{
		return FALSE;
	}

	INT Value = 0;
	INT UnlockCriteria = 0;
	if ( !GetAchievementValue(AchievementId, Value) || !GetAchievementUnlockCriteria(AchievementId, UnlockCriteria) )
	{
		return FALSE;
	}
	Value |= INT(AchievementBit(GameType));
	// unlocked when every game type the criteria names has been won
	return SetAchievementValue(AchievementId, Value) && (Value & UnlockCriteria) == UnlockCriteria;
}

UBOOL UUTProfileSettings::CheckMixItUp(INT GameType, INT AchievementType)
{
	const INT AchievementId = MixItUpAchievement(AchievementType);
	return AchievementId != INDEX_NONE && CheckAchievementBit(this, AchievementId, GameType);
}

UBOOL UUTProfileSettings::CheckJackOfAllTradesBitmask(INT VehicleIndex)
{
	return CheckAchievementBit(this, EUTA_VEHICLE_JackOfAllTrades, VehicleIndex);
}

UBOOL UUTProfileSettings::CheckSpiceOfLifeBitmask(INT MutatorIndex)
{
	return CheckAchievementBit(this, EUTA_EXPLORE_EveryMutator, MutatorIndex);
}

/** One more match for "get a life": its first byte counts matches (which byte retail counts in is an assumption). */
UBOOL UUTProfileSettings::IncrementGetALife()
{
	return UpdateAchievementByteCount(EUTA_VERSUS_GetALife, 1);
}

UBOOL UUTProfileSettings::GetProfileSettingValueIntByName(FName SettingName, INT& OutValue)
{
	INT SettingId = 0;
	return GetProfileSettingId(SettingName, SettingId) && GetProfileSettingValueInt(SettingId, OutValue);
}

UBOOL UUTProfileSettings::GetProfileSettingValueFloatByName(FName SettingName, FLOAT& OutValue)
{
	INT SettingId = 0;
	return GetProfileSettingId(SettingName, SettingId) && GetProfileSettingValueFloat(SettingId, OutValue);
}

UBOOL UUTProfileSettings::GetProfileSettingValueStringByName(FName SettingName, FString& OutValue)
{
	INT SettingId = 0;
	return GetProfileSettingId(SettingName, SettingId) && GetProfileSettingValue(SettingId, OutValue);
}

UBOOL UUTProfileSettings::GetProfileSettingValueIdByName(FName SettingName, INT& OutValue)
{
	INT SettingId = 0;
	return GetProfileSettingId(SettingName, SettingId) && GetProfileSettingValueId(SettingId, OutValue);
}

/*-----------------------------------------------------------------------------
	UI.
-----------------------------------------------------------------------------*/

/**
 * Builds the list the achievement page shows: every achievement, followed by its parts while it is expanded.
 * CurrentIndex is the row to expand or collapse, or -1 to only build the list.
 */
void UUTUIDataProvider_AvailableContent::ToggleCollapse(INT CurrentIndex)
{
	if ( CurrentAchievementView.IsValidIndex(CurrentIndex) && CurrentAchievementView(CurrentIndex) != NULL
		&& CurrentAchievementView(CurrentIndex)->bIsCollapsable )
	{
		CurrentAchievementView(CurrentIndex)->bIsExpanded = !CurrentAchievementView(CurrentIndex)->bIsExpanded;
	}

	CurrentAchievementView.Empty();
	for ( INT ParentIndex = 0; ParentIndex < AllAchievements.Num(); ParentIndex++ )
	{
		FAchievementParent& Parent = AllAchievements(ParentIndex);
		CurrentAchievementView.AddItem(&Parent.Achievement);
		if ( Parent.Achievement.bIsCollapsable && Parent.Achievement.bIsExpanded )
		{
			for ( INT SubIndex = 0; SubIndex < Parent.SubAchievements.Num(); SubIndex++ )
			{
				CurrentAchievementView.AddItem(&Parent.SubAchievements(SubIndex));
			}
		}
	}
}

/** Puts the video settings back to what the game's default ini asks for. */
void UUTUIFrontEnd_SettingsVideoAdvanced::ResetToDefaults()
{
	FSystemSettingsData Defaults;
	Defaults.LoadFromIni(TEXT("SystemSettings"), *(appGameConfigDir() + TEXT("DefaultEngine.ini")));
	GSystemSettings.ApplyNewSettings(Defaults, TRUE);
}

/** Whether servers started from here are for the local network (more bandwidth per client). */
UBOOL GIsLanPlay = FALSE;

void UUTUIScene::SetLanPlay(UBOOL bValue)
{
	GIsLanPlay = bValue;
}

/** The account named on the command line (-Login= -Password=), if both are given. */
UBOOL UUTUIScene::CheckForAutoLogin(FString& Username, FString& Password)
{
	return Parse(appCmdLine(), TEXT("Login="), Username) && Parse(appCmdLine(), TEXT("Password="), Password)
		&& Username.Len() > 0 && Password.Len() > 0;
}

/** Travels to the server or map the command line starts with, if it names one. */
UBOOL UUTUIScene::OpenCmdLineURL()
{
	const TCHAR* CmdLine = appCmdLine();
	FString FirstToken;
	if ( !ParseToken(CmdLine, FirstToken, FALSE) || FirstToken.Len() == 0 || FirstToken[0] == TEXT('-') )
	{
		return FALSE;
	}

	const FURL URL(NULL, *FirstToken, TRAVEL_Absolute);
	if ( !URL.Valid || (URL.Host.Len() == 0 && URL.Map.Len() == 0) )
	{
		return FALSE;
	}
	GEngine->SetClientTravel(*FirstToken, TRAVEL_Absolute);
	return TRUE;
}
