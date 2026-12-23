#pragma once

typedef struct HwSource {
    HwHost *host;
    struct wl_array mimes;
    bool used, actions_set, control;
    uint32_t actions;
} HwSource;

typedef struct HwOffer {
    struct wl_resource *source;
    struct wl_listener gone;
    HwHost *host;
    bool drag, accepted, dropped, finished, revoked, control, local;
    uint32_t action;
    struct wl_list link;
} HwOffer;

typedef struct HwTransfer {
    HwWrite out;
    struct wl_event_source *event;
} HwTransfer;

static void hw_transfer_close(HwTransfer *t) {
    wl_event_source_remove(t->event);
    wl_list_remove(&t->out.link);
    close(t->out.fd);
    free(t);
}

static int hw_transfer_ready(int fd, uint32_t mask, void *data) {
    HwTransfer *t = data;
    if ((mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) || !hw_drain(&t->out))
        hw_transfer_close(t);
    return 0;
}

static void hw_local_send(HwHost *h, int fd) {
    if (wl_list_length(&h->transfers) >= 8 ||
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) < 0) {
        close(fd);
        return;
    }
    HwWrite out = { .fd = fd, .bytes = h->local_bytes, .size = h->local_size };
    if (hw_drain(&out)) {
        HwTransfer *t = calloc(1, sizeof *t);
        if (t) {
            t->out = out;
            t->event = wl_event_loop_add_fd(wl_display_get_event_loop(h->display), fd,
                WL_EVENT_WRITABLE, hw_transfer_ready, t);
            if (t->event) {
                wl_list_insert(&h->transfers, &t->out.link);
                return;
            }
            free(t);
        }
    }
    close(fd);
}

static void hw_clear_local(HwHost *h) {
    if (!h->local_mime) return;
    HwTransfer *t, *next;
    wl_list_for_each_safe(t, next, &h->transfers, out.link) hw_transfer_close(t);
    HwOffer *offer;
    wl_list_for_each(offer, &h->offers, link)
        if (offer->local) offer->revoked = true;
    free(h->local_bytes);
    free(h->local_mime);
    h->local_bytes = NULL;
    h->local_mime = NULL;
}

static void hw_source_lost(struct wl_listener *listener, void *data) {
    HwOffer *offer = wl_container_of(listener, offer, gone);
    wl_list_remove(&listener->link);
    offer->source = NULL;
}

// X11 apps offer their text only under the X11 name.
static const char *hw_source_type(HwSource *src, const char *mime) {
    char **own;
    const char *alias = NULL;
    if (!mime) return NULL;
    wl_array_for_each(own, &src->mimes) {
        if (!strcmp(*own, mime)) return *own;
        if (!strcmp(*own, "UTF8_STRING") && !strcmp(mime, "text/plain;charset=utf-8")) alias = *own;
    }
    return alias;
}

static void hw_offer_free(struct wl_resource *r) {
    HwOffer *offer = wl_resource_get_user_data(r);
    if (offer->source) wl_list_remove(&offer->gone.link);
    wl_list_remove(&offer->link);
    free(offer);
}

// Clipboard libraries open a second connection from the focused process.
static bool hw_control_focused(HwHost *h, struct wl_resource *r) {
    HwSurface *focus = hw_find(h->display, h->focus);
    if (!focus) return false;
    pid_t owner, requester;
    wl_client_get_credentials(wl_resource_get_client(focus->resource), &owner, NULL, NULL);
    wl_client_get_credentials(wl_resource_get_client(r), &requester, NULL, NULL);
    return owner > 0 && owner == requester;
}

static bool hw_offer_valid(struct wl_resource *r, HwOffer *offer, const char *mime) {
    if ((!offer->source && !offer->local) || offer->revoked || offer->finished) return false;
    HwHost *h = offer->host;
    if (!offer->drag) {
        if (h->selection != offer->source) return false;
        if (offer->control ? !hw_control_focused(h, r) : !hw_recipient(r, hw_find(h->display, h->focus))) return false;
    }
    if (offer->local) return mime && h->local_mime && !strcmp(mime, h->local_mime);
    return hw_source_type(wl_resource_get_user_data(offer->source), mime) != NULL;
}

