"""Emit android/render10/r10_glq_gen.h (simple GL/EGL wrappers).

Special cases (fences, queries, swap, pixel copies, deletes) live in r10_glq.c.
Run from the repo root: python tools/gen_glq.py
"""
from pathlib import Path

# (return or "void", name, [(type, arg), ...], "Q" queue | "S" sync | "F" queue+submit)
FUNCS = [
    ("void", "glActiveTexture", [("GLenum", "texture")], "Q"),
    ("void", "glAttachShader", [("GLuint", "program"), ("GLuint", "shader")], "Q"),
    ("void", "glBindBuffer", [("GLenum", "target"), ("GLuint", "buffer")], "Q"),
    ("void", "glBindBufferRange", [("GLenum", "target"), ("GLuint", "index"), ("GLuint", "buffer"), ("GLintptr", "offset"), ("GLsizeiptr", "size")], "Q"),
    ("void", "glBindFramebuffer", [("GLenum", "target"), ("GLuint", "framebuffer")], "Q"),
    ("void", "glBindSampler", [("GLuint", "unit"), ("GLuint", "sampler")], "Q"),
    ("void", "glBindTexture", [("GLenum", "target"), ("GLuint", "texture")], "Q"),
    ("void", "glBindVertexArray", [("GLuint", "array")], "Q"),
    ("void", "glBindVertexBuffer", [("GLuint", "bindingindex"), ("GLuint", "buffer"), ("GLintptr", "offset"), ("GLsizei", "stride")], "Q"),
    ("void", "glBlendColor", [("GLfloat", "red"), ("GLfloat", "green"), ("GLfloat", "blue"), ("GLfloat", "alpha")], "Q"),
    ("void", "glBlendEquationSeparatei", [("GLuint", "buf"), ("GLenum", "modeRGB"), ("GLenum", "modeAlpha")], "Q"),
    ("void", "glBlendFuncSeparatei", [("GLuint", "buf"), ("GLenum", "srcRGB"), ("GLenum", "dstRGB"), ("GLenum", "srcAlpha"), ("GLenum", "dstAlpha")], "Q"),
    ("void", "glBlitFramebuffer", [("GLint", "srcX0"), ("GLint", "srcY0"), ("GLint", "srcX1"), ("GLint", "srcY1"), ("GLint", "dstX0"), ("GLint", "dstY0"), ("GLint", "dstX1"), ("GLint", "dstY1"), ("GLbitfield", "mask"), ("GLenum", "filter")], "Q"),
    ("void", "glClear", [("GLbitfield", "mask")], "Q"),
    ("void", "glClearBufferfi", [("GLenum", "buffer"), ("GLint", "drawbuffer"), ("GLfloat", "depth"), ("GLint", "stencil")], "Q"),
    ("void", "glClearColor", [("GLfloat", "red"), ("GLfloat", "green"), ("GLfloat", "blue"), ("GLfloat", "alpha")], "Q"),
    ("void", "glClearStencil", [("GLint", "s")], "Q"),
    ("void", "glColorMaski", [("GLuint", "index"), ("GLboolean", "r"), ("GLboolean", "g"), ("GLboolean", "b"), ("GLboolean", "a")], "Q"),
    ("void", "glCompileShader", [("GLuint", "shader")], "Q"),
    ("void", "glCopyBufferSubData", [("GLenum", "readTarget"), ("GLenum", "writeTarget"), ("GLintptr", "readOffset"), ("GLintptr", "writeOffset"), ("GLsizeiptr", "size")], "Q"),
    ("void", "glCopyImageSubData", [("GLuint", "srcName"), ("GLenum", "srcTarget"), ("GLint", "srcLevel"), ("GLint", "srcX"), ("GLint", "srcY"), ("GLint", "srcZ"), ("GLuint", "dstName"), ("GLenum", "dstTarget"), ("GLint", "dstLevel"), ("GLint", "dstX"), ("GLint", "dstY"), ("GLint", "dstZ"), ("GLsizei", "srcWidth"), ("GLsizei", "srcHeight"), ("GLsizei", "srcDepth")], "Q"),
    ("void", "glCullFace", [("GLenum", "mode")], "Q"),
    ("void", "glDeleteProgram", [("GLuint", "program")], "Q"),
    ("void", "glDeleteShader", [("GLuint", "shader")], "Q"),
    ("void", "glDepthFunc", [("GLenum", "func")], "Q"),
    ("void", "glDepthMask", [("GLboolean", "flag")], "Q"),
    ("void", "glDepthRangef", [("GLfloat", "n"), ("GLfloat", "f")], "Q"),
    ("void", "glDisable", [("GLenum", "cap")], "Q"),
    ("void", "glDisableVertexAttribArray", [("GLuint", "index")], "Q"),
    ("void", "glDisablei", [("GLenum", "target"), ("GLuint", "index")], "Q"),
    ("void", "glDrawArrays", [("GLenum", "mode"), ("GLint", "first"), ("GLsizei", "count")], "Q"),
    ("void", "glDrawArraysInstanced", [("GLenum", "mode"), ("GLint", "first"), ("GLsizei", "count"), ("GLsizei", "instancecount")], "Q"),
    # indices is an element-buffer offset, not client memory.
    ("void", "glDrawElementsInstancedBaseVertex", [("GLenum", "mode"), ("GLsizei", "count"), ("GLenum", "type"), ("const void *", "indices"), ("GLsizei", "instancecount"), ("GLint", "basevertex")], "Q"),
    ("void", "glEnable", [("GLenum", "cap")], "Q"),
    ("void", "glEnableVertexAttribArray", [("GLuint", "index")], "Q"),
    ("void", "glEnablei", [("GLenum", "target"), ("GLuint", "index")], "Q"),
    ("void", "glFinish", [], "F"),
    ("void", "glFlush", [], "F"),
    ("void", "glFramebufferTexture2D", [("GLenum", "target"), ("GLenum", "attachment"), ("GLenum", "textarget"), ("GLuint", "texture"), ("GLint", "level")], "Q"),
    ("void", "glFramebufferTextureLayer", [("GLenum", "target"), ("GLenum", "attachment"), ("GLuint", "texture"), ("GLint", "level"), ("GLint", "layer")], "Q"),
    ("void", "glFrontFace", [("GLenum", "mode")], "Q"),
    ("void", "glGenerateMipmap", [("GLenum", "target")], "Q"),
    ("void", "glLinkProgram", [("GLuint", "program")], "Q"),
    ("void", "glPolygonOffset", [("GLfloat", "factor"), ("GLfloat", "units")], "Q"),
    ("void", "glProgramBinary", [("GLuint", "program"), ("GLenum", "binaryFormat"), ("const void *", "binary"), ("GLsizei", "length")], "S"),
    ("void", "glProgramParameteri", [("GLuint", "program"), ("GLenum", "pname"), ("GLint", "value")], "S"),
    ("void", "glReadBuffer", [("GLenum", "src")], "Q"),
    ("void", "glSamplerParameterf", [("GLuint", "sampler"), ("GLenum", "pname"), ("GLfloat", "param")], "Q"),
    ("void", "glSamplerParameteri", [("GLuint", "sampler"), ("GLenum", "pname"), ("GLint", "param")], "Q"),
    ("void", "glScissor", [("GLint", "x"), ("GLint", "y"), ("GLsizei", "width"), ("GLsizei", "height")], "Q"),
    ("void", "glStencilFunc", [("GLenum", "func"), ("GLint", "ref"), ("GLuint", "mask")], "Q"),
    ("void", "glStencilFuncSeparate", [("GLenum", "face"), ("GLenum", "func"), ("GLint", "ref"), ("GLuint", "mask")], "Q"),
    ("void", "glStencilMask", [("GLuint", "mask")], "Q"),
    ("void", "glStencilMaskSeparate", [("GLenum", "face"), ("GLuint", "mask")], "Q"),
    ("void", "glStencilOp", [("GLenum", "fail"), ("GLenum", "zfail"), ("GLenum", "zpass")], "Q"),
    ("void", "glStencilOpSeparate", [("GLenum", "face"), ("GLenum", "sfail"), ("GLenum", "dpfail"), ("GLenum", "dppass")], "Q"),
    ("void", "glTexParameteri", [("GLenum", "target"), ("GLenum", "pname"), ("GLint", "param")], "Q"),
    ("void", "glTexStorage2D", [("GLenum", "target"), ("GLsizei", "levels"), ("GLenum", "internalformat"), ("GLsizei", "width"), ("GLsizei", "height")], "Q"),
    ("void", "glTexStorage3D", [("GLenum", "target"), ("GLsizei", "levels"), ("GLenum", "internalformat"), ("GLsizei", "width"), ("GLsizei", "height"), ("GLsizei", "depth")], "Q"),
    ("void", "glUniform1i", [("GLint", "location"), ("GLint", "v0")], "Q"),
    ("void", "glUniform2i", [("GLint", "location"), ("GLint", "v0"), ("GLint", "v1")], "Q"),
    ("void", "glUniform3f", [("GLint", "location"), ("GLfloat", "v0"), ("GLfloat", "v1"), ("GLfloat", "v2")], "Q"),
    ("void", "glUniform4f", [("GLint", "location"), ("GLfloat", "v0"), ("GLfloat", "v1"), ("GLfloat", "v2"), ("GLfloat", "v3")], "Q"),
    ("void", "glUseProgram", [("GLuint", "program")], "Q"),
    ("void", "glVertexAttribBinding", [("GLuint", "attribindex"), ("GLuint", "bindingindex")], "Q"),
    ("void", "glVertexAttribFormat", [("GLuint", "attribindex"), ("GLint", "size"), ("GLenum", "type"), ("GLboolean", "normalized"), ("GLuint", "relativeoffset")], "Q"),
    ("void", "glVertexAttribIFormat", [("GLuint", "attribindex"), ("GLint", "size"), ("GLenum", "type"), ("GLuint", "relativeoffset")], "Q"),
    ("void", "glVertexBindingDivisor", [("GLuint", "bindingindex"), ("GLuint", "divisor")], "Q"),
    ("void", "glViewport", [("GLint", "x"), ("GLint", "y"), ("GLsizei", "width"), ("GLsizei", "height")], "Q"),
    ("EGLBoolean", "eglChooseConfig", [("EGLDisplay", "dpy"), ("const EGLint *", "attrib_list"), ("EGLConfig *", "configs"), ("EGLint", "config_size"), ("EGLint *", "num_config")], "S"),
    ("EGLContext", "eglCreateContext", [("EGLDisplay", "dpy"), ("EGLConfig", "config"), ("EGLContext", "share_context"), ("const EGLint *", "attrib_list")], "S"),
    ("EGLSurface", "eglCreatePbufferSurface", [("EGLDisplay", "dpy"), ("EGLConfig", "config"), ("const EGLint *", "attrib_list")], "S"),
    ("EGLBoolean", "eglGetConfigAttrib", [("EGLDisplay", "dpy"), ("EGLConfig", "config"), ("EGLint", "attribute"), ("EGLint *", "value")], "S"),
    ("EGLContext", "eglGetCurrentContext", [], "S"),
    ("EGLSurface", "eglGetCurrentSurface", [("EGLint", "readdraw")], "S"),
    ("EGLDisplay", "eglGetDisplay", [("EGLNativeDisplayType", "display_id")], "S"),
    ("EGLint", "eglGetError", [], "S"),
    ("__eglMustCastToProperFunctionPointerType", "eglGetProcAddress", [("const char *", "procname")], "S"),
    ("EGLBoolean", "eglInitialize", [("EGLDisplay", "dpy"), ("EGLint *", "major"), ("EGLint *", "minor")], "S"),
    ("EGLBoolean", "eglMakeCurrent", [("EGLDisplay", "dpy"), ("EGLSurface", "draw"), ("EGLSurface", "read"), ("EGLContext", "ctx")], "S"),
    ("GLenum", "glCheckFramebufferStatus", [("GLenum", "target")], "S"),
    ("GLuint", "glCreateProgram", [], "S"),
    ("GLuint", "glCreateShader", [("GLenum", "type")], "S"),
    ("void", "glGetActiveUniformBlockiv", [("GLuint", "program"), ("GLuint", "uniformBlockIndex"), ("GLenum", "pname"), ("GLint *", "params")], "S"),
    ("void", "glGetBooleani_v", [("GLenum", "target"), ("GLuint", "index"), ("GLboolean *", "data")], "S"),
    ("void", "glGetBooleanv", [("GLenum", "pname"), ("GLboolean *", "data")], "S"),
    ("GLenum", "glGetError", [], "S"),
    ("void", "glGetFloatv", [("GLenum", "pname"), ("GLfloat *", "data")], "S"),
    ("void", "glGetFramebufferAttachmentParameteriv", [("GLenum", "target"), ("GLenum", "attachment"), ("GLenum", "pname"), ("GLint *", "params")], "S"),
    ("void", "glGetIntegeri_v", [("GLenum", "target"), ("GLuint", "index"), ("GLint *", "data")], "S"),
    ("void", "glGetIntegerv", [("GLenum", "pname"), ("GLint *", "data")], "S"),
    ("void", "glGetProgramBinary", [("GLuint", "program"), ("GLsizei", "bufSize"), ("GLsizei *", "length"), ("GLenum *", "binaryFormat"), ("void *", "binary")], "S"),
    ("void", "glGetProgramInfoLog", [("GLuint", "program"), ("GLsizei", "bufSize"), ("GLsizei *", "length"), ("GLchar *", "infoLog")], "S"),
    ("void", "glGetProgramiv", [("GLuint", "program"), ("GLenum", "pname"), ("GLint *", "params")], "S"),
    ("void", "glGetSamplerParameterfv", [("GLuint", "sampler"), ("GLenum", "pname"), ("GLfloat *", "params")], "S"),
    ("void", "glGetSamplerParameteriv", [("GLuint", "sampler"), ("GLenum", "pname"), ("GLint *", "params")], "S"),
    ("void", "glGetShaderInfoLog", [("GLuint", "shader"), ("GLsizei", "bufSize"), ("GLsizei *", "length"), ("GLchar *", "infoLog")], "S"),
    ("void", "glGetShaderiv", [("GLuint", "shader"), ("GLenum", "pname"), ("GLint *", "params")], "S"),
    ("const GLubyte *", "glGetString", [("GLenum", "name")], "S"),
    ("void", "glGetTexLevelParameteriv", [("GLenum", "target"), ("GLint", "level"), ("GLenum", "pname"), ("GLint *", "params")], "S"),
    ("void", "glGetTexParameteriv", [("GLenum", "target"), ("GLenum", "pname"), ("GLint *", "params")], "S"),
    ("GLint", "glGetUniformLocation", [("GLuint", "program"), ("const GLchar *", "name")], "S"),
    ("GLboolean", "glIsEnabled", [("GLenum", "cap")], "S"),
    ("GLboolean", "glIsEnabledi", [("GLenum", "target"), ("GLuint", "index")], "S"),
    ("void *", "glMapBufferRange", [("GLenum", "target"), ("GLintptr", "offset"), ("GLsizeiptr", "length"), ("GLbitfield", "access")], "S"),
    ("void", "glReadPixels", [("GLint", "x"), ("GLint", "y"), ("GLsizei", "width"), ("GLsizei", "height"), ("GLenum", "format"), ("GLenum", "type"), ("void *", "pixels")], "S"),
    ("GLboolean", "glUnmapBuffer", [("GLenum", "target")], "S"),
    ("void", "glGenBuffers", [("GLsizei", "n"), ("GLuint *", "buffers")], "S"),
    ("void", "glGenFramebuffers", [("GLsizei", "n"), ("GLuint *", "framebuffers")], "S"),
    ("void", "glGenQueries", [("GLsizei", "n"), ("GLuint *", "ids")], "S"),
    ("void", "glGenSamplers", [("GLsizei", "n"), ("GLuint *", "samplers")], "S"),
    ("void", "glGenTextures", [("GLsizei", "n"), ("GLuint *", "textures")], "S"),
    ("void", "glGenVertexArrays", [("GLsizei", "n"), ("GLuint *", "arrays")], "S"),
]


