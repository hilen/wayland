#pragma once

static bool hw_recipient(struct wl_resource *device, HwSurface *surface) {
    return surface && wl_resource_get_client(device) == wl_resource_get_client(surface->resource);
}

static void hw_device_gone(struct wl_resource *resource) {
    wl_list_remove(wl_resource_get_link(resource));
}

static struct wl_resource *hw_device(struct wl_client *c, struct wl_resource *seat, uint32_t id,
                                     const struct wl_interface *type, const void *methods, struct wl_list *devices) {
    struct wl_resource *r = wl_resource_create(c, type, wl_resource_get_version(seat), id);
    if (!r) {
        wl_client_post_no_memory(c);
        return NULL;
    }
    wl_list_insert(devices, wl_resource_get_link(r));
    wl_resource_set_implementation(r, methods, wl_resource_get_user_data(seat), hw_device_gone);
    return r;
}

static void hw_set_cursor(struct wl_client *c, struct wl_resource *r, uint32_t serial,
                          struct wl_resource *surface, int32_t x, int32_t y) {
    HwHost *h = wl_resource_get_user_data(r);
    HwSurface *focus = hw_find(h->display, h->pointer_focus);
    if (serial != h->pointer_enter || !hw_recipient(r, focus)) return;
    HwSurface *s = surface ? wl_resource_get_user_data(surface) : NULL;
    if (s && (s->sub || s->layer || s->xdg)) {
        wl_resource_post_error(r, WL_POINTER_ERROR_ROLE, "surface already has a role");
        return;
    }
    if (s) s->cursor = true;
    hw_metadata(s ? s : focus, s ? "cursor" : "hide_cursor", "", x, y);
}

static const struct wl_pointer_interface hw_pointer_requests = {.set_cursor = hw_set_cursor, .release = hw_destroy};
static const struct wl_keyboard_interface hw_keyboard_requests = {.release = hw_destroy};
static const struct wl_touch_interface hw_touch_requests = {.release = hw_destroy};

static void hw_get_pointer(struct wl_client *c, struct wl_resource *seat, uint32_t id) {
    HwHost *h = wl_resource_get_user_data(seat);
    struct wl_resource *r = hw_device(c, seat, id, &wl_pointer_interface, &hw_pointer_requests, &h->pointers);
    HwSurface *focus = hw_find(h->display, h->pointer_focus);
    if (r && hw_recipient(r, focus)) {
        wl_pointer_send_enter(r, h->pointer_enter, focus->resource, h->pointer_x, h->pointer_y);
        if (wl_resource_get_version(r) >= 5) wl_pointer_send_frame(r);
    }
}

static void hw_modifiers(HwHost *h, struct wl_resource *r, uint32_t serial) {
    wl_keyboard_send_modifiers(r, serial,
        xkb_state_serialize_mods(h->keys_state, XKB_STATE_MODS_DEPRESSED),
        xkb_state_serialize_mods(h->keys_state, XKB_STATE_MODS_LATCHED),
        xkb_state_serialize_mods(h->keys_state, XKB_STATE_MODS_LOCKED),
        xkb_state_serialize_layout(h->keys_state, XKB_STATE_LAYOUT_EFFECTIVE));
}

static void hw_keyboard_enter(HwHost *h, struct wl_resource *r, HwSurface *s, uint32_t serial) {
    struct wl_array keys = {.size = h->key_count * sizeof(uint32_t), .data = h->keys};
    wl_keyboard_send_enter(r, serial, s->resource, &keys);
    hw_modifiers(h, r, serial);
}

static void hw_send_keymap(HwHost *h, struct wl_resource *r) {
    char *map = xkb_keymap_get_as_string(xkb_state_get_keymap(h->keys_state), XKB_KEYMAP_FORMAT_TEXT_V1);
    size_t size = map ? strlen(map) + 1 : 0;
    int fd = map ? hw_memory(size) : -1;
    if (fd < 0 || pwrite(fd, map, size, 0) != (ssize_t)size) {
        wl_client_post_no_memory(wl_resource_get_client(r));
    } else {
        wl_keyboard_send_keymap(r, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, size);
    }
    if (fd >= 0) close(fd);
    free(map);
}

