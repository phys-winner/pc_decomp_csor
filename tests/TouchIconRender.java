package org.cryostasis.port;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import java.awt.Color;
import java.awt.Graphics2D;
import java.awt.image.BufferedImage;
import java.io.File;
import javax.imageio.ImageIO;

/** Desktop AWT Canvas shim renderer; production vector/cache classes are compiled unchanged. */
public final class TouchIconRender {
    private static final int TILE=160;
    private static void check(boolean ok,String message){if(!ok)throw new AssertionError(message);}
    private static BufferedImage background(boolean photo,int seed) {
        BufferedImage image=new BufferedImage(TILE,TILE,BufferedImage.TYPE_INT_ARGB);
        Graphics2D g=image.createGraphics();
        if(!photo){g.setColor(Color.WHITE);g.fillRect(0,0,TILE,TILE);}
        else {
            for(int y=0;y<TILE;y++)for(int x=0;x<TILE;x++){
                int n=((x*37+y*19+seed*71)^(x*y*3))&31;
                int r=Math.min(255,24+x/2+n),green=Math.min(255,31+y/3+n),b=Math.min(255,42+(x+y)/5+n);
                image.setRGB(x,y,0xFF000000|(r<<16)|(green<<8)|b);
            }
            g.setColor(new Color(110,126,139,55));g.fillOval(8+seed%17,10,92,74);
            g.setColor(new Color(8,18,27,90));g.fillRect(0,112,TILE,48);
        }
        g.dispose();return image;
    }
    private static BufferedImage glyph(int icon,int alpha) { return glyph(icon,alpha,0xFFFFFFFF); }
    private static BufferedImage glyph(int icon,int alpha,int rgb) {
        Bitmap bitmap=Bitmap.createBitmap(TILE,TILE,Bitmap.Config.ARGB_8888);
        TouchIcons.draw(new Canvas(bitmap),new Paint(Paint.ANTI_ALIAS_FLAG),icon,80,80,128,(alpha<<24)|(rgb&0xFFFFFF));
        return bitmap.image();
    }
    private static BufferedImage composite(BufferedImage back,BufferedImage top) {
        BufferedImage out=new BufferedImage(TILE,TILE,BufferedImage.TYPE_INT_ARGB);
        Graphics2D g=out.createGraphics();g.drawImage(back,0,0,null);g.drawImage(top,0,0,null);g.dispose();return out;
    }
    private static void verifyIconAlpha(int icon,int percent) {
        BufferedImage mask=glyph(icon,255),im=glyph(icon,Math.round(percent*2.55f));
        int expected=Math.round(percent*2.55f),core=0;java.util.HashSet<Integer> interior=new java.util.HashSet<>();
        for(int y=8;y<TILE-8;y++)for(int x=8;x<TILE-8;x++)if((mask.getRGB(x,y)>>>24)==255) {
            interior.add(im.getRGB(x,y)>>>24);core++;
        }
        check(core>0,"no fully covered interior pixels in icon="+icon+" alpha="+percent);
        check(interior.size()==1&&interior.contains(expected),"distinct interior alpha values="+interior+" icon="+icon+" opacity="+percent);
    }
    private static void renderAlpha(File out) throws Exception {
        int count=TouchIcons.RUN,cols=7,rows=(count+cols-1)/cols;
        BufferedImage sheet=new BufferedImage(cols*TILE*4,rows*TILE,BufferedImage.TYPE_INT_ARGB);
        Graphics2D g=sheet.createGraphics();
        for(int icon=1;icon<=count;icon++){
            verifyIconAlpha(icon,20);verifyIconAlpha(icon,50);
            BufferedImage low=glyph(icon,51,0xFF12161C),half=glyph(icon,128,0xFF12161C);
            BufferedImage photoLow=glyph(icon,51),photoHalf=glyph(icon,128);
            int cell=icon-1,cx=(cell%cols)*TILE*4,cy=(cell/cols)*TILE;
            g.drawImage(composite(background(false,cell),low),cx,cy,null);
            g.drawImage(composite(background(false,cell),half),cx+TILE,cy,null);
            g.drawImage(composite(background(true,cell),photoLow),cx+TILE*2,cy,null);
            g.drawImage(composite(background(true,cell),photoHalf),cx+TILE*3,cy,null);
        }
        g.dispose();ImageIO.write(sheet,"png",out);
    }
    private static void verifyLayerAlpha(BufferedImage mask,BufferedImage actual,int expected,String label) {
        java.util.HashSet<Integer> alpha=new java.util.HashSet<>();int interior=0;
        for(int y=8;y<TILE-8;y++)for(int x=8;x<TILE-8;x++)if((mask.getRGB(x,y)>>>24)==255){alpha.add(actual.getRGB(x,y)>>>24);interior++;}
        check(interior>0&&alpha.size()==1&&alpha.contains(expected),"nonuniform layer alpha "+label+": "+alpha);
    }
    private static void verifyScaledAlpha(BufferedImage opaque,BufferedImage faded,float opacity,String label) {
        int checked=0;
        for(int y=0;y<TILE;y++)for(int x=0;x<TILE;x++) {
            int source=opaque.getRGB(x,y)>>>24,actual=faded.getRGB(x,y)>>>24;
            if(source==0)continue;
            int expected=Math.round(source*opacity);
            check(Math.abs(actual-expected)<=1,"opacity not applied uniformly "+label+" at "+x+","+y+": "+actual+" != "+expected);
            checked++;
        }
        check(checked>100,"empty alpha composition "+label);
    }
    private static void renderCrouch(File out) throws Exception {
        int[] icons={TouchIcons.DUCK,TouchIcons.FIRE,TouchIcons.JUMP,TouchIcons.RUN};
        int[] sizes={48,96,256};
        BufferedImage sheet=new BufferedImage(4*256,3*256,BufferedImage.TYPE_INT_ARGB);
        Graphics2D g=sheet.createGraphics();g.setColor(new Color(26,33,40));g.fillRect(0,0,sheet.getWidth(),sheet.getHeight());
        for(int row=0;row<sizes.length;row++)for(int col=0;col<icons.length;col++){
            int side=sizes[row],x=col*256+(256-side)/2,y=row*256+(256-side)/2;
            Bitmap b=Bitmap.createBitmap(side,side,Bitmap.Config.ARGB_8888);
            TouchIcons.draw(new Canvas(b),new Paint(Paint.ANTI_ALIAS_FLAG),icons[col],side/2f,side/2f,side*.78f,0xFFFFFFFF);
            g.drawImage(b.image(),x,y,null);
        }
        g.dispose();ImageIO.write(sheet,"png",out);
    }
    public static void main(String[] args)throws Exception {
        File folder=new File(args[0]);folder.mkdirs();renderAlpha(new File(folder,"icons_alpha.png"));renderCrouch(new File(folder,"crouch.png"));
    }
}
