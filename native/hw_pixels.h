#pragma once
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <linux/memfd.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <wayland-client.h>
#include <wayland-server.h>

typedef struct HwFactory {
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    uint32_t compositor_name, shm_name;
} HwFactory;

static HwFactory *hw_factory(struct wl_registry *registry) {
    HwFactory *f = calloc(1, sizeof *f);
    if (f) f->registry = registry;
    return f;
}

static void hw_free_compositor(struct wl_compositor *c) {
    if (wl_compositor_get_version(c) >= 7) wl_compositor_release(c);
    else wl_compositor_destroy(c);
}

static void hw_free_shm(struct wl_shm *shm) {
    if (wl_shm_get_version(shm) >= 2) wl_shm_release(shm);
    else wl_shm_destroy(shm);
}

static void hw_factory_free(HwFactory *f) {
    if (f->compositor) hw_free_compositor(f->compositor);
    if (f->shm) hw_free_shm(f->shm);
    free(f);
}

static struct wl_compositor *hw_compositor(HwFactory *f, uint32_t name, uint32_t version) {
    if (!f->compositor || f->compositor_name != name) {
        if (f->compositor) hw_free_compositor(f->compositor);
        f->compositor = wl_registry_bind(f->registry, name, &wl_compositor_interface, version);
        f->compositor_name = name;
    }
    return f->compositor;
}

typedef struct HwPreferences {
    int32_t scale, transform, requested_scale;
} HwPreferences;

static void hw_surface_output(void *data, struct wl_surface *s, struct wl_output *o) {}
static void hw_surface_scale(void *data, struct wl_surface *s, int32_t scale) {
    HwPreferences *prefs = data;
    prefs->scale = scale;
}
static void hw_surface_transform(void *data, struct wl_surface *s, uint32_t transform) {
    HwPreferences *prefs = data;
    prefs->transform = transform;
}
static const struct wl_surface_listener hw_preferences = {
    .enter = hw_surface_output, .leave = hw_surface_output,
    .preferred_buffer_scale = hw_surface_scale, .preferred_buffer_transform = hw_surface_transform
};
static int32_t hw_preferred_scale(struct wl_surface *s) {
    HwPreferences *prefs = wl_surface_get_user_data(s);
    return prefs->scale;
}
static int32_t hw_preferred_transform(struct wl_surface *s) {
    HwPreferences *prefs = wl_surface_get_user_data(s);
    return prefs->transform;
}
static void hw_surface_free(struct wl_surface *s) {
    free(wl_surface_get_user_data(s));
    wl_surface_destroy(s);
}

static struct wl_surface *hw_surface_new(HwFactory *f, uint32_t name, uint32_t version) {
    struct wl_compositor *c = hw_compositor(f, name, version);
    struct wl_surface *s = c ? wl_compositor_create_surface(c) : NULL;
    if (!s) return NULL;
    HwPreferences *prefs = calloc(1, sizeof *prefs);
    if (!prefs || wl_surface_add_listener(s, &hw_preferences, prefs)) {
        wl_surface_destroy(s);
        free(prefs);
        return NULL;
    }
    prefs->requested_scale = prefs->scale = 1;
    return s;
}

static struct wl_region *hw_region_new(HwFactory *f, uint32_t name, uint32_t version) {
    struct wl_compositor *c = hw_compositor(f, name, version);
    return c ? wl_compositor_create_region(c) : NULL;
}

typedef struct HwBuffer {
    struct wl_buffer *buffer;
    uint32_t *data;
    size_t count;
    int32_t width, height;
    bool busy;
} HwBuffer;

