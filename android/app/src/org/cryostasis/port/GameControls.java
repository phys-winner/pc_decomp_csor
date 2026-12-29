package org.cryostasis.port;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.os.Bundle;
import android.os.SystemClock;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.text.InputType;
import android.view.Display;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.View;
import android.view.WindowInsets;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import java.util.ArrayList;
import java.io.IOException;
import java.io.InputStream;
import org.cryostasis.port.launcher.Launch;

final class GameControls extends View implements SensorEventListener {
    /** Control behaviours beyond TouchInput's held action bits. */
    private static final int MORE=-1, RADIAL=-2, SETTINGS=-3, KEYBOARD=-4, WEAPON=-5, QA_MENU=-9;
    private static final int ACCENT=0xFFFFAE42;
    /** The reload gesture follows the selected Off / Swipe / Radial mode. */
    private static final long SCORES_TAP_MS=300, HINT_MS=5500, RESET_CONFIRM_MS=3000;
    private static final int MENU_GESTURE_PENDING=0,MENU_GESTURE_SCROLL=1,MENU_GESTURE_PRESS=2,MENU_GESTURE_SUPPRESS=3;
    private static final int HINT_LOOK=1, HINT_WEAPON=128, HINT_MORE=4, HINT_CROUCH=16, HINT_ACTIONS=256, HINT_VITALS=1024, HINT_FLASHLIGHT=2048;
    private static final long FLASHLIGHT_STICK_MS=GaugeGesture.TAP_WINDOW_MS, AMMO_HOLD_MS=320;
    /** Script vehicle flags: Jump deploys, deployed, a gunner seat passes Jump on, look steering. */
    private static final int VEHICLE_DEPLOY=1, VEHICLE_DEPLOYED=2, VEHICLE_SEAT_JUMP=4, VEHICLE_LOOK_STEER=8;
    /** Script weapon bar word: slot bits 0-9, the selected slot in 10-13, shown in 14, HUD minimap in 15. */
    private static final int BAR_SHOWN=1<<14,HUD_MAP=1<<15;
    /** BioShock hands (bioshock_touch.c): held item, weapon owned, plasmid owned, Wrench held, valid. */
    private static final int HANDS_HOLDING=1<<16,HANDS_WEAPON=1<<17,HANDS_PLASMID=1<<18,HANDS_MELEE=1<<19,
        HANDS_VALID=1<<20,HANDS_MASK=31<<16;
    private static final int TOOL_DONE=0, TOOL_RESET=1;
    private static final int HINT_SPRINT_STICK=4096;
    private static final int CONTEXT_USE=1<<4,CONTEXT_HACK=1<<5,CONTEXT_RESCUE=1<<6,
        CONTEXT_HARVEST=1<<7,CONTEXT_REROLL=1<<8,CONTEXT_VALID=1<<9,CONTEXT_AIMING=1<<10,CONTEXT_CAN_AIM=1<<11;
    private static final long CENTER_HOLD_MS=400;
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final WeaponLabelLayout.Fit weaponLabelFit=new WeaponLabelLayout.Fit();
    private float weaponCaptionSize,pieWeaponCaptionSize;
    private boolean sizingPieCaptions;
    private final String[] weaponKeys={"1","2","3","4","5","6","7","8","9","0"};
    private final WeaponLabelLayout.Widths weaponLabelWidths=new WeaponLabelLayout.Widths(){
        @Override public float measure(String value,float size){paint.setTextSize(size);return paint.measureText(value);}
    };
    private final WeaponLabelLayout.Source weaponCaptionSource=new WeaponLabelLayout.Source(){
        @Override public String name(int index) {
            if(sizingPieCaptions) {
                int item=pieItems[index];return isWeaponAction(item)?weaponName(-100-item):null;
            }
            int mask=weaponOwnedMask&0x3FF;
            for(int slot=0;slot<10;++slot)if((mask&(1<<slot))!=0&&index--==0)return weaponName(slot);
            return null;
        }
        @Override public String key(int index) {
            if(sizingPieCaptions) { int item=pieItems[index];return isWeaponAction(item)?weaponKeys[-100-item]:null; }
            int mask=weaponOwnedMask&0x3FF;
            for(int slot=0;slot<10;++slot)if((mask&(1<<slot))!=0&&index--==0)return weaponKeys[slot];
            return null;
        }
    };
    private final Rect safe=new Rect();
    private final float[] controlX=new float[TouchLayout.COUNT],controlY=new float[TouchLayout.COUNT],
        controlR=new float[TouchLayout.COUNT],customX=new float[TouchLayout.COUNT],customY=new float[TouchLayout.COUNT];
    private final boolean[] shown=new boolean[TouchLayout.COUNT];
    private final ArrayList<float[]> occupied=new ArrayList<>(),reserved=new ArrayList<>();
    /** Utility controls under a finger, acting on release over the button, and their pointer ids. */
    private final int[] utility=new int[10],utilityIds=new int[10];
    private final TouchInput input;
    private final UiTouchInput uiInput;
    private boolean ammoCounterEnabled;
    private final PauseGesture pauseGesture=new PauseGesture();
    private final SensorManager sensors;
    private final Sensor gyro;
    private Runnable settingsAction;
    private float dp,scale=1,layoutScale=1,opacity=.5f,sensitivity=.22f,gyroSensitivity=1,uiScale=1;
    private final float[] liveGyroOptions=new float[4],liveGyroState=new float[3];
    private boolean playing,editing,leftHanded,invertY,focused,gyroListening,gyroActive,gyroEnabled,gyroCinematic;
    private float gyroYawScale=1,gyroPitchScale=1;
    private String loggedState;
    /** The three-line control owns the single radial menu. */
    private boolean touchEnabled=true,showUse=true,touchPrompts=true,promoClean,sprintByStick;
    private int menuId=-1,profile,profileOverride,gyroMode,sensorRotation=-1;
    private float menuStartX,menuStartY,menuLastX,menuLastY;
    private int menuScrollCandidate,menuGesture;
    private long menuDownTime;
    private boolean authoritative,layoutDirty=true;
    private int pauseId=-1;
    private boolean imeRequested,imeWasVisible;
    private long imeSession;
    private int accessibilityFocus=-1,hovered=-1;
    private long sensorTime,resetDeadline;
    private final TouchIdleFade idleFade=new TouchIdleFade(SystemClock.uptimeMillis());
    private boolean idleFadeEnabled=true;
    private final Runnable idleFadeStart=new Runnable(){@Override public void run(){
        long now=SystemClock.uptimeMillis();
        if(editing||pieOpen||!playing||overlayContactDown())return;
        if(hintText!=null&&now<hintUntil){postDelayed(this,hintUntil-now);return;}
        invalidate();
    }};
    private long cursorContext;
    private boolean layoutPending;
    private boolean settingsPending;
    // Layout editor: the dragged control and the toolbar.
    private int editId=-1,editControl=-1,toolId=-1,toolPressed=-1;
    private float editDX,editDY;
    private final float[][] tools=new float[2][];
    private final Bitmap[] editorButtons=new Bitmap[3];
    private final Rect editorTextBounds=new Rect();
    private Typeface editorFont;
    private boolean editorStyleLoaded;
    // Reload gesture and the live, script-owned number-key slots.
    private final WeaponGesture weaponGesture=new WeaponGesture();
    private int weaponId=-1,weaponGestureMode=WeaponGesture.RADIAL;
    /** Map unload count from the host; the count at which a pause or focus loss released a toggled crouch, or -1. */
    private int levelUnloads,keptCrouch=-1;
    private boolean restoringCrouch;
    private int weaponOwnedMask,weaponCurrentSlot=-1,weaponSwipeTarget=-1,weaponPickerTarget=-1;
    private int weaponInHand=63;
    /** The aim/block button shows Use: the game itself offers it for the object looked at. */
    private boolean useOffered;
    /** Aim kept on by a tap (TouchInput's ALT latch) and the game's own state it is checked against. */
    private final AimLatch aimLatch=new AimLatch();
    private boolean scriptCamera,usableInView,aimTap=true;
    private long ammoCounterState;
    private float weaponPickerRadius;
    private long weaponTypes=0x0FFFFFFFFFFFFFFFL;
    private boolean weaponPicker;
    private float weaponX,weaponY,weaponStartX,weaponStartY,weaponLastX,weaponLastY;
    private int ammoId=-1;
    private float ammoX,ammoY;
    private long ammoTime;
    private int centerId=-1;
    private float centerX,centerY;
    private long centerTime,centerContext;
    private boolean centerHeld;
    private final Runnable centerHold=new Runnable() {
        @Override public void run() {
            if(centerId<0||!playing||!touchEnabled||editing||centerContext!=cursorContext||
                cursorContext!=GameActivity.nativeTouchContext()||(vehicleFlags&(CONTEXT_RESCUE|CONTEXT_HARVEST))!=0)return;
            centerHeld=true;
            if((vehicleFlags&CONTEXT_HACK)!=0) {
                input.pulse(TouchInput.HACK);
                haptic(HapticFeedbackConstants.LONG_PRESS);
            }
        }
    };
    private final Runnable ammoHold=new Runnable() {
        @Override public void run() {
            if(ammoId<0||!playing||editing)return;
            input.pulse(TouchInput.AMMO_DOWN);
            swallowed=ammoId;ammoId=-1;
            haptic(HapticFeedbackConstants.LONG_PRESS);
        }
    };
    // Weapon bar swipe: starts on the selected weapon, one card per step, switches on release.
    private int scrubId=-1,scrubStart,scrubIndex,weaponSlots,vehicleFlags;
    private int[] scrubSlots=new int[0];
    private float scrubX,scrubStep;
    private boolean scrubButton;
    private Vibrator vibrator;
    // Scores: held shows while held, a tap keeps them shown until the next tap.
    private int scoresId=-1;
    private long scoresTime;
    // Pie: More actions or vehicle seats; drag and release, or tap to keep it open.
    private boolean pieOpen,pieDragged,pieSticky;
    private int pieId=-1,pieSelected=-1,pieSource=-1,swallowed=-1;
    private int[] pieItems=new int[0];
    private float pieX,pieY,pieR,pieStartX,pieStartY;
    private String pieHint;
    // One-time hints.
    private int hintsSeen;
    private String hintText;
    private long hintUntil;
    private final Runnable contextPoll=new Runnable() {
        @Override public void run() { syncContext();syncGameGyroOptions();if(syncGyroState())updateGyro();applyPendingSettings();postDelayed(this,100); }
    };
    private final Runnable uiPoll=new Runnable() {
        @Override public void run() {
            syncContext();uiInput.poll();
            // Also while a finger points at a list: held beyond its edge, the selection keeps stepping.
            if(uiInput.polling())postOnAnimation(this);
        }
    };
    private final Runnable weaponHold=new Runnable() {
        @Override public void run() { if(weaponId>=0&&!weaponPicker)startPicker(); }
    };
    private final Runnable hintCheck=new Runnable() {
        @Override public void run() { offerHint(); }
    };
    // Gauge tap is delayed so a drag or a stationary hold can become the movement stick.
    private int flashlightId=-1;
    private float flashlightX,flashlightY,flashlightStartX,flashlightStartY;
    private long flashlightDownTime;
    private boolean flashlightHintPending,flashlightHint;
    private final Runnable pauseHold=new Runnable() {
        @Override public void run() {
            if(pauseId<0||!playing||editing||!pauseGesture.hold(pauseId))return;
            haptic(HapticFeedbackConstants.LONG_PRESS);
            activity().pauseHeld();
            invalidate();
        }
    };
    private final Runnable flashlightHold=new Runnable() {
        @Override public void run() { promoteGaugeContact(flashlightX,flashlightY,SystemClock.uptimeMillis()); }
    };

