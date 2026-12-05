/*=============================================================================
	D3D9ToGLSL.cpp: translates Direct3D 9 shader model 3 bytecode to GLSL.
=============================================================================*/

#include "D3D9ToGLSL.h"

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/*-----------------------------------------------------------------------------
	FGLSLText.
-----------------------------------------------------------------------------*/

FGLSLText::~FGLSLText()
{
	free( Data );
}

void FGLSLText::Append( const char* Text )
{
	const int Count = (int)strlen( Text );
	if( Len + Count + 1 > Cap )
	{
		Cap = (Len + Count + 1) * 2 + 256;
		Data = (char*)realloc( Data, Cap );
	}
	memcpy( Data + Len, Text, Count + 1 );
	Len += Count;
}

void FGLSLText::Appendf( const char* Format, ... )
{
	char Buffer[1024];
	va_list Args;
	va_start( Args, Format );
	const int Count = vsnprintf( Buffer, sizeof(Buffer), Format, Args );
	va_end( Args );
	if( Count < (int)sizeof(Buffer) )
	{
		Append( Buffer );
	}
	else
	{
		// longer than the stack buffer: format again into a buffer of the right size
		char* Long = (char*)malloc( Count + 1 );
		va_start( Args, Format );
		vsnprintf( Long, Count + 1, Format, Args );
		va_end( Args );
		Append( Long );
		free( Long );
	}
}

/*-----------------------------------------------------------------------------
	The bytecode's vocabulary (d3d9types.h: D3DSHADER_INSTRUCTION_OPCODE_TYPE, D3DSHADER_PARAM_REGISTER_TYPE).
-----------------------------------------------------------------------------*/

enum
{
	OP_NOP = 0, OP_MOV = 1, OP_ADD = 2, OP_SUB = 3, OP_MAD = 4, OP_MUL = 5, OP_RCP = 6, OP_RSQ = 7, OP_DP3 = 8,
	OP_DP4 = 9, OP_MIN = 10, OP_MAX = 11, OP_SLT = 12, OP_SGE = 13, OP_EXP = 14, OP_LOG = 15, OP_LRP = 18,
	OP_FRC = 19, OP_RET = 28, OP_DCL = 31, OP_POW = 32, OP_ABS = 35, OP_NRM = 36, OP_SINCOS = 37, OP_REP = 38,
	OP_ENDREP = 39, OP_IF = 40, OP_IFC = 41, OP_ELSE = 42, OP_ENDIF = 43, OP_BREAK = 44, OP_BREAKC = 45,
	OP_MOVA = 46, OP_DEFB = 47, OP_DEFI = 48, OP_TEXKILL = 65, OP_TEX = 66, OP_DEF = 81, OP_CMP = 88,
	OP_DP2ADD = 90, OP_DSX = 91, OP_DSY = 92, OP_TEXLDD = 93, OP_TEXLDL = 95,
	OP_END = 0xFFFF, OP_COMMENT = 0xFFFE
};

enum
{
	RT_TEMP = 0, RT_INPUT = 1, RT_CONST = 2, RT_ADDR = 3, RT_RASTOUT = 4, RT_ATTROUT = 5, RT_OUTPUT = 6,
	RT_CONSTINT = 7, RT_COLOROUT = 8, RT_DEPTHOUT = 9, RT_SAMPLER = 10, RT_CONSTBOOL = 14, RT_LOOP = 15,
	RT_MISC = 17
};

enum
{
	USAGE_POSITION = 0, USAGE_BLENDWEIGHT = 1, USAGE_BLENDINDICES = 2, USAGE_NORMAL = 3, USAGE_TEXCOORD = 5,
	USAGE_TANGENT = 6, USAGE_BINORMAL = 7, USAGE_COLOR = 10
};

enum { SAMPLER_2D = 2, SAMPLER_CUBE = 3, SAMPLER_SHADOW = 100 };

/** Source modifiers (D3DSHADER_PARAM_SRCMOD_TYPE). */
enum { SRCMOD_NONE = 0, SRCMOD_NEG = 1, SRCMOD_ABS = 11, SRCMOD_ABSNEG = 12 };

static inline unsigned int RegType( unsigned int Token )	{ return ((Token >> 28) & 7) | ((Token >> 8) & 0x18); }
static inline unsigned int RegNum( unsigned int Token )		{ return Token & 0x7FF; }
static inline unsigned int WriteMask( unsigned int Token )	{ return (Token >> 16) & 15; }
static inline int CountBits( unsigned int Mask )			{ int N = 0; for( ; Mask; Mask >>= 1 ) { N += Mask & 1; } return N; }

int D3D9ToGLSL_AttribLocation( unsigned int Usage, unsigned int UsageIndex )
{
	switch( Usage )
	{
		case USAGE_POSITION:		return UsageIndex == 0 ? GLSL_ATTRIB_Position : -1;
		case USAGE_BLENDWEIGHT:		return UsageIndex == 0 ? GLSL_ATTRIB_BlendWeight : -1;
		case USAGE_BLENDINDICES:	return UsageIndex == 0 ? GLSL_ATTRIB_BlendIndices : -1;
		case USAGE_NORMAL:			return UsageIndex == 0 ? GLSL_ATTRIB_Normal : -1;
		case USAGE_COLOR:			return UsageIndex < 2 ? GLSL_ATTRIB_Color0 + (int)UsageIndex : -1;
		case USAGE_TANGENT:			return UsageIndex == 0 ? GLSL_ATTRIB_Tangent : -1;
		case USAGE_BINORMAL:		return UsageIndex == 0 ? GLSL_ATTRIB_Binormal : -1;
		case USAGE_TEXCOORD:		return UsageIndex < 8 ? GLSL_ATTRIB_TexCoord0 + (int)UsageIndex : -1;
		default:					return -1;
	}
}

/** The varying slot of a semantic that goes from the vertex to the pixel shader, or -1. */
static int VaryingSlot( unsigned int Usage, unsigned int UsageIndex )
{
	if( Usage == USAGE_TEXCOORD && UsageIndex < 8 )
	{
		return (int)UsageIndex;
	}
	if( Usage == USAGE_COLOR && UsageIndex < 2 )
	{
		return 8 + (int)UsageIndex;
	}
	return -1;
}

