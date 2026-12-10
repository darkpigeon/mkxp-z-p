/*
 * PSP GE (sceGu) graphics backend for mkxp-z.
 *
 * Implements:
 *   - GE hardware init/frame lifecycle (double-buffered 8888 VRAM, 480x272)
 *   - RAM-backed TEX/FBO objects sampled directly by the GE (sub-windowing
 *     for >512x512 textures & automatic quad splitting for >512 spans)
 *   - Hardware GE drawing when FBO == 0 (screen)
 *   - CPU RAM drawing (blits, fills, gradients, hue, blur) when FBO > 0 (Bitmaps)
 */
#include "gl-fun.h"
#include "gl-util.h"
#include "gl-meta.h"
#include "glstate.h"
#include "shader.h"
#include "quad.h"
#include "sharedstate.h"
#include "config.h"
#include "etc.h"

#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspge.h>
#include <psputils.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <unordered_map>
#include <vector>

#define PSP_BUF_W 512
#define PSP_SCR_W 480
#define PSP_SCR_H 272

GLFunctions gl;

namespace FBO { ID boundFramebufferID(0); }

/* ---- GE hardware state ------------------------------------------------ */
static unsigned int __attribute__((aligned(16))) s_displayList[131072]; /* 512 KB */
static bool s_geInited = false;
static bool s_inFrame = false;
static void *s_fbp[2] = { (void *)0, (void *)(PSP_BUF_W * PSP_SCR_H * 4) };
static int s_drawBufIdx = 0;

static int s_gameW = 640;
static int s_gameH = 480;
static float s_scaleX = 272.0f / 480.0f;
static float s_scaleY = 272.0f / 480.0f;
static float s_offX = (480.0f - 640.0f * (272.0f / 480.0f)) * 0.5f;
static float s_offY = 0.0f;

static Vec4 s_clearColor(0, 0, 0, 1);
static bool s_blendEnabled = true;
static bool s_scissorEnabled = false;
static IntRect s_scissorBox(0, 0, 640, 480);
static IntRect s_viewport(0, 0, 640, 480);
static GLenum s_blendEq = GL_FUNC_ADD;
static GLenum s_blendSrc = GL_SRC_ALPHA;
static GLenum s_blendDst = GL_ONE_MINUS_SRC_ALPHA;
static GLenum s_blendSrcA = GL_ONE;
static GLenum s_blendDstA = GL_ONE_MINUS_SRC_ALPHA;

/* ---- Object tables ---------------------------------------------------- */
static GLuint s_nextTexId = 1;
static GLuint s_nextFboId = 1;
static GLuint s_nextBoId = 1;

static std::unordered_map<GLuint, PspTexture *> s_textures;
static std::unordered_map<GLuint, GLuint> s_fboTargets; /* fboId -> texId */
static std::unordered_map<GLuint, std::vector<uint8_t>> s_buffers;
static size_t s_texBytes = 0;
static size_t s_peakTexBytes = 0;

void pspGeGetMemStats(size_t &texCount, size_t &texBytes, size_t &peakTexBytes)
{
    texCount = s_textures.size();
    texBytes = s_texBytes;
    peakTexBytes = s_peakTexBytes;
}

static TEX::ID s_boundTex(0);
static GLuint s_boundVbo = 0;
static GLuint s_boundIbo = 0;

/* Currently bound texture window cache to skip redundant sceGuTexImage calls */
static PspTexture *s_geBoundTex = nullptr;
static int s_geBoundBaseX = -1;
static int s_geBoundBaseY = -1;
static int s_geBoundWinW = -1;
static int s_geBoundWinH = -1;

/* ---- Utility helpers -------------------------------------------------- */
static inline int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline float clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

static inline uint32_t packABGR(float r, float g, float b, float a)
{
    uint32_t R = (uint32_t)(clamp01(r) * 255.0f + 0.5f);
    uint32_t G = (uint32_t)(clamp01(g) * 255.0f + 0.5f);
    uint32_t B = (uint32_t)(clamp01(b) * 255.0f + 0.5f);
    uint32_t A = (uint32_t)(clamp01(a) * 255.0f + 0.5f);
    return (A << 24) | (B << 16) | (G << 8) | R;
}

static inline uint16_t abgr8888To4444(uint32_t c)
{
    uint32_t r = ((c      ) & 0xFFu);
    uint32_t g = ((c >>  8) & 0xFFu);
    uint32_t b = ((c >> 16) & 0xFFu);
    uint32_t a = ((c >> 24) & 0xFFu);
    r = (r * 15u + 127u) / 255u;
    g = (g * 15u + 127u) / 255u;
    b = (b * 15u + 127u) / 255u;
    a = (a * 15u + 127u) / 255u;
    return (uint16_t)((a << 12) | (b << 8) | (g << 4) | r);
}

static inline uint32_t rgba4444ToAbgr8888(uint16_t p)
{
    uint32_t r = (p      ) & 0xFu; r |= (r << 4);
    uint32_t g = (p >>  4) & 0xFu; g |= (g << 4);
    uint32_t b = (p >>  8) & 0xFu; b |= (b << 4);
    uint32_t a = (p >> 12) & 0xFu; a |= (a << 4);
    return (a << 24) | (b << 16) | (g << 8) | r;
}

static inline int nextPow2(int v)
{
    int p = 8;
    while (p < v && p < 512)
        p <<= 1;
    return p;
}

static void applyGeBlend()
{
    if (!s_inFrame) return;
    if (s_blendEnabled)
        sceGuEnable(GU_BLEND);
    else
        sceGuDisable(GU_BLEND);

    int op = (s_blendEq == GL_FUNC_REVERSE_SUBTRACT) ? GU_REVERSE_SUBTRACT : GU_ADD;
    int src = GU_SRC_ALPHA;
    int dst = GU_ONE_MINUS_SRC_ALPHA;
    if (s_blendSrc == GL_ONE) src = GU_FIX;
    else if (s_blendSrc == GL_ZERO) src = GU_FIX;
    if (s_blendDst == GL_ONE) dst = GU_FIX;
    else if (s_blendDst == GL_ZERO) dst = GU_FIX;

    unsigned int srcFix = (s_blendSrc == GL_ONE) ? 0xFFFFFFFFu : 0x00000000u;
    unsigned int dstFix = (s_blendDst == GL_ONE) ? 0xFFFFFFFFu : 0x00000000u;
    sceGuBlendFunc(op, src, dst, srcFix, dstFix);
}

static void applyGeScissor()
{
    if (!s_inFrame) return;
    int x0 = 0, y0 = 0, x1 = PSP_SCR_W, y1 = PSP_SCR_H;
    /* Clip to letterbox area by default */
    int lx0 = clampInt((int)floorf(s_offX), 0, PSP_SCR_W);
    int ly0 = clampInt((int)floorf(s_offY), 0, PSP_SCR_H);
    int lx1 = clampInt((int)ceilf(s_offX + s_gameW * s_scaleX), 0, PSP_SCR_W);
    int ly1 = clampInt((int)ceilf(s_offY + s_gameH * s_scaleY), 0, PSP_SCR_H);
    x0 = lx0; y0 = ly0; x1 = lx1; y1 = ly1;

    if (s_scissorEnabled)
    {
        int sx0 = clampInt((int)floorf(s_offX + s_scissorBox.x * s_scaleX), x0, x1);
        int sy0 = clampInt((int)floorf(s_offY + s_scissorBox.y * s_scaleY), y0, y1);
        int sx1 = clampInt((int)ceilf(s_offX + (s_scissorBox.x + s_scissorBox.w) * s_scaleX), x0, x1);
        int sy1 = clampInt((int)ceilf(s_offY + (s_scissorBox.y + s_scissorBox.h) * s_scaleY), y0, y1);
        x0 = sx0; y0 = sy0; x1 = sx1; y1 = sy1;
    }
    if (x1 <= x0 || y1 <= y0)
    {
        /* Empty scissor: clamp to 0x0 at origin */
        sceGuScissor(0, 0, 0, 0);
    }
    else
    {
        sceGuScissor(x0, y0, x1, y1);
    }
}

/* ---- GE hardware lifecycle -------------------------------------------- */
void pspGeSetGameSize(int gameW, int gameH)
{
    if (gameW <= 0 || gameH <= 0) return;
    s_gameW = gameW;
    s_gameH = gameH;
    float sx = (float)PSP_SCR_W / (float)gameW;
    float sy = (float)PSP_SCR_H / (float)gameH;
    float s = sx < sy ? sx : sy;
    s_scaleX = s;
    s_scaleY = s;
    s_offX = ((float)PSP_SCR_W - (float)gameW * s) * 0.5f;
    s_offY = ((float)PSP_SCR_H - (float)gameH * s) * 0.5f;
}

