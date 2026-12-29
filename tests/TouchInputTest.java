package org.cryostasis.port;

public final class TouchInputTest {
    private static final class Capture implements TouchInput.Sink {
        float moveX, moveY, lookX, lookY;
        int held;
        int submits;
        boolean gyro;
        @Override public void submit(float mx, float my, float lx, float ly, int mask, boolean sensor) {
            moveX=mx;moveY=my;lookX=lx;lookY=ly;held=mask;gyro=sensor;++submits;
        }
        @Override public boolean stick(float x,float y) { return true; }
        @Override public void reset() { moveX=moveY=lookX=lookY=0;held=0; }
    }

    private static void check(boolean condition,String message) {
        if(!condition)throw new AssertionError(message);
    }

    /** Finger look is calibrated per axis; the gyro brings its own calibration and the stick has none. */
    private static void lookScale() {
        Capture capture=new Capture();TouchInput input=new TouchInput(capture);input.configure(60,1,1,true);
        input.lookScale(2,.5f);
        input.down(1,100,100,0,TouchInput.LOOK,-1);input.move(1,110,120);
        check(!capture.gyro,"finger look permits aim assist");
        check(Math.abs(capture.lookX-20)<.001f&&Math.abs(capture.lookY+10)<.001f,"look scale per axis with inverted Y");
        input.down(2,200,100,0,TouchInput.MOVEMENT,0);input.move(2,260,100,10);input.latch(TouchInput.FIRE,true);
        input.relativeLook(10,10);
        check(capture.gyro && capture.moveX > 0 && capture.held == TouchInput.FIRE,"gyro keeps movement and fire");
        check(Math.abs(capture.lookX-10)<.001f&&Math.abs(capture.lookY+10)<.001f,"the gyro is not scaled twice");
        input.lookScale(Float.NaN,1000);input.move(1,120,121);
        check(!capture.gyro,"gyro marker does not leak into the next swipe");
        check(Math.abs(capture.lookX-10)<.001f&&Math.abs(capture.lookY+6)<.001f,"unusable scales are bounded");
    }

    private static void gaugeTests() {
        check(GaugeZone.hit(120,860,2000,1000,86),"default dial centre uses screen-height fractions");
        check(!GaugeZone.hit(250,860,2000,1000,86),"outside the dial circle must miss");
        check(GaugeZone.hit(120,527,1000,1000,50),"launcher centre percent must move the target");
        check(GaugeZone.hit(51,100,1000,200,50),"minimum 28 dp target radius");
        check(!GaugeZone.hit(54,100,1000,200,50),"minimum target radius must remain bounded");
        check(GaugeGesture.up(0,0,2,2,1000,1100,8)==GaugeGesture.TAP,"short stationary gauge contact is a tap");
        check(GaugeGesture.move(0,0,9,0,1000,1010,8)==GaugeGesture.PROMOTE,"crossing touch slop promotes immediately");
        check(GaugeGesture.move(0,0,0,0,1000,1250,8)==GaugeGesture.PROMOTE,"250 ms hold promotes immediately");
        Capture capture=new Capture();TouchInput input=new TouchInput(capture);input.configure(60,1,1,false);
        input.down(1,100,100,0,TouchInput.MOVEMENT,0);input.move(1,160,100,10);
        float move=input.moveX();input.pulse(TouchInput.HEAL);
        check(input.moving()&&input.moveX()==move&&input.held()==0,"a second gauge tap must not disturb a walking finger");
        input.down(2,300,200,0,TouchInput.LOOK,20);input.move(2,315,200,30);
        check(input.moving()&&Math.abs(capture.lookX)>0,"a gauge pulse must coexist with an independent look contact");
        input.pulse(TouchInput.HEAL);
        check(input.moving()&&input.looking()&&input.moveX()==move,"a gauge pulse must not cancel a look finger");
        input.cancel();
    }

    private static void pauseGestureTests() {
        check(PauseGesture.HOLD_MS==450,"QA hold uses the reference port's 450 ms long press");
        PauseGesture gesture=new PauseGesture();
        check(gesture.down(1)&&gesture.pressed(),"pause contact starts pressed state");
        check(gesture.up(1,true)==PauseGesture.PAUSE&&!gesture.pressed(),"early lift immediately requests pause");
        check(gesture.down(2)&&gesture.hold(2),"long press matures once when QA is enabled");
        check(!gesture.hold(2)&&gesture.up(2,true)==PauseGesture.NONE,"long press opens QA without also pausing");
        check(gesture.down(3),"new contact after long press");gesture.move(3,false);
        check(!gesture.pressed()&&gesture.up(3,true)==PauseGesture.NONE,"slide off cancels even if finger returns");
        check(gesture.down(4),"slide-off contact reset");gesture.move(4,false);
        check(!gesture.hold(4)&&gesture.up(4,false)==PauseGesture.NONE,"slide off before timeout cancels QA and pause");
        check(gesture.down(5)&&gesture.up(99,true)==PauseGesture.NONE&&gesture.pressed(),"other pointer cannot release pause");
        gesture.cancel();
    }

