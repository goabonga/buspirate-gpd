/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "scan.h"

#include <dirent.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* How far above the tty the USB device is looked for: the tty class, the
 * port, the interface, then the device. */
#define PARENTS 6

/* Whether the file directory/name holds exactly the word wanted. */
static bool holds(const char *directory, const char *name, const char *wanted)
{
	char path[PATH_MAX + 32], word[16];
	size_t length = strlen(wanted), got;
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", directory, name);
	f = fopen(path, "r");
	if (!f)
		return false;
	got = fread(word, 1, sizeof(word), f);
	fclose(f);
	/* The word, then nothing or the end of the line. */
	return got >= length && length < sizeof(word) &&
	       strncasecmp(word, wanted, length) == 0 &&
	       (got == length || word[length] == '\n');
}

/* Whether the tty of sysfs at link belongs to a USB device with the
 * identifiers of an FT232R. */
static bool is_ft232r(const char *sys, const char *link)
{
	char directory[PATH_MAX], real_sys[PATH_MAX];
	size_t inside;

	if (!realpath(sys, real_sys) || !realpath(link, directory))
		return false;
	inside = strlen(real_sys);
	for (int i = 0; i < PARENTS; i++) {
		char *slash = strrchr(directory, '/');

		/* Never above sysfs. */
		if (!slash || strncmp(directory, real_sys, inside) != 0 ||
		    (size_t)(slash - directory) < inside)
			return false;
		*slash = '\0';
		if (holds(directory, "idVendor", BUSPIRATE_GPD_USB_VENDOR))
			return holds(directory, "idProduct",
				     BUSPIRATE_GPD_USB_PRODUCT);
	}
	return false;
}

static int by_path(const void *a, const void *b)
{
	const struct buspirate_gpd_port *x = a, *y = b;
	size_t nx = strlen(x->path), ny = strlen(y->path);

	/* ttyUSB2 before ttyUSB10. */
	if (nx != ny)
		return nx < ny ? -1 : 1;
	return strcmp(x->path, y->path);
}

size_t buspirate_gpd_scan(const char *root, struct buspirate_gpd_port *ports,
			  size_t cap)
{
	char sys[PATH_MAX], class[PATH_MAX + 16];
	struct dirent *entry;
	size_t count = 0;
	DIR *dir;

	if (snprintf(sys, sizeof(sys), "%s/sys", root) >= (int)sizeof(sys))
		return 0;
	snprintf(class, sizeof(class), "%s/class/tty", sys);
	dir = opendir(class);
	if (!dir)
		return 0;
	while (count < cap) {
		char link[PATH_MAX + 300];
		int n;

		entry = readdir(dir);
		if (!entry)
			break;
		if (strncmp(entry->d_name, "ttyUSB", 6) != 0)
			continue;
		snprintf(link, sizeof(link), "%s/%s", class, entry->d_name);
		if (!is_ft232r(sys, link))
			continue;
		n = snprintf(ports[count].path, sizeof(ports[count].path),
			     "%s/dev/%s", root, entry->d_name);
		if (n > 0 && (size_t)n < sizeof(ports[count].path))
			count++;
	}
	closedir(dir);
	qsort(ports, count, sizeof(ports[0]), by_path);
	return count;
}
