/*
 * PSP audio sources for mkxp-z:
 *   - MP3 decoded by PSP's Media Engine (sceMp3), with libmpg123 fallback
 *   - RIFF/WAVE PCM reader
 *   - One-shot decoder helper for SoundEmitter (WAV / OGG / MP3)
 */
#include "aldatasource.h"
#include "exception.h"
#include "debugwriter.h"

#include <pspkernel.h>
#include <pspmp3.h>
#include <psputility.h>
#include <psputility_avmodules.h>

#include <mpg123.h>
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

#include <SDL_rwops.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <malloc.h>
#include <string>
#include <vector>

/* ---- PSP Media Engine MP3 module init --------------------------------- */
static bool s_meMp3Inited = false;
static bool s_meMp3Available = false;
static bool s_mpg123Inited = false;

static void ensureMeMp3Init()
{
    if (s_meMp3Inited) return;
    s_meMp3Inited = true;

    int r1 = sceUtilityLoadAvModule(PSP_AV_MODULE_AVCODEC);
    int r2 = sceUtilityLoadAvModule(PSP_AV_MODULE_MP3);
    int r3 = sceMp3InitResource();
    s_meMp3Available = (r3 >= 0);
    Debug() << "PSP Media Engine MP3 init: avcodec=" << r1 << "mp3=" << r2 << "res=" << r3;
}

static void ensureMpg123Init()
{
    if (s_mpg123Inited) return;
    s_mpg123Inited = true;
    mpg123_init();
}

static int64_t skipId3v2(SDL_RWops &ops)
{
    uint8_t hdr[10];
    SDL_RWseek(&ops, 0, RW_SEEK_SET);
    if (SDL_RWread(&ops, hdr, 1, 10) == 10 &&
        hdr[0] == 'I' && hdr[1] == 'D' && hdr[2] == '3')
    {
        int64_t sz = ((int64_t)(hdr[6] & 0x7F) << 21) |
                     ((int64_t)(hdr[7] & 0x7F) << 14) |
                     ((int64_t)(hdr[8] & 0x7F) << 7)  |
                     ((int64_t)(hdr[9] & 0x7F));
        return 10 + sz;
    }
    SDL_RWseek(&ops, 0, RW_SEEK_SET);
    return 0;
}

/* ---- Hardware Media Engine MP3 ALDataSource --------------------------- */
struct PspMeMp3Source : ALDataSource
{
    SDL_RWops src;
    bool looped;
    int handle;
    int64_t streamStart;
    int64_t streamEnd;
    uint8_t *mp3Buf;
    uint8_t *pcmBuf;
    int rate;
    int channels;
    ALenum alFormat;
    std::vector<int16_t> outBuf;

    static const int MP3_BUF_SIZE = 16 * 1024;
    static const int PCM_BUF_SIZE = 16 * (1152 / 2) * 2; /* 18432 bytes */

