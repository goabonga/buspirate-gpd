/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "wire.h"

#include <errno.h>
#include <sys/socket.h>

static void test_values(void)
{
	struct buspirate_gpd_wire w;
	struct buspirate_gpd_reader r;
	char text[8];

	buspirate_gpd_wire_init(&w);
	buspirate_gpd_put_u32(&w, 0x01020304);
	buspirate_gpd_put_u64(&w, 0x1122334455667788ULL);
	buspirate_gpd_put_f64(&w, 2.5);
	buspirate_gpd_put_f64(&w, NAN);
	buspirate_gpd_put_str(&w, "hello");
	buspirate_gpd_put_bytes(&w, "xyz", 3);
	CHECK(!w.failed);
	/* Integers are big-endian whatever the machine. */
	CHECK(w.data[0] == 1 && w.data[3] == 4 && w.data[4] == 0x11);

	buspirate_gpd_reader_init(&r, w.data, w.size);
	CHECK(buspirate_gpd_get_u32(&r) == 0x01020304);
	CHECK(buspirate_gpd_get_u64(&r) == 0x1122334455667788ULL);
	CHECK(buspirate_gpd_get_f64(&r) == 2.5);
	CHECK(isnan(buspirate_gpd_get_f64(&r)));
	/* A string longer than the room given is cut, not overflowed. */
	buspirate_gpd_get_str(&r, text, 4);
	CHECK(strcmp(text, "hel") == 0);
	CHECK(!r.failed && r.left == 3);
	CHECK(memcmp(r.p, "xyz", 3) == 0);
	buspirate_gpd_wire_free(&w);
}

static void test_underflow(void)
{
	static const uint8_t data[] = {0, 0, 0, 9, 'a'};
	struct buspirate_gpd_reader r;
	char text[8];

	buspirate_gpd_reader_init(&r, data, sizeof(data));
	buspirate_gpd_get_str(&r, text, sizeof(text));
	/* The length announces more than there is. */
	CHECK(r.failed);
	CHECK(text[0] == '\0');
	/* Once failed, everything reads as zero. */
	CHECK(buspirate_gpd_get_u32(&r) == 0);

	buspirate_gpd_reader_init(&r, data, 3);
	CHECK(buspirate_gpd_get_u32(&r) == 0 && r.failed);
}

static void test_blobs(void)
{
	static const uint8_t bytes[] = {0x00, 0xff, 0x10};
	struct buspirate_gpd_wire w;
	struct buspirate_gpd_reader r;
	uint8_t out[4];

	buspirate_gpd_wire_init(&w);
	buspirate_gpd_put_blob(&w, bytes, sizeof(bytes));
	buspirate_gpd_put_blob(&w, NULL, 0);
	buspirate_gpd_put_blob(&w, bytes, sizeof(bytes));
	CHECK(!w.failed && w.size == 4 + 3 + 4 + 4 + 3);

	buspirate_gpd_reader_init(&r, w.data, w.size);
	CHECK(buspirate_gpd_get_blob(&r, out, sizeof(out)) == 3);
	CHECK(memcmp(out, bytes, 3) == 0);
	CHECK(buspirate_gpd_get_blob(&r, out, sizeof(out)) == 0 && !r.failed);
	/* A blob longer than the room given is refused, not cut. */
	CHECK(buspirate_gpd_get_blob(&r, out, 2) == 0 && r.failed);
	buspirate_gpd_wire_free(&w);
}

