/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_REQUEST_H
#define BUSPIRATE_GPD_REQUEST_H

#include "state.h"

#include <ctui/form.h>
#include <curses.h>
#include <stdbool.h>

#define BUSPIRATE_GPD_REQUEST_FIELDS 5
#define BUSPIRATE_GPD_REQUEST_TEXT 1024

enum buspirate_gpd_request_kind {
	BUSPIRATE_GPD_REQUEST_NONE = 0, /* the dialog is closed */
	BUSPIRATE_GPD_REQUEST_CONFIGURE,
	BUSPIRATE_GPD_REQUEST_TRANSFER
};

enum buspirate_gpd_request_event {
	BUSPIRATE_GPD_REQUEST_OPEN = 0, /* still open */
	BUSPIRATE_GPD_REQUEST_CLOSED,	/* closed without a request */
	BUSPIRATE_GPD_REQUEST_READY	/* closed, the request filled in */
};

/* A dialog in which an operation of the device is filled in. */
typedef struct buspirate_gpd_request {
	enum buspirate_gpd_request_kind kind;
	uint32_t mode; /* the mode the dialog was opened for */
	const char *title;
	ctui_field fields[BUSPIRATE_GPD_REQUEST_FIELDS];
	size_t count;
	ctui_form form;
	/* What is typed in the text fields: the speed of the UART, then the
	 * address, the bytes to write and the count to read of a transfer,
	 * which are kept from one transfer to the next. */
	char text[BUSPIRATE_GPD_REQUEST_FIELDS][BUSPIRATE_GPD_REQUEST_TEXT];
	/* Why the request cannot be made of what was filled in. */
	char error[160];
} buspirate_gpd_request;

/* Opens the dialog on the settings of the mode of the device. False, with
 * the reason in error, when there is none to configure. */
bool buspirate_gpd_request_configure(buspirate_gpd_request *request,
				     const struct buspirate_gpd_state *state,
				     char *error, size_t cap);

/* Opens the dialog on the bytes to write to and to read from the bus of
 * the mode. False, with the reason in error, when the mode has no bus. */
bool buspirate_gpd_request_transfer(buspirate_gpd_request *request,
				    const struct buspirate_gpd_state *state,
				    char *error, size_t cap);

/*
 * Feeds a key to the open dialog: Esc closes it, Enter makes the request
 * when what was filled in is valid and says what is wrong otherwise; the
 * other keys are those of a ctui form.
 */
enum buspirate_gpd_request_event
buspirate_gpd_request_key(buspirate_gpd_request *request, int key,
			  struct buspirate_gpd_command *out);

/* Feeds a mouse event at screen cell (y, x): a left press on the close
 * button closes the dialog, one on a field acts on it. */
enum buspirate_gpd_request_event
buspirate_gpd_request_mouse(buspirate_gpd_request *request, int y, int x,
			    mmask_t bstate, int lines, int cols,
			    struct buspirate_gpd_command *out);

/* Where the dialog goes on a lines x cols screen; false when it does not
 * fit. */
bool buspirate_gpd_request_box(const buspirate_gpd_request *request, int lines,
			       int cols, ctui_rect *box);

void buspirate_gpd_request_draw(const buspirate_gpd_request *request, int lines,
				int cols);

#endif /* BUSPIRATE_GPD_REQUEST_H */
