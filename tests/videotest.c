/* videotest.c — Seam 1 contract tests for the pure video module
 * (framebuffer in → escape-sequence byte stream out; spec, Testing
 * Decisions). No terminal, no WAD, no audio device needed.
 *
 * Style matches tests/run.sh: TAP-ish `ok - <name>` lines, nonzero exit
 * on failure. `make build/videotest` compiles it against the same
 * engine headers the backend uses. The Mode decision tests (deepening
 * spec, Ticket 1) drive the whole ladder through `video_decide` with a
 * fake probe adapter — no real terminal needed — so they include the
 * private probe header directly (-Ibackend does that).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "video.h"
#include "video_probe.h"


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

/* --- The Mode decision (deepening spec, Ticket 1) ------------------------------
 *
 * video_decide is the one call that picks the render mode: the
 * DOOMT_TRUECOLOR/DOOMT_ASCII override is decisive — a forced answer
 * short-circuits the probe round, since probes only ever upgrade —
 * and otherwise env strings set the floor and the Capability probe
 * (passed in as a function pointer, so tests supply a fake adapter)
 * may upgrade ASCII → 256 → half-blocks. Every case below drives the
 * whole ladder through that one call; there is no real terminal, no
 * real probe.
 */

/* The fake probe adapter: canned answers in file-scope statics, plus
 * a call counter so tests can see whether the decision actually asked.
 * Like the real tmux adapter it may only *raise* the unicode signal.
 */
static struct {
	int called;
	struct video_probe answers;
	int unicode;
} fake_probe_state;

static void fake_probe(struct video_probe *out, int *unicode)
{
	fake_probe_state.called++;
	*out = fake_probe_state.answers;
	if (fake_probe_state.unicode)
		*unicode = 1;
}

/* One decision through the seam: env strings, a real-terminal flag,
 * the fake adapter, the override strings. The counter resets per call
 * so each check sees only its own probe traffic.
 */
static enum video_mode decide(const char *term, const char *colorterm,
	const char *locale, int real_terminal, const char *force_truecolor,
	const char *force_ascii)
{
	const struct video_env env = {
		.term = term,
		.colorterm = colorterm,
		.locale = locale,
		.force_truecolor = force_truecolor,
		.force_ascii = force_ascii,
	};

	fake_probe_state.called = 0;
	return video_decide(&env, real_terminal, fake_probe);
}

/* The env floor: exactly the ladder the detection tests pinned, driven
 * through the decision. No real terminal here — the probe must not
 * even be asked.
 */
static void test_env_floor(void)
{
	/* Truecolor + UTF-8 → half-blocks. */
	check(decide("xterm-256color", "truecolor", "C.UTF-8", 0, NULL, NULL)
			== VIDEO_MODE_HALFBLOCK,
		"COLORTERM=truecolor selects half-block mode");
	check(decide("xterm-256color", "24bit", "en_US.utf8", 0, NULL, NULL)
			== VIDEO_MODE_HALFBLOCK,
		"COLORTERM=24bit and utf8 locale select half-block mode");
	check(decide("xterm-kitty", NULL, "en_US.UTF-8", 0, NULL, NULL)
			== VIDEO_MODE_HALFBLOCK,
		"kitty's truecolor and UTF-8 locale select half-block mode");

	/* Missing truecolor → the ladder steps down (ticket 08). */
	check(decide("xterm-256color", NULL, "en_US.UTF-8", 0, NULL, NULL)
			== VIDEO_MODE_256,
		"no COLORTERM but a 256color TERM takes the 256 tier");
	check(decide("tmux-256color", NULL, "en_US.UTF-8", 0, NULL, NULL)
			== VIDEO_MODE_256,
		"a tmux-256color pane takes the 256 tier");
	check(decide("xterm-256color", "truecolor", "C", 0, NULL, NULL)
			== VIDEO_MODE_ASCII,
		"non-UTF-8 locale falls back to ASCII mode");
	check(decide("xterm-ghostty", NULL, "en_US.UTF-8", 0, NULL, NULL)
			== VIDEO_MODE_ASCII,
		"a TERM that names neither color depth falls back to ASCII");
	check(decide("linux", NULL, "en_US.UTF-8", 0, NULL, NULL)
			== VIDEO_MODE_ASCII,
		"the plain Linux console falls back to ASCII mode");
	check(decide("vt100", "", NULL, 0, NULL, NULL)
			== VIDEO_MODE_ASCII,
		"an old terminal falls back to ASCII mode");
	check(fake_probe_state.called == 0,
		"no real terminal: the fake probe is never asked");
}

