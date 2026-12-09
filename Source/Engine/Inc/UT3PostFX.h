/*=============================================================================
	UT3PostFX.h: the port's experimental post-processing (docs/porting/analysis/postfx.md).

	Three things retail does not have, all behind UT3_WITH_POSTFX and [PostFX] Enabled:
	  - a soft bloom: a thresholded half-size copy of the scene blurred over five ever smaller levels and added
	    back, in place of retail's one blur of everything brighter than 1;
	  - motion blur with a strength and a sample count;
	  - tone mappers: one shader file each (Engine/Shaders/PostFXToneMap_<Name>.usf) and one row of a table.
	Every value lives in the engine ini ([PostFX], [PostFX.ToneMap.<Name>]) and changes on the console (POSTFX).
	No existing shader file or shader class is changed: with the feature off, or with all of it at retail's
	setting, a frame is drawn by retail's code and shaders.
=============================================================================*/

#ifndef _INC_UT3POSTFX
#define _INC_UT3POSTFX

#if UT3_WITH_POSTFX

/** How many levels the soft bloom blurs, and how many numbers a tone mapper can be given. */
enum { POSTFX_BLOOM_LEVELS = 5, POSTFX_TONEMAP_VALUES = 16, POSTFX_MAX_TONEMAPPERS = 8 };

/** One number a tone mapper reads (PostFXToneMapValues[Index/4][Index%4] in its shader file). */
struct FPostFXToneMapValue
{
	const TCHAR*	Name;
	FLOAT			Default, Min, Max;
};

/** A tone mapper: its name (the ini's and the menu's), and its values. The shader file is PostFXToneMap_<Name>.usf. */
struct FPostFXToneMapper
{
	const TCHAR*		Name;
	INT					NumValues;
	FPostFXToneMapValue	Values[POSTFX_TONEMAP_VALUES];
};

/** The tone mappers, Legacy (retail's grading) first. */
extern const FPostFXToneMapper GPostFXToneMappers[];
extern const INT GPostFXNumToneMappers;

/** Everything the feature is set with. A frame's post-process proxies take a copy on the game thread. */
struct FPostFXSettings
{
	UBOOL	bEnabled;
	/** Draw the uber pass with the port's shader even when everything is at retail's setting (for comparing the two). */
	UBOOL	bAlwaysBlend;

	UBOOL	bSoftBloom;
	FLOAT	BloomStrength;
	/** Scene brightness above which a pixel blooms (with what it has above it), and the width of the soft knee below. */
	FLOAT	BloomThreshold;
	FLOAT	BloomKnee;
	/** 0: the small levels (a tight glow) weigh most; 1: the large ones (a wide haze). */
	FLOAT	BloomRadius;
	/** How far a map's own bloom scale changes the strength: 0 not at all, 1 in proportion. */
	FLOAT	BloomMapScaleInfluence;
	/** Scales the five blur kernels (3, 5, 7, 9 and 11 texels). */
	FLOAT	BloomKernelScale;
	FLOAT	BloomFactor[POSTFX_BLOOM_LEVELS];

	/** 0 to 10, 5 is retail's: how readily movement blurs. */
	FLOAT	MotionBlurStrength;
	/** 4, 8, 12 or 16 samples along the movement. */
	INT		MotionBlurSamples;

	/** Index into GPostFXToneMappers. */
	INT		ToneMapper;
	FLOAT	ToneMapValues[POSTFX_MAX_TONEMAPPERS][POSTFX_TONEMAP_VALUES];
};

/** The settings as they stand (game thread). Read from the ini at first use. */
const FPostFXSettings& PostFXGetSettings();

/**
 * Reads or writes one setting by name: a [PostFX] key, or <ToneMapper>.<Value>. Booleans are 0 and 1, the tone
 * mapper is its index. A write is clamped, applied to the next frame and saved to the engine ini.
 */
UBOOL PostFXGetValue( const TCHAR* Name, FLOAT& OutValue );
UBOOL PostFXSetValue( const TCHAR* Name, FLOAT Value );
/** The same for the settings a name fits better than a number (ToneMapper). */
UBOOL PostFXGetValueString( const TCHAR* Name, FString& OutValue );
UBOOL PostFXSetValueString( const TCHAR* Name, const TCHAR* Value );
/** Every setting's name, for the menu's data store. */
void PostFXGetValueNames( TArray<FString>& OutNames );

/**
 * The Registry data store's fields PostFX_<Setting>, which the options menu's entries are bound to: read, written
 * (applied and saved at once) and listed.
 */
UBOOL PostFXGetRegistryField( const FString& FieldName, struct FUIProviderFieldValue& OutValue );
UBOOL PostFXSetRegistryField( const FString& FieldName, const struct FUIProviderScriptFieldValue& Value );
void PostFXAddRegistryFields( TArray<struct FUIDataProviderField>& OutFields );

/**
 * Whether an options page offers the entry bound to this markup: HDR's are greyed out when the display says it
 * shows no HDR (UT3HDR.h, HDRDisplaySupport), unless HDR is on, so that it can be turned off; the test pattern's
 * unless the frame is HDR.
 */
UBOOL PostFXMenuOptionEnabled( const FString& Markup );

/**
 * A check box or slider bound to one of these fields writes its value as it changes (UUIObject::NotifyValueChanged),
 * on any page: an options page's script saves only the entries it knows.
 */
void PostFXPublishWidgetValue( class UUIObject* Widget );

#if UT3_WITH_HDR
/**
 * Once a frame (game thread): the test pattern an entry showed goes when no entry bound to it is on screen (another
 * page, the menu closed), and the entries show the pattern's state again after it changed (Esc, the console).
 */
void PostFXTickMenuPattern();
#endif

/** Console: POSTFX [DUMP | SET <name> <value> | RESET | ENABLE 0|1 | PLAY <file> [<frames a line>]]. */
UBOOL PostFXExec( const TCHAR* Cmd, FOutputDevice& Ar );

/** Whether every shader of the feature is in the global shader map (a build without a compiler may lack them). */
UBOOL PostFXShadersAvailable();

/**
 * The scene proxy that draws the uber pass with the soft bloom and the chosen tone mapper, or NULL when retail's
 * own proxy should draw it (the feature off, unavailable, or everything at retail's setting).
 */
class FPostProcessSceneProxy* PostFXCreateUberProxy( const class UUberPostProcessEffect* Effect, const struct FPostProcessSettings* WorldSettings );

/**
 * Scales a motion blur effect's amount and longest blur by the strength setting (game thread).
 * @return the sample count to draw the blur with (PostFXSetMotionBlurShaders), or 0 for retail's own shader
 */
INT PostFXAdjustMotionBlur( FLOAT& MotionBlurAmount, FLOAT& MaxVelocity );

/** Sets the motion blur pass's shaders for a sample count PostFXAdjustMotionBlur gave (rendering thread). */
void PostFXSetMotionBlurShaders( const class FViewInfo& View, class FShader* VertexShader, INT NumSamples, UBOOL bFullMotionBlur, FLOAT MotionBlurAmount, FLOAT MaxVelocity );

#if UT3_WITH_HDR
/**
 * For an HDR frame (UT3HDR.h): sets the shaders and draws FSceneRenderer::FinishRenderViewTarget's copy of the
 * floating point scene colour to the view's render target without retail's cut at 1 (rendering thread).
 * @return FALSE when the target's frame is not an HDR one: retail's copy draws
 */
UBOOL PostFXFinishHDRViewTarget( const class FViewInfo* View, const class FSceneViewFamily& ViewFamily, class FShader* VertexShader );
#endif

#endif // UT3_WITH_POSTFX

#endif
