#pragma once
#include <xkbcommon/xkbcommon.h>

typedef void (*HwInputNotify)(uint32_t, uint32_t, uint32_t, uint32_t, int32_t, int32_t, uint32_t, int32_t, const char *, void *);

typedef struct HwInput {
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct zwp_pointer_gestures_v1 *gestures;
    struct zwp_pointer_gesture_swipe_v1 *swipe;
    struct zwp_relative_pointer_v1 *relative;
    uint32_t swipe_id;
    struct wl_keyboard *keyboard;
    struct wl_touch *touch;
    struct xkb_state *keys;
    uint32_t pointer_id, keyboard_id, touch_id, enter, serial, press;
    HwInputNotify notify;
    void *context;
} HwInput;

enum HwInputKind {
    HW_ENTER, HW_LEAVE, HW_MOTION, HW_BUTTON, HW_AXIS, HW_FOCUS, HW_BLUR, HW_KEY, HW_MODIFIERS,
    HW_DOWN, HW_MOVE, HW_UP, HW_CANCEL, HW_REPEAT, HW_KEYMAP_ERROR,
    HW_WARP, HW_SOURCE, HW_STOP, HW_DISCRETE, HW_VALUE120, HW_DIRECTION, HW_SHAPE, HW_ORIENTATION, HW_FRAME,
    HW_TEXT_ENTER, HW_TEXT_LEAVE, HW_PREEDIT, HW_INSERT, HW_DELETE, HW_DONE, HW_ACTION, HW_LANGUAGE, HW_HINT,
    HW_SWIPE_BEGIN, HW_SWIPE_UPDATE, HW_SWIPE_END, HW_RELATIVE, HW_RAW
};

static uint32_t hw_id(struct wl_surface *s) {
    return s ? wl_proxy_get_id((struct wl_proxy *)s) : 0;
}
static void hw_enter(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
    HwInput *i = data;
    i->pointer_id = hw_id(s);
    i->enter = serial;
    i->notify(HW_ENTER, i->pointer_id, serial, 0, x, y, 0, 0, "", i->context);
}
static void hw_leave(void *data, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
    HwInput *i = data;
    i->notify(HW_LEAVE, i->pointer_id, serial, 0, 0, 0, 0, 0, "", i->context);
    i->pointer_id = i->enter = i->press = 0;
}
static void hw_motion(void *data, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
    HwInput *i = data;
    i->notify(HW_MOTION, i->pointer_id, 0, time, x, y, 0, 0, "", i->context);
}
static void hw_button(void *data, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t code, uint32_t state) {
    HwInput *i = data;
    i->serial = serial;
    i->press = state ? serial : 0;
    i->notify(HW_BUTTON, i->pointer_id, serial, time, 0, 0, code, state, "", i->context);
}
static void hw_axis(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t amount) {
    HwInput *i = data;
    i->notify(HW_AXIS, i->pointer_id, 0, time, axis ? amount : 0, axis ? 0 : amount, axis, 0, "", i->context);
}
static void hw_pointer_frame(void *data, struct wl_pointer *p) {
    HwInput *i = data;
    i->notify(HW_FRAME, i->pointer_id, 0, 0, 0, 0, 0, 0, "", i->context);
}
static void hw_axis_source(void *data, struct wl_pointer *p, uint32_t source) {
    HwInput *i = data;
    i->notify(HW_SOURCE, i->pointer_id, 0, 0, 0, 0, source, 0, "", i->context);
}
static void hw_axis_stop(void *data, struct wl_pointer *p, uint32_t time, uint32_t axis) {
    HwInput *i = data;
    i->notify(HW_STOP, i->pointer_id, 0, time, 0, 0, axis, 0, "", i->context);
}
static void hw_discrete(void *data, struct wl_pointer *p, uint32_t axis, int32_t steps) {
    HwInput *i = data;
    i->notify(HW_DISCRETE, i->pointer_id, 0, 0, 0, 0, axis, steps, "", i->context);
}
static void hw_value120(void *data, struct wl_pointer *p, uint32_t axis, int32_t steps) {
    HwInput *i = data;
    i->notify(HW_VALUE120, i->pointer_id, 0, 0, 0, 0, axis, steps, "", i->context);
}
static void hw_axis_direction(void *data, struct wl_pointer *p, uint32_t axis, uint32_t direction) {
    HwInput *i = data;
    i->notify(HW_DIRECTION, i->pointer_id, 0, 0, 0, 0, axis, direction, "", i->context);
}
static void hw_warped(void *data, struct wl_pointer *p, wl_fixed_t x, wl_fixed_t y) {
    HwInput *i = data;
    i->notify(HW_WARP, i->pointer_id, 0, 0, x, y, 0, 0, "", i->context);
}
static const struct wl_pointer_listener hw_pointer_events = {
    .enter = hw_enter, .leave = hw_leave, .motion = hw_motion, .button = hw_button, .axis = hw_axis,
    .frame = hw_pointer_frame, .axis_source = hw_axis_source, .axis_stop = hw_axis_stop,
    .axis_discrete = hw_discrete, .axis_value120 = hw_value120, .axis_relative_direction = hw_axis_direction, .warp = hw_warped
};

