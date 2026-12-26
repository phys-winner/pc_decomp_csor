package org.cryostasis.port;

import android.content.Context;
import android.view.Display;
import android.view.WindowManager;
import android.graphics.Point;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.List;
import java.util.Properties;
import org.cryostasis.port.launcher.Launch;
import org.cryostasis.port.launcher.PortHooks;

public final class LauncherHooks implements PortHooks {
    // Removed QA/headroom launcher choices are read from the shared saved state and
    // imported only when the player's game config lacks the new in-game values.
    static void migrateRemovedMenuOptions(Context context) {
        migrateRenderScale(context, screenHeight(context));
        exportLegacyOption(context, "qa_cheats", "PORT_OPTION_QA_CHEATS");
        exportLegacyOption(context, "fmod_headroom", "PORT_OPTION_FMOD_HEADROOM");
        exportLegacyOption(context, "gauge_y", "PORT_OPTION_GAUGE_Y");
    }

    /** Before the choices are read, in the launcher and in the game. Only until the game has run once (it leaves the
     *  render scale mark), and Launch.adopt never replaces a choice of the player. */
    @Override public void migrate(Context context) {
        migrateTextureOfferData(context);
        firstStart(context);
        Properties values = new Properties();
        File choices = new File(context.getFilesDir(), "launcher/choices.properties");
        if (choices.isFile()) try (FileInputStream in = new FileInputStream(choices)) { values.load(in); }
        catch (IOException | IllegalArgumentException error) { return; }
        if (!RenderScaleMigration.pending(values.getProperty("migration.render_scale_screen_v1"))) return;
        List<String> taken = Launch.adopt(context,
            GameLanguage.firstChoices(Launch.folder(context, "cryostasis", "game"), Launch.language(context)));
        if (!taken.isEmpty()) android.util.Log.i("Cryostasis", "[lang] first start: " + taken + " = ru, as the launcher; files installed");
    }

    /** "Not now" to the texture conversion counts for this copy of the game: a new copy (exe) is asked about again. */
    private static void migrateTextureOfferData(Context context) {
        File executable = new File(Launch.folder(context, "cryostasis", "game"), "cryostasis.exe");
        final String identity;
        try (FileInputStream readable = new FileInputStream(executable)) {
            if (readable.read() < 0) throw new IOException("empty executable");
            android.system.StructStat stat = android.system.Os.stat(executable.getAbsolutePath());
            identity = Long.toString(stat.st_ctime); // not the inode: Android's FUSE may give another one after a restart
        } catch (android.system.ErrnoException | IOException error) {
            android.util.Log.i("Cryostasis", "[texture-offer] identity unavailable; choices unchanged");
            return;
        }
        File directory = new File(context.getFilesDir(), "launcher");
        File choices = new File(directory, "choices.properties");
        Properties values = new Properties();
        try {
            if (choices.isFile()) try (FileInputStream in = new FileInputStream(choices)) { values.load(in); }
            String previous = values.getProperty("textureOfferData");
            if (identity.equals(previous)) {
                android.util.Log.i("Cryostasis", "[texture-offer] game identity unchanged");
                return;
            }
            java.util.List<String> remove = new java.util.ArrayList<>();
            for (String key : values.stringPropertyNames()) if (key.startsWith("textureOffer.")) remove.add(key);
            for (String key : remove) values.remove(key);
            values.setProperty("textureOfferData", identity);
            storeChoices(directory, choices, values);
            android.util.Log.i("Cryostasis", "[texture-offer] game identity changed; dismissed offers cleared");
        } catch (IOException | IllegalArgumentException error) {
            android.util.Log.i("Cryostasis", "[texture-offer] choices unchanged: " + error.getClass().getSimpleName());
        }
    }

