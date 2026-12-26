/* Debug GPU cost accounting. No additional GL calls with the flag absent. CRYO_GLES_GPUSTATS=1: rows by target and state, 2: by pixel shader
 * and depth function too (more, shorter queries), 40 rows; copies are rows with ps=c0 (GL mask 15), clears of a color target c1, of a depth buffer c2.
 * 3: as 2, and one frame of every report in order: ORDER d = draw, c = copy, C = clear, with the texture names of targets and sources. */
static int gs_on = -1, gs_timer;
static int gpustats_on(void) {
    if(gs_on < 0) { const char *e=getenv("CRYO_GLES_GPUSTATS"); gs_on=e && e[0]>='1' && e[0]<='3' && !e[1] ? e[0]-'0' : 0; }
    return gs_on;
}
#define GS_RING 4096
#define GS_KEYS 4096
typedef struct { uint64_t ps; unsigned w,h,fmt,depth,stencil,write,blend,mask,zfunc,draws; } gs_key;
typedef struct { gs_key key; uint64_t ns,draws,pixels,runs; } gs_bucket;
typedef struct { GLuint id; unsigned frame; int pending; gs_key key; } gs_query;
static gs_bucket gs_buckets[GS_KEYS];
static unsigned gs_nkeys,gs_frame,gs_frames,gs_next,gs_active,gs_running;
static uint64_t gs_draws,gs_quads,gs_stencil,gs_dropped,gs_disjoint,gs_bad;
static gs_query gs_queries[GS_RING];
static gs_key gs_current;
static GLuint gs_fbo;
static int gs_open;
static void gs_add(gs_key key,uint64_t ns,int counts) {
    unsigned i; for(i=0;i<gs_nkeys;i++) if(!memcmp(&gs_buckets[i].key,&key,sizeof key)) break;
    if(i==gs_nkeys) { if(i==GS_KEYS) { ++gs_dropped; return; } gs_buckets[i].key=key; ++gs_nkeys; }
    gs_buckets[i].ns+=ns;
    if(counts) { gs_buckets[i].draws+=key.draws; gs_buckets[i].pixels+=(uint64_t)key.w*key.h*key.draws; ++gs_buckets[i].runs; }
}
static void gs_end(void) {
    if(!gpustats_on() || !gs_open) return;
    if(gs_running) { glEndQuery(GL_TIME_ELAPSED_EXT); gs_queries[gs_active].pending=1; gs_queries[gs_active].frame=gs_frame; gs_queries[gs_active].key=gs_current; gs_running=0; }
    gs_add(gs_current,0,1); gs_open=0;
}
static void gs_start(gs_key k,GLuint fbo) {
    gs_key old=gs_current; old.draws=0;
    if(gs_open && (gs_fbo!=fbo || memcmp(&old,&k,sizeof k))) gs_end();
    if(!gs_open) {
        gs_current=k;gs_fbo=fbo;gs_open=1;
        if(gs_timer) {
            unsigned slot=gs_next++%GS_RING;
            if(!gs_queries[slot].pending) {
                if(!gs_queries[slot].id) glGenQueries(1,&gs_queries[slot].id);
                gs_active=slot;glBeginQuery(GL_TIME_ELAPSED_EXT,gs_queries[slot].id);gs_running=1;
            } else ++gs_dropped;
        }
    }
}
static GLuint view_texture(const r10_view *v);      /* r10_gles.c */
static int gs_order(void) { return gpustats_on()==3 && gs_frames==150; }
/* A copy or a clear as a row of its own; gs_end() after the call. */
static void gs_other(uint64_t what,unsigned w,unsigned h,unsigned to,unsigned from) {
    if(!gpustats_on()) return;
    if(gs_order()) R10_LOG("ORDER %s before %llu: %u -> %u %ux%u",what==0xC0 ? "c":"C",(unsigned long long)gs_draws,from,to,w,h);
    gs_key k={0};k.w=w;k.h=h;k.mask=15;k.ps=what<<56;
    gs_end();gs_start(k,0);++gs_current.draws;
}
static void gs_draw(r10_state *st,const r10_draw *dr,GLuint fbo,r10_view *dsv,unsigned internal) {
    if(!gpustats_on()) return;
    gs_key k={0};
    /* GLES raster bounds are the intersection of the actual FBO attachments. */
    for(unsigned i=0;i<=st->rtv_count;i++) {
        r10_view *v=i==st->rtv_count ? dsv:st->rtv[i];if(!v)continue;
        unsigned w=v->res->desc.width>>v->first_mip,h=v->res->desc.height>>v->first_mip;
        if(!w)w=1;if(!h)h=1;if(!k.w||w<k.w)k.w=w;if(!k.h||h<k.h)k.h=h;
    }
    k.fmt=internal;
    k.depth=dsv ? (dsv->fmt->stencil ? 2:1):0;
    k.stencil=k.depth==2 && st->depth && st->depth->d.depth.stencil_enable;
    k.write=k.stencil && st->depth->d.depth.stencil_write_mask;
    k.blend=st->blend ? st->blend->d.blend.enable[0]:0;
    k.mask=st->blend ? st->blend->d.blend.mask[0]:15;
    if(gpustats_on()>=2) {
        k.ps=st->ps.shader ? st->ps.shader->hash:0;
        k.zfunc=!dsv ? 0 : !st->depth ? 12 : st->depth->d.depth.depth_enable ? st->depth->d.depth.depth_func+(st->depth->d.depth.depth_write_mask ? 10:0) : 0;
    }
    if(gs_order()) {
        char at[96]="";unsigned n=0;
        for(unsigned i=0;i<4;i++) { const r10_view *v=st->ps.srv[i]; if(v && v->res && (v->res->desc.bind & (D3D10_BIND_RENDER_TARGET|D3D10_BIND_DEPTH_STENCIL)) && n<sizeof at-16) n+=(unsigned)snprintf(at+n,sizeof at-n," t%u=%u",i,view_texture(v)); }
        R10_LOG("ORDER d %llu ps %08x n %u rt %u ds %u %ux%u blend %u:%u/%u mask %x z %u s %u%s",(unsigned long long)gs_draws,(unsigned)(k.ps>>32),dr->count,st->rtv_count?view_texture(st->rtv[0]):0,view_texture(dsv),k.w,k.h,k.blend,
                st->blend?st->blend->d.blend.src:0,st->blend?st->blend->d.blend.dst:0,k.mask,k.zfunc,k.stencil,at);
    }
    gs_start(k,fbo);
    ++gs_current.draws;++gs_draws;
    if(dr->count<=6) ++gs_quads;
    if(!k.mask) ++gs_stencil;
}
/* Cumulative upload traffic, grouped by source family and actual storage format. */
typedef struct { unsigned src,internal,n,decoded; uint64_t bytes,decoded_bytes; } gs_tex;
static gs_tex gs_texs[128];static unsigned gs_nt;
typedef struct {unsigned w,h,mips,src;uint64_t bytes;} gs_big;
static gs_big gs_biggest[10];
static unsigned gs_src(const r10_resource *r) { return r->fmt->kind==R10_FMT_BC ? r->fmt->bc:0; }
static gs_tex *gs_texture(r10_resource *r,unsigned internal) {
    unsigned src=gs_src(r),i;for(i=0;i<gs_nt;i++)if(gs_texs[i].src==src && gs_texs[i].internal==internal)break;
    if(i==gs_nt){if(i==128)return &gs_texs[127];gs_texs[i].src=src;gs_texs[i].internal=internal;++gs_nt;}return &gs_texs[i];
}
static const char *gs_fmt(unsigned f) {static const char *names[]={"other","BC1","BC2","BC3","BC4","BC5"};return f<=5?names[f]:"other";}
static void gs_textures(void) {
    for(unsigned i=0;i<gs_nt;i++){gs_tex *t=&gs_texs[i];R10_LOG("GPUSTATS tex: fmt=%s GL=%04x n=%u MB=%.3f decoded=%u decoded_MB=%.3f",gs_fmt(t->src),t->internal,t->n,t->bytes/1048576.0,t->decoded,t->decoded_bytes/1048576.0);}
    for(unsigned i=0;i<10;i++){gs_big *b=&gs_biggest[i];if(b->bytes)R10_LOG("GPUSTATS largest: rank=%u %ux%u mips=%u fmt=%s MB=%.3f",i+1,b->w,b->h,b->mips,gs_fmt(b->src),b->bytes/1048576.0);}
}
static void gs_present(void) {
    if(!gpustats_on())return;
    gs_end();++gs_frame;++gs_frames;
    if(gs_timer) {
        GLint disjoint=0;glGetIntegerv(GL_GPU_DISJOINT_EXT,&disjoint);
        if(disjoint){++gs_disjoint;for(unsigned i=0;i<GS_RING;i++)gs_queries[i].pending=0;}
        for(unsigned i=0;i<GS_RING;i++)if(gs_queries[i].pending && gs_frame-gs_queries[i].frame>=4) {
            GLuint ready=0;glGetQueryObjectuiv(gs_queries[i].id,GL_QUERY_RESULT_AVAILABLE,&ready);
            if(ready){GLuint64 ns=0;gl_query_u64(gs_queries[i].id,GL_QUERY_RESULT,&ns);if(ns>1000000000u)++gs_bad;else if(!disjoint)gs_add(gs_queries[i].key,ns,0);   /* Adreno 618 returns garbage for some queries */gs_queries[i].pending=0;}
            else if(disjoint)gs_queries[i].pending=0;
        }
    }
    if(gs_frame==1) gs_textures();
    if(gs_frames<300)return;
    uint64_t total=0,pixels=0;for(unsigned i=0;i<gs_nkeys;i++){total+=gs_buckets[i].ns;pixels+=gs_buckets[i].pixels;}
    R10_LOG("GPUSTATS pass: total GPU_ms/frame=%.4f timing=%d frames=%u draws/frame=%.2f quad_like/frame=%.2f stencil_only/frame=%.2f dropped=%llu disjoint=%llu Mpix/frame=%.3f",total/1e6/gs_frames,gs_timer,gs_frames,(double)gs_draws/gs_frames,(double)gs_quads/gs_frames,(double)gs_stencil/gs_frames,(unsigned long long)gs_dropped,(unsigned long long)gs_disjoint,pixels/1e6/gs_frames);
    unsigned order[GS_KEYS];for(unsigned i=0;i<gs_nkeys;i++)order[i]=i;
    for(unsigned i=0;i<(gpustats_on()>=2 ? 40u:15u) && i<gs_nkeys;i++) {
        unsigned best=i;for(unsigned j=i+1;j<gs_nkeys;j++)if(gs_timer?gs_buckets[order[j]].ns>gs_buckets[order[best]].ns:gs_buckets[order[j]].pixels>gs_buckets[order[best]].pixels)best=j;
        unsigned tmp=order[i];order[i]=order[best];order[best]=tmp;
        gs_bucket *b=&gs_buckets[order[i]];gs_key *k=&b->key;
        R10_LOG("GPUSTATS pass: rank=%u RT=%ux%u GL=%04x DS=%u stencil=%u write=%u blend=%u mask=%u run_draws=%u draws/frame=%.3f GPU_ms/frame=%.4f pct=%.2f Mpix/frame=%.3f ps=%016llx z=%u",i+1,k->w,k->h,k->fmt,k->depth,k->stencil,k->write,k->blend,k->mask,k->draws,(double)b->draws/gs_frames,b->ns/1e6/gs_frames,total?100.0*b->ns/total:0,b->pixels/1e6/gs_frames,(unsigned long long)k->ps,k->zfunc);
    }
    R10_LOG("GPUSTATS bad timer values: %llu",(unsigned long long)gs_bad);gs_bad=0;
    gs_textures();for(unsigned i=0;i<gs_nkeys;i++){gs_buckets[i].ns=gs_buckets[i].draws=gs_buckets[i].pixels=gs_buckets[i].runs=0;}gs_frames=0;gs_draws=gs_quads=gs_stencil=gs_dropped=gs_disjoint=0;
}
