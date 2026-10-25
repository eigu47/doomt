/* videotest.c — Seam 1 contract tests for the pure video module
 * (framebuffer in → escape-sequence byte stream out; spec, Testing
 * Decisions). No terminal, no WAD, no audio device needed.
 *
 * Style matches tests/run.sh: TAP-ish `ok - <name>` lines, nonzero exit
 * on failure. `make build/videotest` compiles it against the same
 * engine headers the backend uses.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "video.h"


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

/* video_detect_mode(term, colorterm, locale): which rendering mode the
 * terminal gets, decided purely from its environment.
 */
static void test_mode_detection(void)
{
	/* Truecolor + UTF-8 → half-blocks. */
	check(video_detect_mode("xterm-256color", "truecolor", "C.UTF-8")
			== VIDEO_MODE_HALFBLOCK,
		"COLORTERM=truecolor selects half-block mode");
	check(video_detect_mode("xterm-256color", "24bit", "en_US.utf8")
			== VIDEO_MODE_HALFBLOCK,
		"COLORTERM=24bit and utf8 locale select half-block mode");
	check(video_detect_mode("xterm-kitty", NULL, "en_US.UTF-8")
			== VIDEO_MODE_HALFBLOCK,
		"kitty's truecolor and UTF-8 locale select half-block mode");

	/* Missing one capability → ASCII fallback. */
	check(video_detect_mode("xterm-256color", NULL, "en_US.UTF-8")
			== VIDEO_MODE_ASCII,
		"no COLORTERM falls back to ASCII mode");
	check(video_detect_mode("xterm-256color", "truecolor", "C")
			== VIDEO_MODE_ASCII,
		"non-UTF-8 locale falls back to ASCII mode");
	check(video_detect_mode("linux", NULL, "en_US.UTF-8")
			== VIDEO_MODE_ASCII,
		"the plain Linux console falls back to ASCII mode");
	check(video_detect_mode("vt100", "", NULL)
			== VIDEO_MODE_ASCII,
		"an old terminal falls back to ASCII mode");
}

/* video_locale_unicode: the half of the decision the environment can
 * carry on its own.
 */
static void test_locale_unicode(void)
{
	check(video_locale_unicode("C.UTF-8") == 1,
		"a C.UTF-8 locale is Unicode");
	check(video_locale_unicode("en_US.utf8") == 1,
		"a lowercase .utf8 locale is Unicode");
	check(video_locale_unicode("en_US.UTF-8") == 1,
		"an uppercase locale is Unicode");
	check(video_locale_unicode("C") == 0,
		"a plain C locale is not Unicode");
	check(video_locale_unicode("") == 0,
		"an empty locale is not Unicode");
	check(video_locale_unicode(NULL) == 0,
		"a missing locale is not Unicode");
}

/* video_parse_truecolor_reply: the XTGETTCAP reply, in every shape
 * terminals send it, says yes / no / not-an-answer.
 */
static int parse_probe_reply(const char *s)
{
	return video_parse_truecolor_reply((const unsigned char *)s,
		strlen(s));
}

static void test_probe_reply_parsing(void)
{
	/* xterm batches all names into one reply: RGB=8 (hex "38"),
	 * then the unknown Tc echoed without a value. */
	check(parse_probe_reply("\033P1+r524742=38;5463\033\\") == 1,
		"xterm's batched RGB=8 reply says truecolor");

	/* kitty and foot answer one reply per name. */
	check(parse_probe_reply("\033P1+r524742=38\033\\"
			"\033P1+r5463=31\033\\") == 1,
		"separate RGB and Tc replies say truecolor");
	check(parse_probe_reply("\033P1+r5463=31\033\\") == 1,
		"a lone Tc=1 reply says truecolor");

	/* Boolean spelling: a known name without a value (foot). */
	check(parse_probe_reply("\033P1+r524742\033\\") == 1,
		"a valueless RGB reply says truecolor");

	/* The terminal answered, and said no. */
	check(parse_probe_reply("\033P0+r524742\033\\") == 0,
		"an unknown-RGB reply answers no");
	check(parse_probe_reply("\033P1+r524742=30\033\\") == 0,
		"an RGB=0 reply answers no");
	check(parse_probe_reply("\033P1+r436f=323536\033\\") == 0,
		"a reply about another cap answers no");

	/* Not an answer at all. */
	check(parse_probe_reply("") == VIDEO_PROBE_UNKNOWN,
		"no bytes are no answer");
	check(parse_probe_reply("some gameplay bytes") == VIDEO_PROBE_UNKNOWN,
		"non-DCS bytes are no answer");
	check(parse_probe_reply("\033P1+r524742=38") == VIDEO_PROBE_UNKNOWN,
		"an unterminated reply is not parsed yet");

	/* A reply split across two reads parses once joined. */
	check(parse_probe_reply("\033P1+r52") == VIDEO_PROBE_UNKNOWN,
		"a split reply is no answer until it completes");
	char joined[64];

	strcpy(joined, "\033P1+r52");
	strcat(joined, "4742=38\033\\");
	check(parse_probe_reply(joined) == 1,
		"the joined split reply says truecolor");

	/* Other replies may share the stream (a cursor report ahead of
	 * the answer): the DCS reply is still found.
	 */
	check(parse_probe_reply("\033[1;1R\033P1+r524742=38\033\\") == 1,
		"the DCS reply is found among other reply bytes");
}

/* video_mode_upgrade: probes lift an env-detected ASCII mode to
 * half-blocks, and only on a yes to both halves.
 */
static void test_mode_upgrade(void)
{
	check(video_mode_upgrade(VIDEO_MODE_ASCII, 1, 1)
			== VIDEO_MODE_HALFBLOCK,
		"a yes probe upgrades ASCII to half-blocks");
	check(video_mode_upgrade(VIDEO_MODE_ASCII, 1, 0)
			== VIDEO_MODE_ASCII,
		"a yes probe cannot beat a non-Unicode locale");
	check(video_mode_upgrade(VIDEO_MODE_ASCII, 0, 1)
			== VIDEO_MODE_ASCII,
		"an answered-no probe keeps ASCII");
	check(video_mode_upgrade(VIDEO_MODE_ASCII, VIDEO_PROBE_UNKNOWN, 1)
			== VIDEO_MODE_ASCII,
		"an unknown probe keeps ASCII");
	check(video_mode_upgrade(VIDEO_MODE_HALFBLOCK, 0, 0)
			== VIDEO_MODE_HALFBLOCK,
		"probes never downgrade half-blocks");
}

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
	test_mode_detection();
	test_locale_unicode();
	test_probe_reply_parsing();
	test_mode_upgrade();
	test_halfblock_exact_bytes();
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
