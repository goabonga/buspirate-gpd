/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "state.h"

static struct buspirate_gpd_log log_a, log_b;

static void test_log(void)
{
	struct buspirate_gpd_log *log = &log_a;

	buspirate_gpd_log_init(log);
	buspirate_gpd_log_add(log, 1.5, BUSPIRATE_GPD_LOG_WRITE, "I2C",
			      "write 0x%02x: %s", 0x50, "a0 00");
	CHECK(log->count == 1 && log->next == 1);
	CHECK(buspirate_gpd_log_at(log, 0)->seq == 0);
	CHECK(buspirate_gpd_log_at(log, 0)->time == 1.5);
	CHECK(buspirate_gpd_log_at(log, 0)->level == BUSPIRATE_GPD_LOG_WRITE);
	CHECK(strcmp(buspirate_gpd_log_at(log, 0)->source, "I2C") == 0);
	CHECK(strcmp(buspirate_gpd_log_at(log, 0)->message,
		     "write 0x50: a0 00") == 0);
	/* The oldest lines go first; the sequences go on. */
	for (int i = 0; i < BUSPIRATE_GPD_LOG_MAX + 9; i++)
		buspirate_gpd_log_add(log, 2, BUSPIRATE_GPD_LOG_INFO,
				      "a source far too long", "line %d", i);
	CHECK(log->count == BUSPIRATE_GPD_LOG_MAX);
	CHECK(log->next == BUSPIRATE_GPD_LOG_MAX + 10);
	CHECK(buspirate_gpd_log_at(log, 0)->seq == 10);
	CHECK(strcmp(buspirate_gpd_log_at(log, 0)->message, "line 9") == 0);
	CHECK(strlen(buspirate_gpd_log_at(log, 0)->source) == 15);
	CHECK(buspirate_gpd_log_at(log, BUSPIRATE_GPD_LOG_MAX - 1)->seq ==
	      BUSPIRATE_GPD_LOG_MAX + 9);
}

static void test_defaults(void)
{
	struct buspirate_gpd_state s;

	buspirate_gpd_state_init(&s);
	CHECK(!s.present && !s.path[0] && !s.note[0]);
	CHECK(s.mode == BUSPIRATE_GPD_MODE_HIZ);
	s.power = s.pullups = s.aux = s.cs = s.monitor = s.measured = true;
	s.i2c_speed = 0;
	s.spi_speed = 7;
	s.spi_push_pull = s.spi_idle_high = s.spi_sample_end = true;
	s.spi_active_to_idle = false;
	s.uart_baud = 9600;
	s.uart_format = 2;
	s.uart_push_pull = s.uart_two_stop = s.uart_inverted = true;
	/* Entering a mode turns everything off and takes its settings back
	 * to what the device starts with. */
	buspirate_gpd_state_enter(&s, BUSPIRATE_GPD_MODE_SPI);
	CHECK(s.mode == BUSPIRATE_GPD_MODE_SPI);
	CHECK(!s.power && !s.pullups && !s.aux && !s.monitor);
	/* CS is high until switched, in a bus mode. */
	CHECK(s.cs);
	CHECK(!s.measured);
	CHECK(s.i2c_speed == 3 && s.spi_speed == 1);
	CHECK(!s.spi_push_pull && !s.spi_idle_high && !s.spi_sample_end);
	CHECK(s.spi_active_to_idle);
	CHECK(s.uart_baud == 300 && s.uart_format == 0);
	CHECK(!s.uart_push_pull && !s.uart_two_stop && !s.uart_inverted);
}

static void fill(struct buspirate_gpd_state *s)
{
	buspirate_gpd_state_init(s);
	s->present = true;
	snprintf(s->path, sizeof(s->path), "/dev/ttyUSB0");
	snprintf(s->versions.hardware, sizeof(s->versions.hardware),
		 "Bus Pirate v3.5");
	snprintf(s->versions.firmware, sizeof(s->versions.firmware),
		 "Firmware v6.1 r1676");
	snprintf(s->versions.bootloader, sizeof(s->versions.bootloader), "4.4");
	snprintf(s->versions.chip, sizeof(s->versions.chip), "24FJ64GA002 B8");
	snprintf(s->note, sizeof(s->note), "a note");
	s->mode = BUSPIRATE_GPD_MODE_UART;
	s->power = s->aux = s->monitor = true;
	s->i2c_speed = 2;
	s->spi_speed = 6;
	s->spi_push_pull = s->spi_sample_end = true;
	s->spi_active_to_idle = false;
	s->uart_baud = 115200;
	s->uart_format = 3;
	s->uart_two_stop = true;
	s->measured = true;
	s->pins = 0x15;
	s->volts = 3.27;
}

