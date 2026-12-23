# Input and data transfer

A seat groups a keyboard, pointer and touch devices. The server provides
a virtual seat. The desktop supplies device events and chooses the focused
surface. The library uses libxkbcommon for key maps and text conversion.

## Send input

Call `server.focus` with a live server surface and a surface-local
`gm.Point`. Use `clear_focus` when focus leaves the surface. Input times
are unsigned 32-bit milliseconds. Coordinates use Wayland fixed point
values on the wire and floating point points in Hilen.

- `motion` reports normal pointer movement. `warp` reports a change that
  came from the compositor. Older clients receive a motion event.
- `button` takes a Linux button code and its pressed state. `scroll`
  sends a two-axis delta. `wheel` takes an axis, units of 1/120 of a wheel
  step and a flag for inverted scrolling. `wheel_by` sends the distance
  and the wheel steps of a device together.
- `key` uses Linux key codes. Press a key before calling `repeat_key`.
  Clients before keyboard version 10 receive repeat settings instead.
- `touch_down`, `touch_motion` and `touch_up` use a contact identifier.
  `contact` supplies the major and minor axes and the angle in degrees.
  The virtual seat tracks up to 32 simultaneous contacts.
  `cancel_touches` ends the current sequence.
- `preedit` sends text still being composed. `commit_text` delivers
  finished text to an enabled, focused text input. Each string is limited
  to 4000 bytes.

## Hold the pointer

Call `enable_pointer_locks` to serve pointer constraints and relative
motion. A `PointerLockChanged` event reports a new or a removed lock.
`pointer_lock` tells if a surface wants the pointer `Locked` or
`Confined`. The compositor decides when to grant it with `hold_pointer`.
The library ends a lock when the pointer focus leaves the surface.

- Send every movement with `relative_motion`, the accelerated and the raw
  distance. Pass `last` as true when no `motion` follows, like for a locked
  pointer. Else both events belong to 1 frame.
- `confined` moves a point into the area the client asked for.
- `released_at` and `hotspot` of the event give the place where the client
  wants the pointer after a lock.

A client uses `lock_pointer`, `confine_pointer` and `follow_motion`. Motion
arrives as `RelativeMoved` and `RawMoved`.

## Receive input

Keep the `Input` returned by `display.input`. Dispatch the display so
seat capabilities and the key map arrive. Drain `input.next` until it
returns `None`. Use `surface_id` to match the event to `surface.id`.

An `InputEvent` includes the kind, frame, serial, time, point, code,
value and text. The meaning depends on its kind.

- Pointer enter, leave, motion and warp events track the current surface.
  Button and key events expose `pressed`. Key repeats also set `repeated`.
- Scroll events carry distance. `Wheel120` carries a high resolution wheel
  delta in `value`. Scroll direction, source and stop events provide context.
  Pointer and touch frame boundaries advance the frame counter.
- Touch events use `value` for the contact identifier. Shape events put
  the two axes in the point. Orientation uses the x component.
- Keep a `TextInput` from `display.text_input(input)`. Call `enable(true)`
  after `TextEntered`. Group preedit, insertion and deletion changes up
  to `TextDone`. Disable text input when the field stops accepting text.

For a custom cursor, create a separate surface. Call `input.cursor` with
that surface and a pixel hotspot while the pointer has focus. Present the
cursor image and keep its surface alive. Use `hide_cursor` to hide it.

See the [seat tests](../tests/input.hl) and
[modern input tests](../tests/versions.hl).

## Clipboard and drag and drop

The compositor can offer its own data with `server.set_clipboard(mime, data)?`.
The server keeps a copy and transfers it to focused clients without blocking
the event loop. Replacing the clipboard revokes the previous offers.

Compositors can call `server.enable_data_control?` to support the regular clipboard
through `ext_data_control_manager_v1`. The process with keyboard focus can use a
second connection to read or replace the selection. Losing focus blocks reads
from existing offers. Primary selection is unsupported. The
[data control test](../tests/control.hl) checks transfers in both directions.

A copy keeps every data type of its source. A source with only the X11 name
`UTF8_STRING` also offers `text/plain;charset=utf-8`.

Keep an `Exchange` from `display.exchange(input)`. The source must keep
processing display events so it can answer requests for its data.

- `copy_text` offers UTF-8. `set_clipboard` offers bytes under a media
  type. Setting or clearing the selection requires keyboard focus.
- Check `clipboard_type` and call `read_clipboard` to get a `Transfer`.
  Its `mime` field identifies the data. A successful `read` returns
  `None` while waiting and `Some(bytes)` when the stream closes.
- A drag begins with a button press on the origin surface. Call
  `start_drag` with that surface, a media type and data. The compositor
  calls `drag_to` as the target changes. Process the target's acceptance
  before calling `end_drag(true)`. Pass false to cancel.
- Read `drag_target`, `drag_position` and `drag_type` on the target.
  Call `read_drop` after `dropped` becomes true. The source can inspect
  `drag_finished` and `drag_cancelled` when supported.

The client offers one media type per payload and supports copy operations.
Transfers are limited to 16 MiB. For large payloads, keep calling
`exchange.progress` on the sender and `transfer.read` on the receiver.
The sender can have up to eight pending writes per exchange.

The [transfer tests](../tests/data.hl) use a private socket. They exercise
two clients, binary data, a large transfer and early disconnection.

## Independent focus and swipes

Use `pointer_focus` and `keyboard_focus` to change the two targets independently. Pass `None` to clear one target. The combined `focus` call remains available.

Call `enable_swipes` before clients connect to advertise swipe gestures. Begin a swipe with a finger count, send updates as deltas and end it with a cancellation flag. See the [seat and swipe tests](../tests/input.hl).
