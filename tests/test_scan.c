/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "scan.h"

/*
 * A tty of sysfs as the kernel lays it out: the class entry is a link to
 * the tty of the port of an interface of a USB device, which holds the
 * identifiers.
 */
static void add_tty(const char *name, const char *usb, const char *vendor,
		    const char *product)
{
	char path[512], target[512];

	snprintf(path, sizeof(path), "sys/devices/usb1/%s/idVendor", usb);
	fixture_put(path, vendor);
	snprintf(path, sizeof(path), "sys/devices/usb1/%s/idProduct", usb);
	fixture_put(path, product);
	snprintf(path, sizeof(path), "sys/devices/usb1/%s/%s:1.0/%s/tty/%s/dev",
		 usb, usb, name, name);
	fixture_put(path, "188:0\n");
	snprintf(path, sizeof(path), "sys/class/tty/%s", name);
	fixture_parents(path);
	snprintf(target, sizeof(target),
		 "../../devices/usb1/%s/%s:1.0/%s/tty/%s", usb, usb, name,
		 name);
	CHECK(symlink(target, fixture_path(path)) == 0);
}

static const char *dev(const char *name)
{
	static char path[8300];

	snprintf(path, sizeof(path), "%s/dev/%s", fixture_root, name);
	return path;
}

static void test_scan(void)
{
	struct buspirate_gpd_port ports[BUSPIRATE_GPD_SCAN_MAX];

	/* No sysfs at all. */
	CHECK(buspirate_gpd_scan(fixture_root, ports, 16) == 0);

	add_tty("ttyUSB10", "1-1", "0403\n", "6001\n");
	add_tty("ttyUSB2", "1-2", "0403\n", "6001\n");
	/* Another chip of the same maker, another maker, upper case. */
	add_tty("ttyUSB3", "1-3", "0403\n", "6010\n");
	add_tty("ttyUSB4", "1-4", "067b\n", "2303\n");
	add_tty("ttyUSB5", "1-5", "0403", "6001");
	/* The same identifiers on a tty that is no USB serial port. */
	add_tty("ttyACM0", "1-6", "0403\n", "6001\n");
	/* A serial port of the machine, a link to nothing. */
	fixture_put("sys/devices/platform/serial8250/tty/ttyS0/dev", "4:64\n");
	CHECK(symlink("../../devices/platform/serial8250/tty/ttyS0",
		      fixture_path("sys/class/tty/ttyS0")) == 0);
	CHECK(symlink("../../devices/gone",
		      fixture_path("sys/class/tty/ttyUSB6")) == 0);
	/* Identifiers above sysfs are not those of the tty. */
	fixture_put("idVendor", "0403\n");
	fixture_put("idProduct", "6001\n");
	fixture_put("sys/devices/tty/ttyUSB7/dev", "188:7\n");
	CHECK(symlink("../../devices/tty/ttyUSB7",
		      fixture_path("sys/class/tty/ttyUSB7")) == 0);

	CHECK(buspirate_gpd_scan(fixture_root, ports, 16) == 3);
	CHECK(strcmp(ports[0].path, dev("ttyUSB2")) == 0);
	CHECK(strcmp(ports[1].path, dev("ttyUSB5")) == 0);
	CHECK(strcmp(ports[2].path, dev("ttyUSB10")) == 0);
	/* No more than the room given. */
	CHECK(buspirate_gpd_scan(fixture_root, ports, 2) == 2);
	CHECK(buspirate_gpd_scan(fixture_root, ports, 0) == 0);
}

int main(void)
{
	fixture_init();
	test_scan();
	fixture_free();
	if (failures)
		return 1;
	puts("scan tests passed");
	return 0;
}