static void hw_keymap(void *data, struct wl_keyboard *keyboard, uint32_t format, int fd, uint32_t size) {
    HwInput *i = data;
    if (i->keys) xkb_state_unref(i->keys);
    i->keys = NULL;
    if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && size > 1 && size <= 16777216) {
        char *source = malloc(size);
        if (source && pread(fd, source, size, 0) == size && !source[size - 1]) {
            struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
            if (context) {
                struct xkb_keymap *map = xkb_keymap_new_from_string(context, source, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
                if (map) {
                    i->keys = xkb_state_new(map);
                    xkb_keymap_unref(map);
                }
                xkb_context_unref(context);
            }
        }
        free(source);
    }
    close(fd);
    if (!i->keys) i->notify(HW_KEYMAP_ERROR, 0, 0, 0, 0, 0, 0, 0, "", i->context);
}
static void hw_focus_in(void *data, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s, struct wl_array *keys) {
    HwInput *i = data;
    i->keyboard_id = hw_id(s);
    i->serial = serial;
    i->notify(HW_FOCUS, i->keyboard_id, serial, 0, 0, 0, 0, 0, "", i->context);
}
static void hw_focus_out(void *data, struct wl_keyboard *k, uint32_t serial, struct wl_surface *s) {
    HwInput *i = data;
    i->notify(HW_BLUR, i->keyboard_id, serial, 0, 0, 0, 0, 0, "", i->context);
    i->keyboard_id = i->serial = 0;
}
static void hw_key_event(void *data, struct wl_keyboard *k, uint32_t serial, uint32_t time, uint32_t code, uint32_t down) {
    HwInput *i = data;
    char text[64] = {0};
    i->serial = serial;
    if (down && i->keys && code <= 767) xkb_state_key_get_utf8(i->keys, code + 8, text, sizeof text);
    i->notify(HW_KEY, i->keyboard_id, serial, time, 0, 0, code, down, text, i->context);
}
static void hw_mod_event(void *data, struct wl_keyboard *k, uint32_t serial, uint32_t depressed, uint32_t latched, uint32_t locked, uint32_t group) {
    HwInput *i = data;
    if (i->keys) xkb_state_update_mask(i->keys, depressed, latched, locked, 0, 0, group);
    i->notify(HW_MODIFIERS, i->keyboard_id, serial, 0, 0, 0, depressed | latched | locked, group, "", i->context);
}
static void hw_repeat(void *data, struct wl_keyboard *k, int32_t rate, int32_t delay) {
    HwInput *i = data;
    i->notify(HW_REPEAT, 0, 0, 0, 0, 0, rate, delay, "", i->context);
}
static const struct wl_keyboard_listener hw_keyboard_events = {
    .keymap = hw_keymap, .enter = hw_focus_in, .leave = hw_focus_out, .key = hw_key_event,
    .modifiers = hw_mod_event, .repeat_info = hw_repeat
};
static void hw_down(void *data, struct wl_touch *touch, uint32_t serial, uint32_t time, struct wl_surface *s, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    HwInput *i = data;
    i->touch_id = hw_id(s);
    i->serial = serial;
    i->notify(HW_DOWN, i->touch_id, serial, time, x, y, 0, id, "", i->context);
}
static void hw_up(void *data, struct wl_touch *touch, uint32_t serial, uint32_t time, int32_t id) {
    HwInput *i = data;
    i->notify(HW_UP, i->touch_id, serial, time, 0, 0, 0, id, "", i->context);
}
static void hw_touch_motion(void *data, struct wl_touch *touch, uint32_t time, int32_t id, wl_fixed_t x, wl_fixed_t y) {
    HwInput *i = data;
    i->notify(HW_MOVE, i->touch_id, 0, time, x, y, 0, id, "", i->context);
}
static void hw_touch_frame(void *data, struct wl_touch *touch) {
    HwInput *i = data;
    i->notify(HW_FRAME, i->touch_id, 0, 0, 0, 0, 0, 0, "", i->context);
}
static void hw_shape(void *data, struct wl_touch *touch, int32_t id, wl_fixed_t major, wl_fixed_t minor) {
    HwInput *i = data;
    i->notify(HW_SHAPE, i->touch_id, 0, 0, major, minor, 0, id, "", i->context);
}
static void hw_orientation(void *data, struct wl_touch *touch, int32_t id, wl_fixed_t angle) {
    HwInput *i = data;
    i->notify(HW_ORIENTATION, i->touch_id, 0, 0, angle, 0, 0, id, "", i->context);
}
static void hw_touch_cancel(void *data, struct wl_touch *touch) {
    HwInput *i = data;
    i->notify(HW_CANCEL, i->touch_id, 0, 0, 0, 0, 0, 0, "", i->context);
}
static const struct wl_touch_listener hw_touch_events = {
    .down = hw_down, .up = hw_up, .motion = hw_touch_motion, .cancel = hw_touch_cancel, .frame = hw_touch_frame,
    .shape = hw_shape, .orientation = hw_orientation
};

