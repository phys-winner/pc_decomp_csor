/* Producer-side GLES pass lifetime experiment. No GL queries; queued invalidates
 * copy their arguments and execute before the following framebuffer bind.
 * Prediction is deliberately opt-in: a matching prefix cannot prove the future
 * of a dynamically changing frame. Only explicit in-frame full clears establish death;
 * cross-frame candidates are excluded after the S1 HUD-glow regression. Packed depth/stencil are inseparable. */
#define TS_PASSES 2048
#define TS_ATTS 10
enum { TS_PENDING, TS_CLEAR, TS_SAMPLE, TS_RENDER, TS_COPY, TS_READ, TS_UNUSED };
typedef struct {
    uintptr_t resource;
    GLuint texture;
    uint32_t mip, layer, w, h, format, bytes, samples;
    GLenum point;
} ts_key;
typedef struct {
    ts_key key;
    unsigned clear, next, wrap_clear, dead;
    int link;
} ts_attachment;
typedef struct {
    GLuint fbo;
    unsigned n, draws;
    ts_attachment a[TS_ATTS];
} ts_pass;
static ts_pass ts_frames[2][TS_PASSES];
static unsigned ts_slot, ts_count, ts_previous, ts_epoch = 1;
static int ts_active = -1, ts_bad, ts_overflow;
static uint64_t ts_frames_seen, ts_inv_calls, ts_inv_att, ts_mismatches;
static int ts_enabled(void)
{
    static int flags = -1;
    if (flags < 0) {
        const char *a = getenv("CRYO_GLES_TILESAVE"), *b = getenv("CRYO_GLES_PASSLOG");
        flags = (a && !strcmp(a,"1") ? 1 : 0) | (b && !strcmp(b,"1") ? 2 : 0);
    }
    return flags;
}
static gl_res *ts_storage(r10_resource *r)
{
    if (!r || r->desc.dim == R10_DIM_BUFFER ||
        !(r->desc.bind & (D3D10_BIND_RENDER_TARGET | D3D10_BIND_DEPTH_STENCIL))) return NULL;
    gl_res *g = r->be;
    if (g && g->ts_epoch != ts_epoch) {
        g->ts_epoch = ts_epoch;
        memset(g->ts_head,0,sizeof g->ts_head);
        memset(g->ts_first,0,sizeof g->ts_first);
        memset(g->ts_first_key,0,sizeof g->ts_first_key);
    }
    return g;
}
static ts_attachment *ts_index(int index)
{
    --index;
    return &ts_frames[ts_slot][index / TS_ATTS].a[index % TS_ATTS];
}
static void ts_mismatch(void)
{
    if (!ts_bad) ++ts_mismatches;
    ts_bad = 1;
}
static int ts_signature(const ts_pass *a, const ts_pass *b)
{
    if (a->fbo != b->fbo || a->n != b->n) return 0;
    for (unsigned j=0;j<a->n;++j) {
        const ts_key *x=&a->a[j].key,*y=&b->a[j].key;
        if(x->resource!=y->resource || x->texture!=y->texture || x->mip!=y->mip || x->layer!=y->layer ||
           x->w!=y->w || x->h!=y->h || x->format!=y->format || x->bytes!=y->bytes ||
           x->samples!=y->samples || x->point!=y->point || a->a[j].clear!=b->a[j].clear) return 0;
    }
    return 1;
}
static void ts_end(r10_resource *protect1, r10_resource *protect2)
{
    if (!ts_enabled() || ts_active < 0) return;
    unsigned index = (unsigned)ts_active;
    ts_pass *p = &ts_frames[ts_slot][index], *old = &ts_frames[ts_slot^1][index];
    if (ts_previous && (index >= ts_previous || !ts_signature(p,old) || p->draws != old->draws)) ts_mismatch();
    if ((ts_enabled() & 1) && ts_previous && !ts_bad && !ts_overflow) {
        GLenum points[TS_ATTS]; unsigned n=0;
        for (unsigned j=0;j<p->n;++j) {
            ts_attachment *a=&p->a[j];
            if (!old->a[j].dead || a->key.resource==(uintptr_t)protect1 || a->key.resource==(uintptr_t)protect2) continue;
            /* A current-frame observation can already veto the prediction. */
            if (a->next && a->next != TS_CLEAR) continue;
            if (a->key.point == GL_DEPTH_ATTACHMENT || a->key.point == GL_STENCIL_ATTACHMENT) {
                int safe=1;
                for(unsigned k=0;k<p->n;++k) if(k!=j && p->a[k].key.resource==a->key.resource &&
                    (!old->a[k].dead || (p->a[k].next && p->a[k].next!=TS_CLEAR))) safe=0;
                if(!safe) continue;
            }
            points[n++]=a->key.point;
        }
        if(n) { glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER,(GLsizei)n,points);++ts_inv_calls;ts_inv_att+=n; }
    }
    ts_active=-1;
}
/* Resource-wide reads are conservative across every mip/layer. Clears only kill
 * the exact single-layer subresource. A copy destination is treated as a read
 * because a partial copy must preserve its other pixels. */
