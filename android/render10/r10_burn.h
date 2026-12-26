/* Synthetic GPU work for a controlled GLES load test. The arithmetic is not linear on purpose: a chain of v*a+b with constants may be folded into one step by the compiler. */
#ifndef R10_BURN_H
#define R10_BURN_H
static struct {
    int asked, kind, draws, max, amount, off, logged;
    float target, phase;
    unsigned samples, report_frames;
    uint64_t last, sum_ns, report_ns;
    EGLContext context;
    GLuint fbo, tex[2], program, noise, vao;
    int source;
    GLint phase_loc, noise_loc;
} burn;

static const char burn_vs[] = "#version 320 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0,1);}";
static const char burn_arith[] = "#version 320 es\nprecision highp float;uniform highp float phase;layout(location=0) out vec4 o;void main(){highp vec4 v=vec4(gl_FragCoord.xy*0.001,phase,0.37);for(int i=0;i<128;i++)v=fract(v.yzwx*v.wxyz*1.37+v*vec4(0.997,1.003,0.991,1.007)+vec4(0.31,0.27,0.43,0.19));o=abs(v)*0.0001+vec4(gl_FragCoord.xy*0.0000001,phase*0.00001,0.00001);}";
static const char burn_noise[] = "#version 320 es\nprecision highp float;precision highp int;layout(location=0) out vec4 o;void main(){uvec2 p=uvec2(gl_FragCoord.xy);uint n=p.x*0x9e3779b9u^p.y*0x85ebca6bu;n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;n^=n>>16;o=vec4(float(n&255u),float((n>>8)&255u),float((n>>16)&255u),float((n>>24)&255u))/255.0;}";
static const char burn_memory[] = "#version 320 es\nprecision highp float;uniform highp sampler2D src;uniform highp float phase;layout(location=0) out vec4 o;void main(){vec4 v=texelFetch(src,ivec2(gl_FragCoord.xy),0);o=fract(v.gbar+vec4(phase,phase*0.7,phase*0.3,phase*0.9));}";

typedef struct { int amount; float phase; } burn_call;
static void burn_fail(const char *why)
{
    if (!__atomic_exchange_n(&burn.off, 1, __ATOMIC_RELAXED)) R10_LOG("GLES: BURN disabled: %s", why);
}
static GLuint burn_shader(GLenum stage, const char *src, const char *name)
{
    GLuint s = glCreateShader(stage); if (!s) { burn_fail("shader allocation failed"); return 0; }
    glShaderSource(s, 1, &src, NULL); glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[768] = {0}; glGetShaderInfoLog(s, sizeof log, NULL, log); if (!__atomic_exchange_n(&burn.off, 1, __ATOMIC_RELAXED)) R10_LOG("GLES: BURN disabled: %s shader: %.600s", name, log); glDeleteShader(s); return 0; }
    return s;
}
static GLuint burn_program(const char *fs_text, const char *name)
{
    GLuint v = burn_shader(GL_VERTEX_SHADER, burn_vs, "vertex"), f = v ? burn_shader(GL_FRAGMENT_SHADER, fs_text, name) : 0;
    if (!v || !f) { if (v) glDeleteShader(v); if (f) glDeleteShader(f); return 0; }
    GLuint p = glCreateProgram(); glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[768] = {0}; glGetProgramInfoLog(p, sizeof log, NULL, log); if (!__atomic_exchange_n(&burn.off, 1, __ATOMIC_RELAXED)) R10_LOG("GLES: BURN disabled: %s program: %.600s", name, log); glDeleteProgram(p); return 0; }
    return p;
}
static void burn_objects(void)
{
    if (burn.program) glDeleteProgram(burn.program);
    if (burn.noise) glDeleteProgram(burn.noise);
    if (burn.fbo) glDeleteFramebuffers(1, &burn.fbo);
    glDeleteTextures(2, burn.tex);
    burn.fbo = burn.tex[0] = burn.tex[1] = burn.program = burn.noise = 0;
}
static int burn_make(void)
{
    const GLsizei w = burn.kind == 1 ? 512 : 2424, h = burn.kind == 1 ? 512 : 1080;
    burn.program = burn_program(burn.kind == 1 ? burn_arith : burn_memory, "workload");
    if (burn.kind == 2 && !burn.off) burn.noise = burn_program(burn_noise, "noise");
    if (!burn.program || (burn.kind == 2 && !burn.noise)) return 0;
    glGenTextures(burn.kind == 1 ? 1 : 2, burn.tex); glGenFramebuffers(1, &burn.fbo);
    if (!burn.tex[0] || !burn.fbo || (burn.kind == 2 && !burn.tex[1])) { burn_fail("object allocation failed"); return 0; }
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, burn.fbo);
    for (int i = 0; i < (burn.kind == 1 ? 1 : 2); ++i) {
        glBindTexture(GL_TEXTURE_2D, burn.tex[i]); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, burn.tex[i], 0);
        if (glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { burn_fail("framebuffer incomplete"); return 0; }
        if (burn.kind == 2) { glUseProgram(burn.noise); glViewport(0, 0, w, h); glDrawArrays(GL_TRIANGLES, 0, 3); }
    }
    burn.phase_loc = glGetUniformLocation(burn.program, "phase");
    burn.noise_loc = glGetUniformLocation(burn.program, "src");
    return 1;
}

