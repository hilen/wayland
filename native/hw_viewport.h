#pragma once

static void hw_viewport_gone(struct wl_resource *r) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s) return;
    s->viewport = NULL;
    s->src_x = s->src_y = s->src_w = s->src_h = 0;
    s->dst_w = s->dst_h = 0;
    s->viewport_changed = true;
}

static HwSurface *hw_viewport_surface(struct wl_resource *r) {
    HwSurface *s = wl_resource_get_user_data(r);
    if (!s) wl_resource_post_error(r, WP_VIEWPORT_ERROR_NO_SURFACE, "surface destroyed");
    return s;
}

static void hw_viewport_source(struct wl_client *c, struct wl_resource *r,
        wl_fixed_t x, wl_fixed_t y, wl_fixed_t w, wl_fixed_t h) {
    HwSurface *s = hw_viewport_surface(r);
    if (!s) return;
    if (x == -256 && y == -256 && w == -256 && h == -256) {
        x = y = w = h = 0;
    } else if (x < 0 || y < 0 || w <= 0 || h <= 0) {
        wl_resource_post_error(r, WP_VIEWPORT_ERROR_BAD_VALUE, "invalid viewport source");
        return;
    }
    s->src_x = x;
    s->src_y = y;
    s->src_w = w;
    s->src_h = h;
    s->viewport_changed = true;
}

static void hw_viewport_destination(struct wl_client *c, struct wl_resource *r, int32_t w, int32_t h) {
    HwSurface *s = hw_viewport_surface(r);
    if (!s) return;
    if (w == -1 && h == -1) {
        w = h = 0;
    } else if (w <= 0 || h <= 0) {
        wl_resource_post_error(r, WP_VIEWPORT_ERROR_BAD_VALUE, "invalid viewport destination");
        return;
    }
    s->dst_w = w;
    s->dst_h = h;
    s->viewport_changed = true;
}

static bool hw_viewport_commit(HwSurface *s) {
    if (s->src_w) {
        if (!s->dst_w && (s->src_w % 256 || s->src_h % 256)) {
            wl_resource_post_error(s->viewport, WP_VIEWPORT_ERROR_BAD_SIZE, "fractional size needs a destination");
            return false;
        }
        int64_t w = s->transform % 2 ? s->buffer_h : s->buffer_w;
        int64_t h = s->transform % 2 ? s->buffer_w : s->buffer_h;
        if (w && ((int64_t)s->src_x + s->src_w > w * 256 / s->scale ||
                  (int64_t)s->src_y + s->src_h > h * 256 / s->scale)) {
            wl_resource_post_error(s->viewport, WP_VIEWPORT_ERROR_OUT_OF_BUFFER, "viewport outside buffer");
            return false;
        }
    }
    if (s->viewport_changed) {
        s->host->notify("viewport", s->client, s->id, s->src_x, s->src_y, s->src_w, s->src_h, "", NULL, s->host->context);
        s->host->notify("destination", s->client, s->id, 0, 0, s->dst_w, s->dst_h, "", NULL, s->host->context);
        s->viewport_changed = false;
    }
    return true;
}

static const struct wp_viewport_interface hw_viewport_impl = {
    .destroy = hw_destroy, .set_source = hw_viewport_source, .set_destination = hw_viewport_destination
};

static void hw_get_viewport(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *surface) {
    HwSurface *s = wl_resource_get_user_data(surface);
    if (s->viewport) {
        wl_resource_post_error(r, WP_VIEWPORTER_ERROR_VIEWPORT_EXISTS, "surface already has a viewport");
        return;
    }
    s->viewport = hw_object(c, &wp_viewport_interface, id, &hw_viewport_impl, s, hw_viewport_gone);
}

static const struct wp_viewporter_interface hw_viewporter_impl = {
    .destroy = hw_destroy, .get_viewport = hw_get_viewport
};

static void hw_viewporter_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_object(c, &wp_viewporter_interface, id, &hw_viewporter_impl, data, NULL);
}

static bool hw_enable_viewporter(struct wl_display *d) {
    return wl_global_create(d, &wp_viewporter_interface, 1, hw_host(d), hw_viewporter_bind) != NULL;
}
