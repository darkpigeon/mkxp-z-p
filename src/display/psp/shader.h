/*
 * PSP GE graphics backend - shader state tracker replacing GLSL shaders.
 * Drop-in replacement for src/display/gl/shader.h.
 */
#ifndef SHADER_H
#define SHADER_H

#include "etc-internal.h"
#include "gl-util.h"
#include "glstate.h"

#include <string>

class ShaderNoConstructTag {};

enum class PspShaderKind
{
    None,
    FlatColor,
    Simple,
    SimpleColor,
    SimpleAlpha,
    SimpleSprite,
    AlphaSprite,
    Sprite,
    Plane,
    Gray,
    Tilemap,
    TilemapVX,
    FlashMap,
    Trans,
    SimpleTrans,
    Hue,
    Blt,
    SimpleMatrix,
    BlurH,
    BlurV,
    KglInvert,
    KglCompressAlpha,
    KglSubtract,
    KglShadowH,
    KglShadowV
};

struct PspShaderState
{
    PspShaderKind kind = PspShaderKind::None;
    Vec2i texSize = Vec2i(1, 1);
    Vec2i translation = Vec2i(0, 0);
    int texOffsetX = 0;

    Vec4 color = Vec4(0, 0, 0, 0);
    Vec4 tone = Vec4(0, 0, 0, 0);
    Vec4 flash = Vec4(0, 0, 0, 0);
    float opacity = 1.0f;
    float alpha = 1.0f;
    float gray = 0.0f;
    float hueAdjust = 0.0f;
    float prog = 0.0f;
    float vague = 0.0f;

    float spriteMat[16] = {
        1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1
    };
    bool hasMatrix = false;

    /* Sprite bush / pattern / invert */
    bool bushY = false;
    bool bushUnder = false;
    float bushSlope = 0.0f;
    float bushIntercept = 0.0f;
    float bushOpacity = 1.0f;
    TEX::ID patternTex = TEX::ID(0);
    Vec2 patternDims = Vec2(1, 1);
    int patternBlendType = 0;
    bool patternTile = false;
    bool renderPattern = false;
    float patternOpacity = 1.0f;
    Vec2 patternScroll = Vec2(0, 0);
    Vec2 patternZoom = Vec2(1, 1);
    bool invert = false;

    /* Tilemap */
    int aniIndex = 0;
    int atFrames[7] = {1,1,1,1,1,1,1};
    Vec2 aniOffset = Vec2(0, 0);

    /* Transitions */
    TEX::ID currentSceneTex = TEX::ID(0);
    TEX::ID frozenSceneTex = TEX::ID(0);
    TEX::ID transMapTex = TEX::ID(0);

    /* BltShader */
    TEX::ID bltDestTex = TEX::ID(0);
    FloatRect bltSubRect = FloatRect(0, 0, 1, 1);
};

extern PspShaderState pspShader;

class Shader
{
public:
    void bind();
    static void unbind();

    enum Attribute
    {
        Position = 0,
        TexCoord = 1,
        Color = 2
    };

    static std::string &commonHeader();

protected:
    Shader(PspShaderKind k = PspShaderKind::None) : kind(k) {}
    ~Shader() {}

    PspShaderKind kind;
};

class ShaderBase : public Shader
{
public:
    struct GLProjMat : public GLProperty<Vec2i>
    {
    private:
        void apply(const Vec2i &) {}
        friend class ShaderBase;
    };

    GLProjMat projMat;

    void applyViewportProj();
    void setTexSize(const Vec2i &value);
    void setTranslation(const Vec2i &value);

protected:
    ShaderBase(PspShaderKind k = PspShaderKind::None) : Shader(k) {}
    void init() {}
    virtual bool framebufferScalingAllowed() { return true; }
};

class FlatColorShader : public ShaderBase
{
public:
    FlatColorShader() : ShaderBase(PspShaderKind::FlatColor) {}
    void setColor(const Vec4 &value) { pspShader.color = value; }
};

class SimpleShader : public ShaderBase
{
public:
    SimpleShader() : ShaderBase(PspShaderKind::Simple) {}
    SimpleShader(const ShaderNoConstructTag &) : ShaderBase(PspShaderKind::Simple) {}
    void setTexOffsetX(int value) { pspShader.texOffsetX = value; }
};

class SimpleColorShader : public ShaderBase
{
public:
    SimpleColorShader() : ShaderBase(PspShaderKind::SimpleColor) {}
};

class SimpleAlphaShader : public ShaderBase
{
public:
    SimpleAlphaShader() : ShaderBase(PspShaderKind::SimpleAlpha) {}
};

