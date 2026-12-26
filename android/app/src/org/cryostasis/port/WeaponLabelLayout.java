package org.cryostasis.port;

import java.util.HashMap;
import java.util.Map;

/** Pure radial-caption fitting; callers provide measured text widths. */
final class WeaponLabelLayout {
    interface Widths { float measure(String value, float size); }
    interface Source { String name(int index); String key(int index); }

    static final class Fit {
        String first;
        String second;
        float size;
        float radius;
        float width;
        float height;
        int lines;
        boolean fits;
    }

    private static final class Split {
        final String first, second;
        Split(String first, String second) { this.first=first;this.second=second; }
    }
    private static final Map<String,Split> SPLITS=new HashMap<>();
    private static final float LINE_HEIGHT=1.15f;

    private WeaponLabelLayout() {}

    /** Largest common integer dp size for every non-null caption, or zero if none fits. */
    static float largestCommonSize(Source source, Widths widths, int count, float inner, float outer,
                                   float angleOffset, float keySize, float margin, float scale,
                                   int maxDp, int minDp, Fit scratch) {
        for(int dp=maxDp;dp>=minDp;--dp) {
            float size=dp*scale;
            boolean allFit=true;
            for(int i=0;i<count;++i) {
                String name=source.name(i);
                if(name==null)continue;
                String key=source.key(i);
                if(!fitSector(name,key,widths,size,keySize,inner,outer,count,i,angleOffset,margin,scratch)) {
                    allFit=false;break;
                }
            }
            if(allFit)return size;
        }
        return 0;
    }

    /** Smallest ring radius, never below floor, which fits every caption at minDp if possible. */
    static float smallestOuterRadius(Source source, Widths widths, int count, float innerRatio,
                                     float angleOffset, float keySize, float margin, float scale,
                                     int minDp, float floor, float cap, Fit scratch) {
        if(fitsAtMinimum(source,widths,count,innerRatio,angleOffset,keySize,margin,scale,minDp,floor,scratch))return floor;
        if(!fitsAtMinimum(source,widths,count,innerRatio,angleOffset,keySize,margin,scale,minDp,cap,scratch))return cap;
        float low=floor,high=cap;
        for(int i=0;i<16;++i) {
            float mid=(low+high)*.5f;
            if(fitsAtMinimum(source,widths,count,innerRatio,angleOffset,keySize,margin,scale,minDp,mid,scratch))high=mid;
            else low=mid;
        }
        return Math.min(cap,(float)Math.ceil(high*2)/2);
    }

    private static boolean fitsAtMinimum(Source source,Widths widths,int count,float innerRatio,float angleOffset,
                                         float keySize,float margin,float scale,int minDp,float outer,Fit scratch) {
        return largestCommonSize(source,widths,count,outer*innerRatio,outer,angleOffset,keySize,margin,
            scale,minDp,minDp,scratch)>0;
    }

    /** Fit a standalone name inside a rectangular label area (centre or swipe preview). */
    static void fitBox(String value,Widths widths,float maxWidth,float maxHeight,float preferred,
                       float minimum,Fit out) {
        out.first=value;out.second=null;out.size=preferred;out.lines=1;out.fits=false;
        if(value==null||value.length()==0||maxWidth<=0||maxHeight<=0||preferred<=0||minimum<=0)return;
        float one=widths.measure(value,1);
        float single=Math.min(preferred,Math.min(maxWidth/Math.max(.001f,one),maxHeight/LINE_HEIGHT));
        if(single>=minimum&&widths.measure(value,single)<=maxWidth+.05f&&single*LINE_HEIGHT<=maxHeight+.05f) {
            out.size=single;out.fits=true;return;
        }
        Split split=split(value,widths,preferred);
        if(split!=null) {
            float widest=Math.max(widths.measure(split.first,1),widths.measure(split.second,1));
            float size=Math.min(preferred,Math.min(maxWidth/Math.max(.001f,widest),maxHeight/(2*LINE_HEIGHT)));
            if(size>=minimum) {
                out.first=split.first;out.second=split.second;out.lines=2;out.size=size;out.fits=true;return;
            }
        }
        out.first=value;out.second=null;out.lines=1;
        out.size=Math.min(preferred,Math.min(maxWidth/Math.max(.001f,one),maxHeight/LINE_HEIGHT));
        out.fits=out.size>=minimum&&widths.measure(value,out.size)<=maxWidth+.05f&&out.size*LINE_HEIGHT<=maxHeight+.05f;
    }

    /** Fit a slot by itself when a name cannot fit even in the emergency caption size. */
    static boolean fitSlot(String key,Widths widths,float keySize,float inner,float outer,int count,
                            int index,float angleOffset,float margin,Fit out) {
        out.fits=false;out.first=null;out.second=null;out.lines=0;out.size=0;out.radius=0;out.width=0;out.height=0;
        if(key==null||key.length()==0||keySize<=0)return false;
        return place(null,null,0,0,widths.measure(key,keySize),0,keySize,inner,outer,count,
            (float)(Math.PI*2*index/count)+angleOffset,margin,out);
    }

