#pragma once

static void hw_destroy(struct wl_client *client, struct wl_resource *resource) {
    wl_resource_destroy(resource);
}

static struct wl_resource *hw_versioned(int version, struct wl_client *client, const struct wl_interface *type,
                                    uint32_t id, const void *methods, void *data, wl_resource_destroy_func_t drop) {
    struct wl_resource *r = wl_resource_create(client, type, version, id);
    if (!r) wl_client_post_no_memory(client);
    else wl_resource_set_implementation(r, methods, data, drop);
    return r;
}

static struct wl_resource *hw_object(struct wl_client *client, const struct wl_interface *type,
                                    uint32_t id, const void *methods, void *data, wl_resource_destroy_func_t drop) {
    return hw_versioned(1, client, type, id, methods, data, drop);
}

static void hw_role_gone(struct wl_resource *r) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s) return;
    if (s->popup == r) s->popup = NULL;
    s->serials.size = 0;
    if (s->top == r) s->top = NULL;
    if (s->layer == r) s->layer = NULL;
    if (s->xdg == r) s->xdg = NULL;
    s->configured = s->mapped = false;
    s->configure = s->acknowledged = s->committed_configure = 0;
    s->resizing = false;
}

static bool hw_configure_surface(HwSurface *s, int32_t w, int32_t h) {
    if (!s || (!s->layer && !((s->top || s->popup) && s->xdg)) || w < 0 || h < 0) return false;
    uint32_t *serial = wl_array_add(&s->serials, sizeof *serial);
    if (!serial) {
        wl_resource_post_no_memory(s->resource);
        return false;
    }
    *serial = s->configure = wl_display_next_serial(s->host->display);
    if (s->layer) {
        zwlr_layer_surface_v1_send_configure(s->layer, s->configure, w, h);
    } else if (s->popup) {
        xdg_popup_send_configure(s->popup, s->popup_x, s->popup_y, w, h);
        xdg_surface_send_configure(s->xdg, s->configure);
    } else {
        int version = wl_resource_get_version(s->top);
        if (version >= 4) xdg_toplevel_send_configure_bounds(s->top, s->host->width, s->host->height);
        uint32_t values[9];
        size_t count = 0;
        if (s->maximized) values[count++] = XDG_TOPLEVEL_STATE_MAXIMIZED;
        if (s->fullscreen) values[count++] = XDG_TOPLEVEL_STATE_FULLSCREEN;
        if (s->resizing) values[count++] = XDG_TOPLEVEL_STATE_RESIZING;
        if (s->activated) values[count++] = XDG_TOPLEVEL_STATE_ACTIVATED;
        if (version >= 6 && s->suspended) values[count++] = XDG_TOPLEVEL_STATE_SUSPENDED;
        if (version >= 7) {
            for (unsigned edge = 0; edge < 4; edge++)
                if (s->constrained & (1u << edge)) values[count++] = XDG_TOPLEVEL_STATE_CONSTRAINED_LEFT + edge;
        }
        struct wl_array states = {.size = count * sizeof *values, .data = values};
        xdg_toplevel_send_configure(s->top, w, h, &states);
        xdg_surface_send_configure(s->xdg, s->configure);
    }
    return true;
}

static bool hw_configure(struct wl_display *d, uint64_t id, int32_t w, int32_t h) {
    return hw_configure_surface(hw_find(d, id), w, h);
}

static bool hw_close(struct wl_display *d, uint64_t id) {
    HwSurface *s = hw_find(d, id);
    if (!s) return false;
    if (s->top) xdg_toplevel_send_close(s->top);
    else if (s->popup) xdg_popup_send_popup_done(s->popup);
    else if (s->layer) zwlr_layer_surface_v1_send_closed(s->layer);
    else return false;
    return true;
}

static void hw_metadata(HwSurface *s, const char *key, const char *value, int32_t x, int32_t y) {
    if (s) s->host->notify(key, s->client, s->id, x, y, 0, 0, value, NULL, s->host->context);
}

