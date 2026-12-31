/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "bytes.h"

#include <stdio.h>
#include <string.h>

static int digit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static bool failure(char *error, size_t cap, const char *message)
{
	snprintf(error, cap, "%s", message);
	return false;
}

struct sink {
	uint8_t *out;
	size_t cap, count;
};

static bool push(struct sink *sink, unsigned value)
{
	if (sink->count == sink->cap)
		return false;
	sink->out[sink->count++] = (uint8_t)value;
	return true;
}

/* A text between quotes, from after the opening one; the closing one, or
 * NULL with a message. */
static const char *quoted(const char *p, struct sink *sink, char *error,
			  size_t cap)
{
	for (; *p != '"'; p++) {
		unsigned value = (unsigned char)*p;

		if (!*p) {
			failure(error, cap, "a text is not closed");
			return NULL;
		}
		if (*p == '\\') {
			static const char names[] = "rnt0\\\"";
			static const char values[] = "\r\n\t\0\\\"";
			const char *at = *++p ? strchr(names, *p) : NULL;

			if (!at) {
				failure(error, cap, "unknown escape in a text");
				return NULL;
			}
			value = (unsigned char)values[at - names];
		}
		if (!push(sink, value)) {
			failure(error, cap, "too many bytes");
			return NULL;
		}
	}
	return p;
}

/* A run of hexadecimal digits; its end, or NULL with a message. */
static const char *hexadecimal(const char *p, struct sink *sink, char *error,
			       size_t cap)
{
	size_t digits = 0;

	if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
		p += 2;
	while (digit(p[digits]) >= 0)
		digits++;
	if (!digits || (p[digits] && !strchr(" ,\t\"", p[digits]))) {
		failure(error, cap, "expected hexadecimal bytes or \"text\"");
		return NULL;
	}
	if (digits > 2 && digits % 2) {
		failure(error, cap, "a run of bytes has an odd digit");
		return NULL;
	}
	if (digits == 1) {
		if (!push(sink, (unsigned)digit(*p))) {
			failure(error, cap, "too many bytes");
			return NULL;
		}
		return p + 1;
	}
	for (size_t i = 0; i < digits; i += 2)
		if (!push(sink, (unsigned)digit(p[i]) << 4U |
				    (unsigned)digit(p[i + 1]))) {
			failure(error, cap, "too many bytes");
			return NULL;
		}
	return p + digits;
}

bool buspirate_gpd_bytes_parse(const char *text, uint8_t *out, size_t cap,
			       size_t *count, char *error, size_t error_cap)
{
	struct sink sink = {.out = out, .cap = cap};
	const char *p = text;

	*count = 0;
	while (*p) {
		if (*p == ' ' || *p == ',' || *p == '\t') {
			p++;
			continue;
		}
		if (*p == '"') {
			p = quoted(p + 1, &sink, error, error_cap);
			if (p)
				p++;
		} else {
			p = hexadecimal(p, &sink, error, error_cap);
		}
		if (!p)
			return false;
	}
	*count = sink.count;
	return true;
}

void buspirate_gpd_bytes_hex(const uint8_t *data, size_t size, char *out,
			     size_t cap)
{
	size_t used = 0;

	if (!cap)
		return;
	out[0] = '\0';
	for (size_t i = 0; i < size && used + 4 <= cap; i++)
		used += (size_t)snprintf(out + used, cap - used, "%s%02x",
					 i ? " " : "", data[i]);
}

void buspirate_gpd_bytes_ascii(const uint8_t *data, size_t size, char *out,
			       size_t cap)
{
	size_t i = 0;

	if (!cap)
		return;
	for (; i < size && i + 1 < cap; i++)
		out[i] = data[i] >= ' ' && data[i] <= '~' ? (char)data[i] : '.';
	out[i] = '\0';
}
