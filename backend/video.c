/* video.c — the pure video half of the Terminal backend, plus the one
 * Mode decision (deepening spec, Ticket 1). See video.h for the
 * contract.
 */

#include "video.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int contains_ci(const char *haystack, const char *needle)
{
	size_t n = strlen(needle);

	if (n == 0)
		return 1;
	for (const char *p = haystack; p && *p; p++) {
		size_t i = 0;
		while (i < n && needle[i] &&
			(needle[i] | 0x20) == (p[i] | 0x20))
			i++;
		if (i == n)
			return 1;
	}
	return 0;
}

/* A locale's Unicode-ness (1/0): the half-block glyph needs UTF-8. */
static int video_locale_unicode(const char *locale)
{
	return contains_ci(locale, "utf-8") || contains_ci(locale, "utf8");
}

/* The env floor of the decision (GLOSSARY: "Mode decision"): which
 * rendering mode the terminal gets, decided purely from its
 * environment — TERM, COLORTERM, and the character-encoding locale the
 * caller picked (LC_ALL, else LC_CTYPE, else LANG).
 */
static enum video_mode video_detect_mode(const char *term,
	const char *colorterm, const char *locale)
{
	int truecolor = contains_ci(colorterm, "truecolor")
		|| contains_ci(colorterm, "24bit")
		|| contains_ci(term, "truecolor")
		|| contains_ci(term, "direct")
		|| contains_ci(term, "kitty");
	int unicode = video_locale_unicode(locale);

	if (truecolor && unicode)
		return VIDEO_MODE_HALFBLOCK;
	/* The middle tier (ticket 08): everywhere a 256color-style TERM
	 * is advertised — tmux-256color panes, ssh sessions — the same
	 * half-block layout runs on the palette straight from the TERM.
	 */
	if (unicode && contains_ci(term, "256color"))
		return VIDEO_MODE_256;
	return VIDEO_MODE_ASCII;
}

/* A forcing override is set: nonempty and not the documented off
 * spelling "0".
 */
static int forced(const char *s)
{
	return s && *s && strcmp(s, "0") != 0;
}

/* The one Mode decision (GLOSSARY: "Mode decision"): the
 * DOOMT_TRUECOLOR/DOOMT_ASCII override applied once, first — a forced
 * answer is final — then the env floor. The environment is never
 * asked anything (doomt-env-decision spec): no query bytes, no
 * window, no adapter.
 */
enum video_mode video_decide(const struct video_env *env)
{
	/* DOOMT_TRUECOLOR / DOOMT_ASCII force the mode regardless. The
	 * detection only trusts what the environment *says*; inside
	 * tmux (which drops COLORTERM in panes) a truecolor-capable
	 * setup looks like a plain one, so a manual override is the
	 * honest fix — the terminal either paints it or shows garbage.
	 * "0" is the documented spelling for "not set".
	 */
	if (forced(env->force_truecolor))
		return VIDEO_MODE_HALFBLOCK;
	if (forced(env->force_ascii))
		return VIDEO_MODE_ASCII;

	/* The env floor: the last step of the ladder. */
	return video_detect_mode(env->term, env->colorterm, env->locale);
}

/* --- The 256-color palette (ticket 08) ----------------------------------------
 *
 * xterm's 256: 0–15 are system colors a theme may redefine (never
 * used), 16–231 the 6×6×6 cube with levels 0/95/135/175/215/255, and
 * 232–255 a grayscale ramp left alone here (the cube's black and
 * white corners cover the extremes).
 */
static int nearest_cube_level(unsigned char v)
{
	/* Midpoint thresholds between consecutive cube levels. */
	if (v < 48)
		return 0;
	if (v < 116)
		return 1;
	if (v < 156)
		return 2;
	if (v < 196)
		return 3;
	if (v < 236)
		return 4;
	return 5;
}

