/*
 * PSP GE (sceGu) graphics backend - drop-in replacement for src/display/gl/gl-fun.h.
 */
#ifndef GLFUN_H
#define GLFUN_H

#include <stddef.h>
#include <stdint.h>

typedef unsigned int   GLenum;
typedef unsigned int   GLuint;
typedef int            GLint;
typedef int            GLsizei;
typedef ptrdiff_t      GLsizeiptr;
typedef ptrdiff_t      GLintptr;
typedef float          GLclampf;
typedef float          GLfloat;
typedef unsigned int   GLbitfield;
typedef unsigned char  GLboolean;
typedef unsigned char  GLubyte;
typedef char           GLchar;
typedef void           GLvoid;

#define GL_FALSE                     0
#define GL_TRUE                      1

#define GL_COLOR_BUFFER_BIT          0x00004000
#define GL_TRIANGLES                 0x0004

#define GL_ZERO                      0
#define GL_ONE                       1
#define GL_SRC_ALPHA                 0x0302
#define GL_ONE_MINUS_SRC_ALPHA       0x0303

#define GL_FUNC_ADD                  0x8006
#define GL_FUNC_REVERSE_SUBTRACT     0x800B

#define GL_DEPTH_TEST                0x0B71
#define GL_SCISSOR_TEST              0x0C11
#define GL_BLEND                     0x0BE2
#define GL_TEXTURE_2D                0x0DE1

#define GL_UNSIGNED_BYTE             0x1401
#define GL_UNSIGNED_SHORT            0x1403
#define GL_FLOAT                     0x1406

#define GL_RGB                       0x1907
#define GL_RGBA                      0x1908
#define GL_BGRA                      0x80E1

#define GL_NEAREST                   0x2600
#define GL_LINEAR                    0x2601
#define GL_CLAMP_TO_EDGE             0x812F
#define GL_REPEAT                    0x2901

#define GL_VENDOR                    0x1F00
#define GL_RENDERER                  0x1F01
#define GL_VERSION                   0x1F02
#define GL_SHADING_LANGUAGE_VERSION  0x8B8C
#define GL_MAX_TEXTURE_SIZE          0x0D33

#define GL_UNPACK_ROW_LENGTH         0x0CF2
#define GL_UNPACK_SKIP_ROWS          0x0CF3
#define GL_UNPACK_SKIP_PIXELS        0x0CF4

#define GL_ARRAY_BUFFER              0x8892
#define GL_ELEMENT_ARRAY_BUFFER      0x8893
#define GL_STATIC_DRAW               0x88E4
#define GL_DYNAMIC_DRAW              0x88E8

#define GL_FRAMEBUFFER               0x8D40
#define GL_READ_FRAMEBUFFER          0x8CA8
#define GL_DRAW_FRAMEBUFFER          0x8CA9
#define GL_COLOR_ATTACHMENT0         0x8CE0

struct GLFunctions
{
    bool glsles;
    bool unpack_subimage;
    bool npot_repeat;

    GLenum (*GetError)(void);
    void (*ClearColor)(GLclampf r, GLclampf g, GLclampf b, GLclampf a);
    void (*Clear)(GLbitfield mask);
    const GLubyte *(*GetString)(GLenum name);
    void (*GetIntegerv)(GLenum pname, GLint *params);
    void (*PixelStorei)(GLenum pname, GLint param);
    void (*ReadPixels)(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLvoid *pixels);
    void (*Enable)(GLenum cap);
    void (*Disable)(GLenum cap);
    void (*Scissor)(GLint x, GLint y, GLsizei w, GLsizei h);
    void (*Viewport)(GLint x, GLint y, GLsizei w, GLsizei h);
    void (*BlendFunc)(GLenum sfactor, GLenum dfactor);
    void (*BlendFuncSeparate)(GLenum sRGB, GLenum dRGB, GLenum sA, GLenum dA);
    void (*BlendEquation)(GLenum mode);
    void (*DrawElements)(GLenum mode, GLsizei count, GLenum type, const GLvoid *indices);
    void (*BlitFramebuffer)(GLint sx0, GLint sy0, GLint sx1, GLint sy1,
                            GLint dx0, GLint dy0, GLint dx1, GLint dy1,
                            GLbitfield mask, GLenum filter);
    void (*ReleaseShaderCompiler)(void);
    void (*StringMarker)(GLsizei len, const GLvoid *string);
};

extern GLFunctions gl;

void initGLFunctions();

/* PSP GE hardware lifecycle helpers */
void pspGeInit();
void pspGeTerm();
void pspGeSetGameSize(int gameW, int gameH);
void pspGeBeginFrame();
void pspGeEndFrame(bool waitVblank);
void pspGeCaptureScreen(uint32_t *dstPixels, int dstW, int dstH);
void pspGeGetLetterbox(float &scaleX, float &scaleY, float &offX, float &offY);
void pspGeGetMemStats(size_t &texCount, size_t &texBytes, size_t &peakTexBytes);

#endif /* GLFUN_H */
