/* backend.c — the terminal backend, doomgeneric's porting layer.
 *
 * The DG_* contract below is the project's central seam (spec, Testing
 * Decisions): the engine calls these, and only these, to interact with
 * the outside world. Timers are already real (frame pacing arrives with
 * topic 03); input and audio hooks are no-op stubs for now. Later
 * tickets replace one hook at a time without touching the engine:
 *
 *   topic 03  DG_GetKey         escape-sequence parser → engine key events
 *   topic 05  DG_Init           audio streams (SFX + OPL music)
 *
 * The video half (topic 02) is wired here: each DG_DrawFrame renders
 * the engine's framebuffer through the pure renderer (video.c) and
 * writes the escape-sequence bytes to stdout, re-fitting to the
 * terminal's current size every frame.
 */

#include "backend.h"

#include <sys/ioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "doomgeneric.h"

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

void DG_Init(void)
{
	if (backend_video_open(&screen) != 0) {
		fprintf(stderr, "doomt: could not allocate the frame buffer\n");
		exit(1);
	}
}

void DG_DrawFrame(void)
{
	size_t n;

	if (!screen.buf || !DG_ScreenBuffer)
		return;
	backend_video_refresh(&screen);
	n = video_render(screen.mode, &screen.grid, DG_ScreenBuffer,
		DOOMGENERIC_RESX, DOOMGENERIC_RESY, screen.buf, screen.cap);
	if (n > 0)
		(void)write(STDOUT_FILENO, screen.buf, n);
}

int DG_GetKey(int *pressed, unsigned char *key)
{
	(void)pressed;
	(void)key;
	return 0; /* no key available */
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
	(void)title;
}