int video_256_index(pixel_t p)
{
	int r = nearest_cube_level((p >> 16) & 0xff);
	int g = nearest_cube_level((p >> 8) & 0xff);
	int b = nearest_cube_level(p & 0xff);

	return 16 + 36 * r + 6 * g + b;
}

/* The source is always displayed at Doom's 4:3: the game is 320x200
 * stretched (the engine's 640x400 buffer doubles that), independent of
 * how many pixels the buffer happens to hold.
 */
#define SOURCE_ASPECT_W 4
#define SOURCE_ASPECT_H 3

struct video_place video_place(const struct video_grid *grid)
{
	/* The image must fill the grid with display aspect
	 * SOURCE_ASPECT_W : SOURCE_ASPECT_H — where one terminal cell is
	 * cell_aspect_pct% as tall as it is wide. Integer math only, so
	 * the fit is reproducible.
	 *
	 * In display units, the aspect is rw : rh, with each cell row
	 * worth cell_aspect_pct/100 width-units of height. The tallest
	 * image that fits is:
	 *   h = min(rows, cols * rh / rw)
	 *   w = h * rw / rh   (floored; never overflows cols)
	 */
	int pct = grid->cell_aspect_pct < 1 ? 200 : grid->cell_aspect_pct;
	int rw = SOURCE_ASPECT_W * pct;
	int rh = SOURCE_ASPECT_H * 100;
	int h = grid->cols * rh / rw;
	int w;

	if (h > grid->rows)
		h = grid->rows;
	if (h < 1)
		h = 1;
	w = (int)((long)h * rw / rh);
	if (w > grid->cols) {
		/* Degenerate grids can still overflow: clamp the width
		 * and re-derive the height, keeping as much aspect as
		 * one cell allows. */
		w = grid->cols;
		h = (int)((long)w * rh / rw);
		if (h < 1)
			h = 1;
	}
	if (w < 1)
		w = 1;

	struct video_place p;
	p.cols = w;
	p.rows = h;
	p.x = (grid->cols - w) / 2;
	p.y = (grid->rows - h) / 2;
	return p;
}

/* The half-block glyph U+2580 (upper half block): the top pixel is the
 * foreground, the bottom pixel the background.
 */
#define GLYPH_HALFBLOCK "\xe2\x96\x80"

/* One cell's height as a percentage of its width, from the pty's pixel
 * size. (ypixel/rows) / (xpixel/cols) * 100, in integer math.
 */
int video_cell_aspect_pct(int xpixel, int ypixel, int cols, int rows)
{
	if (xpixel <= 0 || ypixel <= 0 || cols <= 0 || rows <= 0)
		return 200; /* typical text cell */
	return (int)((long)ypixel * cols * 100 / ((long)xpixel * rows));
}

/* Bytes needed to render one frame into grid, an upper bound the caller
 * sizes its buffer with once and reuses every frame.
 */
size_t video_render_capacity(const struct video_grid *grid)
{
	/* Worst case per cell: a full SGR pair with three-digit color
	 * channels (~36 bytes) plus the half-block glyph. The rest is the
	 * per-row cursor move and the trailing reset.
	 */
	return grid->rows * (grid->cols * 40 + 32) + 64;
}

/* Buffered emission. The output contract is all-or-nothing: if the
 * buffer runs out, the render is marked failed and video_render
 * reports 0 instead of a truncated stream.
 */
struct out {
	char *buf;
	size_t cap;
	size_t pos;
	int ok;
};

static void emit(struct out *o, const char *fmt, ...)
{
	va_list ap;
	int n;

	if (!o->ok)
		return;
	va_start(ap, fmt);
	n = vsnprintf(o->buf + o->pos, o->cap - o->pos, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= o->cap - o->pos) {
		o->ok = 0;
		o->pos = o->cap - 1;
		o->buf[o->pos] = '\0';
		return;
	}
	o->pos += (size_t)n;
}

