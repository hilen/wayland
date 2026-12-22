#pragma once
#include <hw_protocols.h>
#include <unistd.h>
#include <string.h>

static struct wl_display *connection;
static struct wl_registry *registry;
static struct wl_seat *seat;
static struct ext_data_control_manager_v1 *manager;
static struct ext_data_control_device_v1 *device;
static struct ext_data_control_source_v1 *source;
static struct ext_data_control_offer_v1 *selection;
static bool cancelled;
static int reader;

static void bind_control(void *data, struct wl_registry *r, uint32_t name, const char *type, uint32_t version) {
    if (!strcmp(type, "wl_seat")) seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
    if (!strcmp(type, "ext_data_control_manager_v1"))
        manager = wl_registry_bind(r, name, &ext_data_control_manager_v1_interface, 1);
}

static bool control_open(const char *name) {
    connection = wl_display_connect(name);
    if (!connection) return false;
    registry = wl_display_get_registry(connection);
    static const struct wl_registry_listener events = { .global = bind_control };
    wl_registry_add_listener(registry, &events, NULL);
    return wl_display_flush(connection) >= 0;
}

static void selected(void *data, struct ext_data_control_device_v1 *d, struct ext_data_control_offer_v1 *offer) {
    if (selection) ext_data_control_offer_v1_destroy(selection);
    selection = offer;
}

static void offered(void *data, struct ext_data_control_device_v1 *d, struct ext_data_control_offer_v1 *offer) {}

static bool control_bind(void) {
    if (wl_display_dispatch(connection) < 0 || !seat || !manager) return false;
    device = ext_data_control_manager_v1_get_data_device(manager, seat);
    static const struct ext_data_control_device_v1_listener events = { .data_offer = offered, .selection = selected };
    ext_data_control_device_v1_add_listener(device, &events, NULL);
    return wl_display_flush(connection) >= 0;
}

static void send_text(void *data, struct ext_data_control_source_v1 *s, const char *mime, int fd) {
    if (write(fd, "Notes", 5) != 5) abort();
    close(fd);
}

static void cancel_text(void *data, struct ext_data_control_source_v1 *s) {
    cancelled = true;
}

static bool control_copy(void) {
    source = ext_data_control_manager_v1_create_data_source(manager);
    static const struct ext_data_control_source_v1_listener events = { .send = send_text, .cancelled = cancel_text };
    ext_data_control_source_v1_add_listener(source, &events, NULL);
    ext_data_control_source_v1_offer(source, "text/plain;charset=utf-8");
    ext_data_control_device_v1_set_selection(device, source);
    return wl_display_flush(connection) >= 0;
}

static bool control_events(void) {
    return wl_display_dispatch(connection) >= 0 && selection;
}

static bool control_read(void) {
    int pair[2];
    if (!selection || !cancelled || pipe(pair) < 0) return false;
    reader = pair[0];
    ext_data_control_offer_v1_receive(selection, "text/plain;charset=utf-8", pair[1]);
    close(pair[1]);
    return wl_display_flush(connection) >= 0;
}

static bool control_matches(const char *expected) {
    char text[32];
    ssize_t count = read(reader, text, sizeof text);
    close(reader);
    return count == (ssize_t)strlen(expected) && !memcmp(text, expected, count);
}

static void control_close(void) {
    if (selection) ext_data_control_offer_v1_destroy(selection);
    ext_data_control_source_v1_destroy(source);
    ext_data_control_device_v1_destroy(device);
    ext_data_control_manager_v1_destroy(manager);
    wl_seat_destroy(seat);
    wl_registry_destroy(registry);
    wl_display_disconnect(connection);
}
