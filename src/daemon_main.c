/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "buspirate-gpd.h"
#include "daemon.h"
#include "daemon_config.h"
#include "serial.h"
#include "server.h"
#include "socket.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define USAGE                                                                  \
	"Usage: buspirate-daemon [--socket PATH] [--config FILE]\n"            \
	"       buspirate-daemon [--config FILE] --check-config\n"             \
	"       buspirate-daemon --help | --version | --dump-config\n"

/* How often the serial ports are looked at, in seconds. */
#define RESCAN_S 1.0
/* How long a client is waited for before the device is looked at, in
 * milliseconds: what a monitored UART received is read that often. */
#define SERVE_MS 100

static volatile sig_atomic_t stop;

static void on_signal(int number)
{
	(void)number;
	stop = 1;
}

static int run(const char *socket,
	       const struct buspirate_gpd_daemon_config *config)
{
	static struct buspirate_gpd_daemon daemon;
	struct buspirate_gpd_server server;
	const char *root = getenv("BUSPIRATE_GPD_ROOT");
	double next = 0;
	int error = buspirate_gpd_server_open(&server, socket, 0660);

	if (error) {
		fprintf(stderr, "buspirate-daemon: cannot listen on %s: %s\n",
			socket, strerror(error));
		return 1;
	}
	buspirate_gpd_daemon_init(&daemon, root ? root : "");
	buspirate_gpd_daemon_config_apply(config, &daemon);
	while (!stop) {
		double now = buspirate_gpd_monotonic();

		if (now >= next) {
			buspirate_gpd_daemon_rescan(&daemon);
			next = now + RESCAN_S;
		}
		buspirate_gpd_device_pump(&daemon.device);
		if (buspirate_gpd_server_serve(&server, SERVE_MS,
					       buspirate_gpd_daemon_handle,
					       &daemon) < 0)
			break;
	}
	/* The device is left in HiZ, its supplies and pull-ups off. */
	buspirate_gpd_daemon_close(&daemon);
	buspirate_gpd_server_close(&server);
	return 0;
}

static int help(void)
{
	fputs(USAGE, stdout);
	fputs("\nDetects a Bus Pirate v3 on a serial port, holds it and "
	      "serves it to the\nbuspirate clients on a Unix socket.\n\n"
	      "  --socket PATH   listen on PATH instead of "
	      "$BUSPIRATE_GPD_SOCKET or\n"
	      "                  " BUSPIRATE_GPD_SOCKET_DEFAULT "\n"
	      "  --config FILE   read FILE instead "
	      "of " BUSPIRATE_GPD_DAEMON_CONFIG "\n"
	      "  --check-config  check the configuration and exit\n"
	      "  --dump-config   print the default configuration and exit\n",
	      stdout);
	return 0;
}

int main(int argc, char **argv)
{
	struct buspirate_gpd_daemon_config config;
	struct sigaction action = {0};
	const char *socket = NULL, *file = NULL;
	bool check = false;
	char error[1024];

	if (argc == 2 && strcmp(argv[1], "--version") == 0) {
		puts(BUSPIRATE_GPD_VERSION);
		return 0;
	}
	if (argc == 2 &&
	    (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0))
		return help();
	if (argc == 2 && strcmp(argv[1], "--dump-config") == 0) {
		buspirate_gpd_daemon_config_dump(stdout);
		return 0;
	}
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
			socket = argv[++i];
		} else if (strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
			file = argv[++i];
		} else if (strcmp(argv[i], "--check-config") == 0) {
			check = true;
		} else {
			fputs(USAGE, stderr);
			return 2;
		}
	}
	if (check && socket) {
		fputs(USAGE, stderr);
		return 2;
	}
	if (!buspirate_gpd_daemon_config_load(&config, file, error,
					      sizeof(error))) {
		fprintf(stderr, "buspirate-daemon: %s\n", error);
		return 1;
	}
	if (check) {
		printf("Configuration valid: %s\n",
		       config.file[0] ? config.file : "defaults");
		return 0;
	}
	action.sa_handler = on_signal;
	sigaction(SIGINT, &action, NULL);
	sigaction(SIGTERM, &action, NULL);
	signal(SIGPIPE, SIG_IGN);
	return run(socket ? socket : buspirate_gpd_socket_default(), &config);
}