/* The probe half: with a real terminal, an answering adapter upgrades
 * the floor — ASCII → 256 → half-blocks — and only on a yes to the
 * dimension it claims.
 */
static void test_probe_upgrade(void)
{
	/* A truecolor yes lifts ASCII all the way (a Unicode locale). */
	fake_probe_state.answers = (struct video_probe){ 1, 1 };
	fake_probe_state.unicode = 1;
	check(decide("vt100", "", "en_US.UTF-8", 1, NULL, NULL)
			== VIDEO_MODE_HALFBLOCK,
		"a truecolor probe upgrades ASCII to half-blocks");
	check(fake_probe_state.called == 1,
		"the decision asks the probe exactly once");

	/* A Co=256 yes lifts ASCII one step. */
	fake_probe_state.answers =
		(struct video_probe){ VIDEO_PROBE_UNKNOWN, 1 };
	check(decide("vt100", "", "en_US.UTF-8", 1, NULL, NULL)
			== VIDEO_MODE_256,
		"a Co=256 probe upgrades ASCII to the 256 tier");

	/* From the 256 tier only truecolor lifts further. */
	check(decide("xterm-256color", "", "en_US.UTF-8", 1, NULL, NULL)
			== VIDEO_MODE_256,
		"the tier cannot claim itself again");
	fake_probe_state.answers = (struct video_probe){ 1, 1 };
	check(decide("xterm-256color", "", "en_US.UTF-8", 1, NULL, NULL)
			== VIDEO_MODE_HALFBLOCK,
		"a truecolor probe upgrades the 256 tier to half-blocks");

	/* A yes probe cannot beat a non-Unicode locale: the half-block
	 * glyph needs UTF-8, and the adapter may only raise. */
	fake_probe_state.unicode = 0;
	check(decide("xterm-256color", "truecolor", "C", 1, NULL, NULL)
			== VIDEO_MODE_ASCII,
		"a yes probe cannot beat a non-Unicode locale");

	/* The probe's unicode raise counts even when the locale string
	 * is empty (tmux panes: client_utf8 is the honest signal). */
	fake_probe_state.unicode = 1;
	check(decide("xterm-ghostty", NULL, "", 1, NULL, NULL)
			== VIDEO_MODE_HALFBLOCK,
		"the probe's unicode raise upgrades an empty-locale env");
}

/* When the probe runs at all: only with a real terminal, and only when
 * the environment left the decision below half-blocks. And it only
 * ever upgrades — never downgrades a mode the environment proved.
 */
static void test_probe_guards(void)
{
	/* No terminal, no ask: even a canned yes must stay unheard. */
	fake_probe_state.answers = (struct video_probe){ 1, 1 };
	fake_probe_state.unicode = 1;
	check(decide("vt100", "", "en_US.UTF-8", 0, NULL, NULL)
			== VIDEO_MODE_ASCII,
		"with no real terminal a yes probe cannot reach the decision");
	check(fake_probe_state.called == 0,
		"with no real terminal the probe is never called");

	/* The environment already chose half-blocks: asking again would
	 * put query bytes on a wire that does not need them, so the
	 * decision must not.
	 */
	fake_probe_state.answers = (struct video_probe){ 0, 0 };
	fake_probe_state.unicode = 0;
	check(decide("xterm-256color", "truecolor", "C.UTF-8", 1, NULL, NULL)
			== VIDEO_MODE_HALFBLOCK,
		"probes never downgrade half-blocks");
	check(fake_probe_state.called == 0,
		"the probe is never called when the floor is half-blocks");
}

