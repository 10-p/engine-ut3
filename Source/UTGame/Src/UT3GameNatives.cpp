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
#include "UTGameAnimationClasses.h"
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

/** The Betrayal player info of a controller, of a pawn, or the actor itself (retail's exe asks in that order). */
AUTBetrayalPRI* AUTBetrayalGRI::GetBetrayalPRIFor(AActor* A)
{
	if ( A == NULL )
	{
		return NULL;
	}
	if ( AController* C = A->GetAController() )
	{
		return Cast<AUTBetrayalPRI>(C->PlayerReplicationInfo);
	}
	if ( APawn* P = A->GetAPawn() )
	{
		return Cast<AUTBetrayalPRI>(P->PlayerReplicationInfo);
	}
	return Cast<AUTBetrayalPRI>(A);
}

/**
 * In Betrayal two players are on the same team while they are in the same alliance; what has no Betrayal player
 * info is judged as the game's other modes judge it.
 */
UBOOL AUTBetrayalGRI::OnSameTeam(AActor* A, AActor* B)
{
	if ( A == NULL || B == NULL )
	{
		return FALSE;
	}
	AUTBetrayalPRI* PRIA = GetBetrayalPRIFor(A);
	AUTBetrayalPRI* PRIB = GetBetrayalPRIFor(B);
	if ( PRIA == NULL || PRIB == NULL )
	{
		return Super::OnSameTeam(A, B);
	}
	return PRIA->CurrentTeam != NULL && PRIA->CurrentTeam == PRIB->CurrentTeam;
}

/**
 * On a client every frame, as retail's exe does: a pawn in the same alliance as one of the local players shows it on
 * its body (the body material's colour, a strong blue), any other pawn none.
 */
void AUTBetrayalPawn::TickSpecial(FLOAT DeltaTime)
{
	Super::TickSpecial(DeltaTime);
	if ( WorldInfo->NetMode == NM_DedicatedServer || GEngine == NULL || GEngine->GameViewport == NULL )
	{
		return;
	}
	UBOOL bAlly = FALSE;
	AUTBetrayalPRI* PRI = Cast<AUTBetrayalPRI>(PlayerReplicationInfo);
	if ( PRI != NULL )
	{
		for ( INT i = 0; i < GEngine->GamePlayers.Num() && !bAlly; i++ )
		{
			ULocalPlayer* Player = GEngine->GamePlayers(i);
			bAlly = Player != NULL && Player->Actor != NULL && Player->Actor->PlayerReplicationInfo != NULL
				&& WorldInfo->GRI->OnSameTeam(Player->Actor->PlayerReplicationInfo, PRI);
		}
	}
	if ( bAlly )
	{
		RemainingBodyMatDuration = 1000.f;
		ClientBodyMatDuration = 1000.f;
		BodyMatFadeDuration = 500.f;
		BodyMatColor = FLinearColor(0.f, 0.f, 16.f, 1.f);
		CompressedBodyMatColor.Roll = 4096;
	}
	else
	{
		RemainingBodyMatDuration = 0.f;
		ClientBodyMatDuration = 0.f;
		BodyMatFadeDuration = 0.f;
		BodyMatColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
		CompressedBodyMatColor.Roll = 0;
	}
	CurrentBodyMatColor = BodyMatColor;
	CurrentBodyMatColor.R += 1.f;
	CompressedBodyMatColor.Yaw = 0;
	CompressedBodyMatColor.Pitch = 0;
}

/** A pawn whose shot is a team invitation counts as team 1 (retail's exe); otherwise the pawn's own answer. */
BYTE AUTBetrayalPawn::GetTeamNum()
{
	return bTeamInvitation ? 1 : Super::GetTeamNum();
}

/**
 * The turret follows the driver's cannon as retail's exe has it (the SPMA's way, on seat 0's cannon, deployed or
 * not): while the cannon's camera flies the turret stays, once it is down the turret takes the cannon's arc to the
 * camera's target; a bot's turret aims at its focal point, a little above the arc.
 */
