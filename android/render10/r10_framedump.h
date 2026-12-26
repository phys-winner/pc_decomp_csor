/* Optional one-frame diagnostic, shared by backend-local wrappers. No GPU work when disabled.
 * File: repeated LE uint32 JSON-length, RGBA-length, JSON UTF-8, RGBA8 pixels.
 * Native texture row order is used by both APIs (D3D row zero); scale is fixed at 1. */
#include <sys/stat.h>
extern int access(const char *, int);      /* unistd.h has a link() of its own */
static float *fd_read(r10_device *d, r10_view *v, uint32_t *w, uint32_t *h, unsigned *error);
static int fd_enabled = -1, fd_input = -1, fd_done;
static uint64_t fd_first = UINT64_MAX, fd_target = UINT64_MAX;
static unsigned fd_ordinal, fd_lastdraw = UINT32_MAX;
static FILE *fd_file;
static char fd_dir[1200];
static int fd_active(r10_device *d)
{
    if (fd_enabled < 0) {
        const char *e = getenv("CRYO_FRAMEDUMP");
        fd_enabled = e ? atoi(e) : 0;
        e = getenv("CRYO_FRAMEDUMP_INPUT"); fd_input = e ? atoi(e) : -1;
    }
    if (!fd_enabled || fd_done) return 0;
    if (fd_enabled == 99999) {   /* on demand: the file framedump.now in the data folder */
        static uint64_t looked;
        if (fd_target == UINT64_MAX && d->frame != looked && !(d->frame & 31)) {
            char path[1280]; looked = d->frame; snprintf(path, sizeof path, "%s/framedump.now", void_data_dir());
            if (!access(path, 0)) { fd_target = d->frame + 2; R10_LOG("FRAMEDUMP on demand target=%llu", (unsigned long long)fd_target); }
        }
    } else
    if (fd_first == UINT64_MAX && d->st.ps.shader && d->st.ps.shader->hash == UINT64_C(0x6cc377b4e54c8b37)) {
        fd_first = d->frame; fd_target = fd_first + (unsigned)fd_enabled;
        R10_LOG("FRAMEDUMP armed first=%llu target=%llu", (unsigned long long)fd_first, (unsigned long long)fd_target);
    }
    if (d->frame != fd_target) return 0;
    if (!fd_file) {
        snprintf(fd_dir,sizeof fd_dir,"%s/framedump_%s",void_data_dir(),FD_BACKEND);
        mkdir(fd_dir,0777); char path[1280]; snprintf(path,sizeof path,"%s/frame.bin",fd_dir);
        fd_file = fopen(path,"wb");
        if (!fd_file) { fd_done=1; R10_LOG("FRAMEDUMP open failed %s",path); return 0; }
        R10_LOG("FRAMEDUMP begin frame=%llu",(unsigned long long)d->frame);
    }
    return 1;
}
static void fd_emit(r10_device *d, const char *op, unsigned ordinal, int slot, r10_view *v)
{
    if (!v || !v->res || v->res->desc.dim == R10_DIM_BUFFER) return;
    uint32_t w=0,h=0; unsigned error=0;
    float *p=fd_read(d,v,&w,&h,&error);
    uint32_t sw=w>192?192:w, sh=w && sw ? (uint32_t)((uint64_t)h*sw/w):0;
    if(h && !sh) sh=1;
    uint32_t bytes=p?sw*sh*4:0; uint8_t *small=bytes?malloc(bytes):NULL;
    double sum[4]={0};
    if(small) for(uint32_t y=0;y<sh;++y) for(uint32_t x=0;x<sw;++x) {
        uint32_t sy=(uint64_t)(2*y+1)*h/(2*sh),sx=(uint64_t)(2*x+1)*w/(2*sw);
        for(unsigned c=0;c<4;++c) {
            float f=p[((size_t)sy*w+sx)*4+c]; if(!isfinite(f)) f=0;
            sum[c]+=f; small[((size_t)y*sw+x)*4+c]=(uint8_t)(fminf(1,fmaxf(0,f))*255+0.5f);
        }
    }
    if(bytes && !small) {bytes=0;error=0xfffffffeu;}
    r10_blend_desc *b=d->st.blend?&d->st.blend->d.blend:NULL;
    char j[2400]; double n=bytes?sw*sh:1;
    uint32_t nativew=v->res->desc.width>>v->first_mip,nativeh=v->res->desc.height>>v->first_mip;if(!nativew)nativew=1;if(!nativeh)nativeh=1;
    int len=snprintf(j,sizeof j,"{\"seq\":%u,\"ordinal\":%u,\"op\":\"%s\",\"slot\":%d,\"frame\":%llu,\"vs\":\"%016llx\",\"ps\":\"%016llx\",\"id\":%llu,\"w\":%u,\"h\":%u,\"sw\":%u,\"sh\":%u,\"format\":%u,\"resource_format\":%u,\"mip\":%u,\"layer\":%u,\"error\":%u,\"scale\":1,\"mean\":[%.9g,%.9g,%.9g,%.9g],\"blend\":[%u,%u,%u,%u,%u,%u,%u,%u],\"depth\":[%u,%u,%u,%u,%u]}",
        d->stats.draws,ordinal,op,slot,(unsigned long long)d->frame,
        (unsigned long long)(d->st.vs.shader?d->st.vs.shader->hash:0),(unsigned long long)(d->st.ps.shader?d->st.ps.shader->hash:0),
        (unsigned long long)v->res->obj.id,nativew,nativeh,sw,sh,v->format,v->res->desc.format,v->first_mip,v->first_layer,error,
        sum[0]/n,sum[1]/n,sum[2]/n,sum[3]/n,
        b?b->enable[slot>=0&&slot<8?slot:0]:0,b?b->src:2,b?b->dst:1,b?b->op:1,b?b->src_alpha:2,b?b->dst_alpha:1,b?b->op_alpha:1,b?b->mask[slot>=0&&slot<8?slot:0]:15,
        d->st.depth?d->st.depth->d.depth.depth_enable:1,d->st.depth?d->st.depth->d.depth.depth_write_mask:1,d->st.depth?d->st.depth->d.depth.depth_func:2,d->st.depth?d->st.depth->d.depth.stencil_enable:0,d->st.stencil_ref);
    uint32_t head[2]={(uint32_t)len,bytes};
    fwrite(head,4,2,fd_file);fwrite(j,1,len,fd_file);if(bytes)fwrite(small,1,bytes,fd_file);
    free(small);free(p);
}
static void fd_hex(FILE *f,const void *ptr,size_t bytes)
{
    const uint8_t *p=ptr;fputc('"',f);for(size_t i=0;i<bytes;++i)fprintf(f,"%02x",p[i]);fputc('"',f);
}
static void fd_inputs(r10_device *d, unsigned ordinal)
{
    char statepath[1400];snprintf(statepath,sizeof statepath,"%s/d%04u_state.json",fd_dir,d->stats.draws);
    FILE *state=fopen(statepath,"w");
    if(state){
        fprintf(state,"{\"stencil_ref\":%u,\"sample_mask\":%u,\"topology\":%u,\"blend\":",d->st.stencil_ref,d->st.sample_mask,d->st.topology);
        if(d->st.blend)fd_hex(state,&d->st.blend->d.blend,sizeof(r10_blend_desc));else fputs("null",state);
        fputs(",\"depth\":",state);if(d->st.depth)fd_hex(state,&d->st.depth->d.depth,sizeof(r10_depth_desc));else fputs("null",state);
        fputs(",\"raster\":",state);if(d->st.raster)fd_hex(state,&d->st.raster->d.raster,sizeof(r10_raster_desc));else fputs("null",state);
        fputs(",\"viewport\":",state);fd_hex(state,d->st.viewport,d->st.viewports*sizeof(r10_viewport));
        fputs(",\"srvs\":[",state);int comma=0;
        for(int stage=0;stage<2;++stage){r10_stage_state *s=stage?&d->st.vs:&d->st.ps;
            for(unsigned t=0;t<32;++t)if(s->shader&&(s->shader->used_srv&(1u<<t))&&s->srv[t]){
                r10_view *v=s->srv[t];fprintf(state,"%s{\"stage\":%d,\"slot\":%u,\"id\":%llu,\"format\":%u,\"mip\":%u,\"mips\":%u,\"layer\":%u,\"layers\":%u}",comma++?",":"",stage,t,(unsigned long long)v->res->obj.id,v->format,v->first_mip,v->mips,v->first_layer,v->layers);
            }
        }fputs("],\"samplers\":[",state);comma=0;
        for(int stage=0;stage<2;++stage){r10_stage_state *s=stage?&d->st.vs:&d->st.ps;
            for(unsigned t=0;t<R10_SAMPLER_SLOTS;++t)if(s->shader&&(s->shader->used_sampler&(1u<<t))&&s->sampler[t]){
                fprintf(state,"%s{\"stage\":%d,\"slot\":%u,\"desc\":",comma++?",":"",stage,t);fd_hex(state,&s->sampler[t]->d.sampler,sizeof(r10_sampler_desc));fputc('}',state);
            }
        }fputs("],\"blend_factor\":",state);fd_hex(state,d->st.blend_factor,16);
        fputs(",\"scissor\":",state);fd_hex(state,d->st.scissor,d->st.scissors*sizeof(r10_rect));
        fprintf(state,",\"dsv_id\":%llu,\"dsv_format\":%u,\"actual\":",(unsigned long long)(d->st.dsv?d->st.dsv->res->obj.id:0),d->st.dsv?d->st.dsv->format:0);
        fd_actual(state);fputc('}',state);fclose(state);
    }
    for(int stage=0;stage<2;++stage) {
        r10_stage_state *s=stage?&d->st.vs:&d->st.ps;
        if(!s->shader)continue;
        for(unsigned c=0;c<R10_CB_SLOTS;++c) if(s->cb[c]) {
            const uint8_t *data=fd_cb(s->cb[c]);
            if(data) {
                char path[1400];snprintf(path,sizeof path,"%s/d%04u_%s_cb%u.bin",fd_dir,d->stats.draws,stage?"vs":"ps",c);
                FILE *f=fopen(path,"wb");if(f){fwrite(data,1,s->cb[c]->desc.width,f);fclose(f);}
            }
        }
        for(unsigned t=0;t<32;++t) if((s->shader->used_srv&(1u<<t))&&s->srv[t]) {
            /* Capture all inputs when INPUT=0, or one draw when INPUT=N.
             * Without INPUT, dynamic render-target inputs are captured; immutable textures are deferred. */
            if(fd_input==0 || fd_input==(int)d->stats.draws || (fd_input<0 && (s->srv[t]->res->desc.bind&D3D10_BIND_RENDER_TARGET)))
                fd_emit(d,stage?"vs_srv":"ps_srv",ordinal,(int)t,s->srv[t]);
        }
    }
}
static void fd_after(r10_device *d,const char *op,r10_view *affected)
{
    if(!fd_active(d))return;
    if(fd_lastdraw!=d->stats.draws){fd_lastdraw=d->stats.draws;fd_ordinal=0;}
    unsigned ordinal=fd_ordinal++;
    for(unsigned i=0;i<d->st.rtv_count&&i<4;++i) fd_emit(d,op,ordinal,i,d->st.rtv[i]);
    if(affected)fd_emit(d,"affected",ordinal,8,affected);
    if(d->st.dsv)fd_emit(d,"depth",ordinal,9,d->st.dsv);
    if(!strcmp(op,"draw"))fd_inputs(d,ordinal);
    fflush(fd_file);
}
static void fd_draw(r10_device *d,const r10_draw *dr)
{
    FD_CALL(draw)(d,dr);
    if(fd_active(d)){char path[1400];snprintf(path,sizeof path,"%s/d%04u_draw.bin",fd_dir,d->stats.draws);FILE *f=fopen(path,"wb");if(f){fwrite(dr,1,sizeof *dr,f);fclose(f);}}
    fd_after(d,"draw",NULL);
}
static void fd_clear_rtv(r10_device *d,r10_view *v,const float c[4]){FD_CALL(clear_rtv)(d,v,c);fd_after(d,"clear_rtv",v);}
static void fd_clear_dsv(r10_device *d,r10_view *v,uint32_t flags,float depth,uint8_t stencil){FD_CALL(clear_dsv)(d,v,flags,depth,stencil);if(fd_active(d))R10_LOG("FRAMEDUMP clear_dsv draw=%u flags=%u depth=%g stencil=%u",d->stats.draws,flags,depth,stencil);fd_after(d,"clear_dsv",NULL);}
static void fd_copy(r10_device *d,r10_resource *dst,uint32_t ds,uint32_t x,uint32_t y,uint32_t z,r10_resource *src,uint32_t ss,const uint32_t *box)
{
    FD_CALL(copy)(d,dst,ds,x,y,z,src,ss,box);
    if(!fd_active(d))return;
    r10_view v={0};v.res=dst;v.format=dst->desc.format;v.fmt=dst->fmt;v.first_mip=dst->desc.mips?ds%dst->desc.mips:0;v.first_layer=dst->desc.mips?ds/dst->desc.mips:0;
    fd_after(d,"copy",dst->desc.dim!=R10_DIM_BUFFER?&v:NULL);
}
static void fd_resolve(r10_device *d,r10_resource *dst,uint32_t ds,r10_resource *src,uint32_t ss)
{
    FD_CALL(resolve)(d,dst,ds,src,ss);r10_view v={0};v.res=dst;v.format=dst->desc.format;v.fmt=dst->fmt;v.first_mip=dst->desc.mips?ds%dst->desc.mips:0;v.first_layer=dst->desc.mips?ds/dst->desc.mips:0;fd_after(d,"resolve",&v);
}
static void fd_generate_mips(r10_device *d,r10_view *v){FD_CALL(generate_mips)(d,v);fd_after(d,"mips",v);}
static uint32_t fd_present(r10_device *d,r10_resource *bb,uint32_t interval)
{
    if(fd_file && d->frame==fd_target){fclose(fd_file);fd_file=NULL;fd_done=1;R10_LOG("FRAMEDUMP complete frame=%llu",(unsigned long long)d->frame);}
    return FD_CALL(present)(d,bb,interval);
}