/* The DOOMT_TRUECOLOR/DOOMT_ASCII overrides are decisive, applied
 * before the probe round: a forced answer is final (probes only
 * upgrade, so they could never improve it), and the forcing override
 * short-circuits ahead of the probe — no query bytes and no probe wait
 * on a tty whose answer would be discarded. A value of "0" (or
 * empty/NULL) means "not set" — the documented spelling for unsetting.
 */
static void test_override_decisive(void)
{
	/* The probe answers no; the override forces anyway. */
	fake_probe_state.answers = (struct video_probe){ 0, 0 };
	fake_probe_state.unicode = 0;
	check(decide("vt100", "", "C", 1, "1", NULL)
			== VIDEO_MODE_HALFBLOCK,
		"DOOMT_TRUECOLOR forces half-blocks over a no probe");
	check(fake_probe_state.called == 0,
		"DOOMT_TRUECOLOR short-circuits before the probe is asked");
	check(decide("xterm-256color", "truecolor", "C.UTF-8", 1, NULL, "1")
			== VIDEO_MODE_ASCII,
		"DOOMT_ASCII forces ASCII over a half-block env");
	check(fake_probe_state.called == 0,
		"DOOMT_ASCII short-circuits before the probe is asked");
	/* The discarded round that really used to happen: an ASCII
	 * floor forced to ASCII on a real tty still asked the terminal
	 * first (the answer could never lift the mode past the
	 * override, so the wait bought nothing). */
	check(decide("vt100", "", "en_US.UTF-8", 1, NULL, "1")
			== VIDEO_MODE_ASCII,
		"DOOMT_ASCII forces ASCII over an ASCII floor on a real tty");
	check(fake_probe_state.called == 0,
		"DOOMT_ASCII over an ASCII floor never asks the probe");

	/* A value of "0" is the documented off. */
	check(decide("vt100", "", "C", 1, "0", NULL) == VIDEO_MODE_ASCII,
		"a DOOMT_TRUECOLOR of 0 is not an override");
	check(decide("xterm-256color", "truecolor", "C.UTF-8", 1, "0", "0")
			== VIDEO_MODE_HALFBLOCK,
		"a DOOMT_ASCII of 0 is not an override");
	check(decide("vt100", "", "C", 1, "", NULL) == VIDEO_MODE_ASCII,
		"an empty DOOMT_TRUECOLOR is not an override");
}

/* video_parse_truecolor_reply: the XTGETTCAP reply, in every shape
 * terminals send it, fills each dimension with yes / no / not-an-answer.
 */
static struct video_probe parse_probe_reply(const char *s)
{
	struct video_probe p = VIDEO_PROBE_INIT;

	video_parse_truecolor_reply((const unsigned char *)s, strlen(s), &p);
	return p;
}

