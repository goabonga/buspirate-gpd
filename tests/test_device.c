/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/* The device driver against the simulated Bus Pirate of sim.h. */

#include "device.h"
#include "fixture.h"
#include "sim.h"

#include <sys/file.h>

static struct buspirate_gpd_device device;
static struct sim sim;

static void start(enum sim_kind kind)
{
	sim_plug(&sim, kind);
	buspirate_gpd_device_init(&device);
	device.reply_ms = 200;
	device.probe_ms = 60;
	device.banner_ms = 300;
}

static bool take(enum sim_kind kind)
{
	start(kind);
	return buspirate_gpd_device_take(&device, sim.slave);
}

static void stop(void)
{
	buspirate_gpd_device_release(&device);
	sim_unplug(&sim);
}

static struct buspirate_gpd_result run(struct buspirate_gpd_command command)
{
	struct buspirate_gpd_result result;

	buspirate_gpd_device_run(&device, &command, &result);
	return result;
}

static uint32_t enter(uint32_t mode)
{
	return run((struct buspirate_gpd_command){.op = BUSPIRATE_GPD_OP_MODE,
						  .mode = mode})
	    .status;
}

static uint32_t set(uint32_t target, bool on)
{
	return run((struct buspirate_gpd_command){.op = BUSPIRATE_GPD_OP_SWITCH,
						  .target = target,
						  .on = on})
	    .status;
}

/* Whether a line of the log holds the text. */
static bool logged(const char *text)
{
	for (size_t i = 0; i < device.log.count; i++)
		if (strstr(buspirate_gpd_log_at(&device.log, i)->message, text))
			return true;
	return false;
}

static const struct buspirate_gpd_log_entry *last(void)
{
	return buspirate_gpd_log_at(&device.log, device.log.count - 1);
}

static void test_take_and_release(void)
{
	CHECK(take(SIM_V3));
	CHECK(device.state.present && device.fd >= 0);
	CHECK(strcmp(device.state.path, sim.slave) == 0);
	CHECK(strcmp(device.state.versions.hardware, "Bus Pirate v3.5") == 0);
	CHECK(strcmp(device.state.versions.firmware, "Firmware v6.1 r1676") ==
	      0);
	CHECK(strcmp(device.state.versions.bootloader, "4.4") == 0);
	CHECK(strcmp(device.state.versions.chip, "24FJ64GA002 B8") == 0);
	CHECK(device.state.mode == BUSPIRATE_GPD_MODE_HIZ);
	CHECK(!device.state.note[0]);
	/* Restarted once to read its versions, then in its binary mode. */
	CHECK(sim.mode == SIM_BBIO && sim.restarts == 1);
	CHECK(logged("Bus Pirate v3.5 on "));
	CHECK(strcmp(last()->source, "HiZ") == 0);

	CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, true) == 0);
	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == 0);
	CHECK(set(BUSPIRATE_GPD_SWITCH_PULLUPS, true) == 0);
	buspirate_gpd_device_release(&device);
	/* Left in its terminal, restarted, everything off. */
	CHECK(device.fd < 0 && !device.state.present);
	CHECK(sim.mode == SIM_TEXT && sim.restarts == 2);
	CHECK(!sim.power && !sim.pullups && !sim.bridged);
	sim_unplug(&sim);
}

static void test_other_firmwares(void)
{
	CHECK(take(SIM_COMMUNITY));
	CHECK(strcmp(device.state.versions.firmware,
		     "Community Firmware v7.1") == 0);
	CHECK(strcmp(device.state.versions.bootloader, "4.5") == 0);
	stop();
	/* A firmware that prints nothing when it starts is asked. */
	CHECK(take(SIM_QUIET));
	CHECK(strcmp(device.state.versions.hardware, "Bus Pirate v3.5") == 0);
	stop();
}

static void test_taken_from_a_bus_mode(void)
{
	CHECK(take(SIM_V3));
	CHECK(enter(BUSPIRATE_GPD_MODE_SPI) == 0);
	CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, true) == 0 && sim.power);
	/* The daemon dies without a word; the next one takes the device. */
	buspirate_gpd_device_lost(&device, "forgotten");
	CHECK(sim.mode == SIM_SPI);
	CHECK(buspirate_gpd_device_take(&device, sim.slave));
	CHECK(sim.mode == SIM_BBIO && !sim.power);
	CHECK(device.state.mode == BUSPIRATE_GPD_MODE_HIZ);
	stop();
}

