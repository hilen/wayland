#pragma once
#include <stdlib.h>
#include <xkbcommon/xkbcommon.h>
#include <time.h>
#include <wayland-server.h>

static const struct wl_compositor_interface hw_wl_compositor_requests;
static const struct wl_surface_interface hw_wl_surface_requests;
static const struct wl_region_interface hw_wl_region_requests;

typedef void (*HwNotify)(const char *, uint64_t, uint64_t, int32_t, int32_t, int32_t, int32_t, const char *, HwView *, void *);

struct HwWatch {
    struct HwHost *host;
    struct wl_list link;
    struct wl_event_source *source;
};

typedef struct HwHost {
    struct wl_listener incoming;
    struct wl_listener destroyed;
    HwNotify notify;
    void *context;
    struct wl_list swipes, relatives, pointers, keyboards, touches, devices, controls, offers, texts;
    uint64_t focus, pointer_focus, drag_target;
    uint32_t enter, pointer_enter, button_serial;
    int32_t pointer_x, pointer_y;
    uint32_t keys[256], key_count;
    int32_t contacts[32];
    size_t contact_count;
    struct wl_resource *selection, *drag;
    char *local_mime;
    uint8_t *local_bytes;
    size_t local_size;
    struct wl_list transfers;
    struct xkb_state *keys_state;
    struct wl_display *display;
    struct wl_list surfaces, outputs, watches;
    int32_t width, height, scale;
    int32_t even_scale;
    pid_t even_client;
    unsigned output_count;
    bool paced, notified, retain_shm;
} HwHost;

typedef struct HwClient {
    struct wl_listener destroyed;
    HwHost *host;
    uint64_t id;
} HwClient;

typedef struct HwSurface {
    HwHost *host;
    uint64_t client, id;
    struct wl_list frames, link;
    struct wl_resource *resource, *xdg, *top, *layer, *popup;
    struct HwOutput *output;
    HwPosition position;
    int32_t popup_x, popup_y;
    int32_t scale, transform, offset_x, offset_y;
    struct wl_resource *viewport;
    int32_t buffer_w, buffer_h, dst_w, dst_h;
    wl_fixed_t src_x, src_y, src_w, src_h;
    bool viewport_changed;
    uint64_t parent, sub_parent, sibling;
    struct wl_resource *sub;
    int32_t sub_x, sub_y;
    bool sync, cached, positioned, above;
    struct wl_array serials;
    uint32_t configure, acknowledged, committed_configure;
    uint32_t anchors, layer_id, desired_w, desired_h;
    int32_t exclusive, output_w, output_h;
    bool configured, mapped, cursor;
    bool maximized, fullscreen, activated, suspended, resizing;
    uint32_t constrained, exclusive_edge;
    struct wl_listener buffer_gone;
    struct wl_resource *buffer;
    bool attached;
    int64_t last_frame_ns;
    unsigned inhibitors;
    struct HwLock *lock;
    int32_t room_x, room_y, room_w, room_h;
} HwSurface;

typedef struct HwFrame {
    bool committed, ready, release;
    struct wl_listener released;
    struct wl_list link;
    struct wl_resource *resource;
} HwFrame;

static _Atomic uint64_t hw_ids;
static void hw_client_gone(struct wl_listener *listener, void *data) {
    HwClient *client = wl_container_of(listener, client, destroyed);
    client->host->notify("disconnect", client->id, 0, 0, 0, 0, 0, "", NULL, client->host->context);
    wl_list_remove(&listener->link);
    free(client);
}

static void hw_client_new(struct wl_listener *listener, void *data) {
    HwHost *host = wl_container_of(listener, host, incoming);
    HwClient *client = calloc(1, sizeof *client);
    if (!client) {
        wl_client_post_no_memory(data);
        return;
    }
    client->host = host;
    client->id = ++hw_ids;
    client->destroyed.notify = hw_client_gone;
    wl_client_add_destroy_listener(data, &client->destroyed);
    pid_t pid = 0;
    wl_client_get_credentials(data, &pid, NULL, NULL);
    host->notify("connect", client->id, 0, pid, 0, 0, 0, "", NULL, host->context);
}

