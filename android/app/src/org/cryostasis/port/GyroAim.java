package org.cryostasis.port;

/**
 * Pure angular mapping for gyro aim; sensor lifecycle belongs to GameControls. The result is a mouse move in
 * degrees: yaw is positive to the right, pitch is positive down. Axis mapping follows BioShock's
 * Surface-rotation mapping so all four rotations preserve the same physical direction.
 */
final class GyroAim {
    static final class Delta {
        final float yaw, pitch;
        Delta(float yaw, float pitch) { this.yaw=yaw;this.pitch=pitch; }
    }
    private GyroAim() { }

    static Delta integrate(float x,float y,float z,double dt,int rotation,float sensitivity,
                           boolean invertX,boolean invertY) {
        if(!Float.isFinite(x)||!Float.isFinite(y)||!Float.isFinite(z)||!Double.isFinite(dt)||
            dt<=0||dt>.1||!Float.isFinite(sensitivity)||sensitivity<=0)return new Delta(0,0);
        float yawRate,pitchRate;
        switch(rotation) {
        // Match BioShock: 0 = y / x, 90 = -x / y, 180 = -y / -x, 270 = x / -y.
        case 1:yawRate=-x;pitchRate=y;break;
        case 2:yawRate=-y;pitchRate=-x;break;
        case 3:yawRate=x;pitchRate=-y;break;
        default:yawRate=y;pitchRate=x;break;
        }
        float yaw=deadZone(yawRate,dt)*sensitivity;
        float pitch=deadZone(pitchRate,dt)*sensitivity;
        return new Delta(invertX?-yaw:yaw,invertY?-pitch:pitch);
    }

    private static float deadZone(float rate,double dt) {
        float degrees=(float)(rate*180/Math.PI*dt),dead=(float)(.4*dt);
        return Math.copySign(Math.min(25,Math.max(0,Math.abs(degrees)-dead)),degrees);
    }
}