static void test_not_a_bus_pirate(void)
{
	CHECK(!take(SIM_SILENT));
	CHECK(!device.state.present && device.fd < 0);
	CHECK(strstr(device.state.note, "no Bus Pirate answered the probe"));
	CHECK(strstr(device.state.note, sim.slave));
	/* It was sent twenty zero bytes and nothing else. */
	CHECK(sim.received_count == 20 && sim_only_zeros(&sim));
	sim_unplug(&sim);

	CHECK(!take(SIM_GARBAGE));
	CHECK(strstr(device.state.note, "no Bus Pirate answered the probe"));
	CHECK(sim_only_zeros(&sim));
	sim_unplug(&sim);

	CHECK(!take(SIM_NAMELESS));
	CHECK(strstr(device.state.note, "did not give its versions"));
	CHECK(device.fd < 0);
	sim_unplug(&sim);

	CHECK(!take(SIM_V4));
	CHECK(strstr(device.state.note, "Bus Pirate v4 is not supported"));
	/* Left in its terminal, not taken to the binary mode again. */
	CHECK(sim.mode == SIM_TEXT);
	sim_unplug(&sim);
}

static void test_ports_that_cannot_be_taken(void)
{
	int other;

	fixture_put("file", "not a terminal");
	buspirate_gpd_device_init(&device);
	CHECK(!buspirate_gpd_device_take(&device, fixture_path("file")));
	CHECK(strstr(device.state.note, "file: "));
	CHECK(!buspirate_gpd_device_take(&device, fixture_path("missing")));
	CHECK(strstr(device.state.note, "missing: No such file"));

	/* Another program holds the port: nothing is sent. */
	start(SIM_V3);
	other = open(sim.slave, O_RDWR | O_NOCTTY);
	CHECK(other >= 0 && flock(other, LOCK_EX | LOCK_NB) == 0);
	CHECK(!buspirate_gpd_device_take(&device, sim.slave));
	CHECK(strstr(device.state.note, "used by another program"));
	CHECK(sim.received_count == 0);
	close(other);
	sim_unplug(&sim);
}

static void test_modes(void)
{
	CHECK(take(SIM_V3));
	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == 0 && sim.mode == SIM_I2C);
	CHECK(device.state.mode == BUSPIRATE_GPD_MODE_I2C);
	CHECK(strcmp(last()->source, "I2C") == 0);
	CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, true) == 0 && sim.power);
	/* Changing the mode turns everything off. */
	CHECK(enter(BUSPIRATE_GPD_MODE_SPI) == 0 && sim.mode == SIM_SPI);
	CHECK(!sim.power && !device.state.power);
	CHECK(enter(BUSPIRATE_GPD_MODE_UART) == 0 && sim.mode == SIM_UART);
	CHECK(enter(BUSPIRATE_GPD_MODE_HIZ) == 0 && sim.mode == SIM_BBIO);
	CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, true) == 0 && sim.power);
	CHECK(enter(BUSPIRATE_GPD_MODE_HIZ) == 0 && !sim.power);
	CHECK(enter(BUSPIRATE_GPD_MODE_COUNT) == BUSPIRATE_GPD_STATUS_INVALID);
	CHECK(run((struct buspirate_gpd_command){.op = 99}).status ==
	      BUSPIRATE_GPD_STATUS_INVALID);
	stop();
	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == BUSPIRATE_GPD_STATUS_ABSENT);
}

static void test_switches(void)
{
	CHECK(take(SIM_V3));
	/* In HiZ the supplies and the pull-ups, the pins staying inputs. */
	CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, true) == 0);
	CHECK(sim.power && !sim.pullups && device.state.power);
	CHECK(set(BUSPIRATE_GPD_SWITCH_PULLUPS, true) == 0);
	CHECK(sim.power && sim.pullups);
	CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, false) == 0);
	CHECK(!sim.power && sim.pullups && !device.state.power);
	CHECK(logged("power supplies off"));
	CHECK(set(BUSPIRATE_GPD_SWITCH_AUX, true) == BUSPIRATE_GPD_STATUS_MODE);
	CHECK(set(BUSPIRATE_GPD_SWITCH_CS, true) == BUSPIRATE_GPD_STATUS_MODE);
	CHECK(set(BUSPIRATE_GPD_SWITCH_COUNT, true) ==
	      BUSPIRATE_GPD_STATUS_INVALID);

	for (uint32_t mode = BUSPIRATE_GPD_MODE_SPI;
	     mode <= BUSPIRATE_GPD_MODE_UART; mode++) {
		CHECK(enter(mode) == 0);
		/* The pins are set with the supplies: CS stays high until
		 * it is switched. */
		CHECK(device.state.cs && !device.state.aux);
		CHECK(set(BUSPIRATE_GPD_SWITCH_AUX, true) == 0);
		CHECK(sim.aux && !sim.power && !sim.pullups && sim.cs);
		CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, true) == 0);
		CHECK(set(BUSPIRATE_GPD_SWITCH_CS, false) == 0);
		CHECK(sim.aux && sim.power && !sim.pullups && !sim.cs);
		CHECK(set(BUSPIRATE_GPD_SWITCH_AUX, false) == 0);
		CHECK(!sim.aux && sim.power && !sim.cs);
		CHECK(device.state.power && !device.state.cs);
		CHECK(!device.state.aux && !device.state.pullups);
		CHECK(set(BUSPIRATE_GPD_SWITCH_CS, true) == 0);
		CHECK(sim.cs && device.state.cs);
	}
	CHECK(logged("AUX high") && logged("CS high"));
	stop();
}

