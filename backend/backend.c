/* backend.c — the terminal backend, doomgeneric's porting layer.
 *
 * The DG_* contract below is the project's central seam (spec, Testing
 * Decisions): the engine calls these, and only these, to interact with
 * the outside world. The video half (topic 02) and the input half
 * (topic 03) both wire in here:
 *
 *   DG_DrawFrame  renders the engine's framebuffer through the pure
 *                 renderer (video.c) and writes the escape-sequence
 *                 bytes to stdout, re-fitting to the terminal's
 *                 current size every frame.
 *   DG_GetKey     drains the terminal's raw key bytes through the pure
 *                 parser (input.c) and hands the engine one event per
 *                 call; it runs on the engine's tic clock.
 *   DG_Init       opens the video half and enters the terminal's game
 *                 mode (term.c): raw keyboard, hidden cursor,
 *                 alternate screen, kitty keyboard protocol.
 *
 * Timers are real (DG_SleepMs/DG_GetTicksMs); the main loop that
 * paces frames around them lives in main.c via loop.c (topic 03).
 * The audio hooks are the engine's sound modules (dgsound.c, topic
 * 05), which run against the audio device (audio.c) on its own
 * callback thread — the DG contract itself stays terminal-only.
 *
 * Note on the two output paths: frame/teardown bytes go through raw
 * write(2) (stdout is in raw mode); the controls screen and window
 * title go through buffered printf with an explicit flush. The
 * engine's own stdio output (startup text, I_Error) interleaves with
 * raw frame bytes, which is expected inside the alternate screen —
 * keep printf callers flushing so nothing lags a frame behind.
 */

#include "backend.h"

#include <sys/ioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "doomgeneric.h"
#include "i_system.h" /* I_AtExit: detect the engine's quit */

#include "input.h"
#include "term.h"

/* The terminal's current size, probed from stdout's pty (TIOCGWINSZ).
 * When there is no pty, COLUMNS/LINES are the documented fallback, then
 * an 80x24 default. The cell aspect comes from the pty's pixel size
 * when given (per-cell, video_cell_aspect_pct), else the 200% of a
 * typical text cell.
 */
static void set_env_grid_dim(struct video_grid *grid, const char *name,
	int *field)
{
	const char *s = getenv(name);
	char *end;
	long v;

	if (!s || !*s)
		return;
	v = strtol(s, &end, 10);
	if (v > 0 && v <= 10000 && *end == '\0')
		*field = (int)v;
}

static struct video_grid terminal_grid(void)
{
	struct video_grid grid = { 80, 24, 200 };
	struct winsize ws;

	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 &&
		ws.ws_col > 0 && ws.ws_row > 0) {
		grid.cols = ws.ws_col;
		grid.rows = ws.ws_row;
		grid.cell_aspect_pct =
			video_cell_aspect_pct(ws.ws_xpixel, ws.ws_ypixel,
				ws.ws_col, ws.ws_row);
		return grid;
	}

	/* No pty: COLUMNS/LINES are the documented fallback. */
	set_env_grid_dim(&grid, "COLUMNS", &grid.cols);
	set_env_grid_dim(&grid, "LINES", &grid.rows);
	return grid;
}

static const char *locale_from_env(void)
{
	const char *s = getenv("LC_ALL");

	if (s && *s)
		return s;
	s = getenv("LC_CTYPE");
	if (s && *s)
		return s;
	return getenv("LANG");
}

int backend_video_open(struct video_output *vo)
{
	vo->grid = terminal_grid();
	vo->mode = video_detect_mode(getenv("TERM"), getenv("COLORTERM"),
		locale_from_env());
	vo->cap = video_render_capacity(&vo->grid);
	vo->buf = malloc(vo->cap);
	return vo->buf ? 0 : -1;
}

