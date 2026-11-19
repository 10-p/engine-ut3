/*=============================================================================
	UnSimpleMaterial.cpp: a material's inputs for the simple shader tier, from its expressions.
=============================================================================*/

#include "EnginePrivate.h"
#include "EngineMaterialClasses.h"
#include "SimpleMaterial.h"

void (*GRHISimpleMaterialHook)( const FSimpleMaterialInfo* Info, DWORD PassFlags, FPixelShaderRHIParamRef PixelShader ) = NULL;

/** The expressions under one input of a material, depth first in the order of their inputs. */
static void WalkExpressions( UMaterialExpression* Expression, TArray<UMaterialExpression*>& Out, INT Depth = 0 )
{
	if( !Expression || Depth > 64 || Out.ContainsItem(Expression) )
	{
		return;
	}
	Out.AddItem(Expression);
	static const FName NAME_ExpressionInputStruct(TEXT("ExpressionInput"));
	for( TFieldIterator<UStructProperty> It(Expression->GetClass()); It; ++It )
	{
		if( It->Struct && It->Struct->GetFName() == NAME_ExpressionInputStruct )
		{
			for( INT Index=0; Index<It->ArrayDim; Index++ )
			{
				FExpressionInput* Input = (FExpressionInput*)((BYTE*)Expression + It->Offset + Index * It->ElementSize);
				WalkExpressions( Input->Expression, Out, Depth + 1 );
			}
		}
	}
}

enum ESimpleTextureKind { STK_Colour, STK_Normal, STK_Cube, STK_Other };

static ESimpleTextureKind TextureKind( UTexture* Texture )
{
	if( !Texture )
	{
		return STK_Other;
	}
	if( Texture->IsA(UTextureCube::StaticClass()) )
	{
		return STK_Cube;
	}
	if( Texture->CompressionSettings == TC_Normalmap || Texture->CompressionSettings == TC_NormalmapAlpha )
	{
		return STK_Normal;
	}
	return STK_Colour;
}

/** The textures sampled under an input, in walk order. */
static void TexturesOf( const TArray<UMaterialExpression*>& Chain, TArray<UTexture*>& Out )
{
	for( INT Index=0; Index<Chain.Num(); Index++ )
	{
		UMaterialExpressionTextureSample* Sample = Cast<UMaterialExpressionTextureSample>(Chain(Index));
		if( Sample && Sample->Texture )
		{
			Out.AddUniqueItem(Sample->Texture);
		}
	}
}

/** What a colour texture is by its group and its name: content names its textures _D, _S, _E, _M and groups specular maps apart. */
enum ESimpleTextureRole { STR_Diffuse, STR_Specular, STR_Emissive };

static INT RoleScore( UTexture* Texture, ESimpleTextureRole Role )
{
	const FString Name = Texture->GetName().ToUpper();
	const UBOOL bSpecularGroup = Texture->LODGroup == TEXTUREGROUP_WorldSpecular || Texture->LODGroup == TEXTUREGROUP_CharacterSpecular
		|| Texture->LODGroup == TEXTUREGROUP_WeaponSpecular || Texture->LODGroup == TEXTUREGROUP_VehicleSpecular;
	const UBOOL bDiffuseName = Name.Right(2) == TEXT("_D") || Name.InStr(TEXT("_D_")) != INDEX_NONE || Name.InStr(TEXT("DIFF")) != INDEX_NONE;
	const UBOOL bSpecularName = Name.Right(2) == TEXT("_S") || Name.InStr(TEXT("_S_")) != INDEX_NONE || Name.InStr(TEXT("SPEC")) != INDEX_NONE;
	const UBOOL bEmissiveName = Name.Right(2) == TEXT("_E") || Name.InStr(TEXT("_E_")) != INDEX_NONE || Name.InStr(TEXT("EMIS")) != INDEX_NONE || Name.InStr(TEXT("GLOW")) != INDEX_NONE;
	const UBOOL bHelperName = Name.InStr(TEXT("CUBE")) != INDEX_NONE || Name.InStr(TEXT("MASK")) != INDEX_NONE || Name.Right(2) == TEXT("_M")
		|| Name.InStr(TEXT("NOISE")) != INDEX_NONE || Name.InStr(TEXT("DETAIL")) != INDEX_NONE || Name.InStr(TEXT("REFLECT")) != INDEX_NONE;
	INT Score = 0;
	switch( Role )
	{
	case STR_Diffuse:	Score = (bDiffuseName ? 100 : 0) - (bSpecularName || bSpecularGroup ? 100 : 0) - (bEmissiveName ? 60 : 0) - (bHelperName ? 80 : 0); break;
	case STR_Specular:	Score = (bSpecularName || bSpecularGroup ? 100 : 0) - (bDiffuseName ? 60 : 0) - (bEmissiveName ? 60 : 0); break;
	case STR_Emissive:	Score = (bEmissiveName ? 100 : 0) - (bSpecularName || bSpecularGroup ? 60 : 0) - (bHelperName ? 40 : 0); break;
	}
	return Score;
}

