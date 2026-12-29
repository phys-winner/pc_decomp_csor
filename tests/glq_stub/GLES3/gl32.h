#ifndef TEST_GL32_H
#define TEST_GL32_H
#include <stdint.h>
#include <stddef.h>
typedef unsigned int GLenum;
typedef unsigned char GLboolean;
typedef unsigned int GLbitfield;
typedef int GLint;
typedef int GLsizei;
typedef unsigned int GLuint;
typedef uint64_t GLuint64;
typedef intptr_t GLintptr;
typedef intptr_t GLsizeiptr;
typedef float GLfloat;
typedef char GLchar;
typedef unsigned char GLubyte;
typedef void *GLsync;
#define GL_ANY_SAMPLES_PASSED 0x8C2F
#define GL_ANY_SAMPLES_PASSED_CONSERVATIVE 0x8D6A
#define GL_BYTE 0x1400
#define GL_COLOR 0x1800
#define GL_CONDITION_SATISFIED 0x911C
#define GL_DEPTH_COMPONENT 0x1902
#define GL_DEPTH_STENCIL 0x84F9
#define GL_FALSE 0
#define GL_FLOAT 0x1406
#define GL_HALF_FLOAT 0x140B
#define GL_HEIGHT 0x1001
#define GL_INT 0x1404
#define GL_NO_ERROR 0
#define GL_QUERY_RESULT 0x8866
#define GL_QUERY_RESULT_AVAILABLE 0x8867
#define GL_RED 0x1903
#define GL_RED_INTEGER 0x8D94
#define GL_RG 0x8227
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_RGBA_INTEGER 0x8D99
#define GL_RGB_INTEGER 0x8D98
#define GL_RG_INTEGER 0x8228
#define GL_SHORT 0x1402
#define GL_SYNC_FENCE_KHR 0x30F9
#define GL_SYNC_FLUSH_COMMANDS_BIT 0x00000001
#define GL_TIMEOUT_EXPIRED 0x911B
#define GL_TRUE 1
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE_BORDER_COLOR 0x1004
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_INT 0x1405
#define GL_UNSIGNED_INT_24_8 0x84FA
#define GL_UNSIGNED_INT_2_10_10_10_REV 0x8368
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_WAIT_FAILED 0x911D
#define GL_WIDTH 0x1000
GLenum glGetError(void);
void glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint *params);
#endif
