/* Run on Android with the library, staged D3DX10 image and offsets from the shader build receipt. */
#include "r10.h"
#include "r10_shaderlib.h"
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>

void void_log(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
}

int main(int argc, char **argv)
{
    assert(argc > 3);
    assert(setenv("BIOSHOCK_SHADERLIB10", argv[1], 1) == 0 && r10_shaderlib_open());
    FILE *image = fopen(argv[2], "rb");
    assert(image);
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(display, NULL, NULL));
    const EGLint attributes[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE };
    EGLConfig config;
    EGLint count;
    assert(eglChooseConfig(display, attributes, &config, 1, &count) && count == 1);
    const EGLint version[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    const EGLint extent[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    EGLSurface surface = eglCreatePbufferSurface(display, config, extent);
    assert(eglMakeCurrent(display, surface, surface, context));
    for (int i = 3; i < argc; ++i) {
        r10_token token;
        assert(fseek(image, strtol(argv[i], NULL, 10), SEEK_SET) == 0 && fread(&token, sizeof token, 1, image) == 1);
        uint32_t size = token.reserved[0];
        assert(size > sizeof token && size < 65536);
        uint8_t *array = malloc(size);
        assert(array);
        memcpy(array, &token, sizeof token);
        assert(fread(array + sizeof token, 1, size - sizeof token, image) == size - sizeof token);
        const r10_lib_shader *shader = r10_shaderlib_token(array, size);
        assert(shader && shader->type == token.type && shader->dxbc_size == size);
        assert(!r10_shaderlib_token(array, size - 1));
        ++token.library;
        assert(!r10_shaderlib_token((const uint8_t *)&token, sizeof token));
        uint32_t words, interface_bytes;
        uint32_t *spv = r10_shaderlib_spirv(shader, 0, &words);
        uint8_t *iface = r10_shaderlib_interface(shader, &interface_bytes);
        char *glsl = r10_shaderlib_glsl(shader);
        assert(spv && words >= 5 && spv[0] == 0x07230203 && iface && interface_bytes >= 32 && glsl);
        GLuint program = glCreateShader(shader->type ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
        const GLchar *source = glsl;
        glShaderSource(program, 1, &source, NULL);
        glCompileShader(program);
        GLint ok;
        glGetShaderiv(program, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            GLchar error[2048];
            glGetShaderInfoLog(program, sizeof error, NULL, error);
            fprintf(stderr, "offset %s: %s\n", argv[i], error);
            return 1;
        }
        glDeleteShader(program);
        free(glsl);
        free(iface);
        free(spv);
        free(array);
    }
    printf("PASS %d native D3DX10 tokens and GLES shaders on %s\n", argc - 3, glGetString(GL_RENDERER));
    fclose(image);
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(display, surface);
    eglDestroyContext(display, context);
    eglTerminate(display);
    return 0;
}
