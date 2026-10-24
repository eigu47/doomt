/* main.c — doomt entry point.
 *
 * Parses the doomt-level flags (these are ours, not the engine's), then
 * hands control and all remaining arguments to the doomgeneric engine,
 * whose D_DoomMain runs the game loop and calls back into this backend
 * through the DG_ contract (backend.c).
 */

#include <stdio.h>
#include <string.h>

#include "doomgeneric.h"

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
	fprintf(out, "  --version    print the version and exit\n");
	fprintf(out, "  --help       show this help and exit\n");
	fprintf(out, "\n");
	fprintf(out, "Engine flags:\n");
	fprintf(out, "  Any other arguments are passed straight to the Doom engine.\n");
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
	}

	doomgeneric_Create(argc, argv);
	return 0;
}
