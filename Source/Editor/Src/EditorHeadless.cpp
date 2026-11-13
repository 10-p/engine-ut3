/*=============================================================================
	EditorHeadless.cpp: what the Editor package takes from UnrealEd, for builds without UnrealEd.
	No source control provider, no busy cursor, no interactive saving of worlds.
=============================================================================*/

#include "EditorPrivate.h"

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
