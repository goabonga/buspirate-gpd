/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_WIRE_H
#define BUSPIRATE_GPD_WIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * What buspirate and buspirate-daemon say to one another. A message is a
 * frame: a header of four big-endian words (magic, protocol version, type,
 * payload length) and the payload. Integers are big-endian, floating point
 * numbers their IEEE 754 bits as a 64-bit integer, strings and blobs a length
 * and their bytes, so that machines of any kind can talk. Payloads are made
 * of sections (tag, length, contents): a reader skips the tags it does not
 * know.
 */
#define BUSPIRATE_GPD_PROTOCOL_VERSION 1
#define BUSPIRATE_GPD_FRAME_MAGIC 0x42504431UL /* "BPD1" */
#define BUSPIRATE_GPD_FRAME_HEADER 16
#define BUSPIRATE_GPD_FRAME_MAX 1048576UL

enum buspirate_gpd_frame_type {
	/* The client asks for the state of the device. */
	BUSPIRATE_GPD_FRAME_STATE_REQUEST = 1,
	/* The daemon answers with the state. */
	BUSPIRATE_GPD_FRAME_STATE = 2,
	/* The client asks for an operation on the device. */
	BUSPIRATE_GPD_FRAME_COMMAND = 3,
	/* The daemon answers with the result of the operation. */
	BUSPIRATE_GPD_FRAME_RESULT = 4,
};

/* A buffer being written. Once an allocation failed, failed stays set. */
struct buspirate_gpd_wire {
	uint8_t *data;
	size_t size, capacity;
	bool failed;
};

void buspirate_gpd_wire_init(struct buspirate_gpd_wire *w);
void buspirate_gpd_wire_free(struct buspirate_gpd_wire *w);
void buspirate_gpd_wire_clear(struct buspirate_gpd_wire *w);

void buspirate_gpd_put_u32(struct buspirate_gpd_wire *w, uint32_t value);
void buspirate_gpd_put_u64(struct buspirate_gpd_wire *w, uint64_t value);
void buspirate_gpd_put_f64(struct buspirate_gpd_wire *w, double value);
void buspirate_gpd_put_str(struct buspirate_gpd_wire *w, const char *text);
/* Appends a length and that many bytes. */
void buspirate_gpd_put_blob(struct buspirate_gpd_wire *w, const void *data,
			    size_t size);
/* Appends bytes as they are. */
void buspirate_gpd_put_bytes(struct buspirate_gpd_wire *w, const void *data,
			     size_t size);

/*
 * Starts a section and returns its mark; buspirate_gpd_wire_end() with that
 * mark writes the length of what was put in between.
 */
size_t buspirate_gpd_wire_begin(struct buspirate_gpd_wire *w, uint32_t tag);
void buspirate_gpd_wire_end(struct buspirate_gpd_wire *w, size_t mark);

/* A buffer being read. Reading past its end sets failed and returns zero. */
struct buspirate_gpd_reader {
	const uint8_t *p;
	size_t left;
	bool failed;
};

void buspirate_gpd_reader_init(struct buspirate_gpd_reader *r, const void *data,
			       size_t size);

uint32_t buspirate_gpd_get_u32(struct buspirate_gpd_reader *r);
uint64_t buspirate_gpd_get_u64(struct buspirate_gpd_reader *r);
double buspirate_gpd_get_f64(struct buspirate_gpd_reader *r);
/* Copies at most size - 1 bytes; the rest of a longer string is skipped. */
void buspirate_gpd_get_str(struct buspirate_gpd_reader *r, char *out,
			   size_t size);

/*
 * Reads a blob of at most cap bytes into out and returns its size; a longer
 * one sets failed and returns 0.
 */
size_t buspirate_gpd_get_blob(struct buspirate_gpd_reader *r, uint8_t *out,
			      size_t cap);

/*
 * Reads the next section: its tag, and a reader over its contents. Returns
 * false at the end of r, or, with r.failed set, when the section is longer
 * than what remains.
 */
bool buspirate_gpd_get_section(struct buspirate_gpd_reader *r, uint32_t *tag,
			       struct buspirate_gpd_reader *sub);

void buspirate_gpd_frame_header_pack(uint8_t out[BUSPIRATE_GPD_FRAME_HEADER],
				     int type, uint32_t length);

/*
 * Checks a header: 0, EPROTO for a bad magic, EPROTONOSUPPORT for another
 * protocol version (given back in version), EMSGSIZE for a payload over
 * BUSPIRATE_GPD_FRAME_MAX.
 */
int buspirate_gpd_frame_header_unpack(
    const uint8_t in[BUSPIRATE_GPD_FRAME_HEADER], int *type, uint32_t *length,
    uint32_t *version);

/* Writes a frame to fd. Returns 0 or an errno value. */
int buspirate_gpd_frame_send(int fd, int type, const void *payload,
			     size_t length);

/*
 * Reads a frame from fd into payload (which must be initialised). Returns 0
 * or an errno value, as buspirate_gpd_frame_header_unpack() does, or ECONNRESET
 * when the peer closed before the end of the frame.
 */
int buspirate_gpd_frame_recv(int fd, int *type,
			     struct buspirate_gpd_wire *payload);

#endif /* BUSPIRATE_GPD_WIRE_H */