static void hw_clear_local(HwHost *host);
static void hw_host_gone(struct wl_listener *listener, void *data) {
    HwHost *host = wl_container_of(listener, host, destroyed);
    wl_list_remove(&host->incoming.link);
    wl_list_remove(&host->destroyed.link);
    struct HwWatch *watch, *next;
    wl_list_for_each_safe(watch, next, &host->watches, link) {
        wl_event_source_remove(watch->source);
        wl_list_remove(&watch->link);
        free(watch);
    }
    hw_clear_local(host);
    if (host->keys_state) xkb_state_unref(host->keys_state);
    free(host);
}

static void hw_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    struct wl_resource *resource = wl_resource_create(client, &wl_compositor_interface, version, id);
    if (!resource) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(resource, &hw_wl_compositor_requests, data, NULL);
}

static HwHost *hw_host(struct wl_display *display) {
    struct wl_listener *listener = wl_display_get_destroy_listener(display, hw_host_gone);
    HwHost *host = NULL;
    return listener ? wl_container_of(listener, host, destroyed) : NULL;
}

static HwSurface *hw_find(struct wl_display *display, uint64_t id) {
    HwHost *host = hw_host(display);
    HwSurface *surface;
    if (host) wl_list_for_each(surface, &host->surfaces, link)
        if (surface->id == id) return surface;
    return NULL;
}

static bool hw_start(struct wl_display *display, HwNotify notify, void *context) {
    if (wl_display_init_shm(display) < 0) return false;
    HwHost *host = calloc(1, sizeof *host);
    if (!host) return false;
    if (!wl_global_create(display, &wl_compositor_interface, 7, host, hw_bind)) {
        free(host);
        return false;
    }
    host->display = display;
    host->scale = 1;
    wl_list_init(&host->surfaces);
    wl_list_init(&host->watches);
    wl_list_init(&host->outputs);
    wl_list_init(&host->pointers);
    wl_list_init(&host->swipes);
    wl_list_init(&host->relatives);
    wl_list_init(&host->keyboards);
    wl_list_init(&host->touches);
    wl_list_init(&host->devices);
    wl_list_init(&host->controls);
    wl_list_init(&host->offers);
    wl_list_init(&host->transfers);
    wl_list_init(&host->texts);
    host->notify = notify;
    host->context = context;
    host->incoming.notify = hw_client_new;
    host->destroyed.notify = hw_host_gone;
    wl_display_add_client_created_listener(display, &host->incoming);
    wl_display_add_destroy_listener(display, &host->destroyed);
    return true;
}

static void hw_lock_detach(struct HwLock *lock);
static void hw_lock_commit(HwSurface *s);

static void hw_surface_gone(struct wl_resource *resource) {
    HwSurface *surface = wl_resource_get_user_data(resource);
    HwFrame *frame, *next;
    wl_list_for_each_safe(frame, next, &surface->frames, link) {
        wl_resource_destroy(frame->resource);
    }
    if (surface->host->focus == surface->id) {
        surface->host->focus = 0;
        surface->host->contact_count = 0;
    }
    if (surface->host->pointer_focus == surface->id) {
        surface->host->pointer_focus = 0;
        surface->host->button_serial = 0;
    }
    if (surface->lock) hw_lock_detach(surface->lock);
    wl_list_remove(&surface->link);
    wl_array_release(&surface->serials);
    HwSurface *child;
    wl_list_for_each(child, &surface->host->surfaces, link) {
        if (child->sub_parent == surface->id) child->sub_parent = 0;
        if (child->parent == surface->id && child->popup) xdg_popup_send_popup_done(child->popup);
    }
    if (surface->sub) wl_resource_set_user_data(surface->sub, NULL);
    if (surface->viewport) wl_resource_set_user_data(surface->viewport, NULL);
    if (surface->popup) wl_resource_set_user_data(surface->popup, NULL);
    if (surface->xdg) wl_resource_set_user_data(surface->xdg, NULL);
    if (surface->top) wl_resource_set_user_data(surface->top, NULL);
    if (surface->layer) wl_resource_set_user_data(surface->layer, NULL);
    if (surface->buffer) wl_list_remove(&surface->buffer_gone.link);
    surface->host->notify("destroy", surface->client, surface->id, 0, 0, 0, 0, "", NULL, surface->host->context);
    free(surface);
}

