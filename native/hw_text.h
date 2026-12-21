#pragma once

typedef struct HwText {
    HwHost *host;
    uint64_t surface, requested;
    uint32_t serial, hint, purpose, cause;
    int32_t x, y, width, height;
    bool enabled, pending, legacy, panel;
} HwText;

static void hw_text_focus(HwHost *host, HwSurface *old, HwSurface *next) {
    struct wl_resource *r;
    wl_resource_for_each(r, &host->texts) {
        HwText *t = wl_resource_get_user_data(r);
        if (old && t->surface == old->id) {
            if (t->legacy) zwp_text_input_v1_send_leave(r);
            else zwp_text_input_v3_send_leave(r, old->resource);
            t->enabled = t->pending = false;
            t->surface = 0;
        }
        if (!hw_recipient(r, next) || t->surface) continue;
        if (t->legacy) {
            if (t->requested != next->id) continue;
            zwp_text_input_v1_send_enter(r, next->resource);
            t->enabled = true;
        } else zwp_text_input_v3_send_enter(r, next->resource);
        t->surface = next->id;
    }
}

static void hw_text_free(struct wl_resource *r) {
    wl_list_remove(wl_resource_get_link(r));
    free(wl_resource_get_user_data(r));
}

static void hw_activate(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat, struct wl_resource *surface) {
    HwText *t = wl_resource_get_user_data(r);
    HwSurface *s = wl_resource_get_user_data(surface);
    t->requested = s->id;
    if (t->host->focus == s->id && !t->surface) {
        t->surface = s->id;
        t->enabled = true;
        zwp_text_input_v1_send_enter(r, surface);
    }
}
static void hw_deactivate(struct wl_client *c, struct wl_resource *r, struct wl_resource *seat) {
    HwText *t = wl_resource_get_user_data(r);
    if (t->surface) zwp_text_input_v1_send_leave(r);
    t->requested = t->surface = 0;
    t->enabled = false;
}
static void hw_show_panel(struct wl_client *c, struct wl_resource *r) {
    HwText *t = wl_resource_get_user_data(r);
    t->panel = true;
    if (t->legacy) zwp_text_input_v1_send_input_panel_state(r, 0);
}
static void hw_hide_panel(struct wl_client *c, struct wl_resource *r) {
    HwText *t = wl_resource_get_user_data(r);
    t->panel = false;
    if (t->legacy) zwp_text_input_v1_send_input_panel_state(r, 0);
}
static void hw_reset_text(struct wl_client *c, struct wl_resource *r) {
    HwText *t = wl_resource_get_user_data(r);
    t->cause = 0;
}
static void hw_surrounding(struct wl_client *c, struct wl_resource *r, const char *text, int32_t cursor, int32_t anchor) {
    size_t size = strlen(text);
    if (size > 4000 || cursor < 0 || anchor < 0 || cursor > size || anchor > size)
        wl_resource_post_error(r, 0, "invalid surrounding text");
}
static void hw_surrounding_v1(struct wl_client *c, struct wl_resource *r, const char *text, uint32_t cursor, uint32_t anchor) {
    hw_surrounding(c, r, text, cursor, anchor);
}
static void hw_content(struct wl_client *c, struct wl_resource *r, uint32_t hint, uint32_t purpose) {
    HwText *t = wl_resource_get_user_data(r);
    t->hint = hint;
    t->purpose = purpose;
}
static void hw_caret(struct wl_client *c, struct wl_resource *r, int32_t x, int32_t y, int32_t w, int32_t h) {
    HwText *t = wl_resource_get_user_data(r);
    t->x = x;
    t->y = y;
    t->width = w;
    t->height = h;
}
static void hw_language(struct wl_client *c, struct wl_resource *r, const char *language) {
    HwText *t = wl_resource_get_user_data(r);
    if (t->enabled) zwp_text_input_v1_send_language(r, t->serial, language);
}
static void hw_commit_v1(struct wl_client *c, struct wl_resource *r, uint32_t serial) {
    HwText *t = wl_resource_get_user_data(r);
    t->serial = serial;
}
static void hw_invoke(struct wl_client *c, struct wl_resource *r, uint32_t button, uint32_t index) {
    HwText *t = wl_resource_get_user_data(r);
    hw_metadata(hw_find(t->host->display, t->surface), "request", "text_action", button, index);
}
static void hw_enable(struct wl_client *c, struct wl_resource *r) {
    HwText *t = wl_resource_get_user_data(r);
    t->pending = t->surface != 0;
}
static void hw_disable(struct wl_client *c, struct wl_resource *r) {
    HwText *t = wl_resource_get_user_data(r);
    t->pending = false;
}
static void hw_text_cause(struct wl_client *c, struct wl_resource *r, uint32_t cause) {
    HwText *t = wl_resource_get_user_data(r);
    t->cause = cause;
}
static void hw_text_commit(struct wl_client *c, struct wl_resource *r) {
    HwText *t = wl_resource_get_user_data(r);
    t->serial++;
    t->enabled = t->pending && t->surface;
}
static void hw_actions(struct wl_client *c, struct wl_resource *r, struct wl_array *a) {
    if (a->size % sizeof(uint32_t))
        wl_resource_post_error(r, ZWP_TEXT_INPUT_V3_ERROR_INVALID_ACTION, "invalid text actions");
}

