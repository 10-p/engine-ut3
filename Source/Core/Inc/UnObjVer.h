/*=============================================================================
	UnObjVer.h: Unreal object version.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

// Prevents incorrect files from being loaded.

#define PACKAGE_FILE_TAG			0x9E2A83C1
#define PACKAGE_FILE_TAG_SWAPPED	0xC1832A9E

//
//	Package file version log:
//
//	491
//	-	Min version for content resave
#define VER_CONTENT_RESAVE_AUGUST_2007_QA_BUILD				491
//	492
//	-	Static mesh version bump, package version bumped to ease resaving
#define VER_STATICMESH_VERSION_16							492
//	493
//	-	Used 16 bit float UVs for skeletal meshes
#define VER_USE_FLOAT16_SKELETAL_MESH_UVS					493
//	494
//	-	Store two tangent basis vectors instead of three to save memory (skeletal mesh vertex buffers)
#define VER_SKELETAL_MESH_REMOVE_BINORMAL_TANGENT_VECTOR	494
//	495
//	-	Terrain collision data stored in world space.
#define VER_TERRAIN_COLLISION_WORLD_SPACE					495
//	496
//	-	Removed DecalManager ref from UWorld
#define VER_REMOVED_DECAL_MANAGER_FROM_UWORLD				496
//	497
//	-	Modified SpeedTree vertex factory shader parameters.
#define VER_SPEEDTREE_SHADER_CHANGE							497
//	498
//	-	Fix height-fog pixel shader 4-layer 
#define VER_HEIGHTFOG_PIXELSHADER_START_DIST_FIX			498
//	499
//	-	MotionBlurShader recompile (added clamping to render target extents)
#define VER_MOTIONBLURSHADER_RECOMPILE_VER2					499
//	500
// -	Separate pass for LDR BLEND_Modulate transparency mode
// -	Modulate preserves dest alpha (depth)
#define VER_SM2_BLENDING_SHADER_FIXES						500
//	501
//	-	Terrain material fallback support
#define VER_ADDED_TERRAIN_MATERIAL_FALLBACK					501
//	502
//	-	Modified shaders to support D3D10, and upgraded to August DirectX SDK
#define VER_D3D10_SHADER_PARAMETER_CHANGES					502
//	503
//	-	Added support for multi-column collections to UIDynamicFieldProvider
#define VER_ADDED_MULTICOLUMN_SUPPORT						503
//	504
//	-	Serialize cached displacement values for terrain
#define VER_TERRAIN_SERIALIZE_DISPLACEMENTS					504
//	505
//	-	Fixed bug which allowed multiple instances of a UIState class get added to style data maps
#define	VER_REMOVED_PREFAB_STYLE_DATA						505
//	506
//	-	Exposed separate horizontal and vertical texture scale for material texture lookups
// -  Various font changes that affected serialization
#define VER_FONT_FORMAT_AND_UV_TILING_CHANGES				506
//	507
//	-	Changed UTVehicleFactory to use a string for class reference in its defaults
#define VER_UTVEHICLEFACTORY_USE_STRING_CLASS				507
//	508
//	-	Fixed the special 0.0f value in the velocity buffer that is used to select between background velocity or dynamic velocity
#define VER_BACKGROUNDVELOCITYVALUE							508
//	509
//	-	Reset vehicle usage flags on some NavigationPoints that had been incorrectly set
#define VER_FIXED_NAV_VEHICLE_USAGE_FLAGS					509
//	510
//	-	Changed Texture2DComposite to inherit from Texture instead of Texture2D.
#define VER_TEXTURE2DCOMPOSITE_BASE_CHANGE					510
//	511
//	-	Fixed fonts serializing all members twice.
#define VER_FIXED_FONTS_SERIALIZATION						511
//	512
//	-	Bump to break full version content to work with demo
#define VER_FULL_VERSION_OF_UT3_BUMP						512
//	513
//	-	Throw away Atrac3 data, create MP3 data
#define VER_UPGRADE_TO_MP3									513
//	514
//	-	
#define VER_STATICMESH_FRAGMENTINDEX						514
//	515
//	- Added Draw SkelTree Manager. Added FColor to FMeshBone serialization.	
#define VER_SKELMESH_DRAWSKELTREEMANAGER					515
//	516
//	- Added AdditionalPackagesToCook to FPackageFileSummary	
#define VER_ADDITIONAL_COOK_PACKAGE_SUMMARY					516
//	517
//	- Add neighbour info to FFragmentInfo
#define	VER_FRAGMENT_NEIGHBOUR_INFO							517
//	518
//	- Added interior fragment index
#define	VER_FRAGMENT_INTERIOR_INDEX							518
//	519
//	- Added bCanBeDestroyed and bRootFragment
#define	VER_FRAGMENT_DESTROY_FLAGS							519
//	520
//	- Add exterior surface normal and neighbour area info to FFragmentInfo
#define VER_FRAGMENT_EXT_NORMAL_NEIGH_DIM					520
//	521
//	- Add core mesh 3d offset and scale
#define VER_FRACTURE_CORE_SCALE_OFFSET						521
//	522
//	- Updated mp3 format to account for multichannel sounds
#define VER_MP3_FORMAT_UPDATE								522
//	523
//	- Moved particle SpawnRate and Burst info into their own module.
#define VER_PARTICLE_SPAWN_AND_BURST_MOVE					523
//	524
//	- Share modules across particle LOD levels where possible.
#define VER_PARTICLE_LOD_MODULE_SHARE						524
//	525
//	- Fixing up TypeData modules not getting pushed into lower LODs
#define VER_PARTICLE_LOD_MODULE_TYPEDATA_FIXUP				525
//	526
//	- Save off PlaneBias with FSM
#define VER_FRACTURE_SAVE_PLANEBIAS							526
//	527
//	- Fixing up LOD distributions... (incorrect archetypes caused during Spawn converion)
#define VER_PARTICLE_LOD_DIST_FIXUP							527
//	528
//	- Added DiffusePower to material inputs
#define VER_DIFFUSEPOWER									528
//	529
//	- Changed default DiffusePower value
#define VER_DIFFUSEPOWER_DEFAULT							529
//	530
//	- Allow for '0' in the particle burst list CountLow slot...
#define VER_PARTICLE_BURST_LIST_ZERO						530

// !!
// !! NOTE: when adding a new version, change the VER_LATEST_ENGINE macro below. This will avoid needing to change UnObjVer.cpp. 
// !!
// !! WARNING: Only modify this in //depot/UnrealEngine3/Development/Src/Core/Inc/UnObjVer.h on the Epic Perforce server. All 
// !! WARNING: other places should modify VER_LATEST_ENGINE_LICENSEE instead.
// !!
// This engine is at the package version of retail UT3: what it saves, retail and its tools read. The versions
// above (513 to 530) are Epic's main line after the UT3 branch left it.
#define VER_LATEST_ENGINE									VER_FULL_VERSION_OF_UT3_BUMP

// Packages of the main line up to this version are still loaded (Epic's sample content); what they store
// for features this engine does not have is read by the version checks that remain, or ignored.
#define VER_NEWEST_LOADABLE_PACKAGE							VER_PARTICLE_BURST_LIST_ZERO

// Cooked packages loaded with an older package version are recooked (retail UT3 is cooked with 57)
#define VER_LATEST_COOKED_PACKAGE							57

// Licensee package file version.
#define VER_LATEST_ENGINE_LICENSEE							0


// Version access.

extern INT			GEngineVersion;					// Engine build number, for displaying to end users.
extern INT			GBuiltFromChangeList;			// Built from changelist, for displaying to end users.


extern INT			GEngineMinNetVersion;			// Earliest engine build that is network compatible with this one.
extern INT			GEngineNegotiationVersion;		// Base protocol version to negotiate in network play.

extern INT			GPackageFileVersion;			// The current Unrealfile version.
extern INT			GPackageFileMinVersion;			// The earliest file version that can be loaded with complete backward compatibility.
extern INT			GPackageFileLicenseeVersion;	// Licensee Version Number.

extern INT          GPackageFileCookedContentVersion;  // version of the cooked content
