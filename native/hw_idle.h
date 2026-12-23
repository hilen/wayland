#pragma once

typedef struct HwInhibitor {
    struct wl_listener destroyed;
    HwSurface *surface;
} HwInhibitor;

static void hw_inhibited_surface_gone(struct wl_listener *listener, void *data) {
    HwInhibitor *item = wl_container_of(listener, item, destroyed);
    wl_list_remove(&listener->link);
    item->surface = NULL;
}

static void hw_inhibitor_gone(struct wl_resource *resource) {
    HwInhibitor *item = wl_resource_get_user_data(resource);
    if (item->surface) {
        item->surface->inhibitors--;
        wl_list_remove(&item->destroyed.link);
    }
    free(item);
}

static const struct zwp_idle_inhibitor_v1_interface hw_inhibitor_impl = {.destroy = hw_destroy};

static void hw_inhibit_surface(struct wl_client *client, struct wl_resource *manager,
                               uint32_t id, struct wl_resource *surface) {
    HwInhibitor *item = calloc(1, sizeof *item);
    if (!item) {
        wl_client_post_no_memory(client);
        return;
    }
    if (!hw_object(client, &zwp_idle_inhibitor_v1_interface, id, &hw_inhibitor_impl, item, hw_inhibitor_gone)) {
        free(item);
        return;
    }
    item->surface = wl_resource_get_user_data(surface);
    item->surface->inhibitors++;
    item->destroyed.notify = hw_inhibited_surface_gone;
    wl_resource_add_destroy_listener(surface, &item->destroyed);
}

static const struct zwp_idle_inhibit_manager_v1_interface hw_inhibit_impl = {
    .destroy = hw_destroy, .create_inhibitor = hw_inhibit_surface
};

static void hw_inhibit_bind(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    hw_object(client, &zwp_idle_inhibit_manager_v1_interface, id, &hw_inhibit_impl, data, NULL);
}

static bool hw_enable_idle(struct wl_display *display) {
    return wl_global_create(display, &zwp_idle_inhibit_manager_v1_interface, 1, hw_host(display), hw_inhibit_bind) != NULL;
}

static bool hw_inhibited(struct wl_display *display, uint64_t id) {
    HwSurface *s = hw_find(display, id);
    return s && s->inhibitors;
}

static struct zwp_idle_inhibitor_v1 *hw_inhibit(struct wl_registry *registry, uint32_t name, struct wl_surface *surface) {
    struct zwp_idle_inhibit_manager_v1 *manager = wl_registry_bind(registry, name, &zwp_idle_inhibit_manager_v1_interface, 1);
    if (!manager) return NULL;
    struct zwp_idle_inhibitor_v1 *item = zwp_idle_inhibit_manager_v1_create_inhibitor(manager, surface);
    zwp_idle_inhibit_manager_v1_destroy(manager);
    return item;
}

static int hw_wake(int fd, uint32_t events, void *data) {
    return 0;
}

static int hw_wake_once(int fd, uint32_t events, void *data) {
    struct HwWatch *watch = data;
    watch->host->notified = true;
    wl_event_source_remove(watch->source);
    wl_list_remove(&watch->link);
    free(watch);
    return 0;
}

static bool hw_notified(struct wl_display *display) {
    HwHost *host = hw_host(display);
    bool ready = host->notified;
    host->notified = false;
    return ready;
}

static bool hw_watch_fd(struct wl_display *display, int32_t fd, bool once) {
    HwHost *host = hw_host(display);
    struct HwWatch *watch = calloc(1, sizeof *watch);
    if (!watch) return false;
    watch->host = host;
    watch->source = wl_event_loop_add_fd(wl_display_get_event_loop(display), fd, WL_EVENT_READABLE,
        once ? hw_wake_once : hw_wake, watch);
    if (!watch->source) {
        free(watch);
        return false;
    }
    wl_list_insert(&host->watches, &watch->link);
    return true;
}

static int32_t hw_dispatch_with(struct wl_event_loop *loop, int32_t fd, int32_t timeout) {
    struct wl_event_source *source = wl_event_loop_add_fd(loop, fd, WL_EVENT_READABLE, hw_wake, NULL);
    if (!source) return -1;
    int result = wl_event_loop_dispatch(loop, timeout);
    wl_event_source_remove(source);
    return result;
}
