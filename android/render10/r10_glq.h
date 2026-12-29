/* GLES command queue (CRYO_GLES_THREAD). Include after <GLES3/gl32.h>, <GLES2/gl2ext.h>,
 * <EGL/egl.h> and <EGL/eglext.h>: the macros below rename every GL/EGL entry r10_gles.c calls.
 * r10_glq.c does not include this header, so its calls stay the real driver entry points.
 * With glq_active == 0 each wrapper is one branch back to the driver. */
#ifndef R10_GLQ_H
#define R10_GLQ_H

#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>

extern int glq_active;
extern void *_Atomic glq_gl_tp;                 /* thread pointer of the GL thread */
#include "r10_thread_id.h"
#define glq_on_gl_thread (atomic_load_explicit(&glq_gl_tp, memory_order_relaxed) == glq_tp())

/* 1: caller is the producer and must run gles_init as a closure on the GL thread. */
int glq_bounce_init(void);
void glq_run_sync(void (*fn)(void *), void *arg);
/* Queued closure on the GL thread; size bytes of arg are copied (direct call when the queue is off). */
void glq_run_async(void (*fn)(void *), const void *arg, uint32_t size);
/* The consecutive texture state changes from one sampler binding. */
void glq_bind_texture(GLuint unit, GLenum target, GLuint tex, GLuint sampler, int activate, int set_sampler);
void glq_shutdown(void);
/* Hold the queue mutex across a group of producer calls; nested calls are supported. */
void glq_batch_begin(void);
void glq_batch_end(void);
/* Leave the batch completely around a wait (returns the depth), then re-enter it. */
unsigned glq_batch_pause(void);
void glq_batch_resume(unsigned depth);
/* Hold recorded commands back so their payloads can be rewritten before they run (r10_lightdirect.h). */
int glq_hold_begin(void);
int glq_hold_active(void);
void *glq_hold_cmd(void (*fn)(void *), const void *arg, uint32_t size, const char *name);
int glq_hold_end(void (*patch)(void *), void *arg);
/* r10_glq_half.h: framebuffers of half the size; a recording of draws that runs again into another framebuffer */
void glq_half_mark(GLuint fbo, int on);
void glq_capture(int what);     /* 0 stop, 1 go on, 2 start new */
void glq_capture_replay(GLuint fbo);
/* r10_glq_divert.h: commands that run later */
void glq_divert(int on);
void glq_divert_flush(int marks);
extern int glq_divert_marks;
/* After the context is current on the GL thread. No-op when the queue is off. */
void glq_load_fence_ext(EGLDisplay dpy);
/* Raw EGL entry points for a renderer-owned shared worker context (not the GLQ context). */
EGLBoolean glq_egl_make_current_direct(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx);
EGLBoolean glq_egl_destroy_surface_direct(EGLDisplay dpy, EGLSurface surface);
EGLBoolean glq_egl_destroy_context_direct(EGLDisplay dpy, EGLContext ctx);

typedef void (*glq_BufferStorage_fn)(GLenum target, GLsizeiptr size, const void *data, GLbitfield flags);
typedef void (*glq_GetQueryui64_fn)(GLuint id, GLenum pname, GLuint64 *params);
typedef void (*glq_QueryCounter_fn)(GLuint id, GLenum target);
typedef void (*glq_gldebug_proc)(GLenum source, GLenum type, GLuint id, GLenum severity,
                                 GLsizei length, const GLchar *message, const void *userParam);
typedef void (*glq_gldebug_setter)(glq_gldebug_proc proc, const void *user);

glq_BufferStorage_fn glq_hook_buffer_storage(glq_BufferStorage_fn real);
glq_GetQueryui64_fn glq_hook_query_u64(glq_GetQueryui64_fn real);
glq_QueryCounter_fn glq_hook_query_counter(glq_QueryCounter_fn real);
void glq_hook_debug_callback(glq_gldebug_setter setter, glq_gldebug_proc proc, const void *user);

