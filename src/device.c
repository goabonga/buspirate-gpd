/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "device.h"

#include "serial.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define WINDOW BUSPIRATE_GPD_DEVICE_WINDOW
#define OK BUSPIRATE_GPD_BP_OK
/* Bytes of a UART shown on one line of the log. */
#define UART_LINE 16
/* How long the port must stay quiet to be taken as drained. */
#define QUIET_MS 40

/* How an exchange with the device went. */
enum io {
	IO_OK = 0,
	IO_SILENT, /* no answer in time */
	IO_BAD,	   /* another answer than the one expected */
	IO_GONE,   /* the port is gone */
	IO_NACK,   /* the bus did not acknowledge; not an error of the device */
};

void buspirate_gpd_device_init(struct buspirate_gpd_device *device)
{
	memset(device, 0, sizeof(*device));
	device->fd = -1;
	buspirate_gpd_state_init(&device->state);
	buspirate_gpd_log_init(&device->log);
	device->reply_ms = 500;
	device->probe_ms = 150;
	device->banner_ms = 2500;
}

static void say(struct buspirate_gpd_device *device, uint32_t level,
		const char *format, ...) __attribute__((format(printf, 3, 4)));

static void say(struct buspirate_gpd_device *device, uint32_t level,
		const char *format, ...)
{
	char message[1024];
	va_list arguments;

	va_start(arguments, format);
	vsnprintf(message, sizeof(message), format, arguments);
	va_end(arguments);
	buspirate_gpd_log_add(&device->log, buspirate_gpd_realtime(), level,
			      device->state.present
				  ? buspirate_gpd_mode_name(device->state.mode)
				  : "device",
			      "%s", message);
}

/* Logs bytes as "what: a0 1f", with their text when ascii is set. */
static void say_bytes(struct buspirate_gpd_device *device, uint32_t level,
		      const char *what, const uint8_t *data, size_t size,
		      bool ascii)
{
	char hex[3 * BUSPIRATE_GPD_BYTES_MAX + 1];
	char text[BUSPIRATE_GPD_BYTES_MAX + 1];

	buspirate_gpd_bytes_hex(data, size, hex, sizeof(hex));
	if (!ascii) {
		say(device, level, "%s: %s", what, hex);
		return;
	}
	buspirate_gpd_bytes_ascii(data, size, text, sizeof(text));
	say(device, level, "%s: %s |%s|", what, hex, text);
}

static void pause_ms(long ms)
{
	struct timespec ts = {.tv_sec = ms / 1000,
			      .tv_nsec = (ms % 1000) * 1000000L};

	nanosleep(&ts, NULL);
}

static enum io io_write(struct buspirate_gpd_device *device, const uint8_t *out,
			size_t size)
{
	return buspirate_gpd_serial_write(device->fd, out, size) ? IO_GONE
								 : IO_OK;
}

static enum io io_read(struct buspirate_gpd_device *device, uint8_t *in,
		       size_t size, int ms)
{
	ssize_t got = buspirate_gpd_serial_read(device->fd, in, size, ms);

	if (got < 0)
		return IO_GONE;
	return (size_t)got == size ? IO_OK : IO_SILENT;
}

/* Sends up to a window of bytes and reads their answer. */
static enum io ask(struct buspirate_gpd_device *device, const uint8_t *out,
		   size_t size, uint8_t *in, size_t expected)
{
	enum io io = io_write(device, out, size);

	return io ? io : io_read(device, in, expected, device->reply_ms);
}

/* Sends a command of a bus mode that answers 0x01. */
static enum io command(struct buspirate_gpd_device *device, uint8_t byte)
{
	uint8_t answer;
	enum io io = ask(device, &byte, 1, &answer, 1);

	if (io)
		return io;
	return answer == OK ? IO_OK : IO_BAD;
}

/*
 * Reads until the bytes received end with the pattern, within ms. What
 * came before the pattern is kept in before (at most cap bytes, the first
 * ones), its length in *length; both may be NULL.
 */
static enum io until(struct buspirate_gpd_device *device, const char *pattern,
		     int ms, uint8_t *before, size_t cap, size_t *length)
{
	double deadline = buspirate_gpd_monotonic() + ms / 1000.0;
	size_t wanted = strlen(pattern), total = 0;
	uint8_t tail[8] = {0};

	if (length)
		*length = 0;
	for (;;) {
		double left = deadline - buspirate_gpd_monotonic();
		uint8_t byte;
		ssize_t got;

		if (left <= 0)
			return IO_SILENT;
		got = buspirate_gpd_serial_read(device->fd, &byte, 1,
						(int)(left * 1000) + 1);
		if (got < 0)
			return IO_GONE;
		if (got == 0)
			return IO_SILENT;
		if (before && total < cap)
			before[total] = byte;
		total++;
		memmove(tail, tail + 1, sizeof(tail) - 1);
		tail[sizeof(tail) - 1] = byte;
		if (total >= wanted && memcmp(tail + sizeof(tail) - wanted,
					      pattern, wanted) == 0) {
			if (length)
				*length =
				    total - wanted < cap ? total - wanted : cap;
			return IO_OK;
		}
	}
}

