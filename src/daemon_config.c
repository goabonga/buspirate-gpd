/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon_config.h"

#include "toml_bridge.h"

#include <errno.h>
#include <json-c/json.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* More than any sensible configuration; a guard against a wrong file. */
#define FILE_MAX 65536

static bool failure(char *error, size_t cap, const char *what,
		    const char *detail)
{
	snprintf(error, cap, "%s: %s", what, detail);
	return false;
}

/* An absolute path that fits, or a message. */
static bool path_value(struct json_object *value, char *out, size_t cap,
		       const char *name, char *error, size_t error_cap)
{
	const char *text;

	if (!value || !json_object_is_type(value, json_type_string))
		return failure(error, error_cap, name, "expected a path");
	text = json_object_get_string(value);
	if (strlen(text) != (size_t)json_object_get_string_len(value) ||
	    text[0] != '/')
		return failure(error, error_cap, name,
			       "expected an absolute path");
	if (strlen(text) >= cap)
		return failure(error, error_cap, name, "path too long");
	snprintf(out, cap, "%s", text);
	return true;
}

static bool device(struct buspirate_gpd_daemon_config *c,
		   struct json_object *table, char *error, size_t cap)
{
	if (!table)
		return true;
	if (!json_object_is_type(table, json_type_object))
		return failure(error, cap, "device", "expected a table");
	json_object_object_foreach(table, key, value)
	{
		if (strcmp(key, "path") == 0) {
			/* An empty path is no path. */
			if (json_object_is_type(value, json_type_string) &&
			    !json_object_get_string_len(value))
				continue;
			if (!path_value(value, c->path, sizeof(c->path),
					"device.path", error, cap))
				return false;
		} else if (strcmp(key, "exclude") == 0) {
			size_t count;

			if (!json_object_is_type(value, json_type_array))
				return failure(error, cap, "device.exclude",
					       "expected a list of paths");
			count = json_object_array_length(value);
			if (count > BUSPIRATE_GPD_EXCLUDE_MAX)
				return failure(error, cap, "device.exclude",
					       "too many paths");
			for (size_t i = 0; i < count; i++)
				if (!path_value(
					json_object_array_get_idx(value, i),
					c->exclude[i], sizeof(c->exclude[i]),
					"device.exclude", error, cap))
					return false;
			c->exclude_count = count;
		} else {
			return failure(error, cap, key,
				       "unknown key of [device]");
		}
	}
	return true;
}

static char *read_file(const char *file, size_t *size, char *error, size_t cap)
{
	FILE *f = fopen(file, "r");
	char *text;

	if (!f) {
		failure(error, cap, file, strerror(errno));
		return NULL;
	}
	text = malloc(FILE_MAX + 1);
	if (!text) {
		fclose(f);
		failure(error, cap, file, "out of memory");
		return NULL;
	}
	*size = fread(text, 1, FILE_MAX + 1, f);
	if (ferror(f) || *size > FILE_MAX) {
		failure(error, cap, file,
			ferror(f) ? "cannot be read" : "file too large");
		fclose(f);
		free(text);
		return NULL;
	}
	fclose(f);
	text[*size] = '\0';
	return text;
}

bool buspirate_gpd_daemon_config_load(struct buspirate_gpd_daemon_config *c,
				      const char *file, char *error, size_t cap)
{
	struct buspirate_gpd_daemon_config candidate;
	struct json_object *root;
	char detail[512] = "";
	size_t size = 0;
	char *text;
	bool ok = true;

	memset(c, 0, sizeof(*c));
	if (!file) {
		file = BUSPIRATE_GPD_DAEMON_CONFIG;
		if (access(file, F_OK) != 0 && errno == ENOENT)
			return true;
	}
	if (strlen(file) >= sizeof(c->file))
		return failure(error, cap, file, "path too long");
	text = read_file(file, &size, error, cap);
	if (!text)
		return false;
	root =
	    buspirate_gpd_toml_parse(text, size, file, detail, sizeof(detail));
	free(text);
	if (!root)
		return failure(error, cap, file, detail);
	candidate = *c;
	json_object_object_foreach(root, key, value)
	{
		(void)value;
		if (strcmp(key, "device") != 0) {
			ok = failure(detail, sizeof(detail), key,
				     "unknown configuration table");
			break;
		}
	}
	if (ok) {
		struct json_object *table = NULL;

		json_object_object_get_ex(root, "device", &table);
		ok = device(&candidate, table, detail, sizeof(detail));
	}
	json_object_put(root);
	if (!ok)
		return failure(error, cap, file, detail);
	*c = candidate;
	snprintf(c->file, sizeof(c->file), "%s", file);
	return true;
}

void buspirate_gpd_daemon_config_apply(
    const struct buspirate_gpd_daemon_config *config,
    struct buspirate_gpd_daemon *daemon)
{
	snprintf(daemon->forced, sizeof(daemon->forced), "%s", config->path);
	daemon->excluded_count = config->exclude_count;
	for (size_t i = 0; i < config->exclude_count; i++)
		snprintf(daemon->excluded[i], sizeof(daemon->excluded[i]), "%s",
			 config->exclude[i]);
}

void buspirate_gpd_daemon_config_dump(FILE *out)
{
	fputs("# buspirate-daemon configuration; unspecified values retain "
	      "their defaults.\n"
	      "[device]\n"
	      "# The only serial port to probe, whatever adapter it belongs "
	      "to; when\n"
	      "# empty, the ttyUSB port of every FT232R adapter (USB "
	      "0403:6001) is probed.\n"
	      "path = \"\"\n"
	      "# Serial ports that are never opened.\n"
	      "exclude = []\n",
	      out);
}
