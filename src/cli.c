/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "buspirate-gpd.h"
#include "config.h"

#include <string.h>

static const char usage[] = "Usage: buspirate [--help | --version | "
			    "--dump-config | --check-config]\n";

static int check_config(FILE *out, FILE *err)
{
	buspirate_gpd_config config;
	char error[512];

	if (!buspirate_gpd_config_load(&config, error, sizeof(error))) {
		fprintf(err, "buspirate: %s\n", error);
		return 1;
	}
	fprintf(out, "Configuration valid: %s\n",
		config.path[0] ? config.path : "defaults");
	return 0;
}

int buspirate_gpd_cli(int argc, char **argv, FILE *out, FILE *err)
{
	if (argc == 1)
		return -1;
	if (argc == 2 && strcmp(argv[1], "--version") == 0) {
		fputs(BUSPIRATE_GPD_VERSION "\n", out);
		return 0;
	}
	if (argc == 2 &&
	    (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
		fputs(usage, out);
		fputs("\nA companion terminal application for the Bus Pirate "
		      "debugging tool.\nDefaults: F1 or ? shows the "
		      "shortcuts; q or Ctrl+Q quits.\n",
		      out);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "--dump-config") == 0) {
		buspirate_gpd_config_dump(out);
		return 0;
	}
	if (argc == 2 && strcmp(argv[1], "--check-config") == 0)
		return check_config(out, err);
	fputs(usage, err);
	return 2;
}
