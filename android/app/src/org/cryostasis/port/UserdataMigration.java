package org.cryostasis.port;

import java.io.*;
import java.nio.channels.FileLock;
import java.nio.file.*;
import java.nio.file.attribute.BasicFileAttributes;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.*;
import java.util.function.Consumer;

/** Copy-only, verified migration; independent of Android so the real code runs in host tests. */
final class UserdataMigration {
    static final class Result {
        final File root;
        final String summary;
        String details = "";
        Result(File root, int count, int conflicts, String state) {
            this.root = root;
            summary = "[userdata] root=" + root + " migrated=" + count + " conflicts=" + conflicts + " state=" + state;
        }
    }
    private final Consumer<String> log;
    private final StringBuilder manifest = new StringBuilder();
    private int copied, conflicts;
    private String lockPrimitive = "monitor";
    private UserdataMigration(Consumer<String> log) { this.log = log; }
    private static boolean exists(Path p) throws IOException {
        try { Files.readAttributes(p, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS); return true; }
        catch (NoSuchFileException absent) { return false; }
    }
    private static void directory(Path p) throws IOException {
        if (!exists(p)) Files.createDirectories(p);
        if (Files.isSymbolicLink(p) || !Files.isDirectory(p)) throw new IOException("Not a directory: " + p);
    }
    private static byte[] hash(Path p) throws IOException {
        if (Files.isSymbolicLink(p) || !Files.isRegularFile(p)) throw new IOException("Not a regular file: " + p);
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            try (InputStream input = Files.newInputStream(p, LinkOption.NOFOLLOW_LINKS)) {
                byte[] buffer = new byte[32768]; int n;
                while ((n = input.read(buffer)) != -1) digest.update(buffer, 0, n);
            }
            return digest.digest();
        } catch (NoSuchAlgorithmException impossible) { throw new IOException(impossible); }
    }
    private static String hex(byte[] bytes) {
        StringBuilder text = new StringBuilder();
        for (byte b : bytes) text.append(String.format(Locale.ROOT, "%02x", b & 255));
        return text.toString();
    }
    private void file(Path source, Path target, String relative) throws IOException {
        BasicFileAttributes before = Files.readAttributes(source, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
        byte[] sourceHash = hash(source);
        String status;
        if (exists(target)) {
            byte[] targetHash = hash(target);
            boolean same = before.size() == Files.size(target) && Arrays.equals(sourceHash, targetHash);
            status = same ? "same" : "keep-new";
            if (!same) { conflicts++; log.accept("[userdata] conflict keep-new " + target); }
        } else {
            directory(target.getParent());
            Path temp = Files.createTempFile(target.getParent(), ".userdata-", ".part");
            try {
                Files.copy(source, temp, StandardCopyOption.REPLACE_EXISTING, LinkOption.NOFOLLOW_LINKS);
                // Timestamps are optional on MediaProvider FUSE; data/hash/sync are required.
                try { Files.setLastModifiedTime(temp, before.lastModifiedTime()); }
                catch (IOException | RuntimeException unsupported) { log.accept("[userdata] optional timestamp: " + unsupported); }
                try (RandomAccessFile sync = new RandomAccessFile(temp.toFile(), "rw")) { sync.getFD().sync(); }
                if (before.size() != Files.size(temp) || !Arrays.equals(sourceHash, hash(temp))
                        || before.size() != Files.size(source) || !Arrays.equals(sourceHash, hash(source)))
                    throw new IOException("Copy verification failed: " + source);
                // Ordinary move (no ATOMIC_MOVE/REPLACE_EXISTING) works on
                // Android shared-storage FUSE without hardlinks/renameat2 flags.
                // select holds the process monitor, plus .migration.lock when
                // supported. Startup owns these files before the guest opens them.
                Files.move(temp, target);
                try {
                    if (before.size() != Files.size(target) || !Arrays.equals(sourceHash, hash(target)))
                        throw new IOException("Destination verification failed: " + target);
                } catch (IOException failure) {
                    // Retain every published destination; it may now be user data.
                    throw failure;
                }
                copied++; status = "copied";
            } finally { Files.deleteIfExists(temp); }
        }
        manifest.append(status).append('\t').append(Files.size(target)).append('\t')
            .append(hex(hash(target))).append('\t').append(hex(relative.getBytes(java.nio.charset.StandardCharsets.UTF_8))).append('\n');
    }
    private void tree(Path source, Path target, String relative) throws IOException {
        if (Files.isSymbolicLink(source) || !Files.isDirectory(source)) throw new IOException("Not a directory: " + source);
        boolean created = !exists(target);
        directory(target);
        try (DirectoryStream<Path> entries = Files.newDirectoryStream(source)) {
            for (Path entry : entries) {
                String name = entry.getFileName().toString();
                if (relative.isEmpty() && (name.equals(".migrated") || name.equals(".migration.lock")))
                    throw new IOException("Reserved migration name in source: " + entry);
                String next = relative + "/" + name;
                if (Files.isDirectory(entry, LinkOption.NOFOLLOW_LINKS)) tree(entry, target.resolve(name), next);
                else file(entry, target.resolve(name), next);
            }
        }
        if (created) {
            try { Files.setLastModifiedTime(target, Files.getLastModifiedTime(source)); }
            catch (IOException | RuntimeException unsupported) { log.accept("[userdata] optional directory timestamp: " + unsupported); }
        }
    }
    /** Advisory lock only: Android FUSE may reject open/lock with any errno. */
    private static final class AdvisoryLock implements AutoCloseable {
        private RandomAccessFile file;
        private FileLock lock;
        AdvisoryLock(Path path, UserdataMigration migration) {
            try {
                if (Files.isSymbolicLink(path)) throw new IOException("Symlink lock: " + path);
                file = new RandomAccessFile(path.toFile(), "rw");
                lock = file.getChannel().lock();
                migration.lockPrimitive += ",fcntl";
            } catch (IOException | RuntimeException unsupported) {
                migration.log.accept("[userdata] optional lock: " + unsupported);
            }
        }
        @Override public void close() {
            try { if (lock != null) lock.close(); } catch (IOException | RuntimeException ignored) { }
            try { if (file != null) file.close(); } catch (IOException | RuntimeException ignored) { }
        }
    }
    /** Creates root/.nomedia, which keeps galleries out of the folder. True: the file is new. */
    static boolean noMedia(File root) throws IOException {
        if (!root.isDirectory() && !root.mkdirs() && !root.isDirectory()) throw new IOException("Cannot create " + root);
        return new File(root, ".nomedia").createNewFile();
    }

    /** extras maps source files to relative destination names; missing extras are allowed. */
    static synchronized Result select(File old, File destination, Map<File,String> extras, Consumer<String> log) {
        StringBuilder details = new StringBuilder();
        Consumer<String> record = line -> { log.accept(line); details.append(line).append('\n'); };
        UserdataMigration m = new UserdataMigration(record);
        Result result;
        try {
            Path target = destination.toPath();
            directory(target);
            Path marker = target.resolve(".migrated"), lockPath = target.resolve(".migration.lock");
            try (AdvisoryLock lock = new AdvisoryLock(lockPath, m)) {
                if (exists(marker)) {
                    if (Files.isSymbolicLink(marker) || !Files.isRegularFile(marker)) throw new IOException("Invalid marker: " + marker);
                    result = new Result(destination, 0, 0, "already");
                } else {
                    if (exists(old.toPath())) m.tree(old.toPath(), target, "");
                    for (Map.Entry<File,String> extra : extras.entrySet()) {
                        Path relative = Paths.get(extra.getValue());
                        if (relative.isAbsolute() || relative.normalize().startsWith("..")) throw new IOException("Invalid extra path");
                        directory(target.resolve(relative).getParent());
                        if (!exists(extra.getKey().toPath())) continue;
                        m.file(extra.getKey().toPath(), target.resolve(relative), extra.getValue());
                    }
                    Path temp = Files.createTempFile(target, ".manifest-", ".part");
                    try {
                        try (FileOutputStream output = new FileOutputStream(temp.toFile())) {
                            output.write(m.manifest.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
                            output.getFD().sync();
                        }
                        Files.move(temp, marker);
                    } finally { Files.deleteIfExists(temp); }
                    result = new Result(destination, m.copied, m.conflicts, "complete");
                }
            }
        } catch (IOException | RuntimeException error) {
            record.accept("[userdata] migration failed: " + error);
            result = new Result(old, m.copied, m.conflicts, "fallback-old");
        }
        record.accept("[userdata] primitives publish=rename locks=" + m.lockPrimitive
            + " sync=file timestamps=best-effort dir-fsync=unused");
        log.accept(result.summary);
        result.details = details.toString();
        return result;
    }
}