static void test_state_round_trip(void)
{
	struct buspirate_gpd_state in, out;
	struct buspirate_gpd_wire w;

	fill(&in);
	buspirate_gpd_log_init(&log_a);
	buspirate_gpd_log_add(&log_a, 10, BUSPIRATE_GPD_LOG_INFO, "device",
			      "one");
	buspirate_gpd_log_add(&log_a, 11, BUSPIRATE_GPD_LOG_READ, "UART",
			      "two");
	buspirate_gpd_log_add(&log_a, 12, BUSPIRATE_GPD_LOG_ERROR, "UART",
			      "three");
	buspirate_gpd_wire_init(&w);
	buspirate_gpd_state_encode(&w, &in, &log_a, 1);
	CHECK(!w.failed);

	buspirate_gpd_log_init(&log_b);
	memset(&out, 0xff, sizeof(out));
	CHECK(buspirate_gpd_state_decode(&out, &log_b, w.data, w.size));
	CHECK(out.present && strcmp(out.path, "/dev/ttyUSB0") == 0);
	CHECK(strcmp(out.versions.hardware, "Bus Pirate v3.5") == 0);
	CHECK(strcmp(out.versions.firmware, "Firmware v6.1 r1676") == 0);
	CHECK(strcmp(out.versions.bootloader, "4.4") == 0);
	CHECK(strcmp(out.versions.chip, "24FJ64GA002 B8") == 0);
	CHECK(strcmp(out.note, "a note") == 0);
	CHECK(out.mode == BUSPIRATE_GPD_MODE_UART);
	CHECK(out.power && !out.pullups && out.aux && !out.cs && out.monitor);
	CHECK(out.i2c_speed == 2 && out.spi_speed == 6);
	CHECK(out.spi_push_pull && !out.spi_idle_high);
	CHECK(!out.spi_active_to_idle && out.spi_sample_end);
	CHECK(out.uart_baud == 115200 && out.uart_format == 3);
	CHECK(!out.uart_push_pull && out.uart_two_stop && !out.uart_inverted);
	CHECK(out.measured && out.pins == 0x15 && out.volts == 3.27);
	/* The lines from the sequence asked for, and where the log is at. */
	CHECK(log_b.count == 2 && log_b.next == 3);
	CHECK(buspirate_gpd_log_at(&log_b, 0)->seq == 1);
	CHECK(buspirate_gpd_log_at(&log_b, 0)->time == 11);
	CHECK(buspirate_gpd_log_at(&log_b, 0)->level == BUSPIRATE_GPD_LOG_READ);
	CHECK(strcmp(buspirate_gpd_log_at(&log_b, 0)->source, "UART") == 0);
	CHECK(strcmp(buspirate_gpd_log_at(&log_b, 1)->message, "three") == 0);

	/* A second state adds its lines to the ones already there. */
	buspirate_gpd_wire_clear(&w);
	buspirate_gpd_log_add(&log_a, 13, BUSPIRATE_GPD_LOG_INFO, "UART",
			      "four");
	buspirate_gpd_state_encode(&w, &in, &log_a, log_b.next);
	CHECK(buspirate_gpd_state_decode(&out, &log_b, w.data, w.size));
	CHECK(log_b.count == 3 && log_b.next == 4);
	CHECK(strcmp(buspirate_gpd_log_at(&log_b, 2)->message, "four") == 0);
	buspirate_gpd_wire_free(&w);
}

static void test_state_damage(void)
{
	struct buspirate_gpd_state in, out;
	struct buspirate_gpd_wire w;
	struct buspirate_gpd_reader r, sub;
	uint32_t tag;
	size_t mode_at;

	fill(&in);
	buspirate_gpd_log_init(&log_a);
	buspirate_gpd_log_add(&log_a, 10, BUSPIRATE_GPD_LOG_INFO, "device",
			      "one");
	buspirate_gpd_wire_init(&w);
	buspirate_gpd_state_encode(&w, &in, &log_a, 0);
	/* Cut anywhere, a state is refused or lacks its last sections; it is
	 * never read past its end. */
	for (size_t size = 0; size < w.size; size++) {
		buspirate_gpd_log_init(&log_b);
		if (buspirate_gpd_state_decode(&out, &log_b, w.data, size))
			CHECK(log_b.count == 0);
	}
	/* A mode outside the known ones would index past their names. */
	buspirate_gpd_log_init(&log_b);
	buspirate_gpd_reader_init(&r, w.data, w.size);
	CHECK(buspirate_gpd_get_section(&r, &tag, &sub));
	CHECK(buspirate_gpd_get_section(&r, &tag, &sub));
	CHECK(tag == BUSPIRATE_GPD_SECTION_MODE);
	mode_at = (size_t)(sub.p - w.data);
	w.data[mode_at + 3] = BUSPIRATE_GPD_MODE_COUNT;
	CHECK(!buspirate_gpd_state_decode(&out, &log_b, w.data, w.size));
	buspirate_gpd_wire_free(&w);

	/* Sections of a newer daemon are skipped. */
	buspirate_gpd_wire_init(&w);
	buspirate_gpd_wire_end(&w, buspirate_gpd_wire_begin(&w, 99));
	CHECK(buspirate_gpd_state_decode(&out, &log_b, w.data, w.size));
	CHECK(!out.present);
	buspirate_gpd_wire_free(&w);
}

