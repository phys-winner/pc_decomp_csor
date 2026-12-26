package org.cryostasis.port;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

public final class FixLayerTest {
    static int opened;
    static void check(boolean ok, String what) { if (!ok) throw new AssertionError(what); }
    static String text(File layer, String name) throws IOException {
        return new String(Files.readAllBytes(new File(layer, name).toPath()), StandardCharsets.ISO_8859_1);
    }
    public static void main(String[] args) throws Exception {
        File base = new File(Files.createTempDirectory("cryo-fix").toFile(), "layer");
        FixLayer.Assets assets = name -> { ++opened; return new ByteArrayInputStream(("r.showlogos 1 " + name).getBytes(StandardCharsets.UTF_8)); };
        String manifest = "Data/Scripts/init.cfg\nData/a b.cfg\n";
        File on = FixLayer.fixes(base, manifest, "1", assets);
        check(text(on, "Data/Scripts/init.cfg").startsWith("r.showlogos 0 "), "the logo edit");
        check(text(on, "Data/a b.cfg").equals("r.showlogos 1 community-patch-4103/Data/a b.cfg"), "other files stay as they are");
        FixLayer.fixes(base, manifest, "1", assets);
        check(opened == 2, "copied once per build");
        FixLayer.fixes(base, "Data/a b.cfg\n", "2", assets);
        check(opened == 3 && !new File(on, "Data/Scripts/init.cfg").exists(), "a new build replaces the layer");
        for (String bad : new String[] {"../x", "/x", "a\\b", "x.EXE", "config.cfg", "Data/config.cfg"}) {
            try { FixLayer.fixes(base, bad + "\n", "3", assets); check(false, bad); }
            catch (IOException expected) { check(expected.getMessage().startsWith("refusing"), bad); }
        }
        File off = FixLayer.original(base, null);
        check(off.isDirectory() && off.list().length == 0, "loose folder: empty layer");
        off = FixLayer.original(base, name -> name.endsWith(".gfx") ? "x gfx_wcirclesmall \u00e9".getBytes(StandardCharsets.ISO_8859_1) : null);
        check(text(off, "Data/Scripts/gfx/shells.gfx").equals("x gfx_wcircle_small \u00e9"), "archive: the port's own edit");
        check(FixLayer.original(base, null).list().length == 0, "nothing is left from the archive");
        check(FixLayer.enabled(null) && FixLayer.enabled("1") && !FixLayer.enabled("0"), "on by default");
        System.out.println("FixLayerTest ok");
    }
}