static bool hw_shell_commit(HwSurface *s) {
    if (s->xdg && !s->top && !s->popup) {
        wl_resource_post_error(s->xdg, XDG_SURFACE_ERROR_NOT_CONSTRUCTED, "missing window role");
        return false;
    }
    if (s->layer || s->top || s->popup) {
        if (s->buffer && !s->configured) {
            wl_resource_post_error(s->resource, WL_DISPLAY_ERROR_INVALID_OBJECT, "buffer before configure");
            return false;
        }
        if (s->layer) {
            if ((!s->desired_w && (s->anchors & 12) != 12) || (!s->desired_h && (s->anchors & 3) != 3)) {
                wl_resource_post_error(s->layer, ZWLR_LAYER_SURFACE_V1_ERROR_INVALID_SIZE, "missing opposite anchors");
                return false;
            }
            uint32_t edge = s->exclusive_edge;
            if (edge && (!(s->anchors & edge) || (edge & (edge - 1)))) {
                wl_resource_post_error(s->layer, ZWLR_LAYER_SURFACE_V1_ERROR_INVALID_EXCLUSIVE_EDGE, "invalid exclusive edge");
                return false;
            }
            s->host->notify("layer", s->client, s->id, s->anchors, s->exclusive, s->layer_id, edge, "", NULL, s->host->context);
            hw_metadata(s, "layer_size", "", s->desired_w, s->desired_h);
        }
        if (!s->configure) {
            int32_t w = s->layer || s->popup ? (s->desired_w ? s->desired_w : s->output_w) : 0;
            int32_t h = s->layer || s->popup ? (s->desired_h ? s->desired_h : s->output_h) : 0;
            hw_configure_surface(s, w, h);
        }
        if (s->attached && !s->buffer && s->mapped) {
            s->serials.size = 0;
            s->configure = s->acknowledged = s->committed_configure = 0;
            s->resizing = false;
            s->configured = false;
        }
    }
    if (s->attached) s->mapped = s->buffer != NULL;
    return true;
}

static void hw_ack(struct wl_client *c, struct wl_resource *r, uint32_t serial) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s) return;
    uint32_t *pending = s->serials.data;
    size_t i = 0, count = s->serials.size / sizeof *pending;
    while (i < count && pending[i] != serial) i++;
    if (i == count) {
        wl_resource_post_error(r, s->layer ? 0 : XDG_SURFACE_ERROR_INVALID_SERIAL, "invalid configure serial");
        return;
    }
    s->serials.size -= (i + 1) * sizeof *pending;
    memmove(pending, pending + i + 1, s->serials.size);
    s->acknowledged = serial;
    s->configured = true;
}

static void hw_title(struct wl_client *c, struct wl_resource *r, const char *text) {
    hw_metadata(wl_resource_get_user_data(r), "title", text, 0, 0);
}

static void hw_app(struct wl_client *c, struct wl_resource *r, const char *text) {
    hw_metadata(wl_resource_get_user_data(r), "app", text, 0, 0);
}

static void hw_size_hint(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    if (w < 0 || h < 0) wl_resource_post_error(r, XDG_TOPLEVEL_ERROR_INVALID_SIZE, "negative size");
}

static void hw_parent(struct wl_client *c, struct wl_resource *r, struct wl_resource *parent) {
    HwSurface *s = wl_resource_get_user_data(r);
    HwSurface *owner = parent ? wl_resource_get_user_data(parent) : NULL;
    if (!s) return;
    for (HwSurface *p = owner; p; p = hw_find(s->host->display, p->parent)) {
        if (p == s) {
            wl_resource_post_error(r, XDG_TOPLEVEL_ERROR_INVALID_PARENT, "cyclic window parent");
            return;
        }
    }
    s->parent = owner ? owner->id : 0;
    s->host->notify("parent", s->parent, s->id, 0, 0, 0, 0, "", NULL, s->host->context);
}

static void hw_request(struct wl_resource *r, const char *request, int32_t detail) {
    hw_metadata(wl_resource_get_user_data(r), "request", request, detail, 0);
}

