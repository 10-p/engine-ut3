/*=============================================================================
	SDL2Viewport.cpp: FSDL2Viewport code.
=============================================================================*/

#ifdef __EMSCRIPTEN__
#include <emscripten.h>			// (before the engine's headers: they define clock() as a macro)
#include <emscripten/html5.h>
#endif
#include "SDL2Drv.h"
#if !PLATFORM_WEB
#include "SDL2Icon.h"
#endif
#include "EngineUserInterfaceClasses.h"
#if PLATFORM_WEB
#include "EngineUIPrivateClasses.h"
#endif

#if PLATFORM_WEB
/**
 * The page's canvas, watched. The viewport is the canvas: it is drawn at the canvas's size in device pixels (its
 * CSS box, which is the page's business, times the device pixel ratio), because a frame of another size would be
 * resampled by the browser. The page's main thread writes that size here whenever the box or the ratio changes
 * (a ResizeObserver, which also gives the exact count of device pixels), so the engine's thread reads it every
 * frame for nothing and follows a window that is being dragged as it moves.
 */
static volatile INT GWebCanvasBox[4] = { 0, 0, 0, 0 };	// width, height, count of changes, whether the page is fullscreen

/** The smallest size the game is drawn at; a smaller canvas shows that frame scaled down. */
static const INT GWebMinSizeX = 320, GWebMinSizeY = 240;

/**
 * The shapes the game is drawn in. Play fills a canvas of any shape up to 32:9: its view is not made for a wider
 * screen. The menus are laid out for a screen at least 5:4 wide and are cut off in a narrower one, so while one is
 * open a narrower canvas (a tall window, a phone held upright) shows a 5:4 frame. A frame of another shape than the
 * canvas's is shown as large as fits, with black beside it.
 */
static const FLOAT GWebMenuMinAspect = 1.25f, GWebMaxAspect = 32.0f / 9.0f;

/** The size of the canvas the viewport was last made for. */
static UINT GWebBoxSizeX = 0, GWebBoxSizeY = 0;

static void WebWatchCanvas()
{
	static UBOOL bWatching = FALSE;
	if( bWatching )
	{
		return;
	}
	bWatching = TRUE;
	MAIN_THREAD_EM_ASM({
		const box = $0 >> 2;
		const canvas = document.querySelector('#canvas');
		if (!canvas) return;
		const put = (w, h) => {
			w = Math.max(1, Math.round(w));
			h = Math.max(1, Math.round(h));
			if (Atomics.load(HEAP32, box) !== w || Atomics.load(HEAP32, box + 1) !== h) {
				Atomics.store(HEAP32, box, w);
				Atomics.store(HEAP32, box + 1, h);
				Atomics.add(HEAP32, box + 2, 1);
			}
		};
		const measure = (entry) => {
			Atomics.store(HEAP32, box + 3, document.fullscreenElement ? 1 : 0);
			const ratio = window.devicePixelRatio || 1;
			const rect = canvas.getBoundingClientRect();
			let w = rect.width * ratio;
			let h = rect.height * ratio;
			// The observer knows the exact count of device pixels (a box at a fractional place rounds either
			// way). It is taken unless the page has set a ratio of its own, a render scale, which it ignores.
			const exact = entry && entry.devicePixelContentBoxSize && entry.devicePixelContentBoxSize[0];
			if (exact && Math.abs(exact.inlineSize - w) < 1.5 && Math.abs(exact.blockSize - h) < 1.5) {
				w = exact.inlineSize;
				h = exact.blockSize;
			}
			if (rect.width > 0 && rect.height > 0) put(w, h);
		};
		measure(null);
		if (typeof ResizeObserver !== 'undefined') {
			const observer = new ResizeObserver((entries) => measure(entries[entries.length - 1]));
			try {
				observer.observe(canvas, { box: 'device-pixel-content-box' });
			} catch (e) {
				observer.observe(canvas);
			}
		}
		window.addEventListener('resize', () => measure(null));
		document.addEventListener('fullscreenchange', () => measure(null));
		// the ratio alone changes too: the browser's zoom, a window moved to another screen
		const watchRatio = () => {
			const query = window.matchMedia('(resolution: ' + (window.devicePixelRatio || 1) + 'dppx)');
			const changed = () => { query.removeEventListener('change', changed); measure(null); watchRatio(); };
			query.addEventListener('change', changed);
		};
		try { watchRatio(); } catch (e) {}
	}, (INT)(PTRINT)&GWebCanvasBox[0]);
}

/** Whether the page is fullscreen (by the game's asking, a gesture of the front end's, or the browser's own key). */
static UBOOL WebPageIsFullscreen()
{
	WebWatchCanvas();
	return GWebCanvasBox[3] != 0;
}

/** TRUE while the viewport takes a new size from the canvas: no wish of the game's about fullscreen then. */
static UBOOL GWebFollowingCanvas = FALSE;

/** The size of the canvas in device pixels; FALSE while the page has not said. */
static UBOOL WebCanvasSize( UINT& OutSizeX, UINT& OutSizeY )
{
	WebWatchCanvas();
	const INT SizeX = GWebCanvasBox[0], SizeY = GWebCanvasBox[1];
	if( SizeX <= 0 || SizeY <= 0 )
	{
		return FALSE;
	}
	OutSizeX = SizeX;
	OutSizeY = SizeY;
	return TRUE;
}

/**
 * Whether the game shows a menu in a viewport: the front end, or in a level a scene on top that shows a cursor (Esc's
 * menu, a message box, the map vote, the menu at the end of a match), as for the pointer (WebPointerLocked). The
 * HUD's scenes, the scoreboard among them, show none. Until the game's UI is there, no menu is shown.
 */
static UBOOL WebMenuOpen( const FViewport* Viewport )
{
	UGameUISceneClient* SceneClient = UUIRoot::GetSceneClient();
	if( SceneClient == NULL || SceneClient->RenderViewport != Viewport )
	{
		return FALSE;
	}
	if( UUIInteraction::IsMenuLevel() )
	{
		return TRUE;
	}
	UUIScene* TopScene = SceneClient->ActiveScenes.Num() > 0 ? SceneClient->ActiveScenes.Last() : NULL;
	return TopScene != NULL && TopScene->bDisplayCursor && TopScene->IsVisible();
}

/**
 * The size the game is drawn at in a canvas of a size, with a menu open or in play: the canvas's own, within the
 * shapes and sizes above.
 */
static void WebViewportSize( UINT CanvasSizeX, UINT CanvasSizeY, UBOOL bMenu, UINT& OutSizeX, UINT& OutSizeY )
{
	FLOAT SizeX = Max<UINT>( CanvasSizeX, 1 ), SizeY = Max<UINT>( CanvasSizeY, 1 );
	if( bMenu && SizeX < SizeY * GWebMenuMinAspect )
	{
		SizeY = SizeX / GWebMenuMinAspect;
	}
	else if( SizeX > SizeY * GWebMaxAspect )
	{
		SizeX = SizeY * GWebMaxAspect;
	}
	const FLOAT Scale = Max( 1.0f, Max( GWebMinSizeX / SizeX, GWebMinSizeY / SizeY ) );
	OutSizeX = Max( appRound( SizeX * Scale ), GWebMinSizeX );
	OutSizeY = Max( appRound( SizeY * Scale ), GWebMinSizeY );
}
#endif

/** Extra SDL_WindowFlags for the windows viewports create; a renderer that needs its own kind of window sets them. */
Uint32 GSDL2WindowFlags = 0;

#if !_WINDOWS
/** Set by the editor around a map load, for the Windows client to hold back its modifier key updates; this client has none to hold back. */
UBOOL GShouldEnqueueModifierStateUpdates = FALSE;
#endif

/** Sends the callbacks the engine expects around the handling of an input event. */
class FSDL2CallbackHelper
{
	FViewport* Viewport;
public:
	FSDL2CallbackHelper(FViewport* InViewport, UINT InMessage)
	:	Viewport( InViewport )
	{
		GCallbackEvent->Send( CALLBACK_PreWindowsMessage, Viewport, InMessage );
	}
	~FSDL2CallbackHelper()
	{
		GCallbackEvent->Send( CALLBACK_PostWindowsMessage, Viewport, 0 );
	}
};

//
//	FSDL2Viewport::FSDL2Viewport
//
FSDL2Viewport::FSDL2Viewport(USDL2Client* InClient,FViewportClient* InViewportClient,const TCHAR* InName,UINT InSizeX,UINT InSizeY,UBOOL InFullscreen,INT InPosX, INT InPosY,void* InParentWindow)
	:	FViewport(InViewportClient)
	,	Client(InClient)
	,	Window(NULL)
	,	ParentWindow(InParentWindow)
	,	ParentOffsetX(0)
	,	ParentOffsetY(0)
	,	ChildXWindow(0)
	,	ChildPosX(0)
	,	ChildPosY(0)
	,	bChildParked(FALSE)
	,	bPageChild(FALSE)
	,	PageChildSizeX(0)
	,	PageChildSizeY(0)
	,	PlacedX(-1)
	,	PlacedY(-1)
	,	PlacedSizeX(-1)
	,	PlacedSizeY(-1)
	,	PageOffsetX(0)
	,	PageOffsetY(0)
	,	PageLayer(0)
	,	PageStack(0)
	,	Name(InName)
	,	bPerformingSize(FALSE)
	,	bWindowFullscreen(FALSE)
	,	bWindowBorderless(FALSE)
	,	WindowedSizeX(0)
	,	WindowedSizeY(0)
	,	bRedrawPending(FALSE)
	,	PendingSizeX(0)
	,	PendingSizeY(0)
	,	PendingSizeTime(0.0)
	,	WindowedPosX(SDL_WINDOWPOS_UNDEFINED)
	,	WindowedPosY(SDL_WINDOWPOS_UNDEFINED)
	,	WindowedBorderLeft(0)
	,	WindowedBorderTop(0)
	,	LastPressButton(0)
	,	LastPressX(0)
	,	LastPressY(0)
	,	LastPressTime(0)
	,	bLastPressDouble(FALSE)
	,	bCapturingMouseInput(FALSE)
	,	bCapturingJoystickInput(TRUE)
	,	bMouseLockRequested(FALSE)
	,	SystemMouseCursor(MC_Arrow)
	,	MouseX(0)
	,	MouseY(0)
	,	MouseDeltaX(0)
	,	MouseDeltaY(0)
	,	bReplayingTouch(FALSE)
#if PLATFORM_WEB
	,	WebPointerState(-1)
#endif
{
	appMemzero( Cursors, sizeof(Cursors) );

	Client->Viewports.AddItem(this);
#if PLATFORM_WEB
	GWebViewportBeforeDraw = &FSDL2Viewport::WebBeforeDraw;
#endif

	// Creates the viewport window.
	if( ParentWindow )
	{
		CreateChildWindow( Max(InPosX,0), Max(InPosY,0), InSizeX, InSizeY );
	}
	else
	{
		Resize(InSizeX,InSizeY,InFullscreen,InPosX,InPosY);
	}
}

