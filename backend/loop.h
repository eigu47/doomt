/* loop.h — the main loop's frame pacing (topic 03).
 *
 * The engine owns the game clock (its tic rate is vanilla's 35/s and
 * TryRunTics blocks on it); this loop owns the frame rate. It calls
 * one frame every 1/35s, keeps nothing banked when it falls behind
 * (a slow frame never replays the misses as a burst), and exits
 * cleanly when told to.
 *
 * Every dependency is injected through loop_config, so a test runs the
 * exact production loop against a fake clock (spec, Testing Decisions:
 * a fake clock asserts frame pacing).
 */

#ifndef DOOMT_LOOP_H
#define DOOMT_LOOP_H

#include <stdint.h>

/* One frame's worth of real time: a hair under vanilla's 35 fps
 * (28.571ms exact). Game time is unaffected — the engine's tic clock
 * stays exact; this only bounds the draw/CPU rate.
 */
#define LOOP_FRAME_MS 28

/* How far behind schedule a frame may fall while staying on the same
 * anchor (slight jitter keeps its cadence); a longer hitch re-anchors
 * from now instead of bursting.
 */
#define LOOP_CATCHUP_MS 250

struct loop_config {
	/* All hooks receive ud. */
	void *ud;

	/* Draw one frame (engine tick + terminal output). */
	void (*frame)(void *ud);

	/* Nonzero when the loop should stop. */
	int (*should_exit)(void *ud);

	/* Monotonic milliseconds now (fake in tests). */
	uint32_t (*now_ms)(void *ud);

	/* Sleep this many milliseconds (fake in tests). */
	void (*sleep_ms)(void *ud, uint32_t ms);
};

/* Run frames until should_exit. Returns 0 on a clean stop. */
int loop_run(const struct loop_config *cfg);

#endif /* DOOMT_LOOP_H */
