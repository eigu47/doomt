/* backend.h — shared helpers for the Terminal backend's two entry
 * points: the CLI (main.c) and the DG porting layer (backend.c).
 *
 * Both need the same view of the terminal — its cell grid (with a cell
 * aspect measured from the pty when the OS provides one), its rendering
 * capability detected from the environment, and a frame buffer sized
 * for the current grid — so that view lives in one video_output object,
 * opened once and refreshed as the terminal changes. The pure math
 * lives in video.c; these wrappers gather the terminal's side of it.
 */

#ifndef DOOMT_BACKEND_H
#define DOOMT_BACKEND_H

#include <stddef.h>

#include "video.h"

/* Everything a frame needs before video_render can run: the terminal's
 * current grid, the mode its environment supports, and a buffer large
 * enough for a full frame at that grid.
 */
struct video_output {
	struct video_grid grid;
	enum video_mode mode;
	char *buf;
	size_t cap;
};

/* Open a video output for the current terminal. Returns 0 on success,
 * -1 when the frame buffer cannot be allocated.
 */
int backend_video_open(struct video_output *vo);

/* Refresh a video output for the current terminal size/mode: re-probes
 * and grows the frame buffer when the grid has changed (a terminal
 * resized mid-game re-fits on the next frame). Returns 0 on success.
 */
int backend_video_refresh(struct video_output *vo);

/* Release the frame buffer. Safe to call on an unopened output. */
void backend_video_close(struct video_output *vo);

/* Nonzero once the game should stop looping: the user asked out
 * (Ctrl-C, SIGTERM) or the engine ended its loop (menu quit).
 */
int backend_should_quit(void);

#endif /* DOOMT_BACKEND_H */