/* Raw single-byte put (no SGR), same all-or-nothing failure. */
static void put_raw(struct out *o, char c)
{
	if (!o->ok)
		return;
	if (o->cap - o->pos < 2) {
		o->ok = 0;
		o->pos = o->cap - 1;
		o->buf[o->pos] = '\0';
		return;
	}
	o->buf[o->pos++] = c;
}

/* Nearest-neighbor sample of the source framebuffer. Callers only
 * sample inside the placed image, and the placement is derived from the
 * source dimensions, so the indices are always in range.
 */
static pixel_t sample(const pixel_t *src, int src_w, int sx, int sy)
{
	return src[sy * src_w + sx];
}

static void emit_cell_halfblock(struct out *o, enum video_mode mode,
	const pixel_t *src, int src_w, int src_h, const struct video_place *p,
	int px, int py)
{
	/* Each image cell row carries two vertical source pixels. */
	int top = py * 2, bottom = py * 2 + 1;
	pixel_t up = sample(src, src_w, px * src_w / p->cols,
		top * src_h / (p->rows * 2));
	pixel_t down = sample(src, src_w, px * src_w / p->cols,
		bottom * src_h / (p->rows * 2));

	if (mode == VIDEO_MODE_256)
		emit(o, "\x1b[38;5;%d;48;5;%dm" GLYPH_HALFBLOCK,
			video_256_index(up), video_256_index(down));
	else
		emit(o, "\x1b[38;2;%u;%u;%u;48;2;%u;%u;%um" GLYPH_HALFBLOCK,
			(up >> 16) & 0xff, (up >> 8) & 0xff, up & 0xff,
			(down >> 16) & 0xff, (down >> 8) & 0xff, down & 0xff);
}

static void emit_cell_ascii(struct out *o, const pixel_t *src, int src_w,
	int src_h, const struct video_place *p, int px, int py)
{
	/* One glyph per cell, sampled from the middle of the cell's
	 * two-pixel column, shaded by luminance into the fixed ramp
	 * " .:-=+*#%@". No SGR: a terminal without truecolor gets plain
	 * bytes only.
	 */
	static const char ramp[] = " .:-=+*#%@";
	pixel_t pix = sample(src, src_w, px * src_w / p->cols,
		(py * 2 + 1) * src_h / (p->rows * 2));
	unsigned lum = ((pix >> 16 & 0xff) * 299 + (pix >> 8 & 0xff) * 587
		+ (pix & 0xff) * 114) / 1000;
	unsigned level = lum * (sizeof ramp - 2) / 255;

	put_raw(o, ramp[level]);
}

size_t video_render(enum video_mode mode, const struct video_grid *grid,
	const pixel_t *src, int src_w, int src_h,
	char *out, size_t cap)
{
	struct out o = { out, cap, 0, 1 };
	struct video_place p = video_place(grid);

	if (cap < 1)
		return 0;

	for (int row = 0; row < grid->rows; row++) {
		emit(&o, "\x1b[%d;1H", row + 1);
		for (int col = 0; col < grid->cols; col++) {
			int px = col - p.x;
			int py = row - p.y;

			if (px < 0 || px >= p.cols || py < 0 || py >= p.rows) {
				/* Letterbox margin: color frames paint
				 * it with the default background; the
				 * ASCII frame is plain bytes only. */
				if (mode != VIDEO_MODE_ASCII)
					emit(&o, "\x1b[m ");
				else
					put_raw(&o, ' ');
			} else if (mode != VIDEO_MODE_ASCII) {
				emit_cell_halfblock(&o, mode, src, src_w,
					src_h, &p, px, py);
			} else {
				emit_cell_ascii(&o, src, src_w, src_h,
					&p, px, py);
			}
		}
	}
	/* End the frame back at default attributes (color modes only). */
	if (mode != VIDEO_MODE_ASCII)
		emit(&o, "\x1b[m");

	return o.ok ? o.pos : 0;
}
