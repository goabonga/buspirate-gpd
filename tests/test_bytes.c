/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "bytes.h"
#include "fixture.h"

static bool parse(const char *text, uint8_t *out, size_t cap, size_t *count)
{
	char error[64] = "";
	bool ok = buspirate_gpd_bytes_parse(text, out, cap, count, error,
					    sizeof(error));

	/* A refusal says why, a success says nothing. */
	CHECK(ok == !error[0]);
	return ok;
}

static void test_hexadecimal(void)
{
	uint8_t out[8];
	size_t count;

	CHECK(parse("a0 1F,0x00\t0Xff 7", out, sizeof(out), &count));
	CHECK(count == 5 && memcmp(out, "\xa0\x1f\x00\xff\x07", 5) == 0);
	CHECK(parse("a01f00", out, sizeof(out), &count));
	CHECK(count == 3 && memcmp(out, "\xa0\x1f\x00", 3) == 0);
	CHECK(parse("0xdead", out, sizeof(out), &count));
	CHECK(count == 2 && out[0] == 0xde && out[1] == 0xad);
	CHECK(parse("", out, sizeof(out), &count) && count == 0);
	CHECK(parse("  , ", out, sizeof(out), &count) && count == 0);
}

static void test_text(void)
{
	uint8_t out[16];
	size_t count;

	CHECK(parse("\"AT\\r\\n\" 00", out, sizeof(out), &count));
	CHECK(count == 5 && memcmp(out, "AT\r\n\0", 5) == 0);
	CHECK(parse("\"a\\t\\0\\\\\\\"\"", out, sizeof(out), &count));
	CHECK(count == 5 && memcmp(out, "a\t\0\\\"", 5) == 0);
	CHECK(parse("41\"B\"43", out, sizeof(out), &count));
	CHECK(count == 3 && memcmp(out, "ABC", 3) == 0);
	CHECK(parse("\"\"", out, sizeof(out), &count) && count == 0);
}

static void test_refusals(void)
{
	static const char *const bad[] = {
	    "zz",     "a0 g1",	 "0x",	  "abc",      "a0-1f",
	    "\"open", "\"\\q\"", "\"a\\", "12 0x123", "1 2 3 4 5",
	};
	uint8_t out[4];
	size_t count;

	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		CHECK(!parse(bad[i], out, sizeof(out), &count));
		CHECK(count == 0);
	}
	/* As many bytes as the room, not one more. */
	CHECK(parse("1 2 3 4", out, sizeof(out), &count) && count == 4);
	CHECK(!parse("\"abcde\"", out, sizeof(out), &count));
	CHECK(!parse("0102030405", out, sizeof(out), &count));
}

static void test_format(void)
{
	static const uint8_t data[] = {0x00, 0x41, 0x7e, 0x7f, 0xff, ' '};
	char text[32];

	buspirate_gpd_bytes_hex(data, sizeof(data), text, sizeof(text));
	CHECK(strcmp(text, "00 41 7e 7f ff 20") == 0);
	buspirate_gpd_bytes_hex(data, 0, text, sizeof(text));
	CHECK(text[0] == '\0');
	/* What does not fit is left out, whole bytes only. */
	buspirate_gpd_bytes_hex(data, sizeof(data), text, 8);
	CHECK(strcmp(text, "00 41") == 0);
	buspirate_gpd_bytes_ascii(data, sizeof(data), text, sizeof(text));
	CHECK(strcmp(text, ".A~.. ") == 0);
	buspirate_gpd_bytes_ascii(data, sizeof(data), text, 3);
	CHECK(strcmp(text, ".A") == 0);
}

int main(void)
{
	test_hexadecimal();
	test_text();
	test_refusals();
	test_format();
	if (failures)
		return 1;
	puts("bytes tests passed");
	return 0;
}