static const struct zwp_text_input_v1_interface hw_text1 = {
    .activate = hw_activate, .deactivate = hw_deactivate, .show_input_panel = hw_show_panel,
    .hide_input_panel = hw_hide_panel, .reset = hw_reset_text, .set_surrounding_text = hw_surrounding_v1,
    .set_content_type = hw_content, .set_cursor_rectangle = hw_caret, .set_preferred_language = hw_language,
    .commit_state = hw_commit_v1, .invoke_action = hw_invoke
};
static const struct zwp_text_input_v3_interface hw_text3 = {
    .destroy = hw_destroy, .enable = hw_enable, .disable = hw_disable, .set_surrounding_text = hw_surrounding,
    .set_text_change_cause = hw_text_cause, .set_content_type = hw_content, .set_cursor_rectangle = hw_caret,
    .commit = hw_text_commit, .set_available_actions = hw_actions, .show_input_panel = hw_show_panel, .hide_input_panel = hw_hide_panel
};
static void hw_text_new(struct wl_client *c, struct wl_resource *r, uint32_t id, struct wl_resource *seat) {
    HwText *t = calloc(1, sizeof *t);
    if (!t) {
        wl_client_post_no_memory(c);
        return;
    }
    t->host = wl_resource_get_user_data(r);
    t->legacy = !seat;
    struct wl_resource *input = hw_versioned(wl_resource_get_version(r), c,
        seat ? &zwp_text_input_v3_interface : &zwp_text_input_v1_interface, id,
        seat ? (const void *)&hw_text3 : (const void *)&hw_text1, t, hw_text_free);
    if (!input) {
        free(t);
        return;
    }
    wl_list_insert(&t->host->texts, wl_resource_get_link(input));
    hw_text_focus(t->host, NULL, hw_find(t->host->display, t->host->focus));
}
static void hw_legacy_text_new(struct wl_client *c, struct wl_resource *r, uint32_t id) {
    hw_text_new(c, r, id, NULL);
}
static const struct zwp_text_input_manager_v1_interface hw_text_manager1 = {.create_text_input = hw_legacy_text_new};
static const struct zwp_text_input_manager_v3_interface hw_text_manager3 = {.destroy = hw_destroy, .get_text_input = hw_text_new};
static void hw_bind_text1(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_object(c, &zwp_text_input_manager_v1_interface, id, &hw_text_manager1, data, NULL);
}
static void hw_bind_text3(struct wl_client *c, void *data, uint32_t version, uint32_t id) {
    hw_versioned(version, c, &zwp_text_input_manager_v3_interface, id, &hw_text_manager3, data, NULL);
}
static bool hw_text_protocols(struct wl_display *d) {
    HwHost *h = hw_host(d);
    return wl_global_create(d, &zwp_text_input_manager_v1_interface, 1, h, hw_bind_text1) &&
           wl_global_create(d, &zwp_text_input_manager_v3_interface, 2, h, hw_bind_text3);
}
static bool hw_text_send(struct wl_display *d, const char *text, bool preedit) {
    HwHost *h = hw_host(d);
    if (!h->focus || strlen(text) > 4000) return false;
    struct wl_resource *r;
    bool sent = false;
    wl_resource_for_each(r, &h->texts) {
        HwText *t = wl_resource_get_user_data(r);
        if (!t->enabled || t->surface != h->focus) continue;
        if (t->legacy) {
            if (preedit) zwp_text_input_v1_send_preedit_string(r, t->serial, text, "");
            else zwp_text_input_v1_send_commit_string(r, t->serial, text);
        } else {
            if (preedit) zwp_text_input_v3_send_preedit_string(r, text, strlen(text), strlen(text));
            else zwp_text_input_v3_send_commit_string(r, text);
            zwp_text_input_v3_send_done(r, t->serial);
        }
        sent = true;
    }
    return sent;
}

