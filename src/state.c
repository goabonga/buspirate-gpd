/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "state.h"

#include <stdio.h>
#include <string.h>

void buspirate_gpd_log_init(struct buspirate_gpd_log *log)
{
	log->next = 0;
	log->first = 0;
	log->count = 0;
}

static struct buspirate_gpd_log_entry *slot(struct buspirate_gpd_log *log,
					    size_t i)
{
	return &log->entries[(log->first + i) % BUSPIRATE_GPD_LOG_MAX];
}

const struct buspirate_gpd_log_entry *
buspirate_gpd_log_at(const struct buspirate_gpd_log *log, size_t i)
{
	return &log->entries[(log->first + i) % BUSPIRATE_GPD_LOG_MAX];
}

/* The slot of a new line, the oldest dropped when the log is full. */
static struct buspirate_gpd_log_entry *append(struct buspirate_gpd_log *log)
{
	if (log->count == BUSPIRATE_GPD_LOG_MAX) {
		log->first = (log->first + 1) % BUSPIRATE_GPD_LOG_MAX;
		log->count--;
	}
	return slot(log, log->count++);
}

void buspirate_gpd_log_add(struct buspirate_gpd_log *log, double time,
			   uint32_t level, const char *source,
			   const char *format, ...)
{
	struct buspirate_gpd_log_entry *entry = append(log);
	va_list arguments;

	entry->seq = log->next++;
	entry->time = time;
	entry->level = level;
	snprintf(entry->source, sizeof(entry->source), "%s", source);
	va_start(arguments, format);
	vsnprintf(entry->message, sizeof(entry->message), format, arguments);
	va_end(arguments);
}

void buspirate_gpd_state_init(struct buspirate_gpd_state *state)
{
	memset(state, 0, sizeof(*state));
	buspirate_gpd_state_enter(state, BUSPIRATE_GPD_MODE_HIZ);
}

void buspirate_gpd_state_enter(struct buspirate_gpd_state *state, uint32_t mode)
{
	state->mode = mode;
	state->power = state->pullups = state->aux = false;
	/* A bus mode sets the supplies and the two pins with one command:
	 * until CS is switched, that command leaves it high, which releases
	 * the pin when the outputs are open drain. */
	state->cs = mode != BUSPIRATE_GPD_MODE_HIZ;
	state->monitor = false;
	state->measured = false;
	state->pins = 0;
	state->volts = 0;
	state->i2c_speed = BUSPIRATE_GPD_BP_I2C_SPEED_DEFAULT;
	state->spi_speed = BUSPIRATE_GPD_BP_SPI_SPEED_DEFAULT;
	state->spi_push_pull = false;
	state->spi_idle_high = false;
	state->spi_active_to_idle = true;
	state->spi_sample_end = false;
	state->uart_baud = BUSPIRATE_GPD_BP_UART_BAUD_DEFAULT;
	state->uart_format = 0;
	state->uart_push_pull = false;
	state->uart_two_stop = false;
	state->uart_inverted = false;
}

static void put_flag(struct buspirate_gpd_wire *w, bool flag)
{
	buspirate_gpd_put_u32(w, flag ? 1 : 0);
}

static bool get_flag(struct buspirate_gpd_reader *r)
{
	return buspirate_gpd_get_u32(r) != 0;
}

