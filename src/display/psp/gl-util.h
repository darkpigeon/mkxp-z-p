/*
 * PSP GE graphics backend - texture, FBO, and buffer objects backed by main RAM.
 * Drop-in replacement for src/display/gl/gl-util.h.
 */
#ifndef GLUTIL_H
#define GLUTIL_H

#include "gl-fun.h"
#include "etc-internal.h"
#include "sharedstate.h"
#include "config.h"

#include <stdint.h>

#define DEF_GL_ID \
struct ID \
{ \
    GLuint gl; \
    explicit ID(GLuint gl = 0) : gl(gl) {} \
    ID &operator=(const ID &o) { gl = o.gl; return *this; } \
    bool operator==(const ID &o) const { return gl == o.gl; } \
    bool operator!=(const ID &o) const { return !(*this == o); } \
};

/* Internal RAM-backed texture object sampled directly by the PSP GE */
struct PspTexture
{
    uint16_t *pixels;  /* 16-byte aligned RGBA4444 (GU_PSM_4444, 2 bytes/px) */
    int width;
    int height;
    int stride;        /* pixels per row, multiple of 16 (32-byte aligned) */
    int allocHeight;   /* allocated rows (>= height + 2 guard rows) */
    bool repeat;
    bool smooth;
    bool dirty;        /* needs dcache writeback before GE draw */
};

namespace TEX
{
    DEF_GL_ID

    ID gen();
    void del(ID id);
    void bind(ID id);
    inline void unbind() { bind(ID(0)); }

    void uploadImage(GLsizei width, GLsizei height, const void *data, GLenum format);
    void uploadSubImage(GLint x, GLint y, GLsizei width, GLsizei height, const void *data, GLenum format);
    void allocEmpty(GLsizei width, GLsizei height);
    void setRepeat(bool mode);
    void setSmooth(bool mode);

    /* PSP internal lookup */
    PspTexture *get(ID id);
    ID currentBound();
}

namespace FBO
{
    DEF_GL_ID

    extern ID boundFramebufferID;

    ID gen();
    void del(ID id);
    void bind(ID id);
    inline void unbind() { bind(ID(0)); }
    void setTarget(TEX::ID target, unsigned colorAttach = 0);
    void clear();

    /* PSP internal lookup: returns attached PspTexture for non-zero FBO, or nullptr for screen (FBO 0) */
    PspTexture *getTarget(ID id);
}

template<GLenum target>
struct GenericBO
{
    DEF_GL_ID

    static ID gen();
    static void del(ID id);
    static void bind(ID id);
    static inline void unbind() { bind(ID(0)); }
    static void uploadData(GLsizeiptr size, const GLvoid *data, GLenum usage = GL_STATIC_DRAW);
    static void uploadSubData(GLintptr offset, GLsizeiptr size, const GLvoid *data);
    static inline void allocEmpty(GLsizeiptr size, GLenum usage = GL_STATIC_DRAW)
    {
        uploadData(size, 0, usage);
    }
};

typedef GenericBO<GL_ARRAY_BUFFER> VBO;
typedef GenericBO<GL_ELEMENT_ARRAY_BUFFER> IBO;

#undef DEF_GL_ID

struct TEXFBO
{
    TEX::ID tex;
    FBO::ID fbo;
    int width, height;
    TEXFBO *selfHires;

    TEXFBO()
        : tex(0), fbo(0), width(0), height(0), selfHires(nullptr)
    {}

    bool operator==(const TEXFBO &other) const
    {
        return (tex == other.tex) && (fbo == other.fbo);
    }

    static inline void init(TEXFBO &obj)
    {
        obj.tex = TEX::gen();
        obj.fbo = FBO::gen();
        TEX::bind(obj.tex);
        TEX::setRepeat(false);
        TEX::setSmooth(false);
    }

    static inline void allocEmpty(TEXFBO &obj, int width, int height)
    {
        TEX::bind(obj.tex);
        TEX::allocEmpty(width, height);
        obj.width = width;
        obj.height = height;
    }

    static inline void linkFBO(TEXFBO &obj)
    {
        FBO::bind(obj.fbo);
        FBO::setTarget(obj.tex);
    }

    static inline void fini(TEXFBO &obj)
    {
        FBO::del(obj.fbo);
        TEX::del(obj.tex);
    }

    static inline void clear(TEXFBO &obj)
    {
        obj.tex = TEX::ID(0);
        obj.fbo = FBO::ID(0);
        obj.width = obj.height = 0;
    }
};

#endif /* GLUTIL_H */
