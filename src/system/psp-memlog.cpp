/*
 * PSP runtime memory usage logger.
 *
 * Automatically creates `psp_memlog.ini` in the game folder on first startup if
 * it does not exist. When Enabled=1, periodically writes heap, texture/Bitmap,
 * audio buffer, and PSP kernel free-memory stats to the configured log file.
 */
#include "psp-memlog.h"
#include "gl-fun.h"
#include "al-util.h"
#include "util/debugwriter.h"

#include <pspkernel.h>
#include <SDL_mutex.h>
#include <SDL_timer.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <string>

static const char *kIniFilename = "psp_memlog.ini";

static bool s_inited = false;
static bool s_enabled = false;
static bool s_printStdout = false;
static uint32_t s_intervalMs = 1000;
static uint32_t s_startTicks = 0;
static uint32_t s_lastTickMs = 0;
static FILE *s_logFile = nullptr;
static SDL_mutex *s_logMutex = nullptr;

static size_t s_peakHeapUsed = 0;
static size_t s_peakTexBytes = 0;
static size_t s_peakAudioBytes = 0;
static int s_lastFrame = 0;

static std::string trimStr(const std::string &s)
{
    size_t a = 0;
    while (a < s.size() && std::isspace((unsigned char)s[a])) ++a;
    size_t b = s.size();
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static std::string lowerStr(std::string s)
{
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = (char)std::tolower((unsigned char)s[i]);
    return s;
}

static bool parseBool(const std::string &val)
{
    std::string v = lowerStr(trimStr(val));
    return (v == "1" || v == "true" || v == "yes" || v == "on");
}

static void createDefaultIni()
{
    FILE *f = fopen(kIniFilename, "wb");
    if (!f)
    {
        Debug() << "psp_memlog: failed to create default" << kIniFilename;
        return;
    }
    const char *contents =
        "; mkxp-z PSP Memory Logger Configuration\n"
        "; Created automatically on first startup.\n"
        "[MemoryLogger]\n"
        "; Set Enabled=1 to log memory usage to File, or Enabled=0 to disable.\n"
        "Enabled=0\n"
        "; Logging interval in milliseconds (minimum 100, default 1000).\n"
        "IntervalMs=1000\n"
        "; Output log filename created inside the game folder.\n"
        "File=psp_memlog.log\n"
        "; Also print memory lines to PSP stdout / PPSSPP debug log (1=yes, 0=no).\n"
        "PrintToStdout=0\n";
    fwrite(contents, 1, strlen(contents), f);
    fclose(f);
    Debug() << "psp_memlog: created default" << kIniFilename;
}

void pspMemLogInit(const char *gameTitle)
{
    if (s_inited) return;
    s_inited = true;
    s_startTicks = SDL_GetTicks();
    s_lastTickMs = s_startTicks;

    std::string logFilename = "psp_memlog.log";

    FILE *ini = fopen(kIniFilename, "rb");
    if (!ini)
    {
        createDefaultIni();
        ini = fopen(kIniFilename, "rb");
    }

    if (ini)
    {
        char lineBuf[512];
        bool inSection = true;
        while (fgets(lineBuf, sizeof(lineBuf), ini))
        {
            std::string line = trimStr(lineBuf);
            if (line.empty() || line[0] == ';' || line[0] == '#')
                continue;
            if (line.front() == '[' && line.back() == ']')
            {
                std::string sec = lowerStr(trimStr(line.substr(1, line.size() - 2)));
                inSection = (sec == "memorylogger");
                continue;
            }
            if (!inSection) continue;

            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;

            std::string key = lowerStr(trimStr(line.substr(0, eq)));
            std::string val = trimStr(line.substr(eq + 1));

            if (key == "enabled")
                s_enabled = parseBool(val);
            else if (key == "printtostdout")
                s_printStdout = parseBool(val);
            else if (key == "intervalms")
            {
                long ms = strtol(val.c_str(), nullptr, 10);
                if (ms < 100) ms = 100;
                if (ms > 600000) ms = 600000;
                s_intervalMs = (uint32_t)ms;
            }
            else if (key == "file" && !val.empty())
                logFilename = val;
        }
        fclose(ini);
    }

    if (!s_enabled)
    {
        Debug() << "psp_memlog: disabled (edit psp_memlog.ini and set Enabled=1 to enable)";
        return;
    }

    s_logMutex = SDL_CreateMutex();
    s_logFile = fopen(logFilename.c_str(), "wb");
    if (!s_logFile)
    {
        Debug() << "psp_memlog: could not open output file" << logFilename;
        s_enabled = false;
        return;
    }

    fprintf(s_logFile, "=== mkxp-z PSP Memory Log (Game: %s) ===\n",
            (gameTitle && *gameTitle) ? gameTitle : "mkxp-z");
    fprintf(s_logFile,
            "# time_s  frame    fps  heap_kb  peak_heap_kb  arena_kb  tex_kb  tex_cnt  audio_kb  kfree_kb  kmax_kb  tag\n");
    fflush(s_logFile);

    Debug() << "psp_memlog: logging enabled ->" << logFilename << "every" << s_intervalMs << "ms";
}

void pspMemLogSample(const char *tag, int frame, double fps)
{
    if (!s_enabled || !s_logFile) return;

    struct mallinfo mi = mallinfo();
    size_t heapUsed = (size_t)mi.uordblks;
    size_t heapArena = (size_t)mi.arena;
    if (heapUsed > s_peakHeapUsed) s_peakHeapUsed = heapUsed;

    size_t texCount = 0, texBytes = 0, gePeakTex = 0;
    pspGeGetMemStats(texCount, texBytes, gePeakTex);
    if (gePeakTex > s_peakTexBytes) s_peakTexBytes = gePeakTex;
    if (texBytes > s_peakTexBytes) s_peakTexBytes = texBytes;

    size_t audioCount = 0, audioBytes = 0;
    pspAudioGetMemStats(audioCount, audioBytes);
    if (audioBytes > s_peakAudioBytes) s_peakAudioBytes = audioBytes;

    size_t kfree = sceKernelTotalFreeMemSize();
    size_t kmax = sceKernelMaxFreeMemSize();

    uint32_t now = SDL_GetTicks();
    double elapsedSec = (double)(now - s_startTicks) / 1000.0;
    s_lastFrame = frame;

    if (fps < 0.0 || fps > 999.9) fps = 0.0;

    char buf[256];
    snprintf(buf, sizeof(buf),
             "%8.2f %6d %6.1f %8u %13u %9u %7u %8u %9u %9u %8u  %s\n",
             elapsedSec,
             frame,
             fps,
             (unsigned)(heapUsed / 1024),
             (unsigned)(s_peakHeapUsed / 1024),
             (unsigned)(heapArena / 1024),
             (unsigned)(texBytes / 1024),
             (unsigned)texCount,
             (unsigned)(audioBytes / 1024),
             (unsigned)(kfree / 1024),
             (unsigned)(kmax / 1024),
             (tag && *tag) ? tag : "tick");

    if (s_logMutex) SDL_LockMutex(s_logMutex);
    if (s_logFile)
    {
        fputs(buf, s_logFile);
        fflush(s_logFile);
    }
    if (s_logMutex) SDL_UnlockMutex(s_logMutex);

    if (s_printStdout)
    {
        /* Trim trailing newline for Debug() */
        size_t len = strlen(buf);
        if (len > 0 && buf[len - 1] == '\n') buf[len - 1] = '\0';
        Debug() << "MEMLOG" << buf;
    }
}

void pspMemLogTick(int frame, double fps)
{
    if (!s_enabled) return;
    uint32_t now = SDL_GetTicks();
    if (now - s_lastTickMs < s_intervalMs) return;
    s_lastTickMs = now;
    pspMemLogSample("tick", frame, fps);
}

void pspMemLogTerm()
{
    if (!s_inited) return;
    if (s_enabled && s_logFile)
    {
        pspMemLogSample("shutdown", s_lastFrame, 0.0);
        if (s_logMutex) SDL_LockMutex(s_logMutex);
        fprintf(s_logFile,
                "=== Summary: peak_heap_kb=%u peak_tex_kb=%u peak_audio_kb=%u frames=%d ===\n",
                (unsigned)(s_peakHeapUsed / 1024),
                (unsigned)(s_peakTexBytes / 1024),
                (unsigned)(s_peakAudioBytes / 1024),
                s_lastFrame);
        fflush(s_logFile);
        fclose(s_logFile);
        s_logFile = nullptr;
        if (s_logMutex) SDL_UnlockMutex(s_logMutex);
    }
    if (s_logMutex)
    {
        SDL_DestroyMutex(s_logMutex);
        s_logMutex = nullptr;
    }
    s_enabled = false;
    s_inited = false;
}
