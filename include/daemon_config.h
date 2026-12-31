/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_DAEMON_CONFIG_H
#define BUSPIRATE_GPD_DAEMON_CONFIG_H

#include "daemon.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* The configuration of buspirate-daemon when no other file is given. */
#define BUSPIRATE_GPD_DAEMON_CONFIG "/etc/buspirate-gpd/daemon.toml"

/* The [device] table. */
struct buspirate_gpd_daemon_config {
	/* The only serial port to probe; empty to probe the ports of the
	 * FT232R adapters. */
	char path[256];
	/* The serial ports never opened. */
	char exclude[BUSPIRATE_GPD_EXCLUDE_MAX][256];
	size_t exclude_count;
	/* The file that was read, empty for the defaults. */
	char file[4096];
};

/*
 * The defaults, overridden by the file. A NULL file is
 * BUSPIRATE_GPD_DAEMON_CONFIG, which may be missing; a file that is named
 * must exist. False with a message in error when the file cannot be read
 * or is invalid.
 */
bool buspirate_gpd_daemon_config_load(
    struct buspirate_gpd_daemon_config *config, const char *file, char *error,
    size_t cap);

/* Has the daemon probe the ports the configuration says. */
void buspirate_gpd_daemon_config_apply(
    const struct buspirate_gpd_daemon_config *config,
    struct buspirate_gpd_daemon *daemon);

/* Writes the default configuration as TOML. */
void buspirate_gpd_daemon_config_dump(FILE *out);

#endif /* BUSPIRATE_GPD_DAEMON_CONFIG_H */
