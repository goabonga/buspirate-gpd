/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_TEST_SIM_H
#define BUSPIRATE_GPD_TEST_SIM_H

/*
 * A simulated Bus Pirate v3 on a pseudo-terminal: its text terminal as far
 * as the versions go, its binary mode and the SPI, I2C and UART modes, as
 * the firmware answers them. A thread plays the device; the test reads
 * what it was sent and how it was left.
 *
 * On the I2C bus: a memory at 0x50 (a first written byte is its pointer)
 * and a device at 0x68 that acknowledges two bytes after its address and
 * no more. On the SPI bus: 0x9f after the chip select is answered ef 40
 * 18, any other byte with its complement. On the UART: what the test
 * feeds with sim_uart_receive().
 */

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SIM_UNUSED __attribute__((unused))

/* What is plugged in. */
enum sim_kind {
	SIM_V3,	       /* a Bus Pirate v3.5 with the stock firmware */
	SIM_COMMUNITY, /* the same with the community firmware */
	SIM_QUIET,     /* prints its versions when asked only */
	SIM_NAMELESS,  /* never prints its versions */
	SIM_V4,	       /* says it is a Bus Pirate v4 */
	SIM_SILENT,    /* another device: never answers */
	SIM_GARBAGE,   /* another device: answers every byte with 0x55 */
	SIM_KIND_COUNT
};

enum sim_mode { SIM_TEXT, SIM_BBIO, SIM_SPI, SIM_I2C, SIM_UART };

// NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding)
struct sim {
	int master, wake[2];
	char slave[128];
	pthread_t thread;
	pthread_mutex_t lock;
	enum sim_kind kind;
	enum sim_mode mode;

	/* Everything received, and how many of those bytes were not zero
	 * while the device was in its text terminal. */
	uint8_t received[16384];
	size_t received_count;
	/* Bytes to swallow without an answer; -1 swallows for ever. */
	int deaf;

	int zeros;	 /* text terminal: zero bytes in a row */
	char line[16];	 /* text terminal: the command being typed */
	int pending;	 /* bytes a command still waits for */
	uint8_t command; /* the command waiting for them */
	int restarts;	 /* restarts asked from the binary mode */
	bool bridged;	 /* the UART bridge was asked: never to happen */

	bool power, pullups, aux, cs;
	uint8_t pins; /* the levels answered in the binary mode */
	unsigned adc; /* the measure of the probe, ten bits */
	uint8_t speed, config;

	/* I2C */
	bool addressing; /* the next written byte is an address */
	uint8_t address; /* the address byte in use, 0 when none answered */
	int written;	 /* data bytes since the address */
	uint8_t memory[256], pointer;
	int starts, stops;

	/* SPI */
	bool jedec;
	int jedec_at;
	int selects;

	/* UART */
	bool echo;
	unsigned divisor;
	uint8_t sent[1024];
	size_t sent_count;
};

static void sim_reply(struct sim *sim, const void *data, size_t size)
{
	if (sim->kind != SIM_SILENT && write(sim->master, data, size) < 0)
		perror("sim");
}

static void sim_text(struct sim *sim, const char *text)
{
	sim_reply(sim, text, strlen(text));
}

static void sim_byte(struct sim *sim, unsigned value)
{
	uint8_t byte = (uint8_t)value;

	sim_reply(sim, &byte, 1);
}

static void sim_off(struct sim *sim)
{
	sim->power = sim->pullups = sim->aux = sim->cs = false;
	sim->echo = false;
	sim->pending = 0;
	sim->address = 0;
	sim->addressing = false;
}

static void sim_versions(struct sim *sim)
{
	switch (sim->kind) {
	case SIM_NAMELESS:
		sim_text(sim, "Firmware v0.0\r\n");
		break;
	case SIM_V4:
		sim_text(sim, "Bus Pirate v4\r\nFirmware v6.3-beta1 r2151 \r\n"
			      "DEVID:0x1019 REVID:0x0004 (24FJ256GB106 A5)\r\n"
			      "http://dangerousprototypes.com\r\n");
		break;
	case SIM_COMMUNITY:
		sim_text(sim, "Bus Pirate v3.5\r\nCommunity Firmware v7.1 - "
			      "goo.gl/gCzQnW [HiZ 1-WIRE UART I2C SPI 2WIRE "
			      "3WIRE KEYB LCD PIC DIO] Bootloader v4.5\r\n"
			      "DEVID:0x0447 REVID:0x3046 (24FJ64GA00 2 B8)\r\n"
			      "http://dangerousprototypes.com\r\n");
		break;
	default:
		sim_text(sim, "Bus Pirate v3.5\r\n"
			      "Firmware v6.1 r1676  Bootloader v4.4\r\n"
			      "DEVID:0x0447 REVID:0x3046 (24FJ64GA002 B8)\r\n"
			      "http://dangerousprototypes.com\r\n");
		break;
	}
}

