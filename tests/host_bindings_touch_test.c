/* Real input.c, fake guest script memory, snapshots as the sole input oracle.
 * Include the implementation to exercise its private sampler and pad entry. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef GPTR
#include "../android/host/input.c"

static uint64_t test_now = UINT64_C(1000000000);
void void_log(const char *fmt, ...) { (void)fmt; }
uint64_t void_monotonic_ns(void) { return test_now; }
uint32_t void_tick_ms(void) { return (uint32_t)(test_now / 1000000); }
void void_post_message(uint32_t h, uint32_t m, uint32_t w, uint32_t l)
{ (void)h; (void)m; (void)w; (void)l; }
uint32_t void_window_main(void) { return 0; }
int void_machine_is_owned(void) { return 1; }
int void_vm_readable(uint32_t a, uint32_t n)
{ return (a >= 0x087C1998u && (uint64_t)a+n <= 0x087E599Cu) || (a == 0x006DC7E8u && n <= 4); }
int void_vm_writable(uint32_t a, uint32_t n) { return void_vm_readable(a,n); }

static const uint32_t names_at=0x087C1998u, values_at=0x087E1998u;
static unsigned count;
static int failures, case_start;
static char current_case;
static void check(int ok, const char *why)
{ if (!ok) { ++failures; printf("FAIL %c: %s\n", current_case, why); } }
static void begin(char c) { current_case=c; case_start=failures; }
static void end(void) { printf("%c: %s\n",current_case, failures==case_start ? "PASS" : "FAIL"); }
static void add(const char *name, float value)
{
    strcpy((char *)ADDR(names_at+count*32),name);
    memcpy((void *)ADDR(values_at+count*4),&value,4); ++count;
}
static void value(const char *name, float v)
{
    int i=cryo_input_variable_index((char *)ADDR(names_at),count,name,-1);
    check(i>=0,"fixture variable exists");
    if(i>=0) memcpy((void *)ADDR(values_at+i*4),&v,4);
}
static float get(const char *name)
{
    float v=0; int i=cryo_input_variable_index((char *)ADDR(names_at),count,name,-1);
    check(i>=0,"fixture read exists");
    if(i>=0) memcpy(&v,(void *)ADDR(values_at+i*4),4); return v;
}
static void sample(void) { test_now+=UINT64_C(200000000); weapon_sample_script(); }
static void snapshot(int dik, int button, int wheel, const char *phase)
{
    uint8_t keys[256],buttons[8]; int32_t dx,dy,dz;
    void_input_keyboard_snapshot(keys); void_input_mouse_snapshot(&dx,&dy,&dz,buttons);
    for(int i=0;i<256;++i) if(!!keys[i] != (i==dik)) {
        char msg[160]; snprintf(msg,sizeof msg,"%s key %02X expected=%d actual=%d",phase,i,i==dik,!!keys[i]); check(0,msg);
    }
    for(int i=0;i<8;++i) if(!!buttons[i] != (i==button)) {
        char msg[160]; snprintf(msg,sizeof msg,"%s button %d expected=%d actual=%d",phase,i,i==button,!!buttons[i]); check(0,msg);
    }
    check(dz==wheel,phase); check(dx==0 && dy==0,"no unintended mouse motion");
}
static void neutral(void)
{
    pad_set(1,0,0,0,0,0,0,0); snapshot(-1,-1,0,"pad neutral before disconnect");
    pad_set(0,0,0,0,0,0,0,0); void_input_touch_reset();
    snapshot(-1,-1,0,"reset neutral");
    /* The fixture has no guest message pump; retire its unconsumed queue. */
    pending_count=0;
}
static void fixture(const uint8_t codes[CRYO_BIND_COUNT], int zoom)
{
    neutral(); cryo_mode=2; touch_cursor_context=2; play_bindings_read=0;
    memset((void *)ADDR(names_at),0,64*32); count=0;
    for(int i=0;i<CRYO_BIND_COUNT;++i) { char n[32]; add(cryo_bind_name(i,n),codes[i]); }
    add("controls.zoom_as_use",(float)zoom); add("map_loaded",1); add("weapon_initialized",1);
    add("weaponshowuse",0); add("use.show",0); add("extcameramode",0);
    add("zoom_power",1); add("weapon_forced_down",0); add("pics_mode",0);
    MEM32(0x087E5998u)=count; MEM32(0x006DC7E8u)=0;
}
static void stock(uint8_t *codes)
{ for(int i=0;i<CRYO_BIND_COUNT;++i) codes[i]=cryo_bind_stock(i); }
/* Sources 32..35 are up/down/left/right; other sources are touch bits. */
static void submit_test(int pad, int source, int down)
{
    float x=0,y=0; uint32_t mask=0,b=0,lt=0,rt=0;
    if(down) {
        if(source>=32) { x=source==34?-1:source==35?1:0; y=source==32?1:source==33?-1:0; }
        else mask=1u<<source;
        if(source==0)rt=255; if(source==1)lt=255;
        switch(source) {
        case 2:b=0x1000;break; case 3:b=0x2000;break; case 4:b=0x0040;break;
        case 5:b=0x0200;break; case 6:b=0x0100;break; case 8:b=0x0020;break;
        case 23:b=0x4000;break; case 24:b=0x8000;break;
        }
    }
    test_now+=UINT64_C(30000000);
    if(pad) check(pad_set(1,b,lt,rt,(int)(x*30000),(int)(y*30000),0,0),"pad_set accepted");
    else void_input_touch(x,y,0,0,mask);
}
static void exercise(int pad,int source,int dik,int button,int wheel)
{
    neutral(); submit_test(pad,source,1); snapshot(dik,button,wheel,"press");
    submit_test(pad,source,1); snapshot(dik,button,0,"hold");
    submit_test(pad,source,0); snapshot(-1,-1,0,"release"); snapshot(-1,-1,0,"release stable");
    submit_test(pad,source,1); snapshot(dik,button,wheel,"repress");
    if(pad) pad_set(0,0,0,0,0,0,0,0);
    void_input_touch_reset(); snapshot(-1,-1,0,"cancel");
}
static void suite(void)
{
    const int sources[]={32,33,34,35,0,1,2,3,4,23,24,8,9,13,5,6};
    const int keys[]={0x11,0x1F,0x1E,0x20,-1,-1,0x39,0x1D,0x2A,0x13,0x21,0x3F,0x43,0x02,-1,-1};
    for(int pad=0;pad<2;++pad) for(int i=0;i<16;++i) {
        /* The pad has no quick-load or direct weapon-1 button. */
        if(pad && (sources[i]==9 || sources[i]==13)) continue;
        exercise(pad,sources[i],keys[i],i==4?0:i==5?1:-1,i==14?120:i==15?-120:0);
    }
}
int main(void)
{
    if(!VirtualAlloc((void *)(uintptr_t)VOID_GUEST_BASE,0x09000000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)) {
        fprintf(stderr,"guest memory allocation failed: %lu\n",GetLastError()); return 2;
    }
    uint8_t codes[CRYO_BIND_COUNT]; stock(codes);
    begin('A'); fixture(codes,1); sample(); suite();
    value("weaponshowuse",1); value("use.show",1); sample();
    for(int p=0;p<2;++p) exercise(p,1,-1,1,0); end();
    begin('B'); stock(codes); codes[CRYO_ACT_USE]=18; codes[CRYO_ACT_ZOOM]=146;
    codes[CRYO_ACT_NEXT]=148; codes[CRYO_ACT_PREVIOUS]=149; codes[CRYO_ACT_QLOAD]=66;
    codes[CRYO_BIND_OTHERS+1]=147; codes[CRYO_BIND_OTHERS+2]=25;
    codes[CRYO_BIND_OTHERS+5]=80; codes[CRYO_BIND_OTHERS+6]=79;
    fixture(codes,0); sample(); sample();
    for(int p=0;p<2;++p) {
        exercise(p,1,-1,1,0);
        for(int reach=1;reach>=0;--reach) {
            value("weaponshowuse",(float)reach); value("use.show",1); sample();
            neutral(); submit_test(p,1,1); snapshot(0x12,-1,0,"use press");
            value("weaponshowuse",0); value("use.show",0); sample(); sample();
            submit_test(p,1,1); snapshot(0x12,-1,0,"offer disappeared while held");
            submit_test(p,1,0); snapshot(-1,-1,0,"use release");
            value("weaponshowuse",(float)reach); value("use.show",1); sample();
            exercise(p,1,0x12,-1,0);
            value("weaponshowuse",0); value("use.show",0); sample(); sample();
        }
    } end();
    begin('C'); stock(codes); codes[0]=121;codes[1]=126;codes[2]=123;codes[3]=124;
    fixture(codes,1); sample();
    const int arrows[]={0xC8,0xD0,0xCB,0xCD};
    for(int p=0;p<2;++p)for(int i=0;i<4;++i)exercise(p,32+i,arrows[i],-1,0); end();
    begin('D'); memset(codes,0,sizeof codes); fixture(codes,1); sample();
    for(int i=0;i<CRYO_ACT_COUNT;++i) { char n[32]; check(get(cryo_bind_name(i,n))==cryo_bind_stock(i),"stock code repaired in guest table"); }
    suite(); end();
    begin('E'); stock(codes); codes[0]=145;codes[CRYO_ACT_FIRE]=0; fixture(codes,1);sample();
    int repaired=(int)get("controls.fire");check(repaired>0 && repaired<145,"fire repaired to key");
    for(int p=0;p<2;++p) { exercise(p,32,-1,0,0); exercise(p,0,cryo_key_dik((uint8_t)repaired),-1,0); } end();
    begin('F'); stock(codes);codes[0]=255;codes[CRYO_BIND_OTHERS+1]=255;fixture(codes,1);
    MEM32(0x006DC7E8u)=values_at+(CRYO_BIND_OTHERS+1)*4;sample();
    check(MEM32(0x006DC7E8u)==0,"wait pointer cleared");check(get("controls.lastused")==0,"wait row cleared");
    check(get("controls.forward")>0 && get("controls.forward")<150,"forward repaired");
    for(int p=0;p<2;++p)exercise(p,32,0x11,-1,0);end();
    begin('G');stock(codes);codes[0]=121;fixture(codes,1);
    submit_test(0,32,1); /* Consume the old pre-sample state, just as a preceding frame could. */
    snapshot(0x11,-1,0,"before first sample");sample();snapshot(0xC8,-1,0,"first sample remaps held stick");
    submit_test(0,32,1);snapshot(0xC8,-1,0,"remapped hold");submit_test(0,32,0);snapshot(-1,-1,0,"remapped release");
    exercise(0,32,0xC8,-1,0);
    fixture(codes,1); submit_test(0,32,1); sample();
    snapshot(0xC8,-1,0,"first sample before any previous poll");
    submit_test(0,32,1);snapshot(0xC8,-1,0,"unpolled remapped hold");
    submit_test(0,32,0);snapshot(-1,-1,0,"unpolled remapped release");end();
    begin('H');stock(codes);codes[CRYO_ACT_FIRE]=57;fixture(codes,1);sample();
    cryo_mode=3;touch_cursor_context=3;
    for(int cancel=0;cancel<2;++cancel) {
        neutral();submit_test(0,0,1);
        snapshot(-1,-1,0,"menu first deferred poll"); snapshot(-1,-1,0,"menu second deferred poll");
        snapshot(-1,0,0,"menu press");submit_test(0,0,1);snapshot(-1,0,0,"menu hold");
        if(cancel)void_input_touch_reset();else submit_test(0,0,0);
        snapshot(-1,-1,0,"menu release/cancel");snapshot(-1,-1,0,"menu stable");
    }end();
    /* Extra regression: a disconnect must retire the previous LT choice. */
    begin('I'); stock(codes);codes[CRYO_ACT_USE]=18;codes[CRYO_ACT_ZOOM]=146;
    fixture(codes,0);sample();sample();
    submit_test(1,1,1);snapshot(-1,1,0,"aim before disconnect");
    pad_set(0,0,0,0,0,0,0,0);snapshot(-1,-1,0,"disconnected neutral");
    value("weaponshowuse",0);value("use.show",1);sample();
    submit_test(1,1,1);snapshot(0x12,-1,0,"new LT press after reconnect on locked object");
    submit_test(1,1,0);snapshot(-1,-1,0,"reconnected release");end();
    neutral(); VirtualFree((void *)(uintptr_t)VOID_GUEST_BASE,0,MEM_RELEASE);
    printf("Total failures: %d\n",failures);return failures?1:0;
}

/* Neighbors retained by PE/COFF linking, outside this fixture's input paths. */
int cryo_ls_enabled;
void cryo_ls_input(int a,int b,int c,int d) { (void)a;(void)b;(void)c;(void)d; }
void cryo_ls_observe(int a,int b,int c,int d) { (void)a;(void)b;(void)c;(void)d; }
void cryo_ls_present(int a,int b,int c,int d) { (void)a;(void)b;(void)c;(void)d; }
int void_cryo_aspect_fix_enabled(void) { return 0; }
void void_cryo_input_dimensions(int *w,int *h) { *w=1280;*h=720; }
int cryo_canvas_init(cryo_canvas_transform *t,float w,float h,float cw,float ch)
{ (void)t;(void)w;(void)h;(void)cw;(void)ch; abort(); }
int cryo_canvas_screen_to_canvas(const cryo_canvas_transform *t,float x,float y,float *ox,float *oy)
{ (void)t;(void)x;(void)y;(void)ox;(void)oy; abort(); }