/** The colour texture of a list that fits a role best; of equals, the one the graph reaches first. */
static UTexture* BestForRole( const TArray<UTexture*>& Textures, ESimpleTextureRole Role, UTexture* Except = NULL )
{
	UTexture* Best = NULL;
	INT BestScore = 0;
	for( INT Index=0; Index<Textures.Num(); Index++ )
	{
		UTexture* Texture = Textures(Index);
		if( Texture == Except || TextureKind(Texture) != STK_Colour )
		{
			continue;
		}
		const INT Score = RoleScore(Texture,Role);
		if( !Best || Score > BestScore )
		{
			Best = Texture;
			BestScore = Score;
		}
	}
	return Best;
}

static UTexture* FirstOfKind( const TArray<UTexture*>& Textures, ESimpleTextureKind Kind, UTexture* Except = NULL )
{
	for( INT Index=0; Index<Textures.Num(); Index++ )
	{
		if( Textures(Index) != Except && TextureKind(Textures(Index)) == Kind )
		{
			return Textures(Index);
		}
	}
	return NULL;
}

template<class T> static UBOOL HasExpression( const TArray<UMaterialExpression*>& Chain )
{
	for( INT Index=0; Index<Chain.Num(); Index++ )
	{
		if( Chain(Index)->IsA(T::StaticClass()) )
		{
			return TRUE;
		}
	}
	return FALSE;
}

UTexture* GetSimpleBaseTexture( UMaterial* Material )
{
	if( !Material )
	{
		return NULL;
	}
	TArray<UMaterialExpression*> Diffuse, Emissive, Specular;
	WalkExpressions( Material->DiffuseColor.Expression, Diffuse );
	WalkExpressions( Material->EmissiveColor.Expression, Emissive );
	WalkExpressions( Material->SpecularColor.Expression, Specular );
	const TArray<UMaterialExpression*>& Colour = (Material->LightingModel == MLM_Unlit || !Diffuse.Num()) ? Emissive : Diffuse;
	TArray<UTexture*> ColourTextures;
	TexturesOf( Colour, ColourTextures );
	UTexture* BaseTexture = BestForRole( ColourTextures, STR_Diffuse );
	if( BaseTexture && RoleScore(BaseTexture,STR_Diffuse) < 0 )
	{
		TArray<UTexture*> Everywhere;
		TexturesOf( Diffuse, Everywhere ); TexturesOf( Emissive, Everywhere ); TexturesOf( Specular, Everywhere );
		UTexture* Named = BestForRole( Everywhere, STR_Diffuse );
		if( Named && RoleScore(Named,STR_Diffuse) > 0 )
		{
			BaseTexture = Named;
		}
	}
	return BaseTexture;
}