static const char* GVaryingNames[GLSL_NUM_VARYINGS] =
{
	"vTC0", "vTC1", "vTC2", "vTC3", "vTC4", "vTC5", "vTC6", "vTC7", "vCol0", "vCol1"
};

/** Writes a float so that GLSL reads back the same bits. */
static void FormatFloat( char* Buffer, int Size, float Value )
{
	if( isnan( Value ) || isinf( Value ) )
	{
		unsigned int Bits;
		memcpy( &Bits, &Value, 4 );
		snprintf( Buffer, Size, "intBitsToFloat(int(0x%08xu))", Bits );
		return;
	}
	snprintf( Buffer, Size, "%.9g", Value );
	if( !strpbrk( Buffer, ".e" ) )
	{
		strncat( Buffer, ".0", Size - strlen( Buffer ) - 1 );
	}
}

/*-----------------------------------------------------------------------------
	The translator.
-----------------------------------------------------------------------------*/

enum { MAX_REGS = 32, MAX_DEFS = 512, MAX_OPERANDS = 5 };
/** Temporaries: Direct3D has 32; bytecode compiled by vkd3d for this renderer may use more (Thirdparty/vkd3d/ut3/config.h). */
enum { MAX_TEMPS = 256 };

/** A register operand: its token, and the token of the address register when it is indexed. */
struct FOperand
{
	unsigned int	Token;
	unsigned int	Relative;
	bool			bRelative;
};

struct FTranslator
{
	const unsigned int*	Tokens;
	int					NumTokens;
	bool				bVS;
	FD3D9ToGLSLShader&	Out;

	/** The statements of the shader's code. */
	FGLSLText			Body;
	int					Indent;

	// What the declarations say.
	bool				TempUsed[MAX_TEMPS];
	int					InputSlot[MAX_REGS];		// vertex: attribute location of v#; pixel: varying slot of v#
	int					OutputSlot[MAX_REGS];		// vertex: varying slot of o#, -2 for the position, -1 undeclared
	int					SamplerKind[16];
	/** 2D samplers that are to be shadow samplers (the caller says which: the code does not) */
	unsigned int		ShadowSamplers;
	int					NumDefs;
	int					DefReg[MAX_DEFS];
	float				DefValue[MAX_DEFS][4];
	bool				DefIntSet[16];
	int					DefInt[16][4];

	// What the code uses.
	bool				bAddressRegister;
	bool				bRelative;
	bool				bVFace;
	bool				bColorOut;
	int					MaxConstant;
	int					RepDepth;

	FTranslator( const unsigned int* InTokens, int InNumTokens, FD3D9ToGLSLShader& InOut )
	:	Tokens(InTokens), NumTokens(InNumTokens), bVS(false), Out(InOut), Indent(1), ShadowSamplers(0), NumDefs(0)
	,	bAddressRegister(false), bRelative(false), bVFace(false), bColorOut(false), MaxConstant(-1), RepDepth(0)
	{
		memset( TempUsed, 0, sizeof(TempUsed) );
		memset( DefIntSet, 0, sizeof(DefIntSet) );
		memset( SamplerKind, 0, sizeof(SamplerKind) );
		for( int Index=0; Index<MAX_REGS; Index++ )
		{
			InputSlot[Index] = -1;
			OutputSlot[Index] = -1;
		}
	}

	bool Fail( const char* Format, ... )
	{
		if( !Out.Error[0] )
		{
			va_list Args;
			va_start( Args, Format );
			vsnprintf( Out.Error, sizeof(Out.Error), Format, Args );
			va_end( Args );
		}
		return false;
	}
	bool Failed() const { return Out.Error[0] != 0; }

	int FindDef( int Reg ) const
	{
		for( int Index=0; Index<NumDefs; Index++ )
		{
			if( DefReg[Index] == Reg )
			{
				return Index;
			}
		}
		return -1;
	}

	/** Reads the constant table (the comment the compiler leaves) for how far the float registers reach. */
	void ReadConstantTable( const unsigned int* Comment, int NumCommentTokens )
	{
		if( NumCommentTokens < 8 || Comment[0] != 0x42415443 /* "CTAB" */ )
		{
			return;
		}
		const unsigned char* Table = (const unsigned char*)(Comment + 1);
		const int TableSize = (NumCommentTokens - 1) * 4;
		const unsigned int NumConstants = Comment[1 + 3];
		const unsigned int InfoOffset = Comment[1 + 4];
		for( unsigned int Index=0; Index<NumConstants; Index++ )
		{
			const unsigned int Offset = InfoOffset + Index * 20;
			if( (int)(Offset + 20) > TableSize )
			{
				break;
			}
			unsigned short Set, First, Count;
			memcpy( &Set, Table + Offset + 4, 2 );
			memcpy( &First, Table + Offset + 6, 2 );
			memcpy( &Count, Table + Offset + 8, 2 );
			if( Set == 2 /* float registers */ && (int)(First + Count) - 1 > MaxConstant )
			{
				MaxConstant = First + Count - 1;
			}
		}
	}

	/** Splits the parameter tokens of an instruction into operands. */
	int ReadOperands( const unsigned int* Params, int NumParams, FOperand* Operands )
	{
		int Count = 0;
		for( int Index=0; Index<NumParams && Count<MAX_OPERANDS; Count++ )
		{
			Operands[Count].Token = Params[Index++];
			Operands[Count].bRelative = (Operands[Count].Token & 0x2000) != 0 && Index < NumParams;
			Operands[Count].Relative = Operands[Count].bRelative ? Params[Index++] : 0;
		}
		return Count;
	}

