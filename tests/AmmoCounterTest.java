package org.cryostasis.port;

public final class AmmoCounterTest {
    public static void main(String[] args) {
        if (AmmoCounter.decode(0) != null) throw new AssertionError("invalid state must be hidden");
        AmmoCounter.State full = AmmoCounter.decode(AmmoCounter.pack(5, 7));
        if (full == null || full.magazine != 5 || full.reserve != 7 || !"5 / 7".equals(full.text()))
            throw new AssertionError("magazine/reserve decode");
        AmmoCounter.State emptyClip = AmmoCounter.decode(AmmoCounter.pack(0, 7));
        if (emptyClip == null || !"0 / 7".equals(emptyClip.text()))
            throw new AssertionError("empty magazine with reserve");
        AmmoCounter.State high = AmmoCounter.decode(AmmoCounter.pack(284, 188));
        if (high == null || high.magazine != 284 || high.reserve != 188 || !"284 / 188".equals(high.text()))
            throw new AssertionError("three-digit formatting");
        if (AmmoCounter.pack(512, 0) != 0 || AmmoCounter.pack(0, -1) != 0)
            throw new AssertionError("out-of-range values must be hidden");
        float[] r = AmmoCounter.bounds(2400, 1080, 0, 0, 0, 3);
        if (r == null || r[0] != 1596 || r[1] != 30 || r[2] != 2028 || r[3] != 156)
            throw new AssertionError("pill must be 10 dp below top and 124 dp left of right safe edge");
        float density = 2.625f;
        float[] phonePill = AmmoCounter.bounds(2424, 1080, 0, 0, 0, density);
        float left = phonePill[0] / density, top = phonePill[1] / density;
        float right = phonePill[2] / density, bottom = phonePill[3] / density;
        float modelX = 2424 / density - 61, modelY = 54;
        float dx = Math.max(left - modelX, Math.max(0, modelX - right));
        float dy = Math.max(top - modelY, Math.max(0, modelY - bottom));
        float clearance = (float) Math.hypot(dx, dy) - 40;
        if (clearance <= 0 || Math.abs(clearance - 23.03f) > .05f)
            throw new AssertionError("numeric pill must clear the game's top-right 40 dp ammo-model circle");
        float[] cutout = AmmoCounter.bounds(2400, 1080, 36, 36, 42, 3);
        if (cutout == null || cutout[0] != 1554 || cutout[1] != 66 || cutout[2] != 1986 || cutout[3] != 192)
            throw new AssertionError("safe-area placement");
        if (AmmoCounter.bounds(1500, 1080, 0, 0, 0, 3) != null)
            throw new AssertionError("pill must hide rather than overlap the upper-left FPS overlay");
        if (AmmoCounter.bounds(0, 0, 0, 0, 0, 1) != null)
            throw new AssertionError("invalid surface");
        System.out.println("PASS magazine/reserve packing, empty state, three-digit formatting, and safe-area geometry");
    }
}
