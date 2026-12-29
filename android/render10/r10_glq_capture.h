/* The capture of r10_glq_half.h, included by r10_glq.c after the generated calls (it names their functions). */
static int glq_capture_wants(glq_rp rp)
{
    static const glq_rp state[] = {
        glq_rp_texture,
        glq_rp_glActiveTexture, glq_rp_glBindBuffer, glq_rp_glBindBufferRange, glq_rp_glBindSampler, glq_rp_glBindTexture, glq_rp_glBindVertexArray, glq_rp_glBindVertexBuffer,
        glq_rp_glBlendColor, glq_rp_glBlendEquationSeparatei, glq_rp_glBlendFuncSeparatei, glq_rp_glColorMaski, glq_rp_glCullFace, glq_rp_glDepthFunc, glq_rp_glDepthMask,
        glq_rp_glDepthRangef, glq_rp_glDisable, glq_rp_glDisableVertexAttribArray, glq_rp_glDisablei, glq_rp_glDrawArrays, glq_rp_glDrawArraysInstanced,
        glq_rp_glDrawElementsInstancedBaseVertex, glq_rp_glEnable, glq_rp_glEnableVertexAttribArray, glq_rp_glEnablei, glq_rp_glFrontFace, glq_rp_glPolygonOffset, glq_rp_glScissor,
        glq_rp_glStencilFunc, glq_rp_glStencilFuncSeparate, glq_rp_glStencilMask, glq_rp_glStencilMaskSeparate, glq_rp_glStencilOp, glq_rp_glStencilOpSeparate,
        glq_rp_glUniform1i, glq_rp_glUniform2i, glq_rp_glUniform3f, glq_rp_glUniform4f, glq_rp_glUseProgram, glq_rp_glVertexAttribBinding, glq_rp_glVertexAttribFormat,
        glq_rp_glVertexAttribIFormat, glq_rp_glVertexBindingDivisor, glq_rp_glViewport };
    for (size_t i = 0; i < sizeof state / sizeof state[0]; ++i) if (state[i] == rp) return 1;
    return 0;
}

/* GL thread, for every inline command that has just run while a capture is on */
/* n is a multiple of 8. */
static void glq_capture_add(glq_rp rp, const void *arg, uint32_t n)
{
    if (!glq_capture_wants(rp)) return;
    const uint32_t need = 16 + n;
    if (glq_half.used + need > glq_half.size) {
        const uint32_t size = glq_half.size ? glq_half.size * 2 : 256 << 10;
        uint8_t *data = size <= HALF_CAPTURE ? realloc(glq_half.data, size) : NULL;
        if (!data) { glq_half.overflow = 1; return; }
        glq_half.data = data; glq_half.size = size;
    }
    uint8_t *at = glq_half.data + glq_half.used;
    memcpy(at, &rp, sizeof rp);
    memcpy(at + 8, &need, 4);
    memcpy(at + 16, arg, n);
    glq_half.used += need;
}

static void glq_capture_run(void *p)
{
    const int what = *(const int *)p;       /* 0 stop, 1 go on, 2 start new */
    if (what == 2) glq_half.used = 0, glq_half.overflow = 0;
    glq_half.capture = what != 0;
}
void glq_capture(int what) { glq_run_async(glq_capture_run, &what, (uint32_t)sizeof what); }

static void glq_capture_run_replay(void *p)
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, *(const GLuint *)p);
    if (glq_half.overflow) R10_LOG("GLQ: capture overflow, %u bytes", glq_half.used);
    for (uint32_t at = 0; at < glq_half.used;) {
        glq_rp rp; uint32_t need;
        memcpy(&rp, glq_half.data + at, sizeof rp);
        memcpy(&need, glq_half.data + at + 8, 4);
        rp(glq_half.data + at + 16);
        at += need;
    }
    glq_half.used = 0;
}
void glq_capture_replay(GLuint fbo) { glq_run_async(glq_capture_run_replay, &fbo, (uint32_t)sizeof fbo); }
