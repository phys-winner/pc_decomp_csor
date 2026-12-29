/* Real input.c, fake guest script memory, DirectInput snapshots and buffered events.
 * Include the implementation to exercise its private sampler and pad entry. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef GPTR
#include "../android/host/input.c"

static uint64_t test_now = UINT64_C(1000000000);
static float sensitivity = 100.f;
static int assist_enabled;
float cryo_port_option(enum cryo_port_option option)
{
    if (option == CRYO_OPTION_AIM_ASSIST) return (float)assist_enabled;
    if (option != CRYO_OPTION_GAMEPAD_SPEED) abort();
    return sensitivity;
}
void void_log(const char *fmt, ...) { (void)fmt; }
uint64_t void_monotonic_ns(void) { return test_now; }
uint32_t void_tick_ms(void) { return (uint32_t)(test_now / 1000000); }
void void_post_message(uint32_t h, uint32_t m, uint32_t w, uint32_t l)
{ (void)h; (void)m; (void)w; (void)l; }
uint32_t void_window_main(void) { return 0; }
int void_machine_is_owned(void) { return 1; }
int void_vm_readable(uint32_t a, uint32_t n)
{ return (a >= 0x087C1998u && (uint64_t)a+n <= 0x087E599Cu) ||
         (a >= 0x006D69E0u && (uint64_t)a+n <= 0x006DE258u) ||
         (a >= 0x08782C24u && (uint64_t)a+n <= 0x08782C30u) ||
         (a >= 0x08000000u && (uint64_t)a+n <= 0x08010000u); }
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
        /* Quick load is a timed gesture tested separately. The pad has no direct weapon-1 button. */
        if(pad && (sources[i]==9 || sources[i]==13)) continue;
        exercise(pad,sources[i],keys[i],i==4?0:i==5?1:-1,i==14?120:i==15?-120:0);
    }
}
static void check_look(int fps, int stick, float setting, int want_x, int want_y)
{
    uint8_t buttons[8];
    int32_t dx, dy, dz;
    int total_x = 0, total_y = 0;
    neutral();
    sensitivity = setting;
    pad_set(1,0,0,0,0,0,stick,stick);
    void_input_mouse_snapshot(&dx,&dy,&dz,buttons);
    check(!dx && !dy,"no jump on connect");
    uint64_t start = test_now;
    for (int i = 1; i <= fps; ++i) {
        test_now = start + i * UINT64_C(1000000000) / fps;
        void_input_mouse_snapshot(&dx,&dy,&dz,buttons);
        total_x += dx;
        total_y += dy;
    }
    printf("  %3d Hz, stick %d, sensitivity %.2f: %d / %d counts\n",fps,stick,setting,total_x,total_y);
    check(total_x == want_x && total_y == want_y,"one second of right-stick look");
    sensitivity = 100.f;
}

static void check_load(int code, int mouse)
{
    uint8_t keys[256], buttons[8];
    int32_t dx,dy,dz;
    neutral();
    value("controls.qload",(float)code); sample();
    pad_set(1,2,0,0,0,0,0,0);
    test_now += UINT64_C(999000000);
    snapshot(0xD0,-1,0,"down alone before long press");
    test_now += UINT64_C(1000000);
    void_input_keyboard_snapshot(keys);
    void_input_mouse_snapshot(&dx,&dy,&dz,buttons);
    if (mouse) check(buttons[code - CRYO_KEY_LMB] && !keys[0x43],"quick load on remapped mouse button");
    else check(keys[cryo_key_dik(code)] && !keys[0x3F],"quick load without quick save");
    test_now += UINT64_C(2000000000);
    snapshot(0xD0,-1,0,"long press loads only once");
    neutral();
}

static void check_fine_look(float setting)
{
    uint8_t buttons[8];
    int32_t dx,dy,dz;
    int first_x=0, first_y=0;
    neutral();
    sensitivity=setting;
    pad_set(1,0,0,0,0,0,6553,6553);
    snapshot(-1,-1,0,"fine aim starts without a jump");
    for (int i=1;i<=40 && (!first_x || !first_y);++i) {
        test_now += UINT64_C(10000000);
        void_input_mouse_snapshot(&dx,&dy,&dz,buttons);
        if (dx && !first_x) first_x=i*10;
        if (dy && !first_y) first_y=i*10;
        check(dx>=0 && dx<=1 && dy>=-1 && dy<=0,"fine aim is never batched into a jump");
    }
    printf("  20%% stick, sensitivity %.0f: first X/Y at %d/%d ms\n",setting,first_x,first_y);
    check(first_x==(setting==100.f?40:140) && first_y==(setting==100.f?90:360),
          "first mouse count independent of saved joystick dead zone");
    sensitivity=100.f;
}