static void test_since(void)
{
	struct buspirate_gpd_wire w;
	struct buspirate_gpd_reader r;

	buspirate_gpd_wire_init(&w);
	buspirate_gpd_since_encode(&w, 0x1234567890ULL);
	buspirate_gpd_reader_init(&r, w.data, w.size);
	CHECK(buspirate_gpd_since_decode(&r) == 0x1234567890ULL);
	buspirate_gpd_reader_init(&r, w.data, 0);
	CHECK(buspirate_gpd_since_decode(&r) == 0 && !r.failed);
	buspirate_gpd_wire_free(&w);
}

static void test_command(void)
{
	struct buspirate_gpd_command in = {
	    .op = BUSPIRATE_GPD_OP_TRANSFER,
	    .mode = 2,
	    .speed = 115200,
	    .push_pull = true,
	    .active_to_idle = true,
	    .format = 3,
	    .inverted = true,
	    .target = BUSPIRATE_GPD_SWITCH_AUX,
	    .on = true,
	    .address = 0x50,
	    .read = 16,
	    .size = 3,
	    .data = {0xa0, 0x00, 0xff},
	};
	struct buspirate_gpd_command out;
	struct buspirate_gpd_wire w;
	struct buspirate_gpd_reader r;

	buspirate_gpd_wire_init(&w);
	buspirate_gpd_command_encode(&w, &in);
	buspirate_gpd_reader_init(&r, w.data, w.size);
	CHECK(buspirate_gpd_command_decode(&out, &r));
	CHECK(out.op == BUSPIRATE_GPD_OP_TRANSFER && out.mode == 2);
	CHECK(out.speed == 115200 && out.push_pull && !out.idle_high);
	CHECK(out.active_to_idle && !out.sample_end && out.format == 3);
	CHECK(!out.two_stop && out.inverted);
	CHECK(out.target == BUSPIRATE_GPD_SWITCH_AUX && out.on);
	CHECK(out.address == 0x50 && out.read == 16 && out.size == 3);
	CHECK(memcmp(out.data, in.data, 3) == 0);
	for (size_t size = 0; size < w.size; size++) {
		buspirate_gpd_reader_init(&r, w.data, size);
		CHECK(!buspirate_gpd_command_decode(&out, &r));
	}
	/* More bytes than an operation takes. */
	w.data[w.size - 3 - 2] = 2;
	buspirate_gpd_reader_init(&r, w.data, w.size);
	CHECK(!buspirate_gpd_command_decode(&out, &r));
	buspirate_gpd_wire_free(&w);
	CHECK(strcmp(buspirate_gpd_switch_name(0), "power supplies") == 0);
	CHECK(strcmp(buspirate_gpd_switch_name(3), "CS") == 0);
	CHECK(strcmp(buspirate_gpd_switch_name(4), "?") == 0);
}

static void test_result(void)
{
	struct buspirate_gpd_result in = {BUSPIRATE_GPD_STATUS_BUS,
					  "no acknowledge"};
	struct buspirate_gpd_result out;
	struct buspirate_gpd_wire w;

	buspirate_gpd_wire_init(&w);
	buspirate_gpd_result_encode(&w, &in);
	CHECK(buspirate_gpd_result_decode(&out, w.data, w.size));
	CHECK(out.status == BUSPIRATE_GPD_STATUS_BUS);
	CHECK(strcmp(out.message, "no acknowledge") == 0);
	CHECK(!buspirate_gpd_result_decode(&out, w.data, w.size - 1));
	CHECK(!buspirate_gpd_result_decode(&out, w.data, 2));
	buspirate_gpd_wire_free(&w);
}

int main(void)
{
	test_log();
	test_defaults();
	test_state_round_trip();
	test_state_damage();
	test_since();
	test_command();
	test_result();
	if (failures)
		return 1;
	puts("state tests passed");
	return 0;
}
