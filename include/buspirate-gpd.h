/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef BUSPIRATE_GPD_H
#define BUSPIRATE_GPD_H

#include <stdio.h>

#define BUSPIRATE_GPD_VERSION "0.0.0"

/* Handles the command line; returns the exit status. */
int buspirate_gpd_cli(int argc, char **argv, FILE *out, FILE *err);

#endif /* BUSPIRATE_GPD_H */
