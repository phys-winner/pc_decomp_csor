package org.cryostasis.port;

/** Pure gyro activation policy; mode changes mirror BioShock's aim/fire/always gates. */
final class GyroMode {
    static final int AIMING = 0, ALWAYS = 1, FIRING = 2;

    private GyroMode() { }

    static boolean wanted(boolean enabled, int mode, boolean aiming, boolean firing) {
        return wanted(enabled, mode, aiming, firing, false);
    }

    static boolean wanted(boolean enabled, int mode, boolean aiming, boolean firing, boolean cinematic) {
        if (!enabled || cinematic) return false;
        if (mode == AIMING) return aiming;
        if (mode == ALWAYS) return true;
        return mode == FIRING && firing;
    }
}
