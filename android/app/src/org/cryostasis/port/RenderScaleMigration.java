package org.cryostasis.port;

/** Pure conversion from the old resolution-cap + scale pair to one screen-relative scale. */
final class RenderScaleMigration {
    private static final double[] CHOICES = {1.0, 0.9, 0.75, 0.67, 0.6, 0.5, 0.45, 0.4};

    private RenderScaleMigration() {}

    /** First start on a phone sold with 3 GB or less (the system reports under 3.5 GB; same limit as low_memory() in r10_gles.c). */
    static final String WEAK_SCALE = "0.4";
    static boolean weakPhone(long totalBytes) { return totalBytes > 0 && totalBytes < 3584L << 20; }

    // Keep room for textures and the audio mixer on 1 GiB phones. An
    // explicit choice in the profile or the old launcher still wins.
    static int defaultUiFull(long totalBytes) {
        return totalBytes > 0 && totalBytes <= (1536L << 20) ? 0 : 1;
    }

    static boolean pending(String marker) { return !"1".equals(marker); }

    static double convert(String oldResolution, String oldScale, int screenHeight) {
        if (screenHeight <= 0) return 0.5;
        double scale = number(oldScale, 0.75);
        if (scale < 0.2 || scale > 1.0) scale = 0.75;
        int cap = 0;
        if ("1440".equals(oldResolution)) cap = 1440;
        else if ("900".equals(oldResolution)) cap = 900;
        else if ("720".equals(oldResolution)) cap = 720;
        else if ("1080".equals(oldResolution) || oldResolution == null || oldResolution.isEmpty())
            cap = screenHeight <= 1080 ? 720 : 1080;
        else if (!"native".equals(oldResolution)) cap = screenHeight <= 1080 ? 720 : 1080;
        double effective = Math.min(screenHeight, cap == 0 ? screenHeight : cap) * scale / screenHeight;
        double nearest = CHOICES[0], distance = Math.abs(effective - nearest);
        for (int i = 1; i < CHOICES.length; i++) {
            double next = Math.abs(effective - CHOICES[i]);
            if (next < distance) { nearest = CHOICES[i]; distance = next; }
        }
        return nearest;
    }

    private static double number(String value, double fallback) {
        if (value == null) return fallback;
        try { return Double.parseDouble(value); }
        catch (NumberFormatException ignored) { return fallback; }
    }
}
