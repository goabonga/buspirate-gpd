/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "request.h"

#include "bp.h"
#include "bytes.h"

#include <ctui/frame.h>
#include <ctui/text.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

enum { ESC = 27 };
/* The columns of the dialog, and the rows its form is given at least: a
 * list of choices opens under or over its field. */
enum { WIDTH = 64, FORM_ROWS = 6 };

/* The text fields. */
enum { TEXT_SPEED, TEXT_ADDRESS, TEXT_WRITE, TEXT_READ };

static const char *const outputs[] = {"open drain", "3.3 V"};
static const char *const levels[] = {"low", "high"};
static const char *const edges[] = {"idle to active", "active to idle"};
static const char *const samples[] = {"middle", "end"};
static const char *const stops[] = {"1", "2"};
static const char *const idles[] = {"high", "low"};

static void begin(buspirate_gpd_request *r,
		  enum buspirate_gpd_request_kind kind, uint32_t mode,
		  const char *title)
{
	r->kind = kind;
	r->mode = mode;
	r->title = title;
	r->count = 0;
	r->error[0] = '\0';
}

static void add(buspirate_gpd_request *r, ctui_field field)
{
	r->fields[r->count++] = field;
}

static ctui_field choice(const char *label, const char *const *options,
			 size_t count, size_t chosen)
{
	return ctui_field_select(label, options, count,
				 chosen < count ? chosen : 0);
}

static void ready(buspirate_gpd_request *r)
{
	ctui_form_init(&r->form, r->fields, r->count);
	r->form.dialog = true;
}

bool buspirate_gpd_request_configure(buspirate_gpd_request *r,
				     const struct buspirate_gpd_state *s,
				     char *error, size_t cap)
{
	switch (s->mode) {
	case BUSPIRATE_GPD_MODE_I2C:
		begin(r, BUSPIRATE_GPD_REQUEST_CONFIGURE, s->mode,
		      "I2C settings");
		add(r, choice("Speed", buspirate_gpd_bp_i2c_speeds,
			      BUSPIRATE_GPD_BP_I2C_SPEEDS, s->i2c_speed));
		break;
	case BUSPIRATE_GPD_MODE_SPI:
		begin(r, BUSPIRATE_GPD_REQUEST_CONFIGURE, s->mode,
		      "SPI settings");
		add(r, choice("Speed", buspirate_gpd_bp_spi_speeds,
			      BUSPIRATE_GPD_BP_SPI_SPEEDS, s->spi_speed));
		add(r, choice("Clock idle", levels, COUNT(levels),
			      s->spi_idle_high));
		add(r, choice("Data out on", edges, COUNT(edges),
			      s->spi_active_to_idle));
		add(r, choice("Sampled at", samples, COUNT(samples),
			      s->spi_sample_end));
		add(r, choice("Outputs", outputs, COUNT(outputs),
			      s->spi_push_pull));
		break;
	case BUSPIRATE_GPD_MODE_UART:
		begin(r, BUSPIRATE_GPD_REQUEST_CONFIGURE, s->mode,
		      "UART settings");
		snprintf(r->text[TEXT_SPEED], sizeof(r->text[TEXT_SPEED]), "%u",
			 s->uart_baud);
		add(r, ctui_field_text("Speed", r->text[TEXT_SPEED], 8));
		r->fields[0].placeholder = "bit/s";
		add(r, choice("Format", buspirate_gpd_bp_uart_formats,
			      BUSPIRATE_GPD_BP_UART_FORMATS, s->uart_format));
		add(r,
		    choice("Stop bits", stops, COUNT(stops), s->uart_two_stop));
		add(r,
		    choice("Line idle", idles, COUNT(idles), s->uart_inverted));
		add(r, choice("Outputs", outputs, COUNT(outputs),
			      s->uart_push_pull));
		break;
	default:
		snprintf(error, cap, "HiZ has no settings");
		return false;
	}
	ready(r);
	return true;
}

bool buspirate_gpd_request_transfer(buspirate_gpd_request *r,
				    const struct buspirate_gpd_state *s,
				    char *error, size_t cap)
{
	ctui_field field;

	if (s->mode != BUSPIRATE_GPD_MODE_I2C &&
	    s->mode != BUSPIRATE_GPD_MODE_SPI &&
	    s->mode != BUSPIRATE_GPD_MODE_UART) {
		snprintf(error, cap, "HiZ has no bus to write to");
		return false;
	}
	begin(r, BUSPIRATE_GPD_REQUEST_TRANSFER, s->mode,
	      s->mode == BUSPIRATE_GPD_MODE_I2C	  ? "I2C write and read"
	      : s->mode == BUSPIRATE_GPD_MODE_SPI ? "SPI write and read"
						  : "UART write");
	if (s->mode == BUSPIRATE_GPD_MODE_I2C) {
		field = ctui_field_text("Address", r->text[TEXT_ADDRESS], 5);
		field.placeholder = "hexadecimal, seven bits";
		add(r, field);
	}
	field = ctui_field_text("Write", r->text[TEXT_WRITE],
				sizeof(r->text[TEXT_WRITE]));
	field.placeholder = "a0 1f \"text\\r\\n\"";
	add(r, field);
	if (s->mode != BUSPIRATE_GPD_MODE_UART) {
		field = ctui_field_text("Read", r->text[TEXT_READ], 4);
		field.placeholder = "number of bytes";
		add(r, field);
	}
	ready(r);
	return true;
}