    PspMeMp3Source(SDL_RWops &ops, bool looped)
        : src(ops), looped(looped), handle(-1), mp3Buf(nullptr), pcmBuf(nullptr),
          rate(44100), channels(2), alFormat(AL_FORMAT_STEREO16)
    {
        ensureMeMp3Init();
        if (!s_meMp3Available)
            throw Exception(Exception::MKXPError, "PSP ME MP3 unavailable");

        streamEnd = SDL_RWsize(&src);
        streamStart = skipId3v2(src);
        if (streamEnd <= streamStart)
            throw Exception(Exception::MKXPError, "Empty MP3 stream");

        mp3Buf = (uint8_t *)memalign(64, MP3_BUF_SIZE);
        pcmBuf = (uint8_t *)memalign(64, PCM_BUF_SIZE);
        if (!mp3Buf || !pcmBuf)
        {
            cleanup();
            throw Exception(Exception::MKXPError, "OOM allocating MP3 buffers");
        }

        SceMp3InitArg arg;
        memset(&arg, 0, sizeof(arg));
        arg.mp3StreamStart = (SceUInt64)streamStart;
        arg.mp3StreamEnd   = (SceUInt64)streamEnd;
        arg.mp3Buf         = mp3Buf;
        arg.mp3BufSize     = MP3_BUF_SIZE;
        arg.pcmBuf         = pcmBuf;
        arg.pcmBufSize     = PCM_BUF_SIZE;

        handle = sceMp3ReserveMp3Handle(&arg);
        if (handle < 0)
        {
            cleanup();
            throw Exception(Exception::MKXPError, "sceMp3ReserveMp3Handle failed: %08X", handle);
        }

        feedStream();
        int r = sceMp3Init(handle);
        if (r < 0)
        {
            cleanup();
            throw Exception(Exception::MKXPError, "sceMp3Init failed: %08X", r);
        }

        rate = sceMp3GetSamplingRate(handle);
        channels = sceMp3GetMp3ChannelNum(handle);
        if (rate <= 0) rate = 44100;
        if (channels < 1 || channels > 2) channels = 2;
        alFormat = chooseALFormat(sizeof(int16_t), channels);
        sceMp3SetLoopNum(handle, looped ? -1 : 0);
        outBuf.reserve(STREAM_BUF_SIZE / 2);
    }

    void cleanup()
    {
        if (handle >= 0)
        {
            sceMp3ReleaseMp3Handle(handle);
            handle = -1;
        }
        if (mp3Buf) { free(mp3Buf); mp3Buf = nullptr; }
        if (pcmBuf) { free(pcmBuf); pcmBuf = nullptr; }
    }

    ~PspMeMp3Source()
    {
        cleanup();
        SDL_RWclose(&src);
    }

    bool feedStream()
    {
        while (sceMp3CheckStreamDataNeeded(handle) > 0)
        {
            SceUChar8 *dst = nullptr;
            SceInt32 toWrite = 0;
            SceInt32 srcPos = 0;
            if (sceMp3GetInfoToAddStreamData(handle, &dst, &toWrite, &srcPos) < 0)
                return false;
            if (toWrite <= 0)
                break;
            SDL_RWseek(&src, (Sint64)srcPos, RW_SEEK_SET);
            size_t got = SDL_RWread(&src, dst, 1, (size_t)toWrite);
            sceKernelDcacheWritebackRange(dst, got);
            if (sceMp3NotifyAddStreamData(handle, (SceInt32)got) < 0)
                return false;
            if (got == 0)
                break;
        }
        return true;
    }

    Status fillBuffer(AL::Buffer::ID alBuffer)
    {
        outBuf.clear();
        const size_t targetSamples = STREAM_BUF_SIZE / 2;

        while (outBuf.size() < targetSamples)
        {
            feedStream();
            SceShort16 *pcm = nullptr;
            int bytes = sceMp3Decode(handle, &pcm);
            if (bytes < 0)
                return ALDataSource::Error;
            if (bytes == 0)
            {
                if (!outBuf.empty())
                    break;
                if (looped)
                {
                    sceMp3ResetPlayPosition(handle);
                    return ALDataSource::WrapAround;
                }
                return ALDataSource::EndOfStream;
            }
            size_t n = (size_t)bytes / 2;
            size_t prev = outBuf.size();
            outBuf.resize(prev + n);
            memcpy(outBuf.data() + prev, pcm, (size_t)bytes);
        }

        AL::Buffer::uploadData(alBuffer, alFormat, outBuf.data(),
                               (ALsizei)(outBuf.size() * 2), rate);
        return ALDataSource::NoError;
    }

    int sampleRate() { return rate; }

    void seekToOffset(double)
    {
        sceMp3ResetPlayPosition(handle);
    }

    uint32_t loopStartFrames() { return 0; }
    bool setPitch(float) { return false; }
};

/* ---- Software libmpg123 fallback MP3 ALDataSource --------------------- */
struct Mpg123Source : ALDataSource
{
    SDL_RWops src;
    bool looped;
    mpg123_handle *mh;
    int rate;
    int channels;
    ALenum alFormat;
    std::vector<uint8_t> rawFile;
    std::vector<int16_t> buf;

