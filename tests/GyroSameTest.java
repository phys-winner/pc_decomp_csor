package org.cryostasis.port;

/** Differential fixtures invoke both production onSensorChanged bodies with the same synthetic events. */
public final class GyroSameTest {
    private static final class Sample {
        final long timeNs;
        final float x, y, z;
        final int rotation;
        final boolean active;
        Sample(long timeNs, float x, float y, float z, int rotation, boolean active) {
            this.timeNs = timeNs; this.x = x; this.y = y; this.z = z;
            this.rotation = rotation; this.active = active;
        }
    }

    private static final class Result { double yaw, pitch; }

    private static Result[] runCryo(Sample[] samples, float sensitivity, float mouseSpeed, float zoom) {
        ExtractedGyroHandlers.Cryo handler = new ExtractedGyroHandlers.Cryo();
        handler.gyroSensitivity = sensitivity;
        float half = (float)Math.toRadians(40.0 / zoom), hipHalf = half * zoom;
        handler.gyroYawScale = calibratedScale((4.0 / 3.0) / Math.tan(hipHalf));
        handler.gyroPitchScale = calibratedScale(1.0 / Math.tan(hipHalf));
        Result[] out = new Result[samples.length];
        for (int i = 0; i < samples.length; ++i) {
            Sample s = samples[i]; handler.setActive(s.active); handler.display.rotation = s.rotation;
            handler.input.clear();
            handler.onSensorChanged(new ExtractedGyroHandlers.SensorEvent(s.x, s.y, s.z, s.timeNs));
            out[i] = new Result(); out[i].yaw = handler.input.yaw; out[i].pitch = handler.input.pitch;
        }
        return out;
    }

    private static Result[] runBio(Sample[] samples, float sensitivity) {
        ExtractedGyroHandlers.Bio handler = new ExtractedGyroHandlers.Bio();
        handler.gyroSensitivity = sensitivity;
        Result[] out = new Result[samples.length];
        for (int i = 0; i < samples.length; ++i) {
            Sample s = samples[i]; handler.setActive(s.active); handler.display.rotation = s.rotation;
            handler.input.clear();
            handler.onSensorChanged(new ExtractedGyroHandlers.SensorEvent(s.x, s.y, s.z, s.timeNs));
            out[i] = new Result(); out[i].yaw = handler.input.yaw; out[i].pitch = handler.input.pitch;
        }
        return out;
    }

    private static float calibratedScale(double hipProjection) {
        double gain = 1.2 + 0.02;
        double engineDegreesPerCount = gain * .03 * 180.0 / Math.PI / (300.0 * hipProjection);
        return (float)(0.34 / (engineDegreesPerCount * 16.0));
    }

    private static void compare(String name, Sample[] samples, float sensitivity) {
        compare(name, samples, sensitivity, 1.2f, 1.0f);
    }

    private static void compare(String name, Sample[] samples, float sensitivity, float mouseSpeed, float zoom) {
        Result[] a = runCryo(samples, sensitivity, mouseSpeed, zoom), b = runBio(samples, sensitivity);
        double yawA = 0, pitchA = 0, yawB = 0, pitchB = 0;
        int errors = 0;
        // BioShock's mouse sensitivity and FOVScale remain in the native path; calibration only anchors hip/default.
        double half = Math.toRadians(40.0 / zoom), hipHalf = half * zoom;
        double projectionX = (4.0 / 3.0) / Math.tan(half), projectionY = 1.0 / Math.tan(half);
        double hipProjectionX = (4.0 / 3.0) / Math.tan(hipHalf), hipProjectionY = 1.0 / Math.tan(hipHalf);
        double gain = Math.min(mouseSpeed, 4.0) + .02;
        double engineDegX = gain * .03 * 16.0 * 180.0 / Math.PI / (300.0 * projectionX);
        double engineDegY = gain * .03 * 16.0 * 180.0 / Math.PI / (300.0 * projectionY);
        double nativeFactor = gain / 1.22 * hipProjectionX / projectionX;
        double bioDegreesPerCount = .34 * nativeFactor;
        for (int i = 0; i < samples.length; ++i) {
            yawA += a[i].yaw; pitchA += a[i].pitch; yawB += b[i].yaw; pitchB += b[i].pitch;
            if (Math.abs(a[i].yaw * engineDegX - b[i].yaw * bioDegreesPerCount) > .0001 ||
                Math.abs(a[i].pitch * engineDegY - b[i].pitch * bioDegreesPerCount) > .0001) ++errors;
        }
        double viewA = yawA * engineDegX, viewB = yawB * bioDegreesPerCount;
        if (errors != 0 || Math.abs(viewA - viewB) > Math.max(Math.abs(viewB) * .01, .01)) {
            System.out.printf(java.util.Locale.ROOT,
                "FAIL %-20s mismatchedSamples=%d CryoView=%.6f BioView=%.6f deg%n", name, errors, viewA, viewB);
            throw new AssertionError(name + " differs");
        }
        System.out.printf(java.util.Locale.ROOT, "PASS %-20s yaw=%.6f pitch=%.6f viewYaw=%.6f deg%n",
            name, yawB, pitchB, viewB);
    }

