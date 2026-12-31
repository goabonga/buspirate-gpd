/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "bp.h"
#include "fixture.h"

static void test_modes(void)
{
	CHECK(strcmp(buspirate_gpd_mode_name(BUSPIRATE_GPD_MODE_HIZ), "HiZ") ==
	      0);
	CHECK(strcmp(buspirate_gpd_mode_name(BUSPIRATE_GPD_MODE_UART),
		     "UART") == 0);
	CHECK(strcmp(buspirate_gpd_mode_name(9), "?") == 0);
	CHECK(buspirate_gpd_bp_enter(BUSPIRATE_GPD_MODE_SPI) == 0x01);
	CHECK(buspirate_gpd_bp_enter(BUSPIRATE_GPD_MODE_I2C) == 0x02);
	CHECK(buspirate_gpd_bp_enter(BUSPIRATE_GPD_MODE_UART) == 0x03);
	/* Never the commands of the modes left out, nor of the self tests. */
	CHECK(buspirate_gpd_bp_enter(7) == 0);
	CHECK(strcmp(buspirate_gpd_bp_signature(BUSPIRATE_GPD_MODE_HIZ),
		     "BBIO1") == 0);
	CHECK(strcmp(buspirate_gpd_bp_signature(BUSPIRATE_GPD_MODE_SPI),
		     "SPI1") == 0);
	CHECK(strcmp(buspirate_gpd_bp_signature(BUSPIRATE_GPD_MODE_I2C),
		     "I2C1") == 0);
	CHECK(strcmp(buspirate_gpd_bp_signature(BUSPIRATE_GPD_MODE_UART),
		     "ART1") == 0);
	CHECK(buspirate_gpd_bp_signature(4)[0] == '\0');
}

static void test_binary_mode(void)
{
	CHECK(buspirate_gpd_bp_read_pins() == 0x5f);
	CHECK(buspirate_gpd_bp_supplies(false, false) == 0x80);
	CHECK(buspirate_gpd_bp_supplies(true, false) == 0xc0);
	CHECK(buspirate_gpd_bp_supplies(false, true) == 0xa0);
	CHECK(buspirate_gpd_bp_supplies(true, true) == 0xe0);
	CHECK(buspirate_gpd_bp_volts(0, 0) == 0);
	CHECK(fabs(buspirate_gpd_bp_volts(0x02, 0x00) - 3.3) < 1e-9);
	CHECK(fabs(buspirate_gpd_bp_volts(0x03, 0xff) - 6.59355) < 1e-4);
	/* Only ten bits count. */
	CHECK(buspirate_gpd_bp_volts(0xfe, 0x00) ==
	      buspirate_gpd_bp_volts(0x02, 0x00));
}

static void test_bus_modes(void)
{
	CHECK(buspirate_gpd_bp_peripherals(false, false, false, false) == 0x40);
	CHECK(buspirate_gpd_bp_peripherals(true, false, false, false) == 0x48);
	CHECK(buspirate_gpd_bp_peripherals(false, true, false, false) == 0x44);
	CHECK(buspirate_gpd_bp_peripherals(false, false, true, false) == 0x42);
	CHECK(buspirate_gpd_bp_peripherals(false, false, false, true) == 0x41);
	CHECK(buspirate_gpd_bp_bulk(1) == 0x10);
	CHECK(buspirate_gpd_bp_bulk(16) == 0x1f);
	CHECK(buspirate_gpd_bp_bulk(0) == 0x10);
	CHECK(buspirate_gpd_bp_bulk(99) == 0x1f);
}

static void test_i2c(void)
{
	CHECK(buspirate_gpd_bp_i2c_speed(0) == 0x60);
	CHECK(buspirate_gpd_bp_i2c_speed(3) == 0x63);
	CHECK(buspirate_gpd_bp_i2c_speed(7) == 0x63);
	CHECK(strcmp(buspirate_gpd_bp_i2c_speeds[2], "100 kHz") == 0);
}

static void test_spi(void)
{
	CHECK(buspirate_gpd_bp_spi_speed(0) == 0x60);
	CHECK(buspirate_gpd_bp_spi_speed(7) == 0x67);
	CHECK(buspirate_gpd_bp_spi_speed(8) == 0x60);
	CHECK(strcmp(buspirate_gpd_bp_spi_speeds[3], "1 MHz") == 0);
	CHECK(buspirate_gpd_bp_spi_config(false, false, false, false) == 0x80);
	CHECK(buspirate_gpd_bp_spi_config(true, false, false, false) == 0x88);
	CHECK(buspirate_gpd_bp_spi_config(false, true, false, false) == 0x84);
	/* What the mode starts with: open drain, idle low, active to idle,
	 * sampled in the middle. */
	CHECK(buspirate_gpd_bp_spi_config(false, false, true, false) == 0x82);
	CHECK(buspirate_gpd_bp_spi_config(false, false, false, true) == 0x81);
}

