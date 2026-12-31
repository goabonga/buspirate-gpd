/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

/*
 * Unit tests of the dialogs of the operations. `test_request --close KIND
 * LINES COLS` prints the cell "y x" of the close button of a dialog (spi,
 * i2c or uart settings, or transfer for the I2C transfer), for the
 * pseudo-terminal tests.
 */

#include "request.h"

#include "bp.h"
#include "fixture.h"

#include <ctui/frame.h>

enum { LINES_ = 30, COLS_ = 100, ESC = 27 };

static buspirate_gpd_request request;
static struct buspirate_gpd_state state;
static struct buspirate_gpd_command command;
static char error[160];

static bool configure(uint32_t mode)
{
	buspirate_gpd_state_init(&state);
	state.present = true;
	buspirate_gpd_state_enter(&state, mode);
	memset(&request, 0, sizeof(request));
	error[0] = '\0';
	return buspirate_gpd_request_configure(&request, &state, error,
					       sizeof(error));
}

static enum buspirate_gpd_request_event key(int k)
{
	return buspirate_gpd_request_key(&request, k, &command);
}

static void type(const char *text)
{
	for (; *text; text++)
		key((unsigned char)*text);
}

static void test_hiz_has_no_settings(void)
{
	CHECK(!configure(BUSPIRATE_GPD_MODE_HIZ));
	CHECK(strcmp(error, "HiZ has no settings") == 0);
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_NONE);
	/* A closed dialog takes no key and has no place. */
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_CLOSED);
	CHECK(!buspirate_gpd_request_box(&request, LINES_, COLS_,
					 &(ctui_rect){0}));
}

static void test_i2c(void)
{
	CHECK(configure(BUSPIRATE_GPD_MODE_I2C));
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_CONFIGURE);
	CHECK(strcmp(request.title, "I2C settings") == 0);
	CHECK(request.count == 1 && request.fields[0].choice == 3);
	/* Left steps to the slower speed, Enter applies. */
	CHECK(key(KEY_LEFT) == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_NONE);
	CHECK(command.op == BUSPIRATE_GPD_OP_CONFIGURE && command.speed == 2);
}

static void test_spi(void)
{
	CHECK(configure(BUSPIRATE_GPD_MODE_SPI));
	CHECK(request.count == 5);
	/* The dialog starts from the settings of the device. */
	CHECK(request.fields[0].choice == 1 && request.fields[1].choice == 0);
	CHECK(request.fields[2].choice == 1 && request.fields[3].choice == 0);
	CHECK(request.fields[4].choice == 0);
	/* Enter applies them unchanged. */
	CHECK(key(KEY_ENTER) == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.speed == 1 && !command.idle_high);
	CHECK(command.active_to_idle && !command.sample_end);
	CHECK(!command.push_pull);

	CHECK(configure(BUSPIRATE_GPD_MODE_SPI));
	key(KEY_RIGHT); /* 250 kHz */
	key(KEY_DOWN);
	key(KEY_RIGHT); /* clock idle high */
	key(KEY_DOWN);
	key(KEY_LEFT); /* idle to active */
	key(KEY_DOWN);
	key(KEY_RIGHT); /* sampled at the end */
	key(KEY_DOWN);
	/* Space opens the choices, in which Enter chooses and Esc leaves
	 * without closing the dialog. */
	CHECK(key(' ') == BUSPIRATE_GPD_REQUEST_OPEN && request.form.dropdown);
	CHECK(key(KEY_DOWN) == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(!request.form.dropdown && request.fields[4].choice == 1);
	CHECK(key(' ') == BUSPIRATE_GPD_REQUEST_OPEN && request.form.dropdown);
	CHECK(key(ESC) == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(!request.form.dropdown &&
	      request.kind == BUSPIRATE_GPD_REQUEST_CONFIGURE);
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.speed == 2 && command.idle_high);
	CHECK(!command.active_to_idle && command.sample_end);
	CHECK(command.push_pull);
}

static void test_uart(void)
{
	CHECK(configure(BUSPIRATE_GPD_MODE_UART));
	CHECK(request.count == 5);
	CHECK(strcmp(request.text[0], "300") == 0);
	key(KEY_BACKSPACE);
	key(KEY_BACKSPACE);
	key(KEY_BACKSPACE);
	type("115200");
	key(KEY_DOWN);
	key(KEY_RIGHT); /* 8E */
	key(KEY_DOWN);
	key(KEY_RIGHT); /* 2 stop bits */
	key(KEY_DOWN);
	key(KEY_RIGHT); /* idle low */
	key(KEY_DOWN);
	key(KEY_RIGHT); /* 3.3 V */
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.op == BUSPIRATE_GPD_OP_CONFIGURE);
	CHECK(command.speed == 115200 && command.format == 1);
	CHECK(command.two_stop && command.inverted && command.push_pull);

	/* A speed the device cannot take keeps the dialog open. */
	CHECK(configure(BUSPIRATE_GPD_MODE_UART));
	type("0");
	CHECK(strcmp(request.text[0], "3000") == 0);
	type("000");
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(strcmp(request.error, "Speed: a number from 300 to 1000000") ==
	      0);
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_CONFIGURE);
	/* Typing takes the message away. */
	key(KEY_BACKSPACE);
	CHECK(!request.error[0]);
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.speed == 300000);
	CHECK(configure(BUSPIRATE_GPD_MODE_UART));
	key(KEY_BACKSPACE);
	key(KEY_BACKSPACE);
	key(KEY_BACKSPACE);
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_OPEN && request.error[0]);
	type("9k6");
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_OPEN && request.error[0]);
}

