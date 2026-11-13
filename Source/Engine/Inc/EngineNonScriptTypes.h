/*=============================================================================
	EngineNonScriptTypes.h: Types the engine's C++ uses that retail UT3 script
	does not declare. Epic's main line of January 2008 declares them in
	script; here they are C++ only, so that the script stays retail's.
=============================================================================*/

#ifndef __ENGINENONSCRIPTTYPES_H__
#define __ENGINENONSCRIPTTYPES_H__

/** What a material can be used with; each value has a bUsedWith flag in UMaterial. (MaterialInterface.uc on the main line.) */
enum EMaterialUsage
{
	MATUSAGE_SkeletalMesh,
	MATUSAGE_ParticleSprites,
	MATUSAGE_BeamTrails,
	MATUSAGE_ParticleSubUV,
	MATUSAGE_Foliage,
	MATUSAGE_SpeedTree,
	MATUSAGE_StaticLighting,
	MATUSAGE_GammaCorrection,
	MATUSAGE_LensFlare,
	MATUSAGE_InstancedMeshParticles,
	MATUSAGE_MAX,
};

#endif