static void BuildSimpleMaterialInfo( const FMaterial* Resource, UMaterial* Material, FSimpleMaterialInfo& Info )
{
	appMemzero( &Info, sizeof(Info) );
	Info.BaseTexture = Info.NormalTexture = Info.MaskTexture = Info.EmissiveTexture = INDEX_NONE;
	Info.ColorVector = INDEX_NONE;
	Info.BaseTilingU = Info.BaseTilingV = 1.0f;
	Info.BlendMode = Material->BlendMode;
	Info.bUnlit = Material->LightingModel == MLM_Unlit;
	Info.bTwoSided = Material->TwoSided;

	TArray<UMaterialExpression*> Diffuse, Emissive, Specular, Normal, Opacity, Distortion;
	WalkExpressions( Material->DiffuseColor.Expression, Diffuse );
	WalkExpressions( Material->EmissiveColor.Expression, Emissive );
	WalkExpressions( Material->SpecularColor.Expression, Specular );
	WalkExpressions( Material->Normal.Expression, Normal );
	WalkExpressions( Material->BlendMode == BLEND_Masked ? Material->OpacityMask.Expression : Material->Opacity.Expression, Opacity );
	WalkExpressions( Material->Distortion.Expression, Distortion );

	// The colour of the surface: diffuse, or emissive when the material is unlit or has no diffuse.
	const TArray<UMaterialExpression*>& Colour = (Info.bUnlit || !Diffuse.Num()) ? Emissive : Diffuse;
	TArray<UTexture*> ColourTextures, NormalTextures, SpecularTextures, EmissiveTextures, OpacityTextures;
	TexturesOf( Colour, ColourTextures );
	TexturesOf( Normal, NormalTextures );
	TexturesOf( Specular, SpecularTextures );
	TexturesOf( Emissive, EmissiveTextures );
	TexturesOf( Opacity, OpacityTextures );

	UTexture* BaseTexture = BestForRole( ColourTextures, STR_Diffuse );
	if( BaseTexture && RoleScore(BaseTexture,STR_Diffuse) < 0 )
	{
		// (a material that wires its maps to other inputs than their names say: the diffuse map, wherever it is)
		TArray<UTexture*> Everywhere;
		TexturesOf( Diffuse, Everywhere ); TexturesOf( Emissive, Everywhere ); TexturesOf( Specular, Everywhere );
		UTexture* Named = BestForRole( Everywhere, STR_Diffuse );
		if( Named && RoleScore(Named,STR_Diffuse) > 0 )
		{
			BaseTexture = Named;
		}
	}
	UTexture* NormalTexture = Info.bUnlit ? NULL : FirstOfKind( NormalTextures, STK_Normal );
	UTexture* MaskTexture = NULL;
	UTexture* EmissiveTexture = NULL;
	if( !Info.bUnlit && Diffuse.Num() && Emissive.Num() )
	{
		Info.bEmissive = TRUE;
		EmissiveTexture = BestForRole( EmissiveTextures, STR_Emissive, BaseTexture );
	}
	if( Info.BlendMode != BLEND_Opaque )
	{
		Info.bAlphaFromBase = BaseTexture && OpacityTextures.ContainsItem(BaseTexture);
		UTexture2D* BaseTexture2D = Cast<UTexture2D>(BaseTexture);
		Info.bAlphaIsRed = Info.bAlphaFromBase && BaseTexture2D
			&& (BaseTexture2D->Format == PF_DXT1 || BaseTexture2D->Format == PF_G8 || BaseTexture2D->CompressionNoAlpha);
		if( !Info.bAlphaFromBase && OpacityTextures.Num() )
		{
			MaskTexture = OpacityTextures(0);
		}
	}
	if( !MaskTexture && !Info.bUnlit )
	{
		MaskTexture = BestForRole( SpecularTextures, STR_Specular, BaseTexture );
	}

	// No colour texture: the colour itself, where it is a vector parameter's value or a constant.
	if( !BaseTexture )
	{
		for( INT Index=0; Index<Colour.Num() && Info.ColorVector == INDEX_NONE && !Info.bConstantColor; Index++ )
		{
			UMaterialExpressionVectorParameter* Parameter = Cast<UMaterialExpressionVectorParameter>(Colour(Index));
			UMaterialExpressionConstant3Vector* Constant3 = Cast<UMaterialExpressionConstant3Vector>(Colour(Index));
			UMaterialExpressionConstant4Vector* Constant4 = Cast<UMaterialExpressionConstant4Vector>(Colour(Index));
			UMaterialExpressionConstant* Constant = Cast<UMaterialExpressionConstant>(Colour(Index));
			if( Parameter )
			{
				Info.ColorVector = Resource->FindUniformVectorParameter( Parameter->ParameterName, Parameter->DefaultValue );
				if( Info.ColorVector == INDEX_NONE )
				{
					// (a parameter the material works on further: its default, as the closest constant)
					Info.ConstantColor[0] = Parameter->DefaultValue.R; Info.ConstantColor[1] = Parameter->DefaultValue.G;
					Info.ConstantColor[2] = Parameter->DefaultValue.B; Info.ConstantColor[3] = Parameter->DefaultValue.A;
					Info.bConstantColor = TRUE;
				}
			}
			else if( Constant3 || Constant4 || Constant )
			{
				Info.ConstantColor[0] = Constant3 ? Constant3->R : Constant4 ? Constant4->R : Constant->R;
				Info.ConstantColor[1] = Constant3 ? Constant3->G : Constant4 ? Constant4->G : Constant->R;
				Info.ConstantColor[2] = Constant3 ? Constant3->B : Constant4 ? Constant4->B : Constant->R;
				Info.ConstantColor[3] = Constant4 ? Constant4->A : 1.0f;
				Info.bConstantColor = TRUE;
			}
		}
	}

	Info.bVertexColor = HasExpression<UMaterialExpressionVertexColor>(Colour);
	for( INT Index=0; Index<Colour.Num(); Index++ )
	{
		UMaterialExpressionTextureCoordinate* Coordinate = Cast<UMaterialExpressionTextureCoordinate>(Colour(Index));
		if( Colour(Index)->IsA(UMaterialExpressionPanner::StaticClass()) || Colour(Index)->IsA(UMaterialExpressionRotator::StaticClass()) )
		{
			Info.bBaseTransformed = TRUE;
		}
		else if( Coordinate && (Coordinate->UTiling != 1.0f || Coordinate->VTiling != 1.0f) )
		{
			Info.BaseTilingU = Coordinate->UTiling;
			Info.BaseTilingV = Coordinate->VTiling;
		}
	}
	Info.bReadsScene = Distortion.Num() > 0
		|| HasExpression<UMaterialExpressionSceneTexture>(Colour) || HasExpression<UMaterialExpressionDestColor>(Colour)
		|| HasExpression<UMaterialExpressionDestDepth>(Opacity) || HasExpression<UMaterialExpressionDepthBiasedAlpha>(Opacity)
		|| HasExpression<UMaterialExpressionDepthBiasedBlend>(Colour);

	// Which of the shader's 2D textures those are.
	TArray<UTexture*> All;
	TexturesOf( Diffuse, All ); TexturesOf( Emissive, All ); TexturesOf( Specular, All ); TexturesOf( Normal, All ); TexturesOf( Opacity, All );
	const TArray<TRefCountPtr<FMaterialUniformExpression> >& Uniforms = Resource->GetUniform2DTextureExpressions();
	for( INT Index=0; Index<Uniforms.Num(); Index++ )
	{
		UTexture* Texture = NULL;
		Uniforms(Index)->GetGameThreadTextureValue( Material, &Texture );
		if( !Texture )
		{
			continue;
		}
		if( Texture == BaseTexture && Info.BaseTexture == INDEX_NONE )				{ Info.BaseTexture = Index; }
		else if( Texture == NormalTexture && Info.NormalTexture == INDEX_NONE )		{ Info.NormalTexture = Index; }
		else if( Texture == MaskTexture && Info.MaskTexture == INDEX_NONE )			{ Info.MaskTexture = Index; }
		else if( Texture == EmissiveTexture && Info.EmissiveTexture == INDEX_NONE )	{ Info.EmissiveTexture = Index; }
	}
	Info.NumDroppedTextures = All.Num() - (BaseTexture ? 1 : 0) - (NormalTexture ? 1 : 0) - (MaskTexture ? 1 : 0) - (EmissiveTexture ? 1 : 0);

	// -simplelog: what each material became.
	static const UBOOL bLog = ParseParam(appCmdLine(),TEXT("simplelog"));
	if( bLog )
	{
		debugf(TEXT("Simple material %s: base %s (%i), colour %s, normal %s, mask %s (%i), emissive %s (%i); blend %i%s%s%s%s, tiling %g %g, %i textures dropped"),
			*Material->GetPathName(),
			BaseTexture ? *BaseTexture->GetName() : TEXT("-"),Info.BaseTexture,
			Info.ColorVector != INDEX_NONE ? *FString::Printf(TEXT("UniformVector_%i"),Info.ColorVector)
				: Info.bConstantColor ? *FString::Printf(TEXT("%g %g %g %g"),Info.ConstantColor[0],Info.ConstantColor[1],Info.ConstantColor[2],Info.ConstantColor[3]) : TEXT("-"),NormalTexture ? *NormalTexture->GetName() : TEXT("-"),
			MaskTexture ? *MaskTexture->GetName() : TEXT("-"),Info.MaskTexture,EmissiveTexture ? *EmissiveTexture->GetName() : TEXT("-"),Info.EmissiveTexture,
			Info.BlendMode,Info.bUnlit ? TEXT(" unlit") : TEXT(""),Info.bVertexColor ? TEXT(" vertexcolour") : TEXT(""),
			Info.bBaseTransformed ? TEXT(" moving") : TEXT(""),Info.bReadsScene ? TEXT(" scene") : TEXT(""),
			Info.BaseTilingU,Info.BaseTilingV,Info.NumDroppedTextures);
	}
}