/* Reads and forgets what arrives until the port stays quiet. */
static enum io drain(struct buspirate_gpd_device *device)
{
	uint8_t scratch[64];

	for (int i = 0; i < 64; i++) {
		ssize_t got = buspirate_gpd_serial_read(
		    device->fd, scratch, sizeof(scratch), QUIET_MS);

		if (got < 0)
			return IO_GONE;
		if (got == 0)
			return IO_OK;
	}
	return IO_BAD;
}

/*
 * Takes the device to its binary mode with zero bytes and nothing else:
 * one, which a device already in that mode or in a bus mode answers, then
 * the rest of the twenty its text terminal wants.
 */
static enum io enter_binary(struct buspirate_gpd_device *device)
{
	static const uint8_t zeros[WINDOW] = {0};
	const char *signature =
	    buspirate_gpd_bp_signature(BUSPIRATE_GPD_MODE_HIZ);
	uint8_t answer[5];
	enum io io;

	buspirate_gpd_serial_flush(device->fd);
	io = io_write(device, zeros, 1);
	if (!io)
		io = until(device, signature, device->probe_ms / 2, NULL, 0,
			   NULL);
	if (io == IO_SILENT) {
		size_t left = BUSPIRATE_GPD_BP_ENTER_COUNT - 1;

		io = IO_OK;
		while (left && !io) {
			size_t chunk = left < WINDOW ? left : WINDOW;

			io = io_write(device, zeros, chunk);
			left -= chunk;
			pause_ms(2);
		}
		if (!io)
			io = until(device, signature, device->probe_ms, NULL, 0,
				   NULL);
	}
	if (!io)
		io = drain(device);
	if (io)
		return io;
	/* In step again: one zero, one signature. */
	io = ask(device, zeros, 1, answer, sizeof(answer));
	if (io)
		return io;
	return memcmp(answer, signature, sizeof(answer)) == 0 ? IO_OK : IO_BAD;
}

/* Restarts the device into its text terminal and reads the versions it
 * prints; asks for them if it printed none. */
static enum io identify(struct buspirate_gpd_device *device,
			struct buspirate_gpd_versions *versions)
{
	static const uint8_t restart = BUSPIRATE_GPD_BP_TERMINAL;
	static const uint8_t info[] = {'i', '\r'};
	uint8_t text[1024];
	size_t length = 0;
	enum io io = io_write(device, &restart, 1);

	if (!io)
		io = until(device, "HiZ>", device->banner_ms, text,
			   sizeof(text), &length);
	if (io == IO_GONE)
		return io;
	if (io == IO_OK &&
	    buspirate_gpd_bp_versions((const char *)text, length, versions))
		return IO_OK;
	io = io_write(device, info, sizeof(info));
	if (!io)
		io = until(device, "HiZ>", device->reply_ms * 2, text,
			   sizeof(text), &length);
	if (io)
		return io;
	return buspirate_gpd_bp_versions((const char *)text, length, versions)
		   ? IO_OK
		   : IO_BAD;
}

static bool refuse(struct buspirate_gpd_device *device, const char *path,
		   const char *why)
{
	snprintf(device->state.note, sizeof(device->state.note), "%s: %s", path,
		 why);
	buspirate_gpd_serial_close(device->fd);
	device->fd = -1;
	return false;
}

bool buspirate_gpd_device_take(struct buspirate_gpd_device *device,
			       const char *path)
{
	struct buspirate_gpd_versions versions;
	char why[160];
	enum io io;

	buspirate_gpd_state_init(&device->state);
	device->fd = buspirate_gpd_serial_open(path);
	if (device->fd < 0) {
		int error = -device->fd;

		device->fd = -1;
		return refuse(device, path,
			      error == EBUSY ? "used by another program"
					     : strerror(error));
	}
	if (enter_binary(device))
		return refuse(device, path, "no Bus Pirate answered the probe");
	io = identify(device, &versions);
	if (io)
		return refuse(device, path,
			      "a Bus Pirate answered but did not give its "
			      "versions");
	if (!buspirate_gpd_bp_supported(versions.hardware)) {
		snprintf(why, sizeof(why),
			 "%s is not supported, only the Bus Pirate v3 is",
			 versions.hardware);
		return refuse(device, path, why);
	}
	if (enter_binary(device))
		return refuse(device, path,
			      "the Bus Pirate did not come back to its binary "
			      "mode");
	device->state.present = true;
	device->state.versions = versions;
	snprintf(device->state.path, sizeof(device->state.path), "%s", path);
	device->measured_at = 0;
	say(device, BUSPIRATE_GPD_LOG_INFO,
	    "%s on %s: %s, bootloader %s; the supplies and the pull-ups are "
	    "off",
	    versions.hardware, path, versions.firmware,
	    versions.bootloader[0] ? versions.bootloader : "unknown");
	return true;
}

