package org.cryostasis.port;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.List;

/** The game's executable and libraries, taken from the player's own files at every start: checked against the hashes the
 *  port was built from (assets/game-images.txt, "sha256 base name" lines), prepared and written to the app's folder. */
final class GameImages {
    interface Source { byte[] read(String name) throws IOException; }       // null: no such file
    interface Preparer { byte[] prepare(byte[] file, int base) throws IOException; }

    /** The player's data lacks this file; the message is its name. */
    static final class Missing extends IOException { Missing(String name) { super(name); } }

    /** Names of the files that differ from the expected ones. */
    final List<String> mismatched = new ArrayList<>();
    /** Expected and actual hashes, for the log. */
    final List<String> details = new ArrayList<>();
    /** Identifies this set of files: the player's "Continue" holds for exactly these. */
    String fingerprint = "";

    static GameImages prepare(String list, Source source, Preparer preparer, File folder) throws IOException {
        GameImages result = new GameImages();
        StringBuilder all = new StringBuilder();
        for (String line : list.split("\n")) {
            if (line.trim().isEmpty()) continue;
            String[] row = line.trim().split(" +", 3);
            if (row.length != 3 || !row[2].matches("[A-Za-z0-9_]+\\.(exe|dll)")) throw new IOException("bad game-images.txt");
            byte[] file = source.read(row[2]);
            if (file == null) throw new Missing(row[2]);
            String actual = sha256(file);
            all.append(actual).append('\n');
            if (!actual.equals(row[0])) {
                result.mismatched.add(row[2]);
                result.details.add(row[2] + " expected " + row[0] + " actual " + actual);
            }
            byte[] image;
            try {
                image = preparer.prepare(file, (int) Long.parseLong(row[1], 16));
            } catch (IOException error) {
                throw new IOException(row[2] + ": " + error.getMessage(), error);
            }
            File temporary = new File(folder, row[2] + ".tmp");
            try (FileOutputStream output = new FileOutputStream(temporary)) { output.write(image); }
            Files.move(temporary.toPath(), new File(folder, row[2]).toPath(),
                StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        }
        result.fingerprint = sha256(all.toString().getBytes(java.nio.charset.StandardCharsets.US_ASCII));
        return result;
    }

    /** The file names of assets/images/manifest.txt ("sha256  name" lines). */
    static List<String> listed(String manifest) throws IOException {
        List<String> names = new ArrayList<>();
        for (String line : manifest.split("\n")) {
            if (line.trim().isEmpty()) continue;
            String[] row = line.trim().split(" +", 2);
            if (row.length != 2 || !row[1].matches("[A-Za-z0-9_]+\\.(exe|dll)")) throw new IOException("bad images/manifest.txt");
            names.add(row[1]);
        }
        return names;
    }

    boolean needsWarning(String accepted) { return !mismatched.isEmpty() && !fingerprint.equals(accepted); }

    /** A file of the folder, whatever the case of its name. */
    static byte[] fromFolder(File folder, String name) throws IOException {
        File file = new File(folder, name);
        if (!file.isFile()) {
            file = null;
            String[] names = folder.list();
            if (names != null) for (String other : names) if (other.equalsIgnoreCase(name)) file = new File(folder, other);
        }
        if (file == null || !file.isFile()) return null;
        if (file.length() > 64 << 20) throw new IOException(name + ": file is too large");
        return Files.readAllBytes(file.toPath());
    }

    static String sha256(byte[] data) {
        try {
            StringBuilder text = new StringBuilder();
            for (byte b : MessageDigest.getInstance("SHA-256").digest(data)) text.append(String.format("%02x", b & 255));
            return text.toString();
        } catch (NoSuchAlgorithmException impossible) {
            throw new IllegalStateException(impossible);
        }
    }
}
