/* main.c — doomt entry point.
 *
 * Parses the doomt-level flags (these are ours, not the engine's),
 * shows the controls screen at first launch, then hands control and
 * all remaining arguments to the doomgeneric engine, whose D_DoomMain
 * sets the game up and calls back into this backend through the DG_
 * contract (backend.c). When D_DoomMain returns, this loop keeps it
 * running at vanilla's 35 fps until the player quits.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "backend.h"
#include "doomgeneric.h"
#include "loop.h"
#include "quit.h"
#include "video.h"
#include "wad.h"

#ifndef DOOMT_VERSION
#define DOOMT_VERSION "unknown"
#endif

#ifndef ENGINE_PIN
#define ENGINE_PIN "unknown"
#endif

/* doomt's own flag for disabling music; it becomes the engine's
 * -nomusic in the argv we build (and the literal is shared between
 * the parse loop and the argv builder below).
 */
#define DOOMT_FLAG_NO_MUSIC "--no-music"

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
	fprintf(out, "  --controls      show the controls screen and exit\n");
	fprintf(out, "  --no-music      disable OPL music (sound effects stay on)\n");
	fprintf(out, "\n");
	fprintf(out, "Engine flags:\n");
	fprintf(out, "  Any other arguments are passed straight to the Doom engine.\n");
	fprintf(out, "\n");
	fprintf(out, "Environment:\n");
	fprintf(out, "  DOOMT_NOAUDIO=1    run without an audio device (silent)\n");
	fprintf(out, "  DOOMT_TRUECOLOR=1  force the truecolor half-block render\n");
	fprintf(out, "                     (override the detection when it cannot\n");
	fprintf(out, "                     see your terminal — old tmux, for example)\n");
	fprintf(out, "  DOOMT_ASCII=1      force the plain-ASCII render\n");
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
	/* The same Mode decision the game makes (deepening spec,
	 * Ticket 1): under the test runner there is no tty, so the
	 * probe stays silent and the env floor stands.
	 */
	video_output *vo = backend_video_open(backend_decide_mode(), 0);

	if (!vo) {
		fprintf(stderr, "doomt: out of memory sizing the frame buffer\n");
		return 1;
	}
	paint_test_pattern();
	/* One call renders and writes (deepening spec, Ticket 2): no
	 * field access, no render/write steps here.
	 */
	if (backend_video_frame(vo, pattern, PATTERN_W, PATTERN_H) != 0) {
		backend_video_close(vo);
		fprintf(stderr, "doomt: frame did not fit the render buffer\n");
		return 1;
	}
	backend_video_close(vo);
	return 0;
}

/* --- The controls screen ------------------------------------------------------
 *
 * Shown at first launch (story 23): plain terminal text in cooked mode,
 * before the engine starts, waiting on Enter. "First launch" is a marker
 * file in the game's data directory (the same directory the installer
 * uses, spec: WAD handling); if the marker cannot be written the screen
 * simply shows again next time rather than blocking play.
 */

static void doomt_data_dir(char *out, size_t cap)
{
	const char *xdg = getenv("XDG_DATA_HOME");
	const char *home = getenv("HOME");

	if (xdg && *xdg)
		snprintf(out, cap, "%s/doomt", xdg);
	else if (home && *home)
		snprintf(out, cap, "%s/.local/share/doomt", home);
	else
		out[0] = '\0';
}

/* mkdir -p for the data directory (best effort). */
static void mkdirs_for(const char *path)
{
	char buf[512];
	size_t len = strlen(path);

	if (len >= sizeof(buf))
		return;
	memcpy(buf, path, len + 1);
	for (char *p = buf + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			(void)mkdir(buf, 0755);
			*p = '/';
		}
	}
	(void)mkdir(buf, 0755);
}

static void print_controls(void)
{
	printf("doomt — the real Doom, in your terminal\n");
	printf("\n");
	printf("  Move forward / back     W / S          (or Up / Down arrows)\n");
	printf("  Strafe left / right     A / D\n");
	printf("  Turn                    Left / Right arrows\n");
	printf("  Fire                    Space or Ctrl\n");
	printf("  Use / open              E\n");
	printf("  Run                     Shift\n");
	printf("  Switch weapon           1 - 7\n");
	printf("  Menu                    Esc\n");
	printf("  Quit                    Esc, then Quit, then y   (or Ctrl-C)\n");
	printf("\n");
	printf("Press Enter to play...\n");
	fflush(stdout);
}

static void wait_for_enter(void)
{
	int c;

	/* Cooked mode: a line ends with Enter. EOF also proceeds. */
	while ((c = getchar()) != '\n')
		if (c == EOF)
			return;
}

static void show_controls_screen(void)
{
	print_controls();
	wait_for_enter();
}

