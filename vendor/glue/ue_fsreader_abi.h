/*
 * ue_fsreader_abi.h — the optional "fsreader" ABI module (C face).  FSREADER_ABI_VERSION 1.
 * ============================================================================
 * An optional module, versioned on its own (as ../bgfile/ and ../pkgguid/ are): not part of the main thin-shim ABI
 * (../ue_abi.h), a change here does not move UE_ABI_VERSION, and an engine that does not vendor this header never
 * asks.
 *
 * What it is for: an engine with a thread that reads files beside its main thread (Unreal Engine 3's async IO thread,
 * which reads and decompresses what the main thread asks for) must know whether the page can serve that thread. The
 * page's file layer serves each such thread on channels of its own; without them every read is the engine thread's.
 *
 * ue_fsreader_threads(): how many threads besides the engine's may read the page's files, each at the same time as
 * the engine's. 0 when the engine's thread reads alone (the module absent, a page that serves no other thread, a
 * browser that keeps no files for the site): the engine then reads every file on that thread. Proxied to main, where the page's answer lives; asked once, at start.
 *
 * Same conventions as ../ue_abi.h: UE_IMPORT = the engine calls, JS provides; one line per boundary function
 * (the parity test, test/reader-backend.test.cjs, keys off the marker).
 */
#ifndef UE_FSREADER_ABI_H
#define UE_FSREADER_ABI_H

#define UE_FSREADER_ABI_VERSION 1

#ifdef __cplusplus
extern "C" {
#endif

#ifndef UE_IMPORT
#define UE_IMPORT extern
#endif

UE_IMPORT int ue_fsreader_threads(void);

#ifdef __cplusplus
}
#endif

#endif /* UE_FSREADER_ABI_H */