static void hw_accept(struct wl_client *c, struct wl_resource *r, uint32_t serial, const char *mime) {
    HwOffer *offer = wl_resource_get_user_data(r);
    offer->accepted = hw_offer_valid(r, offer, mime);
    if (offer->source && !offer->revoked) {
        HwSource *src = wl_resource_get_user_data(offer->source);
        if (!src->control) wl_data_source_send_target(offer->source, offer->accepted ? mime : NULL);
    }
}

static void hw_receive(struct wl_client *c, struct wl_resource *r, const char *mime, int fd) {
    HwOffer *offer = wl_resource_get_user_data(r);
    if (hw_offer_valid(r, offer, mime)) {
        if (offer->local) return hw_local_send(offer->host, fd);
        HwSource *src = wl_resource_get_user_data(offer->source);
        const char *type = hw_source_type(src, mime);
        if (src->control) ext_data_control_source_v1_send_send(offer->source, type, fd);
        else wl_data_source_send_send(offer->source, type, fd);
    }
    close(fd);
}

static void hw_offer_actions(struct wl_client *c, struct wl_resource *r, uint32_t actions, uint32_t preferred) {
    HwOffer *offer = wl_resource_get_user_data(r);
    if (!offer->source || offer->revoked || !offer->drag) return;
    if (actions > 7 || (preferred && ((preferred & (preferred - 1)) || !(actions & preferred)))) {
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_ACTION, "invalid drag actions");
        return;
    }
    HwSource *src = wl_resource_get_user_data(offer->source);
    uint32_t common = actions & src->actions;
    offer->action = common & preferred ? preferred : common & (0u - common);
    wl_data_offer_send_action(r, offer->action);
    if (wl_resource_get_version(offer->source) >= 3) wl_data_source_send_action(offer->source, offer->action);
}

static void hw_finish_offer(struct wl_client *c, struct wl_resource *r) {
    HwOffer *offer = wl_resource_get_user_data(r);
    if (!offer->drag || offer->finished || !offer->dropped || !offer->accepted || !offer->action) {
        wl_resource_post_error(r, WL_DATA_OFFER_ERROR_INVALID_FINISH, "inactive drop");
        return;
    }
    offer->finished = true;
    if (offer->source && wl_resource_get_version(offer->source) >= 3)
        wl_data_source_send_dnd_finished(offer->source);
}

static const struct wl_data_offer_interface hw_offer_impl = {
    .accept = hw_accept, .receive = hw_receive, .destroy = hw_destroy,
    .set_actions = hw_offer_actions, .finish = hw_finish_offer
};

static const struct ext_data_control_offer_v1_interface hw_control_offer_impl = {
    .receive = hw_receive, .destroy = hw_destroy
};

static void hw_send_type(struct wl_resource *offer, bool control, const char *mime) {
    if (control) ext_data_control_offer_v1_send_offer(offer, mime);
    else wl_data_offer_send_offer(offer, mime);
}

static void hw_send_types(struct wl_resource *offer, bool control, HwSource *src) {
    static const char text[] = "text/plain;charset=utf-8";
    if (!src) return;
    const char *type = hw_source_type(src, text);
    if (type && strcmp(type, text)) hw_send_type(offer, control, text);
    char **own;
    wl_array_for_each(own, &src->mimes) hw_send_type(offer, control, *own);
}

