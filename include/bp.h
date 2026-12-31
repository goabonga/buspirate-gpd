/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_BP_H
#define BUSPIRATE_GPD_BP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The binary ("bitbang") protocol of the Bus Pirate v3, as its firmware
 * implements it: the bytes to send and the meaning of the answers. Nothing
 * here touches a device.
 *
 * Sending BUSPIRATE_GPD_BP_ENTER_COUNT zero bytes to the text terminal
 * enters the binary mode, which answers "BBIO1" with every pin an input and
 * the supplies off. From there a command enters a bus mode, which answers
 * its own signature; a zero byte leaves a bus mode, turning everything off
 * again. The commands that flash, test or bridge the device are left out on
 * purpose.
 */

/* The modes the daemon puts the device in. */
enum buspirate_gpd_mode {
	BUSPIRATE_GPD_MODE_HIZ = 0,
	BUSPIRATE_GPD_MODE_SPI = 1,
	BUSPIRATE_GPD_MODE_I2C = 2,
	BUSPIRATE_GPD_MODE_UART = 3,
	BUSPIRATE_GPD_MODE_COUNT
};

/* "HiZ", "SPI", "I2C", "UART"; "?" for another value. */
const char *buspirate_gpd_mode_name(unsigned mode);

/* Zero bytes that take the text terminal to the binary mode. */
#define BUSPIRATE_GPD_BP_ENTER_COUNT 20
/* Leaves a bus mode, or asks the binary mode for its signature. */
#define BUSPIRATE_GPD_BP_RESET 0x00
/* Restarts the device into its text terminal; answers 0x01 first. */
#define BUSPIRATE_GPD_BP_TERMINAL 0x0f
/* Measures the voltage probe; answers two bytes, the high one first. */
#define BUSPIRATE_GPD_BP_ADC 0x14
/* What a bus mode answers to a command it ran, or refused. */
#define BUSPIRATE_GPD_BP_OK 0x01
#define BUSPIRATE_GPD_BP_ERROR 0x00

/* The command entering a mode from the binary mode; 0 for HiZ. */
uint8_t buspirate_gpd_bp_enter(unsigned mode);
/* What a mode answers when entered: "BBIO1", "SPI1", "I2C1", "ART1". */
const char *buspirate_gpd_bp_signature(unsigned mode);

/* The pins, as the bits of the answers of the binary mode. */
#define BUSPIRATE_GPD_BP_PIN_CS 0x01U
#define BUSPIRATE_GPD_BP_PIN_MISO 0x02U
#define BUSPIRATE_GPD_BP_PIN_CLK 0x04U
#define BUSPIRATE_GPD_BP_PIN_MOSI 0x08U
#define BUSPIRATE_GPD_BP_PIN_AUX 0x10U
#define BUSPIRATE_GPD_BP_PINS 0x1fU

/* Binary mode: makes every pin an input; answers the levels of the pins. */
uint8_t buspirate_gpd_bp_read_pins(void);
/* Binary mode: switches the supplies and the pull-ups, the latches of the
 * pins low; answers the levels of the pins. */
uint8_t buspirate_gpd_bp_supplies(bool power, bool pullups);
/* The volts on the probe, from the two bytes of the measure. */
double buspirate_gpd_bp_volts(uint8_t high, uint8_t low);

/* Bus modes: switches the supplies and the pull-ups, and drives AUX and CS
 * high or low. */
uint8_t buspirate_gpd_bp_peripherals(bool power, bool pullups, bool aux,
				     bool cs);
/* Bus modes: announces 1 to BUSPIRATE_GPD_BP_BULK_MAX bytes to write. */
#define BUSPIRATE_GPD_BP_BULK_MAX 16
uint8_t buspirate_gpd_bp_bulk(size_t count);

/* I2C: each answers 0x01, but the read, which answers the byte. A written
 * byte is answered with 0x00 when acknowledged, 0x01 when not. */
