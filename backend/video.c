/* video.c — the pure video half of the Terminal backend. See video.h. */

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

enum video_mode video_detect_mode(const char *term, const char *colorterm,
	const char *locale)
{
	int truecolor = contains_ci(colorterm, "truecolor")
		|| contains_ci(colorterm, "24bit")
		|| contains_ci(term, "truecolor")
		|| contains_ci(term, "direct")
		|| contains_ci(term, "kitty");

	return (truecolor && video_locale_unicode(locale))
		? VIDEO_MODE_HALFBLOCK : VIDEO_MODE_ASCII;
}

int video_locale_unicode(const char *locale)
{
	return contains_ci(locale, "utf-8") || contains_ci(locale, "utf8");
}

/* --- Probe replies (ticket 07) ------------------------------------------------
 *
 * The XTGETTCAP answer for a name arrives as a complete DCS reply:
 *
 *   \033P 1 + r <name>=<value> [ ; ... ] \033\\    known (status 1)
 *   \033P 0 + r <name> [ ; ... ] \033\\            unknown (status 0)
 *
 * Names and values are uppercase hex-encoded ASCII; RGB is the XTGETTCAP
 * spelling of direct color (xterm, foot, ghostty answer the bits per
 * channel, "8"), Tc is the tmux-convention boolean. Terminals differ in
 * reply shape — xterm batches all names into one reply (and stops at the
 * first unknown), kitty and foot answer one reply per name — so every
 * complete reply in the buffer is parsed by name, never by position.
 *
 * RGB is queried before Tc for a reason: xterm echoes an unknown name
 * without a value, which a valueless parse reads as a boolean yes —
 * harmless only when the RGB answer that precedes it already said yes.
 */

static int hexval(unsigned char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* Hex-decode in place, up to cap bytes; the decoded length is returned,
 * -1 when the run is not valid hex (odd length or a stray character).
 */
static int hex_decode(const unsigned char *src, size_t n,
	unsigned char *dst, size_t cap)
{
	size_t i, o;

	if (n % 2 != 0 || n / 2 > cap)
		return -1;
	for (i = 0, o = 0; i < n; i += 2, o++) {
		int hi = hexval(src[i]), lo = hexval(src[i + 1]);

		if (hi < 0 || lo < 0)
			return -1;
		dst[o] = (unsigned char)(hi << 4 | lo);
	}
	return (int)(n / 2);
}

/* One complete DCS +r reply: does it (by name) claim direct color?
 * Returns 1 yes / 0 no, or -1 when the reply is malformed (treated as
 * noise rather than an answer).
 *
 * Status 0 answers "unknown name": xterm echoes the requested names
 * without values, so a valueless pair only means a boolean yes when
 * the status says the name was known (1).
 */
static int parse_reply_truecolor(int status, const unsigned char *p,
	size_t n)
{
	/* Pairs: hexname[=hexvalue], ';'-separated, inside one reply. */
	unsigned char name[16];
	unsigned char value[32];
	size_t i = 0;
	int answered_no = 0;

	while (i < n) {
		size_t name_start = i, value_start, name_len, value_len;

		while (i < n && p[i] != '=' && p[i] != ';')
			i++;
		name_len = i - name_start;
		int decoded_len = hex_decode(p + name_start, name_len,
			name, sizeof(name));
		if (decoded_len > 0) {
			int yes = -1;

			if (i < n && p[i] == '=') {
				value_start = ++i;
				while (i < n && p[i] != ';')
					i++;
				value_len = hex_decode(p + value_start,
					i - value_start, value, sizeof(value));
				/* A valueless-known name decodes to
				 * "": foot answers boolean caps that
				 * way; RGB=0 is a real zero.
				 */
				if (value_len > 0)
					yes = value_len != 1 ||
						value[0] != '0';
				else if (value_len == 0)
					yes = 1; /* boolean spelling */
				else
					yes = -1; /* stray hex: noise */
			} else if (status == '1') {
				yes = 1; /* name echoed without a value */
			}
			int rgb = decoded_len == 3 &&
				memcmp(name, "RGB", 3) == 0;
			int tc = decoded_len == 2 &&
				memcmp(name, "Tc", 2) == 0;

			if ((rgb || tc) && yes >= 0) {
				if (yes)
					return 1;
				answered_no = 1;
			}
		}
		if (i < n && p[i] == ';')
			i++;
	}
	return answered_no ? 0 : -1;
}

int video_parse_truecolor_reply(const unsigned char *buf, size_t n)
{
	size_t i;
	int any_reply = 0;

	for (i = 0; i + 5 <= n; i++) {
		size_t p, end;

		/* A complete reply starts ESC P <status> + r ... */
		if (buf[i] != 0x1b || buf[i + 1] != 'P')
			continue;
		if (buf[i + 2] != '0' && buf[i + 2] != '1')
			continue;
		if (buf[i + 3] != '+' || buf[i + 4] != 'r')
			continue;
		/* Find the reply's ST terminator; keep an unterminated
		 * tail out of the parse (the next read completes it).
		 */
		p = i + 5;
		for (end = p; end + 1 < n; end++)
			if (buf[end] == 0x1b && buf[end + 1] == '\\')
				break;
		if (end + 1 >= n)
			continue; /* still in flight */

		if (parse_reply_truecolor(buf[i + 2], buf + p, end - p) == 1)
			return 1;
		any_reply = 1;
		i = end + 1;
	}
	return any_reply ? 0 : VIDEO_PROBE_UNKNOWN;
}

enum video_mode video_mode_upgrade(enum video_mode mode,
	int truecolor_probe, int unicode_probe)
{
	if (mode != VIDEO_MODE_ASCII)
		return mode; /* probes only ever upgrade */
	if (truecolor_probe > 0 && unicode_probe > 0)
		return VIDEO_MODE_HALFBLOCK;
	return mode;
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

static void emit_cell_halfblock(struct out *o, const pixel_t *src, int src_w,
	int src_h, const struct video_place *p, int px, int py)
{
	/* Each image cell row carries two vertical source pixels. */
	int top = py * 2, bottom = py * 2 + 1;
	pixel_t up = sample(src, src_w, px * src_w / p->cols,
		top * src_h / (p->rows * 2));
	pixel_t down = sample(src, src_w, px * src_w / p->cols,
		bottom * src_h / (p->rows * 2));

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
				/* Letterbox margin: truecolor frames paint
				 * it with the default background; the
				 * ASCII frame is plain bytes only. */
				if (mode == VIDEO_MODE_HALFBLOCK)
					emit(&o, "\x1b[m ");
				else
					put_raw(&o, ' ');
			} else if (mode == VIDEO_MODE_HALFBLOCK) {
				emit_cell_halfblock(&o, src, src_w, src_h,
					&p, px, py);
			} else {
				emit_cell_ascii(&o, src, src_w, src_h,
					&p, px, py);
			}
		}
	}
	/* End the frame back at default attributes (color modes only). */
	if (mode == VIDEO_MODE_HALFBLOCK)
		emit(&o, "\x1b[m");

	return o.ok ? o.pos : 0;
}
