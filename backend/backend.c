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
#include <string.h>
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

/* DOOMT_TRUECOLOR=1 / DOOMT_ASCII=1 force the render mode. The
 * detection above only trusts what the environment *says*; inside
 * tmux (which drops COLORTERM in panes) a truecolor-capable setup
 * looks like a plain one, so a manual override is the honest fix —
 * the terminal either paints it or shows garbage.
 */
static enum video_mode video_env_override(enum video_mode detected)
{
	const char *s = getenv("DOOMT_TRUECOLOR");

	if (s && *s && strcmp(s, "0") != 0)
		return VIDEO_MODE_HALFBLOCK;
	s = getenv("DOOMT_ASCII");
	if (s && *s && strcmp(s, "0") != 0)
		return VIDEO_MODE_ASCII;
	return detected;
}

/* --- Asking the terminal itself (ticket 07) ------------------------------------
 *
 * The environment can be silent about truecolor even when the
 * terminal can draw it: tmux drops COLORTERM in panes, ssh does not
 * forward it by default, and plenty of terminals never set it. So
 * after the env-string detection, when the mode is still ASCII, doomt
 * asks the terminal directly and lets a positive answer upgrade:
 *
 *   - Direct terminals get an XTGETTCAP query (term.c sends it, waits
 *     up to a half-second, video.c parses the reply). xterm, foot,
 *     kitty, ghostty, wezterm answer; anything else stays silent and
 *     the env decision stands.
 *   - Inside tmux ($TMUX set) the query would be eaten (passthrough is
 *     off by default, tmux#3755), but tmux >= 3.2 probes the outer
 *     terminal itself at attach time and reports the result as
 *     client_termfeatures — one `tmux display -p` call reads it.
 *
 * Probes only upgrade, never downgrade; the env override above runs
 * last and can still force either mode.
 */

/* tmux's own verdict on the outer terminal (tmux >= 3.2 probes the
 * outer terminal at attach and reports the result as features).
 * *out gets 1/0 per dimension: RGB in the features list claims
 * truecolor, "256" claims the 256-color tier, and the client's UTF-8
 * flag (client_utf8) raises *unicode — which is what the pane's
 * half-block glyph needs when the locale string inside the pane is
 * empty. Returns 0 when tmux said anything, -1 when it cannot tell
 * (no TMUX, no tmux binary, pre-3.2 tmux).
 */
static int tmux_probe_truecolor(struct video_probe *out, int *unicode)
{
	const char *cmd =
		"tmux display -p '#{client_termfeatures} #{client_utf8}'"
		" 2>/dev/null";
	char buf[1024];
	FILE *f;
	int said_anything = 0;

	out->truecolor = VIDEO_PROBE_UNKNOWN;
	out->colors256 = VIDEO_PROBE_UNKNOWN;

	f = popen(cmd, "r");
	if (!f)
		return -1;
	if (fgets(buf, sizeof(buf), f) != NULL) {
		/* Format: comma-separated features, then the client's
		 * UTF-8 flag as the final field: "256,RGB,title 1".
		 */
		char *tok, *end = NULL;

		for (tok = strtok_r(buf, ", \t\r\n", &end); tok;
			tok = strtok_r(NULL, ", \t\r\n", &end)) {
			if (strcmp(tok, "RGB") == 0) {
				out->truecolor = 1;
				said_anything = 1;
			} else if (strcmp(tok, "256") == 0) {
				out->colors256 = 1;
				said_anything = 1;
			} else if (strcmp(tok, "1") == 0) {
				*unicode = 1;
			}
		}
	}
	(void)pclose(f);
	return said_anything ? 0 : -1;
}

/* The layered decision for an opened video output: env detection (or
 * an env override) stands unless a probe upgrades it. Runs once, at
 * DG_Init — raw mode is on and stdin is ours; never per resize.
 */
static void backend_refine_video_mode(struct video_output *vo)
{
	const char *locale;
	const char *tmux;
	struct video_probe probe;
	int unicode;

	if (vo->mode != VIDEO_MODE_ASCII && vo->mode != VIDEO_MODE_256)
		return; /* the environment already chose half-blocks */
	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
		return; /* no terminal to ask */

	locale = locale_from_env();
	unicode = video_locale_unicode(locale);
	tmux = getenv("TMUX");
	if (tmux && *tmux) {
		/* tmux answers for the outer terminal. */
		tmux_probe_truecolor(&probe, &unicode);
	} else {
		(void)term_query_truecolor(TERM_QUERY_TIMEOUT_MS, &probe);
	}

	vo->mode = video_env_override(video_mode_upgrade(vo->mode,
		&probe, unicode));
}

int backend_video_open(struct video_output *vo)
{
	vo->grid = terminal_grid();
	vo->mode = video_env_override(video_detect_mode(getenv("TERM"),
		getenv("COLORTERM"), locale_from_env()));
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
	/* The mode is decided once (open + probe, ticket 07); a resize
	 * re-fits the grid but cannot change what the terminal can
	 * draw, so the mode is left alone here.
	 */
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
	/* Raw mode is on, so the terminal can be asked for itself now
	 * (ticket 07): one XTGETTCAP round or one tmux query, once.
	 */
	backend_refine_video_mode(&screen);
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
