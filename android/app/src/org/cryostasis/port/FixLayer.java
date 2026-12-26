package org.cryostasis.port;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Locale;

/**
 * The read-only layer over the game data (files.c, overlay_root). With the launcher option community_fixes on it holds
 * the community fixes, "Cryostasis (2008) - Fixes" (PCGamingWiki file 4103), which the APK carries; with the option
 * off only the port's own two script edits, and those only for a mounted archive: cryo_config.c makes them in a loose
 * folder. The player's game files are never replaced.
 */
final class FixLayer {
    static final String ASSETS = "community-patch-4103/";
    /** Older builds wrote the fixes into the game folder and left this file there. */
    static final String LEGACY_STAMP = ".cryostasis-patch-4103";
    private static final String INIT = "Data/Scripts/init.cfg", SHELLS = "Data/Scripts/gfx/shells.gfx";

    interface Assets { InputStream open(String name) throws IOException; }
    /** A file of the mounted archive, or null. */
    interface Archive { byte[] read(String name) throws IOException; }

    private FixLayer() { }

    static boolean enabled(String option) { return !"0".equals(option); }

    static boolean writtenByOlderBuild(File game) { return new File(game, LEGACY_STAMP).isFile(); }

    /** The fixes, copied once per build (the stamp names the build and lists the files). */
    static File fixes(File base, String manifest, String build, Assets assets) throws IOException {
        File layer = new File(base, "on"), done = new File(base, "on.stamp");
        byte[] stamp = (build + "\n" + manifest).getBytes(StandardCharsets.UTF_8);
        if (layer.isDirectory() && done.isFile() && java.util.Arrays.equals(stamp, Files.readAllBytes(done.toPath()))) return layer;
        Files.deleteIfExists(done.toPath());
        delete(layer);
        for (String raw : manifest.split("\n")) {
            String name = raw.trim();
            if (name.isEmpty()) continue;
            if (!allowed(name)) throw new IOException("refusing patch path " + name);
            byte[] data;
            try (InputStream input = assets.open(ASSETS + name)) { data = readAll(input); }
            write(new File(layer, name), edited(name, data));
        }
        write(done, stamp);
        return layer;
    }

    /** The layer without the fixes; archive is null for a loose game folder. */
    static File original(File base, Archive archive) throws IOException {
        File layer = new File(base, "off");
        delete(layer);
        if (!layer.mkdirs()) throw new IOException("Cannot create " + layer);
        if (archive != null) for (String name : new String[] {INIT, SHELLS}) {
            byte[] data = archive.read(name);
            if (data == null) continue;
            byte[] changed = edited(name, data);
            if (!java.util.Arrays.equals(data, changed)) write(new File(layer, name), changed);
        }
        return layer;
    }

    static boolean allowed(String name) {
        String lower = name.toLowerCase(Locale.ROOT);
        return !name.contains("..") && name.charAt(0) != '/' && name.indexOf('\\') < 0 && !lower.endsWith(".exe") &&
            !lower.endsWith(".dll") && !lower.endsWith(".msi") && !lower.contains("reshade") &&
            !lower.endsWith("/config.cfg") && !lower.equals("config.cfg");
    }

    /** The same edits as edit_scripts in cryo_config.c: no logo films, the right name of the water texture. */
    static byte[] edited(String name, byte[] data) {
        if (!name.equalsIgnoreCase(INIT) && !name.equalsIgnoreCase(SHELLS)) return data;
        String text = new String(data, StandardCharsets.ISO_8859_1);
        return text.replace("r.showlogos 1", "r.showlogos 0").replace("gfx_wcirclesmall", "gfx_wcircle_small")
            .getBytes(StandardCharsets.ISO_8859_1);
    }

    private static byte[] readAll(InputStream input) throws IOException {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        byte[] buffer = new byte[65536];
        for (int count; (count = input.read(buffer)) != -1;) output.write(buffer, 0, count);
        return output.toByteArray();
    }

    private static void write(File file, byte[] data) throws IOException {
        File folder = file.getParentFile();
        if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("Cannot create " + folder);
        Files.write(file.toPath(), data);
    }

    private static void delete(File file) throws IOException {
        File[] children = Files.isSymbolicLink(file.toPath()) ? null : file.listFiles();
        if (children != null) for (File child : children) delete(child);
        Files.deleteIfExists(file.toPath());
    }
}
