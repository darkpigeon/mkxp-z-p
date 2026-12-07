/*
 * PSP sceAudio hardware mixer implementing AL::Buffer and AL::Source.
 * Mixes all active voices (BGM, BGS, ME, SE) at 44100 Hz stereo S16
 * and outputs directly through PSP hardware sceAudioChReserve / sceAudioOutputBlocking.
 */
#include "al-util.h"

#include <pspaudio.h>
#include <pspkernel.h>
#include <SDL_mutex.h>

#include <algorithm>
#include <cstring>
#include <deque>
#include <unordered_map>
#include <vector>

#define PSP_MIX_RATE    44100
#define PSP_MIX_SAMPLES 1024 /* multiple of 64 as required by sceAudio */

struct PspAudioBuffer
{
    std::vector<int16_t> pcm; /* normalized stereo or mono S16 */
    int channels = 2;
    int freq = 44100;
    int rawBytes = 0;
    int bits = 16;
    size_t frameCount() const { return channels > 0 ? pcm.size() / (size_t)channels : 0; }
};

struct PspAudioSource
{
    std::deque<ALuint> queue;
    size_t queueIdx = 0;       /* index of currently playing buffer in queue */
    double framePos = 0.0;     /* fractional frame position within queue[queueIdx] */
    float gain = 1.0f;
    float pitch = 1.0f;
    ALenum state = AL_INITIAL;
    bool isStatic = false;
};

static SDL_mutex *s_mixMutex = nullptr;
static std::unordered_map<ALuint, PspAudioBuffer *> s_buffers;
static std::unordered_map<ALuint, PspAudioSource *> s_sources;
static ALuint s_nextBufId = 1;
static ALuint s_nextSrcId = 1;

static SceUID s_audioThread = -1;
static int s_audioChannel = -1;
static volatile bool s_audioRunning = false;
static volatile bool s_audioPaused = false;
static int16_t __attribute__((aligned(64))) s_outBuf[2][PSP_MIX_SAMPLES * 2];

static int pspAudioThreadFunc(SceSize, void *)
{
    int flip = 0;
    std::vector<int32_t> accum(PSP_MIX_SAMPLES * 2);

    while (s_audioRunning)
    {
        int16_t *out = s_outBuf[flip];
        flip ^= 1;

        if (s_audioPaused)
        {
            memset(out, 0, PSP_MIX_SAMPLES * 2 * sizeof(int16_t));
            sceAudioOutputBlocking(s_audioChannel, PSP_AUDIO_VOLUME_MAX, out);
            continue;
        }

        memset(accum.data(), 0, accum.size() * sizeof(int32_t));

        SDL_LockMutex(s_mixMutex);
        for (auto &kv : s_sources)
        {
            PspAudioSource *src = kv.second;
            if (src->state != AL_PLAYING)
                continue;

            const float gain = src->gain;
            const int32_t gainFixed = (int32_t)(gain * 4096.0f);

            size_t outIdx = 0;
            while (outIdx < PSP_MIX_SAMPLES && src->queueIdx < src->queue.size())
            {
                ALuint bid = src->queue[src->queueIdx];
                auto bit = s_buffers.find(bid);
                if (bit == s_buffers.end() || bit->second->frameCount() == 0)
                {
                    src->queueIdx++;
                    src->framePos = 0.0;
                    continue;
                }

                const PspAudioBuffer *buf = bit->second;
                const size_t totalFrames = buf->frameCount();
                const double step = ((double)buf->freq / (double)PSP_MIX_RATE) * (double)src->pitch;
                if (step <= 0.0) break;

                const int16_t *pcm = buf->pcm.data();
                const int ch = buf->channels;

                while (outIdx < PSP_MIX_SAMPLES)
                {
                    size_t f0 = (size_t)src->framePos;
                    if (f0 >= totalFrames)
                        break;

                    if (gainFixed > 0)
                    {
                        int32_t l, r;
                        if (ch == 2)
                        {
                            l = pcm[f0 * 2 + 0];
                            r = pcm[f0 * 2 + 1];
                        }
                        else
                        {
                            l = r = pcm[f0];
                        }
                        accum[outIdx * 2 + 0] += (l * gainFixed) >> 12;
                        accum[outIdx * 2 + 1] += (r * gainFixed) >> 12;
                    }

                    src->framePos += step;
                    outIdx++;
                }

                if ((size_t)src->framePos >= totalFrames)
                {
                    src->framePos -= (double)totalFrames;
                    src->queueIdx++;
                }
            }

            if (src->queueIdx >= src->queue.size())
            {
                src->state = AL_STOPPED;
                src->framePos = 0.0;
                if (src->isStatic)
                    src->queueIdx = 0;
            }
        }
        SDL_UnlockMutex(s_mixMutex);

        for (size_t i = 0; i < PSP_MIX_SAMPLES * 2; ++i)
        {
            int32_t v = accum[i];
            if (v > 32767) v = 32767;
            else if (v < -32768) v = -32768;
            out[i] = (int16_t)v;
        }

        sceAudioOutputBlocking(s_audioChannel, PSP_AUDIO_VOLUME_MAX, out);
    }
    return 0;
}

