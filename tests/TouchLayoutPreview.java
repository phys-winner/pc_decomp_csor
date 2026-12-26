import java.awt.BasicStroke;
import java.awt.Color;
import java.awt.Font;
import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.image.BufferedImage;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.List;
import javax.imageio.ImageIO;
import java.io.File;

/** Renders real compiled TouchLayout placement results by reflection across port packages. */
public final class TouchLayoutPreview {
    static final float W=2400,H=1080,D=2.75f,UI=1.5f;
    static final String[] NAMES={"Fire","Alt","Jump","Crouch","Sprint","Weapon"};
    static final int[] COLORS={0xFFED8E37,0xFF69C2F0,0xFF65C681,0xFFE6C65D,0xFFA77AE0,0xFFEE7070};
    static Field field(Class<?> c,String name)throws Exception{Field f=c.getDeclaredField(name);f.setAccessible(true);return f;}
    static Method method(Class<?> c,String name,Class<?>...types)throws Exception{Method m=c.getDeclaredMethod(name,types);m.setAccessible(true);return m;}
    static float[] callFloatArray(Class<?> c,String name,Class<?>[] types,Object...args)throws Exception{return (float[])method(c,name,types).invoke(null,args);}
    static Object call(Class<?> c,String name,Class<?>[] types,Object...args)throws Exception{return method(c,name,types).invoke(null,args);}
    static final class Result {float[][] points=new float[6][2];float[] pause;}
    static Result calculate(Class<?> c,String version)throws Exception {
        boolean left=false;float scale=(Float)call(c,"fitScale",new Class[]{float.class,float.class},1f,H/D);
        @SuppressWarnings("unchecked") ArrayList<float[]> reserved=new ArrayList<>(),placed=new ArrayList<>(),squares=new ArrayList<>();
        float clear=(Float)call(c,"hudClear",new Class[]{float.class,float.class},D,H);
        call(c,"reserveHud",new Class[]{float.class,float.class,float.class,float.class,float.class,float.class,List.class},0f,0f,W,H,UI,clear,reserved);
        int[] cluster=(int[])field(c,"CLUSTER").get(null),order=(int[])field(c,"ORDER").get(null);
        for(int id:cluster){float size=(Float)call(c,"size",new Class[]{int.class,float.class,float.class},id,D,scale);
            float[] at=callFloatArray(c,"anchor",new Class[]{int.class,float.class,float.class,float.class,float.class,float.class,float.class,boolean.class},id,0f,0f,W,H,D,scale,left);
            squares.add(new float[]{at[0]-size/2,at[1]-size/2,at[0]+size/2,at[1]+size/2});}
        float gap=(version.equals("new")?8:4)*D;
        float[] shift=(float[])call(c,"clusterShift",new Class[]{List.class,float.class,float.class,float.class,float.class,List.class,float.class,float.class,boolean.class},squares,0f,0f,W,H,reserved,gap,4*D,left);
        float sx=shift==null?0:shift[0],sy=shift==null?0:shift[1];
        float[] pr=callFloatArray(c,"pauseCorner",new Class[]{float.class},D);placed.add(pr);
        Result result=new Result();result.pause=new float[]{(pr[0]+pr[2])/2,(pr[1]+pr[3])/2};
        for(int id:order)if(id>=0&&id<6){float size=(Float)call(c,"size",new Class[]{int.class,float.class,float.class},id,D,scale);
            float[] at=callFloatArray(c,"anchor",new Class[]{int.class,float.class,float.class,float.class,float.class,float.class,float.class,boolean.class},id,0f,0f,W,H,D,scale,left);
            float cx=at[0]+sx,cy=at[1]+sy;
            boolean fits=false;
            if(!version.equals("bio"))fits=(Boolean)call(c,"circleFits",new Class[]{float.class,float.class,float.class,List.class,List.class,float.class},cx,cy,size,placed,reserved,gap);
            float[] r=fits?new float[]{cx-size/2,cy-size/2,cx+size/2,cy+size/2}:
                callFloatArray(c,"place",new Class[]{float.class,float.class,float.class,float.class,float.class,float.class,float.class,float.class,float.class,List.class,List.class},cx,cy,size,0f,0f,W,H,4*D,gap,placed,reserved);
            if(r==null)throw new AssertionError("no location for "+id+" in "+version);
            placed.add(r);result.points[id]=new float[]{(r[0]+r[2])/2,(r[1]+r[3])/2};
        }
        return result;
    }
    static void drawPanel(Graphics2D root,Class<?> c,String name,String version,int offset)throws Exception {
        Graphics2D g=(Graphics2D)root.create();g.translate(offset,0);g.scale(1f/3f,1f/3f);
        g.setColor(new Color(19,24,30));g.fillRect(0,0,(int)W,(int)H);
        g.setColor(new Color(35,44,52));g.setStroke(new BasicStroke(2));
        for(int x=0;x<W;x+=120)g.drawLine(x,0,x,(int)H);for(int y=0;y<H;y+=120)g.drawLine(0,y,(int)W,y);
        g.setColor(new Color(80,135,160));g.setStroke(new BasicStroke(3));g.drawRect(2,2,(int)W-4,(int)H-4);
        Result r=calculate(c,version);
        // The stick is a free touch zone, not a fixed control-layout anchor.
        g.setColor(new Color(55,126,220,38));g.fillOval(0,650,520,430);
        g.setColor(new Color(91,155,255,120));g.setStroke(new BasicStroke(3));g.drawOval(36,730,260,260);
        g.setFont(new Font("SansSerif",Font.PLAIN,32));g.setColor(new Color(190,205,216));g.drawString("Free stick zone",24,720);
        float[] p=r.pause;g.setColor(new Color(35,42,49));g.fillOval(Math.round(p[0]-D*22),Math.round(p[1]-D*22),Math.round(D*44),Math.round(D*44));
        g.setColor(Color.WHITE);g.setStroke(new BasicStroke(4));g.drawOval(Math.round(p[0]-D*22),Math.round(p[1]-D*22),Math.round(D*44),Math.round(D*44));
        g.setFont(new Font("SansSerif",Font.BOLD,26));g.drawString("P",Math.round(p[0]-8),Math.round(p[1]+9));
        for(int id=0;id<6;id++){
            float x=r.points[id][0],y=r.points[id][1],radius=(Float)call(c,"size",new Class[]{int.class,float.class,float.class},id,D,(Float)call(c,"fitScale",new Class[]{float.class,float.class},1f,H/D))*.5f;
            g.setColor(new Color(COLORS[id],true));g.fillOval(Math.round(x-radius),Math.round(y-radius),Math.round(radius*2),Math.round(radius*2));
            g.setColor(new Color(245,248,250,235));g.setStroke(new BasicStroke(3));g.drawOval(Math.round(x-radius),Math.round(y-radius),Math.round(radius*2),Math.round(radius*2));
            g.setFont(new Font("SansSerif",Font.BOLD,24));g.drawString(NAMES[id],Math.round(x-radius*.75f),Math.round(y+8));
        }
        g.setFont(new Font("SansSerif",Font.BOLD,42));g.setColor(Color.WHITE);g.drawString(name,40,60);
        g.dispose();
        Result result=r;
    }
    static void printPositions(String name,Result r){
        System.out.println(name+" (dp from right edge, from bottom; pause x/y from left/top):");
        for(int i=0;i<6;i++)System.out.printf(java.util.Locale.US,"  %-7s %.1f, %.1f%n",NAMES[i],(W-r.points[i][0])/D,(H-r.points[i][1])/D);
        System.out.printf(java.util.Locale.US,"  Pause   %.1f, %.1f from left/top%n",r.pause[0]/D,r.pause[1]/D);
    }
    public static void main(String[] args)throws Exception{
        Class<?> old=Class.forName("org.cryostasis.oldport.TouchLayout"),now=Class.forName("org.cryostasis.port.TouchLayout"),bio=Class.forName("org.bioshock.refport.TouchLayout");
        BufferedImage image=new BufferedImage(2400,360,BufferedImage.TYPE_INT_ARGB);Graphics2D g=image.createGraphics();
        g.setRenderingHint(RenderingHints.KEY_ANTIALIASING,RenderingHints.VALUE_ANTIALIAS_ON);
        drawPanel(g,old,"OLD b29","old",0);drawPanel(g,now,"NEW Cryostasis","new",800);drawPanel(g,bio,"BioShock","bio",1600);g.dispose();
        ImageIO.write(image,"png",new File(args[0]));
        printPositions("OLD b29",calculate(old,"old"));printPositions("NEW Cryostasis",calculate(now,"new"));printPositions("BioShock",calculate(bio,"bio"));
    }
}
