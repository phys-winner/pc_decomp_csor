package org.cryostasis.port;

import java.io.*;
import java.nio.file.*;
import java.security.MessageDigest;
import java.util.*;

/** Host-only exercise of the shipped Java migrator, including unavailable lock. */
public final class P5fixJavaTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static byte[] hash(Path path) throws Exception {
        return MessageDigest.getInstance("SHA-256").digest(Files.readAllBytes(path));
    }
    public static void main(String[] args) throws Exception {
        Path base = Paths.get(args[0]);
        for (String mode : new String[]{"normal", "unsupported-lock", "conflict"}) {
            Path old = base.resolve(mode + "/old"), target = base.resolve(mode + "/new");
            Files.createDirectories(old); Files.createDirectories(target);
            byte[][] hashes = new byte[74][];
            for (int i = 0; i < 74; ++i) {
                byte[] bytes = new byte[80000 + i]; Arrays.fill(bytes, (byte)i);
                Path source = old.resolve("save" + i + ".sav");
                Files.write(source, bytes); hashes[i] = hash(source);
            }
            if (mode.equals("unsupported-lock")) Files.createDirectory(target.resolve(".migration.lock"));
            if (mode.equals("conflict")) Files.write(target.resolve("save0.sav"), new byte[]{99});
            UserdataMigration.Result r = UserdataMigration.select(old.toFile(), target.toFile(),
                Collections.emptyMap(), System.out::println);
            check(r.root.equals(target.toFile()), "fallback-old in " + mode);
            check(r.summary.contains(mode.equals("conflict") ? "migrated=73 conflicts=1" : "migrated=74 conflicts=0"), r.summary);
            check(Files.isRegularFile(target.resolve(".migrated")), "marker missing");
            for (int i = 0; i < 74; ++i) {
                check(Arrays.equals(hashes[i], hash(old.resolve("save" + i + ".sav"))), "legacy changed");
                if (!mode.equals("conflict") || i != 0)
                    check(Arrays.equals(hashes[i], hash(target.resolve("save" + i + ".sav"))), "copy differs");
            }
            if (mode.equals("conflict")) check(Files.readAllBytes(target.resolve("save0.sav"))[0] == 99, "overwritten");
            r = UserdataMigration.select(old.toFile(), target.toFile(), Collections.emptyMap(), System.out::println);
            check(r.summary.contains("migrated=0 conflicts=0 state=already"), r.summary);
            System.out.println("PASS Java " + mode + ": 74 hashes, retained legacy, marker, no second copy");
        }
    }
}
