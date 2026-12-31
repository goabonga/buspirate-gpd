/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "client.h"

#include "socket.h"
#include "wire.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

/* A daemon that does not answer within this is considered stuck; the
 * longest operations, a scan or a long transfer on a slow bus, take a few
 * seconds. */
#define DAEMON_TIMEOUT_S 20

static int connect_to(const char *path)
{
	struct sockaddr_un address;
	struct timeval timeout = {.tv_sec = DAEMON_TIMEOUT_S};
	int fd;

	if (buspirate_gpd_unix_address(&address, path))
		return -ENAMETOOLONG;
	fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return -errno;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
	if (connect(fd, (const struct sockaddr *)&address, sizeof(address)) <
	    0) {
		int error = errno;

		close(fd);
		return -error;
	}
	return fd;
}

/*
 * Sends one request to the daemon at path and reads its answer, which must
 * be of the type expected.
 */
static int exchange(const char *path, int type,
		    const struct buspirate_gpd_wire *request, int expected,
		    struct buspirate_gpd_wire *answer)
{
	int fd = connect_to(path);
	int got, error;

	if (fd < 0)
		return -fd;
	error =
	    buspirate_gpd_frame_send(fd, type, request->data, request->size);
	if (!error)
		error = buspirate_gpd_frame_recv(fd, &got, answer);
	close(fd);
	if (!error && got != expected)
		error = EPROTO;
	return error;
}

static int fetch(const char *path, struct buspirate_gpd_state *state,
		 struct buspirate_gpd_log *log)
{
	struct buspirate_gpd_wire request, answer;
	int error;

	buspirate_gpd_wire_init(&request);
	buspirate_gpd_wire_init(&answer);
	buspirate_gpd_since_encode(&request, log->next);
	error = exchange(path, BUSPIRATE_GPD_FRAME_STATE_REQUEST, &request,
			 BUSPIRATE_GPD_FRAME_STATE, &answer);
	if (!error &&
	    !buspirate_gpd_state_decode(state, log, answer.data, answer.size))
		error = EPROTO;
	buspirate_gpd_wire_free(&request);
	buspirate_gpd_wire_free(&answer);
	return error;
}

int buspirate_gpd_client_state(const char *path,
			       struct buspirate_gpd_state *state,
			       struct buspirate_gpd_log *log)
{
	uint64_t asked = log->next;
	int error = fetch(path, state, log);

	if (error || log->next >= asked)
		return error;
	buspirate_gpd_log_init(log);
	return fetch(path, state, log);
}

int buspirate_gpd_client_run(const char *path,
			     const struct buspirate_gpd_command *command,
			     struct buspirate_gpd_result *result)
{
	struct buspirate_gpd_wire request, answer;
	int error;

	memset(result, 0, sizeof(*result));
	buspirate_gpd_wire_init(&request);
	buspirate_gpd_wire_init(&answer);
	buspirate_gpd_command_encode(&request, command);
	error = exchange(path, BUSPIRATE_GPD_FRAME_COMMAND, &request,
			 BUSPIRATE_GPD_FRAME_RESULT, &answer);
	if (!error &&
	    !buspirate_gpd_result_decode(result, answer.data, answer.size))
		error = EPROTO;
	buspirate_gpd_wire_free(&request);
	buspirate_gpd_wire_free(&answer);
	return error;
}

const char *buspirate_gpd_client_error(int error)
{
	switch (error) {
	case ENOENT:
	case ECONNREFUSED:
		return "buspirate-daemon is not running";
	case EACCES:
	case EPERM:
		return "not allowed to talk to buspirate-daemon";
	case EPROTONOSUPPORT:
		return "buspirate-daemon is of another version";
	case EAGAIN:
	case ETIMEDOUT:
		return "buspirate-daemon does not answer";
	default:
		return "buspirate-daemon cannot be understood";
	}
}
