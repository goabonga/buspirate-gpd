/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_BYTES_H
#define BUSPIRATE_GPD_BYTES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The most bytes one operation writes or reads. */
#define BUSPIRATE_GPD_BYTES_MAX 256

/*
 * Reads the bytes a user typed: hexadecimal bytes ("a0", "0x1f"), runs of
 * them ("a01f"), and texts between double quotes with the escapes \r, \n,
 * \t, \0, \\ and \", separated by spaces or commas. False with a message in
 * error when the text is not that, or holds more than cap bytes.
 */
bool buspirate_gpd_bytes_parse(const char *text, uint8_t *out, size_t cap,
			       size_t *count, char *error, size_t error_cap);

/* Writes the bytes as "a0 1f 00"; what does not fit is left out. */
void buspirate_gpd_bytes_hex(const uint8_t *data, size_t size, char *out,
			     size_t cap);

/* Writes the bytes as text, a dot for each one that is not printable. */
void buspirate_gpd_bytes_ascii(const uint8_t *data, size_t size, char *out,
			       size_t cap);

#endif /* BUSPIRATE_GPD_BYTES_H */
