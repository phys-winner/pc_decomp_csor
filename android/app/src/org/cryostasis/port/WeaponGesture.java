package org.cryostasis.port;

/** Gesture state for the reload control. One pointer owns it; other fingers remain independent. */
final class WeaponGesture {
    static final int OFF=0,SWIPE=1,RADIAL=2;
    static final long HOLD_MS=220;
    static final int NONE=0,TAP=1,SWIPED=2,CHOOSE=3,CANCEL=4;
    private int pointer=-1,mode,state,steps;
    private float x0,y0,x,y,travel,stepPixels,horizontalRatio;
    private long downAt;

    boolean down(int id,float x,float y,long time,int mode) {
        if(id<0||pointer>=0)return false;
        pointer=id;this.mode=mode;state=1;steps=0;travel=stepPixels=0;horizontalRatio=1;
        x0=this.x=x;y0=this.y=y;downAt=time;return true;
    }
    boolean owns(int id) { return pointer==id&&state!=0; }
    boolean holdMatured(int id,long time) {
        if(!owns(id)||mode!=RADIAL||time-downAt<HOLD_MS)return false;
        state=2;return true;
    }
    int move(int id,float x,float y,float stepPixels,float horizontalRatio) {
        if(!owns(id))return 0;
        this.x=x;this.y=y;travel=Math.max(travel,(float)Math.hypot(x-x0,y-y0));
        if(stepPixels>0)this.stepPixels=stepPixels;
        this.horizontalRatio=horizontalRatio;
        if(state==2||mode!=SWIPE||this.stepPixels<=0||Math.abs(x-x0)<Math.abs(y-y0)*horizontalRatio)return steps;
        steps=(int)((x-x0)/this.stepPixels);
        return steps;
    }
    int up(int id,float x,float y,long time,float slopPixels) {
        if(!owns(id))return NONE;
        move(id,x,y,stepPixels, horizontalRatio);
        int result;
        if(state==2)result=CHOOSE;
        else if(mode==SWIPE&&steps!=0)result=SWIPED;
        else if(travel<=Math.max(0,slopPixels)*1.5f)result=TAP;
        else result=CANCEL;
        reset();return result;
    }
    void cancel(int id) { if(owns(id))reset(); }
    void reset() { pointer=-1;state=mode=steps=0;travel=stepPixels=0;horizontalRatio=1; }
    int steps() { return steps; }
    int pointer() { return pointer; }
    boolean radialOpen() { return state==2; }
    static int[] ownedSlots(int mask) {
        int[] slots=new int[Integer.bitCount(mask&1023)];
        for(int slot=0,index=0;slot<10;++slot)if((mask&(1<<slot))!=0)slots[index++]=slot;
        return slots;
    }
    static int sector(float dx,float dy,int mask,float dead) {
        int[] slots=ownedSlots(mask);
        if(slots.length==0||!Float.isFinite(dx)||!Float.isFinite(dy)||Math.hypot(dx,dy)<dead)return -1;
        double width=Math.PI*2/slots.length;
        double angle=Math.atan2(dx,-dy)+width/2;
        if(angle<0)angle+=Math.PI*2;
        return slots[(int)Math.floor(angle/width)%slots.length];
    }
    float x() { return x; }
    float y() { return y; }
    float originX() { return x0; }
    float originY() { return y0; }
}
