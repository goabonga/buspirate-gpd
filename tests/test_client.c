/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "client.h"
#include "daemon.h"
#include "fixture.h"
#include "server.h"
#include "sim.h"

#include <errno.h>
#include <sys/wait.h>

static struct buspirate_gpd_daemon service;
static struct buspirate_gpd_server server;
static struct sim sim;
static char path[8192];

/* Serves the requests of a child running the client, and returns the
 * exit status of the child. */
static int serve(int (*client)(void))
{
	pid_t child = fork();
	int status = 0;

	if (child == 0)
		_exit(client());
	while (waitpid(child, &status, WNOHANG) == 0)
		buspirate_gpd_server_serve(
		    &server, 20, buspirate_gpd_daemon_handle, &service);
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int client_session(void)
{
	static struct buspirate_gpd_log log;
	struct buspirate_gpd_state state;
	struct buspirate_gpd_result result;
	struct buspirate_gpd_command mode = {.op = BUSPIRATE_GPD_OP_MODE,
					     .mode = BUSPIRATE_GPD_MODE_I2C};
	struct buspirate_gpd_command scan = {.op = BUSPIRATE_GPD_OP_I2C_SCAN};

	buspirate_gpd_log_init(&log);
	if (buspirate_gpd_client_state(path, &state, &log))
		return 1;
	if (!state.present || log.count != 1 ||
	    strcmp(state.versions.hardware, "Bus Pirate v3.5") != 0)
		return 2;
	if (buspirate_gpd_client_run(path, &scan, &result))
		return 3;
	if (result.status != BUSPIRATE_GPD_STATUS_MODE || !result.message[0])
		return 4;
	if (buspirate_gpd_client_run(path, &mode, &result) || result.status)
		return 5;
	if (buspirate_gpd_client_run(path, &scan, &result) || result.status)
		return 6;
	if (!strstr(result.message, "0x50 0x68"))
		return 7;
	/* Only the new lines are added to what the client has. */
	if (buspirate_gpd_client_state(path, &state, &log))
		return 8;
	if (state.mode != BUSPIRATE_GPD_MODE_I2C || log.count != 3 ||
	    log.next != 3)
		return 9;
	/* A daemon that was started again has a log of its own. */
	log.next = 1000;
	if (buspirate_gpd_client_state(path, &state, &log))
		return 10;
	if (log.count != 3 || log.next != 3 ||
	    buspirate_gpd_log_at(&log, 0)->seq != 0)
		return 11;
	return 0;
}

static void test_session(void)
{
	snprintf(path, sizeof(path), "%s/daemon.sock", fixture_root);
	CHECK(buspirate_gpd_server_open(&server, path, 0600) == 0);
	buspirate_gpd_daemon_init(&service, fixture_root);
	service.device.probe_ms = 60;
	service.device.banner_ms = 300;
	sim_plug(&sim, SIM_V3);
	sim_tree_plug(fixture_root, "ttyUSB0", sim.slave);
	buspirate_gpd_daemon_rescan(&service);
	CHECK(service.device.state.present);
	CHECK(serve(client_session) == 0);
	buspirate_gpd_daemon_close(&service);
	sim_tree_unplug(fixture_root, "ttyUSB0");
	sim_unplug(&sim);
	buspirate_gpd_server_close(&server);
}

static void test_no_daemon(void)
{
	static struct buspirate_gpd_log log;
	struct buspirate_gpd_state state;
	struct buspirate_gpd_result result;
	struct buspirate_gpd_command command = {.op = BUSPIRATE_GPD_OP_PROBE};
	char too_long[300];

	buspirate_gpd_log_init(&log);
	snprintf(path, sizeof(path), "%s/none.sock", fixture_root);
	CHECK(buspirate_gpd_client_state(path, &state, &log) == ENOENT);
	CHECK(buspirate_gpd_client_run(path, &command, &result) == ENOENT);
	CHECK(buspirate_gpd_client_state("/proc/buspirate-daemon.sock", &state,
					 &log) != 0);
	memset(too_long, 'a', sizeof(too_long) - 1);
	too_long[sizeof(too_long) - 1] = '\0';
	CHECK(buspirate_gpd_client_state(too_long, &state, &log) ==
	      ENAMETOOLONG);
	/* A socket file nobody listens on. */
	CHECK(buspirate_gpd_server_open(&server, path, 0600) == 0);
	close(server.fd);
	CHECK(buspirate_gpd_client_state(path, &state, &log) == ECONNREFUSED);
	unlink(path);
}

static void test_errors(void)
{
	CHECK(strcmp(buspirate_gpd_client_error(ENOENT),
		     "buspirate-daemon is not running") == 0);
	CHECK(strcmp(buspirate_gpd_client_error(ECONNREFUSED),
		     "buspirate-daemon is not running") == 0);
	CHECK(strcmp(buspirate_gpd_client_error(EACCES),
		     "not allowed to talk to buspirate-daemon") == 0);
	CHECK(strcmp(buspirate_gpd_client_error(EPROTONOSUPPORT),
		     "buspirate-daemon is of another version") == 0);
	CHECK(strcmp(buspirate_gpd_client_error(EAGAIN),
		     "buspirate-daemon does not answer") == 0);
	CHECK(strcmp(buspirate_gpd_client_error(EPROTO),
		     "buspirate-daemon cannot be understood") == 0);
}

int main(void)
{
	fixture_init();
	test_session();
	test_no_daemon();
	test_errors();
	fixture_free();
	if (failures)
		return 1;
	puts("client tests passed");
	return 0;
}
