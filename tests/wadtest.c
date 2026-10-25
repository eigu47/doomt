/* wadtest.c — the WAD locator's contract tests (spec, Seam 1).
 *
 * The locator's inputs are injected paths, so each check builds its
 * own tree of directories and synthetic WAD files (real bytes: a WAD
 * header plus a directory block) and asserts the search order, the
 * chosen path, and the exact failure behavior: NOT_FOUND with the
 * full where-we-looked message, INVALID naming the corrupt file.
 *
 * Style matches tests/videotest.c / tests/inputtest.c.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "wad.h"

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

/* --- Synthetic WAD files ----------------------------------------------------
 *
 * A real IWAD is exactly: "IWAD" magic, a little-endian int32 lump
 * count, an int32 directory offset, then the 16-byte-per-lump
 * directory. Writing those bytes gives the validation checks an
 * independent source of truth (the 1993 format spec), not a mirror
 * of the code under test.
 */

static void write_wad(const char *dir, const char *name, int numlumps)
{
	char path[512];
	unsigned char header[12];
	unsigned char entry[16];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	memset(header, 0, sizeof(header));
	memcpy(header, "IWAD", 4);
	header[4] = (unsigned char)(numlumps & 0xff);
	header[5] = (unsigned char)((numlumps >> 8) & 0xff);
	header[6] = (unsigned char)((numlumps >> 16) & 0xff);
	header[7] = (unsigned char)((numlumps >> 24) & 0xff);
	/* directory right after the header */
	header[8] = 12;

	f = fopen(path, "wb");
	if (!f) {
		fprintf(stderr, "wadtest: cannot write %s: %s\n", path,
			strerror(errno));
		exit(1);
	}
	fwrite(header, 1, sizeof(header), f);
	memset(entry, 0, sizeof(entry));
	for (int i = 0; i < numlumps; i++)
		fwrite(entry, 1, sizeof(entry), f);
	fclose(f);
}

static void write_bytes(const char *dir, const char *name,
	const void *bytes, size_t len)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	f = fopen(path, "wb");
	if (!f) {
		fprintf(stderr, "wadtest: cannot write %s: %s\n", path,
			strerror(errno));
		exit(1);
	}
	if (len)
		fwrite(bytes, 1, len, f);
	fclose(f);
}

/* A scratch tree: build/wadtest.XXXX with named subdirectories. */
static char root[1024];

static const char *scratch(void)
{
	const char *base = getenv("TMPDIR");

	if (!base || !*base)
		base = "/tmp";
	snprintf(root, sizeof(root), "%s/doomt-wadtest-XXXXXX", base);
	if (!mkdtemp(root)) {
		fprintf(stderr, "wadtest: cannot make a scratch dir: %s\n",
			strerror(errno));
		exit(1);
	}
	return root;
}

static char subpath[2048];

static const char *sub(const char *name)
{
	snprintf(subpath, sizeof(subpath), "%s/%s", root, name);
	mkdir(subpath, 0755);
	/* Each caller keeps its own path; strdup because the shared
	 * subpath buffer would be clobbered by the next call. */
	return strdup(subpath);
}

/* --- Checks ------------------------------------------------------------------ */

static void test_found_in_data_dir(void)
{
	const char *data = sub("data1");
	struct wad_search s;
	char out[512];
	char err[1024];
	char want[512];

	write_wad(data, "doom1.wad", 4);
	memset(&s, 0, sizeof(s));
	s.data_dir = data;
	s.cwd = sub("empty1");

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_FOUND, "locate: WAD in the data dir is found");
	snprintf(want, sizeof(want), "%s/doom1.wad", data);
	check(strcmp(out, want) == 0, "locate: the data-dir WAD is the one chosen");
}

static void test_doomwaddir_wins(void)
{
	const char *data = sub("data2");
	const char *own = sub("collection2");
	struct wad_search s;
	char out[512];
	char err[1024];
	char want[512];

	write_wad(data, "doom1.wad", 4);
	write_wad(own, "doom.wad", 9);
	memset(&s, 0, sizeof(s));
	s.data_dir = data;
	s.doomwaddir = own;
	s.cwd = sub("empty2");

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_FOUND, "locate: DOOMWADDIR collection is found");
	snprintf(want, sizeof(want), "%s/doom.wad", own);
	check(strcmp(out, want) == 0,
		"locate: a set DOOMWADDIR beats the data dir (story 10)");
}

