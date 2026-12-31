/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "view.h"

#include "bp.h"
#include "fixture.h"

#include <errno.h>

static struct buspirate_gpd_view_line lines[BUSPIRATE_GPD_VIEW_LINES];
static struct buspirate_gpd_state state;

static size_t view(int error)
{
	memset(lines, 0, sizeof(lines));
	return buspirate_gpd_view(&state, error, "/run/x.sock", lines);
}

/* Whether line i has the label and the text. */
static bool is(size_t i, const char *label, const char *text)
{
	if (strcmp(lines[i].label, label) != 0 ||
	    strcmp(lines[i].text, text) != 0) {
		fprintf(stderr, "line %zu: %s | %s\n", i, lines[i].label,
			lines[i].text);
		return false;
	}
	return true;
}

static void present(uint32_t mode)
{
	buspirate_gpd_state_init(&state);
	state.present = true;
	snprintf(state.path, sizeof(state.path), "/dev/ttyUSB0");
	snprintf(state.versions.hardware, sizeof(state.versions.hardware),
		 "Bus Pirate v3.5");
	snprintf(state.versions.firmware, sizeof(state.versions.firmware),
		 "Firmware v6.1 r1676");
	snprintf(state.versions.bootloader, sizeof(state.versions.bootloader),
		 "4.4");
	snprintf(state.versions.chip, sizeof(state.versions.chip),
		 "24FJ64GA002 B8");
	buspirate_gpd_state_enter(&state, mode);
}

static void test_no_daemon(void)
{
	buspirate_gpd_state_init(&state);
	CHECK(view(ENOENT) == 3);
	CHECK(is(0, "Daemon", "buspirate-daemon is not running"));
	CHECK(lines[0].alert && !lines[1].alert);
	CHECK(is(1, "Socket", "/run/x.sock"));
	CHECK(is(2, "Hint",
		 "start buspirate-daemon, or its service "
		 "buspirate-daemon.service"));
	CHECK(view(ECONNREFUSED) == 3);
	CHECK(view(EACCES) == 3);
	CHECK(is(0, "Daemon", "not allowed to talk to buspirate-daemon"));
	CHECK(is(2, "Hint",
		 "the socket is for the members of its group: join it, then "
		 "log in again"));
	CHECK(view(EPROTONOSUPPORT) == 2);
	CHECK(is(0, "Daemon", "buspirate-daemon is of another version"));
	/* The state of a daemon that is gone is not shown. */
	present(BUSPIRATE_GPD_MODE_HIZ);
	CHECK(view(ENOENT) == 3);
	CHECK(is(0, "Daemon", "buspirate-daemon is not running"));
}

static void test_no_device(void)
{
	buspirate_gpd_state_init(&state);
	CHECK(view(0) == 1);
	CHECK(is(0, "Device", "no Bus Pirate") && lines[0].alert);
	snprintf(state.note, sizeof(state.note),
		 "/dev/ttyUSB0: no Bus Pirate answered the probe");
	CHECK(view(0) == 2);
	CHECK(
	    is(1, "Daemon", "/dev/ttyUSB0: no Bus Pirate answered the probe"));
}

static void test_hiz(void)
{
	present(BUSPIRATE_GPD_MODE_HIZ);
	CHECK(view(0) == 4);
	CHECK(is(0, "Device", "Bus Pirate v3.5 on /dev/ttyUSB0"));
	CHECK(!lines[0].alert);
	CHECK(is(1, "Firmware",
		 "Firmware v6.1 r1676, bootloader 4.4, 24FJ64GA002 B8"));
	CHECK(is(2, "Mode", "HiZ"));
	CHECK(is(3, "Outputs", "power supplies off, pull-ups off"));
	state.power = state.measured = true;
	state.pins = BUSPIRATE_GPD_BP_PIN_AUX | BUSPIRATE_GPD_BP_PIN_MISO;
	state.volts = 3.296;
	CHECK(view(0) == 5);
	CHECK(is(3, "Outputs", "power supplies on, pull-ups off"));
	CHECK(is(4, "Pins",
		 "AUX high, MOSI low, CLK low, MISO high, CS low, probe 3.30 "
		 "V"));
	/* A firmware that did not say everything. */
	state.versions.firmware[0] = state.versions.bootloader[0] = '\0';
	state.versions.chip[0] = '\0';
	view(0);
	CHECK(is(1, "Firmware", "unknown"));
}

static void test_bus_modes(void)
{
	char text[256];

	present(BUSPIRATE_GPD_MODE_I2C);
	state.i2c_speed = 2;
	state.pullups = state.aux = true;
	/* What was measured in HiZ is not shown in a bus mode. */
	state.measured = true;
	CHECK(view(0) == 4);
	CHECK(is(2, "Mode", "I2C, 100 kHz"));
	CHECK(is(3, "Outputs",
		 "power supplies off, pull-ups on, AUX high, CS high"));

	present(BUSPIRATE_GPD_MODE_SPI);
	CHECK(view(0) == 4);
	CHECK(is(2, "Mode",
		 "SPI, 125 kHz, clock idle low, data out on the active to "
		 "idle edge, sampled at the middle, open drain outputs"));
	state.spi_speed = 7;
	state.spi_push_pull = state.spi_idle_high = state.spi_sample_end = true;
	state.spi_active_to_idle = false;
	buspirate_gpd_view_settings(&state, text, sizeof(text));
	CHECK(strcmp(text,
		     "8 MHz, clock idle high, data out on the idle to "
		     "active edge, sampled at the end, 3.3 V outputs") == 0);

	present(BUSPIRATE_GPD_MODE_UART);
	CHECK(view(0) == 5);
	CHECK(is(2, "Mode",
		 "UART, 300 bit/s, 8N, 1 stop bit, idle high, open drain "
		 "outputs"));
	CHECK(is(4, "Receive", "the bytes received are not read"));
	state.uart_baud = 115200;
	state.uart_format = 1;
	state.uart_two_stop = state.uart_inverted = state.uart_push_pull = true;
	state.monitor = true;
	view(0);
	CHECK(is(2, "Mode",
		 "UART, 115200 bit/s, 8E, 2 stop bits, idle low, 3.3 V "
		 "outputs"));
	CHECK(is(4, "Receive", "the bytes received are logged"));

	/* Values no daemon of this version sends. */
	present(BUSPIRATE_GPD_MODE_I2C);
	state.i2c_speed = 9;
	view(0);
	CHECK(is(2, "Mode", "I2C"));
	state.mode = 9;
	view(0);
	CHECK(is(2, "Mode", "?"));
}

int main(void)
{
	test_no_daemon();
	test_no_device();
	test_hiz();
	test_bus_modes();
	if (failures)
		return 1;
	puts("view tests passed");
	return 0;
}
