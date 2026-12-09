/*=============================================================================
	UT3HDR.h: HDR display output (docs/porting/analysis/hdr.md), behind UT3_WITH_HDR and [HDR] Enabled, which is
	off unless a player turns it on.

	While it is on, a game viewport's back buffer is a floating point one. It holds what it holds otherwise, colour
	encoded with the display's gamma, with 1.0 the paper white: the white of the menus, of the HUD and of a white
	wall. Retail's passes draw on it as they always did; only the port's post-processing (UT3PostFX.h) writes above
	1.0, the scene's highlights, rolled off to the display's peak. The renderer shows the buffer through an encode
	pass: paper white becomes PaperWhite nits, and the frame leaves as HDR10, scRGB or a page's extended sRGB.

	Every value lives in the engine ini ([HDR]) and changes on the console (HDR).
=============================================================================*/

#ifndef _INC_UT3HDR
#define _INC_UT3HDR

#if UT3_WITH_HDR

/** How the frame leaves the renderer. */
enum EHDROutput
{
	/** Not HDR: the frame as ever. */
	HDRO_None,
	/** The HDR frame on an SDR window, clamped at paper white: for looking at the pipeline without an HDR display. */
	HDRO_Preview,
	/** BT.2020 primaries, SMPTE ST 2084 (PQ), ten bits. */
	HDRO_HDR10,
	/** BT.709 primaries, linear, 1.0 = 80 nits, floating point. */
	HDRO_scRGB,
	/** A page's canvas: sRGB encoded, 1.0 = the browser's SDR white, values above it brighter. */
	HDRO_ExtendedSRGB,
	HDRO_Num
};

/** [HDR] Output: what a player asks for. Auto takes what the display's surface offers, HDR10 first. */
enum EHDRWantedOutput
{
	HDRW_Auto,
	HDRW_HDR10,
	HDRW_scRGB,
	HDRW_Preview,
	HDRW_Num
};

struct FHDRSettings
{
	/** Applies at the next start: the kind of window and of back buffer depend on it. */
	UBOOL	bEnabled;
	/** The display's peak in nits: highlights are rolled off to it and nothing leaves brighter. */
	FLOAT	MaxBrightness;
	/** Nits of the buffer's 1.0: white in the menus and the HUD, a white wall in the scene. */
	FLOAT	PaperWhite;
	/** EHDRWantedOutput */
	INT		Output;
	/**
	 * Tuning, ini and console only. Where the roll-off to the peak begins, in multiples of paper white; and how far
	 * a rolled off highlight keeps its hue (1) or goes towards white as a clipped one does (0).
	 */
	FLOAT	RollOffStart;
	FLOAT	HighlightHue;
	/** The test pattern over the frame (HDRSetPattern). Not saved. */
	UBOOL	bPattern;
};

/** The settings as they stand. Read from the ini at first use. */
const FHDRSettings& HDRGetSettings();

/** Whether this run asks for HDR output: enabled, and a game (not the editor, not a commandlet). */
UBOOL HDRWanted();

/**
 * The renderer says, once, before its first window, how the frame leaves: an HDR output when HDRWanted() and the
 * display takes one, else HDRO_None with the reason (shown by the HDR command).
 */
void HDRSetOutput( EHDROutput Output, const TCHAR* Reason );
EHDROutput HDRGetOutput();
const TCHAR* HDRGetOutputName( EHDROutput Output );

/** Whether frames are drawn for an HDR output. */
inline UBOOL HDRIsActive()
{
	return HDRGetOutput() != HDRO_None;
}

/** The renderer names the surface that holds the HDR frame (its floating point back buffer), NULL for none. */
void HDRSetBackBuffer( const void* Surface );

/**
 * Whether what is drawn to this target is the HDR frame: only a game viewport's back buffer is. Scene captures,
 * render-to-texture targets and movies are drawn as ever.
 */
UBOOL HDRIsOutputTarget( const class FRenderTarget* Target );

/**
 * The peak as a multiple of paper white, in the linear values a tone mapper writes before the display's gamma is
 * applied. The encode pass decodes with the gamma of an SDR display, so a player's gamma setting changes the
 * picture as it does there; the peak is corrected for it and stays at MaxBrightness.
 */
FLOAT HDRGetMaxOutput( FLOAT DisplayGamma );

/** What a tone mapper's shader is given (PostFXHDRValues): the peak as above, the roll-off's start and the highlight hue. */
FVector4 HDRGetShaderValues( FLOAT DisplayGamma );