    private static int screenHeight(Context context) {
        WindowManager manager = (WindowManager)context.getSystemService(Context.WINDOW_SERVICE);
        Display display = manager == null ? null : manager.getDefaultDisplay();
        if (display == null) return context.getResources().getDisplayMetrics().heightPixels;
        Point size = new Point();
        display.getRealSize(size);
        boolean landscape = context.getResources().getConfiguration().orientation ==
            android.content.res.Configuration.ORIENTATION_LANDSCAPE;
        return landscape ? Math.min(size.x, size.y) : Math.max(size.x, size.y);
    }

    private static long totalMemory(Context context) {
        android.app.ActivityManager manager = (android.app.ActivityManager) context.getSystemService(Context.ACTIVITY_SERVICE);
        if (manager == null) return 0;
        android.app.ActivityManager.MemoryInfo info = new android.app.ActivityManager.MemoryInfo();
        manager.getMemoryInfo(info);
        return info.totalMem;
    }

    private static final String NEW_SCALE = "migration.render_scale_new";   // the stored scale is one of this launcher, not an old one

    /**
     * Before the launcher reads the choices. Without an old scale there is nothing to convert: without this mark the first game start took a scale chosen in
     * this launcher for an old one (90 % became 60 %). A phone with little memory (and with it a weak GPU) starts with 40 %; the launcher shows that,
     * and any later choice stays.
     */
    private static synchronized void firstStart(Context context) {
        File directory = new File(context.getFilesDir(), "launcher"), choices = new File(directory, "choices.properties");
        Properties values = new Properties();
        try {
            if (choices.isFile()) try (FileInputStream in = new FileInputStream(choices)) { values.load(in); }
            if (!RenderScaleMigration.pending(values.getProperty("migration.render_scale_screen_v1")) || values.getProperty(NEW_SCALE) != null ||
                values.getProperty("option.render_scale") != null || values.getProperty("option.render_res") != null) return;
            values.setProperty(NEW_SCALE, "1");
            if (RenderScaleMigration.weakPhone(totalMemory(context))) values.setProperty("option.render_scale", RenderScaleMigration.WEAK_SCALE);
            storeChoices(directory, choices, values);
        } catch (IOException | IllegalArgumentException error) {
            android.util.Log.w("Cryostasis", "first start choices: " + error);
        }
    }

    private static void storeChoices(File directory, File choices, Properties values) throws IOException {
        if (!directory.isDirectory() && !directory.mkdirs() && !directory.isDirectory())
            throw new IOException("cannot create launcher state folder");
        File temporary = new File(directory, "choices.properties.render-scale.tmp");
        try (FileOutputStream out = new FileOutputStream(temporary)) { values.store(out, "Cryostasis choice migration"); out.getFD().sync(); }
        if (!temporary.renameTo(choices)) throw new IOException("cannot replace launcher choices");
    }

    private static synchronized void migrateRenderScale(Context context, int screenHeight) {
        File directory = new File(context.getFilesDir(), "launcher");
        File choices = new File(directory, "choices.properties");
        Properties values = new Properties();
        try {
            if (choices.isFile()) try (FileInputStream in = new FileInputStream(choices)) { values.load(in); }
            if (!RenderScaleMigration.pending(values.getProperty("migration.render_scale_screen_v1"))) return;
            String oldResolution = values.getProperty("option.render_res");
            String oldScale = values.getProperty("option.render_scale");
            if (values.remove(NEW_SCALE) == null && (oldResolution != null || oldScale != null)) {
                double converted = RenderScaleMigration.convert(oldResolution, oldScale, screenHeight);
                String migratedScale = Double.toString(converted);
                values.setProperty("option.render_scale", migratedScale);
                try { android.system.Os.setenv("PORT_OPTION_RENDER_SCALE", migratedScale, true); }
                catch (android.system.ErrnoException error) { android.util.Log.w("Cryostasis", "render scale environment migration: " + error); }
            }
            // A missing old choice is a fresh install: leave the new spec's 50% default unsaved.
            values.remove("option.render_res");
            values.setProperty("migration.render_scale_screen_v1", "1");
            storeChoices(directory, choices, values);
        } catch (IOException | IllegalArgumentException error) {
            android.util.Log.w("Cryostasis", "render scale choice migration: " + error);
        }
    }