static void test_doomwaddir_file(void)
{
	const char *data = sub("data3");
	const char *own = sub("collection3");
	struct wad_search s;
	char out[512];
	char err[1024];
	char want[512];

	write_wad(own, "doom2.wad", 4);
	memset(&s, 0, sizeof(s));
	s.data_dir = data;
	/* DOOMWADDIR may name a WAD file itself (the engine's DirIsFile
	 * special case) */
	snprintf(want, sizeof(want), "%s/doom2.wad", own);
	s.doomwaddir = want;
	s.cwd = sub("empty3");

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_FOUND, "locate: DOOMWADDIR naming a WAD file works");
	check(strcmp(out, want) == 0, "locate: that exact file is chosen");
}

static void test_cwd_fallback(void)
{
	const char *data = sub("data4");
	const char *here = sub("here4");
	struct wad_search s;
	char out[512];
	char err[1024];
	char want[512];

	write_wad(here, "doom1.wad", 4);
	memset(&s, 0, sizeof(s));
	s.data_dir = data; /* exists, but empty */
	s.cwd = here;

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_FOUND, "locate: the engine-default dir is the last stage");
	snprintf(want, sizeof(want), "%s/doom1.wad", here);
	check(strcmp(out, want) == 0, "locate: the cwd WAD is chosen");
}

static void test_not_found_message(void)
{
	const char *data = sub("data5");
	const char *own = sub("collection5");
	struct wad_search s;
	char out[512];
	char err[1024];

	memset(&s, 0, sizeof(s));
	s.data_dir = data;
	s.doomwaddir = own;
	s.cwd = sub("empty5");

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_NOT_FOUND, "locate: nothing anywhere is NOT_FOUND");
	check(strstr(err, "doom1.wad") != NULL,
		"missing-WAD message names the shareware WAD");
	check(strstr(err, data) != NULL,
		"missing-WAD message lists where the data dir was looked");
	check(strstr(err, "DOOMWADDIR") != NULL,
		"missing-WAD message names DOOMWADDIR");
	check(strstr(err, "-iwad") != NULL,
		"missing-WAD message explains the -iwad escape hatch");
	check(strstr(err, "install") != NULL,
		"missing-WAD message points at the installer's download");
}

static void test_bad_magic(void)
{
	const char *data = sub("data6");
	struct wad_search s;
	char out[512];
	char err[1024];
	char want[512];

	/* A corrupt file: wrong magic in the data dir. */
	write_bytes(data, "doom1.wad", "PWAD\x01\x02\x03\x04", 8);
	memset(&s, 0, sizeof(s));
	s.data_dir = data;
	s.cwd = sub("empty6");

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_INVALID, "locate: wrong magic is INVALID");
	snprintf(want, sizeof(want), "%s/doom1.wad", data);
	check(strstr(err, want) != NULL, "invalid-WAD message names the file");
	check(strstr(err, "IWAD") != NULL,
		"invalid-WAD message states the expected state");
	check(strstr(err, "-iwad") != NULL,
		"invalid-WAD message says how to fix it (story 12)");
}

static void test_truncated_wad(void)
{
	const char *data = sub("data7");
	struct wad_search s;
	char out[512];
	char err[1024];

	/* Valid magic + count, but the directory claims to sit past the
	 * end of the file — the truncated-download shape. */
	write_bytes(data, "doom1.wad",
		"IWAD\x0a\x00\x00\x00\xff\xff\xff\x00", 12);
	memset(&s, 0, sizeof(s));
	s.data_dir = data;
	s.cwd = sub("empty7");

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_INVALID, "locate: a truncated WAD is caught early");
	check(strstr(err, "truncated") != NULL || strstr(err, "directory") != NULL,
		"truncated-WAD message says what is wrong with it");
}