static void hw_move(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial) {
    hw_request(r, "move", serial);
}
static void hw_resize(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial, uint32_t edges) {
    hw_request(r, "resize", edges);
}
static void hw_menu(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial, int32_t x, int32_t y) {
    hw_metadata(wl_resource_get_user_data(r), "request", "menu", x, y);
}
static void hw_maximize(struct wl_client *c, struct wl_resource *r) { hw_request(r, "maximize", 0); }
static void hw_restore(struct wl_client *c, struct wl_resource *r) { hw_request(r, "restore", 0); }
static void hw_minimize(struct wl_client *c, struct wl_resource *r) { hw_request(r, "minimize", 0); }
static void hw_fullscreen(struct wl_client *c, struct wl_resource *r, struct wl_resource *o) { hw_request(r, "fullscreen", 0); }
static void hw_normal(struct wl_client *c, struct wl_resource *r) { hw_request(r, "normal", 0); }

static const struct xdg_toplevel_interface hw_top_impl = {
    .destroy = hw_destroy, .set_parent = hw_parent, .set_title = hw_title, .set_app_id = hw_app,
    .show_window_menu = hw_menu, .move = hw_move, .resize = hw_resize,
    .set_max_size = hw_size_hint, .set_min_size = hw_size_hint, .set_maximized = hw_maximize,
    .unset_maximized = hw_restore, .set_fullscreen = hw_fullscreen, .unset_fullscreen = hw_normal,
    .set_minimized = hw_minimize
};

static void hw_get_top(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s || s->top || s->popup) {
        wl_resource_post_error(r, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED, "invalid toplevel role");
        return;
    }
    s->top = hw_versioned(wl_resource_get_version(r), c, &xdg_toplevel_interface, id, &hw_top_impl, s, hw_role_gone);
    if (s->top && wl_resource_get_version(s->top) >= 5) {
        uint32_t features[] = {XDG_TOPLEVEL_WM_CAPABILITIES_WINDOW_MENU, XDG_TOPLEVEL_WM_CAPABILITIES_MAXIMIZE,
                               XDG_TOPLEVEL_WM_CAPABILITIES_FULLSCREEN, XDG_TOPLEVEL_WM_CAPABILITIES_MINIMIZE};
        struct wl_array capabilities = {.size = sizeof features, .data = features};
        xdg_toplevel_send_wm_capabilities(s->top, &capabilities);
    }
    hw_metadata(s, "window", "", 0, 0);
}

static void hw_popup_grab(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, uint32_t serial) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s || s->mapped) wl_resource_post_error(r, XDG_POPUP_ERROR_INVALID_GRAB, "invalid popup grab");
    else hw_request(r, "grab", serial);
}
static void hw_place_popup(HwSurface *s, HwPosition *p) {
    s->position = *p;
    int64_t left = 0, top = 0, width = s->host->width, height = s->host->height;
    HwSurface *owner = hw_find(s->host->display, s->parent);
    for (; owner && owner->popup; owner = hw_find(s->host->display, owner->parent)) {
        left -= owner->popup_x;
        top -= owner->popup_y;
    }
    if (owner && owner->room_w > 0) {
        left += owner->room_x;
        top += owner->room_y;
        width = owner->room_w;
        height = owner->room_h;
    }
    s->popup_x = hw_position_axis(p, false, left, left + width);
    s->popup_y = hw_position_axis(p, true, top, top + height);
    s->desired_w = p->width;
    s->desired_h = p->height;
    s->host->notify("popup", s->parent, s->id, s->popup_x, s->popup_y, 0, 0, "", NULL, s->host->context);
}

static bool hw_popup_room(struct wl_display *d, uint64_t id, int32_t x, int32_t y, int32_t w, int32_t h) {
    HwSurface *s = hw_find(d, id);
    if (!s || w <= 0 || h <= 0) return false;
    s->room_x = x;
    s->room_y = y;
    s->room_w = w;
    s->room_h = h;
    return true;
}

static void hw_popup_move(struct wl_client *c, struct wl_resource *r, struct wl_resource *positioner, uint32_t token) {
    HwSurface *s = wl_resource_get_user_data(r);
    HwPosition *p = wl_resource_get_user_data(positioner);
    if (!s || !s->xdg || !p->width || !p->height) {
        wl_resource_post_error(r, 0, "invalid popup position");
        return;
    }
    hw_place_popup(s, p);
    xdg_popup_send_repositioned(r, token);
    hw_configure_surface(s, s->desired_w, s->desired_h);
}
static const struct xdg_popup_interface hw_popup_impl = {
    .destroy = hw_destroy, .grab = hw_popup_grab, .reposition = hw_popup_move
};