/* All GL state touched here is saved/restored on the context-owning queue thread. */
static void burn_run_gl(void *data)
{
    burn_call call; memcpy(&call, data, sizeof call);
    if (burn.context != egl_context) { burn.context = egl_context; burn.fbo = burn.tex[0] = burn.tex[1] = burn.program = burn.noise = 0; burn.phase_loc = burn.noise_loc = -1; burn.source = 0; }
    const int amount = call.amount; const float phase = call.phase;
    GLint draw, read, prog, arr, active, tex, sampler, vp[4], sc[4], src_rgb, dst_rgb, src_a, dst_a, eq_rgb, eq_a;
    GLfloat clear[4]; GLboolean mask[4], en[6];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog); glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &arr); glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(GL_SCISSOR_BOX, sc); glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    glActiveTexture(GL_TEXTURE0); glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex); glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
    glGetIntegeri_v(GL_BLEND_SRC_RGB, 0, &src_rgb); glGetIntegeri_v(GL_BLEND_DST_RGB, 0, &dst_rgb);
    glGetIntegeri_v(GL_BLEND_SRC_ALPHA, 0, &src_a); glGetIntegeri_v(GL_BLEND_DST_ALPHA, 0, &dst_a);
    glGetIntegeri_v(GL_BLEND_EQUATION_RGB, 0, &eq_rgb); glGetIntegeri_v(GL_BLEND_EQUATION_ALPHA, 0, &eq_a);
    glGetBooleani_v(GL_COLOR_WRITEMASK, 0, mask);
    const GLenum caps_gl[6] = { GL_SCISSOR_TEST, GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE, GL_RASTERIZER_DISCARD };
    GLboolean clip = caps.clip_distance ? glIsEnabled(GL_CLIP_DISTANCE0_EXT) : 0;
    for (int i = 0; i < 6; ++i) en[i] = i == 1 ? glIsEnabledi(GL_BLEND, 0) : glIsEnabled(caps_gl[i]);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE); glDisable(GL_RASTERIZER_DISCARD); glDisablei(GL_BLEND, 0);
    if (clip) glDisable(GL_CLIP_DISTANCE0_EXT);
    glColorMaski(0, 1, 1, 1, 1); glBindVertexArray(vao); glViewport(0, 0, burn.kind == 1 ? 512 : 2424, burn.kind == 1 ? 512 : 1080);
    glActiveTexture(GL_TEXTURE0); glBindSampler(0, 0);
    if (!burn.fbo && !burn_make()) goto restore;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, burn.fbo);
    if (burn.kind == 1) {
        glDisablei(GL_BLEND, 0); glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT);
        glEnablei(GL_BLEND, 0); glBlendFuncSeparatei(0, GL_ONE, GL_ONE, GL_ONE, GL_ONE); glBlendEquationSeparatei(0, GL_FUNC_ADD, GL_FUNC_ADD);
        glUseProgram(burn.program); glUniform1f(burn.phase_loc, phase);
        for (int i = 0; i < amount; ++i) glDrawArrays(GL_TRIANGLES, 0, 3);
    } else {
        glDisablei(GL_BLEND, 0); glUseProgram(burn.program);
        glUniform1i(burn.noise_loc, 0); glUniform1f(burn.phase_loc, phase);
        int src = burn.source;
        for (int i = 0; i < amount; ++i) {
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, burn.tex[1-src], 0);
            glBindTexture(GL_TEXTURE_2D, burn.tex[src]);
            glDrawArrays(GL_TRIANGLES, 0, 3); src = 1 - src;
        }
        burn.source = src;
    }