#if PLATFORM_WEB
UBOOL (*GSDL2PageWindowOrigin)( void* ParentWindow, INT& OutX, INT& OutY, INT& OutLayer, INT& OutStack ) = NULL;
void (*GSDL2PageWindowPressed)( void* ParentWindow ) = NULL;
UBOOL (*GSDL2PageToolkitHasKeys)() = NULL;

void FSDL2Viewport::WebBeforeDraw( FViewport* InViewport )
{
	FSDL2Viewport* View = NULL;
	for( INT ViewportIndex = 0; ViewportIndex < USDL2Client::Viewports.Num() && !View; ViewportIndex++ )
	{
		if( (FViewport*)USDL2Client::Viewports(ViewportIndex) == InViewport )
		{
			View = USDL2Client::Viewports(ViewportIndex);
		}
	}
	// (the game's view, the page canvas's own window, made for the canvas it has now: a canvas that changes is
	// followed by Tick, a few resize-times apart while it goes on changing)
	if( !View || !View->Window || View->bPageChild || View->bPerformingSize || !GWebBoxSizeX || !GWebBoxSizeY )
	{
		return;
	}
	// A menu opened or closed since the last frame (by a key, the game's script, a match that ends): one resize
	// now, before anything of this frame is laid out or drawn, so that no frame shows a menu in play's shape or
	// play in the menus'.
	const UBOOL bMenu = WebMenuOpen(View);
	UINT SizeX = 0, SizeY = 0;
	WebViewportSize( GWebBoxSizeX, GWebBoxSizeY, bMenu, SizeX, SizeY );
	if( SizeX == View->GetSizeX() && SizeY == View->GetSizeY() )
	{
		return;
	}
	const DOUBLE StartTime = appSeconds();
	GWebFollowingCanvas = TRUE;
	View->Resize( GWebBoxSizeX, GWebBoxSizeY, FALSE );
	GWebFollowingCanvas = FALSE;
	// The scenes were laid out in this frame's tick for the size before (a scene lays itself out at the start of its
	// tick): they take the new size now, as UIScene's ForceImmediateSceneUpdate does, so this frame draws them right.
	UGameUISceneClient* SceneClient = UUIRoot::GetSceneClient();
	INT NumLaidOut = 0;
	for( INT SceneIndex = 0; SceneClient && SceneIndex < SceneClient->ActiveScenes.Num(); SceneIndex++ )
	{
		UUIScene* Scene = SceneClient->ActiveScenes(SceneIndex);
		if( Scene )
		{
			NumLaidOut += Scene->bUpdateScenePositions ? 1 : 0;
			Scene->UpdateScene();
		}
	}
	static const UBOOL bLog = ParseParam( appCmdLine(), TEXT("UFRONTLOG") );
	if( bLog )
	{
		debugf( TEXT("[webshape] menu=%i frame=%ux%u canvas=%ux%u, %i scene(s) laid out for it (%.1f ms)"), bMenu ? 1 : 0, View->GetSizeX(), View->GetSizeY(), GWebBoxSizeX, GWebBoxSizeY, NumLaidOut, (appSeconds() - StartTime) * 1000.0 );
	}
}

FSDL2Viewport* FSDL2Viewport::PageCanvasHolder( TArray<FSDL2Viewport*>& Viewports )
{
	for( INT ViewportIndex = 0; ViewportIndex < Viewports.Num(); ViewportIndex++ )
	{
		if( Viewports(ViewportIndex)->bPageChild && Viewports(ViewportIndex)->Window )
		{
			return Viewports(ViewportIndex);
		}
	}
	return NULL;
}

void FSDL2Viewport::TakePageCanvas()
{
	if( !bPageChild || Window )
	{
		return;
	}
	static const UBOOL bTracePageChildren = ParseParam(appCmdLine(),TEXT("childtrace"));
	if( bTracePageChildren )
	{
		debugf(TEXT("childtrace: view %p takes the page canvas's pointer and keys"),this);
	}
	FSDL2Viewport* Holder = PageCanvasHolder( Client->Viewports );
	if( Holder == NULL )
	{
		// (the canvas's SDL window is made for a size; the views give it theirs)
		Resize( 1, 1, FALSE );
		GRHIPageViewRect = PageViewRect;
		GRHIPageViewStack = PageViewStack;
	}
	else
	{
		// (every view keeps its own render target: only the input passes from one view to the other)
		Window = Holder->Window;
		Holder->Window = NULL;
	}
	if( PageChildSizeX && PageChildSizeY && (GetSizeX() != PageChildSizeX || GetSizeY() != PageChildSizeY) )
	{
		UpdateViewportRHI( FALSE, PageChildSizeX, PageChildSizeY, FALSE );
	}
	PlacePageViews( Client->Viewports );
}

/** In a page: the canvas the editor's views share, where it was last put (CSS pixels on the page). */
static INT GPageCanvasX = -1, GPageCanvasY = -1, GPageCanvasSizeX = -1, GPageCanvasSizeY = -1;
/** How many views it showed then: one that is gone leaves no other sign. */
static INT GPageViewsShown = 0;

void FSDL2Viewport::PlacePageViews( TArray<FSDL2Viewport*>& Viewports )
{
	FSDL2Viewport* Holder = PageCanvasHolder( Viewports );
	if( Holder == NULL )
	{
		return;
	}
	static const UBOOL bTracePageChildren = ParseParam(appCmdLine(),TEXT("childtrace"));
	// Where each view is on the page now (a hidden view has no place), and the box around them all.
	UBOOL bMoved = FALSE;
	INT ViewsShown = 0;
	INT MinX = MAXINT, MinY = MAXINT, MaxX = -MAXINT, MaxY = -MAXINT;
	for( INT ViewportIndex = 0; ViewportIndex < Viewports.Num(); ViewportIndex++ )
	{
		FSDL2Viewport* View = Viewports(ViewportIndex);
		if( !View->bPageChild )
		{
			continue;
		}
		INT OriginX = 0, OriginY = 0, Layer = 0, Stack = 0;
		const UBOOL bShown = GSDL2PageWindowOrigin ? GSDL2PageWindowOrigin( View->ParentWindow, OriginX, OriginY, Layer, Stack ) : TRUE;
		const INT X = OriginX + View->ChildPosX, Y = OriginY + View->ChildPosY;
		const INT SizeX = bShown ? (INT)View->PageChildSizeX : 0, SizeY = bShown ? (INT)View->PageChildSizeY : 0;
		if( X != View->PlacedX || Y != View->PlacedY || SizeX != View->PlacedSizeX || SizeY != View->PlacedSizeY || Layer != View->PageLayer || Stack != View->PageStack )
		{
			if( bTracePageChildren )
			{
				debugf(TEXT("childtrace: view %p at %i,%i, %ix%i on the page"),View,X,Y,SizeX,SizeY);
			}
			if( SizeX != View->PlacedSizeX || SizeY != View->PlacedSizeY )
			{
				View->InvalidateDisplay();
			}
			View->PlacedX = X;
			View->PlacedY = Y;
			View->PlacedSizeX = SizeX;
			View->PlacedSizeY = SizeY;
			View->PageLayer = Layer;
			View->PageStack = Stack;
			bMoved = TRUE;
		}
		if( SizeX > 0 && SizeY > 0 )
		{
			MinX = Min( MinX, X );
			MinY = Min( MinY, Y );
			MaxX = Max( MaxX, X + SizeX );
			MaxY = Max( MaxY, Y + SizeY );
			ViewsShown++;
		}
	}
	if( ViewsShown != GPageViewsShown )
	{
		GPageViewsShown = ViewsShown;
		bMoved = TRUE;
	}
	if( MinX > MaxX )
	{
		MinX = MinY = MaxX = MaxY = 0;
	}
	if( MinX != GPageCanvasX || MinY != GPageCanvasY || MaxX - MinX != GPageCanvasSizeX || MaxY - MinY != GPageCanvasSizeY )
	{
		GPageCanvasX = MinX;
		GPageCanvasY = MinY;
		GPageCanvasSizeX = MaxX - MinX;
		GPageCanvasSizeY = MaxY - MinY;
		bMoved = TRUE;
		if( bTracePageChildren )
		{
			debugf(TEXT("childtrace: the page's canvas over the views: %i,%i, %ix%i"),GPageCanvasX,GPageCanvasY,GPageCanvasSizeX,GPageCanvasSizeY);
		}
		// (CSS pixels; the canvas lies over the toolkit's windows, see-through around the views, and the page clips it
		// to what of the views is not under a window of the toolkit: tools/web/editor-shell.js. SDL's window has the
		// canvas's size, so that the pointer's place in it is the page's.)
		MAIN_THREAD_EM_ASM({
			var Canvas = document.getElementById('canvas');
			if (Canvas) {
				Canvas.style.position = 'fixed';
				Canvas.style.left = $0 + 'px';
				Canvas.style.top = $1 + 'px';
				Canvas.style.width = $2 + 'px';
				Canvas.style.height = $3 + 'px';
				Canvas.style.zIndex = '920';
				Canvas.style.display = ($2 > 0 && $3 > 0) ? 'block' : 'none';
			}
		}, GPageCanvasX, GPageCanvasY, GPageCanvasSizeX, GPageCanvasSizeY);
		if( GPageCanvasSizeX > 0 && GPageCanvasSizeY > 0 )
		{
			SDL_SetWindowSize( Holder->Window, GPageCanvasSizeX, GPageCanvasSizeY );
		}
	}
	if( bMoved )
	{
		// Each view's place in the canvas. One view draws again, which shows every view's last frame in its place.
		FSDL2Viewport* Shown = NULL;
		for( INT ViewportIndex = 0; ViewportIndex < Viewports.Num(); ViewportIndex++ )
		{
			FSDL2Viewport* View = Viewports(ViewportIndex);
			if( View->bPageChild )
			{
				View->PageOffsetX = View->PlacedX - GPageCanvasX;
				View->PageOffsetY = View->PlacedY - GPageCanvasY;
				if( View->PlacedSizeX > 0 && View->PlacedSizeY > 0 && (!Shown || View == Holder) )
				{
					Shown = View;
				}
			}
		}
		if( Shown )
		{
			Shown->InvalidateDisplay();
		}
	}
	// The page is told where the views are (CSS pixels on the page) and which of the toolkit's page windows each lies
	// in: it shows the canvas where a view is not under another window (tools/web/editor-shell.js).
	if( bMoved )
	{
		FString Places;
		for( INT ViewportIndex = 0; ViewportIndex < Viewports.Num(); ViewportIndex++ )
		{
			FSDL2Viewport* View = Viewports(ViewportIndex);
			if( View->bPageChild && View->PlacedSizeX > 0 && View->PlacedSizeY > 0 )
			{
				Places += FString::Printf(TEXT("%s%i,%i,%i,%i,%i"),Places.Len() ? TEXT(";") : TEXT(""),View->PlacedX,View->PlacedY,View->PlacedSizeX,View->PlacedSizeY,View->PageLayer);
			}
		}
		MAIN_THREAD_EM_ASM({
			var Canvas = document.getElementById('canvas');
			if (Canvas) Canvas.dataset.viewRects = UTF8ToString($0);
		}, TCHAR_TO_UTF8(*Places));
	}
}