    private static Sample[] constantTurn(int rotation, float x, float y, float z, int n, long stepNs) {
        Sample[] out = new Sample[n];
        for (int i = 0; i < n; ++i) out[i] = new Sample((i + 1L) * stepNs, x, y, z, rotation, true);
        return out;
    }

    private static boolean bioWanted(int mode, boolean firing, boolean aiming) {
        return mode == 2 || (mode == 1 && firing) || (mode == 3 && aiming) || (mode == 4 && (firing || aiming));
    }

    public static void main(String[] args) {
        compare("slow turn", constantTurn(1, -.4f, .2f, .1f, 50, 20_000_000L), 1);
        compare("fast flick", constantTurn(3, 8f, -3f, 1f, 3, 20_000_000L), 1);
        compare("noise at rest", constantTurn(1, .001f, -.001f, .001f, 20, 10_000_000L), 1);
        compare("rotation 90", constantTurn(1, -.8f, .25f, 0, 17, 12_000_000L), 1);
        compare("rotation 270", constantTurn(3, .8f, -.25f, 0, 17, 12_000_000L), 1);
        compare("rotation 0", constantTurn(0, .8f, -.25f, 0, 17, 12_000_000L), 1);
        compare("rotation 180", constantTurn(2, -.8f, .25f, 0, 17, 12_000_000L), 1);

        Sample[] uneven = { new Sample(10_000_000L, -.8f,.1f,0,1,true), new Sample(15_000_000L, -.8f,.1f,0,1,true),
            new Sample(40_000_000L, -.8f,.1f,0,1,true), new Sample(110_000_000L, -.8f,.1f,0,1,true) };
        compare("uneven time steps", uneven, 1);
        Sample[] gap = { new Sample(10_000_000L, -.8f,0,0,1,true), new Sample(30_000_000L, -.8f,0,0,1,true),
            new Sample(530_000_000L, -.8f,0,0,1,true), new Sample(550_000_000L, -.8f,0,0,1,true) };
        compare("0.5 s gap", gap, 1);
        Sample[] midAim = { new Sample(10_000_000L, -.8f,0,0,1,false), new Sample(30_000_000L, -.8f,0,0,1,false),
            new Sample(50_000_000L, -.8f,0,0,1,true), new Sample(70_000_000L, -.8f,0,0,1,true) };
        compare("switch on mid-aim", midAim, 1);
        compare("sensitivity 0.1", constantTurn(1, -.4f,.2f,0,50,20_000_000L), .1f);
        compare("sensitivity 5", constantTurn(1, -.4f,.2f,0,50,20_000_000L), 5);
        compare("mouse sens min", constantTurn(1,-.4f,.2f,0,50,20_000_000L),1,.01f,1);
        compare("mouse sens max", constantTurn(1,-.4f,.2f,0,50,20_000_000L),1,4,1);
        compare("iron-sight zoom", constantTurn(1,-.4f,.2f,0,50,20_000_000L),1,1.2f,1.5f);
        compare("scope zoom", constantTurn(1,-.4f,.2f,0,50,20_000_000L),1,1.2f,3);

        ExtractedGyroHandlers.Cryo cutscene = new ExtractedGyroHandlers.Cryo();
        cutscene.setActive(true); cutscene.gyroCinematic=true; cutscene.display.rotation=1;
        cutscene.onSensorChanged(new ExtractedGyroHandlers.SensorEvent(-1,0,0,10_000_000L));
        cutscene.onSensorChanged(new ExtractedGyroHandlers.SensorEvent(-1,0,0,30_000_000L));
        if (cutscene.input.yaw!=0 || cutscene.input.pitch!=0 || GyroMode.wanted(true,GyroMode.ALWAYS,false,false,true))
            throw new AssertionError("movie_mode must suppress gyro camera input");
        System.out.println("PASS movie_mode cutscene gate: no gyro input while cinematic");

        boolean[][] states = { {false,false}, {true,false}, {false,true}, {true,true} };
        for (boolean[] state : states) {
            if (GyroMode.wanted(true, GyroMode.AIMING, state[1], state[0]) != bioWanted(3, state[0], state[1]) ||
                GyroMode.wanted(true, GyroMode.ALWAYS, state[1], state[0]) != bioWanted(2, state[0], state[1]) ||
                GyroMode.wanted(true, GyroMode.FIRING, state[1], state[0]) != bioWanted(1, state[0], state[1]))
                throw new AssertionError("aim/fire/always mode differs");
        }
        if (GyroMode.wanted(false, GyroMode.ALWAYS, true, true) ||
            GyroMode.wanted(true, GyroMode.ALWAYS, true, true, true)) throw new AssertionError("off/cinematic must stay off");
        System.out.println("PASS mode changes: Cryo aim/always/fire map to BioShock 3/2/1; off maps to 0");
    }
}
