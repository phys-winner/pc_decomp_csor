package org.cryostasis.port;

/** Timing and slop decisions for a gauge contact before it becomes a tap or a stick/look contact. */
final class GaugeGesture {
    private GaugeGesture() {}
    static final int PENDING = 0, TAP = 1, PROMOTE = 2;
    static final long TAP_WINDOW_MS = 250;

    static int move(float startX, float startY, float x, float y, long down, long now, float slop) {
        return Math.hypot(x - startX, y - startY) > slop || now - down >= TAP_WINDOW_MS ? PROMOTE : PENDING;
    }

    static int up(float startX, float startY, float x, float y, long down, long now, float slop) {
        return move(startX, startY, x, y, down, now, slop) == PROMOTE ? PROMOTE : TAP;
    }
}
