package android.graphics;
import java.awt.geom.Path2D;
public final class Path {
    final Path2D.Float path=new Path2D.Float();
    public void reset(){path.reset();}
    public void moveTo(float x,float y){path.moveTo(x,y);}
    public void lineTo(float x,float y){path.lineTo(x,y);}
    public void cubicTo(float a,float b,float c,float d,float e,float f){path.curveTo(a,b,c,d,e,f);}
    public void close(){path.closePath();}
}