#include "r10_glq_gen.h"

EGLSurface glq_eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win, const EGLint *attrib_list);
EGLBoolean glq_eglDestroySurface(EGLDisplay dpy, EGLSurface surface);
EGLBoolean glq_eglQuerySurface(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint *value);
EGLBoolean glq_eglSwapBuffers(EGLDisplay dpy, EGLSurface surface);
EGLBoolean glq_eglSwapInterval(EGLDisplay dpy, EGLint interval);

void glq_glBeginQuery(GLenum target, GLuint id);
void glq_glEndQuery(GLenum target);
void glq_glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint *params);
void glq_glDeleteQueries(GLsizei n, const GLuint *ids);
GLsync glq_glFenceSync(GLenum condition, GLbitfield flags);
GLenum glq_glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout);
void glq_glDeleteSync(GLsync sync);

void glq_glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage);
void glq_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data);
/* Only for newly allocated, fenced ranges in the stream ring. */
void glq_write_ring(GLintptr offset, GLsizeiptr size, const void *data);
void glq_glCompressedTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void *data);
void glq_glCompressedTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLsizei imageSize, const void *data);
void glq_glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels);
void glq_glTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type, const void *pixels);
void glq_glPixelStorei(GLenum pname, GLint param);
void glq_glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length);
void glq_glDrawBuffers(GLsizei n, const GLenum *bufs);
void glq_glInvalidateFramebuffer(GLenum target, GLsizei numAttachments, const GLenum *attachments);
void glq_glSamplerParameterfv(GLuint sampler, GLenum pname, const GLfloat *param);
void glq_glUniform4uiv(GLint location, GLsizei count, const GLuint *value);
void glq_glClearBufferfv(GLenum buffer, GLint drawbuffer, const GLfloat *value);
void glq_glClearBufferuiv(GLenum buffer, GLint drawbuffer, const GLuint *value);
void glq_glDeleteBuffers(GLsizei n, const GLuint *buffers);
void glq_glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers);
void glq_glDeleteSamplers(GLsizei n, const GLuint *samplers);
void glq_glDeleteTextures(GLsizei n, const GLuint *textures);

#define eglCreateWindowSurface glq_eglCreateWindowSurface
#define eglDestroySurface glq_eglDestroySurface
#define eglQuerySurface glq_eglQuerySurface
#define eglSwapBuffers glq_eglSwapBuffers
#define eglSwapInterval glq_eglSwapInterval
#define glBeginQuery glq_glBeginQuery
#define glEndQuery glq_glEndQuery
#define glGetQueryObjectuiv glq_glGetQueryObjectuiv
#define glDeleteQueries glq_glDeleteQueries
#define glFenceSync glq_glFenceSync
#define glClientWaitSync glq_glClientWaitSync
#define glDeleteSync glq_glDeleteSync
#define glBufferData glq_glBufferData
#define glBufferSubData glq_glBufferSubData
#define glCompressedTexSubImage2D glq_glCompressedTexSubImage2D
#define glCompressedTexSubImage3D glq_glCompressedTexSubImage3D
#define glTexSubImage2D glq_glTexSubImage2D
#define glTexSubImage3D glq_glTexSubImage3D
#define glPixelStorei glq_glPixelStorei
#define glShaderSource glq_glShaderSource
#define glDrawBuffers glq_glDrawBuffers
#define glInvalidateFramebuffer glq_glInvalidateFramebuffer
#define glSamplerParameterfv glq_glSamplerParameterfv
#define glUniform4uiv glq_glUniform4uiv
#define glClearBufferfv glq_glClearBufferfv
#define glClearBufferuiv glq_glClearBufferuiv
#define glDeleteBuffers glq_glDeleteBuffers
#define glDeleteFramebuffers glq_glDeleteFramebuffers
#define glDeleteSamplers glq_glDeleteSamplers
#define glDeleteTextures glq_glDeleteTextures

#endif
