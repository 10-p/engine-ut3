/*=============================================================================
 Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/
#include "EnginePrivate.h"
#include "MeshUtils.h"

#if _WINDOWS && UT3_WITH_D3D9
#include "../../D3D9Drv/Inc/D3D9Drv.h"
#endif

UBOOL GenerateLOD(UStaticMesh* StaticMesh, INT DesiredLOD, INT DesiredTriangles)
{
#if _WINDOWS && UT3_WITH_D3D9
	FD3DMeshUtilities MeshUtils;
	return MeshUtils.GenerateLOD(StaticMesh, DesiredLOD, DesiredTriangles);
#endif
	return FALSE;
}

UBOOL GenerateUVs(UStaticMesh* StaticMesh, UINT LODIndex, UINT TexCoordIndex, FLOAT &MaxDesiredStretch, UINT &ChartsGenerated)
{
#if _WINDOWS && UT3_WITH_D3D9
	FD3DMeshUtilities MeshUtils;
	return MeshUtils.GenerateUVs(StaticMesh, LODIndex, TexCoordIndex, MaxDesiredStretch, ChartsGenerated);
#endif
	return FALSE;
}

