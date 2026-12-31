/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_HELP_H
#define BUSPIRATE_GPD_HELP_H

#include <ctui/helpview.h>
#include <curses.h>
#include <stdbool.h>

/* The keyboard shortcuts dialog, opened with F1 or ?. */
typedef struct buspirate_gpd_help {
	ctui_helpview view;
	bool open;
} buspirate_gpd_help;

/* Opens the dialog, scrolled to the top. */
void buspirate_gpd_help_open(buspirate_gpd_help *help);

/* Feeds a key to the open dialog: F1, Esc, Enter, q, ? and Ctrl-C close it,
 * the others scroll it. */
void buspirate_gpd_help_key(buspirate_gpd_help *help, int key, int lines,
			    int cols);

/* Feeds a mouse event at screen cell (y, x): a left press on the close
 * button closes the dialog, the wheel scrolls it. */
void buspirate_gpd_help_mouse(buspirate_gpd_help *help, int y, int x,
			      mmask_t bstate, int lines, int cols);

void buspirate_gpd_help_draw(const buspirate_gpd_help *help);

#endif /* BUSPIRATE_GPD_HELP_H */