    private static void crouchTests() {
        Capture capture=new Capture();TouchInput input=new TouchInput(capture);
        input.toggle(TouchInput.DUCK);
        check(input.latched(TouchInput.DUCK)&&(input.held()&TouchInput.DUCK)!=0,"first crouch tap latches crouched state");
        input.toggle(TouchInput.DUCK);
        check(!input.latched(TouchInput.DUCK)&&(input.held()&TouchInput.DUCK)==0,"next crouch tap stands up");
        input.toggle(TouchInput.DUCK);input.cancel();
        check(!input.latched(TouchInput.DUCK),"cancel/level transition clears touch crouch");
    }

    private static void idleFadeTests() {
        TouchIdleFade fade=new TouchIdleFade(1000);
        check(fade.alpha(15999,true)==1,"buttons stay visible through 15 seconds");
        check(fade.alpha(16000,true)==1&&fade.animating(16000),"fade starts at the 15 second deadline");
        check(Math.abs(fade.alpha(16300,true)-.6f)<.01f,"fade interpolates over 600 ms");
        check(Math.abs(fade.alpha(16600,true)-.2f)<.01f&&!fade.animating(16600),"idle alpha settles at 20 percent without animation");
        fade.touched(16601);
        check(fade.alpha(16601,true)==1,"any touch restores opacity immediately");
        check(fade.alpha(40000,true,false)==1,"disabled preference never fades the controls");
        check(fade.alpha(40000,false)==1,"editor, pie, hint or held contact blocks fading");
    }

    private static void layoutDefaultTests() {
        float w=2424,h=1080,d=2.625f,ui=1.5f;
        int[] ids={TouchLayout.FIRE,TouchLayout.ALT,TouchLayout.JUMP,TouchLayout.DUCK,TouchLayout.USE,
            TouchLayout.WEAPON,TouchLayout.AIM};
        float[] dx={140,48,140,48,230,230,320},dy={142,156,50,80,218,128,142};
        float[] sizes={92,68,70,62,62,68,62};
        for(int i=0;i<ids.length;++i) {
            int id=ids[i];float[] at=TouchLayout.anchor(id,0,0,w,h,d,1,false);
            float fromX=TouchLayout.CORNER[id]==TouchLayout.TOP_RIGHT||TouchLayout.CORNER[id]==TouchLayout.BOTTOM_RIGHT?
                (w-at[0])/d:at[0]/d;
            float fromY=TouchLayout.CORNER[id]==TouchLayout.TOP_RIGHT||TouchLayout.CORNER[id]==TouchLayout.TOP_LEFT?
                at[1]/d:(h-at[1])/d;
            check(Math.abs(fromX-dx[i])<.01f&&Math.abs(fromY-dy[i])<.01f,
                "BioShock 1 default anchor for control "+id);
            check(Math.abs(TouchLayout.size(id,d,1)/d-sizes[i])<.01f,"default diameter for control "+id);
        }
        float clear=TouchLayout.hudClear(d,h),gauge[]=TouchLayout.vitals(w,h,ui,clear);
        java.util.ArrayList<float[]> reserved=new java.util.ArrayList<>(),placed=new java.util.ArrayList<>(),cluster=new java.util.ArrayList<>();
        TouchLayout.reserveHud(0,0,w,h,ui,clear,reserved);
        check(reserved.size()==2,"keep the temperature/vitals and top-right HUD clearance, remove only bottom-right ammo-model clearance");
        check(Math.abs(reserved.get(0)[0]-gauge[0])<.01f&&Math.abs(reserved.get(0)[2]-gauge[2])<.01f&&
            Math.abs(reserved.get(0)[3]-gauge[3])<.01f,"temperature/vitals clearance remains reserved");
        for(int c:TouchLayout.CLUSTER) {
            float size=TouchLayout.size(c,d,1),at[]=TouchLayout.anchor(c,0,0,w,h,d,1,false);
            cluster.add(new float[]{at[0]-size/2,at[1]-size/2,at[0]+size/2,at[1]+size/2});
        }
        float[] shift=TouchLayout.clusterShift(cluster,0,0,w,h,reserved,8*d,4*d,false);
        check(shift!=null&&shift[0]==0&&shift[1]==0,"requested right-hand combat anchors need no correction");
        int[] order={TouchLayout.FIRE,TouchLayout.JUMP,TouchLayout.ALT,TouchLayout.DUCK,TouchLayout.WEAPON,
            TouchLayout.USE,TouchLayout.AIM};
        for(int c:order) {
            float size=TouchLayout.size(c,d,1),at[]=TouchLayout.anchor(c,0,0,w,h,d,1,false);
            float[] r=TouchLayout.clustered(c)&&TouchLayout.circleFits(at[0],at[1],size,placed,reserved,8*d)?
                new float[]{at[0]-size/2,at[1]-size/2,at[0]+size/2,at[1]+size/2}:
                TouchLayout.place(at[0],at[1],size,0,0,w,h,4*d,8*d,placed,reserved);
            check(r!=null,"right-hand control has a legal layout: "+c);
            float x=(r[0]+r[2])/2,y=(r[1]+r[3])/2;
            for(float[] other:placed) {
                float ox=(other[0]+other[2])/2,oy=(other[1]+other[3])/2;
                check(Math.hypot(x-ox,y-oy)>=(size+Math.max(other[2]-other[0],other[3]-other[1]))/2+8*d,
                    "right-hand buttons keep 8 dp pairwise clearance");
            }
            placed.add(r);
        }
    }

