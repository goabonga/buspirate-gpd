/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_DAEMON_H
#define BUSPIRATE_GPD_DAEMON_H

#include "device.h"
#include "scan.h"

/* The serial ports the configuration may keep the daemon away from. */
#define BUSPIRATE_GPD_EXCLUDE_MAX 16

/* A serial port that was probed and is no Bus Pirate v3, and why. */
struct buspirate_gpd_rejected {
	char path[256];
	char note[512];
};

/* What buspirate-daemon knows and answers the clients with. */
struct buspirate_gpd_daemon {
	struct buspirate_gpd_device device;
	/* Prepended to /sys and /dev; empty but in the tests. */
	char root[256];
	/* The only port to probe, whatever its adapter; empty to probe the
	 * ports of the FT232R adapters. */
	char forced[256];
	/* The ports never opened. */
	char excluded[BUSPIRATE_GPD_EXCLUDE_MAX][256];
	size_t excluded_count;
	/* The ports not probed again while they stay plugged in. */
	struct buspirate_gpd_rejected rejected[BUSPIRATE_GPD_SCAN_MAX];
	size_t rejected_count;
	/* The port of the device held, to notice that it was given up. */
	char held[256];
};

void buspirate_gpd_daemon_init(struct buspirate_gpd_daemon *daemon,
			       const char *root);

/*
 * Looks at the serial ports: notices that the device held is gone, forgets
 * the refused ports that were unplugged, and when no device is held probes
 * the ports not refused yet until one is a Bus Pirate v3.
 */
void buspirate_gpd_daemon_rescan(struct buspirate_gpd_daemon *daemon);

/* Releases the device held. */
void buspirate_gpd_daemon_close(struct buspirate_gpd_daemon *daemon);

/* The buspirate_gpd_handler of buspirate_gpd_server_serve() for a struct
 * buspirate_gpd_daemon. */
int buspirate_gpd_daemon_handle(void *context, int type,
				struct buspirate_gpd_reader *request,
				struct buspirate_gpd_wire *answer);

#endif /* BUSPIRATE_GPD_DAEMON_H */
