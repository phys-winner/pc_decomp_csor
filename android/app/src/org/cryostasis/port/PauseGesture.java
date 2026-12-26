package org.cryostasis.port;

/** Pause-button ownership: hold opens the setup of the buttons (or the choice with the cheats), an early lift pauses, and leaving cancels both. */
final class PauseGesture {
    static final int NONE=0, PAUSE=1;
    static final long HOLD_MS=450;
    private int pointer=-1;
    private boolean cancelled,longPress;

    boolean down(int id) {
        if(id<0||pointer>=0)return false;
        pointer=id;cancelled=longPress=false;return true;
    }
    boolean hold(int id) {
        if(pointer!=id||cancelled||longPress)return false;
        longPress=true;return true;
    }
    void move(int id,boolean inside) {
        if(pointer==id&&!inside)cancelled=true;
    }
    int up(int id,boolean inside) {
        if(pointer!=id)return NONE;
        boolean pause=!cancelled&&inside&&!longPress;
        reset();return pause?PAUSE:NONE;
    }
    boolean pressed() { return pointer>=0&&!cancelled; }
    boolean longPressed() { return longPress; }
    void cancel() { reset(); }
    private void reset() { pointer=-1;cancelled=longPress=false; }
}