/* Opens the transfer dialog of a mode, what was typed before kept. */
static bool transfer(uint32_t mode)
{
	buspirate_gpd_state_init(&state);
	state.present = true;
	buspirate_gpd_state_enter(&state, mode);
	error[0] = '\0';
	return buspirate_gpd_request_transfer(&request, &state, error,
					      sizeof(error));
}

static bool refused(const char *why)
{
	return key('\n') == BUSPIRATE_GPD_REQUEST_OPEN &&
	       request.kind == BUSPIRATE_GPD_REQUEST_TRANSFER &&
	       strcmp(request.error, why) == 0;
}

static void test_transfer_i2c(void)
{
	memset(&request, 0, sizeof(request));
	CHECK(!transfer(BUSPIRATE_GPD_MODE_HIZ));
	CHECK(strcmp(error, "HiZ has no bus to write to") == 0);
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_NONE);

	CHECK(transfer(BUSPIRATE_GPD_MODE_I2C));
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_TRANSFER);
	CHECK(strcmp(request.title, "I2C write and read") == 0);
	CHECK(request.count == 3);
	CHECK(refused("Address: a hexadecimal number from 0 to 7f"));
	type("80");
	CHECK(refused("Address: a hexadecimal number from 0 to 7f"));
	key(KEY_BACKSPACE);
	key(KEY_BACKSPACE);
	type("5g");
	CHECK(refused("Address: a hexadecimal number from 0 to 7f"));
	key(KEY_BACKSPACE);
	type("0");
	CHECK(refused("nothing to write or to read"));
	key(KEY_DOWN);
	type("0x00 \"hi\\n\", a1b2");
	key(KEY_DOWN);
	type("300");
	CHECK(refused("Read: a number from 0 to 256"));
	key(KEY_BACKSPACE);
	key(KEY_BACKSPACE);
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_NONE);
	CHECK(command.op == BUSPIRATE_GPD_OP_TRANSFER);
	CHECK(command.address == 0x50 && command.read == 3);
	CHECK(command.size == 6 &&
	      memcmp(command.data, "\0hi\n\xa1\xb2", 6) == 0);

	/* What was typed is there for the next transfer. */
	CHECK(transfer(BUSPIRATE_GPD_MODE_I2C));
	CHECK(strcmp(request.text[1], "50") == 0);
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.address == 0x50 && command.size == 6);
	/* A read alone, and bytes that are not bytes. */
	CHECK(transfer(BUSPIRATE_GPD_MODE_I2C));
	key(KEY_DOWN);
	type(" zz");
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(strncmp(request.error, "Write: ", 7) == 0);
	request.text[2][0] = '\0';
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.size == 0 && command.read == 3);
	CHECK(transfer(BUSPIRATE_GPD_MODE_I2C));
	CHECK(key(ESC) == BUSPIRATE_GPD_REQUEST_CLOSED);
}

static void test_transfer_spi_and_uart(void)
{
	memset(&request, 0, sizeof(request));
	CHECK(transfer(BUSPIRATE_GPD_MODE_SPI));
	CHECK(strcmp(request.title, "SPI write and read") == 0);
	CHECK(request.count == 2);
	CHECK(refused("nothing to write or to read"));
	type("9f");
	/* No count to read is none. */
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.op == BUSPIRATE_GPD_OP_TRANSFER);
	CHECK(command.size == 1 && command.data[0] == 0x9f && !command.read);
	CHECK(transfer(BUSPIRATE_GPD_MODE_SPI));
	key(KEY_DOWN);
	type("256");
	CHECK(refused("at most 256 bytes are written and read"));
	key(KEY_BACKSPACE);
	type("5");
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.size == 1 && command.read == 255);

	memset(&request, 0, sizeof(request));
	CHECK(transfer(BUSPIRATE_GPD_MODE_UART));
	CHECK(strcmp(request.title, "UART write") == 0);
	CHECK(request.count == 1);
	CHECK(refused("Write: nothing to write"));
	type("\"AT\\r\"");
	CHECK(key('\n') == BUSPIRATE_GPD_REQUEST_READY);
	CHECK(command.size == 3 && memcmp(command.data, "AT\r", 3) == 0);
	CHECK(!command.read);
}

