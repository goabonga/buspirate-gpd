/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "buspirate-gpd.h"

#include <stdio.h>

int main(int argc, char **argv)
{
	int status = buspirate_gpd_cli(argc, argv, stdout, stderr);

	return status < 0 ? buspirate_gpd_run() : status;
}