static void hw_popup(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *parent, struct wl_resource *positioner) {
    HwSurface *s = wl_resource_get_user_data(r);
    HwPosition *p = wl_resource_get_user_data(positioner);
    HwSurface *owner = parent ? wl_resource_get_user_data(parent) : NULL;
    if (!s || s->top || s->popup || owner == s || !p->width || !p->height) {
        wl_resource_post_error(r, XDG_SURFACE_ERROR_ALREADY_CONSTRUCTED, "invalid popup");
        return;
    }
    s->parent = owner ? owner->id : 0;
    s->popup = hw_versioned(wl_resource_get_version(r), c, &xdg_popup_interface, id, &hw_popup_impl, s, hw_role_gone);
    hw_place_popup(s, p);
}

static void hw_geometry(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    if (w < 1 || h < 1) {
        wl_resource_post_error(r, XDG_SURFACE_ERROR_INVALID_SIZE, "invalid geometry");
        return;
    }
    HwSurface *s = wl_resource_get_user_data(r);
    if (s) s->host->notify("geometry", s->client, s->id, x, y, w, h, "", NULL, s->host->context);
}

static const struct xdg_surface_interface hw_xdg_impl = {
    .destroy = hw_destroy, .get_toplevel = hw_get_top, .get_popup = hw_popup,
    .set_window_geometry = hw_geometry, .ack_configure = hw_ack
};

static void hw_get_xdg(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *resource) {
    HwSurface *s = wl_resource_get_user_data(resource);
    if (s->sub || s->layer || s->xdg || s->cursor || s->mapped || s->buffer) {
        wl_resource_post_error(r, XDG_WM_BASE_ERROR_ROLE, "surface already in use");
        return;
    }
    s->xdg = hw_versioned(wl_resource_get_version(r), c, &xdg_surface_interface, id, &hw_xdg_impl, s, hw_role_gone);
}

static void hw_positioner(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    HwPosition *p = calloc(1, sizeof *p);
    if (!p) wl_client_post_no_memory(c);
    else if (!hw_versioned(wl_resource_get_version(r), c, &xdg_positioner_interface, id, &hw_position_impl, p, hw_position_free)) free(p);
}
static void hw_pong(struct wl_client *c, struct wl_resource *r, uint32_t serial) {}

static const struct xdg_wm_base_interface hw_wm_impl = {
    .destroy = hw_destroy, .create_positioner = hw_positioner, .get_xdg_surface = hw_get_xdg, .pong = hw_pong
};

static void hw_wm_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_versioned(version, c, &xdg_wm_base_interface, id, &hw_wm_impl, data, NULL);
}

static void hw_layer_size(struct wl_client *c, struct wl_resource *r, uint32_t w, uint32_t h) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (w > INT32_MAX || h > INT32_MAX) {
        wl_resource_post_error(r, ZWLR_LAYER_SURFACE_V1_ERROR_INVALID_SIZE, "invalid size");
    } else if (s) {
        s->desired_w = w;
        s->desired_h = h;
    }
}
static void hw_anchor(struct wl_client *c, struct wl_resource *r, uint32_t flags) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (flags > 15) wl_resource_post_error(r, ZWLR_LAYER_SURFACE_V1_ERROR_INVALID_ANCHOR, "invalid anchor");
    else if (s) s->anchors = flags;
}
static void hw_zone(struct wl_client *c, struct wl_resource *r, int32_t zone) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (s) s->exclusive = zone;
}
static void hw_margin(struct wl_client *c, struct wl_resource *r, int32_t t, int32_t right, int32_t b, int32_t l) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (s) s->host->notify("margin", s->client, s->id, t, right, b, l, "", NULL, s->host->context);
}
static void hw_interactivity(struct wl_client *c, struct wl_resource *r, uint32_t mode) {
    hw_metadata(wl_resource_get_user_data(r), "keyboard", "", mode, 0);
}
static void hw_layer_popup(struct wl_client *c, struct wl_resource *r, struct wl_resource *popup) {
    HwSurface *s = wl_resource_get_user_data(popup);
    HwSurface *owner = wl_resource_get_user_data(r);
    if (!s || !owner || s->parent) wl_resource_post_error(r, 0, "invalid popup parent");
    else {
        s->parent = owner->id;
        hw_place_popup(s, &s->position);
    }
}
static void hw_change_layer(struct wl_client *c, struct wl_resource *r, uint32_t layer) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (layer > 3) wl_resource_post_error(r, 0, "invalid layer");
    else if (s) s->layer_id = layer;
}
static void hw_exclusive_edge(struct wl_client *c, struct wl_resource *r, uint32_t edge) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (s) s->exclusive_edge = edge;
}
static const struct zwlr_layer_surface_v1_interface hw_layer_impl = {
    .set_size = hw_layer_size, .set_anchor = hw_anchor, .set_exclusive_zone = hw_zone, .set_margin = hw_margin,
    .set_keyboard_interactivity = hw_interactivity, .get_popup = hw_layer_popup, .ack_configure = hw_ack, .destroy = hw_destroy,
    .set_layer = hw_change_layer, .set_exclusive_edge = hw_exclusive_edge
};

