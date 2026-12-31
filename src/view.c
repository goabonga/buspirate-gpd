/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "view.h"

#include "bp.h"
#include "client.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static struct buspirate_gpd_view_line *
add(struct buspirate_gpd_view_line *lines, size_t *count, const char *label,
    const char *fmt, ...) __attribute__((format(printf, 4, 5)));

static struct buspirate_gpd_view_line *
add(struct buspirate_gpd_view_line *lines, size_t *count, const char *label,
    const char *fmt, ...)
{
	struct buspirate_gpd_view_line *line = &lines[(*count)++];
	va_list args;

	snprintf(line->label, sizeof(line->label), "%s", label);
	va_start(args, fmt);
	vsnprintf(line->text, sizeof(line->text), fmt, args);
	va_end(args);
	line->alert = false;
	return line;
}

void buspirate_gpd_view_settings(const struct buspirate_gpd_state *s, char *out,
				 size_t cap)
{
	out[0] = '\0';
	if (s->mode == BUSPIRATE_GPD_MODE_I2C &&
	    s->i2c_speed < BUSPIRATE_GPD_BP_I2C_SPEEDS) {
		snprintf(out, cap, "%s",
			 buspirate_gpd_bp_i2c_speeds[s->i2c_speed]);
	} else if (s->mode == BUSPIRATE_GPD_MODE_SPI &&
		   s->spi_speed < BUSPIRATE_GPD_BP_SPI_SPEEDS) {
		snprintf(out, cap,
			 "%s, clock idle %s, data out on the %s edge, sampled "
			 "at the %s, %s outputs",
			 buspirate_gpd_bp_spi_speeds[s->spi_speed],
			 s->spi_idle_high ? "high" : "low",
			 s->spi_active_to_idle ? "active to idle"
					       : "idle to active",
			 s->spi_sample_end ? "end" : "middle",
			 s->spi_push_pull ? "3.3 V" : "open drain");
	} else if (s->mode == BUSPIRATE_GPD_MODE_UART &&
		   s->uart_format < BUSPIRATE_GPD_BP_UART_FORMATS) {
		snprintf(
		    out, cap,
		    "%u bit/s, %s, %s stop bit%s, idle %s, %s outputs",
		    s->uart_baud, buspirate_gpd_bp_uart_formats[s->uart_format],
		    s->uart_two_stop ? "2" : "1", s->uart_two_stop ? "s" : "",
		    s->uart_inverted ? "low" : "high",
		    s->uart_push_pull ? "3.3 V" : "open drain");
	}
}

static size_t absent(int error, const char *socket,
		     struct buspirate_gpd_view_line *lines)
{
	size_t count = 0;

	add(lines, &count, "Daemon", "%s", buspirate_gpd_client_error(error))
	    ->alert = true;
	add(lines, &count, "Socket", "%s", socket);
	if (error == ENOENT || error == ECONNREFUSED)
		add(lines, &count, "Hint",
		    "start buspirate-daemon, or its service "
		    "buspirate-daemon.service");
	else if (error == EACCES || error == EPERM)
		add(lines, &count, "Hint",
		    "the socket is for the members of its group: join it, "
		    "then log in again");
	return count;
}

static void pins(const struct buspirate_gpd_state *s, char *out, size_t cap)
{
	static const struct {
		const char *name;
		uint32_t bit;
	} order[] = {{"AUX", BUSPIRATE_GPD_BP_PIN_AUX},
		     {"MOSI", BUSPIRATE_GPD_BP_PIN_MOSI},
		     {"CLK", BUSPIRATE_GPD_BP_PIN_CLK},
		     {"MISO", BUSPIRATE_GPD_BP_PIN_MISO},
		     {"CS", BUSPIRATE_GPD_BP_PIN_CS}};
	size_t used = 0;

	for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
		int n =
		    snprintf(out + used, cap - used, "%s %s, ", order[i].name,
			     s->pins & order[i].bit ? "high" : "low");

		if (n < 0 || (size_t)n >= cap - used)
			return;
		used += (size_t)n;
	}
	snprintf(out + used, cap - used, "probe %.2f V", s->volts);
}

size_t buspirate_gpd_view(const struct buspirate_gpd_state *s, int error,
			  const char *socket,
			  struct buspirate_gpd_view_line *lines)
{
	char text[512];
	size_t count = 0;
	bool bus;

	if (error)
		return absent(error, socket, lines);
	if (!s->present) {
		add(lines, &count, "Device", "no Bus Pirate")->alert = true;
		if (s->note[0])
			add(lines, &count, "Daemon", "%s", s->note);
		return count;
	}
	add(lines, &count, "Device", "%s on %s", s->versions.hardware, s->path);
	add(lines, &count, "Firmware", "%s%s%s%s%s",
	    s->versions.firmware[0] ? s->versions.firmware : "unknown",
	    s->versions.bootloader[0] ? ", bootloader " : "",
	    s->versions.bootloader, s->versions.chip[0] ? ", " : "",
	    s->versions.chip);
	buspirate_gpd_view_settings(s, text, sizeof(text));
	add(lines, &count, "Mode", "%s%s%s", buspirate_gpd_mode_name(s->mode),
	    text[0] ? ", " : "", text);
	bus = s->mode != BUSPIRATE_GPD_MODE_HIZ;
	add(lines, &count, "Outputs", "power supplies %s, pull-ups %s%s%s%s%s",
	    s->power ? "on" : "off", s->pullups ? "on" : "off",
	    bus ? ", AUX " : "", bus ? (s->aux ? "high" : "low") : "",
	    bus ? ", CS " : "", bus ? (s->cs ? "high" : "low") : "");
	if (!bus && s->measured) {
		pins(s, text, sizeof(text));
		add(lines, &count, "Pins", "%s", text);
	}
	if (s->mode == BUSPIRATE_GPD_MODE_UART)
		add(lines, &count, "Receive", "%s",
		    s->monitor ? "the bytes received are logged"
			       : "the bytes received are not read");
	return count;
}