static void test_settings(void)
{
	struct buspirate_gpd_command c = {.op = BUSPIRATE_GPD_OP_CONFIGURE};

	CHECK(take(SIM_V3));
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_MODE);

	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == 0);
	c.speed = 2;
	CHECK(run(c).status == 0 && sim.speed == 2);
	CHECK(device.state.i2c_speed == 2 && logged("100 kHz"));
	c.speed = 4;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);

	CHECK(enter(BUSPIRATE_GPD_MODE_SPI) == 0);
	c.speed = 7;
	c.push_pull = c.sample_end = true;
	CHECK(run(c).status == 0 && sim.speed == 7 && sim.config == 0x9);
	CHECK(device.state.spi_speed == 7 && device.state.spi_push_pull);
	CHECK(!device.state.spi_idle_high && !device.state.spi_active_to_idle);
	CHECK(device.state.spi_sample_end);
	c.speed = 8;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);

	CHECK(enter(BUSPIRATE_GPD_MODE_UART) == 0);
	c = (struct buspirate_gpd_command){.op = BUSPIRATE_GPD_OP_CONFIGURE,
					   .speed = 115200,
					   .format = 1,
					   .two_stop = true};
	CHECK(run(c).status == 0);
	/* The speed as its divisor, never a preset the firmwares number
	 * differently. */
	CHECK(sim.divisor == 34 && sim.config == 0x06);
	CHECK(device.state.uart_baud == 115200);
	CHECK(device.state.uart_format == 1 && device.state.uart_two_stop);
	CHECK(logged("115200 bit/s, 8E, 2 stop bits"));
	c.speed = 100;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);
	c.speed = 9600;
	c.format = 4;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);
	stop();
}

static void test_i2c(void)
{
	struct buspirate_gpd_command scan = {.op = BUSPIRATE_GPD_OP_I2C_SCAN};
	struct buspirate_gpd_command c = {.op = BUSPIRATE_GPD_OP_TRANSFER,
					  .address = 0x50,
					  .size = 3,
					  .data = {0x10, 0xaa, 0xbb}};
	struct buspirate_gpd_result result;

	CHECK(take(SIM_V3));
	CHECK(run(scan).status == BUSPIRATE_GPD_STATUS_MODE);
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_MODE);
	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == 0);

	result = run(scan);
	CHECK(result.status == 0);
	CHECK(strcmp(result.message, "2 addresses acknowledged: 0x50 0x68") ==
	      0);
	CHECK(logged("scan: 2 addresses acknowledged: 0x50 0x68"));
	/* Every address from 0x08 to 0x77, each started and stopped. */
	CHECK(sim.starts == 0x70 && sim.stops == 0x70);

	CHECK(run(c).status == 0);
	CHECK(sim.memory[0x10] == 0xaa && sim.memory[0x11] == 0xbb);
	CHECK(logged("write 0x50: 10 aa bb"));
	CHECK(last()->level == BUSPIRATE_GPD_LOG_WRITE);
	/* The pointer written, then two bytes read after a second start. */
	c.size = 1;
	c.read = 2;
	result = run(c);
	CHECK(result.status == 0);
	CHECK(strcmp(result.message, "0x50: 1 written, 2 read") == 0);
	CHECK(strcmp(last()->message, "read 0x50: aa bb") == 0);
	CHECK(last()->level == BUSPIRATE_GPD_LOG_READ);
	c.size = 0;
	c.read = 1;
	CHECK(run(c).status == 0);

	/* Nobody at the address; a device that stops acknowledging. */
	c.address = 0x33;
	result = run(c);
	CHECK(result.status == BUSPIRATE_GPD_STATUS_BUS);
	CHECK(strcmp(result.message, "no acknowledge from 0x33") == 0);
	c = (struct buspirate_gpd_command){.op = BUSPIRATE_GPD_OP_TRANSFER,
					   .address = 0x68,
					   .size = 5,
					   .data = {1, 2, 3, 4, 5}};
	result = run(c);
	CHECK(result.status == BUSPIRATE_GPD_STATUS_BUS);
	CHECK(strcmp(result.message, "0x68 acknowledged 2 of 5 bytes") == 0);
	CHECK(last()->level == BUSPIRATE_GPD_LOG_ERROR);
	/* The bus is released after a refusal, and the device still there. */
	CHECK(sim.address == 0 && device.state.present);
	CHECK(device.state.mode == BUSPIRATE_GPD_MODE_I2C);

	c.address = 0x80;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);
	c.address = 0x50;
	c.size = 0;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);
	c.read = BUSPIRATE_GPD_BYTES_MAX + 1;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);
	c.read = BUSPIRATE_GPD_BYTES_MAX;
	CHECK(run(c).status == 0);
	stop();
}

