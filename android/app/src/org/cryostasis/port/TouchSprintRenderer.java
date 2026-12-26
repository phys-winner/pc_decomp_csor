package org.cryostasis.port;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.util.SparseArray;

/** Cached sprint threshold glyph; the ring and arrow receive the fade as one blend. */
final class TouchSprintRenderer {
    private TouchSprintRenderer() {}
    private static final SparseArray<Bitmap> cache=new SparseArray<>();
    private static final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private static final Paint blit=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
    private static final RectF target=new RectF();
    private static final int ACCENT=0xFFFFAE42;

    static void draw(Canvas canvas,float x,float y,float radius,float dp,float fade,boolean active) {
        int r=Math.round(radius*4),d=Math.round(dp*4),state=active?1:0,key=((r*1024+d)*2+state);
        Bitmap bitmap=cache.get(key);
        if(bitmap==null) {
            float outer=radius*StickSprint.START_RADIUS;
            int side=Math.max(1,(int)Math.ceil(outer*2+4*dp));
            bitmap=Bitmap.createBitmap(side,side,Bitmap.Config.ARGB_8888);
            Canvas layer=new Canvas(bitmap);float c=side*.5f;
            paint.setStyle(Paint.Style.STROKE);paint.setColor(active?ACCENT:0xFFFFFFFF);paint.setStrokeWidth(2*dp);
            layer.drawCircle(c,c,outer,paint);
            paint.setStrokeWidth(1.5f*dp);layer.drawCircle(c,c,radius,paint);
            float tip=c-outer;
            layer.drawLine(c,c-8*dp,c,tip,paint);
            layer.drawLine(c,tip,c-4*dp,tip+6*dp,paint);layer.drawLine(c,tip,c+4*dp,tip+6*dp,paint);
            if(cache.size()>=24)cache.removeAt(0);
            cache.put(key,bitmap);
        }
        target.set(x-bitmap.getWidth()*.5f,y-bitmap.getHeight()*.5f,x+bitmap.getWidth()*.5f,y+bitmap.getHeight()*.5f);
        float alpha=fade*(active?.95f:.42f);
        blit.setAlpha(Math.max(0,Math.min(255,Math.round(255*alpha))));
        canvas.drawBitmap(bitmap,null,target,blit);
    }
}
