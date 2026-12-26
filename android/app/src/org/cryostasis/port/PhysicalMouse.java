package org.cryostasis.port;

import android.view.InputDevice;
import android.view.MotionEvent;

/** Turns a mouse MotionEvent into the samples nativePhysicalMouse already understands. */
final class PhysicalMouse {
    private PhysicalMouse() {}

    static boolean isMouse(MotionEvent event) {
        return event.isFromSource(InputDevice.SOURCE_MOUSE)
            || event.isFromSource(InputDevice.SOURCE_MOUSE_RELATIVE);
    }

    /** History first, then the current point. Scroll is only on the current sample. */
    static void send(MotionEvent event, boolean pointerUi) {
        int source = event.getSource();
        int action = event.getActionMasked();
        int buttons = event.getButtonState();
        boolean relative = event.isFromSource(InputDevice.SOURCE_MOUSE_RELATIVE);
        int pointer = 0;
        for (int i = 0; i < event.getHistorySize(); ++i) {
            float relX = relative ? 0f : event.getHistoricalAxisValue(MotionEvent.AXIS_RELATIVE_X, pointer, i);
            float relY = relative ? 0f : event.getHistoricalAxisValue(MotionEvent.AXIS_RELATIVE_Y, pointer, i);
            GameActivity.nativePhysicalMouse(source, action, buttons, relX, relY,
                event.getHistoricalX(pointer, i), event.getHistoricalY(pointer, i), 0f, pointerUi);
        }
        float relX = relative ? 0f : event.getAxisValue(MotionEvent.AXIS_RELATIVE_X);
        float relY = relative ? 0f : event.getAxisValue(MotionEvent.AXIS_RELATIVE_Y);
        float scroll = action == MotionEvent.ACTION_SCROLL ? event.getAxisValue(MotionEvent.AXIS_VSCROLL) : 0f;
        GameActivity.nativePhysicalMouse(source, action, buttons, relX, relY,
            event.getX(pointer), event.getY(pointer), scroll, pointerUi);
    }
}
