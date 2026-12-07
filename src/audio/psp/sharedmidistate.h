/*
 * PSP audio backend - SharedMidiState stub.
 */
#ifndef SHAREDMIDISTATE_H
#define SHAREDMIDISTATE_H

#include "config.h"
#include "fluid-fun.h"

struct SharedMidiState
{
    bool inited = false;
    SharedMidiState(const Config &) {}
    ~SharedMidiState() {}
    void initIfNeeded(const Config &) { inited = true; }
};

#endif /* SHAREDMIDISTATE_H */
