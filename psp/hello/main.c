/*
 * mkxp-z PSP port - step 1 smoke test.
 *
 * Verifies the toolchain -> EBOOT -> PPSSPP loop:
 *   - exit callback (HOME button)
 *   - 333 MHz clock
 *   - large-memory (64 MB model) heap availability
 *   - GE (sceGu) init, double buffering, clear + 2D sprite + textured quad
 *     sampled directly from main RAM (the approach planned for Bitmaps)
 *   - controller input
 *   - stdout logging (visible in PPSSPP's log window)
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspctrl.h>
#include <psppower.h>
#include <pspsysmem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PSP_MODULE_INFO("mkxpz_hello", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024); /* take all user memory except 1 MB */

#define BUF_WIDTH 512
#define SCR_WIDTH 480
#define SCR_HEIGHT 272

static unsigned int __attribute__((aligned(16))) list[262144];
static volatile int running = 1;

/* ---- exit callback ---------------------------------------------------- */
static int exit_cb(int a, int b, void *c) { (void)a; (void)b; (void)c; running = 0; return 0; }
static int cb_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    int id = sceKernelCreateCallback("exit_cb", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}
static void setup_callbacks(void)
{
    int th = sceKernelCreateThread("cb_thread", cb_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);
}

/* ---- vertices --------------------------------------------------------- */
typedef struct { unsigned int color; short x, y, z; } ColVert;
typedef struct { unsigned short u, v; short x, y, z; } TexVert;

/* 64x64 RGBA8888 checker texture living in main RAM */
static unsigned int __attribute__((aligned(16))) tex[64 * 64];

static void make_texture(void)
{
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
            tex[y * 64 + x] = (((x >> 3) ^ (y >> 3)) & 1) ? 0xFF2080FF : 0x80FFFFFF;
    sceKernelDcacheWritebackRange(tex, sizeof(tex));
}

int main(void)
{
    setup_callbacks();
    scePowerSetClockFrequency(333, 333, 166);

    printf("[mkxpz-psp] hello: total free %u KB, max block %u KB\n",
           (unsigned)(sceKernelTotalFreeMemSize() / 1024),
           (unsigned)(sceKernelMaxFreeMemSize() / 1024));

    /* how much does malloc really give us? (probe in 1 MB steps) */
    {
        void *blocks[64]; int n = 0;
        while (n < 64 && (blocks[n] = malloc(1024 * 1024)) != NULL) n++;
        printf("[mkxpz-psp] malloc probe: %d MB available to the heap\n", n);
        while (n > 0) free(blocks[--n]);
    }

    make_texture();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    /* VRAM layout (offsets relative to VRAM base): 2 x 8888 framebuffers */
    void *fbp0 = (void *)0;
    void *fbp1 = (void *)(BUF_WIDTH * SCR_HEIGHT * 4);

    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, fbp1, BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuShadeModel(GU_SMOOTH);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    int frame = 0, px = 200, py = 100;
    unsigned int last_buttons = 0;
    SceCtrlData pad;

    while (running) {
        sceCtrlReadBufferPositive(&pad, 1);
        if (pad.Buttons & PSP_CTRL_LEFT)  px -= 2;
        if (pad.Buttons & PSP_CTRL_RIGHT) px += 2;
        if (pad.Buttons & PSP_CTRL_UP)    py -= 2;
        if (pad.Buttons & PSP_CTRL_DOWN)  py += 2;
        unsigned int pressed = pad.Buttons & ~last_buttons;
        if (pressed & PSP_CTRL_CROSS) printf("[mkxpz-psp] CROSS pressed at frame %d\n", frame);
        last_buttons = pad.Buttons;

        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFF000000 | ((frame & 0xFF) << 8)); /* ABGR: pulsing green */
        sceGuClear(GU_COLOR_BUFFER_BIT);

        /* flat-colored gradient quad (vertex colors, no texture) */
        sceGuDisable(GU_TEXTURE_2D);
        ColVert *cv = (ColVert *)sceGuGetMemory(2 * sizeof(ColVert));
        cv[0] = (ColVert){0xFF0000FF, 20, 20, 0};
        cv[1] = (ColVert){0xFFFF0000, 180, 120, 0};
        sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, cv);

        /* textured quad sampled directly from RAM, half-transparent via vertex alpha */
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexMode(GU_PSM_8888, 0, 0, 0);
        sceGuTexImage(0, 64, 64, 64, tex);
        sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
        sceGuTexFilter(GU_LINEAR, GU_LINEAR);
        sceGuColor(0xC0FFFFFF);
        TexVert *tv = (TexVert *)sceGuGetMemory(2 * sizeof(TexVert));
        tv[0] = (TexVert){0, 0, (short)px, (short)py, 0};
        tv[1] = (TexVert){64, 64, (short)(px + 128), (short)(py + 128), 0};
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, tv);

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();

        if (frame % 300 == 0)
            printf("[mkxpz-psp] frame %d alive\n", frame);
        frame++;
    }

    sceGuTerm();
    printf("[mkxpz-psp] exiting cleanly\n");
    sceKernelExitGame();
    return 0;
}