void pspAudioInit()
{
    if (s_audioRunning) return;
    if (!s_mixMutex)
        s_mixMutex = SDL_CreateMutex();

    s_audioChannel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, PSP_MIX_SAMPLES, PSP_AUDIO_FORMAT_STEREO);
    if (s_audioChannel < 0)
        return;

    s_audioRunning = true;
    s_audioPaused = false;
    s_audioThread = sceKernelCreateThread("mkxpz_audio", pspAudioThreadFunc, 0x12, 0x8000, PSP_THREAD_ATTR_USER, nullptr);
    if (s_audioThread >= 0)
        sceKernelStartThread(s_audioThread, 0, nullptr);
}

void pspAudioTerm()
{
    if (!s_audioRunning) return;
    s_audioRunning = false;
    if (s_audioThread >= 0)
    {
        sceKernelWaitThreadEnd(s_audioThread, nullptr);
        sceKernelDeleteThread(s_audioThread);
        s_audioThread = -1;
    }
    if (s_audioChannel >= 0)
    {
        sceAudioChRelease(s_audioChannel);
        s_audioChannel = -1;
    }
}

void pspAudioPause(bool paused)
{
    s_audioPaused = paused;
}

void pspAudioGetMemStats(size_t &bufCount, size_t &bufBytes)
{
    bufCount = 0;
    bufBytes = 0;
    if (!s_mixMutex) return;
    SDL_LockMutex(s_mixMutex);
    bufCount = s_buffers.size();
    for (const auto &kv : s_buffers)
    {
        if (kv.second)
            bufBytes += kv.second->pcm.size() * sizeof(int16_t);
    }
    SDL_UnlockMutex(s_mixMutex);
}

/* ---- AL::Buffer ------------------------------------------------------- */
namespace AL
{
namespace Buffer
{
    ID gen()
    {
        if (!s_mixMutex) s_mixMutex = SDL_CreateMutex();
        SDL_LockMutex(s_mixMutex);
        ALuint id = s_nextBufId++;
        s_buffers[id] = new PspAudioBuffer();
        SDL_UnlockMutex(s_mixMutex);
        return ID(id);
    }

