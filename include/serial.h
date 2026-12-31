/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_SERIAL_H
#define BUSPIRATE_GPD_SERIAL_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

/*
 * Opens the serial port at path for this process alone, raw, at 115200
 * bits per second, 8 data bits, no parity, 1 stop bit and no flow control:
 * what the Bus Pirate v3 speaks. Returns the descriptor, or a negative
 * errno value: EBUSY when another program holds the port, ENOTTY when path
 * is no terminal.
 */
int buspirate_gpd_serial_open(const char *path);

/* Writes every byte. Returns 0 or an errno value. */
int buspirate_gpd_serial_write(int fd, const uint8_t *data, size_t size);

/*
 * Reads up to size bytes, giving up timeout_ms after the call. Returns how
 * many were read, less than size on a timeout, or a negative errno value
 * when the port is gone.
 */
ssize_t buspirate_gpd_serial_read(int fd, uint8_t *data, size_t size,
				  int timeout_ms);

/* Forgets the bytes received and not read yet. */
void buspirate_gpd_serial_flush(int fd);

void buspirate_gpd_serial_close(int fd);

/* Seconds on the monotonic clock, and since the epoch. */
double buspirate_gpd_monotonic(void);
double buspirate_gpd_realtime(void);

#endif /* BUSPIRATE_GPD_SERIAL_H */
