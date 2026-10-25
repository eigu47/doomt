/* backend.c — the terminal backend, doomgeneric's porting layer.
 *
 * The DG_* contract below is the project's central seam (spec, Testing
 * Decisions): the engine calls these, and only these, to interact with
 * the outside world. The video half (topic 02) and the input half
 * (topic 03) both wire in here:
 *
 *   DG_DrawFrame  hands the engine's framebuffer to the video output
 *                 (the closed handle below), which renders it through
 *                 the pure renderer (video.c), re-fits to the
 *                 terminal's current size, and writes the
 *                 escape-sequence bytes to stdout.
 *   DG_Init       enters the terminal's game mode (term.c), makes the
 *                 one Mode decision (video.c, after raw mode is on),
 *                 then opens the video output.
 *   DG_GetKey     drains the terminal's raw key bytes through the pure
 *                 parser (input.c) and hands the engine one event per
 *                 call; it runs on the engine's tic clock.
 *
 * Exit requests (deepening spec, Ticket 1) all land in quit.c: the
 * signal handler (term.c), the Ctrl-C stream path below, and the
 * engine's at-exit hook.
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
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "doomgeneric.h"
#include "i_system.h" /* I_AtExit: detect the engine's quit */

#include "input.h"
#include "quit.h"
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

/* The Mode decision, this backend's way (GLOSSARY: "Mode decision"):
 * the env strings and the override strings, gathered here and handed
 * to video_decide once. The terminal itself is never asked anything;
 * the terminal's size is picked up separately, by the video output,
 * at open and resize.
 */
enum video_mode backend_decide_mode(void)
{
	const struct video_env env = {
		.term = getenv("TERM"),
		.colorterm = getenv("COLORTERM"),
		.locale = locale_from_env(),
		.force_truecolor = getenv("DOOMT_TRUECOLOR"),
		.force_ascii = getenv("DOOMT_ASCII"),
	};

	return video_decide(&env);
}

/* The video output's secret (deepening spec, Ticket 2): everything a
 * frame needs — the terminal's current grid, the Mode decided at
 * startup, a buffer large enough for a full frame at that grid, and
 * the one-shot clear-screen state. No caller sees any of it.
 */
struct video_output {
	struct video_grid grid;
	enum video_mode mode;
	char *buf;
	size_t cap;
	int wipe_pending;
};

video_output *backend_video_open(enum video_mode mode, int wipe_first)
{
	video_output *vo = malloc(sizeof(*vo));

	if (!vo)
		return NULL;
	vo->grid = terminal_grid();
	vo->mode = mode;
	vo->cap = video_render_capacity(&vo->grid);
	vo->buf = malloc(vo->cap);
	if (!vo->buf) {
		free(vo);
		return NULL;
	}
	/* The game screen clears the engine's startup messages once,
	 * before its first frame lands; a preview caller keeps what
	 * was already on the screen.
	 */
	vo->wipe_pending = wipe_first;
	return vo;
}

int backend_video_frame(video_output *vo, const pixel_t *src, int src_w,
	int src_h)
{
	struct video_grid now;
	size_t cap, n;

	if (!vo || !src)
		return 0;
	/* The engine's startup messages print inside our alternate
	 * screen; clear once before the first frame lands. Raw write,
	 * like every frame byte below — stdout is in raw mode.
	 */
	if (vo->wipe_pending) {
		vo->wipe_pending = 0;
		(void)write(STDOUT_FILENO, "\033[2J\033[H", 7);
	}
	/* Re-fit to the terminal's current size: a resize mid-game
	 * lands on the next frame. The Mode was decided once (GLOSSARY:
	 * "Mode decision") and cannot change here; only the grid is
	 * re-fit and the buffer grown.
	 */
	now = terminal_grid();
	if (now.cols != vo->grid.cols || now.rows != vo->grid.rows ||
		now.cell_aspect_pct != vo->grid.cell_aspect_pct) {
		vo->grid = now;
		cap = video_render_capacity(&now);
		if (cap > vo->cap) {
			char *grown = realloc(vo->buf, cap);

			if (!grown)
				return -1;
			vo->buf = grown;
			vo->cap = cap;
		}
	}
	n = video_render(vo->mode, &vo->grid, src, src_w, src_h,
		vo->buf, vo->cap);
	if (n > 0)
		(void)write(STDOUT_FILENO, vo->buf, n);
	return n > 0 ? 0 : -1;
}

void backend_video_close(video_output *vo)
{
	if (!vo)
		return;
	free(vo->buf);
	free(vo);
}

/* The engine's screen, as this backend sees it: opened at DG_Init and
 * fed a frame every tic.
 */
static video_output *screen;

/* The engine's keyboard: raw bytes in, events out. NULL until
 * DG_Init opens it (the handle doubles as the opened flag — deepening
 * spec, Ticket 3).
 */
static input_parser *keys;

/* Set from the engine's own exit list: menu quit runs I_Quit, which
 * calls every I_AtExit function and returns — the process only ends
 * when the loop sees the one quit flag and stops.
 */
static void backend_engine_quit(void)
{
	quit_request(QUIT_ENGINE);
}

void DG_Init(void)
{
	enum video_mode mode;

	if (term_enter() != 0) {
		fprintf(stderr, "doomt: could not switch the terminal into raw mode\n");
		exit(1);
	}
	/* Raw mode is on; the decision itself only reads the
	 * environment (GLOSSARY: "Mode decision"): one getenv ladder,
	 * once, then the video output opens with it — wiping the
	 * startup messages before its first frame.
	 */
	mode = backend_decide_mode();
	screen = backend_video_open(mode, 1);
	if (!screen) {
		fprintf(stderr, "doomt: could not allocate the frame buffer\n");
		exit(1);
	}
	keys = input_new();
	if (!keys) {
		fprintf(stderr, "doomt: could not allocate the key parser\n");
		exit(1);
	}
	I_AtExit(backend_engine_quit, true);
}

void DG_DrawFrame(void)
{
	/* One call renders, re-fits, and writes (deepening spec,
	 * Ticket 2); the return is ignored — a lost frame is drawn
	 * again next tic, as before.
	 */
	(void)backend_video_frame(screen, DG_ScreenBuffer,
		DOOMGENERIC_RESX, DOOMGENERIC_RESY);
}

int DG_GetKey(int *pressed, unsigned char *key)
{
	unsigned char buf[256];
	struct input_key_event ev;
	ssize_t n;

	if (!keys)
		return 0;

	/* Drain the tty buffer fully before deciding anything timed, so
	 * an escape sequence split across reads is parsed whole.
	 */
	for (int rounds = 0; rounds < 8; rounds++) {
		n = term_read_input(buf, sizeof(buf));
		if (n <= 0)
			break;
		input_feed(keys, buf, (size_t)n, DG_GetTicksMs());
	}

	/* Deliver one event; the engine loops back for the rest (this
	 * runs per tic, and I_GetEvent drains until DG_GetKey says no).
	 *
	 * The Ctrl-C check comes first (deepening spec, Ticket 1): a
	 * lone Ctrl-C sets the parser's exit flag with no event
	 * queued, so waiting for a successful poll would miss it.
	 * Checking here — every engine tic, like the old loop-side
	 * poll — catches it on the same pass, and once it is set the
	 * events are swallowed: nothing more is delivered.
	 */
	if (input_exit_requested(keys)) {
		quit_request(QUIT_CTRL_C);
		return 0;
	}
	if (!input_poll(keys, DG_GetTicksMs(), &ev))
		return 0;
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