void buspirate_gpd_state_encode(struct buspirate_gpd_wire *w,
				const struct buspirate_gpd_state *state,
				const struct buspirate_gpd_log *log,
				uint64_t since)
{
	size_t mark = buspirate_gpd_wire_begin(w, BUSPIRATE_GPD_SECTION_DEVICE);
	uint32_t lines = 0;

	put_flag(w, state->present);
	buspirate_gpd_put_str(w, state->path);
	buspirate_gpd_put_str(w, state->versions.hardware);
	buspirate_gpd_put_str(w, state->versions.firmware);
	buspirate_gpd_put_str(w, state->versions.bootloader);
	buspirate_gpd_put_str(w, state->versions.chip);
	buspirate_gpd_put_str(w, state->note);
	buspirate_gpd_wire_end(w, mark);

	mark = buspirate_gpd_wire_begin(w, BUSPIRATE_GPD_SECTION_MODE);
	buspirate_gpd_put_u32(w, state->mode);
	put_flag(w, state->power);
	put_flag(w, state->pullups);
	put_flag(w, state->aux);
	put_flag(w, state->cs);
	put_flag(w, state->monitor);
	buspirate_gpd_put_u32(w, state->i2c_speed);
	buspirate_gpd_put_u32(w, state->spi_speed);
	put_flag(w, state->spi_push_pull);
	put_flag(w, state->spi_idle_high);
	put_flag(w, state->spi_active_to_idle);
	put_flag(w, state->spi_sample_end);
	buspirate_gpd_put_u32(w, state->uart_baud);
	buspirate_gpd_put_u32(w, state->uart_format);
	put_flag(w, state->uart_push_pull);
	put_flag(w, state->uart_two_stop);
	put_flag(w, state->uart_inverted);
	buspirate_gpd_wire_end(w, mark);

	mark = buspirate_gpd_wire_begin(w, BUSPIRATE_GPD_SECTION_PINS);
	put_flag(w, state->measured);
	buspirate_gpd_put_u32(w, state->pins);
	buspirate_gpd_put_f64(w, state->volts);
	buspirate_gpd_wire_end(w, mark);

	mark = buspirate_gpd_wire_begin(w, BUSPIRATE_GPD_SECTION_LOG);
	buspirate_gpd_put_u64(w, log->next);
	for (size_t i = 0; i < log->count; i++)
		if (buspirate_gpd_log_at(log, i)->seq >= since)
			lines++;
	buspirate_gpd_put_u32(w, lines);
	for (size_t i = 0; i < log->count; i++) {
		const struct buspirate_gpd_log_entry *entry =
		    buspirate_gpd_log_at(log, i);

		if (entry->seq < since)
			continue;
		buspirate_gpd_put_u64(w, entry->seq);
		buspirate_gpd_put_f64(w, entry->time);
		buspirate_gpd_put_u32(w, entry->level);
		buspirate_gpd_put_str(w, entry->source);
		buspirate_gpd_put_str(w, entry->message);
	}
	buspirate_gpd_wire_end(w, mark);
}

static void decode_device(struct buspirate_gpd_state *state,
			  struct buspirate_gpd_reader *r)
{
	state->present = get_flag(r);
	buspirate_gpd_get_str(r, state->path, sizeof(state->path));
	buspirate_gpd_get_str(r, state->versions.hardware,
			      sizeof(state->versions.hardware));
	buspirate_gpd_get_str(r, state->versions.firmware,
			      sizeof(state->versions.firmware));
	buspirate_gpd_get_str(r, state->versions.bootloader,
			      sizeof(state->versions.bootloader));
	buspirate_gpd_get_str(r, state->versions.chip,
			      sizeof(state->versions.chip));
	buspirate_gpd_get_str(r, state->note, sizeof(state->note));
}

static void decode_mode(struct buspirate_gpd_state *state,
			struct buspirate_gpd_reader *r)
{
	state->mode = buspirate_gpd_get_u32(r);
	state->power = get_flag(r);
	state->pullups = get_flag(r);
	state->aux = get_flag(r);
	state->cs = get_flag(r);
	state->monitor = get_flag(r);
	state->i2c_speed = buspirate_gpd_get_u32(r);
	state->spi_speed = buspirate_gpd_get_u32(r);
	state->spi_push_pull = get_flag(r);
	state->spi_idle_high = get_flag(r);
	state->spi_active_to_idle = get_flag(r);
	state->spi_sample_end = get_flag(r);
	state->uart_baud = buspirate_gpd_get_u32(r);
	state->uart_format = buspirate_gpd_get_u32(r);
	state->uart_push_pull = get_flag(r);
	state->uart_two_stop = get_flag(r);
	state->uart_inverted = get_flag(r);
	/* What indexes a table of names must be inside it. */
	if (state->mode >= BUSPIRATE_GPD_MODE_COUNT ||
	    state->i2c_speed >= BUSPIRATE_GPD_BP_I2C_SPEEDS ||
	    state->spi_speed >= BUSPIRATE_GPD_BP_SPI_SPEEDS ||
	    state->uart_format >= BUSPIRATE_GPD_BP_UART_FORMATS)
		r->failed = true;
}

static void decode_log(struct buspirate_gpd_log *log,
		       struct buspirate_gpd_reader *r)
{
	uint64_t next = buspirate_gpd_get_u64(r);
	uint32_t lines = buspirate_gpd_get_u32(r);

	for (uint32_t i = 0; i < lines && !r->failed; i++) {
		struct buspirate_gpd_log_entry entry;

		entry.seq = buspirate_gpd_get_u64(r);
		entry.time = buspirate_gpd_get_f64(r);
		entry.level = buspirate_gpd_get_u32(r);
		buspirate_gpd_get_str(r, entry.source, sizeof(entry.source));
		buspirate_gpd_get_str(r, entry.message, sizeof(entry.message));
		if (!r->failed)
			*append(log) = entry;
	}
	if (!r->failed)
		log->next = next;
}

