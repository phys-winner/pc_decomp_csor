package org.cryostasis.port;

import java.awt.Font;
import java.awt.font.FontRenderContext;
import java.util.Locale;

public final class WeaponLabelLayoutTest {
    private static void check(boolean ok,String message) {
        if(!ok)throw new AssertionError(message);
    }
    private static final Font BASE=new Font(Font.SANS_SERIF,Font.PLAIN,12);
    private static final FontRenderContext FRC=new FontRenderContext(null,true,true);
    private static final WeaponLabelLayout.Widths WIDTHS=new WeaponLabelLayout.Widths(){
        @Override public float measure(String value,float size) {
            return (float)BASE.deriveFont(size).getStringBounds(value,FRC).getWidth();
        }
    };
    private static final WeaponLabelLayout.Fit FIT=new WeaponLabelLayout.Fit();
    private static final String[] RU={"Сигнальный пистолет","Мосина с прицелом","Большой вентиль","Пожарный топор","Вальтер AC-1940",
        "Цепь с замком","Обогреватель","Винтовка Мосина","Кулаки M3","Кулаки"};
    private static final String[] EN={"Mosin with scope","Walther AC-1940","Lock and chain","Heater","Mosin rifle",
        "Flare pistol","Big valve","Fire axe","M3 fists","Fists"};
    private static final float[][] SCREENS={{800,360,1},{960,432,1},{2400,1080,2.75f},{1280,800,1}};
    private static final String[] SCREEN_NAMES={"800x360","960x432","phone-2400x1080@2.75","1280x800"};
    private static final float[] SCALES={.65f,1f,1.5f,1.6f};
    private static final float[][] TABLE_MIN=new float[2][16];
    private static int slotOnly,omittedNames,failedPhoneMinimum;
    private static float worstPhoneDp=Float.POSITIVE_INFINITY;
    private static String worstPhoneCase="";