static void hw_wl_compositor_create_surface_impl(struct wl_client *client, struct wl_resource *resource, uint32_t id) {
    struct wl_listener *listener = wl_client_get_destroy_listener(client, hw_client_gone);
    if (!listener) {
        wl_client_post_no_memory(client);
        return;
    }
    HwClient *owner = wl_container_of(listener, owner, destroyed);
    HwSurface *surface = calloc(1, sizeof *surface);
    struct wl_resource *child = surface ? wl_resource_create(client, &wl_surface_interface, wl_resource_get_version(resource), id) : NULL;
    if (!child) {
        free(surface);
        wl_client_post_no_memory(client);
        return;
    }
    surface->resource = child;
    surface->scale = 1;
    surface->host = owner->host;
    wl_list_insert(&owner->host->surfaces, &surface->link);
    surface->client = owner->id;
    surface->id = ++hw_ids;
    wl_list_init(&surface->frames);
    wl_resource_set_implementation(child, &hw_wl_surface_requests, surface, hw_surface_gone);
    if (wl_resource_get_version(child) >= 6) {
        wl_surface_send_preferred_buffer_scale(child, surface->host->scale);
        wl_surface_send_preferred_buffer_transform(child, WL_OUTPUT_TRANSFORM_NORMAL);
    }
    surface->host->notify("create", surface->client, surface->id, 0, 0, 0, 0, "", NULL, surface->host->context);
}

typedef struct HwRect {
    int32_t x, y, width, height;
    bool add;
} HwRect;

static void hw_region_free(struct wl_resource *r) {
    struct wl_array *rects = wl_resource_get_user_data(r);
    wl_array_release(rects);
    free(rects);
}

static void hw_wl_compositor_create_region_impl(struct wl_client *client, struct wl_resource *resource, uint32_t id) {
    struct wl_array *rects = calloc(1, sizeof *rects);
    struct wl_resource *child = rects ? wl_resource_create(client, &wl_region_interface, 1, id) : NULL;
    if (!child) {
        free(rects);
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(child, &hw_wl_region_requests, rects, hw_region_free);
}

static void hw_wl_surface_destroy_impl(struct wl_client *client, struct wl_resource *resource) {
    wl_resource_destroy(resource);
}

static void hw_wl_surface_damage_impl(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t w, int32_t h) {
    HwSurface *s = wl_resource_get_user_data(resource);
    if (w > 0 && h > 0) s->host->notify("damage", s->client, s->id, x, y, w, h, "", NULL, s->host->context);
}

static void hw_wl_surface_set_buffer_scale_impl(struct wl_client *c, struct wl_resource *r, int32_t scale) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (scale < 1) wl_resource_post_error(r, WL_SURFACE_ERROR_INVALID_SCALE, "invalid buffer scale");
    else s->scale = scale;
}

static void hw_wl_surface_set_buffer_transform_impl(struct wl_client *c, struct wl_resource *r, int32_t transform) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (transform < 0 || transform > WL_OUTPUT_TRANSFORM_FLIPPED_270)
        wl_resource_post_error(r, WL_SURFACE_ERROR_INVALID_TRANSFORM, "invalid buffer transform");
    else s->transform = transform;
}

static void hw_wl_surface_damage_buffer_impl(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (w > 0 && h > 0) s->host->notify("buffer_damage", s->client, s->id, x, y, w, h, "", NULL, s->host->context);
}

static void hw_frame_gone(struct wl_resource *resource) {
    HwFrame *frame = wl_resource_get_user_data(resource);
    wl_list_remove(&frame->link);
    if (frame->released.notify) wl_list_remove(&frame->released.link);
    free(frame);
}

