/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_CONFIG_H
#define BUSPIRATE_GPD_CONFIG_H

#include <ctui/theme.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#define BUSPIRATE_GPD_BINDING_KEYS 4

typedef enum buspirate_gpd_action {
	BUSPIRATE_GPD_ACT_HELP,
	BUSPIRATE_GPD_ACT_QUIT,
	BUSPIRATE_GPD_ACT_UP,
	BUSPIRATE_GPD_ACT_DOWN,
	BUSPIRATE_GPD_ACT_PAGE_UP,
	BUSPIRATE_GPD_ACT_PAGE_DOWN,
	BUSPIRATE_GPD_ACT_TOP,
	BUSPIRATE_GPD_ACT_BOTTOM,
	BUSPIRATE_GPD_ACT_MODE_HIZ,
	BUSPIRATE_GPD_ACT_MODE_SPI,
	BUSPIRATE_GPD_ACT_MODE_I2C,
	BUSPIRATE_GPD_ACT_MODE_UART,
	BUSPIRATE_GPD_ACT_POWER,
	BUSPIRATE_GPD_ACT_PULLUPS,
	BUSPIRATE_GPD_ACT_AUX,
	BUSPIRATE_GPD_ACT_CS,
	BUSPIRATE_GPD_ACT_PROBE,
	BUSPIRATE_GPD_ACT_CONFIGURE,
	BUSPIRATE_GPD_ACT_SCAN,
	BUSPIRATE_GPD_ACT_MONITOR,
	BUSPIRATE_GPD_ACT_TRANSFER,
	BUSPIRATE_GPD_ACT_FOLLOW,
	BUSPIRATE_GPD_ACT_CLEAR,
	BUSPIRATE_GPD_ACT_COUNT
} buspirate_gpd_action;

typedef struct buspirate_gpd_binding {
	int keys[BUSPIRATE_GPD_BINDING_KEYS];
	size_t count;
	char label[128]; /* "F1 / ?", or "Disabled" */
} buspirate_gpd_binding;

typedef struct buspirate_gpd_config {
	buspirate_gpd_binding bindings[BUSPIRATE_GPD_ACT_COUNT];
	ctui_palette palette;
	ctui_style style;
	int foreground, background;
	char path[4096]; /* the file that was read, empty for the defaults */
} buspirate_gpd_config;

void buspirate_gpd_config_default(buspirate_gpd_config *config);

/*
 * The defaults, overridden by $XDG_CONFIG_HOME/buspirate-gpd/config.toml (or
 * ~/.config/buspirate-gpd/config.toml) when it exists. False with a message in
 * error when the file cannot be read or is invalid.
 */
bool buspirate_gpd_config_load(buspirate_gpd_config *config, char *error,
			       size_t cap);

/* The action bound to key, or BUSPIRATE_GPD_ACT_COUNT. */
buspirate_gpd_action
buspirate_gpd_config_action(const buspirate_gpd_config *config, int key);

/* The key code of a shortcut name ("Ctrl+Q", "F1", "PageUp", "q"), or -1. */
int buspirate_gpd_config_key(const char *name);

/* Installs the palette and the colours; call after newterm(). */
void buspirate_gpd_config_apply(buspirate_gpd_config *config);

/* Writes the default configuration as TOML. */
void buspirate_gpd_config_dump(FILE *out);

#endif /* BUSPIRATE_GPD_CONFIG_H */