    private static void layoutTests() {
        layoutDefaultTests();
        int[][] screens={{800,360},{891,411},{960,432},{1280,800}};
        for(int[] screen:screens)for(boolean leftHanded:new boolean[]{false,true})for(float userScale:new float[]{.65f,1,1.6f}) {
            float w=screen[0],h=screen[1],uiScale=w<600?1.5f:1;
            float scale=TouchLayout.fitScale(userScale,h);
            java.util.ArrayList<float[]> reserved=new java.util.ArrayList<>(),placed=new java.util.ArrayList<>();
            TouchLayout.reserveHud(0,0,w,h,uiScale,TouchLayout.hudClear(1,h),reserved);
            java.util.ArrayList<float[]> cluster=new java.util.ArrayList<>();
            for(int c:TouchLayout.CLUSTER) {
                float size=TouchLayout.size(c,1,scale),at[]=TouchLayout.anchor(c,0,0,w,h,1,scale,leftHanded);
                cluster.add(new float[]{at[0]-size/2,at[1]-size/2,at[0]+size/2,at[1]+size/2});
            }
            float[] shift=TouchLayout.clusterShift(cluster,0,0,w,h,reserved,8,4,leftHanded);
            float sx=shift==null?0:shift[0],sy=shift==null?0:shift[1];
            for(int c:TouchLayout.ORDER)if(TouchLayout.clustered(c)) {
                float size=TouchLayout.size(c,1,scale),at[]=TouchLayout.anchor(c,0,0,w,h,1,scale,leftHanded);
                float cx=at[0]+sx,cy=at[1]+sy;
                float[] r=TouchLayout.circleFits(cx,cy,size,placed,reserved,8)?
                    new float[]{cx-size/2,cy-size/2,cx+size/2,cy+size/2}:
                    TouchLayout.place(cx,cy,size,0,0,w,h,4,8,placed,reserved);
                check(r!=null,"cluster control fits at "+screen[0]+"x"+screen[1]+" scale="+userScale+" left="+leftHanded+" id="+c);
                check(r[0]>=0&&r[1]>=0&&r[2]<=w&&r[3]<=h,"cluster stays on screen");
                cx=(r[0]+r[2])/2;cy=(r[1]+r[3])/2;
                for(float[] other:placed)check(Math.hypot(cx-(other[0]+other[2])/2,cy-(other[1]+other[3])/2)>=
                    (size+Math.max(other[2]-other[0],other[3]-other[1]))/2+8,"cluster circles have 8 dp clearance");
                for(float[] hud:reserved) {
                    float dx=Math.max(hud[0]-cx,Math.max(0,cx-hud[2])),dy=Math.max(hud[1]-cy,Math.max(0,cy-hud[3]));
                    check(Math.hypot(dx,dy)>=size/2+8,"cluster clears ammo and HUD");
                }
                placed.add(r);
            }
        }
    }

