#pragma once

typedef struct HwPosition {
    int32_t x, y, w, h, width, height, dx, dy;
    uint32_t anchor, gravity, adjustment, parent_serial;
    int32_t parent_w, parent_h;
    bool reactive;
} HwPosition;

static void hw_position_free(struct wl_resource *r) { free(wl_resource_get_user_data(r)); }

static void hw_pos_destroy(struct wl_client *c, struct wl_resource *r) { wl_resource_destroy(r); }
static void hw_pos_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    HwPosition *p = wl_resource_get_user_data(r);
    if (w < 1 || h < 1) {
        wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "invalid popup size");
        return;
    }
    p->width = w;
    p->height = h;
}
static void hw_pos_rect(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    HwPosition *p = wl_resource_get_user_data(r);
    if (w < 0 || h < 0) {
        wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "invalid anchor rectangle");
        return;
    }
    p->x = x;
    p->y = y;
    p->w = w;
    p->h = h;
}
static void hw_pos_anchor(struct wl_client *c, struct wl_resource *r, uint32_t anchor) {
    HwPosition *p = wl_resource_get_user_data(r);
    if (anchor > 8) wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "invalid popup anchor");
    else p->anchor = anchor;
}
static void hw_pos_gravity(struct wl_client *c, struct wl_resource *r, uint32_t gravity) {
    HwPosition *p = wl_resource_get_user_data(r);
    if (gravity > 8) wl_resource_post_error(r, XDG_POSITIONER_ERROR_INVALID_INPUT, "invalid popup gravity");
    else p->gravity = gravity;
}
static void hw_pos_constraint(struct wl_client *c, struct wl_resource *r, uint32_t value) {
    HwPosition *p = wl_resource_get_user_data(r);
    p->adjustment = value;
}
static void hw_pos_offset(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) {
    HwPosition *p = wl_resource_get_user_data(r);
    p->dx = x;
    p->dy = y;
}
static void hw_reactive(struct wl_client *c, struct wl_resource *r) {
    HwPosition *p = wl_resource_get_user_data(r);
    p->reactive = true;
}
static void hw_parent_size(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    HwPosition *p = wl_resource_get_user_data(r);
    p->parent_w = w;
    p->parent_h = h;
}
static void hw_parent_configure(struct wl_client *c, struct wl_resource *r, uint32_t serial) {
    HwPosition *p = wl_resource_get_user_data(r);
    p->parent_serial = serial;
}
static const struct xdg_positioner_interface hw_position_impl = {
    .destroy = hw_pos_destroy, .set_size = hw_pos_size, .set_anchor_rect = hw_pos_rect,
    .set_anchor = hw_pos_anchor, .set_gravity = hw_pos_gravity,
    .set_constraint_adjustment = hw_pos_constraint, .set_offset = hw_pos_offset,
    .set_reactive = hw_reactive, .set_parent_size = hw_parent_size, .set_parent_configure = hw_parent_configure
};

static int32_t hw_position_axis(HwPosition *p, bool vertical, int64_t start, int64_t end) {
    static const int8_t horizontal[] = {0,0,0,-1,1,-1,-1,1,1};
    static const int8_t upright[] = {0,-1,1,0,0,-1,1,-1,1};
    const int8_t *direction = vertical ? upright : horizontal;
    int64_t length = vertical ? p->height : p->width;
    int64_t extent = vertical ? p->h : p->w;
    int64_t base = vertical ? p->y : p->x;
    base += vertical ? p->dy : p->dx;
    int64_t delta = (extent * direction[p->anchor] + length * direction[p->gravity]) / 2;
    int64_t center = base + (extent - length) / 2;
    int64_t pos = center + delta;
    if (end > start) {
        if ((pos < start || pos + length > end) && (p->adjustment & (vertical ? 8 : 4))) {
            int64_t flipped = center - delta;
            if (flipped >= start && flipped + length <= end) pos = flipped;
        }
        if (p->adjustment & (vertical ? 2 : 1)) {
            if (pos + length > end) pos = end - length;
            if (pos < start) pos = start;
        }
    }
    return pos < INT32_MIN ? INT32_MIN : pos > INT32_MAX ? INT32_MAX : (int32_t)pos;
}
