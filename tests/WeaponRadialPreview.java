package org.cryostasis.port;

import java.awt.BasicStroke;
import java.awt.Color;
import java.awt.Font;
import java.awt.FontMetrics;
import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.font.FontRenderContext;
import java.awt.image.BufferedImage;
import java.io.File;
import javax.imageio.ImageIO;

/** Desktop preview using the same caption selection, geometry and centre fitter as GameControls. */
public final class WeaponRadialPreview {
    private static final int BG=0xFF171B21,WHITE=0xFFE8EAED,ACCENT=0xFFFFAE42;
    private static final Font BASE=new Font(Font.SANS_SERIF,Font.PLAIN,12);
    private static final FontRenderContext FRC=new FontRenderContext(null,true,true);
    private static final WeaponLabelLayout.Widths WIDTHS=new WeaponLabelLayout.Widths(){
        @Override public float measure(String value,float size) {
            return (float)BASE.deriveFont(size).getStringBounds(value,FRC).getWidth();
        }
    };
    private static final int[] RU={5,1,11,21,4,29,40,0,12,10};
    private static final int[] EN={1,4,29,40,0,5,11,21,7,12};
    private static final class Source implements WeaponLabelLayout.Source {
        final int[] types;final boolean russian;final int sectors;
        Source(int[] types,boolean russian,int sectors){this.types=types;this.russian=russian;this.sectors=sectors;}
        @Override public String name(int index){return index<types.length?WeaponNames.name(types[index],russian):null;}
        @Override public String key(int index){return index<types.length?Integer.toString(index==9?0:index+1):null;}
    }
    private static void centered(Graphics2D g,String value,float x,float y,float size,int color) {
        Font font=BASE.deriveFont(size);g.setFont(font);g.setColor(new Color(color,true));
        FontMetrics fm=g.getFontMetrics();g.drawString(value,x-fm.stringWidth(value)*.5f,y+(fm.getAscent()-fm.getDescent())*.5f);
    }
    private static int[] types(boolean russian,int count) {
        int[] source=russian?RU:EN,out=new int[count];System.arraycopy(source,0,out,0,count);return out;
    }
    private static void drawBlock(Graphics2D g,WeaponLabelLayout.Fit fit,String key,float x,float y,float keySize,int color) {
        float nameHeight=fit.lines*1.15f*fit.size,gap=fit.lines==0?0:keySize*.35f,keyHeight=keySize*1.15f;
        float total=nameHeight+gap+keyHeight,nameY=y-total*.5f+nameHeight*.5f;
        if(fit.lines==0)centered(g,key,x,y,keySize,color);
        else {
            if(fit.lines==1)centered(g,fit.first,x,nameY,fit.size,color);
            else {
                float step=fit.size*1.15f*.5f;
                centered(g,fit.first,x,nameY-step,fit.size,color);
                centered(g,fit.second,x,nameY+step,fit.size,color);
            }
            centered(g,key,x,y+total*.5f-keyHeight*.5f,keySize,color);
        }
    }
    private static float radius(Source source,int sectors,boolean pie,float w,float h,float scale) {
        float cap=Math.min(w,h)*.5f-1,oldCap=Math.min(w,h)*.45f;
        float floor=Math.min((pie?(sectors>5?128:118):112)*scale,oldCap);
        return WeaponLabelLayout.smallestOuterRadius(source,WIDTHS,sectors,pie?.36f:.28f,0,pie?6:7,3,1,9,floor,cap,new WeaponLabelLayout.Fit());
    }
    private static float commonSize(Source source,int sectors,boolean pie,float outer,float scale) {
        int max=Math.max(9,(int)Math.floor(13*scale+.001f));
        float common=WeaponLabelLayout.largestCommonSize(source,WIDTHS,sectors,outer*(pie?.36f:.28f),outer,0,
            pie?6:7,3,1,max,9,new WeaponLabelLayout.Fit());
        return common>0?common:WeaponLabelLayout.largestCommonSize(source,WIDTHS,sectors,outer*(pie?.36f:.28f),outer,0,
            pie?6:7,3,1,8,7,new WeaponLabelLayout.Fit());
    }
    private static boolean emergency(String name,String key,float inner,float outer,int count,int i,WeaponLabelLayout.Fit fit) {
        for(float size=7;size>=6-.001f;size-=.5f)
            if(WeaponLabelLayout.fitSector(name,key,WIDTHS,size,6,inner,outer,count,i,0,3,fit))return true;
        return WeaponLabelLayout.fitSlot(key,WIDTHS,6,inner,outer,count,i,0,3,fit);
    }
    private static void centerLabel(Graphics2D g,String name,float cx,float cy,float inner,float scale) {
        WeaponLabelLayout.Fit fit=new WeaponLabelLayout.Fit();
        if(!WeaponLabelLayout.fitCircle(name,WIDTHS,inner-1.5f,Math.max(9,10*scale),2,1,fit))
            throw new IllegalStateException("center label does not fit: "+name);
        if(fit.lines==1)centered(g,fit.first,cx,cy,fit.size,ACCENT);
        else {
            float step=fit.size*1.15f*.5f;
            centered(g,fit.first,cx,cy-step,fit.size,ACCENT);
            centered(g,fit.second,cx,cy+step,fit.size,ACCENT);
        }
    }
    private static void preview(String language,int weapons,String kind,int w,int h,float scale,String file) throws Exception {
        boolean russian=language.equals("ru"),pie=kind.equals("wheel");int sectors=weapons+(pie?5:0);
        int[] weaponTypes=types(russian,weapons);Source source=new Source(weaponTypes,russian,sectors);
        float outer=radius(source,sectors,pie,w,h,scale),inner=outer*(pie?.36f:.28f);
        float common=commonSize(source,sectors,pie,outer,scale),cx=w*.5f,cy=h*.5f,sweep=(float)(Math.PI*2/sectors);
        BufferedImage image=new BufferedImage(w,h,BufferedImage.TYPE_INT_ARGB);Graphics2D g=image.createGraphics();
        g.setRenderingHint(RenderingHints.KEY_ANTIALIASING,RenderingHints.VALUE_ANTIALIAS_ON);
        g.setColor(new Color(BG));g.fillRect(0,0,w,h);
        g.setColor(new Color(0xE8101317,true));g.fillOval(Math.round(cx-outer),Math.round(cy-outer),Math.round(2*outer),Math.round(2*outer));
        for(int i=0;i<sectors;i++) {
            double a=-Math.PI/2-sweep*.5+i*sweep;
            g.setColor(new Color(i==0?0x8C734827:0x60707782,true));g.setStroke(new BasicStroke(1.2f));
            g.drawLine(Math.round(cx+(float)Math.cos(a)*inner),Math.round(cy+(float)Math.sin(a)*inner),
                Math.round(cx+(float)Math.cos(a)*outer),Math.round(cy+(float)Math.sin(a)*outer));
        }
        g.setColor(new Color(0xA0D5DAE2,true));g.setStroke(new BasicStroke(1.2f));
        g.drawOval(Math.round(cx-outer),Math.round(cy-outer),Math.round(2*outer),Math.round(2*outer));
        for(int i=0;i<sectors;i++) {
            double a=Math.PI*2*i/sectors;float x=cx+(float)Math.sin(a)*outer*.70f,y=cy-(float)Math.cos(a)*outer*.70f;
            if(i<weapons) {
                String name=source.name(i),key=source.key(i);WeaponLabelLayout.Fit fit=new WeaponLabelLayout.Fit();
                boolean ok=common>0&&WeaponLabelLayout.fitSector(name,key,WIDTHS,common,pie?6:7,inner,outer,sectors,i,0,3,fit);
                if(!ok)ok=emergency(name,key,inner,outer,sectors,i,fit);
                if(!ok)throw new IllegalStateException("slot does not fit: "+key);
                x=cx+(float)Math.sin(a)*fit.radius;y=cy-(float)Math.cos(a)*fit.radius;
                drawBlock(g,fit,key,x,y,fit.lines==0?6:pie?6:7,i==0?ACCENT:WHITE);
            } else {
                String label=new String[]{"Light","Save","Load","Settings","QA"}[i-weapons];
                centered(g,label,x,y,Math.max(7,Math.min(11,outer*.07f)),WHITE);
            }
        }
        g.setColor(new Color(0xF5181C22,true));g.fillOval(Math.round(cx-inner),Math.round(cy-inner),Math.round(2*inner),Math.round(2*inner));
        g.setColor(new Color(0xA0D5DAE2,true));g.setStroke(new BasicStroke(1.2f));
        g.drawOval(Math.round(cx-inner),Math.round(cy-inner),Math.round(2*inner),Math.round(2*inner));
        centerLabel(g,source.name(0),cx,cy,inner,scale);
        g.dispose();ImageIO.write(image,"png",new File(file));
        System.out.printf("preview %s/%d %s %dx%d scale=%.2f: radius=%.1fdp common=%.1fdp center=two lines%n",
            language,weapons,kind,w,h,scale,outer,common);
    }
    public static void main(String[] args) throws Exception {
        if(args.length==3)preview(args[0],Integer.parseInt(args[1]),"picker",800,360,1,args[2]);
        else preview(args[0],Integer.parseInt(args[1]),args[2],Integer.parseInt(args[3]),Integer.parseInt(args[4]),Float.parseFloat(args[5]),args[6]);
    }
}
