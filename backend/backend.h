/* backend.h — shared helpers for the Terminal backend's two entry
 * points: the CLI (main.c) and the DG porting layer (backend.c).
 *
 * The video output is closed (deepening spec, Ticket 2): callers get
 * three calls — open it against the terminal, draw one frame into it,
 * close it — and everything a frame needs (the cell grid, the decided
 * Mode, the render buffer, the resize re-fit, and the writes to
 * stdout) is the module's secret in backend.c. The pure math and the
 * Mode decision live in video.c; this wrapper gathers the terminal's
 * side of it.
 */

#ifndef DOOMT_BACKEND_H
#define DOOMT_BACKEND_H

#include <stddef.h>

#include "video.h"

/* One video output: opened against the terminal's current grid at the
 * decided Mode, fed one frame at a time, closed when done. The handle
 * is opaque (deepening spec, Ticket 2) — the struct it names is
 * defined in backend.c.
 */
typedef struct video_output video_output;

/* The Mode decision, this backend's way (GLOSSARY: "Mode decision"):
 * gather the env strings, the real-terminal check, and the right
 * Capability probe adapter (tmux when $TMUX is set, the direct
 * XTGETTCAP poll otherwise), and call video_decide once. Call it after
 * raw mode is on — the probe needs raw mode — and only once per run.
 */
enum video_mode backend_decide_mode(void);

/* Open a video output for the current terminal at the decided Mode:
 * the grid is probed from stdout's pty here and the render buffer is
 * sized for it. wipe_first sets the one-shot clear-screen state —
 * the game screen wipes the engine's startup messages once before its
 * first frame lands; a preview caller (--test-pattern) passes 0 and
 * keeps the bytes already on the screen. Returns NULL when the buffer
 * cannot be allocated.
 */
video_output *backend_video_open(enum video_mode mode, int wipe_first);

/* Draw one frame: render src (src_w x src_h pixels) into the output
 * and write the escape-sequence bytes to stdout, re-fitting the grid
 * to the terminal's current size first (a resize lands on the next
 * frame; the Mode is never re-decided — see open). Returns 0 when a
 * frame was written, -1 when it was not (the buffer could not grow,
 * or the frame did not fit); a caller that keeps drawing just tries
 * again on the next frame.
 */
int backend_video_frame(video_output *vo, const pixel_t *src, int src_w,
	int src_h);

/* Release the output and its buffer. Safe to call on NULL. */
void backend_video_close(video_output *vo);

#endif /* DOOMT_BACKEND_H */

