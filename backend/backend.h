/* backend.h — shared helpers for the Terminal backend's two entry
 * points: the CLI (main.c) and the DG porting layer (backend.c).
 *
 * Both need the same view of the terminal — its cell grid (with a cell
 * aspect measured from the pty when the OS provides one), the render
 * mode decided once for the session, and a frame buffer sized for the
 * current grid — so that view lives in one video_output object, opened
 * once and refreshed as the terminal changes. The pure math and the
 * Mode decision live in video.c; these wrappers gather the terminal's
 * side of it.
 */

#ifndef DOOMT_BACKEND_H
#define DOOMT_BACKEND_H

#include <stddef.h>

#include "video.h"

/* Everything a frame needs before video_render can run: the terminal's
 * current grid, the mode decided at startup, and a buffer large enough
 * for a full frame at that grid.
 */
struct video_output {
	struct video_grid grid;
	enum video_mode mode;
	char *buf;
	size_t cap;
};

/* The Mode decision, this backend's way (GLOSSARY: "Mode decision"):
 * gather the env strings, the real-terminal check, and the right
 * Capability probe adapter (tmux when $TMUX is set, the direct
 * XTGETTCAP poll otherwise), and call video_decide once. Call it after
 * raw mode is on — the probe needs raw mode — and only once per run.
 */
enum video_mode backend_decide_mode(void);

/* Open a video output for the current terminal at the decided mode.
 * Returns 0 on success, -1 when the frame buffer cannot be allocated.
 */
int backend_video_open(struct video_output *vo, enum video_mode mode);

/* Refresh a video output for the current terminal size: grows the
 * frame buffer when the grid has changed (a terminal resized mid-game
 * re-fits on the next frame). The mode is never touched here — it was
 * decided once. Returns 0 on success.
 */
int backend_video_refresh(struct video_output *vo);

/* Release the frame buffer. Safe to call on an unopened output. */
void backend_video_close(struct video_output *vo);

#endif /* DOOMT_BACKEND_H */

