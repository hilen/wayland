# Wayland server

`wayland.server(name)` creates a socket and owns the Wayland display.
`add_output` advertises a virtual screen. The dimensions and scale must
be positive. Keep the server alive while using its compositor.

## Event delivery

Each `Compositor` has one ordered queue. Choose one of these approaches
for a batch.

- `server.dispatch(timeout_ms)` reads native events and runs callbacks.
  It avoids waiting if events are already queued.
- `server.poll(timeout_ms)` reads events and flushes outgoing messages.
  Use `server.compositor.next` to remove one `Pending` event. Examine
  `event` and call `dispatch` once or let it drop without calling anyone.
  `server.compositor.dispatch` drains the current batch and reports the count.

Timeouts are in milliseconds. Use zero to poll without waiting. The native
display and callbacks belong to the thread that created the server.

Registration through `on` returns a `Subscription`. Keep it for as long
as the callback is needed. Dropping it or calling `cancel` stops delivery.
Use its `cancellation` handle inside another callback to cancel without
owning the subscription.

The compositor, client and surface can each have several listeners.
Registration order determines delivery. Only listeners present when
the event was queued can receive it. A listener cancelled before its turn
is skipped. Dispatch cannot run recursively. A callback can request a
redraw, which goes to the back of the queue for the next pass.

## Surface lifetime

A `Client` reports its connection state. A `ServerSurface` has a stable
identifier and keeps its last state when its native surface disappears.
Use `destroyed` before scheduling work. `require_live` and operations such
as `request_redraw` return an error for a dead surface.

The event kinds are `Connected`, `Disconnected`, `Created`, `Committed`,
`Destroyed`, `Redraw`, `WindowRequest`, `CursorChanged` and `PointerLockChanged`. Connection
events have no surface. A cursor change without a surface hides the cursor.

`event.state` captures the state at delivery to the queue. The live
`surface.state` can already be newer. Keep the snapshot when drawing a
particular revision. Drop processed snapshots promptly because each can
retain a pixel image. Surface state includes the role, window metadata,
parent and stacking information, regions, scale, transform, offset, damage
and the optional image.

## Compositor decisions

`configure` sends a size. `configure_window` also supplies a `WindowState`.
Set `resizing` during an interactive resize and clear it on the final request.
`configure_pending(surface)` stays true until the client acknowledges the
latest toplevel configuration and commits the surface. An unrelated buffer
update or an acknowledgement alone leaves the request pending.

`close` requests that the client close a window. A `WindowRequest` names
the client's request and carries its argument. The application decides
whether to move, resize, maximize or minimize the window. Honor panel
anchors and exclusive zones when allocating desktop space.

By default the server copies shared memory on commit and releases the buffer.
Call `server.retain_shm()` to let a renderer read aligned toplevel buffers
directly. The client can reuse a retained buffer after the last snapshot
and renderer reference are gone. Panels, cursors and commits with explicit
release requests still get copies.

By default the server completes frame callbacks when it applies a commit.
Call `server.pace_frames()` to take over scheduling. When `frames_pending`
is true, call `frame_done(id, refresh_mhz)` for visible surfaces. Pass zero
after submitting a frame. A positive refresh rate limits callback frequency.
The result gives the delay in milliseconds before retrying, or -1 when
the surface needs no timer.

See [event and lifetime tests](../tests/surfaces.hl) and
[the independent client test server](../tests/interop/main.hl).

## Window geometry and output changes

- Call `enable_viewporter` if the renderer supports cropping and scaling. On commit, `viewport_source` gives the crop in units of 1/256 of a surface coordinate after buffer transform and scale. `viewport_destination` gives the logical size in whole units. A zero width means the corresponding setting is unset. Apply the crop before scaling to the destination.

- `SurfaceState.window_geometry` is the client rectangle in surface coordinates. It takes effect on commit. A zero size means the client has not supplied a rectangle. Window managers can size a window by its visible rectangle and still draw shadows from the full image.
- A queued event retains its own `FrameSnapshot`. A destroyed surface keeps its final state. Reading `state.image` copies the pixels into a Hilen image. Reuse that image while `buffer_revision` stays the same.
- `set_outputs` updates the advertised output list. `surface_output` associates a live surface with a zero-based output index and updates its preferred scale.
- `even_scale(pid, scale)` gives 1 client the same scale on every output, with positions and sizes to match. Use it for an X server, which has no scale per output. Pass 0 as the process to end it.
- `popup_room` sets where the popups of a window may go, as a rectangle relative to its window geometry. Without it the library takes the first output with the window in its corner.
- `poll_with` waits for Wayland traffic or activity on another descriptor. The caller handles the external events.
- `wake_on` watches a descriptor for the server lifetime. `wake_once` removes its watch after the first event. Reading `notified` clears the flag for one-time events.
- `enable_idle` registers idle inhibition. Use `inhibited` to check a surface. The compositor decides which surfaces are visible and whether to defer an idle action.
