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
#include "UT3HDR.h"

#if UT3_WITH_POSTFX

static const TCHAR* GPostFXFieldPrefix = TEXT("PostFX_");

#if UT3_WITH_HDR
/**
 * HDR output's settings (UT3HDR.h) are fields too: HDR_Enabled, HDR_MaxBrightness and HDR_PaperWhite, whole numbers,
 * and HDR_Pattern, the test pattern, which an entry shows while it is ticked and on screen.
 */
static const TCHAR* GHDRFieldPrefix = TEXT("HDR_");
static const TCHAR* GHDRFields[] = { TEXT("Enabled"), TEXT("MaxBrightness"), TEXT("PaperWhite"), TEXT("Pattern") };
static const TCHAR* GHDRPatternMarkup = TEXT("<Registry:HDR_Pattern>");
#endif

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
#if UT3_WITH_HDR
	FLOAT HDRValue = 0.0f;
	if( FieldName.StartsWith( GHDRFieldPrefix ) && HDRGetValue( *FieldName.Mid( appStrlen( GHDRFieldPrefix ) ), HDRValue ) )
	{
		OutValue.PropertyTag = *FieldName;
		OutValue.PropertyType = DATATYPE_Property;
		OutValue.StringValue = FString::Printf( TEXT("%i"), appRound( HDRValue ) );
		return TRUE;
	}
#endif
	if( FieldSetting( FieldName, Setting, bPercent ) && PostFXGetValueString( *Setting, Value ) )
	{
		OutValue.PropertyTag = *FieldName;
		OutValue.PropertyType = DATATYPE_Property;
		OutValue.StringValue = bPercent ? FString::Printf( TEXT("%i"), appRound( appAtof( *Value ) * 100.0f ) ) : Value;
		return TRUE;
	}
	return FALSE;
}

/** A check box's value, as UICheckbox writes it (GTrue or GFalse, which are localized) or in English: 1 or 0. */
static UBOOL BooleanWord( const FString& Value, FLOAT& OutNumber )
{
	if( Value == GTrue || Value == GYes || appStricmp( *Value, TEXT("True") ) == 0 )
	{
		OutNumber = 1.0f;
		return TRUE;
	}
	if( Value == GFalse || Value == GNo || appStricmp( *Value, TEXT("False") ) == 0 )
	{
		OutNumber = 0.0f;
		return TRUE;
	}
	return FALSE;
}

/** A field's value as a number: a check box's words are 1 and 0. */
static FLOAT FieldNumber( const FString& Value )
{
	FLOAT Number = 0.0f;
	return BooleanWord( Value, Number ) ? Number : appAtof( *Value );
}

UBOOL PostFXSetRegistryField( const FString& FieldName, const FUIProviderScriptFieldValue& Value )
{
	FString Setting;
	UBOOL bPercent = FALSE;
	// A page writes every entry it shows as it opens: a value that is already so is not written again, so that a
	// setting nobody changed keeps following its default.
	FUIProviderFieldValue Current(EC_EventParm);
	if( PostFXGetRegistryField( FieldName, Current ) && FieldName != TEXT("PostFX_ToneMapper")
	&&	Abs( FieldNumber( Current.StringValue ) - FieldNumber( Value.StringValue ) ) < 0.001f )
	{
		return TRUE;
	}
#if UT3_WITH_HDR
	if( FieldName == TEXT("HDR_Pattern") )
	{
		HDRSetPattern( FieldNumber( Value.StringValue ) >= 0.5f, TRUE );
		return TRUE;
	}
	if( FieldName.StartsWith( GHDRFieldPrefix ) )
	{
		return HDRSetValue( *FieldName.Mid( appStrlen( GHDRFieldPrefix ) ), FieldNumber( Value.StringValue ) );
	}
#endif
	if( FieldSetting( FieldName, Setting, bPercent ) )
	{
		FLOAT Number = 0.0f;
		return bPercent ? PostFXSetValue( *Setting, appAtof( *Value.StringValue ) / 100.0f )
			: BooleanWord( Value.StringValue, Number ) ? PostFXSetValue( *Setting, Number )
			: PostFXSetValueString( *Setting, *Value.StringValue );
	}
	return FALSE;
}