void buspirate_gpd_device_lost(struct buspirate_gpd_device *device,
			       const char *why)
{
	char path[sizeof(device->state.path)];

	if (device->fd < 0)
		return;
	snprintf(path, sizeof(path), "%s", device->state.path);
	say(device, BUSPIRATE_GPD_LOG_ERROR, "the Bus Pirate on %s %s", path,
	    why);
	buspirate_gpd_serial_close(device->fd);
	device->fd = -1;
	buspirate_gpd_state_init(&device->state);
	snprintf(device->state.note, sizeof(device->state.note), "%s: %s", path,
		 why);
}

void buspirate_gpd_device_release(struct buspirate_gpd_device *device)
{
	static const uint8_t leave = BUSPIRATE_GPD_BP_RESET;
	static const uint8_t restart = BUSPIRATE_GPD_BP_TERMINAL;
	uint8_t answer;

	if (device->fd < 0)
		return;
	/* Out of a bus mode, which turns everything off, then a restart,
	 * which does it from the binary mode too. */
	if (!io_write(device, &leave, 1) &&
	    until(device, buspirate_gpd_bp_signature(BUSPIRATE_GPD_MODE_HIZ),
		  device->reply_ms, NULL, 0, NULL) != IO_GONE &&
	    !io_write(device, &restart, 1))
		(void)io_read(device, &answer, 1, device->reply_ms);
	say(device, BUSPIRATE_GPD_LOG_INFO,
	    "released on %s, restarted into its terminal", device->state.path);
	buspirate_gpd_serial_close(device->fd);
	device->fd = -1;
	buspirate_gpd_state_init(&device->state);
}

static void set_result(struct buspirate_gpd_result *result, uint32_t status,
		       const char *format, ...)
    __attribute__((format(printf, 3, 4)));

static void set_result(struct buspirate_gpd_result *result, uint32_t status,
		       const char *format, ...)
{
	va_list arguments;

	result->status = status;
	va_start(arguments, format);
	vsnprintf(result->message, sizeof(result->message), format, arguments);
	va_end(arguments);
}

/* Supplies and pull-ups off in the binary mode, which a zero byte does not
 * do. */
static enum io all_off(struct buspirate_gpd_device *device)
{
	uint8_t byte = buspirate_gpd_bp_supplies(false, false), answer;

	return ask(device, &byte, 1, &answer, 1);
}

/*
 * After an exchange that failed: takes the device back to HiZ, everything
 * off, or gives it up when it does not answer any more.
 */
static void recover(struct buspirate_gpd_device *device, enum io io,
		    struct buspirate_gpd_result *result)
{
	static const uint8_t zero = BUSPIRATE_GPD_BP_RESET;
	const char *signature =
	    buspirate_gpd_bp_signature(BUSPIRATE_GPD_MODE_HIZ);

	if (io == IO_GONE) {
		buspirate_gpd_device_lost(device, "was unplugged");
		set_result(result, BUSPIRATE_GPD_STATUS_DEVICE,
			   "the Bus Pirate was unplugged");
		return;
	}
	say(device, BUSPIRATE_GPD_LOG_ERROR, "%s",
	    io == IO_SILENT ? "the Bus Pirate did not answer"
			    : "the Bus Pirate gave an unexpected answer");
	/* A command left waiting for its bytes takes the zeros for them. */
	for (int i = 0; i < BUSPIRATE_GPD_BP_ENTER_COUNT; i++) {
		buspirate_gpd_serial_flush(device->fd);
		io = io_write(device, &zero, 1);
		if (!io)
			io = until(device, signature, device->reply_ms / 4,
				   NULL, 0, NULL);
		if (io != IO_SILENT)
			break;
	}
	if (!io)
		io = drain(device);
	if (!io)
		io = all_off(device);
	if (io) {
		buspirate_gpd_device_lost(device, io == IO_GONE
						      ? "was unplugged"
						      : "stopped answering");
		set_result(result, BUSPIRATE_GPD_STATUS_DEVICE,
			   "the Bus Pirate stopped answering: it is given up");
		return;
	}
	buspirate_gpd_state_enter(&device->state, BUSPIRATE_GPD_MODE_HIZ);
	say(device, BUSPIRATE_GPD_LOG_INFO,
	    "back in HiZ, the supplies and the pull-ups off");
	set_result(result, BUSPIRATE_GPD_STATUS_DEVICE,
		   "the Bus Pirate did not answer as expected: it is back in "
		   "HiZ, everything off");
}

