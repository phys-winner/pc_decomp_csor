package org.cryostasis.port;

/** The temperature dial's tap target, expressed against the full game surface. */
final class GaugeZone {
    private GaugeZone() {}
    // Touch-zone defaults are calibrated on the phone; keep them centralized here.
    static final float CENTER_X = 0.126f;
    static final float RADIUS = 0.12f;
    static final float DEFAULT_CENTER_Y = 0.867f;
    static final float MIN_TAP_RADIUS_DP = 28f;

    /** Native reads the live script cvar, so the hit zone tracks in-game slider drags. */
    private static native float nativeCenterYPercent();

    static float centerYPercent() {
        float value = nativeCenterYPercent();
        return Float.isFinite(value) ? Math.max(0f, Math.min(100f, value)) : DEFAULT_CENTER_Y * 100f;
    }

    /** centerYPercent is in-game config in percent; x/y/w/h are in dp. Fractions use screen height. */
    static boolean hit(float x, float y, float w, float h, float centerYPercent) {
        if (!(w > 0) || !(h > 0) || !Float.isFinite(x) || !Float.isFinite(y) ||
            !Float.isFinite(centerYPercent)) return false;
        float centerY = Math.max(0, Math.min(100, centerYPercent)) / 100f;
        float radius = Math.max(MIN_TAP_RADIUS_DP, RADIUS * h);
        float dx = x - CENTER_X * h, dy = y - centerY * h;
        return dx * dx + dy * dy <= radius * radius;
    }
}
