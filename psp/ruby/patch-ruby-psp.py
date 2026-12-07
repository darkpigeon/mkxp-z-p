#!/usr/bin/env python3
"""Idempotent PSP patches for Ruby 3.1.3 source tree."""
import pathlib, sys

src = pathlib.Path(sys.argv[1])

def patch_once(relpath, old, new):
    p = src / relpath
    t = p.read_text()
    if new in t:
        return
    if old not in t:
        print(f"WARN: pattern not found in {relpath}")
        return
    p.write_text(t.replace(old, new, 1))
    print(f"Patched {relpath}")

# 1. cont.c
patch_once(
    "cont.c",
    "#ifndef _WIN32\n#include <unistd.h>\n#include <sys/mman.h>\n#endif",
    "#ifndef _WIN32\n#include <unistd.h>\n#ifdef HAVE_SYS_MMAN_H\n#include <sys/mman.h>\n#endif\n#endif",
)
patch_once(
    "cont.c",
    "#define FIBER_POOL_INITIAL_SIZE 8\n#define FIBER_POOL_ALLOCATION_MAXIMUM_SIZE 32",
    "#ifdef __PSP__\n#define FIBER_POOL_INITIAL_SIZE 2\n#define FIBER_POOL_ALLOCATION_MAXIMUM_SIZE 8\n#else\n#define FIBER_POOL_INITIAL_SIZE 8\n#define FIBER_POOL_ALLOCATION_MAXIMUM_SIZE 32\n#endif",
)
patch_once(
    "cont.c",
    """#if defined(_WIN32)
        void * base = VirtualAlloc(0, (*count)*stride, MEM_COMMIT, PAGE_READWRITE);

        if (!base) {
            *count = (*count) >> 1;
        }
        else {
            return base;
        }
#else""",
    """#if defined(_WIN32)
        void * base = VirtualAlloc(0, (*count)*stride, MEM_COMMIT, PAGE_READWRITE);

        if (!base) {
            *count = (*count) >> 1;
        }
        else {
            return base;
        }
#elif defined(__PSP__)
        void * base = calloc(1, (*count)*stride);
        if (!base) {
            *count = (*count) >> 1;
        }
        else {
            return base;
        }
#else""",
)
patch_once(
    "cont.c",
    """#if defined(_WIN32)
        DWORD old_protect;

        if (!VirtualProtect(page, RB_PAGE_SIZE, PAGE_READWRITE | PAGE_GUARD, &old_protect)) {
            VirtualFree(allocation->base, 0, MEM_RELEASE);
            rb_raise(rb_eFiberError, "can't set a guard page: %s", ERRNOMSG);
        }
#else""",
    """#if defined(_WIN32)
        DWORD old_protect;

        if (!VirtualProtect(page, RB_PAGE_SIZE, PAGE_READWRITE | PAGE_GUARD, &old_protect)) {
            VirtualFree(allocation->base, 0, MEM_RELEASE);
            rb_raise(rb_eFiberError, "can't set a guard page: %s", ERRNOMSG);
        }
#elif defined(__PSP__)
        (void)page; /* PSP has no MMU guard pages */
#else""",
)
patch_once(
    "cont.c",
    """#ifdef _WIN32
    VirtualFree(allocation->base, 0, MEM_RELEASE);
#else
    munmap(allocation->base, allocation->stride * allocation->count);
#endif""",
    """#ifdef _WIN32
    VirtualFree(allocation->base, 0, MEM_RELEASE);
#elif defined(__PSP__)
    free(allocation->base);
#else
    munmap(allocation->base, allocation->stride * allocation->count);
#endif""",
)

