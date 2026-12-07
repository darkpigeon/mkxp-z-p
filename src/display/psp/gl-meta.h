/*
 * PSP GE graphics backend - drop-in replacement for src/display/gl/gl-meta.h.
 */
#ifndef GLMETA_H
#define GLMETA_H

#include "gl-fun.h"
#include "gl-util.h"
#include "vertex.h"

#include <SDL_surface.h>

namespace GLMeta
{
    void subRectImageUpload(GLint srcW, GLint srcX, GLint srcY,
                            GLint dstX, GLint dstY, GLsizei dstW, GLsizei dstH,
                            SDL_Surface *src, GLenum format);
    void subRectImageEnd();

    struct VAO
    {
        const VertexAttribute *attr;
        size_t attrCount;
        GLsizei vertSize;
        VBO::ID vbo;
        IBO::ID ibo;
        GLuint nativeVAO;
    };

    template<class VertexType>
    inline void vaoFillInVertexData(VAO &vao)
    {
        vao.attr      = VertexTraits<VertexType>::attr;
        vao.attrCount = VertexTraits<VertexType>::attrCount;
        vao.vertSize  = sizeof(VertexType);
    }

    void vaoInit(VAO &vao, bool keepBound = false);
    void vaoFini(VAO &vao);
    void vaoBind(VAO &vao);
    void vaoUnbind(VAO &vao);

    int blitScaleIsSpecial(TEXFBO &target, bool targetPreferHires, const IntRect &targetRect,
                           TEXFBO &source, const IntRect &sourceRect);
    int smoothScalingMethod(int scaleIsSpecial);
    void blitBegin(TEXFBO &target, bool preferHires = false, int scaleIsOne = 0);
    void blitBeginScreen(const Vec2i &size, int scaleIsOne = 0);
    void blitSource(TEXFBO &source, int scaleIsOne = 0);
    void blitRectangle(const IntRect &src, const Vec2i &dstPos);
    void blitRectangle(const IntRect &src, const IntRect &dst, bool smooth = false);
    void blitEnd();
}

#endif /* GLMETA_H */