static void hw_swipe_start(void *data, struct zwp_pointer_gesture_swipe_v1 *swipe, uint32_t serial,
                           uint32_t time, struct wl_surface *surface, uint32_t fingers) {
    HwInput *i = data;
    i->swipe_id = hw_id(surface);
    i->notify(HW_SWIPE_BEGIN, i->swipe_id, serial, time, 0, 0, fingers, 0, "", i->context);
}
static void hw_swipe_delta(void *data, struct zwp_pointer_gesture_swipe_v1 *swipe, uint32_t time, wl_fixed_t dx, wl_fixed_t dy) {
    HwInput *i = data;
    i->notify(HW_SWIPE_UPDATE, i->swipe_id, 0, time, dx, dy, 0, 0, "", i->context);
}
static void hw_swipe_finish(void *data, struct zwp_pointer_gesture_swipe_v1 *swipe, uint32_t serial, uint32_t time, int32_t cancelled) {
    HwInput *i = data;
    i->notify(HW_SWIPE_END, i->swipe_id, serial, time, 0, 0, 0, cancelled, "", i->context);
    i->swipe_id = 0;
}
static const struct zwp_pointer_gesture_swipe_v1_listener hw_swipe_events = {
    .begin = hw_swipe_start, .update = hw_swipe_delta, .end = hw_swipe_finish
};

static bool hw_swipes(HwInput *i, struct wl_registry *registry, uint32_t name, uint32_t version) {
    i->gestures = wl_registry_bind(registry, name, &zwp_pointer_gestures_v1_interface, version);
    return i->gestures != NULL;
}