/* The device starts: its text terminal, everything off. */
static void sim_restart(struct sim *sim)
{
	sim->mode = SIM_TEXT;
	sim->zeros = 0;
	sim->line[0] = '\0';
	sim_off(sim);
	if (sim->kind != SIM_QUIET) {
		sim_text(sim, "\r\n");
		sim_versions(sim);
	}
	sim_text(sim, "HiZ>");
}

static void sim_text_byte(struct sim *sim, uint8_t byte)
{
	size_t used = strlen(sim->line);

	if (byte == 0) {
		if (++sim->zeros == 20) {
			sim->mode = SIM_BBIO;
			sim_off(sim);
			sim_text(sim, "BBIO1");
		}
	} else if (byte == '\r' || byte == '\n') {
		sim_text(sim, "\r\n");
		if (strcmp(sim->line, "i") == 0)
			sim_versions(sim);
		sim->line[0] = '\0';
		sim_text(sim, "HiZ>");
	} else if (byte >= ' ' && byte <= '~' && used + 1 < sizeof(sim->line)) {
		sim->line[used] = (char)byte;
		sim->line[used + 1] = '\0';
		sim_byte(sim, byte);
	}
}

static void sim_peripherals(struct sim *sim, uint8_t byte)
{
	sim->power = byte & 8U;
	sim->pullups = byte & 4U;
	sim->aux = byte & 2U;
	sim->cs = byte & 1U;
	sim_byte(sim, 1);
}

static void sim_bbio_byte(struct sim *sim, uint8_t byte)
{
	if (byte == 0x00) {
		sim_text(sim, "BBIO1");
	} else if (byte >= 0x01 && byte <= 0x03) {
		static const char *const names[] = {"SPI1", "I2C1", "ART1"};

		sim_off(sim);
		sim->mode = (enum sim_mode)(SIM_SPI + byte - 1);
		sim->speed = sim->config = 0;
		sim_text(sim, names[byte - 1]);
	} else if (byte == 0x0f) {
		sim_byte(sim, 1);
		sim->restarts++;
		sim_restart(sim);
	} else if (byte == 0x14) {
		sim_byte(sim, sim->adc >> 8U);
		sim_byte(sim, sim->adc & 0xffU);
	} else if ((byte & 0xe0U) == 0x40U) {
		sim_byte(sim, 0x40U | sim->pins);
	} else if (byte & 0x80U) {
		sim->power = byte & 0x40U;
		sim->pullups = byte & 0x20U;
		sim_byte(sim, (byte & 0xe0U) | sim->pins);
	} else {
		sim_byte(sim, 0);
	}
}

/* A zero byte leaves a bus mode; true when the byte was that. */
static bool sim_leave(struct sim *sim, uint8_t byte, const char *name)
{
	if (byte == 0x00) {
		sim->mode = SIM_BBIO;
		sim_off(sim);
		sim_text(sim, "BBIO1");
		return true;
	}
	if (byte == 0x01) {
		sim_text(sim, name);
		return true;
	}
	return false;
}

static void sim_spi_byte(struct sim *sim, uint8_t byte)
{
	if (sim->pending) {
		static const uint8_t id[] = {0xef, 0x40, 0x18};

		sim->pending--;
		if (sim->jedec && sim->jedec_at < 3) {
			sim_byte(sim, id[sim->jedec_at++]);
		} else if (!sim->jedec && sim->jedec_at == 0 && byte == 0x9f) {
			sim->jedec = true;
			sim_byte(sim, 0);
		} else {
			sim->jedec_at = 3;
			sim_byte(sim, (uint8_t)~byte);
		}
		return;
	}
	if (sim_leave(sim, byte, "SPI1"))
		return;
	if (byte == 0x02 || byte == 0x03) {
		sim->cs = byte == 0x03;
		sim->selects += byte == 0x02;
		sim->jedec = false;
		sim->jedec_at = 0;
		sim_byte(sim, 1);
	} else if ((byte & 0xf0U) == 0x10U) {
		sim->pending = (int)(byte & 0x0fU) + 1;
		sim_byte(sim, 1);
	} else if ((byte & 0xf0U) == 0x40U) {
		sim_peripherals(sim, byte);
	} else if ((byte & 0xf8U) == 0x60U) {
		sim->speed = byte & 7U;
		sim_byte(sim, 1);
	} else if ((byte & 0xf0U) == 0x80U) {
		sim->config = byte & 0x0fU;
		sim_byte(sim, 1);
	} else {
		sim_byte(sim, 0);
	}
}