static void test_probe_reply_parsing(void)
{
	struct video_probe p;

	/* xterm batches all names into one reply — with the query
	 * ordered RGB;Co;Tc, the known RGB=8 (hex "38") and Co=256 (hex
	 * "323536") are answered before the unknown Tc is echoed. */
	p = parse_probe_reply("\033P1+r524742=38;436f=323536;5463\033\\");
	check(p.truecolor == 1 && p.colors256 == 1,
		"xterm's batched RGB=8 + Co=256 reply claims both tiers");

	/* kitty and foot answer one reply per name. */
	p = parse_probe_reply("\033P1+r524742=38\033\\"
			"\033P1+r436f=323536\033\\"
			"\033P0+r5463\033\\");
	check(p.truecolor == 1 && p.colors256 == 1,
		"per-name replies: RGB=8 wins, an unknown Tc cannot clobber it");
	p = parse_probe_reply("\033P1+r5463=31\033\\");
	check(p.truecolor == 1 && p.colors256 == VIDEO_PROBE_UNKNOWN,
		"a lone Tc=1 reply says truecolor");
	p = parse_probe_reply("\033P1+r436f=323536\033\\");
	check(p.truecolor == VIDEO_PROBE_UNKNOWN && p.colors256 == 1,
		"a lone Co=256 reply claims the 256 tier");

	/* Boolean spelling: a known name without a value (foot). */
	p = parse_probe_reply("\033P1+r524742\033\\");
	check(p.truecolor == 1,
		"a valueless RGB reply says truecolor");

	/* The terminal answered, and said no. */
	p = parse_probe_reply("\033P0+r524742\033\\");
	check(p.truecolor == 0,
		"an unknown-RGB reply answers no");
	p = parse_probe_reply("\033P1+r524742=30\033\\");
	check(p.truecolor == 0 && p.colors256 == VIDEO_PROBE_UNKNOWN,
		"an RGB=0 reply answers no");
	p = parse_probe_reply("\033P1+r436f=38\033\\");
	check(p.colors256 == 0,
		"a Co=8 (8 colors) reply answers no for the tier");

	/* Not an answer at all. */
	p = parse_probe_reply("");
	check(p.truecolor == VIDEO_PROBE_UNKNOWN &&
		p.colors256 == VIDEO_PROBE_UNKNOWN,
		"no bytes are no answer");
	p = parse_probe_reply("some gameplay bytes");
	check(p.truecolor == VIDEO_PROBE_UNKNOWN &&
		p.colors256 == VIDEO_PROBE_UNKNOWN,
		"non-DCS bytes are no answer");
	p = parse_probe_reply("\033P1+r524742=38");
	check(p.truecolor == VIDEO_PROBE_UNKNOWN,
		"an unterminated reply is not parsed yet");

	/* A reply split across two reads parses once joined. */
	p = parse_probe_reply("\033P1+r52");
	check(p.truecolor == VIDEO_PROBE_UNKNOWN,
		"a split reply is no answer until it completes");
	char joined[64];

	strcpy(joined, "\033P1+r52");
	strcat(joined, "4742=38\033\\");
	p = parse_probe_reply(joined);
	check(p.truecolor == 1,
		"the joined split reply says truecolor");

	/* Other replies may share the stream (a cursor report ahead of
	 * the answer): the DCS reply is still found.
	 */
	p = parse_probe_reply("\033[1;1R\033P1+r524742=38\033\\");
	check(p.truecolor == 1,
		"the DCS reply is found among other reply bytes");
}

/* video_256_index: nearest level of the 6x6x6 cube per channel. */
static void test_256_index(void)
{
	check(video_256_index(0xff000000) == 16,
		"cube black is index 16");
	check(video_256_index(0xffffffff) == 231,
		"cube white is index 231");
	check(video_256_index(0xff112233) == 17,
		"a near-black blue maps onto the cube's blue axis");
	check(video_256_index(0xff778899) == 102,
		"a mid slate gray lands in the cube's middle");
	check(video_256_index(0xff445566) == 59,
		"a dark gray-blue maps to level-1 everywhere");
	check(video_256_index(0xffaabbcc) == 146,
		"a light gray-blue maps high with a blue bias");
}

/* video_mode_upgrade is now internal: its cases are covered end-to-end
 * by the decision-ladder tests above (deepening spec, Ticket 1).
 */

/* The renderer's whole output for a frame must be the exact byte stream
 * we specify: cursor-positioned rows, 24-bit SGR, the half-block glyph,
 * and reset+space letterbox margins.
 */
static void test_halfblock_exact_bytes(void)
{
	/* A 2x2 source of known colors (0xAARRGGBB, as doomgeneric draws). */
	static const pixel_t src[4] = {
		0xff112233, 0xff445566, /* top row */
		0xff778899, 0xffaabbcc, /* bottom row */
	};
	struct video_grid grid = { 4, 2, 200 };
	char buf[64 * 1024];

	size_t n = video_render(VIDEO_MODE_HALFBLOCK, &grid,
		src, 2, 2, buf, sizeof buf);

	/* Source aspect 4:3 with 200% cells → 1 cell row tall, 2 cells wide,
	 * centered: x=1, y=0. Cells x=0 and x=3 are letterbox; row 2 is all
	 * letterbox. Top pixel is the foreground, bottom the background of ▀.
	 */
	const char *want =
		"\x1b[1;1H"
		"\x1b[m "
		"\x1b[38;2;17;34;51;48;2;119;136;153m▀"
		"\x1b[38;2;68;85;102;48;2;170;187;204m▀"
		"\x1b[m "
		"\x1b[2;1H"
		"\x1b[m \x1b[m \x1b[m \x1b[m "
		"\x1b[m";

	check(n == strlen(want), "half-block frame length matches the contract");
	check(memcmp(buf, want, strlen(want)) == 0,
		"half-block frame bytes match the contract");
	check(buf[n] == '\0', "half-block frame output is NUL-terminated");
}

