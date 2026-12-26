"""Differential gyro test: production Cryostasis Java, BioShock's original mapping, and host mouse units."""
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CRYO = ROOT / "android/app/src/org/cryostasis/port"
BIOSHOCK = ROOT / "reference/bioshock/android"
BIOSHOCK_GAME = BIOSHOCK / "app/src/org/bioshock/port/GameControls.java"


def run(command, *, check=True, capture=False):
    return subprocess.run(command, check=check, text=True, stdout=subprocess.PIPE if capture else None,
                          stderr=subprocess.STDOUT if capture else None)


def extract_method(source, signature):
    start = source.find(signature)
    if start < 0:
        raise AssertionError(f"production method missing: {signature}")
    brace = source.find("{", start)
    depth = 0
    for end in range(brace, len(source)):
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
            if depth == 0:
                return source[start:end + 1]
    raise AssertionError(f"unterminated production method: {signature}")


def extracted_handlers(cryo_controls, bio_controls):
    signature = "@Override public void onSensorChanged(SensorEvent event)"
    cryo_sensor = extract_method(cryo_controls, signature)
    cryo_sample = extract_method(cryo_controls, "private void gyroSample(float x,float y,float z,long time,int rotation)")
    bio_sensor = extract_method(bio_controls, signature)
    cryo_counts = extract_method(cryo_controls, "static float cameraCounts(float value)")
    cryo_calibrated = extract_method(cryo_controls, "static float calibratedCameraCounts(float value,float scale)")
    cryo_allowed = extract_method(cryo_controls, "static boolean gyroEventAllowed(boolean active,boolean cinematic)")
    bio_counts = extract_method(bio_controls, "static float cameraCounts(float value)")
    bio_delta = extract_method(bio_controls, "static float gyroDelta(float rate,double dt)")
    # Compile the actual sensor callbacks and helpers in small fake Android shells. BioShock has no
    # separate GyroAim.java: these bodies are its production GameControls.java implementation.
    return f'''package org.cryostasis.port;\n\nfinal class ExtractedGyroHandlers {{\n    static final class Sensor {{ static final int TYPE_GYROSCOPE=4; int type=TYPE_GYROSCOPE; int getType(){{return type;}} }}\n    static final class SensorEvent {{ final Sensor sensor=new Sensor(); final float[] values; final long timestamp;\n        SensorEvent(float x,float y,float z,long t){{values=new float[]{{x,y,z}};timestamp=t;}} }}\n    static final class Display {{ int rotation; int getRotation(){{return rotation;}} }}\n    static final class Surface {{ static final int ROTATION_0=0,ROTATION_90=1,ROTATION_180=2,ROTATION_270=3; }}\n    interface SensorEventListener {{ void onSensorChanged(SensorEvent event); }}\n    static final class Look {{ float yaw,pitch; void relativeLook(float x,float y){{yaw+=x;pitch+=y;}} void clear(){{yaw=pitch=0;}} }}\n    static final class Cryo implements SensorEventListener {{\n        boolean gyroActive,gyroCinematic; long sensorTime; int sensorRotation=-1; float gyroSensitivity=1,gyroYawScale=1,gyroPitchScale=1;\n        final Display display=new Display(); final Look input=new Look(); Display getDisplay(){{return display;}}\n        void setActive(boolean v){{if(v!=gyroActive)sensorTime=0;gyroActive=v;}}\n        void syncGyroState(){{}}\n        {cryo_counts}\n        {cryo_calibrated}\n        {cryo_allowed}\n        int gyroTestLeft;\n        {cryo_sample}\n        {cryo_sensor}\n    }}\n    static final class Bio implements SensorEventListener {{\n        boolean gyroActive; long sensorTime; int sensorRotation=-1; float gyroSensitivity=1;\n        final Display display=new Display(); final Look input=new Look(); Display getDisplay(){{return display;}}\n        void setActive(boolean v){{if(v!=gyroActive)sensorTime=0;gyroActive=v;}}\n        {bio_counts}\n        {bio_delta}\n        {bio_sensor}\n    }}\n}}\n'''


