/* looptest.c — the main loop's frame pacing under a fake clock (spec,
 * Testing Decisions: a fake clock asserts frame pacing). The fake
 * clock only moves when the loop sleeps (or a frame takes time), so
 * the tests pin the exact cadence.
 *
 * Style matches tests/videotest.c.
 */

#include <stdio.h>
#include <string.h>

#include "loop.h"

static int passes = 0;
static int fails = 0;

static void check(int cond, const char *name)
{
	if (cond) {
		passes++;
		printf("ok - %s\n", name);
	} else {
		fails++;
		printf("not ok - %s\n", name);
	}
}

/* The fake clock: it advances only when the loop sleeps (sleep_ms) or
 * a fake frame takes time; now_ms() never advances on its own.
 */
static uint32_t fake_now;

static uint32_t fake_now_fn(void *ud)
{
	(void)ud;
	return fake_now;
}

static void fake_sleep_ud(void *ud, uint32_t ms)
{
	(void)ud;
	fake_now += ms;
}

/* Frame recorder: timestamps every frame, optionally consuming time
 * (a "slow" frame) or letting the clock jump (a VM stall).
 */
#define MAX_RECORDED 64

static uint32_t tick_times[MAX_RECORDED];
static int tick_count;
static int stop_after;
static uint32_t frame_cost_ms;
static uint32_t jump_once_at;
static int jumped;

static void recorder_frame(void *ud)
{
	(void)ud;
	if (tick_count < MAX_RECORDED)
		tick_times[tick_count] = fake_now;
	tick_count++;
	if (frame_cost_ms)
		fake_now += frame_cost_ms;
	if (!jumped && tick_count == jump_once_at) {
		jumped = 1;
		fake_now += 1000;
	}
}

static int recorder_quit(void *ud)
{
	(void)ud;
	return tick_count >= stop_after;
}

static void run_loop(int want, uint32_t cost_ms, uint32_t jump_at)
{
	struct loop_config cfg;

	tick_count = 0;
	memset(tick_times, 0, sizeof(tick_times));
	stop_after = want;
	frame_cost_ms = cost_ms;
	jump_once_at = jump_at;
	jumped = 0;

	cfg.ud = NULL;
	cfg.frame = recorder_frame;
	cfg.should_exit = recorder_quit;
	cfg.now_ms = fake_now_fn;
	cfg.sleep_ms = fake_sleep_ud;
	(void)loop_run(&cfg);
}

/* --- Tests ---------------------------------------------------------------- */

static void test_regular_cadence(void)
{
	run_loop(10, 0, 0);

	check(tick_count == 10, "the loop ran exactly the requested frames");
	int cadence_ok = 1;

	for (int i = 1; i < tick_count; i++)
		if (tick_times[i] - tick_times[i - 1] != LOOP_FRAME_MS)
			cadence_ok = 0;
	check(cadence_ok, "frames land exactly one frame-time apart (35fps)");
	check(tick_times[0] == 0 && tick_times[9] == 9 * LOOP_FRAME_MS,
		"the first frame runs immediately, no initial sleep");
}

static void test_exit_before_first_frame(void)
{
	run_loop(0, 0, 0);

	check(tick_count == 0, "an already-requested exit runs no frames");
}

static void test_slow_frame_reanchors(void)
{
	/* Every frame takes 40ms — slower than a frame-time. */
	run_loop(5, 40, 0);

	check(tick_count == 5, "the slow loop still ran its frames");
	check(tick_times[1] - tick_times[0] == 40 &&
		tick_times[2] - tick_times[1] == 40,
		"a too-slow frame re-anchors (no catch-up burst)");
}

static void test_clock_jump_no_burst(void)
{
	/* The clock jumps forward 1s mid-loop (a VM stall, a debugger
	 * stop): no replay of missed frames.
	 */
	run_loop(5, 0, 2);

	check(tick_count == 5, "the jumped loop still ran its frames");
	int spaced_ok = 1;

	for (int i = 1; i < tick_count; i++)
		if (tick_times[i] - tick_times[i - 1] < LOOP_FRAME_MS)
			spaced_ok = 0;
	check(spaced_ok,
		"no two frames ever run closer together than one frame-time");
}

int main(void)
{
	test_regular_cadence();
	test_exit_before_first_frame();
	test_slow_frame_reanchors();
	test_clock_jump_no_burst();

	if (fails > 0)
		printf("# %d test(s) failed (%d passed)\n", fails, passes);
	else
		printf("# all tests passed (%d)\n", passes);
	return fails == 0 ? 0 : 1;
}
