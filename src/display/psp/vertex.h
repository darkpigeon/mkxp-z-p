/*
 * PSP GE graphics backend - drop-in replacement for src/display/gl/vertex.h.
 */
#ifndef VERTEX_H
#define VERTEX_H

#include "etc-internal.h"
#include "gl-fun.h"
#include "shader.h"

struct SVertex
{
    Vec2 pos;
    Vec2 texPos;
};

struct CVertex
{
    Vec2 pos;
    Vec4 color;
    CVertex();
};

struct Vertex
{
    Vec2 pos;
    Vec2 texPos;
    Vec4 color;
    Vertex();
};

struct VertexAttribute
{
    Shader::Attribute index;
    GLint size;
    GLenum type;
    const GLvoid *offset;
};

template<class VertType>
struct VertexTraits
{
    static const VertexAttribute *attr;
    static const GLsizei attrCount;
};

#endif /* VERTEX_H */
