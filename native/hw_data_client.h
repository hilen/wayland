#pragma once
#include <signal.h>
#include <pthread.h>
#include <sys/socket.h>

enum { HW_TRANSFER_LIMIT = 16 * 1024 * 1024 };

typedef struct HwRead {
    int fd;
    size_t size, capacity;
    uint8_t *bytes;
    int status;
} HwRead;

typedef struct HwWrite {
    int fd;
    size_t size, offset;
    uint8_t *bytes;
    struct wl_list link;
} HwWrite;

typedef struct HwIncoming {
    struct wl_data_offer *offer;
    uint32_t actions, action;
    char *mime;
    struct wl_list link;
} HwIncoming;

typedef struct HwOutgoing {
    struct wl_data_source *source;
    struct wl_list *writes;
    char *mime;
    uint8_t *bytes;
    size_t size;
    bool cancelled, performed, finished;
    uint32_t action;
} HwOutgoing;

typedef struct HwExchange {
    HwInput *input;
    struct wl_data_device_manager *manager;
    struct wl_data_device *device;
    struct wl_list offers, writes;
    HwIncoming *selection, *drag;
    HwOutgoing *clipboard, *outbound;
    uint32_t target;
    int32_t x, y;
    bool dropped;
} HwExchange;

static void hw_outgoing_free(HwOutgoing *out) {
    if (!out) return;
    if (out->source) wl_data_source_destroy(out->source);
    free(out->mime);
    free(out->bytes);
    free(out);
}

static void hw_write_free(HwWrite *w) {
    wl_list_remove(&w->link);
    close(w->fd);
    free(w->bytes);
    free(w);
}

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

static bool hw_progress(HwExchange *e) {
    HwWrite *w, *next;
    wl_list_for_each_safe(w, next, &e->writes, link)
        if (!hw_drain(w)) hw_write_free(w);
    return !wl_list_empty(&e->writes);
}

static void hw_source_send(void *data, struct wl_data_source *source, const char *mime, int fd) {
    HwOutgoing *out = data;
    if (strcmp(out->mime, mime) || wl_list_length(out->writes) >= 8 ||
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) < 0) {
        close(fd);
        return;
    }
    HwWrite *w = calloc(1, sizeof *w);
    if (!w || !(w->bytes = malloc(out->size + 1))) {
        free(w);
        close(fd);
        return;
    }
    w->fd = fd;
    w->size = out->size;
    if (w->size) memcpy(w->bytes, out->bytes, w->size);
    wl_list_insert(out->writes, &w->link);
    if (!hw_drain(w)) hw_write_free(w);
}
static void hw_source_cancel(void *data, struct wl_data_source *source) {
    HwOutgoing *out = data;
    out->cancelled = true;
}
static void hw_source_target(void *data, struct wl_data_source *source, const char *mime) {}
static void hw_performed(void *data, struct wl_data_source *source) {
    HwOutgoing *out = data;
    out->performed = true;
}
static void hw_finished(void *data, struct wl_data_source *source) {
    HwOutgoing *out = data;
    out->finished = true;
}
static void hw_source_action(void *data, struct wl_data_source *source, uint32_t action) {
    HwOutgoing *out = data;
    out->action = action;
}
static const struct wl_data_source_listener hw_source_listener = {
    .send = hw_source_send, .cancelled = hw_source_cancel, .target = hw_source_target,
    .dnd_drop_performed = hw_performed, .dnd_finished = hw_finished, .action = hw_source_action
};

static void hw_mime(void *data, struct wl_data_offer *offer, const char *mime) {
    HwIncoming *in = data;
    if (!in->mime || !strcmp(mime, "text/plain;charset=utf-8")) {
        free(in->mime);
        in->mime = strdup(mime);
    }
}
static void hw_offered_actions(void *data, struct wl_data_offer *offer, uint32_t actions) {
    HwIncoming *in = data;
    in->actions = actions;
}
static void hw_offer_action(void *data, struct wl_data_offer *offer, uint32_t action) {
    HwIncoming *in = data;
    in->action = action;
}
static const struct wl_data_offer_listener hw_offer_listener = {
    .offer = hw_mime, .source_actions = hw_offered_actions, .action = hw_offer_action
};

static void hw_incoming_free(HwIncoming *in) {
    if (!in) return;
    wl_list_remove(&in->link);
    wl_data_offer_destroy(in->offer);
    free(in->mime);
    free(in);
}

