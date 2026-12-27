package org.cryostasis.port;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;

public final class GameImagesTest {
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
    public static void main(String[] args) throws Exception {
        File game = Files.createTempDirectory("cryo-game").toFile(), out = Files.createTempDirectory("cryo-images").toFile();
        Files.write(new File(game, "GAME.EXE").toPath(), new byte[] {1, 2, 3});
        Files.write(new File(game, "a.dll").toPath(), new byte[] {4});
        GameImages.Source source = name -> GameImages.fromFolder(game, name);
        GameImages.Preparer preparer = (file, base) -> { byte[] r = file.clone(); r[0] += (byte) (base >>> 24); return r; };
        String good = GameImages.sha256(new byte[] {1, 2, 3}) + " 400000 game.exe\n" + GameImages.sha256(new byte[] {4}) + " A000000 a.dll\n";
        GameImages same = GameImages.prepare(good, source, preparer, out);
        check(same.mismatched.isEmpty() && !same.needsWarning(""), "matching files must not warn");
        check(Files.readAllBytes(new File(out, "a.dll").toPath())[0] == 14, "prepared file");
        Files.write(new File(game, "a.dll").toPath(), new byte[] {5});
        GameImages changed = GameImages.prepare(good, source, preparer, out);
        check(changed.mismatched.toString().equals("[a.dll]") && changed.needsWarning(""), "a changed file must warn");
        check(!changed.needsWarning(changed.fingerprint), "the accepted files must not warn again");
        check(changed.needsWarning(same.fingerprint), "acceptance of other files must not count");
        check(Files.readAllBytes(new File(out, "a.dll").toPath())[0] == 15, "the game still gets the player's file");
        Files.delete(new File(game, "a.dll").toPath());
        try { GameImages.prepare(good, source, preparer, out); check(false, "missing file"); }
        catch (GameImages.Missing error) { check(error.getMessage().equals("a.dll"), error.getMessage()); }
        check(GameImages.listed("ab12  PhysXCore.dll\n\n").toString().equals("[PhysXCore.dll]"), "names of the manifest");
        try { GameImages.listed("ab12  ../x.dll\n"); check(false, "a path in the manifest"); } catch (IOException expected) { }
        System.out.println("GameImagesTest ok");
    }
}