/** The gamma the encode pass decodes the buffer with: an SDR display's. */
#define HDR_DISPLAY_GAMMA 2.2f

/** The renderer asks, each frame it shows, whether a dump of it was asked for (HDR DUMP); the name to write it under. */
UBOOL HDRTakeDumpRequest( FString& OutBaseFilename );

/**
 * Writes floating point pixels as a Portable FloatMap (.pfm, three channels, rows as given: top row first).
 * @param Pixels - SizeX * SizeY * 4 values, red first
 */
void HDRWriteFloatMap( const TCHAR* Filename, const FLOAT* Pixels, INT SizeX, INT SizeY );

/**
 * The test pattern, on a dim panel over the frame's left half while the frame is HDR: a gradient from paper
 * white to MaxBrightness (a flat stretch at its end: the setting is above the display's peak), a box at the
 * strongest signal with one at MaxBrightness in it (gone into it: the setting is at or above the peak), and, where
 * the platform gives the desktop's white, a patch of it beside one of paper white. Text says what to do. The canvas
 * draws the panel and the text (HDRDrawPatternOverlay), the encode pass the light parts. bFromMenu: shown by a menu
 * entry, it goes when the entry does (UT3PostFX.h).
 */
void HDRSetPattern( UBOOL bOn, UBOOL bFromMenu );
UBOOL HDRPatternFromMenu();
/** TRUE once after the picture went on or off: the menu entries bound to it show their value again. */
UBOOL HDRTakePatternMenuStale();

/** Esc and Enter (a pad's A and B) close the picture unless the console is open; that key and its release go no further. */
UBOOL HDRPatternInputKey( FName Key, INT EventType, UBOOL bConsoleOpen );

/** The picture's parts in pixels of a frame (x, y from the top left, width, height), and as fractions of it. */
struct FHDRPatternLayout
{
	FLOAT Panel[4];
	FLOAT Gradient[4];
	FLOAT Box[4];
	/** Width 0: no white patches. */
	FLOAT Whites[4];
	FLOAT GradientUV[4];
	FLOAT BoxUV[4];
	FLOAT WhitesUV[4];
	FLOAT TextX, TextW, LineHeight;
	FLOAT LineY[6];
};
void HDRGetPatternLayout( INT SizeX, INT SizeY, FHDRPatternLayout& Out );

/** Draws the picture's panel and text over the menus (game thread, the viewport's canvas). */
void HDRDrawPatternOverlay( class FCanvas* Canvas, INT SizeX, INT SizeY );

/** The desktop's SDR white in nits where the platform gives it, else 0 (a page's white is the frame's paper white). */
extern FLOAT GHDRDesktopWhite;

/**
 * Reads or writes one setting by its [HDR] key (Enabled, MaxBrightness, PaperWhite, Output as its number,
 * RollOffStart, HighlightHue; Pattern, which is not saved). A write is clamped, applied and saved.
 */
UBOOL HDRGetValue( const TCHAR* Name, FLOAT& OutValue );
UBOOL HDRSetValue( const TCHAR* Name, FLOAT Value );

/** What the display says of HDR: whether it shows HDR now (Windows' HDR switch, the compositor's output, ...). */
enum EHDRDisplay
{
	/** The platform cannot tell: the menu offers HDR. */
	HDRD_Unknown,
	HDRD_No,
	HDRD_Yes
};

/**
 * Set by the renderer: asks the platform (DXGI, Wayland's colour management, Android's Display, the browser).
 * OutWhat: a line for the console, with the display's peak where the platform gives one.
 */
extern EHDRDisplay (*GHDRDisplayQuery)( FString& OutWhat );

/** The display's answer, asked anew on each call (the menu asks as it builds its page); Unknown without a renderer's query. */
EHDRDisplay HDRDisplaySupport( FString* OutWhat = NULL );

/**
 * Console: HDR [<on 0|1> [<max nits> [<paper white nits>]]] | HDR PATTERN [0|1] | HDR OUTPUT Auto|HDR10|scRGB|Preview
 * | HDR TUNE [<roll-off start> [<highlight hue>]] | HDR DUMP [<frames from now>]. Alone it says what is set, how the frame leaves and, when that is not HDR, why.
 */
UBOOL HDRExec( const TCHAR* Cmd, FOutputDevice& Ar );

#endif // UT3_WITH_HDR

#endif