    Mpg123Source(SDL_RWops &ops, bool looped)
        : src(ops), looped(looped), mh(nullptr), rate(44100), channels(2), alFormat(AL_FORMAT_STEREO16)
    {
        ensureMpg123Init();
        int err = 0;
        mh = mpg123_new(nullptr, &err);
        if (!mh)
        {
            SDL_RWclose(&src);
            throw Exception(Exception::MKXPError, "mpg123_new failed");
        }
        Sint64 sz = SDL_RWsize(&src);
        SDL_RWseek(&src, 0, RW_SEEK_SET);
        rawFile.resize((size_t)std::max<Sint64>(0, sz));
        if (sz > 0)
            SDL_RWread(&src, rawFile.data(), 1, (size_t)sz);
        SDL_RWclose(&src);

        mpg123_open_feed(mh);
        mpg123_feed(mh, rawFile.data(), rawFile.size());

        long r = 44100;
        int ch = 2, enc = 0;
        size_t done = 0;
        uint8_t probe[4096];
        int status = mpg123_read(mh, probe, sizeof(probe), &done);
        if (status == MPG123_NEW_FORMAT || status == MPG123_OK)
            mpg123_getformat(mh, &r, &ch, &enc);
        rate = (int)r;
        channels = (ch == 1 || ch == 2) ? ch : 2;
        alFormat = chooseALFormat(sizeof(int16_t), channels);
        buf.resize(STREAM_BUF_SIZE / 2);

        /* Re-feed from start */
        mpg123_open_feed(mh);
        mpg123_feed(mh, rawFile.data(), rawFile.size());
    }

    ~Mpg123Source()
    {
        if (mh)
        {
            mpg123_close(mh);
            mpg123_delete(mh);
        }
    }

    Status fillBuffer(AL::Buffer::ID alBuffer)
    {
        size_t done = 0;
        int r = mpg123_read(mh, (unsigned char *)buf.data(), buf.size() * 2, &done);
        if (done > 0)
        {
            AL::Buffer::uploadData(alBuffer, alFormat, buf.data(), (ALsizei)done, rate);
            return ALDataSource::NoError;
        }
        if (r == MPG123_DONE || r == MPG123_NEED_MORE)
        {
            if (looped)
            {
                mpg123_open_feed(mh);
                mpg123_feed(mh, rawFile.data(), rawFile.size());
                return ALDataSource::WrapAround;
            }
            return ALDataSource::EndOfStream;
        }
        return ALDataSource::Error;
    }

    int sampleRate() { return rate; }
    void seekToOffset(double)
    {
        mpg123_open_feed(mh);
        mpg123_feed(mh, rawFile.data(), rawFile.size());
    }
    uint32_t loopStartFrames() { return 0; }
    bool setPitch(float) { return false; }
};

