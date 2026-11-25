package com.ut3.android;

import android.content.Context;
import android.os.Environment;
import android.util.Log;

import java.io.File;

/**
 * Where the game folder is: a folder named UT3, laid out as the game is installed on a PC (Binaries, Engine,
 * UTGame/Config, UTGame/CookedPC, UTGame/Localization, UTGame/Movies), on shared storage, slow to read through
 * Android's storage layer; or the app's internal copy of it, fast, deleted with the app. The launcher chooses and
 * passes the choice to the game process on the Intent ({@link GameActivity#EXTRA_STORAGE_MODE}). The engine reads
 * its folder by path: a UT3 folder in this app's own folder on a volume needs no permission, one anywhere else on
 * shared storage needs All files access (a folder chosen with Android's folder picker is copied in instead, Storage).
 */
final class GameFolder {
    private static final String TAG = "UT3";
    static final String NAME = "UT3";

    private GameFolder() {}

    /** The internal copy: {@code getFilesDir()/UT3}. */
    static File internalRoot(Context ctx) { return new File(ctx.getFilesDir(), NAME); }

    /** A folder is a game folder when its UTGame/CookedPC holds the engine's script package. */
    static boolean isGameFolder(File root) {
        return root != null && new File(new File(new File(root, "UTGame"), "CookedPC"), "Engine.u").isFile();
    }

    /**
     * The game folder on shared storage: UT3 at the top of the primary shared storage (/sdcard/UT3), else
     * at the top of another volume (a physical SD card), else in this app's own folder on a volume
     * (Android/data/com.ut3.android/files/UT3). The primary location when none is found.
     */
    static File externalRoot(Context ctx) {
        File primary = new File(Environment.getExternalStorageDirectory(), NAME);
        if (isGameFolder(primary)) return primary;
        try {
            for (File appDir : ctx.getExternalFilesDirs(null)) {
                if (appDir == null) continue;
                // appDir is <volume>/Android/data/<package>/files: the volume is four levels up.
                File vol = appDir;
                for (int i = 0; i < 4 && vol != null; i++) vol = vol.getParentFile();
                if (vol != null && isGameFolder(new File(vol, NAME))) return new File(vol, NAME);
                if (isGameFolder(new File(appDir, NAME))) return new File(appDir, NAME);
            }
        } catch (Throwable t) {
            Log.w(TAG, "could not look through the storage volumes", t);
        }
        return primary;
    }

    /**
     * Whether a folder is inside this app's own folders on a storage volume
     * (Android/data/com.ut3.android/files), which the app reads and writes without any permission.
     */
    static boolean isAppSpecific(Context ctx, File root) {
        if (root == null) return false;
        String path = root.getAbsolutePath();
        for (File appDir : ctx.getExternalFilesDirs(null))
            if (appDir != null && path.startsWith(appDir.getAbsolutePath())) return true;
        return false;
    }
}
