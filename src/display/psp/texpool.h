/*
 * PSP GE graphics backend - TexPool header with PSP-friendly 4 MB cap.
 */
#ifndef TEXPOOL_H
#define TEXPOOL_H

#include "gl-util.h"

struct TexPoolPrivate;

class TexPool
{
public:
    TexPool(uint32_t maxMemSize = 512 * 1024 /* tight cache cap on PSP to avoid fragmentation */);
    ~TexPool();

    TEXFBO request(int width, int height);
    void release(TEXFBO &obj);
    void disable();

private:
    TexPoolPrivate *p;
};

#endif /* TEXPOOL_H */
