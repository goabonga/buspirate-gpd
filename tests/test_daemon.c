/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon.h"
#include "fixture.h"
#include "server.h"
#include "sim.h"
#include "socket.h"

#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>

static struct buspirate_gpd_daemon service;
static struct buspirate_gpd_log seen;
static struct sim sims[2];

static void start(void)
{
	buspirate_gpd_daemon_init(&service, fixture_root);
	service.device.reply_ms = 200;
	service.device.probe_ms = 60;
	service.device.banner_ms = 300;
}

static const char *dev(const char *name)
{
	static char path[8300];

	snprintf(path, sizeof(path), "%s/dev/%s", fixture_root, name);
	return path;
}

static void plug(struct sim *sim, enum sim_kind kind, const char *name)
{
	sim_plug(sim, kind);
	sim_tree_plug(fixture_root, name, sim->slave);
}

static void unplug(struct sim *sim, const char *name)
{
	sim_tree_unplug(fixture_root, name);
	sim_unplug(sim);
}

static void test_default(void)
{
	unsetenv("BUSPIRATE_GPD_SOCKET");
	CHECK(strcmp(buspirate_gpd_socket_default(),
		     "/run/buspirate-gpd/buspirate-daemon.sock") == 0);
	setenv("BUSPIRATE_GPD_SOCKET", "/tmp/elsewhere.sock", 1);
	CHECK(strcmp(buspirate_gpd_socket_default(), "/tmp/elsewhere.sock") ==
	      0);
	setenv("BUSPIRATE_GPD_SOCKET", "", 1);
	CHECK(strcmp(buspirate_gpd_socket_default(),
		     BUSPIRATE_GPD_SOCKET_DEFAULT) == 0);
	unsetenv("BUSPIRATE_GPD_SOCKET");
}

static void test_plugged_and_unplugged(void)
{
	start();
	buspirate_gpd_daemon_rescan(&service);
	CHECK(!service.device.state.present);
	CHECK(strcmp(service.device.state.note,
		     "no serial port of an FT232R adapter is plugged in") == 0);

	plug(&sims[0], SIM_V3, "ttyUSB0");
	buspirate_gpd_daemon_rescan(&service);
	CHECK(service.device.state.present);
	CHECK(strcmp(service.device.state.path, dev("ttyUSB0")) == 0);
	CHECK(!service.device.state.note[0]);
	/* Looking again does not take it again. */
	buspirate_gpd_daemon_rescan(&service);
	CHECK(sims[0].restarts == 1);

	unplug(&sims[0], "ttyUSB0");
	buspirate_gpd_daemon_rescan(&service);
	CHECK(!service.device.state.present && service.device.fd < 0);
	CHECK(strcmp(service.device.state.note,
		     "no serial port of an FT232R adapter is plugged in") == 0);

	plug(&sims[0], SIM_COMMUNITY, "ttyUSB3");
	buspirate_gpd_daemon_rescan(&service);
	CHECK(service.device.state.present);
	CHECK(strcmp(service.device.state.path, dev("ttyUSB3")) == 0);
	buspirate_gpd_daemon_close(&service);
	CHECK(sims[0].mode == SIM_TEXT && sims[0].restarts == 2);
	unplug(&sims[0], "ttyUSB3");
}

static struct buspirate_gpd_result command(struct buspirate_gpd_command c)
{
	struct buspirate_gpd_result result = {.status = 99};
	struct buspirate_gpd_wire request, answer;
	struct buspirate_gpd_reader reader;

	buspirate_gpd_wire_init(&request);
	buspirate_gpd_wire_init(&answer);
	buspirate_gpd_command_encode(&request, &c);
	buspirate_gpd_reader_init(&reader, request.data, request.size);
	CHECK(buspirate_gpd_daemon_handle(&service, BUSPIRATE_GPD_FRAME_COMMAND,
					  &reader, &answer) ==
	      BUSPIRATE_GPD_FRAME_RESULT);
	CHECK(buspirate_gpd_result_decode(&result, answer.data, answer.size));
	buspirate_gpd_wire_free(&request);
	buspirate_gpd_wire_free(&answer);
	return result;
}

