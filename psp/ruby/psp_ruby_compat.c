/*
 * Minimal POSIX compatibility shims for Ruby 3.1 on PSP newlib/libcglue.
 */
#include <errno.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <sys/time.h>

int dup2(int oldfd, int newfd)
{
    if (oldfd == newfd)
        return newfd;
    errno = ENOSYS;
    return -1;
}

mode_t umask(mode_t mask)
{
    static mode_t cur = 0022;
    mode_t prev = cur;
    cur = mask & 0777;
    return prev;
}

int chown(const char *path, uid_t owner, gid_t group)
{
    (void)path; (void)owner; (void)group;
    return 0;
}

gid_t getgid(void)  { return 0; }
gid_t getegid(void) { return 0; }
pid_t getppid(void) { return 1; }
void endpwent(void) {}

pid_t vfork(void)
{
    errno = ENOSYS;
    return -1;
}

pid_t waitpid(pid_t pid, int *status, int options)
{
    (void)pid; (void)status; (void)options;
    errno = ENOSYS;
    return -1;
}

long sysconf(int name)
{
    switch (name) {
#ifdef _SC_PAGESIZE
    case _SC_PAGESIZE: return 4096;
#endif
#if defined(_SC_PAGE_SIZE) && (!defined(_SC_PAGESIZE) || _SC_PAGE_SIZE != _SC_PAGESIZE)
    case _SC_PAGE_SIZE: return 4096;
#endif
#ifdef _SC_CLK_TCK
    case _SC_CLK_TCK: return 100;
#endif
#ifdef _SC_OPEN_MAX
    case _SC_OPEN_MAX: return 64;
#endif
#ifdef _SC_NGROUPS_MAX
    case _SC_NGROUPS_MAX: return 16;
#endif
    default:
        errno = EINVAL;
        return -1;
    }
}

typedef unsigned int nfds_t;
struct pollfd {
    int fd;
    short events;
    short revents;
};
#define POLLIN   0x0001
#define POLLOUT  0x0004
#define POLLERR  0x0008
#define POLLHUP  0x0010
#define POLLNVAL 0x0020

int poll(struct pollfd *fds, nfds_t nfds, int timeout)
{
    fd_set rfds, wfds, efds;
    int maxfd = -1;
    FD_ZERO(&rfds);
    FD_ZERO(&wfds);
    FD_ZERO(&efds);

    for (nfds_t i = 0; i < nfds; i++) {
        fds[i].revents = 0;
        if (fds[i].fd >= 0 && fds[i].fd < FD_SETSIZE) {
            if (fds[i].events & POLLIN)  FD_SET(fds[i].fd, &rfds);
            if (fds[i].events & POLLOUT) FD_SET(fds[i].fd, &wfds);
            FD_SET(fds[i].fd, &efds);
            if (fds[i].fd > maxfd) maxfd = fds[i].fd;
        }
    }

    if (maxfd < 0) {
        if (timeout < 0) timeout = 20;
        if (timeout > 0) usleep((useconds_t)timeout * 1000);
        return 0;
    }

    struct timeval tv, *tvp = NULL;
    if (timeout >= 0) {
        tv.tv_sec = timeout / 1000;
        tv.tv_usec = (timeout % 1000) * 1000;
        tvp = &tv;
    }
    int r = select(maxfd + 1, &rfds, &wfds, &efds, tvp);
    if (r <= 0) return r;

    int ready = 0;
    for (nfds_t i = 0; i < nfds; i++) {
        if (fds[i].fd >= 0 && fds[i].fd < FD_SETSIZE) {
            if (FD_ISSET(fds[i].fd, &rfds)) fds[i].revents |= POLLIN;
            if (FD_ISSET(fds[i].fd, &wfds)) fds[i].revents |= POLLOUT;
            if (FD_ISSET(fds[i].fd, &efds)) fds[i].revents |= POLLERR;
            if (fds[i].revents) ready++;
        }
    }
    return ready;
}