	/** First pass: declarations and constants defined in the code. */
	bool ReadDeclarations()
	{
		for( int Index=1; Index<NumTokens; )
		{
			const unsigned int Token = Tokens[Index];
			if( (Token & 0xFFFF) == OP_COMMENT )
			{
				const int Length = (Token >> 16) & 0x7FFF;
				ReadConstantTable( Tokens + Index + 1, Length );
				Index += 1 + Length;
				continue;
			}
			if( Token == OP_END )
			{
				return true;
			}
			const unsigned int Op = Token & 0xFFFF;
			const int Length = (Token >> 24) & 15;
			const unsigned int* Params = Tokens + Index + 1;
			if( Index + 1 + Length > NumTokens )
			{
				return Fail( "instruction runs past the end of the code" );
			}
			if( Op == OP_DCL && Length == 2 )
			{
				const unsigned int UsageToken = Params[0];
				const unsigned int Type = RegType( Params[1] );
				const unsigned int Num = RegNum( Params[1] );
				const unsigned int Usage = UsageToken & 31;
				const unsigned int UsageIndex = (UsageToken >> 16) & 15;
				if( Type == RT_SAMPLER && Num < 16 )
				{
					const int Kind = (UsageToken >> 27) & 15;
					if( Kind != SAMPLER_2D && Kind != SAMPLER_CUBE )
					{
						return Fail( "sampler s%u is of kind %d (2D and cube are covered)", Num, Kind );
					}
					SamplerKind[Num] = Kind;
					Out.SamplerMask |= 1u << Num;
					if( Kind == SAMPLER_CUBE )
					{
						Out.CubeSamplerMask |= 1u << Num;
					}
					else if( ShadowSamplers & (1u << Num) )
					{
						SamplerKind[Num] = SAMPLER_SHADOW;
						Out.ShadowSamplerMask |= 1u << Num;
					}
				}
				else if( Type == RT_INPUT && Num < MAX_REGS )
				{
					const int Slot = bVS ? D3D9ToGLSL_AttribLocation( Usage, UsageIndex ) : VaryingSlot( Usage, UsageIndex );
					if( Slot < 0 )
					{
						return Fail( "input v%u has usage %u index %u", Num, Usage, UsageIndex );
					}
					InputSlot[Num] = Slot;
					if( bVS )
					{
						Out.AttribMask |= 1u << Slot;
					}
					else
					{
						Out.VaryingMask |= 1u << Slot;
					}
				}
				else if( Type == RT_OUTPUT && bVS && Num < MAX_REGS )
				{
					if( Usage == USAGE_POSITION && UsageIndex == 0 )
					{
						OutputSlot[Num] = -2;
					}
					else
					{
						const int Slot = VaryingSlot( Usage, UsageIndex );
						if( Slot < 0 )
						{
							return Fail( "output o%u has usage %u index %u", Num, Usage, UsageIndex );
						}
						OutputSlot[Num] = Slot;
						Out.VaryingMask |= 1u << Slot;
					}
				}
				else if( Type == RT_MISC && !bVS && Num == 1 )
				{
					bVFace = true;
				}
				else
				{
					return Fail( "declaration of register type %u number %u", Type, Num );
				}
			}
			else if( Op == OP_DEF && Length == 5 )
			{
				if( NumDefs >= MAX_DEFS )
				{
					return Fail( "more than %d constants defined in the code", MAX_DEFS );
				}
				DefReg[NumDefs] = RegNum( Params[0] );
				memcpy( DefValue[NumDefs], Params + 1, 16 );
				NumDefs++;
			}
			else if( Op == OP_DEFI && Length == 5 )
			{
				const unsigned int Num = RegNum( Params[0] );
				if( Num >= 16 )
				{
					return Fail( "integer constant i%u", Num );
				}
				DefIntSet[Num] = true;
				memcpy( DefInt[Num], Params + 1, 16 );
			}
			else if( Op == OP_DEFB )
			{
				return Fail( "bool constant defined in the code" );
			}
			Index += 1 + Length;
		}
		return true;
	}

	void Line()
	{
		for( int Index=0; Index<Indent; Index++ )
		{
			Body.Append( "\t" );
		}
	}

	/** Writes the register an operand names, as a four-component value. */
	bool WriteRegister( FGLSLText& Text, const FOperand& Operand )
	{
		const unsigned int Type = RegType( Operand.Token );
		const unsigned int Num = RegNum( Operand.Token );
		switch( Type )
		{
			case RT_TEMP:
				if( Num >= MAX_TEMPS )
				{
					return Fail( "temporary r%u", Num );
				}
				TempUsed[Num] = true;
				Text.Appendf( "r%u", Num );
				return true;

			case RT_INPUT:
				if( Num >= MAX_REGS || InputSlot[Num] < 0 )
				{
					return Fail( "input v%u is not declared", Num );
				}
				if( bVS )
				{
					Text.Appendf( "in_%d", InputSlot[Num] );
				}
				else
				{
					Text.Appendf( "v%u", Num );
				}
				return true;

			case RT_CONST:
				if( Operand.bRelative )
				{
					if( !bVS || RegType( Operand.Relative ) != RT_ADDR )
					{
						return Fail( "constant indexed by register type %u", RegType( Operand.Relative ) );
					}
					bRelative = true;
					bAddressRegister = true;
					// relc() looks among the constants defined in the code first
					Text.Appendf( "relc(A0.%c + %u)", "xyzw"[(Operand.Relative >> 16) & 3], Num );
					return true;
				}
				if( FindDef( Num ) >= 0 )
				{
					Text.Appendf( "c%u", Num );
					return true;
				}
				if( (int)Num > MaxConstant )
				{
					MaxConstant = Num;
				}
				Text.Appendf( bVS ? "vc[%u]" : "pc[%u]", Num );
				return true;

			case RT_MISC:
				if( bVS || Num != 1 )
				{
					return Fail( "register of the misc type, number %u (vFace is covered)", Num );
				}
				bVFace = true;
				Text.Append( "vFace" );
				return true;

			case RT_OUTPUT:		// (RT_TEXCRDOUT has the same number)
				if( !bVS || Num >= MAX_REGS || OutputSlot[Num] == -1 )
				{
					return Fail( "output o%u is not declared", Num );
				}
				Text.Appendf( "o%u", Num );
				return true;

			case RT_COLOROUT:
				if( bVS || Num != 0 )
				{
					return Fail( "colour output %u (one render target is covered)", Num );
				}
				bColorOut = true;
				Text.Append( "oC0" );
				return true;

			case RT_DEPTHOUT:
				if( bVS )
				{
					return Fail( "depth output in a vertex shader" );
				}
				Out.bWritesDepth = true;
				Text.Append( "oDepth" );
				return true;

			default:
				return Fail( "register type %u", Type );
		}
	}