static void check_diagonal_look(float x, float y, float pitch, int slow)
{
    int32_t dx[2],dy[2],dz;
    uint8_t buttons[8];
    for (int i=0;i<2;++i) {
        neutral();
        assist_enabled=i;
        /* After dead zone (0.6,0.15), after the response curve (0.456,0.0735). */
        pad_set(1,0,0,0,0,0,22019,-9928);
        snapshot(-1,-1,0,"diagonal look on connect");
        aim_target=(cryo_aim_target_t){.x=x,.y=y,.stamp=test_now,.pitch_per_yaw=pitch};
        test_now+=UINT64_C(125000000); /* 5 unassisted Y counts, 4 when approaching */
        void_input_mouse_snapshot(&dx[i],&dy[i],&dz,buttons);
    }
    check(dx[0]>0 && dy[0]>0,"diagonal input seen");
    check(slow ? dx[1]<dx[0] && dy[1]<dy[0] : dx[1]==dx[0] && dy[1]==dy[0],
        slow ? "retain gentle braking at centre and on approach" : "diagonal turn away is unrestricted");
    assist_enabled=0;
}

static void check_takeover(int pad, int button)
{
    neutral();
    void_input_touch_weapons();
    void_input_touch(0,0,0,0,2);
    snapshot(-1,1,0,"aim kept by touch");
    check(!(void_input_touch_weapons() & (UINT64_C(1)<<32)),"touch is not a physical press");
    if (pad) pad_set(1,button,button ? 0 : 200,0,0,0,0,0);
    else void_input_physical_mouse(PHYS_SRC_RELATIVE,2,2,0,0,0,0,0,0);
    snapshot(button == 1 ? 0xC8 : -1,1,0,"physical aim or Use");
    check(!!(void_input_touch_weapons() & (UINT64_C(1)<<32)),"physical aim requests release of touch latch");
    void_input_touch(0,0,0,0,0);
    snapshot(button == 1 ? 0xC8 : -1,1,0,"physical hold takes over touch without a gap");
    if (pad) pad_set(1,0,0,0,0,0,0,0);
    else void_input_physical_mouse(PHYS_SRC_RELATIVE,1,0,0,0,0,0,0,0);
    snapshot(-1,-1,0,"release ends physical aim");
}

/* Compare actual output with the same motion and the option off. The stick is
 * polled in whole counts, swipes also have a buffered sub-count path. */
enum target_case { OPTION_OFF, FRESH, EXPIRED, RESET, ABSENT };
static int aim_motion(int pad, int vertical, int amount, enum target_case state)
{
    uint8_t buttons[8];
    int32_t dx,dy,dz;
    neutral();
    assist_enabled = state != OPTION_OFF;
    if (pad) {
        pad_set(1,0,0,0,0,0,vertical ? 0 : amount,vertical ? -amount : 0);
        snapshot(-1,-1,0,"no stick jump when connecting");
        test_now += UINT64_C(75000000);
    }
    aim_target = (cryo_aim_target_t){.x=vertical ? 0 : .15f, .y=vertical ? .15f : 0, .pitch_per_yaw=2.2f,
        .stamp=state == ABSENT ? 0 : test_now - (state == EXPIRED ? UINT64_C(201000000) : 0)};
    if (state == RESET) void_input_touch_reset();
    /* A reset also reissues the release ledger for previously held buttons. */
    void_input_mouse_events(NULL,RING,0);
    if (!pad) void_input_touch(0,0,vertical ? 0 : amount,vertical ? amount : 0,0);
    void_input_mouse_snapshot(&dx,&dy,&dz,buttons);
    check(!dz && !(vertical ? dx : dy),"no motion on the other axis");
    if (pad) return vertical ? dy : dx;
    void_input_event events[4];
    int n = void_input_mouse_events(events,4,0);
    if (!n) return 0;
    check(n == 1 && events[0].ofs == (vertical ? 4u : 0u),"only the swiped axis is buffered");
    return (int32_t)events[0].data;
}