static void hw_new_offer(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    HwExchange *e = data;
    HwIncoming *in = calloc(1, sizeof *in);
    if (!in) {
        wl_data_offer_destroy(offer);
        return;
    }
    in->offer = offer;
    wl_list_insert(&e->offers, &in->link);
    wl_data_offer_add_listener(offer, &hw_offer_listener, in);
}
static void hw_selection(void *data, struct wl_data_device *device, struct wl_data_offer *offer) {
    HwExchange *e = data;
    hw_incoming_free(e->selection);
    e->selection = offer ? wl_data_offer_get_user_data(offer) : NULL;
}
static void hw_drag_enter(void *data, struct wl_data_device *device, uint32_t serial, struct wl_surface *surface,
                          wl_fixed_t x, wl_fixed_t y, struct wl_data_offer *offer) {
    HwExchange *e = data;
    hw_incoming_free(e->drag);
    e->dropped = false;
    e->x = x;
    e->y = y;
    e->target = hw_id(surface);
    e->drag = offer ? wl_data_offer_get_user_data(offer) : NULL;
    if (e->drag) {
        if (wl_data_offer_get_version(offer) >= 3)
            wl_data_offer_set_actions(offer, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
        wl_data_offer_accept(offer, serial, e->drag->mime);
    }
}
static void hw_drag_leave(void *data, struct wl_data_device *device) {
    HwExchange *e = data;
    if (!e->dropped) {
        hw_incoming_free(e->drag);
        e->drag = NULL;
        e->target = 0;
    }
}
static void hw_drag_motion(void *data, struct wl_data_device *device, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    HwExchange *e = data;
    e->x = x;
    e->y = y;
}
static void hw_drop(void *data, struct wl_data_device *device) {
    HwExchange *e = data;
    e->dropped = e->drag != NULL;
}
static const struct wl_data_device_listener hw_device_listener = {
    .data_offer = hw_new_offer, .selection = hw_selection, .enter = hw_drag_enter,
    .leave = hw_drag_leave, .motion = hw_drag_motion, .drop = hw_drop
};

static void hw_exchange_free(HwExchange *e) {
    HwIncoming *in, *next;
    wl_list_for_each_safe(in, next, &e->offers, link) hw_incoming_free(in);
    HwWrite *w, *other;
    wl_list_for_each_safe(w, other, &e->writes, link) hw_write_free(w);
    hw_outgoing_free(e->clipboard);
    hw_outgoing_free(e->outbound);
    if (e->device) {
        if (wl_data_device_get_version(e->device) >= 2) wl_data_device_release(e->device);
        else wl_data_device_destroy(e->device);
    }
    if (e->manager) {
        if (wl_data_device_manager_get_version(e->manager) >= 4) wl_data_device_manager_release(e->manager);
        else wl_data_device_manager_destroy(e->manager);
    }
    free(e);
}

static HwExchange *hw_exchange(HwInput *i, struct wl_registry *registry, uint32_t name, uint32_t version) {
    if (wl_proxy_get_display((struct wl_proxy *)i->seat) != wl_proxy_get_display((struct wl_proxy *)registry)) return NULL;
    HwExchange *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    e->input = i;
    wl_list_init(&e->offers);
    wl_list_init(&e->writes);
    e->manager = wl_registry_bind(registry, name, &wl_data_device_manager_interface, version);
    if (e->manager) e->device = wl_data_device_manager_get_data_device(e->manager, i->seat);
    if (!e->device || wl_data_device_add_listener(e->device, &hw_device_listener, e)) {
        hw_exchange_free(e);
        return NULL;
    }
    return e;
}

static HwOutgoing *hw_outgoing(HwExchange *e, const char *mime, const uint8_t *bytes, size_t count) {
    if (!*mime || count > HW_TRANSFER_LIMIT) return NULL;
    HwOutgoing *out = calloc(1, sizeof *out);
    if (!out) return NULL;
    out->mime = strdup(mime);
    out->size = count;
    out->bytes = malloc(count + 1);
    out->source = wl_data_device_manager_create_data_source(e->manager);
    out->writes = &e->writes;
    if (!out->mime || !out->bytes || !out->source || wl_data_source_add_listener(out->source, &hw_source_listener, out)) {
        hw_outgoing_free(out);
        return NULL;
    }
    if (count) memcpy(out->bytes, bytes, count);
    wl_data_source_offer(out->source, mime);
    return out;
}

static bool hw_copy_data(HwExchange *e, const char *mime, const uint8_t *bytes, size_t count) {
    if (!e->input->keyboard_id || !e->input->serial) return false;
    HwOutgoing *out = hw_outgoing(e, mime, bytes, count);
    if (!out) return false;
    wl_data_device_set_selection(e->device, out->source, e->input->serial);
    hw_outgoing_free(e->clipboard);
    e->clipboard = out;
    return true;
}
static bool hw_clear_data(HwExchange *e) {
    if (!e->input->keyboard_id || !e->input->serial) return false;
    wl_data_device_set_selection(e->device, NULL, e->input->serial);
    hw_outgoing_free(e->clipboard);
    e->clipboard = NULL;
    return true;
}
static bool hw_drag_data(HwExchange *e, struct wl_surface *surface, const char *mime, const uint8_t *bytes, size_t count) {
    if (!e->input->press || hw_id(surface) != e->input->pointer_id ||
        wl_proxy_get_display((struct wl_proxy *)surface) != wl_proxy_get_display((struct wl_proxy *)e->input->seat)) return false;
    HwOutgoing *out = hw_outgoing(e, mime, bytes, count);
    if (!out) return false;
    if (wl_data_source_get_version(out->source) >= 3)
        wl_data_source_set_actions(out->source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    wl_data_device_start_drag(e->device, out->source, surface, NULL, e->input->press);
    hw_outgoing_free(e->outbound);
    e->outbound = out;
    return true;
}

static const char *hw_offer_type(HwExchange *e, bool drag) {
    HwIncoming *in = drag ? e->drag : e->selection;
    return in && in->mime ? in->mime : "";
}
static uint32_t hw_drag_target(HwExchange *e) { return e->target; }
static int32_t hw_drag_x(HwExchange *e) { return e->x; }
static int32_t hw_drag_y(HwExchange *e) { return e->y; }
static bool hw_dropped(HwExchange *e) { return e->dropped; }

static HwRead *hw_read_data(HwExchange *e, bool drag) {
    HwIncoming *in = drag ? e->drag : e->selection;
    if (!in || !in->mime || (drag && !e->dropped)) return NULL;
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) < 0) return NULL;
    HwRead *read = calloc(1, sizeof *read);
    if (!read) {
        close(fds[0]);
        close(fds[1]);
        return NULL;
    }
    read->fd = fds[0];
    wl_data_offer_receive(in->offer, in->mime, fds[1]);
    close(fds[1]);
    if (drag) {
        if (wl_data_offer_get_version(in->offer) >= 3) wl_data_offer_finish(in->offer);
        hw_incoming_free(e->drag);
        e->drag = NULL;
        e->target = 0;
        e->dropped = false;
    }
    return read;
}

