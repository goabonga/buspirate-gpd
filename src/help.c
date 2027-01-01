/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "help.h"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static const buspirate_gpd_config *bound;
static buspirate_gpd_config defaults;
static ctui_help_entry general[3];
static ctui_help_entry log_keys[8];
static ctui_help_entry device_keys[13];
static const ctui_help_group groups[] = {
    {"General", general, COUNT(general)},
    {"Device", device_keys, COUNT(device_keys)},
    {"Log", log_keys, COUNT(log_keys)},
};

static ctui_help_entry entry(const buspirate_gpd_config *c,
			     buspirate_gpd_action action, const char *text)
{
	return (ctui_help_entry){c->bindings[action].label, text};
}

/* The bound configuration, or the defaults. */
static const buspirate_gpd_config *config(void)
{
	if (bound)
		return bound;
	if (!defaults.bindings[BUSPIRATE_GPD_ACT_QUIT].count)
		buspirate_gpd_config_default(&defaults);
	return &defaults;
}

void buspirate_gpd_help_bind(const buspirate_gpd_config *c)
{
	bound = c;
}

void buspirate_gpd_help_open(buspirate_gpd_help *help)
{
	const buspirate_gpd_config *c = config();

	general[0] =
	    (ctui_help_entry){c->bindings[BUSPIRATE_GPD_ACT_HELP].label,
			      "Show the keyboard shortcuts"};
	general[1] = (ctui_help_entry){"Esc", "Close the shortcuts"};
	general[2] = (ctui_help_entry){
	    c->bindings[BUSPIRATE_GPD_ACT_QUIT].label, "Quit"};
	device_keys[0] =
	    entry(c, BUSPIRATE_GPD_ACT_MODE_HIZ, "HiZ mode, everything off");
	device_keys[1] = entry(c, BUSPIRATE_GPD_ACT_MODE_SPI, "SPI mode");
	device_keys[2] = entry(c, BUSPIRATE_GPD_ACT_MODE_I2C, "I2C mode");
	device_keys[3] = entry(c, BUSPIRATE_GPD_ACT_MODE_UART, "UART mode");
	device_keys[4] =
	    entry(c, BUSPIRATE_GPD_ACT_POWER, "Switch the power supplies");
	device_keys[5] =
	    entry(c, BUSPIRATE_GPD_ACT_PULLUPS, "Switch the pull-ups");
	device_keys[6] =
	    entry(c, BUSPIRATE_GPD_ACT_AUX, "Drive AUX high or low");
	device_keys[7] = entry(c, BUSPIRATE_GPD_ACT_CS, "Drive CS high or low");
	device_keys[8] =
	    entry(c, BUSPIRATE_GPD_ACT_PROBE, "Look for a Bus Pirate again");
	device_keys[9] = entry(c, BUSPIRATE_GPD_ACT_CONFIGURE,
			       "Change the settings of the mode");
	device_keys[10] = entry(c, BUSPIRATE_GPD_ACT_SCAN, "Scan the I2C bus");
	device_keys[11] =
	    entry(c, BUSPIRATE_GPD_ACT_MONITOR, "Monitor the UART, or stop");
	device_keys[12] = entry(c, BUSPIRATE_GPD_ACT_TRANSFER,
				"Write and read bytes on the bus");
	log_keys[0] = entry(c, BUSPIRATE_GPD_ACT_UP, "Scroll the log up");
	log_keys[1] = entry(c, BUSPIRATE_GPD_ACT_DOWN, "Scroll the log down");
	log_keys[2] = entry(c, BUSPIRATE_GPD_ACT_PAGE_UP, "Scroll a page up");
	log_keys[3] =
	    entry(c, BUSPIRATE_GPD_ACT_PAGE_DOWN, "Scroll a page down");
	log_keys[4] = entry(c, BUSPIRATE_GPD_ACT_TOP, "Go to the oldest line");
	log_keys[5] = entry(c, BUSPIRATE_GPD_ACT_BOTTOM,
			    "Go to the newest line and follow the log");
	log_keys[6] = entry(c, BUSPIRATE_GPD_ACT_FOLLOW,
			    "Follow the log, or stop following it");
	log_keys[7] = entry(c, BUSPIRATE_GPD_ACT_CLEAR, "Clear the log");
	ctui_helpview_init(&help->view, groups, COUNT(groups));
	help->view.title = "Keyboard shortcuts";
	help->open = true;
}

void buspirate_gpd_help_key(buspirate_gpd_help *help, int key, int lines,
			    int cols)
{
	if (!help->open)
		return;
	if (buspirate_gpd_config_action(config(), key) ==
		BUSPIRATE_GPD_ACT_HELP ||
	    ctui_helpview_key(&help->view, key, lines, cols) !=
		CTUI_DIALOG_OPEN)
		help->open = false;
}

void buspirate_gpd_help_mouse(buspirate_gpd_help *help, int y, int x,
			      mmask_t bstate, int lines, int cols)
{
	if (!help->open)
		return;
	if (bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) {
		if (ctui_helpview_click(&help->view, lines, cols, y, x) !=
		    CTUI_DIALOG_OPEN)
			help->open = false;
	} else if (bstate & BUTTON4_PRESSED) {
		ctui_helpview_wheel(&help->view, lines, cols, -1);
	} else if (bstate & BUTTON5_PRESSED) {
		ctui_helpview_wheel(&help->view, lines, cols, 1);
	}
}

void buspirate_gpd_help_draw(const buspirate_gpd_help *help)
{
	if (help->open)
		ctui_helpview_draw(&help->view);
}
