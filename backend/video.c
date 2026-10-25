/* video.c — the pure video half of the Terminal backend, plus the one
 * Mode decision (deepening spec, Ticket 1). See video.h for the
 * contract, video_probe.h for the probe's private half.
 */

#include "video.h"

#include "video_probe.h"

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
	 * half-block layout runs on the palette with no probe needed.
	 */
	if (unicode && contains_ci(term, "256color"))
		return VIDEO_MODE_256;
	return VIDEO_MODE_ASCII;
}

/* --- Probe replies (tickets 07/08) --------------------------------------------
 *
 * The XTGETTCAP answer for a name arrives as a complete DCS reply:
 *
 *   \033P 1 + r <name>=<value> [ ; ... ] \033\\    known (status 1)
 *   \033P 0 + r <name> [ ; ... ] \033\\            unknown (status 0)
 *
 * Names and values are uppercase hex-encoded ASCII; RGB is the XTGETTCAP
 * spelling of direct color (xterm, foot, ghostty answer the bits per
 * channel, "8"), Tc is the tmux-convention boolean, and Co is the color
 * count ("256" claims the middle tier). Terminals differ in reply shape —
 * xterm batches all names into one reply (and stops at the first
 * unknown), kitty and foot answer one reply per name — so every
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

/* A yes sets its dimension permanently; a no fills only an unknown
 * slot (per-name replies arrive in any order — kitty and foot answer
 * RGB, Co and an unknown Tc separately).
 */
static void probe_claim(int *dimension, int verdict)
{
	if (verdict > 0)
		*dimension = 1;
	else if (verdict == 0 && *dimension == VIDEO_PROBE_UNKNOWN)
		*dimension = 0;
}

/* Decimal value of an ASCII digit run, -1 on overflow/none. */
static int decimal_of(const unsigned char *s, size_t n)
{
	long v = 0;
	size_t i;

	if (n == 0 || n > 9)
		return -1;
	for (i = 0; i < n; i++) {
		if (s[i] < '0' || s[i] > '9')
			return -1;
		v = v * 10 + (s[i] - '0');
	}
	return (int)v;
}

/* One complete DCS +r reply, accumulated into the probe verdicts.
 * Status 0 answers "unknown name": xterm echoes the requested names
 * without values, so a valueless pair only means a boolean yes when
 * the status says the name was known (1).
 */
static void parse_reply_truecolor(int status, const unsigned char *p,
	size_t n, struct video_probe *acc)
{
	/* Pairs: hexname[=hexvalue], ';'-separated, inside one reply. */
	unsigned char name[16];
	unsigned char value[32];
	size_t i = 0;

	while (i < n) {
		size_t name_start = i, value_start, name_len, value_len;

		while (i < n && p[i] != '=' && p[i] != ';')
			i++;
		name_len = i - name_start;
		int decoded_len = hex_decode(p + name_start, name_len,
			name, sizeof(name));
		if (decoded_len <= 0)
			goto next; /* not valid hex: noise, not a name */
		int rgb = decoded_len == 3 && memcmp(name, "RGB", 3) == 0;
		int tc = decoded_len == 2 && memcmp(name, "Tc", 2) == 0;
		int co = decoded_len == 2 && memcmp(name, "Co", 2) == 0;

		if (status == '0') {
			/* "Unknown name": the terminal implements
			 * XTGETTCAP but reports nothing for this cap,
			 * so no tier is claimed by the probe.
			 */
			if (rgb || tc)
				probe_claim(&acc->truecolor, 0);
			else if (co)
				probe_claim(&acc->colors256, 0);
		} else if (i < n && p[i] == '=') {
			value_start = ++i;
			while (i < n && p[i] != ';')
				i++;
			value_len = hex_decode(p + value_start,
				i - value_start, value, sizeof(value));
			if (value_len > 0) {
				if (rgb || tc)
					probe_claim(&acc->truecolor,
						value_len != 1 ||
						value[0] != '0');
				else if (co) {
					int n_colors = decimal_of(value,
						(size_t)value_len);

					if (n_colors >= 0)
						probe_claim(&acc->colors256,
							n_colors >= 256);
				}
			} else if (value_len == 0) {
				/* Boolean spelling (foot answers boolean
				 * caps valueless): RGB/Tc yes, Co says
				 * nothing.
				 */
				if (rgb || tc)
					probe_claim(&acc->truecolor, 1);
			}
		} else {
			/* Name echoed without a value and reported
			 * known (xterm's stop-at-first-unknown batch
			 * reply echoes the tail this way).
			 */
			if (rgb || tc)
				probe_claim(&acc->truecolor, 1);
		}
next:
		if (i < n && p[i] == ';')
			i++;
	}
}