static void hw_get_keyboard(struct wl_client *c, struct wl_resource *seat, uint32_t id) {
    HwHost *h = wl_resource_get_user_data(seat);
    struct wl_resource *r = hw_device(c, seat, id, &wl_keyboard_interface, &hw_keyboard_requests, &h->keyboards);
    if (!r) return;
    hw_send_keymap(h, r);
    if (wl_resource_get_version(r) >= 4) wl_keyboard_send_repeat_info(r, wl_resource_get_version(r) >= 10 ? 0 : 25, 400);
    HwSurface *focus = hw_find(h->display, h->focus);
    if (hw_recipient(r, focus)) hw_keyboard_enter(h, r, focus, h->enter);
}

static struct xkb_state *hw_build_keymap(const char *layouts, const char *options, uint32_t count) {
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context) return NULL;
    struct xkb_rule_names names = {.layout = layouts, .options = options};
    struct xkb_keymap *map = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    if (!map) return NULL;
    struct xkb_state *state = xkb_keymap_num_layouts(map) == count ? xkb_state_new(map) : NULL;
    xkb_keymap_unref(map);
    return state;
}

static bool hw_check_keymap(const char *layouts, const char *options, uint32_t count) {
    struct xkb_state *state = hw_build_keymap(layouts, options, count);
    if (!state) return false;
    xkb_state_unref(state);
    return true;
}

static bool hw_set_keymap(struct wl_display *d, const char *layouts, const char *options, uint32_t count) {
    HwHost *h = hw_host(d);
    struct xkb_state *state = hw_build_keymap(layouts, options, count);
    if (!state) return false;
    for (unsigned i = 0; i < h->key_count; i++)
        xkb_state_update_key(state, h->keys[i] + 8, XKB_KEY_DOWN);
    xkb_state_unref(h->keys_state);
    h->keys_state = state;
    struct wl_resource *r;
    HwSurface *focus = hw_find(d, h->focus);
    uint32_t serial = wl_display_next_serial(d);
    wl_resource_for_each(r, &h->keyboards) {
        hw_send_keymap(h, r);
        if (hw_recipient(r, focus)) hw_modifiers(h, r, serial);
    }
    return true;
}

static bool hw_set_layout(struct wl_display *d, uint32_t index) {
    HwHost *h = hw_host(d);
    struct xkb_state *state = h->keys_state;
    if (index >= xkb_keymap_num_layouts(xkb_state_get_keymap(state))) return false;
    xkb_state_update_mask(state,
        xkb_state_serialize_mods(state, XKB_STATE_MODS_DEPRESSED),
        xkb_state_serialize_mods(state, XKB_STATE_MODS_LATCHED),
        xkb_state_serialize_mods(state, XKB_STATE_MODS_LOCKED), 0, 0, index);
    struct wl_resource *r;
    HwSurface *focus = hw_find(d, h->focus);
    uint32_t serial = wl_display_next_serial(d);
    wl_resource_for_each(r, &h->keyboards)
        if (hw_recipient(r, focus)) hw_modifiers(h, r, serial);
    return true;
}

static void hw_get_touch(struct wl_client *c, struct wl_resource *seat, uint32_t id) {
    HwHost *h = wl_resource_get_user_data(seat);
    hw_device(c, seat, id, &wl_touch_interface, &hw_touch_requests, &h->touches);
}

static const struct wl_seat_interface hw_seat_impl = {
    .get_pointer = hw_get_pointer, .get_keyboard = hw_get_keyboard, .get_touch = hw_get_touch, .release = hw_destroy
};

