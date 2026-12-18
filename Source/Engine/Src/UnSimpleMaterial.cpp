/*=============================================================================
	UnSimpleMaterial.cpp: a material's inputs for the simple shader tier, from its expressions.

	Four layers, as SimpleMaterial.h says: a walk that follows the material as it compiled (the static switches of
	its permutation, the channels its inputs take, which subtrees the compiler made uniform), a reducer with one
	rule per expression class that turns an input into a small term, classifiers that veto what a texture may be
	shown as, and an ordered table of named rules that says what the programs draw. tools/dev/simplerules.py is the
	same on packages.
=============================================================================*/

#include "EnginePrivate.h"
#include "EngineMaterialClasses.h"
#include "SimpleMaterial.h"

void (*GRHISimpleMaterialHook)( const FSimpleMaterialInfo* Info, DWORD PassFlags, FPixelShaderRHIParamRef PixelShader ) = NULL;
void (*GRHISimpleLightHook)( UBOOL bLightEnvironment, const FVector& Direction, const FLinearColor& Color ) = NULL;

INT GSimpleMaterialCounters[SMC_Count];
FVector GSimpleSceneGrade[4];
QWORD GSimpleSceneGradeFrame = 0;
UBOOL GSimplePostGradeDraw = FALSE;

/*-----------------------------------------------------------------------------
	What a texture holds: one of its smallest levels, seen as it is made.
-----------------------------------------------------------------------------*/

struct FSimpleTextureContent
{
	FLOAT	Mean[3];
	/** The colour's mean as the material's arithmetic sees it: an sRGB texture's decoded. */
	FLOAT	LinearMean[3];
	FLOAT	AlphaMean;
	/** Nearly every texel is a unit vector around (0.5, 0.5, 1): a normal map, whatever its settings say. */
	UBOOL	bNormalLike;
};

static TMap<const UTexture2D*,FSimpleTextureContent> GSimpleTextureContents;

/** A DXT block's four colours (0-1). */
static void DecodeDxtColours( const BYTE* Block, FLOAT Colours[4][3], UBOOL bFourColours )
{
	const WORD C0 = Block[0] | (Block[1] << 8), C1 = Block[2] | (Block[3] << 8);
	const WORD Ends[2] = { C0, C1 };
	for( INT Index=0; Index<2; Index++ )
	{
		Colours[Index][0] = ((Ends[Index] >> 11) & 31) / 31.0f;
		Colours[Index][1] = ((Ends[Index] >> 5) & 63) / 63.0f;
		Colours[Index][2] = (Ends[Index] & 31) / 31.0f;
	}
	for( INT Channel=0; Channel<3; Channel++ )
	{
		if( C0 > C1 || bFourColours )
		{
			Colours[2][Channel] = (2.0f * Colours[0][Channel] + Colours[1][Channel]) / 3.0f;
			Colours[3][Channel] = (Colours[0][Channel] + 2.0f * Colours[1][Channel]) / 3.0f;
		}
		else
		{
			Colours[2][Channel] = (Colours[0][Channel] + Colours[1][Channel]) / 2.0f;
			Colours[3][Channel] = 0.0f;
		}
	}
}

void NoteSimpleTextureContent( const UTexture2D* Texture, INT MipIndex, const void* Data )
{
	if( !Texture || !Data || MipIndex < 0 || MipIndex >= Texture->Mips.Num() )
	{
		return;
	}
	const INT SizeX = Texture->Mips(MipIndex).SizeX, SizeY = Texture->Mips(MipIndex).SizeY;
	const BYTE* Bytes = (const BYTE*)Data;
	DOUBLE Sum[3] = { 0, 0, 0 }, LinearSum[3] = { 0, 0, 0 }, AlphaSum = 0;
	const UBOOL bSRGB = Texture->SRGB;
	INT Count = 0, UnitCount = 0;
	const UBOOL bDxt = Texture->Format == PF_DXT1 || Texture->Format == PF_DXT3 || Texture->Format == PF_DXT5;
	if( bDxt )
	{
		const INT BlockBytes = Texture->Format == PF_DXT1 ? 8 : 16;
		const INT BlocksX = Max(1,(SizeX + 3) / 4), BlocksY = Max(1,(SizeY + 3) / 4);
		for( INT Block=0; Block<BlocksX * BlocksY; Block++ )
		{
			const BYTE* At = Bytes + Block * BlockBytes + (BlockBytes - 8);
			FLOAT Colours[4][3];
			DecodeDxtColours( At, Colours, Texture->Format != PF_DXT1 );
			const DWORD Indices = At[4] | (At[5] << 8) | (At[6] << 16) | (At[7] << 24);
			// (the alpha block: DXT3's four bits a texel, DXT5's two ends and three-bit indices; DXT1's taken as opaque)
			const BYTE* A = Bytes + Block * BlockBytes;
			FLOAT Ends[8] = { 0 };
			if( Texture->Format == PF_DXT5 )
			{
				Ends[0] = A[0] / 255.0f; Ends[1] = A[1] / 255.0f;
				for( INT Step=1; Step<7; Step++ ) { Ends[1 + Step] = A[0] > A[1] ? ((7 - Step) * Ends[0] + Step * Ends[1]) / 7.0f : Step < 5 ? ((5 - Step) * Ends[0] + Step * Ends[1]) / 5.0f : Step == 5 ? 0.0f : 1.0f; }
			}
			QWORD AlphaBits = 0;
			for( INT Byte=0; Byte<6; Byte++ ) { AlphaBits |= (QWORD)A[2 + Byte] << (8 * Byte); }
			for( INT Texel=0; Texel<16; Texel++ )
			{
				const FLOAT* C = Colours[(Indices >> (Texel * 2)) & 3];
				Sum[0] += C[0]; Sum[1] += C[1]; Sum[2] += C[2];
				for( INT Channel=0; Channel<3; Channel++ ) { LinearSum[Channel] += bSRGB ? appPow(C[Channel],2.2f) : C[Channel]; }
				AlphaSum += Texture->Format == PF_DXT5 ? Ends[(AlphaBits >> (Texel * 3)) & 7] : Texture->Format == PF_DXT3 ? ((A[Texel / 2] >> ((Texel & 1) * 4)) & 15) / 15.0f : 1.0f;
				const FLOAT X = C[0] * 2 - 1, Y = C[1] * 2 - 1, Z = C[2] * 2 - 1;
				UnitCount += Abs(appSqrt(X * X + Y * Y + Z * Z) - 1.0f) < 0.2f ? 1 : 0;
				Count++;
			}
		}
	}
	else if( Texture->Format == PF_A8R8G8B8 || Texture->Format == PF_G8 )
	{
		const INT TexelBytes = Texture->Format == PF_G8 ? 1 : 4;
		for( INT Texel=0; Texel<SizeX * SizeY; Texel++ )
		{
			const BYTE* T = Bytes + Texel * TexelBytes;
			// (A8R8G8B8 is stored blue first)
			const FLOAT C[3] = { T[TexelBytes == 4 ? 2 : 0] / 255.0f, T[TexelBytes == 4 ? 1 : 0] / 255.0f, T[0] / 255.0f };
			Sum[0] += C[0]; Sum[1] += C[1]; Sum[2] += C[2];
			for( INT Channel=0; Channel<3; Channel++ ) { LinearSum[Channel] += bSRGB ? appPow(C[Channel],2.2f) : C[Channel]; }
			AlphaSum += TexelBytes == 4 ? T[3] / 255.0f : 1.0f;
			const FLOAT X = C[0] * 2 - 1, Y = C[1] * 2 - 1, Z = C[2] * 2 - 1;
			UnitCount += Abs(appSqrt(X * X + Y * Y + Z * Z) - 1.0f) < 0.2f ? 1 : 0;
			Count++;
		}
	}
	if( Count == 0 )
	{
		return;
	}
	FSimpleTextureContent Content;
	for( INT Channel=0; Channel<3; Channel++ )
	{
		Content.Mean[Channel] = (FLOAT)(Sum[Channel] / Count);
		Content.LinearMean[Channel] = (FLOAT)(LinearSum[Channel] / Count);
	}
	Content.AlphaMean = (FLOAT)(AlphaSum / Count);
	Content.bNormalLike = UnitCount >= Count * 9 / 10 && Content.Mean[2] > 0.75f
		&& Abs(Content.Mean[0] - 0.5f) < 0.15f && Abs(Content.Mean[1] - 0.5f) < 0.15f;
	GSimpleTextureContents.Set( Texture, Content );
}

/*-----------------------------------------------------------------------------
	Terms: what an input reduces to.
-----------------------------------------------------------------------------*/

/** What a term is the colour of, which weighs what counts as its colour. */
enum ESimpleRole { SRO_Diffuse, SRO_Emissive, SRO_Alpha, SRO_Normal, SRO_Distortion, SRO_Glow, SRO_Opacity, SRO_Count };	// SRO_Glow: a lit material's emissive; SRO_Alpha: a blend's factor, SRO_Opacity: the opacity

/** A uniform subtree the compiler made a register of, and the component the term takes of it. */
struct FLive
{
	UMaterialExpression* Expression;
	BYTE		Channel;
};

/** A texture as a term samples it. */
struct FTexRead
{
	UMaterialExpressionTextureSample* Sample;	// NULL: none
	UTexture*	Texture;						// the sample's texture (a parameter's default)
	UTexture*	Value;							// the texture its means are taken of: the instance's for a parameter it sets, else Texture
	FName		Parameter;						// NAME_None: a texture of its own
	BYTE		Channel;						// SCH_Rgb or one channel
	UBOOL		bOneMinus;
	FLOAT		Offset;							// added to the read (after one minus)
	FLOAT		TilingU, TilingV;
	UBOOL		bMoving;
	BYTE		CoordinateIndex;				// 0 or 1; other sets are taken as the first, moving
	UBOOL		bTangentReflection;				// a cube read by the reflection vector as the material computes it (tangent space)
	// The offsets of sums on the way to the coordinates (times the tiling outside them): constants, plus a product of
	// ShiftScale and live values; bShiftPartial: a part the programs cannot evaluate (a texture's read, the geometry, the
	// time, a set past the second). ShiftMover: the first live value met in them (a parameter, a mesh emitter's colour);
	// bShiftAnimated: they move by themselves too (the time, a panner or a rotator: a sway, not a reveal).
	FLOAT		Shift[2];
	FLOAT		ShiftScale[2];
	FLive		ShiftLive[2];
	INT			NumShiftLive;
	UBOOL		bShiftPartial;
	UMaterialExpression* ShiftMover;
	UBOOL		bShiftAnimated;
};

/** A texture's mean colour as seen when it was made (a cube's: its faces'); FALSE when it was not seen. */
static UBOOL TextureMean( UTexture* Texture, FLOAT Out[3] )
{
	UTextureCube* Cube = Cast<UTextureCube>(Texture);
	UTexture2D* Faces[6] = { Cast<UTexture2D>(Texture), NULL, NULL, NULL, NULL, NULL };
	if( Cube )
	{
		for( INT Face=0; Face<6; Face++ ) { Faces[Face] = Cube->GetFace(Face); }
	}
	INT Count = 0;
	Out[0] = Out[1] = Out[2] = 0.0f;
	for( INT Face=0; Face<6; Face++ )
	{
		const FSimpleTextureContent* Content = Faces[Face] ? GSimpleTextureContents.Find(Faces[Face]) : NULL;
		if( Content && !Content->bNormalLike )
		{
			for( INT C=0; C<3; C++ ) { Out[C] += Content->Mean[C]; }
			Count++;
		}
	}
	for( INT C=0; C<3 && Count; C++ ) { Out[C] /= Count; }
	return Count > 0;
}

/** A cube's face's mean colour as seen when it was made (Face as UTextureCube::GetFace); FALSE when it was not seen. */
static UBOOL CubeFaceMean( UTexture* Texture, INT Face, FLOAT Out[3] )
{
	UTextureCube* Cube = Cast<UTextureCube>(Texture);
	UTexture2D* FaceTexture = Cube ? Cube->GetFace(Face) : NULL;
	const FSimpleTextureContent* Content = FaceTexture ? GSimpleTextureContents.Find(FaceTexture) : NULL;
	if( !Content || Content->bNormalLike )
	{
		return FALSE;
	}
	for( INT C=0; C<3; C++ ) { Out[C] = Content->Mean[C]; }
	return TRUE;
}

/** A 2D texture's mean alpha as seen when it was made; FALSE when it was not seen. */
static UBOOL TextureAlphaMean( UTexture* Texture, FLOAT& Out )
{
	UTexture2D* Texture2D = Cast<UTexture2D>(Texture);
	const FSimpleTextureContent* Content = Texture2D ? GSimpleTextureContents.Find(Texture2D) : NULL;
	if( !Content || Content->bNormalLike )
	{
		return FALSE;
	}
	Out = Content->AlphaMean;
	return TRUE;
}

enum { MAX_LIVE = 4 };
enum ESimpleFactorKind { SFK_Uniform, SFK_Texture, SFK_Vertex, SFK_Computed };

/**
 * texture x constant x live uniforms [x vertex colour] [x a channel of another texture], a blend of two terms by a
 * factor (children in the reducer's pool), or a flat colour; flags for what the programs cannot draw.
 */
struct FTerm
{
	UBOOL		bNone;
	FTexRead	Tex, Mask, Cube;
	FLOAT		Const[4];
	FLive		Live[MAX_LIVE];
	INT			NumLive;
	INT			VertexColor;					// -1: none; SCH_Rgb or one channel
	UBOOL		bZero, bScene, bDepthFade, bFresnel, bGeometry, bUnknown;
	/** Times something that changes with the view's direction (a camera or reflection vector, a rim): fainter than it reads. */
	UBOOL		bViewDependent;
	/** Times a texture it does not draw: its constants make up for that texture's darkness. */
	UBOOL		bTimesDropped;
	/** The scene raised to a power: a factor read from the scene itself. */
	UBOOL		bScenePowered;
	/** Plus the scene itself: a term that reads the scene, plus the scene (the scene times one more than its factor). */
	UBOOL		bPlusScene;
	INT			BlendA, BlendB, BlendFactor;	// INDEX_NONE: not a blend
	BYTE		FactorKind;
	FString		Dropped;

	FTerm()
	{
		bNone = FALSE;
		appMemzero( &Tex, sizeof(Tex) ); appMemzero( &Mask, sizeof(Mask) ); appMemzero( &Cube, sizeof(Cube) );
		Const[0] = Const[1] = Const[2] = Const[3] = 1.0f;
		NumLive = 0;
		VertexColor = -1;
		bZero = bScene = bDepthFade = bFresnel = bGeometry = bUnknown = bViewDependent = bTimesDropped = bScenePowered = bPlusScene = FALSE;
		BlendA = BlendB = BlendFactor = INDEX_NONE;
		FactorKind = SFK_Computed;
	}
	UBOOL IsBlend() const { return BlendA != INDEX_NONE; }
	UBOOL HasTex() const { return Tex.Sample != NULL; }
	/** No texture, blend, vertex colour, scene or geometry: constants and live values only. */
	UBOOL IsFlat() const { return !Tex.Sample && !IsBlend() && !bScene && !bGeometry && VertexColor < 0; }
	/** A colour without a texture the programs can draw: constants, live values, the vertex colour. */
	UBOOL IsPlain() const { return !Tex.Sample && !IsBlend() && !Cube.Sample && !bUnknown && !bFresnel && !bGeometry; }
	void Drop( const FString& What ) { Dropped += Dropped.Len() ? FString(TEXT(", ")) + What : What; }
};

static FTerm NoTerm() { FTerm T; T.bNone = TRUE; return T; }
static FTerm ZeroTerm() { FTerm T; T.bZero = TRUE; T.Const[0] = T.Const[1] = T.Const[2] = T.Const[3] = 0.0f; return T; }
static FTerm UnknownTerm() { FTerm T; T.bUnknown = TRUE; T.Const[0] = T.Const[1] = T.Const[2] = T.Const[3] = 0.5f; return T; }

/** A key a texture is used under: a parameter's name, or the texture of a sample of its own. */
struct FTextureUse
{
	FName		Parameter;
	UTexture*	Texture;
	UTexture*	Value;							// as FTexRead::Value
	DWORD		Uses;
};
enum { STU_Rgb = 1, STU_Channel = 2, STU_Normal = 4 };

class FSimpleReducer
{
public:
	/** NULL when the description is made of a material alone (a terrain layer's base texture). */
	const FMaterial*		Resource;
	UMaterial*				Material;
	TArray<FTerm>			Pool;
	TArray<FTextureUse>		TextureUses;
	TMap<UMaterialExpression*,BYTE> UniformKinds;
	FString					Unreduced;
	INT						NumVetoedNormal, NumVetoedMask;

	FSimpleReducer( const FMaterial* InResource, UMaterial* InMaterial ) :
		Resource( InResource ), Material( InMaterial ), NumVetoedNormal( 0 ), NumVetoedMask( 0 )
	{
	}

	/** The texture an instance's own values set for a parameter, NULL when they set none. */
	template<class TValues> static UTexture* SetTexture( const TValues& Values, FName ParameterName )
	{
		for( INT Index=0; Index<Values.Num(); Index++ )
		{
			if( Values(Index).ParameterName == ParameterName )
			{
				return Values(Index).ParameterValue;
			}
		}
		return NULL;
	}

	/**
	 * The texture a parameter has in this permutation: the one its instance sets, else the one the nearest instance it
	 * is made from sets, else the parameter's default.
	 */
	UTexture* ParameterTexture( FName ParameterName, UTexture* Default ) const
	{
		UMaterialInterface* Interface = (Resource && ParameterName != NAME_None) ? Resource->GetSimpleSourceInstance() : NULL;
		for( INT Depth=0; Depth<16 && Interface && Interface->IsA(UMaterialInstance::StaticClass()); Depth++ )
		{
			UTexture* Value = NULL;
			if( Interface->IsA(UMaterialInstanceConstant::StaticClass()) )
			{
				Value = SetTexture( ((UMaterialInstanceConstant*)Interface)->TextureParameterValues, ParameterName );
			}
			else if( Interface->IsA(UMaterialInstanceTimeVarying::StaticClass()) )
			{
				Value = SetTexture( ((UMaterialInstanceTimeVarying*)Interface)->TextureParameterValues, ParameterName );
			}
			if( Value )
			{
				return Value;
			}
			Interface = ((UMaterialInstance*)Interface)->Parent;
		}
		return Default;
	}

	INT Keep( const FTerm& Term )
	{
		const FTerm Copy = Term;
		return Pool.AddItem( Copy );
	}

	/*-------------------------------------------------------------------------
		The walk: the material as compiled.
	-------------------------------------------------------------------------*/

	/** A static switch's value in this permutation, by its name, else its default. */
	UBOOL SwitchValue( UMaterialExpressionStaticSwitchParameter* Switch ) const
	{
		const FMaterialShaderMap* ShaderMap = Resource ? Resource->GetShaderMap() : NULL;
		if( ShaderMap )
		{
			const TArray<FStaticSwitchParameter>& Switches = ShaderMap->GetMaterialId().StaticSwitchParameters;
			for( INT Index=0; Index<Switches.Num(); Index++ )
			{
				if( Switches(Index).ParameterName == Switch->ParameterName )
				{
					return Switches(Index).Value;
				}
			}
		}
		return Switch->DefaultValue;
	}

	/** A static component mask's channels in this permutation: R, G, B, A. */
	void MaskValue( UMaterialExpressionStaticComponentMaskParameter* Mask, UBOOL Out[4] ) const
	{
		Out[0] = Mask->DefaultR; Out[1] = Mask->DefaultG; Out[2] = Mask->DefaultB; Out[3] = Mask->DefaultA;
		const FMaterialShaderMap* ShaderMap = Resource ? Resource->GetShaderMap() : NULL;
		if( ShaderMap )
		{
			const TArray<FStaticComponentMaskParameter>& Masks = ShaderMap->GetMaterialId().StaticComponentMaskParameters;
			for( INT Index=0; Index<Masks.Num(); Index++ )
			{
				if( Masks(Index).ParameterName == Mask->ParameterName )
				{
					Out[0] = Masks(Index).R; Out[1] = Masks(Index).G; Out[2] = Masks(Index).B; Out[3] = Masks(Index).A;
				}
			}
		}
	}

	/** The channel an input's mask takes: -1 none (or several), else 0-3. */
	static INT InputChannel( const FExpressionInput& Input )
	{
		if( !Input.Mask )
		{
			return -1;
		}
		const INT Count = (Input.MaskR ? 1 : 0) + (Input.MaskG ? 1 : 0) + (Input.MaskB ? 1 : 0) + (Input.MaskA ? 1 : 0);
		if( Count != 1 )
		{
			return -1;
		}
		return Input.MaskR ? 0 : Input.MaskG ? 1 : Input.MaskB ? 2 : 3;
	}

	static INT MaskChannel( UBOOL R, UBOOL G, UBOOL B, UBOOL A )
	{
		const INT Count = (R ? 1 : 0) + (G ? 1 : 0) + (B ? 1 : 0) + (A ? 1 : 0);
		return Count != 1 ? -1 : R ? 0 : G ? 1 : B ? 2 : 3;
	}

	/** The expression a static switch compiles to in this permutation. */
	FExpressionInput* SwitchInput( UMaterialExpressionStaticSwitchParameter* Switch ) const
	{
		return SwitchValue(Switch) ? &Switch->A : &Switch->B;
	}

	/*-------------------------------------------------------------------------
		Uniform subtrees: what the compiler folds into UniformScalar_<n> and UniformVector_<n>.
	-------------------------------------------------------------------------*/

	enum { UK_None = 0, UK_Constant = 1, UK_Live = 2 };

