/*
 * PSP GE backend - no-op GLDebugLogger stub.
 */
#ifndef DEBUGLOGGER_H
#define DEBUGLOGGER_H

#include "gl-fun.h"

class GLDebugLogger
{
public:
    GLDebugLogger(const char *filename = 0) { (void)filename; }
    ~GLDebugLogger() {}
};

#define GL_MARKER(format, ...) do {} while (0)

#endif /* DEBUGLOGGER_H */