static void hw_callback(struct wl_client *client, struct wl_resource *resource, uint32_t id, bool release) {
    HwSurface *surface = wl_resource_get_user_data(resource);
    HwFrame *frame = calloc(1, sizeof *frame);
    if (!frame || !(frame->resource = wl_resource_create(client, &wl_callback_interface, 1, id))) {
        free(frame);
        wl_client_post_no_memory(client);
        return;
    }
    frame->release = release;
    wl_resource_set_implementation(frame->resource, NULL, frame, hw_frame_gone);
    wl_list_insert(surface->frames.prev, &frame->link);
}

static void hw_wl_surface_frame_impl(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    hw_callback(c, r, id, false);
}

static void hw_wl_surface_get_release_impl(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    hw_callback(c, r, id, true);
}

static void hw_wl_surface_offset_impl(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) {
    HwSurface *s = wl_resource_get_user_data(r);
    s->offset_x = x;
    s->offset_y = y;
}

static void hw_wl_compositor_release_impl(struct wl_client *c, struct wl_resource *r) {
    wl_resource_destroy(r);
}

static void hw_buffer_gone(struct wl_listener *listener, void *data) {
    HwSurface *s = wl_container_of(listener, s, buffer_gone);
    wl_list_remove(&listener->link);
    s->buffer = NULL;
    s->attached = false;
}

extern bool hw_dmabuf_provider(struct wl_display *, int) __attribute__((weak));
extern struct HwGraphics *hw_graphics_acquire(struct wl_display *, struct wl_resource *,
    int32_t *, int32_t *, bool *) __attribute__((weak));

extern struct wl_signal *hw_graphics_release(struct HwGraphics *) __attribute__((weak));

static void hw_release_done(struct wl_listener *listener, void *data) {
    HwFrame *frame = wl_container_of(listener, frame, released);
    wl_callback_send_done(frame->resource, 0);
    wl_resource_destroy(frame->resource);
}

static bool hw_enable_dmabuf(struct wl_display *display, int fd) {
    return fd >= 0 && hw_dmabuf_provider && hw_graphics_acquire && hw_graphics_drop &&
        hw_graphics_read && hw_graphics_release && hw_dmabuf_provider(display, fd);
}

static void hw_surface_monitor(HwSurface *surface, struct HwOutput *output);