/* A whole number of at most max; false with the message in the dialog. */
static bool number(buspirate_gpd_request *r, const char *text, const char *what,
		   unsigned long min, unsigned long max, uint32_t *out)
{
	char *end;
	unsigned long value;

	errno = 0;
	value = strtoul(text, &end, 10);
	if (!text[0] || *end || errno || text[0] == '-' || value < min ||
	    value > max) {
		snprintf(r->error, sizeof(r->error),
			 "%s: a number from %lu to "
			 "%lu",
			 what, min, max);
		return false;
	}
	*out = (uint32_t)value;
	return true;
}

static bool configure(buspirate_gpd_request *r, struct buspirate_gpd_command *c)
{
	const ctui_field *f = r->fields;

	c->op = BUSPIRATE_GPD_OP_CONFIGURE;
	switch (r->mode) {
	case BUSPIRATE_GPD_MODE_I2C:
		c->speed = (uint32_t)f[0].choice;
		return true;
	case BUSPIRATE_GPD_MODE_SPI:
		c->speed = (uint32_t)f[0].choice;
		c->idle_high = f[1].choice == 1;
		c->active_to_idle = f[2].choice == 1;
		c->sample_end = f[3].choice == 1;
		c->push_pull = f[4].choice == 1;
		return true;
	default:
		c->format = (uint32_t)f[1].choice;
		c->two_stop = f[2].choice == 1;
		c->inverted = f[3].choice == 1;
		c->push_pull = f[4].choice == 1;
		return number(r, r->text[TEXT_SPEED], "Speed",
			      BUSPIRATE_GPD_BP_UART_BAUD_MIN,
			      BUSPIRATE_GPD_BP_UART_BAUD_MAX, &c->speed);
	}
}

/* The seven bits of an I2C address, typed in hexadecimal. */
static bool address(buspirate_gpd_request *r, uint32_t *out)
{
	const char *text = r->text[TEXT_ADDRESS];
	char *end;
	unsigned long value;

	errno = 0;
	value = strtoul(text, &end, 16);
	if (!text[0] || *end || errno || text[0] == '-' || value > 0x7f) {
		snprintf(r->error, sizeof(r->error),
			 "Address: a hexadecimal number from 0 to 7f");
		return false;
	}
	*out = (uint32_t)value;
	return true;
}

static bool refuse(buspirate_gpd_request *r, const char *why)
{
	snprintf(r->error, sizeof(r->error), "%s", why);
	return false;
}

static bool transfer(buspirate_gpd_request *r, struct buspirate_gpd_command *c)
{
	char why[120];

	c->op = BUSPIRATE_GPD_OP_TRANSFER;
	if (r->mode == BUSPIRATE_GPD_MODE_I2C && !address(r, &c->address))
		return false;
	if (!buspirate_gpd_bytes_parse(r->text[TEXT_WRITE], c->data,
				       sizeof(c->data), &c->size, why,
				       sizeof(why))) {
		snprintf(r->error, sizeof(r->error), "Write: %s", why);
		return false;
	}
	if (r->mode == BUSPIRATE_GPD_MODE_UART)
		return c->size ? true : refuse(r, "Write: nothing to write");
	if (r->text[TEXT_READ][0] && !number(r, r->text[TEXT_READ], "Read", 0,
					     BUSPIRATE_GPD_BYTES_MAX, &c->read))
		return false;
	if (!c->size && !c->read)
		return refuse(r, "nothing to write or to read");
	if (r->mode == BUSPIRATE_GPD_MODE_SPI &&
	    c->size + c->read > BUSPIRATE_GPD_BYTES_MAX)
		return refuse(r, "at most 256 bytes are written and read");
	return true;
}

/* Makes the request of what was filled in, or says what is wrong. */
static enum buspirate_gpd_request_event
submit(buspirate_gpd_request *r, struct buspirate_gpd_command *out)
{
	memset(out, 0, sizeof(*out));
	r->error[0] = '\0';
	if (r->kind == BUSPIRATE_GPD_REQUEST_TRANSFER ? !transfer(r, out)
						      : !configure(r, out))
		return BUSPIRATE_GPD_REQUEST_OPEN;
	r->kind = BUSPIRATE_GPD_REQUEST_NONE;
	return BUSPIRATE_GPD_REQUEST_READY;
}