/* Logs bytes a monitored UART received, a line of the log at a time. */
static void uart_received(struct buspirate_gpd_device *device,
			  const uint8_t *data, size_t size)
{
	for (size_t at = 0; at < size; at += UART_LINE)
		say_bytes(device, BUSPIRATE_GPD_LOG_READ, "read", data + at,
			  size - at < UART_LINE ? size - at : UART_LINE, true);
}

/*
 * UART: sends up to a window of bytes that are each answered with 0x01.
 * While the bytes received are monitored, some may come before the
 * answers: they are logged.
 */
static enum io uart_command(struct buspirate_gpd_device *device,
			    const uint8_t *out, size_t size, size_t answers)
{
	static const char oks[] = {OK, OK, OK, OK, 0};
	uint8_t before[BUSPIRATE_GPD_BYTES_MAX];
	size_t length = 0;
	enum io io = io_write(device, out, size);

	if (!io)
		io = until(device, oks + (WINDOW - answers), device->reply_ms,
			   before, sizeof(before), &length);
	if (length && device->state.monitor)
		uart_received(device, before, length);
	else if (length && !io)
		io = IO_BAD;
	return io;
}

static enum io enter_mode(struct buspirate_gpd_device *device, uint32_t mode)
{
	static const uint8_t leave = BUSPIRATE_GPD_BP_RESET;
	const char *signature = buspirate_gpd_bp_signature(mode);
	uint8_t before[BUSPIRATE_GPD_BYTES_MAX];
	uint8_t byte = buspirate_gpd_bp_enter(mode), answer[4];
	size_t length = 0;
	enum io io;

	if (device->state.mode == BUSPIRATE_GPD_MODE_HIZ) {
		io = all_off(device);
	} else {
		/* Leaving a bus mode turns everything off. */
		io = io_write(device, &leave, 1);
		if (!io)
			io = until(
			    device,
			    buspirate_gpd_bp_signature(BUSPIRATE_GPD_MODE_HIZ),
			    device->reply_ms, before, sizeof(before), &length);
		if (length && device->state.monitor)
			uart_received(device, before, length);
	}
	if (io)
		return io;
	buspirate_gpd_state_enter(&device->state, BUSPIRATE_GPD_MODE_HIZ);
	if (mode == BUSPIRATE_GPD_MODE_HIZ)
		return IO_OK;
	io = ask(device, &byte, 1, answer, sizeof(answer));
	if (io)
		return io;
	if (memcmp(answer, signature, sizeof(answer)) != 0)
		return IO_BAD;
	buspirate_gpd_state_enter(&device->state, mode);
	return IO_OK;
}

static enum io configure_uart(struct buspirate_gpd_device *device,
			      const struct buspirate_gpd_command *c)
{
	uint16_t divisor = buspirate_gpd_bp_uart_divisor(c->speed);
	uint8_t speed[3] = {BUSPIRATE_GPD_BP_UART_SPEED,
			    (uint8_t)(divisor >> 8U), (uint8_t)divisor};
	uint8_t settings = buspirate_gpd_bp_uart_config(
	    c->push_pull, c->format, c->two_stop, c->inverted);
	enum io io = uart_command(device, speed, sizeof(speed), sizeof(speed));

	if (!io)
		io = uart_command(device, &settings, 1, 1);
	if (io)
		return io;
	device->state.uart_baud = c->speed;
	device->state.uart_format = c->format;
	device->state.uart_push_pull = c->push_pull;
	device->state.uart_two_stop = c->two_stop;
	device->state.uart_inverted = c->inverted;
	say(device, BUSPIRATE_GPD_LOG_INFO,
	    "%u bit/s, %s, %s stop bit%s, idle %s, %s outputs", c->speed,
	    buspirate_gpd_bp_uart_formats[c->format], c->two_stop ? "2" : "1",
	    c->two_stop ? "s" : "", c->inverted ? "low" : "high",
	    c->push_pull ? "3.3 V" : "open drain");
	return IO_OK;
}

static enum io configure_spi(struct buspirate_gpd_device *device,
			     const struct buspirate_gpd_command *c)
{
	enum io io = command(device, buspirate_gpd_bp_spi_speed(c->speed));

	if (!io)
		io = command(device, buspirate_gpd_bp_spi_config(
					 c->push_pull, c->idle_high,
					 c->active_to_idle, c->sample_end));
	if (io)
		return io;
	device->state.spi_speed = c->speed;
	device->state.spi_push_pull = c->push_pull;
	device->state.spi_idle_high = c->idle_high;
	device->state.spi_active_to_idle = c->active_to_idle;
	device->state.spi_sample_end = c->sample_end;
	say(device, BUSPIRATE_GPD_LOG_INFO,
	    "%s, clock idle %s, data out on the %s edge, sampled at the %s, "
	    "%s outputs",
	    buspirate_gpd_bp_spi_speeds[c->speed],
	    c->idle_high ? "high" : "low",
	    c->active_to_idle ? "active to idle" : "idle to active",
	    c->sample_end ? "end" : "middle",
	    c->push_pull ? "3.3 V" : "open drain");
	return IO_OK;
}

