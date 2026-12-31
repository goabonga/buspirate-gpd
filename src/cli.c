/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "buspirate-gpd.h"
#include "config.h"

#include <stdlib.h>
#include <string.h>

static const char usage[] =
    "Usage: buspirate [--ascii] [--no-color] [--socket PATH]\n"
    "       buspirate --help | --version | --dump-config | --check-config\n";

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
	int i = 1;

	/* ctui reads the first two variables when the interface starts, and
	 * the interface the third. */
	for (; i < argc; i++) {
		if (strcmp(argv[i], "--ascii") == 0)
			setenv("CTUI_ASCII", "1", 1);
		else if (strcmp(argv[i], "--no-color") == 0)
			setenv("NO_COLOR", "1", 1);
		else if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc &&
			 argv[i + 1][0])
			setenv("BUSPIRATE_GPD_SOCKET", argv[++i], 1);
		else
			break;
	}
	if (i == argc)
		return -1;
	if (i == argc - 1 && strcmp(argv[i], "--version") == 0) {
		fputs(BUSPIRATE_GPD_VERSION "\n", out);
		return 0;
	}
	if (i == argc - 1 &&
	    (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0)) {
		fputs(usage, out);
		fputs("\nA companion terminal application for the Bus Pirate "
		      "debugging tool.\n\n"
		      "  --ascii        draw with ASCII characters only\n"
		      "  --no-color     do not use colours (as NO_COLOR does)\n"
		      "  --socket PATH  ask the buspirate-daemon listening on "
		      "PATH\n"
		      "                 (as BUSPIRATE_GPD_SOCKET does)\n\n"
		      "Defaults: F1 or ? shows the shortcuts; q or Ctrl+Q "
		      "quits.\n",
		      out);
		return 0;
	}
	if (i == argc - 1 && strcmp(argv[i], "--dump-config") == 0) {
		buspirate_gpd_config_dump(out);
		return 0;
	}
	if (i == argc - 1 && strcmp(argv[i], "--check-config") == 0)
		return check_config(out, err);
	fputs(usage, err);
	return 2;
}