static enum buspirate_gpd_request_event after(buspirate_gpd_request *r,
					      ctui_form_event event,
					      struct buspirate_gpd_command *out)
{
	if (event == CTUI_FORM_SUBMITTED)
		return submit(r, out);
	if (event == CTUI_FORM_CANCELLED) {
		r->kind = BUSPIRATE_GPD_REQUEST_NONE;
		return BUSPIRATE_GPD_REQUEST_CLOSED;
	}
	if (event == CTUI_FORM_CHANGED)
		r->error[0] = '\0';
	return BUSPIRATE_GPD_REQUEST_OPEN;
}

enum buspirate_gpd_request_event
buspirate_gpd_request_key(buspirate_gpd_request *r, int key,
			  struct buspirate_gpd_command *out)
{
	if (r->kind == BUSPIRATE_GPD_REQUEST_NONE)
		return BUSPIRATE_GPD_REQUEST_CLOSED;
	/* Esc closes the list of choices that is open, else the dialog. */
	if (key == ESC && !r->form.dropdown) {
		r->kind = BUSPIRATE_GPD_REQUEST_NONE;
		return BUSPIRATE_GPD_REQUEST_CLOSED;
	}
	/* Enter makes the request from any field; Space opens a list of
	 * choices, in which Enter chooses. */
	if ((key == '\n' || key == '\r' || key == KEY_ENTER) &&
	    !r->form.dropdown)
		return submit(r, out);
	return after(r, ctui_form_key(&r->form, key), out);
}

bool buspirate_gpd_request_box(const buspirate_gpd_request *r, int lines,
			       int cols, ctui_rect *box)
{
	int rows = ctui_form_rows(&r->form);

	if (r->kind == BUSPIRATE_GPD_REQUEST_NONE)
		return false;
	/* The frame, the form, an empty row and the row of the message. */
	return ctui_dialog_box(lines, cols, WIDTH,
			       (rows < FORM_ROWS ? FORM_ROWS : rows) + 4,
			       box) &&
	       box->height >= 5 && box->width >= 24;
}

/* Where the form goes in the box. */
static ctui_rect form_area(const ctui_rect *box)
{
	return (ctui_rect){box->y + 1, box->x + 2, box->height - 4,
			   box->width - 4};
}

enum buspirate_gpd_request_event
buspirate_gpd_request_mouse(buspirate_gpd_request *r, int y, int x,
			    mmask_t bstate, int lines, int cols,
			    struct buspirate_gpd_command *out)
{
	ctui_rect box, area;

	if (r->kind == BUSPIRATE_GPD_REQUEST_NONE)
		return BUSPIRATE_GPD_REQUEST_CLOSED;
	if (!(bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) ||
	    !buspirate_gpd_request_box(r, lines, cols, &box))
		return BUSPIRATE_GPD_REQUEST_OPEN;
	if (ctui_frame_close_hit(box.y, box.x, box.width, y, x)) {
		r->kind = BUSPIRATE_GPD_REQUEST_NONE;
		return BUSPIRATE_GPD_REQUEST_CLOSED;
	}
	area = form_area(&box);
	if (y < area.y || y >= area.y + area.height || x < area.x ||
	    x >= area.x + area.width)
		return BUSPIRATE_GPD_REQUEST_OPEN;
	return after(r,
		     ctui_form_click(&r->form, area.width, area.height,
				     y - area.y, x - area.x),
		     out);
}

void buspirate_gpd_request_draw(const buspirate_gpd_request *r, int lines,
				int cols)
{
	ctui_rect box, area;

	if (!buspirate_gpd_request_box(r, lines, cols, &box))
		return;
	area = form_area(&box);
	ctui_frame_draw(box.y, box.x, box.height, box.width, true, true,
			r->title);
	ctui_frame_close_draw(box.y, box.x, box.width, true);
	ctui_form_draw(&r->form, area.y, area.x, area.width, area.height);
	if (r->error[0])
		ctui_put(box.y + box.height - 2, area.x, area.width, r->error,
			 ctui_attr(CTUI_PAIR_NOTICE_ERROR, false));
	else
		ctui_put(box.y + box.height - 2, area.x, area.width,
			 r->kind == BUSPIRATE_GPD_REQUEST_TRANSFER
			     ? "Enter: run   Esc: cancel"
			     : "Enter: apply   Space: choices   Esc: cancel",
			 ctui_attr(CTUI_PAIR_DIALOG_BORDER, false));
}