    void del(ID id)
    {
        if (!s_mixMutex || id.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_buffers.find(id.al);
        if (it != s_buffers.end())
        {
            delete it->second;
            s_buffers.erase(it);
        }
        SDL_UnlockMutex(s_mixMutex);
    }

    void uploadData(ID id, ALenum format, const ALvoid *data, ALsizei size, ALsizei freq)
    {
        if (!s_mixMutex || id.al == 0 || !data || size <= 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_buffers.find(id.al);
        if (it != s_buffers.end())
        {
            PspAudioBuffer *b = it->second;
            b->freq = freq > 0 ? freq : 44100;
            b->rawBytes = size;

            if (format == AL_FORMAT_STEREO16 || format == AL_FORMAT_MONO16)
            {
                b->channels = (format == AL_FORMAT_STEREO16) ? 2 : 1;
                b->bits = 16;
                size_t count = (size_t)size / 2;
                b->pcm.resize(count);
                memcpy(b->pcm.data(), data, count * 2);
            }
            else if (format == AL_FORMAT_STEREO8 || format == AL_FORMAT_MONO8)
            {
                b->channels = (format == AL_FORMAT_STEREO8) ? 2 : 1;
                b->bits = 8;
                size_t count = (size_t)size;
                b->pcm.resize(count);
                const uint8_t *src = (const uint8_t *)data;
                for (size_t i = 0; i < count; ++i)
                    b->pcm[i] = (int16_t)(((int)src[i] - 128) << 8);
            }
            else if (format == AL_FORMAT_STEREO_FLOAT32 || format == AL_FORMAT_MONO_FLOAT32)
            {
                b->channels = (format == AL_FORMAT_STEREO_FLOAT32) ? 2 : 1;
                b->bits = 32;
                size_t count = (size_t)size / 4;
                b->pcm.resize(count);
                const float *src = (const float *)data;
                for (size_t i = 0; i < count; ++i)
                {
                    float f = src[i];
                    if (f > 1.0f) f = 1.0f;
                    else if (f < -1.0f) f = -1.0f;
                    b->pcm[i] = (int16_t)(f * 32767.0f);
                }
            }
        }
        SDL_UnlockMutex(s_mixMutex);
    }

    ALint getInteger(ID id, ALenum prop)
    {
        if (!s_mixMutex || id.al == 0) return 0;
        SDL_LockMutex(s_mixMutex);
        ALint ret = 0;
        auto it = s_buffers.find(id.al);
        if (it != s_buffers.end())
        {
            const PspAudioBuffer *b = it->second;
            if (prop == AL_SIZE) ret = b->rawBytes;
            else if (prop == AL_BITS) ret = b->bits;
            else if (prop == AL_CHANNELS) ret = b->channels;
            else if (prop == AL_FREQUENCY) ret = b->freq;
        }
        SDL_UnlockMutex(s_mixMutex);
        return ret;
    }
}

namespace Source
{
    ID gen()
    {
        if (!s_mixMutex) s_mixMutex = SDL_CreateMutex();
        SDL_LockMutex(s_mixMutex);
        ALuint id = s_nextSrcId++;
        s_sources[id] = new PspAudioSource();
        SDL_UnlockMutex(s_mixMutex);
        return ID(id);
    }

    void del(ID id)
    {
        if (!s_mixMutex || id.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
        {
            delete it->second;
            s_sources.erase(it);
        }
        SDL_UnlockMutex(s_mixMutex);
    }

    void attachBuffer(ID id, Buffer::ID buffer)
    {
        if (!s_mixMutex || id.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
        {
            PspAudioSource *s = it->second;
            s->queue.clear();
            s->queueIdx = 0;
            s->framePos = 0.0;
            s->isStatic = (buffer.al != 0);
            if (buffer.al != 0)
                s->queue.push_back(buffer.al);
        }
        SDL_UnlockMutex(s_mixMutex);
    }

    void queueBuffer(ID id, Buffer::ID buffer)
    {
        if (!s_mixMutex || id.al == 0 || buffer.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
        {
            it->second->isStatic = false;
            it->second->queue.push_back(buffer.al);
        }
        SDL_UnlockMutex(s_mixMutex);
    }

    Buffer::ID unqueueBuffer(ID id)
    {
        if (!s_mixMutex || id.al == 0) return Buffer::ID(0);
        SDL_LockMutex(s_mixMutex);
        ALuint bid = 0;
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
        {
            PspAudioSource *s = it->second;
            if (!s->queue.empty() && s->queueIdx > 0)
            {
                bid = s->queue.front();
                s->queue.pop_front();
                s->queueIdx--;
            }
        }
        SDL_UnlockMutex(s_mixMutex);
        return Buffer::ID(bid);
    }

    void clearQueue(ID id)
    {
        attachBuffer(id, Buffer::ID(0));
    }

    ALint getInteger(ID id, ALenum prop)
    {
        if (!s_mixMutex || id.al == 0) return 0;
        SDL_LockMutex(s_mixMutex);
        ALint ret = 0;
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
        {
            const PspAudioSource *s = it->second;
            if (prop == AL_SOURCE_STATE) ret = s->state;
            else if (prop == AL_BUFFERS_QUEUED) ret = (ALint)s->queue.size();
            else if (prop == AL_BUFFERS_PROCESSED) ret = (ALint)s->queueIdx;
        }
        SDL_UnlockMutex(s_mixMutex);
        return ret;
    }

    ALfloat getSecOffset(ID id)
    {
        if (!s_mixMutex || id.al == 0) return 0.0f;
        SDL_LockMutex(s_mixMutex);
        float sec = 0.0f;
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
        {
            const PspAudioSource *s = it->second;
            if (s->queueIdx < s->queue.size())
            {
                auto bit = s_buffers.find(s->queue[s->queueIdx]);
                if (bit != s_buffers.end() && bit->second->freq > 0)
                    sec = (float)(s->framePos / (double)bit->second->freq);
            }
        }
        SDL_UnlockMutex(s_mixMutex);
        return sec;
    }

    void setGain(ID id, float gain)
    {
        if (!s_mixMutex || id.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
            it->second->gain = gain < 0.0f ? 0.0f : (gain > 1.0f ? 1.0f : gain);
        SDL_UnlockMutex(s_mixMutex);
    }

    void setPitch(ID id, float value)
    {
        if (!s_mixMutex || id.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
            it->second->pitch = value > 0.05f ? value : 0.05f;
        SDL_UnlockMutex(s_mixMutex);
    }

    void play(ID id)
    {
        if (!s_mixMutex || id.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
        {
            PspAudioSource *s = it->second;
            if (s->state != AL_PAUSED)
            {
                s->queueIdx = 0;
                s->framePos = 0.0;
            }
            s->state = AL_PLAYING;
        }
        SDL_UnlockMutex(s_mixMutex);
    }

    void stop(ID id)
    {
        if (!s_mixMutex || id.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_sources.find(id.al);
        if (it != s_sources.end())
        {
            PspAudioSource *s = it->second;
            s->state = AL_STOPPED;
            s->queueIdx = s->isStatic ? 0 : s->queue.size();
            s->framePos = 0.0;
        }
        SDL_UnlockMutex(s_mixMutex);
    }

    void pause(ID id)
    {
        if (!s_mixMutex || id.al == 0) return;
        SDL_LockMutex(s_mixMutex);
        auto it = s_sources.find(id.al);
        if (it != s_sources.end() && it->second->state == AL_PLAYING)
            it->second->state = AL_PAUSED;
        SDL_UnlockMutex(s_mixMutex);
    }
}
}