static bool hw_pixels_commit(HwSurface *s, struct wl_resource *resource) {
    if (!s->attached) return true;
    s->attached = false;
    if (!s->buffer) {
        s->buffer_w = s->buffer_h = 0;
        hw_surface_monitor(s, NULL);
        s->host->notify("detach", s->client, s->id, 0, 0, 0, 0, "", NULL, s->host->context);
        return true;
    }
    struct wl_resource *buffer = s->buffer;
    wl_list_remove(&s->buffer_gone.link);
    s->buffer = NULL;
    struct wl_shm_buffer *shm = wl_shm_buffer_get(buffer);
    if (!shm) {
        int32_t w, h;
        bool alpha;
        struct HwGraphics *graphics = hw_graphics_acquire ?
            hw_graphics_acquire(s->host->display, buffer, &w, &h, &alpha) : NULL;
        if (!graphics || w <= 0 || h <= 0 || w % s->scale || h % s->scale || (int64_t)w * h > INT32_MAX / 4) {
            if (graphics) hw_graphics_drop(graphics);
            wl_resource_post_error(resource, WL_SURFACE_ERROR_INVALID_SIZE, "unsupported buffer or scale");
            return false;
        }
        s->buffer_w = w;
        s->buffer_h = h;
        HwView view = {.count = (size_t)w * h, .graphics = graphics};
        HwFrame *frame, *next;
        wl_list_for_each_safe(frame, next, &s->frames, link) {
            if (!frame->release) continue;
            wl_list_remove(&frame->link);
            wl_list_init(&frame->link);
            frame->released.notify = hw_release_done;
            wl_signal_add(hw_graphics_release(graphics), &frame->released);
        }
        s->host->notify("pixels", s->client, s->id, w, h, alpha, 0, "", &view, s->host->context);
        if (view.graphics) hw_graphics_drop(view.graphics);
        return true;
    }
    int32_t w = wl_shm_buffer_get_width(shm), h = wl_shm_buffer_get_height(shm);
    int32_t stride = wl_shm_buffer_get_stride(shm);
    uint32_t format = wl_shm_buffer_get_format(shm);
    if (w <= 0 || h <= 0 || w % s->scale || h % s->scale || w > stride / 4 || (int64_t)w * h > INT32_MAX / 4 ||
        (format != WL_SHM_FORMAT_ARGB8888 && format != WL_SHM_FORMAT_XRGB8888)) {
        wl_resource_post_error(resource, WL_SURFACE_ERROR_INVALID_SIZE, "invalid pixel layout");
        return false;
    }
    s->buffer_w = w;
    s->buffer_h = h;
    size_t bytes = (size_t)w * h * 4;
    // Panels and cursors can reuse a single buffer as soon as the copy completes.
    bool retain = s->host->retain_shm && s->top && stride % 4 == 0;
    HwFrame *ticket;
    wl_list_for_each(ticket, &s->frames, link) {
        if (ticket->release) retain = false;
    }
    if (retain) {
        HwView view = {.count = bytes / 4, .shared = hw_shared_acquire(buffer, shm)};
        if (!view.shared) {
            wl_resource_post_no_memory(resource);
            return false;
        }
        s->host->notify("pixels", s->client, s->id, w, h, format == WL_SHM_FORMAT_ARGB8888, 0, "", &view, s->host->context);
        if (view.shared) hw_shared_release(view.shared);
        return true;
    }
    uint32_t *copy = stride == w * 4 ? NULL : malloc(bytes);
    if (stride != w * 4 && !copy) {
        wl_resource_post_no_memory(resource);
        return false;
    }
    wl_shm_buffer_begin_access(shm);
    const uint8_t *data = wl_shm_buffer_get_data(shm);
    if (copy) {
        for (int32_t y = 0; y < h; y++)
            memcpy(copy + (size_t)y * w, data + (size_t)y * stride, w * 4);
    }
    HwView view = {.pixels = copy ? copy : (const uint32_t *)data, .count = bytes / 4, .owned = copy};
    s->host->notify("pixels", s->client, s->id, w, h, format == WL_SHM_FORMAT_ARGB8888, 0, "", &view, s->host->context);
    wl_shm_buffer_end_access(shm);
    free(view.owned);
    wl_buffer_send_release(buffer);
    return true;
}

static bool hw_shell_commit(HwSurface *s);
static bool hw_viewport_commit(HwSurface *s);

static bool hw_synchronized(HwSurface *s) {
    while (s && s->sub) {
        if (s->sync) return true;
        s = hw_find(s->host->display, s->sub_parent);
    }
    return false;
}

static void hw_retain_shm(struct wl_display *display) {
    hw_host(display)->retain_shm = true;
}

static void hw_pace_frames(struct wl_display *display) {
    hw_host(display)->paced = true;
}

static bool hw_frames_pending(struct wl_display *display) {
    HwHost *host = hw_host(display);
    HwSurface *surface;
    wl_list_for_each(surface, &host->surfaces, link) {
        if (!wl_list_empty(&surface->frames)) return true;
    }
    return false;
}

static int32_t hw_send_frames(HwSurface *s, int32_t refresh) {
    if (wl_list_empty(&s->frames)) return -1;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int64_t ns = now.tv_sec * 1000000000LL + now.tv_nsec;
    HwFrame *frame, *next;
    wl_list_for_each_safe(frame, next, &s->frames, link) {
        if (!frame->ready) continue;
        if (refresh > 0) {
            int64_t remaining = s->last_frame_ns + 1000000000000LL / refresh - ns;
            if (remaining > 0) return (remaining + 999999) / 1000000;
        }
        wl_callback_send_done(frame->resource, ns / 1000000);
        wl_resource_destroy(frame->resource);
        s->last_frame_ns = ns;
        refresh = 0;
    }
    return -1;
}

static int32_t hw_frame_done(struct wl_display *display, uint64_t id, int32_t refresh) {
    HwSurface *s = hw_find(display, id);
    return s ? hw_send_frames(s, refresh) : -1;
}