#define BUSPIRATE_GPD_BP_I2C_START 0x02
#define BUSPIRATE_GPD_BP_I2C_STOP 0x03
#define BUSPIRATE_GPD_BP_I2C_READ 0x04
#define BUSPIRATE_GPD_BP_I2C_ACK 0x06
#define BUSPIRATE_GPD_BP_I2C_NACK 0x07
#define BUSPIRATE_GPD_BP_I2C_SPEEDS 4
/* The speed the mode starts with. */
#define BUSPIRATE_GPD_BP_I2C_SPEED_DEFAULT 3
uint8_t buspirate_gpd_bp_i2c_speed(unsigned speed);
/* "5 kHz", "50 kHz", "100 kHz", "400 kHz". */
extern const char *const
    buspirate_gpd_bp_i2c_speeds[BUSPIRATE_GPD_BP_I2C_SPEEDS];

/* SPI: each answers 0x01; a written byte is answered with the byte read. */
#define BUSPIRATE_GPD_BP_SPI_CS_LOW 0x02
#define BUSPIRATE_GPD_BP_SPI_CS_HIGH 0x03
#define BUSPIRATE_GPD_BP_SPI_SPEEDS 8
#define BUSPIRATE_GPD_BP_SPI_SPEED_DEFAULT 1
uint8_t buspirate_gpd_bp_spi_speed(unsigned speed);
/* "30 kHz" to "8 MHz". */
extern const char *const
    buspirate_gpd_bp_spi_speeds[BUSPIRATE_GPD_BP_SPI_SPEEDS];
/*
 * The outputs push-pull at 3.3 V instead of open drain, the clock idle high
 * instead of low, the data sent on the edge from active to idle instead of
 * from idle to active, and sampled at the end instead of the middle.
 */
uint8_t buspirate_gpd_bp_spi_config(bool push_pull, bool idle_high,
				    bool active_to_idle, bool sample_end);

/* UART: each answers 0x01, the speed after each of its three bytes; a
 * written byte is answered with 0x01. */
#define BUSPIRATE_GPD_BP_UART_ECHO_ON 0x02
#define BUSPIRATE_GPD_BP_UART_ECHO_OFF 0x03
#define BUSPIRATE_GPD_BP_UART_SPEED 0x07
#define BUSPIRATE_GPD_BP_UART_BAUD_MIN 300U
#define BUSPIRATE_GPD_BP_UART_BAUD_MAX 1000000U
#define BUSPIRATE_GPD_BP_UART_BAUD_DEFAULT 300U
/* The divisor of a speed in bits per second, sent after
 * BUSPIRATE_GPD_BP_UART_SPEED high byte first; 0 out of the range. */
uint16_t buspirate_gpd_bp_uart_divisor(unsigned baud);
#define BUSPIRATE_GPD_BP_UART_FORMATS 4
/* "8N", "8E", "8O", "9N": the data bits and the parity. */
extern const char *const
    buspirate_gpd_bp_uart_formats[BUSPIRATE_GPD_BP_UART_FORMATS];
/* The outputs push-pull at 3.3 V instead of open drain, the format, two
 * stop bits instead of one, and the line idle low instead of high. */
uint8_t buspirate_gpd_bp_uart_config(bool push_pull, unsigned format,
				     bool two_stop, bool inverted);

/* What the device says of itself when it starts. */
struct buspirate_gpd_versions {
	char hardware[32];   /* "Bus Pirate v3.5" */
	char firmware[96];   /* "Firmware v6.1 r1676" */
	char bootloader[16]; /* "4.4" */
	char chip[48];	     /* "24FJ64GA002 B8" */
};

/*
 * Reads the versions out of what the text terminal printed. False when it
 * does not hold the line naming a Bus Pirate; the other fields are empty
 * when their line is missing.
 */
bool buspirate_gpd_bp_versions(const char *text, size_t length,
			       struct buspirate_gpd_versions *out);

/* Whether the hardware is a Bus Pirate v3 (v3a, v3b, v3.5, which is what a
 * v3.6 says it is). */
bool buspirate_gpd_bp_supported(const char *hardware);

#endif /* BUSPIRATE_GPD_BP_H */
