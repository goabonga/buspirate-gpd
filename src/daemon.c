/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon.h"

#include "serial.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

void buspirate_gpd_daemon_init(struct buspirate_gpd_daemon *daemon,
			       const char *root)
{
	memset(daemon, 0, sizeof(*daemon));
	buspirate_gpd_device_init(&daemon->device);
	snprintf(daemon->root, sizeof(daemon->root), "%s", root);
}

/* Whether two paths name the same file, links followed. */
static bool same_file(const char *a, const char *b)
{
	char real_a[PATH_MAX], real_b[PATH_MAX];

	if (strcmp(a, b) == 0)
		return true;
	return realpath(a, real_a) && realpath(b, real_b) &&
	       strcmp(real_a, real_b) == 0;
}

/* The ports that may be probed. */
static size_t candidates(const struct buspirate_gpd_daemon *daemon,
			 struct buspirate_gpd_port *ports)
{
	struct buspirate_gpd_port found[BUSPIRATE_GPD_SCAN_MAX];
	size_t count, kept = 0;
	struct stat st;

	if (daemon->forced[0]) {
		if (stat(daemon->forced, &st) != 0)
			return 0;
		snprintf(ports[0].path, sizeof(ports[0].path), "%s",
			 daemon->forced);
		return 1;
	}
	count = buspirate_gpd_scan(daemon->root, found, BUSPIRATE_GPD_SCAN_MAX);
	for (size_t i = 0; i < count; i++) {
		bool excluded = false;

		for (size_t j = 0; j < daemon->excluded_count; j++)
			excluded = excluded || same_file(found[i].path,
							 daemon->excluded[j]);
		if (!excluded)
			ports[kept++] = found[i];
	}
	return kept;
}

static bool listed(const struct buspirate_gpd_port *ports, size_t count,
		   const char *path)
{
	for (size_t i = 0; i < count; i++)
		if (strcmp(ports[i].path, path) == 0)
			return true;
	return false;
}

static bool rejected(const struct buspirate_gpd_daemon *daemon,
		     const char *path)
{
	for (size_t i = 0; i < daemon->rejected_count; i++)
		if (strcmp(daemon->rejected[i].path, path) == 0)
			return true;
	return false;
}

static void reject(struct buspirate_gpd_daemon *daemon, const char *path,
		   const char *note)
{
	struct buspirate_gpd_rejected *slot;

	if (rejected(daemon, path) ||
	    daemon->rejected_count == BUSPIRATE_GPD_SCAN_MAX)
		return;
	slot = &daemon->rejected[daemon->rejected_count++];
	snprintf(slot->path, sizeof(slot->path), "%s", path);
	snprintf(slot->note, sizeof(slot->note), "%s", note);
}

/* A device that was given up while its port is still there is not probed
 * again on its own. */
static void settle(struct buspirate_gpd_daemon *daemon)
{
	if (daemon->held[0] && daemon->device.fd < 0) {
		reject(daemon, daemon->held, daemon->device.state.note);
		daemon->held[0] = '\0';
	}
}

/* Says in the state why no device is held. */
static void explain(struct buspirate_gpd_daemon *daemon, size_t ports)
{
	char *note = daemon->device.state.note;
	size_t cap = sizeof(daemon->device.state.note), used = 0;

	if (daemon->device.fd >= 0)
		return;
	note[0] = '\0';
	for (size_t i = 0; i < daemon->rejected_count && used + 1 < cap; i++) {
		int n = snprintf(note + used, cap - used, "%s%s", i ? "; " : "",
				 daemon->rejected[i].note);

		used += n > 0 ? (size_t)n : 0;
	}
	if (daemon->rejected_count || ports)
		return;
	if (daemon->forced[0])
		snprintf(note, cap, "%s: not there", daemon->forced);
	else
		snprintf(note, cap,
			 "no serial port of an FT232R adapter is plugged in");
}

