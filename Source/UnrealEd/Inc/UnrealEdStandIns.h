/*=============================================================================
	UnrealEdStandIns.h: UnrealEd classes of the main line that retail's UnrealEd script package does not have.
	UnrealEd's sources implement them; here they are abstract classes without script, so the editor never makes
	one (it lists the browser types and thumbnail renderers its script package and inis name).
=============================================================================*/

#ifndef UT3_UNREALED_STANDINS_H
#define UT3_UNREALED_STANDINS_H

class UGenericBrowserType_MaterialLackingPhysMat : public UGenericBrowserType
{
	DECLARE_ABSTRACT_CLASS(UGenericBrowserType_MaterialLackingPhysMat,UGenericBrowserType,CLASS_Intrinsic,UnrealEd)
public:
	virtual void Init();
};

class UGenericBrowserType_FracturedStaticMesh : public UGenericBrowserType_StaticMesh
{
	DECLARE_ABSTRACT_CLASS(UGenericBrowserType_FracturedStaticMesh,UGenericBrowserType_StaticMesh,CLASS_Intrinsic,UnrealEd)
public:
	virtual void Init();
};

class UFracturedStaticMeshLabelRenderer : public UStaticMeshLabelRenderer
{
	DECLARE_ABSTRACT_CLASS(UFracturedStaticMeshLabelRenderer,UStaticMeshLabelRenderer,CLASS_Intrinsic,UnrealEd)
protected:
	void BuildLabelList(UObject* Object,TArray<FString>& OutLabels);
};

#endif