    private static void phoneLayoutTests() {
        float density=2.75f,w=2400,h=1080,scale=TouchLayout.fitScale(1,h/density);
        for(boolean left:new boolean[]{false,true}) {
            java.util.ArrayList<float[]> reserved=new java.util.ArrayList<>(),placed=new java.util.ArrayList<>(),cluster=new java.util.ArrayList<>();
            TouchLayout.reserveHud(0,0,w,h,1.5f,TouchLayout.hudClear(density,h),reserved);
            for(int c:TouchLayout.CLUSTER) {
                float size=TouchLayout.size(c,density,scale),at[]=TouchLayout.anchor(c,0,0,w,h,density,scale,left);
                cluster.add(new float[]{at[0]-size/2,at[1]-size/2,at[0]+size/2,at[1]+size/2});
            }
            float[] shift=TouchLayout.clusterShift(cluster,0,0,w,h,reserved,8*density,4*density,left);
            check(shift!=null&&shift[0]==0&&shift[1]==0,"the default cluster needs no correction on the phone, left="+left);
            for(int c:TouchLayout.ORDER)if(TouchLayout.clustered(c)) {
                float size=TouchLayout.size(c,density,scale),at[]=TouchLayout.anchor(c,0,0,w,h,density,scale,left);
                float cx=at[0]+shift[0],cy=at[1]+shift[1];
                float[] r=TouchLayout.circleFits(cx,cy,size,placed,reserved,8*density)?
                    new float[]{cx-size/2,cy-size/2,cx+size/2,cy+size/2}:
                    TouchLayout.place(cx,cy,size,0,0,w,h,4*density,8*density,placed,reserved);
                check(r!=null&&Math.abs((r[0]+r[2])/2-cx)<.01f&&Math.abs((r[1]+r[3])/2-cy)<.01f,"phone control stands at its anchor: "+c+" left="+left);
                check(r[0]>=8*density&&r[1]>=8*density&&r[2]<=w-8*density&&r[3]<=h-8*density,
                    "phone hit circle has >=8 dp screen edge clearance: "+c+" left="+left);
                float x=(r[0]+r[2])/2,y=(r[1]+r[3])/2;
                for(float[] old:placed)check(Math.hypot(x-(old[0]+old[2])/2,y-(old[1]+old[3])/2)>=
                    (size+Math.max(old[2]-old[0],old[3]-old[1]))/2+8*density,"phone controls have >=8 dp hit-circle gap");
                placed.add(r);
            }
        }
    }

    private static void sprintTests() {
        StickSprint sprint=new StickSprint();
        check(!sprint.update(0,1.59f,true),"edge walking must not sprint");
        check(sprint.update(0,1.61f,true),"forward push beyond 1.6 radii starts sprint");
        check(sprint.update(.5f,1.4f,true),"1.35-1.6 hysteresis band retains sprint");
        check(!sprint.update(0,1.35f,true),"returning to 1.35 radii releases sprint");
        check(!sprint.update(1.5f,.1f,true),"sideways direction is outside the forward cone");
        StickSprint cone=new StickSprint();
        check(cone.update(1.7320508f,1,true),"the forward cone includes its 60 degree boundary");
        check(!cone.update(1.75f,.99f,true),"the forward cone excludes directions beyond 60 degrees");
        check(!sprint.update(0,2,false),"disabled option never sprints");
        sprint.update(0,2,true);sprint.reset();
        check(!sprint.active(),"lifting the movement finger releases sprint");
        Capture capture=new Capture();TouchInput input=new TouchInput(capture);input.configure(10,1,1,false);input.sprintByStick(true);
        input.down(1,100,100,0,TouchInput.MOVEMENT,0);input.move(1,100,82,20);
        check((input.held()&TouchInput.USE)!=0,"stick sprint emits the existing Shift action");
        input.move(1,100,86.5f,30);
        check((input.held()&TouchInput.USE)==0,"returning under hysteresis releases Shift");
        input.cancel();
    }