static void test_empty_file(void)
{
	const char *data = sub("data8");
	struct wad_search s;
	char out[512];
	char err[1024];

	write_bytes(data, "doom1.wad", "", 0);
	memset(&s, 0, sizeof(s));
	s.data_dir = data;
	s.cwd = sub("empty8");

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_INVALID, "locate: an empty WAD file is caught early");
}

static void test_validate_unit(void)
{
	const char *data = sub("data9");
	char path[512];
	char err[1024];

	write_wad(data, "doom1.wad", 4);
	snprintf(path, sizeof(path), "%s/doom1.wad", data);
	check(wad_validate(path, err, sizeof(err)) == 0,
		"validate: a synthetic real-format WAD passes");

	/* A PWAD (modification) is not an IWAD. */
	write_bytes(data, "pwad.wad", "PWAD\x01\x02\x03\x04", 8);
	snprintf(path, sizeof(path), "%s/pwad.wad", data);
	check(wad_validate(path, err, sizeof(err)) != 0,
		"validate: a PWAD is not an IWAD");
	check(strstr(err, path) != NULL, "validate: rejection names the file");

	snprintf(path, sizeof(path), "%s/absent.wad", data);
	check(wad_validate(path, err, sizeof(err)) != 0,
		"validate: a missing file is rejected");
}

static void test_name_precedence_within_a_dir(void)
{
	const char *data = sub("data10");
	const char *here = sub("here10");
	struct wad_search s;
	char out[512];
	char err[1024];
	char want[512];

	/* Two IWADs in one dir: the engine's own table order decides
	 * (doom2.wad sorts before doom1.wad in d_iwad.c). */
	write_wad(data, "doom1.wad", 4);
	write_wad(data, "doom2.wad", 4);
	memset(&s, 0, sizeof(s));
	s.data_dir = data;
	s.cwd = here;

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_FOUND, "locate: two WADs in one dir still finds one");
	snprintf(want, sizeof(want), "%s/doom2.wad", data);
	check(strcmp(out, want) == 0,
		"locate: name precedence matches the engine's table order");
}

static void test_missing_stage_dirs_are_skipped(void)
{
	const char *root2 = sub("gone11");
	struct wad_search s;
	char out[512];
	char err[1024];
	char path[512];

	/* Stages may name directories that do not exist (no installer
	 * ran yet): skip them, no crash. */
	memset(&s, 0, sizeof(s));
	snprintf(path, sizeof(path), "%s/nope", root2);
	s.data_dir = path;
	s.doomwaddir = path;
	s.cwd = sub("empty11");

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_NOT_FOUND, "locate: absent stage dirs are skipped, not fatal");
}

static void test_long_paths_do_not_underflow(void)
{
	/* A stage whose display line is longer than the message
	 * builder's scratch buffer must truncate, never underflow the
	 * remaining-capacity arithmetic and write past it. */
	struct wad_search s;
	char out[512];
	char err[1024];
	static char huge[2048];

	memset(huge, 'x', sizeof(huge) - 1);
	huge[sizeof(huge) - 1] = '\0';
	memset(&s, 0, sizeof(s));
	s.doomwaddir = huge;
	s.data_dir = huge;
	s.cwd = huge;

	int rc = wad_locate(&s, out, sizeof(out), err, sizeof(err));

	check(rc == WAD_NOT_FOUND,
		"locate: over-long stage paths still produce NOT_FOUND");
	check(strstr(err, "no WAD file found") != NULL,
		"locate: the message survives over-long paths");
	check(err[sizeof(err) - 1] == '\0',
		"locate: the error buffer stays NUL-terminated");
}

int main(void)
{
	scratch();

	test_found_in_data_dir();
	test_doomwaddir_wins();
	test_doomwaddir_file();
	test_cwd_fallback();
	test_not_found_message();
	test_bad_magic();
	test_truncated_wad();
	test_empty_file();
	test_validate_unit();
	test_name_precedence_within_a_dir();
	test_missing_stage_dirs_are_skipped();
	test_long_paths_do_not_underflow();

	printf("\n");
	if (fails) {
		printf("%d test(s) failed (%d passed)\n", fails, passes);
		return 1;
	}
	printf("all tests passed (%d)\n", passes);
	return 0;
}
