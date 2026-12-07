#ifndef COROUTINE_MIPS32_CONTEXT_H
#define COROUTINE_MIPS32_CONTEXT_H 1

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define COROUTINE __attribute__((noreturn)) void
#define COROUTINE_LIMITED_ADDRESS_SPACE

struct coroutine_context
{
    void **stack_pointer;
    void *argument;
};

typedef COROUTINE(*coroutine_start)(struct coroutine_context *from, struct coroutine_context *self);

static inline void coroutine_initialize_main(struct coroutine_context *context)
{
    context->stack_pointer = NULL;
}

static inline void coroutine_initialize(
    struct coroutine_context *context,
    coroutine_start start,
    void *stack,
    size_t size
)
{
    assert(start && stack && size >= 1024);

    /* Stack grows down. Align to 16 bytes and reserve 16 bytes for O32 arg save area. */
    uintptr_t top = ((uintptr_t)((char *)stack + size) & ~(uintptr_t)0xF) - 16;
    uint32_t *frame = (uint32_t *)(top - 96);

    memset(frame, 0, 96);
    frame[9] = (uint32_t)(uintptr_t)start; /* offset 36 = saved $ra */

    context->stack_pointer = (void **)frame;
}

struct coroutine_context *coroutine_transfer(struct coroutine_context *current, struct coroutine_context *target);

static inline void coroutine_destroy(struct coroutine_context *context)
{
    (void)context;
}

#endif /* COROUTINE_MIPS32_CONTEXT_H */
