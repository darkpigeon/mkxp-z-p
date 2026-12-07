/*
 * PSP GE graphics backend - drop-in replacement for src/display/gl/quadarray.h.
 */
#ifndef QUADARRAY_H
#define QUADARRAY_H

#include "vertex.h"
#include "gl-util.h"
#include "gl-meta.h"
#include "sharedstate.h"
#include "global-ibo.h"
#include "shader.h"
#include "quad.h"

#include <vector>
#include <stdint.h>

inline void pspDrawQuadsDispatch(const Vertex *v, size_t n)  { pspDrawVertexQuads(v, n); }
inline void pspDrawQuadsDispatch(const SVertex *v, size_t n) { pspDrawSVertexQuads(v, n); }

template<class VertexType>
struct QuadArray
{
    std::vector<VertexType> vertices;
    VBO::ID vbo;
    GLMeta::VAO vao;
    size_t quadCount;
    GLsizeiptr vboSize;

    QuadArray()
        : vbo(0),
          quadCount(0),
          vboSize(0)
    {}

    ~QuadArray() {}

    void resize(size_t size)
    {
        vertices.resize(size * 4);
        quadCount = size;
    }

    void clear()
    {
        vertices.clear();
        quadCount = 0;
    }

    void commit()
    {
        quadCount = vertices.size() / 4;
    }

    void draw(size_t offset, size_t count)
    {
        if (count == 0 || (offset + count) * 4 > vertices.size())
            return;
        pspDrawQuadsDispatch(vertices.data() + offset * 4, count);
    }

    void draw()
    {
        draw(0, quadCount);
    }

    size_t count() const
    {
        return quadCount;
    }
};

typedef QuadArray<Vertex> ColorQuadArray;
typedef QuadArray<SVertex> SimpleQuadArray;

#endif /* QUADARRAY_H */
