package org.cryostasis.port;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.hardware.display.DisplayManager;
import android.provider.Settings;
import android.view.Display;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.SeekBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.cryostasis.port.launcher.FpsOverlay;
import org.cryostasis.port.launcher.Launch;

public final class GameActivity extends Activity implements SurfaceHolder.Callback {
    static { System.loadLibrary("cryostasis"); }
    static native void nativeSurface(Surface surface);
    private static native byte[] nativeArchiveFile(String name);
    private static native byte[] nativePrepareImage(byte[] file, int base) throws IOException;
    static native int nativeStart(android.content.res.AssetManager assets, String userdata, String obbDirectory, String images, String renderer, String cacheDirectory, boolean fixedSeed, int renderWidth, int renderHeight);
    static native int nativeStatus();
    /** "start\n<reason>" or "lost\n<reason>" once the selected renderer failed (render10/r10_failure.c), else null. */
    static native String nativeRendererFailure();
    static native void nativeWarmUiReady();
    static native long nativeFrameTimes(int[] intervalsUs);
    static native String nativeGpuStrings();
    static native void nativePause(boolean paused);
    static native void nativeMark(String source);
    static native void nativeBattery(int tempTenths, int level, int plugged);
    static native void nativeLifeEvent(String event);
    static native void nativeKey(int vk, boolean down);
    static native boolean nativePointer(float x, float y, boolean relative, boolean touchSource);
    static native boolean nativeUiBegin(long context);
    static native int nativeUiControl(long context);
    static native boolean nativeUiScroll(int steps, long context);
    static native void nativeMenuScrollEvent(int phase, float x, float y, long timeNs);
    static native int nativeMenuScrollRegion(float x, float y);
    static native int nativeMenuScrollGesture(int route, float dx, float dy, float slop);
    static native boolean nativeMenuScrollLongPress(int route, float dx, float dy, float slop,
                                                     long elapsedMs, long holdMs);
    static native void nativeButton(boolean down);
    /** One physical-mouse sample. relX/relY are AXIS_RELATIVE_X/Y; x/y are getX/getY. */
    static native boolean nativePhysicalMouse(int source, int action, int buttons,
                                              float relX, float relY, float x, float y,
                                              float vscroll, boolean pointerUi);
    static native void nativePower(int plugged, int present, int level, int scale, int status);
    static native boolean nativeTouch(float moveX, float moveY, float lookX, float lookY, int heldMask, long context);
    private static native boolean nativeGyroTouch(float moveX, float moveY, float lookX, float lookY, int heldMask, long context);
    private static boolean separateGyro = true;
    static boolean submitTouch(float x, float y, float dx, float dy, int held, long context, boolean gyro) {
        if (gyro && separateGyro) {
            try { return nativeGyroTouch(x, y, dx, dy, held, context); }
            catch (UnsatisfiedLinkError legacy) { separateGyro = false; } // Java-only rebuild with an older library
        }
        return nativeTouch(x, y, dx, dy, held, context);
    }
    static native boolean nativeTouchStick(float x, float y, long context);
    static native boolean nativeTouchWeapon(int phase, int slot, long context);
    static native long nativeTouchDetails();
    static native long nativeTouchAmmo();
    static native long nativeTouchWeapons();
    static native long nativeTouchWeaponTypes();
    static native boolean nativeTouchWeaponSelect(int slot,long context);
    static native boolean nativeTouchPickupHint();
    static native void nativeTouchReset();
    static native void nativeTouchOptions(boolean enabled, boolean prompts);
    static native long nativeTouchContext();
    static native int nativeTouchVehicle();
    static native void nativeSettings();
    static native boolean nativeText(String text, long context);
    static native boolean nativeDelete(int count, long context);
    static native int nativeConfigure(float fps, float activeHz, int queryWaitUs, int precacheWaitUs, boolean benchmark);
    static native int nativeFrameRate(float fps, float activeHz);
    static native int nativePortOverlay(String path, boolean mobile);
    static void nativeWarmProgress(int done, int total, int visible) {
        GameActivity activity = currentActivity;
        if (activity == null) return;
        activity.handler.post(() -> {
            if (activity.isFinishing() || activity.warmOverlay == null) return;
            boolean show = visible != 0 && total > 0;
            activity.warmOverlay.setVisibility(show ? View.VISIBLE : View.GONE);
            if (!show) return;
            activity.warmText.setText(activity.qaRussian
                ? "Подготовка шейдеров: " + done + " / " + total
                : "Preparing shaders: " + done + " / " + total);
            activity.warmBar.setMax(total);
            activity.warmBar.setProgress(Math.min(done, total));
        });
    }
    /** The physical gamepad's XINPUT_GAMEPAD (sticks up positive, triggers 0-255): the game's controller 0. */
    static native boolean nativeGamepad(boolean present, int buttons, int leftTrigger, int rightTrigger,
                                        int leftX, int leftY, int rightX, int rightY);
    /** The game's rumble for controller 0: left motor speed in the high 16 bits, right in the low, 0-65535. */
    static native int nativeRumble();
    /** Queue one Cryostasis console line. The guest thread runs it; log tag is [qa]. */
    static native boolean nativeConsoleCommand(String command);
    static native boolean nativeQaCheatsEnabled();
    static native boolean nativeGyroOptions(float[] values);
    static native boolean nativeGyroState(float[] values);
    static native void nativeSetGyroAvailability(boolean available);
    static native void nativeSetGyroOptions(boolean enabled,int mode,float sensitivity);

    private static volatile GameActivity currentActivity;
    private File gameLayer;

    private final Handler handler = new Handler();
    private final ExecutorService settingsIO = Executors.newSingleThreadExecutor();
    private TextView status;
    private LinearLayout warmOverlay;
    private TextView warmText;
    private ProgressBar warmBar;
    private GameControls controls;
    private GamepadInput gamepad;
    /** A gamepad that goes away mid-press sends no further edges; one that arrives is controller 0 at once. */
    private final android.hardware.input.InputManager.InputDeviceListener gamepads =
        new android.hardware.input.InputManager.InputDeviceListener() {
            @Override public void onInputDeviceAdded(int id) { if (gamepad != null) gamepad.attach(id); inputDevicesChanged(); }
            @Override public void onInputDeviceChanged(int id) { if (gamepad != null) { gamepad.release(GamepadInput.attached()); gamepad.attach(id); } inputDevicesChanged(); }
            @Override public void onInputDeviceRemoved(int id) { releaseKeys(); if (started) nativePhysicalMouse(0, 0, 0, 0, 0, 0, 0, 0, false); if (gamepad != null) gamepad.release(GamepadInput.attached()); inputDevicesChanged(); }
        };
    private SurfaceView gameSurface;
    private DisplayManager displayManager;
    private PortPreferences portPreferences;
    private int defaultUiFull = 1;
    private boolean settingsRefreshPending;
    private boolean surfaceReady;
    private boolean started;
    private String renderer;
    private int powerTicks;
    private boolean batteryReceiverRegistered;
    private final android.content.BroadcastReceiver batteryReceiver = new android.content.BroadcastReceiver() {
        @Override public void onReceive(android.content.Context context, Intent intent) { updatePowerSnapshot(intent); }
    };
    private Object screenCaptureCallback;      /* Activity.ScreenCaptureCallback: the class is absent before API 34 */
    private int displayWidth;
    private int displayHeight;
    private String userdataProfile = "userdata";
    private Launch launch;
    private FrameLayout root;
    private FpsOverlay fpsOverlay;
    private AlertDialog inputDialog;
    private boolean activityResumed,externalInputAttached,inputPrompted,patchApplying;
    private boolean lastInputGamepad,qaEnabled;

    boolean lastInputGamepad() { return lastInputGamepad; }
    void noteNonGamepadInput() { lastInputGamepad = false; }
    boolean qaEnabled() { return qaEnabled; }

    static String userdataName(String requested) {
        if (requested == null || requested.isEmpty()) return "userdata";
        if (requested.length() > 64 || ".".equals(requested) || "..".equals(requested) ||
            !requested.matches("[A-Za-z0-9][A-Za-z0-9._-]{0,63}")) return null;
        return requested;
    }

    private File gameFolder() {
        File folder = launch != null ? launch.folder("game") : null;
        return folder != null ? folder : new File("/sdcard/Cryostasis/game");
    }

    private File userdataFolder;

    private void refuse(String message) { refuse(message, null); }

    /** The game does not start: the message for the screen, and the same with the cause for the session log. */
    private void refuse(String message, Throwable cause) {
        if (cause != null || !message.contentEquals(status.getText())) SessionLog.note("[start] refused: " + message, cause);
        if (cause != null && SessionLog.path() != null) message += text("\nLog: ", "\nЖурнал: ") + SessionLog.path();
        status.setText(message);
        status.setVisibility(View.VISIBLE);
        if (launch != null) launch.failed(message);
    }

    PortPreferences portSettings() {
        return portPreferences;
    }

