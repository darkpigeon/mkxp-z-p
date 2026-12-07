/*
 * PSP sceAudio hardware mixer backend - drop-in replacement for src/audio/al-util.h.
 */
#ifndef ALUTIL_H
#define ALUTIL_H

#include <SDL_audio.h>
#include <assert.h>
#include <cfloat>
#include <cmath>
#include <stdint.h>

typedef unsigned int ALuint;
typedef int          ALint;
typedef int          ALenum;
typedef int          ALsizei;
typedef float        ALfloat;
typedef short        ALshort;
typedef void         ALvoid;

#define AL_NONE                   0
#define AL_INITIAL                0x1011
#define AL_PLAYING                0x1012
#define AL_PAUSED                 0x1013
#define AL_STOPPED                0x1014

#define AL_FORMAT_MONO8           0x1100
#define AL_FORMAT_MONO16          0x1101
#define AL_FORMAT_STEREO8         0x1102
#define AL_FORMAT_STEREO16        0x1103
#define AL_FORMAT_MONO_FLOAT32    0x10010
#define AL_FORMAT_STEREO_FLOAT32  0x10011

#define AL_SIZE                   0x2004
#define AL_BITS                   0x2002
#define AL_CHANNELS               0x2003
#define AL_FREQUENCY              0x2001

#define AL_SOURCE_STATE           0x1010
#define AL_BUFFERS_QUEUED         0x1015
#define AL_BUFFERS_PROCESSED      0x1016

#define GLOBAL_VOLUME 1.0f

void pspAudioInit();
void pspAudioTerm();
void pspAudioPause(bool paused);
void pspAudioGetMemStats(size_t &bufCount, size_t &bufBytes);

namespace AL
{

#define DEF_AL_ID \
struct ID \
{ \
    ALuint al; \
    explicit ID(ALuint al = 0) : al(al) {} \
    ID &operator=(const ID &o) { al = o.al; return *this; } \
    bool operator==(const ID &o) const { return al == o.al; } \
};

namespace Buffer
{
    DEF_AL_ID

    ID gen();
    void del(ID id);
    void uploadData(ID id, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq);
    ALint getInteger(ID id, ALenum prop);
    inline ALint getSize(ID id)     { return getInteger(id, AL_SIZE); }
    inline ALint getBits(ID id)     { return getInteger(id, AL_BITS); }
    inline ALint getChannels(ID id) { return getInteger(id, AL_CHANNELS); }
}

namespace Source
{
    DEF_AL_ID

    ID gen();
    void del(ID id);
    void attachBuffer(ID id, Buffer::ID buffer);
    inline void detachBuffer(ID id) { attachBuffer(id, Buffer::ID(0)); }
    void queueBuffer(ID id, Buffer::ID buffer);
    Buffer::ID unqueueBuffer(ID id);
    void clearQueue(ID id);
    ALint getInteger(ID id, ALenum prop);
    inline ALint getProcBufferCount(ID id) { return getInteger(id, AL_BUFFERS_PROCESSED); }
    inline ALenum getState(ID id)          { return getInteger(id, AL_SOURCE_STATE); }
    ALfloat getSecOffset(ID id);
    void setGain(ID id, float gain);
    inline void setVolume(ID id, float value)
    {
        if (value > FLT_EPSILON)
            value = std::pow(10.0f, -(35.0f / 20.0f) * (1.0f - value));
        else
            value = 0.0f;
        setGain(id, value * GLOBAL_VOLUME);
    }
    void setPitch(ID id, float value);
    void play(ID id);
    void stop(ID id);
    void pause(ID id);
}

#undef DEF_AL_ID
}

inline uint8_t formatSampleSize(int sdlFormat)
{
    switch (sdlFormat)
    {
    case AUDIO_U8:
    case AUDIO_S8:     return 1;
    case AUDIO_U16LSB:
    case AUDIO_U16MSB:
    case AUDIO_S16LSB:
    case AUDIO_S16MSB: return 2;
    case AUDIO_S32LSB:
    case AUDIO_S32MSB:
    case AUDIO_F32LSB:
    case AUDIO_F32MSB: return 4;
    default:           assert(!"Unhandled sample format");
    }
    return 0;
}

inline ALenum chooseALFormat(int sampleSize, int channelCount)
{
    switch (sampleSize)
    {
    case 1: return (channelCount == 1) ? AL_FORMAT_MONO8 : AL_FORMAT_STEREO8;
    case 2: return (channelCount == 1) ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16;
    case 4: return (channelCount == 1) ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_STEREO_FLOAT32;
    default: assert(!"Unhandled sample size / channel count");
    }
    return 0;
}

#define AUDIO_SLEEP 10
#define STREAM_BUF_SIZE 16384

#endif /* ALUTIL_H */
