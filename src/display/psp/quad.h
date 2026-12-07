/*
 * PSP GE graphics backend - drop-in replacement for src/display/gl/quad.h.
 */
#ifndef QUAD_H
#define QUAD_H

#include "config.h"
#include "graphics.h"
#include "vertex.h"
#include "gl-util.h"
#include "gl-meta.h"
#include "sharedstate.h"
#include "global-ibo.h"
#include "shader.h"

void pspDrawVertexQuads(const Vertex *verts, size_t quadCount);
void pspDrawSVertexQuads(const SVertex *verts, size_t quadCount);

struct Quad
{
    Vertex vert[4];
    VBO::ID vbo;
    GLMeta::VAO vao;
    bool vboDirty;

    template<typename V>
    static void setPosRect(V *vert, const FloatRect &r)
    {
        int i = 0;
        vert[i++].pos = r.topLeft();
        vert[i++].pos = r.topRight();
        vert[i++].pos = r.bottomRight();
        vert[i++].pos = r.bottomLeft();
    }

    template<typename V>
    static void setTexRect(V *vert, const FloatRect &r)
    {
        int i = 0;
        vert[i++].texPos = r.topLeft();
        vert[i++].texPos = r.topRight();
        vert[i++].texPos = r.bottomRight();
        vert[i++].texPos = r.bottomLeft();
    }

    template<typename V>
    static int setTexPosRect(V *vert, const FloatRect &tex, const FloatRect &pos)
    {
        setPosRect(vert, pos);
        setTexRect(vert, tex);
        return 1;
    }

    template<typename V>
    static void setColor(V *vert, const Vec4 &c)
    {
        for (int i = 0; i < 4; ++i)
            vert[i].color = c;
    }

    Quad()
        : vbo(0),
          vboDirty(false)
    {
        setColor(Vec4(1, 1, 1, 1));
    }

    ~Quad() {}

    void updateBuffer() { vboDirty = false; }

    void setPosRect(const FloatRect &r) { setPosRect(vert, r); vboDirty = true; }
    void setTexRect(const FloatRect &r) { setTexRect(vert, r); vboDirty = true; }
    void setTexPosRect(const FloatRect &tex, const FloatRect &pos) { setTexPosRect(vert, tex, pos); vboDirty = true; }
    void setColor(const Vec4 &c)
    {
        for (int i = 0; i < 4; ++i)
            vert[i].color = c;
        vboDirty = true;
    }

    void draw()
    {
        vboDirty = false;
        pspDrawVertexQuads(vert, 1);
    }
};

#endif /* QUAD_H */