    void savePortSettings(Runnable complete) {
        settingsIO.execute(() -> {
            try {
                portPreferences.save();
                handler.post(() -> {
                    if (complete != null && !isFinishing()) complete.run();
                });
            } catch (IOException error) {
                handler.post(() -> Toast.makeText(this, "Не удалось сохранить настройки: " + error.getMessage(), Toast.LENGTH_LONG).show());
            }
        });
    }

    void openPortSettings() {
        controls.release();
        showOverlayControlSettings();
    }

    private void showOverlayControlSettings() {
        PortPreferences p=portPreferences;
        if(p==null)return;
        final AlertDialog[] dialogRef={null};
        LinearLayout rows=new LinearLayout(this);rows.setOrientation(LinearLayout.VERTICAL);
        int pad=(int)(18*getResources().getDisplayMetrics().density);
        rows.setPadding(pad,pad,pad,pad);
        TextView weapon=settingRow(rows,weaponGestureText(p.getInt("touchWeaponGesture",WeaponGesture.RADIAL)));
        weapon.setOnClickListener(v->new AlertDialog.Builder(this)
            .setTitle(text("Hold reload to switch weapon","Удержание перезарядки для смены оружия"))
            .setSingleChoiceItems(weaponGestureChoices(),Math.max(0,Math.min(2,p.getInt("touchWeaponGesture",WeaponGesture.RADIAL))),
                (dialog,which)->{setOverlaySetting("touchWeaponGesture",which);weapon.setText(weaponGestureText(which));dialog.dismiss();})
            .setNegativeButton(text("Cancel","Отмена"),null).show());
        boolean hasGyro=controls!=null&&controls.gyroAvailable();
        boolean gyroEnabled=p.getBoolean("touchGyroEnabled",p.getInt("touchGyro",0)>0);
        int gyroMode=Math.max(0,Math.min(2,p.getInt("touchGyroMode",0)));
        TextView gyro=settingRow(rows,gyroEnabledText(gyroEnabled,hasGyro));
        gyro.setEnabled(hasGyro);gyro.setAlpha(hasGyro?1:.45f);
        if(hasGyro)gyro.setOnClickListener(v->{boolean enabled=!portPreferences.getBoolean("touchGyroEnabled",portPreferences.getInt("touchGyro",0)>0);
            setOverlaySetting("touchGyroEnabled",enabled);gyro.setText(gyroEnabledText(enabled,true));});
        TextView gyroModeRow=settingRow(rows,gyroModeText(gyroMode,hasGyro));
        gyroModeRow.setEnabled(hasGyro);gyroModeRow.setAlpha(hasGyro?1:.45f);
        if(hasGyro)gyroModeRow.setOnClickListener(v->{int mode=(portPreferences.getInt("touchGyroMode",0)+1)%3;
            setOverlaySetting("touchGyroMode",mode);gyroModeRow.setText(gyroModeText(mode,true));});
        TextView sensitivity=settingRow(rows,gyroSensitivityText(p.getFloat("touchGyroSensitivity",1)));
        sensitivity.setEnabled(hasGyro);sensitivity.setAlpha(hasGyro?1:.45f);
        if(hasGyro)sensitivity.setOnClickListener(v->showGyroSensitivity(p,sensitivity));
        TextView invertY=settingRow(rows,invertYText(p.getBoolean("touchInvertY",false)));
        invertY.setEnabled(hasGyro);invertY.setAlpha(hasGyro?1:.45f);
        if(hasGyro)invertY.setOnClickListener(v->{boolean inverted=!portPreferences.getBoolean("touchInvertY",false);
            setOverlaySetting("touchInvertY",inverted);invertY.setText(invertYText(inverted));});
        TextView sprint=settingRow(rows,sprintByStickText(p.getBoolean("sprintByStick",false)));
        sprint.setOnClickListener(v->{boolean enabled=!portPreferences.getBoolean("sprintByStick",false);
            if(controls!=null)controls.setSprintByStick(enabled);else setOverlaySetting("sprintByStick",enabled);
            sprint.setText(sprintByStickText(enabled));});
        TextView fade=settingRow(rows,idleFadeText(p.getBoolean("touchIdleFade",true)));
        fade.setOnClickListener(v->{boolean enabled=!portPreferences.getBoolean("touchIdleFade",true);
            setOverlaySetting("touchIdleFade",enabled);fade.setText(idleFadeText(enabled));});
        TextView layout=settingRow(rows,text("Edit touch layout","Изменить расположение кнопок"));
        layout.setOnClickListener(v->{if(controls!=null)controls.requestLayoutEditor();if(dialogRef[0]!=null)dialogRef[0].dismiss();});
        ScrollView scroll=new ScrollView(this);scroll.addView(rows);
        AlertDialog dialog=new AlertDialog.Builder(this)
            .setTitle(text("Overlay controls","Настройки управления"))
            .setView(scroll).setPositiveButton(text("Done","Готово"),null).create();
        dialogRef[0]=dialog;
        dialog.setOnShowListener(ignored->nativePause(true));
        dialog.setOnDismissListener(ignored->{nativePause(false);if(controls!=null)controls.reloadSettings();});
        dialog.show();
        dialog.getWindow().setLayout((int)(Math.min(getResources().getDisplayMetrics().widthPixels*.82f,560*getResources().getDisplayMetrics().density)), -2);
    }

    private TextView settingRow(LinearLayout rows,String label) {
        TextView row=new TextView(this);row.setText(label);row.setTextSize(16);row.setTextColor(0xFFFFFFFF);
        int pad=(int)(12*getResources().getDisplayMetrics().density);row.setPadding(pad,pad,pad,pad);
        rows.addView(row,new LinearLayout.LayoutParams(-1,-2));return row;
    }