# 2. gc.c
patch_once(
    "gc.c",
    "#ifndef _WIN32\n#include <unistd.h>\n#include <sys/mman.h>\n#endif",
    "#ifndef _WIN32\n#include <unistd.h>\n#ifdef HAVE_SYS_MMAN_H\n#include <sys/mman.h>\n#endif\n#endif",
)
patch_once(
    "gc.c",
    """static void
lock_page_body(rb_objspace_t *objspace, struct heap_page_body *body)
{
#if defined(_WIN32)
    DWORD old_protect;

    if (!VirtualProtect(body, HEAP_PAGE_SIZE, PAGE_NOACCESS, &old_protect)) {
#else
    if (mprotect(body, HEAP_PAGE_SIZE, PROT_NONE)) {
#endif
        rb_bug("Couldn't protect page %p, errno: %s", (void *)body, strerror(errno));
    }
    else {
        gc_report(5, objspace, "Protecting page in move %p\\n", (void *)body);
    }
}

static void
unlock_page_body(rb_objspace_t *objspace, struct heap_page_body *body)
{
#if defined(_WIN32)
    DWORD old_protect;

    if (!VirtualProtect(body, HEAP_PAGE_SIZE, PAGE_READWRITE, &old_protect)) {
#else
    if (mprotect(body, HEAP_PAGE_SIZE, PROT_READ | PROT_WRITE)) {
#endif
        rb_bug("Couldn't unprotect page %p, errno: %s", (void *)body, strerror(errno));
    }
    else {
        gc_report(5, objspace, "Unprotecting page in move %p\\n", (void *)body);
    }
}""",
    """static void
lock_page_body(rb_objspace_t *objspace, struct heap_page_body *body)
{
#if defined(__PSP__)
    (void)objspace; (void)body;
#elif defined(_WIN32)
    DWORD old_protect;

    if (!VirtualProtect(body, HEAP_PAGE_SIZE, PAGE_NOACCESS, &old_protect)) {
        rb_bug("Couldn't protect page %p, errno: %s", (void *)body, strerror(errno));
    }
    else {
        gc_report(5, objspace, "Protecting page in move %p\\n", (void *)body);
    }
#else
    if (mprotect(body, HEAP_PAGE_SIZE, PROT_NONE)) {
        rb_bug("Couldn't protect page %p, errno: %s", (void *)body, strerror(errno));
    }
    else {
        gc_report(5, objspace, "Protecting page in move %p\\n", (void *)body);
    }
#endif
}

static void
unlock_page_body(rb_objspace_t *objspace, struct heap_page_body *body)
{
#if defined(__PSP__)
    (void)objspace; (void)body;
#elif defined(_WIN32)
    DWORD old_protect;

    if (!VirtualProtect(body, HEAP_PAGE_SIZE, PAGE_READWRITE, &old_protect)) {
        rb_bug("Couldn't unprotect page %p, errno: %s", (void *)body, strerror(errno));
    }
    else {
        gc_report(5, objspace, "Unprotecting page in move %p\\n", (void *)body);
    }
#else
    if (mprotect(body, HEAP_PAGE_SIZE, PROT_READ | PROT_WRITE)) {
        rb_bug("Couldn't unprotect page %p, errno: %s", (void *)body, strerror(errno));
    }
    else {
        gc_report(5, objspace, "Unprotecting page in move %p\\n", (void *)body);
    }
#endif
}""",
)
patch_once(
    "gc.c",
    """    // run handler
    read_barrier_handler((uintptr_t)info->si_addr);

    // reset SEGV/BUS handlers
    sigaction(SIGBUS, &prev_sigbus, NULL);
    sigaction(SIGSEGV, &prev_sigsegv, NULL);
    sigprocmask(SIG_SETMASK, &prev_set, NULL);
}

static void
uninstall_handlers(void)
{
    sigaction(SIGBUS, &old_sigbus_handler, NULL);
    sigaction(SIGSEGV, &old_sigsegv_handler, NULL);
}

static void
install_handlers(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(struct sigaction));
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = read_barrier_signal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;

    sigaction(SIGBUS, &action, &old_sigbus_handler);
    sigaction(SIGSEGV, &action, &old_sigsegv_handler);
}""",
    """#ifndef __PSP__
    // run handler
    read_barrier_handler((uintptr_t)info->si_addr);
#else
    (void)info;
#endif

    // reset SEGV/BUS handlers
    sigaction(SIGBUS, &prev_sigbus, NULL);
    sigaction(SIGSEGV, &prev_sigsegv, NULL);
    sigprocmask(SIG_SETMASK, &prev_set, NULL);
}

static void
uninstall_handlers(void)
{
#ifndef __PSP__
    sigaction(SIGBUS, &old_sigbus_handler, NULL);
    sigaction(SIGSEGV, &old_sigsegv_handler, NULL);
#endif
}

static void
install_handlers(void)
{
#ifndef __PSP__
    struct sigaction action;
    memset(&action, 0, sizeof(struct sigaction));
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = read_barrier_signal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;

    sigaction(SIGBUS, &action, &old_sigbus_handler);
    sigaction(SIGSEGV, &action, &old_sigsegv_handler);
#endif
}""",
)
patch_once(
    "gc.c",
    """    if (USE_MMAP_ALIGNED_ALLOC) {
        GC_ASSERT(alignment % sysconf(_SC_PAGE_SIZE) == 0);

        char *ptr = mmap(NULL, alignment + size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);""",
    """#ifdef HAVE_MMAP
    if (USE_MMAP_ALIGNED_ALLOC) {
        GC_ASSERT(alignment % sysconf(_SC_PAGE_SIZE) == 0);

        char *ptr = mmap(NULL, alignment + size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);""",
)
patch_once(
    "gc.c",
    """        res = (void *)aligned;
    }
    else {
# if defined(HAVE_POSIX_MEMALIGN)""",
    """        res = (void *)aligned;
    }
    else
#endif
    {
# if defined(HAVE_POSIX_MEMALIGN)""",
)
patch_once(
    "gc.c",
    """    if (USE_MMAP_ALIGNED_ALLOC) {
        GC_ASSERT(size % sysconf(_SC_PAGE_SIZE) == 0);
        if (munmap(ptr, size)) {
            rb_bug("rb_aligned_free: munmap failed");
        }
    }
    else {""",
    """#ifdef HAVE_MMAP
    if (USE_MMAP_ALIGNED_ALLOC) {
        GC_ASSERT(size % sysconf(_SC_PAGE_SIZE) == 0);
        if (munmap(ptr, size)) {
            rb_bug("rb_aligned_free: munmap failed");
        }
    }
    else
#endif
    {""",
)