static void hw_get_layer(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *resource,
                         struct wl_resource *output, uint32_t layer, const char *name) {
    HwSurface *s = wl_resource_get_user_data(resource);
    if (s->sub || s->layer || s->xdg || s->mapped || s->buffer || s->cursor || layer > 3) {
        wl_resource_post_error(r, ZWLR_LAYER_SHELL_V1_ERROR_ROLE, "invalid layer role");
        return;
    }
    HwOutput *screen = output ? wl_resource_get_user_data(output) : NULL;
    s->output_w = screen ? screen->width / screen->scale : s->host->width;
    s->output_h = screen ? screen->height / screen->scale : s->host->height;
    s->layer_id = layer;
    s->layer = hw_versioned(wl_resource_get_version(r), c, &zwlr_layer_surface_v1_interface, id, &hw_layer_impl, s, hw_role_gone);
    int32_t index = 0;
    if (screen) {
        HwOutput *candidate;
        wl_list_for_each(candidate, &s->host->outputs, link) {
            if (candidate == screen) break;
            index++;
        }
    }
    hw_metadata(s, "panel", name, layer, index);
}
static const struct zwlr_layer_shell_v1_interface hw_layers_impl = {.get_layer_surface = hw_get_layer, .destroy = hw_destroy};

static void hw_layers_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_versioned(version, c, &zwlr_layer_shell_v1_interface, id, &hw_layers_impl, data, NULL);
}

static bool hw_shells(struct wl_display *d) {
    return wl_global_create(d, &xdg_wm_base_interface, 7, NULL, hw_wm_bind) &&
           wl_global_create(d, &zwlr_layer_shell_v1_interface, 5, NULL, hw_layers_bind);
}

typedef struct HwWindow {
    struct xdg_wm_base *wm;
    struct xdg_surface *xdg;
    struct xdg_toplevel *top;
    struct xdg_popup *popup;
    int32_t x, y;
    struct zwlr_layer_shell_v1 *shell;
    struct zwlr_layer_surface_v1 *layer;
    int32_t width, height;
    bool ready, closed, maximized, fullscreen, activated, suspended, resizing;
    int32_t bound_w, bound_h;
    uint32_t constrained, capabilities, token;
} HwWindow;