static void hw_seat_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    struct wl_resource *r = wl_resource_create(c, &wl_seat_interface, version, id);
    if (!r) {
        wl_client_post_no_memory(c);
        return;
    }
    wl_resource_set_implementation(r, &hw_seat_impl, data, NULL);
    wl_seat_send_capabilities(r, WL_SEAT_CAPABILITY_POINTER | WL_SEAT_CAPABILITY_KEYBOARD | WL_SEAT_CAPABILITY_TOUCH);
    if (version >= 2) wl_seat_send_name(r, "seat0");
}

static bool hw_seat(struct wl_display *d) {
    HwHost *h = hw_host(d);
    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!context) return false;
    struct xkb_keymap *map = xkb_keymap_new_from_names(context, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    if (!map) return false;
    h->keys_state = xkb_state_new(map);
    xkb_keymap_unref(map);
    return h->keys_state && wl_global_create(d, &wl_seat_interface, 11, h, hw_seat_bind);
}

static void hw_selection_changed(HwHost *h);
static void hw_text_focus(HwHost *host, HwSurface *old, HwSurface *next);
static void hw_lock_hold(struct HwLock *lock, bool on);

static bool hw_pointer_focus(struct wl_display *d, uint64_t id, int32_t x, int32_t y) {
    HwHost *h = hw_host(d);
    HwSurface *s = hw_find(d, id), *old = hw_find(d, h->pointer_focus);
    if (id && (!s || s->cursor)) return false;
    if (s == old) return true;
    if (old && old->lock) hw_lock_hold(old->lock, false);
    struct wl_resource *r;
    uint32_t serial = wl_display_next_serial(d);
    wl_resource_for_each(r, &h->pointers) {
        if (hw_recipient(r, old)) wl_pointer_send_leave(r, serial, old->resource);
        if (hw_recipient(r, s)) wl_pointer_send_enter(r, serial, s->resource, x, y);
        if (wl_resource_get_version(r) >= 5 && (hw_recipient(r, old) || hw_recipient(r, s)))
            wl_pointer_send_frame(r);
    }
    h->pointer_focus = id;
    h->pointer_x = x;
    h->pointer_y = y;
    h->button_serial = 0;
    h->pointer_enter = serial;
    return true;
}

static bool hw_keyboard_focus(struct wl_display *d, uint64_t id) {
    HwHost *h = hw_host(d);
    HwSurface *s = hw_find(d, id), *old = hw_find(d, h->focus);
    if (id && (!s || s->cursor)) return false;
    if (!id) {
        while (h->key_count)
            xkb_state_update_key(h->keys_state, h->keys[--h->key_count] + 8, XKB_KEY_UP);
    }
    if (s == old) return true;
    struct wl_resource *r;
    uint32_t serial = wl_display_next_serial(d);
    wl_resource_for_each(r, &h->keyboards) {
        if (hw_recipient(r, old)) wl_keyboard_send_leave(r, serial, old->resource);
        if (hw_recipient(r, s)) hw_keyboard_enter(h, r, s, serial);
    }
    if (h->contact_count) {
        wl_resource_for_each(r, &h->touches)
            if (hw_recipient(r, old)) wl_touch_send_cancel(r);
        h->contact_count = 0;
    }
    hw_text_focus(h, old, s);
    h->focus = id;
    h->enter = serial;
    hw_selection_changed(h);
    return true;
}

static bool hw_focus(struct wl_display *d, uint64_t id, int32_t x, int32_t y) {
    return hw_pointer_focus(d, id, x, y) && hw_keyboard_focus(d, id);
}

static bool hw_pointer_event(struct wl_display *d, int32_t kind, uint32_t time, int32_t x, int32_t y) {
    HwHost *h = hw_host(d);
    HwSurface *s = hw_find(d, h->pointer_focus);
    if (!s) return false;
    if (kind == 0 || kind == 3) {
        h->pointer_x = x;
        h->pointer_y = y;
    }
    uint32_t serial = wl_display_next_serial(d);
    if (kind == 1) h->button_serial = y ? serial : 0;
    struct wl_resource *r;
    wl_resource_for_each(r, &h->pointers) {
        if (!hw_recipient(r, s)) continue;
        if (kind == 3 && wl_resource_get_version(r) >= 11) wl_pointer_send_warp(r, x, y);
        else if (kind == 0 || kind == 3) wl_pointer_send_motion(r, time, x, y);
        if (kind == 1) wl_pointer_send_button(r, serial, time, x, y);
        if (kind == 2) {
            if (x) wl_pointer_send_axis(r, time, WL_POINTER_AXIS_HORIZONTAL_SCROLL, x);
            if (y) wl_pointer_send_axis(r, time, WL_POINTER_AXIS_VERTICAL_SCROLL, y);
        }
        if (wl_resource_get_version(r) >= 5) wl_pointer_send_frame(r);
    }
    return true;
}

