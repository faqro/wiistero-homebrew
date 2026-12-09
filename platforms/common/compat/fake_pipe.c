/* pipe() emulation for the console ports (Wii, 3DS).
 *
 * libjuice interrupts its poll() thread by writing to a pipe (so does libdatachannel's PollInterrupter). Neither
 * libogc nor libctru has pipe(), their poll() only understands sockets, and the network stack may not offer loopback
 * UDP, so pipes are in-process counters with fake descriptors that the wrapped poll()/read()/write()/close()
 * recognise. Every other descriptor goes to the real function. Linked with
 * --wrap=poll,read,write,close (see the platform.cmake of each port). Pure C, independent of the rest of Wiistero. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PIPE_FD_BASE 0x6000
#define PIPE_MAX 8

struct FakePipe {
    int used;
    int bytes;
};
static struct FakePipe gPipes[PIPE_MAX];
static pthread_mutex_t gPipeLock = PTHREAD_MUTEX_INITIALIZER;

static int fakeIndex(int fd) {
    int i = (fd - PIPE_FD_BASE) / 2;
    return (fd >= PIPE_FD_BASE && i < PIPE_MAX) ? i : -1;
}
static int fakeIsRead(int fd) { return ((fd - PIPE_FD_BASE) & 1) == 0; }

/* For the port's other wrapped calls (fcntl, ioctl) that must leave fake descriptors alone. */
int wiistero_is_fake_pipe_fd(int fd) { return fakeIndex(fd) >= 0; }

int pipe(int fds[2]) {
    pthread_mutex_lock(&gPipeLock);
    for (int i = 0; i < PIPE_MAX; i++) {
        if (!gPipes[i].used) {
            gPipes[i].used = 1;
            gPipes[i].bytes = 0;
            fds[0] = PIPE_FD_BASE + 2 * i;
            fds[1] = PIPE_FD_BASE + 2 * i + 1;
            pthread_mutex_unlock(&gPipeLock);
            return 0;
        }
    }
    pthread_mutex_unlock(&gPipeLock);
    errno = EMFILE;
    return -1;
}

extern ssize_t __real_read(int fd, void* buf, size_t len);
extern ssize_t __real_write(int fd, const void* buf, size_t len);
extern int __real_close(int fd);
extern int __real_poll(struct pollfd* fds, nfds_t nfds, int timeout);

/* POSIX poll() reports a descriptor that another thread has just closed as POLLNVAL; libjuice relies on that (it
 * polls every connection from one thread while agents are closed from others and re-checks the descriptors after each
 * wake-up). libctru's poll() fails the whole call (EBADF, or ENODEV for a recycled descriptor) instead, which makes
 * libjuice's poll thread give up for good, and the next ICE agent then never gets polled. Restore the POSIX
 * behaviour: find the invalid descriptors, report them as POLLNVAL and poll the rest without waiting. A descriptor
 * counts as invalid only if fcntl() agrees, so everything else keeps the real semantics. WUT's socket layer reports a
 * select() failure it cannot map as errno 10000 + code (the Cemu emulator does that when every descriptor of the
 * call is closed): such an error is checked the same way. */
static int poll_invalid_fd_error(int err) {
    return err == EBADF || err == ENODEV || err == ENOTSOCK || err >= 10000;
}

static int poll_real(struct pollfd* fds, nfds_t nfds, int timeout) {
    int rc = __real_poll(fds, nfds, timeout);
    if (rc >= 0 || !poll_invalid_fd_error(errno)) return rc;
    int pollErrno = errno;

    unsigned char stackBad[32];
    unsigned char* bad = stackBad;
    if (nfds > sizeof stackBad) {
        bad = (unsigned char*)calloc(nfds, 1);
        if (!bad) {
            errno = ENOMEM;
            return -1;
        }
    } else {
        memset(bad, 0, nfds);
    }
    int invalid = 0;
    nfds_t valid = 0;
    for (nfds_t k = 0; k < nfds; k++) {
        fds[k].revents = 0;
        if (fds[k].fd < 0) continue;
        if (fcntl(fds[k].fd, F_GETFL, 0) < 0 && poll_invalid_fd_error(errno)) {
            bad[k] = 1;
            invalid++;
        } else {
            valid++;
        }
    }
    if (!invalid) {
        if (bad != stackBad) free(bad);
        errno = pollErrno;
        return -1;
    }
    int ready = 0;
    if (valid > 0) {
        for (nfds_t k = 0; k < nfds; k++)
            if (bad[k]) fds[k].fd = -fds[k].fd - 2; /* negative: ignored by poll() */
        ready = __real_poll(fds, nfds, 0);
        for (nfds_t k = 0; k < nfds; k++)
            if (bad[k]) fds[k].fd = -(fds[k].fd + 2);
        if (ready < 0) ready = 0;
    }
    for (nfds_t k = 0; k < nfds; k++) {
        if (bad[k]) {
            fds[k].revents = POLLNVAL;
            ready++;
        }
    }
    if (bad != stackBad) free(bad);
    return ready;
}