static struct wl_resource *hw_offer(struct wl_resource *device, struct wl_resource *source, bool drag, bool control) {
    HwHost *host = wl_resource_get_user_data(device);
    if (!source && (drag || !host->local_mime || (control && !hw_control_focused(host, device)))) return NULL;
    HwSource *src = source ? wl_resource_get_user_data(source) : NULL;
    if (src && !src->mimes.size) return NULL;
    HwOffer *offer = calloc(1, sizeof *offer);
    if (!offer) {
        wl_resource_post_no_memory(device);
        return NULL;
    }
    struct wl_client *client = wl_resource_get_client(device);
    struct wl_resource *r = control
        ? hw_object(client, &ext_data_control_offer_v1_interface, 0, &hw_control_offer_impl, offer, hw_offer_free)
        : hw_versioned(wl_resource_get_version(device), client, &wl_data_offer_interface, 0, &hw_offer_impl, offer, hw_offer_free);
    if (!r) {
        free(offer);
        return NULL;
    }
    wl_list_insert(&host->offers, &offer->link);
    offer->source = source;
    if (drag && wl_resource_get_version(device) < 3) offer->action = src->actions & WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
    offer->host = host;
    offer->drag = drag;
    offer->control = control;
    offer->gone.notify = hw_source_lost;
    offer->local = !source;
    if (source) wl_resource_add_destroy_listener(source, &offer->gone);
    if (control) {
        ext_data_control_device_v1_send_data_offer(device, r);
        if (src) hw_send_types(r, control, src);
        else hw_send_type(r, control, host->local_mime);
        return r;
    }
    wl_data_device_send_data_offer(device, r);
    if (src) hw_send_types(r, control, src);
    else hw_send_type(r, control, host->local_mime);
    if (drag && wl_resource_get_version(device) >= 3) wl_data_offer_send_source_actions(r, src->actions);
    return r;
}

static void hw_select_for(HwHost *h, struct wl_resource *device) {
    if (hw_recipient(device, hw_find(h->display, h->focus)))
        wl_data_device_send_selection(device, hw_offer(device, h->selection, false, false));
}

static void hw_control_selection(HwHost *h, struct wl_resource *device) {
    struct wl_resource *source = hw_control_focused(h, device) ? h->selection : NULL;
    ext_data_control_device_v1_send_selection(device, hw_offer(device, source, false, true));
}

static void hw_selection_changed(HwHost *h) {
    struct wl_resource *r;
    wl_resource_for_each(r, &h->devices) hw_select_for(h, r);
    wl_resource_for_each(r, &h->controls) hw_control_selection(h, r);
}

static void hw_source_free(struct wl_resource *r) {
    HwSource *src = wl_resource_get_user_data(r);
    HwHost *h = src->host;
    if (h->selection == r) {
        h->selection = NULL;
        hw_selection_changed(h);
    }
    if (h->drag == r) {
        struct wl_resource *device;
        HwSurface *target = hw_find(h->display, h->drag_target);
        wl_resource_for_each(device, &h->devices) {
            if (hw_recipient(device, target)) wl_data_device_send_leave(device);
        }
        h->drag = NULL;
        h->drag_target = 0;
    }
    char **own;
    wl_array_for_each(own, &src->mimes) free(*own);
    wl_array_release(&src->mimes);
    free(src);
}

static void hw_advertise(struct wl_client *c, struct wl_resource *r, const char *mime) {
    HwSource *src = wl_resource_get_user_data(r);
    if (src->used) return;
    char **own;
    wl_array_for_each(own, &src->mimes)
        if (!strcmp(*own, mime)) return;
    char *copy = strdup(mime);
    char **slot = copy ? wl_array_add(&src->mimes, sizeof *slot) : NULL;
    if (slot) *slot = copy;
    else {
        free(copy);
        wl_client_post_no_memory(c);
    }
}

static void hw_source_actions(struct wl_client *c, struct wl_resource *r, uint32_t actions) {
    HwSource *src = wl_resource_get_user_data(r);
    if (src->used || src->actions_set || actions > 7) {
        wl_resource_post_error(r, WL_DATA_SOURCE_ERROR_INVALID_ACTION_MASK, "invalid drag actions");
        return;
    }
    src->actions_set = true;
    src->actions = actions;
}
static const struct wl_data_source_interface hw_source_impl = {
    .offer = hw_advertise, .destroy = hw_destroy, .set_actions = hw_source_actions
};

static void hw_make_source(struct wl_client *c, struct wl_resource *manager, uint32_t id) {
    HwSource *src = calloc(1, sizeof *src);
    if (!src) {
        wl_client_post_no_memory(c);
        return;
    }
    src->host = wl_resource_get_user_data(manager);
    src->actions = WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY;
    if (!hw_versioned(wl_resource_get_version(manager), c, &wl_data_source_interface, id, &hw_source_impl, src, hw_source_free)) free(src);
}

