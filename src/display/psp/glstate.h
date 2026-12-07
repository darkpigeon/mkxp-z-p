/*
 * PSP GE graphics backend - drop-in replacement for src/display/gl/glstate.h.
 */
#ifndef GLSTATE_H
#define GLSTATE_H

#include "etc.h"
#include <stack>
#include <assert.h>

struct Config;

template<typename T>
struct GLProperty
{
    ~GLProperty() { assert(stack.size() == 0); }

    void init(const T &value) { current = value; apply(value); }
    void push() { stack.push(current); }
    void pop()  { set(stack.top()); stack.pop(); }
    const T &get() { return current; }
    void set(const T &value)
    {
        if (value == current)
            return;
        init(value);
    }
    void pushSet(const T &value) { push(); set(value); }
    void refresh() { apply(current); }

private:
    virtual void apply(const T &value) = 0;
    T current;
    std::stack<T> stack;
};

class GLClearColor : public GLProperty<Vec4>      { void apply(const Vec4 &); };
class GLScissorBox : public GLProperty<IntRect>   { public: void setIntersect(const IntRect &v); private: void apply(const IntRect &); };
class GLScissorTest : public GLProperty<bool>     { void apply(const bool &); };
class GLBlendMode : public GLProperty<BlendType>  { void apply(const BlendType &); };
class GLBlend : public GLProperty<bool>           { void apply(const bool &); };
class GLViewport : public GLProperty<IntRect>     { void apply(const IntRect &); };
class GLProgram : public GLProperty<unsigned int> { void apply(const unsigned int &); };

class GLState
{
public:
    GLClearColor clearColor;
    GLScissorBox scissorBox;
    GLScissorTest scissorTest;
    GLBlendMode blendMode;
    GLBlend blend;
    GLViewport viewport;
    GLProgram program;

    struct Caps
    {
        int maxTexSize;
        Caps();
    } caps;

    GLState(const Config &conf);
};

#endif /* GLSTATE_H */