bool buspirate_gpd_state_decode(struct buspirate_gpd_state *state,
				struct buspirate_gpd_log *log, const void *data,
				size_t size)
{
	struct buspirate_gpd_reader r, sub;
	uint32_t tag;

	buspirate_gpd_state_init(state);
	buspirate_gpd_reader_init(&r, data, size);
	while (buspirate_gpd_get_section(&r, &tag, &sub)) {
		if (tag == BUSPIRATE_GPD_SECTION_DEVICE) {
			decode_device(state, &sub);
		} else if (tag == BUSPIRATE_GPD_SECTION_MODE) {
			decode_mode(state, &sub);
		} else if (tag == BUSPIRATE_GPD_SECTION_PINS) {
			state->measured = get_flag(&sub);
			state->pins = buspirate_gpd_get_u32(&sub);
			state->volts = buspirate_gpd_get_f64(&sub);
		} else if (tag == BUSPIRATE_GPD_SECTION_LOG) {
			decode_log(log, &sub);
		}
		if (sub.failed)
			return false;
	}
	return !r.failed;
}

void buspirate_gpd_since_encode(struct buspirate_gpd_wire *w, uint64_t since)
{
	buspirate_gpd_put_u64(w, since);
}

uint64_t buspirate_gpd_since_decode(struct buspirate_gpd_reader *r)
{
	/* A request without the sequence asks for every line. */
	return r->left ? buspirate_gpd_get_u64(r) : 0;
}

const char *buspirate_gpd_switch_name(uint32_t target)
{
	static const char *const names[BUSPIRATE_GPD_SWITCH_COUNT] = {
	    "power supplies", "pull-ups", "AUX", "CS"};

	return target < BUSPIRATE_GPD_SWITCH_COUNT ? names[target] : "?";
}

void buspirate_gpd_command_encode(struct buspirate_gpd_wire *w,
				  const struct buspirate_gpd_command *command)
{
	buspirate_gpd_put_u32(w, command->op);
	buspirate_gpd_put_u32(w, command->mode);
	buspirate_gpd_put_u32(w, command->speed);
	put_flag(w, command->push_pull);
	put_flag(w, command->idle_high);
	put_flag(w, command->active_to_idle);
	put_flag(w, command->sample_end);
	buspirate_gpd_put_u32(w, command->format);
	put_flag(w, command->two_stop);
	put_flag(w, command->inverted);
	buspirate_gpd_put_u32(w, command->target);
	put_flag(w, command->on);
	buspirate_gpd_put_u32(w, command->address);
	buspirate_gpd_put_u32(w, command->read);
	buspirate_gpd_put_blob(w, command->data, command->size);
}

bool buspirate_gpd_command_decode(struct buspirate_gpd_command *command,
				  struct buspirate_gpd_reader *r)
{
	memset(command, 0, sizeof(*command));
	command->op = buspirate_gpd_get_u32(r);
	command->mode = buspirate_gpd_get_u32(r);
	command->speed = buspirate_gpd_get_u32(r);
	command->push_pull = get_flag(r);
	command->idle_high = get_flag(r);
	command->active_to_idle = get_flag(r);
	command->sample_end = get_flag(r);
	command->format = buspirate_gpd_get_u32(r);
	command->two_stop = get_flag(r);
	command->inverted = get_flag(r);
	command->target = buspirate_gpd_get_u32(r);
	command->on = get_flag(r);
	command->address = buspirate_gpd_get_u32(r);
	command->read = buspirate_gpd_get_u32(r);
	command->size =
	    buspirate_gpd_get_blob(r, command->data, sizeof(command->data));
	return !r->failed;
}

void buspirate_gpd_result_encode(struct buspirate_gpd_wire *w,
				 const struct buspirate_gpd_result *result)
{
	buspirate_gpd_put_u32(w, result->status);
	buspirate_gpd_put_str(w, result->message);
}

bool buspirate_gpd_result_decode(struct buspirate_gpd_result *result,
				 const void *data, size_t size)
{
	struct buspirate_gpd_reader r;

	buspirate_gpd_reader_init(&r, data, size);
	result->status = buspirate_gpd_get_u32(&r);
	buspirate_gpd_get_str(&r, result->message, sizeof(result->message));
	return !r.failed;
}