static void hw_present_tree(HwSurface *s, bool inherited) {
    if (s->cached) {
        s->host->notify("apply", s->client, s->id, 0, 0, 0, 0, "", NULL, s->host->context);
        s->cached = false;
    }
    HwFrame *frame;
    wl_list_for_each(frame, &s->frames, link) {
        if (frame->committed) frame->ready = true;
    }
    if (!s->host->paced) hw_send_frames(s, 0);
    HwSurface *child;
    wl_list_for_each(child, &s->host->surfaces, link) {
        if (child->sub_parent != s->id) continue;
        if (child->positioned) {
            child->host->notify("position", s->id, child->id, child->sub_x, child->sub_y, 0, 0, "", NULL, child->host->context);
            child->positioned = false;
        }
        if (child->sibling) {
            child->host->notify("stack", child->sibling, child->id, child->above, 0, 0, 0, "", NULL, child->host->context);
            child->sibling = 0;
        }
        if (inherited || child->sync) hw_present_tree(child, true);
    }
}

static void hw_wl_surface_commit_impl(struct wl_client *client, struct wl_resource *resource) {
    HwSurface *s = wl_resource_get_user_data(resource);
    HwFrame *frame, *next;
    wl_list_for_each(frame, &s->frames, link) {
        if (frame->release && !s->buffer) {
            wl_resource_post_error(resource, WL_SURFACE_ERROR_NO_BUFFER, "release needs an attached buffer");
            return;
        }
    }
    if (!hw_shell_commit(s) || !hw_pixels_commit(s, resource) || !hw_viewport_commit(s)) return;
    s->committed_configure = s->acknowledged;
    wl_list_for_each_safe(frame, next, &s->frames, link) {
        if (frame->release) {
            wl_callback_send_done(frame->resource, 0);
            wl_resource_destroy(frame->resource);
        } else frame->committed = true;
    }
    hw_lock_commit(s);
    s->cached = hw_synchronized(s);
    s->host->notify(s->cached ? "cache" : "commit", s->client, s->id, s->scale, s->transform, s->offset_x, s->offset_y, "", NULL, s->host->context);
    s->offset_x = s->offset_y = 0;
    if (!s->cached) hw_present_tree(s, false);
}

static void hw_wl_surface_attach_impl(struct wl_client *client, struct wl_resource *resource, struct wl_resource *buffer, int32_t x, int32_t y) {
    HwSurface *s = wl_resource_get_user_data(resource);
    if (wl_resource_get_version(resource) < 5) hw_wl_surface_offset_impl(client, resource, x, y);
    else if (x || y) {
        wl_resource_post_error(resource, WL_SURFACE_ERROR_INVALID_OFFSET, "use surface offset");
        return;
    }
    if (s->buffer) wl_list_remove(&s->buffer_gone.link);
    s->attached = true;
    s->buffer = buffer;
    if (buffer) {
        s->buffer_gone.notify = hw_buffer_gone;
        wl_resource_add_destroy_listener(buffer, &s->buffer_gone);
    }
}

static void hw_set_region(struct wl_resource *resource, struct wl_resource *region, const char *type) {
    HwSurface *s = wl_resource_get_user_data(resource);
    s->host->notify("region", s->client, s->id, region == NULL, 0, 0, 0, type, NULL, s->host->context);
    if (!region) return;
    struct wl_array *rects = wl_resource_get_user_data(region);
    HwRect *rect;
    wl_array_for_each(rect, rects) {
        s->host->notify(rect->add ? "add" : "subtract", s->client, s->id, rect->x, rect->y,
                        rect->width, rect->height, type, NULL, s->host->context);
    }
}

static void hw_wl_surface_set_input_region_impl(struct wl_client *client, struct wl_resource *resource, struct wl_resource *region) {
    hw_set_region(resource, region, "input");
}

static void hw_wl_surface_set_opaque_region_impl(struct wl_client *client, struct wl_resource *resource, struct wl_resource *region) {
    hw_set_region(resource, region, "opaque");
}

static void hw_wl_region_destroy_impl(struct wl_client *client, struct wl_resource *resource) {
    wl_resource_destroy(resource);
}

