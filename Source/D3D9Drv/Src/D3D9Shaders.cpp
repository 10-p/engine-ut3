/*=============================================================================
	D3D9Shaders.cpp: D3D shader RHI implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "D3D9DrvPrivate.h"

FVertexShaderRHIRef FD3D9DynamicRHI::CreateVertexShader(const TArray<BYTE>& Code)
{
	TRefCountPtr<FD3D9VertexShader> VertexShader;
	VERIFYD3DRESULT(Direct3DDevice->CreateVertexShader((DWORD*)&Code(0),(IDirect3DVertexShader9**)VertexShader.GetInitReference()));
	return VertexShader.GetReference();
}

FPixelShaderRHIRef FD3D9DynamicRHI::CreatePixelShader(const TArray<BYTE>& Code)
{
	TRefCountPtr<FD3D9PixelShader> PixelShader = NULL;
	VERIFYD3DRESULT(Direct3DDevice->CreatePixelShader((DWORD*)&Code(0),(IDirect3DPixelShader9**)PixelShader.GetInitReference()));
	return PixelShader.GetReference();
}

/**
* Creates a bound shader state instance which encapsulates a decl, vertex shader, and pixel shader
* @param VertexDeclaration - existing vertex decl
* @param StreamStrides - optional stream strides
* @param VertexShader - existing vertex shader
* @param PixelShader - existing pixel shader
*/
FBoundShaderStateRHIRef FD3D9DynamicRHI::CreateBoundShaderState(
	FVertexDeclarationRHIParamRef VertexDeclarationRHI, 
	DWORD* StreamStrides, 
	FVertexShaderRHIParamRef VertexShaderRHI, 
	FPixelShaderRHIParamRef PixelShaderRHI
	)
{
	DYNAMIC_CAST_D3DRESOURCE(VertexDeclaration,VertexDeclaration);
	DYNAMIC_CAST_D3DRESOURCE(VertexShader,VertexShader);
	DYNAMIC_CAST_D3DRESOURCE(PixelShader,PixelShader);

	FD3D9BoundShaderState* BoundShaderState = new FD3D9BoundShaderState;
	BoundShaderState->VertexDeclaration = VertexDeclaration;
	BoundShaderState->VertexShader = VertexShader;
	BoundShaderState->PixelShader = PixelShader;
	return BoundShaderState;
}