    private String[] weaponGestureChoices() {
        return new String[]{text("Off","Выкл."),text("Swipe","Свайп"),text("Radial menu","Радиальное меню")};
    }
    private String weaponGestureText(int mode) {
        String choice=weaponGestureChoices()[Math.max(0,Math.min(2,mode))];
        return text("Hold reload to switch weapon: ","Удержание перезарядки для смены оружия: ")+choice;
    }
    private String gyroEnabledText(boolean enabled,boolean available) {
        String value=available?text(enabled?"On":"Off",enabled?"Вкл.":"Выкл."):
            text("No sensor","Нет датчика");
        return text("Gyroscope: ","Гироскоп: ")+value;
    }
    private String gyroModeText(int mode,boolean available) {
        String[] values={text("While aiming","При прицеливании"),text("Always","Всегда"),text("While firing","При стрельбе")};
        return text("Gyro mode: ","Режим гироскопа: ")+(available?values[Math.max(0,Math.min(2,mode))]:text("No sensor","Нет датчика"));
    }
    private String gyroSensitivityText(float value) {
        return text("Gyro sensitivity: ","Чувствительность гироскопа: ")+String.format(Locale.ROOT,"%.1fx",value);
    }
    private String invertYText(boolean inverted) {
        return text("Invert look Y: ","Инвертировать обзор по Y: ")+text(inverted?"On":"Off",inverted?"Вкл.":"Выкл.");
    }
    private String sprintByStickText(boolean enabled) {
        return text("Sprint by pushing the stick past its edge: ","Бег дальним отклонением стика: ")+
            text(enabled?"On":"Off",enabled?"Вкл.":"Выкл.");
    }
    private String idleFadeText(boolean enabled) {
        return text("Fade buttons after 15 s: ","Гаснущие кнопки через 15 с: ")+
            text(enabled?"On":"Off",enabled?"Вкл.":"Выкл.");
    }
    private void setOverlaySetting(String key,Object value) {
        portPreferences.put(key,value);savePortSettings(null);
        if("touchGyroEnabled".equals(key)||"touchGyroMode".equals(key)||"touchGyroSensitivity".equals(key))
            nativeSetGyroOptions(portPreferences.getBoolean("touchGyroEnabled",portPreferences.getInt("touchGyro",0)>0),
                Math.max(0,Math.min(2,portPreferences.getInt("touchGyroMode",0))),
                Math.max(.1f,Math.min(5,portPreferences.getFloat("touchGyroSensitivity",1))));
        if(controls!=null)controls.requestSettingsReload();
    }
    private void showGyroSensitivity(PortPreferences preferences,TextView row) {
        float initial=Math.max(.1f,Math.min(5,preferences.getFloat("touchGyroSensitivity",1)));
        SeekBar slider=new SeekBar(this);slider.setMax(100);slider.setProgress(Math.round((initial-.1f)/4.9f*100));
        TextView value=new TextView(this);value.setGravity(Gravity.CENTER);value.setText(gyroSensitivityText(initial));
        slider.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar bar,int progress,boolean user) {
                value.setText(gyroSensitivityText(.1f+4.9f*progress/100f));
            }
            @Override public void onStartTrackingTouch(SeekBar bar) { }
            @Override public void onStopTrackingTouch(SeekBar bar) { }
        });
        LinearLayout content=new LinearLayout(this);content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(20,8,20,0);content.addView(value);content.addView(slider);
        new AlertDialog.Builder(this).setTitle(text("Gyro sensitivity","Чувствительность гироскопа"))
            .setView(content).setNegativeButton(text("Cancel","Отмена"),null)
            .setPositiveButton(text("Done","Готово"),(dialog,which)->{
                float selected=.1f+4.9f*slider.getProgress()/100f;
                setOverlaySetting("touchGyroSensitivity",selected);row.setText(gyroSensitivityText(selected));
            }).show();
    }

    private void copyOverlayAsset(String name, File target) throws IOException {
        File folder = target.getParentFile();
        if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("Cannot create native overlay directory");
        File temporary = new File(folder, target.getName() + ".tmp");
        try (InputStream input = getAssets().open(name);
             FileOutputStream output = new FileOutputStream(temporary)) {
            byte[] buffer = new byte[16384];
            for (int count; (count = input.read(buffer)) != -1;) output.write(buffer, 0, count);
            output.getFD().sync();
        }
        Files.move(temporary.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
    }

    /** The layer the game reads over its data: with or without the community fixes (launcher option community_fixes). */
    private File prepareFixLayer() throws IOException {
        File base = new File(getFilesDir(), "game-layer");
        boolean fixes = communityFixes();
        android.util.Log.i("Cryostasis", "community fixes " + (fixes ? "on" : "off"));
        if (!fixes) return FixLayer.original(base, archiveMounted() ? GameActivity::nativeArchiveFile : null);
        String manifest = readAsset(FixLayer.ASSETS + "MANIFEST.txt");
        if (manifest == null) throw new IOException("community patch 4103 is not in the APK");
        String build;
        try {
            build = String.valueOf(getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime);
        } catch (android.content.pm.PackageManager.NameNotFoundException error) { throw new IOException(error); }
        return FixLayer.fixes(base, manifest, build, getAssets()::open);
    }

    private static boolean communityFixes() { return FixLayer.enabled(android.system.Os.getenv("PORT_OPTION_COMMUNITY_FIXES")); }

    /** Fixes switched off, but an older build of the port has written them into this game folder. */
    private void warnFixesInFolder(File game, Runnable start) {
        android.content.SharedPreferences seen = getSharedPreferences("game-images", MODE_PRIVATE);
        if (communityFixes() || !FixLayer.writtenByOlderBuild(game) || game.getPath().equals(seen.getString("fixes-in-folder", ""))) {
            start.run();
            return;
        }
        if (isFinishing()) return;
        new AlertDialog.Builder(this).setCancelable(false)
            .setTitle(text("Community fixes are in the game folder", "Исправления уже в папке игры"))
            .setMessage(text("An older version of the port wrote the community fixes into the game folder, so they stay active. To play without them, copy the original game files to the device again.",
                "Старая версия порта записала исправления от сообщества прямо в папку игры, поэтому они продолжат действовать. Чтобы играть без них, скопируйте на устройство исходные файлы игры заново."))
            .setPositiveButton(text("Continue", "Продолжить"), (dialog, which) -> {
                seen.edit().putString("fixes-in-folder", game.getPath()).apply();
                start.run();
            })
            .setNegativeButton(text("Exit", "Выйти"), (dialog, which) -> finish())
            .show();
    }

    /** Images the game folder does not have (PhysXCore.dll), rebased, from the APK. The others: prepareGameImages. */
    private File prepareImages() throws IOException {
        File dir = new File(getFilesDir(), "images");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("Cannot create image directory");
        String stamp = readAsset("images/manifest.txt");
        File stampFile = new File(dir, "manifest.txt");
        if (stamp != null && stampFile.isFile()) {
            String have = new String(java.nio.file.Files.readAllBytes(stampFile.toPath()), java.nio.charset.StandardCharsets.UTF_8);
            if (stamp.equals(have)) return dir;
        }
        if (stamp == null) throw new IOException("images/manifest.txt is missing");
        // The names come from our manifest: AssetManager.list() adds the system's own assets/images (framework-res.apk),
        // and some firmware has folders there ("images/1080"), which cannot be opened as files.
        java.util.List<String> names = GameImages.listed(stamp);
        String[] visible = getAssets().list("images");
        SessionLog.note("[images] unpacking " + names + ", Android lists " + java.util.Arrays.toString(visible), null);
        names.add("manifest.txt");      // last: it marks the copy as complete
        byte[] buffer = new byte[65536];
        for (String name : names) {
            File temporary = new File(dir, name + ".tmp");
            try (InputStream input = getAssets().open("images/" + name);
                 FileOutputStream output = new FileOutputStream(temporary)) {
                for (int count; (count = input.read(buffer)) != -1;) output.write(buffer, 0, count);
                output.getFD().sync();
            }
            java.nio.file.Files.move(temporary.toPath(), new File(dir, name).toPath(),
                StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        }
        return dir;
    }

    private String readAsset(String name) {
        try (InputStream input = getAssets().open(name)) {
            ByteArrayOutputStream output = new ByteArrayOutputStream();
            byte[] buffer = new byte[4096];
            for (int count; (count = input.read(buffer)) != -1;) output.write(buffer, 0, count);
            return new String(output.toByteArray(), java.nio.charset.StandardCharsets.UTF_8);
        } catch (IOException error) {
            return null;
        }
    }

    static String portSetting(String key, String value) {
        GameActivity activity = currentActivity;
        if (activity == null || activity.portPreferences == null || activity.settingsIO.isShutdown() ||
            key == null || key.length() > 64 || (value != null && value.length() > 128)) return null;
        try {
            return activity.portSettingValue(key.toLowerCase(Locale.ROOT), value);
        } catch (IllegalArgumentException | java.util.concurrent.RejectedExecutionException error) {
            return null;
        }
    }

    private String portSettingValue(String key, String value) {
        PortPreferences preferences = portPreferences;
        String result;
        float minimum = 0, maximum = 0, fallback = 0;
        switch (key) {
        case "touchacceleration":
            if (value != null) {
                if (!"0".equals(value) && !"1".equals(value)) return null;
                preferences.put(key, "1".equals(value));
            }
            result = preferences.getBoolean(key, true) ? "1" : "0";
            break;
        case "gyrotest": {
            /* rotation x y z step_ms count, only in a measuring run */
            if (value == null || !"1".equals(android.system.Os.getenv("CRYO_PERF_BENCH"))) return null;
            String[] part = value.trim().split(" +");
            if (part.length != 6) return null;
            handler.post(() -> {
                if (controls != null) controls.gyroTest(Integer.parseInt(part[0]), Float.parseFloat(part[1]), Float.parseFloat(part[2]),
                    Float.parseFloat(part[3]), Integer.parseInt(part[4]), Integer.parseInt(part[5]));
            });
            return "queued";
        }
        case "fpschoices": {
            if (value != null) return null;
            StringBuilder choices = new StringBuilder();
            for (int rate : supportedFpsChoices()) {
                if (choices.length() != 0) choices.append(',');
                choices.append(rate);
            }
            return choices.toString();
        }
        case "renderer":
            result = LauncherHooks.rendererMode(value != null ? value : preferences.getString(key, renderer != null ? renderer : "gles"));
            if (result == null) {
                if (value != null) return null;
                result = "gles";
            }
            if (value != null) preferences.put(key, result);
            break;
        case "fpslimit":
            if (value != null) {
                float entered = Float.parseFloat(value);
                int selected = Math.round(entered);
                boolean valid = false;
                for (int rate : supportedFpsChoices()) valid |= rate == selected;
                if (!Float.isFinite(entered) || entered != selected || !valid) return null;
                preferences.put(key, (float)selected);
            }
            result = Float.toString(selectedFps());
            break;
        case "touchenabled":
        case "touchuse":
        case "touchprompts":
        case "touchvitals":
            // The health gauge is a control unless the player turns it off.
            if (value != null) {
                if (!"0".equals(value) && !"1".equals(value)) return null;
                preferences.put(key, "1".equals(value));
            }
            result = preferences.getBoolean(key, true) ? "1" : "0";
            break;
        case "mobileshaders":
        case "touchlefthanded":
        case "touchinverty":
        case "touchmore":
            if (value != null) {
                if (!"0".equals(value) && !"1".equals(value)) return null;
                preferences.put(key, "1".equals(value));
            }
            result = preferences.getBoolean(key, false) ? "1" : "0";
            break;
        case "hdr":
            if (value != null) {
                if (!"0".equals(value) && !"1".equals(value)) return null;
                preferences.put(key, "1".equals(value));
            }
            result = preferences.getBoolean(key, true) ? "1" : "0";
            break;
        case "touchgyro":
            if (value != null) {
                int mode = Integer.parseInt(value);
                if (mode < 0 || mode > 1) return null;
                preferences.put(key, mode);
            }
            result = Integer.toString(Math.max(0, Math.min(1, preferences.getInt(key, 0))));
            break;
        case "touchgyroenabled":
            if(value!=null) { if(!"0".equals(value)&&!"1".equals(value))return null;preferences.put(key,"1".equals(value)); }
            result=preferences.getBoolean(key,preferences.getInt("touchGyro",0)>0)?"1":"0";
            break;
        case "touchgyromode": {
            int mode=value!=null?Integer.parseInt(value):preferences.getInt(key,0);
            if(mode<0||mode>2){if(value!=null)return null;mode=0;}
            if(value!=null)preferences.put(key,mode);
            result=Integer.toString(mode);break;
        }
        case "sprintbystick":
        case "touchidlefade":
        case "touchaimtap":
            if (value != null) {
                if (!"0".equals(value) && !"1".equals(value)) return null;
                preferences.put(key, "1".equals(value));
            }
            result = preferences.getBoolean(key, !"sprintbystick".equals(key)) ? "1" : "0";
            break;
        /* These five were options of the launcher up to g186c: until the player changes them in the game's menu,
           the launcher's saved choice counts. */
        case "fov": return movedOption(key, value, "fov", -10, 20, 0);
        case "weaponsize": return movedOption(key, value, "weapon_size", 100, 160, 130);
        case "ammocounter": return movedOption(key, value, "ammo_counter", 0, 1, 0);
        case "uifull": return movedOption(key, value, "ui_full", 0, 1, defaultUiFull);
        case "gamegamma": return movedOption(key, value, "game_gamma", 0, 1, 1);
        case "iceopacity": return movedOption(key, value, null, 0, 100, 100);
        case "gamepadspeed": return movedOption(key, value, null, 25, 250, 100);
        case "aimassist": return movedOption(key, value, null, 0, 1, 0);
        case "touchweapongesture":
            if(value!=null) {
                int mode=Integer.parseInt(value);
                if(mode<0||mode>2)return null;
                preferences.put(key,mode);
            }
            result=Integer.toString(Math.max(0,Math.min(2,preferences.getInt(key,WeaponGesture.RADIAL))));
            break;
        case "renderscale": {
            int scale = value != null ? Integer.parseInt(value) : preferences.getInt(key, 100);
            if (scale < 50 || scale > 100 || scale % 10 != 0) { if (value != null) return null; scale = 100; }
            if (value != null) preferences.put(key, scale);
            result = Integer.toString(scale);
            break;
        }
        case "upscaler": {
            int mode = value != null ? Integer.parseInt(value) : preferences.getInt(key, 0);
            if (mode < 0 || mode > 2) { if (value != null) return null; mode = 0; }
            if (value != null) preferences.put(key, mode);
            result = Integer.toString(mode);
            break;
        }
        /* Game tweaks and fixes (android/host/bioshock_tweaks.c). The fixes are on by default; the
           tweaks keep the original game until the player chooses them. */
        case "fixscrounger":
        case "cutscenefps":
            if (value != null) {
                if (!"0".equals(value) && !"1".equals(value)) return null;
                preferences.put(key, "1".equals(value));
            }
            result = preferences.getBoolean(key, true) ? "1" : "0";
            break;
        case "mouseraw":
            if (value != null) {
                if (!"0".equals(value) && !"1".equals(value)) return null;
                preferences.put(key, "1".equals(value));
            }
            result = preferences.getBoolean(key, false) ? "1" : "0";
            break;
        case "physicsrate": {
            int rate = value != null ? Integer.parseInt(value) : preferences.getInt(key, 30);
            if (rate != 30 && rate != 60) { if (value != null) return null; rate = 30; }
            if (value != null) preferences.put(key, rate);
            result = Integer.toString(rate);
            break;
        }
        case "anisotropy": {
            int level = value != null ? Integer.parseInt(value) : preferences.getInt(key, 0);
            if (level != 0 && level != 4 && level != 8 && level != 16) { if (value != null) return null; level = 0; }
            if (value != null) preferences.put(key, level);
            result = Integer.toString(level);
            break;
        }
        case "touchsensitivity": minimum = .04f; maximum = 3; fallback = .22f; result = null; break;
        case "touchscale": minimum = .65f; maximum = 1.6f; fallback = 1; result = null; break;
        case "touchopacity": minimum = .2f; maximum = 1; fallback = .5f; result = null; break;
        case "touchgyrosensitivity": minimum = .1f; maximum = 5; fallback = 1; result = null; break;
        case "touchaltsensitivity": minimum = .1f; maximum = 3; fallback = 1; result = null; break;
        case "uiscale":
            minimum = 1; maximum = 1.5f; result = null;
            fallback = TouchLayout.defaultUiScale(getResources().getConfiguration().smallestScreenWidthDp);
            break;
        case "hudclear": {
            // Read-only: where the HUD's top-left group starts so Pause keeps its corner.
            if (value != null) return null;
            GameControls view = controls;
            return Float.toString(view != null ? view.hudClearStage() : 0f);
        }
        case "resetlayout":
            if (!"1".equals(value)) return null;
            for (String name : TouchLayout.NAMES) {
                preferences.put("touchX" + name, "");
                preferences.put("touchY" + name, "");
            }
            result = "1";
            break;
        case "editlayout":
            if (!"1".equals(value)) return null;
            return handler.post(() -> {
                if (currentActivity == this && controls != null) controls.requestLayoutEditor();
            }) ? "1" : null;
        default: return null;
        }
        if (result == null) {
            if (value != null) {
                float number = Float.parseFloat(value);
                if (!Float.isFinite(number) || number < minimum || number > maximum) return null;
                preferences.put(key, number);
            }
            result = Float.toString(Math.max(minimum, Math.min(maximum, preferences.getFloat(key, fallback))));
        }
        if (value != null) {
            savePortSettings(null);
            handler.post(() -> {
                if (currentActivity != this) return;
                if ("fpslimit".equals(key)) { displayStep.again(); applyFrameRate(); }
                if (controls != null) controls.requestSettingsReload();
            });
        }
        return result;
    }

    private float[] supportedRefreshRates() {
        Display display = currentDisplay();
        if (display == null) return new float[0];
        Display.Mode current = display.getMode();
        ArrayList<Float> values = new ArrayList<>();
        for (Display.Mode mode : display.getSupportedModes()) {
            float rate = mode.getRefreshRate();
            if (mode.getPhysicalWidth() != current.getPhysicalWidth() ||
                mode.getPhysicalHeight() != current.getPhysicalHeight() ||
                !Float.isFinite(rate) || rate <= 0) continue;
            boolean duplicate = false;
            for (float present : values) duplicate |= Math.abs(present - rate) < 0.01f;
            if (!duplicate) values.add(rate);
        }
        /* Huawei's lowered screen resolution: the current mode says 720x1560, the only supported one 1080x2340. Without
         * a rate the FPS limit row offers nothing but "off" and a stored limit has no effect. */
        float own = current.getRefreshRate();
        if (values.isEmpty() && Float.isFinite(own) && own > 0) values.add(own);
        Collections.sort(values);
        float[] rates = new float[values.size()];
        for (int i = 0; i < rates.length; ++i) rates[i] = values.get(i);
        return rates;
    }

    private int[] supportedFpsChoices() { return FpsPolicy.choices(supportedRefreshRates()); }

    private float selectedFps() {
        return resolveFps(supportedFpsChoices(), portPreferences.getFloat("fpsLimit", Float.NaN));
    }

    static final float DEFAULT_FPS = 60f;

    /** Invalid saved values map to the nearest current label; equal distances choose the lower label. */
    static float resolveFps(int[] rates, float saved) {
        if (rates == null || rates.length == 0) return 0;
        if (saved == 0) return 0;
        float wanted = Float.isFinite(saved) && saved > 0 ? saved : DEFAULT_FPS;
        return FpsPolicy.nearest(rates, wanted);
    }

    private float fpsLimit() {
        Display display = currentDisplay();
        if (display == null || supportedFpsChoices().length == 0) return 0;
        float active = display.getRefreshRate();
        if (!Float.isFinite(active) || active <= 0) return 0;
        float selected = selectedFps();
        return selected == 0 ? active : Math.min(selected, active);
    }

    private final FpsPolicy.DisplayStep displayStep = new FpsPolicy.DisplayStep();
    private final Runnable displayStepLate = () -> { if (displayStep.late()) applyFrameRate(); };

    /** Activity.getDisplay() exists since Android 11. */
    private Display currentDisplay() {
        return Build.VERSION.SDK_INT >= 30 ? getDisplay() : getWindowManager().getDefaultDisplay();
    }

    private void applyFrameRate() {
        Display display = currentDisplay();
        float[] rates = supportedRefreshRates();
        if (display == null || rates.length == 0) return;
        float selected = selectedFps();
        float requested = rates[rates.length - 1];
        if (selected > 0) {
            String override = android.system.Os.getenv("CRYO_FPS_MODE");
            FpsPolicy.Pair pair = FpsPolicy.pair(rates, selected, override);
            if (pair != null) requested = pair.refreshHz;
        }
        /* By way of 60 Hz where a direct change does not reach the panel. The display listener calls again as soon as 60 is active,
         * the timer if that never happens. */
        requested = displayStep.next(requested, display.getRefreshRate(), rates[0]);
        if (displayStep.takeStarted()) {
            handler.removeCallbacks(displayStepLate);
            handler.postDelayed(displayStepLate, 1500);
        }
        Display.Mode activeMode = display.getMode();
        int modeId = activeMode.getModeId();
        for (Display.Mode mode : display.getSupportedModes()) {
            if (mode.getPhysicalWidth() == activeMode.getPhysicalWidth() &&
                mode.getPhysicalHeight() == activeMode.getPhysicalHeight() &&
                Math.abs(mode.getRefreshRate() - requested) < 0.01f) modeId = mode.getModeId();
        }
        WindowManager.LayoutParams options = getWindow().getAttributes();
        options.preferredDisplayModeId = modeId;
        options.preferredRefreshRate = requested;
        getWindow().setAttributes(options);
        if (Build.VERSION.SDK_INT >= 30 && surfaceReady && gameSurface != null)
            gameSurface.getHolder().getSurface().setFrameRate(requested, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
        nativeFrameRate(selected, display.getRefreshRate());
        savePortSettings(null);
    }

    /** A whole number of the game's own menu: the port's preference, else the old launcher choice, else the default. */
    private String movedOption(String key, String value, String launcherKey, int minimum, int maximum, int fallback) {
        if (value != null) {
            float number = Float.parseFloat(value);
            if (number < minimum || number > maximum || number != Math.rint(number)) return null;
            portPreferences.put(key, (int)number);
            savePortSettings(null);
            handler.post(() -> { if (currentActivity == this && controls != null) controls.requestSettingsReload(); });
        }
        String saved = portPreferences.getString(key, "");
        if (saved.isEmpty() && launcherKey != null) saved = Launch.savedOption(this, launcherKey);
        int result = fallback;
        if (saved != null && !saved.isEmpty()) try {
            result = Math.max(minimum, Math.min(maximum, Math.round(Float.parseFloat(saved))));
        } catch (NumberFormatException error) { /* the default */ }
        return Integer.toString(result);
    }

    boolean ammoCounter() { return "1".equals(movedOption("ammocounter", null, "ammo_counter", 0, 1, 0)); }

    private void refreshPortSettings() {
        if (settingsRefreshPending) return;
        settingsRefreshPending = true;
        settingsIO.execute(() -> {
            try {
                boolean changed = portPreferences.reloadIfChanged();
                int revision = portPreferences.getInt("layoutRevision", 0);
                boolean edit = revision != portPreferences.getInt("lastLayoutRevision", 0);
                if (edit) {
                    portPreferences.put("lastLayoutRevision", revision);
                    portPreferences.save();
                }
                handler.post(() -> {
                    settingsRefreshPending = false;
                    if (!isFinishing() && controls != null) {
                        if (changed) { applyFrameRate(); controls.requestSettingsReload(); }
                        if (edit) controls.requestLayoutEditor();
                    }
                });
            } catch (IOException error) {
                handler.post(() -> {
                    settingsRefreshPending = false;
                    status.setText("Не удалось прочитать настройки управления: " + error.getMessage());
                });
            }
        });
    }

    private final Runnable progress = new Runnable() {
        @Override public void run() {
            if (!started) return;
            /* The selected renderer did not start or lost its GPU device (android/render10/r10_failure.c, the
               launcher's renderer failure policy): the game stops, the launcher offers the next renderer. */
            String failure = nativeRendererFailure();
            if (failure != null) {
                int split = failure.indexOf('\n');
                String reason = split >= 0 ? failure.substring(split + 1) : failure;
                android.util.Log.e("Cryostasis", "renderer failure: " + failure.replace('\n', ' '));
                if (launch != null) { launch.rendererFailed(reason, failure.startsWith("lost")); return; }
                finish();
                return;
            }
            refreshPortSettings();
            qaEnabled = nativeQaCheatsEnabled();
            if (powerTicks++ % 60 == 0) updatePowerSnapshot();
            int result = nativeStatus();
            if (result == Integer.MAX_VALUE) {
                status.setVisibility(View.GONE);
                if (launch != null) launch.firstFrame(root);
                nativeWarmUiReady();
                offerTouchVisibility();
            } else if (result != Integer.MIN_VALUE) {
                status.setText(text("The game stopped: code ", "Игра остановилась: код ") + result + text(". Log: userdata/cryostasis.log", ". Журнал: userdata/cryostasis.log"));
                status.setVisibility(View.VISIBLE);
                if (launch != null) launch.exited(result);
                return;
            }
            handler.postDelayed(this, 500);
        }
    };

    private boolean qaRussian;

    void showQaMenu() {
        if (!qaEnabled) return;
        android.util.Log.i("Cryostasis", "[qa] menu");
        QaCheats.show(this, qaRussian, lines -> {
            for (String line : lines) {
                android.util.Log.i("Cryostasis", "[qa] send " + line);
                if (!nativeConsoleCommand(line)) {
                    Toast.makeText(this, text("QA queue rejected: ", "Очередь QA отклонила: ") + line, Toast.LENGTH_LONG).show();
                    return;
                }
            }
        });
    }

    /** Hold on the pause button. QA cheats off: the setup of the buttons at once; on: a question first. */
    void pauseHeld() {
        if (!qaEnabled) { controls.editLayout(); return; }
        showControlsDialog(new AlertDialog.Builder(this)
            .setItems(new String[] {text("Cheats", "Читы"), text("Button layout", "Раскладка кнопок")}, (dialog, choice) ->
                afterControlsDialog = () -> {
                    if (choice == 0) showQaMenu();
                    else controls.editLayout();
                }), "pause hold");
    }

    /** The buttons are hidden and a finger was held on the screen. */
    void offerButtonsBack() {
        showControlsDialog(new AlertDialog.Builder(this)
            .setTitle(text("On-screen controls", "Наэкранное управление"))
            .setMessage(text("Show the on-screen controls?", "Показать наэкранное управление?"))
            .setNegativeButton(text("No", "Нет"), null)
            .setPositiveButton(text("Show", "Показать"), (dialog, which) -> {
                portPreferences.put("touchEnabled", true);
                savePortSettings(null);
                controls.reloadSettings();
            }), "buttons back");
    }

    private Runnable afterControlsDialog;

    /** One dialog at a time (inputDialog); the game is paused while it is open. */
    private void showControlsDialog(AlertDialog.Builder builder, String name) {
        if (inputDialog != null || !started || !activityResumed || controls == null) return;
        android.util.Log.i("Cryostasis", "[input] dialog " + name);
        controls.release();
        nativePause(true);
        afterControlsDialog = null;
        inputDialog = builder.create();
        inputDialog.setOnDismissListener(dialog -> {
            inputDialog = null;
            Runnable next = afterControlsDialog;
            afterControlsDialog = null;
            if (started && activityResumed && surfaceReady) nativePause(false);
            immersive();
            if (next != null && activityResumed) handler.post(next);
        });
        inputDialog.show();
    }

    private String text(String english, String russian) {
        return "RUS".equals(portPreferences.getString("language", "RUS")) ? russian : english;
    }

    private void inputDevicesChanged() {
        boolean external = GamepadInput.externalInputAttached();
        if (external != externalInputAttached) {
            externalInputAttached = external;
            inputPrompted = false;
            if (inputDialog != null) inputDialog.dismiss();
        }
        offerTouchVisibility();
    }

    private void offerTouchVisibility() {
        if (inputPrompted || !started || !activityResumed || !hasWindowFocus() || inputDialog != null ||
            controls == null || !controls.canOfferInputPrompt() || nativeStatus() != Integer.MAX_VALUE) return;
        boolean external = GamepadInput.externalInputAttached();
        externalInputAttached = external;
        inputPrompted = true;
        if (!shouldOfferTouch(external, portPreferences.getBoolean("touchEnabled", true))) return;
        controls.release();
        nativePause(true);
        inputDialog = new AlertDialog.Builder(this)
            .setTitle(text("On-screen controls", "Наэкранное управление"))
            .setMessage(external ? text("A controller, keyboard or mouse is connected. Turn off on-screen controls?",
                "Подключён геймпад, клавиатура или мышь. Отключить наэкранное управление?") :
                text("No controller, keyboard or mouse detected. Turn on on-screen controls?",
                "Геймпад, клавиатура и мышь не обнаружены. Включить наэкранное управление?"))
            .setNegativeButton(text("Keep current settings", "Оставить как есть"), null)
            .setPositiveButton(external ? text("Turn off", "Отключить") : text("Turn on", "Включить"), (dialog, which) -> {
                portPreferences.put("touchEnabled", !external);
                savePortSettings(null);
                controls.reloadSettings();
            }).create();
        inputDialog.setOnDismissListener(dialog -> {
            inputDialog = null;
            if (started && activityResumed && surfaceReady) nativePause(false);
            immersive();
        });
        inputDialog.show();
    }

    static boolean shouldOfferTouch(boolean external, boolean touchEnabled) {
        return external == touchEnabled;
    }

    private void updatePowerSnapshot() {
        updatePowerSnapshot(registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED)));
    }

    private void updatePowerSnapshot(Intent battery) {
        if (battery == null) {
            nativePower(-1, -1, -1, -1, 1);
            nativeBattery(-10, -1, -1);
            return;
        }
        int plugged = battery.getIntExtra(BatteryManager.EXTRA_PLUGGED, -1);
        int level = battery.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        int scale = battery.getIntExtra(BatteryManager.EXTRA_SCALE, -1);
        int percent = level >= 0 && scale > 0 ? level * 100 / scale : -1;
        nativePower(plugged,
            battery.hasExtra(BatteryManager.EXTRA_PRESENT) && battery.getBooleanExtra(BatteryManager.EXTRA_PRESENT, false) ? 1 : -1,
            level, scale, battery.getIntExtra(BatteryManager.EXTRA_STATUS, BatteryManager.BATTERY_STATUS_UNKNOWN));
        nativeBattery(battery.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -10), percent, plugged < 0 ? -1 : plugged != 0 ? 1 : 0);
    }

    private void immersive() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN |
            View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
            View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN |
            View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        if (Build.VERSION.SDK_INT >= 30) {
            android.view.WindowInsetsController controller = getWindow().getInsetsController();
            if (controller != null) {
                controller.hide(android.view.WindowInsets.Type.systemBars());
                controller.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        }
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        nativeLifeEvent("focus " + focused);
        if (focused) immersive();
        else if (controls != null) controls.release();
        if (gamepad != null) gamepad.focus(focused);
        if (focused) offerTouchVisibility();
    }

    /** Tensor kernels (cpufreq governor sched_pixel) widen the guest threads' prime-core mask (cpu 7) back
     *  to cpus 4-7 between the host's periodic re-pins, so the game thread ran on the A720s while the X4
     *  idled near 700 MHz. Re-pinning on every machine acquisition (VOID_GUEST_PIN_EVERY=1) keeps it on
     *  the X4: Pixel 10a GLES S1 idle/fire 36.3/13.9 -> 42.6/25.8 fps, S4 fire 44.5 -> 51.4 (2026-12-14).
     *  Other kernels keep the host default. A QA perf-flags.env value, applied later by native code,
     *  still wins (VOID_GUEST_PIN_EVERY=0 restores the default for an A/B). */
    private static void guestPinDefault() {
        if (android.system.Os.getenv("VOID_GUEST_PIN_EVERY") != null) return;
        String governor = null;
        try (java.io.BufferedReader in = new java.io.BufferedReader(
                new java.io.FileReader("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"))) {
            governor = in.readLine();
        } catch (IOException | RuntimeException error) {
            return;
        }
        if (governor == null || !"sched_pixel".equals(governor.trim())) return;
        try {
            android.system.Os.setenv("VOID_GUEST_PIN_EVERY", "1", true);
            android.util.Log.i("Cryostasis", "guest re-pin on every acquisition (governor sched_pixel)");
        } catch (android.system.ErrnoException error) {
            android.util.Log.w("Cryostasis", "guest re-pin default: " + error);
        }
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        launch = Launch.attach(this);
        defaultUiFull = RenderScaleMigration.defaultUiFull(LauncherHooks.totalMemory(this));
        LauncherHooks.migrateRemovedMenuOptions(this);
        guestPinDefault();
        setVolumeControlStream(android.media.AudioManager.STREAM_MUSIC);
        try {
            File external = getExternalFilesDir(null);
            if (external == null) throw new IOException("App storage is unavailable");
            userdataProfile = userdataName(getIntent().getStringExtra("userdata"));
            if (userdataProfile == null) throw new IOException("Invalid QA profile name");
            File resolved = LauncherHooks.profile(this, gameFolder(), userdataProfile);
            userdataFolder = resolved.getParentFile();
            // Remember the installation, never the profile parent: game data may be elsewhere.
            if (!getSharedPreferences("cryostasis_paths", MODE_PRIVATE).edit()
                    .putString("gameFolder", gameFolder().getAbsolutePath()).commit())
                throw new IOException("Cannot remember the game location");
            PortCrypto.init(external);
            portPreferences = new PortPreferences(this, userdataProfile);
            LauncherHooks.normalizeRendererPreferences(this, portPreferences);
            // QA labels follow the saved port preference before launcher language
            // overrides, or the device locale. This does not change game language.
            qaRussian = "RUS".equalsIgnoreCase(portPreferences.getString("qa_language", portPreferences.getString("language", "RUS")))
                || "ru".equals(java.util.Locale.getDefault().getLanguage());
            portPreferences.put("qa_language", qaRussian ? "RUS" : "INT");
            // Overlay texts are Russian when the game text is, or when the launcher itself is in Russian.
            portPreferences.put("language", "ru".equals(Launch.option(this, "text_language")) ||
                "ru".equals(Launch.language(this)) ? "RUS" : "INT");
        } catch (IOException error) {
            if (launch != null) launch.failed(error.getMessage());
            new AlertDialog.Builder(this).setTitle("Хранилище Cryostasis").setMessage(error.getMessage())
                .setPositiveButton("Закрыть", (dialog, which) -> finish()).setCancelable(false).show();
            return;
        }
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        WindowManager.LayoutParams windowOptions = getWindow().getAttributes();
        windowOptions.preferredRefreshRate = fpsLimit();
        if (Build.VERSION.SDK_INT >= 28)
            windowOptions.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(windowOptions);
        immersive();
        if (Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::back);
        root = new FrameLayout(this);
        root.setBackgroundColor(android.graphics.Color.BLACK);
        if (Build.VERSION.SDK_INT >= 29) root.setForceDarkAllowed(false);
        gameSurface = new SurfaceView(this);
        gameSurface.getHolder().addCallback(this);
        root.addView(gameSurface);
        controls = new GameControls(this);
        controls.setSettingsAction(this::openPortSettings);
        root.addView(controls);
        gamepad = new GamepadInput(handler);
        status = new TextView(this);
        status.setTextColor(0xFFFFFFFF);
        status.setBackgroundColor(0xC0000000);
        status.setTextSize(18);
        status.setPadding(24, 16, 24, 16);
        status.setGravity(Gravity.CENTER);
        root.addView(status, new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM));
        warmOverlay = new LinearLayout(this);
        warmOverlay.setOrientation(LinearLayout.VERTICAL);
        warmOverlay.setPadding(12, 8, 12, 8);
        warmOverlay.setBackgroundColor(0xB8000000);
        warmOverlay.setClickable(false);
        warmOverlay.setFocusable(false);
        warmOverlay.setElevation(20);
        warmText = new TextView(this);
        warmText.setTextColor(0xFFFFFFFF);
        warmText.setTextSize(13);
        warmOverlay.addView(warmText, new LinearLayout.LayoutParams(-2, -2));
        warmBar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        warmBar.setMax(1);
        warmOverlay.addView(warmBar, new LinearLayout.LayoutParams(-1, Math.round(5 * getResources().getDisplayMetrics().density)));
        warmOverlay.setVisibility(View.GONE);
        FrameLayout.LayoutParams warmLayout = new FrameLayout.LayoutParams(Math.round(250 * getResources().getDisplayMetrics().density), -2, Gravity.TOP | Gravity.RIGHT);
        warmLayout.setMargins(0, Math.round(14 * getResources().getDisplayMetrics().density), Math.round(14 * getResources().getDisplayMetrics().density), 0);
        root.addView(warmOverlay, warmLayout);
        status.setOnClickListener(view -> {
            if (Build.VERSION.SDK_INT >= 30 && !Environment.isExternalStorageManager()) {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + getPackageName())));
            }
        });
        setContentView(root);
        currentActivity = this;
        /* The native Direct3D 10 renderer: gles, vulkan, vulkan-turnip or vulkan-panvk (a DXVK mode of an
           older build becomes the native Vulkan mode on the same driver). */
        String chosen = getIntent().getStringExtra("renderer");
        renderer = LauncherHooks.rendererMode(chosen);
        /* A renderer the launcher chose but this build does not know is not replaced by another one (the
           launcher's renderer failure policy): the start stops and the launcher offers the next renderer. */
        if (renderer == null && chosen != null && launch != null) {
            launch.rendererFailed("this build has no renderer \"" + chosen + "\"", false);
            return;
        }
        if (renderer == null) renderer = LauncherHooks.rendererMode(portPreferences.getString("renderer", "gles"));
        if (renderer == null) renderer = "gles";
        displayManager = (DisplayManager)getSystemService(DISPLAY_SERVICE);
        if (displayManager != null) displayManager.registerDisplayListener(displayListener, handler);
        applyFrameRate();
        startIfReady();
    }

    private boolean hasEmbeddedAsset(String name) {
        try {
            getAssets().openFd(name).close();
            return true;
        } catch (IOException error) {
            return false;
        }
    }

    /** A stored ZIP the launcher plays in place (Launch sets PORT_MOUNT_GAME, its index, and PORT_MOUNT_FD_GAME, the
     *  archive's descriptor). The game folder is then the archive's sidecar, which holds only the archive's few
     *  compressed files: Bioshock.exe stays in the archive, and the native file layer (files.c, pe_images.c) reads it
     *  there and checks its size and CRC. */
    private static boolean archiveMounted() {
        String index = android.system.Os.getenv("PORT_MOUNT_GAME");
        String descriptor = android.system.Os.getenv("PORT_MOUNT_FD_GAME");
        return index != null && !index.isEmpty() && new File(index).isFile() && descriptor != null && !descriptor.isEmpty();
    }

    private void startIfReady() {
        if (started || patchApplying || !surfaceReady || renderer == null || displayWidth <= 0 || displayHeight <= 0 || displayWidth < displayHeight) return;
        if (fpsLimit() < 1) { refuse("Ожидание поддерживаемой частоты дисплея…"); return; }
        File obbDirectory = getObbDir();
        File game = gameFolder();
        if (!new File(game, "cryostasis.exe").isFile() && !archiveMounted()) {
            refuse("Не найдены данные игры: выберите папку Cryostasis с cryostasis.exe и Data в лаунчере.");
            return;
        }
        File userdata = new File(userdataFolder, userdataProfile);
        if (!userdata.isDirectory() && !userdata.mkdirs()) {
            refuse("Не удалось создать папку пользовательских данных.");
            return;
        }
        SessionLog.begin(this, userdata);
        SessionLog.note(GamepadInput.describe(), null);
        String obbPath = obbDirectory != null ? obbDirectory.getAbsolutePath() : "";
        patchApplying = true;
        status.setText(text("Preparing the game files…", "Подготовка файлов игры…"));
        new Thread(() -> {
            IOException failed = null;
            GameImages prepared = null;
            try {
                gameLayer = prepareFixLayer();
                prepared = prepareGameImages(game);
            } catch (IOException error) {
                failed = error;
            }
            IOException error = failed;
            GameImages images = prepared;
            handler.post(() -> {
                Runnable start = () -> finishStart(userdata, obbPath, error);
                if (error != null) start.run();
                else if (!images.needsWarning(acceptedImages())) warnFixesInFolder(game, start);
                else warnGameImages(images, () -> warnFixesInFolder(game, start));
            });
        }, "game-files").start();
    }

    /** The executable and four libraries from the player's folder or archive; files/images also holds PhysXCore.dll of the APK. */
    private GameImages prepareGameImages(File game) throws IOException {
        String list = readAsset("game-images.txt");
        if (list == null) throw new IOException("game-images.txt is missing");
        File folder = new File(getFilesDir(), "images");
        if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("Cannot create image directory");
        boolean archive = archiveMounted();
        GameImages images = GameImages.prepare(list, name -> {
            byte[] file = archive ? nativeArchiveFile(name) : null;
            return file != null ? file : GameImages.fromFolder(game, name);
        }, GameActivity::nativePrepareImage, folder);
        for (String line : images.details) android.util.Log.w("Cryostasis", "incompatible game file: " + line);
        return images;
    }

    private String acceptedImages() { return getSharedPreferences("game-images", MODE_PRIVATE).getString("accepted", ""); }

    private void warnGameImages(GameImages images, Runnable start) {
        if (isFinishing()) return;
        String names = String.join(", ", images.mismatched);
        new AlertDialog.Builder(this).setCancelable(false)
            .setTitle(text("Incompatible game files", "Несовместимые файлы игры"))
            .setMessage(text("Incompatible game files found: " + names + ". The port is made for Cryostasis 1.02 PhysX (GOG 2.0.0.13), so the game may not work correctly.",
                "Найдены несовместимые файлы игры: " + names + ". Порт рассчитан на Cryostasis 1.02 PhysX (GOG 2.0.0.13), поэтому игра может работать некорректно."))
            .setPositiveButton(text("Continue", "Продолжить"), (dialog, which) -> {
                getSharedPreferences("game-images", MODE_PRIVATE).edit().putString("accepted", images.fingerprint).apply();
                start.run();
            })
            .setNegativeButton(text("Exit", "Выйти"), (dialog, which) -> finish())
            .show();
    }

    private void finishStart(File userdata, String obbPath, IOException patchError) {
        patchApplying = false;
        if (isFinishing()) return;
        if (patchError instanceof GameImages.Missing) {
            refuse(text("A file of the game is missing: " + patchError.getMessage() + ". Copy it from the PC game into the game folder, or choose the game data again in the launcher.",
                "Не хватает файла игры: " + patchError.getMessage() + ". Скопируйте его из игры на ПК в папку игры или выберите данные игры в лаунчере заново."), patchError);
            return;
        }
        if (patchError != null) {
            refuse(text("Cannot prepare the game files: ", "Не удалось подготовить файлы игры: ") + patchError.getMessage(), patchError);
            return;
        }
        if (started || !surfaceReady) return;
        if (launch != null) launch.starting();
        int error;
        File images;
        try {
            images = prepareImages();
            error = nativePortOverlay(gameLayer.getAbsolutePath(), false);
        } catch (IOException failure) {
            refuse(text("Cannot unpack the files of the port: ", "Не удалось распаковать файлы порта: ") + failure.getMessage(), failure);
            return;
        }
        if (error == 0) {
            Display display = currentDisplay();
            error = nativeConfigure(selectedFps(), display != null ? display.getRefreshRate() : 0, 250, 50, false);
        }
        try {
            android.system.Os.setenv("CRYO_USERDATA_STATUS", LauncherHooks.userdataSummary(userdataProfile), true);
            android.system.Os.setenv("CRYO_USERDATA_DETAILS", LauncherHooks.userdataDetails(userdataProfile), true);
            android.system.Os.setenv("CRYO_USERDATA_REDIRECT", LauncherHooks.migratedProfile(userdataProfile) ? "1" : "0", true);
        } catch (android.system.ErrnoException failure) {
            refuse("Cannot configure userdata: " + failure.getMessage(), failure);
            return;
        }
        if (error == 0) error = nativeStart(getAssets(), userdata.getAbsolutePath(), obbPath, images.getAbsolutePath(), renderer, getCacheDir().getAbsolutePath(), false, displayWidth, displayHeight);
        if (error != 0) {
            refuse("Не удалось запустить игровой поток: " + error);
            return;
        }
        started = true;
        applyFrameRate(); // A perf-flags CRYO_FPS_MODE override is loaded by nativeStart.
        fpsOverlay = FpsOverlay.create(this, Launch.option(this, "fps_counter"),
            GameActivity::nativeFrameTimes, () -> renderer, this::fpsLimit, GameActivity::nativeGpuStrings);
        if (fpsOverlay != null) {
            root.addView(fpsOverlay, 1, new FrameLayout.LayoutParams(-1, -1));
            fpsOverlay.start();
        }
        status.setClickable(false);
        status.setText("Загрузка Cryostasis — " + renderer + "…");
        handler.post(progress);
    }

    private final DisplayManager.DisplayListener displayListener = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int displayId) { }
        @Override public void onDisplayRemoved(int displayId) { }
        @Override public void onDisplayChanged(int displayId) {
            Display display = currentDisplay();
            if (display != null && displayId == display.getDisplayId()) handler.post(GameActivity.this::applyFrameRate);
        }
    };

    @Override public void surfaceCreated(SurfaceHolder holder) {
        surfaceReady = true;
        applyFrameRate();
        nativeSurface(holder.getSurface());
        startIfReady();
    }

    @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        displayWidth = width;
        displayHeight = height;
        applyFrameRate();
        nativeSurface(holder.getSurface());
        startIfReady();
    }

    @Override public void surfaceDestroyed(SurfaceHolder holder) {
        surfaceReady = false;
        controls.release();
        if (gamepad != null) gamepad.release(GamepadInput.attached());
        nativeSurface(null);
    }

    @Override protected void onResume() {
        super.onResume();
        activityResumed = true;
        immersive();
        if (portPreferences != null) {
            ((android.hardware.input.InputManager)getSystemService(INPUT_SERVICE)).registerInputDeviceListener(gamepads, handler);
            if (gamepad != null) for (int id : android.view.InputDevice.getDeviceIds()) gamepad.attach(id);
            displayStep.again();
            applyFrameRate();
            updatePowerSnapshot();
            if (!batteryReceiverRegistered) {
                registerReceiver(batteryReceiver, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
                batteryReceiverRegistered = true;
            }
            if (Build.VERSION.SDK_INT >= 34 && screenCaptureCallback == null) {
                Activity.ScreenCaptureCallback callback = () -> nativeMark("screenshot");
                registerScreenCaptureCallback(getMainExecutor(), callback);
                screenCaptureCallback = callback;
            }
            nativeLifeEvent("resume");
            nativePause(inputDialog != null);
            startIfReady();
            inputDevicesChanged();
        }
        if (fpsOverlay != null) fpsOverlay.start();
    }

    @Override protected void onPause() {
        activityResumed = false;
        nativeLifeEvent("pause");
        if (Build.VERSION.SDK_INT >= 34 && screenCaptureCallback != null) {
            unregisterScreenCaptureCallback((Activity.ScreenCaptureCallback)screenCaptureCallback);
            screenCaptureCallback = null;
        }
        if (batteryReceiverRegistered) {
            unregisterReceiver(batteryReceiver);
            batteryReceiverRegistered = false;
        }
        if (inputDialog != null) inputDialog.dismiss();
        if (portPreferences != null)
            ((android.hardware.input.InputManager)getSystemService(INPUT_SERVICE)).unregisterInputDeviceListener(gamepads);
        if (controls != null) controls.release();
        if (gamepad != null) gamepad.release(GamepadInput.attached());
        if (fpsOverlay != null) fpsOverlay.stop();
        nativePause(true);
        super.onPause();
    }

    @Override public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        nativeLifeEvent("trim-memory " + level);
    }

    @Override public void onLowMemory() {
        super.onLowMemory();
        nativeLifeEvent("low-memory");
    }

    @Override protected void onDestroy() {
        if (currentActivity == this) currentActivity = null;
        if (displayManager != null) displayManager.unregisterDisplayListener(displayListener);
        handler.removeCallbacks(progress);
        if (fpsOverlay != null) fpsOverlay.stop();
        settingsIO.shutdown();
        super.onDestroy();
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == 1 && results.length > 0 && results[0] == 0) startIfReady();
    }

    @Override public void onBackPressed() { back(); }

    private void back() {
        // A device BACK key may reach dispatchKeyEvent and OnBackInvoked for the same press.
        if (backDownTime != -1) return;
        long now = android.os.SystemClock.uptimeMillis();
        if (lastBackKeyEventUptime >= 0 && now - lastBackKeyEventUptime < 250) return;
        if (!started) {
            if (launch != null) {
                Launch.openLauncher(this, launch.distribution());
                finish();
            } else {
                super.onBackPressed();
            }
            return;
        }
        if (controls != null && controls.handleBack()) return;
        nativeKey(27, true);
        nativeKey(27, false);
    }

    private final java.util.BitSet keysDown = new java.util.BitSet(256);

    /** A keyboard that is unplugged with a key held never sends its release. */
    private void releaseKeys() {
        for (int vk = keysDown.nextSetBit(0); vk >= 0; vk = keysDown.nextSetBit(vk + 1)) if (started) nativeKey(vk, false);
        keysDown.clear();
    }

    private long backDownTime = -1;
    private long lastBackKeyEventUptime = -1;
    private boolean backConsumed;

    @Override public boolean dispatchGenericMotionEvent(android.view.MotionEvent event) {
        if (started && controls != null && controls.physicalMouse(event)) { lastInputGamepad = false; return true; }
        if (started && gamepad != null && gamepad.motion(event)) { lastInputGamepad = true; return true; }
        return super.dispatchGenericMotionEvent(event);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        int key = event.getKeyCode();
        boolean gamepadSource = GamepadInput.isGamepadEvent(event);
        if (started && gamepad != null && gamepad.key(event)) { lastInputGamepad = true; return true; }
        lastInputGamepad = gamepadSource;
        if (key == KeyEvent.KEYCODE_ENTER) android.util.Log.i("Cryostasis", "[input] dispatch Enter action=" + event.getAction());
        int vk = 0;
        // MotionEvent already delivers these buttons, including on the game's key binding page.
        if (started && (event.isFromSource(InputDevice.SOURCE_MOUSE) || event.isFromSource(InputDevice.SOURCE_MOUSE_RELATIVE)) &&
            (key == KeyEvent.KEYCODE_FORWARD || key == KeyEvent.KEYCODE_BACK)) return true;
        if (key == KeyEvent.KEYCODE_BACK) {
            if (!started) {
                if (event.getAction() == KeyEvent.ACTION_UP) back();
                return true;
            }
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                if (backDownTime != event.getDownTime()) {
                    backDownTime = event.getDownTime();
                    backConsumed = controls != null && controls.handleBack();
                }
                if (!backConsumed) nativeKey(27, true);
                return true;
            }
            if (event.getAction() == KeyEvent.ACTION_UP) {
                if (backDownTime == event.getDownTime()) {
                    if (!backConsumed) nativeKey(27, false);
                    backDownTime = -1;
                    lastBackKeyEventUptime = android.os.SystemClock.uptimeMillis();
                    backConsumed = false;
                }
                return true;
            }
        }
        if (key >= KeyEvent.KEYCODE_A && key <= KeyEvent.KEYCODE_Z) vk = 'A' + key - KeyEvent.KEYCODE_A;
        else if (key >= KeyEvent.KEYCODE_0 && key <= KeyEvent.KEYCODE_9) vk = '0' + key - KeyEvent.KEYCODE_0;
        else if (key >= KeyEvent.KEYCODE_F1 && key <= KeyEvent.KEYCODE_F12) vk = 0x70 + key - KeyEvent.KEYCODE_F1;
        else if (key == KeyEvent.KEYCODE_SPACE) vk = 32;
        else if (key == KeyEvent.KEYCODE_ENTER) vk = 13;
        else if (key == KeyEvent.KEYCODE_GRAVE) vk = 0xC0;
        else if (key == KeyEvent.KEYCODE_TAB) vk = 9;
        else if (key == KeyEvent.KEYCODE_MINUS) vk = 0xBD;
        else if (key == KeyEvent.KEYCODE_PERIOD) vk = 0xBE;
        else if (key == KeyEvent.KEYCODE_DEL) vk = 8;
        else if (key == KeyEvent.KEYCODE_ESCAPE) vk = 27;
        else if (key == KeyEvent.KEYCODE_SHIFT_LEFT) vk = 0xA0;
        else if (key == KeyEvent.KEYCODE_SHIFT_RIGHT) vk = 0xA1;
        else if (key == KeyEvent.KEYCODE_CTRL_LEFT) vk = 0xA2;
        else if (key == KeyEvent.KEYCODE_CTRL_RIGHT) vk = 0xA3;
        else if (key == KeyEvent.KEYCODE_DPAD_LEFT) vk = 0x25;
        else if (key == KeyEvent.KEYCODE_DPAD_UP) vk = 0x26;
        else if (key == KeyEvent.KEYCODE_DPAD_RIGHT) vk = 0x27;
        else if (key == KeyEvent.KEYCODE_DPAD_DOWN) vk = 0x28;
        else if (key >= KeyEvent.KEYCODE_NUMPAD_0 && key <= KeyEvent.KEYCODE_NUMPAD_9) vk = 0x60 + key - KeyEvent.KEYCODE_NUMPAD_0;
        else if (key == KeyEvent.KEYCODE_ALT_LEFT) vk = 0xA4;
        else if (key == KeyEvent.KEYCODE_ALT_RIGHT) vk = 0xA5;
        else if (key == KeyEvent.KEYCODE_PAGE_UP) vk = 0x21;
        else if (key == KeyEvent.KEYCODE_PAGE_DOWN) vk = 0x22;
        else if (key == KeyEvent.KEYCODE_MOVE_END) vk = 0x23;
        else if (key == KeyEvent.KEYCODE_MOVE_HOME) vk = 0x24;
        else if (key == KeyEvent.KEYCODE_INSERT) vk = 0x2D;
        else if (key == KeyEvent.KEYCODE_FORWARD_DEL) vk = 0x2E;
        else if (key == KeyEvent.KEYCODE_CAPS_LOCK) vk = 0x14;
        else if (key == KeyEvent.KEYCODE_NUMPAD_MULTIPLY) vk = 0x6A;
        else if (key == KeyEvent.KEYCODE_NUMPAD_ADD) vk = 0x6B;
        else if (key == KeyEvent.KEYCODE_NUMPAD_SUBTRACT) vk = 0x6D;
        else if (key == KeyEvent.KEYCODE_NUMPAD_DOT) vk = 0x6E;
        else if (key == KeyEvent.KEYCODE_NUMPAD_DIVIDE) vk = 0x6F;
        else if (key == KeyEvent.KEYCODE_NUMPAD_ENTER) vk = 13;
        else if (key == KeyEvent.KEYCODE_SEMICOLON) vk = 0xBA;
        else if (key == KeyEvent.KEYCODE_EQUALS) vk = 0xBB;
        else if (key == KeyEvent.KEYCODE_COMMA) vk = 0xBC;
        else if (key == KeyEvent.KEYCODE_SLASH) vk = 0xBF;
        else if (key == KeyEvent.KEYCODE_LEFT_BRACKET) vk = 0xDB;
        else if (key == KeyEvent.KEYCODE_BACKSLASH) vk = 0xDC;
        else if (key == KeyEvent.KEYCODE_RIGHT_BRACKET) vk = 0xDD;
        else if (key == KeyEvent.KEYCODE_APOSTROPHE) vk = 0xDE;
        if (vk != 0 && (event.getAction() == KeyEvent.ACTION_DOWN || event.getAction() == KeyEvent.ACTION_UP)) {
            keysDown.set(vk, event.getAction() == KeyEvent.ACTION_DOWN);
            nativeKey(vk, event.getAction() == KeyEvent.ACTION_DOWN);
            return true;
        }
        return super.dispatchKeyEvent(event);
    }
}