static void hw_ping(void *data, struct xdg_wm_base *wm, uint32_t serial) { xdg_wm_base_pong(wm, serial); }
static void hw_xdg_configure(void *data, struct xdg_surface *surface, uint32_t serial) {
    HwWindow *w = data;
    xdg_surface_ack_configure(surface, serial);
    w->ready = true;
}
static void hw_top_configure(void *data, struct xdg_toplevel *top, int32_t width, int32_t height, struct wl_array *states) {
    HwWindow *w = data;
    w->width = width;
    w->height = height;
    w->maximized = w->fullscreen = w->activated = w->suspended = w->resizing = false;
    w->constrained = 0;
    uint32_t *value;
    wl_array_for_each(value, states) {
        if (*value == XDG_TOPLEVEL_STATE_MAXIMIZED) w->maximized = true;
        if (*value == XDG_TOPLEVEL_STATE_FULLSCREEN) w->fullscreen = true;
        if (*value == XDG_TOPLEVEL_STATE_ACTIVATED) w->activated = true;
        if (*value == XDG_TOPLEVEL_STATE_RESIZING) w->resizing = true;
        if (*value == XDG_TOPLEVEL_STATE_SUSPENDED) w->suspended = true;
        if (*value >= XDG_TOPLEVEL_STATE_CONSTRAINED_LEFT && *value <= XDG_TOPLEVEL_STATE_CONSTRAINED_BOTTOM)
            w->constrained |= 1u << (*value - XDG_TOPLEVEL_STATE_CONSTRAINED_LEFT);
    }
}
static void hw_top_close(void *data, struct xdg_toplevel *top) {
    HwWindow *w = data;
    w->closed = true;
}
static void hw_layer_configure(void *data, struct zwlr_layer_surface_v1 *surface, uint32_t serial, uint32_t width, uint32_t height) {
    HwWindow *w = data;
    zwlr_layer_surface_v1_ack_configure(surface, serial);
    w->width = width;
    w->height = height;
    w->ready = true;
}
static void hw_layer_close(void *data, struct zwlr_layer_surface_v1 *surface) {
    HwWindow *w = data;
    w->closed = true;
}
static const struct xdg_wm_base_listener hw_wm_listener = {.ping = hw_ping};
static const struct xdg_surface_listener hw_xdg_listener = {.configure = hw_xdg_configure};
static void hw_bounds(void *data, struct xdg_toplevel *top, int32_t width, int32_t height) {
    HwWindow *w = data;
    w->bound_w = width;
    w->bound_h = height;
}
static void hw_capabilities(void *data, struct xdg_toplevel *top, struct wl_array *features) {
    HwWindow *w = data;
    uint32_t *feature;
    w->capabilities = 0;
    wl_array_for_each(feature, features)
        if (*feature >= 1 && *feature <= 4) w->capabilities |= 1u << (*feature - 1);
}
static const struct xdg_toplevel_listener hw_top_listener = {
    .configure = hw_top_configure, .close = hw_top_close, .configure_bounds = hw_bounds, .wm_capabilities = hw_capabilities
};
static const struct zwlr_layer_surface_v1_listener hw_layer_listener = {.configure = hw_layer_configure, .closed = hw_layer_close};

static void hw_window_free(HwWindow *w) {
    if (w->popup) xdg_popup_destroy(w->popup);
    if (w->top) xdg_toplevel_destroy(w->top);
    if (w->xdg) xdg_surface_destroy(w->xdg);
    if (w->wm) xdg_wm_base_destroy(w->wm);
    if (w->layer) zwlr_layer_surface_v1_destroy(w->layer);
    if (w->shell) {
        if (zwlr_layer_shell_v1_get_version(w->shell) >= 3) zwlr_layer_shell_v1_destroy(w->shell);
        else wl_proxy_destroy((struct wl_proxy *)w->shell);
    }
    free(w);
}

static HwWindow *hw_window(struct wl_surface *surface, struct wl_registry *registry, uint32_t name, uint32_t version, const char *title, const char *app) {
    HwWindow *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->wm = wl_registry_bind(registry, name, &xdg_wm_base_interface, version);
    if (w->wm && !xdg_wm_base_add_listener(w->wm, &hw_wm_listener, w))
        w->xdg = xdg_wm_base_get_xdg_surface(w->wm, surface);
    if (w->xdg && !xdg_surface_add_listener(w->xdg, &hw_xdg_listener, w))
        w->top = xdg_surface_get_toplevel(w->xdg);
    if (!w->top || xdg_toplevel_add_listener(w->top, &hw_top_listener, w)) {
        hw_window_free(w);
        return NULL;
    }
    xdg_toplevel_set_title(w->top, title);
    xdg_toplevel_set_app_id(w->top, app);
    wl_surface_commit(surface);
    return w;
}