static void test_sections(void)
{
	struct buspirate_gpd_wire w;
	struct buspirate_gpd_reader r, sub;
	uint32_t tag;
	size_t mark;

	buspirate_gpd_wire_init(&w);
	mark = buspirate_gpd_wire_begin(&w, 7);
	buspirate_gpd_put_u32(&w, 42);
	buspirate_gpd_wire_end(&w, mark);
	mark = buspirate_gpd_wire_begin(&w, 8);
	buspirate_gpd_wire_end(&w, mark);

	buspirate_gpd_reader_init(&r, w.data, w.size);
	CHECK(buspirate_gpd_get_section(&r, &tag, &sub));
	CHECK(tag == 7 && sub.left == 4 && buspirate_gpd_get_u32(&sub) == 42);
	CHECK(buspirate_gpd_get_section(&r, &tag, &sub));
	CHECK(tag == 8 && sub.left == 0);
	CHECK(!buspirate_gpd_get_section(&r, &tag, &sub));

	/* A section longer than what remains is damaged. */
	w.data[7] = 99;
	buspirate_gpd_reader_init(&r, w.data, w.size);
	CHECK(!buspirate_gpd_get_section(&r, &tag, &sub) && r.failed);
	buspirate_gpd_wire_free(&w);
}

static void test_header(void)
{
	uint8_t h[BUSPIRATE_GPD_FRAME_HEADER];
	uint32_t length, version;
	int type;

	buspirate_gpd_frame_header_pack(h, BUSPIRATE_GPD_FRAME_STATE, 1234);
	CHECK(buspirate_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      0);
	CHECK(type == BUSPIRATE_GPD_FRAME_STATE && length == 1234);
	CHECK(version == BUSPIRATE_GPD_PROTOCOL_VERSION);

	h[0] ^= 0xffU;
	CHECK(buspirate_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EPROTO);
	h[0] ^= 0xffU;

	/* A newer protocol is reported with its version. */
	h[7] = BUSPIRATE_GPD_PROTOCOL_VERSION + 1U;
	CHECK(buspirate_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EPROTONOSUPPORT);
	CHECK(version == BUSPIRATE_GPD_PROTOCOL_VERSION + 1);
	h[7] = BUSPIRATE_GPD_PROTOCOL_VERSION;

	buspirate_gpd_frame_header_pack(h, BUSPIRATE_GPD_FRAME_STATE,
					BUSPIRATE_GPD_FRAME_MAX + 1);
	CHECK(buspirate_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EMSGSIZE);
}

static void test_frames(void)
{
	int fds[2];
	struct buspirate_gpd_wire payload;
	uint8_t header[BUSPIRATE_GPD_FRAME_HEADER];
	int type;

	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
	CHECK(buspirate_gpd_frame_send(fds[0], BUSPIRATE_GPD_FRAME_STATE, "abc",
				       3) == 0);
	CHECK(buspirate_gpd_frame_send(
		  fds[0], BUSPIRATE_GPD_FRAME_STATE_REQUEST, NULL, 0) == 0);
	buspirate_gpd_wire_init(&payload);
	CHECK(buspirate_gpd_frame_recv(fds[1], &type, &payload) == 0);
	CHECK(type == BUSPIRATE_GPD_FRAME_STATE && payload.size == 3);
	CHECK(memcmp(payload.data, "abc", 3) == 0);
	buspirate_gpd_wire_free(&payload);
	buspirate_gpd_wire_init(&payload);
	CHECK(buspirate_gpd_frame_recv(fds[1], &type, &payload) == 0);
	CHECK(type == BUSPIRATE_GPD_FRAME_STATE_REQUEST && payload.size == 0);
	buspirate_gpd_wire_free(&payload);

	/* The peer went away in the middle of a frame: a header announcing
	 * ten bytes, three of them, then nothing. */
	buspirate_gpd_frame_header_pack(header, BUSPIRATE_GPD_FRAME_STATE, 10);
	CHECK(write(fds[0], header, sizeof(header)) == sizeof(header));
	CHECK(write(fds[0], "abc", 3) == 3);
	CHECK(shutdown(fds[0], SHUT_WR) == 0);
	buspirate_gpd_wire_init(&payload);
	CHECK(buspirate_gpd_frame_recv(fds[1], &type, &payload) == ECONNRESET);
	buspirate_gpd_wire_free(&payload);
	close(fds[0]);
	close(fds[1]);
}

int main(void)
{
	test_values();
	test_underflow();
	test_blobs();
	test_sections();
	test_header();
	test_frames();
	if (failures)
		return 1;
	puts("wire tests passed");
	return 0;
}