static struct buspirate_gpd_state state(uint64_t since)
{
	struct buspirate_gpd_state got;
	struct buspirate_gpd_wire request, answer;
	struct buspirate_gpd_reader reader;

	buspirate_gpd_wire_init(&request);
	buspirate_gpd_wire_init(&answer);
	buspirate_gpd_since_encode(&request, since);
	buspirate_gpd_reader_init(&reader, request.data, request.size);
	CHECK(buspirate_gpd_daemon_handle(
		  &service, BUSPIRATE_GPD_FRAME_STATE_REQUEST, &reader,
		  &answer) == BUSPIRATE_GPD_FRAME_STATE);
	buspirate_gpd_log_init(&seen);
	CHECK(
	    buspirate_gpd_state_decode(&got, &seen, answer.data, answer.size));
	buspirate_gpd_wire_free(&request);
	buspirate_gpd_wire_free(&answer);
	return got;
}

static void test_ports_that_are_no_bus_pirate(void)
{
	struct buspirate_gpd_command probe = {.op = BUSPIRATE_GPD_OP_PROBE};
	struct buspirate_gpd_result result;
	char note[9000];

	start();
	plug(&sims[0], SIM_SILENT, "ttyUSB0");
	buspirate_gpd_daemon_rescan(&service);
	snprintf(note, sizeof(note), "%s: no Bus Pirate answered the probe",
		 dev("ttyUSB0"));
	CHECK(!service.device.state.present);
	CHECK(strcmp(service.device.state.note, note) == 0);
	CHECK(sims[0].received_count == 20 && sim_only_zeros(&sims[0]));
	/* It is left alone from then on, whoever looks or asks the state. */
	buspirate_gpd_daemon_rescan(&service);
	CHECK(!state(0).present);
	CHECK(strcmp(state(0).note, note) == 0);
	CHECK(sims[0].received_count == 20);
	/* The refusal is in the log, once. */
	CHECK(seen.count == 1);
	CHECK(strcmp(buspirate_gpd_log_at(&seen, 0)->message, note) == 0);

	/* The Bus Pirate plugged in beside it is taken. */
	plug(&sims[1], SIM_V3, "ttyUSB1");
	buspirate_gpd_daemon_rescan(&service);
	CHECK(service.device.state.present);
	CHECK(strcmp(service.device.state.path, dev("ttyUSB1")) == 0);
	CHECK(sims[0].received_count == 20);
	/* Probing again is for when no device is held. */
	result = command(probe);
	CHECK(result.status == 0);
	CHECK(strstr(result.message, "Bus Pirate v3.5 on "));
	CHECK(sims[0].received_count == 20 && sims[1].restarts == 1);
	unplug(&sims[1], "ttyUSB1");
	buspirate_gpd_daemon_rescan(&service);
	CHECK(strcmp(service.device.state.note, note) == 0);
	CHECK(sims[0].received_count == 20);

	/* A client asks: the port is probed once more. */
	result = command(probe);
	CHECK(result.status == BUSPIRATE_GPD_STATUS_ABSENT);
	CHECK(strncmp(result.message, note, 255) == 0);
	CHECK(sims[0].received_count == 40 && sim_only_zeros(&sims[0]));
	/* Unplugged and plugged in again, it is probed again. */
	unplug(&sims[0], "ttyUSB0");
	buspirate_gpd_daemon_rescan(&service);
	plug(&sims[0], SIM_GARBAGE, "ttyUSB0");
	buspirate_gpd_daemon_rescan(&service);
	CHECK(sims[0].received_count == 20);
	unplug(&sims[0], "ttyUSB0");
}

