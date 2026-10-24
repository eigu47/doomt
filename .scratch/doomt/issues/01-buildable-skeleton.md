# 01: Buildable skeleton at the Engine pin

**What to build:** A `make` invocation that downloads the doomgeneric engine source at the Engine pin, compiles it together with a stub Terminal backend, and produces a single `doomt` binary. From the user's (developer's) perspective: clone the repo, run make, get a binary that answers `doomt --version` and `doomt --help`. Nothing visual yet — this ticket makes the build pipeline real and proves the "one flat pile of C" model: engine downloaded at build time, backend from the repo, no configure step, no system dependencies, one gcc command.

**Blocked by:** None (can start immediately).

**Status:** resolved (implemented; see Comments)

- [x] `make` fetches the engine at a version recorded in the repo (the Engine pin), in a reproducible way (a fixed commit, not a floating branch)
- [x] The build compiles engine + backend into one `doomt` binary with plain `cc`, zero system-library dependencies
- [x] `doomt --version` prints the project version; `doomt --help` lists known flags
- [x] The build fails fast with a clear message when there's no compiler or no network for the engine fetch
- [x] Engine sources are fetched out-of-tree (never committed, never polluting `git status`)

## Comments

- Implemented on 2026-10-24. Engine pin: upstream ozkl/doomgeneric head at the time, commit `e257a09527062bfb986b6e5e0780839b6cbd5b71` (2026-10-11), recorded in `Makefile` (`ENGINE_COMMIT`), fetched via the codeload tarball into `build/engine/` (gitignored).
- Layout: `Makefile` (fetch + explicit engine source list + link), `backend/main.c` (flag parsing, hands off to `doomgeneric_Create`), `backend/backend.c` (stub DG_* contract; topics 02/03/05 replace hooks one at a time), `tests/run.sh` (Seam A + Seam B smoke, no terminal/WAD/audio needed).
- Build model proof: fresh tree → `make` → binary in ~9s; `ldd` shows libc only (no X11, no other system libs); re-running `make` is a no-op.
- GNU make gotcha recorded here for posterity: engine objects can't be matched by pattern rules in the same make invocation that runs the fetch (the prerequisite files don't exist when make searches), so `all` is two-phase — sub-make `fetch`, then sub-make `doomt`. The engine source list is explicit (as upstream's own Makefile is) rather than a wildcard so parse time doesn't depend on the fetch having happened.
- Sanity check: bare `./doomt` boots the engine to D_DoomMain and fails with the engine's own precise no-IWAD message — the DG contract wiring is real. WAD search/error UX is topic 04.