/* A byte written on the I2C bus; answers 0 when acknowledged, 1 when not. */
static void sim_i2c_written(struct sim *sim, uint8_t byte)
{
	bool ack = false;

	if (sim->addressing) {
		sim->addressing = false;
		ack = (byte >> 1U) == 0x50 || (byte >> 1U) == 0x68;
		sim->address = ack ? byte : 0;
		sim->written = 0;
	} else if (sim->address == (0x50U << 1U)) {
		ack = true;
		if (sim->written++ == 0)
			sim->pointer = byte;
		else
			sim->memory[sim->pointer++] = byte;
	} else if (sim->address == (0x68U << 1U)) {
		ack = sim->written++ < 2;
	}
	sim_byte(sim, ack ? 0 : 1);
}

static void sim_i2c_byte(struct sim *sim, uint8_t byte)
{
	if (sim->pending) {
		sim->pending--;
		sim_i2c_written(sim, byte);
		return;
	}
	if (sim_leave(sim, byte, "I2C1"))
		return;
	if (byte == 0x02) {
		sim->addressing = true;
		sim->starts++;
		sim_byte(sim, 1);
	} else if (byte == 0x03) {
		sim->address = 0;
		sim->addressing = false;
		sim->stops++;
		sim_byte(sim, 1);
	} else if (byte == 0x04) {
		sim_byte(sim, sim->address == (0x50U << 1U | 1U)
				  ? sim->memory[sim->pointer++]
				  : 0xff);
	} else if (byte == 0x06 || byte == 0x07) {
		sim_byte(sim, 1);
	} else if ((byte & 0xf0U) == 0x10U) {
		sim->pending = (int)(byte & 0x0fU) + 1;
		sim_byte(sim, 1);
	} else if ((byte & 0xf0U) == 0x40U) {
		sim_peripherals(sim, byte);
	} else if ((byte & 0xfcU) == 0x60U) {
		sim->speed = byte & 3U;
		sim_byte(sim, 1);
	} else {
		sim_byte(sim, 0);
	}
}

static void sim_uart_byte(struct sim *sim, uint8_t byte)
{
	if (sim->pending && sim->command == 0x07) {
		sim->divisor = sim->divisor << 8U | byte;
		sim->pending--;
		sim_byte(sim, 1);
		return;
	}
	if (sim->pending) {
		sim->pending--;
		if (sim->sent_count < sizeof(sim->sent))
			sim->sent[sim->sent_count++] = byte;
		sim_byte(sim, 1);
		return;
	}
	if (sim_leave(sim, byte, "ART1"))
		return;
	sim->command = byte;
	if (byte == 0x02 || byte == 0x03) {
		sim->echo = byte == 0x02;
		sim_byte(sim, 1);
	} else if (byte == 0x07) {
		sim->divisor = 0;
		sim->pending = 2;
		sim_byte(sim, 1);
	} else if (byte == 0x0f) {
		sim->bridged = true;
		sim_byte(sim, 1);
	} else if ((byte & 0xf0U) == 0x10U) {
		sim->pending = (int)(byte & 0x0fU) + 1;
		sim_byte(sim, 1);
	} else if ((byte & 0xf0U) == 0x40U) {
		sim_peripherals(sim, byte);
	} else if ((byte & 0xe0U) == 0x80U) {
		sim->config = byte & 0x1fU;
		sim_byte(sim, 1);
	} else {
		sim_byte(sim, 0);
	}
}

static void sim_received(struct sim *sim, uint8_t byte)
{
	if (sim->received_count < sizeof(sim->received))
		sim->received[sim->received_count++] = byte;
	if (sim->deaf) {
		if (sim->deaf > 0)
			sim->deaf--;
		return;
	}
	if (sim->kind == SIM_SILENT)
		return;
	if (sim->kind == SIM_GARBAGE) {
		sim_byte(sim, 0x55);
		return;
	}
	switch (sim->mode) {
	case SIM_TEXT:
		sim_text_byte(sim, byte);
		break;
	case SIM_BBIO:
		sim_bbio_byte(sim, byte);
		break;
	case SIM_SPI:
		sim_spi_byte(sim, byte);
		break;
	case SIM_I2C:
		sim_i2c_byte(sim, byte);
		break;
	case SIM_UART:
		sim_uart_byte(sim, byte);
		break;
	}
}

static void *sim_run(void *context)
{
	struct sim *sim = context;

	for (;;) {
		struct pollfd waiting[2] = {
		    {.fd = sim->master, .events = POLLIN},
		    {.fd = sim->wake[0], .events = POLLIN},
		};
		uint8_t data[256];
		ssize_t got;

		if (poll(waiting, 2, -1) < 0)
			continue;
		if (waiting[1].revents)
			return NULL;
		if (!((unsigned)waiting[0].revents & (unsigned)POLLIN)) {
			/* Nobody holds the port: wait for it to be opened. */
			usleep(2000);
			continue;
		}
		got = read(sim->master, data, sizeof(data));
		pthread_mutex_lock(&sim->lock);
		for (ssize_t i = 0; i < got; i++)
			sim_received(sim, data[i]);
		pthread_mutex_unlock(&sim->lock);
	}
}

