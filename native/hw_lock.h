#pragma once

typedef struct HwLock {
    struct wl_resource *resource;
    HwSurface *surface;
    struct wl_array area, next_area;
    wl_fixed_t hint_x, hint_y, next_x, next_y;
    bool confine, once, active, hinted, next_hinted, bounded, next_bounded, area_changed;
} HwLock;

static void hw_lock_notice(HwSurface *s, int32_t kind) {
    HwLock *lock = s->lock;
    s->host->notify("lock", s->client, s->id, lock->hint_x, lock->hint_y, kind, lock->hinted, "", NULL, s->host->context);
}

static void hw_lock_detach(HwLock *lock) {
    if (!lock->surface) return;
    lock->surface->lock = NULL;
    lock->surface = NULL;
}

static void hw_lock_hold(HwLock *lock, bool on) {
    if (lock->active == on) return;
    lock->active = on;
    if (lock->confine) {
        if (on) zwp_confined_pointer_v1_send_confined(lock->resource);
        else zwp_confined_pointer_v1_send_unconfined(lock->resource);
    } else if (on) zwp_locked_pointer_v1_send_locked(lock->resource);
    else zwp_locked_pointer_v1_send_unlocked(lock->resource);
    if (!on && lock->once) hw_lock_detach(lock);
}

static void hw_lock_gone(struct wl_resource *r) {
    HwLock *lock = wl_resource_get_user_data(r);
    if (lock->surface) {
        if (lock->active) hw_lock_notice(lock->surface, 0);
        hw_lock_detach(lock);
    }
    wl_array_release(&lock->area);
    wl_array_release(&lock->next_area);
    free(lock);
}

static void hw_lock_commit(HwSurface *s) {
    HwLock *lock = s->lock;
    if (!lock) return;
    if (lock->next_hinted) {
        lock->hint_x = lock->next_x;
        lock->hint_y = lock->next_y;
        lock->hinted = true;
        lock->next_hinted = false;
    }
    if (lock->area_changed) {
        lock->bounded = lock->next_bounded;
        if (wl_array_copy(&lock->area, &lock->next_area) < 0) lock->bounded = false;
        lock->area_changed = false;
    }
}

static void hw_lock_area(struct wl_client *c, struct wl_resource *r, struct wl_resource *region) {
    HwLock *lock = wl_resource_get_user_data(r);
    lock->next_bounded = region != NULL;
    lock->area_changed = true;
    if (region && wl_array_copy(&lock->next_area, wl_resource_get_user_data(region)) < 0) wl_resource_post_no_memory(r);
}

static void hw_lock_hint(struct wl_client *c, struct wl_resource *r, wl_fixed_t x, wl_fixed_t y) {
    HwLock *lock = wl_resource_get_user_data(r);
    lock->next_x = x;
    lock->next_y = y;
    lock->next_hinted = true;
}

static const struct zwp_locked_pointer_v1_interface hw_locked_impl = {
    .destroy = hw_destroy, .set_cursor_position_hint = hw_lock_hint, .set_region = hw_lock_area
};
static const struct zwp_confined_pointer_v1_interface hw_confined_impl = {
    .destroy = hw_destroy, .set_region = hw_lock_area
};

static void hw_lock_new(struct wl_client *c, struct wl_resource *manager, uint32_t id, struct wl_resource *surface,
                        struct wl_resource *region, uint32_t lifetime, bool confine) {
    HwSurface *s = wl_resource_get_user_data(surface);
    if (s->lock) {
        wl_resource_post_error(manager, ZWP_POINTER_CONSTRAINTS_V1_ERROR_ALREADY_CONSTRAINED, "surface already holds the pointer");
        return;
    }
    HwLock *lock = calloc(1, sizeof *lock);
    if (!lock) {
        wl_client_post_no_memory(c);
        return;
    }
    wl_array_init(&lock->area);
    wl_array_init(&lock->next_area);
    lock->resource = confine
        ? hw_object(c, &zwp_confined_pointer_v1_interface, id, &hw_confined_impl, lock, hw_lock_gone)
        : hw_object(c, &zwp_locked_pointer_v1_interface, id, &hw_locked_impl, lock, hw_lock_gone);
    if (!lock->resource) {
        free(lock);
        return;
    }
    lock->confine = confine;
    lock->once = lifetime == ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT;
    lock->bounded = region && wl_array_copy(&lock->area, wl_resource_get_user_data(region)) == 0;
    lock->surface = s;
    s->lock = lock;
    hw_lock_notice(s, confine ? 2 : 1);
}