static void hw_install_selection(HwHost *h, struct wl_resource *source, char *mime, uint8_t *bytes, size_t size) {
    if (source) {
        HwSource *src = wl_resource_get_user_data(source);
        if (src->used || !src->mimes.size) return;
        src->used = true;
    }
    if (h->selection) {
        HwSource *previous = wl_resource_get_user_data(h->selection);
        if (previous->control) ext_data_control_source_v1_send_cancelled(h->selection);
        else wl_data_source_send_cancelled(h->selection);
    }
    hw_clear_local(h);
    h->local_mime = mime;
    h->local_bytes = bytes;
    h->local_size = size;
    h->selection = source;
    hw_selection_changed(h);
}

static void hw_replace_selection(HwHost *h, struct wl_resource *source) {
    hw_install_selection(h, source, NULL, NULL, 0);
}

static bool hw_set_clipboard(struct wl_display *display, const char *mime, const uint8_t *data, size_t size) {
    if (!*mime || !size) return false;
    char *type = strdup(mime);
    uint8_t *bytes = malloc(size);
    if (!type || !bytes) {
        free(type);
        free(bytes);
        return false;
    }
    memcpy(bytes, data, size);
    hw_install_selection(hw_host(display), NULL, type, bytes, size);
    return true;
}

static void hw_set_selection(struct wl_client *c, struct wl_resource *device, struct wl_resource *source, uint32_t serial) {
    HwHost *h = wl_resource_get_user_data(device);
    if (!hw_recipient(device, hw_find(h->display, h->focus)) ||
        (int32_t)(serial - h->enter) < 0 || (int32_t)(serial - wl_display_get_serial(h->display)) > 0) return;
    hw_replace_selection(h, source);
}

static void hw_start_drag(struct wl_client *c, struct wl_resource *device, struct wl_resource *source,
                          struct wl_resource *origin, struct wl_resource *icon, uint32_t serial) {
    HwHost *h = wl_resource_get_user_data(device);
    HwSurface *s = hw_find(h->display, h->pointer_focus);
    if (!source) return;
    HwSource *src = wl_resource_get_user_data(source);
    if (!s || s->resource != origin || !h->button_serial || serial != h->button_serial ||
        h->drag || src->used || !src->mimes.size) {
        wl_data_source_send_cancelled(source);
        return;
    }
    src->used = true;
    h->drag = source;
    h->drag_target = 0;
    hw_metadata(s, "request", "drag", 0, 0);
}

static const struct wl_data_device_interface hw_data_impl = {
    .start_drag = hw_start_drag, .set_selection = hw_set_selection, .release = hw_destroy
};

static void hw_data_device(struct wl_client *c, struct wl_resource *manager, uint32_t id, struct wl_resource *seat) {
    HwHost *h = wl_resource_get_user_data(manager);
    struct wl_resource *r = hw_versioned(wl_resource_get_version(manager), c, &wl_data_device_interface, id, &hw_data_impl, h, hw_device_gone);
    if (!r) return;
    wl_list_insert(&h->devices, wl_resource_get_link(r));
    hw_select_for(h, r);
}

static const struct wl_data_device_manager_interface hw_manager_impl = {
    .create_data_source = hw_make_source, .get_data_device = hw_data_device, .release = hw_destroy
};
static void hw_manager_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_versioned(version, c, &wl_data_device_manager_interface, id, &hw_manager_impl, data, NULL);
}
static bool hw_manager(struct wl_display *d) {
    return wl_global_create(d, &wl_data_device_manager_interface, 4, hw_host(d), hw_manager_bind) != NULL;
}

static const struct ext_data_control_source_v1_interface hw_control_source_impl = {
    .offer = hw_advertise, .destroy = hw_destroy
};

static void hw_control_source(struct wl_client *c, struct wl_resource *manager, uint32_t id) {
    HwSource *src = calloc(1, sizeof *src);
    if (!src) {
        wl_client_post_no_memory(c);
        return;
    }
    src->host = wl_resource_get_user_data(manager);
    src->control = true;
    if (!hw_object(c, &ext_data_control_source_v1_interface, id, &hw_control_source_impl, src, hw_source_free)) free(src);
}