const FSimpleMaterialInfo* GetSimpleMaterialInfo( const FMaterial* Material )
{
	// One description per material resource, kept for as long as the resource's address is that resource: the
	// material's Id says when another material took the address.
	struct FEntry
	{
		FGuid				Id;
		UBOOL				bValid;
		FSimpleMaterialInfo	Info;
	};
	// (each entry is its own allocation: a renderer keeps the address of a description)
	static TMap<const FMaterial*,FEntry*> Entries;
	if( !Material )
	{
		return NULL;
	}
	FEntry* Entry = Entries.FindRef(Material);
	if( !Entry || Entry->Id != Material->GetId() )
	{
		// (a description that is replaced is not freed: a renderer may still hold it for the draws of this frame)
		Entry = new FEntry;
		Entry->Id = Material->GetId();
		UMaterial* Source = Material->GetSimpleSourceMaterial();
		Entry->bValid = Source != NULL;
		if( Source )
		{
			BuildSimpleMaterialInfo( Material, Source, Entry->Info );
		}
		else
		{
			// (a terrain's material is made of its layers' materials, not of one material's expressions)
			appMemzero( &Entry->Info, sizeof(Entry->Info) );
			Entry->Info.BaseTexture = Entry->Info.NormalTexture = Entry->Info.MaskTexture = Entry->Info.EmissiveTexture = INDEX_NONE;
			Entry->Info.ColorVector = INDEX_NONE;
			Entry->Info.BaseTilingU = Entry->Info.BaseTilingV = 1.0f;
			Entry->bValid = Material->DescribeSimpleTerrain( Entry->Info );
			static const UBOOL bLog = ParseParam(appCmdLine(),TEXT("simplelog"));
			if( bLog && Material->IsTerrainMaterial() )
			{
				// -simplelog: what a terrain's material became.
				const FSimpleMaterialInfo& Info = Entry->Info;
				debugf(TEXT("Simple material %s: a terrain's, %i layers of %i 2D textures"),*Material->GetFriendlyName(),Info.NumTerrainLayers,Material->GetUniform2DTextureExpressions().Num());
				for( INT LayerIndex=0; LayerIndex<Info.NumTerrainLayers; LayerIndex++ )
				{
					debugf(TEXT("  layer %i: base %i, weight map %i channel %i, plane %i, mapping %g %g / %g %g"),LayerIndex,Info.TerrainLayers[LayerIndex].BaseTexture,
						Info.TerrainLayers[LayerIndex].WeightTexture,Info.TerrainLayers[LayerIndex].WeightChannel,Info.TerrainLayers[LayerIndex].Plane,
						Info.TerrainLayers[LayerIndex].MapU[0],Info.TerrainLayers[LayerIndex].MapU[1],Info.TerrainLayers[LayerIndex].MapV[0],Info.TerrainLayers[LayerIndex].MapV[1]);
				}
			}
		}
		Entries.Set( Material, Entry );
	}
	return Entry->bValid ? &Entry->Info : NULL;
}
