package android.graphics;
import java.awt.BasicStroke;
public final class Paint {
    public static final int ANTI_ALIAS_FLAG=1,FILTER_BITMAP_FLAG=2;
    public enum Style { FILL,STROKE,FILL_AND_STROKE }
    public enum Cap { BUTT,ROUND,SQUARE }
    public enum Join { MITER,ROUND,BEVEL }
    private int color=0xFF000000,alpha=255;
    private float strokeWidth=1;
    private Style style=Style.FILL;
    private Cap cap=Cap.BUTT;
    private Join join=Join.MITER;
    public Paint(){}
    public Paint(int flags){}
    public void setColor(int c){color=c;}
    public int getColor(){return color;}
    public void setAlpha(int a){alpha=Math.max(0,Math.min(255,a));}
    public int getAlpha(){return alpha;}
    public void setStyle(Style s){style=s;}
    public Style getStyle(){return style;}
    public void setStrokeWidth(float v){strokeWidth=v;}
    public float getStrokeWidth(){return strokeWidth;}
    public void setStrokeCap(Cap v){cap=v;}
    public Cap getStrokeCap(){return cap;}
    public void setStrokeJoin(Join v){join=v;}
    public Join getStrokeJoin(){return join;}
    public void setColorFilter(Object ignored){}
    java.awt.Color awtColor(){int a=(color>>>24)*alpha/255;return new java.awt.Color((color&0xFFFFFF)|(a<<24),true);}
    java.awt.Stroke stroke(){int c=cap==Cap.ROUND?BasicStroke.CAP_ROUND:cap==Cap.SQUARE?BasicStroke.CAP_SQUARE:BasicStroke.CAP_BUTT;
        int j=join==Join.ROUND?BasicStroke.JOIN_ROUND:join==Join.BEVEL?BasicStroke.JOIN_BEVEL:BasicStroke.JOIN_MITER;
        return new BasicStroke(Math.max(.1f,strokeWidth),c,j);}
}
