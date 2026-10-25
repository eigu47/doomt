/* wad.c — the pure WAD locator.
 *
 * Search order (spec, WAD handling; ticket 04): a set DOOMWADDIR wins
 * — an explicit pointer at a WAD collection is user intent and must
 * not be shadowed by the auto-downloaded shareware WAD (story 10) —
 * then the per-user data dir the installer fills, then the engine's
 * default dir ("."). Within a dir, the known Doom IWAD names are
 * tried in the engine's own d_iwad.c table order, so what we pick
 * matches what the engine would pick given the same directory.
 *
 * The first existing candidate is validated on the spot (magic, lump
 * count, directory inside the file): a corrupt or truncated file is
 * reported with its full path and the fix instead of an engine crash
 * mid-parse (story 12). If nothing exists, the NOT_FOUND message
 * names the shareware WAD the installer fetches, every stage we
 * looked at, and each way to supply a WAD.
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "wad.h"

/* The Doom-family IWAD names, in the engine's d_iwad.c table order
 * (heretic/hexen/strife are outside the engine's IWAD_MASK_DOOM, so
 * they are not ours to pick).
 */
static const char *const iwad_names[] = {
	"doom2.wad",
	"plutonia.wad",
	"tnt.wad",
	"doom.wad",
	"doom1.wad",
	"chex.wad",
	"hacx.wad",
	"freedm.wad",
	"freedoom2.wad",
	"freedoom1.wad",
};

#define NUM_IWAD_NAMES (int)(sizeof(iwad_names) / sizeof(iwad_names[0]))
#define SHAREWARE_WAD "doom1.wad"

static int nonempty(const char *s)
{
	return s && *s;
}

static int is_file(const char *path)
{
	struct stat st;

	return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* The WAD header: magic, little-endian int32 numlumps at 4,
 * int32 directory offset at 8. The directory holds 16 bytes per
 * lump, so a usable file contains it: 12 <= infotableofs, and
 * infotableofs + numlumps*16 <= size.
 */
static int read_header(const char *path, unsigned char h[12],
	long *size_out)
{
	FILE *f = fopen(path, "rb");
	long size;

	if (!f)
		return -1;
	if (fread(h, 1, 12, f) != 12) {
		fclose(f);
		return -1;
	}
	if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0) {
		fclose(f);
		return -1;
	}
	fclose(f);
	*size_out = size;
	return 0;
}

static int le32(const unsigned char *p)
{
	return (int)((unsigned)p[0] | ((unsigned)p[1] << 8) |
		((unsigned)p[2] << 16) | ((unsigned)p[3] << 24));
}

int wad_validate(const char *path, char *err, size_t errcap)
{
	unsigned char h[12];
	long size;

	if (!is_file(path)) {
		snprintf(err, errcap, "%s: not a readable file", path);
		return 1;
	}
	if (read_header(path, h, &size) != 0) {
		snprintf(err, errcap,
			"%s: too small to be a WAD (a usable IWAD starts with "
			"a 12-byte header)", path);
		return 1;
	}
	if (memcmp(h, "IWAD", 4) != 0) {
		snprintf(err, errcap,
			"%s: not an IWAD (expected the IWAD magic, found "
			"\"%.4s\")", path, (const char *)h);
		return 1;
	}
	int numlumps = le32(h + 4);
	int infotableofs = le32(h + 8);

	if (numlumps <= 0 || infotableofs < 12 ||
		(long)infotableofs + (long)numlumps * 16 > size) {
		snprintf(err, errcap,
			"%s: truncated or corrupt (its lump directory of %d "
			"lumps at offset %d does not fit in %ld bytes)", path,
			numlumps, infotableofs, size);
		return 1;
	}
	return 0;
}

/* One stage: a dir that may hold any of the known IWAD names, or
 * (DOOMWADDIR's special case, the engine's DirIsFile) a direct path
 * to a WAD file. Returns WAD_FOUND / WAD_NOT_FOUND / WAD_INVALID for
 * this stage and writes the chosen path when found.
 */
