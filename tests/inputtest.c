/* inputtest.c — Seam 1 contract tests for the pure input parser (raw
 * key byte stream in → engine key events out; spec, Testing
 * Decisions). The byte streams here are the recorded shapes real
 * terminals send: legacy bytes/CSI/SS3, and kitty keyboard protocol
 * sequences with press/repeat/release event types. A fake clock
 * (now_ms) drives every timed decision, so the suite is deterministic
 * and needs no terminal.
 *
 * Style matches tests/videotest.c: TAP-ish `ok - <name>` lines,
 * nonzero exit on failure.
 */

#include <stdio.h>
#include <string.h>

#include "input.h"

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

static void feed(struct input_parser *p, const char *bytes, uint32_t now_ms)
{
	input_feed(p, (const unsigned char *)bytes, strlen(bytes), now_ms);
}

/* Feed a byte stream at now_ms, then expect exactly one event. */
static int feed_take(struct input_parser *p, const char *bytes,
	uint32_t now_ms, struct input_key_event *ev)
{
	feed(p, bytes, now_ms);
	return input_poll(p, now_ms, ev);
}

static void parser_reset(struct input_parser *p)
{
	input_init(p);
}

/* --- The layout: physical keys to engine verbs --------------------------- */

static void test_layout(void)
{
	check(input_layout_key('w') == KEY_UPARROW, "W moves forward");
	check(input_layout_key('s') == KEY_DOWNARROW, "S moves back");
	check(input_layout_key('a') == KEY_STRAFE_L, "A strafes left");
	check(input_layout_key('d') == KEY_STRAFE_R, "D strafes right");
	check(input_layout_key(' ') == KEY_FIRE, "Space fires");
	check(input_layout_key('e') == KEY_USE, "E uses");
	check(input_layout_key('1') == '1' && input_layout_key('7') == '7',
		"weapon keys 1-7 pass through");
	check(input_layout_key('y') == 'y' && input_layout_key('n') == 'n',
		"menu confirm/abort letters pass through");
	check(input_layout_key('\r') == KEY_ENTER &&
		input_layout_key('\n') == KEY_ENTER, "Enter is Enter");
	check(input_layout_key(0x7f) == KEY_BACKSPACE &&
		input_layout_key(65288) == KEY_BACKSPACE,
		"Backspace is Backspace (legacy DEL and kitty code)");
	check(input_layout_key('x') == 'x' && input_layout_key('W') == KEY_UPARROW,
		"case does not change a binding");
	check(input_layout_key(0) == 0 && input_layout_key(200) == 0,
		"unbound control bytes bind to nothing");
}

/* --- Legacy path: plain bytes with timed releases ------------------------ */

static void test_legacy_press_release(void)
{
	struct input_parser p;
	struct input_key_event ev;

	parser_reset(&p);
	check(feed_take(&p, "w", 0, &ev) && ev.pressed == 1 &&
		ev.key == KEY_UPARROW,
		"a 'w' byte presses forward");
	check(input_poll(&p, 57, &ev) == 0,
		"a held movement key stays held before its release is due");
	check(input_poll(&p, 107, &ev) == 1 && ev.pressed == 0 &&
		ev.key == KEY_UPARROW,
		"a released key reports up within ~3 frames");
}