class SimpleSpriteShader : public ShaderBase
{
public:
    SimpleSpriteShader() : ShaderBase(PspShaderKind::SimpleSprite) {}
    SimpleSpriteShader(const ShaderNoConstructTag &) : ShaderBase(PspShaderKind::SimpleSprite) {}
    void setSpriteMat(const float value[16]);
};

class AlphaSpriteShader : public ShaderBase
{
public:
    AlphaSpriteShader() : ShaderBase(PspShaderKind::AlphaSprite) {}
    void setSpriteMat(const float value[16]);
    void setAlpha(float value) { pspShader.alpha = value; }
};

class TransShader : public ShaderBase
{
public:
    TransShader() : ShaderBase(PspShaderKind::Trans) {}
    void setCurrentScene(TEX::ID tex) { pspShader.currentSceneTex = tex; }
    void setFrozenScene(TEX::ID tex)  { pspShader.frozenSceneTex = tex; }
    void setTransMap(TEX::ID tex)     { pspShader.transMapTex = tex; }
    void setProg(float value)         { pspShader.prog = value; }
    void setVague(float value)        { pspShader.vague = value; }
};

class SimpleTransShader : public ShaderBase
{
public:
    SimpleTransShader() : ShaderBase(PspShaderKind::SimpleTrans) {}
    void setCurrentScene(TEX::ID tex) { pspShader.currentSceneTex = tex; }
    void setFrozenScene(TEX::ID tex)  { pspShader.frozenSceneTex = tex; }
    void setProg(float value)         { pspShader.prog = value; }
};

class SpriteShader : public ShaderBase
{
public:
    SpriteShader() : ShaderBase(PspShaderKind::Sprite) {}
    void setSpriteMat(const float value[16]);
    void setTone(const Vec4 &value) { pspShader.tone = value; }
    void setColor(const Vec4 &value) { pspShader.color = value; }
    void setOpacity(float value) { pspShader.opacity = value; }
    void setBushDepth(bool bushY, bool bushUnder, float bushSlope, float bushIntercept)
    {
        pspShader.bushY = bushY;
        pspShader.bushUnder = bushUnder;
        pspShader.bushSlope = bushSlope;
        pspShader.bushIntercept = bushIntercept;
    }
    void setBushOpacity(float value) { pspShader.bushOpacity = value; }
    void setPattern(const TEX::ID pattern, const Vec2 &dimensions)
    {
        pspShader.patternTex = pattern;
        pspShader.patternDims = dimensions;
    }
    void setPatternBlendType(int blendType) { pspShader.patternBlendType = blendType; }
    void setPatternTile(bool value) { pspShader.patternTile = value; }
    void setShouldRenderPattern(bool value) { pspShader.renderPattern = value; }
    void setPatternOpacity(float value) { pspShader.patternOpacity = value; }
    void setPatternScroll(const Vec2 &scroll) { pspShader.patternScroll = scroll; }
    void setPatternZoom(const Vec2 &zoom) { pspShader.patternZoom = zoom; }
    void setInvert(bool value) { pspShader.invert = value; }
};

class PlaneShader : public ShaderBase
{
public:
    PlaneShader() : ShaderBase(PspShaderKind::Plane) {}
    void setTone(const Vec4 &value) { pspShader.tone = value; }
    void setColor(const Vec4 &value) { pspShader.color = value; }
    void setFlash(const Vec4 &value) { pspShader.flash = value; }
    void setOpacity(float value) { pspShader.opacity = value; }
};

class GrayShader : public ShaderBase
{
public:
    GrayShader() : ShaderBase(PspShaderKind::Gray) {}
    void setGray(float value) { pspShader.gray = value; }
protected:
    virtual bool framebufferScalingAllowed() { return false; }
};

class TilemapShader : public ShaderBase
{
public:
    TilemapShader() : ShaderBase(PspShaderKind::Tilemap) {}
    void setAniIndex(int value) { pspShader.aniIndex = value; }
    void setTone(const Vec4 &value) { pspShader.tone = value; }
    void setColor(const Vec4 &value) { pspShader.color = value; }
    void setOpacity(float value) { pspShader.opacity = value; }
    void setATFrames(int values[7])
    {
        for (int i = 0; i < 7; ++i)
            pspShader.atFrames[i] = values[i] > 0 ? values[i] : 1;
    }
};

class FlashMapShader : public ShaderBase
{
public:
    FlashMapShader() : ShaderBase(PspShaderKind::FlashMap) {}
    void setAlpha(float value) { pspShader.alpha = value; }
};

class HueShader : public ShaderBase
{
public:
    HueShader() : ShaderBase(PspShaderKind::Hue) {}
    void setHueAdjust(float value) { pspShader.hueAdjust = value; }
};