typedef struct HwEditor {
    struct zwp_text_input_v3 *proxy;
    HwInput *input;
    uint32_t surface;
} HwEditor;

static void hw_edit_event(HwEditor *e, uint32_t kind, uint32_t serial, uint32_t code, int32_t value, const char *text) {
    HwInput *i = e->input;
    i->notify(kind, e->surface, serial, 0, 0, 0, code, value, text ? text : "", i->context);
}
static void hw_edit_enter(void *data, struct zwp_text_input_v3 *p, struct wl_surface *surface) {
    HwEditor *e = data;
    e->surface = hw_id(surface);
    hw_edit_event(e, HW_TEXT_ENTER, 0, 0, 0, "");
}
static void hw_edit_leave(void *data, struct zwp_text_input_v3 *p, struct wl_surface *surface) {
    HwEditor *e = data;
    hw_edit_event(e, HW_TEXT_LEAVE, 0, 0, 0, "");
    e->surface = 0;
}
static void hw_edit_preedit(void *data, struct zwp_text_input_v3 *p, const char *text, int32_t begin, int32_t end) {
    hw_edit_event(data, HW_PREEDIT, 0, begin, end, text);
}
static void hw_edit_insert(void *data, struct zwp_text_input_v3 *p, const char *text) {
    hw_edit_event(data, HW_INSERT, 0, 0, 0, text);
}
static void hw_edit_delete(void *data, struct zwp_text_input_v3 *p, uint32_t before, uint32_t after) {
    hw_edit_event(data, HW_DELETE, 0, before, after, "");
}
static void hw_edit_done(void *data, struct zwp_text_input_v3 *p, uint32_t serial) {
    hw_edit_event(data, HW_DONE, serial, 0, 0, "");
}
static void hw_edit_action(void *data, struct zwp_text_input_v3 *p, uint32_t action, uint32_t serial) {
    hw_edit_event(data, HW_ACTION, serial, action, 0, "");
}
static void hw_edit_language(void *data, struct zwp_text_input_v3 *p, const char *language) {
    hw_edit_event(data, HW_LANGUAGE, 0, 0, 0, language);
}
static void hw_edit_hint(void *data, struct zwp_text_input_v3 *p, uint32_t start, uint32_t end, uint32_t hint) {
    hw_edit_event(data, HW_HINT, hint, start, end, "");
}
static const struct zwp_text_input_v3_listener hw_editor_listener = {
    .enter = hw_edit_enter, .leave = hw_edit_leave, .preedit_string = hw_edit_preedit,
    .commit_string = hw_edit_insert, .delete_surrounding_text = hw_edit_delete, .done = hw_edit_done,
    .action = hw_edit_action, .language = hw_edit_language, .preedit_hint = hw_edit_hint
};
static void hw_editor_free(HwEditor *e) {
    if (e->proxy) zwp_text_input_v3_destroy(e->proxy);
    free(e);
}
static HwEditor *hw_editor(HwInput *i, struct wl_registry *registry, uint32_t name, uint32_t version) {
    if (wl_proxy_get_display((struct wl_proxy *)i->seat) != wl_proxy_get_display((struct wl_proxy *)registry)) return NULL;
    HwEditor *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    e->input = i;
    struct zwp_text_input_manager_v3 *manager = wl_registry_bind(registry, name, &zwp_text_input_manager_v3_interface, version);
    if (manager) {
        e->proxy = zwp_text_input_manager_v3_get_text_input(manager, i->seat);
        zwp_text_input_manager_v3_destroy(manager);
    }
    if (!e->proxy || zwp_text_input_v3_add_listener(e->proxy, &hw_editor_listener, e)) {
        hw_editor_free(e);
        return NULL;
    }
    return e;
}
static bool hw_edit_enable(HwEditor *e, bool enabled) {
    if (!e->surface) return false;
    if (enabled) zwp_text_input_v3_enable(e->proxy);
    else zwp_text_input_v3_disable(e->proxy);
    zwp_text_input_v3_commit(e->proxy);
    return true;
}