static void check_assist(int pad)
{
    int slow = pad ? 14745 : 5, fast = pad ? 32767 : 120; /* right stick at 45% */
    for (int y=0;y<2;++y) {
        int raw = aim_motion(pad,y,slow,OPTION_OFF);
        int assisted = aim_motion(pad,y,slow,FRESH);
        printf("  %s %c toward target: %d -> %d\n",pad?"stick":"swipe",y?'Y':'X',raw,assisted);
        check(assisted > 0 && assisted < raw,"assist slows fine motion toward a nearby target");
        check(aim_motion(pad,y,0,FRESH) == 0,"no automatic aim at rest");
        check(aim_motion(pad,y,-slow,FRESH) == -raw,"turning away is unrestricted");
        int flick = aim_motion(pad,y,fast,OPTION_OFF);
        check(flick > raw && aim_motion(pad,y,fast,FRESH) == flick,"fast turn is unrestricted");
    }
    int raw = aim_motion(pad,0,slow,OPTION_OFF);
    check(aim_motion(pad,0,slow,ABSENT) == raw,"no assist without a target");
    check(aim_motion(pad,0,slow,EXPIRED) == raw,"target older than 200 ms ignored");
    check(aim_motion(pad,0,slow,RESET) == raw,"reset discards a fresh target");
    if (!pad) {
        neutral();
        aim_target = (cryo_aim_target_t){.x=.1f,.stamp=test_now};
        for (int i=0;i<12;i++) {
            test_now += UINT64_C(1000000);
            void_input_touch(0,0,4,0,0);
        }
        int32_t before = touch_look_x;
        void_input_touch(0,0,4,0,0);
        check(touch_look_x-before==4*MOUSE_SUBCOUNTS,"rapid swipe split across many events");
        test_now += UINT64_C(70000000);
        before = touch_look_x;
        void_input_touch(0,0,4,0,0);
        check(touch_look_x-before<4*MOUSE_SUBCOUNTS,"fine aim after rapid swipe");
        void_input_mouse_events(NULL,RING,0);
        uint8_t buttons[8]; int32_t x,y,z;
        void_input_mouse_snapshot(&x,&y,&z,buttons);
    }
    const char *blocks[] = {"extcameramode","use.show","weapon_forced_down","pics_mode"};
    for (int i=0;i<4;++i) {
        value(blocks[i],1);sample();
        check(aim_motion(pad,0,slow,FRESH) == raw,blocks[i]);
        value(blocks[i],0);sample();
    }
    value("weaponshowuse",1);value("use.show",1);sample();
    value("weaponshowuse",0);value("use.show",0);sample();
    check(weapon_use_shown && !weapon_aim_state,"Use indicator lingers one sample");
    check(aim_motion(pad,0,slow,FRESH) == raw,"Use indicator blocks aim assist");
    value("zoom_power",2);sample();
    int zoom = aim_motion(pad,0,slow,FRESH);
    check(zoom > 0 && zoom < raw,"zoom itself does not block assist");
    value("zoom_power",1);sample();
    cryo_publish_mode_locked(3);
    int menu = aim_motion(pad,0,slow,OPTION_OFF);
    check(aim_motion(pad,0,slow,FRESH) == menu,"menu input is unaffected");
    cryo_publish_mode_locked(2);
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
    begin('J');stock(codes);fixture(codes,1);sample();
    void_bioshock_touch_options(0,0);
    void_input_set_mouse_deadband(12);
    for (int i=0;i<5;++i) {
        int fps[] = {10,30,60,90,120};
        check_look(fps[i],32767,100.f,1440,-560);
    }
    check_look(120,-32767,250.f,-3600,1400);
    check_look(60,32767,25.f,360,-140);
    check_look(120,5000,100.f,0,0);
    check_look(120,6553,100.f,15,-6);
    void_input_set_mouse_deadband(255);
    check_look(120,32767,100.f,1440,-560);
    check_fine_look(100.f);
    check_fine_look(25.f);
    void_input_set_mouse_deadband(12);
    cryo_mode=3; touch_cursor_context=3;
    check_look(40,32767,250.f,520,-400);
    void_bioshock_touch_options(1,1);
    end();
    begin('K');stock(codes);fixture(codes,1);sample();
    check_load(67,0); check_load(66,0); check_load(CRYO_KEY_MMB,1);
    pad_set(1,2,0,0,0,0,0,0);
    pad_set(1,2,0,255,0,0,0,0);
    pad_set(1,2,0,0,0,0,0,0);
    test_now+=UINT64_C(1500000000);
    snapshot(0xD0,-1,0,"a trigger cancels quick load until Down is released");
    neutral();
    pad_set(1,2,0,0,0,0,0,0);
    cryo_publish_mode_locked(3);
    test_now+=UINT64_C(1500000000);
    snapshot(0xD0,-1,0,"menu navigation cancels quick load");
    cryo_publish_mode_locked(2);
    snapshot(0xD0,-1,0,"leaving menu with Down held does not load");end();
    begin('L');stock(codes);fixture(codes,1);sample();
    check_takeover(0,0); check_takeover(1,0); check_takeover(1,0x80); check_takeover(1,1);end();
    begin('M');stock(codes);fixture(codes,1);
    add("playercurrentweapon",6);add("weaponusedammotype6",2);add("playercurrentammo2",10);
    add("playerchargerammo6",5);add("weaponusedammotype7",2);add("playerchargerammo7",1);
    MEM32(0x087E5998u)=count;
    pad_set(1,0,0,0,0,0,0,0);sample();
    value("playerchargerammo6",4);sample();
    check(!pad_current_rumble(),"no pad vibration for mouse fire");
    pad_set(1,0,0,255,0,0,0,0);snapshot(-1,0,0,"pad firing");sample();
    check(!pad_current_rumble(),"no vibration before a shot");
    snapshot(-1,0,0,"held RT");pad_set(1,0,0,0,0,0,0,0);
    value("playerchargerammo6",3);sample();
    check(!!pad_current_rumble(),"confirmed pad shot even after a short RT tap");
    test_now+=UINT64_C(80000000);check(!pad_current_rumble(),"kick ended");
    pad_set(1,0,0,255,0,0,0,0);snapshot(-1,0,0,"pad firing");
    value("playercurrentweapon",7);sample();
    check(!pad_current_rumble(),"weapon change is not a shot");
    snapshot(-1,0,0,"held RT");value("playerchargerammo7",0);sample();
    check(!!pad_current_rumble(),"last round");
    pad_set(0,0,0,0,0,0,0,0);pad_set(1,0,0,0,0,0,0,0);
    check(!pad_current_rumble(),"new controller has no pending rumble");end();
    begin('N');stock(codes);fixture(codes,1);sample();
    cryo_publish_mode_locked(3);
    pad_set(1,0,0,0,32767,32767,0,0);
    snapshot(-1,-1,0,"menu cursor starts still");
    test_now+=UINT64_C(25000000);
    uint8_t menu_buttons[8];int32_t dx,dy,dz;
    void_input_mouse_snapshot(&dx,&dy,&dz,menu_buttons);
    check(dx==13 && dy==-13 && dz==0,"left stick moves menu cursor");
    pad_set(1,0x1000,0,0,0,0,0,0);snapshot(-1,0,0,"A clicks in the menu");
    cryo_publish_mode_locked(2);snapshot(-1,-1,0,"A held from menu does not jump");
    pad_set(1,0,0,0,0,0,0,0);snapshot(-1,-1,0,"A released in play");
    cryo_publish_mode_locked(3);snapshot(-1,-1,0,"menu reopens");
    pad_set(1,0x2000,0,0,0,0,0,0);snapshot(1,-1,0,"B backs out of the menu");
    cryo_publish_mode_locked(2);snapshot(-1,-1,0,"B held from menu does not crouch");end();
    begin('O');stock(codes);fixture(codes,1);sample();check_assist(0);end();
    begin('P');void_bioshock_touch_options(0,0);check_assist(1);void_bioshock_touch_options(1,1);end();
    begin('Q');neutral();void_input_mouse_events(NULL,RING,0);
    assist_enabled=1;
    aim_target=(cryo_aim_target_t){.x=.15f,.stamp=test_now};
    check(void_input_physical_mouse(PHYS_SRC_RELATIVE,2,0,0,0,5,0,0,0),"physical mouse accepted");
    void_input_mouse_snapshot(&dx,&dy,&dz,menu_buttons);
    check(dx==5 && !dy && !dz,"physical mouse snapshot is unchanged");
    void_input_event motion[2];
    check(void_input_mouse_events(motion,2,0)==1 && !motion[0].ofs && motion[0].data==5*MOUSE_SUBCOUNTS,
        "physical mouse buffered motion is unchanged");
    assist_enabled=0;end();
    begin('R');neutral();void_input_mouse_events(NULL,RING,0);
    assist_enabled=1;
    aim_target=(cryo_aim_target_t){.x=.15f,.stamp=test_now};
    check(touch_submit(0,0,5,0,0,touch_cursor_context,1),"gyro sample accepted");
    void_input_mouse_snapshot(&dx,&dy,&dz,menu_buttons);
    check(dx==5 && !dy && !dz,"gyro snapshot bypasses assist");
    check(void_input_mouse_events(motion,2,0)==1 && !motion[0].ofs && motion[0].data==5*MOUSE_SUBCOUNTS,
        "gyro buffered motion bypasses assist");
    void_input_touch(0,0,5,0,0);
    check(void_input_mouse_events(motion,2,0)==1 && motion[0].data>0 && motion[0].data<5*MOUSE_SUBCOUNTS,
        "same motion by finger still has assist");
    void_input_mouse_snapshot(&dx,&dy,&dz,menu_buttons);
    void_bioshock_touch_options(0,0);
    check(!touch_submit(0,0,5,0,0,touch_cursor_context,1),"gyro rejected with touch controls disabled");
    snapshot(-1,-1,0,"no hidden gyro motion");
    void_bioshock_touch_options(1,1);assist_enabled=0;end();
    begin('S'); stock(codes); fixture(codes,1);
    add("menu_active",0); add("show_mouse",0); add("health",100); add("movie_mode",0);
    add("c.mousereverse",0);
    MEMF(0x6d6a6cu)=1.76f; MEMF(0x6d6a68u)=.8f;
    MEM32(0x087E5998u)=count;
    assist_enabled=1;
    const uint32_t actor=0x08000000, body=0x08008000;
    MEM32(0x08782C24u)=actor; MEM32(0x08782C2Cu)=1;
    MEM32(0x006DE22Cu)=body; MEM32(0x006DE234u)=1;
    MEM32(body+100)=0; MEM32(actor+0x164)=171;
    MEM32(actor+0xc6c)=1; MEMF(actor+16)=75;
    const float axes[]={1,0,0, 0,1,0, 0,0,1};
    memcpy((void *)ADDR(0x6d6a74u),axes,sizeof axes);
    float bounds[]={-8,-98,-510, 28,72,-490};
    memcpy((void *)ADDR(actor+0xed4),bounds,sizeof bounds);
    void_cryo_loadstat_present();
    check(aim_target.stamp && aim_target.x>0 && aim_target.y==0 && !aim_target.melee,
          "visible live enemy at range, right of centre");
    check(fabsf(aim_target.pitch_per_yaw-2.2f)<.001f,"angular mouse ratio from projections");
    value("c.mousereverse",1); void_cryo_loadstat_present();
    check(fabsf(aim_target.pitch_per_yaw+2.2f)<.001f,"inverted pitch follows guest setting");
    value("c.mousereverse",0);
    MEM32(0x006DE234u)=0; void_cryo_loadstat_present();
    check(!aim_target.stamp,"no actor in view");
    MEM32(0x006DE234u)=1; MEM32(body+100)=0xffffffffu; void_cryo_loadstat_present();
    check(!aim_target.stamp,"static body is not an actor");
    MEM32(body+100)=0;
    for(unsigned state=0;state<=4;++state) {
        MEM32(actor+0xc6c)=state; void_cryo_loadstat_present();
        check(!!aim_target.stamp == (state==1),"exclude clone, freeze and dead states");
    }
    MEM32(actor+0xc6c)=1; MEMF(actor+16)=0; void_cryo_loadstat_present();
    check(!aim_target.stamp,"ignore zero health");
    MEMF(actor+16)=25; MEM32(actor+0x164)=183; void_cryo_loadstat_present();
    check(!aim_target.stamp,"ignore detached body parts");
    MEM32(actor+0x164)=171; MEMF(actor+0xed4+8)=110; MEMF(actor+0xed4+20)=130;
    void_cryo_loadstat_present(); check(!aim_target.stamp,"ignore actor behind camera");
    MEMF(actor+0xed4+8)=-130; MEMF(actor+0xed4+20)=-110;
    MEMF(actor+0xed4)=6; MEMF(actor+0xed4+12)=46;
    void_cryo_loadstat_present(); check(aim_target.stamp && aim_target.melee,"wider cone in melee");
    value("zoom_power",3); void_cryo_loadstat_present(); check(!aim_target.stamp,"narrow cone on zoom");
    value("zoom_power",1); value("movie_mode",1); void_cryo_loadstat_present();
    check(!aim_target.stamp,"no cinematic camera changes");
    value("movie_mode",0); value("health",0); void_cryo_loadstat_present();
    check(!aim_target.stamp,"no assist after death");
    value("health",100); value("map_loaded",0); void_cryo_loadstat_present();
    check(!aim_target.stamp,"no stale actor on map unload");
    assist_enabled=0;end();
    begin('T'); stock(codes); fixture(codes,1); sample();
    check_diagonal_look(-.04f,.20f,2.2f,0);
    check_diagonal_look(-.02f,.20f,2.2f,1);
    check_diagonal_look(-.02f,.20f,-2.2f,0);
    check_diagonal_look(0.f,0.f,2.2f,1);
    end();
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