static enum io configure(struct buspirate_gpd_device *device,
			 const struct buspirate_gpd_command *c,
			 struct buspirate_gpd_result *result)
{
	enum io io;

	switch (device->state.mode) {
	case BUSPIRATE_GPD_MODE_I2C:
		if (c->speed >= BUSPIRATE_GPD_BP_I2C_SPEEDS)
			break;
		io = command(device, buspirate_gpd_bp_i2c_speed(c->speed));
		if (io)
			return io;
		device->state.i2c_speed = c->speed;
		say(device, BUSPIRATE_GPD_LOG_INFO, "%s",
		    buspirate_gpd_bp_i2c_speeds[c->speed]);
		set_result(result, BUSPIRATE_GPD_STATUS_OK, "I2C configured");
		return IO_OK;
	case BUSPIRATE_GPD_MODE_SPI:
		if (c->speed >= BUSPIRATE_GPD_BP_SPI_SPEEDS)
			break;
		io = configure_spi(device, c);
		if (!io)
			set_result(result, BUSPIRATE_GPD_STATUS_OK,
				   "SPI configured");
		return io;
	case BUSPIRATE_GPD_MODE_UART:
		if (!buspirate_gpd_bp_uart_divisor(c->speed) ||
		    c->format >= BUSPIRATE_GPD_BP_UART_FORMATS)
			break;
		io = configure_uart(device, c);
		if (!io)
			set_result(result, BUSPIRATE_GPD_STATUS_OK,
				   "UART configured");
		return io;
	default:
		set_result(result, BUSPIRATE_GPD_STATUS_MODE,
			   "HiZ has no settings");
		return IO_OK;
	}
	set_result(result, BUSPIRATE_GPD_STATUS_INVALID,
		   "settings out of range");
	return IO_OK;
}

static enum io switch_target(struct buspirate_gpd_device *device,
			     const struct buspirate_gpd_command *c,
			     struct buspirate_gpd_result *result)
{
	struct buspirate_gpd_state *s = &device->state;
	bool levels[BUSPIRATE_GPD_SWITCH_COUNT] = {s->power, s->pullups, s->aux,
						   s->cs};
	bool pin = c->target == BUSPIRATE_GPD_SWITCH_AUX ||
		   c->target == BUSPIRATE_GPD_SWITCH_CS;
	enum io io;

	if (c->target >= BUSPIRATE_GPD_SWITCH_COUNT) {
		set_result(result, BUSPIRATE_GPD_STATUS_INVALID,
			   "nothing of that name to switch");
		return IO_OK;
	}
	levels[c->target] = c->on;
	if (s->mode != BUSPIRATE_GPD_MODE_HIZ) {
		uint8_t byte = buspirate_gpd_bp_peripherals(
		    levels[0], levels[1], levels[2], levels[3]);

		io = s->mode == BUSPIRATE_GPD_MODE_UART
			 ? uart_command(device, &byte, 1, 1)
			 : command(device, byte);
	} else if (pin) {
		set_result(result, BUSPIRATE_GPD_STATUS_MODE,
			   "AUX and CS are driven in a bus mode only");
		return IO_OK;
	} else {
		uint8_t byte = buspirate_gpd_bp_supplies(levels[0], levels[1]);
		uint8_t answer;

		io = ask(device, &byte, 1, &answer, 1);
		/* The answer repeats the command above the pins. */
		if (!io && (answer & ~BUSPIRATE_GPD_BP_PINS) !=
			       (byte & ~BUSPIRATE_GPD_BP_PINS))
			io = IO_BAD;
	}
	if (io)
		return io;
	s->power = levels[0];
	s->pullups = levels[1];
	s->aux = levels[2];
	s->cs = levels[3];
	say(device, BUSPIRATE_GPD_LOG_INFO, "%s %s",
	    buspirate_gpd_switch_name(c->target),
	    pin ? (c->on ? "high" : "low") : (c->on ? "on" : "off"));
	set_result(result, BUSPIRATE_GPD_STATUS_OK, "%s %s",
		   buspirate_gpd_switch_name(c->target),
		   pin ? (c->on ? "high" : "low") : (c->on ? "on" : "off"));
	return IO_OK;
}

/* I2C: a start and the address byte; IO_NACK when nobody acknowledges. */
static enum io i2c_address(struct buspirate_gpd_device *device, uint8_t byte)
{
	const uint8_t out[3] = {BUSPIRATE_GPD_BP_I2C_START,
				buspirate_gpd_bp_bulk(1), byte};
	uint8_t in[3];
	enum io io = ask(device, out, sizeof(out), in, sizeof(in));

	if (io)
		return io;
	if (in[0] != OK || in[1] != OK || in[2] > 1)
		return IO_BAD;
	return in[2] ? IO_NACK : IO_OK;
}

