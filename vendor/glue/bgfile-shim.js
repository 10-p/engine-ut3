// bgfile-shim.js — the thin --js-library for the optional "bgfile" ABI module.
// ============================================================================
// Vendored from @ufront/glue at BGFILE_ABI_VERSION 1, by the engines that fetch files in the background while the
// game runs and read them once they are on the device (Unreal Engine 3's texture streaming). A separate file:
// net-shim.js stays byte-identical in every engine repo and the main ABI does not move when this module does.
//
// Two imports, forwarded to the runtime-injected `Module.UE.bgfile` (installed on the engine thread by
// @ufront/glue, src/fetchfs/background-files.js). No logic. Not proxied: they run on the calling (engine) thread,
// which is where `Module.UE.bgfile` lives.
//
// Absent module = -1 (nothing can be said), never a failure: the engine then reads as it would without it. A module
// present at the wrong version is a real mismatch, and that one throws.
mergeInto(LibraryManager.library, {
    $ueBgFile: function () {
        var ue = Module['UE'];
        var m = ue && ue.bgfile;
        if (!m) return null;
        if (m.version !== 1) {
            throw new Error('[ue-abi] Module.UE.bgfile version mismatch (host=' + m.version + ', shim expects 1)');
        }
        return m;
    },

    ue_bgfile_state__deps: ['$ueBgFile'],
    ue_bgfile_state: function (pathPtr) {
        var m = ueBgFile();
        return m ? m.ue_bgfile_state(pathPtr) : -1;
    },

    ue_bgfile_fetch__deps: ['$ueBgFile'],
    ue_bgfile_fetch: function (pathPtr, priority) {
        var m = ueBgFile();
        return m ? m.ue_bgfile_fetch(pathPtr, priority) : -1;
    },
});
