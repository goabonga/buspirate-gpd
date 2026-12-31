/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "bp.h"

#include <stdio.h>
#include <string.h>

/* The instruction clock of the device, in hertz. */
#define FCY 16000000UL

const char *const buspirate_gpd_bp_i2c_speeds[BUSPIRATE_GPD_BP_I2C_SPEEDS] = {
    "5 kHz", "50 kHz", "100 kHz", "400 kHz"};

const char *const buspirate_gpd_bp_spi_speeds[BUSPIRATE_GPD_BP_SPI_SPEEDS] = {
    "30 kHz", "125 kHz", "250 kHz", "1 MHz",
    "2 MHz",  "2.6 MHz", "4 MHz",   "8 MHz"};

const char *const buspirate_gpd_bp_uart_formats[BUSPIRATE_GPD_BP_UART_FORMATS] =
    {"8N", "8E", "8O", "9N"};

const char *buspirate_gpd_mode_name(unsigned mode)
{
	static const char *const names[BUSPIRATE_GPD_MODE_COUNT] = {
	    "HiZ", "SPI", "I2C", "UART"};

	return mode < BUSPIRATE_GPD_MODE_COUNT ? names[mode] : "?";
}

uint8_t buspirate_gpd_bp_enter(unsigned mode)
{
	/* The modes are numbered as their commands. */
	return mode < BUSPIRATE_GPD_MODE_COUNT ? (uint8_t)mode : 0;
}

const char *buspirate_gpd_bp_signature(unsigned mode)
{
	static const char *const signatures[BUSPIRATE_GPD_MODE_COUNT] = {
	    "BBIO1", "SPI1", "I2C1", "ART1"};

	return mode < BUSPIRATE_GPD_MODE_COUNT ? signatures[mode] : "";
}

uint8_t buspirate_gpd_bp_read_pins(void)
{
	return 0x40U | BUSPIRATE_GPD_BP_PINS;
}

uint8_t buspirate_gpd_bp_supplies(bool power, bool pullups)
{
	return (uint8_t)(0x80U | (power ? 0x40U : 0U) | (pullups ? 0x20U : 0U));
}

double buspirate_gpd_bp_volts(uint8_t high, uint8_t low)
{
	unsigned raw = ((unsigned)high << 8U | low) & 0x3ffU;

	/* Ten bits of 3.3 V behind a divider by two. */
	return raw * 6.6 / 1024.0;
}

uint8_t buspirate_gpd_bp_peripherals(bool power, bool pullups, bool aux,
				     bool cs)
{
	return (uint8_t)(0x40U | (power ? 8U : 0U) | (pullups ? 4U : 0U) |
			 (aux ? 2U : 0U) | (cs ? 1U : 0U));
}

uint8_t buspirate_gpd_bp_bulk(size_t count)
{
	if (count < 1)
		count = 1;
	if (count > BUSPIRATE_GPD_BP_BULK_MAX)
		count = BUSPIRATE_GPD_BP_BULK_MAX;
	return (uint8_t)(0x10U | (count - 1));
}

uint8_t buspirate_gpd_bp_i2c_speed(unsigned speed)
{
	return (uint8_t)(0x60U | (speed & 3U));
}

uint8_t buspirate_gpd_bp_spi_speed(unsigned speed)
{
	return (uint8_t)(0x60U | (speed & 7U));
}

uint8_t buspirate_gpd_bp_spi_config(bool push_pull, bool idle_high,
				    bool active_to_idle, bool sample_end)
{
	return (uint8_t)(0x80U | (push_pull ? 8U : 0U) | (idle_high ? 4U : 0U) |
			 (active_to_idle ? 2U : 0U) | (sample_end ? 1U : 0U));
}

uint16_t buspirate_gpd_bp_uart_divisor(unsigned baud)
{
	if (baud < BUSPIRATE_GPD_BP_UART_BAUD_MIN ||
	    baud > BUSPIRATE_GPD_BP_UART_BAUD_MAX)
		return 0;
	/* The speed is FCY / (4 * (divisor + 1)), rounded to the nearest. */
	return (uint16_t)((FCY + 2UL * baud) / (4UL * baud) - 1);
}

uint8_t buspirate_gpd_bp_uart_config(bool push_pull, unsigned format,
				     bool two_stop, bool inverted)
{
	return (uint8_t)(0x80U | (push_pull ? 0x10U : 0U) |
			 ((format & 3U) << 2U) | (two_stop ? 2U : 0U) |
			 (inverted ? 1U : 0U));
}

/* Copies the bytes [from, to) without the spaces around them. */
static void keep(char *out, size_t cap, const char *from, const char *to)
{
	size_t length;

	while (from < to && *from == ' ')
		from++;
	while (to > from && to[-1] == ' ')
		to--;
	length = (size_t)(to - from);
	if (length >= cap)
		length = cap - 1;
	memcpy(out, from, length);
	out[length] = '\0';
}

/* The first of the needles found in [from, to), or to. */
static const char *first_of(const char *from, const char *to,
			    const char *const *needles, size_t count)
{
	const char *best = to;

	for (size_t i = 0; i < count; i++) {
		const char *at = memmem(from, (size_t)(to - from), needles[i],
					strlen(needles[i]));

		if (at && at < best)
			best = at;
	}
	return best;
}

static void read_line(const char *line, const char *end,
		      struct buspirate_gpd_versions *out)
{
	static const char *const firmware_ends[] = {" Bootloader v", " - ",
						    " ["};
	static const char *const word_ends[] = {" ", "\t"};
	size_t length = (size_t)(end - line);
	const char *at;

	at = memmem(line, length, "Bus Pirate v", 12);
	if (at && !out->hardware[0])
		keep(out->hardware, sizeof(out->hardware), at, end);
	at = memmem(line, length, "Firmware v", 10);
	if (at && !out->firmware[0])
		keep(out->firmware, sizeof(out->firmware), line,
		     first_of(at, end, firmware_ends, 3));
	at = memmem(line, length, "Bootloader v", 12);
	if (at && !out->bootloader[0])
		keep(out->bootloader, sizeof(out->bootloader), at + 12,
		     first_of(at + 12, end, word_ends, 2));
	at = memmem(line, length, "DEVID:", 6);
	if (at && !out->chip[0]) {
		const char *open = memchr(at, '(', (size_t)(end - at));
		const char *close =
		    open ? memchr(open, ')', (size_t)(end - open)) : NULL;

		if (close)
			keep(out->chip, sizeof(out->chip), open + 1, close);
		else
			keep(out->chip, sizeof(out->chip), at, end);
	}
}

bool buspirate_gpd_bp_versions(const char *text, size_t length,
			       struct buspirate_gpd_versions *out)
{
	const char *end = text + length;

	memset(out, 0, sizeof(*out));
	while (text < end) {
		const char *stop = text;

		/* A line ends at anything that is not printable. */
		while (stop < end && *stop >= ' ' && *stop <= '~')
			stop++;
		read_line(text, stop, out);
		text = stop + 1;
	}
	return out->hardware[0] != '\0';
}

bool buspirate_gpd_bp_supported(const char *hardware)
{
	return strncmp(hardware, "Bus Pirate v3", 13) == 0;
}
