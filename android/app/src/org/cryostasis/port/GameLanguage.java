package org.cryostasis.port;

import java.io.BufferedInputStream;
import java.io.DataInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/** Original PC languages; Russian data is an optional pack beside the original files. */
final class GameLanguage {
    static final String[] CODES = {"int", "deu", "fra", "esp", "ita", "rus"};
    static final String[] LEVELS = {"0-lighthouse", "1-welcome", "1-medical", "2-fisheries", "2-subbay",
        "3-arcadia", "3-market", "4-recreation", "5-hephaestus", "5-ryan", "6-resi", "6-slums",
        "7-bossfight", "7-gauntlet", "7-science"};

    static boolean valid(String language) {
        for (String code : CODES) if (code.equals(language)) return true;
        return false;
    }

    private static File child(File root, String path) {
        File at = root;
        for (String part : path.split("/")) {
            File direct = new File(at, part);
            if (direct.exists()) { at = direct; continue; }
            File[] children = at.listFiles();
            at = null;
            if (children != null) for (File file : children) if (part.equalsIgnoreCase(file.getName())) { at = file; break; }
            if (at == null) return null;
        }
        return at;
    }

    /** The non-empty files of a stored ZIP the launcher plays in place, lower case with '/': its index
     *  ("ZMI1", StoredArchive.java) lies beside the sidecar folder that the launcher names as the game folder
     *  (files/launcher/mount-bioshock-game and mount-bioshock-game.zmi). Empty for a plain folder. */
    static Set<String> archived(File folder) {
        Set<String> names = new HashSet<>();
        File index = folder == null ? null : new File(folder.getPath() + ".zmi");
        if (index == null || !index.isFile()) return names;
        try (DataInputStream in = new DataInputStream(new BufferedInputStream(new FileInputStream(index), 1 << 16))) {
            byte[] head = new byte[48];
            in.readFully(head);
            if (head[0] != 'Z' || head[1] != 'M' || head[2] != 'I' || head[3] != '1') return names;
            long count = (head[4] & 0xFFL) | (head[5] & 0xFFL) << 8 | (head[6] & 0xFFL) << 16 | (head[7] & 0xFFL) << 24;
            byte[] record = new byte[34];
            for (long i = 0; i < count; ++i) {
                in.readFully(record);   /* offset, size, CRC-32, flags, time, name length: little endian */
                long size = 0;
                for (int b = 7; b >= 0; --b) size = size << 8 | (record[8 + b] & 0xFF);
                byte[] name = new byte[(record[32] & 0xFF) | (record[33] & 0xFF) << 8];
                in.readFully(name);
                if (size > 0) names.add(new String(name, StandardCharsets.UTF_8).replace('\\', '/').toLowerCase(Locale.ROOT));
            }
        } catch (IOException | RuntimeException error) {
            names.clear();
        }
        return names;
    }

    /** Every file is there and not empty, loose or in a stored ZIP that is played in place. */
    static boolean installed(File folder, String... paths) {
        Set<String> archive = archived(folder);
        for (String path : paths) {
            if (archive.contains(path.toLowerCase(Locale.ROOT))) continue;
            File file = folder == null ? null : child(folder, path);
            if (file == null || !file.isFile() || file.length() == 0) return false;
        }
        return true;
    }

    /** The options text_language / voice_language that a first start gets: port.json can name only one default,
     *  English, whatever the launcher speaks and whatever is installed. */
    static java.util.Map<String, String> firstChoices(File folder, String launcherLanguage) {
        java.util.Map<String, String> choices = new java.util.LinkedHashMap<>();
        if (!"ru".equals(launcherLanguage)) return choices;
        if (installed(folder, "Data/Scripts/text/RU/interface/menu.cfg", "Data/Textures/Interface/Text/RU/NewFont.tga"))
            choices.put("option.text_language", "ru");
        if (installed(folder, "Data/Sounds/voiceover/RU/voiceover_levels.fev", "Data/Sounds/voiceover/RU/voiceover_levels.fsb"))
            choices.put("option.voice_language", "ru");
        return choices;
    }

    static List<String> missing(File folder, String language) {
        ArrayList<String> missing = new ArrayList<>();
        if (!valid(language)) { missing.add("Invalid game language"); return missing; }
        // English belongs to the base game, which may be mounted directly from a ZIP/OBB.
        if ("int".equals(language)) return missing;
        ArrayList<String> required = new ArrayList<>();
        required.add("Content/Localized" + language + ".lbf");
        for (String level : LEVELS) required.add("Content/Maps/" + level + "_" + language + ".bsm");
        // The native movie resolver falls back to the base .bik when a localized movie is absent.
        for (String bank : new String[]{"0", "1", "2", "3", "4", "5", "6", "7", "99", "aivo"})
            required.add("Content/Sounds_Windows/streams_" + bank + "_audio." + language + "_fsb");
        Set<String> archive = archived(folder);   /* a stored ZIP may carry the language pack too */
        for (String path : required) {
            if (archive.contains(path.toLowerCase(Locale.ROOT))) continue;
            File file = folder == null ? null : child(folder, path);
            if (file == null || !file.isFile() || !file.canRead() || file.length() == 0) missing.add(path);
        }
        return missing;
    }
}