	BYTE UniformKind( UMaterialExpression* Expression, INT Depth = 0 )
	{
		if( !Expression || Depth > 40 )
		{
			return UK_None;
		}
		const BYTE* Cached = UniformKinds.Find(Expression);
		if( Cached )
		{
			return *Cached;
		}
		BYTE Kind = UK_None;
		if( Expression->IsA(UMaterialExpressionScalarParameter::StaticClass()) || Expression->IsA(UMaterialExpressionVectorParameter::StaticClass())
		||	Expression->IsA(UMaterialExpressionTime::StaticClass()) || Expression->IsA(UMaterialExpressionMeshEmitterVertexColor::StaticClass()) )
		{
			Kind = UK_Live;
		}
		else if( Expression->IsA(UMaterialExpressionConstant::StaticClass()) || Expression->IsA(UMaterialExpressionConstant2Vector::StaticClass())
		||	Expression->IsA(UMaterialExpressionConstant3Vector::StaticClass()) || Expression->IsA(UMaterialExpressionConstant4Vector::StaticClass()) )
		{
			Kind = UK_Constant;
		}
		else if( Expression->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) )
		{
			const FExpressionInput* Input = SwitchInput((UMaterialExpressionStaticSwitchParameter*)Expression);
			Kind = Input->Mask ? UK_None : UniformKind( Input->Expression, Depth + 1 );
		}
		else if( Folds(Expression) )
		{
			UBOOL bAny = FALSE, bAll = TRUE, bLive = FALSE;
			TArray<FExpressionInput*> Inputs;
			InputsOf( Expression, Inputs );
			for( INT Index=0; Index<Inputs.Num(); Index++ )
			{
				if( !Inputs(Index)->Expression )
				{
					continue;
				}
				bAny = TRUE;
				const BYTE InputKind = Inputs(Index)->Mask ? UK_None : UniformKind( Inputs(Index)->Expression, Depth + 1 );
				bAll = bAll && InputKind != UK_None;
				bLive = bLive || InputKind == UK_Live;
			}
			Kind = (bAny && bAll) ? (bLive ? UK_Live : UK_Constant) : UK_None;
		}
		UniformKinds.Set( Expression, Kind );
		return Kind;
	}

	/** Classes whose compiled result is one uniform expression when every input is one (MaterialShared.cpp's translator). */
	static UBOOL Folds( UMaterialExpression* E )
	{
		return E->IsA(UMaterialExpressionAdd::StaticClass()) || E->IsA(UMaterialExpressionSubtract::StaticClass())
			|| E->IsA(UMaterialExpressionMultiply::StaticClass()) || E->IsA(UMaterialExpressionDivide::StaticClass())
			|| E->IsA(UMaterialExpressionDotProduct::StaticClass()) || E->IsA(UMaterialExpressionClamp::StaticClass())
			|| E->IsA(UMaterialExpressionConstantClamp::StaticClass()) || E->IsA(UMaterialExpressionFloor::StaticClass())
			|| E->IsA(UMaterialExpressionCeil::StaticClass()) || E->IsA(UMaterialExpressionFrac::StaticClass())
			|| E->IsA(UMaterialExpressionAbs::StaticClass()) || E->IsA(UMaterialExpressionSine::StaticClass())
			|| E->IsA(UMaterialExpressionCosine::StaticClass()) || E->IsA(UMaterialExpressionSquareRoot::StaticClass())
			|| E->IsA(UMaterialExpressionAppendVector::StaticClass()) || E->IsA(UMaterialExpressionOneMinus::StaticClass());
	}

	/** Every expression input of an expression, in declaration order. */
	static void InputsOf( UMaterialExpression* Expression, TArray<FExpressionInput*>& Out )
	{
		static const FName NAME_ExpressionInputStruct(TEXT("ExpressionInput"));
		for( TFieldIterator<UStructProperty> It(Expression->GetClass()); It; ++It )
		{
			if( It->Struct && It->Struct->GetFName() == NAME_ExpressionInputStruct )
			{
				for( INT Index=0; Index<It->ArrayDim; Index++ )
				{
					Out.AddItem( (FExpressionInput*)((BYTE*)Expression + It->Offset + Index * It->ElementSize) );
				}
			}
		}
	}

	/** A stand-in value per parameter, the same for the engine's evaluation and for ours: it tells registers apart. */
	static FLinearColor Fingerprint( const FName& Name )
	{
		DWORD Hash = (DWORD)Name.GetIndex() * 2654435761u + (DWORD)Name.GetNumber() * 40503u + 17u;
		FLOAT Value[4];
		for( INT Component=0; Component<4; Component++ )
		{
			Hash = Hash * 1664525u + 1013904223u;
			Value[Component] = 0.25f + ((Hash >> 12) & 1023) / 1023.0f * 1.5f;
		}
		return FLinearColor( Value[0], Value[1], Value[2], Value[3] );
	}
	enum { FINGERPRINT_TIME_TENTHS = 13 };

	/** How many components a uniform subtree has (the compiler's type). */
	INT Width( UMaterialExpression* E, INT Depth = 0 )
	{
		if( !E || Depth > 40 )											{ return 1; }
		if( E->IsA(UMaterialExpressionConstant2Vector::StaticClass()) )	{ return 2; }
		if( E->IsA(UMaterialExpressionConstant3Vector::StaticClass()) )	{ return 3; }
		if( E->IsA(UMaterialExpressionConstant4Vector::StaticClass()) || E->IsA(UMaterialExpressionVectorParameter::StaticClass() ) || E->IsA(UMaterialExpressionMeshEmitterVertexColor::StaticClass()) ) { return 4; }
		if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) ) { return Width( SwitchInput((UMaterialExpressionStaticSwitchParameter*)E)->Expression, Depth + 1 ); }
		if( E->IsA(UMaterialExpressionDotProduct::StaticClass()) || E->IsA(UMaterialExpressionSine::StaticClass())
		||	E->IsA(UMaterialExpressionCosine::StaticClass()) || E->IsA(UMaterialExpressionSquareRoot::StaticClass()) ) { return 1; }
		if( E->IsA(UMaterialExpressionAppendVector::StaticClass()) )
		{
			UMaterialExpressionAppendVector* Append = (UMaterialExpressionAppendVector*)E;
			return Min( 4, Width(Append->A.Expression,Depth + 1) + Width(Append->B.Expression,Depth + 1) );
		}
		if( Folds(E) )
		{
			TArray<FExpressionInput*> Inputs;
			InputsOf( E, Inputs );
			INT Result = 1;
			for( INT Index=0; Index<Inputs.Num(); Index++ )
			{
				if( Inputs(Index)->Expression )
				{
					Result = Max( Result, Width(Inputs(Index)->Expression,Depth + 1) );
				}
			}
			return Result;
		}
		return 1;
	}

	/**
	 * A uniform subtree's value: bEngine, as the engine evaluates it (a scalar in the first component, parameters
	 * as fingerprints); else as the compiled code does with the parameters' defaults (a scalar in all four).
	 */
	void Evaluate( UMaterialExpression* E, UBOOL bEngine, FLOAT Out[4], INT Depth = 0 )
	{
		Out[0] = Out[1] = Out[2] = 0.0f; Out[3] = bEngine ? 1.0f : 0.0f;
		if( !E || Depth > 40 )
		{
			return;
		}
		#define SPLAT(X) { const FLOAT V = (X); Out[0] = V; Out[1] = Out[2] = bEngine ? 0.0f : V; Out[3] = bEngine ? 1.0f : V; }
		if( E->IsA(UMaterialExpressionConstant::StaticClass()) )
		{
			const FLOAT V = ((UMaterialExpressionConstant*)E)->R;
			Out[0] = V; Out[1] = Out[2] = Out[3] = bEngine ? 0.0f : V;
		}
		else if( E->IsA(UMaterialExpressionConstant2Vector::StaticClass()) )	{ Out[0] = ((UMaterialExpressionConstant2Vector*)E)->R; Out[1] = ((UMaterialExpressionConstant2Vector*)E)->G; Out[3] = 0.0f; }
		else if( E->IsA(UMaterialExpressionConstant3Vector::StaticClass()) )	{ UMaterialExpressionConstant3Vector* C = (UMaterialExpressionConstant3Vector*)E; Out[0] = C->R; Out[1] = C->G; Out[2] = C->B; Out[3] = 0.0f; }
		else if( E->IsA(UMaterialExpressionConstant4Vector::StaticClass()) )	{ UMaterialExpressionConstant4Vector* C = (UMaterialExpressionConstant4Vector*)E; Out[0] = C->R; Out[1] = C->G; Out[2] = C->B; Out[3] = C->A; }
		else if( E->IsA(UMaterialExpressionScalarParameter::StaticClass()) )
		{
			UMaterialExpressionScalarParameter* P = (UMaterialExpressionScalarParameter*)E;
			const FLOAT V = bEngine ? Fingerprint(P->ParameterName).R : P->DefaultValue;
			Out[0] = V; Out[1] = Out[2] = Out[3] = bEngine ? 0.0f : V;
		}
		else if( E->IsA(UMaterialExpressionVectorParameter::StaticClass()) )
		{
			UMaterialExpressionVectorParameter* P = (UMaterialExpressionVectorParameter*)E;
			const FLinearColor V = bEngine ? Fingerprint(P->ParameterName) : P->DefaultValue;
			Out[0] = V.R; Out[1] = V.G; Out[2] = V.B; Out[3] = V.A;
		}
		else if( E->IsA(UMaterialExpressionMeshEmitterVertexColor::StaticClass()) )
		{
			// (a vector parameter the mesh emitter sets per particle, white by default)
			const FLinearColor V = bEngine ? Fingerprint(FName(TEXT("MeshEmitterVertexColor"))) : FLinearColor::White;
			Out[0] = V.R; Out[1] = V.G; Out[2] = V.B; Out[3] = V.A;
		}
		else if( E->IsA(UMaterialExpressionTime::StaticClass()) )
		{
			// (the defaults take the time as 0)
			SPLAT( bEngine ? FINGERPRINT_TIME_TENTHS / 10.0f : 0.0f );
		}
		else if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) )
		{
			Evaluate( SwitchInput((UMaterialExpressionStaticSwitchParameter*)E)->Expression, bEngine, Out, Depth + 1 );
		}
		else if( E->IsA(UMaterialExpressionOneMinus::StaticClass()) )
		{
			FLOAT X[4];
			Evaluate( ((UMaterialExpressionOneMinus*)E)->Input.Expression, bEngine, X, Depth + 1 );
			// (the compiler makes it 1 - X, and the engine's 1 is (1,0,0,0))
			Out[0] = 1.0f - X[0];
			for( INT C=1; C<4; C++ ) { Out[C] = (bEngine ? 0.0f : 1.0f) - X[C]; }
		}
		else if( E->IsA(UMaterialExpressionAdd::StaticClass()) || E->IsA(UMaterialExpressionSubtract::StaticClass())
		||	E->IsA(UMaterialExpressionMultiply::StaticClass()) || E->IsA(UMaterialExpressionDivide::StaticClass())
		||	E->IsA(UMaterialExpressionDotProduct::StaticClass()) )
		{
			TArray<FExpressionInput*> Inputs;
			InputsOf( E, Inputs );
			FLOAT A[4], B[4];
			Evaluate( Inputs.Num() > 0 ? Inputs(0)->Expression : NULL, bEngine, A, Depth + 1 );
			Evaluate( Inputs.Num() > 1 ? Inputs(1)->Expression : NULL, bEngine, B, Depth + 1 );
			if( E->IsA(UMaterialExpressionDotProduct::StaticClass()) )
			{
				const FLOAT D = bEngine ? A[0] * B[0] + A[1] * B[1] + A[2] * B[2] + A[3] * B[3] : A[0] * B[0] + A[1] * B[1] + A[2] * B[2];
				Out[0] = Out[1] = Out[2] = Out[3] = D;
			}
			for( INT C=0; C<4 && !E->IsA(UMaterialExpressionDotProduct::StaticClass()); C++ )
			{
				if( E->IsA(UMaterialExpressionAdd::StaticClass()) )				{ Out[C] = A[C] + B[C]; }
				else if( E->IsA(UMaterialExpressionSubtract::StaticClass()) )	{ Out[C] = A[C] - B[C]; }
				else if( E->IsA(UMaterialExpressionMultiply::StaticClass()) )	{ Out[C] = A[C] * B[C]; }
				else															{ Out[C] = A[C] / (Abs(B[C]) < DELTA ? (B[C] < 0.0f ? -DELTA : DELTA) : B[C]); }
			}
		}
		else if( E->IsA(UMaterialExpressionClamp::StaticClass()) || E->IsA(UMaterialExpressionConstantClamp::StaticClass()) )
		{
			FLOAT X[4], Lo[4], Hi[4];
			if( E->IsA(UMaterialExpressionClamp::StaticClass()) )
			{
				UMaterialExpressionClamp* C = (UMaterialExpressionClamp*)E;
				Evaluate( C->Input.Expression, bEngine, X, Depth + 1 );
				Evaluate( C->Min.Expression, bEngine, Lo, Depth + 1 );
				Evaluate( C->Max.Expression, bEngine, Hi, Depth + 1 );
			}
			else
			{
				UMaterialExpressionConstantClamp* C = (UMaterialExpressionConstantClamp*)E;
				Evaluate( C->Input.Expression, bEngine, X, Depth + 1 );
				Lo[0] = C->Min; Hi[0] = C->Max;
				for( INT Component=1; Component<4; Component++ ) { Lo[Component] = bEngine ? 0.0f : C->Min; Hi[Component] = bEngine ? 0.0f : C->Max; }
			}
			for( INT C=0; C<4; C++ ) { Out[C] = Clamp( X[C], Lo[C], Hi[C] ); }
		}
		else if( E->IsA(UMaterialExpressionFloor::StaticClass()) || E->IsA(UMaterialExpressionCeil::StaticClass())
		||	E->IsA(UMaterialExpressionFrac::StaticClass()) || E->IsA(UMaterialExpressionAbs::StaticClass()) )
		{
			TArray<FExpressionInput*> Inputs;
			InputsOf( E, Inputs );
			FLOAT X[4];
			Evaluate( Inputs.Num() ? Inputs(0)->Expression : NULL, bEngine, X, Depth + 1 );
			for( INT C=0; C<4; C++ )
			{
				Out[C] = E->IsA(UMaterialExpressionFloor::StaticClass()) ? appFloor(X[C]) : E->IsA(UMaterialExpressionCeil::StaticClass()) ? appCeil(X[C])
					: E->IsA(UMaterialExpressionFrac::StaticClass()) ? X[C] - appFloor(X[C]) : Abs(X[C]);
			}
		}
		else if( E->IsA(UMaterialExpressionSine::StaticClass()) || E->IsA(UMaterialExpressionCosine::StaticClass()) || E->IsA(UMaterialExpressionSquareRoot::StaticClass()) )
		{
			TArray<FExpressionInput*> Inputs;
			InputsOf( E, Inputs );
			FLOAT X[4];
			Evaluate( Inputs.Num() ? Inputs(0)->Expression : NULL, bEngine, X, Depth + 1 );
			FLOAT V = X[0];
			if( E->IsA(UMaterialExpressionSine::StaticClass()) )
			{
				const FLOAT Period = ((UMaterialExpressionSine*)E)->Period;
				V = appSin( Period > 0.0f ? V * 2.0f * (FLOAT)PI / Period : V );
			}
			else if( E->IsA(UMaterialExpressionCosine::StaticClass()) )
			{
				const FLOAT Period = ((UMaterialExpressionCosine*)E)->Period;
				V = appCos( Period > 0.0f ? V * 2.0f * (FLOAT)PI / Period : V );
			}
			else
			{
				V = appSqrt( Max(V,0.0f) );
			}
			SPLAT( V );
		}
		else if( E->IsA(UMaterialExpressionAppendVector::StaticClass()) )
		{
			UMaterialExpressionAppendVector* Append = (UMaterialExpressionAppendVector*)E;
			FLOAT A[4], B[4];
			Evaluate( Append->A.Expression, bEngine, A, Depth + 1 );
			Evaluate( Append->B.Expression, bEngine, B, Depth + 1 );
			const INT NumA = Width( Append->A.Expression );
			for( INT C=0; C<4; C++ )
			{
				Out[C] = C < NumA ? A[C] : (C - NumA < 4 ? B[C - NumA] : 0.0f);
			}
		}
		#undef SPLAT
	}

	/** The register a live subtree is in: the pixel shader's UniformVector_<n> (bVector) or UniformScalar_<n>, by its fingerprint. */
	INT FindRegister( UMaterialExpression* E, UBOOL& bOutVector )
	{
		if( !Resource )
		{
			return INDEX_NONE;
		}
		FLOAT Ours[4];
		Evaluate( E, TRUE, Ours );
		const INT NumComponents = Clamp( Width(E), 1, 3 );
		class FFingerprintProxy : public FMaterialRenderProxy
		{
		public:
			const FMaterial* Material;
			virtual const FMaterial* GetMaterial() const { return Material; }
			virtual UBOOL GetVectorValue( const FName& Name, FLinearColor* OutValue, const FMaterialRenderContext& Context ) const { *OutValue = Fingerprint(Name); return TRUE; }
			virtual UBOOL GetScalarValue( const FName& Name, FLOAT* OutValue, const FMaterialRenderContext& Context ) const { *OutValue = Fingerprint(Name).R; return TRUE; }
			virtual UBOOL GetTextureValue( const FName& Name, const FTexture** OutValue ) const { return FALSE; }
		} Proxy;
		Proxy.Material = Resource;
		const FMaterialRenderContext Context( &Proxy, FINGERPRINT_TIME_TENTHS / 10.0f, FINGERPRINT_TIME_TENTHS / 10.0f, NULL );
		for( INT Pass=0; Pass<2; Pass++ )
		{
			// (a scalar is looked for among the scalars first, a vector among the vectors)
			const UBOOL bVector = (Pass == 0) == (NumComponents > 1);
			const TArray<TRefCountPtr<FMaterialUniformExpression> >& Expressions = bVector ? Resource->GetUniformVectorExpressions() : Resource->GetUniformScalarExpressions();
			const INT Compared = bVector ? NumComponents : 1;
			for( INT Index=0; Index<Expressions.Num(); Index++ )
			{
				FLinearColor Value( 0.0f, 0.0f, 0.0f, 0.0f );
				Expressions(Index)->GetNumberValue( Context, Value );
				const FLOAT Theirs[4] = { Value.R, Value.G, Value.B, Value.A };
				UBOOL bSame = TRUE;
				for( INT C=0; C<Compared && bSame; C++ )
				{
					bSame = Abs(Theirs[C] - Ours[C]) <= 1e-4f * Max(1.0f,Abs(Ours[C]));
				}
				if( bSame )
				{
					bOutVector = bVector;
					return Index;
				}
			}
		}
		return INDEX_NONE;
	}

	/*-------------------------------------------------------------------------
		The reducer: one rule per expression class.
	-------------------------------------------------------------------------*/

	FTerm Reduce( const FExpressionInput& Input, INT Role, INT Depth = 0 )
	{
		return ReduceMasked( Input.Expression, InputChannel(Input), Role, Depth );
	}

	FTerm ReduceMasked( UMaterialExpression* Expression, INT Channel, INT Role, INT Depth )
	{
		if( !Expression )
		{
			return NoTerm();
		}
		return Select( ReduceExpression(Expression,Role,Depth), Channel );
	}

	FTerm ReduceExpression( UMaterialExpression* E, INT Role, INT Depth )
	{
		if( Depth > 48 )
		{
			return UnknownTerm();
		}
		const BYTE Kind = UniformKind(E);
		if( Kind != UK_None )
		{
			FTerm T;
			Evaluate( E, FALSE, T.Const );
			if( Kind == UK_Live )
			{
				T.Live[0].Expression = E;
				T.Live[0].Channel = SCH_Rgb;
				T.NumLive = 1;
				T.Const[0] = T.Const[1] = T.Const[2] = T.Const[3] = 1.0f;
			}
			else if( Abs(T.Const[0]) < 1e-6f && Abs(T.Const[1]) < 1e-6f && Abs(T.Const[2]) < 1e-6f )
			{
				T.bZero = TRUE;
			}
			return T;
		}
		#define REDUCE(Input) Reduce( Input, Role, Depth + 1 )
		#define IS(Class) E->IsA(UMaterialExpression##Class::StaticClass())
		if( IS(TextureSample) )
		{
			return Sample( (UMaterialExpressionTextureSample*)E, Depth );
		}
		if( IS(StaticSwitchParameter) )
		{
			const FTerm T = REDUCE( *SwitchInput((UMaterialExpressionStaticSwitchParameter*)E) );
			return T.bNone ? ZeroTerm() : T;
		}
		if( IS(StaticComponentMaskParameter) )
		{
			UMaterialExpressionStaticComponentMaskParameter* M = (UMaterialExpressionStaticComponentMaskParameter*)E;
			UBOOL Channels[4];
			MaskValue( M, Channels );
			const FTerm T = REDUCE( M->Input );
			return Select( T.bNone ? ZeroTerm() : T, MaskChannel(Channels[0],Channels[1],Channels[2],Channels[3]) );
		}
		if( IS(ComponentMask) )
		{
			UMaterialExpressionComponentMask* M = (UMaterialExpressionComponentMask*)E;
			const FTerm T = REDUCE( M->Input );
			return Select( T.bNone ? ZeroTerm() : T, MaskChannel(M->R,M->G,M->B,M->A) );
		}
		if( IS(Multiply) )			{ return Multiply( REDUCE(((UMaterialExpressionMultiply*)E)->A), REDUCE(((UMaterialExpressionMultiply*)E)->B), Role ); }
		if( IS(Add) )				{ return Add( REDUCE(((UMaterialExpressionAdd*)E)->A), REDUCE(((UMaterialExpressionAdd*)E)->B), FALSE, Role ); }
		if( IS(Subtract) )
		{
			const FTerm A = REDUCE( ((UMaterialExpressionSubtract*)E)->A );
			const FTerm B = REDUCE( ((UMaterialExpressionSubtract*)E)->B );
			if( !A.bNone && A.IsFlat() && !A.NumLive && Abs(A.Const[0] - 1.0f) < 1e-6f && Abs(A.Const[1] - 1.0f) < 1e-6f && Abs(A.Const[2] - 1.0f) < 1e-6f )
			{
				return OneMinus( B );
			}
			return Add( A, B, TRUE, Role );
		}
		if( IS(Divide) )
		{
			FTerm A = REDUCE( ((UMaterialExpressionDivide*)E)->A );
			const FTerm B = REDUCE( ((UMaterialExpressionDivide*)E)->B );
			if( A.bNone )
			{
				return ZeroTerm();
			}
			if( !B.bNone && B.IsFlat() && !B.NumLive )
			{
				for( INT C=0; C<4; C++ ) { A.Const[C] /= Abs(B.Const[C]) > 1e-6f ? B.Const[C] : 1.0f; }
			}
			return A;
		}
		if( IS(LinearInterpolate) )
		{
			return Lerp( (UMaterialExpressionLinearInterpolate*)E, Role, Depth );
		}
		if( IS(OneMinus) )			{ return OneMinus( REDUCE(((UMaterialExpressionOneMinus*)E)->Input) ); }
		if( IS(Desaturation) )
		{
			// (fully desaturated, by default or by a constant: the luminance; else the colour)
			UMaterialExpressionDesaturation* D = (UMaterialExpressionDesaturation*)E;
			FTerm T = REDUCE( D->Input );
			const FTerm Percent = REDUCE( D->Percent );
			if( T.bNone )
			{
				return ZeroTerm();
			}
			if( Percent.bNone || (Percent.IsFlat() && !Percent.NumLive && Percent.Const[0] >= 0.5f) )
			{
				if( T.Tex.Sample && T.Tex.Channel == SCH_Rgb )
				{
					T.Tex.Channel = SCH_Luminance;
				}
				const FLOAT Luminance = T.Const[0] * 0.3f + T.Const[1] * 0.59f + T.Const[2] * 0.11f;
				T.Const[0] = T.Const[1] = T.Const[2] = Luminance;
			}
			return T;
		}
		if( IS(Clamp) || IS(ConstantClamp) )
		{
			// (a constant between constant bounds is the clamped value; else the input, unless it is a modulation)
			const UBOOL bConstantBounds = IS(ConstantClamp);
			FTerm T = REDUCE( bConstantBounds ? ((UMaterialExpressionConstantClamp*)E)->Input : ((UMaterialExpressionClamp*)E)->Input );
			if( T.bNone )
			{
				return ZeroTerm();
			}
			FLOAT Low = -BIG_NUMBER, High = BIG_NUMBER;
			if( bConstantBounds )
			{
				Low = ((UMaterialExpressionConstantClamp*)E)->Min;
				High = ((UMaterialExpressionConstantClamp*)E)->Max;
			}
			else
			{
				UMaterialExpressionClamp* C = (UMaterialExpressionClamp*)E;
				const FTerm L = C->Min.Expression ? REDUCE( C->Min ) : NoTerm();
				const FTerm H = C->Max.Expression ? REDUCE( C->Max ) : NoTerm();
				Low = (!L.bNone && L.IsFlat() && !L.NumLive) ? L.Const[0] : -BIG_NUMBER;
				High = (!H.bNone && H.IsFlat() && !H.NumLive) ? H.Const[0] : BIG_NUMBER;
			}
			const UBOOL bColour = Role == SRO_Diffuse || Role == SRO_Emissive || Role == SRO_Glow;
			FLOAT Scaled[3] = { 0.0f, 0.0f, 0.0f };
			UBOOL bScaledPast = FALSE;
			if( (bColour || Role == SRO_Alpha || Role == SRO_Opacity) && Low > -BIG_NUMBER && High < BIG_NUMBER && T.Tex.Sample && !T.IsBlend()
				&& ReadSeen( T.Tex ) && (!T.Mask.Sample || ReadSeen( T.Mask )) && !T.Cube.Sample && T.VertexColor < 0 && !T.bScene && !T.bGeometry && !T.bUnknown && !T.bViewDependent && !T.bFresnel && !T.bDepthFade )
			{
				// (the read's mean as the material's arithmetic sees it, times its mask's and its scale: its constants and
				// live values at their defaults)
				FLOAT K[3], Mean[3], MaskMean[3] = { 1.0f, 1.0f, 1.0f };
				ScaleOf( T, K );
				ReadShaderMean( T.Tex, Mean );
				if( T.Mask.Sample )
				{
					ReadShaderMean( T.Mask, MaskMean );
				}
				const FLOAT Span = High - Low;
				UBOOL bAtBound = TRUE, bFarPast = TRUE;
				for( INT C=0; C<3; C++ )
				{
					Scaled[C] = K[C] * Mean[C] * MaskMean[0];
					bAtBound = bAtBound && (Scaled[C] <= Low || Scaled[C] >= High);
					bFarPast = bFarPast && (Scaled[C] <= Low - Span || Scaled[C] >= High + Span);
				}
				bScaledPast = Max( Max(Abs(K[0]),Abs(K[1])), Abs(K[2]) ) >= 4.0f * Span
					&& ((Role == SRO_Diffuse && Low <= 0.0f) || (bColour && Low > 0.0f && bAtBound) || bFarPast);
			}
			if( T.IsFlat() && !T.NumLive )
			{
				for( INT C=0; C<4; C++ ) { T.Const[C] = Clamp( T.Const[C], Low, High ); }
				T.bZero = Abs(T.Const[0]) < 1e-6f && Abs(T.Const[1]) < 1e-6f && Abs(T.Const[2]) < 1e-6f;
			}
			else if( bScaledPast )
			{
				// (a read scaled at least four times the bounds' span, at its mean: a diffuse colour's down to zero, which
				// the programs cannot clamp and would draw saturated; a colour's held above zero where its mean holds it
				// at a bound (else a modulation drawn as one, below); any other where its mean lies a span past a bound,
				// at that bound almost everywhere (an emissive's shape, a factor or an opacity, which the programs
				// clamp themselves, otherwise stay))
				FTerm Flat;
				for( INT C=0; C<3; C++ ) { Flat.Const[C] = Clamp( Scaled[C], Low, High ); }
				Flat.Const[3] = Flat.Const[0];
				Flat.bZero = Abs(Flat.Const[0]) < 1e-6f && Abs(Flat.Const[1]) < 1e-6f && Abs(Flat.Const[2]) < 1e-6f;
				Flat.Drop( Describe(T) + TEXT(" at its mean, clamped") );
				return Flat;
			}
			else if( (Role == SRO_Diffuse || Role == SRO_Emissive || Role == SRO_Glow) && Low > 0.0f && (T.Tex.Sample || T.Mask.Sample)
				&& !T.IsBlend() && T.VertexColor < 0 && !T.bScene && !T.bDepthFade && !T.bFresnel && !T.bGeometry && !T.bViewDependent )
			{
				// (a texture's term held above zero in a colour modulates it, it draws no shape: one, within the bounds;
				// unclamped, its constants would overshoot)
				FTerm Flat;
				for( INT C=0; C<4; C++ ) { Flat.Const[C] = Clamp( 1.0f, Low, High ); }
				Flat.Drop( Describe(T) );
				return Flat;
			}
			return T;
		}
		if( IS(Power) || IS(Floor) || IS(Ceil) || IS(Frac) || IS(Abs) || IS(SquareRoot) )
		{
			// (the texture stays what the input shows; the scene raised to a power other than one is marked)
			TArray<FExpressionInput*> Inputs;
			InputsOf( E, Inputs );
			FTerm T = Inputs.Num() ? REDUCE( *Inputs(0) ) : NoTerm();
			if( T.bScene && (IS(SquareRoot) || IS(Power)) )
			{
				const FTerm Exponent = IS(Power) ? REDUCE( ((UMaterialExpressionPower*)E)->Exponent ) : NoTerm();
				const UBOOL bPowerOfOne = IS(Power) && Exponent.IsFlat() && !Exponent.NumLive && Abs(Exponent.Const[0] - 1.0f) < 1e-4f;
				T.bScenePowered = T.bScenePowered || !bPowerOfOne;
			}
			return T.bNone ? ZeroTerm() : T;
		}
		if( IS(AppendVector) )
		{
			const FTerm T = REDUCE( ((UMaterialExpressionAppendVector*)E)->A );
			return T.bNone ? ZeroTerm() : T;
		}
		if( IS(If) )
		{
			UMaterialExpressionIf* If = (UMaterialExpressionIf*)E;
			FTerm Terms[3] = { REDUCE(If->AGreaterThanB), REDUCE(If->AEqualsB), REDUCE(If->ALessThanB) };
			return Dominant( Terms, 3, Role );
		}
		if( IS(Fresnel) )
		{
			FTerm T;
			T.bFresnel = TRUE;
			T.Const[0] = T.Const[1] = T.Const[2] = T.Const[3] = 0.5f;
			return T;
		}
		if( IS(VertexColor) )
		{
			FTerm T;
			T.VertexColor = SCH_Rgb;
			return T;
		}
		if( IS(SceneTexture) || IS(DestColor) || IS(SceneDepth) || IS(DestDepth) )
		{
			FTerm T;
			T.bScene = TRUE;
			return T;
		}
		if( IS(DepthBiasedAlpha) || IS(DepthBiasedBlend) )
		{
			// (the depth fade is the scene's depth: dropped, the alpha or colour stays)
			FTerm T = IS(DepthBiasedAlpha) ? REDUCE(((UMaterialExpressionDepthBiasedAlpha*)E)->Alpha) : REDUCE(((UMaterialExpressionDepthBiasedBlend*)E)->RGB);
			if( T.bNone )
			{
				T = FTerm();
			}
			T.bDepthFade = TRUE;
			return T;
		}
		if( IS(TextureCoordinate) || IS(Panner) || IS(Rotator) || IS(PixelDepth) || IS(ScreenPosition) || IS(CameraVector)
		||	IS(ReflectionVector) || IS(LightVector) || IS(CameraWorldPosition) || IS(BumpOffset) )
		{
			FTerm T;
			T.bGeometry = TRUE;
			T.bViewDependent = IS(CameraVector) || IS(ReflectionVector) || IS(LightVector);
			return T;
		}
		#undef IS
		// Anything else: the dominant term of its inputs.
		const FString ClassName = E->GetClass()->GetName();
		if( Unreduced.InStr(ClassName) == INDEX_NONE )
		{
			Unreduced += Unreduced.Len() ? FString(TEXT(" ")) + ClassName : ClassName;
		}
		TArray<FExpressionInput*> Inputs;
		InputsOf( E, Inputs );
		TArray<FTerm> Terms;
		for( INT Index=0; Index<Inputs.Num(); Index++ )
		{
			if( Inputs(Index)->Expression )
			{
				Terms.AddItem( REDUCE(*Inputs(Index)) );
			}
		}
		// (of a position or a direction it is one too: a dot product with the camera vector is no colour)
		for( INT Index=0; Index<Terms.Num(); Index++ )
		{
			if( Terms(Index).bGeometry )
			{
				FTerm Geometry;
				Geometry.bGeometry = TRUE;
				for( INT Other=0; Other<Terms.Num(); Other++ )
				{
					Geometry.bViewDependent = Geometry.bViewDependent || Terms(Other).bViewDependent || Terms(Other).bFresnel;
				}
				Geometry.Drop( ClassName );
				return Geometry;
			}
		}
		FTerm T = Terms.Num() ? Dominant( &Terms(0), Terms.Num(), Role ) : NoTerm();
		if( T.bNone )
		{
			T = UnknownTerm();
		}
		T.Drop( ClassName );
		return T;
		#undef REDUCE
	}

	FTerm Lerp( UMaterialExpressionLinearInterpolate* E, INT Role, INT Depth )
	{
		FTerm A = Reduce( E->A, Role, Depth + 1 );
		FTerm B = Reduce( E->B, Role, Depth + 1 );
		A = A.bNone ? ZeroTerm() : A;
		B = B.bNone ? ZeroTerm() : B;
		FTerm F = Reduce( E->Alpha, SRO_Alpha, Depth + 1 );
		if( F.bNone )
		{
			return A;
		}
		// (a scalar input takes a vector's first channel)
		F = Select( F, 0 );
		// (a factor of the view's direction is no constant; a rim's is low)
		const UBOOL bSteady = !F.bViewDependent || F.bFresnel;
		if( F.IsFlat() && !F.NumLive && bSteady )
		{
			if( !F.bFresnel )
			{
				return F.Const[0] >= 0.5f ? B : A;
			}
			// (a rim's factor: the branch the score likes, marked as changing with the view)
			FTerm Pick = Score(A,Role) >= Score(B,Role) ? A : B;
			Pick.bViewDependent = TRUE;
			return Pick;
		}
		if( A.bZero )
		{
			return Multiply( B, F, Role );
		}
		if( B.bZero )
		{
			return Multiply( A, OneMinus(F), Role );
		}
		if( F.IsFlat() && bSteady )
		{
			// (a factor of parameters that is 0 or 1 by default: the term it picks, as most draws see it)
			const FLOAT Default = DefaultValue( F );
			if( Default <= 0.001f || Default >= 0.999f )
			{
				FTerm Pick = Default <= 0.001f ? A : B;
				Pick.Drop( FString::Printf(TEXT("blend by %s (%g by default)"),*Describe(F),Default) );
				return Pick;
			}
		}
		if( F.Tex.Sample && !F.IsBlend() && F.Tex.Channel != SCH_Rgb && !F.NumLive && F.VertexColor < 0 && !F.bGeometry && !F.bFresnel
		&&	!F.bViewDependent && F.Const[0] >= 0.0f && F.Const[0] <= 0.5f )
		{
			// (a texture's channel times constants that never reach a half: the first term, which always weighs more)
			FTerm Pick = A;
			Pick.Drop( FString::Printf(TEXT("blend by %s (at most %g)"),*Describe(F),F.Const[0]) );
			return Pick;
		}
		FTerm T;
		T.Const[0] = T.Const[1] = T.Const[2] = T.Const[3] = 1.0f;
		T.FactorKind = F.IsFlat() ? (bSteady ? SFK_Uniform : SFK_Computed) : (F.HasTex() && !F.IsBlend()) ? SFK_Texture : (F.VertexColor >= 0 && !F.HasTex()) ? SFK_Vertex : SFK_Computed;
		T.BlendA = Keep( A );
		T.BlendB = Keep( B );
		T.BlendFactor = Keep( F );
		return T;
	}

	/** Whether an expression reads the time. */
	UBOOL ReadsTime( UMaterialExpression* E, INT Depth = 0 )
	{
		if( !E || Depth > 40 )
		{
			return FALSE;
		}
		if( E->IsA(UMaterialExpressionTime::StaticClass()) )
		{
			return TRUE;
		}
		TArray<FExpressionInput*> Inputs;
		InputsOf( E, Inputs );
		for( INT Index=0; Index<Inputs.Num(); Index++ )
		{
			if( ReadsTime( Inputs(Index)->Expression, Depth + 1 ) )
			{
				return TRUE;
			}
		}
		return FALSE;
	}

	/** Whether an expression reads the view's direction: the camera or reflection vector, a transform to view space. */
	UBOOL ReadsView( UMaterialExpression* E, INT Depth = 0 )
	{
		if( !E || Depth > 24 )
		{
			return FALSE;
		}
		if( E->IsA(UMaterialExpressionCameraVector::StaticClass()) || E->IsA(UMaterialExpressionReflectionVector::StaticClass()) )
		{
			return TRUE;
		}
		if( E->IsA(UMaterialExpressionTransform::StaticClass()) && ((UMaterialExpressionTransform*)E)->TransformType == TRANSFORM_View )
		{
			return TRUE;
		}
		if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) )
		{
			return ReadsView( SwitchInput((UMaterialExpressionStaticSwitchParameter*)E)->Expression, Depth + 1 );
		}
		TArray<FExpressionInput*> Inputs;
		InputsOf( E, Inputs );
		for( INT Index=0; Index<Inputs.Num(); Index++ )
		{
			if( ReadsView( Inputs(Index)->Expression, Depth + 1 ) )
			{
				return TRUE;
			}
		}
		return FALSE;
	}

	/** Whether a parameter scales the term by zero by default: a colour the material adds only when it is set. */
	UBOOL ZeroByDefault( const FTerm& T )
	{
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			FLOAT Live[4];
			Evaluate( T.Live[Index].Expression, FALSE, Live );
			const INT Channel = T.Live[Index].Channel;
			const UBOOL bZero = Channel < 4 ? Abs(Live[Channel]) < 1e-6f : (Abs(Live[0]) < 1e-6f && Abs(Live[1]) < 1e-6f && Abs(Live[2]) < 1e-6f);
			if( bZero && !ReadsTime( T.Live[Index].Expression ) )
			{
				return TRUE;
			}
		}
		return FALSE;
	}

	/** A flat term's first component with the parameters' defaults. */
	FLOAT DefaultValue( const FTerm& T )
	{
		FLOAT Value = T.Const[0];
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			FLOAT Live[4];
			Evaluate( T.Live[Index].Expression, FALSE, Live );
			Value *= Live[T.Live[Index].Channel == SCH_Rgb ? 0 : T.Live[Index].Channel];
		}
		return Value;
	}

	FTerm Sample( UMaterialExpressionTextureSample* S, INT Depth )
	{
		UMaterialExpressionTextureSampleParameter* Parameter = Cast<UMaterialExpressionTextureSampleParameter>(S);
		const FName ParameterName = Parameter ? Parameter->ParameterName : NAME_None;
		if( !S->Texture && ParameterName == NAME_None )
		{
			return UnknownTerm();
		}
		FTexRead Read;
		appMemzero( &Read, sizeof(Read) );
		Read.Sample = S;
		Read.Texture = S->Texture;
		Read.Value = ParameterTexture( ParameterName, S->Texture );
		Read.Parameter = ParameterName;
		Read.Channel = SCH_Rgb;
		Coordinates( S->Coordinates, Read );
		FTerm T;
		if( (S->Texture && S->Texture->IsA(UTextureCube::StaticClass())) || S->IsA(UMaterialExpressionTextureSampleParameterCube::StaticClass()) )
		{
			T.Cube = Read;
			T.Cube.bTangentReflection = ReadsReflectionVector( S->Coordinates.Expression );
			return T;
		}
		T.Tex = Read;
		T.bDepthFade = S->IsA(UMaterialExpressionDepthBiasBlend::StaticClass());
		// (a look-up by the view's direction, a rim or a side light by the view-space normal, follows the view)
		T.bViewDependent = ReadsView( S->Coordinates.Expression );
		return T;
	}

	/** A sample's coordinates: the set (the first or the second), its tiling, and whether they move. */
	void Coordinates( const FExpressionInput& Input, FTexRead& Read )
	{
		Read.TilingU = Read.TilingV = 1.0f;
		UMaterialExpression* E = Input.Expression;
		for( INT Step=0; Step<16 && E; Step++ )
		{
			if( E->IsA(UMaterialExpressionTextureCoordinate::StaticClass()) )
			{
				UMaterialExpressionTextureCoordinate* C = (UMaterialExpressionTextureCoordinate*)E;
				Read.TilingU *= C->UTiling;
				Read.TilingV *= C->VTiling;
				Read.CoordinateIndex = C->CoordinateIndex == 1 ? 1 : 0;
				Read.bMoving = Read.bMoving || C->CoordinateIndex > 1;
				// (an offset of a set the programs read as the first is not theirs to follow)
				Read.bShiftPartial = Read.bShiftPartial || (C->CoordinateIndex > 1 && (Read.Shift[0] != 0.0f || Read.Shift[1] != 0.0f || Read.NumShiftLive || Read.ShiftMover));
				return;
			}
			if( E->IsA(UMaterialExpressionPanner::StaticClass()) )		{ Read.bMoving = TRUE; E = ((UMaterialExpressionPanner*)E)->Coordinate.Expression; continue; }
			if( E->IsA(UMaterialExpressionRotator::StaticClass()) )		{ Read.bMoving = TRUE; E = ((UMaterialExpressionRotator*)E)->Coordinate.Expression; continue; }
			if( E->IsA(UMaterialExpressionBumpOffset::StaticClass()) )	{ E = ((UMaterialExpressionBumpOffset*)E)->Coordinate.Expression; continue; }
			if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) ) { E = SwitchInput((UMaterialExpressionStaticSwitchParameter*)E)->Expression; continue; }
			if( E->IsA(UMaterialExpressionMultiply::StaticClass()) )
			{
				UMaterialExpression* A = ((UMaterialExpressionMultiply*)E)->A.Expression;
				UMaterialExpression* B = ((UMaterialExpressionMultiply*)E)->B.Expression;
				const BYTE KindA = UniformKind(A), KindB = UniformKind(B);
				if( (KindA != UK_None) != (KindB != UK_None) )
				{
					FLOAT Value[4];
					Evaluate( KindA != UK_None ? A : B, FALSE, Value );
					Read.TilingU *= Value[0];
					Read.TilingV *= Value[1];
					E = KindA != UK_None ? B : A;
					continue;
				}
			}
			if( E->IsA(UMaterialExpressionAdd::StaticClass()) )
			{
				// (a sum's side that reaches the texture's coordinates is the read's; the other is an offset)
				UMaterialExpression* A = ((UMaterialExpressionAdd*)E)->A.Expression;
				UMaterialExpression* B = ((UMaterialExpressionAdd*)E)->B.Expression;
				const UBOOL bReachesA = ReachesCoordinate(A), bReachesB = ReachesCoordinate(B);
				if( bReachesA != bReachesB )
				{
					AddShift( Read, bReachesA ? ((UMaterialExpressionAdd*)E)->B : ((UMaterialExpressionAdd*)E)->A, 1.0f );
					Read.bMoving = TRUE;
					E = bReachesA ? A : B;
					continue;
				}
				if( IsCoordinate(A) ) { Read.bMoving = TRUE; Read.bShiftPartial = TRUE; E = A; continue; }
				if( IsCoordinate(B) ) { Read.bMoving = TRUE; Read.bShiftPartial = TRUE; E = B; continue; }
			}
			// (coordinates the walk does not follow to a set: an offset met on the way is no longer the read's)
			Read.bMoving = TRUE;
			Read.bShiftPartial = TRUE;
			return;
		}
	}

	/**
	 * A sum's side that reaches no coordinate set, added to the read's offset times the tiling outside the sum (Sign: -1
	 * for a subtracted side): sums and differences of constants and of one product of live values (a parameter, a mesh
	 * emitter's colour); anything else makes the offset partial.
	 */
	void AddShift( FTexRead& Read, const FExpressionInput& Side, FLOAT Sign, INT Depth = 0 )
	{
		UMaterialExpression* E = Side.Expression;
		if( !E )
		{
			return;
		}
		if( !Read.ShiftMover )
		{
			Read.ShiftMover = FindMover( E );
		}
		Read.bShiftAnimated = Read.bShiftAnimated || Animates( E );
		if( Depth > 8 )
		{
			Read.bShiftPartial = TRUE;
			return;
		}
		if( !Side.Mask && UniformKind(E) == UK_None && (E->IsA(UMaterialExpressionAdd::StaticClass()) || E->IsA(UMaterialExpressionSubtract::StaticClass())) )
		{
			const UBOOL bAdd = E->IsA(UMaterialExpressionAdd::StaticClass());
			AddShift( Read, bAdd ? ((UMaterialExpressionAdd*)E)->A : ((UMaterialExpressionSubtract*)E)->A, Sign, Depth + 1 );
			AddShift( Read, bAdd ? ((UMaterialExpressionAdd*)E)->B : ((UMaterialExpressionSubtract*)E)->B, bAdd ? Sign : -Sign, Depth + 1 );
			return;
		}
		if( !ShiftReducible(Side) )
		{
			Read.bShiftPartial = TRUE;
			return;
		}
		// (the walk's own record of what it could not reduce is the material's, not the offset's)
		const FString SavedUnreduced = Unreduced;
		const FTerm T = Reduce( Side, SRO_Alpha );
		Unreduced = SavedUnreduced;
		if( T.bNone || T.bZero )
		{
			return;
		}
		if( !T.IsFlat() || T.bUnknown || T.bFresnel || T.bViewDependent || T.bDepthFade || T.bTimesDropped || T.Dropped.Len() || T.Mask.Sample || T.Cube.Sample )
		{
			Read.bShiftPartial = TRUE;
			return;
		}
		if( T.NumLive == 0 )
		{
			Read.Shift[0] += Sign * T.Const[0] * Read.TilingU;
			Read.Shift[1] += Sign * T.Const[1] * Read.TilingV;
			return;
		}
		if( Read.NumShiftLive || T.NumLive > 2 )
		{
			// (two products of live values do not make one)
			Read.bShiftPartial = TRUE;
			return;
		}
		Read.NumShiftLive = T.NumLive;
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			Read.ShiftLive[Index] = T.Live[Index];
		}
		Read.ShiftScale[0] = Sign * T.Const[0] * Read.TilingU;
		Read.ShiftScale[1] = Sign * T.Const[1] * Read.TilingV;
	}

	/** Whether a subtree moves by itself: it reads the time, or has a panner or a rotator (a texture's read's coordinates included). */
	UBOOL Animates( UMaterialExpression* E, INT Depth = 0 )
	{
		if( !E || Depth > 24 )
		{
			return FALSE;
		}
		if( E->IsA(UMaterialExpressionTime::StaticClass()) || E->IsA(UMaterialExpressionPanner::StaticClass()) || E->IsA(UMaterialExpressionRotator::StaticClass()) )
		{
			return TRUE;
		}
		if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) )
		{
			return Animates( SwitchInput((UMaterialExpressionStaticSwitchParameter*)E)->Expression, Depth + 1 );
		}
		TArray<FExpressionInput*> Inputs;
		InputsOf( E, Inputs );
		for( INT Index=0; Index<Inputs.Num(); Index++ )
		{
			if( Animates( Inputs(Index)->Expression, Depth + 1 ) )
			{
				return TRUE;
			}
		}
		return FALSE;
	}

	/** The first live value in a subtree: a parameter, or a mesh emitter's colour (the time is none). */
	UMaterialExpression* FindMover( UMaterialExpression* E, INT Depth = 0 )
	{
		if( !E || Depth > 24 || E->IsA(UMaterialExpressionTextureSample::StaticClass()) )
		{
			return NULL;
		}
		if( E->IsA(UMaterialExpressionScalarParameter::StaticClass()) || E->IsA(UMaterialExpressionVectorParameter::StaticClass())
		||	E->IsA(UMaterialExpressionMeshEmitterVertexColor::StaticClass()) )
		{
			return E;
		}
		if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) )
		{
			return FindMover( SwitchInput((UMaterialExpressionStaticSwitchParameter*)E)->Expression, Depth + 1 );
		}
		TArray<FExpressionInput*> Inputs;
		InputsOf( E, Inputs );
		for( INT Index=0; Index<Inputs.Num(); Index++ )
		{
			UMaterialExpression* Found = FindMover( Inputs(Index)->Expression, Depth + 1 );
			if( Found )
			{
				return Found;
			}
		}
		return NULL;
	}

	/**
	 * Whether an offset's side is what Reduce makes an exact term of: constants and live values (not the time),
	 * folded subtrees, products, static switches and masks of one channel or of the first ones.
	 */
	UBOOL ShiftReducible( const FExpressionInput& Input, INT Depth = 0 )
	{
		UMaterialExpression* E = Input.Expression;
		if( !E || Depth > 24 )
		{
			return E == NULL;
		}
		if( Input.Mask && !LeadingMask(Input.MaskR,Input.MaskG,Input.MaskB,Input.MaskA) )
		{
			return FALSE;
		}
		if( ReadsTime(E) )
		{
			return FALSE;
		}
		if( UniformKind(E) != UK_None )
		{
			return TRUE;
		}
		if( E->IsA(UMaterialExpressionMultiply::StaticClass()) )
		{
			return ShiftReducible( ((UMaterialExpressionMultiply*)E)->A, Depth + 1 ) && ShiftReducible( ((UMaterialExpressionMultiply*)E)->B, Depth + 1 );
		}
		if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) )
		{
			return ShiftReducible( *SwitchInput((UMaterialExpressionStaticSwitchParameter*)E), Depth + 1 );
		}
		if( E->IsA(UMaterialExpressionComponentMask::StaticClass()) )
		{
			UMaterialExpressionComponentMask* M = (UMaterialExpressionComponentMask*)E;
			return LeadingMask(M->R,M->G,M->B,M->A) && ShiftReducible( M->Input, Depth + 1 );
		}
		if( E->IsA(UMaterialExpressionStaticComponentMaskParameter::StaticClass()) )
		{
			UMaterialExpressionStaticComponentMaskParameter* M = (UMaterialExpressionStaticComponentMaskParameter*)E;
			UBOOL Channels[4];
			MaskValue( M, Channels );
			return LeadingMask(Channels[0],Channels[1],Channels[2],Channels[3]) && ShiftReducible( M->Input, Depth + 1 );
		}
		return FALSE;
	}

	/** A mask that keeps one channel, or the first channels in order (a term's components are then the read's u and v). */
	static UBOOL LeadingMask( UBOOL R, UBOOL G, UBOOL B, UBOOL A )
	{
		const INT Count = (R ? 1 : 0) + (G ? 1 : 0) + (B ? 1 : 0) + (A ? 1 : 0);
		return Count == 1 || (R && G && (B || !A));
	}

	/** Whether a cube's coordinates are the reflection vector, perhaps scaled by constants (as Coordinates takes them). */
	UBOOL ReadsReflectionVector( UMaterialExpression* E )
	{
		for( INT Step=0; Step<16 && E; Step++ )
		{
			if( E->IsA(UMaterialExpressionReflectionVector::StaticClass()) )
			{
				return TRUE;
			}
			if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) ) { E = SwitchInput((UMaterialExpressionStaticSwitchParameter*)E)->Expression; continue; }
			if( E->IsA(UMaterialExpressionMultiply::StaticClass()) )
			{
				UMaterialExpression* A = ((UMaterialExpressionMultiply*)E)->A.Expression;
				UMaterialExpression* B = ((UMaterialExpressionMultiply*)E)->B.Expression;
				if( (UniformKind(A) != UK_None) != (UniformKind(B) != UK_None) )
				{
					E = UniformKind(A) != UK_None ? B : A;
					continue;
				}
			}
			return FALSE;
		}
		return FALSE;
	}

	static UBOOL IsCoordinate( UMaterialExpression* E )
	{
		return E && (E->IsA(UMaterialExpressionTextureCoordinate::StaticClass()) || E->IsA(UMaterialExpressionPanner::StaticClass())
			|| E->IsA(UMaterialExpressionRotator::StaticClass()) || E->IsA(UMaterialExpressionMultiply::StaticClass()));
	}

	/**
	 * Whether a subtree reads a set of texture coordinates (a coordinate expression, or a panner or rotator, which read
	 * the first set by default); a texture's read is a value, its coordinates its own.
	 */
	UBOOL ReachesCoordinate( UMaterialExpression* E, INT Depth = 0 )
	{
		if( !E || Depth > 24 || E->IsA(UMaterialExpressionTextureSample::StaticClass()) )
		{
			return FALSE;
		}
		if( E->IsA(UMaterialExpressionTextureCoordinate::StaticClass()) || E->IsA(UMaterialExpressionPanner::StaticClass())
		||	E->IsA(UMaterialExpressionRotator::StaticClass()) )
		{
			return TRUE;
		}
		if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) )
		{
			return ReachesCoordinate( SwitchInput((UMaterialExpressionStaticSwitchParameter*)E)->Expression, Depth + 1 );
		}
		TArray<FExpressionInput*> Inputs;
		InputsOf( E, Inputs );
		for( INT Index=0; Index<Inputs.Num(); Index++ )
		{
			if( ReachesCoordinate( Inputs(Index)->Expression, Depth + 1 ) )
			{
				return TRUE;
			}
		}
		return FALSE;
	}

	/*-------------------------------------------------------------------------
		Term algebra.
	-------------------------------------------------------------------------*/

	/** A term's channel: one channel of a texture is a mask, of a colour a component. */
	FTerm Select( FTerm In, INT Channel )
	{
		if( In.bNone || Channel < 0 || Channel > 3 )
		{
			return In;
		}
		FTerm T = In;
		if( T.Tex.Sample && T.Tex.Channel == SCH_Rgb )
		{
			T.Tex.Channel = Channel;
		}
		const FLOAT Value = T.Const[Channel];
		T.Const[0] = T.Const[1] = T.Const[2] = T.Const[3] = Value;
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			if( T.Live[Index].Channel == SCH_Rgb )
			{
				T.Live[Index].Channel = Channel;
			}
		}
		if( T.VertexColor == SCH_Rgb )
		{
			T.VertexColor = Channel;
		}
		if( T.IsBlend() )
		{
			const FTerm A = Select( Pool(T.BlendA), Channel );
			const FTerm B = Select( Pool(T.BlendB), Channel );
			T.BlendA = Keep( A );
			T.BlendB = Keep( B );
		}
		return T;
	}

	/** How much a term is the input's colour: a texture's colour over a channel, over a flat colour; names weigh little. */
	INT Score( const FTerm& T, INT Role ) const
	{
		if( T.bNone || T.bZero )
		{
			return -1;
		}
		Role = Role == SRO_Glow ? SRO_Emissive : Role;
		if( T.IsBlend() )
		{
			return Max( Score(Pool(T.BlendA),Role), Score(Pool(T.BlendB),Role) );
		}
		if( T.bScene && !T.Tex.Sample )
		{
			return 0;
		}
		if( T.Tex.Sample )
		{
			INT S = T.Tex.Channel == SCH_Rgb ? 60 : 30;
			if( T.Tex.Texture && (Role == SRO_Diffuse || Role == SRO_Emissive) )
			{
				const FString Name = T.Tex.Texture->GetName().ToUpper();
				if( Role == SRO_Diffuse && (Name.Right(2) == TEXT("_D") || Name.InStr(TEXT("DIFF")) != INDEX_NONE) ) { S += 5; }
				if( Role == SRO_Emissive && (Name.Right(2) == TEXT("_E") || Name.InStr(TEXT("EMIS")) != INDEX_NONE || Name.InStr(TEXT("GLOW")) != INDEX_NONE) ) { S += 5; }
				if( Name.InStr(TEXT("MASK")) != INDEX_NONE || Name.Right(2) == TEXT("_M") || Name.InStr(TEXT("NOISE")) != INDEX_NONE ) { S -= 5; }
			}
			return S;
		}
		if( T.Cube.Sample )			{ return 25; }
		if( T.NumLive )				{ return 20; }
		if( T.VertexColor >= 0 )	{ return 15; }
		if( T.bFresnel )			{ return 8; }
		if( T.bGeometry || T.bUnknown ) { return 2; }
		return 10;
	}

	/** A colour texture laid out as the mesh's coordinates are: not repeated, stretched or moved over it (a detail is). */
	static UBOOL LaidOut( const FTerm& T )
	{
		return T.Tex.Sample && T.Tex.Channel == SCH_Rgb && !T.IsBlend() && T.Tex.TilingU == 1.0f && T.Tex.TilingV == 1.0f && !T.Tex.bMoving;
	}

	/** The term with the best score; of two colours of one score, one laid out as the mesh is. */
	FTerm Dominant( const FTerm* Terms, INT Num, INT Role )
	{
		INT Best = INDEX_NONE, BestScore = -2;
		for( INT Index=0; Index<Num; Index++ )
		{
			if( !Terms[Index].bNone && (Score(Terms[Index],Role) > BestScore
				|| (Best != INDEX_NONE && Score(Terms[Index],Role) == BestScore && Terms[Best].Tex.Sample && Terms[Best].Tex.Channel == SCH_Rgb && LaidOut(Terms[Index]) && !LaidOut(Terms[Best]))) )
			{
				Best = Index;
				BestScore = Score(Terms[Index],Role);
			}
		}
		if( Best == INDEX_NONE )
		{
			return NoTerm();
		}
		FTerm T = Terms[Best];
		for( INT Index=0; Index<Num; Index++ )
		{
			if( Index != Best && !Terms[Index].bNone && !Terms[Index].bZero && Score(Terms[Index],Role) > 2 )
			{
				T.Drop( Describe(Terms[Index]) );
			}
		}
		return T;
	}

	/**
	 * Into x Other, Other being flat or a channel: tints multiply, a channel of another texture masks. A position's or
	 * a direction's term is dropped with what scales it (a fade by distance is about one).
	 */
	FTerm Fold( FTerm Into, FTerm Other, INT Role )
	{
		FTerm T = Into;
		if( Other.bGeometry )
		{
			Other.Const[0] = Other.Const[1] = Other.Const[2] = Other.Const[3] = 1.0f;
			Other.NumLive = 0;
		}
		for( INT C=0; C<4; C++ ) { T.Const[C] *= Other.Const[C]; }
		for( INT Index=0; Index<Other.NumLive; Index++ )
		{
			if( T.NumLive < MAX_LIVE )
			{
				T.Live[T.NumLive++] = Other.Live[Index];
			}
			else
			{
				T.Drop( TEXT("a fifth live value") );
			}
		}
		if( Other.VertexColor >= 0 && T.VertexColor < 0 )
		{
			T.VertexColor = Other.VertexColor;
		}
		T.bFresnel = T.bFresnel || Other.bFresnel;
		T.bDepthFade = T.bDepthFade || Other.bDepthFade;
		T.bScene = T.bScene || Other.bScene;
		T.bScenePowered = T.bScenePowered || Other.bScenePowered;
		T.bViewDependent = T.bViewDependent || Other.bViewDependent || Other.bFresnel;
		T.bTimesDropped = T.bTimesDropped || Other.bTimesDropped || Other.Mask.Sample;
		if( Other.Tex.Sample )
		{
			if( !T.Mask.Sample && Other.Tex.Channel != SCH_Rgb )
			{
				T.Mask = Other.Tex;
			}
			else if( !T.Mask.Sample && Role == SRO_Glow )
			{
				// (a glow is where every factor is lit: a colour texture masks it by its luminance)
				T.Mask = Other.Tex;
				T.Mask.Channel = SCH_Luminance;
			}
			else if( Role == SRO_Opacity )
			{
				// (an opacity's read the programs do not draw: at its mean, its brightness still at most full)
				const FLOAT Mean = OpacityReadMean( Other.Tex );
				for( INT C=0; C<4; C++ ) { T.Const[C] *= Mean; }
				T.Drop( FString(TEXT("x ")) + DescribeRead(Other.Tex) + TEXT(" at its mean") );
				T.bTimesDropped = TRUE;
			}
			else
			{
				T.Drop( FString(TEXT("x ")) + DescribeRead(Other.Tex) );
				T.bTimesDropped = TRUE;
			}
		}
		if( Other.Cube.Sample && !T.Cube.Sample && !T.Tex.Sample )
		{
			T.Cube = Other.Cube;
		}
		else if( Other.Cube.Sample )
		{
			// (a cube the term does not draw: its mean colour, as a cube's colour without its reflection is drawn)
			FLOAT Mean[3];
			if( !TextureMean( Other.Cube.Value, Mean ) )
			{
				Mean[0] = Mean[1] = Mean[2] = 0.5f;
			}
			for( INT C=0; C<3; C++ ) { T.Const[C] *= Mean[C]; }
			T.Drop( FString(TEXT("x cube ")) + DescribeRead(Other.Cube) + TEXT(" at its mean") );
		}
		if( Other.Mask.Sample && Role == SRO_Opacity )
		{
			const FLOAT Mean = OpacityReadMean( Other.Mask );
			for( INT C=0; C<4; C++ ) { T.Const[C] *= Mean; }
			T.Drop( FString(TEXT("x mask ")) + DescribeRead(Other.Mask) + TEXT(" at its mean") );
		}
		else if( Other.Mask.Sample )
		{
			T.Drop( FString(TEXT("x mask ")) + DescribeRead(Other.Mask) );
		}
		if( Other.Dropped.Len() )
		{
			T.Drop( Other.Dropped );
		}
		return T;
	}

	/** A x B: the texture that is more the input's colour (Role) stays, the other term tints or masks it. */
	FTerm Multiply( FTerm A, FTerm B, INT Role = SRO_Diffuse )
	{
		if( A.bNone ) { return B; }
		if( B.bNone ) { return A; }
		// (a product of the scene plus a term is no longer the scene times one more than a factor)
		A.bPlusScene = B.bPlusScene = FALSE;
		if( A.bZero || B.bZero ) { return ZeroTerm(); }
		if( A.IsBlend() && !B.IsBlend() ) { return BlendMap( A, B, Role ); }
		if( B.IsBlend() && !A.IsBlend() ) { return BlendMap( B, A, Role ); }
		if( A.IsBlend() && B.IsBlend() )
		{
			const FTerm Both[2] = { A, B };
			return Dominant( Both, 2, Role );
		}
		if( B.Tex.Sample && (!A.Tex.Sample || Stays(B,A,Role)) )
		{
			return Fold( B, A, Role );
		}
		return Fold( A, B, Role );
	}

	/** Whether B's texture, rather than A's, stays in A x B: in a glow, of two colours or two channels a still picture before a moving one (the moving one gates it in time); of two colours of one score, one laid out as the mesh's coordinates are before one repeated or moved over it (a detail); else the higher score. */
	UBOOL Stays( const FTerm& B, const FTerm& A, INT Role ) const
	{
		if( Role == SRO_Glow && !A.Tex.bMoving != !B.Tex.bMoving && (A.Tex.Channel == SCH_Rgb) == (B.Tex.Channel == SCH_Rgb) )
		{
			return A.Tex.bMoving;
		}
		if( A.Tex.Channel == SCH_Rgb && B.Tex.Channel == SCH_Rgb && !LaidOut(A) != !LaidOut(B) && Score(B,Role) == Score(A,Role) )
		{
			return LaidOut(B);
		}
		return Score(B,Role) > Score(A,Role);
	}

	/**
	 * A blend times a term: each branch times it. A blend by a texture's channel times that same channel is its second
	 * term times it (its first, where one of the two is one minus the channel): where the channel is lit, the blend is
	 * that term.
	 */
	FTerm BlendMap( FTerm Blend, FTerm By, INT Role )
	{
		const FTerm& F = Pool(Blend.BlendFactor);
		const FTexRead* Gate = (By.Tex.Sample && By.Tex.Channel < SCH_Rgb) ? &By.Tex : By.Mask.Sample ? &By.Mask : NULL;
		if( Blend.FactorKind == SFK_Texture && Gate && F.Tex.Sample && !F.IsBlend() && F.Tex.Channel < SCH_Rgb
		&&	Gate->Texture == F.Tex.Texture && Gate->Parameter == F.Tex.Parameter && Gate->Channel == F.Tex.Channel && Gate->Offset == F.Tex.Offset
		&&	Gate->TilingU == F.Tex.TilingU && Gate->TilingV == F.Tex.TilingV && Gate->CoordinateIndex == F.Tex.CoordinateIndex && !Gate->bMoving == !F.Tex.bMoving )
		{
			FTerm T = Multiply( Pool(!Gate->bOneMinus == !F.Tex.bOneMinus ? Blend.BlendB : Blend.BlendA), By, Role );
			T.Drop( FString(TEXT("blend by ")) + Describe(F) + TEXT(" times its factor") );
			return T;
		}
		FTerm T = Blend;
		const FTerm A = Multiply( Pool(T.BlendA), By, Role );
		const FTerm B = Multiply( Pool(T.BlendB), By, Role );
		T.BlendA = Keep( A );
		T.BlendB = Keep( B );
		return T;
	}

	/** The scene alone: no texture, tint, live value, vertex colour or power. */
	static UBOOL IsPlainScene( const FTerm& T )
	{
		return T.bScene && !T.Tex.Sample && !T.Mask.Sample && !T.Cube.Sample && !T.IsBlend() && !T.NumLive && T.VertexColor < 0 && !T.bScenePowered && !T.bPlusScene
			&& !T.bDepthFade && !T.bFresnel && !T.bGeometry && Abs(T.Const[0] - 1.0f) < 1e-4f && Abs(T.Const[1] - 1.0f) < 1e-4f && Abs(T.Const[2] - 1.0f) < 1e-4f;
	}

	/** A specular colour that can stand for a missing diffuse one: a texture's term, nothing that follows the view. */
	static UBOOL IsSpecularBase( const FTerm& T )
	{
		return !T.bNone && !T.bZero && T.Tex.Sample && !T.IsBlend() && !T.Cube.Sample && !T.bScene && !T.bGeometry && !T.bFresnel
			&& !T.bViewDependent && !T.bUnknown && !T.bDepthFade;
	}

	/** An emissive that colours no more than a texture's channel lays out: none, or one channel (R, G, B or A). */
	static UBOOL IsGlowOnly( const FTerm& E )
	{
		return E.bNone || E.bZero || (E.Tex.Sample && E.Tex.Channel < SCH_Rgb && !E.IsBlend() && !E.Cube.Sample);
	}

	/** The specular power as compiled: a uniform input's value (a parameter's default), else Epic's 15. */
	FLOAT SpecularPower( UMaterial* Material )
	{
		UMaterialExpression* E = Material->SpecularPower.Expression;
		if( E && UniformKind(E) != UK_None )
		{
			FLOAT Value[4];
			Evaluate( E, FALSE, Value );
			return Max( Value[0], 0.0001f );
		}
		return 15.0f;
	}

	/** A constant an offset can carry: constants only, not zero. */
	static UBOOL IsOffsetConstant( const FTerm& K )
	{
		return !K.bNone && !K.bZero && K.IsFlat() && !K.NumLive && !K.Cube.Sample && !K.Mask.Sample && !K.bUnknown && !K.bFresnel
			&& !K.bViewDependent && !K.bDepthFade && Max(Max(K.Const[0],K.Const[1]),K.Const[2]) > 1e-4f;
	}

	/** A texture's channel times constants, nothing else: the read an offset goes on. */
	static UBOOL IsOffsetChannel( const FTerm& C )
	{
		return !C.bNone && !C.bZero && C.Tex.Sample && C.Tex.Channel != SCH_Rgb && !C.IsBlend() && !C.NumLive && !C.Mask.Sample && !C.Cube.Sample
			&& C.VertexColor < 0 && !C.bScene && !C.bGeometry && !C.bFresnel && !C.bViewDependent && !C.bUnknown && !C.bDepthFade
			&& Max(Max(C.Const[0],C.Const[1]),C.Const[2]) > 1e-4f;
	}

	/** An opacity's read's mean: a colour read is taken by its red channel, as the compiler does for a scalar. */
	static FLOAT OpacityReadMean( const FTexRead& Read )
	{
		if( Read.Channel == SCH_Rgb )
		{
			FTexRead Red = Read;
			Red.Channel = 0;
			return ReadMean( Red );
		}
		return ReadMean( Read );
	}

	/** A read's mean value as the texture was seen (a half where it was not), its one minus and offset taken. */
	static FLOAT ReadMean( const FTexRead& Read )
	{
		FLOAT Mean[3];
		FLOAT Value = 0.5f;
		if( Read.Channel < 3 && TextureMean(Read.Value,Mean) )
		{
			Value = Mean[Read.Channel];
		}
		else if( Read.Channel == SCH_Luminance && TextureMean(Read.Value,Mean) )
		{
			Value = Mean[0] * 0.3f + Mean[1] * 0.59f + Mean[2] * 0.11f;
		}
		else if( Read.Channel == 3 )
		{
			TextureAlphaMean( Read.Value, Value );
		}
		return (Read.bOneMinus ? 1.0f - Value : Value) + Read.Offset;
	}

	/**
	 * A term's mean light as the programs draw it, in luminance: its constant times its live values' defaults (one for
	 * those that read the time or are zero by default: a value the game sets), its brightest component at most one
	 * where the programs cap it (a term that follows the view or is times a texture they do not draw), times its
	 * texture's mean colour or its channel's mean, and its mask's mean; none for a normal map's read, -1 (not known)
	 * for a read of a texture not seen. A blend: its brighter branch.
	 */
	FLOAT DrawnLight( const FTerm& T )
	{
		if( T.bNone || T.bZero )
		{
			return 0.0f;
		}
		if( T.IsBlend() )
		{
			const FLOAT LightA = DrawnLight(Pool(T.BlendA)), LightB = DrawnLight(Pool(T.BlendB));
			return (LightA < 0.0f || LightB < 0.0f) ? -1.0f : Max( LightA, LightB );
		}
		FLOAT Value[3] = { T.Const[0], T.Const[1], T.Const[2] };
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			if( ReadsTime( T.Live[Index].Expression ) )
			{
				continue;
			}
			FLOAT Live[4];
			Evaluate( T.Live[Index].Expression, FALSE, Live );
			const BYTE Channel = T.Live[Index].Channel;
			const UBOOL bZero = Channel < 4 ? Abs(Live[Channel]) < 1e-6f : (Abs(Live[0]) < 1e-6f && Abs(Live[1]) < 1e-6f && Abs(Live[2]) < 1e-6f);
			for( INT C=0; C<3 && !bZero; C++ ) { Value[C] *= Channel < 4 ? Live[Channel] : Live[C]; }
		}
		if( T.bViewDependent || T.bFresnel || T.bTimesDropped )
		{
			const FLOAT Brightest = Max( Max(Value[0],Value[1]), Value[2] );
			for( INT C=0; C<3 && Brightest > 1.0f; C++ ) { Value[C] /= Brightest; }
		}
		FLOAT Read[3] = { 1.0f, 1.0f, 1.0f };
		const FTexRead* Colour = T.Tex.Sample ? &T.Tex : T.Cube.Sample ? &T.Cube : NULL;
		if( Colour && ReadsNormalMap(*Colour) )
		{
			// (a normal map is no colour: the veto leaves nothing of the term's own)
			return 0.0f;
		}
		const FTexRead* Reads[2] = { Colour, T.Mask.Sample ? &T.Mask : NULL };
		for( INT Index=0; Index<2; Index++ )
		{
			FLOAT Mean[3], AlphaMean;
			if( Reads[Index] && !TextureMean(Reads[Index]->Value,Mean) && !(Reads[Index]->Channel == 3 && TextureAlphaMean(Reads[Index]->Value,AlphaMean)) )
			{
				// (a texture not seen: its light is not known)
				return -1.0f;
			}
		}
		if( Colour && Colour->Channel == SCH_Rgb )
		{
			TextureMean( Colour->Value, Read );
			for( INT C=0; C<3; C++ ) { Read[C] = (Colour->bOneMinus ? 1.0f - Read[C] : Read[C]) + Colour->Offset; }
		}
		else if( Colour )
		{
			Read[0] = Read[1] = Read[2] = ReadMean( *Colour );
		}
		const FLOAT Mask = T.Mask.Sample ? ReadMean( T.Mask ) : 1.0f;
		static const FLOAT Weights[3] = { 0.3f, 0.59f, 0.11f };
		FLOAT Light = 0.0f;
		for( INT C=0; C<3; C++ ) { Light += Weights[C] * Max( Value[C] * Read[C] * Mask, 0.0f ); }
		return Light;
	}

	/** K + C x ch, K a constant and C a channel's term: (ch + b) x T, b = lum(K) / lum(C) and T = (K + C x mean) / (mean + b),
		which keeps the sum's mean colour and its contrast in luminance (K in proportion to C: ch + b times C). */
	FTerm OffsetSum( const FTerm& K, const FTerm& C )
	{
		const FLOAT Mean = ReadMean( C.Tex );
		const FLOAT KLum = K.Const[0] * 0.3f + K.Const[1] * 0.59f + K.Const[2] * 0.11f;
		const FLOAT CLum = C.Const[0] * 0.3f + C.Const[1] * 0.59f + C.Const[2] * 0.11f;
		const FLOAT Bias = CLum > 1e-4f ? KLum / CLum : 0.0f;
		if( CLum <= 1e-4f || Mean + Bias < 1e-3f )
		{
			// (no luminance to carry the constant: K plus C at its mean, flat)
			FTerm T = K;
			for( INT Channel=0; Channel<3; Channel++ ) { T.Const[Channel] = K.Const[Channel] + C.Const[Channel] * Mean; }
			T.Drop( Describe(C) + TEXT(" at its mean") );
			return T;
		}
		FTerm T = C;
		T.Tex.Offset += Bias;
		UBOOL bSameTint = TRUE;
		for( INT Channel=0; Channel<3; Channel++ )
		{
			T.Const[Channel] = (K.Const[Channel] + C.Const[Channel] * Mean) / (Mean + Bias);
			bSameTint = bSameTint && Abs(T.Const[Channel] - C.Const[Channel]) <= 1e-5f * Max(1.0f,Abs(C.Const[Channel]));
		}
		// (K in proportion to C: C's own constants, not their rounding)
		if( bSameTint ) { for( INT Channel=0; Channel<3; Channel++ ) { T.Const[Channel] = C.Const[Channel]; } }
		if( K.Dropped.Len() ) { T.Drop( K.Dropped ); }
		return T;
	}

	/** A + B: a term zero by default adds nothing; the scene added to a term that reads it is that term plus the scene; the scene added to a colour leaves the colour (flagged as reading it); a flat term plus a direction follows the view; a colour's term drawn dark for the programs' cap gives way to a texture's term that carries its light; a term that follows the view gives way to one that does not; a blend takes it in each branch; a constant plus a texture's channel is that channel offset (OffsetSum); else the dominant one. */
	/** A term of constants and live values alone: no read, cube, blend, scene, direction or fade. */
	static UBOOL IsConstantsTerm( const FTerm& T )
	{
		return T.IsFlat() && !T.Cube.Sample && !T.bUnknown && !T.bFresnel && !T.bViewDependent && !T.bDepthFade;
	}

	FTerm Add( FTerm A, FTerm B, UBOOL bPreferFirst, INT Role )
	{
		if( A.bNone || A.bZero ) { return B; }
		if( B.bNone || B.bZero ) { return A; }
		const UBOOL bAOff = !bPreferFirst && ZeroByDefault(A), bBOff = ZeroByDefault(B);
		if( bAOff != bBOff )
		{
			FTerm T = bAOff ? B : A;
			T.Drop( Describe(bAOff ? A : B) );
			return T;
		}
		// (the scene plus a term that reads it: the scene times one more than that term's factor)
		if( IsPlainScene(A) && B.bScene && !B.IsBlend() && !B.bPlusScene ) { FTerm T = B; T.bPlusScene = TRUE; return T; }
		if( IsPlainScene(B) && A.bScene && !A.IsBlend() && !A.bPlusScene ) { FTerm T = A; T.bPlusScene = TRUE; return T; }
		if( A.bScene && !A.Tex.Sample && !A.IsBlend() ) { FTerm T = B; T.bScene = TRUE; T.bScenePowered = T.bScenePowered || A.bScenePowered; return T; }
		if( B.bScene && !B.Tex.Sample && !B.IsBlend() ) { FTerm T = A; T.bScene = TRUE; T.bScenePowered = T.bScenePowered || B.bScenePowered; return T; }
		if( !A.bGeometry != !B.bGeometry && (A.bGeometry ? B : A).IsFlat() )
		{
			// (a flat term plus a direction's: the flat one, following the view as the direction does)
			FTerm T = A.bGeometry ? B : A;
			T.bViewDependent = T.bViewDependent || (A.bGeometry ? A : B).bViewDependent;
			return T;
		}
		const UBOOL bOffsetPair = (IsOffsetConstant(A) && IsOffsetChannel(B)) || (IsOffsetConstant(B) && IsOffsetChannel(A));
		if( (Role == SRO_Diffuse || Role == SRO_Emissive || Role == SRO_Glow) && !bPreferFirst && !A.IsBlend() && !B.IsBlend() && !A.bGeometry && !B.bGeometry && !bOffsetPair )
		{
			// (of a colour's two terms, one the programs draw dark, under a twentieth of full light, for the cap they
			// put on it (its constant capped for a texture they do not draw) gives way to a texture's term that carries
			// four times its light, both textures seen: drawn alone it would be black where the sum glows)
			const FLOAT LightA = DrawnLight(A), LightB = DrawnLight(B);
			const FTerm& Brighter = LightA >= LightB ? A : B;
			const FTerm& Darker = LightA >= LightB ? B : A;
			const FLOAT Dim = Min(LightA,LightB), Bright = Max(LightA,LightB);
			if( Dim >= 0.0f && Dim < 0.05f && Bright > 4.0f * Dim && (Brighter.Tex.Sample || Brighter.Cube.Sample) && Darker.bTimesDropped )
			{
				FTerm T = Brighter;
				T.Drop( Describe(Darker) );
				return T;
			}
		}
		if( !A.bViewDependent != !B.bViewDependent && !A.bGeometry && !B.bGeometry && Score(B.bViewDependent ? A : B,SRO_Diffuse) > 2 )
		{
			// (of two terms, one that follows the view gives way to one that does not: a rim or a side light added to a glow;
			// a subtraction keeps its first term, as what it takes away is never drawn alone)
			const UBOOL bKeepA = B.bViewDependent || bPreferFirst;
			FTerm T = bKeepA ? A : B;
			T.Drop( Describe(bKeepA ? B : A) );
			return T;
		}
		if( A.IsBlend() != B.IsBlend() )
		{
			// (A or B in the blend's place: the order a subtraction needs is kept)
			const UBOOL bBlendFirst = A.IsBlend();
			FTerm T = bBlendFirst ? A : B;
			const FTerm& Other = bBlendFirst ? B : A;
			const FTerm BranchA = bBlendFirst ? Add( Pool(T.BlendA), Other, bPreferFirst, Role ) : Add( Other, Pool(T.BlendA), bPreferFirst, Role );
			const FTerm BranchB = bBlendFirst ? Add( Pool(T.BlendB), Other, bPreferFirst, Role ) : Add( Other, Pool(T.BlendB), bPreferFirst, Role );
			T.BlendA = Keep( BranchA );
			T.BlendB = Keep( BranchB );
			return T;
		}
		if( !bPreferFirst )
		{
			// (a constant plus a texture's channel: the channel read offset by that constant, or, where the constant is the
			// larger part, the constant plus the channel at its mean)
			for( INT Order=0; Order<2; Order++ )
			{
				const FTerm& K = Order ? B : A;
				const FTerm& C = Order ? A : B;
				if( IsOffsetConstant(K) && IsOffsetChannel(C) )
				{
					return OffsetSum( K, C );
				}
			}
		}
		if( bPreferFirst && Score(A,SRO_Diffuse) >= Score(B,SRO_Diffuse) - 20 )
		{
			FTerm T = A;
			T.Drop( Describe(B) );
			return T;
		}
		if( (Role == SRO_Diffuse || Role == SRO_Emissive || Role == SRO_Glow) && !bPreferFirst && IsConstantsTerm(A) && IsConstantsTerm(B)
			&& (!A.NumLive || !B.NumLive) )
		{
			// (a colour's two terms of constants and live values, one of constants alone that carries at least the
			// other's light: their sum, the other's live values at their defaults)
			const FTerm& Fixed = !A.NumLive ? A : B;
			const FTerm& Other = !A.NumLive ? B : A;
			const FLOAT FixedLight = DrawnLight(Fixed), OtherLight = DrawnLight(Other);
			if( FixedLight >= 0.0f && OtherLight >= 0.0f && FixedLight >= OtherLight )
			{
				FLOAT K[3];
				ScaleOf( Other, K );
				FTerm T = Fixed;
				for( INT C=0; C<3; C++ ) { T.Const[C] += K[C]; }
				T.bZero = FALSE;
				T.Drop( Describe(Other) + TEXT(" at its defaults") );
				return T;
			}
		}
		const FTerm Both[2] = { A, B };
		return Dominant( Both, 2, SRO_Diffuse );
	}

	FTerm OneMinus( FTerm In )
	{
		if( In.bNone )
		{
			return In;
		}
		FTerm T = In;
		if( T.IsFlat() && !T.NumLive )
		{
			for( INT C=0; C<4; C++ ) { T.Const[C] = 1.0f - T.Const[C]; }
			T.bZero = Abs(T.Const[0]) < 1e-6f && Abs(T.Const[1]) < 1e-6f && Abs(T.Const[2]) < 1e-6f;
			return T;
		}
		if( T.Tex.Sample )
		{
			// (one minus (read + offset) is one minus the read, less the offset; one minus k times a read is k times
			// one minus the read, less one less 1/k: k, the constants and live values at their defaults, stays outside)
			FLOAT K[3];
			ScaleOf( T, K );
			const UBOOL bScaled = !T.Mask.Sample && Abs(K[0]) > 1e-4f && Abs(K[0] - 1.0f) > 1e-4f
				&& Abs(K[1] - K[0]) <= 1e-3f * Abs(K[0]) && Abs(K[2] - K[0]) <= 1e-3f * Abs(K[0]);
			T.Tex.bOneMinus = !T.Tex.bOneMinus;
			T.Tex.Offset = -T.Tex.Offset + (bScaled ? 1.0f / K[0] - 1.0f : 0.0f);
		}
		return T;
	}

	/** A term's scale: its constants times its live values at their defaults (one for those that read the time). */
	void ScaleOf( const FTerm& T, FLOAT Out[3] )
	{
		for( INT C=0; C<3; C++ ) { Out[C] = T.Const[C]; }
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			if( ReadsTime( T.Live[Index].Expression ) )
			{
				continue;
			}
			FLOAT Live[4];
			Evaluate( T.Live[Index].Expression, FALSE, Live );
			const BYTE Channel = T.Live[Index].Channel;
			for( INT C=0; C<3; C++ ) { Out[C] *= Channel < 4 ? Live[Channel] : Live[C]; }
		}
	}

	/** Whether the 2D texture a read takes its mean of was seen (and is no normal map). */
	static UBOOL ReadSeen( const FTexRead& Read )
	{
		UTexture2D* Texture2D = Cast<UTexture2D>(Read.Value);
		const FSimpleTextureContent* Content = Texture2D ? GSimpleTextureContents.Find(Texture2D) : NULL;
		return Content && !Content->bNormalLike;
	}

	/**
	 * A seen read's mean as the material's arithmetic sees it, an sRGB texture's colour decoded (its alpha as stored),
	 * per channel for a colour read; its one minus and offset taken.
	 */
	static void ReadShaderMean( const FTexRead& Read, FLOAT Out[3] )
	{
		if( Read.Channel == 3 )
		{
			Out[0] = Out[1] = Out[2] = ReadMean( Read );
			return;
		}
		UTexture2D* Texture2D = Cast<UTexture2D>(Read.Value);
		const FSimpleTextureContent* Content = Texture2D ? GSimpleTextureContents.Find(Texture2D) : NULL;
		FLOAT Linear[3] = { 0.5f, 0.5f, 0.5f };
		if( Content && !Content->bNormalLike )
		{
			for( INT C=0; C<3; C++ ) { Linear[C] = Content->LinearMean[C]; }
		}
		for( INT C=0; C<3; C++ )
		{
			const FLOAT V = Read.Channel == SCH_Rgb ? Linear[C] : Read.Channel == SCH_Luminance ? Linear[0] * 0.3f + Linear[1] * 0.59f + Linear[2] * 0.11f
				: Linear[Min<INT>(Read.Channel,2)];
			Out[C] = (Read.bOneMinus ? 1.0f - V : V) + Read.Offset;
		}
	}

	/**
	 * A blend's branch times a mask: the blend programs read none, so the mask at its mean in the branch's constants
	 * (a mask whose texture was not seen stays, left out by the programs).
	 */
	static FTerm MaskAtMean( const FTerm& In )
	{
		if( In.bNone || In.IsBlend() || !In.Mask.Sample || !ReadSeen( In.Mask ) )
		{
			return In;
		}
		FTerm T = In;
		const FLOAT Mean = ReadMean( T.Mask );
		for( INT C=0; C<3; C++ ) { T.Const[C] *= Mean; }
		T.Drop( FString(TEXT("x mask ")) + DescribeRead(T.Mask) + TEXT(" at its mean") );
		appMemzero( &T.Mask, sizeof(T.Mask) );
		return T;
	}

	/*-------------------------------------------------------------------------
		Texture classifiers: vetoes on what a texture may be shown as.
	-------------------------------------------------------------------------*/

	FTextureUse& UseOf( const FTexRead& Read )
	{
		for( INT Index=0; Index<TextureUses.Num(); Index++ )
		{
			if( TextureUses(Index).Parameter == Read.Parameter && (Read.Parameter != NAME_None || TextureUses(Index).Texture == Read.Texture) )
			{
				return TextureUses(Index);
			}
		}
		FTextureUse Use;
		Use.Parameter = Read.Parameter;
		Use.Texture = Read.Texture;
		Use.Value = Read.Value;
		Use.Uses = 0;
		return TextureUses(TextureUses.AddItem(Use));
	}

	/** Which textures an input reads as colour, through one channel, or as a normal. */
	void CollectUses( const FTerm& T, UBOOL bNormal )
	{
		if( T.bNone )
		{
			return;
		}
		if( T.Tex.Sample )
		{
			UseOf(T.Tex).Uses |= bNormal ? STU_Normal : T.Tex.Channel == SCH_Rgb ? STU_Rgb : STU_Channel;
		}
		if( T.Mask.Sample && !bNormal )
		{
			UseOf(T.Mask).Uses |= STU_Channel;
		}
		if( T.IsBlend() )
		{
			CollectUses( Pool(T.BlendA), bNormal );
			CollectUses( Pool(T.BlendB), bNormal );
			const FTerm& F = Pool(T.BlendFactor);
			if( F.Tex.Sample && !bNormal )
			{
				UseOf(F.Tex).Uses |= STU_Channel;
			}
		}
	}

	/**
	 * A normal map: by its settings, by being sampled into Normal, by its content. Its alpha channel is no normal (a
	 * mask kept beside it): a read of it is not one.
	 */
	UBOOL IsNormalMap( const FTexRead& Read )
	{
		return Read.Channel != 3 && ((UseOf(Read).Uses & STU_Normal) || IsNormalTexture(Read.Texture));
	}

	/** A normal map by its settings or its content. */
	static UBOOL IsNormalTexture( UTexture* Texture )
	{
		if( Texture )
		{
			if( Texture->CompressionSettings == TC_Normalmap || Texture->CompressionSettings == TC_NormalmapAlpha
			||	Texture->LODGroup == TEXTUREGROUP_WorldNormalMap || Texture->LODGroup == TEXTUREGROUP_CharacterNormalMap
			||	Texture->LODGroup == TEXTUREGROUP_WeaponNormalMap || Texture->LODGroup == TEXTUREGROUP_VehicleNormalMap
			||	Texture->UnpackMin[0] == -1.0f )
			{
				return TRUE;
			}
			UTexture2D* Texture2D = Cast<UTexture2D>(Texture);
			const FSimpleTextureContent* Content = Texture2D ? GSimpleTextureContents.Find(Texture2D) : NULL;
			if( Content && Content->bNormalLike )
			{
				return TRUE;
			}
		}
		return FALSE;
	}

	/** Whether a read is of a normal map, as far as the uses noted so far and the texture tell, noting no use. */
	UBOOL ReadsNormalMap( const FTexRead& Read ) const
	{
		if( Read.Channel == 3 )
		{
			return FALSE;
		}
		for( INT Index=0; Index<TextureUses.Num(); Index++ )
		{
			if( TextureUses(Index).Parameter == Read.Parameter && (Read.Parameter != NAME_None || TextureUses(Index).Texture == Read.Texture) )
			{
				return (TextureUses(Index).Uses & STU_Normal) || IsNormalTexture(Read.Texture);
			}
		}
		return IsNormalTexture(Read.Texture);
	}

	/** A texture the material reads only through single channels. */
	UBOOL IsMask( const FTexRead& Read )
	{
		const DWORD Uses = UseOf(Read).Uses;
		return (Uses & STU_Channel) && !(Uses & STU_Rgb);
	}

	/** A term without what may not be shown: a normal map's read becomes unknown, a mask's colour its red channel. */
	FTerm Veto( FTerm In )
	{
		if( In.bNone )
		{
			return In;
		}
		FTerm T = In;
		if( T.IsBlend() )
		{
			const FTerm A = Veto( Pool(T.BlendA) );
			const FTerm B = Veto( Pool(T.BlendB) );
			const FTerm F = Veto( Pool(T.BlendFactor) );
			T.BlendA = Keep( A );
			T.BlendB = Keep( B );
			T.BlendFactor = Keep( F );
		}
		if( T.Tex.Sample )
		{
			if( IsNormalMap(T.Tex) )
			{
				T.Drop( FString(TEXT("vetoed normal map ")) + DescribeRead(T.Tex) );
				appMemzero( &T.Tex, sizeof(T.Tex) );
				T.bUnknown = TRUE;
				NumVetoedNormal++;
			}
			else if( T.Tex.Channel == SCH_Rgb && IsMask(T.Tex) )
			{
				T.Drop( FString(TEXT("vetoed mask colour ")) + DescribeRead(T.Tex) );
				T.Tex.Channel = 0;
				NumVetoedMask++;
			}
		}
		if( T.Mask.Sample && IsNormalMap(T.Mask) )
		{
			T.Drop( FString(TEXT("vetoed normal map ")) + DescribeRead(T.Mask) );
			appMemzero( &T.Mask, sizeof(T.Mask) );
		}
		return T;
	}

	/*-------------------------------------------------------------------------
		Team colours: a colour parameter a texture's channel lays over the colour.
	-------------------------------------------------------------------------*/

	/** Whether a term, or a blend's terms and factor, carries the live value of an expression. */
	UBOOL Carries( const FTerm& T, UMaterialExpression* Expression ) const
	{
		if( T.bNone )
		{
			return FALSE;
		}
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			if( T.Live[Index].Expression == Expression )
			{
				return TRUE;
			}
		}
		return T.IsBlend() && (Carries(Pool(T.BlendA),Expression) || Carries(Pool(T.BlendB),Expression) || Carries(Pool(T.BlendFactor),Expression));
	}

	/**
	 * A texture's channel times a colour parameter, reached from the input through sums and blends' terms only, whose
	 * parameter the shown colour does not carry: the channel's term (OutMask) and the parameter times the channel's
	 * constants (OutColour).
	 */
	UBOOL FindTeamColour( const FExpressionInput& Input, INT Role, const FTerm& Shown, FTerm& OutMask, FTerm& OutColour, INT Depth = 0 )
	{
		UMaterialExpression* E = Input.Expression;
		if( !E || Depth > 24 || InputChannel(Input) >= 0 )
		{
			return FALSE;
		}
		if( E->IsA(UMaterialExpressionStaticSwitchParameter::StaticClass()) )
		{
			return FindTeamColour( *SwitchInput((UMaterialExpressionStaticSwitchParameter*)E), Role, Shown, OutMask, OutColour, Depth + 1 );
		}
		if( E->IsA(UMaterialExpressionAdd::StaticClass()) )
		{
			UMaterialExpressionAdd* Sum = (UMaterialExpressionAdd*)E;
			return FindTeamColour( Sum->A, Role, Shown, OutMask, OutColour, Depth + 1 ) || FindTeamColour( Sum->B, Role, Shown, OutMask, OutColour, Depth + 1 );
		}
		if( E->IsA(UMaterialExpressionLinearInterpolate::StaticClass()) )
		{
			UMaterialExpressionLinearInterpolate* Blend = (UMaterialExpressionLinearInterpolate*)E;
			return FindTeamColour( Blend->A, Role, Shown, OutMask, OutColour, Depth + 1 ) || FindTeamColour( Blend->B, Role, Shown, OutMask, OutColour, Depth + 1 );
		}
		if( !E->IsA(UMaterialExpressionMultiply::StaticClass()) || UniformKind(E) != UK_None )
		{
			return FALSE;
		}
		UMaterialExpressionMultiply* Product = (UMaterialExpressionMultiply*)E;
		const FExpressionInput* Sides[2] = { &Product->A, &Product->B };
		for( INT Side=0; Side<2; Side++ )
		{
			const FExpressionInput& Colour = *Sides[1 - Side];
			if( !Colour.Expression || InputChannel(Colour) >= 0 || UniformKind(Colour.Expression) != UK_Live || Width(Colour.Expression) < 3 || Carries(Shown,Colour.Expression) )
			{
				continue;
			}
			const FTerm Mask = Reduce( *Sides[Side], Role, Depth + 1 );
			if( !Mask.bNone && Mask.Tex.Sample && Mask.Tex.Channel < SCH_Rgb && !Mask.IsBlend() && !Mask.NumLive && !Mask.Mask.Sample && !Mask.Cube.Sample
			&&	Mask.VertexColor < 0 && !Mask.bScene && !Mask.bGeometry && !Mask.bFresnel && !Mask.bViewDependent && !Mask.bUnknown && !IsNormalMap(Mask.Tex) )
			{
				OutMask = Mask;
				OutColour = FTerm();
				OutColour.Live[0].Expression = Colour.Expression;
				OutColour.Live[0].Channel = SCH_Rgb;
				OutColour.NumLive = 1;
				for( INT C=0; C<4; C++ ) { OutColour.Const[C] = Mask.Const[C]; }
				return TRUE;
			}
		}
		return FALSE;
	}

	/*-------------------------------------------------------------------------
		Blends: what the programs draw of them.
	-------------------------------------------------------------------------*/

	/** A blend factor's likely value: a constant's own, a vertex colour's 1, a texture's or the view's 0.5. */
	static FLOAT Typical( const FTerm& F )
	{
		if( F.IsFlat() && !F.NumLive && (!F.bViewDependent || F.bFresnel) ) { return F.Const[0]; }
		if( F.VertexColor >= 0 && !F.Tex.Sample ) { return 1.0f; }
		return 0.5f;
	}

	FTerm PickBranch( FTerm T, INT Role )
	{
		const FTerm& A = Pool(T.BlendA);
		const FTerm& B = Pool(T.BlendB);
		const FTerm& F = Pool(T.BlendFactor);
		const FLOAT W = Typical(F);
		FTerm Pick = Abs(W - 0.5f) < 0.01f ? (Score(A,Role) >= Score(B,Role) ? A : B) : (W > 0.5f ? B : A);
		Pick.Drop( FString(TEXT("blend by ")) + Describe(F) );
		Pick.bScene = Pick.bScene || T.bScene;
		// (a branch the view's direction picks shows where the view puts it)
		Pick.bViewDependent = Pick.bViewDependent || F.bViewDependent || F.bFresnel;
		return Pick;
	}

	FTerm Collapse( FTerm In, INT Role )
	{
		FTerm T = In;
		for( INT Step=0; Step<16 && !T.bNone && T.IsBlend(); Step++ )
		{
			T = PickBranch( T, Role );
		}
		return T;
	}

	/**
	 * A cube's term without a texture, as a blend's branch: the blend programs draw no reflection, so the cube's mean
	 * colour. Read by the reflection vector as the material computes it, in tangent space, it is its +Z face's: that
	 * vector leaves the surface along its normal, where the cube's +Z face lies.
	 */
	static FTerm CubeAtMean( const FTerm& In )
	{
		if( In.bNone || In.IsBlend() || In.Tex.Sample || !In.Cube.Sample )
		{
			return In;
		}
		FTerm T = In;
		FLOAT Mean[3];
		const UBOOL bFace = T.Cube.bTangentReflection && CubeFaceMean( T.Cube.Value, 4, Mean );
		if( !bFace && !TextureMean( T.Cube.Value, Mean ) )
		{
			Mean[0] = Mean[1] = Mean[2] = 0.5f;
		}
		for( INT C=0; C<3; C++ ) { T.Const[C] *= Mean[C]; }
		T.Drop( FString(TEXT("x cube ")) + DescribeRead(T.Cube) + (bFace ? TEXT(" at its +Z face's mean") : TEXT(" at its mean")) );
		appMemzero( &T.Cube, sizeof(T.Cube) );
		return T;
	}

	/** One blend of two plain terms by a factor the programs read; deeper blends take a branch. */
	FTerm Simplify( FTerm In, INT Role )
	{
		if( In.bNone || !In.IsBlend() )
		{
			return In;
		}
		const FTerm A = Collapse( Pool(In.BlendA), Role );
		const FTerm B = Collapse( Pool(In.BlendB), Role );
		const FTerm F = Pool(In.BlendFactor);
		const UBOOL bDrawable = In.FactorKind == SFK_Uniform || In.FactorKind == SFK_Vertex
			|| (In.FactorKind == SFK_Texture && F.Tex.Sample && !F.IsBlend() && !F.Mask.Sample);
		FTerm T = In;
		T.BlendA = Keep( A );
		T.BlendB = Keep( B );
		if( !bDrawable || (!A.Tex.Sample && !B.Tex.Sample) || SameLook(A,B) )
		{
			return PickBranch( T, Role );
		}
		T.BlendA = Keep( MaskAtMean(CubeAtMean(A)) );
		T.BlendB = Keep( MaskAtMean(CubeAtMean(B)) );
		return T;
	}

	static UBOOL SameRead( const FTexRead& A, const FTexRead& B )
	{
		return !A.Sample == !B.Sample && (!A.Sample || (A.Texture == B.Texture && A.Parameter == B.Parameter && A.Channel == B.Channel
			&& !A.bOneMinus == !B.bOneMinus && A.Offset == B.Offset && A.TilingU == B.TilingU && A.TilingV == B.TilingV && !A.bMoving == !B.bMoving && A.CoordinateIndex == B.CoordinateIndex));
	}

	/** Two plain terms that draw alike: the same reads, tints and flags (a blend of them is either). */
	static UBOOL SameLook( const FTerm& A, const FTerm& B )
	{
		if( A.IsBlend() || B.IsBlend() || !A.bNone != !B.bNone || !A.bZero != !B.bZero || A.NumLive != B.NumLive || A.VertexColor != B.VertexColor
		||	!SameRead(A.Tex,B.Tex) || !SameRead(A.Mask,B.Mask) || !SameRead(A.Cube,B.Cube)
		||	!A.bScene != !B.bScene || !A.bDepthFade != !B.bDepthFade || !A.bFresnel != !B.bFresnel || !A.bGeometry != !B.bGeometry
		||	!A.bViewDependent != !B.bViewDependent || !A.bUnknown != !B.bUnknown || !A.bScenePowered != !B.bScenePowered || !A.bPlusScene != !B.bPlusScene )
		{
			return FALSE;
		}
		for( INT C=0; C<4; C++ ) { if( A.Const[C] != B.Const[C] ) { return FALSE; } }
		for( INT Index=0; Index<A.NumLive; Index++ )
		{
			if( A.Live[Index].Expression != B.Live[Index].Expression || A.Live[Index].Channel != B.Live[Index].Channel ) { return FALSE; }
		}
		return TRUE;
	}

	/*-------------------------------------------------------------------------
		-simplelog: terms in words.
	-------------------------------------------------------------------------*/

	static FString DescribeRead( const FTexRead& Read )
	{
		FString Result = Read.bOneMinus ? TEXT("1-") : TEXT("");
		Result += Read.Texture ? Read.Texture->GetName() : Read.Parameter.ToString();
		if( Read.Channel != SCH_Rgb )
		{
			Result += FString::Printf(TEXT(".%c"),TEXT("RGBA?L")[Read.Channel]);
		}
		if( Read.Offset != 0.0f )
		{
			Result += FString::Printf(Read.Offset > 0.0f ? TEXT("+%g") : TEXT("%g"),Read.Offset);
		}
		if( Read.TilingU != 1.0f || Read.TilingV != 1.0f )
		{
			Result += FString::Printf(TEXT("x%g,%g"),Read.TilingU,Read.TilingV);
		}
		Result += FString(Read.CoordinateIndex ? TEXT("@1") : TEXT("")) + (Read.bMoving ? TEXT("~") : TEXT(""));
		// (where a live value moves it: its offset, "+?" for a part the programs cannot evaluate)
		if( Read.ShiftMover )
		{
			Result += FString::Printf(TEXT("+(%g,%g)"),Read.Shift[0],Read.Shift[1]);
			if( Read.NumShiftLive )
			{
				Result += FString::Printf(TEXT("+(%g,%g)"),Read.ShiftScale[0],Read.ShiftScale[1]);
				for( INT Index=0; Index<Read.NumShiftLive; Index++ )
				{
					Result += FString::Printf(TEXT("*live %s%s"),*Read.ShiftLive[Index].Expression->GetName(),
						Read.ShiftLive[Index].Channel < 4 ? *FString::Printf(TEXT(".%c"),TEXT("RGBA")[Read.ShiftLive[Index].Channel]) : TEXT(""));
				}
			}
			if( Read.bShiftPartial )
			{
				Result += TEXT("+?");
			}
		}
		return Result;
	}

	FString Describe( const FTerm& T ) const
	{
		if( T.bNone ) { return TEXT("none"); }
		if( T.bZero ) { return TEXT("0"); }
		FString Result;
		#define PART(X) { Result += Result.Len() ? FString(TEXT(" x ")) + (X) : FString(X); }
		if( T.IsBlend() )
		{
			static const TCHAR* Kinds[] = { TEXT("uniform"), TEXT("texture"), TEXT("vertex"), TEXT("computed") };
			PART( FString::Printf(TEXT("blend(%s, %s, %s %s)"),*Describe(Pool(T.BlendA)),*Describe(Pool(T.BlendB)),Kinds[T.FactorKind],*Describe(Pool(T.BlendFactor))) );
		}
		if( T.Tex.Sample ) { PART( DescribeRead(T.Tex) ); }
		if( T.Mask.Sample ) { PART( FString(TEXT("mask ")) + DescribeRead(T.Mask) ); }
		if( T.Const[0] != 1.0f || T.Const[1] != 1.0f || T.Const[2] != 1.0f || T.Const[3] != 1.0f )
		{
			PART( FString::Printf(TEXT("(%.3g,%.3g,%.3g,%.3g)"),T.Const[0],T.Const[1],T.Const[2],T.Const[3]) );
		}
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			PART( FString::Printf(TEXT("live %s%s"),*T.Live[Index].Expression->GetName(),T.Live[Index].Channel == SCH_Rgb ? TEXT("") : *FString::Printf(TEXT(".%c"),TEXT("RGBA")[T.Live[Index].Channel])) );
		}
		if( T.VertexColor >= 0 ) { PART( T.VertexColor == SCH_Rgb ? FString(TEXT("vertex colour")) : FString::Printf(TEXT("vertex colour.%c"),TEXT("RGBA")[T.VertexColor]) ); }
		if( T.Cube.Sample ) { PART( FString(TEXT("cube ")) + DescribeRead(T.Cube) ); }
		if( T.bScene ) { PART( T.bScenePowered ? TEXT("SCENE^power") : TEXT("SCENE") ); }
		if( T.bDepthFade ) { PART( TEXT("depth fade") ); }
		if( T.bFresnel ) { PART( TEXT("fresnel") ); }
		if( T.bGeometry ) { PART( TEXT("geometry") ); }
		if( T.bViewDependent ) { PART( TEXT("view-dependent") ); }
		if( T.bTimesDropped ) { PART( TEXT("capped") ); }
		if( T.bUnknown ) { PART( TEXT("unknown") ); }
		#undef PART
		if( T.bPlusScene ) { Result += TEXT(" + SCENE"); }
		return Result.Len() ? Result : FString(TEXT("1"));
	}

	/*-------------------------------------------------------------------------
		The description: terms to slots, registers and textures.
	-------------------------------------------------------------------------*/

	/** The index of a read's texture among the material's uniform 2D (or cube) textures. */
	INT SlotOf( const FTexRead& Read, UBOOL bCube ) const
	{
		if( !Resource || !Read.Sample )
		{
			return INDEX_NONE;
		}
		const TArray<TRefCountPtr<FMaterialUniformExpression> >& Uniforms = bCube ? Resource->GetUniformCubeTextureExpressions() : Resource->GetUniform2DTextureExpressions();
		for( INT Index=0; Index<Uniforms.Num(); Index++ )
		{
			const FName ParameterName = Uniforms(Index)->GetTextureParameterName();
			if( Read.Parameter != NAME_None )
			{
				if( ParameterName == Read.Parameter )
				{
					return Index;
				}
				continue;
			}
			if( ParameterName != NAME_None )
			{
				continue;
			}
			UTexture* Texture = NULL;
			Uniforms(Index)->GetGameThreadTextureValue( Material, &Texture );
			if( Texture && Texture == Read.Texture )
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	FSimpleTextureRead ToRead( const FTexRead& Read, FString& Lost )
	{
		FSimpleTextureRead Out;
		appMemzero( &Out, sizeof(Out) );
		Out.Texture = SlotOf( Read, FALSE );
		Out.Channel = Read.Sample ? Read.Channel : SCH_Rgb;
		Out.bOneMinus = Read.bOneMinus;
		Out.Offset = Read.Sample ? Read.Offset : 0.0f;
		Out.TilingU = Read.Sample ? Read.TilingU : 1.0f;
		Out.TilingV = Read.Sample ? Read.TilingV : 1.0f;
		Out.CoordinateIndex = Read.Sample ? Read.CoordinateIndex : 0;
		// (an offset a live value moves, the programs can evaluate whole: constants, and the live values' product per draw)
		FTerm Moving;
		Moving.Const[0] = Moving.Const[1] = Moving.Const[2] = Moving.Const[3] = 0.0f;
		if( Read.Sample && Read.NumShiftLive && !Read.bShiftPartial )
		{
			Out.Shift[0] = Read.Shift[0];
			Out.Shift[1] = Read.Shift[1];
			Moving.Const[0] = Read.ShiftScale[0];
			Moving.Const[1] = Read.ShiftScale[1];
			Moving.NumLive = Read.NumShiftLive;
			for( INT Index=0; Index<Read.NumShiftLive; Index++ )
			{
				Moving.Live[Index] = Read.ShiftLive[Index];
			}
		}
		Out.ShiftTint = ToTint( Moving, Lost );
		if( Read.Sample && Out.Texture == INDEX_NONE )
		{
			Lost += FString::Printf(TEXT(" (%s: no sampler)"),*DescribeRead(Read));
		}
		return Out;
	}

	/** A term's tint: its constant times its live values' registers (two vectors and two scalars; others by their defaults). */
	FSimpleTint ToTint( const FTerm& T, FString& Lost )
	{
		FSimpleTint Tint;
		for( INT C=0; C<4; C++ ) { Tint.Constant[C] = T.Const[C]; }
		Tint.Vector[0] = Tint.Vector[1] = Tint.Scalar[0] = Tint.Scalar[1] = INDEX_NONE;
		Tint.ViewFade = 0.0f;
		Tint.VectorChannel[0] = Tint.VectorChannel[1] = SCH_Rgb;
		INT NumVectors = 0, NumScalars = 0;
		for( INT Index=0; Index<T.NumLive; Index++ )
		{
			const FLive& Live = T.Live[Index];
			UBOOL bVector = FALSE;
			const INT Register = FindRegister( Live.Expression, bVector );
			if( Register != INDEX_NONE && bVector && NumVectors < 2 )
			{
				Tint.Vector[NumVectors] = Register;
				// (a scalar that sits in a vector register gives its first component)
				Tint.VectorChannel[NumVectors++] = Width(Live.Expression) == 1 ? 0 : Live.Channel;
				continue;
			}
			if( Register != INDEX_NONE && !bVector && NumScalars < 2 )
			{
				Tint.Scalar[NumScalars++] = Register;
				continue;
			}
			// The value the defaults give.
			FLOAT Value[4];
			Evaluate( Live.Expression, FALSE, Value );
			const FLOAT Brightest = Clamp( Max(Max(Value[0],Value[1]),Value[2]), 0.0f, 1.0f );
			for( INT C=0; C<4; C++ ) { Tint.Constant[C] *= Live.Channel == SCH_Rgb ? Value[C] : Live.Channel == SCH_Brightest ? Brightest : Value[Live.Channel]; }
			if( Resource )
			{
				Lost += FString::Printf(TEXT(" (%s: register not found)"),*Live.Expression->GetName());
				GSimpleMaterialCounters[SMC_UniformsLost]++;
			}
		}
		return Tint;
	}
};

/*-----------------------------------------------------------------------------
	The rule table: per slot, the first rule whose predicate holds fires.
-----------------------------------------------------------------------------*/

/** The reduced inputs a material's rules are asked about. */
struct FReduced
{
	FSimpleReducer*	Reducer;
	BYTE	BlendMode;
	UBOOL	bUnlit, bScene;
	FTerm	Colour, Emissive, Opacity;
	INT		ColourRole;
	/** The colour is the specular's term: the base pass reads none of its textures, the programs' driver binds it. */
	UBOOL	bSpecularColour;
	/** A team colour the colour left out: a texture's channel (TeamMask) times a colour parameter (TeamColour); else none. */
	FTerm	TeamMask, TeamColour;
};

static UBOOL HasColourTexture( const FSimpleReducer& R, const FTerm& T )
{
	if( T.bNone ) { return FALSE; }
	if( T.IsBlend() ) { return HasColourTexture(R,R.Pool(T.BlendA)) || HasColourTexture(R,R.Pool(T.BlendB)); }
	return (T.Tex.Sample && T.Tex.Channel == SCH_Rgb) || T.Cube.Sample;
}

static UBOOL ReadsScene( const FSimpleReducer& R, const FTerm& T )
{
	if( T.bNone ) { return FALSE; }
	if( T.bScene ) { return TRUE; }
	if( T.IsBlend() ) { return ReadsScene(R,R.Pool(T.BlendA)) || ReadsScene(R,R.Pool(T.BlendB)) || ReadsScene(R,R.Pool(T.BlendFactor)); }
	return FALSE;
}

static UBOOL ReadableOpacity( const FTerm& T )
{
	return !T.bNone && !T.bScene && (T.Tex.Sample || T.IsPlain());
}

/**
 * What a scene reader shows of its own: a colour texture, an additive material's channel of a texture (its own
 * light), or a colour a translucent material covers the scene with.
 */
static UBOOL OwnColour( const FReduced& M )
{
	if( HasColourTexture(*M.Reducer,M.Colour) )
	{
		return TRUE;
	}
	if( M.BlendMode == BLEND_Additive && !M.Colour.bNone && !M.Colour.bZero && M.Colour.Tex.Sample )
	{
		return TRUE;
	}
	return M.BlendMode == BLEND_Translucent && ReadableOpacity(M.Opacity) && !M.Colour.bNone && !M.Colour.bZero
		&& (M.Colour.Tex.Sample || M.Colour.IsPlain());
}

struct FSimpleRule
{
	BYTE			Slot;
	const TCHAR*	Name;
	UBOOL			(*Applies)( const FReduced& M );
};

/** An opaque or masked material whose colour is a colour of its own times the scene behind it (not the scene alone). */
static UBOOL Modulates( const FReduced& M )
{
	const FTerm& C = M.Colour;
	if( !M.bScene || (M.BlendMode != BLEND_Opaque && M.BlendMode != BLEND_Masked) || C.bNone || C.bZero || !C.bScene || C.IsBlend() )
	{
		return FALSE;
	}
	return C.Tex.Sample || C.NumLive || C.VertexColor >= 0 || Abs(C.Const[0] - 1.0f) > 1e-4f || Abs(C.Const[1] - 1.0f) > 1e-4f || Abs(C.Const[2] - 1.0f) > 1e-4f;
}

static UBOOL RuleScenePowered( const FReduced& M )	{ return Modulates(M) && M.Colour.bScenePowered; }
static UBOOL RuleSceneModulate( const FReduced& M )	{ return Modulates(M); }
static UBOOL RuleSceneOpaque( const FReduced& M )	{ return M.bScene && (M.BlendMode == BLEND_Opaque || M.BlendMode == BLEND_Masked) && !Modulates(M); }
static UBOOL RuleSceneOnly( const FReduced& M )		{ return M.bScene && !OwnColour(M); }
static UBOOL RuleSceneColour( const FReduced& M )	{ return M.bScene; }
static UBOOL RuleAlways( const FReduced& M )		{ return TRUE; }
static UBOOL RuleBlend( const FReduced& M )			{ return !M.Colour.bNone && M.Colour.IsBlend(); }
static UBOOL RuleCube( const FReduced& M )			{ return !M.Colour.bNone && !M.Colour.Tex.Sample && M.Colour.Cube.Sample; }
static UBOOL RuleTeamMask( const FReduced& M )		{ return !M.TeamMask.bNone && !M.Colour.bNone && !M.Colour.IsBlend() && M.Colour.Tex.Sample && !M.Colour.Mask.Sample; }
static UBOOL RuleTexture( const FReduced& M )		{ return !M.Colour.bNone && M.Colour.Tex.Sample && M.Colour.Tex.Channel == SCH_Rgb; }
static UBOOL RuleChannel( const FReduced& M )		{ return !M.Colour.bNone && M.Colour.Tex.Sample; }
static UBOOL RuleTintOnly( const FReduced& M )		{ return !M.Colour.bNone && M.Colour.IsPlain(); }
static UBOOL RuleEmissiveNone( const FReduced& M )	{ return M.Emissive.bNone || M.Emissive.bZero; }
static UBOOL RuleEmissiveTexture( const FReduced& M ) { return M.Emissive.Tex.Sample && M.Emissive.Tex.Channel == SCH_Rgb; }
static UBOOL RuleEmissiveChannel( const FReduced& M ) { return M.Emissive.Tex.Sample != NULL; }
static UBOOL RuleEmissiveTint( const FReduced& M )	{ return M.Emissive.IsPlain() && M.Emissive.VertexColor < 0; }
static UBOOL RuleWaterSheet( const FReduced& M )	{ return RuleCube(M) && M.BlendMode == BLEND_Translucent; }

/** A read whose offset the programs evaluate whole: constants and a product of live values, on a set they read. */
static UBOOL ShiftFollowed( const FTexRead& Read )	{ return Read.NumShiftLive && !Read.bShiftPartial; }
/** A mask a live value moves and nothing else does (a reveal): its read. */
static const FTexRead* RevealRead( const FReduced& M )
{
	return (M.BlendMode == BLEND_Masked && !M.Opacity.bNone && M.Opacity.Tex.Sample && M.Opacity.Tex.ShiftMover && !M.Opacity.Tex.bShiftAnimated) ? &M.Opacity.Tex : NULL;
}
/** A reveal whose offset the programs cannot follow. */
static UBOOL RuleOpacityRevealed( const FReduced& M )
{
	return RevealRead(M) && !ShiftFollowed(*RevealRead(M));
}
/** An emissive read moved by the live value that moves a reveal: its edge. */
static UBOOL RuleEmissiveEdge( const FReduced& M )
{
	return RevealRead(M) && !M.Emissive.bNone && M.Emissive.Tex.Sample && M.Emissive.Tex.ShiftMover == RevealRead(M)->ShiftMover;
}
static UBOOL RuleOpaque( const FReduced& M )		{ return M.Opacity.bNone && (!M.bScene || M.BlendMode != BLEND_Translucent); }
static UBOOL RuleOpacityFaded( const FReduced& M )	{ return !M.Opacity.bNone && (M.Opacity.bViewDependent || M.Opacity.bFresnel) && !M.Opacity.IsBlend() && !M.Opacity.bScene; }
static UBOOL RuleOpacityChannel( const FReduced& M ) { return !M.Opacity.bNone && M.Opacity.Tex.Sample; }
static UBOOL RuleOpacityTint( const FReduced& M )	{ return !M.Opacity.bNone && M.Opacity.IsFlat() && !M.Opacity.bUnknown && !M.Opacity.bFresnel; }
static UBOOL RuleOpacityVertex( const FReduced& M )	{ return !M.Opacity.bNone && !M.Opacity.Tex.Sample && M.Opacity.VertexColor >= 0; }

static const FSimpleRule GSimpleRules[] =
{
	// What is drawn at all.
	{ SRS_Material,	TEXT("scene-powered"),		RuleScenePowered },		// the scene raised to a power, times a colour: a factor read from the scene itself, not drawn
	{ SRS_Material,	TEXT("scene-modulate"),		RuleSceneModulate },	// a colour of its own times the scene: that colour, multiplied into it
	{ SRS_Material,	TEXT("scene-opaque"),		RuleSceneOpaque },		// an opaque material that reads the scene: a post-process, not drawn
	{ SRS_Material,	TEXT("scene-only"),			RuleSceneOnly },		// reads the scene and has nothing of its own: not drawn
	{ SRS_Material,	TEXT("scene+colour"),		RuleSceneColour },		// its own colour, in its blend mode, without the scene
	{ SRS_Material,	TEXT("as-is"),				RuleAlways },
	// The colour.
	{ SRS_Colour,	TEXT("blend"),				RuleBlend },			// two terms mixed by a uniform, a texture channel or the vertex colour
	{ SRS_Colour,	TEXT("cube-reflect"),		RuleCube },				// a cube map in the reflection
	{ SRS_Colour,	TEXT("team-mask"),			RuleTeamMask },			// a texture's term, blended toward a team colour the reduction left out by its mask's channel
	{ SRS_Colour,	TEXT("texture"),			RuleTexture },			// a texture's colour times a tint
	{ SRS_Colour,	TEXT("channel"),			RuleChannel },			// a texture's channel as grey times a tint
	{ SRS_Colour,	TEXT("tint-only"),			RuleTintOnly },			// constants, live values, the vertex colour
	{ SRS_Colour,	TEXT("flat-fallback"),		RuleAlways },			// a flat colour: the tint, else a texture's mean, never black
	// Emissive beside a lit colour.
	{ SRS_Emissive,	TEXT("emissive-none"),		RuleEmissiveNone },
	{ SRS_Emissive,	TEXT("emissive-edge"),		RuleEmissiveEdge },		// a reveal's edge, which the programs read where it is not: left out, as at rest
	{ SRS_Emissive,	TEXT("emissive-texture"),	RuleEmissiveTexture },
	{ SRS_Emissive,	TEXT("emissive-channel"),	RuleEmissiveChannel },
	{ SRS_Emissive,	TEXT("emissive-tint"),		RuleEmissiveTint },
	{ SRS_Emissive,	TEXT("emissive-dropped"),	RuleAlways },
	// Alpha.
	{ SRS_Opacity,	TEXT("opacity-water-sheet"),	RuleWaterSheet },	// a translucent colour that is a cube's reflection (water): a sheet at half
	{ SRS_Opacity,	TEXT("opaque"),				RuleOpaque },			// none (a translucent scene reader's is the scene it shows)
	{ SRS_Opacity,	TEXT("opacity-revealed"),	RuleOpacityRevealed },	// a reveal the programs cannot follow: the mesh whole, as the reveal leaves it
	{ SRS_Opacity,	TEXT("opacity-view-faded"),	RuleOpacityFaded },		// times the view's direction (a rim, a camera angle): a quarter of what it reads
	{ SRS_Opacity,	TEXT("opacity-channel"),	RuleOpacityChannel },
	{ SRS_Opacity,	TEXT("opacity-tint"),		RuleOpacityTint },
	{ SRS_Opacity,	TEXT("opacity-vertex"),		RuleOpacityVertex },
	{ SRS_Opacity,	TEXT("opacity-default"),	RuleAlways },			// what cannot be read: half covering
};

/** Whether the material rule that fired leaves the material out: a post-process, or the scene with nothing of its own. */
static UBOOL NotDrawn( INT Fired )
{
	return Fired != INDEX_NONE && (GSimpleRules[Fired].Applies == RuleScenePowered || GSimpleRules[Fired].Applies == RuleSceneOpaque
		|| GSimpleRules[Fired].Applies == RuleSceneOnly);
}

/*-----------------------------------------------------------------------------
	A material's description.
-----------------------------------------------------------------------------*/

void InitSimpleMaterialInfo( FSimpleMaterialInfo& Info )
{
	appMemzero( &Info, sizeof(Info) );
	FSimpleTextureRead* Reads[5] = { &Info.Base, &Info.Second, &Info.Factor, &Info.EmissiveRead, &Info.AlphaRead };
	for( INT Index=0; Index<5; Index++ )
	{
		Reads[Index]->Texture = INDEX_NONE;
		Reads[Index]->Channel = SCH_Rgb;
		Reads[Index]->TilingU = Reads[Index]->TilingV = 1.0f;
		FSimpleTint& Shift = Reads[Index]->ShiftTint;
		Shift.Vector[0] = Shift.Vector[1] = Shift.Scalar[0] = Shift.Scalar[1] = INDEX_NONE;
		Shift.VectorChannel[0] = Shift.VectorChannel[1] = SCH_Rgb;
	}
	Info.EmissiveMask = Info.Base;
	FSimpleTint* Tints[6] = { &Info.BaseTint, &Info.SecondTint, &Info.FactorTint, &Info.EmissiveTint, &Info.AlphaTint, &Info.ReflectTint };
	for( INT Index=0; Index<6; Index++ )
	{
		for( INT C=0; C<4; C++ ) { Tints[Index]->Constant[C] = 1.0f; }
		Tints[Index]->Vector[0] = Tints[Index]->Vector[1] = Tints[Index]->Scalar[0] = Tints[Index]->Scalar[1] = INDEX_NONE;
		Tints[Index]->VectorChannel[0] = Tints[Index]->VectorChannel[1] = SCH_Rgb;
	}
	Info.CubeTexture = INDEX_NONE;
	Info.BaseTexture = INDEX_NONE;
	Info.FactorDefault = 0.5f;
	for( INT Slot=0; Slot<SRS_Count; Slot++ )
	{
		Info.Rules[Slot] = TEXT("-");
	}
}

/** Reduces a material's inputs as the rules see them. */
static void ReduceMaterial( FSimpleReducer& R, UMaterial* Material, FReduced& M )
{
	M.Reducer = &R;
	M.BlendMode = Material->BlendMode;
	M.bUnlit = Material->LightingModel == MLM_Unlit;
	// The normal first: what it samples is a normal map wherever else it is read.
	if( !M.bUnlit )
	{
		R.CollectUses( R.Reduce(Material->Normal,SRO_Normal), TRUE );
	}
	FTerm Diffuse = M.bUnlit ? NoTerm() : R.Reduce( Material->DiffuseColor, SRO_Diffuse );
	// (a lit material's emissive is a glow beside its colour: the textures it multiplies mask it)
	FTerm Emissive = R.Reduce( Material->EmissiveColor, (Diffuse.bNone || Diffuse.bZero) ? SRO_Emissive : SRO_Glow );
	FTerm Opacity = NoTerm();
	if( M.BlendMode == BLEND_Masked )
	{
		Opacity = R.Select( R.Reduce(Material->OpacityMask,SRO_Opacity), 0 );
	}
	else if( M.BlendMode == BLEND_Translucent || M.BlendMode == BLEND_Additive )
	{
		// (an additive material's colour is times its opacity)
		Opacity = R.Select( R.Reduce(Material->Opacity,SRO_Opacity), 0 );
	}
	const FTerm Distortion = (M.BlendMode != BLEND_Opaque && M.BlendMode != BLEND_Masked) ? R.Reduce(Material->Distortion,SRO_Distortion) : NoTerm();
	R.CollectUses( Diffuse, FALSE );
	R.CollectUses( Emissive, FALSE );
	R.CollectUses( Opacity, FALSE );
	UBOOL bFromEmissive = Diffuse.bNone || Diffuse.bZero;
	// (a lit material without a diffuse colour, its emissive at most a channel's glow: its specular term as the colour, a
	// mask at its mean, times the mean of a Phong lobe of its power over every light direction, 1 / (2 (power + 1)))
	M.bSpecularColour = FALSE;
	if( bFromEmissive && !M.bUnlit )
	{
		const FTerm Specular = R.Reduce( Material->SpecularColor, SRO_Diffuse );
		if( FSimpleReducer::IsSpecularBase(Specular) && FSimpleReducer::IsGlowOnly(Emissive) )
		{
			const FLOAT Scale = 1.0f / (2.0f * (R.SpecularPower(Material) + 1.0f));
			const FLOAT MaskMean = Specular.Mask.Sample ? FSimpleReducer::ReadMean(Specular.Mask) : 1.0f;
			Diffuse = Specular;
			if( Specular.Mask.Sample )
			{
				appMemzero( &Diffuse.Mask, sizeof(Diffuse.Mask) );
				Diffuse.Drop( FString(TEXT("mask ")) + R.DescribeRead(Specular.Mask) + TEXT(" at its mean") );
			}
			for( INT C=0; C<3; C++ ) { Diffuse.Const[C] *= MaskMean * Scale; }
			R.CollectUses( Diffuse, FALSE );
			bFromEmissive = FALSE;
			M.bSpecularColour = TRUE;
		}
	}
	const FTerm Colour = bFromEmissive ? Emissive : Diffuse;
	if( bFromEmissive )
	{
		Emissive = NoTerm();
	}
	M.ColourRole = bFromEmissive ? SRO_Emissive : SRO_Diffuse;
	M.bScene = ReadsScene(R,Colour) || ReadsScene(R,Emissive) || ReadsScene(R,Opacity) || (!Distortion.bNone && !Distortion.bZero);
	M.Colour = R.Veto( R.Simplify(Colour,M.ColourRole) );
	M.Emissive = R.Veto( R.Collapse(Emissive,SRO_Emissive) );
	M.Opacity = R.Veto( R.Collapse(Opacity,SRO_Opacity) );
	// (a colour that is one texture's term, and a team colour its reduction left out of a sum or a blend's term)
	M.TeamMask = M.TeamColour = NoTerm();
	if( !M.Colour.bNone && !M.Colour.IsBlend() && M.Colour.Tex.Sample && !M.Colour.Mask.Sample )
	{
		// (the specular as the colour: a team colour among the emissive's glows, beside the glow the emissive keeps)
		if( M.bSpecularColour )
		{
			R.FindTeamColour( Material->EmissiveColor, SRO_Emissive, M.Emissive, M.TeamMask, M.TeamColour );
		}
		else
		{
			R.FindTeamColour( bFromEmissive ? Material->EmissiveColor : Material->DiffuseColor, M.ColourRole, M.Colour, M.TeamMask, M.TeamColour );
		}
	}
}

/** A colour times a direction: its constants make up for the factor's smallness, so its hue at most at full brightness, faded. */
static void ApplyViewFade( FLOAT Fade, FLOAT* Value )
{
	if( Fade > 0.0f )
	{
		const FLOAT Brightest = Max( Max(Value[0], Value[1]), Value[2] );
		const FLOAT Scale = (Brightest > 1.0f ? 1.0f / Brightest : 1.0f) * Fade;
		for( INT C=0; C<3; C++ ) { Value[C] *= Scale; }
	}
}

/**
 * A term times a direction: 1 (the brightness capped), or for light it adds a quarter (a rim's half). A term times
 * a texture it does not draw: 1.
 */
static FLOAT ViewFadeOf( const FTerm& T, UBOOL bAddsLight )
{
	if( T.bNone || (!T.bViewDependent && !T.bFresnel && !T.bTimesDropped) )
	{
		return 0.0f;
	}
	if( !T.bViewDependent && !T.bFresnel )
	{
		return 1.0f;
	}
	return bAddsLight ? (T.bFresnel ? 0.5f : 0.25f) : 1.0f;
}

/** The flat colour of the last rule: the term's tint, else the mean of a texture the material shows, never black. */
static void FallbackColour( FSimpleReducer& R, const FTerm& T, FLOAT Out[3] )
{
	Out[0] = T.Const[0]; Out[1] = T.Const[1]; Out[2] = T.Const[2];
	if( !T.bNone && Out[0] + Out[1] + Out[2] > 0.05f )
	{
		return;
	}
	for( INT Index=0; Index<R.TextureUses.Num(); Index++ )
	{
		FLOAT Mean[3];
		if( (R.TextureUses(Index).Uses & STU_Rgb) && TextureMean(R.TextureUses(Index).Value,Mean) && Mean[0] + Mean[1] + Mean[2] > 0.05f )
		{
			Out[0] = Mean[0]; Out[1] = Mean[1]; Out[2] = Mean[2];
			return;
		}
	}
	Out[0] = Out[1] = Out[2] = 0.5f;
}

static UBOOL TintIsOne( const FSimpleTint& Tint )
{
	return Tint.Constant[0] == 1.0f && Tint.Constant[1] == 1.0f && Tint.Constant[2] == 1.0f && Tint.Vector[0] == INDEX_NONE && Tint.Scalar[0] == INDEX_NONE
		&& (Tint.ViewFade == 0.0f || Tint.ViewFade == 1.0f);
}

FString GetSimpleLookClass( const FSimpleMaterialInfo& Info )
{
	if( Info.bNotDrawn )
	{
		return TEXT("not drawn");
	}
	FString Result;
	#define TAG(Text) { Result += Result.Len() ? FString(TEXT("+")) + TEXT(Text) : FString(TEXT(Text)); }
	if( Info.BlendMode == BLEND_Translucent || Info.BlendMode == BLEND_Additive || Info.BlendMode == BLEND_Modulate ) { TAG("translucent"); }
	if( Info.BlendMode == BLEND_Masked ) { TAG("masked"); }
	const UBOOL bBlend = Info.BlendFactor != SBF_None;
	if( !bBlend && (Info.Base.Texture == INDEX_NONE || Info.Base.Channel != SCH_Rgb || Info.Base.bOneMinus || Info.Base.Offset != 0.0f || !TintIsOne(Info.BaseTint)) ) { TAG("tinted"); }
	if( Info.bVertexColor || Info.bVertexAlphaInColor || Info.bVertexAlpha ) { TAG("vertex colour"); }
	if( bBlend ) { TAG("blend"); }
	if( Info.EmissiveSource != SES_None ) { TAG("emissive"); }
	if( Info.CubeTexture != INDEX_NONE ) { TAG("env map"); }
	const UBOOL bBaseAlpha = Info.AlphaSource == SAS_Texture && Info.AlphaRead.Texture == Info.Base.Texture && Info.AlphaRead.Channel == 3
		&& !Info.AlphaRead.bOneMinus && Info.AlphaRead.Offset == 0.0f && TintIsOne(Info.AlphaTint);
	if( Info.AlphaSource != SAS_One && !bBaseAlpha ) { TAG("alpha"); }
	#undef TAG
	return Result.Len() ? Result : FString(TEXT("plain texture"));
}

static void BuildSimpleMaterialInfo( const FMaterial* Resource, UMaterial* Material, FSimpleMaterialInfo& Info )
{
	InitSimpleMaterialInfo( Info );
	Info.BlendMode = Material->BlendMode;
	Info.bUnlit = Material->LightingModel == MLM_Unlit;
	Info.bTwoSided = Material->TwoSided;

	FSimpleReducer R( Resource, Material );
	FReduced M;
	ReduceMaterial( R, Material, M );

	// The rules.
	INT Fired[SRS_Count];
	for( INT Slot=0; Slot<SRS_Count; Slot++ )
	{
		Fired[Slot] = INDEX_NONE;
		for( INT Index=0; Index<ARRAY_COUNT(GSimpleRules) && Fired[Slot] == INDEX_NONE; Index++ )
		{
			if( GSimpleRules[Index].Slot == Slot && (Slot == SRS_Material || !NotDrawn(Fired[SRS_Material])) && GSimpleRules[Index].Applies(M) )
			{
				Fired[Slot] = Index;
				Info.Rules[Slot] = GSimpleRules[Index].Name;
			}
		}
	}
	FString Lost;
	// (the rules that leave it out: not drawn)
	Info.bNotDrawn = NotDrawn(Fired[SRS_Material]);
	Info.bModulate = Fired[SRS_Material] != INDEX_NONE && GSimpleRules[Fired[SRS_Material]].Applies == RuleSceneModulate;
	Info.bModulatePlusScene = Info.bModulate && M.Colour.bPlusScene;
	Info.bReadsScene = M.bScene;
	const UBOOL bColourIsEmissive = M.ColourRole == SRO_Emissive;
	Info.bColourIsEmissive = bColourIsEmissive;
	Info.OwnBase = (M.bSpecularColour && M.Colour.Tex.Sample) ? M.Colour.Tex.Texture : NULL;
	// The vertex colour the colour (its colour or its alpha) and the opacity are multiplied by.
	const FTerm* ColourTerms[2] = { &M.Colour, NULL };
	if( !M.Colour.bNone && M.Colour.IsBlend() )
	{
		ColourTerms[0] = &R.Pool(M.Colour.BlendA);
		ColourTerms[1] = &R.Pool(M.Colour.BlendB);
	}
	for( INT Index=0; Index<2; Index++ )
	{
		if( ColourTerms[Index] && !ColourTerms[Index]->bNone )
		{
			Info.bVertexColor = Info.bVertexColor || (ColourTerms[Index]->VertexColor >= 0 && ColourTerms[Index]->VertexColor != 3);
			Info.bVertexAlphaInColor = Info.bVertexAlphaInColor || ColourTerms[Index]->VertexColor == 3;
		}
	}
	Info.bVertexAlpha = !M.Opacity.bNone && M.Opacity.VertexColor >= 0;

	if( !Info.bNotDrawn )
	{
		const FString Colour = Info.Rules[SRS_Colour];
		const FTerm& C = M.Colour;
		if( Colour == TEXT("blend") )
		{
			const FTerm& A = R.Pool(C.BlendA);
			const FTerm& B = R.Pool(C.BlendB);
			const FTerm& F = R.Pool(C.BlendFactor);
			Info.Base = R.ToRead( A.Tex, Lost );
			Info.BaseTint = R.ToTint( A, Lost );
			Info.Second = R.ToRead( B.Tex, Lost );
			Info.SecondTint = R.ToTint( B, Lost );
			Info.BlendFactor = C.FactorKind == SFK_Uniform ? SBF_Uniform : C.FactorKind == SFK_Texture ? SBF_Texture : SBF_Vertex;
			Info.FactorTint = R.ToTint( F, Lost );
			if( F.Tex.Sample )
			{
				Info.Factor = R.ToRead( F.Tex, Lost );
			}
			Info.FactorVertexChannel = F.VertexColor >= 0 && F.VertexColor < SCH_Rgb ? F.VertexColor : 0;
			Info.FactorDefault = FSimpleReducer::Typical(F);
		}
		else if( Colour == TEXT("team-mask") )
		{
			// (the colour blended toward the team colour by the mask's channel, times the team colour's brightest component
			// up to one: one left black adds nothing)
			Info.Base = R.ToRead( C.Tex, Lost );
			Info.BaseTint = R.ToTint( C, Lost );
			Info.BlendFactor = SBF_Texture;
			Info.Factor = R.ToRead( M.TeamMask.Tex, Lost );
			Info.SecondTint = R.ToTint( M.TeamColour, Lost );
			FTerm Brightest = M.TeamColour;
			Brightest.Const[0] = Brightest.Const[1] = Brightest.Const[2] = Brightest.Const[3] = 1.0f;
			Brightest.Live[0].Channel = SCH_Brightest;
			Info.FactorTint = R.ToTint( Brightest, Lost );
		}
		else if( Colour == TEXT("texture") || Colour == TEXT("channel") || Colour == TEXT("tint-only") || Colour == TEXT("cube-reflect") )
		{
			Info.Base = R.ToRead( C.Tex, Lost );
			Info.BaseTint = R.ToTint( C, Lost );
			if( C.Mask.Sample && C.Tex.Sample )
			{
				// (the colour times another texture's channel: a blend to black by that channel)
				Info.BlendFactor = SBF_Texture;
				Info.Factor = R.ToRead( C.Mask, Lost );
				Info.Factor.bOneMinus = !Info.Factor.bOneMinus;
				Info.Factor.Offset = -Info.Factor.Offset;
				Info.SecondTint.Constant[0] = Info.SecondTint.Constant[1] = Info.SecondTint.Constant[2] = 0.0f;
			}
			if( Colour == TEXT("cube-reflect") )
			{
				// (the cube drawn in the reflection, times the tint, but on a translucent material or one that reads the scene
				// behind it: water, a sheet of the cube's mean colour. Where a program cannot reflect: the mean too)
				Info.CubeTexture = R.SlotOf( C.Cube, TRUE );
				Info.ReflectTint = Info.BaseTint;
				Info.bReflects = Info.CubeTexture != INDEX_NONE && !M.bScene && M.BlendMode != BLEND_Translucent && C.Cube.Sample && R.ReadsReflectionVector( C.Cube.Sample->Coordinates.Expression );
				Info.CubeAxes[0] = C.Cube.TilingU;
				Info.CubeAxes[1] = C.Cube.TilingV;
				Info.CubeAxes[2] = 1.0f;
				FLOAT Mean[3];
				if( !TextureMean( C.Cube.Value, Mean ) )
				{
					Mean[0] = Mean[1] = Mean[2] = 0.5f;
				}
				for( INT Channel=0; Channel<3; Channel++ ) { Info.BaseTint.Constant[Channel] *= Mean[Channel]; }
			}
		}
		else
		{
			FallbackColour( R, C, Info.BaseTint.Constant );
		}
		const UBOOL bAddsLight = M.BlendMode == BLEND_Additive;
		const FTerm& ShownA = C.IsBlend() ? R.Pool(C.BlendA) : C;
		Info.BaseTint.ViewFade = ViewFadeOf( (ShownA.bViewDependent || ShownA.bFresnel || ShownA.bTimesDropped) ? ShownA : C, bAddsLight );
		Info.SecondTint.ViewFade = C.IsBlend() ? ViewFadeOf( R.Pool(C.BlendB), bAddsLight ) : 0.0f;
		Info.ReflectTint.ViewFade = Info.BaseTint.ViewFade;
		Info.BaseTexture = Info.Base.Texture != INDEX_NONE ? Info.Base.Texture : Info.Second.Texture;
		// (for a program without the base texture: its mean times the tint's constant)
		const FTerm& Shown = C.IsBlend() ? R.Pool(C.BlendA) : C;
		if( !Shown.Tex.Sample || !TextureMean(Shown.Tex.Value,Info.MeanColour) )
		{
			FallbackColour( R, C, Info.MeanColour );
		}
		else
		{
			for( INT Channel=0; Channel<3; Channel++ ) { Info.MeanColour[Channel] *= Shown.Const[Channel]; }
		}
		ApplyViewFade( Info.BaseTint.ViewFade, Info.MeanColour );

		const FString Emissive = Info.Rules[SRS_Emissive];
		if( Emissive == TEXT("emissive-texture") || Emissive == TEXT("emissive-channel") || Emissive == TEXT("emissive-tint") )
		{
			Info.EmissiveSource = Emissive == TEXT("emissive-tint") ? SES_Constant : SES_Texture;
			Info.EmissiveRead = R.ToRead( M.Emissive.Tex, Lost );
			Info.EmissiveTint = R.ToTint( M.Emissive, Lost );
			Info.EmissiveTint.ViewFade = ViewFadeOf( M.Emissive, TRUE );
			if( M.Emissive.Mask.Sample )
			{
				Info.EmissiveMask = R.ToRead( M.Emissive.Mask, Lost );
			}
			if( Info.EmissiveSource == SES_Texture && Info.EmissiveRead.Texture == INDEX_NONE )
			{
				Info.EmissiveSource = SES_None;
			}
			if( Info.EmissiveSource == SES_Texture && Info.EmissiveRead.Channel == SCH_Luminance )
			{
				// (the programs read no luminance for the emissive: the texture's colour, each channel's tint scaled to the read's mean)
				FLOAT Mean[3];
				if( TextureMean(M.Emissive.Tex.Value,Mean) )
				{
					const FLOAT Read = FSimpleReducer::ReadMean( M.Emissive.Tex );
					for( INT C=0; C<3; C++ ) { Info.EmissiveTint.Constant[C] *= Clamp( Read / Max(Mean[C],1.0f / 255.0f), 0.0f, 16.0f ); }
				}
				Info.EmissiveRead.Channel = SCH_Rgb;
				Info.EmissiveRead.bOneMinus = FALSE;
				Info.EmissiveRead.Offset = 0.0f;
			}
		}

		const FString Opacity = Info.Rules[SRS_Opacity];
		if( Opacity == TEXT("opacity-channel") || (Opacity == TEXT("opacity-view-faded") && M.Opacity.Tex.Sample) )
		{
			Info.AlphaSource = SAS_Texture;
			Info.AlphaRead = R.ToRead( M.Opacity.Tex, Lost );
			Info.AlphaTint = R.ToTint( M.Opacity, Lost );
			if( Info.AlphaRead.Texture == INDEX_NONE )
			{
				Info.AlphaSource = SAS_Constant;
			}
		}
		else if( Opacity == TEXT("opacity-view-faded") )
		{
			Info.AlphaSource = SAS_Constant;
			Info.AlphaTint = R.ToTint( M.Opacity, Lost );
		}
		else if( Opacity == TEXT("opacity-tint") || Opacity == TEXT("opacity-vertex") )
		{
			Info.AlphaSource = SAS_Constant;
			Info.AlphaTint = R.ToTint( M.Opacity, Lost );
		}
		else if( Opacity == TEXT("opacity-default") )
		{
			Info.AlphaSource = SAS_Constant;
			Info.AlphaTint.Constant[0] = Info.AlphaTint.Constant[1] = Info.AlphaTint.Constant[2] = Info.AlphaTint.Constant[3] = 0.5f;
		}
		else if( Opacity == TEXT("opacity-revealed") )
		{
			// (the mask left out: alpha one, whatever the colour's texture holds in its alpha)
			Info.AlphaSource = SAS_Constant;
		}
		else if( Opacity == TEXT("opacity-water-sheet") )
		{
			// (a sheet of the water's colour that shows some of what is under it, whatever the material's own opacity)
			Info.AlphaSource = SAS_Constant;
			Info.AlphaTint.Constant[0] = Info.AlphaTint.Constant[1] = Info.AlphaTint.Constant[2] = Info.AlphaTint.Constant[3] = 0.5f;
		}
		if( M.Opacity.bTimesDropped && Info.AlphaSource != SAS_One && Opacity != TEXT("opacity-water-sheet") && Opacity != TEXT("opacity-revealed") )
		{
			// (an opacity times a texture it does not draw: at most opaque by its own read)
			Info.AlphaTint.ViewFade = 1.0f;
		}
		if( Opacity == TEXT("opacity-view-faded") )
		{
			// (a rim or a camera angle shows most of the surface faint: a quarter of the rest, a rim's half included)
			const FLOAT Fade = M.Opacity.bFresnel ? 0.5f : 0.25f;
			for( INT C=0; C<4; C++ ) { Info.AlphaTint.Constant[C] *= Fade; }
		}
		if( M.BlendMode == BLEND_Translucent && M.Opacity.bDepthFade && (M.Opacity.bViewDependent || M.Opacity.bFresnel)
		&&	Info.AlphaSource != SAS_One && Opacity != TEXT("opacity-water-sheet") )
		{
			// (a soft sheet, faded by depth where it meets what is behind it and by the view, neither of which the programs
			// draw: a quarter of its opacity)
			for( INT C=0; C<4; C++ ) { Info.AlphaTint.Constant[C] *= 0.25f; }
		}
		Info.bVertexAlpha = Info.bVertexAlpha && Info.AlphaSource != SAS_One && Opacity != TEXT("opacity-revealed");
	}

	// The census: what must never be drawn.
	GSimpleMaterialCounters[SMC_Described]++;
	GSimpleMaterialCounters[SMC_VetoedNormal] += R.NumVetoedNormal;
	GSimpleMaterialCounters[SMC_VetoedMask] += R.NumVetoedMask;
	if( Info.bNotDrawn )
	{
		GSimpleMaterialCounters[SMC_NotDrawn]++;
	}
	else
	{
		const FTerm* Shown[3] = { NULL, NULL, &M.Emissive };
		if( M.Colour.IsBlend() ) { Shown[0] = &R.Pool(M.Colour.BlendA); Shown[1] = &R.Pool(M.Colour.BlendB); } else { Shown[0] = &M.Colour; }
		for( INT Index=0; Index<3; Index++ )
		{
			if( Shown[Index] && !Shown[Index]->bNone && Shown[Index]->Tex.Sample )
			{
				GSimpleMaterialCounters[SMC_NormalAsColour] += R.IsNormalMap(Shown[Index]->Tex) ? 1 : 0;
				GSimpleMaterialCounters[SMC_MaskAsRgb] += Shown[Index]->Tex.Channel == SCH_Rgb && R.IsMask(Shown[Index]->Tex) ? 1 : 0;
			}
		}
		if( M.bScene && !Info.bModulate && (M.BlendMode == BLEND_Opaque || M.BlendMode == BLEND_Masked || (M.BlendMode == BLEND_Translucent && FString(Info.Rules[SRS_Opacity]) == TEXT("opaque"))) )
		{
			GSimpleMaterialCounters[SMC_SceneOpaque]++;
		}
	}

	// -simplelog: the rules that fired, what each input became, what was dropped.
	static const UBOOL bLog = ParseParam(appCmdLine(),TEXT("simplelog"));
	if( bLog )
	{
		const FString Team = M.TeamMask.bNone ? FString() : FString(TEXT(", team ")) + FSimpleReducer::DescribeRead(M.TeamMask.Tex) + TEXT(" x ") + R.Describe(M.TeamColour);
		debugf(TEXT("Simple material %s: look %s; rules %s %s %s %s; colour %s%s%s; emissive %s; opacity %s; vertex colour %s%s%s"),
			*Material->GetPathName(),*GetSimpleLookClass(Info),Info.Rules[SRS_Material],Info.Rules[SRS_Colour],Info.Rules[SRS_Emissive],Info.Rules[SRS_Opacity],
			*R.Describe(M.Colour),*Team,bColourIsEmissive ? TEXT(" (emissive)") : TEXT(""),*R.Describe(M.Emissive),*R.Describe(M.Opacity),
			Info.bVertexColor ? TEXT("rgb ") : TEXT(""),Info.bVertexAlphaInColor ? TEXT("alpha-in-colour ") : TEXT(""),Info.bVertexAlpha ? TEXT("alpha") : TEXT("-"));
		FString Dropped = M.Colour.Dropped;
		if( M.Emissive.Dropped.Len() ) { Dropped += FString(TEXT("; emissive: ")) + M.Emissive.Dropped; }
		if( M.Opacity.Dropped.Len() ) { Dropped += FString(TEXT("; opacity: ")) + M.Opacity.Dropped; }
		if( Dropped.Len() || Lost.Len() || R.Unreduced.Len() )
		{
			debugf(TEXT("  dropped: %s%s%s%s"),*Dropped,*Lost,R.Unreduced.Len() ? TEXT("; reduced to their dominant input: ") : TEXT(""),*R.Unreduced);
		}
	}
}

UTexture* GetSimpleBaseTexture( UMaterial* Material )
{
	if( !Material )
	{
		return NULL;
	}
	FSimpleReducer R( NULL, Material );
	FReduced M;
	ReduceMaterial( R, Material, M );
	const FTerm& C = M.Colour;
	if( C.bNone )
	{
		return NULL;
	}
	if( C.IsBlend() )
	{
		const FTerm& A = R.Pool(C.BlendA);
		return A.Tex.Sample ? A.Tex.Texture : R.Pool(C.BlendB).Tex.Texture;
	}
	return C.Tex.Sample ? C.Tex.Texture : NULL;
}

void GetSimpleTintValue( const FSimpleTint& Tint, const FLOAT (*PixelConstants)[4], const SWORD* VectorRegisters, const SWORD* ScalarRegisters, FLOAT* OutValue )
{
	for( INT C=0; C<4; C++ ) { OutValue[C] = Tint.Constant[C]; }
	for( INT Index=0; Index<2; Index++ )
	{
		if( Tint.Vector[Index] != INDEX_NONE && VectorRegisters[Index] >= 0 )
		{
			const FLOAT* Register = PixelConstants[VectorRegisters[Index]];
			const BYTE Channel = Tint.VectorChannel[Index];
			const FLOAT Brightest = Clamp( Max(Max(Register[0],Register[1]),Register[2]), 0.0f, 1.0f );
			for( INT C=0; C<4; C++ ) { OutValue[C] *= Channel == SCH_Rgb ? Register[C] : Channel == SCH_Brightest ? Brightest : Register[Channel]; }
		}
		if( Tint.Scalar[Index] != INDEX_NONE && ScalarRegisters[Index] >= 0 )
		{
			const FLOAT Value = PixelConstants[ScalarRegisters[Index]][0];
			for( INT C=0; C<4; C++ ) { OutValue[C] *= Value; }
		}
	}
	ApplyViewFade( Tint.ViewFade, OutValue );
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
			InitSimpleMaterialInfo( Entry->Info );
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
		appStrncpy( Entry->Info.Name, *Material->GetFriendlyName(), ARRAY_COUNT(Entry->Info.Name) );
		Entries.Set( Material, Entry );
	}
	return Entry->bValid ? &Entry->Info : NULL;
}