static bool hw_key(struct wl_display *d, uint32_t time, uint32_t code, bool down) {
    HwHost *h = hw_host(d);
    HwSurface *s = hw_find(d, h->focus);
    if (!s || code > 767) return false;
    unsigned i = 0;
    while (i < h->key_count && h->keys[i] != code) i++;
    if (down) {
        if (i < h->key_count || h->key_count == 256) return false;
        h->keys[h->key_count++] = code;
    } else {
        if (i == h->key_count) return false;
        h->keys[i] = h->keys[--h->key_count];
    }
    uint32_t serial = wl_display_next_serial(d);
    bool changed = xkb_state_update_key(h->keys_state, code + 8, down ? XKB_KEY_DOWN : XKB_KEY_UP);
    struct wl_resource *r;
    wl_resource_for_each(r, &h->keyboards) {
        if (!hw_recipient(r, s)) continue;
        wl_keyboard_send_key(r, serial, time, code, down);
        if (changed) hw_modifiers(h, r, serial);
    }
    return true;
}

static bool hw_touch(struct wl_display *d, int32_t kind, uint32_t time, int32_t id, int32_t x, int32_t y) {
    HwHost *h = hw_host(d);
    HwSurface *s = hw_find(d, h->focus);
    if (!s) return false;
    size_t i = 0;
    while (i < h->contact_count && h->contacts[i] != id) i++;
    if (kind == 0) {
        if (i < h->contact_count || i == 32) return false;
        h->contacts[h->contact_count++] = id;
    } else if (kind == 3) h->contact_count = 0;
    else if (i == h->contact_count) return false;
    else if (kind == 2) h->contacts[i] = h->contacts[--h->contact_count];
    uint32_t serial = wl_display_next_serial(d);
    struct wl_resource *r;
    wl_resource_for_each(r, &h->touches) {
        if (!hw_recipient(r, s)) continue;
        if (kind == 0) wl_touch_send_down(r, serial, time, s->resource, id, x, y);
        if (kind == 1) wl_touch_send_motion(r, time, id, x, y);
        if (kind == 2) wl_touch_send_up(r, serial, time, id);
        if (kind == 3) wl_touch_send_cancel(r);
        else wl_touch_send_frame(r);
    }
    return true;
}

static bool hw_wheel(struct wl_display *d, uint32_t time, bool horizontal, int32_t steps, int32_t amount, bool inverted) {
    HwHost *h = hw_host(d);
    HwSurface *s = hw_find(d, h->pointer_focus);
    if (!s || !steps || steps < -1000000 || steps > 1000000) return false;
    struct wl_resource *r;
    uint32_t axis = horizontal ? WL_POINTER_AXIS_HORIZONTAL_SCROLL : WL_POINTER_AXIS_VERTICAL_SCROLL;
    wl_resource_for_each(r, &h->pointers) {
        if (!hw_recipient(r, s)) continue;
        int v = wl_resource_get_version(r);
        if (v >= 5) wl_pointer_send_axis_source(r, WL_POINTER_AXIS_SOURCE_WHEEL);
        if (v >= 8) wl_pointer_send_axis_value120(r, axis, steps);
        else if (v >= 5 && steps % 120 == 0) wl_pointer_send_axis_discrete(r, axis, steps / 120);
        if (v >= 9) wl_pointer_send_axis_relative_direction(r, axis, inverted);
        wl_pointer_send_axis(r, time, axis, amount);
        if (v >= 5) wl_pointer_send_frame(r);
    }
    return true;
}

