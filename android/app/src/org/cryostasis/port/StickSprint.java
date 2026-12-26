package org.cryostasis.port;

/** Hysteretic touch-stick sprint gate; y is positive in the forward direction. */
final class StickSprint {
    static final float START_RADIUS = 1.6f, RELEASE_RADIUS = 1.35f;
    private boolean active;

    boolean update(float x, float y, boolean enabled) {
        float radius = (float)Math.hypot(x, y);
        boolean forward = radius > 0 && y >= radius * .5f;
        if (!enabled || !forward || radius <= (active ? RELEASE_RADIUS : START_RADIUS)) active = false;
        else active = true;
        return active;
    }
    boolean active() { return active; }
    void reset() { active = false; }
}
