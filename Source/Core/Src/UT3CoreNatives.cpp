/*=============================================================================
	UT3CoreNatives.cpp: Object natives that retail UT3 2.1 script declares and
	Epic's main line of January 2008 does not have. Written from the script
	declarations; TimeStamp is Epic's, from the main line of 2011.
=============================================================================*/

#include "CorePrivate.h"

// UnObj.cpp
UBOOL UsesPerObjectConfig( UObject* SourceObject );
FString GetConfigFilename( UObject* SourceObject );

/** Name of the replicated function script is running under, NAME_None outside of one. */
FName GNetScriptFunctionName = NAME_None;

/**
 * Removes this object's config values from its .ini file: one property, or every config property of the class.
 */
void UObject::ClearConfig( const TCHAR* PropertyName )
{
	if( !GetClass()->HasAnyClassFlags(CLASS_Config) )
	{
		return;
	}

	const FString Filename = GetConfigFilename(this);
	const UBOOL bPerObject = UsesPerObjectConfig(this);
	FString Section;
	if ( bPerObject )
	{
		Section = FString::Printf(TEXT("%s %s"), *GetName(), *GetClass()->GetName());
	}

	for ( UProperty* Property = GetClass()->ConfigLink; Property; Property = Property->ConfigLinkNext )
	{
		if ( PropertyName != NULL && *PropertyName != 0 && Property->GetName() != PropertyName )
		{
			continue;
		}

		if ( !bPerObject )
		{
			// a globalconfig property is stored in the section of the class that declares it
			UClass* BaseClass = (Property->PropertyFlags&CPF_GlobalConfig) != 0 ? Property->GetOwnerClass() : GetClass();
			Section = BaseClass->GetPathName();
		}
		if ( appIsServerScript() && appIsFolderSetting( *Section, *Property->GetName() ) )
		{
			continue;
		}

		TMultiMap<FString,FString>* Sec = GConfig->GetSectionPrivate( *Section, 0, 0, *Filename );
		if ( Sec == NULL )
		{
			continue;
		}

		if ( Property->ArrayDim == 1 )
		{
			Sec->Remove( *Property->GetName() );
		}
		else
		{
			for ( INT Index = 0; Index < Property->ArrayDim; Index++ )
			{
				Sec->Remove( *FString::Printf(TEXT("%s[%i]"), *Property->GetName(), Index) );
			}
		}
	}

	GConfig->Flush( 0 );
}

void UObject::execClearConfig( FFrame& Stack, RESULT_DECL )
{
	P_GET_STR_OPTX(PropertyName,TEXT(""));
	P_FINISH;
	ClearConfig( *PropertyName );
}
IMPLEMENT_FUNCTION( UObject, 538, execClearConfig );

void UObject::execStaticClearConfig( FFrame& Stack, RESULT_DECL )
{
	P_GET_STR_OPTX(PropertyName,TEXT(""));
	P_FINISH;

	UObject* DefaultObject = Class->GetDefaultObject();
	check(DefaultObject);
	DefaultObject->ClearConfig( *PropertyName );
}
IMPLEMENT_FUNCTION( UObject, INDEX_NONE, execStaticClearConfig );

void UObject::execIsNetScript( FFrame& Stack, RESULT_DECL )
{
	P_FINISH;
	*(UBOOL*)Result = GNetScriptFunctionName != NAME_None;
}
IMPLEMENT_FUNCTION( UObject, INDEX_NONE, execIsNetScript );

void UObject::execGetNetFuncName( FFrame& Stack, RESULT_DECL )
{
	P_FINISH;
	*(FName*)Result = GNetScriptFunctionName;
}
IMPLEMENT_FUNCTION( UObject, INDEX_NONE, execGetNetFuncName );

/**
 *   Returns a string containing a system timestamp
 */
void UObject::execTimeStamp( FFrame& Stack, RESULT_DECL )
{
	P_FINISH;

	INT Year, Month, DayOfWeek, Day, Hour, Min, Sec, MSec;
	appSystemTime( Year, Month, DayOfWeek, Day, Hour, Min, Sec, MSec );

	// YYYY/MM/DD - HH:MM:SS
	*(FString*)Result = FString::Printf(TEXT("%04d/%02d/%02d - %02d:%02d:%02d"), Year, Month, Day, Hour, Min, Sec);
}
IMPLEMENT_FUNCTION( UObject, INDEX_NONE, execTimeStamp );