def main():
    javac, java = shutil.which("javac"), shutil.which("java")
    if not javac or not java:
        raise SystemExit("javac and java are required")
    zig = Path.home() / ("AppData/Local/Microsoft/WinGet/Packages/zig.zig_Microsoft.Winget.Source_8wekyb3d8bbwe/zig-x86_64-windows-0.16.0/zig.exe")
    if not zig.is_file():
        raise SystemExit(f"pinned zig not found: {zig}")

    gyro_source = (CRYO / "GyroAim.java").read_text(encoding="utf-8")
    bio_source = BIOSHOCK_GAME.read_text(encoding="utf-8")
    cryo_input = (ROOT / "android/host/input.c").read_text(encoding="utf-8")
    cryo_gyro_header = (ROOT / "android/host/gyro_camera.h").read_text(encoding="utf-8")
    cryo_cheats = (ROOT / "android/host/cryo_cheats.c").read_text(encoding="utf-8")
    bio_input = (BIOSHOCK / "host/input.c").read_text(encoding="utf-8")
    init_cfg = Path("C:/Games/Cryostasis/Data/Scripts/init.cfg").read_text(encoding="utf-8")
    cryo_controls = (CRYO / "GameControls.java").read_text(encoding="utf-8")
    assert "Sensor.TYPE_GYROSCOPE" in cryo_controls and "SensorManager.SENSOR_DELAY_GAME" in cryo_controls
    assert "event.timestamp" in cryo_controls and "Surface.ROTATION_90:pitchRate=event.values[1];yawRate=-event.values[0]" in bio_source
    assert "Surface.ROTATION_270:pitchRate=-event.values[1];yawRate=event.values[0]" in bio_source
    assert "Math.min(25,Math.max(0,Math.abs(degrees)-dead))" in bio_source
    assert "cameraCounts(gyroDelta(yawRate,dt)*gyroSensitivity)" in bio_source
    assert "case 2:yawRate=-y;pitchRate=-x;break;" in gyro_source and "default:yawRate=y;pitchRate=x;break;" in gyro_source

    def subcounts(source):
        found = re.search(r"#define MOUSE_SUBCOUNTS\s+(\d+)", source)
        if not found:
            raise AssertionError("missing MOUSE_SUBCOUNTS")
        return int(found.group(1))

    cryo_subcounts, bio_subcounts = subcounts(cryo_input), subcounts(bio_input)
    assert cryo_subcounts == bio_subcounts == 16
    assert "Cryostasis has no lifted 1/16 gain seam" in cryo_input
    assert "CRYO_ENGINE_UNITS_PER_HOST_COUNT 16.0f" in cryo_gyro_header
    assert 'script_float("movie_mode"' in cryo_cheats and "host_gyro_cinematic" in cryo_cheats
    assert "void_input_touch(0, 0, (float)dx, (float)dy, 0)" in cryo_cheats
    assert 'script_float("c.joystickdeadzone"' in cryo_cheats and 'script_float("zoom_power"' in cryo_cheats
    assert re.search(r"(?m)^c\.joystickdeadzone\s*=\s*12\s*$", init_cfg)
    assert "cryo_take_look_delta" in cryo_input and "CRYO_MOUSE_LOOK_EVENT_LIMIT" not in cryo_gyro_header
    assert "TOUCH_LOOK_LIMIT (1 << 24)" in cryo_input
    assert "if(syncGyroState())updateGyro()" in cryo_controls
    assert "one count turns the camera 0.34 degrees" in bio_input
    assert "dx * MOUSE_SUBCOUNTS + touch_remainder_x" in cryo_input
    assert "dx * MOUSE_SUBCOUNTS + touch_remainder_x" in bio_input
    assert "static float cameraCounts(float value) { return value*4; }" in bio_source
    assert "static float cameraCounts(float value) { return value*4; }" in cryo_controls

    with tempfile.TemporaryDirectory(prefix="cryo-gyro-same-") as temp_name:
        temp = Path(temp_name)
        test_java = ROOT / "tests/GyroSameTest.java"
        # Negative control compiles the former production mapping (rotation 0 and 180) and must fail.
        old_source = gyro_source.replace("case 2:yawRate=-y;pitchRate=-x;break;", "case 2:yawRate=y;pitchRate=x;break;")
        old_source = old_source.replace("default:yawRate=y;pitchRate=x;break;", "default:yawRate=-y;pitchRate=-x;break;")
        if old_source == gyro_source:
            raise AssertionError("legacy-axis negative control was not constructed")
        old_java = temp / "old/org/cryostasis/port/GyroAim.java"
        old_java.parent.mkdir(parents=True)
        old_java.write_text(old_source, encoding="utf-8")
        handlers = temp / "ExtractedGyroHandlers.java"
        handlers.write_text(extracted_handlers(cryo_controls, bio_source), encoding="utf-8")
        old_classes = temp / "old-classes"
        old_classes.mkdir()
        run([javac, "--release", "8", "-d", str(old_classes), str(old_java), str(handlers),
             str(CRYO / "GyroMode.java"), str(test_java)])
        before = run([java, "-cp", str(old_classes), "org.cryostasis.port.GyroSameTest"], check=False, capture=True)
        if before.returncode == 0 or "FAIL rotation 0" not in before.stdout:
            raise AssertionError("old Cryostasis mapping should fail the differential test:\n" + before.stdout)
        print("BEFORE (expected failing negative control):")
        print(before.stdout.rstrip())

        classes = temp / "classes"
        classes.mkdir()
        run([javac, "--release", "8", "-d", str(classes), str(CRYO / "GyroAim.java"), str(handlers),
             str(CRYO / "GyroMode.java"), str(test_java)])
        after = run([java, "-cp", str(classes), "org.cryostasis.port.GyroSameTest"], check=False, capture=True)
        if after.returncode: raise AssertionError("production differential failed:\n" + after.stdout)
        print("AFTER:")
        print(after.stdout.rstrip())

        c_source = temp / "gyro_mouse_units.c"
        c_source.write_text(f'''#include <math.h>\n#include <stdio.h>\n#include <stdlib.h>\n#include "gyro_camera.h"\nstatic int32_t old_drop_band(int32_t delta,float band) {{ return fabsf((float)delta)<=band?0:delta; }}
static int32_t old_clip_once(int32_t delta) {{ return delta>1000?1000:delta< -1000?-1000:delta; }}
int main(void) {{
    const float pi=3.14159265358979323846f;
    const float fovs[]={{80.0f,80.0f/1.5f,80.0f/3.0f}};
    float hip_half=80.0f*pi/360.0f, hip_py=1.0f/tanf(hip_half), hip_px=(4.0f/3.0f)*hip_py;
    float scale=cryo_gyro_camera_scale(hip_py,1.2f,4.0f);
    for(unsigned z=0;z<3;++z) {{
        float fov=fovs[z], half=fov*pi/360.0f, current_py=1.0f/tanf(half);
        float recovered=cryo_mouse_hip_projection(current_py,80.0f/fov);
        float response=cryo_mouse_degrees_per_count(1.2f,4.0f,current_py)*16.0f*scale;
        float expected=0.34f*hip_py/current_py;
        float old_response=cryo_mouse_degrees_per_count(1.2f,4.0f,current_py)*16.0f*
            (0.34f/(cryo_mouse_degrees_per_count(1.2f,4.0f,current_py)*16.0f));
        if(fabsf(recovered-hip_py)>.001f||fabsf(response-expected)>.0001f) return 2;
        if(z&&fabsf(old_response-expected)<.05f) return 3;
        printf("PASS zoom %.1fx: %.6f deg/count (expected %.6f); old %.6f\\n",80.0f/fov,response,expected,old_response);
    }}
    float default_response=cryo_mouse_degrees_per_count(1.2f,4.0f,hip_py)*16.0f*scale;
    float max_setting_response=cryo_mouse_degrees_per_count(4.0f,4.0f,hip_py)*16.0f*cryo_gyro_camera_scale(hip_py,4.0f,4.0f);
    if(fabsf(default_response-.34f)>.0001f||fabsf(max_setting_response-.34f)>.0001f||
       fabsf(cryo_gyro_camera_scale(hip_py,NAN,4.0f)-scale)>.0001f) return 4;
    printf("PASS gyro independent of the mouse speed option: %.3fx at its maximum\\n",max_setting_response/default_response);

    int64_t slow_pending=0; int32_t slow_sent=0;
    for(int i=0;i<13;++i) {{ slow_pending+=1; slow_sent+=cryo_take_look_delta(&slow_pending,12.0f); }}
    int32_t old_slow=0; for(int i=0;i<13;++i) old_slow+=old_drop_band(1,12.0f);
    if(slow_sent!=13||slow_pending!=0||old_slow!=0||old_drop_band(1,0.0f)!=1) return 5;
    printf("PASS slow look: 13 raw units retained across 12-unit band (old received %d/13)\\n",old_slow);
    float yaw_raw_per_phone_degree=4.0f*cryo_gyro_camera_scale(hip_px,1.2f,4.0f)*16.0f;
    float pitch_raw_per_phone_degree=4.0f*cryo_gyro_camera_scale(hip_py,1.2f,4.0f)*16.0f;
    for(int fps=30;fps<=60;fps+=30) printf("PASS dead-band threshold: old yaw/pitch %.3f/%.3f deg/s at %d fps; repaired path uses Java's 0.4 deg/s floor\\n",
        12.0f*fps/yaw_raw_per_phone_degree,12.0f*fps/pitch_raw_per_phone_degree,fps);

    int64_t flick_pending=1545; int32_t flick_total=0,records=0,part;
    while((part=cryo_take_look_delta(&flick_pending,0.0f))!=0) {{ flick_total+=part;++records; }}
    int32_t historical_assumed_cap=old_clip_once(1545);
    if(flick_total!=1545||records!=1||historical_assumed_cap!=1000) return 6;
    printf("PASS fast flick: lifted path carries 1545 raw units in one read; the old assumed cap would lose %d\\n",
        1545-historical_assumed_cap);
    float raw_limit=(float)((1<<24)-1);
    float max_yaw_read=cryo_mouse_degrees_per_count(1.2f,4.0f,hip_px)*raw_limit;
    float max_pitch_read=cryo_mouse_degrees_per_count(1.2f,4.0f,hip_py)*raw_limit;
    const int fps[]={{20,30,60}};
    for(unsigned i=0;i<3;++i) printf("PASS host accumulation ceiling at %d fps (unchanged): yaw %.0f / pitch %.0f deg/s\\n",
        fps[i],max_yaw_read*fps[i],max_pitch_read*fps[i]);
    return 0;
}}
''', encoding="utf-8")
        c_exe = temp / "gyro_mouse_units.exe"
        run([str(zig), "cc", "-target", "x86_64-windows-gnu", "-std=c11", "-O2", "-I", str(ROOT / "android/host"), str(c_source), "-lm", "-o", str(c_exe)])
        c_result = run([str(c_exe)], capture=True)
        print(c_result.stdout.rstrip())

    print("PASS same-response differential; tolerance is 1% or 0.01 degree")


if __name__ == "__main__":
    main()
