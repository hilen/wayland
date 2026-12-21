# Wayland for Hilen

Build Linux clients and compositors with Hilen objects. The library handles
Wayland connections, windows, panels, shared memory, input and data transfer.
The compositor receives pixels and damage rectangles. The application
chooses how to draw the desktop and where to place windows.

## Install

Use [Hilen](https://github.com/hilen/hilen) with template constraints and
native source package support. The build needs Linux, the development files
for [Wayland](https://wayland.freedesktop.org/) 1.26 or newer and
[libxkbcommon](https://xkbcommon.org/) 1.0 or newer, [pkg-config](https://www.freedesktop.org/wiki/Software/pkg-config/)
and [Clang](https://clang.llvm.org/). Check the development files first.

```sh
pkg-config --modversion wayland-client wayland-server xkbcommon
```

In a project with a `hilen.toml`, install the package from the
[Hilen registry](https://libs.hilen.dev/).

```sh
hl add wayland 0.1.0
```

Wayland uses [gm](https://github.com/hilen/gm) 0.2.0. Add it directly if
your code names its types or constructors.

```sh
hl add gm 0.2.0
```

For local development, put the `wayland` and `gm` checkouts next to one
another. The local manifest uses `../gm`. An application next to both
checkouts can use these dependencies without a registry.

```toml
[dependencies]
wayland = { path = "../wayland" }
gm = { path = "../gm" }
```

## Read the connected displays

Run this as `main.hl` in a Wayland session. It prints each output and exits.

```hilen
main {
    display = wayland.connect(None)?
    outputs = display.outputs?
    for output in outputs {
        print("{output.label} {output.bounds.width} x {output.bounds.height}")
    }
}
```

`None` selects the default display. Use `Some(name)` to select a socket.
A trailing `?` propagates a failure. The objects own their native resources
and release them when dropped.

## Write a compositor

This example starts a server, creates a virtual output and processes one
batch of events. Use a private `XDG_RUNTIME_DIR` with permissions `0700`
when testing. Give the same directory and socket name to test clients.

```hilen
main {
    server = wayland.server("hilen-test")?
    screen = gm.rect<I32>(0, 0, 1280, 720)
    server.add_output(wayland.Output { bounds: screen })?
    server.dispatch(100)?
}
```

See the [complete client and server](tests/interop/main.hl) for a window
that presents a frame and a server that checks the received pixels.

## Guides

- [Displays, surfaces, buffers, windows and panels](docs/client.md)
- [Compositor objects, event delivery and ownership](docs/server.md)
- [Input, clipboard and drag and drop](docs/input.md)
- [Protocol coverage, tests and packaging](docs/development.md)

[Public names](export.hl) are shared by the client and server in one
package. The native adapters and protocol tables live in `native/`.