static int search_dir(const char *dir, char *out, size_t outcap,
	char *err, size_t errcap)
{
	char cand[512];
	struct stat st;

	if (!nonempty(dir))
		return WAD_NOT_FOUND;

	/* DOOMWADDIR naming a WAD file itself. */
	if (stat(dir, &st) == 0 && S_ISREG(st.st_mode)) {
		size_t len = strlen(dir);

		if (len > 4 && strcasecmp(dir + len - 4, ".wad") == 0) {
			if (wad_validate(dir, err, errcap) == 0) {
				snprintf(out, outcap, "%s", dir);
				return WAD_FOUND;
			}
			return WAD_INVALID;
		}
		/* A regular file that is not a WAD: not a stage. */
		return WAD_NOT_FOUND;
	}

	for (int i = 0; i < NUM_IWAD_NAMES; i++) {
		snprintf(cand, sizeof(cand), "%s/%s", dir, iwad_names[i]);
		if (!is_file(cand))
			continue;
		if (wad_validate(cand, err, errcap) != 0)
			return WAD_INVALID;
		snprintf(out, outcap, "%s", cand);
		return WAD_FOUND;
	}
	return WAD_NOT_FOUND;
}

/* Error-message plumbing. snprintf's return is the *untruncated*
 * length, so accumulating it against a fixed buffer can underflow
 * the remaining-capacity arithmetic; the appenders below clamp every
 * step instead (a display-only truncation, never a write past err[]).
 */
static void append_text(char *err, size_t errcap, const char *text)
{
	size_t used = strlen(err);
	size_t len = strlen(text);

	if (used + 1 >= errcap)
		return;
	if (len > errcap - used - 1)
		len = errcap - used - 1;
	memcpy(err + used, text, len);
	err[used + len] = '\0';
}

static void append_fixes(char *err, size_t errcap)
{
	append_text(err, errcap,
		"\n"
		"Fix any one of:\n"
		"  - re-run the installer to download the Shareware WAD\n"
		"  - set DOOMWADDIR to your own WAD collection\n"
		"  - pass -iwad <file> to name a WAD explicitly\n");
}

static void append_line(char *dst, size_t cap, size_t *used,
	const char *line)
{
	size_t len;

	if (*used + 1 >= cap)
		return;
	len = strlen(line);
	if (len > cap - *used - 1)
		len = cap - *used - 1;
	memcpy(dst + *used, line, len);
	*used += len;
	dst[*used] = '\0';
}

static void append_missing_stages(char *err, size_t errcap,
	const struct wad_search *s)
{
	/* The message body: every stage we looked at, in order, with
	 * the unset ones said so. Lines are built in a scratch buffer
	 * so a path longer than the display never touches `where`'s
	 * bounds arithmetic.
	 */
	char where[1024];
	char line[1024];
	size_t w = 0;

	where[0] = '\0';

	if (nonempty(s->doomwaddir))
		snprintf(line, sizeof(line), "  $DOOMWADDIR: %s\n", s->doomwaddir);
	else
		snprintf(line, sizeof(line), "  $DOOMWADDIR: not set\n");
	append_line(where, sizeof(where), &w, line);

	if (nonempty(s->data_dir))
		snprintf(line, sizeof(line), "  data dir:   %s\n", s->data_dir);
	else
		snprintf(line, sizeof(line),
			"  data dir:   not known (no HOME?)\n");
	append_line(where, sizeof(where), &w, line);

	if (nonempty(s->cwd))
		snprintf(line, sizeof(line), "  current dir: %s\n", s->cwd);
	append_line(where, sizeof(where), &w, line);

	append_text(err, errcap,
		"no WAD file found. Looked for " SHAREWARE_WAD
		" and the other Doom IWADs in:\n");
	append_text(err, errcap, where);
	append_text(err, errcap,
		"\n"
		"The free Shareware WAD (" SHAREWARE_WAD ") is normally "
		"downloaded at install.\n");
	append_fixes(err, errcap);
}

int wad_locate(const struct wad_search *s, char *out, size_t outcap,
	char *err, size_t errcap)
{
	/* Stage order (confirmed during implementation): a set
	 * DOOMWADDIR wins (story 10); then the data dir; then the
	 * engine's default. The first existing-but-bad file stops the
	 * search so the message can name it.
	 */
	const char *const stages[] = {
		s->doomwaddir, s->data_dir, s->cwd
	};

	err[0] = '\0';
	for (size_t i = 0; i < sizeof(stages) / sizeof(stages[0]); i++) {
		if (!nonempty(stages[i]))
			continue;
		int rc = search_dir(stages[i], out, outcap, err, errcap);

		if (rc == WAD_INVALID) {
			/* The file, its state, and the fix (story 12). */
			append_fixes(err, errcap);
			return rc;
		}
		if (rc != WAD_NOT_FOUND)
			return rc;
	}

	append_missing_stages(err, errcap, s);
	return WAD_NOT_FOUND;
}