UBOOL FSDL2Viewport::PageViewRect( void* WindowHandle, INT& OutX, INT& OutY, INT& OutSizeX, INT& OutSizeY )
{
	for( INT ViewportIndex = 0; ViewportIndex < USDL2Client::Viewports.Num(); ViewportIndex++ )
	{
		FSDL2Viewport* View = USDL2Client::Viewports(ViewportIndex);
		if( View->bPageChild && View->ParentWindow == WindowHandle )
		{
			// (the canvas's pixels: as many as its CSS pixels, or more on a screen of another ratio)
			INT CanvasSizeX = 0, CanvasSizeY = 0;
			emscripten_get_canvas_element_size( "#canvas", &CanvasSizeX, &CanvasSizeY );
			const FLOAT ScaleX = GPageCanvasSizeX > 0 ? (FLOAT)CanvasSizeX / GPageCanvasSizeX : 1.0f;
			const FLOAT ScaleY = GPageCanvasSizeY > 0 ? (FLOAT)CanvasSizeY / GPageCanvasSizeY : 1.0f;
			OutX = appTrunc( View->PageOffsetX * ScaleX );
			OutY = appTrunc( View->PageOffsetY * ScaleY );
			OutSizeX = View->PlacedSizeX > 0 ? appTrunc( View->PlacedSizeX * ScaleX ) : 0;
			OutSizeY = View->PlacedSizeY > 0 ? appTrunc( View->PlacedSizeY * ScaleY ) : 0;
			return TRUE;
		}
	}
	return FALSE;
}

INT FSDL2Viewport::PageViewStack( void* WindowHandle )
{
	for( INT ViewportIndex = 0; ViewportIndex < USDL2Client::Viewports.Num(); ViewportIndex++ )
	{
		FSDL2Viewport* View = USDL2Client::Viewports(ViewportIndex);
		if( View->bPageChild && View->ParentWindow == WindowHandle )
		{
			return View->PageStack;
		}
	}
	return 0;
}

FSDL2Viewport* FSDL2Viewport::PageViewAt( TArray<FSDL2Viewport*>& Viewports, INT X, INT Y )
{
	FSDL2Viewport* Topmost = NULL;
	for( INT ViewportIndex = 0; ViewportIndex < Viewports.Num(); ViewportIndex++ )
	{
		FSDL2Viewport* View = Viewports(ViewportIndex);
		if( View->bPageChild && View->ViewportClient
			&& X >= View->PageOffsetX && X < View->PageOffsetX + View->PlacedSizeX
			&& Y >= View->PageOffsetY && Y < View->PageOffsetY + View->PlacedSizeY
			&& (!Topmost || View->PageStack >= Topmost->PageStack) )
		{
			Topmost = View;
		}
	}
	return Topmost;
}
#endif

#if SDL2_CHILD_WINDOWS
// SDL2ChildWindowX11.cpp
extern unsigned long SDL2X11CreateChildWindow( unsigned long Parent, int X, int Y, int Width, int Height, unsigned int SDLWindowFlags );
extern void SDL2X11MoveChildWindow( unsigned long Window, int X, int Y, int Width, int Height );
extern void SDL2X11DestroyChildWindow( unsigned long Window );
extern void SDL2X11ReparentChildWindow( unsigned long Window, unsigned long Parent, int X, int Y );
extern void SDL2X11SelectChildInput( SDL_Window* Window );
extern int SDL2X11SetInputFocus( unsigned long Window );
#endif

/** Whether a child viewport has the keyboard (SDL2Client.cpp gives it back to the toolkit when the toolkit is clicked). */
UBOOL GSDL2ChildViewportHasKeyboard = FALSE;

void FSDL2Viewport::TakeKeyboard()
{
#if SDL2_CHILD_WINDOWS
	if( ChildXWindow && !bChildParked && SDL2X11SetInputFocus( ChildXWindow ) )
	{
		GSDL2ChildViewportHasKeyboard = TRUE;
	}
#endif
}

/** Turns a window handle of the toolkit into the system's window; set by whoever knows the toolkit (UnrealEd). */
void* (*GSDL2NativeParentWindow)( void* ParentWindow, INT& OutOffsetX, INT& OutOffsetY ) = NULL;

/**
 * Makes the window of a child viewport: a child of the toolkit's window, known to SDL as a foreign window that
 * the renderer can draw into.
 */
void FSDL2Viewport::CreateChildWindow( INT X, INT Y, UINT NewSizeX, UINT NewSizeY )
{
#if SDL2_CHILD_WINDOWS
	const char* VideoDriver = SDL_GetCurrentVideoDriver();
	void* NativeParent = GSDL2NativeParentWindow ? GSDL2NativeParentWindow( ParentWindow, ParentOffsetX, ParentOffsetY ) : NULL;
	if( NativeParent == NULL || VideoDriver == NULL || strcmp(VideoDriver,"x11") != 0 )
	{
		appErrorf(TEXT("A viewport inside another window needs SDL's x11 video driver (it is '%s') and a toolkit on X11"),VideoDriver ? UTF8_TO_TCHAR(VideoDriver) : TEXT("none"));
	}
	// (a viewport without a size yet gets one pixel; whoever holds it places it)
	ChildPosX = X;
	ChildPosY = Y;
	ChildXWindow = SDL2X11CreateChildWindow( (unsigned long)NativeParent, ParentOffsetX + X, ParentOffsetY + Y, Max<INT>(NewSizeX,1), Max<INT>(NewSizeY,1), GSDL2WindowFlags );
	if( ChildXWindow == 0 )
	{
		appErrorf(TEXT("The X window of a child viewport could not be made"));
	}
	SDL_SetHint( SDL_HINT_VIDEO_FOREIGN_WINDOW_OPENGL, (GSDL2WindowFlags & SDL_WINDOW_OPENGL) ? "1" : "0" );
	Window = SDL_CreateWindowFrom( (void*)ChildXWindow );
	SDL_SetHint( SDL_HINT_VIDEO_FOREIGN_WINDOW_OPENGL, "0" );
	if( Window == NULL )
	{
		appErrorf(TEXT("SDL_CreateWindowFrom failed: %s"),UTF8_TO_TCHAR(SDL_GetError()));
	}
	SDL2X11SelectChildInput( Window );
	debugf(NAME_Init,TEXT("Child viewport: X window 0x%x in 0x%x at %i,%i, %ux%u"),(UINT)ChildXWindow,(UINT)(PTRINT)NativeParent,ParentOffsetX + X,ParentOffsetY + Y,NewSizeX,NewSizeY);
	SDL_GetMouseState(&MouseX,&MouseY);
	if( NewSizeX && NewSizeY )
	{
		UpdateViewportRHI(FALSE,NewSizeX,NewSizeY,FALSE);
	}
	// (the cursor is asked of the client once the pointer is over the window, as Windows asks it: the client does
	// not have its viewport yet)
#elif PLATFORM_WEB
	// In a page the toolkit's windows are drawn on canvases of the page and have no system window to put a child
	// in: the engine has the page's one canvas, which lies over all the views. Each view draws at its own size and
	// is shown in its place in the canvas (GRHIPageViewRect); one view at a time has the canvas's SDL window, the
	// pointer and the keys (the first one, then the one the editor gives them to: appSDL2GiveCanvasTo).
	bPageChild = TRUE;
	ChildPosX = X;
	ChildPosY = Y;
	PageChildSizeX = NewSizeX;
	PageChildSizeY = NewSizeY;
	if( PageCanvasHolder( Client->Viewports ) == NULL )
	{
		TakePageCanvas();
	}
	else
	{
		if( NewSizeX && NewSizeY )
		{
			UpdateViewportRHI( FALSE, NewSizeX, NewSizeY, FALSE );
		}
		PlacePageViews( Client->Viewports );
	}
#else
	appErrorf(TEXT("This build's SDL client has no viewports inside other windows"));
#endif
}

void FSDL2Viewport::MoveChildWindow( INT X, INT Y, UINT NewSizeX, UINT NewSizeY )
{
#if PLATFORM_WEB
	// (in a page: the place in the parent and the size are kept, and the canvas follows if this view has it)
	if( bPageChild )
	{
		static const UBOOL bTracePageChildren = ParseParam(appCmdLine(),TEXT("childtrace"));
		if( bTracePageChildren )
		{
			debugf(TEXT("childtrace: view %p (canvas %s) to %i,%i, %ux%u in its window"),this,Window ? TEXT("yes") : TEXT("no"),X,Y,NewSizeX,NewSizeY);
		}
		ChildPosX = X;
		ChildPosY = Y;
		const UBOOL bNewSize = NewSizeX != PageChildSizeX || NewSizeY != PageChildSizeY;
		PageChildSizeX = NewSizeX;
		PageChildSizeY = NewSizeY;
		// (each view draws at its own size, into its place in the canvas the views share)
		if( bNewSize && NewSizeX && NewSizeY && PageCanvasHolder( Client->Viewports ) )
		{
			UpdateViewportRHI( FALSE, NewSizeX, NewSizeY, FALSE );
		}
		PlacePageViews( Client->Viewports );
		return;
	}
#endif
#if SDL2_CHILD_WINDOWS
	if( ChildXWindow == 0 || bPerformingSize )
	{
		return;
	}
	static const UBOOL bTraceChildren = ParseParam(appCmdLine(),TEXT("childtrace"));
	if( bTraceChildren )
	{
		debugf(TEXT("childtrace: window 0x%x to %i,%i, %ux%u (was %ux%u)"),(UINT)ChildXWindow,ParentOffsetX + X,ParentOffsetY + Y,NewSizeX,NewSizeY,GetSizeX(),GetSizeY());
	}
	bPerformingSize = TRUE;
	ChildPosX = X;
	ChildPosY = Y;
	SDL2X11MoveChildWindow( ChildXWindow, bChildParked ? 0 : ParentOffsetX + X, bChildParked ? 0 : ParentOffsetY + Y, NewSizeX, NewSizeY );
	// (SDL hears of the new size with its events, and the renderer asks it for the window's size: the events
	// are taken in now. SDL's own call for a size would also put the window where SDL last saw it.)
	SDL_PumpEvents();
	PendingSizeX = PendingSizeY = 0;
	if( NewSizeX != GetSizeX() || NewSizeY != GetSizeY() )
	{
		// (a viewport without area has no render device)
		UpdateViewportRHI( NewSizeX == 0 || NewSizeY == 0, NewSizeX, NewSizeY, FALSE );
	}
	bPerformingSize = FALSE;
#endif
}

void FSDL2Viewport::ParentWindowChanged( UBOOL bGone )
{
#if SDL2_CHILD_WINDOWS
	if( ChildXWindow == 0 )
	{
		return;
	}
	if( bGone )
	{
		// The system window of the toolkit's window is about to be destroyed (the toolkit moves it to another
		// place, or closes it): the viewport's window must not go with it.
		if( !bChildParked )
		{
			SDL2X11ReparentChildWindow( ChildXWindow, 0, 0, 0 );
			bChildParked = TRUE;
		}
	}
	else
	{
		void* NativeParent = GSDL2NativeParentWindow ? GSDL2NativeParentWindow( ParentWindow, ParentOffsetX, ParentOffsetY ) : NULL;
		if( NativeParent )
		{
			SDL2X11ReparentChildWindow( ChildXWindow, (unsigned long)NativeParent, ParentOffsetX + ChildPosX, ParentOffsetY + ChildPosY );
			bChildParked = FALSE;
			if( ViewportClient )
			{
				ViewportClient->RedrawRequested(this);
			}
		}
	}
#endif
}