static void test_legacy_repeat_extends_arrows(void)
{
	struct input_parser p;
	struct input_key_event ev;

	/* 'w' is arrow-mapped (the longer 80ms window): the same
	 * press-per-byte rule, and the release waits for the repeats.
	 */
	parser_reset(&p);
	feed(&p, "w", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_UPARROW, "arrow repeat test: the first press lands");
	feed(&p, "w", 30); /* terminal auto-repeat, 30ms later */
	check(input_poll(&p, 30, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_UPARROW,
		"an arrow-mapped auto-repeat presses again");
	check(input_poll(&p, 57, &ev) == 0,
		"a held arrow-mapped key stays held between repeats");
	check(input_poll(&p, 130, &ev) == 1 && ev.pressed == 0 &&
		ev.key == KEY_UPARROW,
		"the release lands after the arrow repeats stop");
}

static void test_legacy_repeat_extends(void)
{
	struct input_parser p;
	struct input_key_event ev;

	/* The timed release is extended by every byte: after the last
	 * repeat stops, the up lands one window later.
	 */
	parser_reset(&p);
	feed(&p, "e", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.key == KEY_USE,
		"extend test: the first press lands");
	feed(&p, "e", 30); /* inside the release window: auto-repeat */
	check(input_poll(&p, 30, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_USE,
		"the auto-repeat presses again");
	check(input_poll(&p, 57, &ev) == 0,
		"the release waits past the plain window while repeats keep coming");
	check(input_poll(&p, 107, &ev) == 1 && ev.pressed == 0 &&
		ev.key == KEY_USE,
		"the release lands after the repeats stop");
}

static void test_legacy_retap_after_release(void)
{
	struct input_parser p;
	struct input_key_event ev;

	/* A byte after the timed release expired is a genuine new press
	 * (the up already landed) — this is what re-steps menus on re-taps.
	 */
	parser_reset(&p);
	feed(&p, "w", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.pressed == 1,
		"retap test: the first press lands");
	check(input_poll(&p, 107, &ev) == 1 && ev.pressed == 0,
		"retap test: the held key released after repeats stopped");
	feed(&p, "w", 120);
	check(input_poll(&p, 120, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_UPARROW,
		"a re-tap after the release is a fresh press (menus re-step)");
}

static void test_legacy_escape(void)
{
	struct input_parser p;
	struct input_key_event ev;

	/* A lone Escape stands alone after the timeout. */
	parser_reset(&p);
	feed(&p, "\033", 0);
	check(input_poll(&p, 28, &ev) == 0,
		"a pending Escape waits (it may be a sequence)");
	check(input_poll(&p, 200, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_ESCAPE,
		"a lone Escape opens the menu after the timeout");
	check(input_poll(&p, 260, &ev) == 1 && ev.pressed == 0 &&
		ev.key == KEY_ESCAPE,
		"the timed Escape also releases");

	/* An escape sequence is not a menu press. */
	parser_reset(&p);
	feed(&p, "\033[", 0);
	feed(&p, "A", 5);
	check(input_poll(&p, 200, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_UPARROW,
		"a split arrow sequence parses whole, no stray Escape");

	/* Double-tap Escape: two distinct presses. The second byte
	 * delivers the first, and the pended one presses at its timeout.
	 */
	parser_reset(&p);
	feed(&p, "\033\033", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_ESCAPE,
		"a second Escape delivers the first as a press");
	check(input_poll(&p, 200, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_ESCAPE,
		"the pended Escape presses at its timeout");
	check(input_poll(&p, 260, &ev) == 1 && ev.pressed == 0 &&
		ev.key == KEY_ESCAPE,
		"and releases");
	check(input_poll(&p, 400, &ev) == 0, "quiet after the double-tap");
}

static void test_legacy_swallow_unknown(void)
{
	struct input_parser p;
	struct input_key_event ev;

	parser_reset(&p);
	feed(&p, "\033[?25h", 0);  /* a mode echo, not a key */
	feed(&p, "\033[<0;5;5M", 0); /* mouse (we never enable it) */
	feed(&p, "\033[?1u", 0);   /* a protocol query response */
	feed(&p, "w", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.key == KEY_UPARROW &&
		input_poll(&p, 0, &ev) == 0,
		"terminal reports pass through without key events");
}

/* --- Kitty keyboard protocol: real releases ------------------------------ */

static void test_kitty_press_repeat_release(void)
{
	struct input_parser p;
	struct input_key_event ev;

	parser_reset(&p);
	check(feed_take(&p, "\033[119u", 0, &ev) && ev.pressed == 1 &&
		ev.key == KEY_UPARROW,
		"a kitty W press moves forward");
	feed(&p, "\033[119;1:2u", 30); /* repeat */
	check(input_poll(&p, 30, &ev) == 0,
		"a kitty repeat sends no event");
	check(input_poll(&p, 5000, &ev) == 0,
		"a kitty-held key never spuriously releases");
	feed(&p, "\033[119;1:3u", 5001); /* release */
	check(input_poll(&p, 5001, &ev) == 1 && ev.pressed == 0 &&
		ev.key == KEY_UPARROW,
		"a kitty release reports up");
}

static void test_kitty_arrows_and_verbs(void)
{
	struct input_parser p;
	struct input_key_event ev;

	parser_reset(&p);
	check(feed_take(&p, "\033[57350u", 0, &ev) && ev.key == KEY_LEFTARROW,
		"a kitty left-arrow turns left");
	check(feed_take(&p, "\033[57351u", 0, &ev) && ev.key == KEY_RIGHTARROW,
		"a kitty right-arrow turns right");
	check(feed_take(&p, "\033[57352u", 0, &ev) && ev.key == KEY_UPARROW,
		"a kitty up-arrow moves forward");
	check(feed_take(&p, "\033[57353u", 0, &ev) && ev.key == KEY_DOWNARROW,
		"a kitty down-arrow moves back");
	check(feed_take(&p, "\033[101u", 0, &ev) && ev.key == KEY_USE,
		"a kitty E uses");
	check(feed_take(&p, "\033[57441u", 0, &ev) && ev.key == KEY_RSHIFT,
		"a kitty Shift runs");
	check(feed_take(&p, "\033[57442u", 0, &ev) && ev.key == KEY_FIRE,
		"a kitty Ctrl fires");
	check(feed_take(&p, "\033[121u", 0, &ev) && ev.key == 'y',
		"a kitty y confirms");
	check(feed_take(&p, "\033[13u", 0, &ev) && ev.key == KEY_ENTER,
		"a kitty Enter is Enter");
	check(feed_take(&p, "\033[9u", 0, &ev) && ev.key == KEY_TAB,
		"a kitty Tab is Tab");
	check(feed_take(&p, "\033[65288u", 0, &ev) && ev.key == KEY_BACKSPACE,
		"a kitty Backspace is Backspace");
	check(feed_take(&p, "\033[49u", 0, &ev) && ev.key == '1',
		"a kitty 1 selects weapon 1");
}

static void test_kitty_release_of_unheld(void)
{
	struct input_parser p;
	struct input_key_event ev;

	parser_reset(&p);
	/* Release without a seen press (state carried over a resize or
	 * a missed sequence): deliver it; the engine clears the key.
	 */
	check(feed_take(&p, "\033[119;1:3u", 0, &ev) && ev.pressed == 0 &&
		ev.key == KEY_UPARROW,
		"a release for an unseen press still reports up");
}

/* --- Quitting ------------------------------------------------------------- */

static void test_exit_requests(void)
{
	struct input_parser p;
	struct input_key_event ev;

	parser_reset(&p);
	feed(&p, "\003", 0);
	check(input_exit_requested(&p), "a legacy Ctrl-C requests exit");

	parser_reset(&p);
	feed(&p, "\033[99;5u", 0);
	check(input_exit_requested(&p), "a kitty Ctrl-C requests exit");
	check(input_poll(&p, 0, &ev) == 0,
		"the quit request itself sends no key event");
}

/* --- Event-carrying arrow sequences (kitty flag 2, legacy form) ---------- */

static void test_arrow_typed_events(void)
{
	struct input_parser p;
	struct input_key_event ev;

	/* Ghostty (and the current kitty spec) send arrow events in the
	 * legacy form WITH the event type as a sub-parameter: press
	 * `CSI 1;1:1A`, repeat `CSI 1;1:2A`, release `CSI 1;1:3A`. The
	 * press must be exact — no timed release in between (the old
	 * behavior nudged once, stopped, then resumed on repeats, and
	 * re-pressed on the release byte).
	 */
	parser_reset(&p);
	feed(&p, "\x1b[1;1:1A", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_UPARROW, "typed arrow press lands");
	check(input_poll(&p, 200, &ev) == 0,
		"a typed arrow press is not timed out (no dead gap)");
	feed(&p, "\x1b[1;1:2A", 200);
	check(input_poll(&p, 200, &ev) == 0,
		"a typed arrow repeat sends no duplicate event");
	check(input_poll(&p, 400, &ev) == 0,
		"the arrow stays held across typed repeats");
	feed(&p, "\x1b[1;1:3A", 400);
	check(input_poll(&p, 400, &ev) == 1 && ev.pressed == 0 &&
		ev.key == KEY_UPARROW, "a typed arrow release reports up");
	check(input_poll(&p, 600, &ev) == 0,
		"the release byte does not re-press the arrow");

	/* Untyped arrow with a modifier (`CSI 1;2A`, a terminal without
	 * flag 2): legacy semantics — press, then the timed release.
	 */
	parser_reset(&p);
	feed(&p, "\x1b[1;2A", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_UPARROW,
		"an untyped modified arrow presses");
	check(input_poll(&p, 107, &ev) == 1 && ev.pressed == 0,
		"an untyped modified arrow releases on the timer");
}

static void test_arrow_codepoints(void)
{
	struct input_parser p;
	struct input_key_event ev;

	/* The 2021 spec's PUA codepoints for arrows (retired, but some
	 * terminals may still send them): 57350/57351 are left/right,
	 * 57354/57355 were page up/down — never left/right.
	 */
	parser_reset(&p);
	feed(&p, "\x1b[57350u", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_LEFTARROW,
		"the retired left-arrow codepoint turns left");
	parser_reset(&p);
	feed(&p, "\x1b[57355u", 0);
	check(input_poll(&p, 0, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_PGDN,
		"57355 is page-down, not a right turn");
}

/* --- A recorded whole-session stream -------------------------------------- */

static void test_recorded_session(void)
{
	struct input_parser p;
	struct input_key_event ev;

	/* What one second of play looks like from an xterm: start
	 * moving (w), turn right (arrow, with one auto-repeat), fire
	 * (space), strafe left (a), fire again, then let go of
	 * everything. Every key byte presses (BIOS-repeat semantics);
	 * the ups are the timed releases only.
	 */
	parser_reset(&p);
	feed(&p, "w\033[C\033[C a ", 0);

	check(input_poll(&p, 0, &ev) == 1 && ev.key == KEY_UPARROW &&
		ev.pressed == 1, "session: w presses");
	check(input_poll(&p, 0, &ev) == 1 && ev.key == KEY_RIGHTARROW &&
		ev.pressed == 1, "session: arrow presses");
	check(input_poll(&p, 0, &ev) == 1 && ev.key == KEY_RIGHTARROW &&
		ev.pressed == 1, "session: arrow repeat presses again (menus step)");
	check(input_poll(&p, 0, &ev) == 1 && ev.key == KEY_FIRE,
		"session: space fires");
	check(input_poll(&p, 0, &ev) == 1 && ev.key == KEY_STRAFE_L,
		"session: a strafes");
	check(input_poll(&p, 0, &ev) == 1 && ev.pressed == 1 &&
		ev.key == KEY_FIRE, "session: repeat fire presses again (stays firing)");
	check(input_poll(&p, 28, &ev) == 0,
		"session: keys held (no releases yet)");

	/* Letting go: every held key releases (batch order is the
	 * parser's business; the contract is that all four land).
	 */
	int seen_up = 0, seen_right = 0, seen_fire = 0, seen_strafe = 0;

	while (input_poll(&p, 2000, &ev)) {
		if (ev.pressed != 0)
			continue;
		if (ev.key == KEY_UPARROW)
			seen_up = 1;
		else if (ev.key == KEY_RIGHTARROW)
			seen_right = 1;
		else if (ev.key == KEY_FIRE)
			seen_fire = 1;
		else if (ev.key == KEY_STRAFE_L)
			seen_strafe = 1;
	}
	check(seen_up && seen_right && seen_fire && seen_strafe,
		"session: every held key releases");
	check(input_poll(&p, 2000, &ev) == 0, "session: all quiet");
}

int main(void)
{
	test_layout();
	test_legacy_press_release();
	test_legacy_repeat_extends_arrows();
	test_legacy_repeat_extends();
	test_legacy_retap_after_release();
	test_legacy_escape();
	test_legacy_swallow_unknown();
	test_kitty_press_repeat_release();
	test_kitty_arrows_and_verbs();
	test_kitty_release_of_unheld();
	test_arrow_typed_events();
	test_arrow_codepoints();
	test_exit_requests();
	test_recorded_session();

	if (fails > 0)
		printf("# %d test(s) failed (%d passed)\n", fails, passes);
	else
		printf("# all tests passed (%d)\n", passes);
	return fails == 0 ? 0 : 1;
}