	/** Writes a source operand, taking the components its swizzle gives for the listed positions. */
	bool WriteSource( FGLSLText& Text, const FOperand& Operand, const int* Positions, int NumPositions )
	{
		const unsigned int Modifier = (Operand.Token >> 24) & 15;
		const unsigned int Swizzle = (Operand.Token >> 16) & 255;
		switch( Modifier )
		{
			case SRCMOD_NONE:	break;
			case SRCMOD_NEG:	Text.Append( "(-" ); break;
			case SRCMOD_ABS:	Text.Append( "abs(" ); break;
			case SRCMOD_ABSNEG:	Text.Append( "(-abs(" ); break;
			default:			return Fail( "source modifier %u", Modifier );
		}
		if( !WriteRegister( Text, Operand ) )
		{
			return false;
		}
		char Components[5];
		bool bIdentity = NumPositions == 4;
		for( int Index=0; Index<NumPositions; Index++ )
		{
			const int Component = (Swizzle >> (Positions[Index] * 2)) & 3;
			Components[Index] = "xyzw"[Component];
			bIdentity = bIdentity && Component == Index;
		}
		Components[NumPositions] = 0;
		if( !bIdentity )
		{
			Text.Appendf( ".%s", Components );
		}
		switch( Modifier )
		{
			case SRCMOD_NEG:	Text.Append( ")" ); break;
			case SRCMOD_ABS:	Text.Append( ")" ); break;
			case SRCMOD_ABSNEG:	Text.Append( "))" ); break;
			default:			break;
		}
		return true;
	}

	/** A source operand's components for the positions of a write mask. */
	bool SourceMasked( FGLSLText& Text, const FOperand& Operand, unsigned int Mask )
	{
		int Positions[4];
		int NumPositions = 0;
		for( int Index=0; Index<4; Index++ )
		{
			if( Mask & (1u << Index) )
			{
				Positions[NumPositions++] = Index;
			}
		}
		return WriteSource( Text, Operand, Positions, NumPositions );
	}

	/** A source operand's first Count components. */
	bool SourceFirst( FGLSLText& Text, const FOperand& Operand, int Count )
	{
		static const int Positions[4] = { 0, 1, 2, 3 };
		return WriteSource( Text, Operand, Positions, Count );
	}

	/** One component of a source operand, by position. */
	bool SourceAt( FGLSLText& Text, const FOperand& Operand, int Position )
	{
		return WriteSource( Text, Operand, &Position, 1 );
	}

	/**
	 * Writes "destination = value;" for a value that has one component per bit of the write mask, or is a scalar.
	 */
	bool Assign( const FOperand& Dest, const char* Value, bool bScalar )
	{
		const unsigned int Mask = WriteMask( Dest.Token );
		const int NumComponents = CountBits( Mask );
		if( NumComponents == 0 )
		{
			return Fail( "empty write mask" );
		}
		if( Dest.bRelative )
		{
			return Fail( "indexed destination" );
		}
		if( (Dest.Token >> 24) & 15 )
		{
			return Fail( "result shift" );
		}
		const unsigned int Type = RegType( Dest.Token );
		if( Type != RT_TEMP && Type != RT_OUTPUT && Type != RT_COLOROUT && Type != RT_DEPTHOUT )
		{
			return Fail( "destination register type %u", Type );
		}

		Line();
		if( !WriteRegister( Body, Dest ) )
		{
			return false;
		}
		if( Mask != 15 )
		{
			char Components[5];
			int Count = 0;
			for( int Index=0; Index<4; Index++ )
			{
				if( Mask & (1u << Index) )
				{
					Components[Count++] = "xyzw"[Index];
				}
			}
			Components[Count] = 0;
			Body.Appendf( ".%s", Components );
		}
		Body.Append( " = " );
		const bool bSaturate = ((Dest.Token >> 20) & 1) != 0;		// partial precision and centroid change nothing here
		if( bSaturate )
		{
			Body.Append( "clamp(" );
		}
		if( bScalar && NumComponents > 1 )
		{
			Body.Appendf( "vec%d(%s)", NumComponents, Value );
		}
		else
		{
			Body.Append( Value );
		}
		Body.Append( bSaturate ? ", 0.0, 1.0);\n" : ";\n" );
		return true;
	}

