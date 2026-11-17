/*=============================================================================
	UnColladaAbsent.cpp: the COLLADA importer and exporter of a build without UnrealEd (WITH_COLLADA=0: the import
	asks in UnrealEd's dialog which resources to take). Every import fails with a message; an export writes nothing.
=============================================================================*/

#include "EditorPrivate.h"

#if !WITH_COLLADA

#include "UnColladaImporter.h"
#include "UnColladaExporter.h"

namespace UnCollada
{

CImporter::CImporter()
:	ColladaDocument(NULL), bParsingSuccessful(FALSE), bInvertUpAxis(FALSE), bCreateUnknownCameras(FALSE)
{
	ErrorMessage = TEXT("COLLADA import is not in this build.");
}

CImporter::~CImporter()
{
}

CImporter* CImporter::GetInstance()
{
	static CImporter* Importer = new CImporter;
	return Importer;
}

UBOOL CImporter::ImportFromText(const FString& Filename, const TCHAR* FileStart, const TCHAR* FileEnd) { return FALSE; }
UBOOL CImporter::ImportFromFile(const TCHAR* Filename) { return FALSE; }
void CImporter::RetrieveEntityList(TArray<const TCHAR*>& EntityNameList, UBOOL bSkeletalMeshes) {}
UBOOL CImporter::HasUnknownCameras() const { return FALSE; }
UObject* CImporter::ImportStaticMesh(UObject* InParent, const TCHAR* ColladaName, const FName& Name, EObjectFlags Flags) { return NULL; }
UObject* CImporter::ImportSkeletalMesh(UObject* InParent, const TArray<FString>& ColladaNames, const FName& Name, EObjectFlags Flags) { return NULL; }
void CImporter::ImportAnimSet(UAnimSet* AnimSet, USkeletalMesh* Mesh, const TCHAR* AnimSequenceName) {}
void CImporter::ImportMorphTarget(USkeletalMesh* Mesh, UMorphTargetSet* MorphSet, TArray<FName> MorphTargetNames, TArray<const TCHAR*> ColladaNames, UBOOL bReplaceExisting, EMorphImportError* Error) {}
void CImporter::ImportMatineeSequence(USeqAct_Interp* MatineeSequence) {}
void CImporter::CloseDocument() {}

CExporter::CExporter()
:	ColladaDocument(NULL)
{
}

CExporter::~CExporter()
{
}

CExporter* CExporter::GetInstance()
{
	static CExporter* Exporter = new CExporter;
	return Exporter;
}

void CExporter::CreateDocument() {}
void CExporter::ExportLevelMesh(ULevel* Level) {}
void CExporter::ExportMatinee(USeqAct_Interp* MatineeSequence) {}
void CExporter::WriteToFile(const TCHAR* Filename) {}

} // namespace UnCollada

#endif // !WITH_COLLADA