/* The 256 tier: the same half-block layout and letterbox, with
 * palette SGRs (38;5/48;5) instead of 24-bit ones.
 */
static void test_256_exact_bytes(void)
{
	static const pixel_t src[4] = {
		0xff112233, 0xff445566, /* top row */
		0xff778899, 0xffaabbcc, /* bottom row */
	};
	struct video_grid grid = { 4, 2, 200 };
	char buf[64 * 1024];

	size_t n = video_render(VIDEO_MODE_256, &grid,
		src, 2, 2, buf, sizeof buf);

	/* Same placement as the truecolor test (x=1, y=0, 2x1 cells);
	 * the indices are the video_256_index results the palette test
	 * pins above.
	 */
	const char *want =
		"\x1b[1;1H"
		"\x1b[m "
		"\x1b[38;5;17;48;5;102m▀"
		"\x1b[38;5;59;48;5;146m▀"
		"\x1b[m "
		"\x1b[2;1H"
		"\x1b[m \x1b[m \x1b[m \x1b[m "
		"\x1b[m";

	check(n == strlen(want), "256-tier frame length matches the contract");
	check(memcmp(buf, want, strlen(want)) == 0,
		"256-tier frame bytes match the contract");
}

/* The ASCII fallback: no color escapes at all, one luminance glyph per
 * cell from the fixed ramp " .:-=+*#%@", spaces for letterbox.
 */
static void test_ascii_exact_bytes(void)
{
	static const pixel_t src[4] = {
		0xff112233, 0xff445566,
		0xff778899, 0xffaabbcc,
	};
	struct video_grid grid = { 4, 2, 200 };
	char buf[64 * 1024];

	size_t n = video_render(VIDEO_MODE_ASCII, &grid,
		src, 2, 2, buf, sizeof buf);

	/* Same placement (x=1, y=0, 2x1 image cells). Sampling the middle
	 * of each cell's pixel column gives src row 1: luminance 132 → '='
	 * (level 4 of 9), 183 → '*' (level 6 of 9).
	 */
	const char *want =
		"\x1b[1;1H"
		" =* "
		"\x1b[2;1H"
		"    ";

	check(n == strlen(want), "ascii frame length matches the contract");
	check(memcmp(buf, want, strlen(want)) == 0,
		"ascii frame bytes match the contract");
}

/* Letterbox placement: aspect-corrected fit for real terminal sizes
 * (source display aspect 4:3, cell aspect passed by the caller).
 */
static void test_place(void)
{
	struct video_grid grid;
	struct video_place p;

	grid = (struct video_grid){ 80, 24, 200 };
	p = video_place(&grid);
	check(p.x == 8 && p.y == 0 && p.cols == 64 && p.rows == 24,
		"80x24 at 200% cells places a 64x24 image at x=8");

	grid = (struct video_grid){ 40, 30, 200 };
	p = video_place(&grid);
	check(p.x == 0 && p.y == 7 && p.cols == 40 && p.rows == 15,
		"40x30 at 200% cells letterboxes vertically");

	grid = (struct video_grid){ 80, 24, 180 };
	p = video_place(&grid);
	check(p.x == 11 && p.y == 0 && p.cols == 57 && p.rows == 24,
		"a narrower cell aspect widens the image");

	grid = (struct video_grid){ 80, 24, 100 };
	p = video_place(&grid);
	check(p.x == 24 && p.y == 0 && p.cols == 32 && p.rows == 24,
		"square cells keep the image narrow");

	grid = (struct video_grid){ 1, 1, 200 };
	p = video_place(&grid);
	check(p.x == 0 && p.y == 0 && p.cols == 1 && p.rows == 1,
		"a 1x1 grid still places a 1x1 image");
}