    GameControls(Context context) {
        super(context);
        setFocusable(true);
        setFocusableInTouchMode(true);
        setHapticFeedbackEnabled(true);
        setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
        for(int i=0;i<utility.length;++i)utility[i]=-1;
        input=new TouchInput(new TouchInput.Sink() {
            @Override public void submit(float x,float y,float dx,float dy,int held,boolean gyro) {
                if(!GameActivity.submitTouch(x,y,dx,dy,held,cursorContext,gyro)) { aimDropped("refused");keepCrouch();aimLatch.cancel();input.cancel();syncContext();invalidate(); }
                updateGyro();
            }
            @Override public boolean stick(float x,float y) { return GameActivity.nativeTouchStick(x,y,cursorContext); }
            @Override public void reset() { GameActivity.nativeTouchReset(); }
        });
        uiInput=new UiTouchInput(new UiTouchInput.Sink() {
            @Override public boolean begin(float x,float y) {
                return pointer(x,y)&&GameActivity.nativeUiBegin(cursorContext);
            }
            @Override public int control() { return GameActivity.nativeUiControl(cursorContext); }
            @Override public boolean pointer(float x,float y) {
                return GameActivity.nativePointer(x/getWidth(),y/getHeight(),false,true);
            }
            @Override public boolean button(boolean down) {
                return GameActivity.nativeTouch(0,0,0,0,down?TouchInput.FIRE:0,cursorContext);
            }
            @Override public boolean scroll(int rows) { return GameActivity.nativeUiScroll(rows,cursorContext); }
            @Override public void reset() { GameActivity.nativeTouchReset(); }
        });
        sensors=(SensorManager)context.getSystemService(Context.SENSOR_SERVICE);
        vibrator=context.getSystemService(Vibrator.class);
        gyro=sensors==null?null:sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE);
        GameActivity.nativeSetGyroAvailability(gyro!=null);
        reloadSettings();
    }
    private GameActivity activity() { return (GameActivity)getContext(); }
    private PortPreferences preferences() { return activity().portSettings(); }
    private String text(String english,String russian) {
        PortPreferences p=preferences();
        return p==null||"RUS".equals(p.getString("language","RUS"))?russian:english;
    }
    void setSettingsAction(Runnable action) { settingsAction=action; }
    void setSprintByStick(boolean enabled) {
        sprintByStick=enabled;input.sprintByStick(enabled);
        PortPreferences p=preferences();if(p!=null){p.put("sprintByStick",enabled);activity().savePortSettings(null);}
        if(enabled)offer(HINT_SPRINT_STICK,"Sprint: push the stick past its edge while moving forward","Бег: отклоните стик дальше края вперёд");
        invalidate();
    }
    void reloadSettings() {
        release();settingsPending=false;
        dp=getResources().getDisplayMetrics().density;
        PortPreferences p=preferences();
        for(int i=0;i<TouchLayout.COUNT;++i)customX[i]=customY[i]=Float.NaN;
        if(p!=null) {
            sensitivity=clamp(p.getFloat("touchSensitivity",.22f),.04f,3);
            scale=clamp(p.getFloat("touchScale",1),.65f,1.6f);
            opacity=clamp(p.getFloat("touchOpacity",.5f),.2f,1);
            uiScale=TouchLayout.clampUiScale(p.getFloat("uiScale",TouchLayout.defaultUiScale(getResources().getConfiguration().smallestScreenWidthDp)));
            leftHanded=p.getBoolean("touchLeftHanded",false);
            touchEnabled=p.getBoolean("touchEnabled",true);
            showUse=p.getBoolean("touchUse",true);
            touchPrompts=p.getBoolean("touchPrompts",true);
            // Hidden capture switch (no UI): draws no control at all, for clean screenshots.
            promoClean=p.getBoolean("promoClean",false);
            invertY=p.getBoolean("touchInvertY",false);
            gyroEnabled=p.getBoolean("touchGyroEnabled",p.getInt("touchGyro",0)>0);
            gyroMode=Math.max(0,Math.min(2,p.getInt("touchGyroMode",0)));
            weaponGestureMode=Math.max(0,Math.min(2,p.getInt("touchWeaponGesture",WeaponGesture.RADIAL)));
            profileOverride=Math.max(0,Math.min(4,p.getInt("touchVehicleProfile",0)));
            gyroSensitivity=clamp(p.getFloat("touchGyroSensitivity",1),.1f,5);
            hintsSeen=p.getInt("touchHints",0);
            sprintByStick=p.getBoolean("sprintByStick",false);
            idleFadeEnabled=p.getBoolean("touchIdleFade",true);
            ammoCounterEnabled=activity().ammoCounter();
            aimTap=p.getBoolean("touchAimTap",true);
            if(!touchEnabled||!aimTap)keepAim(false,"setting");
            for(int i=0;i<TouchLayout.COUNT;++i) {
                float x=p.getFloat("touchX"+TouchLayout.NAMES[i],Float.NaN),y=p.getFloat("touchY"+TouchLayout.NAMES[i],Float.NaN);
                if(x>=0&&x<=1&&y>=0&&y<=1){customX[i]=x;customY[i]=y;}
            }
        }
        // Seed the new script-backed controls from the previous Android gyro preference on upgrades.
        if(!GameActivity.nativeGyroOptions(liveGyroOptions))
            GameActivity.nativeSetGyroOptions(gyroEnabled,gyroMode,gyroSensitivity);
        GameActivity.nativeTouchOptions(touchEnabled,touchPrompts);
        String state="[touch] on-screen controls "+(touchEnabled?"on":"off")+", sensitivity "+sensitivity+", view "+getWidth()+"x"+getHeight()+
            " density "+dp+", safe "+safe.toShortString()+(leftHanded?", left-handed":"");
        if(!state.equals(loggedState)) { loggedState=state;SessionLog.note(state,null); }
        input.configure(60*scale*dp,cameraCounts(sensitivity)/dp,
            p==null?1:clamp(p.getFloat("touchAltSensitivity",1),.1f,3),invertY);
        input.density(dp);
        input.acceleration(p==null||p.getBoolean("touchAcceleration",true));
        input.sprintByStick(sprintByStick);
        idleFadeEnabled=p==null||p.getBoolean("touchIdleFade",true);
        uiInput.configure(ViewConfiguration.get(getContext()).getScaledTouchSlop(),24*dp*uiScale);
        int observed=GameActivity.nativeTouchVehicle();
        authoritative=observed>=0;
        profile=profileOverride>0?profileOverride:Math.max(0,observed);
        readDetails();
        setContentDescription(text("Touch controls. Drag on the right to look; tap screen center to use, hold it to hack.",
            "Сенсорное управление. Ведите пальцем справа для обзора; касание центра — действие, удержание — взлом."));
        layoutDirty=true;updateGyro();scheduleIdleFade(); invalidate();
    }
    void requestSettingsReload() { settingsPending=true;applyPendingSettings(); }
    private void applyPendingSettings() {
        // A native UI click can still await mouse-poll acknowledgement after Android UP.
        if(settingsPending&&(cursorContext&3)!=3&&menuId<0&&editId<0&&!input.hasContacts()&&!imeRequested)reloadSettings();
    }
    private static float clamp(float value,float minimum,float maximum) {
        return Math.max(minimum,Math.min(maximum,value));
    }
    void release() {
        hideKeyboard();releaseInput();
    }
    private void keepCrouch() { if(input.latched(TouchInput.DUCK))keptCrouch=levelUnloads; }
    private void releaseInput() {
        // A press still queued is dropped; one already sent is released by input.cancel() below.
        removeCallbacks(uiPress);removeCallbacks(uiRelease);uiPressSent=uiReleaseWanted=false;
        if(menuId>=0&&menuScrollCandidate>0&&!uiInput.active())GameActivity.nativeMenuScrollEvent(2,menuStartX/getWidth(),menuStartY/getHeight(),System.nanoTime());
        menuScrollCandidate=menuGesture=MENU_GESTURE_PENDING;
        removeCallbacks(uiPoll);removeCallbacks(hiddenHold);removeCallbacks(weaponHold);removeCallbacks(flashlightHold);removeCallbacks(ammoHold);removeCallbacks(centerHold);removeCallbacks(idleFadeStart);flashlightId=ammoId=centerId=-1;centerHeld=false;
        if(uiInput!=null)uiInput.cancel();
        if(input!=null) { aimDropped("input released");keepCrouch();input.cancel(); }
        menuId=editId=editControl=toolId=toolPressed=-1;
        cancelPause();aimLatch.cancel();
        weaponId=scoresId=swallowed=scrubId=-1;weaponPicker=false;weaponGesture.reset();weaponPickerTarget=weaponSwipeTarget=-1;
        for(int i=0;i<utility.length;++i)utility[i]=-1;
        pieOpen=false;pieId=-1;pieSelected=-1;
        sensorTime=0; gyroActive=false; stopGyro(); invalidate();
    }
    void hideKeyboard() {
        if(!imeRequested&&!imeWasVisible)return;
        ++imeSession;
        imeRequested=imeWasVisible=false;
        InputMethodManager manager=(InputMethodManager)getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if(manager!=null) {
            manager.restartInput(this);
            manager.hideSoftInputFromWindow(getWindowToken(),0);
        }
    }
    private boolean textUi(long context) {
        return authoritative&&(context&3)==3&&context==cursorContext&&context==GameActivity.nativeTouchContext();
    }
    private void showKeyboard() {
        syncContext();if(!textUi(cursorContext))return;
        if(imeRequested){hideKeyboard();return;}
        releaseInput();++imeSession;imeRequested=true;
        if(!requestFocus()){imeRequested=false;return;}
        final long context=cursorContext;
        final InputMethodManager manager=(InputMethodManager)getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if(manager==null){imeRequested=false;return;}
        manager.restartInput(this);
        post(new Runnable(){@Override public void run(){if(imeRequested&&textUi(context))manager.showSoftInput(GameControls.this,InputMethodManager.SHOW_IMPLICIT);}});
    }
    @Override public boolean onCheckIsTextEditor() { return imeRequested&&authoritative&&(cursorContext&3)==3; }
    @Override public InputConnection onCreateInputConnection(EditorInfo info) {
        if(!onCheckIsTextEditor())return null;
        info.inputType=InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS;
        info.imeOptions=EditorInfo.IME_ACTION_DONE|EditorInfo.IME_FLAG_NO_EXTRACT_UI|
            EditorInfo.IME_FLAG_NO_FULLSCREEN|EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING;
        info.initialSelStart=info.initialSelEnd=0;
        final long context=cursorContext;
        final long session=++imeSession;
        final TouchText text=new TouchText(new TouchText.Sink(){
            @Override public boolean commit(String value){return GameActivity.nativeText(value,context);}
            @Override public boolean delete(int before){return GameActivity.nativeDelete(before,context);}
        });
        return new BaseInputConnection(this,false) {
            private boolean ready(){if(imeRequested&&session==imeSession&&textUi(context))return true;if(session==imeSession)hideKeyboard();return false;}
            @Override public boolean commitText(CharSequence value,int position){return ready()&&position==1&&text.commit(value);}
            @Override public boolean setComposingText(CharSequence value,int position){return ready()&&position==1&&text.compose(value);}
            @Override public boolean finishComposingText(){return ready()&&text.finish();}
            @Override public boolean deleteSurroundingText(int before,int after){return ready()&&text.delete(before,after);}
            @Override public boolean deleteSurroundingTextInCodePoints(int before,int after){return ready()&&text.deleteCodePoints(before,after);}
            @Override public CharSequence getTextBeforeCursor(int length,int flags){return ready()?text.before(length):"";}
            @Override public CharSequence getTextAfterCursor(int length,int flags){return "";}
            @Override public CharSequence getSelectedText(int flags){return null;}
            @Override public int getCursorCapsMode(int modes){return 0;}
            @Override public boolean performEditorAction(int action) {
                if(!ready())return false;
                boolean result=text.finish();hideKeyboard();return result;
            }
            @Override public boolean sendKeyEvent(KeyEvent event) {
                if(!ready())return false;
                int code=event.getKeyCode();
                if(code==KeyEvent.KEYCODE_DEL)return event.getAction()!=KeyEvent.ACTION_DOWN||text.backspace();
                if(code==KeyEvent.KEYCODE_ENTER||code==KeyEvent.KEYCODE_BACK) {
                    if(event.getAction()==KeyEvent.ACTION_DOWN)return performEditorAction(EditorInfo.IME_ACTION_DONE);
                    return true;
                }
                int unicode=event.getUnicodeChar();
                return event.getAction()==KeyEvent.ACTION_DOWN&&unicode>0&&text.commit(new String(Character.toChars(unicode)));
            }
        };
    }
    @Override public boolean onKeyPreIme(int code,KeyEvent event) {
        if(code==KeyEvent.KEYCODE_BACK&&imeRequested) {
            if(event.getAction()==KeyEvent.ACTION_UP)hideKeyboard();
            return true;
        }
        return super.onKeyPreIme(code,event);
    }
    void editLayout() {
        release(); editing=true;layoutPending=false;layoutDirty=true;resetDeadline=0;
        invalidate();
        announceForAccessibility(text("Drag a control. Tap Done to save.","Перетащите кнопки. Нажмите «Готово» для сохранения."));
    }
    void requestLayoutEditor() { layoutPending=true;syncContext(); }
    boolean isPlaying(){return playing;}
    boolean canOfferInputPrompt() { return !editing&&!pieOpen&&!imeRequested&&menuId<0&&!input.hasContacts()&&(cursorContext&3)!=1; }
    boolean handleBack() {
        if(imeRequested) { hideKeyboard();return true; }
        if(editing) { finishEditing();return true; }
        if(pieOpen) { closePie();return true; }
        return false;
    }
    private void finishEditing() {
        release(); editing=false;layoutDirty=true;
        PortPreferences p=preferences();
        if(p!=null) {
            for(int i=0;i<TouchLayout.COUNT;++i) {
                boolean custom=!Float.isNaN(customX[i]);
                p.put("touchX"+TouchLayout.NAMES[i],custom?Float.toString(customX[i]):"");
                p.put("touchY"+TouchLayout.NAMES[i],custom?Float.toString(customY[i]):"");
            }
            activity().savePortSettings(null);
        }
        updateGyro(); invalidate();
    }
    private void resetLayout() {
        long now=SystemClock.uptimeMillis();
        if(now>resetDeadline) {
            resetDeadline=now+RESET_CONFIRM_MS;postInvalidateDelayed(RESET_CONFIRM_MS);
            announceForAccessibility(text("Tap Reset again to confirm.","Нажмите «Сброс» ещё раз для подтверждения."));
            invalidate(); return;
        }
        for(int i=0;i<TouchLayout.COUNT;++i)customX[i]=customY[i]=Float.NaN;
        resetDeadline=0;layoutDirty=true; invalidate();
    }
    @Override public WindowInsets onApplyWindowInsets(WindowInsets insets) {
        releaseInput();
        boolean shown;
        if(android.os.Build.VERSION.SDK_INT>=30) {
            android.graphics.Insets bars=insets.getInsets(WindowInsets.Type.systemBars());
            safe.set(bars.left,bars.top,bars.right,bars.bottom);
            shown=insets.isVisible(WindowInsets.Type.ime());
        } else {      // Android 10: the bottom inset contains the keyboard, the stable one does not
            safe.set(insets.getSystemWindowInsetLeft(),insets.getSystemWindowInsetTop(),insets.getSystemWindowInsetRight(),insets.getStableInsetBottom());
            shown=insets.getSystemWindowInsetBottom()>insets.getStableInsetBottom();
        }
        if(shown)imeWasVisible=true;
        else if(imeWasVisible)hideKeyboard();
        if(android.os.Build.VERSION.SDK_INT>=28 && insets.getDisplayCutout()!=null) {
            safe.left=Math.max(safe.left,insets.getDisplayCutout().getSafeInsetLeft());
            safe.top=Math.max(safe.top,insets.getDisplayCutout().getSafeInsetTop());
            safe.right=Math.max(safe.right,insets.getDisplayCutout().getSafeInsetRight());
            safe.bottom=Math.max(safe.bottom,insets.getDisplayCutout().getSafeInsetBottom());
        }
        layoutDirty=true;scheduleIdleFade();invalidate(); return insets;
    }
    @Override protected void onSizeChanged(int width,int height,int oldWidth,int oldHeight) {
        release(); layoutDirty=true; scheduleIdleFade(); super.onSizeChanged(width,height,oldWidth,oldHeight);
    }
    @Override public void onWindowFocusChanged(boolean value) {
        super.onWindowFocusChanged(value); focused=value;
        if(!value) release(); else { updateGyro();scheduleIdleFade(); }
    }
    @Override protected void onDetachedFromWindow() {
        removeCallbacks(contextPoll);removeCallbacks(uiPoll);removeCallbacks(hintCheck);release();super.onDetachedFromWindow();
    }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow();post(contextPoll); }
    private void syncContext() {
        long context=GameActivity.nativeTouchContext();
        int observed=GameActivity.nativeTouchVehicle();
        authoritative=observed>=0;
        int nextProfile=profileOverride>0?profileOverride:Math.max(0,observed);
        if(profile!=nextProfile){profile=nextProfile;layoutDirty=true;invalidate();}
        readDetails();
        if(context!=cursorContext) {
            cursorContext=context;
            release();playing=(context&3)==2;
            if(useOffered){useOffered=false;invalidate();}
            if(editing&&!playing){editing=false;requestSettingsReload();}
            layoutDirty=true;updateGyro();scheduleIdleFade();invalidate();
            removeCallbacks(hintCheck);
            if(playing&&!editing)postDelayed(hintCheck,1500);
        }
        // The toggled crouch survives the pause menu and a lost focus, but not another level or a loaded save.
        // A refused send comes back here through the sink: it only keeps the crouch for the next poll.
        if(keptCrouch>=0&&!restoringCrouch&&playing&&focused&&!editing) {
            boolean same=keptCrouch==levelUnloads;keptCrouch=-1;
            restoringCrouch=true;
            if(same&&!input.latched(TouchInput.DUCK)){input.toggle(TouchInput.DUCK);invalidate();}
            restoringCrouch=false;
        }
        if(GameActivity.nativeTouchPickupHint())flashlightHintPending=true;
        if(flashlightHintPending&&playing&&!editing&&!pieOpen)offerFlashlightPickupHint();
        if(layoutPending&&(context&3)==2)editLayout();
    }

    private void offerFlashlightPickupHint() {
        flashlightHintPending=false;
        if((hintsSeen&HINT_FLASHLIGHT)!=0)return;
        boolean pad=activity().lastInputGamepad();
        String key=pad?"Y":"F";
        hintText=text("Tap the temperature gauge to toggle the flashlight · "+key+" toggles it",
            "Коснитесь счётчика температуры, чтобы включить фонарь · клавиша "+key+" переключает его");
        flashlightHint=true;
        hintUntil=SystemClock.uptimeMillis()+HINT_MS;
        markHint(HINT_FLASHLIGHT);postInvalidateDelayed(HINT_MS+50);invalidate();
    }
    /** Weapon bar and vehicle details, which change without a new input context. */
    private void readDetails() {
        long nextAmmo=GameActivity.nativeTouchAmmo();
        if(ammoCounterState!=nextAmmo) {
            boolean wasVisible=AmmoCounter.decode(ammoCounterState)!=null;
            ammoCounterState=nextAmmo;
            if(wasVisible!=(AmmoCounter.decode(nextAmmo)!=null))layoutDirty=true;
            invalidate();
        }
        long details=GameActivity.nativeTouchDetails();
        if(((weaponSlots^(int)details)&(HUD_MAP|HANDS_MASK))!=0){layoutDirty=true;invalidate();}
        weaponSlots=(int)details;
        long selection=GameActivity.nativeTouchWeapons();
        int unloads=(int)(selection>>>20)&255;
        if(unloads!=levelUnloads) {
            // The mode change follows the unload by up to 0.8 s: without this the release that comes with it keeps the crouch for the new level.
            levelUnloads=unloads;keptCrouch=-1;
            if(useOffered){useOffered=false;invalidate();}
            if(input.latched(TouchInput.DUCK)){input.toggle(TouchInput.DUCK);invalidate();}
            keepAim(false,"level");
        }
        // A held button keeps the icon it was pressed with: the game also keeps the action until it is let go.
        boolean offered=(selection&1L<<28)!=0;
        if(offered!=useOffered&&(input.held()&TouchInput.ALT)==0){useOffered=offered;invalidate();}
        int owned=(int)selection&1023,current=(int)(selection>>>16)&15,inHand=(int)(selection>>>10)&63;
        long types=GameActivity.nativeTouchWeaponTypes();
        if(owned!=weaponOwnedMask||current!=(weaponCurrentSlot<0?15:weaponCurrentSlot)||types!=weaponTypes||inHand!=weaponInHand) {
            weaponInHand=inHand;weaponOwnedMask=owned;weaponCurrentSlot=current==15?-1:current;weaponTypes=types;
            if(weaponPicker)weaponPickerTarget=-1;
            invalidate();
        }
        scriptCamera=(selection&1L<<30)!=0;usableInView=(selection&1L<<31)!=0;
        // A real right button or trigger takes the aim over: it stays while that is held.
        if((selection&1L<<32)!=0)keepAim(false,"physical button");
        if(input.latched(TouchInput.ALT)&&aimLatch.ended(SystemClock.uptimeMillis(),(selection&1L<<29)!=0,(selection&1L<<33)!=0,offered||usableInView,scriptCamera,
            weaponInHand,weaponCurrentSlot))keepAim(false,"game: aims="+((selection>>>29)&1)+" usable="+(offered||usableInView)+" script="+scriptCamera);
        int flags=(int)(details>>>32);
        if(flags!=vehicleFlags){vehicleFlags=flags;layoutDirty=true;updateGyro();invalidate();}
    }
    private boolean aimAvailable() { return aimTap&&playing&&touchEnabled&&!editing&&!useOffered&&!usableInView&&!scriptCamera; }
    private void aimDropped(String why) { if(input.latched(TouchInput.ALT))android.util.Log.i("Cryostasis","[aim-tap] off ("+why+")"); }
    private void keepAim(boolean on,String why) {
        if(input.latched(TouchInput.ALT)==on)return;
        android.util.Log.i("Cryostasis","[aim-tap] "+(on?"on":"off")+" ("+why+") weapon="+weaponInHand+" slot="+weaponCurrentSlot);
        if(on)aimLatch.started(SystemClock.uptimeMillis(),weaponInHand,weaponCurrentSlot);
        input.latch(TouchInput.ALT,on);updateGyro();invalidate();
    }
    private int[] ownedWeaponSlots() { return WeaponGesture.ownedSlots(weaponOwnedMask); }
    private int weaponType(int slot) { return WeaponNames.typeForSlot(weaponTypes,slot); }
    /** Type in hand, also for a weapon outside the ten slots of the picker; 63 for none. */
    private int currentWeaponType() { return weaponInHand; }
    private boolean russianText() { PortPreferences p=preferences();return p==null||"RUS".equals(p.getString("language","RUS")); }
    private String weaponName(int slot) { return WeaponNames.name(weaponType(slot),russianText()); }
    private String weaponKey(int slot) { return weaponKeys[slot]; }
    private int currentWeaponIndex(int[] slots) {
        for(int i=0;i<slots.length;++i)if(slots[i]==weaponCurrentSlot)return i;
        return -1;
    }
    private int weaponAtStep(int[] slots,int start,int step) {
        if(slots.length==0)return -1;
        /* Nothing of the list in hand: the first step right is the first weapon, left the last. */
        if(start<0){start=0;if(step>0)--step;}
        return slots[(start+step%slots.length+slots.length)%slots.length];
    }
    private boolean deploys() { return !editing&&profile!=0&&(vehicleFlags&VEHICLE_DEPLOY)!=0; }
    private float width() { return Math.max(1,getWidth()-safe.left-safe.right); }
    private float height() { return Math.max(1,getHeight()-safe.top-safe.bottom); }

    /** BioShock actions: obsolete UT3 controls keep their saved ids but stay hidden. */
    private int action(int control) {
        switch(control) {
        case TouchLayout.FIRE:return TouchInput.FIRE;
        case TouchLayout.ALT:return TouchInput.ALT;
        case TouchLayout.JUMP:return TouchInput.JUMP;
        case TouchLayout.DUCK:return TouchInput.DUCK;
        case TouchLayout.USE:return TouchInput.USE;
        case TouchLayout.WEAPON:return WEAPON;
        case TouchLayout.MORE:return MORE;
        case TouchLayout.PAUSE:return TouchInput.PAUSE;
        case TouchLayout.SETTINGS:return SETTINGS;
        case TouchLayout.KEYBOARD:return KEYBOARD;
        case TouchLayout.MODE:return RADIAL;
        case TouchLayout.AIM:return TouchInput.BEST;
        case TouchLayout.RESCUE:return TouchInput.RESCUE;
        case TouchLayout.HARVEST:return TouchInput.HEAL;
        case TouchLayout.REROLL:return TouchInput.RELOAD;
        case TouchLayout.HACK:return TouchInput.HACK;
        default:return 0;
        }
    }
    private boolean visible(int control) {
        return baseVisible(control)&&handsAllow(control);
    }
    /**
     * Only what the hands can do: no Fire with empty hands, no weapon/plasmid
     * switch without both, no reload/EVE for the Wrench alone. Without the
     * game's answer every button stays.
     */
    private boolean handsAllow(int control) {
        int hands=weaponSlots;
        if(!editing) {
            /* Cryostasis has no plasmids. Aim/Use is the right mouse button,
             * sprint is the on-screen Use button, flashlight is F, reload is R. */
            if(control==TouchLayout.HACK||control==TouchLayout.RESCUE||control==TouchLayout.AIM)return false;
            if(control==TouchLayout.USE)return showUse;
            // One reload on screen: the weapon button reloads on tap (R key and gamepad unchanged).
            if(control==TouchLayout.REROLL)return false;
            if(control==TouchLayout.ALT)return true;
        }
        if(editing||(hands&HANDS_VALID)==0)return true;
        boolean holding=(hands&HANDS_HOLDING)!=0,plasmid=(hands&HANDS_PLASMID)!=0;
        if(control==TouchLayout.FIRE)return holding;
        if(control==TouchLayout.ALT)return (hands&HANDS_WEAPON)!=0&&plasmid;
        if(control==TouchLayout.WEAPON)return holding&&(plasmid||(hands&HANDS_MELEE)==0);
        return true;
    }
    private boolean baseVisible(int control) {
        long context=cursorContext&3;
        if(promoClean&&!editing)return false;
        // Keep stable legacy ids in saved layouts, but expose no duplicate More button.
        if(control==TouchLayout.KEYBOARD||control==TouchLayout.MORE||control==TouchLayout.HARVEST)return false;
        if(editing)return control!=TouchLayout.PAUSE&&control!=TouchLayout.SETTINGS&&action(control)!=0;
        if(control==TouchLayout.SETTINGS)return false;
        if(context!=2||!playing||!touchEnabled)return false;
        return action(control)!=0;
    }
    private int icon(int control) {
        switch(control) {
        case TouchLayout.FIRE:case TouchLayout.FIRE2:return TouchIcons.FIRE;
        case TouchLayout.ALT:
            if(useOffered&&!editing)return TouchIcons.USE;
            return WeaponNames.supportsBlock(currentWeaponType())?TouchIcons.SHIELD:TouchIcons.ALT;
        case TouchLayout.JUMP:return TouchIcons.JUMP;
        case TouchLayout.DUCK:return TouchIcons.DUCK;
        case TouchLayout.USE:return TouchIcons.RUN;
        case TouchLayout.RESCUE:return TouchIcons.USE;
        case TouchLayout.AIM:return TouchIcons.ALT;
        case TouchLayout.MODE:return TouchIcons.MENU;
        case TouchLayout.HACK:return TouchIcons.HACK;
        case TouchLayout.REROLL:return TouchIcons.RESET;
        case TouchLayout.WEAPON:return TouchIcons.RESET;
        case TouchLayout.BOARD:return TouchIcons.BOARD;
        case TouchLayout.MORE:return TouchIcons.MORE;
        case TouchLayout.PAUSE:return TouchIcons.PAUSE;
        case TouchLayout.SCORES:return TouchIcons.SCORES;
        case TouchLayout.SETTINGS:return TouchIcons.SETTINGS;
        case TouchLayout.KEYBOARD:return TouchIcons.KEYBOARD;
        default:return playing?TouchIcons.MENU:TouchIcons.PLAY;
        }
    }
    private String label(int control) {
        switch(control) {
        case TouchLayout.FIRE:return text("Fire","Огонь");
        case TouchLayout.FIRE2:return text("Fire, left thumb","Огонь левой рукой");
        case TouchLayout.ALT:
            if(useOffered&&!editing)return text("Use","Использовать");
            return WeaponNames.supportsBlock(currentWeaponType())?text("Block","Блок"):text("Aim","Прицел");
        case TouchLayout.JUMP:return text("Jump","Прыжок");
        case TouchLayout.DUCK:return text("Crouch","Присесть");
        case TouchLayout.USE:return text("Sprint","Бег");
        case TouchLayout.AIM:return text("Aim","Прицел");
        case TouchLayout.RESCUE:return text("Rescue","Спасти");
        case TouchLayout.HACK:return text("Hack","Взлом");
        case TouchLayout.REROLL:return text("Reload","Перезарядка");
        case TouchLayout.WEAPON:return text("Change weapon","Сменить оружие");
        case TouchLayout.BOARD:return text("Ammo up (Q)","Патроны вверх (Q)");
        case TouchLayout.MORE:return text("More","Ещё");
        case TouchLayout.PAUSE:return text("Pause","Пауза");
        case TouchLayout.SCORES:return text("Quick save","Быстрое сохранение");
        case TouchLayout.SETTINGS:return text("Additional settings","Дополнительно");
        case TouchLayout.MODE:return text("Actions","Действия");
        case TouchLayout.KEYBOARD:return text("Keyboard","Клавиатура");
        default:return playing?text("Menu","Меню"):text("Play","Игра");
        }
    }
    private String accessibilityLabel(int control) {
        switch(control) {
        case TouchLayout.WEAPON:
            if(weaponGestureMode==WeaponGesture.OFF)return text("Tap to reload","Касание — перезарядка");
            if(weaponGestureMode==WeaponGesture.SWIPE)return text("Tap to reload; swipe to preview and switch","Касание — перезарядка; смахните для выбора оружия");
            return text("Tap to reload; hold and drag to choose an owned weapon","Касание — перезарядка; удерживайте и ведите для выбора своего оружия");
        case TouchLayout.SCORES:return text("Quick save (F5)","Быстрое сохранение (F5)");
        case TouchLayout.PAUSE:return text("Pause; hold to set up the buttons","Пауза; удерживайте для настройки кнопок");
        case TouchLayout.MORE:case TouchLayout.MODE:return text("Actions","Действия");
        default:return label(control);
        }
    }

    private void buildLayout() {
        layoutDirty=false;occupied.clear();reserved.clear();
        layoutScale=TouchLayout.fitScale(scale,height()/dp);
        boolean gameplay=editing||playing;
        // The original HUD covers the whole surface; insets only bound the controls.
        if(gameplay) {
            float[] ammoBounds=!ammoCounterEnabled||AmmoCounter.decode(ammoCounterState)==null?null:
                AmmoCounter.bounds(getWidth(),getHeight(),safe.left,safe.top,safe.right,dp);
            TouchLayout.reserveHud(0,0,getWidth(),getHeight(),uiScale,hudClearStage(),ammoBounds,reserved);
        }
        float left=safe.left,top=safe.top,right=getWidth()-safe.right,bottom=getHeight()-safe.bottom;
        // The combat cluster keeps its shape: one shared shift clears the HUD,
        // unless the player placed one of its members by hand.
        float shiftX=0,shiftY=0;
        if(gameplay) {
            boolean custom=false;ArrayList<float[]> squares=new ArrayList<>();
            for(int control:TouchLayout.CLUSTER) {
                custom|=!Float.isNaN(customX[control]);
                if(!baseVisible(control))continue;
                float size=TouchLayout.size(control,dp,layoutScale);
                float[] at=TouchLayout.anchor(control,left,top,right,bottom,dp,layoutScale,leftHanded);
                squares.add(new float[]{at[0]-size*.5f,at[1]-size*.5f,at[0]+size*.5f,at[1]+size*.5f});
            }
            float[] shift=custom?null:TouchLayout.clusterShift(squares,left,top,right,bottom,gameplay?reserved:null,8*dp,4*dp,leftHanded);
            if(shift!=null){shiftX=shift[0];shiftY=shift[1];}
        }
        // Pause keeps the screen's top-left corner, past the cutout inset and the HUD reservation.
        shown[TouchLayout.PAUSE]=visible(TouchLayout.PAUSE);
        if(shown[TouchLayout.PAUSE]) {
            float[] r=TouchLayout.pauseCorner(dp);
            occupied.add(r);
            controlX[TouchLayout.PAUSE]=(r[0]+r[2])*.5f;controlY[TouchLayout.PAUSE]=(r[1]+r[3])*.5f;
            controlR[TouchLayout.PAUSE]=(r[2]-r[0])*.5f;
        }
        for(int pass=0;pass<2;++pass)for(int control:TouchLayout.ORDER) {
            if(control==TouchLayout.PAUSE)continue;
            boolean custom=gameplay&&!Float.isNaN(customX[control]);
            if(custom!=(pass==0))continue;
            shown[control]=visible(control);
            if(!shown[control])continue;
            float size=TouchLayout.size(control,dp,layoutScale);
            float[] at=TouchLayout.anchor(control,left,top,right,bottom,dp,layoutScale,leftHanded);
            if(custom) {
                float nx=leftHanded&&TouchLayout.mirrored(control)?1-customX[control]:customX[control];
                at[0]=left+nx*width();at[1]=top+customY[control]*height();
            } else if(TouchLayout.clustered(control)) { at[0]+=shiftX;at[1]+=shiftY; }
            // A player's own placement is kept as dropped; defaults avoid it and the HUD.
            float[] r;
            if(custom)r=TouchLayout.place(at[0],at[1],size,left,top,right,bottom,4*dp,0,null,null);
            else if(TouchLayout.clustered(control)&&TouchLayout.circleFits(at[0],at[1],size,occupied,gameplay?reserved:null,8*dp))
                r=new float[]{at[0]-size*.5f,at[1]-size*.5f,at[0]+size*.5f,at[1]+size*.5f};
            else r=TouchLayout.place(at[0],at[1],size,left,top,right,bottom,4*dp,8*dp,occupied,
                gameplay?reserved:null);
            if(r==null){shown[control]=false;continue;}
            occupied.add(r);
            controlX[control]=(r[0]+r[2])*.5f;controlY[control]=(r[1]+r[3])*.5f;controlR[control]=size*.5f;
        }
        if(editing)buildTools();
    }
    private void buildTools() {
        paint.setTextSize(14*dp);
        String[] names={text("Done","Готово"),text("Reset","Сброс")};
        float gap=10*dp,h=40*dp,total=-gap;float[] widths=new float[2];
        for(int i=0;i<2;++i){widths[i]=Math.max(96*dp,paint.measureText(names[i])+40*dp);total+=widths[i]+gap;}
        float x=safe.left+(width()-total)*.5f,y=safe.top+10*dp;
        for(int i=0;i<2;++i){tools[i]=new float[]{x,y,x+widths[i],y+h};x+=widths[i]+gap;}
    }
    private int hit(float x,float y) {
        if(layoutDirty)buildLayout();
        int best=-1;float bestDistance=Float.POSITIVE_INFINITY;
        for(int c=0;c<TouchLayout.COUNT;++c) {
            if(!shown[c])continue;
            // A small slop helps fingertips; the nearest centre wins between neighbours.
            float distance=(float)Math.hypot(x-controlX[c],y-controlY[c]);
            if(distance<=controlR[c]+4*dp&&distance-controlR[c]<bestDistance){best=c;bestDistance=distance-controlR[c];}
        }
        return best;
    }
    private boolean inside(int control,float x,float y) {
        return control>=0&&shown[control]&&Math.hypot(x-controlX[control],y-controlY[control])<=controlR[control]+12*dp;
    }
    private boolean movementZone(float x,float y) {
        float nx=(x-safe.left)/width(),ny=(y-safe.top)/height();
        return (leftHanded?nx>.6f:nx<.4f)&&ny>.35f;
    }
    private void pauseDown(int id) {
        if(!pauseGesture.down(id))return;
        pauseId=id;postDelayed(pauseHold,PauseGesture.HOLD_MS);
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);invalidate();
    }
    private void pauseMove(int id,float x,float y) {
        boolean inside=inside(TouchLayout.PAUSE,x,y);
        pauseGesture.move(id,inside);
        if(!inside)cancelPause();
    }
    private void pauseUp(int id,float x,float y) {
        removeCallbacks(pauseHold);
        boolean inside=inside(TouchLayout.PAUSE,x,y);
        int result=pauseGesture.up(id,inside);pauseId=-1;
        if(result==PauseGesture.PAUSE)activate(TouchLayout.PAUSE);
        invalidate();
    }
    private void cancelPause() {
        removeCallbacks(pauseHold);pauseGesture.cancel();pauseId=-1;
    }
    /** With the buttons hidden a held finger offers to bring them back: the way without a pad, a keyboard or a mouse. */
    private static final long HIDDEN_HOLD_MS=700;
    private float hiddenX,hiddenY;
    private boolean hiddenHint;
    private final Runnable hiddenHold=new Runnable() {
        @Override public void run() {
            if(!playing||touchEnabled||editing)return;
            haptic(HapticFeedbackConstants.LONG_PRESS);activity().offerButtonsBack();
        }
    };
    private void hiddenTouch(MotionEvent event) {
        int action=event.getActionMasked();
        if(action==MotionEvent.ACTION_DOWN) {
            hiddenX=event.getX();hiddenY=event.getY();
            removeCallbacks(hiddenHold);postDelayed(hiddenHold,HIDDEN_HOLD_MS);
            hintText=text("Hold a finger on the screen to bring the buttons back","Удерживайте палец на экране, чтобы вернуть кнопки");
            hiddenHint=true;hintUntil=SystemClock.uptimeMillis()+HINT_MS;postInvalidateDelayed(HINT_MS+50);invalidate();
        } else if(action!=MotionEvent.ACTION_MOVE||Math.hypot(event.getX()-hiddenX,event.getY()-hiddenY)>24*dp)removeCallbacks(hiddenHold);
    }
    private void haptic(int type) { performHapticFeedback(type); }
    private void noteOverlayTouch() {
        idleFade.touched(SystemClock.uptimeMillis());
        scheduleIdleFade();
    }
    private void scheduleIdleFade() {
        removeCallbacks(idleFadeStart);
        if(idleFadeEnabled&&playing&&!editing)postDelayed(idleFadeStart,Math.max(0,idleFade.deadline()-SystemClock.uptimeMillis()));
    }
    private boolean overlayContactDown() {
        if(input.hasContacts()||flashlightId>=0||ammoId>=0||centerId>=0||weaponId>=0||scrubId>=0||
            scoresId>=0||menuId>=0||pieId>=0||swallowed>=0||editId>=0||toolId>=0)return true;
        for(int id:utility)if(id>=0)return true;
        return false;
    }

    private boolean flashlightGaugeHit(float x,float y) {
        if(getWidth()<=0||getHeight()<=0||!(dp>0))return false;
        return GaugeZone.hit(x/dp,y/dp,getWidth()/dp,getHeight()/dp,GaugeZone.centerYPercent());
    }
    private void promoteGaugeContact(float x,float y,long time) {
        if(flashlightId<0||!playing||editing||cursorContext!=GameActivity.nativeTouchContext())return;
        removeCallbacks(flashlightHold);
        int id=flashlightId;flashlightId=-1;
        int role=movementZone(flashlightStartX,flashlightStartY)?TouchInput.MOVEMENT:TouchInput.LOOK;
        if(input.down(id,flashlightStartX,flashlightStartY,0,role,flashlightDownTime)) {
            input.move(id,x,y,time);haptic(HapticFeedbackConstants.LONG_PRESS);
        } else swallowed=id;
        invalidate();
    }

    @Override protected void onDraw(Canvas canvas) {
        if(layoutDirty)buildLayout();
        long drawTime=SystemClock.uptimeMillis();
        float fade=idleFade.alpha(drawTime,playing&&!editing&&!pieOpen&&!overlayContactDown()&&
            (hintText==null||drawTime>=hintUntil),idleFadeEnabled);
        if(idleFadeEnabled&&idleFade.animating(drawTime))postOnAnimation(new Runnable(){@Override public void run(){invalidate();}});
        Typeface previousFont=paint.getTypeface();
        if(editing) {
            loadEditorStyle();
            if(editorFont!=null)paint.setTypeface(editorFont);
            canvas.drawColor(0x8C0B0D10);
            paint.setStyle(Paint.Style.FILL);
        }
        // Sprint remains a distinct outer threshold; the anchored stick never floats to the finger.
        drawSprintZone(canvas,fade);
        for(int c=0;c<TouchLayout.COUNT;++c)if(shown[c])drawControl(canvas,c,fade);
        if(editing) {
            for(int c=0;c<TouchLayout.COUNT;++c)if(shown[c])drawEditorCaption(canvas,c);
            drawTools(canvas);
        }
        if(weaponPicker)drawWeaponPicker(canvas);
        else if(weaponId>=0&&weaponGestureMode==WeaponGesture.SWIPE&&weaponSwipeTarget>=0)drawWeaponPreview(canvas);
        if(pieOpen)drawPie(canvas);
        else drawHint(canvas);
        drawAmmoCounter(canvas);
        paint.setTypeface(previousFont);
    }
    private void drawAmmoCounter(Canvas canvas) {
        if(!ammoCounterEnabled||!playing||editing)return;
        AmmoCounter.State state=AmmoCounter.decode(ammoCounterState);
        if(state==null)return;
        float[] r=AmmoCounter.bounds(getWidth(),getHeight(),safe.left,safe.top,safe.right,dp);
        if(r==null)return;
        String value=state.text();
        float textSize=18*dp;
        paint.setTypeface(Typeface.DEFAULT_BOLD);paint.setTextSize(textSize);paint.setTextAlign(Paint.Align.CENTER);
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xD91A1D20);
        canvas.drawRoundRect(r[0],r[1],r[2],r[3],10*dp,10*dp,paint);
        paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.5f*dp);paint.setColor(0xD8FFAE42);
        canvas.drawRoundRect(r[0],r[1],r[2],r[3],10*dp,10*dp,paint);
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xFFFFFFFF);
        Paint.FontMetrics fm=paint.getFontMetrics();
        canvas.drawText(value,(r[0]+r[2])*.5f,(r[1]+r[3])*.5f-(fm.ascent+fm.descent)*.5f,paint);
        paint.setTextAlign(Paint.Align.LEFT);
    }
    private void drawSprintZone(Canvas canvas,float fade) {
        if(!sprintByStick||!input.moving())return;
        float x=input.anchorX(),y=input.anchorY(),radius=60*scale*dp;
        boolean active=input.sprinting();
        TouchSprintRenderer.draw(canvas,x,y,radius,dp,fade,active);
    }
    private boolean pressed(int control) {
        if(control==TouchLayout.PAUSE)return pauseGesture.pressed();
        int a=action(control);
        if(a>0&&(input.held()&a)!=0)return true;
        for(int c:utility)if(c==control)return true;
        if(a==WEAPON)return weaponId>=0||(scrubId>=0&&scrubButton);
        if(a==RADIAL&&pieOpen&&pieSource==control)return true;
        return editing&&control==editControl;
    }
    private void drawControl(Canvas canvas,int c,float fade) {
        float x=controlX[c],y=controlY[c],r=controlR[c];
        if(!editing&&c>=TouchLayout.RESCUE)drawText(canvas,label(c),x,y+r+10*dp,11*dp,110*dp,0xFFFFFFFF);
        boolean active=pressed(c);
        float fadeProgress=(fade-TouchIdleFade.MIN_ALPHA)/(1-TouchIdleFade.MIN_ALPHA);
        float level=active||editing?Math.max(.82f,opacity):TouchIdleFade.MIN_ALPHA+(opacity-TouchIdleFade.MIN_ALPHA)*fadeProgress;
        paint.setStyle(Paint.Style.FILL);
        if(active) {
            paint.setColor(0x55000000|(ACCENT&0xFFFFFF));
            canvas.drawCircle(x,y,r+3*dp,paint);
        }
        paint.setColor(((int)(255*level)<<24)|TouchIcons.BUTTON_RGB);canvas.drawCircle(x,y,r,paint);
        paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth((active?2.4f:1.2f)*dp);
        paint.setColor(active?ACCENT:((int)(110*level)<<24)|0xFFFFFF);
        canvas.drawCircle(x,y,r-paint.getStrokeWidth()*.5f,paint);
        int ink=active?ACCENT:((int)(255*Math.min(1,level+.25f*fadeProgress))<<24)|0xFFFFFF;
        TouchIcons.draw(canvas,paint,icon(c),x,y,Math.min(34*dp,r*1.05f),ink);
        if(c==TouchLayout.ALT&&!editing&&input.latched(TouchInput.ALT)) {
            // Kept on without a finger: a second ring and a dot, which a pressed button does not have.
            paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(2.4f*dp);paint.setColor(ACCENT);canvas.drawCircle(x,y,r+5*dp,paint);
            paint.setStyle(Paint.Style.FILL);canvas.drawCircle(x+r*.7f,y-r*.7f,4.5f*dp,paint);
        }
        if(c==TouchLayout.SCORES&&input.latched(TouchInput.SCORES)) {
            paint.setStyle(Paint.Style.FILL);paint.setColor(ACCENT);canvas.drawCircle(x+r*.7f,y-r*.7f,3.5f*dp,paint);
        }
    }
    private void drawEditorCaption(Canvas canvas,int c) {
        float r=controlR[c];
        drawEditorLabel(canvas,label(c),controlX[c],controlY[c]+r+11*dp,11*dp,Math.max(2*r+24*dp,80*dp),0xFFFFFFFF);
    }
    /** Pause clearance for the HUD's top-left group, in its 1280x720 stage units. */
    float hudClearStage() { return TouchLayout.hudClear(dp,getHeight()); }
    private void drawText(Canvas canvas,String value,float x,float y,float size,float maxWidth,int color) {
        if(value==null||value.isEmpty()||!(maxWidth>0))return;
        paint.setStyle(Paint.Style.FILL);paint.setColor(color);paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(size);
        float measured=paint.measureText(value);
        if(measured>maxWidth)paint.setTextSize(size*maxWidth/measured);
        Paint.FontMetrics metrics=paint.getFontMetrics();
        canvas.drawText(value,x,y-(metrics.ascent+metrics.descent)*.5f,paint);
    }
    private void drawWeaponCenter(Canvas canvas,String value,float x,float y,float radius,int color) {
        float preferred=Math.max(9*dp,10*dp*radialScale());
        if(!WeaponLabelLayout.fitCircle(value,weaponLabelWidths,radius-1.5f*dp,preferred,2*dp,1*dp,weaponLabelFit))return;
        paint.setStyle(Paint.Style.FILL);paint.setColor(color);paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(weaponLabelFit.size);
        if(weaponLabelFit.lines==1)drawWeaponLine(canvas,weaponLabelFit.first,x,y);
        else {
            float step=weaponLabelFit.size*1.15f*.5f;
            drawWeaponLine(canvas,weaponLabelFit.first,x,y-step);
            drawWeaponLine(canvas,weaponLabelFit.second,x,y+step);
        }
    }
    private void drawWeaponLabel(Canvas canvas,String value,float x,float y,float maxWidth,float maxHeight,float size,int color) {
        WeaponLabelLayout.fitBox(value,weaponLabelWidths,maxWidth,maxHeight,size*Math.max(1,layoutScale),9*dp,weaponLabelFit);
        if(!weaponLabelFit.fits)return;
        paint.setStyle(Paint.Style.FILL);paint.setColor(color);paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(weaponLabelFit.size);
        if(weaponLabelFit.lines==1)drawWeaponLine(canvas,weaponLabelFit.first,x,y);
        else {
            float step=weaponLabelFit.size*1.15f*.5f;
            drawWeaponLine(canvas,weaponLabelFit.first,x,y-step);
            drawWeaponLine(canvas,weaponLabelFit.second,x,y+step);
        }
    }
    private void drawWeaponLine(Canvas canvas,String value,float x,float y) {
        canvas.drawText(value,x,y-(paint.ascent()+paint.descent())*.5f,paint);
    }
    private void drawWeaponBlock(Canvas canvas,WeaponLabelLayout.Fit fit,String key,float x,float y,float keySize,int color) {
        if(!fit.fits)return;
        float nameHeight=fit.lines*1.15f*fit.size,gap=fit.lines==0?0:keySize*.35f,keyHeight=keySize*1.15f;
        float total=nameHeight+gap+keyHeight,nameY=y-total*.5f+nameHeight*.5f;
        paint.setStyle(Paint.Style.FILL);paint.setColor(color);paint.setTextAlign(Paint.Align.CENTER);paint.setTextSize(fit.size);
        if(fit.lines==0) { paint.setTextSize(keySize);drawWeaponLine(canvas,key,x,y);return; }
        if(fit.lines==1)drawWeaponLine(canvas,fit.first,x,nameY);
        else {
            float step=fit.size*1.15f*.5f;
            drawWeaponLine(canvas,fit.first,x,nameY-step);
            drawWeaponLine(canvas,fit.second,x,nameY+step);
        }
        paint.setTextSize(keySize);
        drawWeaponLine(canvas,key,x,y+total*.5f-keyHeight*.5f);
    }
    private void drawEditorLabel(Canvas canvas,String value,float x,float y,float size,float maxWidth,int color) {
        if(value==null||value.isEmpty())return;
        // Original font5's ё/Ё outlines are malformed; retain semantic/accessibility strings.
        if(editorFont!=null)value=value.replace('ё','е').replace('Ё','Е');
        float left=safe.left+4*dp,right=getWidth()-safe.right-4*dp;
        float top=safe.top+4*dp,bottom=getHeight()-safe.bottom-4*dp;
        maxWidth=Math.min(maxWidth,right-left);
        if(!(maxWidth>0)||!(bottom>top))return;
        paint.setStyle(Paint.Style.FILL);paint.setColor(color);paint.setTextAlign(Paint.Align.LEFT);
        paint.setTextSize(size);
        float measured=paint.measureText(value);
        if(measured>maxWidth)paint.setTextSize(size*maxWidth/measured);
        paint.getTextBounds(value,0,value.length(),editorTextBounds);
        float fit=Math.min(1,Math.min(maxWidth/(editorTextBounds.width()+2f),(bottom-top)/(editorTextBounds.height()+2f)));
        if(fit<1){paint.setTextSize(paint.getTextSize()*fit);paint.getTextBounds(value,0,value.length(),editorTextBounds);}
        measured=paint.measureText(value);
        Paint.FontMetrics metrics=paint.getFontMetrics();
        float baseline=y-(metrics.ascent+metrics.descent)*.5f;
        x=clamp(x,left+measured*.5f-editorTextBounds.left,right+measured*.5f-editorTextBounds.right);
        baseline=clamp(baseline,top-editorTextBounds.top,bottom-editorTextBounds.bottom);
        paint.setTextAlign(Paint.Align.CENTER);
        canvas.drawText(value,x,baseline,paint);
    }
    private void drawPill(Canvas canvas,float[] r,String value,boolean active) {
        paint.setStyle(Paint.Style.FILL);
        float h=r[3]-r[1];
        if(editorButtons[0]!=null) {
            int state=toolPressed>=0&&r==tools[toolPressed]?2:active?1:0;
            paint.setColor(0xFFFFFFFF);
            canvas.drawBitmap(editorButtons[state],null,new RectF(r[0],r[1],r[2],r[3]),paint);
        } else {
            paint.setColor(active?ACCENT:0xE6101317);
            canvas.drawRoundRect(r[0],r[1],r[2],r[3],h*.5f,h*.5f,paint);
        }
        drawText(canvas,value,(r[0]+r[2])*.5f,(r[1]+r[3])*.5f,Math.min(14*dp,h*.42f),r[2]-r[0]-16*dp,0xFFF9D59F);
    }
    private void loadEditorStyle() {
        if(editorStyleLoaded)return;
        editorStyleLoaded=true;
        String[] names={"native-editor-button-up.png","native-editor-button-over.png","native-editor-button-down.png"};
        try {
            for(int i=0;i<names.length;++i)try(InputStream stream=getContext().getAssets().open(names[i])) {
                editorButtons[i]=BitmapFactory.decodeStream(stream);
                if(editorButtons[i]==null)throw new IOException("Invalid native editor skin: "+names[i]);
            }
            editorFont=Typeface.createFromAsset(getContext().getAssets(),"native-editor-font.ttf");
        } catch(IOException|RuntimeException error) {
            java.util.Arrays.fill(editorButtons,null);
            android.util.Log.w("BioShock","Native editor assets unavailable",error);
        }
    }
    private void drawTools(Canvas canvas) {
        if(tools[0]==null)return;
        boolean armed=SystemClock.uptimeMillis()<resetDeadline;
        drawPill(canvas,tools[TOOL_DONE],text("Done","Готово"),toolPressed==TOOL_DONE);
        drawPill(canvas,tools[TOOL_RESET],armed?text("Reset?","Сбросить?"):text("Reset","Сброс"),armed||toolPressed==TOOL_RESET);
        drawText(canvas,text("Drag controls to move them. Reset twice restores the original layout",
                "Перетаскивайте кнопки. Сброс дважды возвращает исходную раскладку"),
            getWidth()*.5f,tools[0][3]+20*dp,13*dp,width()-32*dp,0xFFFFFFFF);
    }
    private void drawHint(Canvas canvas) {
        if(hintText==null)return;
        if(SystemClock.uptimeMillis()>=hintUntil){hintText=null;flashlightHint=hiddenHint=false;return;}
        if(!playing||editing||(!flashlightHint&&!hiddenHint&&(!touchEnabled||!touchPrompts)))return;
        paint.setTextSize(14*dp);
        float widthLimit=width()*.72f,measured=Math.min(paint.measureText(hintText),widthLimit);
        // Between the original centre messages (about a quarter down) and the crosshair.
        float cy=getHeight()*.37f,cx=getWidth()*.5f;
        float[] r={cx-measured*.5f-18*dp,cy-18*dp,cx+measured*.5f+18*dp,cy+18*dp};
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xD0101317);
        canvas.drawRoundRect(r[0],r[1],r[2],r[3],18*dp,18*dp,paint);
        drawText(canvas,hintText,cx,cy,14*dp,widthLimit,0xFFFFFFFF);
    }

    /** Mouse buttons, look and the wheel. Touch, hover, scroll and capture all arrive here. */
    boolean physicalMouse(MotionEvent event) {
        if (!PhysicalMouse.isMouse(event)) return false;
        activity().noteNonGamepadInput();
        boolean pointerUi = !playing || (cursorContext & 3) == 3;
        int action = event.getActionMasked();
        if (pointerUi) {
            if (hasPointerCapture()) releasePointerCapture();
            if (action != MotionEvent.ACTION_SCROLL && action != MotionEvent.ACTION_HOVER_EXIT
                && action != MotionEvent.ACTION_CANCEL && getWidth() > 0 && getHeight() > 0
                && !event.isFromSource(InputDevice.SOURCE_MOUSE_RELATIVE))
                GameActivity.nativePointer(event.getX() / getWidth(), event.getY() / getHeight(), false, false);
        } else if (!hasPointerCapture() && hasWindowFocus()) {
            requestFocus();
            requestPointerCapture();
        }
        PhysicalMouse.send(event, pointerUi);
        return true;
    }
    /** The game draws its own pointer in its menus: Android's arrow over it would be a second one. */
    @Override public android.view.PointerIcon onResolvePointerIcon(MotionEvent event,int pointerIndex) {
        if (!editing && PhysicalMouse.isMouse(event))
            return android.view.PointerIcon.getSystemIcon(getContext(),android.view.PointerIcon.TYPE_NULL);
        return super.onResolvePointerIcon(event,pointerIndex);
    }
    @Override public boolean onCapturedPointerEvent(MotionEvent event) {
        return physicalMouse(event) || super.onCapturedPointerEvent(event);
    }

    // ---------------------------------------------------------------- touch
    @Override public boolean onTouchEvent(MotionEvent event) {
        if (physicalMouse(event)) return true;
        noteOverlayTouch();
        syncContext();
        int action=event.getActionMasked(),index=event.getActionIndex();
        if(action==MotionEvent.ACTION_CANCEL) { releaseInput();scheduleIdleFade();return true; }
        if(playing&&!touchEnabled&&!editing) { hiddenTouch(event);return true; }
        if(editing)return editTouch(event);
        int id=event.getPointerId(index);float x=event.getX(index),y=event.getY(index);long time=event.getEventTime();
        // Look samples reach the game at the panel's touch rate, not batched once per vsync.
        if(action==MotionEvent.ACTION_DOWN&&playing)requestUnbufferedDispatch(event);
        if(action==MotionEvent.ACTION_DOWN||action==MotionEvent.ACTION_POINTER_DOWN) {
            activity().noteNonGamepadInput();
            pointerDown(id,x,y,time);invalidate();
        } else if(action==MotionEvent.ACTION_MOVE) {
            visualState(visualBefore);
            for(int sample=0;sample<=event.getHistorySize();++sample)for(int p=0;p<event.getPointerCount();++p) {
                boolean history=sample<event.getHistorySize();
                pointerMove(event.getPointerId(p),history?event.getHistoricalX(p,sample):event.getX(p),
                    history?event.getHistoricalY(p,sample):event.getY(p),history?event.getHistoricalEventTime(sample):time);
            }
            // A camera drag redraws nothing: this layer composes over the game every frame it changes.
            visualState(visualAfter);
            if(!java.util.Arrays.equals(visualBefore,visualAfter))invalidate();
        } else if(action==MotionEvent.ACTION_UP||action==MotionEvent.ACTION_POINTER_UP) {
            pointerUp(id,x,y,time);invalidate();
        }
        return true;
    }
    /** The original weapon bar's settled rectangle and card pitch, while it is shown on foot. */
    private float[] weaponBar() {
        if(!playing||editing||(weaponSlots&BAR_SHOWN)==0)return null;
        return TouchLayout.weaponBar(0,0,getWidth(),getHeight(),uiScale,Integer.bitCount(weaponSlots&1023));
    }
    private boolean weaponBarHit(float x,float y) {
        float[] bar=weaponBar();
        // Down to the screen edge: a thumb on the bottom row still reaches the cards.
        return bar!=null&&x>=bar[0]-8*dp&&x<=bar[2]+8*dp&&y>=bar[1]-8*dp;
    }
    private final int[] visualBefore=new int[5],visualAfter=new int[5];
    /** What a move can change on screen: held actions, stick knob, pie selection, picker. */
    private void visualState(int[] out) {
        boolean moving=input.moving();
        out[0]=input.held();
        out[1]=moving?Math.round(input.moveX()*24):Integer.MIN_VALUE;
        out[2]=moving?Math.round(input.moveY()*24):0;
        out[3]=pieOpen?pieSelected:-3;
        out[4]=weaponPicker?1:0;
    }
    private void pointerDown(int id,float x,float y,long time) {
        if(pieOpen&&pieDown(id,x,y,time))return;
        int control=hit(x,y);
        if(control>=0) {
            int a=action(control);
            if(a==RADIAL) { openPie(id,x,y,control);return; }
            if(a==TouchInput.PAUSE) { pauseDown(id);return; }
            if(a==WEAPON) { weaponDown(id,x,y,time);return; }
            if(a==TouchInput.SCORES) { scoresDown(id,x,y,time);return; }
            if(a<0||a==TouchInput.PAUSE) {
                // Utilities act on release over the button, so a brushing thumb can slide off.
                for(int i=0;i<utility.length;++i)if(utility[i]<0){utility[i]=control;utilityIds[i]=id;break;}
                haptic(HapticFeedbackConstants.VIRTUAL_KEY);
                return;
            }
            // The left Fire only shoots: the right thumb keeps the camera.
            if(a==TouchInput.DUCK&&playing) {
                input.toggle(TouchInput.DUCK);
                haptic(HapticFeedbackConstants.VIRTUAL_KEY);
                if(profile==0)offer(HINT_CROUCH,"Tap Crouch to toggle crouching","Коснитесь кнопки приседания, чтобы встать или присесть");
                invalidate();return;
            }
            if(a==TouchInput.JUMP&&input.latched(TouchInput.DUCK))input.toggle(TouchInput.DUCK);
            if(playing&&input.down(id,x,y,a,control==TouchLayout.FIRE2?TouchInput.PASSIVE:TouchInput.BUTTON,time)) {
                // The finger took the aim over, so lifting it ends the aim.
                if(a==TouchInput.ALT&&aimLatch.press(id,x,y,time,input.latched(TouchInput.ALT),aimAvailable(),
                    weaponInHand,weaponCurrentSlot))keepAim(false,"finger");
                haptic(HapticFeedbackConstants.VIRTUAL_KEY);updateGyro();
            }
            return;
        }
        if(!playing) { uiDown(id,x,y);return; }
        if(flashlightId<0&&!pieOpen&&flashlightGaugeHit(x,y)) {
            flashlightId=id;flashlightStartX=flashlightX=x;flashlightStartY=flashlightY=y;flashlightDownTime=time;
            postDelayed(flashlightHold,FLASHLIGHT_STICK_MS);
            haptic(HapticFeedbackConstants.VIRTUAL_KEY);return;
        }
        if(ammoId<0&&ammoHit(x,y)) {
            ammoId=id;ammoX=x;ammoY=y;ammoTime=time;
            postDelayed(ammoHold,AMMO_HOLD_MS);
            haptic(HapticFeedbackConstants.VIRTUAL_KEY);return;
        }
        if(scrubId<0&&weaponBarHit(x,y)&&input.down(id,x,y,0,TouchInput.PASSIVE,time)) {
            if(!scrubStart(id,x,false))input.up(id,x,y,time);
            return;
        }
        if(centerId<0&&Math.abs(x-getWidth()*.5f)<=56*dp&&Math.abs(y-getHeight()*.5f)<=56*dp&&
            (vehicleFlags&(CONTEXT_USE|CONTEXT_HACK))!=0&&(vehicleFlags&(CONTEXT_RESCUE|CONTEXT_HARVEST))==0) {
            centerId=id;centerX=x;centerY=y;centerTime=time;centerContext=cursorContext;centerHeld=false;
            postDelayed(centerHold,CENTER_HOLD_MS);
        }
        input.down(id,x,y,0,movementZone(x,y)?TouchInput.MOVEMENT:TouchInput.LOOK,time);
        updateGyro();
    }
    private int utilitySlot(int id) {
        for(int i=0;i<utility.length;++i)if(utility[i]>=0&&utilityIds[i]==id)return i;
        return -1;
    }
    private void pointerMove(int id,float x,float y,long time) {
        if(id==swallowed)return;
        if(pieOpen&&id==pieId) { pieMove(x,y);return; }
        if(id==scrubId) { scrubMove(x);return; }
        if(id==weaponId) { weaponMove(x,y);return; }
        if(id==ammoId) {
            if(Math.hypot(x-ammoX,y-ammoY)>ViewConfiguration.get(getContext()).getScaledTouchSlop()*1.5f) {
                removeCallbacks(ammoHold);ammoId=-1;
                input.down(id,ammoX,ammoY,0,TouchInput.MOVEMENT,ammoTime);
                input.move(id,x,y,time);
            }
            return;
        }
        if(id==flashlightId) {
            flashlightX=x;flashlightY=y;
            if(GaugeGesture.move(flashlightStartX,flashlightStartY,x,y,flashlightDownTime,time,
                ViewConfiguration.get(getContext()).getScaledTouchSlop())==GaugeGesture.PROMOTE)
                promoteGaugeContact(x,y,time);
            return;
        }
        if(id==pauseId) { pauseMove(id,x,y);return; }
        if(utilitySlot(id)>=0||id==scoresId)return;
        if(id==menuId) {
            menuLastX=x;menuLastY=y;
            if(uiInput.active())uiInput.move(x,y);
            else if(!authoritative||(cursorContext&3)!=3) {
                float dx=x-menuStartX,dy=y-menuStartY;
                if(menuScrollCandidate>0&&menuGesture==0&&!uiPressSent) {
                    int decision=GameActivity.nativeMenuScrollGesture(menuScrollCandidate,dx,dy,
                        ViewConfiguration.get(getContext()).getScaledTouchSlop());
                    if(decision==1) {
                        menuGesture=MENU_GESTURE_SCROLL;
                        removeCallbacks(uiPress);removeCallbacks(uiRelease);uiReleaseWanted=false;
                        GameActivity.nativeMenuScrollEvent(1,x/getWidth(),y/getHeight(),System.nanoTime());
                    } else if(decision==MENU_GESTURE_PRESS) {
                        menuGesture=MENU_GESTURE_PRESS;
                        removeCallbacks(uiPress);removeCallbacks(uiRelease);uiReleaseWanted=false;
                        GameActivity.nativeMenuScrollEvent(2,menuStartX/getWidth(),menuStartY/getHeight(),System.nanoTime());
                        GameActivity.nativePointer(menuStartX/getWidth(),menuStartY/getHeight(),false,true);
                        uiPressSent=true;uiPressTime=SystemClock.uptimeMillis();
                        if(!GameActivity.nativeTouch(0,0,0,0,TouchInput.FIRE,cursorContext))syncContext();
                    } else if(decision==MENU_GESTURE_SUPPRESS) {
                        menuGesture=MENU_GESTURE_SUPPRESS;
                        removeCallbacks(uiPress);removeCallbacks(uiRelease);uiReleaseWanted=false;
                        GameActivity.nativeMenuScrollEvent(2,menuStartX/getWidth(),menuStartY/getHeight(),System.nanoTime());
                    }
                } else if(menuGesture==MENU_GESTURE_SCROLL) {
                    GameActivity.nativeMenuScrollEvent(1,x/getWidth(),y/getHeight(),System.nanoTime());
                }
                GameActivity.nativePointer(x/getWidth(),y/getHeight(),false,true);
            }
            return;
        }
        if(id==centerId&&Math.hypot(x-centerX,y-centerY)>ViewConfiguration.get(getContext()).getScaledTouchSlop()) {
            removeCallbacks(centerHold);centerId=-1;
        }
        aimLatch.move(id,x,y,24*dp);
        if(playing)input.move(id,x,y,time);
    }
    private void pointerUp(int id,float x,float y,long time) {
        if(id==centerId) {
            removeCallbacks(centerHold);centerId=-1;
            if(!centerHeld&&playing&&touchEnabled&&!editing&&time-centerTime<CENTER_HOLD_MS&&centerContext==cursorContext&&
                centerContext==GameActivity.nativeTouchContext()&&
                (vehicleFlags&CONTEXT_USE)!=0&&(vehicleFlags&(CONTEXT_RESCUE|CONTEXT_HARVEST))==0&&Math.hypot(x-centerX,y-centerY)<=ViewConfiguration.get(getContext()).getScaledTouchSlop()) {
                input.pulse(TouchInput.USE);haptic(HapticFeedbackConstants.VIRTUAL_KEY);
            }
        }
        if(id==swallowed) { swallowed=-1;return; }
        if(pieOpen&&id==pieId) { pieUp(x,y);return; }
        if(id==scrubId) { scrubUp(x,y,time);return; }
        if(id==weaponId) { weaponUp(x,y,time);return; }
        if(id==ammoId){removeCallbacks(ammoHold);ammoId=-1;return;}
        if(id==scoresId) { scoresUp(x,y,time);return; }
        if(id==pauseId) { pauseUp(id,x,y);return; }
        if(id==flashlightId) {
            removeCallbacks(flashlightHold);
            int gaugeId=flashlightId;flashlightId=-1;
            int gesture=GaugeGesture.up(flashlightStartX,flashlightStartY,x,y,flashlightDownTime,time,
                ViewConfiguration.get(getContext()).getScaledTouchSlop());
            if(gesture==GaugeGesture.PROMOTE) {
                flashlightId=gaugeId;flashlightX=x;flashlightY=y;promoteGaugeContact(x,y,time);
                if(input.owns(gaugeId))input.up(gaugeId,x,y,time);
            } else {
                input.pulse(TouchInput.HEAL);haptic(HapticFeedbackConstants.VIRTUAL_KEY);
            }
            invalidate();return;
        }
        int slot=utilitySlot(id);
        if(slot>=0) {
            int control=utility[slot];utility[slot]=-1;
            if(inside(control,x,y))activate(control);
            return;
        }
        if(id==menuId) {
            if(uiInput.active())uiInput.end(x,y);
            else if(!authoritative||(cursorContext&3)!=3) {
                if(menuScrollCandidate>0)
                    GameActivity.nativeMenuScrollEvent(2,x/getWidth(),y/getHeight(),System.nanoTime());
                if(menuScrollCandidate>0&&menuGesture==0&&!uiPressSent) {
                    removeCallbacks(uiPress);
                    postDelayed(uiPress,UI_HOVER_MS);
                }
                if(menuGesture==MENU_GESTURE_SCROLL||menuGesture==MENU_GESTURE_SUPPRESS) {
                    removeCallbacks(uiPress);removeCallbacks(uiRelease);uiPressSent=uiReleaseWanted=false;
                } else {
                    uiPointerUp(x,y);
                }
            }
            menuId=-1;menuScrollCandidate=0;menuGesture=MENU_GESTURE_PENDING;performClick();
            return;
        }
        // Kept before the finger lets go: the game sees one uninterrupted press.
        if(aimLatch.release(id,time,aimAvailable(),weaponInHand,weaponCurrentSlot)&&input.owns(id))keepAim(true,"tap");
        if(playing){input.up(id,x,y,time);updateGyro();}
    }
    /* Cryostasis' menus hit-test the cursor of the previous UI tick and see a click only while the button is
       down at a poll: a tap that warps the cursor and presses within one frame (a quick finger, adb tap)
       selected nothing, a 300 ms press worked. The cursor moves on touch-down, the press follows UI_HOVER_MS
       later and lasts at least UI_HOLD_MS. */
    private static final long UI_HOVER_MS=60,UI_HOLD_MS=250;
    private boolean uiPressSent,uiReleaseWanted;
    private long uiPressTime;
    private float uiUpX,uiUpY;
    private final Runnable uiPress=new Runnable(){@Override public void run(){
        if(menuId>=0&&menuScrollCandidate>0) {
            float slop=ViewConfiguration.get(getContext()).getScaledTouchSlop();
            if(!GameActivity.nativeMenuScrollLongPress(menuScrollCandidate,menuLastX-menuStartX,menuLastY-menuStartY,
                slop,SystemClock.uptimeMillis()-menuDownTime,UI_HOLD_MS))return;
            menuGesture=MENU_GESTURE_PRESS;
        }
        if(menuId>=0)GameActivity.nativePointer(menuStartX/getWidth(),menuStartY/getHeight(),false,true);
        uiPressSent=true;uiPressTime=SystemClock.uptimeMillis();
        if(!GameActivity.nativeTouch(0,0,0,0,TouchInput.FIRE,cursorContext))syncContext();
        if(uiReleaseWanted){removeCallbacks(uiRelease);postDelayed(uiRelease,UI_HOLD_MS);}
    }};
    private final Runnable uiRelease=new Runnable(){@Override public void run(){
        uiReleaseWanted=false;
        GameActivity.nativePointer(uiUpX,uiUpY,false,true);
        if(!GameActivity.nativeTouch(0,0,0,0,0,cursorContext))syncContext();
    }};
    private void uiPointerUp(float x,float y) {
        uiUpX=x/getWidth();uiUpY=y/getHeight();
        GameActivity.nativePointer(uiUpX,uiUpY,false,true);
        if(!uiPressSent){uiReleaseWanted=true;return;}           // uiPress posts the release
        long held=SystemClock.uptimeMillis()-uiPressTime;
        if(held>=UI_HOLD_MS)uiRelease.run();
        else{uiReleaseWanted=true;removeCallbacks(uiRelease);postDelayed(uiRelease,UI_HOLD_MS-held);}
    }
    private void uiDown(int id,float x,float y) {
        if(menuId>=0)return;
        hideKeyboard();
        if(authoritative&&(cursorContext&3)==3) {
            if(uiInput.begin(x,y)) {
                menuId=id;
                if(uiInput.polling()){removeCallbacks(uiPoll);postOnAnimation(uiPoll);}
            } else syncContext();
        } else if(GameActivity.nativePointer(x/getWidth(),y/getHeight(),false,true)) {
            removeCallbacks(uiPress);removeCallbacks(uiRelease);
            uiPressSent=uiReleaseWanted=false;menuId=id;menuStartX=menuLastX=x;menuStartY=menuLastY=y;
            menuDownTime=SystemClock.uptimeMillis();menuGesture=0;
            menuScrollCandidate=GameActivity.nativeMenuScrollRegion(x/getWidth(),y/getHeight());
            if(menuScrollCandidate>0) {
                GameActivity.nativeMenuScrollEvent(0,x/getWidth(),y/getHeight(),System.nanoTime());
                postDelayed(uiPress,UI_HOLD_MS);
            } else {
                postDelayed(uiPress,UI_HOVER_MS);
            }
        } else syncContext();
    }
    private void activate(int control) {
        switch(action(control)) {
        case KEYBOARD:showKeyboard();break;
        case SETTINGS:release();if(settingsAction!=null)settingsAction.run();break;
        case TouchInput.PAUSE:
            // BioShock opens PauseGameAlias on Escape's own release, not on a second release.
            release();input.pulse(TouchInput.PAUSE);
            updateGyro();break;
        default:break;
        }
        invalidate();
    }

    // ------------------------------------------------- weapon button gestures
    private void weaponDown(int id,float x,float y,long time) {
        if(weaponId>=0||!weaponGesture.down(id,x,y,time,weaponGestureMode)||
            !input.down(id,x,y,0,TouchInput.PASSIVE,time)) { weaponGesture.cancel(id);return; }
        weaponId=id;weaponPicker=false;weaponSwipeTarget=weaponPickerTarget=-1;
        weaponStartX=weaponX=weaponLastX=x;weaponStartY=weaponY=weaponLastY=y;
        if(weaponGestureMode==WeaponGesture.RADIAL)
            postDelayed(weaponHold,Math.max(0,time+WeaponGesture.HOLD_MS-SystemClock.uptimeMillis()));
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
    }
    private float radialScale() { return Math.max(layoutScale,uiScale); }
    private float pickerRadius() {
        if(weaponPicker&&weaponPickerRadius>0)return weaponPickerRadius;
        int count=Math.max(2,Integer.bitCount(weaponOwnedMask&0x3FF));
        float cap=Math.max(1,Math.min(width(),height())*.5f-dp);
        float floor=Math.min(112*dp*radialScale(),cap);
        sizingPieCaptions=false;
        float radius=captionRadius(count,.28f,7*dp,floor,cap);
        weaponCaptionSize=captionSize(count,.28f,radius,7*dp);
        weaponPickerRadius=radius;
        return radius;
    }
    private float captionRadius(int count,float innerRatio,float keySize,float floor,float cap) {
        return WeaponLabelLayout.smallestOuterRadius(weaponCaptionSource,weaponLabelWidths,count,innerRatio,0,
            keySize,3*dp,dp,9,floor,cap,weaponLabelFit);
    }
    private float captionSize(int count,float innerRatio,float radius,float keySize) {
        int preferred=Math.max(9,(int)Math.floor(13*radialScale()+.001f));
        float common=WeaponLabelLayout.largestCommonSize(weaponCaptionSource,weaponLabelWidths,count,radius*innerRatio,radius,
            0,keySize,3*dp,dp,preferred,9,weaponLabelFit);
        return common>0?common:WeaponLabelLayout.largestCommonSize(weaponCaptionSource,weaponLabelWidths,count,
            radius*innerRatio,radius,0,keySize,3*dp,dp,8,7,weaponLabelFit);
    }
    private boolean fitEmergencyCaption(String name,String key,float inner,float outer,int count,int index,
                                        WeaponLabelLayout.Fit out) {
        for(float dpSize=7;dpSize>=6;dpSize-=.5f)
            if(WeaponLabelLayout.fitSector(name,key,weaponLabelWidths,dpSize*dp,6*dp,inner,outer,count,index,0,3*dp,out))return true;
        return WeaponLabelLayout.fitSlot(key,weaponLabelWidths,6*dp,inner,outer,count,index,0,3*dp,out);
    }
    private void startPicker() {
        if(!weaponGesture.holdMatured(weaponId,SystemClock.uptimeMillis()))return;
        float radius=pickerRadius();
        weaponX=clamp(weaponStartX,safe.left+radius,Math.max(safe.left+radius,getWidth()-safe.right-radius));
        weaponY=clamp(weaponStartY,safe.top+radius,Math.max(safe.top+radius,getHeight()-safe.bottom-radius));
        weaponPicker=true;weaponPickerTarget=weaponSector(weaponLastX,weaponLastY);
        haptic(HapticFeedbackConstants.LONG_PRESS);invalidate();
    }
    private int weaponSector(float x,float y) {
        float radius=pickerRadius();
        if(Math.hypot(x-weaponX,y-weaponY)<radius*.30f)return -1;
        return WeaponGesture.sector(x-weaponX,y-weaponY,weaponOwnedMask,18*dp);
    }
    private void weaponMove(float x,float y) {
        weaponLastX=x;weaponLastY=y;
        int oldSteps=weaponGesture.steps();
        int next=weaponGesture.move(weaponId,x,y,32*dp,1.4f);
        if(weaponPicker) {
            int target=weaponSector(x,y);
            if(target!=weaponPickerTarget){weaponPickerTarget=target;if(target>=0)weaponTick();invalidate();}
            return;
        }
        if(next!=oldSteps) {
            int[] slots=ownedWeaponSlots();
            weaponSwipeTarget=weaponAtStep(slots,currentWeaponIndex(slots),next);
            weaponTick();invalidate();
        }
    }
    private void weaponUp(float x,float y,long time) {
        removeCallbacks(weaponHold);
        weaponMove(x,y);
        int id=weaponId;
        int result=weaponGesture.up(id,x,y,time,ViewConfiguration.get(getContext()).getScaledTouchSlop());
        weaponId=-1;
        if(result==WeaponGesture.CHOOSE&&weaponPickerTarget>=0)selectWeapon(weaponPickerTarget);
        else if(result==WeaponGesture.SWIPED&&weaponSwipeTarget>=0)selectWeapon(weaponSwipeTarget);
        else if(result==WeaponGesture.TAP)input.pulse(TouchInput.RELOAD);
        weaponPicker=false;weaponPickerTarget=weaponSwipeTarget=-1;
        input.up(id,x,y,time);invalidate();
    }
    private void selectWeapon(int slot) {
        if(slot!=weaponCurrentSlot)keepAim(false,"picker");      // the new weapon does not come up aiming
        GameActivity.nativeTouchWeaponSelect(slot,cursorContext);
    }
    /** Begin a swipe on the original bar at the selected weapon; false when the bar is not shown. */
    private boolean scrubStart(int id,float x,boolean fromButton) {
        int mask=weaponSlots,selected=(mask>>10)&15,start=-1;
        int[] slots=TouchLayout.weaponSlots(mask);
        for(int i=0;i<slots.length;++i)if(slots[i]==selected)start=i;
        if((mask&BAR_SHOWN)==0||slots.length<2||start<0)return false;
        float[] bar=weaponBar();
        scrubId=id;scrubSlots=slots;scrubStart=scrubIndex=start;scrubX=x;scrubButton=fromButton;
        scrubStep=clamp(bar!=null?bar[4]:48*dp,36*dp,64*dp);
        if(!fromButton)haptic(HapticFeedbackConstants.VIRTUAL_KEY);
        return true;
    }
    private void scrubMove(float x) {
        int next=TouchLayout.weaponIndex(scrubStart,x-scrubX,scrubStep,scrubSlots.length);
        if(scrubId<0||next==scrubIndex)return;
        scrubIndex=next;
        // The original bar enlarges the card and names it; nothing switches until release.
        if(!GameActivity.nativeTouchWeapon(1,scrubSlots[next],cursorContext)) { scrubId=-1;input.cancel();syncContext();return; }
        weaponTick();
    }
    private void scrubUp(float x,float y,long time) {
        scrubMove(x);
        int id=scrubId;scrubId=-1;
        if(id<0)return;
        boolean changed=scrubIndex!=scrubStart;
        if(changed)keepAim(false,"weapon swipe");
        GameActivity.nativeTouchWeapon(changed?2:3,scrubSlots[scrubIndex],cursorContext);
        if(changed)haptic(HapticFeedbackConstants.VIRTUAL_KEY);
        input.up(id,x,y,time);
        if(changed&&!scrubButton)markHint(HINT_WEAPON);
    }
    /** A short vibration for each weapon a swipe passes. */
    private void weaponTick() {
        try {
            if(android.os.Build.VERSION.SDK_INT>=29 && vibrator!=null && vibrator.hasVibrator()) {
                vibrator.vibrate(VibrationEffect.createPredefined(VibrationEffect.EFFECT_TICK));return;
            }
        } catch(RuntimeException ignored) { }
        haptic(HapticFeedbackConstants.CLOCK_TICK);
    }
    private void cancelWeapon() {
        removeCallbacks(weaponHold);
        if(weaponId>=0){input.up(weaponId,weaponLastX,weaponLastY);weaponGesture.cancel(weaponId);}
        weaponId=-1;weaponPicker=false;weaponPickerTarget=weaponSwipeTarget=-1;invalidate();
    }

    private boolean ammoHit(float x,float y) {
        if(!playing||editing||(weaponSlots&HANDS_HOLDING)==0||(weaponSlots&HANDS_MELEE)!=0)return false;
        float k=getHeight()/720f;
        return x>=8*k&&x<=210*uiScale*k&&y>=getHeight()-140*uiScale*k&&y<=getHeight()-12*k;
    }

    // ----------------------------------------------------------------- scores
    private void scoresDown(int id,float x,float y,long time) {
        if(scoresId>=0)return;
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
        if(input.latched(TouchInput.SCORES)) { input.toggle(TouchInput.SCORES);swallowed=id;return; }
        if(input.down(id,x,y,TouchInput.SCORES,TouchInput.PASSIVE,time)){scoresId=id;scoresTime=SystemClock.uptimeMillis();}
    }
    private void scoresUp(float x,float y,long time) {
        int id=scoresId;scoresId=-1;
        // A tap keeps the original scoreboard open: latch before the finger's hold ends.
        if(SystemClock.uptimeMillis()-scoresTime<SCORES_TAP_MS)input.toggle(TouchInput.SCORES);
        input.up(id,x,y,time);
    }

    // -------------------------------------------------------------------- pie
    private static int weaponAction(int slot) { return -100-slot; }
    private int[] pieItems() {
        int mask=weaponOwnedMask&1023;
        boolean qaEnabled=activity().qaEnabled();
        int count=Integer.bitCount(mask)+4+(qaEnabled?1:0);
        int[] items=new int[count];int at=0;
        for(int slot=0;slot<10;++slot)if((mask&(1<<slot))!=0)items[at++]=weaponAction(slot);
        items[at++]=TouchInput.HEAL;items[at++]=TouchInput.SCORES;
        items[at++]=TouchInput.MAP;items[at++]=SETTINGS;
        if(qaEnabled)items[at]=QA_MENU;
        return items;
    }
    private int pieIcon(int item) {
        if(isWeaponAction(item))return 0;
        switch(item) {
        case TouchInput.SCORES:return TouchIcons.SAVE;
        case TouchInput.MAP:return TouchIcons.LOAD;
        case TouchInput.HEAL:return TouchIcons.FLASHLIGHT;
        case SETTINGS:return TouchIcons.SETTINGS;
        case QA_MENU:return TouchIcons.MENU;
        default:return 0;
        }
    }
    private static boolean isWeaponAction(int item) {
        return item<=-100&&item>=-109;
    }
    /** Short caption inside a sector, or the full name in the pie's centre. */
    private String pieLabel(int item,boolean full) {
        if(isWeaponAction(item)) {
            int slot=-100-item;
            return full?weaponName(slot)+" ("+text("slot ","слот ")+weaponKey(slot)+")":weaponName(slot);
        }
        switch(item) {
        case TouchInput.SCORES:return full?text("Quick save (F5)","Быстрое сохранение (F5)"):text("Save","Сохр.");
        case TouchInput.MAP:return full?text("Quick load (F9)","Быстрая загрузка (F9)"):text("Load","Загр.");
        case TouchInput.HEAL:return full?text("Flashlight (F)","Фонарь (F)"):text("Light","Фонарь");
        case SETTINGS:return full?text("Overlay settings","Настройки управления"):text("Settings","Настр.");
        case QA_MENU:return full?text("QA cheats","QA-читы"):"QA";
        default:return "";
        }
    }
    private void openPie(int id,float x,float y,int source) {
        closePie();
        pieItems=pieItems();pieSource=source;
        pieOpen=true;pieId=id;pieSelected=-1;pieDragged=pieSticky=false;pieStartX=x;pieStartY=y;
        pieR=pieRadius(pieItems.length);
        pieX=clamp(x,safe.left+pieR,Math.max(safe.left+pieR,getWidth()-safe.right-pieR));
        pieY=clamp(y,safe.top+pieR,Math.max(safe.top+pieR,getHeight()-safe.bottom-pieR));
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
        // The first time, the pie's own title teaches the faster hold-and-slide gesture.
        pieHint=(hintsSeen&HINT_MORE)!=0?null:
            text("Tap an action or press-drag-release","Коснитесь действия или проведите и отпустите");
        if(pieHint!=null)markHint(HINT_MORE);
        invalidate();
    }
    /** Radius of the item icons: the middle of each sector's usable depth. */
    private float pieRing() { return pieR*.70f; }
    private float pieRadius(int count) {
        float cap=Math.max(1,Math.min(height(),width())*.5f-dp);
        float oldCap=Math.min(height(),width())*.45f;
        float floor=Math.min((count>5?128:118)*dp*radialScale(),oldCap);
        sizingPieCaptions=true;
        float radius=captionRadius(count,.36f,6*dp,floor,cap);
        pieWeaponCaptionSize=captionSize(count,.36f,radius,6*dp);
        return radius;
    }
    /** Tangential chord left after reserving room for the two-line caption and slot. */
    private float pieCaptionWidth(int count) {
        float radial=pieRing()-18*dp;
        return Math.max(0,(float)(2*radial*Math.sin(Math.PI/Math.max(2,count)))-4*dp);
    }
    private void closePie() {
        if(!pieOpen)return;
        pieOpen=false;pieId=-1;pieSelected=-1;pieSource=-1;invalidate();
    }
    /** True when the pie consumed this new contact. */
    private boolean pieDown(int id,float x,float y,long time) {
        if(pieId>=0)return false; // Another finger already drags it: other contacts keep playing.
        int hit=TouchLayout.pieHit(x,y,pieX,pieY,pieR*.36f,pieR,pieItems.length);
        if(hit==-1) {
            closePie();
            if(movementZone(x,y)&&input.down(id,x,y,0,TouchInput.MOVEMENT,time))return true;
            swallowed=id;return true;
        }
        pieId=id;pieSticky=true;pieSelected=hit>=0?hit:-1;invalidate();
        return true;
    }
    private void pieMove(float x,float y) {
        int next;
        if(pieSticky)next=TouchLayout.pieHit(x,y,pieX,pieY,pieR*.36f,pieR,pieItems.length);
        else {
            if(Math.hypot(x-pieStartX,y-pieStartY)>12*dp)pieDragged=true;
            // Marking-menu direction from the finger, wherever the clamped pie is drawn.
            next=pieDragged?TouchLayout.sector(x-pieStartX,y-pieStartY,pieItems.length,24*dp):-1;
        }
        if(next<0)next=-1;
        if(next!=pieSelected) {
            pieSelected=next;
            if(next>=0)haptic(HapticFeedbackConstants.CLOCK_TICK);
        }
    }
    private void pieUp(float x,float y) {
        pieMove(x,y);
        if(!pieSticky&&!pieDragged) {
            // A tap keeps the pie open for a second tap on an item.
            pieSticky=true;pieId=-1;pieSelected=-1;invalidate();return;
        }
        int selected=pieSelected;
        boolean center=pieSticky&&TouchLayout.pieHit(x,y,pieX,pieY,pieR*.36f,pieR,pieItems.length)==TouchLayout.CENTER;
        if(selected>=0||center||!pieSticky) {
            int item=selected>=0?pieItems[selected]:0;
            closePie();
            if(item!=0)pieSelect(item);
        } else { pieId=-1;pieSelected=-1; }
        invalidate();
    }
    private void pieSelect(int item) {
        haptic(HapticFeedbackConstants.VIRTUAL_KEY);
        if(item==SETTINGS){release();if(settingsAction!=null)settingsAction.run();return;}
        if(item==QA_MENU){activity().showQaMenu();return;}
        if(isWeaponAction(item)){GameActivity.nativeTouchWeaponSelect(-100-item,cursorContext);return;}
        input.pulse(item);
    }
    private void drawWeaponPreview(Canvas canvas) {
        float y=Math.max(safe.top+35*dp,weaponY-56*dp);
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xE8101317);
        canvas.drawRoundRect(weaponLastX-52*dp,y-25*dp,weaponLastX+52*dp,y+25*dp,15*dp,15*dp,paint);
        drawWeaponLabel(canvas,weaponName(weaponSwipeTarget),weaponLastX,y-7*dp,96*dp,22*dp,10*dp,ACCENT);
        drawText(canvas,weaponKey(weaponSwipeTarget),weaponLastX,y+15*dp,8*dp,48*dp,0xFFFFFFFF);
    }
    private void drawWeaponPicker(Canvas canvas) {
        int[] slots=ownedWeaponSlots();int n=slots.length;
        float r=pickerRadius(),inner=r*.28f,sweep=360f/Math.max(1,n);
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xE8101317);
        canvas.drawCircle(weaponX,weaponY,r,paint);
        if(weaponPickerTarget>=0) {
            for(int i=0;i<n;++i)if(slots[i]==weaponPickerTarget) {
                paint.setColor(0xF0000000|(ACCENT&0xFFFFFF));
                canvas.drawArc(weaponX-r,weaponY-r,weaponX+r,weaponY+r,-90-sweep*.5f+i*sweep,sweep,true,paint);break;
            }
        }
        paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.5f*dp);paint.setColor(0x70FFFFFF);
        for(int i=0;i<n;++i) {
            double a=Math.toRadians(-90-sweep*.5f+i*sweep);
            canvas.drawLine(weaponX+(float)Math.cos(a)*inner,weaponY+(float)Math.sin(a)*inner,
                weaponX+(float)Math.cos(a)*r,weaponY+(float)Math.sin(a)*r,paint);
        }
        canvas.drawCircle(weaponX,weaponY,r-.75f*dp,paint);
        for(int i=0;i<n;++i) {
            double a=TouchLayout.sectorAngle(i,n);
            float x=weaponX+(float)Math.sin(a)*r*.68f,y=weaponY-(float)Math.cos(a)*r*.68f;
            int slot=slots[i],color=slot==weaponCurrentSlot?ACCENT:0xFFFFFFFF;
            float keySize=7*dp;
            String name=weaponName(slot),key=weaponKey(slot);
            boolean fits=weaponCaptionSize>0&&WeaponLabelLayout.fitSector(name,key,weaponLabelWidths,weaponCaptionSize,keySize,
                r*.28f,r,n,i,0,3*dp,weaponLabelFit);
            if(!fits)fits=fitEmergencyCaption(name,key,r*.28f,r,n,i,weaponLabelFit);
            if(fits) {
                float lx=weaponX+(float)Math.sin(a)*weaponLabelFit.radius;
                float ly=weaponY-(float)Math.cos(a)*weaponLabelFit.radius;
                drawWeaponBlock(canvas,weaponLabelFit,key,lx,ly,weaponLabelFit.lines==0?6*dp:keySize,color);
            }
            if(slot==weaponCurrentSlot) {
                paint.setStyle(Paint.Style.FILL);paint.setColor(ACCENT);canvas.drawCircle(x,y-18*dp,3.5f*dp,paint);
            }
        }
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xF5181C22);canvas.drawCircle(weaponX,weaponY,inner,paint);
        String centre=n==0?text("No weapons","Нет оружия"):
            weaponPickerTarget<0?text("Choose","Выбрать"):weaponName(weaponPickerTarget);
        drawWeaponCenter(canvas,centre,weaponX,weaponY,inner,ACCENT);
    }
    private void drawPie(Canvas canvas) {
        int n=pieItems.length;
        if(n==0)return;
        float r=pieR,inner=r*.36f,sweep=360f/n;
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xE8101317);canvas.drawCircle(pieX,pieY,r,paint);
        if(pieSelected>=0) {
            paint.setColor(0xF0000000|(ACCENT&0xFFFFFF));
            canvas.drawArc(pieX-r,pieY-r,pieX+r,pieY+r,-90-sweep*.5f+pieSelected*sweep,sweep,true,paint);
        }
        paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.5f*dp);paint.setColor(0x40FFFFFF);
        for(int i=0;i<n;++i) {
            double a=Math.toRadians(-90-sweep*.5f+i*sweep);
            canvas.drawLine(pieX+(float)Math.cos(a)*inner,pieY+(float)Math.sin(a)*inner,
                pieX+(float)Math.cos(a)*r,pieY+(float)Math.sin(a)*r,paint);
        }
        canvas.drawCircle(pieX,pieY,r-.75f*dp,paint);
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xF5181C22);canvas.drawCircle(pieX,pieY,inner,paint);
        float ring=pieRing(),caption=pieCaptionWidth(n);
        for(int i=0;i<n;++i) {
            double a=TouchLayout.sectorAngle(i,n);
            float ix=pieX+(float)Math.sin(a)*ring,iy=pieY-(float)Math.cos(a)*ring;
            int item=pieItems[i],slot=isWeaponAction(item)?-100-item:-1;
            int ink=slot>=0&&slot==weaponCurrentSlot?ACCENT:i==pieSelected?0xFF101317:0xFFFFFFFF;
            int icon=pieIcon(item);
            if(slot>=0) {
                float keySize=6*dp;
                String name=weaponName(slot),key=weaponKey(slot);
                boolean fits=pieWeaponCaptionSize>0&&WeaponLabelLayout.fitSector(name,key,weaponLabelWidths,pieWeaponCaptionSize,keySize,
                    pieR*.36f,pieR,n,i,0,3*dp,weaponLabelFit);
                if(!fits)fits=fitEmergencyCaption(name,key,pieR*.36f,pieR,n,i,weaponLabelFit);
                if(fits) {
                    float wx=pieX+(float)Math.sin(a)*weaponLabelFit.radius;
                    float wy=pieY-(float)Math.cos(a)*weaponLabelFit.radius;
                    drawWeaponBlock(canvas,weaponLabelFit,key,wx,wy,weaponLabelFit.lines==0?6*dp:keySize,ink);
                }
            } else if(icon!=0) {
                TouchIcons.draw(canvas,paint,icon,ix,iy-8*dp,24*dp,ink);
                drawText(canvas,pieLabel(item,false),ix,iy+14*dp,11*dp,caption,ink);
            } else drawText(canvas,pieLabel(item,false),ix,iy,24*dp,caption,ink);
        }
        // The centre shows what a release does; the full name sits in a pill clear of the pie.
        int selected=pieSelected>=0?pieItems[pieSelected]:0,centreIcon=selected!=0?pieIcon(selected):TouchIcons.CLOSE;
        if(centreIcon!=0)TouchIcons.draw(canvas,paint,centreIcon,pieX,pieY,Math.min(30*dp,inner*1.1f),selected!=0?ACCENT:0xB0FFFFFF);
        else if(isWeaponAction(selected)) {
            drawWeaponCenter(canvas,pieLabel(selected,false),pieX,pieY,inner,ACCENT);
        } else drawText(canvas,pieLabel(selected,false),pieX,pieY,24*dp,inner*1.6f,ACCENT);
        String title=selected!=0?pieLabel(selected,true):pieHint!=null?pieHint:text("Choose an action","Выберите действие");
        paint.setTextSize(14*dp);
        float titleWidth=Math.min(paint.measureText(title),pieTitleWidth());
        float ty=pieY-r-safe.top>=40*dp?pieY-r-22*dp:pieY+r+22*dp;
        float[] pill={pieX-titleWidth*.5f-16*dp,ty-16*dp,pieX+titleWidth*.5f+16*dp,ty+16*dp};
        paint.setStyle(Paint.Style.FILL);paint.setColor(0xE8101317);
        canvas.drawRoundRect(pill[0],pill[1],pill[2],pill[3],16*dp,16*dp,paint);
        drawText(canvas,title,pieX,ty,14*dp,pieTitleWidth(),selected!=0?ACCENT:0xFFFFFFFF);
    }
    private float pieTitleWidth() { return Math.min(pieR*2.4f,width()-32*dp); }

    // ------------------------------------------------------------------ hints
    private void offer(int kind,String english,String russian) {
        long now=SystemClock.uptimeMillis();
        if((hintsSeen&kind)!=0||(hintText!=null&&now<hintUntil))return;
        hintText=text(english,russian);flashlightHint=false;hintUntil=now+HINT_MS;
        postInvalidateDelayed(HINT_MS+50);invalidate();
        markHint(kind);
    }
    private void markHint(int kind) {
        hintsSeen|=kind;
        PortPreferences p=preferences();
        if(p!=null){p.put("touchHints",hintsSeen);activity().savePortSettings(null);}
    }
    private void offerHint() {
        if(!playing||editing||!authoritative)return;
        if((hintsSeen&HINT_LOOK)==0)offer(HINT_LOOK,"Drag on the right to look · hold Fire and drag to aim while shooting",
            "Ведите пальцем справа — обзор · держите «Огонь» и ведите — стрельба с прицеливанием");
        else if((hintsSeen&HINT_WEAPON)==0)offer(HINT_WEAPON,
            weaponGestureMode==WeaponGesture.OFF?"Reload: tap":weaponGestureMode==WeaponGesture.SWIPE?"Reload: tap · swipe to preview and switch":"Reload: tap · hold and drag to choose an owned weapon",
            weaponGestureMode==WeaponGesture.OFF?"Перезарядка — касание":weaponGestureMode==WeaponGesture.SWIPE?"Перезарядка — касание · смахните для выбора оружия":"Перезарядка — касание · удерживайте и ведите для выбора своего оружия");
        else if((hintsSeen&HINT_VITALS)==0)offer(HINT_VITALS,"Hold Pause for QA cheats when enabled · quick save is in Actions",
            "Удерживайте «Паузу» для QA-читов, если они включены · быстрое сохранение — в меню действий");
        else if((hintsSeen&HINT_ACTIONS)==0)offer(HINT_ACTIONS,"Aim and use share a button · fists and Big Valve block · Sprint is the run button · tap Crouch to toggle",
            "Прицел и действие — одна кнопка · кулаки и Большой вентиль блокируют · бег — кнопка бега · приседание переключается касанием");
    }

    // ----------------------------------------------------------------- editor
    private int toolHit(float x,float y) {
        for(int i=0;i<tools.length;++i) {
            float[] r=tools[i];
            if(r!=null&&x>=r[0]-6*dp&&x<=r[2]+6*dp&&y>=r[1]-6*dp&&y<=r[3]+6*dp)return i;
        }
        return -1;
    }
    private boolean editTouch(MotionEvent event) {
        int action=event.getActionMasked(),index=event.getActionIndex(),id=event.getPointerId(index);
        float x=event.getX(index),y=event.getY(index);
        if(layoutDirty)buildLayout();
        if(action==MotionEvent.ACTION_DOWN||action==MotionEvent.ACTION_POINTER_DOWN) {
            int tool=toolHit(x,y);
            if(tool>=0&&toolId<0){toolId=id;toolPressed=tool;}
            else if(editId<0) {
                int control=hit(x,y);
                if(control>=0){editId=id;editControl=control;editDX=controlX[control]-x;editDY=controlY[control]-y;
                    haptic(HapticFeedbackConstants.VIRTUAL_KEY);}
            }
        } else if(action==MotionEvent.ACTION_MOVE) {
            int pointer=editId<0?-1:event.findPointerIndex(editId);
            if(pointer>=0)dragTo(editControl,event.getX(pointer)+editDX,event.getY(pointer)+editDY);
        } else if(action==MotionEvent.ACTION_UP||action==MotionEvent.ACTION_POINTER_UP) {
            if(id==toolId) {
                int tool=toolPressed;toolId=toolPressed=-1;
                if(toolHit(x,y)==tool)tool(tool);
            }
            if(id==editId){editId=editControl=-1;layoutDirty=true;}
        }
        invalidate();return true;
    }
    private void dragTo(int control,float x,float y) {
        if(control<0)return;
        float nx=clamp((x-safe.left)/width(),0,1),ny=clamp((y-safe.top)/height(),0,1);
        customX[control]=leftHanded&&TouchLayout.mirrored(control)?1-nx:nx;customY[control]=ny;
        layoutDirty=true;
    }
    private void tool(int tool) {
        if(tool==TOOL_DONE)finishEditing();
        else if(tool==TOOL_RESET)resetLayout();
    }

    // ------------------------------------------------------------------- gyro
    static float cameraCounts(float value) { return value*4; }
    static float calibratedCameraCounts(float value,float scale) { return cameraCounts(value)*scale; }
    static boolean gyroEventAllowed(boolean active,boolean cinematic) { return active&&!cinematic; }
    private void updateGyro() {
        if(input==null)return;
        // Fists and the like block with the same button: that is not aiming.
        boolean aiming=(vehicleFlags&CONTEXT_AIMING)!=0||((input.held()&TouchInput.ALT)!=0&&!WeaponNames.supportsBlock(currentWeaponType()));
        boolean firing=(input.held()&TouchInput.FIRE)!=0;
        syncGyroState();
        boolean active=focused&&isShown()&&playing&&touchEnabled&&!editing&&!pieOpen&&
            GyroMode.wanted(gyroEnabled,gyroMode,aiming,firing,gyroCinematic);
        if(active!=gyroActive) { sensorTime=0;gyroActive=active; }
        if(active&&gyro!=null&&!gyroListening)gyroListening=sensors.registerListener(this,gyro,SensorManager.SENSOR_DELAY_GAME);
        else if(!active)stopGyro();
    }
    private void syncGameGyroOptions() {
        if(!GameActivity.nativeGyroOptions(liveGyroOptions))return;
        PortPreferences p=preferences();
        boolean enabled=liveGyroOptions[0]>=0.5f;
        int mode=Math.max(0,Math.min(2,Math.round(liveGyroOptions[1])));
        float nextSensitivity=clamp(liveGyroOptions[2],.1f,5);
        boolean changed=gyroEnabled!=enabled||gyroMode!=mode||Math.abs(gyroSensitivity-nextSensitivity)>.001f;
        gyroEnabled=enabled;gyroMode=mode;gyroSensitivity=nextSensitivity;
        if(p!=null) {
            boolean prefChanged=p.getBoolean("touchGyroEnabled",p.getInt("touchGyro",0)>0)!=enabled||
                p.getInt("touchGyroMode",0)!=mode||Math.abs(p.getFloat("touchGyroSensitivity",1)-nextSensitivity)>.001f;
            if(prefChanged) {
                p.put("touchGyroEnabled",enabled);p.put("touchGyroMode",mode);p.put("touchGyroSensitivity",nextSensitivity);
                activity().savePortSettings(null);
            }
        }
        if(changed)updateGyro();
    }
    private boolean syncGyroState() {
        if(!GameActivity.nativeGyroState(liveGyroState))return false;
        boolean cinematic=liveGyroState[0]>=0.5f;
        float yaw=Float.isFinite(liveGyroState[1])&&liveGyroState[1]>0?liveGyroState[1]:1;
        float pitch=Float.isFinite(liveGyroState[2])&&liveGyroState[2]>0?liveGyroState[2]:1;
        boolean changed=gyroCinematic!=cinematic||Math.abs(gyroYawScale-yaw)>.0001f||Math.abs(gyroPitchScale-pitch)>.0001f;
        gyroCinematic=cinematic;gyroYawScale=yaw;gyroPitchScale=pitch;
        if(input!=null)input.lookScale(yaw,pitch);
        return changed;
    }
    boolean gyroAvailable() { return gyro!=null; }
    private void stopGyro() {
        if(gyroListening&&sensors!=null)sensors.unregisterListener(this);
        gyroListening=false;sensorTime=0;
    }
    @Override public void onAccuracyChanged(Sensor sensor,int accuracy) { }
    @Override public void onSensorChanged(SensorEvent event) {
        if(!gyroActive||event.sensor.getType()!=Sensor.TYPE_GYROSCOPE) { sensorTime=0;return; }
        if(gyroTestLeft>0)return;
        Display display=getDisplay();int rotation=display==null?Surface.ROTATION_0:display.getRotation();
        gyroSample(event.values[0],event.values[1],event.values[2],event.timestamp,rotation);
    }
    private void gyroSample(float x,float y,float z,long time,int rotation) {
        syncGyroState();
        if(!gyroEventAllowed(gyroActive,gyroCinematic)) { sensorTime=0;return; }
        long previous=sensorTime;sensorTime=time;
        if(rotation!=sensorRotation) { sensorRotation=rotation;return; }
        double dt=(time-previous)*1e-9;
        if(previous==0)return;
        GyroAim.Delta delta=GyroAim.integrate(x,y,z,dt,rotation,gyroSensitivity,false,false);
        input.relativeLook(calibratedCameraCounts(delta.yaw,gyroYawScale),calibratedCameraCounts(delta.pitch,gyroPitchScale));
    }
    private int gyroTestLeft;
    /** A run with CRYO_PERF_BENCH=1: made-up samples in place of the sensor, same gates and same path. */
    void gyroTest(int rotation,float x,float y,float z,int stepMs,int count) {
        updateGyro();
        android.util.Log.i("Cryostasis","[gyro-test] start active="+gyroActive+" listening="+gyroListening+" mode="+gyroMode+
            " cinematic="+gyroCinematic+" scale="+gyroYawScale+"/"+gyroPitchScale+" sensitivity="+gyroSensitivity);
        gyroTestLeft=count+1;sensorRotation=rotation;sensorTime=0;
        final long[] time={System.nanoTime()};
        post(new Runnable() {
            @Override public void run() {
                if(gyroActive)gyroSample(x,y,z,time[0],rotation);else sensorTime=0;
                time[0]+=stepMs*1000000L;
                if(--gyroTestLeft>0)postDelayed(this,stepMs);
                else { sensorTime=0;sensorRotation=-1;android.util.Log.i("Cryostasis","[gyro-test] end active="+gyroActive); }
            }
        });
    }
    // Cryostasis relative mouse look retains fractional counts through TouchInput and host input.

    // ---------------------------------------------------------- accessibility
    private static final int NODE_PIE=100,NODE_PIE_CENTER=120,NODE_TOOL=200;
    private String nodeLabel(int id) {
        if(id>=NODE_TOOL)return id==NODE_TOOL+TOOL_DONE?text("Done","Готово"):text("Reset layout, tap twice","Сбросить раскладку, нажмите дважды");
        if(id==NODE_PIE_CENTER)return text("Close","Закрыть");
        if(id>=NODE_PIE)return pieLabel(pieItems[id-NODE_PIE],true);
        return accessibilityLabel(id);
    }
    private boolean nodeValid(int id) {
        if(pieOpen)return id==NODE_PIE_CENTER||(id>=NODE_PIE&&id<NODE_PIE+pieItems.length);
        if(editing&&id>=NODE_TOOL&&id<NODE_TOOL+tools.length)return tools[id-NODE_TOOL]!=null;
        return id>=0&&id<TouchLayout.COUNT&&shown[id];
    }
    private Rect nodeBounds(int id) {
        float x,y,r;
        if(id>=NODE_TOOL){float[] t=tools[id-NODE_TOOL];return new Rect((int)t[0],(int)t[1],(int)t[2],(int)t[3]);}
        if(id==NODE_PIE_CENTER){x=pieX;y=pieY;r=pieR*.36f;}
        else if(id>=NODE_PIE) {
            double a=TouchLayout.sectorAngle(id-NODE_PIE,pieItems.length);
            x=pieX+(float)Math.sin(a)*pieRing();y=pieY-(float)Math.cos(a)*pieRing();r=24*dp;
        } else {x=controlX[id];y=controlY[id];r=controlR[id];}
        return new Rect((int)(x-r),(int)(y-r),(int)(x+r),(int)(y+r));
    }
    private void accessibilityClick(int id) {
        if(id>=NODE_TOOL)tool(id-NODE_TOOL);
        else if(id==NODE_PIE_CENTER)closePie();
        else if(id>=NODE_PIE){int item=pieItems[id-NODE_PIE];closePie();pieSelect(item);}
        else {
            int a=action(id);
            if(a==RADIAL)openPie(-1,controlX[id],controlY[id],id);
            else if(a==WEAPON)input.pulse(TouchInput.RELOAD);
            else if(a==TouchInput.SCORES)input.toggle(TouchInput.SCORES);
            else if(a<0||a==TouchInput.PAUSE)activate(id);
            else if(a==TouchInput.ALT&&(input.latched(a)||aimAvailable()&&AimLatch.firearm(weaponInHand)))keepAim(!input.latched(a),"click");
            else if(a>0)input.pulse(a);
            if(pieOpen)pieSticky=true;
        }
        invalidate();
    }
    private int nodeAt(float x,float y) {
        if(pieOpen) {
            int hit=TouchLayout.pieHit(x,y,pieX,pieY,pieR*.36f,pieR,pieItems.length);
            return hit==TouchLayout.CENTER?NODE_PIE_CENTER:hit>=0?NODE_PIE+hit:-1;
        }
        if(editing){int tool=toolHit(x,y);if(tool>=0)return NODE_TOOL+tool;}
        return hit(x,y);
    }
    private void accessibilityEvent(int id,int type) {
        if(id<0||getParent()==null||!nodeValid(id))return;
        AccessibilityEvent event=AccessibilityEvent.obtain(type);
        event.setSource(this,id);event.setPackageName(getContext().getPackageName());
        event.setContentDescription(nodeLabel(id));getParent().requestSendAccessibilityEvent(this,event);
    }
    @Override public boolean dispatchHoverEvent(MotionEvent event) {
        AccessibilityManager manager=(AccessibilityManager)getContext().getSystemService(Context.ACCESSIBILITY_SERVICE);
        if(manager!=null&&manager.isTouchExplorationEnabled()) {
            int next=event.getActionMasked()==MotionEvent.ACTION_HOVER_EXIT?-1:nodeAt(event.getX(),event.getY());
            if(next!=hovered) {
                accessibilityEvent(hovered,AccessibilityEvent.TYPE_VIEW_HOVER_EXIT);hovered=next;
                accessibilityEvent(hovered,AccessibilityEvent.TYPE_VIEW_HOVER_ENTER);
            }
            return next>=0;
        }
        return super.dispatchHoverEvent(event);
    }
    private final AccessibilityNodeProvider accessibility=new AccessibilityNodeProvider() {
        @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
            if(layoutDirty)buildLayout();
            if(id==View.NO_ID) {
                AccessibilityNodeInfo info=AccessibilityNodeInfo.obtain(GameControls.this);onInitializeAccessibilityNodeInfo(info);
                if(pieOpen) {
                    for(int i=0;i<pieItems.length;++i)info.addChild(GameControls.this,NODE_PIE+i);
                    info.addChild(GameControls.this,NODE_PIE_CENTER);
                } else {
                    for(int i=0;i<TouchLayout.COUNT;++i)if(shown[i])info.addChild(GameControls.this,i);
                    if(editing)for(int i=0;i<tools.length;++i)if(tools[i]!=null)info.addChild(GameControls.this,NODE_TOOL+i);
                }
                return info;
            }
            if(!nodeValid(id))return null;
            AccessibilityNodeInfo info=AccessibilityNodeInfo.obtain();info.setSource(GameControls.this,id);info.setParent(GameControls.this);
            info.setPackageName(getContext().getPackageName());info.setClassName("android.widget.Button");
            String name=nodeLabel(id);
            info.setText(name);info.setContentDescription(name);info.setEnabled(true);info.setFocusable(true);
            info.setAccessibilityFocused(accessibilityFocus==id);
            info.setClickable(true);info.setVisibleToUser(isShown());
            Rect bounds=nodeBounds(id);info.setBoundsInParent(bounds);
            int[] location=new int[2];getLocationOnScreen(location);bounds.offset(location[0],location[1]);info.setBoundsInScreen(bounds);
            info.addAction(AccessibilityNodeInfo.ACTION_CLICK);info.addAction(AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS);
            info.addAction(AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS);return info;
        }
        @Override public boolean performAction(int id,int action,Bundle args) {
            if(!nodeValid(id))return false;
            if(action==AccessibilityNodeInfo.ACTION_CLICK) { accessibilityClick(id);return true; }
            if(action==AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS||action==AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS) {
                accessibilityFocus=action==AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS?id:-1;
                accessibilityEvent(id,action==AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS?
                    AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED:AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
                return true;
            }
            return false;
        }
    };
    @Override public AccessibilityNodeProvider getAccessibilityNodeProvider() { return accessibility; }
    @Override public boolean performClick() { super.performClick();return true; }
}
