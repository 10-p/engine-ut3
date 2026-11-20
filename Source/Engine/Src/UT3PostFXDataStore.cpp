/*=============================================================================
	UT3PostFXDataStore.cpp: the experimental post-processing's settings in the options menu (UT3PostFX.h).

	The Registry data store answers <Registry:PostFX_<Setting>> from the settings themselves (and
	<Registry:PostFX_<Setting>_Pct> with the setting in hundredths): a slider or check box of an options page bound
	to that markup shows the setting, and writes it, applied at once and saved to the engine ini, whenever its page
	publishes it. The menu entries are ini sections (Engine/Config/BaseGame.ini).
=============================================================================*/

#include "EnginePrivate.h"
#include "EngineUserInterfaceClasses.h"
#include "EngineUIPrivateClasses.h"
#include "UT3PostFX.h"

#if UT3_WITH_POSTFX

static const TCHAR* GPostFXFieldPrefix = TEXT("PostFX_");

/** A field ending so holds its setting times 100, a whole number: a slider's label shows no fractions. */
static const TCHAR* GPostFXPercentSuffix = TEXT("_Pct");

/** The setting a Registry field names and whether the field holds it in hundredths, or nothing. */
static UBOOL FieldSetting( const FString& FieldName, FString& OutSetting, UBOOL& bOutPercent )
{
	if( FieldName.StartsWith( GPostFXFieldPrefix ) )
	{
		OutSetting = FieldName.Mid( appStrlen( GPostFXFieldPrefix ) );
		bOutPercent = OutSetting.Right( appStrlen( GPostFXPercentSuffix ) ) == GPostFXPercentSuffix;
		if( bOutPercent )
		{
			OutSetting = OutSetting.LeftChop( appStrlen( GPostFXPercentSuffix ) );
		}
		return TRUE;
	}
	return FALSE;
}

UBOOL PostFXGetRegistryField( const FString& FieldName, FUIProviderFieldValue& OutValue )
{
	FString Setting, Value;
	UBOOL bPercent = FALSE;
	if( FieldSetting( FieldName, Setting, bPercent ) && PostFXGetValueString( *Setting, Value ) )
	{
		OutValue.PropertyTag = *FieldName;
		OutValue.PropertyType = DATATYPE_Property;
		OutValue.StringValue = bPercent ? FString::Printf( TEXT("%i"), appRound( appAtof( *Value ) * 100.0f ) ) : Value;
		return TRUE;
	}
	return FALSE;
}

UBOOL PostFXSetRegistryField( const FString& FieldName, const FUIProviderScriptFieldValue& Value )
{
	FString Setting;
	UBOOL bPercent = FALSE;
	if( FieldSetting( FieldName, Setting, bPercent ) )
	{
		return bPercent ? PostFXSetValue( *Setting, appAtof( *Value.StringValue ) / 100.0f ) : PostFXSetValueString( *Setting, *Value.StringValue );
	}
	return FALSE;
}

void PostFXAddRegistryFields( TArray<FUIDataProviderField>& OutFields )
{
	TArray<FString> Names;
	PostFXGetValueNames( Names );
	for( INT Index = 0; Index < Names.Num(); Index++ )
	{
		// (a tone mapper's own values, <Mapper>.<Value>, are not names a markup can carry)
		if( Names(Index).InStr( TEXT(".") ) == INDEX_NONE )
		{
			new(OutFields) FUIDataProviderField( FName( *(FString(GPostFXFieldPrefix) + Names(Index)) ), DATATYPE_Property );
			new(OutFields) FUIDataProviderField( FName( *(FString(GPostFXFieldPrefix) + Names(Index) + GPostFXPercentSuffix) ), DATATYPE_Property );
		}
	}
}

#endif // UT3_WITH_POSTFX
