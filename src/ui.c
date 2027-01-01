/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "buspirate-gpd.h"
#include "client.h"
#include "config.h"
#include "help.h"
#include "request.h"
#include "socket.h"
#include "view.h"

#include <ctui/dialog.h>
#include <ctui/frame.h>
#include <ctui/logview.h>
#include <ctui/statusbar.h>
#include <ctui/tabbar.h>
#include <ctui/text.h>
#include <ctui/theme.h>
#include <curses.h>
#include <locale.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

#define BRAND_UNICODE "\xef\x8b\x9b" /* a microchip (Nerd Fonts) */
#define BRAND_ASCII "[#]"

/* How long getch() waits before the loop looks at the clock again. */
#define TICK_MS 100
/* How often the daemon is asked for the state, in seconds. */
#define REFRESH_S 0.5
/* The lines of the log the interface keeps. */
#define LOG_LINES 2000
/* Where the page starts, and the columns of its labels. */
#define PAGE_X 2
#define LABEL_COLS 10
/* The rows a line of the page may take. */
#define LINE_ROWS 3
/* Below this the log is not drawn. */
#define LOG_MIN_COLS 20
#define WHEEL_ROWS 3

static volatile sig_atomic_t quit;

static void on_signal(int number)
{
	(void)number;
	quit = 1;
}

/* The brand on green and its divider into the bar. */
static void draw_brand(const char *icon)
{
	const ctui_palette *palette = ctui_theme_palette();
	char text[32];

	snprintf(text, sizeof(text), " %s ", icon);
	int x = ctui_put(0, 0, COLS, text,
			 ctui_attr_color(palette->dark, palette->green));
	ctui_put(0, x, COLS - x, ctui_theme_glyphs()->hard_right,
		 ctui_attr_color(palette->green,
				 ctui_tone_background(CTUI_TONE_BAR)));
}

/* What is on the screen. */
struct ui {
	const buspirate_gpd_config *config;
	const char *socket;
	/* What the daemon last said, or the errno value of the request. */
	struct buspirate_gpd_state state;
	struct buspirate_gpd_log log;
	int error;
	double asked; /* when, on the monotonic clock */
	/* The lines of the log, and the sequence number of the next one. */
	ctui_logview lines;
	uint64_t shown;
	ctui_rect log_box; /* where the lines were last drawn */
	/* What the last operation answered, and whether it failed. */
	char answer[256];
	bool failed;
	buspirate_gpd_help help;
	buspirate_gpd_request request;
};

