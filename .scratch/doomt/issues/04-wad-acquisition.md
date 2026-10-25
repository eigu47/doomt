# 04: WAD acquisition

**What to build:** The game finds its data by itself. On launch, `doomt` locates a WAD: user data directory first, then the `DOOMWADDIR` environment variable, then standard engine search behavior. From the user's perspective: after install, the game just runs with the Shareware WAD already in place; a Doom owner points `DOOMWADDIR` at their collection and plays their full game; someone with a missing or corrupt WAD gets a precise error naming the file and the fix instead of an engine crash.

**Blocked by:** 03 (Input + playable loop).

**Status:** resolved (implemented; see Comments)

- [x] WAD search order per spec (amended during implementation, confirmed with the user): a set `DOOMWADDIR` wins → user data dir → engine defaults; see Comments
- [x] Missing WAD: clear error naming the file, where it was looked for, and how to supply it
- [x] Corrupt/invalid WAD: detected early with a precise message, no crash
- [x] `DOOMWADDIR` pointing at full Doom WADs works (engine loads the user's game)
- [x] pty smoke test covers both found-WAD and missing-WAD paths

## Comments

- Implemented on 2026-10-25, TDD at the spec's pre-agreed seams. New files: `backend/wad.h`/`wad.c` (the pure locator: injected search inputs → chosen path or precise error, `tests/wadtest.c` (27 contract checks, built by `make build/wadtest`), and WAD-discovery coverage in `tests/ptytest.py`.
- One decision made during implementation (ticket's literal order vs spec story 10): **a set `DOOMWADDIR` wins**, then the data dir, then the engine default (`.`) — an explicit pointer at a WAD collection is user intent and must not be shadowed by the auto-downloaded shareware WAD; literal "data dir first" would make story 10 unreachable once the installer has run. Confirmed with the user.
- Mechanics: `wad_locate` tries each stage's directory for the known Doom-family IWAD names in the engine's own `d_iwad.c` table order (so the pick matches what the engine would make), supports `DOOMWADDIR` naming a `.wad` file directly (the engine's `DirIsFile` special case), and validates the first existing candidate on the spot — IWAD magic, lump count > 0, and a 16-byte-per-lump directory that fits inside the file (the truncated-download shape). Found-but-invalid stops the search with the file named; the chosen WAD is injected as `-iwad <path>` in front of the user's flags, because the pinned engine's own search only covers `FILES_DIR` ("."). An explicit user `-iwad` passes through untouched, engine-owned.
- Missing-WAD error (cooked mode, before the terminal is touched): names `doom1.wad` as the file the installer fetches, lists every stage looked at (with `$DOOMWADDIR: not set` said so), and gives the three fixes — re-run the installer, set `DOOMWADDIR`, pass `-iwad`. Invalid-WAD error names the full path, the expected state (IWAD magic / directory that fits), the reason, and the same fixes (re-download, `DOOMWADDIR`, `-iwad`).
- pty smoke now runs three WAD flows: missing-WAD (doomt's own message, nonzero exit, alt screen never entered), playable via a set `DOOMWADDIR` (story 10), and playable via a WAD copied into the data dir (installer shape); Ctrl-C flow moved onto the `DOOMWADDIR` path too.
- Verified on the real binary: data-dir pick reaches the engine (`adding ~/.local/share/doomt/doom1.wad` in its startup log), `DOOMWADDIR` wins with a fresh `HOME`, missing-WAD exits 1 with the message above, corrupt WAD in the data dir exits 1 naming the file.