# 3. file.c: newlib has 16-bit signed dev_t so DEVT2NUM expands to SHORT2NUM
patch_once(
    "file.c",
    '#include "ruby/internal/config.h"',
    '#include "ruby/internal/config.h"\n#if defined(__PSP__) && !defined(SHORT2NUM)\n#define SHORT2NUM(x) INT2NUM(x)\n#endif',
)

# 4. io_buffer.c: no sys/mman.h or mmap on PSP
patch_once(
    "io_buffer.c",
    "#ifdef _WIN32\n#else\n#include <unistd.h>\n#include <sys/mman.h>\n#endif",
    "#ifdef _WIN32\n#else\n#include <unistd.h>\n#ifdef HAVE_SYS_MMAN_H\n#include <sys/mman.h>\n#endif\n#endif",
)
patch_once(
    "io_buffer.c",
    """    void * base = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

    if (base == MAP_FAILED) {
        rb_sys_fail("io_buffer_map_memory:mmap");
    }""",
    """#ifdef HAVE_MMAP
    void * base = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);

    if (base == MAP_FAILED) {
        rb_sys_fail("io_buffer_map_memory:mmap");
    }
#else
    void * base = calloc(1, size);
    if (!base) {
        rb_sys_fail("io_buffer_map_memory:calloc");
    }
#endif""",
)
patch_once(
    "io_buffer.c",
    """    int protect = PROT_READ, access = 0;

    if (flags & RB_IO_BUFFER_READONLY) {
        data->flags |= RB_IO_BUFFER_READONLY;
    }
    else {
        protect |= PROT_WRITE;
    }

    if (flags & RB_IO_BUFFER_PRIVATE) {
        data->flags |= RB_IO_BUFFER_PRIVATE;
    }
    else {
        // This buffer refers to external data.
        data->flags |= RB_IO_BUFFER_EXTERNAL;
        access |= MAP_SHARED;
    }

    void *base = mmap(NULL, size, protect, access, descriptor, offset);

    if (base == MAP_FAILED) {
        rb_sys_fail("io_buffer_map_file:mmap");
    }""",
    """#ifdef HAVE_MMAP
    int protect = PROT_READ, access = 0;

    if (flags & RB_IO_BUFFER_READONLY) {
        data->flags |= RB_IO_BUFFER_READONLY;
    }
    else {
        protect |= PROT_WRITE;
    }

    if (flags & RB_IO_BUFFER_PRIVATE) {
        data->flags |= RB_IO_BUFFER_PRIVATE;
    }
    else {
        // This buffer refers to external data.
        data->flags |= RB_IO_BUFFER_EXTERNAL;
        access |= MAP_SHARED;
    }

    void *base = mmap(NULL, size, protect, access, descriptor, offset);

    if (base == MAP_FAILED) {
        rb_sys_fail("io_buffer_map_file:mmap");
    }
#else
    (void)descriptor; (void)offset; (void)flags; (void)size;
    void *base = NULL;
    rb_raise(rb_eNotImpError, "IO::Buffer.map is not supported on PSP");
#endif""",
)

