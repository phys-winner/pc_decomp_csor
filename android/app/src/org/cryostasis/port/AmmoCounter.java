package org.cryostasis.port;

/** Pure packing, formatting and safe-area geometry for the live magazine/reserve HUD. */
final class AmmoCounter {
    static final int VALID = 1 << 18;
    private static final int COMPONENT_MASK = 0x1ff;
    private static final int RESERVE_SHIFT = 9;

    static final class State {
        final int magazine, reserve;
        State(int magazine, int reserve) { this.magazine=magazine; this.reserve=reserve; }
        String text() { return Integer.toString(magazine)+" / "+Integer.toString(reserve); }
    }

    private AmmoCounter() { }

    static State decode(long packed) {
        if ((packed & VALID)==0) return null;
        int magazine=(int)packed&COMPONENT_MASK;
        int reserve=(int)(packed>>>RESERVE_SHIFT)&COMPONENT_MASK;
        return new State(magazine,reserve);
    }

    static long pack(int magazine,int reserve) {
        if(magazine<0||magazine>COMPONENT_MASK||reserve<0||reserve>COMPONENT_MASK)return 0;
        return VALID|magazine|((long)reserve<<RESERVE_SHIFT);
    }

    /** {left, top, right, bottom}; right 124 dp left of safe edge, top 10 dp below safe top. */
    static float[] bounds(float width,float height,float safeLeft,float safeTop,float safeRight,float density) {
        if(!(width>0)||!(height>0)||!(density>0))return null;
        float pillW=144*density,pillH=42*density;
        float leftSafe=Math.max(0,safeLeft),topSafe=Math.max(0,safeTop),rightSafe=Math.max(0,safeRight);
        float right=width-rightSafe-124*density,left=right-pillW,top=topSafe+10*density;
        // The launcher FPS overlay occupies the upper-left; hide the pill if the two cannot fit apart.
        if(left<leftSafe+320*density||right>width-rightSafe||top+pillH>height)return null;
        return new float[]{left,top,right,top+pillH};
    }
}