static void test_spi(void)
{
	struct buspirate_gpd_command c = {.op = BUSPIRATE_GPD_OP_TRANSFER,
					  .size = 1,
					  .read = 3,
					  .data = {0x9f}};
	struct buspirate_gpd_result result;

	CHECK(take(SIM_V3));
	CHECK(enter(BUSPIRATE_GPD_MODE_SPI) == 0);
	result = run(c);
	CHECK(result.status == 0);
	CHECK(strcmp(result.message, "1 written, 3 more read") == 0);
	CHECK(logged("write: 9f ff ff ff"));
	CHECK(strcmp(last()->message, "read: 00 ef 40 18") == 0);
	/* Selected once, released after. */
	CHECK(sim.selects == 1 && sim.cs && device.state.cs);

	c = (struct buspirate_gpd_command){.op = BUSPIRATE_GPD_OP_TRANSFER,
					   .size = 5,
					   .data = {1, 2, 3, 4, 5}};
	CHECK(run(c).status == 0);
	CHECK(strcmp(last()->message, "read: fe fd fc fb fa") == 0);
	c.size = 0;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);
	c.size = 200;
	c.read = 57;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);
	c.read = 56;
	CHECK(run(c).status == 0 && sim.selects == 3);
	stop();
}

static void test_uart(void)
{
	struct buspirate_gpd_command c = {.op = BUSPIRATE_GPD_OP_TRANSFER,
					  .size = 5,
					  .data = {'A', 'T', '+', '\r', '\n'}};
	struct buspirate_gpd_command m = {.op = BUSPIRATE_GPD_OP_MONITOR,
					  .on = true};

	CHECK(take(SIM_V3));
	CHECK(run(m).status == BUSPIRATE_GPD_STATUS_MODE);
	CHECK(enter(BUSPIRATE_GPD_MODE_UART) == 0);
	CHECK(run(c).status == 0);
	CHECK(sim.sent_count == 5 && memcmp(sim.sent, "AT+\r\n", 5) == 0);
	CHECK(strcmp(last()->message, "write: 41 54 2b 0d 0a |AT+..|") == 0);
	c.read = 1;
	CHECK(run(c).status == BUSPIRATE_GPD_STATUS_INVALID);
	c.read = 0;

	/* What is received is logged while monitoring only. */
	sim_uart_receive(&sim, "lost", 4);
	CHECK(run(m).status == 0 && sim.echo && device.state.monitor);
	sim_uart_receive(&sim, "OK\r\n", 4);
	usleep(20000);
	buspirate_gpd_device_pump(&device);
	CHECK(strcmp(last()->message, "read: 4f 4b 0d 0a |OK..|") == 0);
	CHECK(strcmp(last()->source, "UART") == 0);
	CHECK(!logged("lost"));

	/* Bytes received just before a command are not taken for its
	 * answer, even when they look like one. */
	sim_uart_receive(&sim, "\x01\x02", 2);
	CHECK(run(c).status == 0);
	CHECK(logged("read: 01 02 |..|"));
	CHECK(sim.sent_count == 10);
	sim_uart_receive(&sim, "x", 1);
	CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, true) == 0 && sim.power);
	CHECK(logged("read: 78 |x|"));
	sim_uart_receive(&sim, "y", 1);
	m.on = false;
	CHECK(run(m).status == 0 && !sim.echo && !device.state.monitor);
	CHECK(logged("read: 79 |y|"));
	m.on = true;
	CHECK(run(m).status == 0);
	sim_uart_receive(&sim, "z", 1);
	CHECK(enter(BUSPIRATE_GPD_MODE_HIZ) == 0);
	CHECK(logged("read: 7a |z|") && device.state.present);
	/* The bridge, which only unplugging ends, is never asked. */
	CHECK(!sim.bridged);
	stop();
}