static void hw_caps(void *data, struct wl_seat *seat, uint32_t caps) {
    HwInput *i = data;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !i->pointer) {
        i->pointer = wl_seat_get_pointer(seat);
        if (i->pointer) wl_pointer_add_listener(i->pointer, &hw_pointer_events, i);
        if (i->pointer && i->gestures) {
            i->swipe = zwp_pointer_gestures_v1_get_swipe_gesture(i->gestures, i->pointer);
            if (i->swipe) zwp_pointer_gesture_swipe_v1_add_listener(i->swipe, &hw_swipe_events, i);
        }
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && i->pointer) {
        if (i->swipe_id && i->notify) hw_swipe_finish(i, i->swipe, 0, 0, 1);
        if (i->pointer_id && i->notify) hw_leave(i, i->pointer, 0, NULL);
        if (i->swipe) zwp_pointer_gesture_swipe_v1_destroy(i->swipe);
        i->swipe = NULL;
        if (i->relative) zwp_relative_pointer_v1_destroy(i->relative);
        i->relative = NULL;
        if (wl_pointer_get_version(i->pointer) >= 3) wl_pointer_release(i->pointer);
        else wl_pointer_destroy(i->pointer);
        i->pointer = NULL;
        i->pointer_id = i->enter = i->press = 0;
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !i->keyboard) {
        i->keyboard = wl_seat_get_keyboard(seat);
        if (i->keyboard) wl_keyboard_add_listener(i->keyboard, &hw_keyboard_events, i);
    } else if (!(caps & WL_SEAT_CAPABILITY_KEYBOARD) && i->keyboard) {
        if (i->keyboard_id && i->notify) hw_focus_out(i, i->keyboard, 0, NULL);
        if (wl_keyboard_get_version(i->keyboard) >= 3) wl_keyboard_release(i->keyboard);
        else wl_keyboard_destroy(i->keyboard);
        i->keyboard = NULL;
        i->keyboard_id = i->serial = 0;
    }
    if ((caps & WL_SEAT_CAPABILITY_TOUCH) && !i->touch) {
        i->touch = wl_seat_get_touch(seat);
        if (i->touch) wl_touch_add_listener(i->touch, &hw_touch_events, i);
    } else if (!(caps & WL_SEAT_CAPABILITY_TOUCH) && i->touch) {
        if (wl_touch_get_version(i->touch) >= 3) wl_touch_release(i->touch);
        else wl_touch_destroy(i->touch);
        i->touch = NULL;
    }
}

static void hw_seat_name(void *data, struct wl_seat *seat, const char *name) {}
static const struct wl_seat_listener hw_seat_events = {.capabilities = hw_caps, .name = hw_seat_name};

static HwInput *hw_input(struct wl_registry *registry, uint32_t name, uint32_t version) {
    HwInput *i = calloc(1, sizeof *i);
    if (!i) return NULL;
    i->seat = wl_registry_bind(registry, name, &wl_seat_interface, version);
    if (!i->seat) {
        free(i);
        return NULL;
    }
    return i;
}

static bool hw_watch(HwInput *i, HwInputNotify notify, void *context) {
    i->notify = notify;
    i->context = context;
    return wl_seat_add_listener(i->seat, &hw_seat_events, i) == 0;
}

static void hw_input_free(HwInput *i) {
    i->notify = NULL;
    hw_caps(i, i->seat, 0);
    if (i->gestures) {
        if (zwp_pointer_gestures_v1_get_version(i->gestures) >= 2) zwp_pointer_gestures_v1_release(i->gestures);
        else wl_proxy_destroy((struct wl_proxy *)i->gestures);
    }
    if (i->keys) xkb_state_unref(i->keys);
    if (wl_seat_get_version(i->seat) >= 5) wl_seat_release(i->seat);
    else wl_seat_destroy(i->seat);
    free(i);
}

static bool hw_cursor(HwInput *i, struct wl_surface *surface, int32_t x, int32_t y) {
    if (!i->pointer || !i->pointer_id) return false;
    if (surface && wl_proxy_get_display((struct wl_proxy *)i->seat) != wl_proxy_get_display((struct wl_proxy *)surface)) return false;
    wl_pointer_set_cursor(i->pointer, i->enter, surface, x, y);
    return true;
}

static bool hw_hide(HwInput *i) { return hw_cursor(i, NULL, 0, 0); }
