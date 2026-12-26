package org.cryostasis.port;

/**
 * Aim kept on by a short tap on the aim button. Decides only; the held action itself is the latch of TouchInput.
 * A longer press, or one whose finger wandered off to turn the camera, stays an ordinary hold.
 */
final class AimLatch {
    static final long TAP_MS = 250;
    /** The game shows a started aim within a few frames; the aim it no longer shows for this long is over. */
    static final long LOST_MS = 700;
    /** Bolt or reload: the game lowers the weapon itself (up to 5 s) and aims again after it while the aim is held. */
    static final long LOWERED_MS = 8000;
    private int owner = -1, type = -1, slot = -1, pressType = -1, pressSlot = -1;
    private long pressTime, seenTime, aimedTime;
    private float startX, startY;
    private boolean candidate;

    /** Firearms (WeaponNames 0-7): the rest blocks with this button or has no aim of its own. */
    static boolean firearm(int weapon) { return weapon >= 0 && weapon <= 7; }

    /**
     * A finger landed on the button. available: a tap may start the aim now (no usable object in view, no script camera).
     * Returns true when the kept aim must be dropped: from here on only the finger holds it.
     */
    boolean press(int id, float x, float y, long time, boolean latched, boolean available, int weapon, int weaponSlot) {
        if (owner >= 0) return false;       // a second finger on the button changes nothing
        owner = id; startX = x; startY = y; pressTime = time; pressType = weapon; pressSlot = weaponSlot;
        candidate = !latched && available && firearm(weapon);
        return latched;
    }
    void move(int id, float x, float y, float slop) {
        if (id == owner && Math.hypot(x - startX, y - startY) > slop) candidate = false;
    }
    /** True when this was the tap that keeps the aim on. */
    boolean release(int id, long time, boolean available, int weapon, int weaponSlot) {
        if (id != owner) return false;
        owner = -1;
        return candidate && available && time - pressTime <= TAP_MS && weapon == pressType && weaponSlot == pressSlot;
    }
    void started(long now, int weapon, int weaponSlot) { seenTime = aimedTime = now; type = weapon; slot = weaponSlot; }
    /** For every sample of the game's state while the aim is kept: true when it has to end.
     *  usable: an object in view takes the button, even a locked one that shows no hand. */
    boolean ended(long now, boolean aiming, boolean lowered, boolean usable, boolean scripted, int weapon, int weaponSlot) {
        if (scripted || weapon != type || weaponSlot != slot) return true;
        if (aiming) { seenTime = aimedTime = now; return false; }
        if (lowered && now - aimedTime < LOWERED_MS) { seenTime = now; return false; }
        return usable || now - seenTime >= LOST_MS;
    }
    void cancel() { owner = -1; candidate = false; }
}
