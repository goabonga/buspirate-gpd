/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_DEVICE_H
#define BUSPIRATE_GPD_DEVICE_H

#include "state.h"

/*
 * The Bus Pirate v3 the daemon holds: its serial port, what is known of it
 * and the log of what was done with it.
 *
 * At most BUSPIRATE_GPD_DEVICE_WINDOW bytes are ever sent ahead of their
 * answers: the device reads its serial port without a buffer of its own
 * beyond the few bytes of its hardware.
 */
#define BUSPIRATE_GPD_DEVICE_WINDOW 4

/* The I2C addresses a scan asks, the reserved ones left out. */
#define BUSPIRATE_GPD_I2C_FIRST 0x08U
#define BUSPIRATE_GPD_I2C_LAST 0x77U

struct buspirate_gpd_device {
	int fd; /* the serial port, -1 without a device */
	struct buspirate_gpd_state state;
	struct buspirate_gpd_log log;
	/* When the pins were last measured, on the monotonic clock. */
	double measured_at;
	/* How long an answer, the answer to the probe and the text the
	 * device prints when it restarts are waited for, in milliseconds. */
	int reply_ms, probe_ms, banner_ms;
};

void buspirate_gpd_device_init(struct buspirate_gpd_device *device);

/*
 * Opens the serial port at path, asks whether a Bus Pirate v3 is there,
 * restarts it to read its versions and leaves it in HiZ, the supplies and
 * the pull-ups off. Until the device answered as a Bus Pirate, zero bytes
 * are all that is sent. False, with the reason in state.note, when the
 * port cannot be opened, does not answer or is not a Bus Pirate v3; the
 * port is closed then.
 */
bool buspirate_gpd_device_take(struct buspirate_gpd_device *device,
			       const char *path);

/* Leaves the device in its text terminal, restarted: HiZ, everything off;
 * then closes the port. */
void buspirate_gpd_device_release(struct buspirate_gpd_device *device);

/* Closes the port of a device that is gone, without writing to it; why
 * becomes the note of the state. */
void buspirate_gpd_device_lost(struct buspirate_gpd_device *device,
			       const char *why);

/* Runs an operation of a client (not BUSPIRATE_GPD_OP_PROBE, which is
 * about the ports, not the device) and says how it went. */
void buspirate_gpd_device_run(struct buspirate_gpd_device *device,
			      const struct buspirate_gpd_command *command,
			      struct buspirate_gpd_result *result);

/* In HiZ, reads the pins and the probe if the last measure is older than a
 * second. Nothing is switched. */
void buspirate_gpd_device_measure(struct buspirate_gpd_device *device);

/* Reads what the device sent unasked: the bytes of a monitored UART, or
 * the sign that it is gone. */
void buspirate_gpd_device_pump(struct buspirate_gpd_device *device);

#endif /* BUSPIRATE_GPD_DEVICE_H */