static enum io i2c_scan(struct buspirate_gpd_device *device,
			struct buspirate_gpd_result *result)
{
	char found[BUSPIRATE_GPD_I2C_LAST * 5 + 1] = "";
	size_t used = 0, count = 0;

	for (unsigned a = BUSPIRATE_GPD_I2C_FIRST; a <= BUSPIRATE_GPD_I2C_LAST;
	     a++) {
		enum io io = i2c_address(device, (uint8_t)(a << 1U));

		if (io && io != IO_NACK)
			return io;
		if (!io) {
			used += (size_t)snprintf(
			    found + used, sizeof(found) - used, " 0x%02x", a);
			count++;
		}
		io = command(device, BUSPIRATE_GPD_BP_I2C_STOP);
		if (io)
			return io;
	}
	if (count) {
		say(device, BUSPIRATE_GPD_LOG_INFO,
		    "scan: %zu address%s acknowledged:%s", count,
		    count > 1 ? "es" : "", found);
		set_result(result, BUSPIRATE_GPD_STATUS_OK,
			   "%zu address%s acknowledged:%.200s", count,
			   count > 1 ? "es" : "", found);
	} else {
		say(device, BUSPIRATE_GPD_LOG_INFO,
		    "scan: no address acknowledged");
		set_result(result, BUSPIRATE_GPD_STATUS_OK,
			   "no address acknowledged");
	}
	return IO_OK;
}

/* I2C: writes bytes after the address; *done counts the acknowledged
 * ones. */
static enum io i2c_write(struct buspirate_gpd_device *device,
			 const uint8_t *data, size_t size, size_t *done)
{
	*done = 0;
	while (*done < size) {
		size_t chunk =
		    size - *done < WINDOW - 1 ? size - *done : WINDOW - 1;
		uint8_t out[WINDOW], in[WINDOW];
		enum io io;

		out[0] = buspirate_gpd_bp_bulk(chunk);
		memcpy(out + 1, data + *done, chunk);
		io = ask(device, out, chunk + 1, in, chunk + 1);
		if (io)
			return io;
		if (in[0] != OK)
			return IO_BAD;
		for (size_t i = 1; i <= chunk; i++) {
			if (in[i] > 1)
				return IO_BAD;
			if (in[i])
				return IO_NACK;
			(*done)++;
		}
	}
	return IO_OK;
}

/* I2C: reads bytes, each acknowledged but the last. */
static enum io i2c_read(struct buspirate_gpd_device *device, uint8_t *data,
			size_t size)
{
	for (size_t i = 0; i < size; i++) {
		const uint8_t out[2] = {BUSPIRATE_GPD_BP_I2C_READ,
					i + 1 < size
					    ? BUSPIRATE_GPD_BP_I2C_ACK
					    : BUSPIRATE_GPD_BP_I2C_NACK};
		uint8_t in[2];
		enum io io = ask(device, out, sizeof(out), in, sizeof(in));

		if (io)
			return io;
		if (in[1] != OK)
			return IO_BAD;
		data[i] = in[0];
	}
	return IO_OK;
}

static enum io i2c_transfer(struct buspirate_gpd_device *device,
			    const struct buspirate_gpd_command *c,
			    struct buspirate_gpd_result *result)
{
	uint8_t read[BUSPIRATE_GPD_BYTES_MAX];
	char what[32];
	size_t done = 0;
	enum io io = IO_OK, stop;

	if (c->address > 0x7f || c->read > sizeof(read) ||
	    (!c->size && !c->read)) {
		set_result(result, BUSPIRATE_GPD_STATUS_INVALID,
			   "an address up to 0x7f, and bytes to write or to "
			   "read, are needed");
		return IO_OK;
	}
	if (c->size) {
		io = i2c_address(device, (uint8_t)(c->address << 1U));
		if (!io)
			io = i2c_write(device, c->data, c->size, &done);
		if (!io) {
			snprintf(what, sizeof(what), "write 0x%02x",
				 c->address);
			say_bytes(device, BUSPIRATE_GPD_LOG_WRITE, what,
				  c->data, c->size, false);
		}
	}
	if (!io && c->read) {
		io = i2c_address(device, (uint8_t)(c->address << 1U | 1U));
		if (!io)
			io = i2c_read(device, read, c->read);
		if (!io) {
			snprintf(what, sizeof(what), "read 0x%02x", c->address);
			say_bytes(device, BUSPIRATE_GPD_LOG_READ, what, read,
				  c->read, false);
		}
	}
	if (io && io != IO_NACK)
		return io;
	stop = command(device, BUSPIRATE_GPD_BP_I2C_STOP);
	if (stop)
		return stop;
	if (io == IO_NACK && done) {
		say(device, BUSPIRATE_GPD_LOG_ERROR,
		    "0x%02x acknowledged %zu of %zu bytes", c->address, done,
		    c->size);
		set_result(result, BUSPIRATE_GPD_STATUS_BUS,
			   "0x%02x acknowledged %zu of %zu bytes", c->address,
			   done, c->size);
	} else if (io == IO_NACK) {
		say(device, BUSPIRATE_GPD_LOG_ERROR,
		    "no acknowledge from 0x%02x", c->address);
		set_result(result, BUSPIRATE_GPD_STATUS_BUS,
			   "no acknowledge from 0x%02x", c->address);
	} else {
		set_result(result, BUSPIRATE_GPD_STATUS_OK,
			   "0x%02x: %zu written, %u read", c->address, c->size,
			   c->read);
	}
	return IO_OK;
}