static HwWindow *hw_panel(struct wl_surface *surface, struct wl_registry *registry, uint32_t name, uint32_t version, const char *title,
                          uint32_t layer, uint32_t anchors, int32_t width, int32_t height, int32_t zone, uint32_t target, uint32_t keyboard, int32_t margin, uint32_t edge) {
    HwWindow *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, version);
    struct wl_output *output = target ? wl_registry_bind(registry, target, &wl_output_interface, 2) : NULL;
    if (w->shell && (!target || output))
        w->layer = zwlr_layer_shell_v1_get_layer_surface(w->shell, surface, output, layer, title);
    if (output) wl_output_destroy(output);
    if (!w->layer || zwlr_layer_surface_v1_add_listener(w->layer, &hw_layer_listener, w)) {
        hw_window_free(w);
        return NULL;
    }
    if (edge) zwlr_layer_surface_v1_set_exclusive_edge(w->layer, edge);
    zwlr_layer_surface_v1_set_size(w->layer, width, height);
    zwlr_layer_surface_v1_set_anchor(w->layer, anchors);
    zwlr_layer_surface_v1_set_exclusive_zone(w->layer, zone);
    zwlr_layer_surface_v1_set_margin(w->layer, margin, margin, margin, margin);
    zwlr_layer_surface_v1_set_keyboard_interactivity(w->layer, keyboard);
    wl_surface_commit(surface);
    return w;
}
static bool hw_ready(HwWindow *w) { return w->ready && !w->closed; }
static bool hw_closed(HwWindow *w) { return w->closed; }
static int32_t hw_width(HwWindow *w) { return w->width; }
static int32_t hw_height(HwWindow *w) { return w->height; }
static bool hw_set_parent(HwWindow *w, HwWindow *parent) {
    if (!w->top || !parent->top || w == parent || w->closed || parent->closed ||
        wl_proxy_get_display((struct wl_proxy *)w->top) != wl_proxy_get_display((struct wl_proxy *)parent->top)) return false;
    xdg_toplevel_set_parent(w->top, parent->top);
    return true;
}

static bool hw_set_title(HwWindow *w, const char *title) {
    if (!w->top || w->closed) return false;
    xdg_toplevel_set_title(w->top, title);
    return true;
}

static void hw_popup_configure(void *data, struct xdg_popup *popup, int32_t x, int32_t y, int32_t width, int32_t height) {
    HwWindow *w = data;
    w->x = x;
    w->y = y;
    w->width = width;
    w->height = height;
}
static void hw_popup_done(void *data, struct xdg_popup *popup) {
    HwWindow *w = data;
    w->closed = true;
}
static void hw_repositioned(void *data, struct xdg_popup *popup, uint32_t token) {
    HwWindow *w = data;
    w->token = token;
}
static const struct xdg_popup_listener hw_popup_events = {
    .configure = hw_popup_configure, .popup_done = hw_popup_done, .repositioned = hw_repositioned
};

