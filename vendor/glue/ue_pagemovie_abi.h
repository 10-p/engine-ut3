/*
 * ue_pagemovie_abi.h — the optional "pagemovie" ABI module (C face).  PAGEMOVIE_ABI_VERSION 2.
 * ============================================================================
 * An optional module, versioned on its own (as ../bgfile/ and ../fsreader/ are): not part of the main thin-shim ABI
 * (../ue_abi.h), a change here does not move UE_ABI_VERSION, and an engine that does not vendor this header never
 * asks.
 *
 * What it is for: an engine that plays a movie while a map loads (Unreal Engine 3's loading movies) cannot show it in
 * a page, where its thread returns no frame until the load is over. The page plays it instead, in a video element of
 * its own over the game: looping, silent, taking no input. The engine says which movie and when it ends.
 *
 * ue_pagemovie_prepare(path): the page fetches the movie (a file of the site, its path as the engine opens it) and
 * keeps it on the device, in the background. 1: it does; 0: it cannot show it (a type the browser does not play, the
 * module absent).
 * ue_pagemovie_play(path): 1 when the page shows the movie now, until ue_pagemovie_stop; 0 when it does not (not
 * prepared, not on the device yet, not playable): the engine then loads without one. Never waits for a download.
 * ue_pagemovie_stop(): the page hides its movie, if it shows one.
 * ue_pagemovie_size(path, &width, &height): 1 and the movie's picture size, which the page reads from the movie once it
 * has it; 0 while it does not.
 * ue_pagemovie_overlay(rgba, width, height, x, y, frameWidth, frameHeight): a picture the page lays over the movie on
 * show until that movie stops (the engine's loading screen text, drawn by the engine): width x height pixels, RGBA
 * with straight alpha, rows top first, at x,y of the movie's picture taken as frameWidth x frameHeight; the page
 * scales it with the movie. Ignored while no movie shows; width 0: none.
 * All five are proxied to main, where the page's player lives.
 *
 * Same conventions as ../ue_abi.h: UE_IMPORT = the engine calls, JS provides; one line per boundary function
 * (the parity test, test/page-movies.test.cjs, keys off the marker).
 */
#ifndef UE_PAGEMOVIE_ABI_H
#define UE_PAGEMOVIE_ABI_H

#define UE_PAGEMOVIE_ABI_VERSION 2

#ifdef __cplusplus
extern "C" {
#endif

#ifndef UE_IMPORT
#define UE_IMPORT extern
#endif

UE_IMPORT int ue_pagemovie_prepare(const char *path);
UE_IMPORT int ue_pagemovie_play(const char *path);
UE_IMPORT void ue_pagemovie_stop(void);
UE_IMPORT int ue_pagemovie_size(const char *path, int *width, int *height);
UE_IMPORT void ue_pagemovie_overlay(const void *rgba, int width, int height, int x, int y, int frameWidth, int frameHeight);

#ifdef __cplusplus
}
#endif

#endif /* UE_PAGEMOVIE_ABI_H */