static void test_measure(void)
{
	size_t sent;

	CHECK(take(SIM_V3));
	CHECK(!device.state.measured);
	buspirate_gpd_device_measure(&device);
	CHECK(device.state.measured && device.state.pins == 0x15);
	CHECK(fabs(device.state.volts - 3.3) < 1e-9);
	/* Not again within the second. */
	sent = sim.received_count;
	sim.adc = 1023;
	buspirate_gpd_device_measure(&device);
	CHECK(sim.received_count == sent && device.state.volts < 3.4);
	device.measured_at -= 2;
	buspirate_gpd_device_measure(&device);
	CHECK(device.state.volts > 6.5);
	/* Only in HiZ: a bus mode has no such command. */
	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == 0 && !device.state.measured);
	sent = sim.received_count;
	buspirate_gpd_device_measure(&device);
	CHECK(sim.received_count == sent && !device.state.measured);
	stop();
}

static void test_recovery(void)
{
	struct buspirate_gpd_command scan = {.op = BUSPIRATE_GPD_OP_I2C_SCAN};
	struct buspirate_gpd_result result;

	CHECK(take(SIM_V3));
	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == 0);
	CHECK(set(BUSPIRATE_GPD_SWITCH_POWER, true) == 0);
	/* The device misses bytes: no answer, then HiZ, everything off. */
	sim.deaf = 3;
	result = run(scan);
	CHECK(result.status == BUSPIRATE_GPD_STATUS_DEVICE);
	CHECK(strstr(result.message, "back in HiZ"));
	CHECK(device.state.present && sim.mode == SIM_BBIO && !sim.power);
	CHECK(device.state.mode == BUSPIRATE_GPD_MODE_HIZ);
	CHECK(logged("the Bus Pirate did not answer"));
	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == 0);
	CHECK(run(scan).status == 0);

	/* An answer that is not the one of the command. */
	sim.kind = SIM_GARBAGE;
	result = run(scan);
	CHECK(result.status == BUSPIRATE_GPD_STATUS_DEVICE);
	CHECK(logged("the Bus Pirate gave an unexpected answer"));
	/* ...and it never comes back: the port is closed, nothing more is
	 * written. */
	CHECK(!device.state.present && device.fd < 0);
	CHECK(strstr(device.state.note, "stopped answering"));
	CHECK(run(scan).status == BUSPIRATE_GPD_STATUS_ABSENT);
	sim_unplug(&sim);
}

static void test_silence_gives_the_device_up(void)
{
	CHECK(take(SIM_V3));
	sim.deaf = -1;
	CHECK(set(BUSPIRATE_GPD_SWITCH_PULLUPS, true) ==
	      BUSPIRATE_GPD_STATUS_DEVICE);
	CHECK(!device.state.present && device.fd < 0);
	CHECK(strstr(device.state.note, sim.slave));
	CHECK(strstr(device.state.note, "stopped answering"));
	sim_unplug(&sim);
}

static void test_unplugged(void)
{
	char note[600];

	CHECK(take(SIM_V3));
	snprintf(note, sizeof(note), "%s: was unplugged", sim.slave);
	sim_unplug(&sim);
	buspirate_gpd_device_pump(&device);
	CHECK(!device.state.present && device.fd < 0);
	CHECK(strcmp(device.state.note, note) == 0);
	CHECK(logged("was unplugged"));
	/* Nothing to release, nothing breaks. */
	buspirate_gpd_device_release(&device);
	buspirate_gpd_device_measure(&device);
	buspirate_gpd_device_pump(&device);

	/* Unplugged in the middle of an operation. */
	CHECK(take(SIM_V3));
	sim_unplug(&sim);
	CHECK(enter(BUSPIRATE_GPD_MODE_I2C) == BUSPIRATE_GPD_STATUS_DEVICE);
	CHECK(!device.state.present);
}

int main(void)
{
	fixture_init();
	test_take_and_release();
	test_other_firmwares();
	test_taken_from_a_bus_mode();
	test_not_a_bus_pirate();
	test_ports_that_cannot_be_taken();
	test_modes();
	test_switches();
	test_settings();
	test_i2c();
	test_spi();
	test_uart();
	test_measure();
	test_recovery();
	test_silence_gives_the_device_up();
	test_unplugged();
	fixture_free();
	if (failures)
		return 1;
	puts("device tests passed");
	return 0;
}