	/** Second pass: the instructions. */
	bool TranslateCode()
	{
		for( int Index=1; Index<NumTokens; )
		{
			const unsigned int Token = Tokens[Index];
			if( (Token & 0xFFFF) == OP_COMMENT )
			{
				Index += 1 + ((Token >> 16) & 0x7FFF);
				continue;
			}
			if( Token == OP_END )
			{
				break;
			}
			const unsigned int Op = Token & 0xFFFF;
			const unsigned int Control = (Token >> 16) & 255;
			const int Length = (Token >> 24) & 15;
			FOperand P[MAX_OPERANDS];
			memset( P, 0, sizeof(P) );
			const int NumOperands = ReadOperands( Tokens + Index + 1, Length, P );
			Index += 1 + Length;

			if( Op == OP_DCL || Op == OP_DEF || Op == OP_DEFI || Op == OP_NOP )
			{
				continue;
			}
			Out.NumInstructions++;

			// The write mask of the destination decides how many components the sources give.
			const unsigned int Mask = NumOperands ? WriteMask( P[0].Token ) : 0;
			const int NumComponents = CountBits( Mask );
			FGLSLText A, B, C, E;

#define NEED_OPERANDS(n) if( NumOperands != (n) ) { return Fail( "opcode %u with %d operands", Op, NumOperands ); }

			switch( Op )
			{
				case OP_MOV:
					NEED_OPERANDS(2);
					if( !SourceMasked( A, P[1], Mask ) || !Assign( P[0], *A, false ) ) { return false; }
					break;

				case OP_ADD:
				case OP_SUB:
				case OP_MUL:
					NEED_OPERANDS(3);
					if( !SourceMasked( A, P[1], Mask ) || !SourceMasked( B, P[2], Mask ) ) { return false; }
					E.Appendf( "(%s %c %s)", *A, Op == OP_ADD ? '+' : Op == OP_SUB ? '-' : '*', *B );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_MAD:
					NEED_OPERANDS(4);
					if( !SourceMasked( A, P[1], Mask ) || !SourceMasked( B, P[2], Mask ) || !SourceMasked( C, P[3], Mask ) ) { return false; }
					E.Appendf( "(%s * %s + %s)", *A, *B, *C );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_MIN:
				case OP_MAX:
					NEED_OPERANDS(3);
					if( !SourceMasked( A, P[1], Mask ) || !SourceMasked( B, P[2], Mask ) ) { return false; }
					E.Appendf( "%s(%s, %s)", Op == OP_MIN ? "min" : "max", *A, *B );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_DP3:
				case OP_DP4:
					NEED_OPERANDS(3);
					if( !SourceFirst( A, P[1], Op == OP_DP3 ? 3 : 4 ) || !SourceFirst( B, P[2], Op == OP_DP3 ? 3 : 4 ) ) { return false; }
					E.Appendf( "dot(%s, %s)", *A, *B );
					if( !Assign( P[0], *E, true ) ) { return false; }
					break;

				case OP_DP2ADD:
					NEED_OPERANDS(4);
					if( !SourceFirst( A, P[1], 2 ) || !SourceFirst( B, P[2], 2 ) || !SourceAt( C, P[3], 0 ) ) { return false; }
					E.Appendf( "(dot(%s, %s) + %s)", *A, *B, *C );
					if( !Assign( P[0], *E, true ) ) { return false; }
					break;

				case OP_RCP:
					NEED_OPERANDS(2);
					if( !SourceMasked( A, P[1], Mask ) ) { return false; }
					E.Appendf( "(1.0 / %s)", *A );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_RSQ:
					// Direct3D takes the absolute value first
					NEED_OPERANDS(2);
					if( !SourceMasked( A, P[1], Mask ) ) { return false; }
					E.Appendf( "inversesqrt(abs(%s))", *A );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_EXP:
					NEED_OPERANDS(2);
					if( !SourceMasked( A, P[1], Mask ) ) { return false; }
					E.Appendf( "exp2(%s)", *A );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_LOG:
					NEED_OPERANDS(2);
					if( !SourceMasked( A, P[1], Mask ) ) { return false; }
					E.Appendf( "log2(abs(%s))", *A );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_POW:
					NEED_OPERANDS(3);
					if( !SourceMasked( A, P[1], Mask ) || !SourceMasked( B, P[2], Mask ) ) { return false; }
					E.Appendf( "pow(abs(%s), %s)", *A, *B );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_NRM:
					NEED_OPERANDS(2);
					if( !SourceMasked( A, P[1], Mask ) || !SourceFirst( B, P[1], 3 ) ) { return false; }
					E.Appendf( "(%s * inversesqrt(dot(%s, %s)))", *A, *B, *B );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_SLT:
				case OP_SGE:
					NEED_OPERANDS(3);
					if( !SourceMasked( A, P[1], Mask ) || !SourceMasked( B, P[2], Mask ) ) { return false; }
					if( NumComponents == 1 )
					{
						E.Appendf( "float(%s %s %s)", *A, Op == OP_SLT ? "<" : ">=", *B );
					}
					else
					{
						E.Appendf( "vec%d(%s(%s, %s))", NumComponents, Op == OP_SLT ? "lessThan" : "greaterThanEqual", *A, *B );
					}
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_LRP:
					NEED_OPERANDS(4);
					if( !SourceMasked( A, P[1], Mask ) || !SourceMasked( B, P[2], Mask ) || !SourceMasked( C, P[3], Mask ) ) { return false; }
					E.Appendf( "mix(%s, %s, %s)", *C, *B, *A );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_FRC:
				case OP_ABS:
				case OP_DSX:
				case OP_DSY:
					NEED_OPERANDS(2);
					if( !SourceMasked( A, P[1], Mask ) ) { return false; }
					E.Appendf( "%s(%s)", Op == OP_FRC ? "fract" : Op == OP_ABS ? "abs" : Op == OP_DSX ? "dFdx" : "dFdy", *A );
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;

				case OP_CMP:
				{
					// component by component: source 0 >= 0 picks source 1, else source 2
					NEED_OPERANDS(4);
					if( NumComponents > 1 )
					{
						E.Appendf( "vec%d(", NumComponents );
					}
					bool bFirst = true;
					for( int Position=0; Position<4; Position++ )
					{
						if( Mask & (1u << Position) )
						{
							A.Empty(); B.Empty(); C.Empty();
							if( !SourceAt( A, P[1], Position ) || !SourceAt( B, P[2], Position ) || !SourceAt( C, P[3], Position ) ) { return false; }
							E.Appendf( "%s(%s >= 0.0 ? %s : %s)", bFirst ? "" : ", ", *A, *B, *C );
							bFirst = false;
						}
					}
					if( NumComponents > 1 )
					{
						E.Append( ")" );
					}
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;
				}

				case OP_SINCOS:
				{
					// x gets the cosine, y the sine; the value is taken first, the destination may be its register
					NEED_OPERANDS(2);
					if( !SourceAt( A, P[1], 0 ) ) { return false; }
					Line(); Body.Appendf( "{ float sc = %s;\n", *A );
					Indent++;
					FOperand Dest = P[0];
					if( Mask & 1 )
					{
						Dest.Token = (P[0].Token & ~0x000F0000u) | 0x00010000u;
						if( !Assign( Dest, "cos(sc)", false ) ) { return false; }
					}
					if( Mask & 2 )
					{
						Dest.Token = (P[0].Token & ~0x000F0000u) | 0x00020000u;
						if( !Assign( Dest, "sin(sc)", false ) ) { return false; }
					}
					Indent--;
					Line(); Body.Append( "}\n" );
					break;
				}

				case OP_MOVA:
				{
					// rounds to the nearest integer
					NEED_OPERANDS(2);
					if( !bVS || RegType( P[0].Token ) != RT_ADDR || RegNum( P[0].Token ) != 0 )
					{
						return Fail( "mova into a register that is not a0" );
					}
					bAddressRegister = true;
					if( !SourceMasked( A, P[1], Mask ) ) { return false; }
					char Components[5];
					int Count = 0;
					for( int Position=0; Position<4; Position++ )
					{
						if( Mask & (1u << Position) )
						{
							Components[Count++] = "xyzw"[Position];
						}
					}
					Components[Count] = 0;
					Line();
					if( NumComponents == 1 )
					{
						Body.Appendf( "A0.%s = int(floor(%s + 0.5));\n", Components, *A );
					}
					else
					{
						Body.Appendf( "A0.%s = ivec%d(floor(%s + 0.5));\n", Components, NumComponents, *A );
					}
					break;
				}

				case OP_TEX:
				case OP_TEXLDL:
				{
					NEED_OPERANDS(3);
					const unsigned int Sampler = RegNum( P[2].Token );
					if( RegType( P[2].Token ) != RT_SAMPLER || Sampler >= 16 || !SamplerKind[Sampler] )
					{
						return Fail( "texture read from an undeclared sampler" );
					}
					const bool bCube = SamplerKind[Sampler] == SAMPLER_CUBE;
					const bool bShadow = SamplerKind[Sampler] == SAMPLER_SHADOW;
					const bool bProjected = Op == OP_TEX && (Control & 1);
					const bool bBiased = Op == OP_TEX && (Control & 2);
					if( !SourceFirst( A, P[1], (bCube || bShadow) ? 3 : 2 ) || !SourceAt( B, P[1], 3 ) ) { return false; }
					if( bShadow )
					{
						// Direct3D's hardware shadow filtering: the third coordinate against the texture's depth,
						// one number, which the code reads as every component
						if( Op == OP_TEXLDL )
						{
							E.Appendf( "vec4(textureLod(ps%u, %s, %s))", Sampler, *A, *B );
						}
						else if( bBiased )
						{
							E.Appendf( "vec4(texture(ps%u, %s, %s))", Sampler, *A, *B );
						}
						else if( bProjected )
						{
							if( !SourceFirst( C, P[1], 4 ) ) { return false; }
							E.Appendf( "vec4(textureProj(ps%u, %s))", Sampler, *C );
						}
						else
						{
							E.Appendf( "vec4(texture(ps%u, %s))", Sampler, *A );
						}
					}
					else if( Op == OP_TEXLDL )
					{
						E.Appendf( "textureLod(ps%u, %s, %s)", Sampler, *A, *B );
					}
					else if( bBiased )
					{
						E.Appendf( "texture(ps%u, %s, %s)", Sampler, *A, *B );
					}
					else if( bProjected && !bCube )
					{
						if( !SourceFirst( C, P[1], 4 ) ) { return false; }
						E.Appendf( "textureProj(ps%u, %s)", Sampler, *C );
					}
					else
					{
						// (dividing the direction into a cube map by w changes nothing)
						E.Appendf( "texture(ps%u, %s)", Sampler, *A );
					}
					// the sampler's own swizzle, for the components written
					const unsigned int Swizzle = (P[2].Token >> 16) & 255;
					char Components[5];
					int Count = 0;
					bool bIdentity = Mask == 15;
					for( int Position=0; Position<4; Position++ )
					{
						if( Mask & (1u << Position) )
						{
							const int Component = (Swizzle >> (Position * 2)) & 3;
							Components[Count++] = "xyzw"[Component];
							bIdentity = bIdentity && Component == Position;
						}
					}
					Components[Count] = 0;
					if( !bIdentity )
					{
						E.Appendf( ".%s", Components );
					}
					if( !Assign( P[0], *E, false ) ) { return false; }
					break;
				}

				case OP_TEXKILL:
					NEED_OPERANDS(1);
					if( bVS )
					{
						return Fail( "texkill in a vertex shader" );
					}
					// (the operand is a destination: its write mask names the components that are tested)
					if( NumComponents == 0 || !WriteRegister( A, P[0] ) ) { return false; }
					if( Mask != 15 )
					{
						A.Append( "." );
						for( int Component=0; Component<4; Component++ )
						{
							if( Mask & (1u << Component) )
							{
								A.Appendf( "%c", "xyzw"[Component] );
							}
						}
					}
					Line();
					if( NumComponents == 1 )
					{
						Body.Appendf( "if (%s < 0.0) discard;\n", *A );
					}
					else
					{
						Body.Appendf( "if (any(lessThan(%s, vec%d(0.0)))) discard;\n", *A, NumComponents );
					}
					break;

				case OP_REP:
				{
					NEED_OPERANDS(1);
					const unsigned int Num = RegNum( P[0].Token );
					if( RegType( P[0].Token ) != RT_CONSTINT || Num >= 16 || !DefIntSet[Num] )
					{
						return Fail( "rep count that is not an integer constant defined in the code" );
					}
					Line(); Body.Appendf( "for (int rep%d = 0; rep%d < %d; rep%d++)\n", RepDepth, RepDepth, DefInt[Num][0], RepDepth );
					Line(); Body.Append( "{\n" );
					RepDepth++;
					Indent++;
					break;
				}

				case OP_IFC:
				{
					NEED_OPERANDS(2);
					static const char* Comparisons[8] = { 0, ">", "==", ">=", "<", "!=", "<=", 0 };
					if( !Comparisons[Control & 7] )
					{
						return Fail( "comparison %u", Control );
					}
					if( !SourceAt( A, P[0], 0 ) || !SourceAt( B, P[1], 0 ) ) { return false; }
					Line(); Body.Appendf( "if (%s %s %s)\n", *A, Comparisons[Control & 7], *B );
					Line(); Body.Append( "{\n" );
					Indent++;
					break;
				}

				case OP_ELSE:
					if( Indent < 2 ) { return Fail( "else outside a block" ); }
					Indent--;
					Line(); Body.Append( "}\n" );
					Line(); Body.Append( "else\n" );
					Line(); Body.Append( "{\n" );
					Indent++;
					break;

				case OP_ENDREP:
					RepDepth--;
					// fall through
				case OP_ENDIF:
					if( Indent < 2 ) { return Fail( "end of a block that was not opened" ); }
					Indent--;
					Line(); Body.Append( "}\n" );
					break;

				case OP_RET:
					break;

				default:
					return Fail( "opcode %u", Op );
			}
#undef NEED_OPERANDS
			if( Failed() )
			{
				return false;
			}
		}
		if( Indent != 1 )
		{
			return Fail( "a block is left open" );
		}
		return true;
	}