static void hw_region_change(struct wl_resource *resource, int32_t x, int32_t y, int32_t w, int32_t h, bool add) {
    if (w <= 0 || h <= 0) return;
    HwRect *rect = wl_array_add(wl_resource_get_user_data(resource), sizeof *rect);
    if (rect) *rect = (HwRect){x, y, w, h, add};
    else wl_resource_post_no_memory(resource);
}
static void hw_wl_region_add_impl(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t w, int32_t h) {
    hw_region_change(resource, x, y, w, h, true);
}
static void hw_wl_region_subtract_impl(struct wl_client *client, struct wl_resource *resource, int32_t x, int32_t y, int32_t w, int32_t h) {
    hw_region_change(resource, x, y, w, h, false);
}

typedef struct HwOutput {
    HwHost *host;
    struct wl_list link, bindings;
    struct wl_global *global;
    struct wl_listener destroyed;
    int32_t x, y, width, height, scale, refresh;
    char name[32];
} HwOutput;

static void hw_output_gone(struct wl_listener *listener, void *data) {
    HwOutput *output = wl_container_of(listener, output, destroyed);
    wl_list_remove(&output->destroyed.link);
    free(output);
}

static void hw_output_release(struct wl_client *c, struct wl_resource *r) {
    wl_resource_destroy(r);
}

static const struct wl_output_interface hw_output_impl = {.release = hw_output_release};

// 1 client can get the same scale on every output, with the positions and sizes to match.
static int32_t hw_even_scale(HwHost *host, struct wl_client *client) {
    if (!host->even_client) return 0;
    pid_t pid = 0;
    wl_client_get_credentials(client, &pid, NULL, NULL);
    return pid == host->even_client ? host->even_scale : 0;
}

static void hw_output_send(HwOutput *output, struct wl_resource *resource, bool initial) {
    int version = wl_resource_get_version(resource);
    int32_t even = hw_even_scale(output->host, wl_resource_get_client(resource));
    int32_t place = even ? even : 1, scale = even ? even : output->scale;
    int32_t width = output->width / output->scale * scale, height = output->height / output->scale * scale;
    wl_output_send_geometry(resource, output->x * place, output->y * place, 0, 0, WL_OUTPUT_SUBPIXEL_UNKNOWN, "Hilen", "Virtual", WL_OUTPUT_TRANSFORM_NORMAL);
    wl_output_send_mode(resource, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED, width, height, output->refresh);
    if (version >= 2) {
        wl_output_send_scale(resource, scale);
        if (initial && version >= 4) {
            wl_output_send_name(resource, output->name);
            wl_output_send_description(resource, "Hilen virtual display");
        }
        wl_output_send_done(resource);
    }
}

static void hw_output_unbind(struct wl_resource *resource) {
    wl_list_remove(wl_resource_get_link(resource));
}

static void hw_output_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    HwOutput *output = data;
    struct wl_resource *resource = wl_resource_create(client, &wl_output_interface, version, id);
    if (!resource) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_list_insert(&output->bindings, wl_resource_get_link(resource));
    wl_resource_set_implementation(resource, &hw_output_impl, output, hw_output_unbind);
    hw_output_send(output, resource, true);
    HwSurface *surface;
    wl_list_for_each(surface, &output->host->surfaces, link) {
        if (surface->output == output && wl_resource_get_client(surface->resource) == client)
            wl_surface_send_enter(surface->resource, resource);
    }
}

static bool hw_output(struct wl_display *display, int32_t x, int32_t y, int32_t width, int32_t height, int32_t scale, int32_t refresh) {
    HwOutput *output = calloc(1, sizeof *output);
    if (!output) return false;
    HwHost *host = hw_host(display);
    output->host = host;
    snprintf(output->name, sizeof output->name, "Virtual-%u", ++host->output_count);
    if (!host->width) {
        host->scale = scale;
        host->width = width / scale;
        host->height = height / scale;
    }
    output->x = x;
    output->y = y;
    output->width = width;
    output->height = height;
    output->scale = scale;
    output->refresh = refresh;
    wl_list_init(&output->bindings);
    output->global = wl_global_create(display, &wl_output_interface, 4, output, hw_output_bind);
    if (!output->global) {
        free(output);
        return false;
    }
    output->destroyed.notify = hw_output_gone;
    wl_list_insert(host->outputs.prev, &output->link);
    wl_display_add_destroy_listener(display, &output->destroyed);
    return true;
}

