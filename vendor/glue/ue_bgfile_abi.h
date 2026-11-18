/*
 * ue_bgfile_abi.h — the optional "bgfile" ABI module (C face).  BGFILE_ABI_VERSION 1.
 * ============================================================================
 * An optional module, versioned on its own (as ../proxynet/ and ../pkgguid/ are): not part of the main thin-shim
 * ABI (../ue_abi.h), a change here does not move UE_ABI_VERSION, and an engine that does not vendor this header
 * never asks.
 *
 * What it is for: an engine that streams data in during play (texture levels out of packages) must not read a
 * file that is not on the device: such a read is a download, and the frame waits for it. With this module the
 * engine asks whether a file is here, has it fetched in the background when it is not, and reads only once it has
 * arrived: the game goes on meanwhile with what it has.
 *
 * Both imports answer with a state and never wait for a download:
 *    2  the file is stored on this device: a read of it does not wait for the network
 *    1  it is being fetched, or waits its turn
 *    0  it is not here and nobody fetches it (never asked for, or its download failed: ask again)
 *   -1  nothing can be said or kept (not a file of the site, no store in this browser, the module absent): the
 *       engine then reads as it would without the module
 *
 * ue_bgfile_state(path): the state, nothing else.
 * ue_bgfile_fetch(path, priority): asks for the file to be fetched and stored (once; asking again while it is
 * fetched only changes its priority: of the files that wait, the highest goes first), and answers the state.
 * Not proxied: answered on the calling (engine) thread, over the control channel main already serves.
 *
 * Same conventions as ../ue_abi.h: UE_IMPORT = the engine calls, JS provides; one line per boundary function
 * (the parity test, test/background-files.test.cjs, keys off the marker).
 */
#ifndef UE_BGFILE_ABI_H
#define UE_BGFILE_ABI_H

#define UE_BGFILE_ABI_VERSION 1

#ifdef __cplusplus
extern "C" {
#endif

#ifndef UE_IMPORT
#define UE_IMPORT extern
#endif

UE_IMPORT int ue_bgfile_state(const char* path);
UE_IMPORT int ue_bgfile_fetch(const char* path, int priority);

#ifdef __cplusplus
}
#endif

#endif /* UE_BGFILE_ABI_H */