    private static final class Names implements WeaponLabelLayout.Source {
        final String[] values;final int weapons,sectors;
        Names(String[] values,int weapons,int sectors){this.values=values;this.weapons=weapons;this.sectors=sectors;}
        @Override public String name(int index){return index<weapons?values[index%values.length]:null;}
        @Override public String key(int index){return Integer.toString(index==9?0:index+1);}
    }
    private static int tableIndex(int screen,int scale) { return screen*4+scale; }
    private static void checkSectorCorners(WeaponLabelLayout.Fit fit,float inner,float outer,int sectors,int index,float margin,String context) {
        check(WeaponLabelLayout.cornersFit(fit.radius,fit.width*.5f+margin,fit.height*.5f+margin,inner,outer,
            (float)(Math.PI*2*index/sectors),(float)Math.tan(Math.PI/sectors),sectors),context+" padded block leaves ring/sector");
    }
    private static float outerRadius(Names names,int screen,int scaleIndex,boolean pie) {
        float[] s=SCREENS[screen];float scale=SCALES[scaleIndex],density=s[2];
        float shortSide=Math.min(s[0],s[1]),cap=shortSide*.5f-density;
        float oldCap=shortSide*.45f;
        float floor=Math.min((pie?(names.sectors>5?128:118):112)*density*scale,oldCap);
        float keySize=(pie?6:7)*density;
        return WeaponLabelLayout.smallestOuterRadius(names,WIDTHS,names.sectors,pie?.36f:.28f,0,keySize,3*density,
            density,9,floor,cap,FIT);
    }
    private static float normalSize(Names names,int screen,int scaleIndex,boolean pie,float outer) {
        float[] s=SCREENS[screen];float scale=SCALES[scaleIndex],density=s[2];
        int max=Math.max(9,(int)Math.floor(13*scale+.001f));
        float common=WeaponLabelLayout.largestCommonSize(names,WIDTHS,names.sectors,outer*(pie?.36f:.28f),outer,0,
            (pie?6:7)*density,3*density,density,max,9,FIT);
        return common>0?common:WeaponLabelLayout.largestCommonSize(names,WIDTHS,names.sectors,outer*(pie?.36f:.28f),outer,0,
            (pie?6:7)*density,3*density,density,8,7,FIT);
    }
    private static float checkCase(String[] values,int weapons,int screen,int scaleIndex,boolean pie,String label) {
        float[] s=SCREENS[screen];float density=s[2],scale=SCALES[scaleIndex];
        int sectors=weapons+(pie?5:0);Names names=new Names(values,weapons,sectors);
        float outer=outerRadius(names,screen,scaleIndex,pie),inner=outer*(pie?.36f:.28f),common=normalSize(names,screen,scaleIndex,pie,outer);
        float used=Float.POSITIVE_INFINITY,keySize=(pie?6:7)*density;
        for(int i=0;i<weapons;++i) {
            String name=names.name(i),key=names.key(i);boolean visible=false;
            if(common>0&&WeaponLabelLayout.fitSector(name,key,WIDTHS,common,keySize,inner,outer,sectors,i,0,3*density,FIT)) {
                check(FIT.size==common,label+" inconsistent shared size");
                check(FIT.lines==2?(FIT.first+" "+FIT.second).equals(name):FIT.first.equals(name),label+" lost name text");
                checkSectorCorners(FIT,inner,outer,sectors,i,3*density,label);
                visible=true;used=Math.min(used,FIT.size/density);
            } else {
                for(float size=7*density;size>=6*density-.001f;size-=.5f*density) {
                    if(WeaponLabelLayout.fitSector(name,key,WIDTHS,size,6*density,inner,outer,sectors,i,0,3*density,FIT)) {
                        check(FIT.lines==2?(FIT.first+" "+FIT.second).equals(name):FIT.first.equals(name),label+" lost emergency caption");
                        checkSectorCorners(FIT,inner,outer,sectors,i,3*density,label+" emergency");
                        visible=true;used=Math.min(used,FIT.size/density);break;
                    }
                }
                if(!visible) {
                    check(WeaponLabelLayout.fitSlot(key,WIDTHS,6*density,inner,outer,sectors,i,0,3*density,FIT),label+" slot number cannot fit");
                    check(FIT.lines==0,label+" slot-only fallback has a name");
                    checkSectorCorners(FIT,inner,outer,sectors,i,3*density,label+" slot");
                    visible=true;++slotOnly;
                }
            }
            check(visible,label+" omitted caption and slot");
            check(WeaponLabelLayout.fitSlot(key,WIDTHS,6*density,inner,outer,sectors,i,0,3*density,FIT),
                label+" cannot preserve its slot in slot-only fallback");
            checkSectorCorners(FIT,inner,outer,sectors,i,3*density,label+" slot fallback");
            float centreRadius=inner-1.5f*density;
            boolean centreFits=WeaponLabelLayout.fitCircle(name,WIDTHS,centreRadius,Math.max(9*density,10*density*scale),
                2*density,1*density,FIT);
            if(!centreFits)++omittedNames;
            check(centreFits,label+" selected centre name does not fit: "+name);
            check(Math.hypot(FIT.width*.5f+1*density,FIT.height*.5f+1*density)<=centreRadius+.01f,label+" centre leaves inner circle");
            if(name.indexOf(' ')>=0)check(FIT.lines==2,label+" centre label is not two lines");
        }
        check(outer>=0,label+" invalid radius");
        TABLE_MIN[pie?1:0][tableIndex(screen,scaleIndex)]=Math.min(
            TABLE_MIN[pie?1:0][tableIndex(screen,scaleIndex)]==0?Float.POSITIVE_INFINITY:TABLE_MIN[pie?1:0][tableIndex(screen,scaleIndex)],used);
        return common;
    }
    private static void defaultPhoneCase() {
        for(boolean russian:new boolean[]{false,true}) {
            String[] values=russian?RU:EN;
            String[] worst=new String[10];System.arraycopy(values,0,worst,0,10);
            for(int count=2;count<=10;++count) {
                Names names=new Names(values,count,count);
                float outer=outerRadius(names,2,2,false),size=normalSize(names,2,2,false,outer),dp=size/2.75f;
                if(dp<9-.01f) {
                    ++failedPhoneMinimum;
                    if(dp<worstPhoneDp){worstPhoneDp=dp;worstPhoneCase=(russian?"RU":"EN")+" picker "+count+" weapons; R="+(outer/2.75f)+"dp";}
                }
                checkCase(values,count,2,2,false,"phone default "+(russian?"RU":"EN")+" picker "+count);
            }
            for(int count=2;count<=10;++count) {
                Names mixed=new Names(worst,count,count);
                float outer=outerRadius(mixed,2,2,false),size=normalSize(mixed,2,2,false,outer),dp=size/2.75f;
                if(dp<9-.01f) {
                    ++failedPhoneMinimum;
                    if(dp<worstPhoneDp){worstPhoneDp=dp;worstPhoneCase=(russian?"RU":"EN")+" worst picker "+count+" weapons; R="+(outer/2.75f)+"dp";}
                }
                checkCase(worst,count,2,2,false,"phone default worst "+(russian?"RU":"EN")+" picker "+count);
                for(int type=0;type<64;++type) {
                    Names oneType=new Names(new String[]{WeaponNames.name(type,russian)},count,count);
                    outer=outerRadius(oneType,2,2,false);size=normalSize(oneType,2,2,false,outer);dp=size/2.75f;
                    if(dp<9-.01f) {
                        ++failedPhoneMinimum;
                        if(dp<worstPhoneDp){worstPhoneDp=dp;worstPhoneCase=(russian?"RU":"EN")+" type "+type+" picker "+count+" weapons; R="+(outer/2.75f)+"dp";}
                    }
                }
            }
        }
        if(failedPhoneMinimum==0)System.out.println("PHONE DEFAULT scale=1.5: all EN/RU pickers 2..10 and mixed worst-name sets use >=9dp");
        else System.out.println("PHONE DEFAULT scale=1.5: minimum "+worstPhoneDp+"dp; failures="+failedPhoneMinimum+"; worst="+worstPhoneCase);
    }
    public static void main(String[] args) {
        for(int screen=0;screen<SCREENS.length;++screen)for(int scale=0;scale<SCALES.length;++scale)
            for(boolean russian:new boolean[]{false,true})for(int weapons=2;weapons<=10;++weapons) {
                String[] values=russian?RU:EN;
                String[] mixed=new String[weapons];for(int i=0;i<weapons;++i)mixed[i]=values[i%values.length];
                for(boolean pie:new boolean[]{false,true}) {
                    String kind=pie?"action":"picker";
                    checkCase(values,weapons,screen,scale,pie,kind+" "+(russian?"RU":"EN")+" "+weapons+" "+SCREEN_NAMES[screen]+" x"+SCALES[scale]);
                    checkCase(mixed,weapons,screen,scale,pie,kind+" mixed "+(russian?"RU":"EN")+" "+weapons+" "+SCREEN_NAMES[screen]+" x"+SCALES[scale]);
                }
            }
        // Every localized/fallback weapon id is exercised with each count, scale, display and wheel.
        for(boolean russian:new boolean[]{false,true})for(int type=0;type<64;++type)
            for(int screen=0;screen<SCREENS.length;++screen)for(int scale=0;scale<SCALES.length;++scale)
                for(int weapons=2;weapons<=10;++weapons)for(boolean pie:new boolean[]{false,true}) {
                    String name=WeaponNames.name(type,russian);
                    checkCase(new String[]{name},weapons,screen,scale,pie,"type "+type+" "+(russian?"RU":"EN"));
                }
        defaultPhoneCase();
        check(omittedNames==0,"omitted names="+omittedNames);
        System.out.println("OMITTED NAMES="+omittedNames+" (every sector has a caption or slot; selected full name fits the centre); slot-only fallbacks="+slotOnly);
        System.out.println("Smallest used sector text (dp), picker/action by screen and scale:");
        for(int screen=0;screen<SCREENS.length;++screen)for(int scale=0;scale<SCALES.length;++scale) {
            int i=tableIndex(screen,scale);
            System.out.printf(Locale.ROOT,"%s x%.2f picker %.1f / action %.1f%n",SCREEN_NAMES[screen],SCALES[scale],TABLE_MIN[0][i],TABLE_MIN[1][i]);
        }
    }
}