static void hw_surface_monitor(HwSurface *surface, HwOutput *output) {
    if (surface->output == output) return;
    struct wl_client *client = wl_resource_get_client(surface->resource);
    struct wl_resource *binding;
    if (surface->output) {
        wl_resource_for_each(binding, &surface->output->bindings) {
            if (wl_resource_get_client(binding) == client)
                wl_surface_send_leave(surface->resource, binding);
        }
    }
    surface->output = output;
    if (!output) return;
    wl_resource_for_each(binding, &output->bindings) {
        if (wl_resource_get_client(binding) == client)
            wl_surface_send_enter(surface->resource, binding);
    }
    if (wl_resource_get_version(surface->resource) >= 6)
        wl_surface_send_preferred_buffer_scale(surface->resource, output->scale);
}

static bool hw_surface_output_at(struct wl_display *display, uint64_t id, int64_t index) {
    HwSurface *surface = hw_find(display, id);
    if (!surface) return false;
    HwOutput *output;
    wl_list_for_each(output, &surface->host->outputs, link) {
        if (index-- == 0) {
            hw_surface_monitor(surface, output);
            return true;
        }
    }
    return false;
}

static bool hw_output_at(struct wl_display *display, int64_t index, int32_t x, int32_t y,
                         int32_t width, int32_t height, int32_t scale, int32_t refresh) {
    HwHost *host = hw_host(display);
    HwOutput *output;
    int64_t i = 0;
    wl_list_for_each(output, &host->outputs, link) {
        if (i++ != index) continue;
        if (output->x == x && output->y == y && output->width == width &&
            output->height == height && output->scale == scale && output->refresh == refresh) return true;
        output->x = x;
        output->y = y;
        output->width = width;
        output->height = height;
        bool rescaled = output->scale != scale;
        output->scale = scale;
        output->refresh = refresh;
        if (!index) {
            host->width = width / scale;
            host->height = height / scale;
            host->scale = scale;
        }
        struct wl_resource *binding;
        wl_resource_for_each(binding, &output->bindings) hw_output_send(output, binding, false);
        if (rescaled) {
            HwSurface *surface;
            wl_list_for_each(surface, &host->surfaces, link) {
                if (surface->output == output && wl_resource_get_version(surface->resource) >= 6)
                    wl_surface_send_preferred_buffer_scale(surface->resource, scale);
            }
        }
        return true;
    }
    return i == index && hw_output(display, x, y, width, height, scale, refresh);
}

static void hw_set_even_scale(struct wl_display *display, int32_t pid, int32_t scale) {
    HwHost *host = hw_host(display);
    if (host->even_client == pid && host->even_scale == scale) return;
    host->even_client = pid;
    host->even_scale = scale;
    HwOutput *output;
    struct wl_resource *binding;
    wl_list_for_each(output, &host->outputs, link) {
        wl_resource_for_each(binding, &output->bindings) {
            if (hw_even_scale(host, wl_resource_get_client(binding))) hw_output_send(output, binding, false);
        }
    }
}

static void hw_trim_outputs(struct wl_display *display, int64_t count) {
    HwHost *host = hw_host(display);
    HwOutput *output, *next;
    wl_list_for_each_safe(output, next, &host->outputs, link) {
        if (count-- > 0) continue;
        HwSurface *surface;
        wl_list_for_each(surface, &host->surfaces, link) {
            if (surface->output == output) hw_surface_monitor(surface, NULL);
        }
        wl_global_destroy(output->global);
        wl_list_remove(&output->link);
        struct wl_resource *binding, *tmp;
        wl_resource_for_each_safe(binding, tmp, &output->bindings) {
            wl_resource_set_user_data(binding, NULL);
            wl_list_remove(wl_resource_get_link(binding));
            wl_list_init(wl_resource_get_link(binding));
        }
        hw_output_gone(&output->destroyed, NULL);
    }
}
