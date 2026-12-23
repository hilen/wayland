SCANNER ?= $(or $(shell command -v wayland-scanner),$(firstword $(wildcard /nix/store/*-wayland-scanner-*/bin/wayland-scanner)))
XDG_SHELL ?= $(firstword $(wildcard $(shell pkg-config --variable=pkgdatadir wayland-protocols 2>/dev/null)/stable/xdg-shell/xdg-shell.xml /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml /nix/store/*-wayland-protocols-*/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml))
LAYER_SHELL ?= $(firstword $(wildcard $(shell pkg-config --variable=pkgdatadir wlr-protocols 2>/dev/null)/unstable/wlr-layer-shell-unstable-v1.xml /usr/share/wlr-protocols/unstable/wlr-layer-shell-unstable-v1.xml /nix/store/*-source/protocols/wlr-layer-shell-unstable-v1.xml))
PROTOCOL_DIR ?= $(abspath $(dir $(XDG_SHELL))/../..)
TEXT_INPUTS = $(PROTOCOL_DIR)/unstable/text-input/text-input-unstable-v1.xml $(PROTOCOL_DIR)/unstable/text-input/text-input-unstable-v3.xml
POINTER_GESTURES = $(PROTOCOL_DIR)/unstable/pointer-gestures/pointer-gestures-unstable-v1.xml
IDLE_INHIBIT = $(PROTOCOL_DIR)/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml
DATA_CONTROL = $(PROTOCOL_DIR)/staging/ext-data-control/ext-data-control-v1.xml
VIEWPORTER = $(PROTOCOL_DIR)/stable/viewporter/viewporter.xml
POINTER_LOCK = $(PROTOCOL_DIR)/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml $(PROTOCOL_DIR)/unstable/relative-pointer/relative-pointer-unstable-v1.xml

.PHONY: test
test:
	@set -eu; runtime=$$(mktemp -d); trap 'rmdir "$$runtime"' EXIT; \
	XDG_RUNTIME_DIR="$$runtime" timeout 30 hl test tests

.PHONY: protocols
protocols:
	@test -n "$(SCANNER)" && test -f "$(XDG_SHELL)" && test -f "$(LAYER_SHELL)" || { echo "Set SCANNER, XDG_SHELL and LAYER_SHELL"; exit 1; }
	@set -eu; tmp=$$(mktemp -d); trap 'rm -r "$$tmp"' EXIT; \
	echo '#pragma once' > "$$tmp/all"; \
	for xml in "$(XDG_SHELL)" "$(LAYER_SHELL)" $(TEXT_INPUTS) $(POINTER_GESTURES) $(IDLE_INHIBIT) $(DATA_CONTROL) $(VIEWPORTER) $(POINTER_LOCK); do \
		for side in client-header server-header; do \
			$(SCANNER) "$$side" < "$$xml" > "$$tmp/side"; \
			sed '/^\s*\/\*\*/,/\*\//d' "$$tmp/side" >> "$$tmp/all"; \
		done; \
		$(SCANNER) private-code < "$$xml" >> "$$tmp/all"; \
	done; \
	sed '$$ { /^$$/d; }' "$$tmp/all" > native/hw_protocols.h

include tests/interop/peers.mk

HILEN_WAYLAND ?= ../../hilen/tools/wayland/target/wayland_bindings
WAYLAND_XML ?= $(firstword $(wildcard $(shell pkg-config --variable=pkgdatadir wayland-scanner 2>/dev/null)/wayland.xml /usr/share/wayland/wayland.xml /nix/store/*-wayland-scanner-*/share/wayland/wayland.xml))

.PHONY: requests
requests:
	@test -x "$(HILEN_WAYLAND)" && test -f "$(WAYLAND_XML)" || { echo "Set HILEN_WAYLAND and WAYLAND_XML"; exit 1; }
	"$(HILEN_WAYLAND)" "$(WAYLAND_XML)" requests wl_compositor:7,wl_surface:7,wl_region:7 native/hilen_requests.h
	sed -i '$$ { /^$$/d; }' native/hilen_requests.h

HL ?= hl
GM_VERSION = 0.2.0

.PHONY: publish
publish:
	@set -eu; package=$$(mktemp -d); trap 'find "$$package" -depth -delete' EXIT; \
	cp -R export.hl native src "$$package/"; \
	sed 's/^gm = .*/gm = "$(GM_VERSION)"/' hilen.toml > "$$package/hilen.toml"; \
	"$(HL)" publish --official --source-only "$$package"