void AUTVehicle_Eradicator::ApplyWeaponRotation(INT SeatIndex, FRotator NewRotation)
{
	const FRotator OldWeaponRotation = WeaponRotation;
	Super::ApplyWeaponRotation(SeatIndex, NewRotation);

	AUTVWeap_SPMACannon* Gun = Cast<AUTVWeap_SPMACannon>(Seats(0).Gun);
	if ( Gun != NULL )
	{
		if ( Gun->RemoteCamera != NULL )
		{
			if ( !Gun->RemoteCamera->bDeployed )
			{
				WeaponRotation = OldWeaponRotation;
			}
			else
			{
				WeaponRotation = (Gun->RemoteCamera->GetCurrentTargetLocation(Controller) - Location).Rotation();
				Gun->eventCalcTargetVelocity();
				WeaponRotation.Pitch = Gun->TargetVelocity.Rotation().Pitch;
			}
		}
		else if ( Seats(SeatIndex).SeatPawn != NULL && Cast<AAIController>(Seats(SeatIndex).SeatPawn->Controller) != NULL )
		{
			WeaponRotation = (Seats(SeatIndex).SeatPawn->Controller->FocalPoint - Location).Rotation();
			Gun->eventCalcTargetVelocity();
			WeaponRotation.Pitch = Min<INT>(Gun->TargetVelocity.Rotation().Pitch + 500, 16384);
		}
	}

	for ( INT i = 0; i < Seats(SeatIndex).TurretControllers.Num(); i++ )
	{
		Seats(SeatIndex).TurretControllers(i)->DesiredBoneRotation = WeaponRotation;
	}
}