def proto(ret, name, args):
    arg_s = ", ".join(f"{t} {a}" for t, a in args) if args else "void"
    return f"{ret} glq_{name}({arg_s})"


def emit_body(ret, name, args, kind):
    call_args = ", ".join(a for _, a in args)
    real = f"{name}({call_args})"
    lines = []
    if kind == "S":
        lines.append(f"static void glq_rp_{name}(void *p) {{")
        if not args and ret != "void":
            lines.append(f"    *(({ret} *)p) = {name}();")
        elif ret == "void":
            field = "; ".join(f"{t} {a}" for t, a in args)
            lines.append(f"    struct {{ {field}; }} *u = p;")
            lines.append(f"    {name}({', '.join('u->' + a for _, a in args)});")
        else:
            field = "; ".join(f"{t} {a}" for t, a in args)
            lines.append(f"    struct {{ {field}; {ret} ret; }} *u = p;")
            lines.append(f"    u->ret = {name}({', '.join('u->' + a for _, a in args)});")
        lines.append("}")
        lines.append(f"{proto(ret, name, args)} {{")
        lines.append(f"    if (!glq_active || glq_on_gl_thread) return {real};" if ret != "void" else
                     f"    if (!glq_active || glq_on_gl_thread) {{ {real}; return; }}")
        if not args and ret != "void":
            lines.append(f"    {ret} ret = 0;")
            lines.append(f"    glq_sync_run(glq_rp_{name}, &ret, \"{name}\");")
            lines.append("    return ret;")
        elif ret == "void":
            lines.append("    struct { " + "; ".join(f"{t} {a}" for t, a in args) + "; } u = { " + ", ".join(a for _, a in args) + " };")
            lines.append(f"    glq_sync_run(glq_rp_{name}, &u, \"{name}\");")
        else:
            lines.append("    struct { " + "; ".join(f"{t} {a}" for t, a in args) + f"; {ret} ret; }} u = {{ " + ", ".join(a for _, a in args) + " };")
            lines.append(f"    glq_sync_run(glq_rp_{name}, &u, \"{name}\");")
            lines.append("    return u.ret;")
        lines.append("}")
        return "\n".join(lines)
    # queue
    lines.append(f"static void glq_rp_{name}(void *p) {{")
    if not args:
        lines.append(f"    (void)p; {name}();")
    else:
        lines.append("    struct { " + "; ".join(f"{t} {a}" for t, a in args) + "; } *u = p;")
        lines.append(f"    {name}({', '.join('u->' + a for _, a in args)});")
    lines.append("}")
    lines.append(f"{proto(ret, name, args)} {{")
    if not args:
        lines.append(f"    if (!glq_active || glq_on_gl_thread) {{ {name}(); return; }}")
        lines.append(f"    glq_enqueue(glq_rp_{name}, \"{name}\", NULL, 0);")
    else:
        lines.append(f"    if (!glq_active || glq_on_gl_thread) {{ {real}; return; }}")
        lines.append("    struct { " + "; ".join(f"{t} {a}" for t, a in args) + "; } u = { " + ", ".join(a for _, a in args) + " };")
        lines.append(f"    glq_enqueue(glq_rp_{name}, \"{name}\", &u, sizeof u);")
    if kind == "F":
        lines.append("    glq_submit();")
    lines.append("}")
    return "\n".join(lines)


def main():
    protos, macros, bodies = [], [], []
    nq = ns = nf = 0
    for ret, name, args, kind in FUNCS:
        protos.append(proto(ret, name, args) + ";")
        macros.append(f"#define {name} glq_{name}")
        bodies.append(emit_body(ret, name, args, kind))
        if kind == "S":
            ns += 1
        elif kind == "F":
            nf += 1
        else:
            nq += 1
    text = []
    text.append("/* Generated by tools/gen_glq.py. Simple wrappers only. */")
    text.append(f"/* counts: queued={nq} submit={nf} sync={ns} */")
    text.append("#ifndef R10_GLQ_IMPLEMENTATION")
    text.append("#ifndef R10_GLQ_GEN_PROTOS")
    text.append("#define R10_GLQ_GEN_PROTOS")
    text.extend(protos)
    text.extend(macros)
    text.append("#endif")
    text.append("#else")
    text.extend(bodies)
    text.append("#endif")
    out = Path("android/render10/r10_glq_gen.h")
    out.write_text("\n".join(text) + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {out} queued={nq} submit={nf} sync={ns}")


if __name__ == "__main__":
    main()
