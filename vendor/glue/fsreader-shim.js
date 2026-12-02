// fsreader-shim.js — the thin --js-library for the optional "fsreader" ABI module.
// ============================================================================
// Vendored from @ufront/glue at FSREADER_ABI_VERSION 1, by the engines with a thread that reads files beside their
// main thread (Unreal Engine 3's async IO thread). A separate file: net-shim.js stays byte-identical in every engine
// repo and the main ABI does not move when this module does.
//
// One import, forwarded to the runtime-injected `Module.UE.fsreader` (installed on main by @ufront/glue,
// src/fetchfs/worker-host.js). No logic. Proxied to main (__proxy: 'sync'), which is where `Module.UE.fsreader`
// lives.
//
// Absent module = 0, never a failure: the engine then reads on its own thread. A module present at the wrong version
// is a real mismatch, and that one throws.
mergeInto(LibraryManager.library, {
    $ueFsReader: function () {
        var ue = Module['UE'];
        var m = ue && ue.fsreader;
        if (!m) return null;
        if (m.version !== 1) {
            throw new Error('[ue-abi] Module.UE.fsreader version mismatch (host=' + m.version + ', shim expects 1)');
        }
        return m;
    },

    ue_fsreader_threads__deps: ['$ueFsReader'],
    ue_fsreader_threads__proxy: 'sync',
    ue_fsreader_threads: function () {
        var m = ueFsReader();
        return m ? m.ue_fsreader_threads() : 0;
    },
});