static enum io spi_transfer(struct buspirate_gpd_device *device,
			    const struct buspirate_gpd_command *c,
			    struct buspirate_gpd_result *result)
{
	uint8_t out[BUSPIRATE_GPD_BYTES_MAX], in[BUSPIRATE_GPD_BYTES_MAX];
	size_t total = c->size + c->read, done = 0;
	enum io io;

	if (!total || total > sizeof(out)) {
		set_result(result, BUSPIRATE_GPD_STATUS_INVALID,
			   "1 to %d bytes, written and read together, are "
			   "needed",
			   BUSPIRATE_GPD_BYTES_MAX);
		return IO_OK;
	}
	/* Reading clocks 0xff out. */
	memcpy(out, c->data, c->size);
	memset(out + c->size, 0xff, c->read);
	io = command(device, BUSPIRATE_GPD_BP_SPI_CS_LOW);
	while (!io && done < total) {
		size_t chunk =
		    total - done < WINDOW - 1 ? total - done : WINDOW - 1;
		uint8_t sent[WINDOW], got[WINDOW] = {0};

		sent[0] = buspirate_gpd_bp_bulk(chunk);
		memcpy(sent + 1, out + done, chunk);
		io = ask(device, sent, chunk + 1, got, chunk + 1);
		if (!io && got[0] != OK)
			io = IO_BAD;
		memcpy(in + done, got + 1, chunk);
		done += chunk;
	}
	if (!io)
		io = command(device, BUSPIRATE_GPD_BP_SPI_CS_HIGH);
	if (io)
		return io;
	device->state.cs = true;
	say_bytes(device, BUSPIRATE_GPD_LOG_WRITE, "write", out, total, false);
	say_bytes(device, BUSPIRATE_GPD_LOG_READ, "read", in, total, false);
	set_result(result, BUSPIRATE_GPD_STATUS_OK, "%zu written, %u more read",
		   c->size, c->read);
	return IO_OK;
}

static enum io uart_write(struct buspirate_gpd_device *device,
			  const struct buspirate_gpd_command *c,
			  struct buspirate_gpd_result *result)
{
	size_t done = 0;

	if (!c->size || c->read) {
		set_result(result, BUSPIRATE_GPD_STATUS_INVALID,
			   "bytes to write are needed; what is received is "
			   "monitored, not read");
		return IO_OK;
	}
	while (done < c->size) {
		size_t chunk =
		    c->size - done < WINDOW - 1 ? c->size - done : WINDOW - 1;
		uint8_t out[WINDOW];
		enum io io;

		out[0] = buspirate_gpd_bp_bulk(chunk);
		memcpy(out + 1, c->data + done, chunk);
		io = uart_command(device, out, chunk + 1, chunk + 1);
		if (io)
			return io;
		done += chunk;
	}
	say_bytes(device, BUSPIRATE_GPD_LOG_WRITE, "write", c->data, c->size,
		  true);
	set_result(result, BUSPIRATE_GPD_STATUS_OK, "%zu written", c->size);
	return IO_OK;
}

static enum io transfer(struct buspirate_gpd_device *device,
			const struct buspirate_gpd_command *c,
			struct buspirate_gpd_result *result)
{
	switch (device->state.mode) {
	case BUSPIRATE_GPD_MODE_I2C:
		return i2c_transfer(device, c, result);
	case BUSPIRATE_GPD_MODE_SPI:
		return spi_transfer(device, c, result);
	case BUSPIRATE_GPD_MODE_UART:
		return uart_write(device, c, result);
	default:
		set_result(result, BUSPIRATE_GPD_STATUS_MODE,
			   "HiZ has no bus to write to");
		return IO_OK;
	}
}

static enum io monitor(struct buspirate_gpd_device *device, bool on)
{
	uint8_t byte =
	    on ? BUSPIRATE_GPD_BP_UART_ECHO_ON : BUSPIRATE_GPD_BP_UART_ECHO_OFF;
	enum io io = uart_command(device, &byte, 1, 1);

	if (io)
		return io;
	device->state.monitor = on;
	say(device, BUSPIRATE_GPD_LOG_INFO,
	    on ? "monitoring the bytes received"
	       : "not monitoring the bytes received any more");
	return IO_OK;
}

