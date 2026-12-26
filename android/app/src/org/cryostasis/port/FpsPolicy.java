package org.cryostasis.port;

import java.util.ArrayList;
import java.util.Collections;

/** Pure refresh-rate policy shared by the activity and its host-side tests. */
final class FpsPolicy {
    static final class Pair {
        final float refreshHz;
        final int divisor;
        final float fps;
        Pair(float refreshHz, int divisor, float fps) {
            this.refreshHz = refreshHz; this.divisor = divisor; this.fps = fps;
        }
    }

    private FpsPolicy() { }

    /** Integer menu labels; the zero choice is the existing follow-display/max option. */
    static int[] choices(float[] refreshRates) {
        ArrayList<Integer> rates = new ArrayList<>();
        for (float refresh : refreshRates) {
            if (!Float.isFinite(refresh) || refresh <= 0) continue;
            for (int divisor = 1; divisor <= 3; ++divisor) {
                float rate = refresh / divisor;
                if (rate < 20.f) continue;
                int label = Math.round(rate);
                if (!rates.contains(label)) rates.add(label);
            }
        }
        Collections.sort(rates);
        int[] result = new int[rates.size() + 1];
        for (int i = 0; i < rates.size(); ++i) result[i + 1] = rates.get(i);
        return result;
    }

    /** Return closest supported choice, with the lower value winning a tie. */
    static int nearest(int[] choices, float wanted) {
        if (choices == null || choices.length == 0) return 0;
        int best = choices[0];
        if (wanted != 0 && best == 0 && choices.length > 1) best = choices[1];
        float distance = Math.abs(best - wanted);
        for (int value : choices) {
            if (wanted != 0 && value == 0) continue;
            float next = Math.abs(value - wanted);
            if (next < distance || (next == distance && value < best)) {
                best = value; distance = next;
            }
        }
        return best;
    }

    /** Exact 1..3-refresh pairs win; larger exact divisors are a fallback for a pinned mode. */
    static Pair pair(float[] refreshRates, float wantedFps, String override) {
        Pair exactShort = null, exactLong = null, closest = null;
        float bestError = Float.POSITIVE_INFINITY;
        for (float refresh : refreshRates) {
            if (!Float.isFinite(refresh) || refresh <= 0) continue;
            for (int divisor = 1; divisor <= 12; ++divisor) {
                float fps = refresh / divisor;
                float error = Math.abs(fps - wantedFps);
                Pair candidate = new Pair(refresh, divisor, fps);
                if (closest == null || error < bestError ||
                    (error == bestError && refresh < closest.refreshHz)) {
                    closest = candidate; bestError = error;
                }
                if (error <= Math.max(0.0001f, wantedFps * 0.005f)) {
                    Pair current = divisor <= 3 ? exactShort : exactLong;
                    if (current == null || refresh < current.refreshHz ||
                        (refresh == current.refreshHz && divisor < current.divisor)) {
                        if (divisor <= 3) exactShort = candidate;
                        else exactLong = candidate;
                    }
                }
            }
        }
        Pair preferred = exactShort != null ? exactShort : exactLong;
        if (preferred == null) return closest;
        if (override != null) {
            for (float refresh : refreshRates) for (int divisor = 1; divisor <= 12; ++divisor) {
                String key = Math.round(refresh) + "/" + divisor;
                if (key.equals(override) && Math.abs(refresh / divisor - wantedFps) <= Math.max(0.0001f, wantedFps * 0.005f))
                    return new Pair(refresh, divisor, refresh / divisor);
            }
        }
        return preferred;
    }

    /** From 90 to 120 Hz only by way of the lowest rate: on a direct change the panel of the realme RMX3851 stays at 90 while Android
     *  reports 120. Once for every rate that is asked for: a phone that gives less than that (its own setting, heat) keeps what it gives,
     *  otherwise the display would go up and down without end. */
    static final class DisplayStep {
        private static final int NEW = 0, UNDER_WAY = 1, MADE = 2;
        private float wanted = Float.NaN;
        private int state = NEW;
        private boolean started;

        /** The player chose a limit or came back to the app: one more try. */
        void again() { state = NEW; }

        /** The rate to ask the display for now. */
        float next(float requested, float active, float lowest) {
            if (!(Math.abs(requested - wanted) < 0.01f)) { wanted = requested; state = NEW; }
            boolean needed = requested > active + 1 && active > 75 && lowest < 75;
            if (state == NEW && needed) { state = UNDER_WAY; started = true; }
            else if (state == UNDER_WAY && !needed) state = MADE;
            return state == UNDER_WAY ? lowest : requested;
        }

        /** True once after a step has begun: the caller starts its timer. */
        boolean takeStarted() { boolean now = started; started = false; return now; }

        /** The timer: true when the display never came down and the wanted rate has to be asked for directly. */
        boolean late() {
            if (state != UNDER_WAY) return false;
            state = MADE;
            return true;
        }
    }

    /** Absolute pacing grid: missed work re-anchors; it never emits catch-up deadlines. */
    static long nextDeadline(long now, long previous, long period) {
        if (period <= 0) return now;
        if (previous <= 0) return now;
        long next = previous + period;
        if (now > next + period) return now + period;
        return now > next ? now : next;
    }
}