int backend_video_refresh(struct video_output *vo)
{
	struct video_grid now = terminal_grid();
	size_t cap;

	if (now.cols == vo->grid.cols && now.rows == vo->grid.rows &&
		now.cell_aspect_pct == vo->grid.cell_aspect_pct)
		return 0;

	vo->grid = now;
	vo->mode = video_detect_mode(getenv("TERM"), getenv("COLORTERM"),
		locale_from_env());
	cap = video_render_capacity(&now);
	if (cap > vo->cap) {
		char *grown = realloc(vo->buf, cap);

		if (!grown)
			return -1;
		vo->buf = grown;
		vo->cap = cap;
	}
	return 0;
}

void backend_video_close(struct video_output *vo)
{
	free(vo->buf);
	vo->buf = NULL;
	vo->cap = 0;
}

/* The engine's screen, as this backend sees it: opened at DG_Init and
 * refreshed for the terminal's current size every frame.
 */
static struct video_output screen;

/* The engine's keyboard: raw bytes in, events out. */
static struct input_parser keys;
static int keys_open;

/* Set from the engine's own exit list: menu quit runs I_Quit, which
 * calls every I_AtExit function and returns — the process only ends
 * when we see the flag and stop the loop.
 */
static int engine_quit;

static void backend_engine_quit(void)
{
	engine_quit = 1;
}

void DG_Init(void)
{
	if (backend_video_open(&screen) != 0) {
		fprintf(stderr, "doomt: could not allocate the frame buffer\n");
		exit(1);
	}
	if (term_enter() != 0) {
		fprintf(stderr, "doomt: could not switch the terminal into raw mode\n");
		exit(1);
	}
	input_init(&keys);
	keys_open = 1;
	I_AtExit(backend_engine_quit, true);
}

int backend_should_quit(void)
{
	return engine_quit || term_exit_requested() ||
		(keys_open && input_exit_requested(&keys));
}

void DG_DrawFrame(void)
{
	static int cleared;

	size_t n;

	if (!screen.buf || !DG_ScreenBuffer)
		return;
	/* The engine's startup messages print inside our alternate
	 * screen; clear once before the first frame lands.
	 */
	if (!cleared) {
		cleared = 1;
		(void)write(STDOUT_FILENO, "\033[2J\033[H", 7);
	}
	backend_video_refresh(&screen);
	n = video_render(screen.mode, &screen.grid, DG_ScreenBuffer,
		DOOMGENERIC_RESX, DOOMGENERIC_RESY, screen.buf, screen.cap);
	if (n > 0)
		(void)write(STDOUT_FILENO, screen.buf, n);
}

int DG_GetKey(int *pressed, unsigned char *key)
{
	unsigned char buf[256];
	struct input_key_event ev;
	ssize_t n;

	if (!keys_open)
		return 0;

	/* Drain the tty buffer fully before deciding anything timed, so
	 * an escape sequence split across reads is parsed whole.
	 */
	for (int rounds = 0; rounds < 8; rounds++) {
		n = term_read_input(buf, sizeof(buf));
		if (n <= 0)
			break;
		input_feed(&keys, buf, (size_t)n, DG_GetTicksMs());
	}

	/* Deliver one event; the engine loops back for the rest (this
	 * runs per tic, and I_GetEvent drains until DG_GetKey says no).
	 */
	if (!input_poll(&keys, DG_GetTicksMs(), &ev))
		return 0;
	if (input_exit_requested(&keys)) {
		term_request_exit();
		return 0;
	}
	*pressed = ev.pressed;
	*key = ev.key;
	return 1;
}

void DG_SleepMs(uint32_t ms)
{
	struct timespec ts;
	ts.tv_sec = ms / 1000;
	ts.tv_nsec = (long)(ms % 1000) * 1000000L;
	nanosleep(&ts, NULL);
}

uint32_t DG_GetTicksMs(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void DG_SetWindowTitle(const char *title)
{
	/* OSC 0 sets the terminal's window title; the description is
	 * the engine's ("DOOM Shareware!" and friends).
	 */
	if (title && *title)
		printf("\033]0;doomt: %s\007", title);
	fflush(stdout);
}
