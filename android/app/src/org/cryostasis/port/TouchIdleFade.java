package org.cryostasis.port;

/** Pure idle-fade clock; callers schedule one deadline and animate only inside the fade window. */
final class TouchIdleFade {
    static final long IDLE_MS = 15000, FADE_MS = 600;
    static final float MIN_ALPHA = .20f;
    private long lastTouch, fadeStart = -1;

    TouchIdleFade(long now) { lastTouch = now; }
    void touched(long now) { lastTouch = now; fadeStart = -1; }
    long deadline() { return lastTouch + IDLE_MS; }

    float alpha(long now, boolean eligible) { return alpha(now,eligible,true); }
    float alpha(long now, boolean eligible, boolean enabled) {
        if (!enabled) return 1;
        if (!eligible) { if (now >= deadline()) fadeStart = -1; return 1; }
        long start = deadline();
        if (now < start) { fadeStart = -1; return 1; }
        if (fadeStart < 0) fadeStart = now;
        float progress = Math.max(0, Math.min(1, (float)(now - fadeStart) / FADE_MS));
        return 1 - (1 - MIN_ALPHA) * progress;
    }
    boolean animating(long now) { return fadeStart >= 0 && now < fadeStart + FADE_MS; }
}
