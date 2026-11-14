/*=============================================================================
	EditorHeadless.cpp: what the Editor package takes from UnrealEd, for builds without UnrealEd.
	No source control provider, no busy cursor, no interactive saving of worlds.
=============================================================================*/

#include "EditorPrivate.h"

void RemoveUnavailableEditPackages( TArray<FString>& EditPackages )
{
#if !UT3_WITH_UNREALED
	// -EDITORPACKAGES keeps them: their scripts compile without their native code, which is how the headers of a
	// build with UnrealEd are made (make -full -auto -editorpackages).
	if( ParseParam( appCmdLine(), TEXT("EDITORPACKAGES") ) )
	{
		return;
	}
	static const TCHAR* UnrealEdPackages[] = { TEXT("UnrealEd"), TEXT("UTEditor"), TEXT("ExampleEditor"), TEXT("GearEditor"), TEXT("WarfareEditor") };
	for( INT PackageIndex=EditPackages.Num()-1; PackageIndex>=0; PackageIndex-- )
	{
		for( INT NameIndex=0; NameIndex<ARRAY_COUNT(UnrealEdPackages); NameIndex++ )
		{
			if( EditPackages(PackageIndex) == UnrealEdPackages[NameIndex] )
			{
				debugf( NAME_Init, TEXT("Script package %s needs UnrealEd, which this build does not have; skipping it."), UnrealEdPackages[NameIndex] );
				EditPackages.Remove( PackageIndex );
				break;
			}
		}
	}
#endif
}

UClass* LoadEditorEngineClass( DWORD LoadFlags )
{
#if UT3_WITH_UNREALED
	return UObject::StaticLoadClass( UEditorEngine::StaticClass(), NULL, TEXT("engine-ini:Engine.Engine.EditorEngine"), NULL, LoadFlags, NULL );
#else
	UClass* EditorEngineClass = UObject::StaticLoadClass( UEditorEngine::StaticClass(), NULL, TEXT("engine-ini:Engine.Engine.EditorEngine"), NULL, LoadFlags|LOAD_NoWarn|LOAD_Quiet, NULL );
	if( EditorEngineClass == NULL )
	{
		debugf( NAME_Init, TEXT("The configured editor engine class is not in this build; using Editor.EditorEngine.") );
		EditorEngineClass = UEditorEngine::StaticClass();
	}
	return EditorEngineClass;
#endif
}

#if !UT3_WITH_UNREALED

#include "BusyCursor.h"
#include "../../UnrealEd/Inc/SourceControlIntegration.h"

UBOOL GDumpPrimitiveStatsToCSVDuringNextUpdate;

FScopedBusyCursor::FScopedBusyCursor()
{
}

FScopedBusyCursor::~FScopedBusyCursor()
{
}

#if HAVE_SCC

FSourceControlIntegration* FSourceControlIntegration::GSourceControlIntegration = NULL;

FSourceControlIntegration::FSourceControlIntegration()
:	Caps( 0 )
,	CheckOutCommentLen( 0 )
,	CommentLen( 0 )
,	bEnabled( FALSE )
,	bOpen( FALSE )
,	bDisabled( TRUE )
,	bSupportsRename( FALSE )
,	LibraryHandle( NULL )
,	Context( NULL )
{
}

FSourceControlIntegration::~FSourceControlIntegration()
{
}

ESourceControlState FSourceControlIntegration::GetSCCState( const TCHAR* PackageName )
{
	return SCC_DontCare;
}

void FSourceControlIntegration::CheckOut( UObject* Object )
{
}

void FSourceControlIntegration::CheckOut( const TCHAR* PackageName )
{
}

void FSourceControlIntegration::UncheckOut( const TCHAR* PackageName )
{
}

void FSourceControlIntegration::Remove( const TCHAR* PackageName )
{
}

void FSourceControlIntegration::Update( const TArray<UPackage*>& Packages )
{
}

#endif // HAVE_SCC

/** Play In Editor saves the worlds through UnrealEd; there is nothing to save them with here. */
UBOOL appSaveAllWorlds( const TCHAR* OverridePath, const TCHAR* Prefix, UBOOL bIncludeGWorld, UBOOL bCheckDirty, UBOOL bPIESaving )
{
	return FALSE;
}

UBOOL appSaveWorlds( const TArray<UWorld*>& WorldsArray, const TCHAR* OverridePath, const TCHAR* Prefix, UBOOL bIncludeGWorld, UBOOL bCheckDirty, UBOOL bPIESaving )
{
	return FALSE;
}

#endif // !UT3_WITH_UNREALED
