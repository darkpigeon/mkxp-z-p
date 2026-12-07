/*
 * mkxp-z PSP port - step 3 verification: Ruby 3.1 MRI on PSP.
 *
 * Runs Ruby evaluation, Fiber (MIPS32 coroutine), Zlib, Marshal, and GC
 * on a thread with a 1 MB stack and prints results + free memory to stdout.
 */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <psppower.h>
#include <pspsysmem.h>
#include <stdio.h>
#include <stdlib.h>
#include <ruby.h>

PSP_MODULE_INFO("mkxpz_ruby_test", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(1024);
PSP_HEAP_SIZE_KB(-2048);

static void print_mem(const char *tag)
{
    void *blocks[64];
    int mb = 0;
    while (mb < 64 && (blocks[mb] = malloc(1024 * 1024)) != NULL) mb++;
    while (mb > 0) free(blocks[--mb]);
    /* re-count accurately */
    mb = 0;
    while (mb < 64 && (blocks[mb] = malloc(1024 * 1024)) != NULL) mb++;
    int avail = mb;
    while (mb > 0) free(blocks[--mb]);
    printf("[ruby-psp] mem(%s): heap_free~%d MB\n", tag, avail);
    fflush(stdout);
}

static VALUE eval_body(VALUE arg)
{
    return rb_eval_string((const char *)arg);
}

static void run_script(const char *label, const char *code)
{
    int state = 0;
    VALUE res = rb_protect(eval_body, (VALUE)code, &state);
    if (state) {
        VALUE exc = rb_errinfo();
        VALUE msg = rb_inspect(exc);
        printf("[ruby-psp] FAIL %s: %s\n", label, StringValueCStr(msg));
        rb_set_errinfo(Qnil);
    } else {
        VALUE str = rb_inspect(res);
        printf("[ruby-psp] PASS %s => %s\n", label, StringValueCStr(str));
    }
    fflush(stdout);
}

extern void Init_ext(void);
extern void Init_enc(void);

int main(int argc, char **argv)
{
    scePowerSetClockFrequency(333, 333, 166);
    pspDebugScreenInit();
    pspDebugScreenPrintf("mkxp-z PSP Ruby 3.1 test\n");

    print_mem("before ruby_init");

    ruby_sysinit(&argc, &argv);
    RUBY_INIT_STACK;
    ruby_init();

    char *fake_argv[] = { (char *)"mkxp-z", (char *)"-e", (char *)"" };
    ruby_options(3, fake_argv);
    Init_ext();

    print_mem("after ruby_init");

    run_script("version", "RUBY_DESCRIPTION");
    run_script("math", "(1..100).sum + (3.14159 * 2).round(2)");
    run_script("fiber",
        "f = Fiber.new { Fiber.yield 10; Fiber.yield 20; 30 }; "
        "[f.resume, f.resume, f.resume]");
    run_script("marshal",
        "data = Marshal.dump({title: 'RMXP', map: [1, 2, 3], ver: 1.0}); "
        "Marshal.load(data)");
    run_script("zlib",
        "require 'zlib'; "
        "z = Zlib::Deflate.deflate('hello mkxp-z on psp ' * 20); "
        "[z.bytesize, Zlib::Inflate.inflate(z).bytesize]");
    run_script("gc", "GC.start; GC.stat(:heap_live_slots)");

    print_mem("after tests");

    ruby_cleanup(0);
    print_mem("after ruby_cleanup");

    printf("[ruby-psp] ALL DONE\n");
    fflush(stdout);
    pspDebugScreenPrintf("Done! Check PPSSPP log.\n");
    sceKernelDelayThread(1 * 1000 * 1000);
    sceKernelExitGame();
    return 0;
}
