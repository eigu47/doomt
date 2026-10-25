/* video.h — the pure video half of the Terminal backend (topic 02).
 *
 * A synthetic framebuffer in, terminal escape-sequence bytes out: this
 * module knows nothing about terminals or windows — callers hand it
 * pixels, a grid size, and a cell aspect, and get back bytes to write
 * to the terminal (spec, Testing Decisions: Seam 1).
 *
 * Its one dependency on the engine is the pixel type (pixel_t from the
 * engine's header, 0xAARRGGBB): the engine and this module must agree
 * on how a pixel reads.
 *
 * Capability detection is likewise pure: a function of the terminal's
 * environment strings, plus pure parsing of the terminal's reply to an
 * XTGETTCAP truecolor query (ticket 07) — so the fallback decision is
 * contract-tested without a terminal. The impure side (sending the
 * query, waiting for the reply) lives in term.c; the combined decision
 * in backend.c.
 */

#ifndef DOOMT_VIDEO_H
#define DOOMT_VIDEO_H

#include <stddef.h>

#include "doomgeneric.h" /* pixel_t */

/* Rendering modes. Half-blocks: two vertical pixels per cell with
 * 24-bit color, or with 256-color palette entries (VIDEO_MODE_256, the
 * middle tier: everywhere tmux-256color-style TERM already advertises
 * 256 colors, no probe needed). ASCII: glyph shading for terminals
 * without truecolor, 256 colors, or Unicode (GLOSSARY: "ASCII mode" is
 * the fallback path).
 */
enum video_mode {
	VIDEO_MODE_ASCII,
	VIDEO_MODE_256,
	VIDEO_MODE_HALFBLOCK,
};

/* The terminal as a grid of cells. cell_aspect_pct is the height of one
 * cell as a percentage of its width (real terminals are roughly 200%:
 * cells are about twice as tall as they are wide). It steers the
 * aspect-corrected fit, so callers pass what they measured.
 */
struct video_grid {
	int cols;
	int rows;
	int cell_aspect_pct;
};

/* Where the rendered image lands on the grid (in cells): aspect-corrected
 * to the source's display aspect and letterboxed into the remainder.
 */
struct video_place {
	int x;
	int y;
	int cols;
	int rows;
};

/* The letterbox placement for src_w x src_h pixels drawn into grid. */
struct video_place video_place(const struct video_grid *grid);

/* One cell's height as a percentage of its width, measured from a pty's
 * pixel size (xpixel x ypixel for a cols x rows grid). Falls back to a
 * typical text cell (200%) when the pty reports no pixel size.
 */
int video_cell_aspect_pct(int xpixel, int ypixel, int cols, int rows);

/* Bytes needed to render one frame into grid: an upper bound the caller
 * sizes its buffer with once and reuses every frame.
 */
size_t video_render_capacity(const struct video_grid *grid);

/* Render one frame: src_w x src_h source pixels in, escape-sequence bytes
 * out. The output is the exact byte stream this module's contract tests
 * specify (cursor-positioned rows, truecolor SGR, letterbox margins),
 * written into out with capacity cap and NUL-terminated.
 *
 * Returns the number of bytes written excluding the terminator, or 0
 * when the buffer was too small (callers size it once from their grid
 * and reuse it every frame).
 */
size_t video_render(enum video_mode mode, const struct video_grid *grid,
	const pixel_t *src, int src_w, int src_h,
	char *out, size_t cap);

/* Which mode this terminal gets, decided purely from its environment:
 * TERM, COLORTERM, and the character-encoding locale. The caller picks
 * the locale string to inspect (LC_ALL, else LC_CTYPE, else LANG) and
 * passes whichever is set. The ladder: truecolor env + Unicode →
 * half-blocks; a `256color` TERM + Unicode → the 256 tier; else ASCII.
 */
enum video_mode video_detect_mode(const char *term, const char *colorterm,
	const char *locale);

/* Probe results, one step beyond the environment (tickets 07/08). The
 * environment can lie about truecolor — tmux drops COLORTERM in panes,
 * ssh does not forward it by default — so the layered decision asks
 * the terminal itself and lets a positive answer upgrade the mode.
 * Each dimension uses three states: -1 unknown (nothing answered),
 * 0 answered-no, 1 answered-yes.
 */
#define VIDEO_PROBE_UNKNOWN (-1)

/* One XTGETTCAP round's answers: truecolor (the RGB/Tc caps) and the
 * color count (Co/colors; 256 or better claims the middle tier).
 */
struct video_probe {
	int truecolor;
	int colors256;
};

/* The probe's neutral state: both dimensions unknown. */
#define VIDEO_PROBE_INIT { VIDEO_PROBE_UNKNOWN, VIDEO_PROBE_UNKNOWN }

/* A locale's Unicode-ness (1/0): the half-block glyph needs UTF-8. */
int video_locale_unicode(const char *locale);

/* Parse the raw reply bytes a terminal sent to the XTGETTCAP query
 * (RGB, Tc, Co — tickets 07/08), accumulating into *acc: 1 when an
 * answer says yes for a dimension (an RGB=8 reply, a Co=256 answer),
 * 0 when the terminal answered and said no, VIDEO_PROBE_UNKNOWN when
 * the buffer holds no complete reply (a query split across reads is
 * simply not parsed yet). A yes is never clobbered by a later no, so
 * per-name replies (kitty, foot) merge safely. Replies must be
 * complete (ESC \ terminated): the caller accumulates bytes and
 * re-parses until both dimensions are known or it times out.
 */
void video_parse_truecolor_reply(const unsigned char *buf, size_t n,
	struct video_probe *acc);

/* The nearest xterm-256 palette index (16–231, the 6×6×6 cube) for a
 * pixel: nearest cube level per channel. Indices 0–15 (system colors)
 * are theme-dependent and never emitted.
 */
int video_256_index(pixel_t p);

/* The combined decision: env detection first (floor), then probe
 * answers (ceiling). Probes only ever upgrade — never downgrade a
 * mode the environment already proved — and only with a positive
 * answer AND a positive Unicode signal, since the half-block glyph
 * needs both. Truecolor outranks the 256 tier.
 */
enum video_mode video_mode_upgrade(enum video_mode mode,
	const struct video_probe *probe, int unicode_probe);

#endif /* DOOMT_VIDEO_H */