static HwWindow *hw_popup_window(struct wl_surface *surface, struct wl_registry *registry, uint32_t name, uint32_t version,
                                 HwWindow *parent, int32_t x, int32_t y, int32_t width, int32_t height) {
    struct wl_proxy *owner = parent->xdg ? (struct wl_proxy *)parent->xdg : (struct wl_proxy *)parent->layer;
    if (!hw_ready(parent) || width <= 0 || height <= 0 ||
        wl_proxy_get_display(owner) != wl_proxy_get_display((struct wl_proxy *)surface)) return NULL;
    HwWindow *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->wm = wl_registry_bind(registry, name, &xdg_wm_base_interface, version);
    if (w->wm && !xdg_wm_base_add_listener(w->wm, &hw_wm_listener, w))
        w->xdg = xdg_wm_base_get_xdg_surface(w->wm, surface);
    struct xdg_positioner *p = w->xdg ? xdg_wm_base_create_positioner(w->wm) : NULL;
    if (p) {
        xdg_positioner_set_size(p, width, height);
        xdg_positioner_set_anchor_rect(p, x, y, 1, 1);
        xdg_positioner_set_anchor(p, XDG_POSITIONER_ANCHOR_TOP_LEFT);
        xdg_positioner_set_gravity(p, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
        if (!xdg_surface_add_listener(w->xdg, &hw_xdg_listener, w))
            w->popup = xdg_surface_get_popup(w->xdg, parent->xdg, p);
        xdg_positioner_destroy(p);
    }
    if (!w->popup || xdg_popup_add_listener(w->popup, &hw_popup_events, w)) {
        hw_window_free(w);
        return NULL;
    }
    if (parent->layer) zwlr_layer_surface_v1_get_popup(parent->layer, w->popup);
    wl_surface_commit(surface);
    return w;
}
static int32_t hw_popup_x(HwWindow *w) { return w->x; }
static int32_t hw_popup_y(HwWindow *w) { return w->y; }

static bool hw_configure_pending(struct wl_display *d, uint64_t id) {
    HwSurface *s = hw_find(d, id);
    return s && s->top && (s->serials.size || s->committed_configure != s->configure);
}

static bool hw_configure_window(struct wl_display *d, uint64_t id, int32_t w, int32_t h,
                                bool maximized, bool fullscreen, bool active, bool suspended, uint32_t constrained, bool resizing) {
    HwSurface *s = hw_find(d, id);
    if (!s || !s->top || w < 0 || h < 0) return false;
    s->maximized = maximized;
    s->fullscreen = fullscreen;
    s->activated = active;
    s->resizing = resizing;
    s->suspended = suspended;
    s->constrained = constrained;
    return hw_configure_surface(s, w, h);
}

static bool hw_maximized(HwWindow *w) { return w->maximized; }
static bool hw_full(HwWindow *w) { return w->fullscreen; }
static bool hw_active(HwWindow *w) { return w->activated; }
static bool hw_resizing(HwWindow *w) { return w->resizing; }

static bool hw_action(HwWindow *w, uint32_t action) {
    if (!w->top || w->closed) return false;
    switch (action) {
        case 0: xdg_toplevel_set_maximized(w->top); break;
        case 1: xdg_toplevel_unset_maximized(w->top); break;
        case 2: xdg_toplevel_set_minimized(w->top); break;
        case 3: xdg_toplevel_set_fullscreen(w->top, NULL); break;
        case 4: xdg_toplevel_unset_fullscreen(w->top); break;
        default: return false;
    }
    return true;
}

static bool hw_interactive(HwWindow *w, HwInput *i, struct wl_surface *surface, uint32_t edges) {
    if (!w->top || w->closed || !i->press || hw_id(surface) != i->pointer_id ||
        wl_proxy_get_display((struct wl_proxy *)surface) != wl_proxy_get_display((struct wl_proxy *)i->seat)) return false;
    if (edges == 0) xdg_toplevel_move(w->top, i->seat, i->press);
    else xdg_toplevel_resize(w->top, i->seat, i->press, edges);
    return true;
}

static uint32_t hw_role_version(HwWindow *w) {
    return w->xdg ? xdg_surface_get_version(w->xdg) : zwlr_layer_surface_v1_get_version(w->layer);
}
static bool hw_suspended(HwWindow *w) { return w->suspended; }
static uint32_t hw_constrained(HwWindow *w) { return w->constrained; }
static int32_t hw_bound_width(HwWindow *w) { return w->bound_w; }
static int32_t hw_bound_height(HwWindow *w) { return w->bound_h; }
static uint32_t hw_capability_bits(HwWindow *w) { return hw_role_version(w) < 5 ? 15 : w->capabilities; }
static uint32_t hw_reposition_token(HwWindow *w) { return w->token; }
static bool hw_reposition(HwWindow *w, int32_t x, int32_t y, int32_t width, int32_t height, uint32_t token) {
    if (!w->popup || !hw_ready(w) || hw_role_version(w) < 3 || width <= 0 || height <= 0) return false;
    struct xdg_positioner *p = xdg_wm_base_create_positioner(w->wm);
    if (!p) return false;
    xdg_positioner_set_size(p, width, height);
    xdg_positioner_set_anchor_rect(p, x, y, 1, 1);
    xdg_positioner_set_anchor(p, XDG_POSITIONER_ANCHOR_TOP_LEFT);
    xdg_positioner_set_gravity(p, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    xdg_popup_reposition(w->popup, p, token);
    xdg_positioner_destroy(p);
    return true;
}
static bool hw_set_layer(HwWindow *w, uint32_t layer) {
    if (!w->layer || w->closed || hw_role_version(w) < 2) return false;
    zwlr_layer_surface_v1_set_layer(w->layer, layer);
    return true;
}