    /** Fit a selected name in the centre disc, preferring two balanced lines. */
    static boolean fitCircle(String value,Widths widths,float radius,float preferred,float minimum,float margin,Fit out) {
        out.fits=false;out.first=value;out.second=null;out.lines=1;out.size=preferred;out.width=0;out.height=0;
        if(value==null||value.length()==0||radius<=margin||minimum<=0||preferred<minimum)return false;
        Split split=split(value,widths,preferred);
        for(int lines=split==null?1:2;lines>=1;--lines) {
            String first=lines==2?split.first:value,second=lines==2?split.second:null;
            float unitWidth=lines==2?Math.max(widths.measure(first,1),widths.measure(second,1)):widths.measure(first,1);
            for(float size=preferred;size>=minimum-.001f;size-=.5f) {
                float width=unitWidth*size,height=lines*LINE_HEIGHT*size;
                float halfW=width*.5f+margin,halfH=height*.5f+margin;
                boolean fits=true;
                for(int sx=-1;sx<=1;sx+=2)for(int sy=-1;sy<=1;sy+=2)
                    if(Math.hypot(halfW,halfH)>radius+.001f)fits=false;
                if(fits) {
                    out.first=first;out.second=second;out.lines=lines;out.size=size;
                    out.width=width;out.height=height;out.fits=true;return true;
                }
            }
        }
        return false;
    }

    /** Fit one horizontal name-and-slot block, choosing the valid radius nearest ring midpoint. */
    static boolean fitSector(String name, String key, Widths widths, float size, float keySize,
                             float inner, float outer, int count, int index, float angleOffset,
                             float margin, Fit out) {
        out.fits=false;out.first=name;out.second=null;out.size=size;out.lines=1;out.radius=0;out.width=0;out.height=0;
        if(name==null||name.length()==0||key==null||count<1||size<=0||keySize<=0||outer<=inner||margin<0)return false;
        float keyWidth=widths.measure(key,keySize);
        float angle=(float)(Math.PI*2*index/count)+angleOffset;
        if(place(name,null,1,widths.measure(name,size),keyWidth,size,keySize,inner,outer,count,angle,margin,out))return true;
        Split split=split(name,widths,size);
        if(split==null)return false;
        float lineWidth=Math.max(widths.measure(split.first,size),widths.measure(split.second,size));
        return place(split.first,split.second,2,lineWidth,keyWidth,size,keySize,inner,outer,count,angle,margin,out);
    }

    private static boolean place(String first,String second,int lines,float lineWidth,float keyWidth,
                                float size,float keySize,float inner,float outer,int count,float angle,
                                float margin,Fit out) {
        float nameHeight=lines*LINE_HEIGHT*size;
        float height=lines==0?keySize*LINE_HEIGHT:nameHeight+keySize*.35f+keySize*LINE_HEIGHT;
        float width=Math.max(lineWidth,keyWidth);
        float halfW=width*.5f+margin,halfH=height*.5f+margin;
        float low=inner,high=outer;
        if(low>high)return false;
        float ax=(float)Math.sin(angle),ay=-(float)Math.cos(angle);
        float tx=(float)Math.cos(angle),ty=(float)Math.sin(angle);
        float tangent=(float)Math.tan(Math.PI/count);
        for(int sx=-1;sx<=1;sx+=2)for(int sy=-1;sy<=1;sy+=2) {
            float dx=sx*halfW,dy=sy*halfH;
            float forward=dx*ax+dy*ay,side=Math.abs(dx*tx+dy*ty);
            low=Math.max(low,-forward);
            if(count>2)low=Math.max(low,side/tangent-forward);
            if(side<inner)low=Math.max(low,-forward+(float)Math.sqrt(inner*inner-side*side));
            if(side>outer)return false;
            high=Math.min(high,-forward+(float)Math.sqrt(outer*outer-side*side));
        }
        low+=.05f;high-=.05f;
        if(low>high)return false;
        float middle=(inner+outer)*.5f;
        float radius=Math.max(low,Math.min(high,middle));
        if(!cornersFit(radius,halfW,halfH,inner,outer,angle,tangent,count))return false;
        out.first=first;out.second=second;out.lines=lines;out.width=width;out.height=height;
        out.radius=radius;out.fits=true;return true;
    }

    /** Checks all four corners of the padded horizontal rectangle against ring and sector. */
    static boolean cornersFit(float radius,float halfWidth,float halfHeight,float inner,float outer,
                              float angle,float sectorTangent,int count) {
        if(radius<=0||inner<0||outer<=inner||count<1)return false;
        float ax=(float)Math.sin(angle),ay=-(float)Math.cos(angle);
        float tx=(float)Math.cos(angle),ty=(float)Math.sin(angle);
        for(int sx=-1;sx<=1;sx+=2)for(int sy=-1;sy<=1;sy+=2) {
            float x=ax*radius+sx*halfWidth,y=ay*radius+sy*halfHeight;
            float distance=(float)Math.hypot(x,y);
            if(distance<inner||distance>outer)return false;
            float forward=x*ax+y*ay,side=Math.abs(x*tx+y*ty);
            if(forward<0||(count>2&&side>forward*sectorTangent))return false;
        }
        return true;
    }

    private static Split split(String value,Widths widths,float size) {
        Split cached=SPLITS.get(value);
        if(cached!=null)return cached;
        int best=-1;float bestWidth=Float.MAX_VALUE;
        for(int at=value.indexOf(' ');at>=0;at=value.indexOf(' ',at+1)) {
            if(at==0||at==value.length()-1)continue;
            float width=Math.max(widths.measure(value.substring(0,at),size),widths.measure(value.substring(at+1),size));
            if(width<bestWidth){best=at;bestWidth=width;}
        }
        if(best<0)return null;
        Split result=new Split(value.substring(0,best),value.substring(best+1));
        SPLITS.put(value,result);return result;
    }
}
