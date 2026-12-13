// pagemovie-shim.js — the thin --js-library for the optional "pagemovie" ABI module.
// ============================================================================
// Vendored from @ufront/glue at PAGEMOVIE_ABI_VERSION 1, by the engines that play a movie while a map loads (Unreal
// Engine 3's loading movies), which the page shows for them. A separate file: net-shim.js stays byte-identical in
// every engine repo and the main ABI does not move when this module does.
//
// Three imports, forwarded to the runtime-injected `Module.UE.pagemovie` (installed on main by @ufront/glue,
// src/pagemovie/page-movies.js). No logic. Proxied to main (__proxy: 'sync'), which is where `Module.UE.pagemovie`
// lives.
//
// Absent module = 0 (no movie), never a failure: the engine then loads without one. A module present at the wrong
// version is a real mismatch, and that one throws.
mergeInto(LibraryManager.library, {
    $uePageMovie: function () {
        var ue = Module['UE'];
        var m = ue && ue.pagemovie;
        if (!m) return null;
        if (m.version !== 1) {
            throw new Error('[ue-abi] Module.UE.pagemovie version mismatch (host=' + m.version + ', shim expects 1)');
        }
        return m;
    },

    ue_pagemovie_prepare__deps: ['$uePageMovie'],
    ue_pagemovie_prepare__proxy: 'sync',
    ue_pagemovie_prepare: function (pathPtr) {
        var m = uePageMovie();
        return m ? m.ue_pagemovie_prepare(pathPtr) : 0;
    },

    ue_pagemovie_play__deps: ['$uePageMovie'],
    ue_pagemovie_play__proxy: 'sync',
    ue_pagemovie_play: function (pathPtr) {
        var m = uePageMovie();
        return m ? m.ue_pagemovie_play(pathPtr) : 0;
    },

    ue_pagemovie_stop__deps: ['$uePageMovie'],
    ue_pagemovie_stop__proxy: 'sync',
    ue_pagemovie_stop: function () {
        var m = uePageMovie();
        if (m) m.ue_pagemovie_stop();
    },
});