static void test_configured_ports(void)
{
	start();
	plug(&sims[0], SIM_V3, "ttyUSB0");
	plug(&sims[1], SIM_V3, "ttyUSB1");
	/* An excluded port is never opened, by its name or by a link. */
	CHECK(symlink(dev("ttyUSB0"), fixture_path("by-id")) == 0);
	snprintf(service.excluded[0], sizeof(service.excluded[0]), "%.255s",
		 fixture_path("by-id"));
	service.excluded_count = 1;
	buspirate_gpd_daemon_rescan(&service);
	CHECK(strcmp(service.device.state.path, dev("ttyUSB1")) == 0);
	CHECK(sims[0].received_count == 0);
	buspirate_gpd_daemon_close(&service);

	/* A configured port is the only one probed, whatever sysfs says. */
	start();
	sim_tree_unplug(fixture_root, "ttyUSB0");
	CHECK(symlink(sims[0].slave, fixture_path("bench")) == 0);
	snprintf(service.forced, sizeof(service.forced), "%.255s",
		 fixture_path("bench"));
	buspirate_gpd_daemon_rescan(&service);
	CHECK(service.device.state.present);
	CHECK(strcmp(service.device.state.path, fixture_path("bench")) == 0);
	CHECK(sims[1].restarts == 2);
	unlink(fixture_path("bench"));
	buspirate_gpd_daemon_rescan(&service);
	CHECK(!service.device.state.present);
	CHECK(strstr(service.device.state.note, "bench: not there"));
	unlink(fixture_path("by-id"));
	sim_unplug(&sims[0]);
	unplug(&sims[1], "ttyUSB1");
}

static void test_requests(void)
{
	struct buspirate_gpd_command mode = {.op = BUSPIRATE_GPD_OP_MODE,
					     .mode = BUSPIRATE_GPD_MODE_I2C};
	struct buspirate_gpd_command scan = {.op = BUSPIRATE_GPD_OP_I2C_SCAN};
	struct buspirate_gpd_state got;
	struct buspirate_gpd_wire answer;
	struct buspirate_gpd_reader reader;
	uint64_t next;

	start();
	CHECK(command(mode).status == BUSPIRATE_GPD_STATUS_ABSENT);
	/* A state request looks for a device when none is held. */
	plug(&sims[0], SIM_V3, "ttyUSB0");
	got = state(0);
	CHECK(got.present && got.mode == BUSPIRATE_GPD_MODE_HIZ);
	CHECK(strcmp(got.versions.hardware, "Bus Pirate v3.5") == 0);
	/* In HiZ the pins and the probe come with the state. */
	CHECK(got.measured && got.pins == 0x15 && fabs(got.volts - 3.3) < 1e-9);
	CHECK(seen.count == 1 && seen.next == 1);
	next = seen.next;

	CHECK(command(mode).status == 0);
	CHECK(command(scan).status == 0);
	got = state(next);
	CHECK(got.mode == BUSPIRATE_GPD_MODE_I2C && !got.measured);
	/* Only the lines the client has not seen. */
	CHECK(seen.count == 2 && buspirate_gpd_log_at(&seen, 0)->seq == 1);
	CHECK(strstr(buspirate_gpd_log_at(&seen, 1)->message, "0x50 0x68"));
	/* A request without a sequence gets every line. */
	buspirate_gpd_wire_init(&answer);
	buspirate_gpd_reader_init(&reader, "", 0);
	CHECK(buspirate_gpd_daemon_handle(
		  &service, BUSPIRATE_GPD_FRAME_STATE_REQUEST, &reader,
		  &answer) == BUSPIRATE_GPD_FRAME_STATE);
	buspirate_gpd_log_init(&seen);
	CHECK(
	    buspirate_gpd_state_decode(&got, &seen, answer.data, answer.size));
	CHECK(seen.count == 3);

	/* A request that cannot be read, and one of another kind. */
	buspirate_gpd_wire_clear(&answer);
	buspirate_gpd_reader_init(&reader, "abc", 3);
	CHECK(buspirate_gpd_daemon_handle(&service, BUSPIRATE_GPD_FRAME_COMMAND,
					  &reader, &answer) ==
	      BUSPIRATE_GPD_FRAME_RESULT);
	CHECK(answer.size > 4 &&
	      answer.data[3] == BUSPIRATE_GPD_STATUS_INVALID);
	buspirate_gpd_wire_clear(&answer);
	CHECK(buspirate_gpd_daemon_handle(&service, 99, &reader, &answer) == 0);
	CHECK(answer.size == 0);
	buspirate_gpd_wire_free(&answer);

	/* A device that stops answering is given up, and not taken again
	 * until a client asks. */
	sims[0].deaf = -1;
	CHECK(command(scan).status == BUSPIRATE_GPD_STATUS_DEVICE);
	got = state(0);
	CHECK(!got.present && strstr(got.note, "stopped answering"));
	sims[0].deaf = 0;
	buspirate_gpd_daemon_rescan(&service);
	CHECK(!state(0).present);
	CHECK(command(
		  (struct buspirate_gpd_command){.op = BUSPIRATE_GPD_OP_PROBE})
		  .status == 0);
	CHECK(state(0).present);
	buspirate_gpd_daemon_close(&service);
	unplug(&sims[0], "ttyUSB0");
}

