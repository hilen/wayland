# Wayland client

## Connect and process events

Use `wayland.connect` for an application with a running compositor.
It waits for the initial registry announcements. `wayland.client` starts
the connection without waiting. Use it when the same thread also drives
the server. The [private socket tests](../tests/roundtrip.hl) use this mode.

A `Display` owns the connection, registry and object factory.

- `globals` waits for a round trip and returns a snapshot. `advertised`
  reads the current catalog. Each `Global` has a numeric name, interface
  and version. `negotiate` returns the lower of two positive versions.
- `flush` sends pending requests. `dispatch` waits for incoming events.
  `wait(timeout_ms)` processes pending events or waits up to the supplied
  interval. It returns false when no events were dispatched.
- `sync` flushes a request and returns a `Sync`. Keep processing events
  until `done` is true. `roundtrip` waits for a response itself. A round
  trip will block if the thread that must run the server is waiting for it.
- `outputs` returns a snapshot after two round trips. For an asynchronous
  client, keep the objects from `bind_outputs`. An `OutputBinding` has no
  `snapshot` until the output reports a complete set of properties.

An output has a numeric `name`, a display `label`, a `description`,
`bounds` and an integer `scale`. The origin comes from output geometry.
Mode width and height are in pixels. A panel's configured size uses logical
coordinates. For example, a 2560 pixel output at scale 2 gives a panel
1280 logical units across.

## Windows and panels

Call `display.window(title, app_id)` to create a toplevel. Process events
until `ready` before presenting a buffer. Use the configured `size` and
choose a size for any zero dimension. The library acknowledges configure
events. Stop presenting when `closed` becomes true.

- `set_title` changes the title. `request` accepts `Maximize`, `Restore`,
  `Minimize`, `EnterFullscreen` and `LeaveFullscreen`. Read `state` to
  see what the compositor granted.
- `bounds` gives the recommended maximum size. Zero means unknown.
  The capability bits are menu 1, maximize 2, fullscreen 4 and minimize 8.
  The constraint bits in `WindowState` are left 1, right 2, top 4 and bottom 8.
- `begin_move` and `begin_resize` use the current button press on the
  window. A `ResizeEdge` selects one of four sides or four corners.
  `window.state.resizing` tells you when the compositor is resizing the
  window. Draw the final size when the compositor clears this flag.
- `display.popup(parent, bounds)` creates a child window. Keep the parent
  alive. `reposition` takes new bounds and a token. Read `reposition_token`
  after dispatch to match the response.

A `Panel` uses layer shell. Set its name, height and exclusive zone to
request a bar at the top. Set `output` to an output's numeric name to
choose a screen. Zero lets the compositor choose. Each zero dimension
requires both opposite anchors. For a wallpaper use the background layer,
all four anchors and an exclusive zone of -1.

The available layers are `Background`, `Bottom`, `Top` and `Overlay`.
`set_layer` changes the layer and commits the surface. The exclusive edge
must match an anchor. The edge values are top 1, bottom 2, left 4 and
right 8. `keyboard` requests exclusive keyboard input. `on_demand`
requests input only when focused. The margin applies to all four sides.

## Surfaces and pixels

`create_surface` waits for the catalog. `bind_surface` uses the known
globals immediately. `display.child(parent)` creates a synchronized child
surface. `move_to` takes effect with its parent's commit. Pass false to
`synchronize` to allow independent commits when no ancestor requires sync.

Create a `Buffer` with `display.buffer(width, height, alpha)`. The buffer
contains one native-endian `U32` per pixel in row order. Use premultiplied
ARGB8888 when alpha is true and XRGB8888 otherwise. The count passed to
`write` must equal width times height. Keep the buffer until the compositor
releases it. Writing to a busy buffer returns an error.

`present` attaches a buffer, marks the surface damaged and commits it.
`present_with_release` returns a per-commit completion on surface version 7.
On older surfaces watch `buffer.busy`. A `frame` request belongs before
the commit. Its callback is a signal to prepare another frame. Check
buffer release separately. `unmap` commits a null buffer.

Use `damage` for surface coordinates and `damage_buffer` for pixels.
`offset` moves the next buffer origin. Set the scale and transform before
presenting. Pixel dimensions must divide evenly by the scale. Read
`preferred_scale` and `preferred_transform` when the compositor supplies them.

A `Region` records rectangles added and subtracted in order. Set input and
opaque regions on the display before the next commit. An empty region
accepts no points. An infinite input region restores the default.

See [pixel tests](../tests/pixels.hl), [shell tests](../tests/shell.hl)
and [version tests](../tests/versions.hl).

## Idle inhibition

When the compositor advertises the idle inhibition manager, `display.inhibit(surface)` returns an inhibitor. Keep it while the surface needs to stay awake. Drop it to release the request. The compositor decides whether a hidden surface can inhibit idle actions.
