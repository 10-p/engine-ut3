/*=============================================================================
	CascadeAbsent.cpp: the particle editor's script classes, for a build without Cascade (UT3_WITH_CASCADE=0).
	Cascade's sources are the main line's and edit a particle model this engine's content does not have
	(a spawn module per LOD level, modules shared between LOD levels).
=============================================================================*/

#include "UnrealEd.h"
#include "EngineParticleClasses.h"
#include "UnrealEdCascadeClasses.h"

IMPLEMENT_CLASS(UCascadeOptions);
IMPLEMENT_CLASS(UCascadePreviewComponent);
IMPLEMENT_CLASS(UCascadeParticleSystemComponent);

UBOOL UCascadeParticleSystemComponent::SingleLineCheck(FCheckResult& Hit, AActor* SourceActor, const FVector& End, const FVector& Start, DWORD TraceFlags, const FVector& Extent)
{
	return TRUE;
}

void UCascadePreviewComponent::Render(const FSceneView* View,FPrimitiveDrawInterface* PDI)
{
}