# 6. process.c: no waitpid/wait4 on PSP
patch_once(
    "process.c",
    """#if defined HAVE_WAITPID
    return waitpid(pid, st, flags);
#elif defined HAVE_WAIT4
    return wait4(pid, st, flags, NULL);
#else
#  error waitpid or wait4 is required.
#endif""",
    """#if defined HAVE_WAITPID
    return waitpid(pid, st, flags);
#elif defined HAVE_WAIT4
    return wait4(pid, st, flags, NULL);
#elif defined(__PSP__)
    (void)pid; (void)st; (void)flags;
    errno = ENOSYS;
    return -1;
#else
#  error waitpid or wait4 is required.
#endif""",
)

# 7. thread_pthread.c: pollfd shim + guard posix_signal on PSP (no pipes/sigaction)
patch_once(
    "thread_pthread.c",
    "#define BUSY_WAIT_SIGNALS (0)",
    """#ifdef __PSP__
#define BUSY_WAIT_SIGNALS (1)
#ifndef POLLIN
typedef unsigned int nfds_t;
struct pollfd { int fd; short events; short revents; };
#define POLLIN   0x0001
#define POLLOUT  0x0004
#define POLLERR  0x0008
#define POLLHUP  0x0010
#define POLLNVAL 0x0020
extern int poll(struct pollfd *fds, nfds_t nfds, int timeout);
#endif
#else
#define BUSY_WAIT_SIGNALS (0)
#endif""",
)
patch_once(
    "thread_pthread.c",
    "    posix_signal(SIGVTALRM, null_func);",
    """#ifdef HAVE_SIGACTION
    posix_signal(SIGVTALRM, null_func);
#endif""",
)

# 8. addr2line.c: disable ELF mmap backtrace on PSP
patch_once(
    "addr2line.c",
    "#if defined(USE_ELF) || defined(HAVE_MACH_O_LOADER_H)",
    "#if (defined(USE_ELF) || defined(HAVE_MACH_O_LOADER_H)) && !defined(__PSP__)",
)
patch_once(
    "addr2line.c",
    "#else /* defined(USE_ELF) */\n#error not supported\n#endif",
    "#else /* defined(USE_ELF) */\nvoid rb_dump_backtrace_with_lines(int num_traces, void **traces) { (void)num_traces; (void)traces; }\n#endif",
)

# 9. io.c: PSP libcglue does not support fcntl(F_GETFD/F_SETFD/FD_CLOEXEC)
patch_once(
    "io.c",
    "#if defined(HAVE_FCNTL) && defined(F_GETFD) && defined(F_SETFD) && defined(FD_CLOEXEC)",
    "#if defined(HAVE_FCNTL) && defined(F_GETFD) && defined(F_SETFD) && defined(FD_CLOEXEC) && !defined(__PSP__)",
)
patch_once(
    "io.c",
    "#if defined(O_CLOEXEC) && defined(F_GETFD)",
    "#if defined(O_CLOEXEC) && defined(F_GETFD) && !defined(__PSP__)",
)
patch_once(
    "io_buffer.c",
    """#ifdef _WIN32
    VirtualFree(base, 0, MEM_RELEASE);
#else
    munmap(base, size);
#endif""",
    """#ifdef _WIN32
    VirtualFree(base, 0, MEM_RELEASE);
#elif defined(__PSP__)
    (void)size;
    free(base);
#else
    munmap(base, size);
#endif""",
)