ssize_t __wrap_read(int fd, void* buf, size_t len) {
    int i = fakeIndex(fd);
    if (i < 0) return __real_read(fd, buf, len);
    ssize_t n = -1;
    pthread_mutex_lock(&gPipeLock);
    if (gPipes[i].used && gPipes[i].bytes > 0 && len > 0) {
        n = (ssize_t)(len < (size_t)gPipes[i].bytes ? len : (size_t)gPipes[i].bytes);
        gPipes[i].bytes -= (int)n;
        memset(buf, 0, (size_t)n);
    } else {
        errno = EAGAIN;
    }
    pthread_mutex_unlock(&gPipeLock);
    return n;
}

ssize_t __wrap_write(int fd, const void* buf, size_t len) {
    int i = fakeIndex(fd);
    if (i < 0) return __real_write(fd, buf, len);
    pthread_mutex_lock(&gPipeLock);
    if (gPipes[i].bytes < 4096) gPipes[i].bytes += (int)(len ? len : 1);
    pthread_mutex_unlock(&gPipeLock);
    return (ssize_t)len;
}

int __wrap_close(int fd) {
    int i = fakeIndex(fd);
    if (i < 0) return __real_close(fd);
    pthread_mutex_lock(&gPipeLock);
    /* the pair is released when its read end is closed; the write end is closed alongside it */
    if (fakeIsRead(fd)) gPipes[i].used = 0;
    pthread_mutex_unlock(&gPipeLock);
    return 0;
}

#define POLL_SLICE_MS 10

int __wrap_poll(struct pollfd* fds, nfds_t nfds, int timeout) {
    int haveFake = 0;
    for (nfds_t k = 0; k < nfds; k++)
        if (fakeIndex(fds[k].fd) >= 0) haveFake = 1;
    if (!haveFake) return poll_real(fds, nfds, timeout);

    /* libjuice polls the sockets of every peer connection from one thread: size the scratch arrays to fit. */
    struct pollfd realStack[32];
    int mapStack[32];
    struct pollfd* real = realStack;
    int* realMap = mapStack;
    if (nfds > 32) {
        real = (struct pollfd*)malloc(nfds * sizeof *real);
        realMap = (int*)malloc(nfds * sizeof *realMap);
        if (!real || !realMap) {
            free(real);
            free(realMap);
            errno = ENOMEM;
            return -1;
        }
    }
    nfds_t realCount = 0;
    for (nfds_t k = 0; k < nfds; k++) {
        fds[k].revents = 0;
        if (fakeIndex(fds[k].fd) < 0) {
            real[realCount] = fds[k];
            real[realCount].revents = 0;
            realMap[realCount++] = (int)k;
        }
    }

    int result = 0;
    unsigned long waited = 0;
    for (;;) {
        int ready = 0;
        pthread_mutex_lock(&gPipeLock);
        for (nfds_t k = 0; k < nfds; k++) {
            int i = fakeIndex(fds[k].fd);
            if (i < 0) continue;
            fds[k].revents = 0;
            if ((fds[k].events & POLLIN) && fakeIsRead(fds[k].fd) && gPipes[i].bytes > 0) fds[k].revents = POLLIN;
            if ((fds[k].events & POLLOUT) && !fakeIsRead(fds[k].fd)) fds[k].revents |= POLLOUT;
            if (fds[k].revents) ready++;
        }
        pthread_mutex_unlock(&gPipeLock);

        int slice = POLL_SLICE_MS;
        if (timeout >= 0 && (unsigned long)timeout - waited < (unsigned long)POLL_SLICE_MS)
            slice = (int)((unsigned long)timeout - waited);
        if (ready > 0) slice = 0;
        if (realCount > 0) {
            int rc = poll_real(real, realCount, slice);
            if (rc < 0) {
                result = rc;
                break;
            }
            for (nfds_t r = 0; r < realCount; r++) {
                fds[realMap[r]].revents = real[r].revents;
                if (real[r].revents) ready++;
            }
        } else if (slice > 0) {
            usleep((useconds_t)slice * 1000);
        }
        if (ready > 0) {
            result = ready;
            break;
        }
        waited += (unsigned long)slice;
        if (timeout >= 0 && waited >= (unsigned long)timeout) break;
    }
    if (real != realStack) {
        free(real);
        free(realMap);
    }
    return result;
}