static void hw_control_set(struct wl_client *c, struct wl_resource *device, struct wl_resource *source) {
    HwHost *h = wl_resource_get_user_data(device);
    if (source) {
        HwSource *src = wl_resource_get_user_data(source);
        if (src->used) {
            wl_resource_post_error(device, EXT_DATA_CONTROL_DEVICE_V1_ERROR_USED_SOURCE, "source already used");
            return;
        }
        if (!src->mimes.size || !hw_control_focused(h, device)) {
            src->used = true;
            ext_data_control_source_v1_send_cancelled(source);
            return;
        }
    } else if (!hw_control_focused(h, device)) return;
    hw_replace_selection(h, source);
}

static void hw_no_primary(struct wl_client *c, struct wl_resource *device, struct wl_resource *source) {
    if (source) ext_data_control_source_v1_send_cancelled(source);
}

static const struct ext_data_control_device_v1_interface hw_control_device_impl = {
    .set_selection = hw_control_set, .set_primary_selection = hw_no_primary, .destroy = hw_destroy
};

static void hw_control_device(struct wl_client *c, struct wl_resource *manager, uint32_t id, struct wl_resource *seat) {
    HwHost *h = wl_resource_get_user_data(manager);
    struct wl_resource *r = hw_object(c, &ext_data_control_device_v1_interface, id, &hw_control_device_impl, h, hw_device_gone);
    if (!r) return;
    wl_list_insert(&h->controls, wl_resource_get_link(r));
    hw_control_selection(h, r);
}

static const struct ext_data_control_manager_v1_interface hw_control_manager_impl = {
    .create_data_source = hw_control_source, .get_data_device = hw_control_device, .destroy = hw_destroy
};

static void hw_control_bind(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_object(c, &ext_data_control_manager_v1_interface, id, &hw_control_manager_impl, data, NULL);
}

static bool hw_enable_data_control(struct wl_display *d) {
    return wl_global_create(d, &ext_data_control_manager_v1_interface, 1, hw_host(d), hw_control_bind) != NULL;
}

static bool hw_drag_to(struct wl_display *d, uint64_t id, uint32_t time, int32_t x, int32_t y) {
    HwHost *h = hw_host(d);
    HwSurface *to = hw_find(d, id), *old = hw_find(d, h->drag_target);
    if (!h->drag || !to) return false;
    struct wl_resource *device;
    if (old != to) {
        HwOffer *offer;
        wl_list_for_each(offer, &h->offers, link)
            if (offer->source == h->drag && offer->drag) offer->revoked = true;
    }
    bool sent = false;
    wl_resource_for_each(device, &h->devices) {
        if (old != to && hw_recipient(device, old)) wl_data_device_send_leave(device);
        if (!hw_recipient(device, to)) continue;
        sent = true;
        if (old == to) wl_data_device_send_motion(device, time, x, y);
        else wl_data_device_send_enter(device, wl_display_next_serial(d), to->resource, x, y,
                                       hw_offer(device, h->drag, true, false));
    }
    h->drag_target = sent ? id : 0;
    return sent;
}

static bool hw_end_drag(struct wl_display *d, bool drop) {
    HwHost *h = hw_host(d);
    if (!h->drag) return false;
    HwSurface *target = hw_find(d, h->drag_target);
    HwOffer *offer;
    bool accepted = false;
    wl_list_for_each(offer, &h->offers, link) {
        if (offer->source != h->drag || !offer->drag || offer->revoked) continue;
        offer->dropped = drop && target && offer->accepted && offer->action;
        offer->revoked = !offer->dropped;
        accepted |= offer->dropped;
    }
    if (accepted && wl_resource_get_version(h->drag) >= 3) wl_data_source_send_dnd_drop_performed(h->drag);
    struct wl_resource *device;
    wl_resource_for_each(device, &h->devices) {
        if (!hw_recipient(device, target)) continue;
        if (accepted) wl_data_device_send_drop(device);
        wl_data_device_send_leave(device);
    }
    if (!accepted) wl_data_source_send_cancelled(h->drag);
    h->drag_target = 0;
    h->drag = NULL;
    return !drop || accepted;
}