void video_parse_truecolor_reply(const unsigned char *buf, size_t n,
	struct video_probe *acc)
{
	size_t i;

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

		parse_reply_truecolor(buf[i + 2], buf + p, end - p, acc);
		i = end + 1;
	}
}

/* Probes lift a mode up the ladder, and only on a yes to the dimension
 * they claim.
 */
static enum video_mode video_mode_upgrade(enum video_mode mode,
	const struct video_probe *probe, int unicode_probe)
{
	if (mode == VIDEO_MODE_ASCII || mode == VIDEO_MODE_256) {
		/* Truecolor outranks the 256 tier: an RGB/Tc answer
		 * claims it, a Co=256 answer claims the tier. */
		if (probe->truecolor > 0 && unicode_probe > 0)
			return VIDEO_MODE_HALFBLOCK;
		if (mode == VIDEO_MODE_ASCII && probe->colors256 > 0 &&
			unicode_probe > 0)
			return VIDEO_MODE_256;
	}
	return mode; /* probes only ever upgrade */
}

/* A forcing override is set: nonempty and not the documented off
 * spelling "0".
 */
static int forced(const char *s)
{
	return s && *s && strcmp(s, "0") != 0;
}

/* The one Mode decision (GLOSSARY: "Mode decision"): the
 * DOOMT_TRUECOLOR/DOOMT_ASCII override applied once, first — where a
 * forced answer short-circuits the whole ladder — then env floor and
 * one probe round.
 */
enum video_mode video_decide(const struct video_env *env, int real_terminal,
	video_probe_fn probe)
{
	struct video_probe answers = VIDEO_PROBE_INIT;
	enum video_mode mode;
	int unicode;

	/* DOOMT_TRUECOLOR / DOOMT_ASCII force the mode regardless. The
	 * detection only trusts what the environment *says*; inside
	 * tmux (which drops COLORTERM in panes) a truecolor-capable
	 * setup looks like a plain one, so a manual override is the
	 * honest fix — the terminal either paints it or shows garbage.
	 * "0" is the documented spelling for "not set".
	 *
	 * A forced answer short-circuits BEFORE the probe round:
	 * probes only ever upgrade, so they could never improve a
	 * forced mode, and sending query bytes (and waiting out the
	 * probe window) for an answer that would be discarded buys
	 * nothing. Today's double application suppressed the probe
	 * under DOOMT_TRUECOLOR but not under DOOMT_ASCII; forcing the
	 * answer here once restores the suppression for both.
	 */
	if (forced(env->force_truecolor))
		return VIDEO_MODE_HALFBLOCK;
	if (forced(env->force_ascii))
		return VIDEO_MODE_ASCII;

	/* Env floor, then — with a terminal to ask, an adapter plugged
	 * in, and the floor below half-blocks — one probe round. When
	 * the env already chose half-blocks, no query bytes go on the
	 * wire (behavior freeze) and no probe could upgrade anyway.
	 */
	mode = video_detect_mode(env->term, env->colorterm, env->locale);
	unicode = video_locale_unicode(env->locale);
	if (real_terminal && probe &&
		(mode == VIDEO_MODE_ASCII || mode == VIDEO_MODE_256)) {
		probe(&answers, &unicode);
		mode = video_mode_upgrade(mode, &answers, unicode);
	}
	return mode;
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
