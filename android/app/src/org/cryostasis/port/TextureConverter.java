package org.cryostasis.port;

import java.io.File;
import org.cryostasis.port.launcher.TextureBackend;

/** JNI adapter for the player-started loose-DDS converter in libtexconv.so.
 *  It reads DDS files under Data without modifying the game files and writes a UTX3 pack beneath the selected cache
 *  root. android/host/texture_cache.c maps the pack read-only; r10_pack.c matches each uploaded BC level by
 *  format, dimensions and content key. A missing entry always uses the ordinary BC decoder. */
public final class TextureConverter implements TextureBackend {
    private static Boolean loaded;

    private static synchronized boolean load() {
        if (loaded == null) {
            try {
                System.loadLibrary("texconv");
                loaded = true;
            } catch (Throwable e) {
                android.util.Log.w("Cryostasis", "texture converter: " + e);
                loaded = false;
            }
        }
        return loaded;
    }

    private static native long[] nativeScan(String game, String cache, String index, int archiveFd);
    private static native int nativeConvert(String game, String cache, int format, int threads, String index, int archiveFd, int sources);
    private static native int nativeUndo(String game, String cache);
    private static native void nativeCancel();
    private static native long[] nativeProgress();
    private static native String nativeMessage();

    private static String path(File file) {
        return file == null ? null : file.getAbsolutePath();
    }

    @Override public boolean selective() { return true; }

    @Override public Scan scan(File game) {
        return scan(game, game, null, -1);
    }

    @Override public Scan scan(File game, File index, int archiveFd) {
        return scan(game, game, index, archiveFd);
    }

    @Override public Scan scan(File game, File cache, File index, int archiveFd) {
        Scan out = new Scan();
        if (archiveFd >= 0) return out;
        if (!load()) { out.failure = "The texture converter library is missing"; return out; }
        long[] values = nativeScan(path(game), path(cache), path(index), archiveFd);
        if (values == null || values.length != 6) { out.failure = nativeMessage(); return out; }
        out.textures = values[0];
        out.bytes = values[1];
        out.converted = (int) values[2];
        out.convertedTextures = values[3];
        out.convertedBytes = values[4];
        out.convertedFormats = new java.util.ArrayList<>();
        if ((values[5] & 1) != 0) out.convertedFormats.add("DXT1");
        if ((values[5] & 2) != 0) out.convertedFormats.add("DXT3");
        if ((values[5] & 4) != 0) out.convertedFormats.add("DXT5");
        return out;
    }

    @Override public int convert(File game, int format, int threads) {
        return convert(game, game, format, threads, null, -1);
    }

    @Override public int convert(File game, int format, int threads, File index, int archiveFd) {
        return convert(game, game, format, threads, index, archiveFd);
    }

    @Override public int convert(File game, File cache, int format, int threads, File index, int archiveFd) {
        return load() ? nativeConvert(path(game), path(cache), format, threads, path(index), archiveFd, 7) : -1;
    }

    @Override public int convert(File game, File cache, int format, int threads, File index, int archiveFd,
                                 java.util.List<String> sources) {
        int mask = 0;
        if (sources == null) mask = 7;
        else for (String source : sources) {
            if ("DXT1".equals(source)) mask |= 1;
            else if ("DXT3".equals(source)) mask |= 2;
            else if ("DXT5".equals(source)) mask |= 4;
        }
        return load() ? nativeConvert(path(game), path(cache), format, threads, path(index), archiveFd, mask) : -1;
    }

    @Override public int undo(File game) {
        return undo(game, game);
    }

    @Override public int undo(File game, File cache) {
        return load() ? nativeUndo(path(game), path(cache)) : -1;
    }

    @Override public void cancel() {
        if (load()) nativeCancel();
    }

    @Override public long[] progress() {
        return load() ? nativeProgress() : new long[4];
    }

    @Override public String message() {
        return load() ? nativeMessage() : "The texture converter library is missing";
    }
}
