package org.cryostasis.port;

import java.util.Arrays;

public final class FpsPolicyTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }
    private static String list(float... modes) {
        return Arrays.toString(FpsPolicy.choices(modes));
    }
    private static void show(float... modes) { System.out.println(Arrays.toString(FpsPolicy.choices(modes))); }
    public static void main(String[] args) {
        check("[0, 20, 30, 60]".equals(list(60)), "60 modes");
        check("[0, 20, 30, 45, 60, 90]".equals(list(60,90)), "60/90 modes");
        check("[0, 20, 30, 40, 60, 120]".equals(list(60,120)), "60/120 modes");
        check("[0, 20, 30, 40, 45, 60, 90, 120]".equals(list(60,90,120)), "60/90/120 modes");
        check("[0, 20, 30, 40, 45, 48, 60, 72, 90, 120, 144]".equals(list(60,90,120,144)), "144 modes");
        check("[0, 30, 40, 60, 120]".equals(list(59.94f,119.88f)), "fractional modes");
        check("[0, 20, 24, 30, 40, 48, 60, 120]".equals(list(48,60,120)), "48 modes");
        check("[0, 20, 30, 55, 60, 83, 165]".equals(list(60,165)), "165 modes");
        check(FpsPolicy.nearest(new int[]{0,30,60},45)==30, "ties choose lower");
        FpsPolicy.Pair p=FpsPolicy.pair(new float[]{60,120},60,null);
        check(p.refreshHz==60 && p.divisor==1, "default low-power pair");
        p=FpsPolicy.pair(new float[]{60,120},60,"120/2");
        check(p.refreshHz==120 && p.divisor==2, "pair override");
        p=FpsPolicy.pair(new float[]{60},40,null);
        check(p.refreshHz==60 && p.divisor==2, "no uneven cadence fallback");
        p=FpsPolicy.pair(new float[]{60,120},30,null);
        check(p.refreshHz==60 && p.divisor==2, "short exact pair outranks a longer exact pair");
        p=FpsPolicy.pair(new float[]{120},30,null);
        check(p.refreshHz==120 && p.divisor==4, "exact longer divisor for pinned 120 Hz display");
        p=FpsPolicy.pair(new float[]{60,120},30,"120/4");
        check(p.refreshHz==120 && p.divisor==4, "long exact pair override");
        check(FpsPolicy.nextDeadline(125,100,10)==135, "no catchup after long frame");
        check(FpsPolicy.nextDeadline(105,100,10)==110, "absolute deadline");
        for (float[] modes : new float[][]{{60},{60,90},{60,120},{60,90,120},{60,90,120,144},{59.94f,119.88f},{48,60,120},{60,165}}) show(modes);
        System.out.println("PASS FpsPolicy list, nearest, pair, and deadline cases");
    }
}