/** The field a markup names when it is one of these, <Registry:Field>. */
static UBOOL PortRegistryField( const FString& Markup, FString& OutField )
{
	static const TCHAR* Prefix = TEXT("<Registry:");
	if( !Markup.StartsWith( Prefix ) || Markup.Right( 1 ) != TEXT(">") )
	{
		return FALSE;
	}
	OutField = Markup.Mid( appStrlen( Prefix ), Markup.Len() - appStrlen( Prefix ) - 1 );
	FString Setting;
	UBOOL bPercent = FALSE;
#if UT3_WITH_HDR
	if( OutField.StartsWith( GHDRFieldPrefix ) )
	{
		return TRUE;
	}
#endif
	return FieldSetting( OutField, Setting, bPercent );
}

UBOOL PostFXMenuOptionEnabled( const FString& Markup )
{
#if UT3_WITH_HDR
	FString Field;
	FLOAT bEnabled = 0.0f;
	if( Markup == GHDRPatternMarkup )
	{
		// (the picture shows only on an HDR frame)
		return HDRIsActive();
	}
	if( PortRegistryField( Markup, Field ) && Field.StartsWith( GHDRFieldPrefix ) && HDRGetValue( TEXT("Enabled"), bEnabled ) && bEnabled == 0.0f )
	{
		return HDRDisplaySupport() != HDRD_No;
	}
#endif
	return TRUE;
}

void PostFXPublishWidgetValue( UUIObject* Widget )
{
	// (writing the value refreshes the widgets bound to it, which may tell of a change again)
	static UBOOL bPublishing = FALSE;
	FString Markup, Field;
	IUIDataStorePublisher* Publisher = NULL;
	if( UUICheckbox* Checkbox = Cast<UUICheckbox>( Widget ) )
	{
		Markup = Checkbox->ValueDataSource.MarkupString;
		Publisher = Checkbox;
	}
	else if( UUISlider* Slider = Cast<UUISlider>( Widget ) )
	{
		Markup = Slider->DataSource.MarkupString;
		Publisher = Slider;
	}
	if( Publisher && !bPublishing && PortRegistryField( Markup, Field ) )
	{
		bPublishing = TRUE;
		TArray<UUIDataStore*> DataStores;
		Publisher->SaveSubscriberValue( DataStores );
		bPublishing = FALSE;
	}
}

#if UT3_WITH_HDR
/** Whether a widget and every widget and scene it is in are shown. */
static UBOOL WidgetShown( UUIScreenObject* Widget )
{
	for( UUIScreenObject* Test = Widget; Test; Test = Test->GetParent() )
	{
		if( !Test->IsVisible() )
		{
			return FALSE;
		}
	}
	return TRUE;
}

void PostFXTickMenuPattern()
{
	UBOOL bStale = HDRTakePatternMenuStale();
	if( !bStale && !HDRPatternFromMenu() )
	{
		return;
	}
	// The open scenes' entries bound to the picture, and whether one of them is on screen.
	TArray<UUICheckbox*> Entries;
	UBOOL bShown = FALSE;
	UGameUISceneClient* SceneClient = Cast<UGameUISceneClient>( UUIRoot::GetSceneClient() );
	for( INT SceneIndex = 0; SceneClient && SceneIndex < SceneClient->ActiveScenes.Num(); SceneIndex++ )
	{
		UUIScene* Scene = SceneClient->ActiveScenes(SceneIndex);
		const TArray<UUIObject*> Children = Scene ? Scene->GetChildren( TRUE ) : TArray<UUIObject*>();
		for( INT Index = 0; Index < Children.Num(); Index++ )
		{
			UUICheckbox* Checkbox = Cast<UUICheckbox>( Children(Index) );
			if( Checkbox && Checkbox->ValueDataSource.MarkupString == GHDRPatternMarkup )
			{
				Entries.AddItem( Checkbox );
				bShown = bShown || WidgetShown( Checkbox );
			}
		}
	}
	// Shown by an entry, the picture goes when no entry is on screen: another page, the menu closed.
	if( HDRPatternFromMenu() && !bShown )
	{
		HDRSetPattern( FALSE, FALSE );
		bStale = HDRTakePatternMenuStale();
	}
	for( INT Index = 0; bStale && Index < Entries.Num(); Index++ )
	{
		Entries(Index)->RefreshSubscriberValue();
	}
}
#endif

void PostFXAddRegistryFields( TArray<FUIDataProviderField>& OutFields )
{
#if UT3_WITH_HDR
	for( INT Index = 0; Index < ARRAY_COUNT(GHDRFields); Index++ )
	{
		new(OutFields) FUIDataProviderField( FName( *(FString(GHDRFieldPrefix) + GHDRFields[Index]) ), DATATYPE_Property );
	}
#endif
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
