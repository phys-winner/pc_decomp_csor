package org.cryostasis.port;

import java.util.ArrayList;
import java.util.List;

public final class UiTouchInputTapHoldTest {
    private static final class Sink implements UiTouchInput.Sink {
        final List<Boolean> buttons = new ArrayList<>();
        int ended;
        public boolean begin(float x, float y) { return true; }
        public int control() { return UiTouchInput.TAP; }
        public boolean pointer(float x, float y) { return true; }
        public boolean button(boolean down) { buttons.add(down); return true; }
        public boolean scroll(int request) { if (request == 0) ended++; return true; }
        public void reset() { }
    }

    public static void main(String[] args) throws Exception {
        Sink sink = new Sink();
        UiTouchInput input = new UiTouchInput(sink);
        if (!input.begin(20, 30)) throw new AssertionError("tap did not begin");
        input.end(20, 30);
        if (sink.buttons.size() != 1 || !sink.buttons.get(0))
            throw new AssertionError("tap DOWN was not delivered");
        Thread.sleep(100);
        input.poll();
        if (sink.buttons.size() != 1 || sink.ended != 0)
            throw new AssertionError("tap released before the minimum hold");
        Thread.sleep(180);
        input.poll();
        if (sink.buttons.size() != 2 || sink.buttons.get(1) || sink.ended != 1 || input.active())
            throw new AssertionError("tap did not release and retire after the minimum hold");
        System.out.println("UiTouchInput tap hold: PASS (minimum 250 ms)");
    }
}
