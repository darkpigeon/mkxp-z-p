/*
 * PSP GE graphics backend - shader state implementation.
 */
#include "shader.h"
#include "sharedstate.h"
#include "glstate.h"

#include <cstring>

PspShaderState pspShader;

void Shader::bind()
{
    pspShader.kind = kind;
    pspShader.hasMatrix = false;
    pspShader.texOffsetX = 0;
    pspShader.translation = Vec2i(0, 0);
    pspShader.opacity = 1.0f;
    pspShader.alpha = 1.0f;
    pspShader.color = Vec4(0, 0, 0, 0);
    pspShader.tone = Vec4(0, 0, 0, 0);
    pspShader.flash = Vec4(0, 0, 0, 0);
    pspShader.bushY = false;
    pspShader.bushUnder = false;
    pspShader.bushSlope = 0.0f;
    pspShader.bushIntercept = 0.0f;
    pspShader.bushOpacity = 1.0f;
    pspShader.renderPattern = false;
    pspShader.invert = false;
}

void Shader::unbind()
{
    pspShader.kind = PspShaderKind::None;
}

std::string &Shader::commonHeader()
{
    static std::string empty;
    return empty;
}

void ShaderBase::applyViewportProj()
{
    const IntRect &vp = glState.viewport.get();
    projMat.set(vp.size());
}

void ShaderBase::setTexSize(const Vec2i &value)
{
    pspShader.texSize = value;
}

void ShaderBase::setTranslation(const Vec2i &value)
{
    pspShader.translation = value;
}

void SimpleSpriteShader::setSpriteMat(const float value[16])
{
    memcpy(pspShader.spriteMat, value, sizeof(pspShader.spriteMat));
    pspShader.hasMatrix = true;
}

void AlphaSpriteShader::setSpriteMat(const float value[16])
{
    memcpy(pspShader.spriteMat, value, sizeof(pspShader.spriteMat));
    pspShader.hasMatrix = true;
}

void SpriteShader::setSpriteMat(const float value[16])
{
    memcpy(pspShader.spriteMat, value, sizeof(pspShader.spriteMat));
    pspShader.hasMatrix = true;
}

void SimpleMatrixShader::setMatrix(const float value[16])
{
    memcpy(pspShader.spriteMat, value, sizeof(pspShader.spriteMat));
    pspShader.hasMatrix = true;
}
