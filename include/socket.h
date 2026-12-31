/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_SOCKET_H
#define BUSPIRATE_GPD_SOCKET_H

#include <sys/socket.h>
#include <sys/un.h>

/* The socket of buspirate-daemon when nothing else is given. */
#define BUSPIRATE_GPD_SOCKET_DEFAULT "/run/buspirate-gpd/buspirate-daemon.sock"

/* BUSPIRATE_GPD_SOCKET if set, else BUSPIRATE_GPD_SOCKET_DEFAULT. */
const char *buspirate_gpd_socket_default(void);

/* Fills in the address of the Unix socket at path: 0 or ENAMETOOLONG. */
int buspirate_gpd_unix_address(struct sockaddr_un *address, const char *path);

#endif /* BUSPIRATE_GPD_SOCKET_H */