	/** Puts the pieces together. */
	void WriteOutput()
	{
		// Constants defined in the code.
		for( int Index=0; Index<NumDefs; Index++ )
		{
			char X[48], Y[48], Z[48], W[48];
			FormatFloat( X, sizeof(X), DefValue[Index][0] );
			FormatFloat( Y, sizeof(Y), DefValue[Index][1] );
			FormatFloat( Z, sizeof(Z), DefValue[Index][2] );
			FormatFloat( W, sizeof(W), DefValue[Index][3] );
			// (not "const": a value written with intBitsToFloat is not a constant expression in GLSL ES)
			Out.Globals.Appendf( "vec4 c%d = vec4(%s, %s, %s, %s);\n", DefReg[Index], X, Y, Z, W );
		}

		if( bRelative )
		{
			// An indexed constant can be one the code defines (a table the compiler built) or one the engine sets.
			Out.Globals.Append( "vec4 relc(int i)\n{\n" );
			for( int Index=0; Index<NumDefs; Index++ )
			{
				Out.Globals.Appendf( "\tif (i == %d) return c%d;\n", DefReg[Index], DefReg[Index] );
			}
			Out.Globals.Append( "\treturn vc[i];\n}\n" );
			// without a constant table there is no telling how far the index reaches
			if( MaxConstant < 0 )
			{
				MaxConstant = 255;
			}
		}
		Out.NumConstants = MaxConstant + 1;

		FGLSLText& Main = Out.Main;
		for( int Index=0; Index<MAX_TEMPS; Index++ )
		{
			if( TempUsed[Index] )
			{
				Main.Appendf( "\tvec4 r%d = vec4(0.0);\n", Index );
			}
		}
		if( bVS )
		{
			if( bAddressRegister )
			{
				Main.Append( "\tivec4 A0 = ivec4(0);\n" );
			}
			for( int Index=0; Index<MAX_REGS; Index++ )
			{
				if( OutputSlot[Index] != -1 )
				{
					Main.Appendf( "\tvec4 o%d = vec4(0.0);\n", Index );
				}
			}
			Main.Append( *Body );
			bool bPosition = false;
			for( int Index=0; Index<MAX_REGS; Index++ )
			{
				if( OutputSlot[Index] >= 0 )
				{
					Main.Appendf( "\t%s = o%d;\n", GVaryingNames[OutputSlot[Index]], Index );
				}
				else if( OutputSlot[Index] == -2 )
				{
					Main.Appendf( "\tgl_Position = o%d;\n", Index );
					bPosition = true;
				}
			}
			if( !bPosition )
			{
				Main.Append( "\tgl_Position = vec4(0.0, 0.0, 0.0, 1.0);\n" );
			}
			// Direct3D's conventions: render targets are addressed from the top row (everything is drawn with y
			// turned over, and turned back once when a frame is shown), pixel centres lie on whole numbers, and
			// depth runs from 0 to w.
			Main.Append( "\tgl_Position.y = -gl_Position.y;\n" );
			Main.Append( "\tgl_Position.xy += u_posfix.xy * gl_Position.w;\n" );
			Main.Append( "\tgl_Position.z = gl_Position.z * 2.0 - gl_Position.w;\n" );
		}
		else
		{
			for( int Index=0; Index<MAX_REGS; Index++ )
			{
				if( InputSlot[Index] >= 0 )
				{
					Main.Appendf( "\tvec4 v%d = %s;\n", Index, GVaryingNames[InputSlot[Index]] );
				}
			}
			if( bVFace )
			{
				Main.Append( "\tvec4 vFace = vec4(gl_FrontFacing ? 1.0 : -1.0);\n" );
			}
			Main.Append( "\tvec4 oC0 = vec4(0.0);\n" );
			if( Out.bWritesDepth )
			{
				Main.Append( "\tvec4 oDepth = vec4(0.0);\n" );
			}
			Main.Append( *Body );
			// Direct3D's alpha test is a state; here the shader does it (u_alphatest: x reference, y comparison).
			Main.Append( "\tif (u_alphatest.y > 0.5)\n\t{\n" );
			Main.Append( "\t\tfloat at = oC0.w - u_alphatest.x;\n\t\tint af = int(u_alphatest.y + 0.5);\n" );
			Main.Append( "\t\tif (!(af == 1 ? at < 0.0 : af == 2 ? at <= 0.0 : af == 3 ? at > 0.0 : af == 4 ? at >= 0.0 : af == 5 ? at == 0.0 : af == 6 ? at != 0.0 : false)) discard;\n\t}\n" );
			Main.Append( "\tfragColor = oC0;\n" );
			if( Out.bWritesDepth )
			{
				Main.Append( "\tgl_FragDepth = oDepth.x;\n" );
			}
		}
	}
};

