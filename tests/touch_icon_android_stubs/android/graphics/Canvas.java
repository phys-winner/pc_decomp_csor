package android.graphics;
import java.awt.AlphaComposite;
import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.geom.AffineTransform;
import java.awt.geom.Arc2D;
import java.awt.geom.Ellipse2D;
import java.awt.geom.Line2D;
import java.awt.geom.Rectangle2D;
import java.awt.geom.RoundRectangle2D;
import java.util.ArrayDeque;
public final class Canvas {
    private final Bitmap target;
    private final Graphics2D g;
    private final ArrayDeque<AffineTransform> stack=new ArrayDeque<>();
    public Canvas(Bitmap bitmap){target=bitmap;g=bitmap.image.createGraphics();g.setRenderingHint(RenderingHints.KEY_ANTIALIASING,RenderingHints.VALUE_ANTIALIAS_ON);g.setRenderingHint(RenderingHints.KEY_INTERPOLATION,RenderingHints.VALUE_INTERPOLATION_BILINEAR);}
    public int save(){stack.push(g.getTransform());return stack.size();}
    public void restore(){g.setTransform(stack.pop());}
    public void translate(float x,float y){g.translate(x,y);}
    public void scale(float x,float y){g.scale(x,y);}
    private void setup(Paint p){g.setColor(p.awtColor());g.setStroke(p.stroke());}
    private void shape(java.awt.Shape s,Paint p){setup(p);if(p.getStyle()!=Paint.Style.STROKE)g.fill(s);if(p.getStyle()!=Paint.Style.FILL)g.draw(s);}
    public void drawCircle(float x,float y,float r,Paint p){shape(new Ellipse2D.Float(x-r,y-r,2*r,2*r),p);}
    public void drawOval(RectF r,Paint p){shape(new Ellipse2D.Float(r.left,r.top,r.right-r.left,r.bottom-r.top),p);}
    public void drawRect(float l,float t,float r,float b,Paint p){shape(new Rectangle2D.Float(l,t,r-l,b-t),p);}
    public void drawRoundRect(RectF r,float rx,float ry,Paint p){shape(new RoundRectangle2D.Float(r.left,r.top,r.right-r.left,r.bottom-r.top,rx*2,ry*2),p);}
    public void drawRoundRect(float l,float t,float r,float b,float rx,float ry,Paint p){shape(new RoundRectangle2D.Float(l,t,r-l,b-t,rx*2,ry*2),p);}
    public void drawArc(RectF r,float start,float sweep,boolean useCenter,Paint p){Arc2D a=new Arc2D.Float(r.left,r.top,r.right-r.left,r.bottom-r.top,-start,-sweep,useCenter?Arc2D.PIE:Arc2D.OPEN);shape(a,p);}
    public void drawLine(float x1,float y1,float x2,float y2,Paint p){setup(p);g.draw(new Line2D.Float(x1,y1,x2,y2));}
    public void drawPath(Path path,Paint p){shape(path.path,p);}
    public void drawBitmap(Bitmap bitmap,Rect ignored,RectF dst,Paint p){
        int x1=Math.round(dst.left),y1=Math.round(dst.top),x2=Math.round(dst.right),y2=Math.round(dst.bottom);
        int oldAlpha=255;
        if(p!=null){oldAlpha=(p.getColor()>>>24)*p.getAlpha()/255;g.setComposite(AlphaComposite.getInstance(AlphaComposite.SRC_OVER,oldAlpha/255f));}
        g.drawImage(bitmap.image,x1,y1,x2,y2,null);g.setComposite(AlphaComposite.SrcOver);
    }
}
