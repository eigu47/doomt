/* loop.c — frame pacing; see loop.h for the contract. */

#include "loop.h"

int loop_run(const struct loop_config *cfg)
{
	/* The wall-clock time the next frame is due; the first frame
	 * runs immediately.
	 */
	uint32_t next = cfg->now_ms(cfg->ud);

	for (;;) {
		if (cfg->should_exit(cfg->ud))
			break;

		uint32_t now = cfg->now_ms(cfg->ud);

		if ((int32_t)(now - next) < 0) {
			cfg->sleep_ms(cfg->ud, next - now);
			continue;
		}

		cfg->frame(cfg->ud);

		/* Anchor the next frame. Slight jitter keeps the anchor's
		 * cadence; a long hitch (VM stall, debug stop) re-anchors
		 * from now instead of bursting — the engine runs its
		 * missed tics in the next frame regardless, so game time
		 * stays exact.
		 */
		now = cfg->now_ms(cfg->ud);
		if ((int32_t)(now - next) <= (int32_t)LOOP_CATCHUP_MS)
			next += LOOP_FRAME_MS;
		else
			next = now + LOOP_FRAME_MS;
	}
	return 0;
}
