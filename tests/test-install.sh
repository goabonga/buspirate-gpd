#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

# Stage `make install` and check that it ships the programs, the service,
# the manual pages, the example configurations and the licence, then that
# `make uninstall` removes them.
set -eu
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
make --no-print-directory install DESTDIR="$stage" PREFIX=/usr >/dev/null
test -x "$stage/usr/bin/buspirate"
test -x "$stage/usr/bin/buspirate-daemon"
unit="$stage/usr/lib/systemd/system/buspirate-daemon.service"
grep -q '^ExecStart=/usr/bin/buspirate-daemon --socket /run/buspirate-gpd/buspirate-daemon.sock$' "$unit"
grep -q '^User=buspirate-gpd$' "$unit"
grep -q '^SupplementaryGroups=uucp$' "$unit"
grep -q '^CapabilityBoundingSet=$' "$unit"
grep -q '^DeviceAllow=char-ttyUSB rw$' "$unit"
if grep -q '@[A-Z_]*@' "$unit"; then exit 1; fi
grep -q '^u buspirate-gpd ' "$stage/usr/lib/sysusers.d/buspirate-gpd.conf"
page="$stage/usr/share/man/man1/buspirate.1"
grep -q '^\.TH BUSPIRATE 1 ' "$page"
grep -q '^\.SH "NAME"' "$page"
page="$stage/usr/share/man/man8/buspirate-daemon.8"
grep -q '^\.TH BUSPIRATE\\-DAEMON 8 ' "$page"
grep -q '^\.SH "NAME"' "$page"
cmp -s examples/config.toml "$stage/usr/share/doc/buspirate-gpd/config.toml"
cmp -s examples/daemon.toml "$stage/usr/share/doc/buspirate-gpd/daemon.toml"
cmp -s LICENSE "$stage/usr/share/licenses/buspirate-gpd/LICENSE"
make --no-print-directory uninstall DESTDIR="$stage" PREFIX=/usr >/dev/null
test -z "$(find "$stage" -type f)"
# The group of the serial ports is the one the packager names.
make --no-print-directory install DESTDIR="$stage" PREFIX=/usr SERIAL_GROUP=dialout >/dev/null
grep -q '^SupplementaryGroups=dialout$' "$unit"
echo "install test passed"