void pspGeGetLetterbox(float &scaleX, float &scaleY, float &offX, float &offY)
{
    scaleX = s_scaleX;
    scaleY = s_scaleY;
    offX = s_offX;
    offY = s_offY;
}

void pspGeInit()
{
    if (s_geInited) return;
    sceGuInit();
    sceGuStart(GU_DIRECT, s_displayList);
    sceGuDrawBuffer(GU_PSM_8888, s_fbp[0], PSP_BUF_W);
    sceGuDispBuffer(PSP_SCR_W, PSP_SCR_H, s_fbp[1], PSP_BUF_W);
    sceGuOffset(2048 - (PSP_SCR_W / 2), 2048 - (PSP_SCR_H / 2));
    sceGuViewport(2048, 2048, PSP_SCR_W, PSP_SCR_H);
    sceGuScissor(0, 0, PSP_SCR_W, PSP_SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuShadeModel(GU_SMOOTH);
    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
    s_drawBufIdx = 0;
    s_geInited = true;
}

void pspGeTerm()
{
    if (!s_geInited) return;
    if (s_inFrame)
    {
        sceGuFinish();
        sceGuSync(0, 0);
        s_inFrame = false;
    }
    sceGuTerm();
    s_geInited = false;
}

void pspGeBeginFrame()
{
    if (!s_geInited) pspGeInit();
    if (s_inFrame) return;

    s_geBoundTex = nullptr;
    s_geBoundBaseX = s_geBoundBaseY = s_geBoundWinW = s_geBoundWinH = -1;

    sceGuStart(GU_DIRECT, s_displayList);
    s_inFrame = true;
    sceGuScissor(0, 0, PSP_SCR_W, PSP_SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuClearColor(0xFF000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    applyGeScissor();
    applyGeBlend();
}

void pspGeEndFrame(bool waitVblank)
{
    if (!s_geInited || !s_inFrame) return;
    sceGuFinish();
    sceGuSync(0, 0);
    if (waitVblank)
        sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
    s_drawBufIdx ^= 1;
    s_inFrame = false;
}

void pspGeCaptureScreen(uint32_t *dstPixels, int dstW, int dstH)
{
    if (!dstPixels || dstW <= 0 || dstH <= 0) return;
    bool wasInFrame = s_inFrame;
    if (s_inFrame)
    {
        sceGuFinish();
        sceGuSync(0, 0);
        s_inFrame = false;
    }
    /* Copy VRAM framebuffer into aligned RAM via GE block transfer so both
     * real PSP hardware and PPSSPP's GPU backend read back the rendered frame. */
    int bufIdx = wasInFrame ? s_drawBufIdx : (s_drawBufIdx ^ 1);
    size_t fbBytes = (size_t)PSP_BUF_W * (size_t)PSP_SCR_H * 4;
    uint32_t *tmpFb = (uint32_t *)memalign(64, fbBytes);
    const uint32_t *src = nullptr;

    if (tmpFb)
    {
        sceKernelDcacheWritebackInvalidateRange(tmpFb, fbBytes);
        uintptr_t vramAddr = (uintptr_t)sceGeEdramGetAddr() + (uintptr_t)s_fbp[bufIdx];
        sceGuStart(GU_DIRECT, s_displayList);
        sceGuCopyImage(GU_PSM_8888, 0, 0, PSP_SCR_W, PSP_SCR_H, PSP_BUF_W, (void *)vramAddr,
                       0, 0, PSP_BUF_W, tmpFb);
        sceGuTexSync();
        sceGuFinish();
        sceGuSync(0, 0);
        sceKernelDcacheInvalidateRange(tmpFb, fbBytes);
        src = tmpFb;
    }
    else
    {
        uintptr_t vramBase = (uintptr_t)sceGeEdramGetAddr() | 0x40000000u;
        src = (const uint32_t *)(vramBase + (uintptr_t)s_fbp[bufIdx]);
    }

    for (int y = 0; y < dstH; ++y)
    {
        int sy = clampInt((int)(s_offY + y * s_scaleY), 0, PSP_SCR_H - 1);
        const uint32_t *srcRow = src + sy * PSP_BUF_W;
        uint32_t *dstRow = dstPixels + y * dstW;
        for (int x = 0; x < dstW; ++x)
        {
            int sx = clampInt((int)(s_offX + x * s_scaleX), 0, PSP_SCR_W - 1);
            dstRow[x] = srcRow[sx] | 0xFF000000u;
        }
    }

    if (tmpFb)
        free(tmpFb);
}

/* ---- TEX namespace ---------------------------------------------------- */
namespace TEX
{
    ID gen()
    {
        GLuint id = s_nextTexId++;
        PspTexture *t = new PspTexture();
        t->pixels = nullptr;
        t->width = 0;
        t->height = 0;
        t->stride = 0;
        t->allocHeight = 0;
        t->repeat = false;
        t->smooth = false;
        t->dirty = false;
        s_textures[id] = t;
        return ID(id);
    }

    void del(ID id)
    {
        auto it = s_textures.find(id.gl);
        if (it == s_textures.end()) return;
        if (s_geBoundTex == it->second)
            s_geBoundTex = nullptr;
        if (it->second->pixels)
        {
            size_t oldBytes = (size_t)it->second->stride * (size_t)it->second->allocHeight * sizeof(uint16_t);
            s_texBytes = (s_texBytes >= oldBytes) ? (s_texBytes - oldBytes) : 0;
            free(it->second->pixels);
        }
        delete it->second;
        s_textures.erase(it);
        if (s_boundTex == id)
            s_boundTex = ID(0);
    }

    void bind(ID id)
    {
        s_boundTex = id;
    }

    ID currentBound()
    {
        return s_boundTex;
    }

    PspTexture *get(ID id)
    {
        auto it = s_textures.find(id.gl);
        return (it != s_textures.end()) ? it->second : nullptr;
    }

    static void ensureAlloc(PspTexture *t, int w, int h)
    {
        if (w <= 0) w = 1;
        if (h <= 0) h = 1;
        int stride = (w + 15) & ~15;
        int allocH = h + 2;
        if (t->pixels && t->stride == stride && t->allocHeight == allocH)
        {
            t->width = w;
            t->height = h;
            return;
        }
        if (t->pixels)
        {
            size_t oldBytes = (size_t)t->stride * (size_t)t->allocHeight * sizeof(uint16_t);
            s_texBytes = (s_texBytes >= oldBytes) ? (s_texBytes - oldBytes) : 0;
            free(t->pixels);
        }
        size_t bytes = (size_t)stride * (size_t)allocH * sizeof(uint16_t);
        t->pixels = (uint16_t *)memalign(16, bytes);
        if (t->pixels)
        {
            memset(t->pixels, 0, bytes);
            s_texBytes += bytes;
            if (s_texBytes > s_peakTexBytes)
                s_peakTexBytes = s_texBytes;
        }
        t->width = w;
        t->height = h;
        t->stride = stride;
        t->allocHeight = allocH;
        t->dirty = true;
        if (s_geBoundTex == t)
            s_geBoundTex = nullptr;
    }

    void allocEmpty(GLsizei width, GLsizei height)
    {
        PspTexture *t = get(s_boundTex);
        if (!t) return;
        ensureAlloc(t, width, height);
        if (t->pixels)
            memset(t->pixels, 0, (size_t)t->stride * (size_t)t->allocHeight * sizeof(uint16_t));
        t->dirty = true;
    }

    static void copyRows(uint16_t *dst, int dstStride, const void *src, int w, int h, GLenum format)
    {
        if (!dst || !src || w <= 0 || h <= 0) return;
        const uint8_t *sp = (const uint8_t *)src;
        if (format == GL_RGBA)
        {
            for (int y = 0; y < h; ++y)
            {
                const uint32_t *sr = (const uint32_t *)(sp + y * w * 4);
                uint16_t *dr = dst + y * dstStride;
                for (int x = 0; x < w; ++x)
                    dr[x] = abgr8888To4444(sr[x]);
            }
        }
        else if (format == GL_BGRA)
        {
            for (int y = 0; y < h; ++y)
            {
                const uint32_t *sr = (const uint32_t *)(sp + y * w * 4);
                uint16_t *dr = dst + y * dstStride;
                for (int x = 0; x < w; ++x)
                {
                    uint32_t p = sr[x];
                    p = (p & 0xFF00FF00u) | ((p & 0x00FF0000u) >> 16) | ((p & 0x000000FFu) << 16);
                    dr[x] = abgr8888To4444(p);
                }
            }
        }
        else if (format == GL_RGB)
        {
            for (int y = 0; y < h; ++y)
            {
                const uint8_t *sr = sp + y * w * 3;
                uint16_t *dr = dst + y * dstStride;
                for (int x = 0; x < w; ++x)
                {
                    uint32_t p = 0xFF000000u | ((uint32_t)sr[x*3+2] << 16) | ((uint32_t)sr[x*3+1] << 8) | sr[x*3+0];
                    dr[x] = abgr8888To4444(p);
                }
            }
        }
    }

    void uploadImage(GLsizei width, GLsizei height, const void *data, GLenum format)
    {
        PspTexture *t = get(s_boundTex);
        if (!t) return;
        ensureAlloc(t, width, height);
        if (!t->pixels) return;
        if (data)
            copyRows(t->pixels, t->stride, data, width, height, format);
        else
            memset(t->pixels, 0, (size_t)t->stride * (size_t)t->allocHeight * sizeof(uint16_t));
        /* Duplicate bottom row into guard row for safe bilinear filtering */
        if (height > 0)
            memcpy(t->pixels + height * t->stride, t->pixels + (height - 1) * t->stride, (size_t)width * sizeof(uint16_t));
        t->dirty = true;
    }

    void uploadSubImage(GLint x, GLint y, GLsizei width, GLsizei height, const void *data, GLenum format)
    {
        PspTexture *t = get(s_boundTex);
        if (!t || !t->pixels || !data) return;
        if (x < 0 || y < 0 || x + width > t->width || y + height > t->height)
        {
            int cx0 = clampInt(x, 0, t->width);
            int cy0 = clampInt(y, 0, t->height);
            int cx1 = clampInt(x + width, 0, t->width);
            int cy1 = clampInt(y + height, 0, t->height);
            if (cx1 <= cx0 || cy1 <= cy0) return;
            const uint8_t *sp = (const uint8_t *)data;
            for (int row = cy0; row < cy1; ++row)
            {
                int sr = row - y;
                copyRows(t->pixels + row * t->stride + cx0, t->stride,
                         sp + (sr * width + (cx0 - x)) * 4, cx1 - cx0, 1, format);
            }
        }
        else
        {
            copyRows(t->pixels + y * t->stride + x, t->stride, data, width, height, format);
        }
        t->dirty = true;
    }

    void setRepeat(bool mode)
    {
        PspTexture *t = get(s_boundTex);
        if (t) t->repeat = mode;
    }

    void setSmooth(bool mode)
    {
        PspTexture *t = get(s_boundTex);
        if (t) t->smooth = mode;
    }
}

/* ---- FBO namespace ---------------------------------------------------- */
namespace FBO
{
    ID gen()
    {
        GLuint id = s_nextFboId++;
        s_fboTargets[id] = 0;
        return ID(id);
    }

    void del(ID id)
    {
        s_fboTargets.erase(id.gl);
        if (boundFramebufferID == id)
            boundFramebufferID = ID(0);
    }

    void bind(ID id)
    {
        boundFramebufferID = id;
    }

    void setTarget(TEX::ID target, unsigned)
    {
        if (boundFramebufferID.gl != 0)
            s_fboTargets[boundFramebufferID.gl] = target.gl;
    }

    PspTexture *getTarget(ID id)
    {
        if (id.gl == 0) return nullptr;
        auto it = s_fboTargets.find(id.gl);
        if (it == s_fboTargets.end() || it->second == 0) return nullptr;
        return TEX::get(TEX::ID(it->second));
    }

    void clear()
    {
        uint32_t col = packABGR(s_clearColor.x, s_clearColor.y, s_clearColor.z, s_clearColor.w);
        if (boundFramebufferID.gl == 0)
        {
            if (s_inFrame)
            {
                sceGuClearColor(col);
                sceGuClear(GU_COLOR_BUFFER_BIT);
            }
            return;
        }
        PspTexture *dst = getTarget(boundFramebufferID);
        if (!dst || !dst->pixels) return;
        int x0 = 0, y0 = 0, x1 = dst->width, y1 = dst->height;
        if (s_scissorEnabled)
        {
            x0 = clampInt(s_scissorBox.x, 0, dst->width);
            y0 = clampInt(s_scissorBox.y, 0, dst->height);
            x1 = clampInt(s_scissorBox.x + s_scissorBox.w, 0, dst->width);
            y1 = clampInt(s_scissorBox.y + s_scissorBox.h, 0, dst->height);
        }
        uint16_t col16 = abgr8888To4444(col);
        for (int y = y0; y < y1; ++y)
        {
            uint16_t *row = dst->pixels + y * dst->stride;
            if (col16 == 0)
                memset(row + x0, 0, (size_t)(x1 - x0) * sizeof(uint16_t));
            else
                for (int x = x0; x < x1; ++x) row[x] = col16;
        }
        dst->dirty = true;
    }
}

/* ---- GenericBO (CPU buffers) ------------------------------------------ */
template<GLenum target>
typename GenericBO<target>::ID GenericBO<target>::gen()
{
    GLuint id = s_nextBoId++;
    s_buffers[id] = std::vector<uint8_t>();
    return ID(id);
}

template<GLenum target>
void GenericBO<target>::del(ID id)
{
    s_buffers.erase(id.gl);
}

template<GLenum target>
void GenericBO<target>::bind(ID id)
{
    if (target == GL_ARRAY_BUFFER) s_boundVbo = id.gl;
    else s_boundIbo = id.gl;
}

template<GLenum target>
void GenericBO<target>::uploadData(GLsizeiptr size, const GLvoid *data, GLenum)
{
    GLuint id = (target == GL_ARRAY_BUFFER) ? s_boundVbo : s_boundIbo;
    auto it = s_buffers.find(id);
    if (it == s_buffers.end() || size < 0) return;
    it->second.resize((size_t)size);
    if (data && size > 0)
        memcpy(it->second.data(), data, (size_t)size);
}

template<GLenum target>
void GenericBO<target>::uploadSubData(GLintptr offset, GLsizeiptr size, const GLvoid *data)
{
    GLuint id = (target == GL_ARRAY_BUFFER) ? s_boundVbo : s_boundIbo;
    auto it = s_buffers.find(id);
    if (it == s_buffers.end() || !data || offset < 0 || size <= 0) return;
    if ((size_t)(offset + size) > it->second.size())
        it->second.resize((size_t)(offset + size));
    memcpy(it->second.data() + offset, data, (size_t)size);
}

template struct GenericBO<GL_ARRAY_BUFFER>;
template struct GenericBO<GL_ELEMENT_ARRAY_BUFFER>;

/* ---- CPU RAM operations for FBO > 0 (Bitmap editing) ------------------ */
static inline void blendPixelRMXP(uint32_t &dstPx, uint32_t srcPx, float opacity, bool subtract)
{
    float sa = ((srcPx >> 24) & 0xFF) * (1.0f / 255.0f);
    float co1 = sa * opacity;
    if (co1 <= 0.0f) return;

    float sr = (srcPx & 0xFF) * (1.0f / 255.0f);
    float sg = ((srcPx >> 8) & 0xFF) * (1.0f / 255.0f);
    float sb = ((srcPx >> 16) & 0xFF) * (1.0f / 255.0f);

    float dr = (dstPx & 0xFF) * (1.0f / 255.0f);
    float dg = ((dstPx >> 8) & 0xFF) * (1.0f / 255.0f);
    float db = ((dstPx >> 16) & 0xFF) * (1.0f / 255.0f);
    float da = ((dstPx >> 24) & 0xFF) * (1.0f / 255.0f);

    if (subtract)
    {
        dr = clamp01(dr - sr * co1);
        dg = clamp01(dg - sg * co1);
        db = clamp01(db - sb * co1);
        dstPx = packABGR(dr, dg, db, da);
        return;
    }

    float co2 = da * (1.0f - co1);
    float ra = co1 + co2;
    if (ra <= 1e-6f)
    {
        dstPx = 0;
        return;
    }
    float invA = 1.0f / ra;
    float rr = (co1 * sr + co2 * dr) * invA;
    float rg = (co1 * sg + co2 * dg) * invA;
    float rb = (co1 * sb + co2 * db) * invA;
    dstPx = packABGR(rr, rg, rb, ra);
}

static inline uint32_t sampleTextureNearest(const PspTexture *t, float u, float v)
{
    int ix = clampInt((int)floorf(u), 0, t->width - 1);
    int iy = clampInt((int)floorf(v), 0, t->height - 1);
    return rgba4444ToAbgr8888(t->pixels[iy * t->stride + ix]);
}

static void rgb2hsv(float r, float g, float b, float &h, float &s, float &v)
{
    float mx = std::max(r, std::max(g, b));
    float mn = std::min(r, std::min(g, b));
    float d = mx - mn;
    v = mx;
    s = (mx > 1e-6f) ? (d / mx) : 0.0f;
    if (d <= 1e-6f) { h = 0.0f; return; }
    if (mx == r)      h = fmodf((g - b) / d + 6.0f, 6.0f) / 6.0f;
    else if (mx == g) h = ((b - r) / d + 2.0f) / 6.0f;
    else              h = ((r - g) / d + 4.0f) / 6.0f;
}

static void hsv2rgb(float h, float s, float v, float &r, float &g, float &b)
{
    h = h - floorf(h);
    float f = h * 6.0f;
    int i = (int)floorf(f);
    float frac = f - i;
    float p = v * (1.0f - s);
    float q = v * (1.0f - s * frac);
    float t = v * (1.0f - s * (1.0f - frac));
    switch (i % 6)
    {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
}

static void cpuDrawQuadsToFbo(PspTexture *dst, const Vertex *verts, size_t quadCount)
{
    if (!dst || !dst->pixels) return;
    int clipX0 = 0, clipY0 = 0, clipX1 = dst->width, clipY1 = dst->height;
    if (s_scissorEnabled)
    {
        clipX0 = clampInt(s_scissorBox.x, 0, dst->width);
        clipY0 = clampInt(s_scissorBox.y, 0, dst->height);
        clipX1 = clampInt(s_scissorBox.x + s_scissorBox.w, 0, dst->width);
        clipY1 = clampInt(s_scissorBox.y + s_scissorBox.h, 0, dst->height);
    }
    if (clipX1 <= clipX0 || clipY1 <= clipY0) return;

    PspTexture *src = TEX::get(s_boundTex);

    for (size_t q = 0; q < quadCount; ++q)
    {
        const Vertex *v = verts + q * 4;
        float xMin = v[0].pos.x, xMax = v[0].pos.x;
        float yMin = v[0].pos.y, yMax = v[0].pos.y;
        for (int i = 1; i < 4; ++i)
        {
            xMin = std::min(xMin, v[i].pos.x);
            xMax = std::max(xMax, v[i].pos.x);
            yMin = std::min(yMin, v[i].pos.y);
            yMax = std::max(yMax, v[i].pos.y);
        }
        xMin += pspShader.translation.x;
        xMax += pspShader.translation.x;
        yMin += pspShader.translation.y;
        yMax += pspShader.translation.y;

        int dx0 = clampInt((int)floorf(xMin), clipX0, clipX1);
        int dy0 = clampInt((int)floorf(yMin), clipY0, clipY1);
        int dx1 = clampInt((int)ceilf(xMax), clipX0, clipX1);
        int dy1 = clampInt((int)ceilf(yMax), clipY0, clipY1);
        if (dx1 <= dx0 || dy1 <= dy0) continue;

        float dw = std::max(1e-5f, xMax - xMin);
        float dh = std::max(1e-5f, yMax - yMin);

        switch (pspShader.kind)
        {
        case PspShaderKind::FlatColor:
        {
            uint32_t col = packABGR(pspShader.color.x, pspShader.color.y, pspShader.color.z, pspShader.color.w);
            uint16_t col16 = abgr8888To4444(col);
            for (int y = dy0; y < dy1; ++y)
            {
                uint16_t *row = dst->pixels + y * dst->stride;
                if (!s_blendEnabled)
                {
                    for (int x = dx0; x < dx1; ++x) row[x] = col16;
                }
                else
                {
                    for (int x = dx0; x < dx1; ++x)
                    {
                        uint32_t dp = rgba4444ToAbgr8888(row[x]);
                        blendPixelRMXP(dp, col, 1.0f, false);
                        row[x] = abgr8888To4444(dp);
                    }
                }
            }
            break;
        }
        case PspShaderKind::SimpleColor:
        {
            /* Bilinear vertex color interpolation (gradientFillRect) */
            const Vec4 &cTL = v[0].color, &cTR = v[1].color, &cBR = v[2].color, &cBL = v[3].color;
            for (int y = dy0; y < dy1; ++y)
            {
                float ty = clamp01(((float)y + 0.5f - yMin) / dh);
                uint16_t *row = dst->pixels + y * dst->stride;
                for (int x = dx0; x < dx1; ++x)
                {
                    float tx = clamp01(((float)x + 0.5f - xMin) / dw);
                    Vec4 top = Vec4(cTL.x + (cTR.x - cTL.x) * tx, cTL.y + (cTR.y - cTL.y) * tx,
                                    cTL.z + (cTR.z - cTL.z) * tx, cTL.w + (cTR.w - cTL.w) * tx);
                    Vec4 bot = Vec4(cBL.x + (cBR.x - cBL.x) * tx, cBL.y + (cBR.y - cBL.y) * tx,
                                    cBL.z + (cBR.z - cBL.z) * tx, cBL.w + (cBR.w - cBL.w) * tx);
                    uint32_t col = packABGR(top.x + (bot.x - top.x) * ty, top.y + (bot.y - top.y) * ty,
                                            top.z + (bot.z - top.z) * ty, top.w + (bot.w - top.w) * ty);
                    if (!s_blendEnabled)
                    {
                        row[x] = abgr8888To4444(col);
                    }
                    else
                    {
                        uint32_t dp = rgba4444ToAbgr8888(row[x]);
                        blendPixelRMXP(dp, col, 1.0f, false);
                        row[x] = abgr8888To4444(dp);
                    }
                }
            }
            break;
        }
        case PspShaderKind::Blt:
        case PspShaderKind::KglSubtract:
        case PspShaderKind::Simple:
        case PspShaderKind::SimpleAlpha:
        case PspShaderKind::Plane:
        {
            if (!src || !src->pixels) break;
            bool isSub = (pspShader.kind == PspShaderKind::KglSubtract);
            bool isBlt = (pspShader.kind == PspShaderKind::Blt || isSub);
            bool isPlane = (pspShader.kind == PspShaderKind::Plane);
            float op = isBlt ? pspShader.opacity : (isPlane ? pspShader.opacity : 1.0f);
            bool hasTone = isPlane && (fabsf(pspShader.tone.x) > 1e-4f || fabsf(pspShader.tone.y) > 1e-4f ||
                                       fabsf(pspShader.tone.z) > 1e-4f || fabsf(pspShader.tone.w) > 1e-4f);
            bool keepDestAlpha = (s_blendSrcA == GL_ZERO && s_blendDstA == GL_ONE);
            float u0 = v[0].texPos.x, u1 = v[2].texPos.x;
            float v0 = v[0].texPos.y, v1 = v[2].texPos.y;
            PspTexture *origDst = isBlt ? TEX::get(pspShader.bltDestTex) : nullptr;

            for (int y = dy0; y < dy1; ++y)
            {
                float ty = ((float)y + 0.5f - yMin) / dh;
                float sv = v0 + (v1 - v0) * ty;
                uint16_t *drow = dst->pixels + y * dst->stride;
                for (int x = dx0; x < dx1; ++x)
                {
                    float tx = ((float)x + 0.5f - xMin) / dw;
                    float su = u0 + (u1 - u0) * tx;
                    uint32_t spx = sampleTextureNearest(src, su, sv);
                    if (isPlane)
                    {
                        float r = (spx & 0xFF) * (1.0f / 255.0f);
                        float g = ((spx >> 8) & 0xFF) * (1.0f / 255.0f);
                        float b = ((spx >> 16) & 0xFF) * (1.0f / 255.0f);
                        float a = ((spx >> 24) & 0xFF) * (1.0f / 255.0f);
                        if (hasTone)
                        {
                            float gray = r * 0.299f + g * 0.587f + b * 0.114f;
                            float gw = clamp01(pspShader.tone.w);
                            r = r + (gray - r) * gw + pspShader.tone.x;
                            g = g + (gray - g) * gw + pspShader.tone.y;
                            b = b + (gray - b) * gw + pspShader.tone.z;
                        }
                        if (!s_blendEnabled)
                            a *= op;
                        spx = packABGR(r, g, b, a);
                    }
                    if (isBlt && origDst && origDst->pixels)
                    {
                        int ox = clampInt(x - (int)floorf(xMin), 0, origDst->width - 1);
                        int oy = clampInt(y - (int)floorf(yMin), 0, origDst->height - 1);
                        uint32_t base = rgba4444ToAbgr8888(origDst->pixels[oy * origDst->stride + ox]);
                        blendPixelRMXP(base, spx, op, isSub);
                        drow[x] = abgr8888To4444(base);
                    }
                    else if (!s_blendEnabled)
                    {
                        drow[x] = abgr8888To4444(spx);
                    }
                    else if (keepDestAlpha)
                    {
                        uint32_t dp = rgba4444ToAbgr8888(drow[x]);
                        float sa = (((spx >> 24) & 0xFF) * (1.0f / 255.0f)) * op;
                        float sr = (spx & 0xFF) * (1.0f / 255.0f);
                        float sg = ((spx >> 8) & 0xFF) * (1.0f / 255.0f);
                        float sb = ((spx >> 16) & 0xFF) * (1.0f / 255.0f);
                        float dr = (dp & 0xFF) * (1.0f / 255.0f);
                        float dg = ((dp >> 8) & 0xFF) * (1.0f / 255.0f);
                        float db = ((dp >> 16) & 0xFF) * (1.0f / 255.0f);
                        float da = ((dp >> 24) & 0xFF) * (1.0f / 255.0f);
                        float inv = 1.0f - sa;
                        uint32_t out = packABGR(sr * sa + dr * inv, sg * sa + dg * inv, sb * sa + db * inv, da);
                        drow[x] = abgr8888To4444(out);
                    }
                    else
                    {
                        uint32_t dp = rgba4444ToAbgr8888(drow[x]);
                        blendPixelRMXP(dp, spx, op, isSub);
                        drow[x] = abgr8888To4444(dp);
                    }
                }
            }
            break;
        }
        case PspShaderKind::Hue:
        {
            if (!src || !src->pixels) break;
            float u0 = v[0].texPos.x, u1 = v[2].texPos.x;
            float v0 = v[0].texPos.y, v1 = v[2].texPos.y;
            for (int y = dy0; y < dy1; ++y)
            {
                float ty = ((float)y + 0.5f - yMin) / dh;
                float sv = v0 + (v1 - v0) * ty;
                uint16_t *drow = dst->pixels + y * dst->stride;
                for (int x = dx0; x < dx1; ++x)
                {
                    float tx = ((float)x + 0.5f - xMin) / dw;
                    float su = u0 + (u1 - u0) * tx;
                    uint32_t px = sampleTextureNearest(src, su, sv);
                    float r = (px & 0xFF) * (1.0f / 255.0f);
                    float g = ((px >> 8) & 0xFF) * (1.0f / 255.0f);
                    float b = ((px >> 16) & 0xFF) * (1.0f / 255.0f);
                    float h, s, val;
                    rgb2hsv(r, g, b, h, s, val);
                    hsv2rgb(h + pspShader.hueAdjust, s, val, r, g, b);
                    uint32_t out = (px & 0xFF000000u) | (packABGR(r, g, b, 0.0f) & 0x00FFFFFFu);
                    drow[x] = abgr8888To4444(out);
                }
            }
            break;
        }
        case PspShaderKind::BlurH:
        case PspShaderKind::BlurV:
        {
            if (!src || !src->pixels) break;
            bool horiz = (pspShader.kind == PspShaderKind::BlurH);
            for (int y = dy0; y < dy1; ++y)
            {
                uint16_t *drow = dst->pixels + y * dst->stride;
                for (int x = dx0; x < dx1; ++x)
                {
                    int rSum = 0, gSum = 0, bSum = 0, aSum = 0;
                    for (int k = -1; k <= 1; ++k)
                    {
                        int sx = clampInt(x + (horiz ? k : 0), 0, src->width - 1);
                        int sy = clampInt(y + (horiz ? 0 : k), 0, src->height - 1);
                        uint32_t p = rgba4444ToAbgr8888(src->pixels[sy * src->stride + sx]);
                        rSum += (p & 0xFF);
                        gSum += ((p >> 8) & 0xFF);
                        bSum += ((p >> 16) & 0xFF);
                        aSum += ((p >> 24) & 0xFF);
                    }
                    uint32_t out = ((uint32_t)(aSum / 3) << 24) | ((uint32_t)(bSum / 3) << 16)
                                 | ((uint32_t)(gSum / 3) << 8)  | ((uint32_t)(rSum / 3));
                    drow[x] = abgr8888To4444(out);
                }
            }
            break;
        }
        default:
            /* Copy source if present */
            if (src && src->pixels)
            {
                float u0 = v[0].texPos.x, u1 = v[2].texPos.x;
                float v0 = v[0].texPos.y, v1 = v[2].texPos.y;
                for (int y = dy0; y < dy1; ++y)
                {
                    float ty = ((float)y + 0.5f - yMin) / dh;
                    float sv = v0 + (v1 - v0) * ty;
                    uint16_t *drow = dst->pixels + y * dst->stride;
                    for (int x = dx0; x < dx1; ++x)
                    {
                        float tx = ((float)x + 0.5f - xMin) / dw;
                        float su = u0 + (u1 - u0) * tx;
                        drow[x] = abgr8888To4444(sampleTextureNearest(src, su, sv));
                    }
                }
            }
            break;
        }
    }
    dst->dirty = true;
}

/* ---- PSP GE Hardware Quad Submission (FBO == 0) ----------------------- */
struct GeTexVert
{
    float u, v;
    uint32_t color;
    float x, y, z;
};

struct GeColVert
{
    uint32_t color;
    float x, y, z;
};

static std::vector<GeTexVert> s_texBatch;
static PspTexture *s_batchTex = nullptr;
static int s_batchBaseX = -1, s_batchBaseY = -1, s_batchWinW = -1, s_batchWinH = -1;

static void bindGeTextureWindow(PspTexture *tex, int baseX, int baseY, int winW, int winH)
{
    bool needsFlush = false;
    if (tex->dirty)
    {
        sceKernelDcacheWritebackRange(tex->pixels, (size_t)tex->stride * (size_t)tex->allocHeight * sizeof(uint16_t));
        tex->dirty = false;
        needsFlush = true;
    }
    if (!needsFlush && s_geBoundTex == tex && s_geBoundBaseX == baseX && s_geBoundBaseY == baseY &&
        s_geBoundWinW == winW && s_geBoundWinH == winH)
    {
        return;
    }
    sceGuTexMode(GU_PSM_4444, 0, 0, 0);
    sceGuTexImage(0, winW, winH, tex->stride, tex->pixels + baseY * tex->stride + baseX);
    if (needsFlush)
        sceGuTexFlush();
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    int filt = tex->smooth ? GU_LINEAR : GU_NEAREST;
    sceGuTexFilter(filt, filt);
    int wrap = tex->repeat ? GU_REPEAT : GU_CLAMP;
    sceGuTexWrap(wrap, wrap);

    s_geBoundTex = tex;
    s_geBoundBaseX = baseX;
    s_geBoundBaseY = baseY;
    s_geBoundWinW = winW;
    s_geBoundWinH = winH;
}

static void flushGeTexBatch()
{
    if (s_texBatch.empty() || !s_batchTex)
    {
        s_texBatch.clear();
        return;
    }
    bindGeTextureWindow(s_batchTex, s_batchBaseX, s_batchBaseY, s_batchWinW, s_batchWinH);
    size_t n = s_texBatch.size();
    GeTexVert *gv = (GeTexVert *)sceGuGetMemory(n * sizeof(GeTexVert));
    memcpy(gv, s_texBatch.data(), n * sizeof(GeTexVert));
    sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, (int)n, 0, gv);
    s_texBatch.clear();
}

struct ScreenQuadVert
{
    float x, y;
    float u, v;
    uint32_t col;
};

static ScreenQuadVert lerpVert(const ScreenQuadVert &a, const ScreenQuadVert &b)
{
    ScreenQuadVert r;
    r.x = 0.5f * (a.x + b.x);
    r.y = 0.5f * (a.y + b.y);
    r.u = 0.5f * (a.u + b.u);
    r.v = 0.5f * (a.v + b.v);
    r.col = a.col;
    return r;
}

static void submitGeTexturedQuad(PspTexture *tex, const ScreenQuadVert q[4], int depth = 0)
{
    float uMin = q[0].u, uMax = q[0].u;
    float vMin = q[0].v, vMax = q[0].v;
    for (int i = 1; i < 4; ++i)
    {
        if (q[i].u < uMin) uMin = q[i].u;
        if (q[i].u > uMax) uMax = q[i].u;
        if (q[i].v < vMin) vMin = q[i].v;
        if (q[i].v > vMax) vMax = q[i].v;
    }

    /* Split recursively if UV span exceeds GE's 512x512 hardware texture limit */
    if (depth < 4 && (uMax - uMin > 508.0f || vMax - vMin > 508.0f))
    {
        if (uMax - uMin >= vMax - vMin)
        {
            ScreenQuadVert topM = lerpVert(q[0], q[1]);
            ScreenQuadVert botM = lerpVert(q[3], q[2]);
            ScreenQuadVert leftQ[4]  = { q[0], topM, botM, q[3] };
            ScreenQuadVert rightQ[4] = { topM, q[1], q[2], botM };
            submitGeTexturedQuad(tex, leftQ, depth + 1);
            submitGeTexturedQuad(tex, rightQ, depth + 1);
        }
        else
        {
            ScreenQuadVert leftM  = lerpVert(q[0], q[3]);
            ScreenQuadVert rightM = lerpVert(q[1], q[2]);
            ScreenQuadVert topQ[4] = { q[0], q[1], rightM, leftM };
            ScreenQuadVert botQ[4] = { leftM, rightM, q[2], q[3] };
            submitGeTexturedQuad(tex, topQ, depth + 1);
            submitGeTexturedQuad(tex, botQ, depth + 1);
        }
        return;
    }

    /* Quantize into 512x512 windows so adjacent tiles/quads share one GE texture bind & batch */
    int baseX = 0, baseY = 0, winW = 512, winH = 512;
    if (tex->width <= 512 && uMin >= 0.0f && uMax <= 512.0f)
    {
        baseX = 0;
        winW = nextPow2(tex->width);
    }
    else
    {
        int qx = std::max(0, ((int)floorf(uMin) / 512) * 512);
        if ((int)ceilf(uMax) - qx <= 512)
        {
            baseX = qx;
            winW = std::min(512, nextPow2(std::max(1, tex->width - baseX)));
        }
        else
        {
            baseX = clampInt(((int)floorf(uMin)) & ~7, 0, std::max(0, tex->width - 1));
            winW = nextPow2(std::max(1, (int)ceilf(uMax) - baseX));
        }
    }

    if (tex->height <= 512 && vMin >= 0.0f && vMax <= 512.0f)
    {
        baseY = 0;
        winH = nextPow2(tex->height);
    }
    else
    {
        int qy = std::max(0, ((int)floorf(vMin) / 512) * 512);
        if ((int)ceilf(vMax) - qy <= 512)
        {
            baseY = qy;
            winH = std::min(512, nextPow2(std::max(1, tex->height - baseY)));
        }
        else
        {
            baseY = clampInt((int)floorf(vMin), 0, std::max(0, tex->height - 1));
            winH = nextPow2(std::max(1, (int)ceilf(vMax) - baseY));
        }
    }

    if (!s_texBatch.empty() &&
        (s_batchTex != tex || s_batchBaseX != baseX || s_batchBaseY != baseY ||
         s_batchWinW != winW || s_batchWinH != winH || s_texBatch.size() >= 256 * 6))
    {
        flushGeTexBatch();
    }

    s_batchTex = tex;
    s_batchBaseX = baseX;
    s_batchBaseY = baseY;
    s_batchWinW = winW;
    s_batchWinH = winH;

    static const int idx[6] = { 0, 1, 2, 2, 3, 0 };
    for (int i = 0; i < 6; ++i)
    {
        const ScreenQuadVert &sv = q[idx[i]];
        GeTexVert gv;
        gv.u = sv.u - (float)baseX;
        gv.v = sv.v - (float)baseY;
        gv.color = sv.col;
        gv.x = sv.x;
        gv.y = sv.y;
        gv.z = 0.0f;
        s_texBatch.push_back(gv);
    }
}

static void transformVertexPos(float px, float py, float &outX, float &outY)
{
    float gx, gy;
    if (pspShader.hasMatrix)
    {
        const float *m = pspShader.spriteMat;
        gx = m[0] * px + m[4] * py + m[12];
        gy = m[1] * px + m[5] * py + m[13];
    }
    else
    {
        gx = px + (float)pspShader.translation.x;
        gy = py + (float)pspShader.translation.y;
    }
    outX = s_offX + gx * s_scaleX;
    outY = s_offY + gy * s_scaleY;
}

static void adjustTilemapUV(float &u, float &v)
{
    if (pspShader.kind == PspShaderKind::Tilemap)
    {
        const float autotileH = 128.0f;
        const float atAreaW = 96.0f;
        const float atAreaH = 128.0f * 7.0f;
        if (u <= atAreaW && v <= atAreaH)
        {
            int atIndex = clampInt((int)(v / autotileH), 0, 6);
            int fc = pspShader.atFrames[atIndex];
            int frame = (fc > 0) ? (pspShader.aniIndex % fc) : 0;
            int row = frame / 8;
            int col = frame - 8 * row;
            u += 96.0f * (float)col;
            v += 32.0f * (float)row;
        }
    }
    else if (pspShader.kind == PspShaderKind::TilemapVX)
    {
        if (u <= 9.0f * 32.0f && v <= 12.0f * 32.0f)
            u += pspShader.aniOffset.x;
        else if (u >= 12.0f * 32.0f && u <= 16.0f * 32.0f && v <= 12.0f * 32.0f)
            v += pspShader.aniOffset.y;
    }
    else if (pspShader.kind == PspShaderKind::Simple)
    {
        u += (float)pspShader.texOffsetX;
    }
}

template<typename VertT>
static void pspDrawQuadsImpl(const VertT *verts, size_t quadCount, bool hasVertColor)
{
    if (quadCount == 0) return;

    /* Offscreen FBO target -> CPU RAM path */
    if (FBO::boundFramebufferID.gl != 0)
    {
        PspTexture *dst = FBO::getTarget(FBO::boundFramebufferID);
        if (!dst) return;
        if (hasVertColor)
        {
            cpuDrawQuadsToFbo(dst, reinterpret_cast<const Vertex *>(verts), quadCount);
        }
        else
        {
            std::vector<Vertex> tmp(quadCount * 4);
            const SVertex *sv = reinterpret_cast<const SVertex *>(verts);
            for (size_t i = 0; i < quadCount * 4; ++i)
            {
                tmp[i].pos = sv[i].pos;
                tmp[i].texPos = sv[i].texPos;
                tmp[i].color = Vec4(1, 1, 1, 1);
            }
            cpuDrawQuadsToFbo(dst, tmp.data(), quadCount);
        }
        return;
    }

    /* Screen target (FBO == 0) -> PSP GE hardware path */
    if (!s_inFrame)
        pspGeBeginFrame();

    applyGeScissor();
    applyGeBlend();

    /* Transitions: SimpleTrans / Trans */
    if (pspShader.kind == PspShaderKind::SimpleTrans || pspShader.kind == PspShaderKind::Trans)
    {
        PspTexture *frozen = TEX::get(pspShader.frozenSceneTex);
        PspTexture *curr   = TEX::get(pspShader.currentSceneTex);
        sceGuEnable(GU_TEXTURE_2D);
        float p = clamp01(pspShader.prog);
        for (size_t q = 0; q < quadCount; ++q)
        {
            ScreenQuadVert sq[4];
            for (int i = 0; i < 4; ++i)
            {
                const VertT &v = verts[q * 4 + i];
                transformVertexPos(v.pos.x, v.pos.y, sq[i].x, sq[i].y);
                sq[i].u = v.texPos.x;
                sq[i].v = v.texPos.y;
                sq[i].col = 0xFFFFFFFFu;
            }
            if (frozen && frozen->pixels)
            {
                sceGuDisable(GU_BLEND);
                submitGeTexturedQuad(frozen, sq);
                flushGeTexBatch();
            }
            if (curr && curr->pixels)
            {
                sceGuEnable(GU_BLEND);
                sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
                uint32_t c = packABGR(1.0f, 1.0f, 1.0f, p);
                for (int i = 0; i < 4; ++i) sq[i].col = c;
                submitGeTexturedQuad(curr, sq);
                flushGeTexBatch();
            }
        }
        applyGeBlend();
        return;
    }

    /* Untextured flat / vertex-colored shaders */
    if (pspShader.kind == PspShaderKind::FlatColor ||
        pspShader.kind == PspShaderKind::SimpleColor ||
        pspShader.kind == PspShaderKind::FlashMap)
    {
        sceGuDisable(GU_TEXTURE_2D);
        GeColVert *gv = (GeColVert *)sceGuGetMemory(quadCount * 6 * sizeof(GeColVert));
        static const int idx[6] = { 0, 1, 2, 2, 3, 0 };
        uint32_t flatCol = packABGR(pspShader.color.x, pspShader.color.y, pspShader.color.z, pspShader.color.w);
        for (size_t q = 0; q < quadCount; ++q)
        {
            for (int i = 0; i < 6; ++i)
            {
                const VertT &v = verts[q * 4 + idx[i]];
                float sx, sy;
                transformVertexPos(v.pos.x, v.pos.y, sx, sy);
                uint32_t col = flatCol;
                if (pspShader.kind == PspShaderKind::SimpleColor && hasVertColor)
                {
                    const Vertex &cv = reinterpret_cast<const Vertex &>(v);
                    col = packABGR(cv.color.x, cv.color.y, cv.color.z, cv.color.w);
                }
                else if (pspShader.kind == PspShaderKind::FlashMap && hasVertColor)
                {
                    const Vertex &cv = reinterpret_cast<const Vertex &>(v);
                    col = packABGR(cv.color.x, cv.color.y, cv.color.z, cv.color.w * pspShader.alpha);
                }
                gv[q * 6 + i] = { col, sx, sy, 0.0f };
            }
        }
        sceGuDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                       (int)(quadCount * 6), 0, gv);
        return;
    }

    /* Textured shaders */
    PspTexture *tex = TEX::get(s_boundTex);
    if (!tex || !tex->pixels) return;

    sceGuEnable(GU_TEXTURE_2D);

    float baseAlpha = 1.0f;
    if (pspShader.kind == PspShaderKind::Sprite ||
        pspShader.kind == PspShaderKind::Plane ||
        pspShader.kind == PspShaderKind::Tilemap)
    {
        baseAlpha = pspShader.opacity;
    }
    else if (pspShader.kind == PspShaderKind::AlphaSprite)
    {
        baseAlpha = pspShader.alpha;
    }

    /* Negative tone darkening folds cleanly into vertex RGB modulation */
    float modR = 1.0f, modG = 1.0f, modB = 1.0f;
    if (pspShader.kind == PspShaderKind::Sprite ||
        pspShader.kind == PspShaderKind::Plane ||
        pspShader.kind == PspShaderKind::Tilemap)
    {
        if (pspShader.tone.x < 0.0f) modR = clamp01(1.0f + pspShader.tone.x);
        if (pspShader.tone.y < 0.0f) modG = clamp01(1.0f + pspShader.tone.y);
        if (pspShader.tone.z < 0.0f) modB = clamp01(1.0f + pspShader.tone.z);
        if (pspShader.color.w > 0.001f)
        {
            float ca = clamp01(pspShader.color.w);
            modR = modR * (1.0f - ca) + pspShader.color.x * ca;
            modG = modG * (1.0f - ca) + pspShader.color.y * ca;
            modB = modB * (1.0f - ca) + pspShader.color.z * ca;
        }
    }

    for (size_t q = 0; q < quadCount; ++q)
    {
        ScreenQuadVert sq[4];
        for (int i = 0; i < 4; ++i)
        {
            const VertT &v = verts[q * 4 + i];
            transformVertexPos(v.pos.x, v.pos.y, sq[i].x, sq[i].y);
            float u = v.texPos.x;
            float vv = v.texPos.y;
            adjustTilemapUV(u, vv);
            sq[i].u = u;
            sq[i].v = vv;

            float a = baseAlpha;
            if (pspShader.kind == PspShaderKind::SimpleAlpha && hasVertColor)
                a *= reinterpret_cast<const Vertex &>(v).color.w;
            sq[i].col = packABGR(modR, modG, modB, a);
        }
        submitGeTexturedQuad(tex, sq);

        /* Additive flash / positive tone pass when bright */
        if ((pspShader.kind == PspShaderKind::Sprite ||
             pspShader.kind == PspShaderKind::Plane ||
             pspShader.kind == PspShaderKind::Tilemap) &&
            (pspShader.color.w > 0.05f || pspShader.tone.x > 0.05f ||
             pspShader.tone.y > 0.05f || pspShader.tone.z > 0.05f))
        {
            float addR = clamp01(std::max(0.0f, pspShader.tone.x) + pspShader.color.x * pspShader.color.w);
            float addG = clamp01(std::max(0.0f, pspShader.tone.y) + pspShader.color.y * pspShader.color.w);
            float addB = clamp01(std::max(0.0f, pspShader.tone.z) + pspShader.color.z * pspShader.color.w);
            if (addR > 0.05f || addG > 0.05f || addB > 0.05f)
            {
                flushGeTexBatch();
                sceGuEnable(GU_BLEND);
                sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFFFFu);
                uint32_t c = packABGR(addR, addG, addB, baseAlpha);
                for (int i = 0; i < 4; ++i) sq[i].col = c;
                submitGeTexturedQuad(tex, sq);
                flushGeTexBatch();
                applyGeBlend();
            }
        }
    }
    flushGeTexBatch();
}

void pspDrawVertexQuads(const Vertex *verts, size_t quadCount)
{
    pspDrawQuadsImpl<Vertex>(verts, quadCount, true);
}

void pspDrawSVertexQuads(const SVertex *verts, size_t quadCount)
{
    pspDrawQuadsImpl<SVertex>(verts, quadCount, false);
}

/* ---- GLMeta implementation -------------------------------------------- */
namespace GLMeta
{
    static TEXFBO *s_blitDst = nullptr;
    static TEXFBO *s_blitSrc = nullptr;
    static bool s_blitToScreen = false;

    void subRectImageUpload(GLint srcW, GLint srcX, GLint srcY,
                            GLint dstX, GLint dstY, GLsizei dstW, GLsizei dstH,
                            SDL_Surface *src, GLenum format)
    {
        if (!src || !src->pixels || dstW <= 0 || dstH <= 0) return;
        PspTexture *t = TEX::get(TEX::currentBound());
        if (!t || !t->pixels) return;
        const uint8_t *base = (const uint8_t *)src->pixels;
        int bpp = src->format ? src->format->BytesPerPixel : 4;
        int pitch = src->pitch > 0 ? src->pitch : srcW * bpp;
        for (int row = 0; row < dstH; ++row)
        {
            int sy = srcY + row;
            int dy = dstY + row;
            if (sy < 0 || sy >= src->h || dy < 0 || dy >= t->height) continue;
            int sx0 = clampInt(srcX, 0, src->w);
            int dx0 = dstX + (sx0 - srcX);
            int copyW = std::min(dstW - (sx0 - srcX), std::min(src->w - sx0, t->width - dx0));
            if (copyW <= 0 || dx0 < 0) continue;
            const uint8_t *sp = base + sy * pitch + sx0 * bpp;
            uint16_t *dp = t->pixels + dy * t->stride + dx0;
            if (format == GL_RGBA && bpp == 4)
            {
                const uint32_t *sp32 = (const uint32_t *)sp;
                for (int x = 0; x < copyW; ++x)
                    dp[x] = abgr8888To4444(sp32[x]);
            }
            else if (bpp == 4)
            {
                const uint32_t *sp32 = (const uint32_t *)sp;
                for (int x = 0; x < copyW; ++x)
                {
                    uint32_t p = sp32[x];
                    p = (p & 0xFF00FF00u) | ((p & 0x00FF0000u) >> 16) | ((p & 0x000000FFu) << 16);
                    dp[x] = abgr8888To4444(p);
                }
            }
        }
        t->dirty = true;
    }

    static const VAO *s_boundVao = nullptr;

    void subRectImageEnd() {}

    void vaoInit(VAO &vao, bool keepBound)
    {
        vao.nativeVAO = 0;
        if (keepBound)
            vaoBind(vao);
    }
    void vaoFini(VAO &vao)
    {
        if (s_boundVao == &vao)
            s_boundVao = nullptr;
    }
    void vaoBind(VAO &vao)
    {
        s_boundVao = &vao;
        VBO::bind(vao.vbo);
        IBO::bind(vao.ibo);
    }
    void vaoUnbind(VAO &)
    {
        s_boundVao = nullptr;
    }

    int blitScaleIsSpecial(TEXFBO &, bool, const IntRect &targetRect, TEXFBO &, const IntRect &sourceRect)
    {
        if (targetRect.w == sourceRect.w && targetRect.h == sourceRect.h) return SameScale;
        if (targetRect.w < sourceRect.w && targetRect.h < sourceRect.h) return DownScale;
        return UpScale;
    }

    int smoothScalingMethod(int) { return NearestNeighbor; }

    void blitBegin(TEXFBO &target, bool, int)
    {
        s_blitDst = &target;
        s_blitToScreen = false;
    }

    void blitBeginScreen(const Vec2i &, int)
    {
        s_blitDst = nullptr;
        s_blitToScreen = true;
    }

    void blitSource(TEXFBO &source, int)
    {
        s_blitSrc = &source;
    }

    void blitRectangle(const IntRect &src, const Vec2i &dstPos)
    {
        blitRectangle(src, IntRect(dstPos.x, dstPos.y, src.w, src.h), false);
    }

    void blitRectangle(const IntRect &srcRect, const IntRect &dstRect, bool smooth)
    {
        if (!s_blitSrc) return;
        PspTexture *src = TEX::get(s_blitSrc->tex);
        if (!src || !src->pixels) return;

        if (s_blitToScreen)
        {
            FBO::ID prev = FBO::boundFramebufferID;
            FBO::bind(FBO::ID(0));
            TEX::ID prevTex = TEX::currentBound();
            TEX::bind(s_blitSrc->tex);
            bool prevSmooth = src->smooth;
            src->smooth = smooth;
            SimpleShader &sh = shState->shaders().simple;
            sh.bind();
            Quad q;
            q.setTexPosRect(FloatRect(srcRect), FloatRect(dstRect));
            q.draw();
            src->smooth = prevSmooth;
            TEX::bind(prevTex);
            FBO::bind(prev);
            return;
        }

        if (!s_blitDst) return;
        PspTexture *dst = TEX::get(s_blitDst->tex);
        if (!dst || !dst->pixels) return;

        int dx0 = clampInt(dstRect.x, 0, dst->width);
        int dy0 = clampInt(dstRect.y, 0, dst->height);
        int dx1 = clampInt(dstRect.x + dstRect.w, 0, dst->width);
        int dy1 = clampInt(dstRect.y + dstRect.h, 0, dst->height);
        if (s_scissorEnabled)
        {
            dx0 = std::max(dx0, clampInt(s_scissorBox.x, 0, dst->width));
            dy0 = std::max(dy0, clampInt(s_scissorBox.y, 0, dst->height));
            dx1 = std::min(dx1, clampInt(s_scissorBox.x + s_scissorBox.w, 0, dst->width));
            dy1 = std::min(dy1, clampInt(s_scissorBox.y + s_scissorBox.h, 0, dst->height));
        }
        if (dx1 <= dx0 || dy1 <= dy0) return;

        if (srcRect.w == dstRect.w && srcRect.h == dstRect.h)
        {
            /* Fast 1:1 row copy */
            for (int y = dy0; y < dy1; ++y)
            {
                int sy = srcRect.y + (y - dstRect.y);
                if (sy < 0 || sy >= src->height) continue;
                int rowDx0 = dx0;
                int sx = srcRect.x + (rowDx0 - dstRect.x);
                int w = dx1 - rowDx0;
                if (sx < 0) { w += sx; rowDx0 -= sx; sx = 0; }
                if (sx + w > src->width) w = src->width - sx;
                if (w > 0)
                    memcpy(dst->pixels + y * dst->stride + rowDx0, src->pixels + sy * src->stride + sx, (size_t)w * sizeof(uint16_t));
            }
        }
        else
        {
            float sxScale = (float)srcRect.w / (float)std::max(1, dstRect.w);
            float syScale = (float)srcRect.h / (float)std::max(1, dstRect.h);
            for (int y = dy0; y < dy1; ++y)
            {
                int sy = clampInt(srcRect.y + (int)((y - dstRect.y) * syScale), 0, src->height - 1);
                const uint16_t *srow = src->pixels + sy * src->stride;
                uint16_t *drow = dst->pixels + y * dst->stride;
                for (int x = dx0; x < dx1; ++x)
                {
                    int sx = clampInt(srcRect.x + (int)((x - dstRect.x) * sxScale), 0, src->width - 1);
                    drow[x] = srow[sx];
                }
            }
        }
        dst->dirty = true;
    }

    void blitEnd()
    {
        s_blitDst = nullptr;
        s_blitSrc = nullptr;
        s_blitToScreen = false;
    }
}

/* ---- GLFunctions table callbacks -------------------------------------- */
static GLenum pspGetError() { return 0; }
static void pspClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a) { s_clearColor = Vec4(r, g, b, a); }
static void pspClear(GLbitfield) { FBO::clear(); }
static const GLubyte *pspGetString(GLenum name)
{
    switch (name)
    {
    case GL_VENDOR:   return (const GLubyte *)"Sony PSP";
    case GL_RENDERER: return (const GLubyte *)"PSP GE (sceGu)";
    case GL_VERSION:  return (const GLubyte *)"PSP-GE 1.0";
    case GL_SHADING_LANGUAGE_VERSION: return (const GLubyte *)"Fixed-Function GE";
    default:          return (const GLubyte *)"";
    }
}
static void pspGetIntegerv(GLenum pname, GLint *params)
{
    if (!params) return;
    if (pname == GL_MAX_TEXTURE_SIZE) *params = 2048;
    else *params = 0;
}
static void pspPixelStorei(GLenum, GLint) {}
static void pspReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum, GLvoid *pixels)
{
    if (!pixels || w <= 0 || h <= 0) return;
    if (FBO::boundFramebufferID.gl == 0)
    {
        pspGeCaptureScreen((uint32_t *)pixels, w, h);
        return;
    }
    PspTexture *t = FBO::getTarget(FBO::boundFramebufferID);
    if (!t || !t->pixels) return;
    uint32_t *dst = (uint32_t *)pixels;
    for (int row = 0; row < h; ++row)
    {
        int sy = clampInt(y + row, 0, t->height - 1);
        for (int col = 0; col < w; ++col)
        {
            int sx = clampInt(x + col, 0, t->width - 1);
            uint32_t p = rgba4444ToAbgr8888(t->pixels[sy * t->stride + sx]);
            if (format == GL_BGRA)
                p = (p & 0xFF00FF00u) | ((p & 0x00FF0000u) >> 16) | ((p & 0x000000FFu) << 16);
            dst[row * w + col] = p;
        }
    }
}
static void pspEnable(GLenum cap)
{
    if (cap == GL_BLEND) { s_blendEnabled = true; applyGeBlend(); }
    else if (cap == GL_SCISSOR_TEST) { s_scissorEnabled = true; applyGeScissor(); }
}
static void pspDisable(GLenum cap)
{
    if (cap == GL_BLEND) { s_blendEnabled = false; applyGeBlend(); }
    else if (cap == GL_SCISSOR_TEST) { s_scissorEnabled = false; applyGeScissor(); }
}
static void pspScissor(GLint x, GLint y, GLsizei w, GLsizei h)
{
    s_scissorBox = IntRect(x, y, w, h);
    applyGeScissor();
}
static void pspViewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    s_viewport = IntRect(x, y, w, h);
}
static void pspBlendFunc(GLenum s, GLenum d)
{
    s_blendSrc = s; s_blendDst = d;
    s_blendSrcA = s; s_blendDstA = d;
    applyGeBlend();
}
static void pspBlendFuncSeparate(GLenum sRGB, GLenum dRGB, GLenum sA, GLenum dA)
{
    s_blendSrc = sRGB; s_blendDst = dRGB;
    s_blendSrcA = sA; s_blendDstA = dA;
    applyGeBlend();
}
static void pspBlendEquation(GLenum mode)
{
    s_blendEq = mode;
    applyGeBlend();
}
static void pspDrawElements(GLenum mode, GLsizei count, GLenum type, const GLvoid *indices)
{
    if (mode != GL_TRIANGLES || count <= 0) return;
    GLuint vboId = GLMeta::s_boundVao ? GLMeta::s_boundVao->vbo.gl : s_boundVbo;
    auto it = s_buffers.find(vboId);
    if (it == s_buffers.end() || it->second.empty()) return;

    size_t idxSize = (type == GL_UNSIGNED_SHORT) ? 2 : 4;
    size_t firstIdx = (size_t)(uintptr_t)indices / idxSize;
    size_t firstQuad = firstIdx / 6;
    size_t quadCount = (size_t)count / 6;
    if (quadCount == 0) return;

    GLsizei vertSize = (GLMeta::s_boundVao && GLMeta::s_boundVao->vertSize > 0)
        ? GLMeta::s_boundVao->vertSize : (GLsizei)sizeof(SVertex);

    size_t totalVerts = it->second.size() / (size_t)vertSize;
    size_t startVert = firstQuad * 4;
    if (startVert >= totalVerts) return;
    size_t maxQuads = (totalVerts - startVert) / 4;
    if (quadCount > maxQuads) quadCount = maxQuads;
    if (quadCount == 0) return;

    const uint8_t *base = it->second.data() + startVert * (size_t)vertSize;
    if (vertSize == (GLsizei)sizeof(Vertex))
        pspDrawVertexQuads(reinterpret_cast<const Vertex *>(base), quadCount);
    else if (vertSize == (GLsizei)sizeof(SVertex))
        pspDrawSVertexQuads(reinterpret_cast<const SVertex *>(base), quadCount);
}

void initGLFunctions()
{
    gl.glsles = false;
    gl.unpack_subimage = false;
    gl.npot_repeat = false;
    gl.GetError = pspGetError;
    gl.ClearColor = pspClearColor;
    gl.Clear = pspClear;
    gl.GetString = pspGetString;
    gl.GetIntegerv = pspGetIntegerv;
    gl.PixelStorei = pspPixelStorei;
    gl.ReadPixels = pspReadPixels;
    gl.Enable = pspEnable;
    gl.Disable = pspDisable;
    gl.Scissor = pspScissor;
    gl.Viewport = pspViewport;
    gl.BlendFunc = pspBlendFunc;
    gl.BlendFuncSeparate = pspBlendFuncSeparate;
    gl.BlendEquation = pspBlendEquation;
    gl.DrawElements = pspDrawElements;
    gl.BlitFramebuffer = nullptr;
    gl.ReleaseShaderCompiler = nullptr;
    gl.StringMarker = nullptr;

    pspGeInit();
}
