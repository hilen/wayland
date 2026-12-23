#pragma once

typedef struct HwGrip {
    struct zwp_locked_pointer_v1 *locked;
    struct zwp_confined_pointer_v1 *confined;
    bool active;
} HwGrip;

static void hw_grip_locked(void *data, struct zwp_locked_pointer_v1 *lock) { ((HwGrip *)data)->active = true; }
static void hw_grip_unlocked(void *data, struct zwp_locked_pointer_v1 *lock) { ((HwGrip *)data)->active = false; }
static void hw_grip_confined(void *data, struct zwp_confined_pointer_v1 *lock) { ((HwGrip *)data)->active = true; }
static void hw_grip_unconfined(void *data, struct zwp_confined_pointer_v1 *lock) { ((HwGrip *)data)->active = false; }

static const struct zwp_locked_pointer_v1_listener hw_locked_events = {.locked = hw_grip_locked, .unlocked = hw_grip_unlocked};
static const struct zwp_confined_pointer_v1_listener hw_confined_events = {.confined = hw_grip_confined, .unconfined = hw_grip_unconfined};

static void hw_grip_free(HwGrip *grip) {
    if (grip->locked) zwp_locked_pointer_v1_destroy(grip->locked);
    if (grip->confined) zwp_confined_pointer_v1_destroy(grip->confined);
    free(grip);
}

static HwGrip *hw_grip(HwInput *input, struct wl_registry *registry, uint32_t name, struct wl_surface *surface,
                       struct wl_region *region, bool confine) {
    if (!input->pointer) return NULL;
    HwGrip *grip = calloc(1, sizeof *grip);
    struct zwp_pointer_constraints_v1 *manager = grip ? wl_registry_bind(registry, name, &zwp_pointer_constraints_v1_interface, 1) : NULL;
    if (!manager) {
        free(grip);
        return NULL;
    }
    uint32_t keep = ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT;
    if (confine) {
        grip->confined = zwp_pointer_constraints_v1_confine_pointer(manager, surface, input->pointer, region, keep);
        if (grip->confined) zwp_confined_pointer_v1_add_listener(grip->confined, &hw_confined_events, grip);
    } else {
        grip->locked = zwp_pointer_constraints_v1_lock_pointer(manager, surface, input->pointer, region, keep);
        if (grip->locked) zwp_locked_pointer_v1_add_listener(grip->locked, &hw_locked_events, grip);
    }
    zwp_pointer_constraints_v1_destroy(manager);
    if (grip->confined || grip->locked) return grip;
    free(grip);
    return NULL;
}

static HwGrip *hw_lock_grip(HwInput *input, struct wl_registry *registry, uint32_t name, struct wl_surface *surface) {
    return hw_grip(input, registry, name, surface, NULL, false);
}

static HwGrip *hw_confine_grip(HwInput *input, struct wl_registry *registry, uint32_t name, struct wl_surface *surface,
                               struct wl_region *region) {
    return hw_grip(input, registry, name, surface, region, true);
}

static bool hw_grip_active(HwGrip *grip) { return grip->active; }

static bool hw_grip_hint(HwGrip *grip, int32_t x, int32_t y) {
    if (!grip->locked) return false;
    zwp_locked_pointer_v1_set_cursor_position_hint(grip->locked, x, y);
    return true;
}

static void hw_moved_by(void *data, struct zwp_relative_pointer_v1 *relative, uint32_t high, uint32_t low,
                        wl_fixed_t dx, wl_fixed_t dy, wl_fixed_t raw_x, wl_fixed_t raw_y) {
    HwInput *i = data;
    uint32_t time = (uint32_t)((((uint64_t)high << 32) | low) / 1000);
    i->notify(HW_RELATIVE, i->pointer_id, 0, time, dx, dy, 0, 0, "", i->context);
    i->notify(HW_RAW, i->pointer_id, 0, time, raw_x, raw_y, 0, 0, "", i->context);
}
static const struct zwp_relative_pointer_v1_listener hw_relative_events = {.relative_motion = hw_moved_by};

static bool hw_follow(HwInput *input, struct wl_registry *registry, uint32_t name) {
    if (!input->pointer) return false;
    if (input->relative) return true;
    struct zwp_relative_pointer_manager_v1 *manager = wl_registry_bind(registry, name, &zwp_relative_pointer_manager_v1_interface, 1);
    if (!manager) return false;
    input->relative = zwp_relative_pointer_manager_v1_get_relative_pointer(manager, input->pointer);
    zwp_relative_pointer_manager_v1_destroy(manager);
    return input->relative && !zwp_relative_pointer_v1_add_listener(input->relative, &hw_relative_events, input);
}
