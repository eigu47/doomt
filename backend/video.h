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
 * probe result type, the detect/parse/upgrade helpers — is private
 * (video_probe.h, video.c), so "when do we ask the terminal?" is
 * answered in one file.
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

/* Which palette index (16–231, the 6×6×6 cube) a pixel gets. Indices
 * 0–15 (system colors) are theme-dependent and never emitted.
 */
int video_256_index(pixel_t p);

/* --- The Mode decision (GLOSSARY: "Mode decision") ----------------------------
 *
 * The one call that picks the render mode, made once at startup after
 * raw mode is on: the DOOMT_TRUECOLOR/DOOMT_ASCII override is
 * decisive and applied once — a forced answer short-circuits the
 * probe round (probes only upgrade, so they could never improve a
 * forced mode) — and otherwise env strings set the floor with a
 * Capability probe that may upgrade (ASCII → 256 → truecolor). Every
 * caller — game init and --test-pattern
 * alike — goes through this one function; nothing re-decides on resize.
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

/* The Capability probe seam (spec, Ticket 1): one function pointer the
 * decision may call once, to ask the terminal itself. An adapter fills
 * *out with the probe answers and may *raise* *unicode (the tmux
 * adapter carries client_utf8; the direct-terminal adapter leaves it).
 * Adapters self-guard: with no terminal to ask they leave the answers
 * unknown, and the caller decides when asking is safe (raw mode on) by
 * passing real_terminal.
 */
struct video_probe;
typedef void (*video_probe_fn)(struct video_probe *out, int *unicode);

/* The decision ladder: the DOOMT_TRUECOLOR/DOOMT_ASCII override
 * applies first — a forced answer is final (probes only ever upgrade,
 * so they could never improve it) and short-circuits the probe round:
 * no query bytes and no probe wait when the override already forces
 * the answer. Otherwise env detection sets the floor (TERM, COLORTERM,
 * and the Unicode-ness of the locale), and with a real terminal, a
 * plugged in adapter, and a floor below half-blocks, one probe round
 * may upgrade (truecolor outranks the 256 tier; a positive answer also
 * needs a positive Unicode signal, since the half-block glyph needs
 * both). Probes never run when the environment already chose
 * half-blocks (no query bytes on a wire that does not need them) and
 * never downgrade.
 */
enum video_mode video_decide(const struct video_env *env, int real_terminal,
	video_probe_fn probe);

#endif /* DOOMT_VIDEO_H */
