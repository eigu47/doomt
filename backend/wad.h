/* wad.h — the pure WAD locator (spec, WAD handling).
 *
 * doomt finds its data by itself: a search order over injected
 * inputs, a chosen path out, or a precise human-readable error that
 * names the file, where it was looked for, and how to fix it (spec
 * story 12). Filesystem reads happen here (stat/open on the injected
 * paths), but nothing is read from the environment — tests build
 * their own directories and pass the stages in.
 */

#ifndef __WAD_H__
#define __WAD_H__

#include <stddef.h>

/* The search stages, in order. NULL or empty skips a stage. */
struct wad_search {
	const char *data_dir;   /* the doomt home, where the installer puts everything */
	const char *doomwaddir; /* $DOOMWADDIR (set wins over data_dir) */
	const char *cwd;        /* the engine's default search dir, "." */
};

enum wad_result {
	WAD_FOUND = 0, /* out[] holds the chosen path */
	WAD_NOT_FOUND, /* err[]: where we looked, and how to supply one */
	WAD_INVALID    /* err[]: the file, its state, and the fix */
};

/* Locate the IWAD. On WAD_FOUND, out[] holds the chosen path. On
 * WAD_NOT_FOUND / WAD_INVALID, err[] holds the doomt error body
 * (without the "doomt: " prefix). */
int wad_locate(const struct wad_search *s, char *out, size_t outcap,
	char *err, size_t errcap);

/* Validate one file as a usable IWAD: 0 = usable, nonzero = not
 * (err[] names the problem). Checks the magic, that the lump count
 * is sane, and that the directory sits inside the file — the early,
 * precise guard against corrupt or truncated downloads (ticket 04);
 * the engine still does the full parse after us. */
int wad_validate(const char *path, char *err, size_t errcap);

#endif