static void test_esc_closes(void)
{
	CHECK(configure(BUSPIRATE_GPD_MODE_SPI));
	key(KEY_RIGHT);
	CHECK(key(ESC) == BUSPIRATE_GPD_REQUEST_CLOSED);
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_NONE);
	/* From a text field too. */
	CHECK(configure(BUSPIRATE_GPD_MODE_UART));
	type("1");
	CHECK(key(ESC) == BUSPIRATE_GPD_REQUEST_CLOSED);
}

/* The cell of the close button of the open dialog. */
static bool close_cell(int lines, int cols, int *y, int *x)
{
	ctui_rect box;

	if (!buspirate_gpd_request_box(&request, lines, cols, &box))
		return false;
	for (int cx = box.x; cx < box.x + box.width; cx++)
		if (ctui_frame_close_hit(box.y, box.x, box.width, box.y, cx)) {
			*y = box.y;
			*x = cx;
			return true;
		}
	return false;
}

static enum buspirate_gpd_request_event click(int y, int x, mmask_t how)
{
	return buspirate_gpd_request_mouse(&request, y, x, how, LINES_, COLS_,
					   &command);
}

static void test_mouse(void)
{
	ctui_rect box;
	int y = 0, x = 0;

	CHECK(configure(BUSPIRATE_GPD_MODE_SPI));
	CHECK(buspirate_gpd_request_box(&request, LINES_, COLS_, &box));
	CHECK(box.y > 0 && box.x > 0 && box.y + box.height < LINES_);
	CHECK(close_cell(LINES_, COLS_, &y, &x));
	/* Around the dialog, on its frame and on a release: nothing. */
	CHECK(click(0, 0, BUTTON1_PRESSED) == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(click(box.y + box.height - 1, box.x + 3, BUTTON1_PRESSED) ==
	      BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(click(y, x, BUTTON1_RELEASED) == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(click(y, x, BUTTON4_PRESSED) == BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_CONFIGURE);
	/* A press on a field gives it the focus. */
	CHECK(request.form.focus == 0);
	CHECK(click(box.y + 3, box.x + 6, BUTTON1_PRESSED) ==
	      BUSPIRATE_GPD_REQUEST_OPEN);
	CHECK(request.form.focus == 2);
	/* The close button closes without a request. */
	CHECK(click(y, x, BUTTON1_PRESSED) == BUSPIRATE_GPD_REQUEST_CLOSED);
	CHECK(request.kind == BUSPIRATE_GPD_REQUEST_NONE);
	CHECK(click(y, x, BUTTON1_PRESSED) == BUSPIRATE_GPD_REQUEST_CLOSED);

	/* A screen too small has no dialog, and no click reaches it. */
	CHECK(configure(BUSPIRATE_GPD_MODE_SPI));
	CHECK(!buspirate_gpd_request_box(&request, 4, 20, &box));
	CHECK(buspirate_gpd_request_mouse(&request, 1, 1, BUTTON1_PRESSED, 4,
					  20, &command) ==
	      BUSPIRATE_GPD_REQUEST_OPEN);
	/* Esc still closes it. */
	CHECK(key(ESC) == BUSPIRATE_GPD_REQUEST_CLOSED);
}

static int print_close(const char *kind, int lines, int cols)
{
	int y, x;
	uint32_t mode = strcmp(kind, "spi") == 0   ? BUSPIRATE_GPD_MODE_SPI
			: strcmp(kind, "i2c") == 0 ? BUSPIRATE_GPD_MODE_I2C
						   : BUSPIRATE_GPD_MODE_UART;

	if (strcmp(kind, "transfer") == 0) {
		memset(&request, 0, sizeof(request));
		if (!transfer(BUSPIRATE_GPD_MODE_I2C))
			return 1;
	} else if (!configure(mode)) {
		return 1;
	}
	if (!close_cell(lines, cols, &y, &x))
		return 1;
	printf("%d %d\n", y, x);
	return 0;
}

int main(int argc, char **argv)
{
	if (argc == 5 && strcmp(argv[1], "--close") == 0)
		return print_close(argv[2], (int)strtol(argv[3], NULL, 10),
				   (int)strtol(argv[4], NULL, 10));
	test_hiz_has_no_settings();
	test_i2c();
	test_spi();
	test_uart();
	test_transfer_i2c();
	test_transfer_spi_and_uart();
	test_esc_closes();
	test_mouse();
	if (failures)
		return 1;
	puts("request tests passed");
	return 0;
}
