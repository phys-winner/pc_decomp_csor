#ifndef TEST_EGL_H
#define TEST_EGL_H
#include <stdint.h>
typedef void *EGLDisplay;
typedef void *EGLSurface;
typedef void *EGLContext;
typedef void *EGLConfig;
typedef void *EGLNativeDisplayType;
typedef void *EGLNativeWindowType;
typedef void *EGLSyncKHR;
typedef int32_t EGLint;
typedef uint32_t EGLenum;
typedef int32_t EGLBoolean;
typedef uint64_t EGLTimeKHR;
typedef void (*__eglMustCastToProperFunctionPointerType)(void);
#define EGL_FALSE 0
#define EGL_TRUE 1
#define EGL_NO_SURFACE ((EGLSurface)0)
#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
void *eglGetProcAddress(const char *name);
#endif
