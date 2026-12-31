# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

CC      ?= cc
ifeq ($(origin CXX),default)
CXX := $(if $(findstring clang,$(CC)),clang++,g++)
endif
PKG_CONFIG ?= pkg-config
CTUI_CFLAGS = $(shell $(PKG_CONFIG) --cflags "ctui >= 0.2.0")
CTUI_LIBS = $(shell $(PKG_CONFIG) --libs "ctui >= 0.2.0")
JSON_CFLAGS = $(shell $(PKG_CONFIG) --cflags json-c)
JSON_LIBS = $(shell $(PKG_CONFIG) --libs json-c)
CPPFLAGS += -D_GNU_SOURCE $(CTUI_CFLAGS) $(JSON_CFLAGS)
LDLIBS  += $(CTUI_LIBS) $(JSON_LIBS)
# The C++ runtime of the toml11 bridge, for the programs linked by $(CC).
CXXLIBS ?= -lstdc++
CFLAGS  ?= -O2
# Pass WERROR= to build with warnings only (what a package build does).
WERROR  ?= -Werror
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude
PREFIX  ?= /usr/local
# The group udev gives the serial ports to: uucp on Arch Linux, dialout on
# Debian. The service of buspirate-daemon runs with it.
SERIAL_GROUP ?= uucp
PYTHON  ?= python3
SANITIZE ?= address,undefined
SOURCES := $(wildcard src/*.c src/*.cpp include/*.h tests/*.c tests/*.h)
HEADERS := $(wildcard include/*.h)
BUILD   := build

LIB_OBJ := $(BUILD)/cli.o $(BUILD)/config.o $(BUILD)/help.o $(BUILD)/ui.o \
	$(BUILD)/view.o $(BUILD)/request.o $(BUILD)/toml_bridge.o
# The modules buspirate and buspirate-daemon share.
CORE_OBJ := $(BUILD)/wire.o $(BUILD)/bp.o $(BUILD)/bytes.o $(BUILD)/state.o \
	$(BUILD)/socket.o
LIB_OBJ += $(CORE_OBJ) $(BUILD)/client.o
# The modules of buspirate-daemon alone.
DAEMON_OBJ := $(BUILD)/scan.o $(BUILD)/serial.o $(BUILD)/device.o \
	$(BUILD)/server.o $(BUILD)/daemon.o $(BUILD)/daemon_config.o
# What the unit tests link besides their own sources.
TEST_DEPS := src/config.c $(BUILD)/toml_bridge.o

.PHONY: all help test format format-check lint clean install uninstall

all: $(BUILD)/buspirate $(BUILD)/buspirate-daemon ## Build buspirate and buspirate-daemon (default target).

$(BUILD)/buspirate: $(BUILD)/main.o $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# The daemon does not link ctui.
$(BUILD)/buspirate-daemon: $(BUILD)/daemon_main.o $(DAEMON_OBJ) $(CORE_OBJ) $(BUILD)/toml_bridge.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(JSON_LIBS) -lm

$(BUILD)/toml_bridge.o: src/toml_bridge.cpp include/toml_bridge.h | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<

$(BUILD)/%.o: src/%.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $@

# Unit tests, built with the address and undefined behaviour sanitizers.
# Non-PIE keeps the executable outside the ASan shadow range on hardened kernels.
# Disable them with `make test SANITIZE=` where the platform rejects them.
test: $(BUILD)/test_cli $(BUILD)/test_config $(BUILD)/test_help $(BUILD)/test_wire $(BUILD)/test_bp $(BUILD)/test_bytes $(BUILD)/test_state $(BUILD)/test_scan $(BUILD)/test_device $(BUILD)/test_daemon $(BUILD)/test_client $(BUILD)/test_daemon_config $(BUILD)/test_view $(BUILD)/test_request $(BUILD)/fake_buspirate $(BUILD)/buspirate $(BUILD)/buspirate-daemon ## Run the unit, daemon, interface and install tests.
	$(BUILD)/test_cli
	$(BUILD)/test_config
	$(BUILD)/test_help
	$(BUILD)/test_wire
	$(BUILD)/test_bp
	$(BUILD)/test_bytes
	$(BUILD)/test_state
	$(BUILD)/test_scan
	$(BUILD)/test_device
	$(BUILD)/test_daemon
	$(BUILD)/test_client
	$(BUILD)/test_daemon_config
	$(BUILD)/test_view
	$(BUILD)/test_request
	$(BUILD)/buspirate --dump-config | cmp - examples/config.toml
	$(BUILD)/buspirate-daemon --dump-config | cmp - examples/daemon.toml
	$(PYTHON) tests/test_daemon.py $(BUILD)/buspirate-daemon $(BUILD)/fake_buspirate
	$(PYTHON) tests/test_ui.py $(BUILD)/buspirate $(BUILD)/buspirate-daemon $(BUILD)/fake_buspirate
	sh tests/test-install.sh

$(BUILD)/test_cli: tests/test_cli.c src/cli.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_cli.c src/cli.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_config: tests/test_config.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_config.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_help: tests/test_help.c src/help.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_help.c src/help.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_wire: tests/test_wire.c src/wire.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_wire.c src/wire.c

$(BUILD)/test_bp: tests/test_bp.c src/bp.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_bp.c src/bp.c -lm

$(BUILD)/test_bytes: tests/test_bytes.c src/bytes.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_bytes.c src/bytes.c

$(BUILD)/test_state: tests/test_state.c src/state.c src/wire.c src/bp.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_state.c src/state.c src/wire.c src/bp.c

$(BUILD)/test_scan: tests/test_scan.c src/scan.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_scan.c src/scan.c

$(BUILD)/test_device: tests/test_device.c src/device.c src/serial.c src/state.c src/wire.c src/bp.c src/bytes.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_device.c src/device.c src/serial.c src/state.c src/wire.c src/bp.c src/bytes.c -lm

$(BUILD)/test_daemon: tests/test_daemon.c src/daemon.c src/server.c src/socket.c src/scan.c src/device.c src/serial.c src/state.c src/wire.c src/bp.c src/bytes.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_daemon.c src/daemon.c src/server.c src/socket.c src/scan.c src/device.c src/serial.c src/state.c src/wire.c src/bp.c src/bytes.c -lm

$(BUILD)/test_client: tests/test_client.c src/client.c src/daemon.c src/server.c src/socket.c src/scan.c src/device.c src/serial.c src/state.c src/wire.c src/bp.c src/bytes.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_client.c src/client.c src/daemon.c src/server.c src/socket.c src/scan.c src/device.c src/serial.c src/state.c src/wire.c src/bp.c src/bytes.c -lm

$(BUILD)/test_daemon_config: tests/test_daemon_config.c src/daemon_config.c $(BUILD)/toml_bridge.o $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_daemon_config.c src/daemon_config.c $(BUILD)/toml_bridge.o $(LDLIBS) $(CXXLIBS)

$(BUILD)/fake_buspirate: tests/fake_buspirate.c tests/sim.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -o $@ tests/fake_buspirate.c

$(BUILD)/test_view: tests/test_view.c src/view.c src/client.c src/socket.c src/state.c src/wire.c src/bp.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_view.c src/view.c src/client.c src/socket.c src/state.c src/wire.c src/bp.c

$(BUILD)/test_request: tests/test_request.c src/request.c src/state.c src/wire.c src/bp.c src/bytes.c $(HEADERS) $(wildcard tests/*.h) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_request.c src/request.c src/state.c src/wire.c src/bp.c src/bytes.c $(LDLIBS)

format: ## Format the sources with clang-format.
	clang-format -i $(SOURCES)

format-check: ## Check the formatting without modifying files.
	clang-format --dry-run -Werror $(SOURCES)

lint: ## Analyse the sources with clang-tidy.
	clang-tidy --quiet $(filter %.c,$(SOURCES)) -- -std=c11 -Iinclude $(CPPFLAGS)
	clang-tidy --quiet $(filter %.cpp,$(SOURCES)) -- -std=c++11 -Iinclude $(CPPFLAGS)

install: all ## Install the programs, the service, the manual pages, the example configurations and the licence under PREFIX, honouring DESTDIR.
	install -Dm755 $(BUILD)/buspirate $(DESTDIR)$(PREFIX)/bin/buspirate
	install -Dm755 $(BUILD)/buspirate-daemon $(DESTDIR)$(PREFIX)/bin/buspirate-daemon
	sed -e 's|@BINDIR@|$(PREFIX)/bin|' -e 's|@SERIAL_GROUP@|$(SERIAL_GROUP)|' systemd/buspirate-daemon.service.in > $(BUILD)/buspirate-daemon.service
	install -Dm644 $(BUILD)/buspirate-daemon.service $(DESTDIR)$(PREFIX)/lib/systemd/system/buspirate-daemon.service
	install -Dm644 sysusers/buspirate-gpd.conf $(DESTDIR)$(PREFIX)/lib/sysusers.d/buspirate-gpd.conf
	install -Dm644 doc/buspirate.1 $(DESTDIR)$(PREFIX)/share/man/man1/buspirate.1
	install -Dm644 doc/buspirate-daemon.8 $(DESTDIR)$(PREFIX)/share/man/man8/buspirate-daemon.8
	install -Dm644 examples/config.toml $(DESTDIR)$(PREFIX)/share/doc/buspirate-gpd/config.toml
	install -Dm644 examples/daemon.toml $(DESTDIR)$(PREFIX)/share/doc/buspirate-gpd/daemon.toml
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/licenses/buspirate-gpd/LICENSE

uninstall: ## Remove the files installed under PREFIX.
	rm -f $(DESTDIR)$(PREFIX)/bin/buspirate $(DESTDIR)$(PREFIX)/bin/buspirate-daemon
	rm -f $(DESTDIR)$(PREFIX)/lib/systemd/system/buspirate-daemon.service
	rm -f $(DESTDIR)$(PREFIX)/lib/sysusers.d/buspirate-gpd.conf
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/buspirate.1
	rm -f $(DESTDIR)$(PREFIX)/share/man/man8/buspirate-daemon.8
	rm -f $(DESTDIR)$(PREFIX)/share/doc/buspirate-gpd/config.toml
	rm -f $(DESTDIR)$(PREFIX)/share/doc/buspirate-gpd/daemon.toml
	rm -f $(DESTDIR)$(PREFIX)/share/licenses/buspirate-gpd/LICENSE

clean: ## Remove build artifacts.
	rm -rf $(BUILD)

help: ## Show the targets and the build options.
	@printf 'Usage: make [target] [VARIABLE=value ...]\n\nTargets:\n'
	@awk 'BEGIN {FS = ":.*## "} /^[a-zA-Z_-]+:.*## / {printf "  %-16s %s\n", $$1, $$2}' $(MAKEFILE_LIST)
	@printf '\nOptions:\n'
	@printf '  %-16s %s\n' \
		'CC' 'C compiler (default: cc).' \
		'CXX' 'C++ compiler of the toml11 bridge (g++, or clang++ with CC=clang).' \
		'CFLAGS' 'C compiler flags (default: -O2 plus the required C11 flags).' \
		'CXXFLAGS' 'C++ compiler flags (default: -O2 plus the required C++11 flags).' \
		'CPPFLAGS' 'Preprocessor flags; the ctui and json-c flags are added.' \
		'LDFLAGS' 'Linker flags.' \
		'LDLIBS' 'Libraries; the ctui and json-c libraries are added.' \
		'WERROR' 'Flag turning warnings into errors (default: -Werror; empty keeps them warnings).' \
		'PKG_CONFIG' 'pkg-config executable (default: pkg-config).' \
		'PREFIX' 'Installation prefix (default: /usr/local).' \
		'DESTDIR' 'Installation staging directory.' \
		'SERIAL_GROUP' 'Group of the serial ports, given to the service (default: uucp, as on Arch Linux).' \
		'PYTHON' 'Python 3 executable of the daemon and interface tests (default: python3).' \
		'SANITIZE' 'Test sanitizers (default: address,undefined; empty disables them).'