restore:
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw); glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    glClearColor(clear[0], clear[1], clear[2], clear[3]); glUseProgram((GLuint)prog); glBindVertexArray((GLuint)arr); glViewport(vp[0], vp[1], vp[2], vp[3]); glScissor(sc[0], sc[1], sc[2], sc[3]);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, (GLuint)tex); glBindSampler(0, (GLuint)sampler); glActiveTexture((GLenum)active);
    glColorMaski(0, mask[0], mask[1], mask[2], mask[3]);
    glBlendFuncSeparatei(0, src_rgb, dst_rgb, src_a, dst_a); glBlendEquationSeparatei(0, eq_rgb, eq_a);
    for (int i = 0; i < 6; ++i) { if (i == 1) { if (en[i]) glEnablei(GL_BLEND, 0); else glDisablei(GL_BLEND, 0); } else if (en[i]) glEnable(caps_gl[i]); else glDisable(caps_gl[i]); }
    if (clip) glEnable(GL_CLIP_DISTANCE0_EXT);
    bound_fbo = 0xFFFFFFFFu; applied.valid = 0; gles_shadow_reset();
}
static void burn_frame(r10_device *d)
{
    if (burn.asked == 2) return;
    if (!burn.asked) {
        burn.asked = 1;
        const char *e = getenv("CRYO_GLES_BURN"); int kind = 0, draws = 100, max = 0; float target = 0;
        if (!e || !*e || sscanf(e, "%d:%f:%d:%d", &kind, &target, &draws, &max) < 2 || kind < 1 || kind > 2 || target <= 0) { burn.asked = 2; return; }
        burn.kind = kind; burn.target = target; burn.draws = draws > 0 ? draws : 100;
        burn.max = max > 0 ? max : kind == 1 ? 400 : 60; burn.amount = 1;
        R10_LOG("GLES: BURN kind %d target %.2f ms draws %d max %d", kind, target, burn.draws, burn.max);
    }
    if (__atomic_load_n(&burn.off, __ATOMIC_RELAXED) || !burn.kind) return;
    uint64_t now = r10_now_ns();
    if (d->stats.draws >= (uint32_t)burn.draws) {
        if (burn.last && now > burn.last) { burn.sum_ns += now - burn.last; ++burn.samples; ++burn.report_frames; burn.report_ns += now - burn.last; }
        if (++burn.logged % 8 == 0 && burn.samples) {
            double avg = (double)burn.sum_ns / burn.samples / 1e6;
            if (avg < burn.target * .97f) { int step = burn.amount / 8; burn.amount += step > 1 ? step : 1; }
            else if (avg > burn.target * 1.03f) { int step = burn.amount / 8; burn.amount -= step > 1 ? step : 1; if (burn.amount < 1) burn.amount = 1; }
            if (burn.amount > burn.max) burn.amount = burn.max;
            burn.sum_ns = burn.samples = 0;
        }
        burn_call call = { burn.amount, burn.phase += 0.013f };
        glq_run_async(burn_run_gl, &call, sizeof call);
        if (burn.report_frames >= 300) { R10_LOG("GLES: BURN kind %d amount %d avg_ms %.2f frames %u", burn.kind, burn.amount, (double)burn.report_ns / burn.report_frames / 1e6, burn.report_frames); burn.report_frames = 0; burn.report_ns = 0; }
    }
    burn.last = now;
}
#endif
