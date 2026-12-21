peer = $(or $(shell command -v $(1)),$(firstword $(wildcard /nix/store/*-$(2)-*/bin/$(1))))
WESTON ?= $(call peer,weston,weston)
SWAY ?= $(call peer,sway,sway-unwrapped)
WAYLAND_INFO ?= $(call peer,wayland-info,wayland-utils)
FOOT ?= $(call peer,foot,foot)
GTK3_DEMO ?= $(call peer,gtk3-demo-application,gtk+3)
GTK4_DEMO ?= $(call peer,gtk4-demo-application,gtk4)

.PHONY: interop stress build-interop build-stress
build-interop:
	hl tests/interop

build-stress:
	hl tests/stress

stress: build-stress
	@set -eu; runtime=$$(mktemp -d); trap 'rmdir "$$runtime"' EXIT; \
	XDG_RUNTIME_DIR="$$runtime" HILEN_LISTS=1 timeout 360 tests/stress/target/wayland_stress

interop: build-interop
	@set -eu; runtime=$$(mktemp -d); pid=; \
	stop_peer() { if test -n "$$pid"; then kill "$$pid" 2>/dev/null || true; wait "$$pid" || true; pid=; fi; }; \
	trap 'stop_peer; find "$$runtime" -depth -delete' EXIT; \
	export XDG_RUNTIME_DIR="$$runtime" HOME="$$runtime" XDG_CONFIG_HOME="$$runtime" XDG_CACHE_HOME="$$runtime" XDG_STATE_HOME="$$runtime" XDG_DATA_HOME="$$runtime"; \
	export GSETTINGS_BACKEND=memory GIO_USE_VFS=local GDK_DEBUG=no-portals GDK_BACKEND=wayland GSK_RENDERER=cairo GTK_A11Y=none; \
	unset DISPLAY WAYLAND_SOCKET DBUS_SESSION_BUS_ADDRESS SWAYSOCK I3SOCK HYPRLAND_INSTANCE_SIGNATURE; \
	probe="$(CURDIR)/tests/interop/target/interop"; \
	run_peer() { \
		mode=$$1; shift; echo "testing $$1"; \
		timeout -k 1 13 "$$probe" "$$mode" & pid=$$!; \
		for i in $$(seq 1 150); do if test -S "$$runtime/test-display"; then break; fi; sleep .02; done; \
		test -S "$$runtime/test-display"; \
		WAYLAND_DISPLAY=test-display timeout -k 1 9 "$$@" > "$$runtime/output"; \
		wait "$$pid"; pid=; test ! -e "$$runtime/test-display"; \
	}; \
	run_peer info "$(WAYLAND_INFO)"; \
	grep -q wl_compositor "$$runtime/output"; \
	run_peer natural "$(FOOT)" -d error -W 20x8 sleep .3; \
	run_peer server "$(dir $(WESTON))weston-flower"; \
	run_peer server "$(dir $(WESTON))weston-editor"; \
	run_peer server "$(GTK3_DEMO)"; \
	run_peer server "$(GTK4_DEMO)"; \
	unset WAYLAND_DISPLAY; \
	echo "testing Weston"; \
	timeout -k 1 12 "$(WESTON)" -B headless --renderer=pixman --no-config -S test-display --width=640 --height=480 -- "$$probe" client > "$$runtime/log" 2>&1 || { cat "$$runtime/log"; exit 1; }; \
	grep '^presented ' "$$runtime/log"; \
	echo "testing Sway"; \
	printf 'xwayland disable\noutput * mode 640x480\n' > "$$runtime/config"; \
	WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 WLR_HEADLESS_OUTPUTS=1 timeout -k 1 15 "$(SWAY)" -c "$$runtime/config" > "$$runtime/log" 2>&1 & pid=$$!; \
	for i in $$(seq 1 150); do set -- "$$runtime"/wayland-?; if test -S "$$1"; then break; fi; sleep .02; done; \
	test -S "$$1" || { cat "$$runtime/log"; exit 1; }; \
	WAYLAND_DISPLAY="$$1" timeout 10 "$$probe" layer