static double now_seconds(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* The level a line of the daemon is shown with: the bytes exchanged are a
 * trace of the bus. */
static ctui_log_level level_of(uint32_t level)
{
	switch (level) {
	case BUSPIRATE_GPD_LOG_ERROR:
		return CTUI_LOG_ERROR;
	case BUSPIRATE_GPD_LOG_INFO:
		return CTUI_LOG_INFO;
	default:
		return CTUI_LOG_TRACE;
	}
}

/* Asks the daemon for the state and the new lines of its log. */
static void fetch(struct ui *ui)
{
	ui->asked = now_seconds();
	ui->error =
	    buspirate_gpd_client_state(ui->socket, &ui->state, &ui->log);
	if (ui->error)
		return;
	/* A daemon that was started again numbers its lines from zero. */
	if (ui->log.next < ui->shown)
		ui->shown = 0;
	for (size_t i = 0; i < ui->log.count; i++) {
		const struct buspirate_gpd_log_entry *entry =
		    buspirate_gpd_log_at(&ui->log, i);

		if (entry->seq >= ui->shown)
			ctui_logview_push(&ui->lines, entry->time,
					  level_of(entry->level), entry->source,
					  entry->message);
	}
	ui->shown = ui->log.next;
}

/* A dialog is about the mode it was opened in: it goes with it. */
static void drop_stale_request(struct ui *ui)
{
	if (ui->request.kind && (ui->error || !ui->state.present ||
				 ui->state.mode != ui->request.mode))
		ui->request.kind = BUSPIRATE_GPD_REQUEST_NONE;
}

/* Has the daemon run an operation, keeps what it answered and asks for the
 * state it left. */
static void run(struct ui *ui, const struct buspirate_gpd_command *command)
{
	struct buspirate_gpd_result result;
	int error = buspirate_gpd_client_run(ui->socket, command, &result);

	ui->failed = error || result.status != BUSPIRATE_GPD_STATUS_OK;
	snprintf(ui->answer, sizeof(ui->answer), "%s",
		 error ? buspirate_gpd_client_error(error) : result.message);
	fetch(ui);
}

static void enter_mode(struct ui *ui, uint32_t mode)
{
	run(ui, &(struct buspirate_gpd_command){.op = BUSPIRATE_GPD_OP_MODE,
						.mode = mode});
}

/* Switches a supply or a pin to the other state than the one shown. */
static void toggle(struct ui *ui, uint32_t target)
{
	const bool now[BUSPIRATE_GPD_SWITCH_COUNT] = {
	    [BUSPIRATE_GPD_SWITCH_POWER] = ui->state.power,
	    [BUSPIRATE_GPD_SWITCH_PULLUPS] = ui->state.pullups,
	    [BUSPIRATE_GPD_SWITCH_AUX] = ui->state.aux,
	    [BUSPIRATE_GPD_SWITCH_CS] = ui->state.cs,
	};

	run(ui, &(struct buspirate_gpd_command){.op = BUSPIRATE_GPD_OP_SWITCH,
						.target = target,
						.on = !now[target]});
}

/* The mode an action enters, or BUSPIRATE_GPD_MODE_COUNT. */
static uint32_t mode_of(buspirate_gpd_action action)
{
	switch (action) {
	case BUSPIRATE_GPD_ACT_MODE_HIZ:
		return BUSPIRATE_GPD_MODE_HIZ;
	case BUSPIRATE_GPD_ACT_MODE_SPI:
		return BUSPIRATE_GPD_MODE_SPI;
	case BUSPIRATE_GPD_ACT_MODE_I2C:
		return BUSPIRATE_GPD_MODE_I2C;
	case BUSPIRATE_GPD_ACT_MODE_UART:
		return BUSPIRATE_GPD_MODE_UART;
	default:
		return BUSPIRATE_GPD_MODE_COUNT;
	}
}

/* The supply or the pin an action switches, or BUSPIRATE_GPD_SWITCH_COUNT. */
static uint32_t switch_of(buspirate_gpd_action action)
{
	switch (action) {
	case BUSPIRATE_GPD_ACT_POWER:
		return BUSPIRATE_GPD_SWITCH_POWER;
	case BUSPIRATE_GPD_ACT_PULLUPS:
		return BUSPIRATE_GPD_SWITCH_PULLUPS;
	case BUSPIRATE_GPD_ACT_AUX:
		return BUSPIRATE_GPD_SWITCH_AUX;
	case BUSPIRATE_GPD_ACT_CS:
		return BUSPIRATE_GPD_SWITCH_CS;
	default:
		return BUSPIRATE_GPD_SWITCH_COUNT;
	}
}

/* The tabs: the modes, the one of the device being the current one. */
static void mode_tabs(const struct ui *ui, ctui_tab *tabs, ctui_tabbar *bar)
{
	bool unicode = ctui_theme_unicode();
	bool present = !ui->error && ui->state.present;

	for (uint32_t mode = 0; mode < BUSPIRATE_GPD_MODE_COUNT; mode++)
		tabs[mode] = (ctui_tab){.label = buspirate_gpd_mode_name(mode),
					.enabled = present};
	*bar = (ctui_tabbar){
	    /* The trailing space keeps the cell of the divider. */
	    .brand = unicode ? BRAND_UNICODE " " : BRAND_ASCII " ",
	    .tabs = tabs,
	    .count = BUSPIRATE_GPD_MODE_COUNT,
	    /* Without a device no mode is the current one. */
	    .current = present && ui->state.mode < BUSPIRATE_GPD_MODE_COUNT
			   ? ui->state.mode
			   : BUSPIRATE_GPD_MODE_COUNT,
	};
}

/* The state in a word, for the status bar. */
static ctui_segment summary(const struct ui *ui)
{
	if (ui->error)
		return (ctui_segment){"no daemon", CTUI_TONE_BAD, false};
	if (!ui->state.present)
		return (ctui_segment){"no device", CTUI_TONE_BUSY, false};
	return (ctui_segment){buspirate_gpd_mode_name(ui->state.mode),
			      CTUI_TONE_OK, false};
}

/* The lines of the page from row y; returns the row after them. */
static int draw_page(const struct ui *ui, int y)
{
	struct buspirate_gpd_view_line lines[BUSPIRATE_GPD_VIEW_LINES];
	size_t count =
	    buspirate_gpd_view(&ui->state, ui->error, ui->socket, lines);
	int width = COLS - PAGE_X - LABEL_COLS - 1;

	for (size_t i = 0; i < count && y < LINES - 1; i++) {
		int left = LINES - 1 - y;
		int rows = 0;

		ctui_put(y, PAGE_X, LABEL_COLS, lines[i].label,
			 ctui_attr(CTUI_PAIR_MUTED, false));
		/* A long text goes on under itself. */
		if (width > 0)
			rows = ctui_wrapped(
			    y, PAGE_X + LABEL_COLS, width,
			    left < LINE_ROWS ? left : LINE_ROWS, lines[i].text,
			    ctui_attr(lines[i].alert ? CTUI_PAIR_ERROR
						     : CTUI_PAIR_BODY,
				      false));
		y += rows > 0 ? rows : 1;
	}
	return y;
}

static void draw(struct ui *ui)
{
	bool unicode = ctui_theme_unicode();
	ctui_tab tabs[BUSPIRATE_GPD_MODE_COUNT];
	ctui_tabbar bar;
	const ctui_segment left[] = {
	    {"buspirate-gpd", CTUI_TONE_DARK, true},
	    summary(ui),
	    {ui->answer, ui->failed ? CTUI_TONE_BAD : CTUI_TONE_BAR, false}};
	const ctui_segment right[] = {
	    {BUSPIRATE_GPD_VERSION, CTUI_TONE_DARK, false}};
	int y;

	mode_tabs(ui, tabs, &bar);
	ctui_style_begin(&ui->config->style);
	erase();
	if (LINES > 0) {
		ctui_tabbar_draw(0, &bar);
		draw_brand(unicode ? BRAND_UNICODE : BRAND_ASCII);
	}
	y = draw_page(ui, 2) + 1;
	ui->log_box = (ctui_rect){y + 1, 1, LINES - y - 3, COLS - 2};
	if (ui->log_box.height > 0 && ui->log_box.width > LOG_MIN_COLS) {
		ctui_frame_draw(
		    y, 0, ui->log_box.height + 2, COLS, false, false,
		    ui->lines.follow ? "Log" : "Log (not followed)");
		ctui_logview_draw(&ui->lines, ui->log_box.y, ui->log_box.x,
				  ui->log_box.width, ui->log_box.height);
	} else {
		ui->log_box.height = 0;
	}
	if (LINES > 1)
		ctui_statusbar_draw(LINES - 1, left, ui->answer[0] ? 3 : 2,
				    right, 1);
	buspirate_gpd_request_draw(&ui->request, LINES, COLS);
	buspirate_gpd_help_draw(&ui->help);
	ctui_style_end();
	refresh();
}

/* A click on the tab of a mode enters it. */
static void click_tab(struct ui *ui, int x)
{
	ctui_tab tabs[BUSPIRATE_GPD_MODE_COUNT];
	ctui_tabbar bar;
	int tab;

	mode_tabs(ui, tabs, &bar);
	tab = ctui_tabbar_hit(&bar, COLS, ctui_theme_unicode(), x, NULL);
	if (tab >= 0 && tabs[tab].enabled && (size_t)tab != bar.current)
		enter_mode(ui, (uint32_t)tab);
}

/* Runs the request a dialog made. */
static void requested(struct ui *ui, enum buspirate_gpd_request_event event,
		      const struct buspirate_gpd_command *command)
{
	if (event == BUSPIRATE_GPD_REQUEST_READY)
		run(ui, command);
}

/* Opens the dialog of the settings of the mode, or says why not. */
static void configure(struct ui *ui)
{
	ui->failed = false;
	ui->answer[0] = '\0';
	if (ui->error || !ui->state.present) {
		/* The daemon says it best. */
		run(ui, &(struct buspirate_gpd_command){
			    .op = BUSPIRATE_GPD_OP_CONFIGURE});
		return;
	}
	ui->failed = !buspirate_gpd_request_configure(
	    &ui->request, &ui->state, ui->answer, sizeof(ui->answer));
}

/* Opens the dialog of the bytes to write and to read, or says why not. */
static void transfer(struct ui *ui)
{
	ui->failed = false;
	ui->answer[0] = '\0';
	if (ui->error || !ui->state.present) {
		run(ui, &(struct buspirate_gpd_command){
			    .op = BUSPIRATE_GPD_OP_TRANSFER});
		return;
	}
	ui->failed = !buspirate_gpd_request_transfer(
	    &ui->request, &ui->state, ui->answer, sizeof(ui->answer));
}

static void mouse(struct ui *ui)
{
	struct buspirate_gpd_command command;
	MEVENT event;

	/* One KEY_MOUSE can stand for several queued events. */
	while (getmouse(&event) == OK) {
		if (ui->help.open)
			buspirate_gpd_help_mouse(&ui->help, event.y, event.x,
						 event.bstate, LINES, COLS);
		else if (ui->request.kind)
			requested(ui,
				  buspirate_gpd_request_mouse(
				      &ui->request, event.y, event.x,
				      event.bstate, LINES, COLS, &command),
				  &command);
		else if (event.y == 0 && (event.bstate & BUTTON1_PRESSED))
			click_tab(ui, event.x);
		else if (event.bstate & BUTTON4_PRESSED)
			ctui_logview_wheel(&ui->lines, -WHEEL_ROWS);
		else if (event.bstate & BUTTON5_PRESSED)
			ctui_logview_wheel(&ui->lines, WHEEL_ROWS);
	}
}

/* The key of the log an action stands for, or 0. */
static int log_key(buspirate_gpd_action action)
{
	switch (action) {
	case BUSPIRATE_GPD_ACT_UP:
		return KEY_UP;
	case BUSPIRATE_GPD_ACT_DOWN:
		return KEY_DOWN;
	case BUSPIRATE_GPD_ACT_PAGE_UP:
		return KEY_PPAGE;
	case BUSPIRATE_GPD_ACT_PAGE_DOWN:
		return KEY_NPAGE;
	case BUSPIRATE_GPD_ACT_TOP:
		return KEY_HOME;
	case BUSPIRATE_GPD_ACT_BOTTOM:
		return KEY_END;
	case BUSPIRATE_GPD_ACT_FOLLOW:
		return 'f';
	default:
		return 0;
	}
}

/* Handles a key; false to quit. */
static bool key(struct ui *ui, int pressed)
{
	buspirate_gpd_action action =
	    buspirate_gpd_config_action(ui->config, pressed);

	if (ui->help.open) {
		buspirate_gpd_help_key(&ui->help, pressed, LINES, COLS);
	} else if (ui->request.kind) {
		/* The keys belong to the dialog while it is open. */
		struct buspirate_gpd_command command;

		requested(
		    ui,
		    buspirate_gpd_request_key(&ui->request, pressed, &command),
		    &command);
	} else if (action == BUSPIRATE_GPD_ACT_HELP)
		buspirate_gpd_help_open(&ui->help);
	else if (action == BUSPIRATE_GPD_ACT_QUIT)
		return false;
	else if (mode_of(action) != BUSPIRATE_GPD_MODE_COUNT)
		enter_mode(ui, mode_of(action));
	else if (switch_of(action) != BUSPIRATE_GPD_SWITCH_COUNT)
		toggle(ui, switch_of(action));
	else if (action == BUSPIRATE_GPD_ACT_PROBE)
		run(ui, &(struct buspirate_gpd_command){
			    .op = BUSPIRATE_GPD_OP_PROBE});
	else if (action == BUSPIRATE_GPD_ACT_CONFIGURE)
		configure(ui);
	else if (action == BUSPIRATE_GPD_ACT_SCAN)
		run(ui, &(struct buspirate_gpd_command){
			    .op = BUSPIRATE_GPD_OP_I2C_SCAN});
	else if (action == BUSPIRATE_GPD_ACT_MONITOR)
		run(ui, &(struct buspirate_gpd_command){
			    .op = BUSPIRATE_GPD_OP_MONITOR,
			    .on = !ui->state.monitor});
	else if (action == BUSPIRATE_GPD_ACT_TRANSFER)
		transfer(ui);
	else if (action == BUSPIRATE_GPD_ACT_CLEAR)
		/* Here only: the daemon keeps its log for the others. */
		ctui_logview_clear(&ui->lines);
	else if (log_key(action) && ui->log_box.height > 0)
		ctui_logview_key(&ui->lines, log_key(action), ui->log_box.width,
				 ui->log_box.height);
	return true;
}

static int loop(struct ui *ui)
{
	timeout(TICK_MS);
	fetch(ui);
	while (!quit) {
		if (now_seconds() - ui->asked >= REFRESH_S)
			fetch(ui);
		drop_stale_request(ui);
		draw(ui);
		int pressed = getch();
		if (pressed == KEY_RESIZE)
			clearok(stdscr, true);
		else if (pressed == KEY_MOUSE)
			mouse(ui);
		else if (pressed != ERR && !key(ui, pressed))
			break;
	}
	return 0;
}

int buspirate_gpd_run(void)
{
	static buspirate_gpd_config config;
	static struct ui ui;
	char error[512];

	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
		fputs("buspirate: an interactive terminal is required\n",
		      stderr);
		return 1;
	}
	if (!buspirate_gpd_config_load(&config, error, sizeof(error))) {
		fprintf(stderr, "buspirate: %s\n", error);
		return 1;
	}
	setlocale(LC_ALL, "");
	SCREEN *screen = newterm(NULL, stdout, stdin);
	if (!screen) {
		fputs("buspirate: cannot initialise the terminal\n", stderr);
		return 1;
	}
	bool ready =
	    raw() != ERR && noecho() != ERR && keypad(stdscr, true) != ERR;
	int status = 1;
	if (ready) {
		curs_set(0);
		set_escdelay(25);
		mouseinterval(0);
		mousemask(ALL_MOUSE_EVENTS, NULL);
		buspirate_gpd_config_apply(&config);
		buspirate_gpd_help_bind(&config);
		ui.config = &config;
		ui.socket = buspirate_gpd_socket_default();
		buspirate_gpd_log_init(&ui.log);
		buspirate_gpd_state_init(&ui.state);
		if (ctui_logview_init(&ui.lines, LOG_LINES)) {
			ui.lines.gutter = CTUI_LOG_GUTTER_TIME;
			ui.lines.wrap = true;
			ui.lines.style = &config.style;
			signal(SIGHUP, on_signal);
			signal(SIGTERM, on_signal);
			status = loop(&ui);
			ctui_logview_free(&ui.lines);
		}
		buspirate_gpd_help_bind(NULL);
	}
	endwin();
	delscreen(screen);
	if (!ready)
		fputs("buspirate: cannot configure the terminal\n", stderr);
	return status;
}
