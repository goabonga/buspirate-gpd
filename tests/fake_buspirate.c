/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * fake_buspirate ROOT NAME [KIND]: plugs the simulated device of sim.h in
 * the tree under ROOT, as the serial port NAME of an FT232R adapter, for a
 * buspirate-daemon started with BUSPIRATE_GPD_ROOT=ROOT. KIND is v3 (the
 * default), community, quiet, nameless, v4, silent or garbage. With a NAME
 * that holds a slash, the port is only linked at that path and sysfs says
 * nothing of it.
 *
 * Prints "ready" once plugged, then obeys the lines of its standard input:
 *   state     prints what the device was told, on one line
 *   rx HEX    has the device receive the bytes on its UART
 *   deaf N    has the device ignore the next N bytes (-1: for ever)
 * and unplugs the device when the input ends.
 */

#include "sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const kinds[SIM_KIND_COUNT] = {
    "v3", "community", "quiet", "nameless", "v4", "silent", "garbage"};

static void print_state(struct sim *sim)
{
	pthread_mutex_lock(&sim->lock);
	printf("mode=%d power=%d pullups=%d aux=%d cs=%d restarts=%d "
	       "received=%zu echo=%d bridged=%d speed=%d divisor=%u sent=",
	       (int)sim->mode, sim->power, sim->pullups, sim->aux, sim->cs,
	       sim->restarts, sim->received_count, sim->echo, sim->bridged,
	       sim->speed, sim->divisor);
	for (size_t i = 0; i < sim->sent_count; i++)
		printf("%02x", sim->sent[i]);
	pthread_mutex_unlock(&sim->lock);
	printf(" zeros=%d\n", sim_only_zeros(sim));
}

static int nibble(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

static void receive(struct sim *sim, const char *hex)
{
	uint8_t bytes[256];
	size_t count = 0;

	while (count < sizeof(bytes) && nibble(hex[0]) >= 0 &&
	       nibble(hex[1]) >= 0) {
		bytes[count++] =
		    (uint8_t)(nibble(hex[0]) * 16 + nibble(hex[1]));
		hex += 2;
	}
	sim_uart_receive(sim, bytes, count);
}

int main(int argc, char **argv)
{
	static struct sim sim;
	enum sim_kind kind = SIM_V3;
	char line[1024];
	bool linked;

	if (argc < 3 || argc > 4) {
		fputs("Usage: fake_buspirate ROOT NAME [KIND]\n", stderr);
		return 2;
	}
	if (argc == 4) {
		int found = -1;

		for (int i = 0; i < SIM_KIND_COUNT; i++)
			if (strcmp(argv[3], kinds[i]) == 0)
				found = i;
		if (found < 0) {
			fprintf(stderr, "fake_buspirate: unknown kind %s\n",
				argv[3]);
			return 2;
		}
		kind = (enum sim_kind)found;
	}
	linked = strchr(argv[2], '/') != NULL;
	sim_plug(&sim, kind);
	if (!linked) {
		sim_tree_plug(argv[1], argv[2], sim.slave);
	} else if (symlink(sim.slave, argv[2]) < 0) {
		perror(argv[2]);
		return 1;
	}
	puts("ready");
	fflush(stdout);
	while (fgets(line, sizeof(line), stdin)) {
		if (strncmp(line, "state", 5) == 0)
			print_state(&sim);
		else if (strncmp(line, "rx ", 3) == 0)
			receive(&sim, line + 3);
		else if (strncmp(line, "deaf ", 5) == 0)
			sim.deaf = (int)strtol(line + 5, NULL, 10);
		fflush(stdout);
	}
	if (linked)
		unlink(argv[2]);
	else
		sim_tree_unplug(argv[1], argv[2]);
	sim_unplug(&sim);
	return 0;
}
