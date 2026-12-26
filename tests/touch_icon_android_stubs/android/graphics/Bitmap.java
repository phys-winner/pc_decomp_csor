package android.graphics;
import java.awt.image.BufferedImage;
public final class Bitmap {
    public enum Config { ARGB_8888 }
    final BufferedImage image;
    private Bitmap(int w,int h){image=new BufferedImage(w,h,BufferedImage.TYPE_INT_ARGB);}
    public static Bitmap createBitmap(int w,int h,Config config){return new Bitmap(w,h);}
    public int getWidth(){return image.getWidth();}
    public int getHeight(){return image.getHeight();}
    public BufferedImage image(){return image;}
    public void eraseColor(int color){java.awt.Graphics2D g=image.createGraphics();g.setComposite(java.awt.AlphaComposite.Src);g.setColor(new java.awt.Color(color,true));g.fillRect(0,0,getWidth(),getHeight());g.dispose();}
}
