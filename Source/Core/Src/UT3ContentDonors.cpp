/*=============================================================================
	UT3ContentDonors.cpp: content a game folder has only inside another build's cooked script packages
	(UT3ContentDonors.h).
=============================================================================*/

#include "CorePrivate.h"
#include "UT3ContentDonors.h"

/** A donor named in the ini: its package, kept, and the script package its own objects stand for. */
struct FContentDonor
{
	UPackage*	Root;
	FName		ScriptPackage;
};

/** Where a top-level package is held: which donor, and its forced export there. */
struct FContentDonorPackage
{
	INT			Donor;
	INT			ExportIndex;
};

static TArray<FContentDonor>				GContentDonors;
INT											GUT3NumContentDonors = 0;
static TMap<FName,FContentDonorPackage>		GContentDonorPackages;
static UBOOL								GContentDonorsRead = FALSE;

/** The linker of a donor (made again when it was reset). */
static ULinkerLoad* DonorLinker( const FContentDonor& Donor )
{
	return UObject::GetPackageLinker( Donor.Root, NULL, LOAD_NoWarn | LOAD_NoVerify | LOAD_Quiet, NULL, NULL );
}

/** The donor whose package a linker loads, or NULL. (Its package is kept for the whole run.) */
static const FContentDonor* DonorOf( const ULinkerLoad* Linker )
{
	for( INT DonorIndex = 0; DonorIndex < GContentDonors.Num(); DonorIndex++ )
	{
		if( Linker->LinkerRoot == GContentDonors(DonorIndex).Root )
		{
			return &GContentDonors(DonorIndex);
		}
	}
	return NULL;
}

UBOOL UT3IsContentDonor( const ULinkerLoad* Linker )
{
	return DonorOf( Linker ) != NULL;
}

/** Opens the donors the engine ini names, and finds the top-level packages they hold. */
static void ReadContentDonors()
{
	GContentDonorsRead = TRUE;
	TMultiMap<FString,FString>* Section = GConfig->GetSectionPrivate( TEXT("ContentDonors"), FALSE, TRUE, GEngineIni );
	if( !Section )
	{
		return;
	}
	TArray<FString> Entries;
	Section->MultiFind( TEXT("Donor"), Entries, TRUE );
	for( INT EntryIndex = 0; EntryIndex < Entries.Num(); EntryIndex++ )
	{
		FString File, ScriptPackage;
		if( !Parse( *Entries(EntryIndex), TEXT("File="), File ) || !Parse( *Entries(EntryIndex), TEXT("Package="), ScriptPackage ) )
		{
			warnf( NAME_Warning, TEXT("[ContentDonors] Donor=%s: (File=<package>,Package=<script package>) expected"), *Entries(EntryIndex) );
			continue;
		}
		// (Parse stops at a comma; the last value of the line keeps the closing bracket)
		File = File.Replace( TEXT(")"), TEXT("") ).Trim().TrimTrailing();
		ScriptPackage = ScriptPackage.Replace( TEXT(")"), TEXT("") ).Trim().TrimTrailing();
		FContentDonor Donor;
		Donor.Root = UObject::CreatePackage( NULL, *File );
		// (the donor's linker lives as long as the run: objects made by it read their bulk data through it)
		Donor.Root->AddToRoot();
		Donor.ScriptPackage = FName( *ScriptPackage );
		ULinkerLoad* Linker = DonorLinker( Donor );
		if( !Linker )
		{
			warnf( NAME_Warning, TEXT("Content donor %s: no such package"), *File );
			continue;
		}
		const INT DonorIndex = GContentDonors.AddItem( Donor );
		GUT3NumContentDonors = GContentDonors.Num();
		INT NumPackages = 0;
		for( INT ExportIndex = 0; ExportIndex < Linker->ExportMap.Num(); ExportIndex++ )
		{
			const FObjectExport& Export = Linker->ExportMap(ExportIndex);
			if( Export.OuterIndex == ROOTPACKAGE_INDEX && Export.HasAnyFlags(EF_ForcedExport)
				&& Linker->GetExportClassName(ExportIndex) == NAME_Package && !GContentDonorPackages.Find(Export.ObjectName) )
			{
				FContentDonorPackage Held;
				Held.Donor = DonorIndex;
				Held.ExportIndex = ExportIndex;
				GContentDonorPackages.Set( Export.ObjectName, Held );
				NumPackages++;
			}
		}
		debugf( NAME_Init, TEXT("Content donor %s: %i packages, its own objects taken from %s"), *File, NumPackages, *ScriptPackage );
	}
}

ULinkerLoad* UT3FindContentDonor( FName PackageName, INT& OutExportIndex )
{
	if( !GContentDonorsRead )
	{
		if( !GConfig )
		{
			return NULL;
		}
		ReadContentDonors();
	}
	const FContentDonorPackage* Held = GContentDonorPackages.Find( PackageName );
	if( !Held )
	{
		return NULL;
	}
	OutExportIndex = Held->ExportIndex;
	return DonorLinker( GContentDonors(Held->Donor) );
}

UObject* UT3ContentDonorStandIn( ULinkerLoad* Donor, INT ExportIndex )
{
	const FName ScriptPackage = DonorOf( Donor )->ScriptPackage;
	const FString Path = Donor->GetExportPathName( ExportIndex, *ScriptPackage.ToString() );
	UObject* StandIn = UObject::StaticFindObject( UObject::StaticClass(), NULL, *Path );
	if( !StandIn )
	{
		// (once a path: a donor's object is asked for each time something of it is read)
		static TMap<FString,UBOOL> Told;
		if( !Told.Find( Path ) )
		{
			Told.Set( Path, TRUE );
			warnf( NAME_Warning, TEXT("Content donor %s: %s has no %s"), *Donor->LinkerRoot->GetName(), *ScriptPackage.ToString(), *Path );
		}
	}
	return StandIn;
}