/* ---- Lightweight RIFF/WAVE PCM ALDataSource --------------------------- */
static bool parseWavHeader(SDL_RWops &ops, int &channels, int &rate, int &bits,
                           int64_t &dataOff, int64_t &dataSize)
{
    uint8_t riff[12];
    SDL_RWseek(&ops, 0, RW_SEEK_SET);
    if (SDL_RWread(&ops, riff, 1, 12) != 12) return false;
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) return false;

    bool gotFmt = false, gotData = false;
    channels = 2; rate = 44100; bits = 16; dataOff = 0; dataSize = 0;

    while (!gotData)
    {
        uint8_t hdr[8];
        if (SDL_RWread(&ops, hdr, 1, 8) != 8) break;
        uint32_t chunkSize = (uint32_t)hdr[4] | ((uint32_t)hdr[5] << 8) |
                             ((uint32_t)hdr[6] << 16) | ((uint32_t)hdr[7] << 24);
        if (memcmp(hdr, "fmt ", 4) == 0 && chunkSize >= 16)
        {
            uint8_t fmt[16];
            if (SDL_RWread(&ops, fmt, 1, 16) != 16) return false;
            uint16_t audioFmt = (uint16_t)(fmt[0] | (fmt[1] << 8));
            if (audioFmt != 1) return false; /* PCM only */
            channels = (int)(fmt[2] | (fmt[3] << 8));
            rate = (int)((uint32_t)fmt[4] | ((uint32_t)fmt[5] << 8) |
                         ((uint32_t)fmt[6] << 16) | ((uint32_t)fmt[7] << 24));
            bits = (int)(fmt[14] | (fmt[15] << 8));
            if (chunkSize > 16)
                SDL_RWseek(&ops, (Sint64)(chunkSize - 16), RW_SEEK_CUR);
            gotFmt = true;
        }
        else if (memcmp(hdr, "data", 4) == 0)
        {
            dataOff = SDL_RWtell(&ops);
            dataSize = (int64_t)chunkSize;
            gotData = true;
        }
        else
        {
            SDL_RWseek(&ops, (Sint64)((chunkSize + 1) & ~1u), RW_SEEK_CUR);
        }
    }
    return gotFmt && gotData && (channels == 1 || channels == 2) && (bits == 8 || bits == 16);
}

struct WavSource : ALDataSource
{
    SDL_RWops src;
    bool looped;
    int channels, rate, bits;
    int64_t dataOff, dataSize, pos;
    ALenum alFormat;
    std::vector<uint8_t> buf;

    WavSource(SDL_RWops &ops, bool looped)
        : src(ops), looped(looped), pos(0)
    {
        if (!parseWavHeader(src, channels, rate, bits, dataOff, dataSize))
        {
            SDL_RWclose(&src);
            throw Exception(Exception::MKXPError, "Unsupported WAV file");
        }
        alFormat = chooseALFormat(bits / 8, channels);
        buf.resize(STREAM_BUF_SIZE);
        SDL_RWseek(&src, dataOff, RW_SEEK_SET);
    }

    ~WavSource() { SDL_RWclose(&src); }

    Status fillBuffer(AL::Buffer::ID alBuffer)
    {
        int64_t rem = dataSize - pos;
        if (rem <= 0)
        {
            if (looped)
            {
                pos = 0;
                SDL_RWseek(&src, dataOff, RW_SEEK_SET);
                return ALDataSource::WrapAround;
            }
            return ALDataSource::EndOfStream;
        }
        size_t toRead = (size_t)std::min<int64_t>(rem, (int64_t)buf.size());
        size_t got = SDL_RWread(&src, buf.data(), 1, toRead);
        pos += (int64_t)got;
        if (got == 0) return ALDataSource::EndOfStream;
        AL::Buffer::uploadData(alBuffer, alFormat, buf.data(), (ALsizei)got, rate);
        return ALDataSource::NoError;
    }

    int sampleRate() { return rate; }

    void seekToOffset(double seconds)
    {
        int frameBytes = channels * (bits / 8);
        int64_t byteOff = (int64_t)(seconds * rate) * frameBytes;
        byteOff = std::max<int64_t>(0, std::min<int64_t>(byteOff, dataSize));
        pos = byteOff;
        SDL_RWseek(&src, dataOff + pos, RW_SEEK_SET);
    }

    uint32_t loopStartFrames() { return 0; }
    bool setPitch(float) { return false; }
};

static std::string toLowerStr(const char *s)
{
    std::string r;
    if (!s) return r;
    while (*s) r.push_back((char)std::tolower((unsigned char)*s++));
    return r;
}

ALDataSource *createSDLSource(SDL_RWops &ops, const char *extension, uint32_t, bool looped)
{
    std::string ext = toLowerStr(extension);
    if (ext == "mp3")
    {
        try
        {
            return new PspMeMp3Source(ops, looped);
        }
        catch (const Exception &)
        {
            /* Fall back to software mpg123 if ME handle is busy or rejected stream */
            return new Mpg123Source(ops, looped);
        }
    }
    if (ext == "wav")
        return new WavSource(ops, looped);

    SDL_RWclose(&ops);
    throw Exception(Exception::MKXPError, "Unsupported audio format on PSP: %s", extension ? extension : "");
}

