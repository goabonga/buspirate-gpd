/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon_config.h"
#include "fixture.h"

static struct buspirate_gpd_daemon_config config;
static char error[1024];

static bool load(const char *text)
{
	fixture_put("daemon.toml", text);
	error[0] = '\0';
	return buspirate_gpd_daemon_config_load(
	    &config, fixture_path("daemon.toml"), error, sizeof(error));
}

static void test_defaults(void)
{
	static struct buspirate_gpd_daemon service;
	FILE *out;
	char text[1024] = "";

	/* No file named: the one of /etc may be missing. */
	if (access(BUSPIRATE_GPD_DAEMON_CONFIG, F_OK) != 0) {
		CHECK(buspirate_gpd_daemon_config_load(&config, NULL, error,
						       sizeof(error)));
		CHECK(!config.path[0] && !config.exclude_count);
		CHECK(!config.file[0]);
	}
	/* A file that is named must be there. */
	CHECK(!buspirate_gpd_daemon_config_load(
	    &config, fixture_path("missing.toml"), error, sizeof(error)));
	CHECK(strstr(error, "missing.toml: No such file"));
	CHECK(load(""));
	CHECK(!config.path[0] && !config.exclude_count);
	CHECK(strcmp(config.file, fixture_path("daemon.toml")) == 0);

	/* What is dumped is read back as the defaults. */
	out = fopen(fixture_path("dump.toml"), "w");
	CHECK(out != NULL);
	if (!out)
		return;
	buspirate_gpd_daemon_config_dump(out);
	fclose(out);
	out = fopen(fixture_path("dump.toml"), "r");
	CHECK(out && fread(text, 1, sizeof(text) - 1, out) > 0);
	if (out)
		fclose(out);
	CHECK(load(text));
	CHECK(!config.path[0] && !config.exclude_count);

	buspirate_gpd_daemon_config_apply(&config, &service);
	CHECK(!service.forced[0] && !service.excluded_count);
}

static void test_device(void)
{
	static struct buspirate_gpd_daemon service;

	CHECK(load("[device]\npath = \"/dev/ttyUSB1\"\n"
		   "exclude = [\"/dev/ttyUSB0\", \"/dev/serial/by-id/x\"]\n"));
	CHECK(strcmp(config.path, "/dev/ttyUSB1") == 0);
	CHECK(config.exclude_count == 2);
	CHECK(strcmp(config.exclude[0], "/dev/ttyUSB0") == 0);
	CHECK(strcmp(config.exclude[1], "/dev/serial/by-id/x") == 0);
	buspirate_gpd_daemon_config_apply(&config, &service);
	CHECK(strcmp(service.forced, "/dev/ttyUSB1") == 0);
	CHECK(service.excluded_count == 2);
	CHECK(strcmp(service.excluded[1], "/dev/serial/by-id/x") == 0);
}

static void test_invalid(void)
{
	char text[8192], *p;

	CHECK(!load("[device\n"));
	CHECK(strstr(error, "daemon.toml"));
	CHECK(!load("[theme]\n"));
	CHECK(strstr(error, "theme: unknown configuration table"));
	CHECK(!load("device = 1\n"));
	CHECK(strstr(error, "device: expected a table"));
	CHECK(!load("[device]\nspeed = 1\n"));
	CHECK(strstr(error, "speed: unknown key of [device]"));
	CHECK(!load("[device]\npath = 1\n"));
	CHECK(strstr(error, "device.path: expected a path"));
	CHECK(!load("[device]\npath = \"ttyUSB0\"\n"));
	CHECK(strstr(error, "device.path: expected an absolute path"));
	CHECK(!load("[device]\nexclude = \"/dev/ttyUSB0\"\n"));
	CHECK(strstr(error, "device.exclude: expected a list of paths"));
	CHECK(!load("[device]\nexclude = [\"/dev/ttyUSB0\", 2]\n"));
	CHECK(strstr(error, "device.exclude: expected a path"));
	CHECK(!load("[device]\nexclude = [\"relative\"]\n"));
	CHECK(strstr(error, "device.exclude: expected an absolute path"));

	p = text + sprintf(text, "[device]\npath = \"/");
	memset(p, 'a', 300);
	memcpy(p + 300, "\"\n", 3);
	CHECK(!load(text));
	CHECK(strstr(error, "device.path: path too long"));

	p = text + sprintf(text, "[device]\nexclude = [");
	for (int i = 0; i < BUSPIRATE_GPD_EXCLUDE_MAX + 1; i++)
		p += sprintf(p, "\"/dev/ttyUSB%d\", ", i);
	memcpy(p, "]\n", 3);
	CHECK(!load(text));
	CHECK(strstr(error, "device.exclude: too many paths"));
	/* An invalid file leaves the defaults. */
	CHECK(!config.path[0] && !config.exclude_count);
}

int main(void)
{
	fixture_init();
	test_defaults();
	test_device();
	test_invalid();
	fixture_free();
	if (failures)
		return 1;
	puts("daemon configuration tests passed");
	return 0;
}
