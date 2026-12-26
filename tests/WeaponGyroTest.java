package org.cryostasis.port;

public final class WeaponGyroTest {
    private static void check(boolean value,String message) {
        if(!value)throw new AssertionError(message);
    }
    private static void close(float a,float b,String message) {
        if(Math.abs(a-b)>.0001f)throw new AssertionError(message+": "+a+" != "+b);
    }
    public static void main(String[] args) {
        WeaponGesture tap=new WeaponGesture();
        check(tap.down(3,20,30,100,WeaponGesture.RADIAL),"reload down");
        check(!tap.down(4,20,30,110,WeaponGesture.RADIAL),"second pointer cannot steal reload");
        check(tap.up(3,22,31,200,8)==WeaponGesture.TAP,"tap reload");
        WeaponGesture off=new WeaponGesture();
        check(off.down(6,0,0,0,WeaponGesture.OFF),"off mode down");
        check(!off.holdMatured(6,1000),"off mode never opens a weapon picker");
        check(off.up(6,0,0,1000,8)==WeaponGesture.TAP,"off mode still reloads on tap");

        WeaponGesture swipe=new WeaponGesture();
        check(swipe.down(1,0,0,0,WeaponGesture.SWIPE),"swipe down");
        check(swipe.move(1,72,0,32,1.4f)==2,"distance creates two weapon steps");
        check(swipe.up(1,72,0,100,8)==WeaponGesture.SWIPED,"swipe switches only on release");

        WeaponGesture radial=new WeaponGesture();
        check(radial.down(2,0,0,10,WeaponGesture.RADIAL),"radial down");
        check(!radial.holdMatured(2,WeaponGesture.HOLD_MS+9),"hold not mature before threshold");
        check(radial.holdMatured(2,10+WeaponGesture.HOLD_MS),"radial opens at hold threshold");
        check(radial.up(2,40,0,400,8)==WeaponGesture.CHOOSE,"radial release commits");

        WeaponGesture cancel=new WeaponGesture();
        check(cancel.down(5,0,0,0,WeaponGesture.RADIAL),"cancel down");
        cancel.cancel(5);
        check(cancel.up(5,100,0,500,8)==WeaponGesture.NONE,"cancel never reloads or chooses");

        int owned=(1<<0)|(1<<2)|(1<<7);
        int[] slots=WeaponGesture.ownedSlots(owned);
        check(slots.length==3&&slots[0]==0&&slots[1]==2&&slots[2]==7,"owned list excludes missing slots");
        check(WeaponGesture.sector(0,-50,owned,1)==0,"up sector resolves to first owned slot");
        check(WeaponGesture.sector(50,0,owned,1)==2,"right sector resolves among owned slots");
        check(WeaponGesture.sector(0,0,owned,1)==-1,"radial centre cancels selection");
        check(WeaponGesture.sector(20,0,0,1)==-1,"empty inventory has no sector");

        long packed=63L|(11L<<6)|(40L<<54);
        check(WeaponNames.typeForSlot(packed,0)==63&&WeaponNames.typeForSlot(packed,1)==11&&
            WeaponNames.typeForSlot(packed,9)==40&&WeaponNames.typeForSlot(packed,-1)==63,"six-bit weapon type slots");
        check(WeaponNames.name(0,false).equals("Mosin rifle")&&WeaponNames.name(21,true).equals("Пожарный топор"),
            "English and Russian weapon display names");
        check(WeaponNames.name(57,false).equals("Weapon 57")&&WeaponNames.name(57,true).equals("Оружие 57"),
            "unknown type fallback");
        check(WeaponNames.supportsBlock(10)&&WeaponNames.supportsBlock(11)&&WeaponNames.supportsBlock(12)&&
            !WeaponNames.supportsBlock(21)&&!WeaponNames.supportsBlock(8)&&!WeaponNames.supportsBlock(0),
            "script-confirmed fist block behavior drives Alt icon, not the Fire Axe or Valve");

        GyroAim.Delta rot90=GyroAim.integrate(.5f,-.25f,.1f,.01,1,1,false,false);
        GyroAim.Delta rot270=GyroAim.integrate(.5f,-.25f,.1f,.01,3,1,false,false);
        check(rot90.yaw<0&&rot90.pitch<0,"90-degree landscape axis signs");
        check(rot270.yaw>0&&rot270.pitch>0,"270-degree landscape axis signs");
        // Landscape device axes follow BioShock exactly for both sensorLandscape rotations.
        check(GyroAim.integrate(-1,0,0,.01,1,1,false,false).yaw>0&&
            GyroAim.integrate(1,0,0,.01,3,1,false,false).yaw>0,"rightward turn in both landscape rotations");
        check(GyroAim.integrate(1,1,1,0,1,1,false,false).yaw==0,"invalid timestamp interval is ignored");
        check(GyroAim.integrate(.001f,.001f,0,.01,1,1,false,false).yaw==0,"dead zone suppresses drift");
        check(GyroMode.wanted(true,2,false,true),"firing mode follows the live trigger");
        check(!GyroMode.wanted(true,2,false,false),"firing mode stops on trigger release");
        check(GyroMode.wanted(false,1,true,true)==false,"disabled gyro stays off");
        check(GyroMode.wanted(true,0,true,false),"aiming mode follows game aim state");
        check(!GyroMode.wanted(true,0,false,true),"aiming mode ignores fire by itself");
        check(GyroMode.wanted(true,1,false,false),"always mode ignores aim and trigger");
        check(GyroMode.wanted(true,2,false,true),"firing mode follows held-trigger window");
        check(!GyroMode.wanted(true,2,true,false),"firing mode ignores aim when trigger released");
        GyroAim.Delta inverted=GyroAim.integrate(.5f,-.25f,0,.01,1,2,true,true);
        close(inverted.yaw,-rot90.yaw*2,"gyro sensitivity and X inversion");
        close(inverted.pitch,-rot90.pitch*2,"gyro sensitivity and Y inversion");
        System.out.println("PASS reload gesture state, owned sectors, weapon type labels, and gyro axes");
    }
}