static void hw_lock_pointer(struct wl_client *c, struct wl_resource *manager, uint32_t id, struct wl_resource *surface,
                            struct wl_resource *pointer, struct wl_resource *region, uint32_t lifetime) {
    hw_lock_new(c, manager, id, surface, region, lifetime, false);
}

static void hw_confine_pointer(struct wl_client *c, struct wl_resource *manager, uint32_t id, struct wl_resource *surface,
                               struct wl_resource *pointer, struct wl_resource *region, uint32_t lifetime) {
    hw_lock_new(c, manager, id, surface, region, lifetime, true);
}

static const struct zwp_pointer_constraints_v1_interface hw_constraints_impl = {
    .destroy = hw_destroy, .lock_pointer = hw_lock_pointer, .confine_pointer = hw_confine_pointer
};

static void hw_constraints_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_object(c, &zwp_pointer_constraints_v1_interface, id, &hw_constraints_impl, data, NULL);
}

static const struct zwp_relative_pointer_v1_interface hw_relative_impl = {.destroy = hw_destroy};

static void hw_relative_new(struct wl_client *c, struct wl_resource *manager, uint32_t id, struct wl_resource *pointer) {
    HwHost *host = wl_resource_get_user_data(manager);
    struct wl_resource *r = hw_object(c, &zwp_relative_pointer_v1_interface, id, &hw_relative_impl, host, hw_device_gone);
    if (r) wl_list_insert(&host->relatives, wl_resource_get_link(r));
}

static const struct zwp_relative_pointer_manager_v1_interface hw_relatives_impl = {
    .destroy = hw_destroy, .get_relative_pointer = hw_relative_new
};

static void hw_relatives_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_object(c, &zwp_relative_pointer_manager_v1_interface, id, &hw_relatives_impl, data, NULL);
}

static bool hw_enable_locks(struct wl_display *d) {
    HwHost *host = hw_host(d);
    return wl_global_create(d, &zwp_pointer_constraints_v1_interface, 1, host, hw_constraints_bind) &&
           wl_global_create(d, &zwp_relative_pointer_manager_v1_interface, 1, host, hw_relatives_bind);
}

// The motion that follows closes the frame, so both events count as 1 movement.
static bool hw_relative(struct wl_display *d, uint32_t time, int32_t x, int32_t y, int32_t raw_x, int32_t raw_y, bool last) {
    HwHost *host = hw_host(d);
    HwSurface *focus = hw_find(d, host->pointer_focus);
    if (!focus) return false;
    uint64_t micros = (uint64_t)time * 1000;
    struct wl_resource *r;
    wl_resource_for_each(r, &host->relatives) {
        if (hw_recipient(r, focus))
            zwp_relative_pointer_v1_send_relative_motion(r, micros >> 32, (uint32_t)micros, x, y, raw_x, raw_y);
    }
    if (!last) return true;
    wl_resource_for_each(r, &host->pointers) {
        if (hw_recipient(r, focus) && wl_resource_get_version(r) >= 5) wl_pointer_send_frame(r);
    }
    return true;
}

static int32_t hw_lock_kind(struct wl_display *d, uint64_t id) {
    HwSurface *s = hw_find(d, id);
    return !s || !s->lock ? 0 : s->lock->confine ? 2 : 1;
}

static bool hw_hold_pointer(struct wl_display *d, uint64_t id, bool on) {
    HwSurface *s = hw_find(d, id);
    if (!s || !s->lock) return false;
    hw_lock_hold(s->lock, on);
    return true;
}

// Finds the nearest point of the confined area on 1 axis pair, in fixed point.
static int32_t hw_confine_axis(struct wl_display *d, uint64_t id, int32_t x, int32_t y, bool vertical) {
    HwSurface *s = hw_find(d, id);
    int32_t kept = vertical ? y : x;
    if (!s || !s->lock || !s->lock->bounded) return kept;
    int64_t nearest = -1;
    HwRect *rect;
    wl_array_for_each(rect, &s->lock->area) {
        if (!rect->add) continue;
        int64_t left = (int64_t)rect->x * 256, top = (int64_t)rect->y * 256;
        int64_t right = left + (int64_t)rect->width * 256 - 1, bottom = top + (int64_t)rect->height * 256 - 1;
        int64_t px = x < left ? left : x > right ? right : x;
        int64_t py = y < top ? top : y > bottom ? bottom : y;
        int64_t distance = (px - x) * (px - x) + (py - y) * (py - y);
        if (nearest >= 0 && distance >= nearest) continue;
        nearest = distance;
        kept = (int32_t)(vertical ? py : px);
    }
    return kept;
}