//
//	FSDL2Viewport::Destroy
//
void FSDL2Viewport::Destroy()
{
	ViewportClient = NULL;

	// Release the viewport RHI.
	UpdateViewportRHI(TRUE,0,0,FALSE);

	// Release the mouse.
	CaptureMouse(FALSE);
	bMouseLockRequested = FALSE;
	if( Window )
	{
		if( SDL_GetRelativeMouseMode() )
		{
			SDL_SetRelativeMouseMode(SDL_FALSE);
		}
		SDL_SetWindowGrab(Window,SDL_FALSE);
	}
	SDL_ShowCursor(SDL_ENABLE);

	for( INT CursorIndex=0; CursorIndex<ARRAY_COUNT(Cursors); CursorIndex++ )
	{
		if( Cursors[CursorIndex] )
		{
			SDL_FreeCursor(Cursors[CursorIndex]);
			Cursors[CursorIndex] = NULL;
		}
	}

#if PLATFORM_WEB
	// (a view of the editor in a page hands the canvas's SDL window on to another view, and is deleted once it has
	// no window: GetWindow answers with nothing from now on)
	if( bPageChild )
	{
		bPageChild = FALSE;
		for( INT ViewportIndex = 0; ViewportIndex < Client->Viewports.Num() && Window; ViewportIndex++ )
		{
			FSDL2Viewport* Other = Client->Viewports(ViewportIndex);
			if( Other != this && Other->bPageChild && Other->ViewportClient )
			{
				Other->Window = Window;
				Window = NULL;
			}
		}
		PlacePageViews( Client->Viewports );
	}
#endif
	// Destroy the viewport's window; the client deletes viewports without one.
	if( Window )
	{
		SDL_DestroyWindow(Window);
		Window = NULL;
	}
#if SDL2_CHILD_WINDOWS
	if( ChildXWindow )
	{
		debugf(NAME_Init,TEXT("Child viewport: X window 0x%x closed"),(UINT)ChildXWindow);
		SDL2X11DestroyChildWindow( ChildXWindow );
		ChildXWindow = 0;
	}
#endif
}

/** Whether the viewport is fullscreen: in a page, whether the page is (the viewport itself is always the canvas). */
UBOOL FSDL2Viewport::IsFullscreen()
{
#if PLATFORM_WEB
	return WebPageIsFullscreen();
#else
	return bWindowFullscreen;
#endif
}