static int hw_memory(size_t bytes) {
    int fd = syscall(SYS_memfd_create, "wayland", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    if (ftruncate(fd, bytes) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void hw_release(void *data, struct wl_buffer *buffer) {
    HwBuffer *b = data;
    b->busy = false;
}

static const struct wl_buffer_listener hw_release_listener = {.release = hw_release};

static void hw_free_buffer(HwBuffer *b) {
    if (b->buffer) wl_buffer_destroy(b->buffer);
    if (b->data != MAP_FAILED) munmap(b->data, b->count * 4);
    free(b);
}

static HwBuffer *hw_buffer(HwFactory *f, uint32_t name, uint32_t version, int32_t width, int32_t height, bool alpha) {
    if (width <= 0 || height <= 0 || (int64_t)width * height > INT32_MAX / 4) return NULL;
    size_t count = (size_t)width * height;
    int fd = hw_memory(count * 4);
    if (fd < 0) return NULL;
    HwBuffer *b = calloc(1, sizeof *b);
    if (!b) {
        close(fd);
        return NULL;
    }
    b->width = width;
    b->height = height;
    b->count = count;
    b->data = mmap(NULL, count * 4, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (b->data != MAP_FAILED) {
        if (!f->shm || f->shm_name != name) {
            if (f->shm) hw_free_shm(f->shm);
            f->shm = wl_registry_bind(f->registry, name, &wl_shm_interface, version);
            f->shm_name = name;
        }
        struct wl_shm_pool *pool = f->shm ? wl_shm_create_pool(f->shm, fd, count * 4) : NULL;
        if (pool) {
            b->buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4,
                alpha ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888);
            wl_shm_pool_destroy(pool);
        }
    }
    close(fd);
    if (!b->buffer || wl_buffer_add_listener(b->buffer, &hw_release_listener, b) < 0) {
        hw_free_buffer(b);
        return NULL;
    }
    return b;
}

static bool hw_busy(HwBuffer *b) { return b->busy; }

static bool hw_write(HwBuffer *b, const uint32_t *pixels, size_t count) {
    if (b->busy || count != b->count) return false;
    memcpy(b->data, pixels, count * 4);
    return true;
}

static void hw_scale(struct wl_surface *surface, int32_t scale) {
    HwPreferences *prefs = wl_surface_get_user_data(surface);
    prefs->requested_scale = scale;
    wl_surface_set_buffer_scale(surface, scale);
}

static bool hw_can_present(struct wl_surface *surface, HwBuffer *b) {
    HwPreferences *prefs = wl_surface_get_user_data(surface);
    return !b->busy && b->width % prefs->requested_scale == 0 && b->height % prefs->requested_scale == 0 &&
        wl_proxy_get_display((struct wl_proxy *)surface) == wl_proxy_get_display((struct wl_proxy *)b->buffer);
}

static bool hw_present(struct wl_surface *surface, HwBuffer *b) {
    if (!hw_can_present(surface, b)) return false;
    b->busy = true;
    wl_surface_attach(surface, b->buffer, 0, 0);
    wl_surface_damage(surface, 0, 0, b->width, b->height);
    wl_surface_commit(surface);
    return true;
}

static void hw_unmap(struct wl_surface *surface) {
    wl_surface_attach(surface, NULL, 0, 0);
    wl_surface_commit(surface);
}

struct HwGraphics;
extern void hw_graphics_drop(struct HwGraphics *) __attribute__((weak));
extern bool hw_graphics_read(struct HwGraphics *, uint32_t *) __attribute__((weak));

struct HwShared {
    struct wl_shm_buffer *shm;
    struct wl_resource *resource;
    struct wl_listener destroyed;
    size_t refs;
};

static void hw_shared_gone(struct wl_listener *listener, void *data) {
    struct HwShared *shared = wl_container_of(listener, shared, destroyed);
    shared->resource = NULL;
    wl_list_remove(&listener->link);
}

static struct HwShared *hw_shared_acquire(struct wl_resource *resource, struct wl_shm_buffer *shm) {
    struct wl_listener *listener = wl_resource_get_destroy_listener(resource, hw_shared_gone);
    struct HwShared *shared;
    if (listener) {
        shared = wl_container_of(listener, shared, destroyed);
        shared->refs++;
        return shared;
    }
    shared = calloc(1, sizeof *shared);
    if (!shared) return NULL;
    shared->refs = 1;
    shared->shm = wl_shm_buffer_ref(shm);
    shared->resource = resource;
    shared->destroyed.notify = hw_shared_gone;
    wl_resource_add_destroy_listener(resource, &shared->destroyed);
    return shared;
}

static void hw_shared_release(struct HwShared *shared) {
    if (--shared->refs) return;
    if (shared->resource) {
        wl_list_remove(&shared->destroyed.link);
        wl_buffer_send_release(shared->resource);
    }
    wl_shm_buffer_unref(shared->shm);
    free(shared);
}

typedef struct HwView {
    const uint32_t *pixels;
    size_t count;
    uint32_t *owned;
    struct HwGraphics *graphics;
    struct HwShared *shared;
} HwView;

#include <stdatomic.h>

struct HwSnapshot {
    atomic_size_t references;
    size_t count;
    uint32_t *owned;
    struct HwGraphics *graphics;
    struct HwShared *shared;
    uint32_t pixels[];
};

static struct HwSnapshot *hw_snapshot(HwView *view) {
    if (!view || view->count > (SIZE_MAX - sizeof(struct HwSnapshot)) / sizeof(uint32_t)) return NULL;
    size_t bytes = view->count * sizeof(uint32_t);
    struct HwSnapshot *copy = malloc(sizeof *copy + (view->owned || view->graphics || view->shared ? 0 : bytes));
    if (!copy) return NULL;
    atomic_init(&copy->references, 1);
    copy->count = view->count;
    copy->owned = view->owned;
    view->owned = NULL;
    copy->graphics = view->graphics;
    view->graphics = NULL;
    copy->shared = view->shared;
    view->shared = NULL;
    if (!copy->owned && !copy->graphics && !copy->shared) memcpy(copy->pixels, view->pixels, bytes);
    return copy;
}

static void hw_snapshot_retain(struct HwSnapshot *copy) {
    atomic_fetch_add_explicit(&copy->references, 1, memory_order_relaxed);
}

static void hw_snapshot_free(struct HwSnapshot *copy) {
    if (atomic_fetch_sub_explicit(&copy->references, 1, memory_order_acq_rel) == 1) {
        if (copy->graphics) hw_graphics_drop(copy->graphics);
        if (copy->shared) hw_shared_release(copy->shared);
        free(copy->owned);
        free(copy);
    }
}

static struct HwGraphics *hw_graphics(struct HwSnapshot *copy) {
    return copy->graphics;
}

static const uint32_t *hw_begin_read(struct HwSnapshot *copy, size_t *count, size_t *stride) {
    if (copy->shared) {
        *stride = wl_shm_buffer_get_stride(copy->shared->shm);
        wl_shm_buffer_begin_access(copy->shared->shm);
        *count = copy->count;
        return wl_shm_buffer_get_data(copy->shared->shm);
    }
    if (copy->graphics && !copy->owned) {
        copy->owned = calloc(copy->count, sizeof(uint32_t));
        if (!copy->owned || !hw_graphics_read(copy->graphics, copy->owned)) {
            free(copy->owned);
            copy->owned = NULL;
            *count = 0;
            return NULL;
        }
    }
    *count = copy->count;
    return copy->owned ? copy->owned : copy->pixels;
}

static const uint32_t *hw_copy(struct HwSnapshot *copy, size_t *count) {
    size_t stride = 0;
    const uint32_t *data = hw_begin_read(copy, count, &stride);
    if (!copy->shared) return data;
    size_t row = (size_t)wl_shm_buffer_get_width(copy->shared->shm) * 4;
    if (stride == row) return data;
    copy->owned = malloc(*count * 4);
    if (!copy->owned) {
        *count = 0;
        return NULL;
    }
    int height = wl_shm_buffer_get_height(copy->shared->shm);
    for (int y = 0; y < height; y++) {
        memcpy((char *)copy->owned + row * y, (const char *)data + stride * y, row);
    }
    return copy->owned;
}

static void hw_copy_end(struct HwSnapshot *copy) {
    if (copy->shared) wl_shm_buffer_end_access(copy->shared->shm);
    if (copy->graphics || copy->shared) {
        free(copy->owned);
        copy->owned = NULL;
    }
}

#include <poll.h>
#include <stdio.h>

static int32_t hw_wait(struct wl_display *d, int32_t timeout) {
    int pending = wl_display_dispatch_pending(d);
    if (pending) return pending;
    if (wl_display_prepare_read(d) < 0) return wl_display_dispatch_pending(d);
    struct pollfd socket = {.fd = wl_display_get_fd(d), .events = POLLIN};
    if (wl_display_flush(d) < 0) {
        if (errno != EAGAIN) {
            wl_display_cancel_read(d);
            return -1;
        }
        socket.events |= POLLOUT;
    }
    int result = poll(&socket, 1, timeout);
    if (result <= 0 || !(socket.revents & (POLLIN | POLLHUP | POLLERR))) {
        wl_display_cancel_read(d);
        if (result < 0) return errno == EINTR ? 0 : -1;
        if (socket.revents & POLLNVAL) return -1;
        if ((socket.revents & POLLOUT) && wl_display_flush(d) < 0 && errno != EAGAIN) return -1;
        return 0;
    }
    if (wl_display_read_events(d) < 0) return -1;
    return wl_display_dispatch_pending(d);
}

static const char *hw_display_error(struct wl_display *d) {
    int error = wl_display_get_error(d);
    if (error == EPROTO) {
        static _Thread_local char message[256];
        const struct wl_interface *interface = NULL;
        uint32_t object = 0;
        uint32_t code = wl_display_get_protocol_error(d, &interface, &object);
        snprintf(message, sizeof message, "Wayland protocol error %u on %s object %u", code,
                 interface ? interface->name : "unknown", object);
        return message;
    }
    return error ? strerror(error) : "Wayland request failed";
}

static bool hw_apply_region(struct wl_surface *surface, struct wl_region *region, bool input) {
    if (wl_proxy_get_display((struct wl_proxy *)surface) != wl_proxy_get_display((struct wl_proxy *)region)) return false;
    if (input) wl_surface_set_input_region(surface, region);
    else wl_surface_set_opaque_region(surface, region);
    return true;
}
static void hw_reset_region(struct wl_surface *surface, bool input) {
    if (input) wl_surface_set_input_region(surface, NULL);
    else wl_surface_set_opaque_region(surface, NULL);
}

static void hw_release_output(struct wl_output *output) {
    if (wl_output_get_version(output) >= WL_OUTPUT_RELEASE_SINCE_VERSION) wl_output_release(output);
    else wl_output_destroy(output);
}

static struct wl_callback *hw_present_release(struct wl_surface *surface, HwBuffer *b) {
    if (wl_surface_get_version(surface) < 7 || !hw_can_present(surface, b)) return NULL;
    struct wl_callback *ticket = wl_surface_get_release(surface);
    if (ticket) hw_present(surface, b);
    return ticket;
}

static struct wl_subsurface *hw_child(struct wl_surface *surface, struct wl_surface *parent,
                                      struct wl_registry *registry, uint32_t name) {
    if (wl_proxy_get_display((struct wl_proxy *)surface) != wl_proxy_get_display((struct wl_proxy *)parent)) return NULL;
    struct wl_subcompositor *manager = wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
    if (!manager) return NULL;
    struct wl_subsurface *sub = wl_subcompositor_get_subsurface(manager, surface, parent);
    wl_subcompositor_destroy(manager);
    return sub;
}
