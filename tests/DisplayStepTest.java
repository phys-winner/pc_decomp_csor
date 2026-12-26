package org.cryostasis.port;

import java.util.ArrayList;
import java.util.Random;

/** FpsPolicy.DisplayStep against a model of the activity (applyFrameRate, display listener, timer) and of a display that gives the highest mode up to
 *  what the phone allows. javac -d out FpsPolicy.java tests/DisplayStepTest.java && java -cp out org.cryostasis.port.DisplayStepTest */
public final class DisplayStepTest {
    static final float[][] DISPLAYS = {{60, 90, 120}, {60, 120}, {60, 90}, {60, 90, 120, 144}, {48, 60, 90, 120}, {59.94f, 89.91f, 119.88f}, {60}, {90}, {120}, {90, 120}};
    static final int[] DELAYS = {1, 17, 50, 100, 200, 300, 500, 700, 1000, 1400, 1499, 1501, 1700, 2500};

    final float[] rates; final float cap, floor; final int delay; final boolean old;
    float limit, active, asked, panel; long now, changeAt = -1, timerAt = -1, lastChange; int changes;
    boolean waiting, done;                                       /* the code before */
    final FpsPolicy.DisplayStep step = new FpsPolicy.DisplayStep();
    final ArrayList<Float> asks = new ArrayList<>();

    DisplayStepTest(float[] rates, float limit, float start, float floor, float cap, int delay, boolean old) {
        this.rates = rates; this.limit = limit; this.floor = floor; this.cap = cap; this.delay = delay; this.old = old; active = panel = start;
    }
    float wanted() { return limit > 0 ? FpsPolicy.pair(rates, limit, null).refreshHz : rates[rates.length - 1]; }
    void apply() {
        float requested = wanted();
        if (old) {
            if (requested > active + 1 && active > 75 && rates[0] < 75 && !done) {
                requested = rates[0];
                if (!waiting) { waiting = true; timerAt = now + 1500; }
            } else done = false;
        } else {
            requested = step.next(requested, active, rates[0]);
            if (step.takeStarted()) timerAt = now + 1500;
        }
        asked = requested;
        if (asks.isEmpty() || asks.get(asks.size() - 1) != requested) asks.add(requested);
    }
    float given() {
        float best = Float.NaN;
        for (float r : rates) if (r >= floor - .5f && r <= Math.max(floor, Math.min(asked, cap)) + .5f) best = r;
        return Float.isNaN(best) ? active : best;
    }
    void run(long until) {
        for (; now < until; ++now) {
            float next = given();
            if (next == active) changeAt = -1; else if (changeAt < 0) changeAt = now + delay;
            if (changeAt >= 0 && now >= changeAt) {
                /* the panel of the realme does not follow a direct change from 90 to 120 */
                if (!(active > 85 && active < 95 && next > 115)) panel = next;
                active = next; changeAt = -1; ++changes; lastChange = now; apply();
            }
            if (timerAt >= 0 && now >= timerAt) {
                timerAt = -1;
                if (old) { waiting = false; done = true; apply(); } else if (step.late()) apply();
            }
        }
    }
    static void check(boolean ok, String message) { if (!ok) throw new AssertionError(message); }

    public static void main(String[] args) {
        int runs = 0, limited = 0, oldEndless = 0, sixty = 0, good = 0, most = 0;
        for (float[] rates : DISPLAYS) for (int choice : FpsPolicy.choices(rates)) for (float start : rates) for (float floor : rates) for (float cap : rates) {
            if (cap < floor || start < floor || start > cap) continue;
            for (int delay : DELAYS) {
                String name = java.util.Arrays.toString(rates) + " limit " + choice + " start " + start + " phone allows " + floor + "-" + cap + " delay " + delay;
                DisplayStepTest a = new DisplayStepTest(rates, choice, start, floor, cap, delay, false), b = new DisplayStepTest(rates, choice, start, floor, cap, delay, true);
                a.apply(); a.run(60000); b.apply(); b.run(60000); ++runs;
                most = Math.max(most, a.changes);
                int down = 0;
                for (float ask : a.asks) if (ask == rates[0] && ask != a.wanted()) ++down;
                check(down <= 1, name + ": asked " + down + " times to come down");
                /* a display that starts below 75 Hz goes up first, that is one change more */
                check(a.changes <= (start > 75 ? 2 : 3) && a.lastChange <= 1500 + 3 * delay + 5, name + ": " + a.changes + " changes, the last at " + a.lastChange);
                check(a.asked == a.wanted() && a.active == a.given(), name + ": ends with " + a.asked + " asked, " + a.active + " active");
                if (b.changes > 3) ++oldEndless;
                if (cap < a.wanted() - 1) ++limited;
                if (choice == 60 || Math.abs(a.wanted() - rates[0]) < 1 || rates[0] > 75) { ++sixty; check(a.asks.equals(b.asks) && a.changes == b.changes && a.lastChange == b.lastChange, name + ": differs from before"); }
                /* the good case: 90 to 120 is allowed, the display comes down in time */
                if (start > 85 && start < 95 && a.wanted() > 115 && cap >= a.wanted() - 1 && floor < 75 && rates[0] < 75 && delay < 1500) {
                    ++good;
                    check(a.changes == 2 && a.asks.size() == 2 && a.asks.get(0) == rates[0] && a.asks.get(1) == a.wanted() && a.panel == a.wanted(), name + ": not by way of 60: " + a.asks);
                    check(a.asks.equals(b.asks) && a.lastChange == b.lastChange, name + ": the good case differs from before");
                }
            }
        }
        /* another choice, a return to the app and calls without a change of the display (brightness), in any order */
        Random random = new Random(1);
        int events = 0;
        for (int n = 0; n < 20000; ++n) {
            float[] rates = DISPLAYS[random.nextInt(DISPLAYS.length)];
            int[] choices = FpsPolicy.choices(rates);
            float cap = rates[random.nextInt(rates.length)];
            DisplayStepTest a = new DisplayStepTest(rates, choices[random.nextInt(choices.length)], rates[0], rates[0], cap, 1 + random.nextInt(900), false);
            a.apply(); a.run(4000);
            for (int e = 0; e < 6; ++e) {
                int before = a.changes, kind = random.nextInt(3);
                if (kind == 0) { a.limit = choices[random.nextInt(choices.length)]; a.step.again(); }
                else if (kind == 1) a.step.again();
                a.apply(); ++events;
                a.run(a.now + (random.nextBoolean() ? 1 + random.nextInt(1400) : 4000));
                check(a.changes - before <= 4, "event " + kind + ": " + (a.changes - before) + " changes");
            }
            a.run(a.now + 4000); int settled = a.changes; a.run(a.now + 6000);
            check(a.changes == settled && a.asked == a.wanted(), "does not come to rest");
        }
        check(good > 0 && limited > 0 && sixty > 0 && oldEndless > 0, "a case is missing");
        System.out.println("PASS " + runs + " cases: at most " + most + " changes (" + limited + " with a phone that allows less; the code before made more than 3 in " + oldEndless +
            "), " + good + " times 90 to 120 by way of 60 as before, " + sixty + " times nothing different (limit 60, the default, and wherever no step is needed); " + events + " events at random come to rest");
    }
}
