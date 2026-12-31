/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_SCAN_H
#define BUSPIRATE_GPD_SCAN_H

#include <stddef.h>

/* The most serial ports one scan gives. */
#define BUSPIRATE_GPD_SCAN_MAX 16

/* The USB identifiers of the FT232R of a Bus Pirate v3, which many other
 * adapters and devices share. */
#define BUSPIRATE_GPD_USB_VENDOR "0403"
#define BUSPIRATE_GPD_USB_PRODUCT "6001"

struct buspirate_gpd_port {
	char path[256]; /* "/dev/ttyUSB0" */
};

/*
 * Lists the USB serial ports (ttyUSB*) whose adapter has the identifiers
 * of an FT232R, sorted by path. Nothing is opened: the identifiers are read
 * in sysfs. root is prepended to /sys and to /dev; it is empty but in the
 * tests. Returns how many ports were written, at most cap.
 */
size_t buspirate_gpd_scan(const char *root, struct buspirate_gpd_port *ports,
			  size_t cap);

#endif /* BUSPIRATE_GPD_SCAN_H */
