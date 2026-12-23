# Building and testing Wayland

## Protocol support

Each global advertises its own maximum version. A client binds at a version
that both sides support. Versions are independent of the installed
libwayland release. See the [Wayland versioning rules](https://wayland.freedesktop.org/docs/book/Protocol.html).

The package requires Wayland 1.26 development files at build time.
The Hilen server and client support these interface versions.

- Compositor and surfaces 7. Version 4 adds damage in buffer pixels.
  Version 5 adds offsets, 6 adds preferred scale and transform, and 7
  adds release callbacks for individual commits.
- Seat 11. The library supports framed pointer events, touch shape,
  high resolution wheel values, scrolling direction, key repeats and warps.
- Data device manager 4, output 4 and subcompositor 1.
- Xdg shell 7 with window bounds, capabilities, suspended and constrained
  states, popup positioning and reposition tokens.
- Layer shell 5 with layer changes, on-demand keyboard interaction
  and explicit exclusive edges.
- Pointer constraints 1 and relative pointer 1.
- Text input v3 up to interface version 2. The server also accepts v1.

Shared memory works without a graphics backend. A compositor that supplies
native buffer import can call `enable_dmabuf` with its renderer descriptor.
The provider supplies acquire, release signal, pixel readback and drop
callbacks. The renderer can keep the graphics buffer until it finishes drawing.
The compositor supplies its own renderer and display backend. A client must check optional globals
before using them. A failed operation returns a Hilen error. After a
fatal protocol error, discard the connection and create a new one.

## Tests

Run the following targets from the checkout. The tests use temporary
runtime directories and remove them when finished.

```sh
make test
make interop
make stress
WAYLAND_SOAK=1 make stress
```

- `make test` exercises both sides on private sockets without a desktop.
- `make interop` runs independent clients against the server and the Hilen
  client against headless Weston and Sway. It uses wayland-info, Foot,
  Weston Flower, Weston Editor and the GTK 3 and GTK 4 demo applications.
  See [the executable paths and time limits](../tests/interop/peers.mk).
- `make stress` checks the open descriptor count after each of 1000
  connections. Each connection presents ten frames. The longer run uses
  180000 connections.
- `hl test .` runs a separate live client test. Set `WAYLAND_DISPLAY`
  to the socket of a running desktop. The test discovers outputs and
  commits a surface without assigning a window role.

## Bindings

The public interface is in [export.hl](../export.hl). Client and server
code live under [src](../src). The [native headers](../native) adapt
protocol callbacks and own native storage. Applications use the Hilen
objects. The generated tables are checked in, so normal builds do not
run a protocol scanner.

`make protocols` regenerates the shell, text input, pointer gesture, idle inhibition, data control, viewporter and pointer lock header. The protocol directory must include `staging/ext-data-control/ext-data-control-v1.xml` and `stable/viewporter/viewporter.xml`. Set
`SCANNER`, `XDG_SHELL`, `LAYER_SHELL` and `PROTOCOL_DIR` when discovery
cannot find the installed scanner and protocol descriptions.

`make requests` regenerates the core server request table. Set
`HILEN_WAYLAND` to the [Hilen generator](https://github.com/hilen/hilen/tree/main/tools/wayland)
and `WAYLAND_XML` to the core protocol description. The target selects
version 7 for the compositor, surface and region.

## Release

The checkout uses the sibling geometry library. The publish target
stages a copy with the exact `gm` version in the Makefile. The package
manager flattens source directories. Keep file names unique across
client and server folders.

Publish the geometry dependency first. Use `make publish` from an
authenticated official publisher account. It uses `hl publish --official
--source-only` because the native headers must be compiled for the
consumer's Linux system. The registry signs the index of file checksums.
Set `HILEN_REGISTRY` to a new local directory to rehearse the release.
Use a fresh `XDG_CACHE_HOME` to verify installation. Keep the application
lock file so later builds check the same package contents.
