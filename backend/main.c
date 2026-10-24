/* main.c — doomt entry point.
 *
 * Parses the doomt-level flags (these are ours, not the engine's), then
 * hands control and all remaining arguments to the doomgeneric engine,
 * whose D_DoomMain runs the game loop and calls back into this backend
 * through the DG_ contract (backend.c).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backend.h"
#include "doomgeneric.h"
#include "video.h"

#ifndef DOOMT_VERSION
#define DOOMT_VERSION "unknown"
#endif

#ifndef ENGINE_PIN
#define ENGINE_PIN "unknown"
#endif

static void print_version(void)
{
	printf("doomt " DOOMT_VERSION "\n");
	printf("Engine pin: " ENGINE_PIN "\n");
}

static void print_usage(FILE *out)
{
	fprintf(out, "doomt %s — the real Doom engine, in your terminal\n", DOOMT_VERSION);
	fprintf(out, "\n");
	fprintf(out, "Usage: doomt [flags] [engine flags]\n");
	fprintf(out, "\n");
	fprintf(out, "doomt flags:\n");
	fprintf(out, "  --version       print the version and exit\n");
	fprintf(out, "  --help          show this help and exit\n");
	fprintf(out, "  --test-pattern  fill the terminal with a rendered test pattern and exit\n");
	fprintf(out, "\n");
	fprintf(out, "Engine flags:\n");
	fprintf(out, "  Any other arguments are passed straight to the Doom engine.\n");
}

/* The test-pattern demo: paint a synthetic framebuffer (the engine is
 * not started), render it at the terminal's size, write the bytes.
 */
#define PATTERN_W 640
#define PATTERN_H 400

static pixel_t pattern[PATTERN_W * PATTERN_H];

static void paint_test_pattern(void)
{
	for (int y = 0; y < PATTERN_H; y++) {
		for (int x = 0; x < PATTERN_W; x++) {
			if (x == 0 || x == PATTERN_W - 1 ||
				y == 0 || y == PATTERN_H - 1)
				pattern[y * PATTERN_W + x] = 0xffffffff;
			else if (y < PATTERN_H / 2)
				pattern[y * PATTERN_W + x] = 0xffff0000;
			else
				pattern[y * PATTERN_W + x] = 0xff0000ff;
		}
	}
}

static int run_test_pattern(void)
{
	struct video_output vo;

	if (backend_video_open(&vo) != 0) {
		fprintf(stderr, "doomt: out of memory sizing the frame buffer\n");
		return 1;
	}
	paint_test_pattern();
	size_t n = video_render(vo.mode, &vo.grid, pattern, PATTERN_W,
		PATTERN_H, vo.buf, vo.cap);
	if (n == 0) {
		backend_video_close(&vo);
		fprintf(stderr, "doomt: frame did not fit the render buffer\n");
		return 1;
	}
	fwrite(vo.buf, 1, n, stdout);
	backend_video_close(&vo);
	return 0;
}

int main(int argc, char **argv)
{
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--version") == 0) {
			print_version();
			return 0;
		}
		if (strcmp(argv[i], "--help") == 0) {
			print_usage(stdout);
			return 0;
		}
		if (strcmp(argv[i], "--test-pattern") == 0) {
			return run_test_pattern();
		}
	}

	doomgeneric_Create(argc, argv);
	return 0;
}