/* Plugs a device in: its port is sim->slave. */
static SIM_UNUSED void sim_plug(struct sim *sim, enum sim_kind kind)
{
	const char *name;

	memset(sim, 0, sizeof(*sim));
	sim->kind = kind;
	sim->mode = SIM_TEXT;
	sim->pins = 0x15;
	sim->adc = 512;
	for (size_t i = 0; i < sizeof(sim->memory); i++)
		sim->memory[i] = (uint8_t)(i ^ 0xa5U);
	sim->master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
	if (sim->master < 0 || grantpt(sim->master) < 0 ||
	    unlockpt(sim->master) < 0 || pipe(sim->wake) < 0) {
		perror("sim");
		exit(2);
	}
	name = ptsname(sim->master);
	snprintf(sim->slave, sizeof(sim->slave), "%s", name ? name : "");
	pthread_mutex_init(&sim->lock, NULL);
	if (pthread_create(&sim->thread, NULL, sim_run, sim) != 0) {
		perror("sim");
		exit(2);
	}
}

/* Unplugs the device: its port hangs up. */
static SIM_UNUSED void sim_unplug(struct sim *sim)
{
	if (write(sim->wake[1], "x", 1) < 0)
		perror("sim");
	pthread_join(sim->thread, NULL);
	close(sim->master);
	close(sim->wake[0]);
	close(sim->wake[1]);
	pthread_mutex_destroy(&sim->lock);
}

/* The UART receives bytes: the device passes them on while it echoes. */
static SIM_UNUSED void sim_uart_receive(struct sim *sim, const void *data,
					size_t size)
{
	pthread_mutex_lock(&sim->lock);
	if (sim->mode == SIM_UART && sim->echo)
		sim_reply(sim, data, size);
	pthread_mutex_unlock(&sim->lock);
}

/* Whether everything received so far was a zero byte. */
static SIM_UNUSED bool sim_only_zeros(struct sim *sim)
{
	bool only = true;

	pthread_mutex_lock(&sim->lock);
	for (size_t i = 0; i < sim->received_count; i++)
		only = only && sim->received[i] == 0;
	pthread_mutex_unlock(&sim->lock);
	return only;
}

static void sim_mkdirs(char *path)
{
	for (char *p = path + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = '\0';
		(void)mkdir(path, 0700);
		*p = '/';
	}
}

/*
 * Shows the port as the ttyUSB name of an FT232R adapter in the tree
 * under root: what sysfs says of it, and root/dev/name, a link to it.
 */
static SIM_UNUSED void sim_tree_plug(const char *root, const char *name,
				     const char *port)
{
	static const char *const files[][2] = {{"idVendor", "0403\n"},
					       {"idProduct", "6001\n"}};
	char path[8192], target[512];
	FILE *f;

	for (size_t i = 0; i < 2; i++) {
		snprintf(path, sizeof(path), "%s/sys/devices/usb1/%s/%s", root,
			 name, files[i][0]);
		sim_mkdirs(path);
		f = fopen(path, "w");
		if (!f) {
			perror(path);
			exit(2);
		}
		fputs(files[i][1], f);
		fclose(f);
	}
	snprintf(path, sizeof(path),
		 "%s/sys/devices/usb1/%s/%s:1.0/%s/tty/%s/dev", root, name,
		 name, name, name);
	sim_mkdirs(path);
	(void)mkdir(path, 0700);
	snprintf(path, sizeof(path), "%s/sys/class/tty/%s", root, name);
	sim_mkdirs(path);
	snprintf(target, sizeof(target),
		 "../../devices/usb1/%s/%s:1.0/%s/tty/%s", name, name, name,
		 name);
	snprintf(path, sizeof(path), "%s/sys/class/tty/%s", root, name);
	if (symlink(target, path) < 0)
		perror(path);
	snprintf(path, sizeof(path), "%s/dev/%s", root, name);
	sim_mkdirs(path);
	if (symlink(port, path) < 0)
		perror(path);
}

/* Takes the port out of the tree. */
static SIM_UNUSED void sim_tree_unplug(const char *root, const char *name)
{
	char path[8192];

	snprintf(path, sizeof(path), "%s/sys/class/tty/%s", root, name);
	unlink(path);
	snprintf(path, sizeof(path), "%s/dev/%s", root, name);
	unlink(path);
}

#endif /* BUSPIRATE_GPD_TEST_SIM_H */