/* Whether the current mode is the one an operation needs. */
static bool in_mode(struct buspirate_gpd_device *device, uint32_t mode,
		    struct buspirate_gpd_result *result)
{
	if (device->state.mode == mode)
		return true;
	set_result(result, BUSPIRATE_GPD_STATUS_MODE, "this needs the %s mode",
		   buspirate_gpd_mode_name(mode));
	return false;
}

void buspirate_gpd_device_run(struct buspirate_gpd_device *device,
			      const struct buspirate_gpd_command *c,
			      struct buspirate_gpd_result *result)
{
	enum io io = IO_OK;

	set_result(result, BUSPIRATE_GPD_STATUS_OK, "%s", "");
	if (device->fd < 0) {
		set_result(result, BUSPIRATE_GPD_STATUS_ABSENT,
			   "no Bus Pirate is held");
		return;
	}
	/* Bytes that came unasked must not pass for an answer. */
	buspirate_gpd_device_pump(device);
	if (device->fd < 0) {
		set_result(result, BUSPIRATE_GPD_STATUS_DEVICE,
			   "the Bus Pirate was unplugged");
		return;
	}
	switch (c->op) {
	case BUSPIRATE_GPD_OP_MODE:
		if (c->mode >= BUSPIRATE_GPD_MODE_COUNT) {
			set_result(result, BUSPIRATE_GPD_STATUS_INVALID,
				   "no such mode");
			break;
		}
		io = enter_mode(device, c->mode);
		if (io)
			break;
		say(device, BUSPIRATE_GPD_LOG_INFO,
		    "mode entered, the supplies and the pull-ups off");
		set_result(result, BUSPIRATE_GPD_STATUS_OK,
			   "%s mode, the supplies and the pull-ups off",
			   buspirate_gpd_mode_name(c->mode));
		break;
	case BUSPIRATE_GPD_OP_CONFIGURE:
		io = configure(device, c, result);
		break;
	case BUSPIRATE_GPD_OP_SWITCH:
		io = switch_target(device, c, result);
		break;
	case BUSPIRATE_GPD_OP_I2C_SCAN:
		if (in_mode(device, BUSPIRATE_GPD_MODE_I2C, result))
			io = i2c_scan(device, result);
		break;
	case BUSPIRATE_GPD_OP_TRANSFER:
		io = transfer(device, c, result);
		break;
	case BUSPIRATE_GPD_OP_MONITOR:
		if (in_mode(device, BUSPIRATE_GPD_MODE_UART, result)) {
			io = monitor(device, c->on);
			if (!io)
				set_result(result, BUSPIRATE_GPD_STATUS_OK,
					   c->on ? "monitoring"
						 : "not monitoring");
		}
		break;
	default:
		set_result(result, BUSPIRATE_GPD_STATUS_INVALID,
			   "unknown operation");
		break;
	}
	if (io)
		recover(device, io, result);
}

void buspirate_gpd_device_measure(struct buspirate_gpd_device *device)
{
	const uint8_t pins = buspirate_gpd_bp_read_pins();
	const uint8_t adc = BUSPIRATE_GPD_BP_ADC;
	struct buspirate_gpd_result unused;
	double now = buspirate_gpd_monotonic();
	uint8_t levels, volts[2];
	enum io io;

	if (device->fd < 0 || device->state.mode != BUSPIRATE_GPD_MODE_HIZ ||
	    (device->state.measured && now - device->measured_at < 1))
		return;
	buspirate_gpd_device_pump(device);
	if (device->fd < 0)
		return;
	io = ask(device, &pins, 1, &levels, 1);
	if (!io && (levels & ~BUSPIRATE_GPD_BP_PINS) !=
		       (pins & ~BUSPIRATE_GPD_BP_PINS))
		io = IO_BAD;
	if (!io)
		io = ask(device, &adc, 1, volts, sizeof(volts));
	if (io) {
		recover(device, io, &unused);
		return;
	}
	device->state.pins = levels & BUSPIRATE_GPD_BP_PINS;
	device->state.volts = buspirate_gpd_bp_volts(volts[0], volts[1]);
	device->state.measured = true;
	device->measured_at = now;
}

void buspirate_gpd_device_pump(struct buspirate_gpd_device *device)
{
	uint8_t data[BUSPIRATE_GPD_BYTES_MAX];
	ssize_t got;

	if (device->fd < 0)
		return;
	got = buspirate_gpd_serial_read(device->fd, data, sizeof(data), 0);
	if (got < 0) {
		buspirate_gpd_device_lost(device, "was unplugged");
	} else if (got > 0 && device->state.monitor) {
		uart_received(device, data, (size_t)got);
	} else if (got > 0) {
		say_bytes(device, BUSPIRATE_GPD_LOG_ERROR,
			  "unexpected bytes from the Bus Pirate", data,
			  (size_t)got > UART_LINE ? UART_LINE : (size_t)got,
			  false);
	}
}