static void maybe_show_first_launch_controls(void)
{
	char dir[512];
	char path[512];
	struct stat st;

	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
		return;

	doomt_data_dir(dir, sizeof(dir));
	if (!dir[0])
		return;
	snprintf(path, sizeof(path), "%s/controls-shown", dir);
	if (stat(path, &st) == 0)
		return; /* already seen it */

	show_controls_screen();

	mkdirs_for(dir);
	FILE *f = fopen(path, "w");

	if (f)
		fclose(f);
}

/* --- The main loop ------------------------------------------------------------ */

static void loop_frame(void *ud)
{
	(void)ud;
	doomgeneric_Tick();
}

static int loop_quit(void *ud)
{
	(void)ud;
	/* The one quit flag (deepening spec, Ticket 1): signal, Ctrl-C
	 * in the key stream, or the engine's menu quit — whichever
	 * asked first.
	 */
	return quit_pending();
}

static uint32_t loop_now(void *ud)
{
	(void)ud;
	return DG_GetTicksMs();
}

static void loop_sleep(void *ud, uint32_t ms)
{
	(void)ud;
	DG_SleepMs(ms);
}

/* --- WAD resolution (ticket 04) ---------------------------------------------- */

/* An explicit -iwad passes through untouched; the engine owns it
 * (and its error messages) in that case. Case-insensitive, matching
 * the engine's own parm lookup, so -IWAD doesn't get shadowed by an
 * injected flag.
 */
static int user_gave_iwad(int argc, char **argv)
{
	for (int i = 1; i < argc; i++)
		if (strcasecmp(argv[i], "-iwad") == 0)
			return 1;
	return 0;
}

/* Build the engine's argv: doomt's own flags become engine flags
 * (--no-music is the engine's -nomusic), the located WAD rides as
 * -iwad, and the user's own flags pass through untouched.
 */
static char **build_game_argv(int argc, char **argv, int no_music,
	const char *iwad_path, int *out_argc)
{
	int extra = (no_music ? 1 : 0) + (iwad_path ? 2 : 0);
	char **game_argv = malloc((size_t)(argc + extra) * sizeof(char *));
	int n = 0;

	if (!game_argv)
		return NULL;

	game_argv[n++] = argv[0];
	if (no_music)
		game_argv[n++] = (char *)"-nomusic";
	if (iwad_path) {
		char *path = strdup(iwad_path);

		if (!path) {
			free(game_argv);
			return NULL;
		}
		game_argv[n++] = (char *)"-iwad";
		game_argv[n++] = path;
	}
	for (int i = 1; i < argc; i++)
		if (strcmp(argv[i], DOOMT_FLAG_NO_MUSIC) != 0)
			game_argv[n++] = argv[i];
	*out_argc = n;
	return game_argv;
}

static int run_game(int argc, char **argv, int no_music)
{
	char data_dir[512];
	char wadpath[512];
	char err[1024];
	char **game_argv;
	int game_argc;
	const char *iwad_path = NULL;
	struct wad_search search;

	if (user_gave_iwad(argc, argv)) {
		/* The engine owns -iwad (and its error messages). */
		game_argv = build_game_argv(argc, argv, no_music, NULL,
			&game_argc);
	} else {
		doomt_data_dir(data_dir, sizeof(data_dir));
		search.data_dir = data_dir;
		search.doomwaddir = getenv("DOOMWADDIR");
		search.cwd = ".";
		int rc = wad_locate(&search, wadpath, sizeof(wadpath),
			err, sizeof(err));
		if (rc != WAD_FOUND) {
			/* The locator's message names the file, where it
			 * was looked for, and the fix (spec story 12);
			 * printed in cooked mode, before the terminal
			 * is touched.
			 */
			fprintf(stderr, "doomt: %s\n", err);
			return 1;
		}
		/* Hand the engine the chosen WAD as -iwad. */
		iwad_path = wadpath;
		game_argv = build_game_argv(argc, argv, no_music, wadpath,
			&game_argc);
	}
	if (!game_argv) {
		fprintf(stderr, "doomt: out of memory\n");
		return 1;
	}
	doomgeneric_Create(game_argc, game_argv);

	const struct loop_config cfg = {
		NULL, loop_frame, loop_quit, loop_now, loop_sleep
	};
	loop_run(&cfg);

	return 0;
}

int main(int argc, char **argv)
{
	int no_music = 0;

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
		if (strcmp(argv[i], "--controls") == 0) {
			print_controls();
			return 0;
		}
		if (strcmp(argv[i], DOOMT_FLAG_NO_MUSIC) == 0) {
			no_music = 1;
		}
	}

	maybe_show_first_launch_controls();

	return run_game(argc, argv, no_music);
}