void buspirate_gpd_daemon_rescan(struct buspirate_gpd_daemon *daemon)
{
	struct buspirate_gpd_port ports[BUSPIRATE_GPD_SCAN_MAX];
	size_t count = candidates(daemon, ports), kept = 0;

	if (daemon->device.fd >= 0) {
		buspirate_gpd_device_pump(&daemon->device);
		if (daemon->device.fd >= 0 &&
		    !listed(ports, count, daemon->held))
			buspirate_gpd_device_lost(&daemon->device,
						  "was unplugged");
	}
	settle(daemon);
	/* A port that was unplugged is probed again when it comes back. */
	for (size_t i = 0; i < daemon->rejected_count; i++)
		if (listed(ports, count, daemon->rejected[i].path))
			daemon->rejected[kept++] = daemon->rejected[i];
	daemon->rejected_count = kept;
	for (size_t i = 0; i < count && daemon->device.fd < 0; i++) {
		if (rejected(daemon, ports[i].path))
			continue;
		if (buspirate_gpd_device_take(&daemon->device, ports[i].path)) {
			snprintf(daemon->held, sizeof(daemon->held), "%s",
				 ports[i].path);
			break;
		}
		buspirate_gpd_log_add(&daemon->device.log,
				      buspirate_gpd_realtime(),
				      BUSPIRATE_GPD_LOG_INFO, "device", "%s",
				      daemon->device.state.note);
		reject(daemon, ports[i].path, daemon->device.state.note);
	}
	explain(daemon, count);
}

void buspirate_gpd_daemon_close(struct buspirate_gpd_daemon *daemon)
{
	buspirate_gpd_device_release(&daemon->device);
	daemon->held[0] = '\0';
}

static void run(struct buspirate_gpd_daemon *daemon,
		const struct buspirate_gpd_command *command,
		struct buspirate_gpd_result *result)
{
	if (command->op != BUSPIRATE_GPD_OP_PROBE) {
		buspirate_gpd_device_run(&daemon->device, command, result);
		settle(daemon);
		buspirate_gpd_daemon_rescan(daemon);
		return;
	}
	if (daemon->device.fd < 0) {
		daemon->rejected_count = 0;
		buspirate_gpd_daemon_rescan(daemon);
	}
	result->status = daemon->device.fd >= 0 ? BUSPIRATE_GPD_STATUS_OK
						: BUSPIRATE_GPD_STATUS_ABSENT;
	if (daemon->device.fd >= 0)
		snprintf(result->message, sizeof(result->message),
			 "%s on %.150s", daemon->device.state.versions.hardware,
			 daemon->device.state.path);
	else
		snprintf(result->message, sizeof(result->message), "%.255s",
			 daemon->device.state.note);
}

int buspirate_gpd_daemon_handle(void *context, int type,
				struct buspirate_gpd_reader *request,
				struct buspirate_gpd_wire *answer)
{
	struct buspirate_gpd_daemon *daemon = context;
	struct buspirate_gpd_command command;
	struct buspirate_gpd_result result = {0};

	if (type == BUSPIRATE_GPD_FRAME_STATE_REQUEST) {
		uint64_t since = buspirate_gpd_since_decode(request);

		if (daemon->device.fd < 0)
			buspirate_gpd_daemon_rescan(daemon);
		buspirate_gpd_device_measure(&daemon->device);
		settle(daemon);
		if (daemon->device.fd < 0)
			buspirate_gpd_daemon_rescan(daemon);
		buspirate_gpd_state_encode(answer, &daemon->device.state,
					   &daemon->device.log, since);
		return BUSPIRATE_GPD_FRAME_STATE;
	}
	if (type != BUSPIRATE_GPD_FRAME_COMMAND)
		return 0;
	if (buspirate_gpd_command_decode(&command, request)) {
		run(daemon, &command, &result);
	} else {
		result.status = BUSPIRATE_GPD_STATUS_INVALID;
		snprintf(result.message, sizeof(result.message),
			 "the request cannot be read");
	}
	buspirate_gpd_result_encode(answer, &result);
	return BUSPIRATE_GPD_FRAME_RESULT;
}