static void ts_event(r10_resource *r, unsigned mask, unsigned kind, r10_view *clear_view)
{
    if(!ts_enabled()) return;
    gl_res *g=ts_storage(r); if(!g) return;
    uint64_t key=clear_view ? ((uint64_t)clear_view->first_mip<<32)|clear_view->first_layer : 0;
    for(unsigned aspect=0;aspect<3;++aspect) {
        if(!(mask & (1u<<aspect))) continue;
        if(!g->ts_first[aspect]) { g->ts_first[aspect]=kind;g->ts_first_key[aspect]=key; }
        int *link=&g->ts_head[aspect];
        while(*link) {
            ts_attachment *a=ts_index(*link);
            if(clear_view && (clear_view->layers!=1 || a->key.mip!=clear_view->first_mip || a->key.layer!=clear_view->first_layer)) {
                link=&a->link;continue;
            }
            a->next=kind; *link=a->link;
        }
    }
}
static int ts_contains(r10_resource *r)
{
    if(ts_active<0) return 0;
    ts_pass *p=&ts_frames[ts_slot][ts_active];
    for(unsigned j=0;j<p->n;++j) if(p->a[j].key.resource==(uintptr_t)r) return 1;
    return 0;
}
static void ts_read(r10_resource *r, unsigned kind)
{
    if(!ts_enabled()) return;
    if(ts_contains(r)) ts_end(r,NULL);
    ts_event(r,7,kind,NULL);
}
static void ts_barrier(r10_resource *a, r10_resource *b, unsigned kind)
{
    if(!ts_enabled()) return;
    if (!ts_storage(a) && !ts_storage(b)) return;
    ts_end(a,b);ts_event(a,7,kind,NULL);ts_event(b,7,kind,NULL);
}
static void ts_before_bind(GLuint fbo)
{
    if(ts_enabled() && ts_active>=0 && ts_frames[ts_slot][ts_active].fbo!=fbo) ts_end(NULL,NULL);
}
static void ts_add(ts_pass *p,r10_view *v,GLenum point,unsigned aspect,unsigned clear)
{
    if(!v || !v->be || p->n>=TS_ATTS) return;
    gl_res *g=ts_storage(v->res);if(!g) return;
    ts_event(v->res,1u<<aspect,clear?TS_CLEAR:TS_RENDER,clear?v:NULL);
    unsigned j=p->n++;
    ts_attachment *a=&p->a[j];
    a->key=(ts_key){.resource=(uintptr_t)v->res,.texture=g->id,.mip=v->first_mip,.layer=v->first_layer,
        .w=v->res->desc.width>>v->first_mip,.h=v->res->desc.height>>v->first_mip,.format=v->format,
        .bytes=v->fmt->bytes,.samples=v->res->desc.samples,.point=point};
    if(!a->key.w)a->key.w=1;if(!a->key.h)a->key.h=1;
    a->clear=clear;
    a->wrap_clear=g->ts_first[aspect]==TS_CLEAR && g->ts_first_key[aspect]==(((uint64_t)v->first_mip<<32)|v->first_layer);
    a->link=g->ts_head[aspect];g->ts_head[aspect]=(int)((ts_count-1)*TS_ATTS+j+1);
}
static void ts_begin(GLuint fbo,r10_view **rtv,unsigned count,r10_view *dsv,unsigned clear)
{
    if(!ts_enabled()) return;
    if(ts_active>=0 && ts_frames[ts_slot][ts_active].fbo==fbo && !clear) return;
    ts_end(NULL,NULL);
    if(ts_count>=TS_PASSES) { ts_overflow=1;ts_mismatch();return; }
    ts_active=(int)ts_count++;
    ts_pass *p=&ts_frames[ts_slot][ts_active];memset(p,0,sizeof *p);p->fbo=fbo;
    for(unsigned j=0;j<count;++j) ts_add(p,rtv[j],GL_COLOR_ATTACHMENT0+j,0,!!(clear&1));
    if(dsv) {
        ts_add(p,dsv,GL_DEPTH_ATTACHMENT,1,!!(clear&2));
        if(dsv->fmt->stencil) ts_add(p,dsv,GL_STENCIL_ATTACHMENT,2,!!(clear&4));
    }
    if(ts_previous && ((unsigned)ts_active>=ts_previous || !ts_signature(p,&ts_frames[ts_slot^1][ts_active]))) ts_mismatch();
}
static void ts_sample_stage(r10_stage_state *stage)
{
    const r10_shader *s=stage->shader;
    if(!s || !s->lib) return;
    const r10_lib_combined *c=(const r10_lib_combined *)r10_lib_at(s->lib->combined);
    for(uint32_t i=0;i<s->lib->combined_count;++i) {
        r10_view *v=c[i].texture>=0?stage->srv[c[i].texture]:NULL;
        if(v) ts_read(v->res,TS_SAMPLE);
    }
}
static void ts_draw(r10_state *st,GLuint fbo,r10_view *dsv)
{
    if(!ts_enabled()) return;
    ts_sample_stage(&st->vs);ts_sample_stage(&st->ps);
    ts_begin(fbo,st->rtv,st->rtv_count,dsv,0);
    if(ts_active>=0) ++ts_frames[ts_slot][ts_active].draws;
}
static const char *ts_use_name(unsigned n)
{
    static const char *names[]={"pending","cleared","sampled-SRV","rendered-again","copied-resolved","readback","unused-until-next-frame"};
    return n<=TS_UNUSED?names[n]:"unknown";
}
static void ts_window(unsigned w,unsigned h)
{
    if(!ts_enabled() || ts_count>=TS_PASSES) return;
    ts_pass *p=&ts_frames[ts_slot][ts_count++];memset(p,0,sizeof *p);
    p->n=1;p->draws=1;
    p->a[0].key=(ts_key){.w=w,.h=h,.format=28,.bytes=4,.samples=1,.point=GL_COLOR};
    p->a[0].clear=1;p->a[0].next=TS_UNUSED;
}
static void ts_present(void)
{
    if(!ts_enabled()) return;
    ts_end(NULL,NULL);
    if(ts_previous && ts_count!=ts_previous) ts_mismatch();
    unsigned loads=0,dead_color=0,dead_ds=0;uint64_t load_bytes=0,store_bytes=0;
    int log=(ts_enabled()&2) && !(ts_frames_seen%600);
    for(unsigned i=0;i<ts_count;++i) {
        ts_pass *p=&ts_frames[ts_slot][i];unsigned clear=0;int load=0;
        for(unsigned j=0;j<p->n;++j) {
            ts_attachment *a=&p->a[j];if(!a->next)a->next=TS_UNUSED;
            a->dead=a->next==TS_CLEAR;
            /* Packed D24S8 is one allocation: discard only when both die. */
            if(a->key.point==GL_DEPTH_ATTACHMENT || a->key.point==GL_STENCIL_ATTACHMENT)
                for(unsigned k=0;k<p->n;++k) if(k!=j && p->a[k].key.resource==a->key.resource &&
                    p->a[k].next!=TS_CLEAR) a->dead=0;
            uint64_t bytes=(uint64_t)a->key.w*a->key.h*a->key.bytes*(a->key.samples?a->key.samples:1);
            /* Count packed depth/stencil storage once, on depth. */
            if(a->key.point==GL_STENCIL_ATTACHMENT)bytes=0;
            if(a->clear) clear|=1u<<j;else {load=1;load_bytes+=bytes;}
            if(a->dead) {store_bytes+=bytes;if(a->key.point>=GL_COLOR_ATTACHMENT0 && a->key.point<=GL_COLOR_ATTACHMENT7)++dead_color;else ++dead_ds;}
            if(log) R10_LOG("PASSLOG: frame=%llu pass=%u fbo=%u att=%04X res=%llx tex=%u mip=%u layer=%u size=%ux%u fmt=%u bpp=%u start=%s draws=%u next=%s dead=%u wrap_clear=%u",
                (unsigned long long)ts_frames_seen,i,p->fbo,a->key.point,(unsigned long long)a->key.resource,a->key.texture,
                a->key.mip,a->key.layer,a->key.w,a->key.h,a->key.format,a->key.bytes,a->clear?"full-clear":"load",p->draws,ts_use_name(a->next),a->dead,a->wrap_clear);
        }
        loads+=load;
        if(log) R10_LOG("PASSLOG: pass=%u fbo=%u attachments=%u clear_mask=%X start=%s draws=%u",i,p->fbo,p->n,clear,clear?(load?"partial-clear":"full-clear"):"load",p->draws);
    }
    if(log) R10_LOG("PASSLOG: frame=%llu passes=%u load_passes=%u dead_color=%u dead_depth_stencil=%u load_MB=%.3f avoidable_store_MB=%.3f overflow=%d",
        (unsigned long long)ts_frames_seen,ts_count,loads,dead_color,dead_ds,load_bytes/1048576.0,store_bytes/1048576.0,ts_overflow);
    ++ts_frames_seen;
    if((ts_enabled()&1) && !(ts_frames_seen%600)) R10_LOG("TILESAVE: frames=%llu inv_calls=%llu inv_att=%llu mismatches=%llu",
        (unsigned long long)ts_frames_seen,(unsigned long long)ts_inv_calls,(unsigned long long)ts_inv_att,(unsigned long long)ts_mismatches);
    ts_previous=ts_overflow?0:ts_count;ts_slot^=1;ts_count=0;ts_active=-1;ts_bad=ts_overflow=0;++ts_epoch;
}