static void test_uart(void)
{
	/* The divisors of the firmware's own table. */
	CHECK(buspirate_gpd_bp_uart_divisor(300) == 13332);
	CHECK(buspirate_gpd_bp_uart_divisor(1200) == 3332);
	CHECK(buspirate_gpd_bp_uart_divisor(2400) == 1666);
	CHECK(buspirate_gpd_bp_uart_divisor(4800) == 832);
	CHECK(buspirate_gpd_bp_uart_divisor(9600) == 416);
	CHECK(buspirate_gpd_bp_uart_divisor(19200) == 207);
	CHECK(buspirate_gpd_bp_uart_divisor(31250) == 127);
	CHECK(buspirate_gpd_bp_uart_divisor(38400) == 103);
	CHECK(buspirate_gpd_bp_uart_divisor(57600) == 68);
	CHECK(buspirate_gpd_bp_uart_divisor(115200) == 34);
	CHECK(buspirate_gpd_bp_uart_divisor(1000000) == 3);
	CHECK(buspirate_gpd_bp_uart_divisor(299) == 0);
	CHECK(buspirate_gpd_bp_uart_divisor(1000001) == 0);
	CHECK(buspirate_gpd_bp_uart_config(false, 0, false, false) == 0x80);
	CHECK(buspirate_gpd_bp_uart_config(true, 0, false, false) == 0x90);
	CHECK(buspirate_gpd_bp_uart_config(false, 1, false, false) == 0x84);
	CHECK(buspirate_gpd_bp_uart_config(false, 3, false, false) == 0x8c);
	CHECK(buspirate_gpd_bp_uart_config(false, 0, true, false) == 0x82);
	CHECK(buspirate_gpd_bp_uart_config(false, 0, false, true) == 0x81);
	CHECK(strcmp(buspirate_gpd_bp_uart_formats[1], "8E") == 0);
}

static bool parse(const char *text, struct buspirate_gpd_versions *out)
{
	return buspirate_gpd_bp_versions(text, strlen(text), out);
}

static void test_versions(void)
{
	struct buspirate_gpd_versions v;
	static const char binary[] =
	    "\x01\r\nBus Pirate v3b\r\n\0Firmware v5.10 "
	    "(r559)  Bootloader v4.4\r\n";

	CHECK(parse("\r\nBus Pirate v3.5\r\n"
		    "Firmware v6.1 r1676  Bootloader v4.4\r\n"
		    "DEVID:0x0447 REVID:0x3046 (24FJ64GA002 B8)\r\n"
		    "http://dangerousprototypes.com\r\nHiZ>",
		    &v));
	CHECK(strcmp(v.hardware, "Bus Pirate v3.5") == 0);
	CHECK(strcmp(v.firmware, "Firmware v6.1 r1676") == 0);
	CHECK(strcmp(v.bootloader, "4.4") == 0);
	CHECK(strcmp(v.chip, "24FJ64GA002 B8") == 0);
	CHECK(buspirate_gpd_bp_supported(v.hardware));

	/* The community firmware lists its modes before the bootloader. */
	CHECK(parse("Bus Pirate v3.5\r\nCommunity Firmware v7.1 - "
		    "goo.gl/gCzQnW [HiZ 1-WIRE UART I2C SPI 2WIRE 3WIRE KEYB "
		    "LCD PIC DIO] Bootloader v4.5\r\n"
		    "DEVID:0x0447 REVID:0x3046 (24FJ64GA00 2 B8)\r\n",
		    &v));
	CHECK(strcmp(v.firmware, "Community Firmware v7.1") == 0);
	CHECK(strcmp(v.bootloader, "4.5") == 0);
	CHECK(strcmp(v.chip, "24FJ64GA00 2 B8") == 0);

	/* Bytes that are no text end a line. */
	CHECK(buspirate_gpd_bp_versions(binary, sizeof(binary) - 1, &v));
	CHECK(strcmp(v.hardware, "Bus Pirate v3b") == 0);
	CHECK(strcmp(v.firmware, "Firmware v5.10 (r559)") == 0);
	CHECK(strcmp(v.bootloader, "4.4") == 0);
	CHECK(v.chip[0] == '\0');

	/* The bootloader on its own line, a chip without its name. */
	CHECK(parse("Bus Pirate v3a\nFirmware v8.0\n Bootloader v4.4\n"
		    "DEVID:0x0447 REVID:0x3046\n",
		    &v));
	CHECK(strcmp(v.firmware, "Firmware v8.0") == 0);
	CHECK(strcmp(v.bootloader, "4.4") == 0);
	CHECK(strcmp(v.chip, "DEVID:0x0447 REVID:0x3046") == 0);

	CHECK(!parse("", &v));
	CHECK(!parse("Firmware v6.1 r1676  Bootloader v4.4\r\n", &v));
	CHECK(v.hardware[0] == '\0');
}

static void test_long_versions_are_cut(void)
{
	struct buspirate_gpd_versions v;
	char text[600] = "Bus Pirate v3";

	memset(text + 13, 'x', 500);
	text[513] = '\0';
	CHECK(parse(text, &v));
	CHECK(strlen(v.hardware) == sizeof(v.hardware) - 1);
}

static void test_supported(void)
{
	CHECK(buspirate_gpd_bp_supported("Bus Pirate v3a"));
	CHECK(buspirate_gpd_bp_supported("Bus Pirate v3b"));
	CHECK(buspirate_gpd_bp_supported("Bus Pirate v3.5"));
	CHECK(!buspirate_gpd_bp_supported("Bus Pirate v4"));
	CHECK(!buspirate_gpd_bp_supported("Bus Pirate 5"));
	CHECK(!buspirate_gpd_bp_supported("Bus Pirate v2go"));
	CHECK(!buspirate_gpd_bp_supported(""));
}

int main(void)
{
	test_modes();
	test_binary_mode();
	test_bus_modes();
	test_i2c();
	test_spi();
	test_uart();
	test_versions();
	test_long_versions_are_cut();
	test_supported();
	if (failures)
		return 1;
	puts("bp tests passed");
	return 0;
}
