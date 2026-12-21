#pragma once

static void hw_sub_gone(struct wl_resource *r) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->sub = NULL;
    s->sub_parent = s->sibling = 0;
    s->cached = s->positioned = false;
    hw_metadata(s, "unparent", "", 0, 0);
}

static void hw_sub_position(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->sub_x = x;
    s->sub_y = y;
    s->positioned = true;
}

static void hw_order(struct wl_resource *r, struct wl_resource *other, bool above) {
    HwSurface *s = wl_resource_get_user_data(r);
    HwSurface *peer = wl_resource_get_user_data(other);
    if (!s || !s->sub_parent) return;
    if (peer == s || (peer->id != s->sub_parent && peer->sub_parent != s->sub_parent)) {
        wl_resource_post_error(r, WL_SUBSURFACE_ERROR_BAD_SURFACE, "expected parent or sibling");
        return;
    }
    s->sibling = peer->id;
    s->above = above;
}

static void hw_above(struct wl_client *c, struct wl_resource *r, struct wl_resource *other) {
    hw_order(r, other, true);
}
static void hw_below(struct wl_client *c, struct wl_resource *r, struct wl_resource *other) {
    hw_order(r, other, false);
}
static void hw_sub_sync(struct wl_client *c, struct wl_resource *r) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (s) s->sync = true;
}
static void hw_sub_desync(struct wl_client *c, struct wl_resource *r) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->sync = false;
    if (!hw_synchronized(s) && s->cached) hw_present_tree(s, false);
}

static const struct wl_subsurface_interface hw_sub_impl = {
    .destroy = hw_destroy, .set_position = hw_sub_position,
    .place_above = hw_above, .place_below = hw_below,
    .set_sync = hw_sub_sync, .set_desync = hw_sub_desync
};

static void hw_get_sub(struct wl_client *c, struct wl_resource *r, uint32_t id,
                       struct wl_resource *surface, struct wl_resource *parent) {
    HwSurface *s = wl_resource_get_user_data(surface);
    HwSurface *p = wl_resource_get_user_data(parent);
    if (s->xdg || s->layer || s->cursor || s->sub) {
        wl_resource_post_error(r, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "surface already has a role");
        return;
    }
    for (HwSurface *ancestor = p; ancestor; ancestor = hw_find(s->host->display, ancestor->sub_parent)) {
        if (ancestor == s) {
            wl_resource_post_error(r, WL_SUBCOMPOSITOR_ERROR_BAD_SURFACE, "cyclic child surface");
            return;
        }
    }
    s->sub = hw_object(c, &wl_subsurface_interface, id, &hw_sub_impl, s, hw_sub_gone);
    if (!s->sub) return;
    s->sub_parent = s->sibling = p->id;
    s->sync = s->above = s->positioned = true;
    s->sub_x = s->sub_y = 0;
}

static const struct wl_subcompositor_interface hw_subcompositor_impl = {
    .destroy = hw_destroy, .get_subsurface = hw_get_sub
};
static void hw_sub_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_object(c, &wl_subcompositor_interface, id, &hw_subcompositor_impl, data, NULL);
}
static bool hw_subcompositor(struct wl_display *d) {
    return wl_global_create(d, &wl_subcompositor_interface, 1, NULL, hw_sub_bind) != NULL;
}
