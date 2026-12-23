#pragma once
#include <signal.h>
#include <pthread.h>

typedef struct HwWrite {
    int fd;
    size_t size, offset;
    uint8_t *bytes;
    struct wl_list link;
} HwWrite;

static bool hw_drain(HwWrite *w) {
    sigset_t mask, prior, pending;
    sigemptyset(&mask);
    sigaddset(&mask, SIGPIPE);
    if (pthread_sigmask(SIG_BLOCK, &mask, &prior)) return false;
    sigpending(&pending);
    bool blocked = false;
    while (w->offset < w->size) {
        ssize_t n = write(w->fd, w->bytes + w->offset, w->size - w->offset);
        if (n > 0) {
            w->offset += n;
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) blocked = true;
        if (n < 0 && errno == EPIPE && !sigismember(&pending, SIGPIPE)) {
            struct timespec zero = {0};
            while (sigtimedwait(&mask, NULL, &zero) < 0 && errno == EINTR) {}
        }
        break;
    }
    pthread_sigmask(SIG_SETMASK, &prior, NULL);
    return blocked;
}
