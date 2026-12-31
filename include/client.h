/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_CLIENT_H
#define BUSPIRATE_GPD_CLIENT_H

#include "state.h"

/*
 * Asks the daemon listening on the socket at path for the state of the
 * device and for the lines of its log from the sequence number log->next,
 * which are appended to the log. A daemon whose log is behind that number
 * was started again: the log is emptied and read from its beginning.
 * Returns 0, or an errno value: ENOENT or ECONNREFUSED when no daemon
 * listens there, EACCES when the socket is not open to the user,
 * EPROTONOSUPPORT for a daemon of another protocol version, EPROTO for an
 * answer that cannot be read.
 */
int buspirate_gpd_client_state(const char *path,
			       struct buspirate_gpd_state *state,
			       struct buspirate_gpd_log *log);

/*
 * Has the daemon run an operation on the device and waits for its result.
 * Returns 0 when a result was received, whatever its status, or an errno
 * value as buspirate_gpd_client_state() does.
 */
int buspirate_gpd_client_run(const char *path,
			     const struct buspirate_gpd_command *command,
			     struct buspirate_gpd_result *result);

/* What to tell the user of an errno value of the two functions above. */
const char *buspirate_gpd_client_error(int error);

#endif /* BUSPIRATE_GPD_CLIENT_H */