static void test_timeout(void)
{
	struct buspirate_gpd_server server;
	char path[8192];

	start();
	snprintf(path, sizeof(path), "%s/quiet.sock", fixture_root);
	CHECK(buspirate_gpd_server_open(&server, path, 0600) == 0);
	/* Nobody asks: the wait times out. */
	CHECK(buspirate_gpd_server_serve(
		  &server, 10, buspirate_gpd_daemon_handle, &service) == 0);
	buspirate_gpd_server_close(&server);
	/* The socket file goes with the server. */
	CHECK(access(path, F_OK) != 0);
}

static void test_stale_socket(void)
{
	struct buspirate_gpd_server first, second;
	char path[8192];

	/* A socket file left by a daemon that is gone is replaced... */
	snprintf(path, sizeof(path), "%s/stale.sock", fixture_root);
	CHECK(buspirate_gpd_server_open(&first, path, 0600) == 0);
	close(first.fd);
	CHECK(buspirate_gpd_server_open(&second, path, 0600) == 0);
	buspirate_gpd_server_close(&second);

	/* ...but nothing else is. */
	fixture_put("regular", "x");
	snprintf(path, sizeof(path), "%s/regular", fixture_root);
	CHECK(buspirate_gpd_server_open(&second, path, 0600) == EADDRINUSE);
}

static void test_bad_client(void)
{
	struct buspirate_gpd_server server;
	struct sockaddr_un address;
	char path[8192];
	int fd;

	start();
	snprintf(path, sizeof(path), "%s/bad.sock", fixture_root);
	CHECK(buspirate_gpd_server_open(&server, path, 0600) == 0);
	/* A client that sends noise is dropped, and the next one served. */
	CHECK(buspirate_gpd_unix_address(&address, path) == 0);
	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	CHECK(fd >= 0);
	if (fd >= 0) {
		CHECK(connect(fd, (const struct sockaddr *)&address,
			      sizeof(address)) == 0);
		CHECK(write(fd, "garbage garbage garbage garbage", 32) == 32);
		CHECK(buspirate_gpd_server_serve(&server, 1000,
						 buspirate_gpd_daemon_handle,
						 &service) == 1);
		close(fd);
	}
	buspirate_gpd_server_close(&server);
}

int main(void)
{
	fixture_init();
	test_default();
	test_plugged_and_unplugged();
	test_ports_that_are_no_bus_pirate();
	test_configured_ports();
	test_requests();
	test_timeout();
	test_stale_socket();
	test_bad_client();
	fixture_free();
	if (failures)
		return 1;
	puts("daemon tests passed");
	return 0;
}