static bool hw_repeat_key(struct wl_display *d, uint32_t time, uint32_t code) {
    HwHost *h = hw_host(d);
    HwSurface *s = hw_find(d, h->focus);
    if (!s) return false;
    unsigned idx = 0;
    while (idx < h->key_count && h->keys[idx] != code) idx++;
    if (idx == h->key_count) return false;
    struct wl_resource *r;
    uint32_t serial = wl_display_next_serial(d);
    wl_resource_for_each(r, &h->keyboards)
        if (hw_recipient(r, s) && wl_resource_get_version(r) >= 10)
            wl_keyboard_send_key(r, serial, time, code, WL_KEYBOARD_KEY_STATE_REPEATED);
    return true;
}

static bool hw_contact(struct wl_display *d, int32_t id, int32_t major, int32_t minor, int32_t angle) {
    HwHost *h = hw_host(d);
    HwSurface *s = hw_find(d, h->focus);
    if (!s || major < minor || minor < 0 || angle < -180 * 256 || angle > 180 * 256) return false;
    size_t i = 0;
    while (i < h->contact_count && h->contacts[i] != id) i++;
    if (i == h->contact_count) return false;
    struct wl_resource *r;
    wl_resource_for_each(r, &h->touches) {
        if (!hw_recipient(r, s) || wl_resource_get_version(r) < 6) continue;
        wl_touch_send_shape(r, id, major, minor);
        wl_touch_send_orientation(r, id, angle);
        wl_touch_send_frame(r);
    }
    return true;
}

static const struct zwp_pointer_gesture_swipe_v1_interface hw_swipe_requests = {.destroy = hw_destroy};
static const struct zwp_pointer_gesture_pinch_v1_interface hw_pinch_requests = {.destroy = hw_destroy};

static void hw_get_swipe(struct wl_client *c, struct wl_resource *manager, uint32_t id, struct wl_resource *pointer) {
    HwHost *host = wl_resource_get_user_data(pointer);
    struct wl_resource *r = hw_object(c, &zwp_pointer_gesture_swipe_v1_interface, id, &hw_swipe_requests, host, hw_device_gone);
    if (r) wl_list_insert(&host->swipes, wl_resource_get_link(r));
}

static void hw_get_pinch(struct wl_client *c, struct wl_resource *manager, uint32_t id, struct wl_resource *pointer) {
    hw_object(c, &zwp_pointer_gesture_pinch_v1_interface, id, &hw_pinch_requests, NULL, NULL);
}

static const struct zwp_pointer_gestures_v1_interface hw_gesture_requests = {
    .get_swipe_gesture = hw_get_swipe, .get_pinch_gesture = hw_get_pinch
};

static void hw_gesture_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_object(c, &zwp_pointer_gestures_v1_interface, id, &hw_gesture_requests, data, NULL);
}

static bool hw_enable_swipes(struct wl_display *d) {
    return wl_global_create(d, &zwp_pointer_gestures_v1_interface, 1, hw_host(d), hw_gesture_bind) != NULL;
}

static bool hw_send_swipe(struct wl_display *d, uint32_t time, int32_t kind, int32_t x, int32_t y) {
    HwHost *host = hw_host(d);
    HwSurface *target = hw_find(d, host->pointer_focus);
    if (!target) return false;
    struct wl_resource *r;
    uint32_t serial = wl_display_next_serial(d);
    wl_resource_for_each(r, &host->swipes) {
        if (!hw_recipient(r, target)) continue;
        if (kind == 0) zwp_pointer_gesture_swipe_v1_send_begin(r, serial, time, target->resource, x);
        if (kind == 1) zwp_pointer_gesture_swipe_v1_send_update(r, time, x, y);
        if (kind == 2) zwp_pointer_gesture_swipe_v1_send_end(r, serial, time, x);
    }
    return true;
}
