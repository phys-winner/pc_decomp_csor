package org.cryostasis.port;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;

public final class NoMediaTest {
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
    public static void main(String[] args) throws Exception {
        File base = Files.createTempDirectory("cryo-nomedia").toFile(), root = new File(base, "Cryostasis");
        File marker = new File(root, ".nomedia");
        check(UserdataMigration.noMedia(root) && marker.isFile() && marker.length() == 0, "new folder");
        Files.write(marker.toPath(), new byte[] {1});
        check(!UserdataMigration.noMedia(root) && marker.length() == 1, "an existing file stays as it is");
        File file = new File(base, "file");
        check(file.createNewFile(), "file");
        try { UserdataMigration.noMedia(file); check(false, "not a folder"); } catch (IOException expected) { }
        System.out.println("ok");
    }
}