# 5. transient_heap.c: cap transient heap to 2 MB on PSP (default is 32 MB!)
patch_once(
    "transient_heap.c",
    "#ifndef TRANSIENT_HEAP_TOTAL_SIZE\n#define TRANSIENT_HEAP_TOTAL_SIZE  (1024 * 1024 *   32) /* 32 MB */\n#endif",
    "#ifndef TRANSIENT_HEAP_TOTAL_SIZE\n#ifdef __PSP__\n#define TRANSIENT_HEAP_TOTAL_SIZE  (1024 * 1024 *    2) /* 2 MB on PSP */\n#else\n#define TRANSIENT_HEAP_TOTAL_SIZE  (1024 * 1024 *   32) /* 32 MB */\n#endif\n#endif",
)

# 10. mkxp-z Ruby 3.1 compatibility patches (from subprojects/packagefiles/ruby-3.1-mkxp-z-patches.patch)
patch_once(
    "class.c",
    """\tif (rb_class_real(RCLASS_SUPER(klass)) != super) {
\t    rb_raise(rb_eTypeError, "superclass mismatch for class %s", name);
\t}

        /* Class may have been defined in Ruby and not pin-rooted */
        rb_vm_add_root_module(klass);
\treturn klass;
    }
    if (!super) {""",
    """\tif (rb_class_real(RCLASS_SUPER(klass)) != super) {
        // edited for mkxp-z
        goto override_class;
\t}

        /* Class may have been defined in Ruby and not pin-rooted */
        rb_vm_add_root_module(klass);
\treturn klass;
    }
override_class:
    if (!super) {""",
)
patch_once(
    "sprintf.c",
    """    if (posarg >= 0 && nextarg < argc) {
\tconst char *mesg = "too many arguments for format string";
\tif (RTEST(ruby_debug)) rb_raise(rb_eArgError, "%s", mesg);
\tif (RTEST(ruby_verbose)) rb_warn("%s", mesg);
    }""",
    """#if 0
    if (posarg >= 0 && nextarg < argc) {
\tconst char *mesg = "too many arguments for format string";
\tif (RTEST(ruby_debug)) rb_raise(rb_eArgError, "%s", mesg);
\tif (RTEST(ruby_verbose)) rb_warn("%s", mesg);
    }
#endif""",
)
patch_once(
    "vm_eval.c",
    "    /* receiver specified form for private method */\n    if (UNLIKELY(visi != METHOD_VISI_PUBLIC)) {",
    "    /* receiver specified form for private method */\n    // public/private methods are disabled in mkxp-z\n    if (0) {",
)
patch_once(
    "vm_insnhelper.c",
    """\t  case METHOD_VISI_PUBLIC: /* likely */
            return vm_call_method_each_type(ec, cfp, calling);

\t  case METHOD_VISI_PRIVATE:""",
    """\t  case METHOD_VISI_PUBLIC: /* likely */
call_anyway:
            return vm_call_method_each_type(ec, cfp, calling);

\t  case METHOD_VISI_PRIVATE:
        goto call_anyway;""",
)
patch_once(
    "vm_insnhelper.c",
    "\t  case METHOD_VISI_PROTECTED:\n\t    if (!(vm_ci_flag(ci) & VM_CALL_OPT_SEND)) {",
    "\t  case METHOD_VISI_PROTECTED:\n        goto call_anyway;\n\t    if (!(vm_ci_flag(ci) & VM_CALL_OPT_SEND)) {",
)
patch_once(
    "vm_insnhelper.c",
    """\tVALUE tmp = rb_class_real(RCLASS_SUPER(klass));

\tif (tmp != super) {""",
    """\tVALUE tmp = rb_class_real(RCLASS_SUPER(klass));

\tif (0) { (void)tmp;""",
)