    private static void aimLatchTests() {
        AimLatch aim=new AimLatch();
        check(!aim.press(1,0,0,1000,false,true,0,1)&&aim.release(1,1100,true,0,1),"a short tap keeps the aim on");
        aim.started(1100,0,1);
        check(!aim.ended(1200,false,false,false,false,0,1),"the aim gets time to start");
        check(!aim.ended(5000,true,false,false,false,0,1)&&!aim.ended(5600,false,false,false,false,0,1)&&aim.ended(5700,false,false,false,false,0,1),
            "an aim the game dropped ends after 0.7 s");
        check(aim.ended(5000,true,false,false,true,0,1),"the script camera ends the aim");
        check(aim.ended(5000,true,false,false,false,3,1)&&aim.ended(5000,true,false,false,false,0,2),"a weapon change ends the aim");
        aim.started(10000,0,1);aim.ended(10500,true,false,false,false,0,1);
        check(!aim.ended(11000,false,true,false,false,0,1)&&!aim.ended(12700,false,true,true,false,0,1)&&!aim.ended(13300,false,false,false,false,0,1),"the bolt after a shot keeps the aim");
        check(aim.ended(13500,false,false,false,false,0,1),"no aim after the bolt ends it");
        check(aim.ended(11000,false,true,false,true,0,1)&&aim.ended(11000,false,true,false,false,3,1),"camera and weapon change end it during the bolt");
        aim.started(20000,0,1);check(!aim.ended(27900,false,true,false,false,0,1)&&aim.ended(28700,false,true,false,false,0,1),"never lowered for ever");
        aim.started(1000,0,1);
        check(aim.ended(5001,false,false,true,false,0,1)&&!aim.ended(5001,true,false,true,false,0,1),"Use offered without an aim ends it");
        check(aim.press(1,0,0,6000,true,true,0,1)&&!aim.release(1,6080,true,0,1),"the second tap ends the aim");
        aim.press(1,0,0,7000,false,true,0,1);
        check(!aim.release(1,7251,true,0,1),"a longer press is an ordinary hold");
        aim.press(1,0,0,8000,false,true,0,1);aim.move(1,30,0,24);aim.move(1,0,0,24);
        check(!aim.release(1,8100,true,0,1),"a drag is not a tap");
        aim.press(1,0,0,9000,false,false,0,1);
        check(!aim.release(1,9100,true,0,1),"a tap on Use never keeps the aim on");
        for(int melee:new int[]{8,10,11,12,21,22,24,63}) {
            aim.press(1,0,0,9000,false,true,melee,1);
            check(!aim.release(1,9100,true,melee,1),"a block or a tool is never kept on");
        }
        aim.press(1,0,0,9000,false,true,0,1);
        check(!aim.press(2,0,0,9010,false,true,0,1)&&!aim.release(2,9050,true,0,1)&&aim.release(1,9100,true,0,1),
            "a second finger does not toggle again");
        aim.press(1,0,0,9000,false,true,0,1);
        check(!aim.release(1,9100,true,3,1),"a weapon changed under the finger is not kept aiming");
        aim.press(1,0,0,9000,false,true,0,1);aim.cancel();
        check(!aim.release(1,9100,true,0,1),"a cancelled press is not a tap");
        lookScale();
        Capture capture=new Capture();TouchInput input=new TouchInput(capture);input.configure(60,1,.5f,false);
        input.down(1,0,0,TouchInput.ALT,TouchInput.BUTTON,0);input.latch(TouchInput.ALT,true);input.up(1,0,0,100);
        check(capture.held==TouchInput.ALT&&!input.hasContacts(),"the kept aim stays held without a finger");
        input.relativeLook(10,0);check(Math.abs(capture.lookX-5)<.001f,"the kept aim uses the aim sensitivity");
        input.down(1,0,0,TouchInput.ALT,TouchInput.BUTTON,200);input.latch(TouchInput.ALT,false);
        check(capture.held==TouchInput.ALT,"the finger takes the aim over without a gap");
        input.up(1,0,0,300);check(capture.held==0,"lifting it ends the aim");
        input.latch(TouchInput.ALT,true);input.cancel();check(input.held()==0,"cancel ends the kept aim");
    }

    public static void main(String[] args) {
        Capture capture=new Capture();
        TouchInput input=new TouchInput(capture);
        input.configure(60,1,1,false);
        input.down(1,100,100,0,TouchInput.MOVEMENT,10);
        input.move(1,160,100,20);
        check(input.moving()&&Math.abs(input.moveX()-1)<0.001f&&Math.abs(input.moveY())<0.001f,
            "movement contact did not use its current displacement");
        input.down(2,200,200,0,TouchInput.MOVEMENT,20);
        input.move(2,215,200,30);
        check(Math.abs(capture.lookX)>0.001f&&input.moving(),"second stick-zone finger must look without taking the stick");
        input.up(1,160,100,40);
        check(!input.moving()&&Math.abs(capture.moveX)<0.001f,"releasing the stick must return movement to neutral");
        input.up(2,215,200,50);
        int before=capture.submits;input.pulse(TouchInput.HEAL);
        check(capture.submits>=before+2&&capture.held==0,"flashlight pulse must press and release without latching");
        input.cancel();check(!input.hasContacts()&&input.held()==0,"cancel must clear all contacts");
        gaugeTests();pauseGestureTests();crouchTests();aimLatchTests();idleFadeTests();sprintTests();layoutTests();phoneLayoutTests();
    }
}
