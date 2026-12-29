package org.cryostasis.port;

public final class RenderScaleMigrationTest {
    private static void check(String resolution, String scale, int height, double expected) {
        double actual = RenderScaleMigration.convert(resolution, scale, height);
        if (Math.abs(actual - expected) > 1e-9)
            throw new AssertionError(resolution + "/" + scale + " @" + height + ": " + actual + " != " + expected);
    }

    private static void series(String resolution, int height, double... expected) {
        String[] scales = {"1.0", "0.9", "0.75", "0.6", "0.5"};
        if (expected.length != scales.length) throw new AssertionError("bad series");
        for (int i = 0; i < scales.length; i++) check(resolution, scales[i], height, expected[i]);
    }

    public static void main(String[] args) {
        if (!RenderScaleMigration.pending(null) || !RenderScaleMigration.pending("0") ||
            RenderScaleMigration.pending("1")) throw new AssertionError("one-time marker guard");
        // Phone (1080) and tablet (1600): old caps are applied before old scale.
        series("native", 1080, 1.0, 0.9, 0.75, 0.6, 0.5);
        series("1440", 1080, 1.0, 0.9, 0.75, 0.6, 0.5);
        series("1080", 1080, 0.67, 0.6, 0.5, 0.4, 0.4);
        series("900", 1080, 0.9, 0.75, 0.6, 0.5, 0.4);
        series("720", 1080, 0.67, 0.6, 0.5, 0.4, 0.4);
        series("native", 1600, 1.0, 0.9, 0.75, 0.6, 0.5);
        series("1440", 1600, 0.9, 0.75, 0.67, 0.5, 0.45);
        series("1080", 1600, 0.67, 0.6, 0.5, 0.4, 0.4);
        series("900", 1600, 0.6, 0.5, 0.4, 0.4, 0.4);
        series("720", 1600, 0.45, 0.4, 0.4, 0.4, 0.4);
        // Old scales without a saved resolution used Auto's default cap.
        check(null, "0.75", 1080, 0.5);
        check(null, "0.5", 1600, 0.4);
        if (RenderScaleMigration.defaultUiFull(0) != 1 ||
            RenderScaleMigration.defaultUiFull(1024L << 20) != 0 ||
            RenderScaleMigration.defaultUiFull(1536L << 20) != 0 ||
            RenderScaleMigration.defaultUiFull(1537L << 20) != 1)
            throw new AssertionError("full-resolution UI memory threshold");
        if (!RenderScaleMigration.weakPhone(2756L << 20) || RenderScaleMigration.weakPhone(3700L << 20) ||
            RenderScaleMigration.weakPhone(0)) throw new AssertionError("weak phone limit");
        System.out.println("RenderScaleMigrationTest passed");
    }
}