FVector AUTVehicle_Eradicator::GetTargetLocation(AActor* RequestedBy, UBOOL bRequestAlternateLoc)
{
	// like the SPMA: the alternate target is the camera of the driver's cannon while it is deployed (retail's exe
	// asks only a vehicle with more than one seat)
	if ( bRequestAlternateLoc && Seats.Num() > 1 )
	{
		AUTVWeap_SPMACannon* Gun = Cast<AUTVWeap_SPMACannon>(Seats(0).Gun);
		if ( Gun != NULL && Gun->RemoteCamera != NULL && Gun->RemoteCamera->bDeployed )
		{
			return Gun->RemoteCamera->GetTargetLocation(RequestedBy, FALSE);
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

/**
 * Grows the pawn into a hero, crouched, as retail's exe does (0x6e1a80): a spot near the pawn where the new radius
 * and half the new height fit, the cylinder made that size there; FALSE and nothing changed when there is none.
 * P is not read: the pawn is the one the function is called on (script passes self).
 */
UBOOL AUTPawn::HeroFits(AUTPawn* P, FLOAT NewRadius, FLOAT NewHeight)
{
	FVector NewLocation = Location;
	const FLOAT CrouchedHeight = NewHeight * 0.5f;
	if ( !FindSpot(FVector(NewRadius, NewRadius, CrouchedHeight), NewLocation) )
	{
		return FALSE;
	}
	bIsCrouched = TRUE;
	CylinderComponent->SetCylinderSize(NewRadius, CrouchedHeight);
	CylinderComponent->UpdateBounds();
	GWorld->FarMoveActor(this, NewLocation, FALSE, FALSE, FALSE);
	return TRUE;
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
/**
 * One more in byte ByteIndex of the value (a byte at 255 stays there); unlocked when every byte has reached the
 * criterion's, the bytes compared as retail's exe compares them (each masked in place, signed).
 */
UBOOL UUTProfileSettings::UpdateAchievementByteCount(INT AchievementId, INT ByteIndex)
{
	// no progress while a cheat was on or a package a user saved is loaded (as retail)
	if ( appIsAwardProgressDisabled() )
	{
		return FALSE;
	}
	INT Value = 0;
	if ( !GetAchievementValue(AchievementId, Value) )
	{
		warnf(TEXT("Failed to get achievement count for %d"), AchievementId);
		return FALSE;
	}
	const INT Shift = (ByteIndex * 8) & 31;
	const INT Mask = 0xFF << Shift;
	if ( (Value & Mask) != Mask )
	{
		Value += 1 << Shift;
	}
	if ( !SetAchievementValue(AchievementId, Value) )
	{
		warnf(TEXT("Failed to set achievement count for %d"), AchievementId);
		return FALSE;
	}
	INT UnlockCriteria = 0;
	if ( !GetAchievementUnlockCriteria(AchievementId, UnlockCriteria) )
	{
		warnf(TEXT("Failed to find achievement %d in achievements array"), AchievementId);
		return FALSE;
	}
	return (Value & 0xFF) >= (UnlockCriteria & 0xFF)
		&& (Value & 0xFF00) >= (UnlockCriteria & 0xFF00)
		&& (Value & 0xFF0000) >= (UnlockCriteria & 0xFF0000)
		&& INT(Value & 0xFF000000) >= INT(UnlockCriteria & 0xFF000000);
}

/** Forward: the 64-bit reading of a raw-value setting (below). */
static UBOOL GetProfileSettingValueQWORD(UUTProfileSettings* Profile, INT ProfileSettingId, QWORD& OutValue);

/** The set bits of the 64-bit value; for the two map achievements the bits their criterion leaves out do not count. */
INT UUTProfileSettings::CountBits64InAchivementValue(INT AchievementId)
{
	if ( DWORD(AchievementId - 1) > 59 )
	{
		warnf(TEXT("Invalid achievement ID: %d"), AchievementId);
		return 0;
	}
	QWORD Value = 0;
	if ( !GetProfileSettingValueQWORD(this, UCONST_UTAID_Achievement_Start + AchievementId, Value) )
	{
		return 0;
	}
	if ( AchievementId == EUTA_EXPLORE_AllPowerups || AchievementId == EUTA_VERSUS_AroundTheWorld )
	{
		Value &= 0xFFFFEBFFFFBFFFFEull;
	}
	INT Count = 0;
	for ( ; Value != 0; Value >>= 1 )
	{
		Count += INT(Value & 1);
	}
	return Count;
}

/** Whether bit Index (0 to 31; any other is not set) of an achievement mask is set. */
static UBOOL CheckAchievementBit(UUTProfileSettings* Profile, INT AchievementId, INT Index, const TCHAR* AchievementName)
{
	if ( DWORD(Index) > 31 )
	{
		return FALSE;
	}
	const INT Bit = 1 << Index;
	INT Value = 0;
	if ( Profile->GetAchievementValue(AchievementId, Value) != TRUE )
	{
		debugf(NAME_Error, TEXT("Internal badness in %s achievement"), AchievementName);
		return FALSE;
	}
	return (Value & Bit) == Bit;
}

/** A raw-value profile setting as 64 bits: the map achievements keep one bit per map context there. */
static UBOOL GetProfileSettingValueQWORD(UUTProfileSettings* Profile, INT ProfileSettingId, QWORD& OutValue)
{
	for ( INT MappingIndex = 0; MappingIndex < Profile->ProfileMappings.Num(); MappingIndex++ )
	{
		const FSettingsPropertyPropertyMetaData& Mapping = Profile->ProfileMappings(MappingIndex);
		if ( Mapping.Id != ProfileSettingId )
		{
			continue;
		}
		for ( INT SettingIndex = 0; SettingIndex < Profile->ProfileSettings.Num(); SettingIndex++ )
		{
			if ( Profile->ProfileSettings(SettingIndex).ProfileSetting.PropertyId == ProfileSettingId )
			{
				if ( Mapping.MappingType == PVMT_RawValue )
				{
					Profile->ProfileSettings(SettingIndex).ProfileSetting.Data.GetData(OutValue);
					return TRUE;
				}
				warnf(TEXT("GetProfileSettingValueQWORD did not find a valid MappingType.  ProfileSettingId: %d Value: %d"), ProfileSettingId, INT(OutValue & 0xFFFFFFFF));
				return FALSE;
			}
		}
	}
	return FALSE;
}

static UBOOL SetProfileSettingValueQWORD(UUTProfileSettings* Profile, INT ProfileSettingId, QWORD Value)
{
	for ( INT MappingIndex = 0; MappingIndex < Profile->ProfileMappings.Num(); MappingIndex++ )
	{
		const FSettingsPropertyPropertyMetaData& Mapping = Profile->ProfileMappings(MappingIndex);
		if ( Mapping.Id != ProfileSettingId )
		{
			continue;
		}
		for ( INT SettingIndex = 0; SettingIndex < Profile->ProfileSettings.Num(); SettingIndex++ )
		{
			if ( Profile->ProfileSettings(SettingIndex).ProfileSetting.PropertyId == ProfileSettingId )
			{
				if ( Mapping.MappingType == PVMT_RawValue )
				{
					Profile->ProfileSettings(SettingIndex).ProfileSetting.Data.SetData(Value);
					return TRUE;
				}
				warnf(TEXT("SetProfileSettingValue(%d) did not find a valid MappingType"), ProfileSettingId);
				return FALSE;
			}
		}
	}
	return FALSE;
}

/** Bit MapContextId of 64 (none from 64 on, as a 64-bit shift does). */
static QWORD MapContextBit(INT MapContextId)
{
	const DWORD Shift = DWORD(MapContextId) & 0xFF;
	return Shift < 64 ? (QWORD(1) << Shift) : 0;
}

/** The 64-bit counterpart of UpdateAchievementBitMask: only the criterion's bits are kept, all of them unlock it. */
static UBOOL UpdateAchievementBitMaskQWORD(UUTProfileSettings* Profile, INT AchievementId, QWORD Value, QWORD Criteria)
{
	const INT ProfileSettingId = UCONST_UTAID_Achievement_Start + AchievementId;
	if ( DWORD(AchievementId - 1) > 59 )
	{
		warnf(TEXT("Invalid achievement ID: %d"), AchievementId);
		warnf(TEXT("Failed to get achievement bitmask for %d"), AchievementId);
		return FALSE;
	}
	QWORD OldValue = 0;
	if ( !GetProfileSettingValueQWORD(Profile, ProfileSettingId, OldValue) )
	{
		warnf(TEXT("Failed to get achievement bitmask for %d"), AchievementId);
		return FALSE;
	}
	const QWORD NewValue = OldValue | (Value & Criteria);
	if ( !SetProfileSettingValueQWORD(Profile, ProfileSettingId, NewValue) )
	{
		warnf(TEXT("Failed to set achievement bitmask for %d"), AchievementId);
		return FALSE;
	}
	return (NewValue & Criteria) == Criteria;
}

/**
 * A map won for one of the two map achievements: its bit is set, and the achievement's criterion is all maps but
 * a few, or two of them when its unlock criterion in the achievements table is 1 (retail's exe has both constants).
 */
static UBOOL UpdateMapAchievement(UUTProfileSettings* Profile, INT AchievementId, INT MapContextId, const TCHAR* AchievementName)
{
	QWORD Value = 0;
	if ( GetProfileSettingValueQWORD(Profile, UCONST_UTAID_Achievement_Start + AchievementId, Value) == TRUE )
	{
		Value |= MapContextBit(MapContextId);
		INT UnlockCriteria = 0;
		Profile->GetAchievementUnlockCriteria(AchievementId, UnlockCriteria);
		const QWORD Criteria = (UnlockCriteria == 1) ? QWORD(0x0000400000000080ull) : QWORD(0xFFFFEBFFFFBFFFFEull);
		return UpdateAchievementBitMaskQWORD(Profile, AchievementId, Value, Criteria);
	}
	debugf(NAME_Error, TEXT("Internal badness in '%s' achievement"), AchievementName);
	return FALSE;
}

/** Whether a map's bit is set in one of the two map achievements. */
static UBOOL CheckMapAchievement(UUTProfileSettings* Profile, INT AchievementId, INT MapContextId, const TCHAR* AchievementName)
{
	QWORD Value = 0;
	if ( GetProfileSettingValueQWORD(Profile, UCONST_UTAID_Achievement_Start + AchievementId, Value) == TRUE )
	{
		return (Value & MapContextBit(MapContextId)) != 0;
	}
	debugf(NAME_Error, TEXT("Internal badness in '%s' achievement"), AchievementName);
	return FALSE;
}

UBOOL UUTProfileSettings::UpdateLikeTheBackOfMyHand(INT MapContextId)
{
	// no progress while a cheat was on or a package a user saved is loaded (as retail)
	if ( appIsAwardProgressDisabled() )
	{
		return FALSE;
	}
	return UpdateMapAchievement(this, EUTA_EXPLORE_AllPowerups, MapContextId, TEXT("like the back of my hand"));
}

UBOOL UUTProfileSettings::CheckLikeTheBackOfMyHandMap(INT MapContextId)
{
	return CheckMapAchievement(this, EUTA_EXPLORE_AllPowerups, MapContextId, TEXT("like the back of my hand"));
}

UBOOL UUTProfileSettings::CheckAroundTheWorldMap(INT MapContextId)
{
	return CheckMapAchievement(this, EUTA_VERSUS_AroundTheWorld, MapContextId, TEXT("around the world"));
}

/** Around the World is one of the two map achievements (UTGame.cpp's UpdateAroundTheWorld calls here). */
UBOOL UTUpdateAroundTheWorld(UUTProfileSettings* Profile, INT MapContextId)
{
	return UpdateMapAchievement(Profile, EUTA_VERSUS_AroundTheWorld, MapContextId, TEXT("around the world"));
}

/** The achievement a "mix it up" kind stands for: 1 is instant action, 2 is online play. */
static INT MixItUpAchievement(INT AchievementType)
{
	return AchievementType == 1 ? EUTA_IA_EveryGameMode : (AchievementType == 2 ? EUTA_VERSUS_GetItOn : INDEX_NONE);
}

/** A game type's bit goes in through UpdateAchievementBitMask, which keeps only the criterion's bits (game types 0 to 8). */
UBOOL UUTProfileSettings::IncrementMixItUp(INT GameType, INT AchievementType)
{
	// no progress while a cheat was on or a package a user saved is loaded (as retail)
	if ( appIsAwardProgressDisabled() )
	{
		return FALSE;
	}
	if ( GameType >= 9 )
	{
		return FALSE;
	}
	const INT AchievementId = MixItUpAchievement(AchievementType);
	if ( AchievementId == INDEX_NONE )
	{
		debugf(NAME_Error, TEXT("Invalid AchievementType %i in mix it up achievement"), AchievementType);
		return FALSE;
	}
	INT Value = 0;
	if ( !GetAchievementValue(AchievementId, Value) )
	{
		debugf(NAME_Error, TEXT("Internal badness in mix it up achievement"));
		return FALSE;
	}
	return UpdateAchievementBitMask(AchievementId, Value | (1 << GameType));
}

UBOOL UUTProfileSettings::CheckMixItUp(INT GameType, INT AchievementType)
{
	if ( GameType >= 9 )
	{
		return FALSE;
	}
	const INT AchievementId = MixItUpAchievement(AchievementType);
	if ( AchievementId == INDEX_NONE )
	{
		debugf(NAME_Error, TEXT("Invalid AchievementType %i in mix it up achievement"), AchievementType);
		return FALSE;
	}
	const INT Bit = 1 << GameType;
	INT Value = 0;
	if ( !GetAchievementValue(AchievementId, Value) )
	{
		debugf(NAME_Error, TEXT("Internal badness in mix it up achievement"));
		return FALSE;
	}
	return (Value & Bit) == Bit;
}

UBOOL UUTProfileSettings::CheckJackOfAllTradesBitmask(INT VehicleIndex)
{
	return CheckAchievementBit(this, EUTA_VEHICLE_JackOfAllTrades, VehicleIndex, TEXT("jack of all trades"));
}

UBOOL UUTProfileSettings::CheckSpiceOfLifeBitmask(INT MutatorIndex)
{
	return CheckAchievementBit(this, EUTA_EXPLORE_EveryMutator, MutatorIndex, TEXT("spice of life"));
}

/**
 * One more match for "get a life". Its value holds the month and day of the last match (bytes 3 and 2), the matches
 * of that day (byte 1, from 1 again on another day) and the days on which the matches reached the criterion's
 * byte 1 (byte 0); unlocked when those days reach the criterion's byte 0.
 */
UBOOL UUTProfileSettings::IncrementGetALife()
{
	// no progress while a cheat was on or a package a user saved is loaded (as retail)
	if ( appIsAwardProgressDisabled() )
	{
		return FALSE;
	}
	INT Value = 0;
	if ( GetAchievementValue(EUTA_VERSUS_GetALife, Value) != TRUE )
	{
		return FALSE;
	}
	const BYTE StoredMonth = BYTE(DWORD(Value) >> 24);
	const BYTE StoredDay = BYTE(Value >> 16);
	BYTE MatchesToday = BYTE(Value >> 8);
	BYTE Days = BYTE(Value);
	INT UnlockCriteria = 0;
	if ( GetAchievementUnlockCriteria(EUTA_VERSUS_GetALife, UnlockCriteria) != TRUE )
	{
		return FALSE;
	}
	const BYTE DaysNeeded = BYTE(UnlockCriteria);
	const BYTE MatchesNeeded = BYTE(UnlockCriteria >> 8);

	INT Year, Month, DayOfWeek, Day, Hour, Min, Sec, MSec;
	appSystemTime(Year, Month, DayOfWeek, Day, Hour, Min, Sec, MSec);

	UBOOL bUnlocked = FALSE;
	if ( INT(StoredMonth) == Month && INT(StoredDay) == Day )
	{
		if ( MatchesToday != 0xFF )
		{
			MatchesToday++;
		}
		if ( MatchesToday == MatchesNeeded )
		{
			if ( Days != 0xFF )
			{
				Days++;
			}
			bUnlocked = (Days == DaysNeeded);
		}
	}
	else
	{
		MatchesToday = 1;
	}
	SetAchievementValue(EUTA_VERSUS_GetALife, INT((DWORD(BYTE(Month)) << 24) | (DWORD(BYTE(Day)) << 16) | (DWORD(MatchesToday) << 8) | DWORD(Days)));
	return bUnlocked;
}

/**
 * The setting of the first mapping with this name that has one, as retail's exe looks it up: the mappings in order,
 * then the setting whose id is the mapping's.
 */
static FSettingsData* FindProfileSettingDataByName(UUTProfileSettings* Profile, FName SettingName, const FSettingsPropertyPropertyMetaData*& OutMapping, INT StartMapping = 0)
{
	for ( INT MappingIndex = StartMapping; MappingIndex < Profile->ProfileMappings.Num(); MappingIndex++ )
	{
		const FSettingsPropertyPropertyMetaData& Mapping = Profile->ProfileMappings(MappingIndex);
		if ( Mapping.Name != SettingName )
		{
			continue;
		}
		for ( INT SettingIndex = 0; SettingIndex < Profile->ProfileSettings.Num(); SettingIndex++ )
		{
			if ( Profile->ProfileSettings(SettingIndex).ProfileSetting.PropertyId == Mapping.Id )
			{
				OutMapping = &Mapping;
				return &Profile->ProfileSettings(SettingIndex).ProfileSetting.Data;
			}
		}
	}
	return NULL;
}

UBOOL UUTProfileSettings::GetProfileSettingValueIntByName(FName SettingName, INT& OutValue)
{
	const FSettingsPropertyPropertyMetaData* Mapping = NULL;
	FSettingsData* Data = FindProfileSettingDataByName(this, SettingName, Mapping);
	if ( Data == NULL )
	{
		return FALSE;
	}
	if ( Mapping->MappingType == PVMT_RawValue )
	{
		Data->GetData(OutValue);
		return TRUE;
	}
	warnf(TEXT("GetProfileSettingValueIntByName did not find a valid MappingType.  ProfileSettingName: %s Value: %d"), *SettingName.ToString(), OutValue);
	return FALSE;
}

UBOOL UUTProfileSettings::GetProfileSettingValueFloatByName(FName SettingName, FLOAT& OutValue)
{
	const FSettingsPropertyPropertyMetaData* Mapping = NULL;
	FSettingsData* Data = FindProfileSettingDataByName(this, SettingName, Mapping);
	if ( Data == NULL )
	{
		return FALSE;
	}
	if ( Mapping->MappingType == PVMT_RawValue )
	{
		Data->GetData(OutValue);
		return TRUE;
	}
	// (retail's message hands the float, made a double, to a %d: what it prints is the double's low word)
	const DOUBLE AsDouble = OutValue;
	INT LowWord = 0;
	appMemcpy(&LowWord, &AsDouble, sizeof(LowWord));
	warnf(TEXT("GetProfileSettingValueFloatByName did not find a valid MappingType.  ProfileSettingName: %s ValueId: %d"), *SettingName.ToString(), LowWord);
	return FALSE;
}

UBOOL UUTProfileSettings::GetProfileSettingValueStringByName(FName SettingName, FString& OutValue)
{
	// an id-mapped setting gives the name of its value (a value without a name is passed over), any other its data as text
	INT StartMapping = 0;
	while ( StartMapping < ProfileMappings.Num() )
	{
		const FSettingsPropertyPropertyMetaData* Mapping = NULL;
		FSettingsData* Data = FindProfileSettingDataByName(this, SettingName, Mapping, StartMapping);
		if ( Data == NULL )
		{
			return FALSE;
		}
		if ( Mapping->MappingType != PVMT_IdMapped )
		{
			OutValue = Data->ToString();
			return TRUE;
		}
		INT ValueId = 0;
		Data->GetData(ValueId);
		for ( INT ValueIndex = 0; ValueIndex < Mapping->ValueMappings.Num(); ValueIndex++ )
		{
			if ( Mapping->ValueMappings(ValueIndex).Id == ValueId )
			{
				OutValue = Mapping->ValueMappings(ValueIndex).Name.ToString();
				return TRUE;
			}
		}
		StartMapping = INT(Mapping - &ProfileMappings(0)) + 1;
	}
	return FALSE;
}

UBOOL UUTProfileSettings::GetProfileSettingValueIdByName(FName SettingName, INT& OutValue)
{
	const FSettingsPropertyPropertyMetaData* Mapping = NULL;
	FSettingsData* Data = FindProfileSettingDataByName(this, SettingName, Mapping);
	if ( Data == NULL )
	{
		return FALSE;
	}
	if ( Mapping->MappingType == PVMT_IdMapped )
	{
		Data->GetData(OutValue);
		return TRUE;
	}
	warnf(TEXT("GetProfileSettingValueIdByName did not find a valid MappingType.  ProfileSettingName: %s ValueId: %d"), *SettingName.ToString(), OutValue);
	return FALSE;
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

/**
 * Puts the video settings back to the machine's compatibility level, as retail's exe does: world detail (motion
 * blur with it) from [AppCompat] CompatLevelComposite, texture detail from CompatLevelGPU; v-sync, screen
 * percentage, resolution and multisampling stay.
 */
void UUTUIFrontEnd_SettingsVideoAdvanced::ResetToDefaults()
{
	INT CompositeLevel = 0;
	INT GPULevel = 0;
	GConfig->GetInt(TEXT("AppCompat"), TEXT("CompatLevelComposite"), CompositeLevel, GEngineIni);
	GConfig->GetInt(TEXT("AppCompat"), TEXT("CompatLevelGPU"), GPULevel, GEngineIni);
	// (an ini without the levels takes the machine's: a level of 0 has no defaults)
	const FCompatibilityLevelInfo MachineLevel = appGetCompatibilityLevel();
	CompositeLevel = (CompositeLevel >= FSL_Level1 && CompositeLevel <= FSL_Level5) ? CompositeLevel : INT(MachineLevel.CompositeLevel);
	GPULevel = (GPULevel >= FSL_Level1 && GPULevel <= FSL_Level5) ? GPULevel : INT(MachineLevel.GPULevel);
	FSystemSettingsData NewData = (const FSystemSettingsData&)GSystemSettings;
	(FSystemSettingsDataWorldDetail&)NewData = (const FSystemSettingsDataWorldDetail&)GSystemSettings.GetDefaultSettings(EFriendlySettingsLevel(CompositeLevel));
	(FSystemSettingsDataTextureDetail&)NewData = (const FSystemSettingsDataTextureDetail&)GSystemSettings.GetDefaultSettings(EFriendlySettingsLevel(GPULevel));
	GSystemSettings.ApplyNewSettings(NewData, TRUE);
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