class SimpleMatrixShader : public ShaderBase
{
public:
    SimpleMatrixShader() : ShaderBase(PspShaderKind::SimpleMatrix) {}
    void setMatrix(const float value[16]);
};

struct BlurShader
{
    class HPass : public ShaderBase { public: HPass() : ShaderBase(PspShaderKind::BlurH) {} };
    class VPass : public ShaderBase { public: VPass() : ShaderBase(PspShaderKind::BlurV) {} };
    HPass pass1;
    VPass pass2;
};

class TilemapVXShader : public ShaderBase
{
public:
    TilemapVXShader() : ShaderBase(PspShaderKind::TilemapVX) {}
    void setAniOffset(const Vec2 &value) { pspShader.aniOffset = value; }
};

class BltShader : public ShaderBase
{
public:
    BltShader() : ShaderBase(PspShaderKind::Blt) {}
    BltShader(const ShaderNoConstructTag &) : ShaderBase(PspShaderKind::Blt) {}
    void init() {}
    void setSource() {}
    void setDestination(const TEX::ID value) { pspShader.bltDestTex = value; }
    void setDestCoorF(const Vec2 &) {}
    void setSubRect(const FloatRect &value) { pspShader.bltSubRect = value; }
    void setOpacity(float value) { pspShader.opacity = value; }
};

class KglInvertShader : public ShaderBase
{
public:
    KglInvertShader() : ShaderBase(PspShaderKind::KglInvert) {}
};

class KglCompressAlphaShader : public ShaderBase
{
public:
    KglCompressAlphaShader() : ShaderBase(PspShaderKind::KglCompressAlpha) {}
};

class KglSubtractShader : public BltShader
{
public:
    KglSubtractShader() : BltShader(ShaderNoConstructTag()) { kind = PspShaderKind::KglSubtract; }
};

class KglShadowShaderH : public ShaderBase
{
public:
    KglShadowShaderH() : ShaderBase(PspShaderKind::KglShadowH) {}
    void setParams(int, int, int, bool, int, int, int, int, double, double) {}
};

class KglShadowShaderV : public ShaderBase
{
public:
    KglShadowShaderV() : ShaderBase(PspShaderKind::KglShadowV) {}
    void setParams(int, int, int, bool, bool, int, int, int, int, double, double) {}
};

class Lanczos3Shader : public SimpleShader
{
public:
    Lanczos3Shader() : SimpleShader(ShaderNoConstructTag()) {}
    Lanczos3Shader(const ShaderNoConstructTag &) : SimpleShader(ShaderNoConstructTag()) {}
    void setTexSize(const Vec2i &value) { SimpleShader::setTexSize(value); }
};

class BicubicShader : public Lanczos3Shader
{
public:
    BicubicShader() : Lanczos3Shader(ShaderNoConstructTag()) {}
    void setSharpness(int) {}
};

class Lanczos3SpriteShader : public SimpleSpriteShader
{
public:
    Lanczos3SpriteShader() : SimpleSpriteShader(ShaderNoConstructTag()) {}
    Lanczos3SpriteShader(const ShaderNoConstructTag &) : SimpleSpriteShader(ShaderNoConstructTag()) {}
    void setTexSize(const Vec2i &value) { SimpleSpriteShader::setTexSize(value); }
};

class BicubicSpriteShader : public Lanczos3SpriteShader
{
public:
    BicubicSpriteShader() : Lanczos3SpriteShader(ShaderNoConstructTag()) {}
    void setSharpness(int) {}
};

struct ShaderSet
{
    FlatColorShader flatColor;
    SimpleShader simple;
    SimpleColorShader simpleColor;
    SimpleAlphaShader simpleAlpha;
    SimpleSpriteShader simpleSprite;
    AlphaSpriteShader alphaSprite;
    SpriteShader sprite;
    PlaneShader plane;
    GrayShader gray;
    TilemapShader tilemap;
    FlashMapShader flashMap;
    TransShader trans;
    SimpleTransShader simpleTrans;
    HueShader hue;
    BltShader blt;
    SimpleMatrixShader simpleMatrix;
    BlurShader blur;
    TilemapVXShader tilemapVX;
    KglInvertShader kglInvert;
    KglCompressAlphaShader kglCompressAlpha;
    KglSubtractShader kglSubtract;
    KglShadowShaderH kglShadowH;
    KglShadowShaderV kglShadowV;
    BicubicShader bicubic;
    Lanczos3Shader lanczos3;
    Lanczos3SpriteShader lanczos3Sprite;
    BicubicSpriteShader bicubicSprite;
};

#endif /* SHADER_H */
