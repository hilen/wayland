static void hw_wl_compositor_create_surface(struct wl_client *client, struct wl_resource *resource, uint32_t arg_id) {
    hw_wl_compositor_create_surface_impl(client, resource, arg_id);
}

static void hw_wl_compositor_create_region(struct wl_client *client, struct wl_resource *resource, uint32_t arg_id) {
    hw_wl_compositor_create_region_impl(client, resource, arg_id);
}

static void hw_wl_compositor_release(struct wl_client *client, struct wl_resource *resource) {
    hw_wl_compositor_release_impl(client, resource);
}

static const struct wl_compositor_interface hw_wl_compositor_requests = {
    .create_surface = hw_wl_compositor_create_surface,
    .create_region = hw_wl_compositor_create_region,
    .release = hw_wl_compositor_release,
};

static void hw_wl_surface_destroy(struct wl_client *client, struct wl_resource *resource) {
    hw_wl_surface_destroy_impl(client, resource);
}

static void hw_wl_surface_attach(struct wl_client *client, struct wl_resource *resource, struct wl_resource * arg_buffer, int32_t arg_x, int32_t arg_y) {
    hw_wl_surface_attach_impl(client, resource, arg_buffer, arg_x, arg_y);
}

static void hw_wl_surface_damage(struct wl_client *client, struct wl_resource *resource, int32_t arg_x, int32_t arg_y, int32_t arg_width, int32_t arg_height) {
    hw_wl_surface_damage_impl(client, resource, arg_x, arg_y, arg_width, arg_height);
}

static void hw_wl_surface_frame(struct wl_client *client, struct wl_resource *resource, uint32_t arg_callback) {
    hw_wl_surface_frame_impl(client, resource, arg_callback);
}

static void hw_wl_surface_set_opaque_region(struct wl_client *client, struct wl_resource *resource, struct wl_resource * arg_region) {
    hw_wl_surface_set_opaque_region_impl(client, resource, arg_region);
}

static void hw_wl_surface_set_input_region(struct wl_client *client, struct wl_resource *resource, struct wl_resource * arg_region) {
    hw_wl_surface_set_input_region_impl(client, resource, arg_region);
}

static void hw_wl_surface_commit(struct wl_client *client, struct wl_resource *resource) {
    hw_wl_surface_commit_impl(client, resource);
}

static void hw_wl_surface_set_buffer_transform(struct wl_client *client, struct wl_resource *resource, int32_t arg_transform) {
    hw_wl_surface_set_buffer_transform_impl(client, resource, arg_transform);
}

static void hw_wl_surface_set_buffer_scale(struct wl_client *client, struct wl_resource *resource, int32_t arg_scale) {
    hw_wl_surface_set_buffer_scale_impl(client, resource, arg_scale);
}

static void hw_wl_surface_damage_buffer(struct wl_client *client, struct wl_resource *resource, int32_t arg_x, int32_t arg_y, int32_t arg_width, int32_t arg_height) {
    hw_wl_surface_damage_buffer_impl(client, resource, arg_x, arg_y, arg_width, arg_height);
}

static void hw_wl_surface_offset(struct wl_client *client, struct wl_resource *resource, int32_t arg_x, int32_t arg_y) {
    hw_wl_surface_offset_impl(client, resource, arg_x, arg_y);
}

static void hw_wl_surface_get_release(struct wl_client *client, struct wl_resource *resource, uint32_t arg_callback) {
    hw_wl_surface_get_release_impl(client, resource, arg_callback);
}

static const struct wl_surface_interface hw_wl_surface_requests = {
    .destroy = hw_wl_surface_destroy,
    .attach = hw_wl_surface_attach,
    .damage = hw_wl_surface_damage,
    .frame = hw_wl_surface_frame,
    .set_opaque_region = hw_wl_surface_set_opaque_region,
    .set_input_region = hw_wl_surface_set_input_region,
    .commit = hw_wl_surface_commit,
    .set_buffer_transform = hw_wl_surface_set_buffer_transform,
    .set_buffer_scale = hw_wl_surface_set_buffer_scale,
    .damage_buffer = hw_wl_surface_damage_buffer,
    .offset = hw_wl_surface_offset,
    .get_release = hw_wl_surface_get_release,
};

static void hw_wl_region_destroy(struct wl_client *client, struct wl_resource *resource) {
    hw_wl_region_destroy_impl(client, resource);
}

static void hw_wl_region_add(struct wl_client *client, struct wl_resource *resource, int32_t arg_x, int32_t arg_y, int32_t arg_width, int32_t arg_height) {
    hw_wl_region_add_impl(client, resource, arg_x, arg_y, arg_width, arg_height);
}

static void hw_wl_region_subtract(struct wl_client *client, struct wl_resource *resource, int32_t arg_x, int32_t arg_y, int32_t arg_width, int32_t arg_height) {
    hw_wl_region_subtract_impl(client, resource, arg_x, arg_y, arg_width, arg_height);
}

static const struct wl_region_interface hw_wl_region_requests = {
    .destroy = hw_wl_region_destroy,
    .add = hw_wl_region_add,
    .subtract = hw_wl_region_subtract,
};