bool D3D9ToGLSL_Translate( const unsigned int* Tokens, int NumTokens, FD3D9ToGLSLShader& Out, unsigned int ShadowSamplerMask )
{
	FTranslator Translator( Tokens, NumTokens, Out );
	Translator.ShadowSamplers = ShadowSamplerMask;
	if( NumTokens < 2 )
	{
		return Translator.Fail( "no code" );
	}
	const unsigned int Version = Tokens[0];
	if( Version != 0xFFFE0300 && Version != 0xFFFF0300 )
	{
		return Translator.Fail( "shader version %08x (vs_3_0 and ps_3_0 are covered)", Version );
	}
	Translator.bVS = Out.bVertexShader = (Version >> 16) == 0xFFFE;

	if( !Translator.ReadDeclarations() || !Translator.TranslateCode() )
	{
		return false;
	}
	Translator.WriteOutput();
	return !Translator.Failed();
}

const char D3D9ToGLSL_AttribText[] =
	"float ut3_kind(float bit)\n{\n\treturn mod(floor(u_posfix.z * bit), 2.0) + 2.0 * mod(floor(u_posfix.w * bit), 2.0);\n}\n"
	"vec4 ut3_ints(vec4 v, float bit)\n{\n\tfloat k = ut3_kind(bit);\n"
	"\tif (k > 0.5 && k < 1.5) return floor(v * 255.0 + 0.5);\n"
	"\tif (k > 1.5 && k < 2.5) { vec2 s = floor(v.xy * 65535.0 + 0.5); return vec4(s - step(32767.5, s) * 65536.0, v.zw); }\n"
	"\treturn v;\n}\n"
	"vec3 ut3_ints(vec3 v, float bit) { return ut3_ints(vec4(v, 1.0), bit).xyz; }\n"
	"vec2 ut3_ints(vec2 v, float bit) { return ut3_ints(vec4(v, 0.0, 1.0), bit).xy; }\n"
	"float ut3_ints(float v, float bit) { return ut3_ints(vec4(v, 0.0, 0.0, 1.0), bit).x; }\n"
	"vec4 ut3_attrib(vec4 v, float bit) { return ut3_kind(bit) > 2.5 ? v.zyxw : ut3_ints(v, bit); }\n";