//
//	FSDL2Viewport::Resize
//
void FSDL2Viewport::Resize(UINT NewSizeX,UINT NewSizeY,UBOOL NewFullscreen,INT InPosX, INT InPosY)
{
	// A child viewport has the size of its place in its parent (MoveChildWindow), and is never fullscreen.
	if( ChildXWindow )
	{
		return;
	}
#if PLATFORM_WEB
	// (so has a view of the editor in a page; the canvas's SDL window has the size of the canvas over the views)
	if( bPageChild && Window )
	{
		return;
	}
#endif

	if( bPerformingSize )
	{
		debugf(NAME_Error,TEXT("bPerformingSize == 1, FSDL2Viewport::Resize"));
		appDebugBreak();
		return;
	}

	// This makes sure that the Play From Here window in the editor can't go fullscreen
	if (NewFullscreen && appStricmp(*Name, PLAYWORLD_VIEWPORT_NAME) == 0)
	{
		return;
	}

#if PLATFORM_WEB
	// In a page the viewport is the canvas: it has the canvas's size whatever size is asked for, it is a window
	// (fullscreen is the page's to give), and the game's own resolution stays as it is.
	UINT CanvasSizeX = 0, CanvasSizeY = 0;
	const UBOOL bCanvasSize = WebCanvasSize(CanvasSizeX,CanvasSizeY) && NewSizeX && NewSizeY;
	if( bCanvasSize )
	{
		const UINT AskedSizeX = NewSizeX, AskedSizeY = NewSizeY;
		WebViewportSize(CanvasSizeX,CanvasSizeY,WebMenuOpen(this),NewSizeX,NewSizeY);
		if( !Window )
		{
			debugf(NAME_Init,TEXT("The canvas is %ux%u device pixels: drawing at %ux%u, not at %ux%u"),CanvasSizeX,CanvasSizeY,NewSizeX,NewSizeY,AskedSizeX,AskedSizeY);
		}
		GWebBoxSizeX = CanvasSizeX;
		GWebBoxSizeY = CanvasSizeY;
	}
	// Fullscreen is the page's to give. When the game asks for the other state than the page's (its menu,
	// TOGGLEFULLSCREEN), the page is asked: SDL asks on the canvas, and the front end puts the whole page there.
	// The viewport stays the canvas and follows the size the page then gives it.
	if( Window && !GWebFollowingCanvas && (NewFullscreen != 0) != WebPageIsFullscreen() )
	{
		debugf(TEXT("AttemptFullscreen: the page is asked to %s fullscreen"),NewFullscreen ? TEXT("go") : TEXT("leave"));
		SDL_SetWindowFullscreen(Window,NewFullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
	}
	NewFullscreen = FALSE;
#endif
#if PLATFORM_ANDROID
	// Android's window is the screen, with the system bars hidden (SDL's immersive mode, which goes with fullscreen):
	// borderless fullscreen at the display's size, whatever the inis or a resolution command ask for.
	NewFullscreen = TRUE;
#endif

	bPerformingSize				= TRUE;
#if PLATFORM_WEB
	const UBOOL bWasFullscreen	= FALSE;
#else
	const UBOOL bWasFullscreen	= IsFullscreen();
#endif
	const UBOOL bWasBorderless	= bWasFullscreen && bWindowBorderless;
	const UBOOL bBorderless		= NewFullscreen && (USDL2Client::bBorderlessFullscreen || PLATFORM_ANDROID);
	static const UBOOL bTraceInput = ParseParam(appCmdLine(),TEXT("inputtrace"));
	if( bTraceInput )
	{
		debugf(TEXT("inputtrace: %.2f: resize to %ux%u, fullscreen %i (was %i)"),appSeconds() - GStartTime,NewSizeX,NewSizeY,(INT)NewFullscreen,(INT)bWasFullscreen);
	}

	SDL_DisplayMode ExclusiveMode;
	UBOOL bHaveExclusiveMode = FALSE;
	if( NewFullscreen )
	{
		// (a window that starts fullscreen: the size asked for is the one it has when it leaves fullscreen)
		if( !WindowedSizeX || !WindowedSizeY )
		{
			WindowedSizeX = NewSizeX;
			WindowedSizeY = NewSizeY;
		}
		if( bBorderless )
		{
			// Borderless fullscreen has the display's own size, whatever size is asked for.
			if( bWasBorderless && (NewSizeX != GetSizeX() || NewSizeY != GetSizeY()) )
			{
				debugf(TEXT("Resolution %ux%u not applied: borderless fullscreen stays at %ux%u"),NewSizeX,NewSizeY,GetSizeX(),GetSizeY());
			}
			SDL_DisplayMode Desktop;
			if( SDL_GetDesktopDisplayMode( Window ? Max(SDL_GetWindowDisplayIndex(Window),0) : 0, &Desktop ) == 0 )
			{
				NewSizeX = Desktop.w;
				NewSizeY = Desktop.h;
			}
		}
		else if( GRendererOwnsFullscreen )
		{
			// Make sure we're using a supported fullscreen resolution.
			RHIGetSupportedResolution(NewSizeX,NewSizeY);
		}
		else
		{
			// the display mode nearest to the size asked for
			SDL_DisplayMode Wanted;
			appMemzero( &Wanted, sizeof(Wanted) );
			Wanted.w = NewSizeX;
			Wanted.h = NewSizeY;
			if( SDL_GetClosestDisplayMode( Window ? Max(SDL_GetWindowDisplayIndex(Window),0) : 0, &Wanted, &ExclusiveMode ) )
			{
				bHaveExclusiveMode = TRUE;
				NewSizeX = ExclusiveMode.w;
				NewSizeY = ExclusiveMode.h;
			}
		}
	}
	else if( bWasBorderless && NewSizeX == GetSizeX() && NewSizeY == GetSizeY() && WindowedSizeX && WindowedSizeY )
	{
		// Leaving borderless fullscreen at its own size (Alt+Enter, the settings' screen mode) gives the window
		// back the size it had.
		NewSizeX = WindowedSizeX;
		NewSizeY = WindowedSizeY;
	}

	// A renderer cannot have a viewport without area: keep one pixel of a side that is zero while the other is not.
	if( NewSizeX && !NewSizeY )
	{
		NewSizeY = 1;
	}
	else if( !NewSizeX && NewSizeY )
	{
		NewSizeX = 1;
	}

	if( NewSizeX && NewSizeY )
	{
		// Exclusive fullscreen is SDL's mode change, or the renderer's own (Direct3D sizes the window of an
		// exclusive fullscreen device itself).
		const UBOOL bSDLExclusive = NewFullscreen && !bBorderless && !GRendererOwnsFullscreen;

		if( Window == NULL )
		{
			// Center the window, unless the position is given.
			INT WindowPosX = InPosX;
			INT WindowPosY = InPosY;
			if( WindowPosX == -1 && !Parse(appCmdLine(), TEXT("WindowPosX="), WindowPosX) )
			{
				WindowPosX = SDL_WINDOWPOS_CENTERED;
			}
			if( WindowPosY == -1 && !Parse(appCmdLine(), TEXT("WindowPosY="), WindowPosY) )
			{
				WindowPosY = SDL_WINDOWPOS_CENTERED;
			}

			Uint32 WindowFlags = GSDL2WindowFlags | SDL_WINDOW_RESIZABLE;
#if PLATFORM_WEB
			// (SDL would give a "resizable" canvas its CSS size, in CSS pixels, at every resize of the page)
			WindowFlags &= ~SDL_WINDOW_RESIZABLE;
#endif
			if( bBorderless )
			{
				WindowFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
			}
			else if( bSDLExclusive )
			{
				WindowFlags |= SDL_WINDOW_FULLSCREEN;
			}

			// (a borderless window is made with the size it will have as a window)
#if PLATFORM_WEB
			// (the window is the canvas: it has the canvas's size, whatever size the frame shown in it has)
			const UINT CreateSizeX = bCanvasSize ? CanvasSizeX : NewSizeX;
			const UINT CreateSizeY = bCanvasSize ? CanvasSizeY : NewSizeY;
#else
			const UINT CreateSizeX = bBorderless ? WindowedSizeX : NewSizeX;
			const UINT CreateSizeY = bBorderless ? WindowedSizeY : NewSizeY;
#endif
			Window = SDL_CreateWindow( TCHAR_TO_UTF8(*Name), WindowPosX, WindowPosY, CreateSizeX, CreateSizeY, WindowFlags );
			if( Window == NULL )
			{
				appErrorf(TEXT("SDL_CreateWindow(%ux%u) failed: %s"), CreateSizeX, CreateSizeY, UTF8_TO_TCHAR(SDL_GetError()));
			}
			SDL_SetWindowMinimumSize(Window,320,240);
#if !PLATFORM_WEB
			// (the game's icon; on Windows the exe's own resource is the window's icon already)
			SDL_Surface* Icon = SDL_CreateRGBSurfaceFrom( (void*)GUT3Icon, GUT3IconSize, GUT3IconSize, 32, GUT3IconSize * 4, 0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000 );
			if( Icon )
			{
				SDL_SetWindowIcon( Window, Icon );
				SDL_FreeSurface( Icon );
			}
#endif
			SDL_GetMouseState(&MouseX,&MouseY);
		}
		else
		{
			if( bWasFullscreen && !NewFullscreen )
			{
				// SDL 2 on X11 puts the window back with the borders of a fullscreen window, none, in mind:
				// lower and further right by its title and frame, more each time. Tell it a place that
				// allows for them.
				const char* VideoDriver = SDL_GetCurrentVideoDriver();
				if( (SDL_GetWindowFlags(Window) & SDL_WINDOW_FULLSCREEN) && WindowedPosX != (INT)SDL_WINDOWPOS_UNDEFINED && VideoDriver && strcmp(VideoDriver,"x11") == 0 )
				{
					SDL_SetWindowPosition(Window,WindowedPosX - WindowedBorderLeft,WindowedPosY - WindowedBorderTop);
				}
				SDL_SetWindowFullscreen(Window,0);
			}
			else if( !bWasFullscreen && NewFullscreen )
			{
				SDL_GetWindowPosition(Window,&WindowedPosX,&WindowedPosY);
				WindowedBorderLeft = WindowedBorderTop = 0;
				SDL_GetWindowBordersSize(Window,&WindowedBorderTop,&WindowedBorderLeft,NULL,NULL);
			}

			if( !NewFullscreen || bSDLExclusive )
			{
#if PLATFORM_WEB
				if( bCanvasSize )
				{
					SDL_SetWindowSize(Window,CanvasSizeX,CanvasSizeY);
				}
				else
#endif
				SDL_SetWindowSize(Window,NewSizeX,NewSizeY);
			}
			if( bBorderless )
			{
				// SDL's desktop fullscreen: the display keeps its mode.
				SDL_SetWindowFullscreen(Window,SDL_WINDOW_FULLSCREEN_DESKTOP);
			}
			else if( bSDLExclusive )
			{
				if( bHaveExclusiveMode )
				{
					SDL_SetWindowDisplayMode(Window,&ExclusiveMode);
				}
				SDL_SetWindowFullscreen(Window,SDL_WINDOW_FULLSCREEN);
			}
		}
		if( bTraceInput )
		{
			debugf(TEXT("inputtrace: %.2f: window set"),appSeconds() - GStartTime);
		}

		PendingSizeX = PendingSizeY = 0;
		bWindowFullscreen = NewFullscreen;
		bWindowBorderless = bBorderless;
		if( !NewFullscreen )
		{
			WindowedSizeX = NewSizeX;
			WindowedSizeY = NewSizeY;
		}
		if( bBorderless && !bWasBorderless )
		{
			debugf(TEXT("Borderless fullscreen at %ux%u"),NewSizeX,NewSizeY);
		}
#if !PLATFORM_WEB
		if( NewFullscreen != bWasFullscreen || (NewFullscreen && !bBorderless) )
		{
			// (what the window and the display are now, as SDL has them)
			SDL_DisplayMode Mode;
			appMemzero(&Mode,sizeof(Mode));
			SDL_GetCurrentDisplayMode( Max(SDL_GetWindowDisplayIndex(Window),0), &Mode );
			INT WindowX = 0, WindowY = 0;
			SDL_GetWindowSize(Window,&WindowX,&WindowY);
			const Uint32 Flags = SDL_GetWindowFlags(Window);
			debugf( TEXT("SDL2 viewport: %s, the window %ix%i, the display in %ix%i at %i Hz"),
				(Flags & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP ? TEXT("borderless fullscreen") : (Flags & SDL_WINDOW_FULLSCREEN) ? TEXT("exclusive fullscreen") : TEXT("a window"),
				WindowX, WindowY, Mode.w, Mode.h, Mode.refresh_rate );
		}
#endif

		// Initialize the viewport's render device. A borderless window is a window to the renderer: "fullscreen"
		// there is a display mode of the game's own.
		UpdateViewportRHI(FALSE,NewSizeX,NewSizeY,NewFullscreen && !bBorderless);
		if( bTraceInput )
		{
			debugf(TEXT("inputtrace: %.2f: renderer set"),appSeconds() - GStartTime);
		}

		// Update system settings which actually saves the resolution. It is the window's: borderless fullscreen
		// leaves it as it is.
#if PLATFORM_WEB
		if( !bCanvasSize )
#endif
		GSystemSettings.SetResolution(bBorderless ? WindowedSizeX : NewSizeX, bBorderless ? WindowedSizeY : NewSizeY, NewFullscreen);
	}
	else
	{
		UpdateViewportRHI(TRUE,NewSizeX,NewSizeY,NewFullscreen && !bBorderless);
	}

	bPerformingSize = FALSE;

	UpdateMouseCursor();
	UpdateMouseLock();
	if( bTraceInput )
	{
		debugf(TEXT("inputtrace: %.2f: resized"),appSeconds() - GStartTime);
	}
}

//
//	FSDL2Viewport::ShutdownAfterError - Minimalist shutdown.
//
void FSDL2Viewport::ShutdownAfterError()
{
	if( Window )
	{
		SDL_DestroyWindow(Window);
		Window = NULL;
	}
}

UBOOL FSDL2Viewport::HasFocus() const
{
	// A child viewport has the keyboard while the pointer is over it, or while it holds the mouse: the keyboard
	// focus of the window system stays with the toolkit's window around it.
	if( ChildXWindow )
	{
		return Window && ( bCapturingMouseInput || SDL_GetMouseFocus() == Window );
	}
	// a window of the dummy video driver is never focused by anything; it is the only one, so it has the input
	return Window && ( Client->bNoDisplay || (SDL_GetWindowFlags(Window) & SDL_WINDOW_INPUT_FOCUS) );
}

void FSDL2Viewport::ShowCursor( UBOOL bVisible )
{
	SDL_ShowCursor( bVisible ? SDL_ENABLE : SDL_DISABLE );
}

void FSDL2Viewport::CaptureMouse( UBOOL bCapture )
{
	if( bCapture != bCapturingMouseInput )
	{
		bCapturingMouseInput = bCapture;
		// movement that came before the capture is not the new owner's
		if( bCapture )
		{
			MouseDeltaX = MouseDeltaY = 0;
		}
		SDL_CaptureMouse( bCapture ? SDL_TRUE : SDL_FALSE );
	}
}

void FSDL2Viewport::LockMouseToWindow(UBOOL bLock)
{
	bMouseLockRequested = bLock;
	UpdateMouseLock();
}

/**
 * Asks the viewport client which cursor the system should show over the viewport, and shows it.
 */
void FSDL2Viewport::UpdateMouseCursor()
{
	if( Window == NULL )
	{
		return;
	}

	EMouseCursor NewCursor = MC_Arrow;
	if( IsFullscreen() )
	{
		NewCursor = MC_None;
	}
	else if( ViewportClient )
	{
		NewCursor = ViewportClient->GetCursor(this,MouseX,MouseY);
	}
#if PLATFORM_WEB
	// (the game's viewport in a page: the page's own arrow is the menus' cursor, and none shows while it is locked)
	if( ShowsSystemCursorForUI() )
	{
		NewCursor = WebPointerLocked() ? MC_None : MC_Arrow;
	}
#endif

	// MC_NoChange: somebody else sets the cursor.
	if( NewCursor == MC_NoChange || NewCursor == SystemMouseCursor )
	{
		return;
	}
	SystemMouseCursor = NewCursor;

	if( SystemMouseCursor == MC_None )
	{
		SDL_ShowCursor(SDL_DISABLE);
	}
	else
	{
		if( Cursors[SystemMouseCursor] == NULL )
		{
			SDL_SystemCursor CursorId = SDL_SYSTEM_CURSOR_ARROW;
			switch(SystemMouseCursor)
			{
				case MC_Arrow:					CursorId = SDL_SYSTEM_CURSOR_ARROW; break;
				case MC_Cross:					CursorId = SDL_SYSTEM_CURSOR_CROSSHAIR; break;
				case MC_SizeAll:				CursorId = SDL_SYSTEM_CURSOR_SIZEALL; break;
				case MC_SizeUpRightDownLeft:	CursorId = SDL_SYSTEM_CURSOR_SIZENESW; break;
				case MC_SizeUpLeftDownRight:	CursorId = SDL_SYSTEM_CURSOR_SIZENWSE; break;
				case MC_SizeLeftRight:			CursorId = SDL_SYSTEM_CURSOR_SIZEWE; break;
				case MC_SizeUpDown:				CursorId = SDL_SYSTEM_CURSOR_SIZENS; break;
				case MC_Hand:					CursorId = SDL_SYSTEM_CURSOR_HAND; break;
				default:						break;
			};
			Cursors[SystemMouseCursor] = SDL_CreateSystemCursor(CursorId);
		}
		if( Cursors[SystemMouseCursor] )
		{
			SDL_SetCursor(Cursors[SystemMouseCursor]);
		}
		SDL_ShowCursor(SDL_ENABLE);
	}
}

/**
 * Keeps the mouse inside the window when it should be, and switches to relative movement while no cursor is shown.
 */
void FSDL2Viewport::UpdateMouseLock()
{
	if( Window == NULL )
	{
		return;
	}

	const UBOOL bIsSystemCursorVisible	= (SystemMouseCursor != MC_None);
	const UBOOL bIsGameCursorVisible	= (GEngine && GEngine->GameViewport && GEngine->GameViewport->bDisplayingUIMouseCursor);
	const UBOOL bIsAnyCursorVisible		= bIsSystemCursorVisible || bIsGameCursorVisible;
	// Without a cursor the mouse is relative, which keeps the pointer in by itself. With one, the pointer is
	// kept in the window when the game asks for it and in exclusive fullscreen; a borderless window lets it go.
	UBOOL bShouldBeRelative				= HasFocus() && !bIsAnyCursorVisible;
#if PLATFORM_WEB
	// (the game's viewport in a page: relative, and the page's pointer locked, in play only)
	if( ShowsSystemCursorForUI() )
	{
		const TCHAR* Why = TEXT("");
		bShouldBeRelative = WebPointerLocked( &Why );
		static const UBOOL bUfrontLog = ParseParam( appCmdLine(), TEXT("UFRONTLOG") );
		if( bShouldBeRelative != WebPointerState )
		{
			WebPointerState = bShouldBeRelative;
			if( bUfrontLog )
			{
				debugf( NAME_Log, TEXT("[webmouse] relative=%i (%s)"), (INT)bShouldBeRelative, Why );
			}
		}
	}
#endif
	const UBOOL bShouldMouseLock		= HasFocus() && !bShouldBeRelative && ((IsFullscreen() && !bWindowBorderless && !PLATFORM_WEB) || bMouseLockRequested);

	if( bShouldMouseLock != (SDL_GetWindowGrab(Window) == SDL_TRUE) )
	{
		SDL_SetWindowGrab( Window, bShouldMouseLock ? SDL_TRUE : SDL_FALSE );
	}

	// With no cursor on screen the mouse only steers: relative movement does not stop at the window's edge.
	if( bShouldBeRelative != (SDL_GetRelativeMouseMode() == SDL_TRUE) )
	{
		SDL_SetRelativeMouseMode( bShouldBeRelative ? SDL_TRUE : SDL_FALSE );
		if( !bShouldBeRelative )
		{
			SDL_GetMouseState(&MouseX,&MouseY);
			WindowToViewport(MouseX,MouseY);
		}
	}
}

#if PLATFORM_WEB
/**
 * In a page the game's menus take the page's own pointer, as the menus of the UE1 and UE2 games there do: the browser
 * shows it, the menus follow it and draw no cursor of their own, and it is never locked. It is locked (relative
 * movement, SDL asks the page for the pointer lock) only in play: a level other than the front end's, with the
 * viewport focused and no scene on top that shows a cursor. The scoreboard and the console keep it locked; Esc's menu,
 * its message boxes and the map vote free it.
 */
UBOOL FSDL2Viewport::ShowsSystemCursorForUI() const
{
	return GIsGame && !bPageChild && GEngine && GEngine->GameViewport && ViewportClient == GEngine->GameViewport;
}

UBOOL FSDL2Viewport::WebPointerLocked( const TCHAR** OutWhy ) const
{
	UBOOL bLocked = FALSE;
	const TCHAR* Why = NULL;
	if( !HasFocus() )
	{
		Why = TEXT("no focus");
	}
	else
	{
		bLocked = !SDL2MenusUp( &Why );
	}
	if( OutWhy )
	{
		*OutWhy = Why;
	}
	return bLocked;
}
#else
UBOOL FSDL2Viewport::ShowsSystemCursorForUI() const
{
	return FALSE;
}
#endif

//
//	FSDL2Viewport::CaptureJoystickInput
//
UBOOL FSDL2Viewport::CaptureJoystickInput(UBOOL Capture)
{
	bCapturingJoystickInput	= Capture;

	return bCapturingJoystickInput;
}

//
//	FSDL2Viewport::KeyState
//
UBOOL FSDL2Viewport::KeyState(FName Key) const
{
	if( ButtonsDown.ContainsItem(Key) )
	{
		return TRUE;
	}
	const INT* KeyCode = Client->KeyMapNameToVirtual.Find(Key);
	if( KeyCode )
	{
		// two keys can share a name (the two Enter keys)
		for( INT KeyIndex=0; KeyIndex<KeysDown.Num(); KeyIndex++ )
		{
			const FName* DownName = Client->KeyMapVirtualToName.Find(KeysDown(KeyIndex));
			if( DownName && *DownName == Key )
			{
				return TRUE;
			}
		}
	}
	return FALSE;
}

INT FSDL2Viewport::GetMouseX()
{
	return MouseX;
}

INT FSDL2Viewport::GetMouseY()
{
	return MouseY;
}

void FSDL2Viewport::GetMousePos( FIntPoint& MousePosition )
{
	MousePosition.X = MouseX;
	MousePosition.Y = MouseY;
}

//
//	The viewport's pixels and the window's are not the same ones while the frame is fitted into a window of
//	another size (fullscreen, or a window being sized).
//
void FSDL2Viewport::WindowToViewport( INT& X, INT& Y ) const
{
#if PLATFORM_WEB
	// (a view of the editor in a page: the window is the canvas over all the views, and the view is its place in it)
	if( bPageChild )
	{
		X = Clamp<INT>( X - PageOffsetX, 0, Max<INT>( (INT)GetSizeX() - 1, 0 ) );
		Y = Clamp<INT>( Y - PageOffsetY, 0, Max<INT>( (INT)GetSizeY() - 1, 0 ) );
		return;
	}
#endif
	INT WindowSizeX = 0, WindowSizeY = 0;
	SDL_GetWindowSize(Window,&WindowSizeX,&WindowSizeY);
	const INT FrameSizeX = GetSizeX();
	const INT FrameSizeY = GetSizeY();
	if( FrameSizeX > 0 && FrameSizeY > 0 && WindowSizeX > 0 && WindowSizeY > 0 && (WindowSizeX != FrameSizeX || WindowSizeY != FrameSizeY) )
	{
		INT FitX = 0, FitY = 0, FitSizeX = WindowSizeX, FitSizeY = WindowSizeY;
		if( !GRendererOwnsFullscreen )
		{
			RHIFitFrameInWindow(FrameSizeX,FrameSizeY,WindowSizeX,WindowSizeY,FitX,FitY,FitSizeX,FitSizeY);
		}
		X = Clamp( (X - FitX) * FrameSizeX / FitSizeX, 0, FrameSizeX - 1 );
		Y = Clamp( (Y - FitY) * FrameSizeY / FitSizeY, 0, FrameSizeY - 1 );
	}
}

void FSDL2Viewport::ViewportToWindow( INT& X, INT& Y ) const
{
#if PLATFORM_WEB
	if( bPageChild )
	{
		X += PageOffsetX;
		Y += PageOffsetY;
		return;
	}
#endif
	INT WindowSizeX = 0, WindowSizeY = 0;
	SDL_GetWindowSize(Window,&WindowSizeX,&WindowSizeY);
	const INT FrameSizeX = GetSizeX();
	const INT FrameSizeY = GetSizeY();
	if( FrameSizeX > 0 && FrameSizeY > 0 && WindowSizeX > 0 && WindowSizeY > 0 && (WindowSizeX != FrameSizeX || WindowSizeY != FrameSizeY) )
	{
		INT FitX = 0, FitY = 0, FitSizeX = WindowSizeX, FitSizeY = WindowSizeY;
		if( !GRendererOwnsFullscreen )
		{
			RHIFitFrameInWindow(FrameSizeX,FrameSizeY,WindowSizeX,WindowSizeY,FitX,FitY,FitSizeX,FitSizeY);
		}
		X = FitX + X * FitSizeX / FrameSizeX;
		Y = FitY + Y * FitSizeY / FrameSizeY;
	}
}

void FSDL2Viewport::SetMouse(INT x, INT y)
{
	if( Window )
	{
		INT WindowX = x, WindowY = y;
		ViewportToWindow(WindowX,WindowY);
		SDL_WarpMouseInWindow(Window,WindowX,WindowY);
	}
	// the system reports the move later; the game reads the position back at once
	MouseX = x;
	MouseY = y;
}

//
//	FSDL2Viewport::InvalidateDisplay
//
void FSDL2Viewport::InvalidateDisplay()
{
	// As a window's invalidation on Windows: the redraw comes later, from the client's tick. A redraw in the middle
	// of what asked for it drew objects a garbage collection was taking (the generic browser updates its list when
	// the collection serializes it).
	bRedrawPending = TRUE;
}

void FSDL2Viewport::Tick( FLOAT DeltaTime )
{
#if PLATFORM_WEB
	// (a view's window may move without a new size, or be hidden: the canvas and the views' places follow, once a
	// frame, from the view that has the canvas's SDL window)
	if( bPageChild && Window )
	{
		PlacePageViews( Client->Viewports );
	}
#endif
	if( bRedrawPending )
	{
		bRedrawPending = FALSE;
		if( ViewportClient )
		{
			ViewportClient->RedrawRequested(this);
		}
	}

	ReplayTouchEvents();

	// The window the user is sizing: the viewport takes its size once it has rested for a moment (every step
	// of a drag would make the renderer's targets again); until then the frame is fitted into the window.
	if( PendingSizeX && PendingSizeY && !bPerformingSize && appSeconds() - PendingSizeTime > 0.25 )
	{
		const UINT NewSizeX = PendingSizeX;
		const UINT NewSizeY = PendingSizeY;
		PendingSizeX = PendingSizeY = 0;
		if( NewSizeX != GetSizeX() || NewSizeY != GetSizeY() )
		{
			if( !IsFullscreen() )
			{
				Resize( NewSizeX, NewSizeY, FALSE );
			}
			else if( bWindowBorderless )
			{
				// (the window manager gave the borderless window another size than the display's mode)
				UpdateViewportRHI(FALSE,NewSizeX,NewSizeY,FALSE);
			}
			if( ViewportClient )
			{
				ViewportClient->ReceivedFocus(this);
			}
		}
	}

#if PLATFORM_WEB
	// The page gave the canvas another size (its window is being sized, it went fullscreen, the zoom changed):
	// the viewport takes it at once, and again as the size goes on changing, leaving between two resizes a few
	// times what a resize takes so that a drag stays fluid.
	{
		static DOUBLE LastResizeEnd = 0.0, LastResizeCost = 0.0, LastChange = 0.0, WorstCost = 0.0;
		static INT NumResizes = 0;
		UINT CanvasSizeX = 0, CanvasSizeY = 0;
		const DOUBLE Now = appSeconds();
		if( Window && !bPageChild && !bPerformingSize && WebCanvasSize(CanvasSizeX,CanvasSizeY) && (CanvasSizeX != GWebBoxSizeX || CanvasSizeY != GWebBoxSizeY) )
		{
			if( Now - LastResizeEnd >= Min( 0.25, 3.0 * LastResizeCost ) )
			{
				// (Resize works the frame's size out from the canvas's)
				GWebFollowingCanvas = TRUE;
				Resize( CanvasSizeX, CanvasSizeY, FALSE );
				GWebFollowingCanvas = FALSE;
				LastResizeEnd = appSeconds();
				LastResizeCost = LastResizeEnd - Now;
				WorstCost = Max( WorstCost, LastResizeCost );
				LastChange = LastResizeEnd;
				NumResizes++;
				if( ViewportClient )
				{
					ViewportClient->ReceivedFocus(this);
				}
			}
		}
		else if( NumResizes && Now - LastChange > 0.5 )
		{
			// (one line when the size has come to rest, not one per step of a drag)
			debugf(TEXT("The viewport follows the canvas: %ux%u in a canvas of %ux%u after %i resize(s), the slowest %.1f ms"),GetSizeX(),GetSizeY(),GWebBoxSizeX,GWebBoxSizeY,NumResizes,WorstCost * 1000.0);
			NumResizes = 0;
			WorstCost = 0.0;
		}
	}
#endif

	// Update the cursor and the mouse lock every frame.
	UpdateMouseCursor();
	UpdateMouseLock();
}

//
//	FSDL2Viewport::ProcessInput
//
void FSDL2Viewport::ProcessInput( FLOAT DeltaTime )
{
	if( !ViewportClient )
	{
		return;
	}

	// Mouse movement gathered from the events of this frame. Up is positive.
	const INT DeltaX = MouseDeltaX;
	const INT DeltaY = MouseDeltaY;
	MouseDeltaX = MouseDeltaY = 0;
	if( HasFocus() || bCapturingMouseInput || ViewportClient->RequiresUncapturedAxisInput() )
	{
		if( DeltaX )
		{
			ViewportClient->InputAxis( this, 0, KEY_MouseX, DeltaX, DeltaTime );
		}
		if( DeltaY )
		{
			ViewportClient->InputAxis( this, 0, KEY_MouseY, DeltaY, DeltaTime );
		}
	}

	// Game pads, for the viewport that has the focus (as the Windows client reads them).
	if( HasFocus() && (bCapturingJoystickInput || ViewportClient->RequiresUncapturedAxisInput()) )
	{
		Client->ReadPads( this, DeltaTime );
	}

	// Mouse buttons repeat while they are held.
	if( GIsGame )
	{
		// (a handler may release a button: walk a copy)
		TArray<FName> HeldButtons = ButtonsDown;
		for( INT ButtonIndex=0; ButtonIndex<HeldButtons.Num() && ViewportClient; ButtonIndex++ )
		{
			ViewportClient->InputKey(this, 0, HeldButtons(ButtonIndex), IE_Repeat);
		}
	}
}

void FSDL2Viewport::SetKeyDown( INT KeyCode, UBOOL bDown )
{
	if( bDown )
	{
		KeysDown.AddUniqueItem(KeyCode);
	}
	else
	{
		KeysDown.RemoveItem(KeyCode);
	}
}

/** Whether the client gives double clicks (SDL2Client.cpp), and the X server's time of the last press it read (0: none). */
extern UBOOL GSDL2DoubleClicks;
extern DWORD GSDL2LastXPressTime;

/**
 * The second press of a double click is a double click where the Windows client's window class asks for them
 * (outside the game: the game's interface makes its own), with Windows' defaults: within 500 ms and 4 pixels of
 * the first press, which was not itself the second of one. The time is the X server's where it is known.
 */
UBOOL FSDL2Viewport::IsDoubleClick( const SDL_MouseButtonEvent& Button )
{
	if( !GSDL2DoubleClicks )
	{
		return FALSE;
	}
	const DWORD Now = GSDL2LastXPressTime ? GSDL2LastXPressTime : (DWORD)Button.timestamp;
	const UBOOL bDouble = !bLastPressDouble && LastPressTime != 0 && LastPressButton == Button.button
		&& Now - LastPressTime <= 500 && Abs(Button.x - LastPressX) <= 4 && Abs(Button.y - LastPressY) <= 4;
	LastPressButton = Button.button;
	LastPressX = Button.x;
	LastPressY = Button.y;
	LastPressTime = Now ? Now : 1;
	bLastPressDouble = bDouble;
	return bDouble;
}

void FSDL2Viewport::ButtonEvent( FName Key, UBOOL bDown, UBOOL bDoubleClick )
{
	if( Key == NAME_None )
	{
		return;
	}
	if( bDown )
	{
		ButtonsDown.AddUniqueItem(Key);
		if( ViewportClient )
		{
			ViewportClient->InputKey(this,0,Key,bDoubleClick ? IE_DoubleClick : IE_Pressed);
		}
	}
	else
	{
		// a release without the press that this viewport saw is not passed on
		const UBOOL bChangedState = ButtonsDown.RemoveItem(Key) > 0;
		if( ViewportClient && bChangedState )
		{
			ViewportClient->InputKey(this,0,Key,IE_Released);
		}
	}
}

/**
 * Lets go of everything that is held: the releases go to another window once the focus is lost.
 */
void FSDL2Viewport::ReleaseButtons()
{
	TArray<FName> HeldButtons = ButtonsDown;
	for( INT ButtonIndex=0; ButtonIndex<HeldButtons.Num(); ButtonIndex++ )
	{
		ButtonEvent( HeldButtons(ButtonIndex), FALSE );
	}

	TArray<INT> HeldKeys = KeysDown;
	KeysDown.Empty();
	for( INT KeyIndex=0; KeyIndex<HeldKeys.Num(); KeyIndex++ )
	{
		const FName* Key = Client->KeyMapVirtualToName.Find(HeldKeys(KeyIndex));
		if( Key && ViewportClient )
		{
			ViewportClient->InputKey(this,0,*Key,IE_Released);
		}
	}
}

static FName MapMouseButtonToName( Uint8 Button )
{
	switch( Button )
	{
		case SDL_BUTTON_LEFT:	return KEY_LeftMouseButton;
		case SDL_BUTTON_MIDDLE:	return KEY_MiddleMouseButton;
		case SDL_BUTTON_RIGHT:	return KEY_RightMouseButton;
		case SDL_BUTTON_X1:		return KEY_ThumbMouseButton;
		case SDL_BUTTON_X2:		return KEY_ThumbMouseButton2;
		default:				return NAME_None;
	}
}

// The key code a key has on a US layout: keys are named by their position, as the sibling engines' clients name
// them, so that bindings do not move with the keyboard layout. Text typed comes from SDL's text events.
static INT SDL2PositionalKeyCode( const SDL_Keysym& Sym )
{
	const INT Code = Sym.scancode;
	if( Code >= SDL_SCANCODE_A && Code <= SDL_SCANCODE_Z )
	{
		return SDLK_a + (Code - SDL_SCANCODE_A);
	}
	if( Code >= SDL_SCANCODE_1 && Code <= SDL_SCANCODE_9 )
	{
		return SDLK_1 + (Code - SDL_SCANCODE_1);
	}
	switch( Code )
	{
		case SDL_SCANCODE_0:			return SDLK_0;
		case SDL_SCANCODE_MINUS:		return SDLK_MINUS;
		case SDL_SCANCODE_EQUALS:		return SDLK_EQUALS;
		case SDL_SCANCODE_LEFTBRACKET:	return SDLK_LEFTBRACKET;
		case SDL_SCANCODE_RIGHTBRACKET:	return SDLK_RIGHTBRACKET;
		case SDL_SCANCODE_BACKSLASH:	return SDLK_BACKSLASH;
		case SDL_SCANCODE_NONUSHASH:	return SDLK_BACKSLASH;
		case SDL_SCANCODE_SEMICOLON:	return SDLK_SEMICOLON;
		case SDL_SCANCODE_APOSTROPHE:	return SDLK_QUOTE;
		case SDL_SCANCODE_GRAVE:		return SDLK_BACKQUOTE;
		case SDL_SCANCODE_COMMA:		return SDLK_COMMA;
		case SDL_SCANCODE_PERIOD:		return SDLK_PERIOD;
		case SDL_SCANCODE_SLASH:		return SDLK_SLASH;
		default:						return Sym.sym;
	}
}

#if PLATFORM_ANDROID
/** Back asked whether to exit: its release is swallowed too. */
static UBOOL GBackAskedExit = FALSE;
#endif

/** The touch's mouse events held back from earlier ticks, up to and with the first press or release among them. */
void FSDL2Viewport::ReplayTouchEvents()
{
	bReplayingTouch = TRUE;
	while( DeferredTouchEvents.Num() > 0 && DeferredTouchEvents(0).Tick < GSDL2ClientTicks && Window )
	{
		const SDL_Event Event = DeferredTouchEvents(0).Event;
		DeferredTouchEvents.Remove( 0 );
		HandleEvent( Event );
		if( Event.type != SDL_MOUSEMOTION )
		{
			// (the rest in the ticks after: the UI sees this one first)
			for( INT EventIndex=0; EventIndex<DeferredTouchEvents.Num(); EventIndex++ )
			{
				DeferredTouchEvents(EventIndex).Tick = GSDL2ClientTicks;
			}
			break;
		}
	}
	bReplayingTouch = FALSE;
}

//
//	FSDL2Viewport::HandleEvent - one event of the window of this viewport.
//
void FSDL2Viewport::HandleEvent( const SDL_Event& Event )
{
	if( !Window )
	{
		return;
	}

	// A touch's press, and everything of the touch's mouse after it until it is replayed, waits (ReplayTouchEvents).
	if( !bReplayingTouch &&
		( ((Event.type == SDL_MOUSEBUTTONDOWN || Event.type == SDL_MOUSEBUTTONUP) && Event.button.which == SDL_TOUCH_MOUSEID)
		|| (Event.type == SDL_MOUSEMOTION && Event.motion.which == SDL_TOUCH_MOUSEID && DeferredTouchEvents.Num() > 0) ) )
	{
		FDeferredTouchEvent& Deferred = DeferredTouchEvents(DeferredTouchEvents.Add());
		Deferred.Event = Event;
		Deferred.Tick = GSDL2ClientTicks;
		return;
	}

#if PLATFORM_WEB
	// A view of the editor in a page has the pointer for the canvas over all the views: a button pressed over
	// another view (the topmost one there) gives that view the pointer and the keys, and the press is its; the
	// pointer moving over another view with no button held is no one's.
	if( bPageChild && (Event.type == SDL_MOUSEBUTTONDOWN || (Event.type == SDL_MOUSEMOTION && Event.motion.state == 0)) )
	{
		const INT X = Event.type == SDL_MOUSEBUTTONDOWN ? Event.button.x : Event.motion.x;
		const INT Y = Event.type == SDL_MOUSEBUTTONDOWN ? Event.button.y : Event.motion.y;
		// (a second button pressed during a drag is the drag's, wherever the pointer is)
		const UBOOL bDragging = Event.type == SDL_MOUSEBUTTONDOWN && (SDL_GetMouseState( NULL, NULL ) & ~SDL_BUTTON(Event.button.button)) != 0;
		FSDL2Viewport* Topmost = bDragging || SDL_GetRelativeMouseMode() ? this : PageViewAt( Client->Viewports, X, Y );
		if( Topmost != this )
		{
			if( Topmost && Event.type == SDL_MOUSEBUTTONDOWN )
			{
				Topmost->TakePageCanvas();
				Topmost->HandleEvent( Event );
			}
			return;
		}
		if( Event.type == SDL_MOUSEBUTTONDOWN )
		{
			// (the moves that brought the pointer here were no one's: the press says where it is)
			if( !SDL_GetRelativeMouseMode() )
			{
				MouseX = X;
				MouseY = Y;
				WindowToViewport( MouseX, MouseY );
			}
			if( GSDL2PageWindowPressed )
			{
				GSDL2PageWindowPressed( ParentWindow );
			}
		}
	}
	// A key typed into a control of the toolkit is no view's (a release is: the key may have gone down in the view).
	if( bPageChild && (Event.type == SDL_KEYDOWN || Event.type == SDL_TEXTINPUT) && GSDL2PageToolkitHasKeys && GSDL2PageToolkitHasKeys() )
	{
		return;
	}
	// The wheel is the topmost view's under the pointer, whichever view has the pointer and the keys.
	if( bPageChild && Event.type == SDL_MOUSEWHEEL && !SDL_GetRelativeMouseMode() )
	{
		INT X = 0, Y = 0;
		const Uint32 Buttons = SDL_GetMouseState( &X, &Y );
		FSDL2Viewport* Topmost = Buttons ? this : PageViewAt( Client->Viewports, X, Y );
		if( Topmost != this )
		{
			if( Topmost && Event.wheel.y != 0 )
			{
				const FName Key = Event.wheel.y > 0 ? KEY_MouseScrollUp : KEY_MouseScrollDown;
				Topmost->ViewportClient->InputKey( Topmost, 0, Key, IE_Pressed );
				if( Topmost->ViewportClient )
				{
					Topmost->ViewportClient->InputKey( Topmost, 0, Key, IE_Released );
				}
			}
			return;
		}
	}
#endif

	// -inputtrace: what the window system sends, in the log
	static const UBOOL bTraceInput = ParseParam(appCmdLine(),TEXT("inputtrace"));
	if( bTraceInput )
	{
		switch( Event.type )
		{
			case SDL_WINDOWEVENT:
			{
				INT BorderTop = -1, BorderLeft = -1;
				SDL_GetWindowBordersSize(Window,&BorderTop,&BorderLeft,NULL,NULL);
				debugf(TEXT("inputtrace: %.2f: window event %i (%i,%i), borders %i %i"),appSeconds() - GStartTime,(INT)Event.window.event,(INT)Event.window.data1,(INT)Event.window.data2,BorderTop,BorderLeft);
				break;
			}
			case SDL_MOUSEMOTION:		debugf(TEXT("inputtrace: %.2f: mouse at %i,%i moved %i,%i relative=%i grab=%i"),appSeconds() - GStartTime,(INT)Event.motion.x,(INT)Event.motion.y,(INT)Event.motion.xrel,(INT)Event.motion.yrel,(INT)SDL_GetRelativeMouseMode(),(INT)SDL_GetWindowGrab(Window)); break;
			case SDL_MOUSEBUTTONDOWN:
			case SDL_MOUSEBUTTONUP:		debugf(TEXT("inputtrace: %.2f: mouse button %i %s at %i,%i, click %i"),appSeconds() - GStartTime,(INT)Event.button.button,Event.type == SDL_MOUSEBUTTONDOWN ? TEXT("down") : TEXT("up"),(INT)Event.button.x,(INT)Event.button.y,(INT)Event.button.clicks); break;
			case SDL_KEYDOWN:
			case SDL_KEYUP:				debugf(TEXT("inputtrace: %.2f: key %i at position %i %s"),appSeconds() - GStartTime,(INT)Event.key.keysym.sym,(INT)Event.key.keysym.scancode,Event.type == SDL_KEYDOWN ? TEXT("down") : TEXT("up")); break;
			default: break;
		}
	}

	switch( Event.type )
	{
		case SDL_QUIT:
			if( ViewportClient )
			{
				ViewportClient->CloseRequested(this);
			}
			break;

		case SDL_WINDOWEVENT:
			switch( Event.window.event )
			{
				case SDL_WINDOWEVENT_CLOSE:
					if( ViewportClient )
					{
						ViewportClient->CloseRequested(this);
					}
					break;

				case SDL_WINDOWEVENT_EXPOSED:
					if( ViewportClient )
					{
						ViewportClient->RedrawRequested(this);
					}
					break;

				case SDL_WINDOWEVENT_SIZE_CHANGED:
				{
					// the user (or the window manager) gave the window another size
					// (in a page the size is the canvas's, followed in Tick)
					const UINT NewSizeX = Event.window.data1;
					const UINT NewSizeY = Event.window.data2;
					if( !PLATFORM_WEB && !ChildXWindow && (!IsFullscreen() || bWindowBorderless) && NewSizeX && NewSizeY && (NewSizeX != GetSizeX() || NewSizeY != GetSizeY()) )
					{
						PendingSizeX = NewSizeX;
						PendingSizeY = NewSizeY;
						PendingSizeTime = appSeconds();
					}
					else
					{
						PendingSizeX = PendingSizeY = 0;
					}
					break;
				}

				case SDL_WINDOWEVENT_TAKE_FOCUS:
					// The window manager had the keyboard (its window switcher) and gives it back; the keys
					// let go meanwhile were never reported. All keys up: one still held comes again as it repeats.
					SDL_ResetKeyboard();
					break;

				case SDL_WINDOWEVENT_FOCUS_GAINED:
					if( GIsGame && GEngine )
					{
						GEngine->OnLostFocusPause(FALSE);
					}
					if( ViewportClient )
					{
						ViewportClient->ReceivedFocus(this);
					}
					if ( GFullScreenMovie )
					{
						GFullScreenMovie->Mute( FALSE );
					}
					SystemMouseCursor = MC_NoChange;	// set the cursor again
					UpdateMouseCursor();
					UpdateMouseLock();
					break;

				case SDL_WINDOWEVENT_FOCUS_LOST:
					if( ViewportClient )
					{
						ViewportClient->LostFocus(this);
					}
					if ( GFullScreenMovie )
					{
						GFullScreenMovie->Mute( TRUE );
					}
					LockMouseToWindow( FALSE );
					CaptureMouse( FALSE );
					ReleaseButtons();
					if( GIsGame && GEngine )
					{
						GEngine->OnLostFocusPause(TRUE);
					}
					break;

				default:
					break;
			}
			break;

		case SDL_MOUSEMOTION:
			MouseDeltaX += Event.motion.xrel;
			MouseDeltaY -= Event.motion.yrel;
			// in relative mode the cursor has no position that means anything
			if( !SDL_GetRelativeMouseMode() )
			{
				MouseX = Event.motion.x;
				MouseY = Event.motion.y;
				WindowToViewport(MouseX,MouseY);
				if( !bCapturingMouseInput && ViewportClient )
				{
					FSDL2CallbackHelper CallbackHelper(this, Event.type);
					ViewportClient->MouseMove(this,MouseX,MouseY);
				}
			}
			break;

		case SDL_MOUSEBUTTONDOWN:
		case SDL_MOUSEBUTTONUP:
		{
			if( Event.type == SDL_MOUSEBUTTONDOWN && IsChildWindow() )
			{
				// (as the Windows client's viewport takes the focus on a button)
				TakeKeyboard();
			}
			// A view of the editor holds the mouse from its first button down to its last one up, as on Windows: its
			// client asks (HasMouseCapture) before it pans.
			const UBOOL bEditorView = IsChildWindow() || bPageChild;
			if( Event.type == SDL_MOUSEBUTTONDOWN && bEditorView )
			{
				CaptureMouse( TRUE );
			}
			FSDL2CallbackHelper CallbackHelper(this, Event.type);
			if( Event.type == SDL_MOUSEBUTTONDOWN && Event.button.button == SDL_BUTTON_LEFT )
			{
				INT PressX = Event.button.x, PressY = Event.button.y;
				WindowToViewport( PressX, PressY );
				SDL2NotePointerPress( PressX, PressY );
			}
			if( Event.type == SDL_MOUSEBUTTONUP && bEditorView )
			{
				TArray<FName> StillDown = ButtonsDown;
				StillDown.RemoveItem( MapMouseButtonToName(Event.button.button) );
				if( StillDown.Num() == 0 )
				{
					CaptureMouse( FALSE );
				}
			}
			const UBOOL bDoubleClick = Event.type == SDL_MOUSEBUTTONDOWN && IsDoubleClick( Event.button );
			ButtonEvent( MapMouseButtonToName(Event.button.button), Event.type == SDL_MOUSEBUTTONDOWN, bDoubleClick );
			break;
		}

		case SDL_MOUSEWHEEL:
			if( ViewportClient && Event.wheel.y != 0 )
			{
				FSDL2CallbackHelper CallbackHelper(this, Event.type);
				const FName Key = Event.wheel.y > 0 ? KEY_MouseScrollUp : KEY_MouseScrollDown;
				ViewportClient->InputKey(this,0,Key,IE_Pressed);
				if( ViewportClient )
				{
					ViewportClient->InputKey(this,0,Key,IE_Released);
				}
			}
			break;

		case SDL_KEYDOWN:
		{
			FSDL2CallbackHelper CallbackHelper(this, Event.type);

#if PLATFORM_ANDROID
			// Back with nothing left to go back to (the front end's main menu) asks whether to exit the game.
			if( Event.key.keysym.scancode == SDL_SCANCODE_AC_BACK && !Event.key.repeat && Client->BackLeavesGame() )
			{
				GBackAskedExit = TRUE;
				Client->AskToExit();
				break;
			}
#endif
			const INT KeyCode = SDL2PositionalKeyCode(Event.key.keysym);
			const FName* Key = Client->KeyMapVirtualToName.Find(KeyCode);
			if( Key )
			{
				// Update the cached key state.
				const UBOOL OldKeyState = KeysDown.ContainsItem(KeyCode);
				SetKeyDown(KeyCode,TRUE);

				// Send key to input system.
				if( *Key==KEY_Enter && (Event.key.keysym.mod & KMOD_ALT) )
				{
					if( !OldKeyState )
					{
						Resize(GetSizeX(),GetSizeY(),!IsFullscreen());
					}
				}
				else if( ViewportClient )
				{
					ViewportClient->InputKey(this,0,*Key,OldKeyState ? IE_Repeat : IE_Pressed);
				}
			}
			// Ctrl with a letter types the character 1 to 26 on Windows (WM_CHAR), by the layout's letter: an edit
			// box's select all, copy, paste and cut are those characters. SDL's text events leave them out.
			if( ViewportClient && (Event.key.keysym.mod & KMOD_CTRL) && !(Event.key.keysym.mod & (KMOD_ALT|KMOD_GUI))
				&& Event.key.keysym.sym >= SDLK_a && Event.key.keysym.sym <= SDLK_z )
			{
				ViewportClient->InputChar(this,0,(TCHAR)(Event.key.keysym.sym - SDLK_a + 1));
			}
			break;
		}

		case SDL_KEYUP:
		{
			FSDL2CallbackHelper CallbackHelper(this, Event.type);

#if PLATFORM_ANDROID
			// (the release of a Back that asked to exit is not Escape's either)
			if( Event.key.keysym.scancode == SDL_SCANCODE_AC_BACK && GBackAskedExit )
			{
				GBackAskedExit = FALSE;
				break;
			}
#endif
			const INT KeyCode = SDL2PositionalKeyCode(Event.key.keysym);
			const FName* Key = Client->KeyMapVirtualToName.Find(KeyCode);
			if( Key )
			{
				const UBOOL OldKeyState = KeysDown.ContainsItem(KeyCode);
				SetKeyDown(KeyCode,FALSE);
				if( ViewportClient && OldKeyState )
				{
					ViewportClient->InputKey(this,0,*Key,IE_Released);
				}
			}
			break;
		}

		case SDL_TEXTINPUT:
		{
			FSDL2CallbackHelper CallbackHelper(this, Event.type);

			// the text arrives as UTF-8; the engine takes one character at a time
			const FString Text = UTF8_TO_TCHAR(Event.text.text);
			for( INT CharIndex=0; CharIndex<Text.Len() && ViewportClient; CharIndex++ )
			{
				ViewportClient->InputChar(this,0,Text[CharIndex]);
			}
			break;
		}

		default:
			break;
	}
}