/* The cell aspect measured from a pty's pixel size is per-cell, not the
 * whole-pty aspect: (ypixel/rows) / (xpixel/cols) * 100.
 */
static void test_cell_aspect(void)
{
	check(video_cell_aspect_pct(640, 384, 80, 24) == 200,
		"an 8x16 pty cell measures 200%");
	check(video_cell_aspect_pct(800, 600, 100, 30) == 250,
		"a taller pty cell measures higher");
	check(video_cell_aspect_pct(0, 384, 80, 24) == 200,
		"no pty pixel size falls back to a typical 200% cell");
	check(video_cell_aspect_pct(640, 0, 0, 24) == 200,
		"degenerate pty values fall back to a typical 200% cell");
}

/* The capacity helper must be a true upper bound: a buffer sized from
 * it never truncates a frame (rendering returns 0 on truncation). The
 * worst case is the all-white frame — every cell emits the longest
 * possible SGR pair.
 */
static void test_capacity(void)
{
	static pixel_t src[640 * 400];
	struct video_grid grid = { 80, 24, 200 };
	char *buf;

	for (unsigned i = 0; i < 640 * 400; i++)
		src[i] = 0xffffffffu; /* worst-case SGR lengths */

	size_t cap = video_render_capacity(&grid);

	buf = malloc(cap);
	check(buf != NULL && video_render(VIDEO_MODE_HALFBLOCK, &grid,
			src, 640, 400, buf, cap) > 0,
		"an all-white frame fits a capacity-sized buffer");

	for (unsigned i = 0; i < 640 * 400; i++)
		src[i] = (pixel_t)(i * 0x9e3779b9u) | 0xff000000u;
	check(video_render(VIDEO_MODE_ASCII, &grid, src, 640, 400,
			buf, cap) > 0,
		"a capacity-sized buffer never truncates an ascii frame");
	check(video_render(VIDEO_MODE_256, &grid, src, 640, 400,
			buf, cap) > 0,
		"a capacity-sized buffer never truncates a 256-tier frame");
	free(buf);
}

/* Output performance: a full frame must render well inside the budget
 * of a 20fps+ game loop (spec). Smoke gate, not a strict limit: 100
 * frames of 640x400 → 80x24 in under 3s (~30ms/frame).
 */
static void test_perf(void)
{
	static pixel_t src[640 * 400];
	struct video_grid grid = { 80, 24, 200 };
	char *buf = malloc(video_render_capacity(&grid));
	struct timespec t0, t1;
	unsigned seed = 0x12345678u;
	double ms;

	if (!buf) {
		check(0, "perf test buffer allocated");
		return;
	}
	check(1, "perf test buffer allocated");

	for (unsigned i = 0; i < 640 * 400; i++) {
		seed = seed * 1103515245u + 12345u;
		src[i] = 0xff000000u | (seed >> 8);
	}

	clock_gettime(CLOCK_MONOTONIC, &t0);
	for (int f = 0; f < 100; f++) {
		src[(unsigned)f * 2579u] = (pixel_t)(seed += 7) | 0xff000000u;
		video_render(VIDEO_MODE_HALFBLOCK, &grid, src, 640, 400,
			buf, video_render_capacity(&grid));
	}
	clock_gettime(CLOCK_MONOTONIC, &t1);

	ms = (double)(t1.tv_sec - t0.tv_sec) * 1000.0 +
		(double)(t1.tv_nsec - t0.tv_nsec) / 1000000.0;
	check(ms < 3000.0, "100 full frames render in under 3s (benchmark smoke)");
	free(buf);
}

int main(void)
{
	test_env_floor();
	test_probe_upgrade();
	test_probe_guards();
	test_override_decisive();
	test_probe_reply_parsing();
	test_256_index();
	test_halfblock_exact_bytes();
	test_256_exact_bytes();
	test_ascii_exact_bytes();
	test_place();
	test_cell_aspect();
	test_capacity();
	test_perf();


	if (fails > 0)
		printf("# %d test(s) failed (%d passed)\n", fails, passes);
	else
		printf("# all tests passed (%d)\n", passes);
	return fails == 0 ? 0 : 1;
}
