/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_STATE_H
#define BUSPIRATE_GPD_STATE_H

#include "bp.h"
#include "bytes.h"
#include "wire.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * What buspirate-daemon tells its clients, what they ask of it and what it
 * answers: the payloads of the frames of wire.h.
 */

/* The sections of a state. */
enum buspirate_gpd_section {
	BUSPIRATE_GPD_SECTION_DEVICE = 1,
	BUSPIRATE_GPD_SECTION_MODE = 2,
	BUSPIRATE_GPD_SECTION_PINS = 3,
	BUSPIRATE_GPD_SECTION_LOG = 4,
};

/* What a line of the log is about. */
enum buspirate_gpd_log_level {
	BUSPIRATE_GPD_LOG_READ = 0,  /* bytes read from the bus */
	BUSPIRATE_GPD_LOG_WRITE = 1, /* bytes written to the bus */
	BUSPIRATE_GPD_LOG_INFO = 2,
	BUSPIRATE_GPD_LOG_ERROR = 3,
};

/* The lines the daemon keeps. */
#define BUSPIRATE_GPD_LOG_MAX 256

struct buspirate_gpd_log_entry {
	uint64_t seq;	    /* 0 for the first line ever written */
	double time;	    /* seconds since the epoch */
	uint32_t level;	    /* enum buspirate_gpd_log_level */
	char source[16];    /* "I2C", "SPI", "UART", "HiZ", "device" */
	char message[1024]; /* "write 0x50: a0 00" */
};

/* The last lines, the oldest dropped first. */
struct buspirate_gpd_log {
	uint64_t next; /* the sequence of the next line */
	size_t first, count;
	struct buspirate_gpd_log_entry entries[BUSPIRATE_GPD_LOG_MAX];
};

void buspirate_gpd_log_init(struct buspirate_gpd_log *log);
/* Line i, 0 being the oldest kept. */
const struct buspirate_gpd_log_entry *
buspirate_gpd_log_at(const struct buspirate_gpd_log *log, size_t i);
void buspirate_gpd_log_add(struct buspirate_gpd_log *log, double time,
			   uint32_t level, const char *source,
			   const char *format, ...)
    __attribute__((format(printf, 5, 6)));

/* The device the daemon holds, or why it holds none. */
struct buspirate_gpd_state {
	bool present;
	char path[256]; /* the serial port */
	struct buspirate_gpd_versions versions;
	char note[512]; /* without a device: what the daemon found */

	uint32_t mode; /* enum buspirate_gpd_mode */
	bool power, pullups, aux, cs;
	bool monitor; /* UART: the bytes received are logged */
	uint32_t i2c_speed;
	uint32_t spi_speed;
	bool spi_push_pull, spi_idle_high, spi_active_to_idle, spi_sample_end;
	uint32_t uart_baud, uart_format;
	bool uart_push_pull, uart_two_stop, uart_inverted;

	/* HiZ: the levels of the pins (BUSPIRATE_GPD_BP_PIN_*) and the
	 * volts on the probe, once measured. */
	bool measured;
	uint32_t pins;
	double volts;
};

/* No device, nothing found. */
void buspirate_gpd_state_init(struct buspirate_gpd_state *state);
/* The mode and what the device starts it with: everything off, CS high in
 * a bus mode, its own speeds and settings. */
void buspirate_gpd_state_enter(struct buspirate_gpd_state *state,
			       uint32_t mode);

/* Encodes the state and the lines of the log from the sequence since on. */
void buspirate_gpd_state_encode(struct buspirate_gpd_wire *w,
				const struct buspirate_gpd_state *state,
				const struct buspirate_gpd_log *log,
				uint64_t since);
/*
 * Decodes a state; the lines it carries are appended to log, which keeps
 * the ones it had. False when the payload is damaged.
 */
bool buspirate_gpd_state_decode(struct buspirate_gpd_state *state,
				struct buspirate_gpd_log *log, const void *data,
				size_t size);

/* The payload of a state request: the first line wanted. */
void buspirate_gpd_since_encode(struct buspirate_gpd_wire *w, uint64_t since);
uint64_t buspirate_gpd_since_decode(struct buspirate_gpd_reader *r);

/* What a client asks. */
enum buspirate_gpd_op {
	/* Probe again the serial ports that did not answer. */
	BUSPIRATE_GPD_OP_PROBE = 1,
	/* Enter mode. */
	BUSPIRATE_GPD_OP_MODE = 2,
	/* Set speed (I2C, SPI: a code; UART: bits per second) and the
	 * settings of the current mode. */
	BUSPIRATE_GPD_OP_CONFIGURE = 3,
	/* Switch target (enum buspirate_gpd_switch) on or off. */
	BUSPIRATE_GPD_OP_SWITCH = 4,
	/* I2C: look for the addresses that acknowledge. */
	BUSPIRATE_GPD_OP_I2C_SCAN = 5,
	/* I2C: write data to address, then read read bytes from it.
	 * SPI: write data then read read bytes, the chip selected.
	 * UART: write data. */
	BUSPIRATE_GPD_OP_TRANSFER = 6,
	/* UART: log the bytes received, or stop. */
	BUSPIRATE_GPD_OP_MONITOR = 7,
};

enum buspirate_gpd_switch {
	BUSPIRATE_GPD_SWITCH_POWER = 0,
	BUSPIRATE_GPD_SWITCH_PULLUPS = 1,
	BUSPIRATE_GPD_SWITCH_AUX = 2,
	BUSPIRATE_GPD_SWITCH_CS = 3,
	BUSPIRATE_GPD_SWITCH_COUNT
};

/* "power supplies", "pull-ups", "AUX", "CS". */
const char *buspirate_gpd_switch_name(uint32_t target);

struct buspirate_gpd_command {
	uint32_t op;
	uint32_t mode;
	uint32_t speed;
	bool push_pull, idle_high, active_to_idle, sample_end;
	uint32_t format;
	bool two_stop, inverted;
	uint32_t target;
	bool on;
	uint32_t address; /* seven bits */
	uint32_t read;
	size_t size;
	uint8_t data[BUSPIRATE_GPD_BYTES_MAX];
};

void buspirate_gpd_command_encode(struct buspirate_gpd_wire *w,
				  const struct buspirate_gpd_command *command);
bool buspirate_gpd_command_decode(struct buspirate_gpd_command *command,
				  struct buspirate_gpd_reader *r);

/* How an operation went. */
enum buspirate_gpd_status {
	BUSPIRATE_GPD_STATUS_OK = 0,
	/* No Bus Pirate is held. */
	BUSPIRATE_GPD_STATUS_ABSENT = 1,
	/* The operation is not one of the current mode. */
	BUSPIRATE_GPD_STATUS_MODE = 2,
	/* The request is not one the daemon knows, or out of range. */
	BUSPIRATE_GPD_STATUS_INVALID = 3,
	/* The bus refused: no acknowledge. */
	BUSPIRATE_GPD_STATUS_BUS = 4,
	/* The device did not answer as expected. */
	BUSPIRATE_GPD_STATUS_DEVICE = 5,
};

struct buspirate_gpd_result {
	uint32_t status;
	char message[256];
};

void buspirate_gpd_result_encode(struct buspirate_gpd_wire *w,
				 const struct buspirate_gpd_result *result);
bool buspirate_gpd_result_decode(struct buspirate_gpd_result *result,
				 const void *data, size_t size);

#endif /* BUSPIRATE_GPD_STATE_H */