void D3D9ToGLSL_AttribBit( int Location, char* Buffer, int Size )
{
	// (every power of two down to 2^-15 has an exact decimal of 15 places)
	snprintf( Buffer, Size, "%.15f", 1.0 / (double)(1 << Location) );
}

void D3D9ToGLSL_Assemble( const FD3D9ToGLSLShader& Shader, unsigned int LinkedVaryingMask, bool bES, FGLSLText& OutSource )
{
	OutSource.Empty();
	if( bES )
	{
		OutSource.Append( "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp samplerCube;\n" );
		if( Shader.ShadowSamplerMask )
		{
			OutSource.Append( "precision highp sampler2DShadow;\n" );
		}
	}
	else
	{
		OutSource.Append( "#version 330 core\n" );
	}
	// Direct3D 9 gives the same position to every shader that computes it the same way (passes after the depth-only
	// pass test LessEqual against its depth); GLSL does that for an invariant output only.
	if( Shader.bVertexShader )
	{
		OutSource.Append( "invariant gl_Position;\n" );
	}

	if( Shader.NumConstants > 0 )
	{
		OutSource.Appendf( "uniform vec4 %s[%d];\n", Shader.bVertexShader ? "vc" : "pc", Shader.NumConstants );
	}
	for( int Index=0; Index<16; Index++ )
	{
		if( Shader.SamplerMask & (1u << Index) )
		{
			OutSource.Appendf( "uniform %s ps%d;\n", (Shader.CubeSamplerMask & (1u << Index)) ? "samplerCube"
				: (Shader.ShadowSamplerMask & (1u << Index)) ? "sampler2DShadow" : "sampler2D", Index );
		}
	}

	if( Shader.bVertexShader )
	{
		OutSource.Append( "uniform vec4 u_posfix;\n" );
		// Each attribute is read as Direct3D's vertex fetch gives it, from how the renderer says it is stored.
		for( int Index=0; Index<GLSL_NUM_ATTRIBS; Index++ )
		{
			if( Shader.AttribMask & (1u << Index) )
			{
				OutSource.Appendf( "layout(location = %d) in vec4 raw_%d;\nvec4 in_%d;\n", Index, Index, Index );
			}
		}
		if( Shader.AttribMask )
		{
			OutSource.Append( D3D9ToGLSL_AttribText );
		}
		const unsigned int Varyings = Shader.VaryingMask | LinkedVaryingMask;
		for( int Index=0; Index<GLSL_NUM_VARYINGS; Index++ )
		{
			if( Varyings & (1u << Index) )
			{
				OutSource.Appendf( "out vec4 %s;\n", GVaryingNames[Index] );
			}
		}
	}
	else
	{
		for( int Index=0; Index<GLSL_NUM_VARYINGS; Index++ )
		{
			if( Shader.VaryingMask & (1u << Index) )
			{
				OutSource.Appendf( "in vec4 %s;\n", GVaryingNames[Index] );
			}
		}
		OutSource.Append( "uniform vec4 u_alphatest;\n" );
		OutSource.Append( "layout(location = 0) out vec4 fragColor;\n" );
	}

	OutSource.Append( *Shader.Globals );
	OutSource.Append( "void main()\n{\n" );
	if( Shader.bVertexShader )
	{
		for( int Index=0; Index<GLSL_NUM_ATTRIBS; Index++ )
		{
			if( Shader.AttribMask & (1u << Index) )
			{
				char Bit[32];
				D3D9ToGLSL_AttribBit( Index, Bit, sizeof(Bit) );
				OutSource.Appendf( "\tin_%d = ut3_attrib(raw_%d, %s);\n", Index, Index, Bit );
			}
		}
	}
	if( Shader.bVertexShader )
	{
		// what the pixel shader reads and this vertex shader does not write
		const unsigned int Unwritten = LinkedVaryingMask & ~Shader.VaryingMask;
		for( int Index=0; Index<GLSL_NUM_VARYINGS; Index++ )
		{
			if( Unwritten & (1u << Index) )
			{
				OutSource.Appendf( "\t%s = vec4(0.0);\n", GVaryingNames[Index] );
			}
		}
	}
	OutSource.Append( *Shader.Main );
	OutSource.Append( "}\n" );
}