    private static void exportLegacyOption(Context context, String key, String name) {
        String value = Launch.savedOption(context, key);
        if (value == null) return;
        try {
            android.system.Os.setenv(name, value, true);
        } catch (android.system.ErrnoException error) {
            android.util.Log.w("Cryostasis", "legacy option migration " + key + ": " + error);
        }
    }
    @Override public String optionProblem(Context context, String key, String value) {
        if (!"game_language".equals(key)) return null;
        List<String> missing = GameLanguage.missing(Launch.folder(context, "cryostasis", "game"), value);
        if (missing.isEmpty()) return null;
        return "ru".equals(Launch.language(context))
            ? "Не найдены файлы языка" : "Language files not found";
    }

    @Override public List<String> missing(Context context, String distribution, String part, File folder) {
        return java.util.Collections.emptyList();
    }
    private static File savedFolder(Context context) {
        String folder = context.getSharedPreferences("cryostasis_paths", Context.MODE_PRIVATE)
            .getString("gameFolder", "/sdcard/Cryostasis/game");
        File selected = new File(folder);
        if (selected.equals(new File(context.getFilesDir(), "launcher/mount-cryostasis-game")))
            return new File("/sdcard/Cryostasis/game");
        return selected;
    }

    private static final java.util.Map<String, UserdataMigration.Result> profiles = new java.util.HashMap<>();

    private static File legacyProfile(Context context, File game, String name) {
        if (game == null) game = savedFolder(context);
        File sidecar = new File(context.getFilesDir(), "launcher/mount-cryostasis-game");
        if (sidecar.equals(game)) {
            try {
                String descriptor = android.system.Os.getenv("PORT_MOUNT_FD_GAME");
                if (descriptor != null && !descriptor.isEmpty()) {
                    File archive = new File(android.system.Os.readlink("/proc/self/fd/" + Integer.parseInt(descriptor)));
                    if (archive.isFile()) game = archive.getParentFile();
                } else game = savedFolder(context);
            } catch (android.system.ErrnoException | RuntimeException error) {
                android.util.Log.w("Cryostasis", "archive profile path: " + error);
                game = savedFolder(context);
            }
        }
        return new File(game, name);
    }

    static File profile(Context context, File game) { return profile(context, game, "userdata"); }

    private static File legacyFile(File root, String name) {
        File exact = new File(root, name);
        if (exact.exists()) return exact;
        String[] names = root.list();
        if (names != null) for (String candidate : names)
            if (candidate.equalsIgnoreCase(name)) return new File(root, candidate);
        return exact;
    }

    private static final File SHARED = new File("/sdcard/Cryostasis");

    /** Keeps the game's and the saves' pictures out of the gallery. Without file access yet, the next start does it. */
    private static void hideFromGallery(Context context) {
        try {
            if (!UserdataMigration.noMedia(SHARED)) return;
            android.media.MediaScannerConnection.scanFile(context.getApplicationContext(),
                new String[] {new File(SHARED, ".nomedia").getPath(), SHARED.getPath()}, null, null);
        } catch (IOException | RuntimeException error) {
            android.util.Log.w("Cryostasis", "no .nomedia in " + SHARED + ": " + error);
        }
    }

    /** The launcher calls this on its worker at each start and import. */
    @Override public void reconcileGameData(Context context, List<File> roots) { hideFromGallery(context); }

