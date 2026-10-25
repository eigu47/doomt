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
 * The header keeps the renderer half plus the one Mode decision call
 * (deepening spec, Ticket 1). Everything else about detection — the
 * env-floor ladder — is private (video.c), so "how is the mode
 * picked?" is answered in one file.
 */

#ifndef DOOMT_VIDEO_H
#define DOOMT_VIDEO_H

#include <stddef.h>

#include "doomgeneric.h" /* pixel_t */

/* Rendering modes. Half-blocks: two vertical pixels per cell with
 * 24-bit color, or with 256-color palette entries (VIDEO_MODE_256, the
 * middle tier: everywhere a 256color-style TERM advertises the palette).
 * ASCII: glyph shading for terminals without truecolor, 256 colors, or
 * Unicode (GLOSSARY: "ASCII mode" is the fallback path).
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

/* Which palette index (16–231, the 6×6×6 cube) a pixel gets. Indices
 * 0–15 (system colors) are theme-dependent and never emitted.
 */
int video_256_index(pixel_t p);

/* --- The Mode decision (GLOSSARY: "Mode decision") ----------------------------
 *
 * The one call that picks the render mode, made once at startup:
 * the DOOMT_TRUECOLOR/DOOMT_ASCII override is decisive and applied
 * first — a forced answer is final — and otherwise the environment
 * strings set the floor (ASCII → 256 → truecolor). Every caller —
 * game init and --test-pattern alike — goes through this one
 * function; nothing re-decides on resize.
 */

/* The decision's inputs: the raw environment strings. NULL and ""
 * both mean "the environment said nothing here"; force_truecolor and
 * force_ascii are the DOOMT_TRUECOLOR/DOOMT_ASCII values, where "0"
 * (or empty) means "not set".
 */
struct video_env {
	const char *term;
	const char *colorterm;
	const char *locale;
	const char *force_truecolor;
	const char *force_ascii;
};

/* The Mode decision: the DOOMT_TRUECOLOR/DOOMT_ASCII override is
 * decisive and applied first, the env strings set the floor otherwise.
 * Nothing is asked and nothing is waited on. (GLOSSARY: "Mode
 * decision".)
 */
enum video_mode video_decide(const struct video_env *env);

#endif /* DOOMT_VIDEO_H */
