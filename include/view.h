/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_VIEW_H
#define BUSPIRATE_GPD_VIEW_H

#include "state.h"

#include <stdbool.h>
#include <stddef.h>

#define BUSPIRATE_GPD_VIEW_LINES 6

/* A line of the page: what it is about, and what there is to say. */
struct buspirate_gpd_view_line {
	char label[12];
	char text[640];
	bool alert; /* something is missing or wrong */
};

/*
 * What the interface says of the device: the state the daemon gave, or why
 * there is none when error is the errno value of the request to the daemon
 * listening on socket. Returns the number of lines, at most
 * BUSPIRATE_GPD_VIEW_LINES.
 */
size_t buspirate_gpd_view(const struct buspirate_gpd_state *state, int error,
			  const char *socket,
			  struct buspirate_gpd_view_line *lines);

/* The settings of the mode of the device: "100 kHz" for I2C. Empty in HiZ. */
void buspirate_gpd_view_settings(const struct buspirate_gpd_state *state,
				 char *out, size_t cap);

#endif /* BUSPIRATE_GPD_VIEW_H */