/* ---- One-shot whole-file decoder for SoundEmitter (SE) ---------------- */
static size_t seVfRead(void *ptr, size_t size, size_t nmemb, void *ops)
{
    return SDL_RWread(static_cast<SDL_RWops *>(ops), ptr, size, nmemb);
}
static int seVfSeek(void *ops, ogg_int64_t offset, int whence)
{
    return (int)SDL_RWseek(static_cast<SDL_RWops *>(ops), offset, whence);
}
static long seVfTell(void *ops)
{
    return (long)SDL_RWtell(static_cast<SDL_RWops *>(ops));
}

bool pspDecodeWholeAudio(SDL_RWops &ops, const char *extension,
                         std::vector<uint8_t> &outData, ALenum &outFormat, int &outRate)
{
    std::string ext = toLowerStr(extension);

    if (ext == "wav")
    {
        int ch, rate, bits;
        int64_t off, sz;
        if (!parseWavHeader(ops, ch, rate, bits, off, sz))
            return false;
        outData.resize((size_t)sz);
        SDL_RWseek(&ops, off, RW_SEEK_SET);
        size_t got = SDL_RWread(&ops, outData.data(), 1, (size_t)sz);
        outData.resize(got);
        outFormat = chooseALFormat(bits / 8, ch);
        outRate = rate;
        return got > 0;
    }

    if (ext == "ogg")
    {
        ov_callbacks cb = { seVfRead, seVfSeek, nullptr, seVfTell };
        OggVorbis_File vf;
        SDL_RWseek(&ops, 0, RW_SEEK_SET);
        if (ov_open_callbacks(&ops, &vf, nullptr, 0, cb) != 0)
            return false;
        vorbis_info *vi = ov_info(&vf, -1);
        int ch = vi ? vi->channels : 2;
        outRate = vi ? (int)vi->rate : 44100;
        outFormat = chooseALFormat(2, ch == 1 ? 1 : 2);
        char tmp[4096];
        int section = 0;
        outData.clear();
        for (;;)
        {
            long n = ov_read(&vf, tmp, sizeof(tmp), 0, 2, 1, &section);
            if (n <= 0) break;
            size_t prev = outData.size();
            outData.resize(prev + (size_t)n);
            memcpy(outData.data() + prev, tmp, (size_t)n);
        }
        ov_clear(&vf);
        return !outData.empty();
    }

    if (ext == "mp3")
    {
        ensureMpg123Init();
        int err = 0;
        mpg123_handle *mh = mpg123_new(nullptr, &err);
        if (!mh) return false;
        Sint64 sz = SDL_RWsize(&ops);
        SDL_RWseek(&ops, 0, RW_SEEK_SET);
        std::vector<uint8_t> raw((size_t)std::max<Sint64>(0, sz));
        if (sz > 0) SDL_RWread(&ops, raw.data(), 1, (size_t)sz);
        mpg123_open_feed(mh);
        mpg123_feed(mh, raw.data(), raw.size());
        long rate = 44100; int ch = 2, enc = 0;
        outData.clear();
        unsigned char tmp[4096];
        for (;;)
        {
            size_t done = 0;
            int r = mpg123_read(mh, tmp, sizeof(tmp), &done);
            if (done > 0)
            {
                size_t prev = outData.size();
                outData.resize(prev + done);
                memcpy(outData.data() + prev, tmp, done);
            }
            if (r == MPG123_NEW_FORMAT)
                mpg123_getformat(mh, &rate, &ch, &enc);
            else if (r != MPG123_OK)
                break;
        }
        mpg123_getformat(mh, &rate, &ch, &enc);
        mpg123_close(mh);
        mpg123_delete(mh);
        outRate = (int)rate;
        outFormat = chooseALFormat(2, ch == 1 ? 1 : 2);
        return !outData.empty();
    }

    return false;
}