static void hw_read_free(HwRead *reader) {
    if (reader->fd >= 0) close(reader->fd);
    free(reader->bytes);
    free(reader);
}
static int32_t hw_read_status(HwRead *reader) {
    if (reader->status) return reader->status;
    for (;;) {
        uint8_t block[16384];
        ssize_t n = recv(reader->fd, block, sizeof block, MSG_DONTWAIT);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return 0;
        if (n <= 0 || reader->size + n > HW_TRANSFER_LIMIT) {
            reader->status = n == 0 ? 1 : -1;
            break;
        }
        if (reader->size + n > reader->capacity) {
            size_t capacity = (reader->size + n) * 2;
            if (capacity > HW_TRANSFER_LIMIT) capacity = HW_TRANSFER_LIMIT;
            uint8_t *bytes = realloc(reader->bytes, capacity);
            if (!bytes) {
                reader->status = -1;
                break;
            }
            reader->bytes = bytes;
            reader->capacity = capacity;
        }
        memcpy(reader->bytes + reader->size, block, n);
        reader->size += n;
    }
    close(reader->fd);
    reader->fd = -1;
    return reader->status;
}
static const uint8_t *hw_read_bytes(HwRead *reader, size_t *size) {
    *size = reader->size;
    return reader->bytes;
}

static bool hw_drag_finished(HwExchange *e) { return e->outbound && e->outbound->finished; }
static bool hw_drag_cancelled(HwExchange *e) { return e->outbound && e->outbound->cancelled; }