    static synchronized File profile(Context context, File game, String name) {
        if (name == null || !name.matches("[A-Za-z0-9][A-Za-z0-9._-]{0,63}")) throw new IllegalArgumentException("Invalid profile");
        UserdataMigration.Result result = profiles.get(name);
        if (result == null) {
            File old = legacyProfile(context, game, name);
            File destination = new File(SHARED, name);
            java.util.Map<File,String> extras = new java.util.LinkedHashMap<>();
            // These are installation-relative writable files, not original assets.
            for (String file : new String[]{"config.cfg", "journal.cfg", ".cryostasis-port", "ai.log", "errors.log", "physics.log", "render.log"}) {
                File source = legacyFile(game == null ? savedFolder(context) : game, file);
                extras.put(source, "Game/" + source.getName());
            }
            extras.put(new File(new File(context.getFilesDir(), name), "cryostasis-port.properties"), "cryostasis-port.properties");
            result = UserdataMigration.select(old, destination, extras,
                line -> android.util.Log.i("Cryostasis", line));
            hideFromGallery(context);
            profiles.put(name, result); // A failure stays on the old root for this entire process.
        }
        return result.root;
    }

    static synchronized String userdataSummary(String name) {
        UserdataMigration.Result result = profiles.get(name);
        return result == null ? "[userdata] unresolved" : result.summary;
    }

    static synchronized String userdataDetails(String name) {
        UserdataMigration.Result result = profiles.get(name);
        return result == null ? "" : result.details;
    }

    static synchronized boolean migratedProfile(String name) {
        UserdataMigration.Result result = profiles.get(name);
        return result != null && !result.summary.endsWith("state=fallback-old");
    }

    @Override public String logFile(Context context, String distribution) {
        return new File(profile(context, Launch.folder(context, "cryostasis", "game")), "cryostasis.log").getAbsolutePath();
    }

    /** Normalize old launcher and port renderer settings for this packaged build. */
    static String rendererMode(String mode) { return RendererMode.normalize(mode); }

    static void normalizeRendererPreferences(Context context, PortPreferences preferences) throws IOException {
        if (RendererMode.VULKAN_ENABLED) return;
        if (!"gles".equals(preferences.getString("renderer", null))) {
            preferences.put("renderer", "gles");
            preferences.save();
        }
        java.io.File directory = new java.io.File(context.getFilesDir(), "launcher");
        if (!directory.isDirectory() && !directory.mkdirs() && !directory.isDirectory())
            throw new IOException("Cannot create launcher settings directory");
        java.io.File lockPath = new java.io.File(directory, "choices.lock");
        try (java.io.RandomAccessFile lockFile = new java.io.RandomAccessFile(lockPath, "rw");
             java.nio.channels.FileLock lock = lockFile.getChannel().lock()) {
            java.io.File file = new java.io.File(directory, "choices.properties");
            java.util.Properties values = new java.util.Properties();
            if (file.isFile()) try (java.io.FileInputStream input = new java.io.FileInputStream(file)) { values.load(input); }
            if (!"gles".equals(values.getProperty("renderer.cryostasis"))) {
                values.setProperty("renderer.cryostasis", "gles");
                java.io.File temporary = new java.io.File(directory, "choices.tmp");
                try (java.io.FileOutputStream output = new java.io.FileOutputStream(temporary)) {
                    values.store(output, null);
                    output.getFD().sync();
                }
                if (!temporary.renameTo(file) && !(java.io.File.separatorChar == '\\' && file.delete() && temporary.renameTo(file)))
                    throw new IOException("Cannot update launcher renderer setting");
            }
        }
    }

    @Override public String renderer(Context context) {
        try {
            return rendererMode(new PortPreferences(context, "userdata").getString("renderer", null));
        } catch (IOException error) {
            return null;
        }
    }

    @Override public void setRenderer(Context context, String mode) {
        try {
            PortPreferences preferences = new PortPreferences(context, "userdata");
            String selected = rendererMode(mode);
            preferences.put("renderer", selected == null ? "gles" : selected);
            preferences.save();
        } catch (IOException error) {
            android.util.Log.w("Cryostasis", "launcher renderer setting: " + error);
        }
    }

    static void ensureLayout(Context context, File selected) {
        File userdata = profile(context, selected);
        if (!userdata.isDirectory() && !userdata.mkdirs() && !userdata.isDirectory())
            android.util.Log.w("Cryostasis", "cannot create " + userdata);
    }
}
