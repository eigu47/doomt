# 03: Closed input parser and mixer

**What to build:** The Kitty keyboard protocol parser and the audio mixer stop publishing their internals. The parser's state machine (CSI accumulator, held-key bits, pending-release ring, queue rings, escape timeouts) becomes private behind a heap handle; its header shrinks to the functions callers already use, and three identical copies of the typed-event dispatch collapse into one internal helper. The mixer's lock and the OPL chip internals become private the same way; its header stops reaching into the OPL player. Test suites update mechanically; nothing changes for the player.

**Blocked by:** 02 (closed video output) — edits the same backend glue files; must land after it. The two halves (input, mixer) are independent of each other and can be done in either order inside the ticket.

**Status:** resolved

- [x] The input parser is an opaque heap handle: new/free plus the existing five public functions (feed, poll, exit-requested, layout key); parser state and its size constants are private.
- [x] One internal dispatch helper replaces the three verbatim copies of the typed-event dispatch inside the parser.
- [x] The input unit tests pass with mechanical updates only (same functions, opaque handles).
- [x] The audio mixer is an opaque heap handle: new/free plus the existing control functions and the render entry point; the mutex discipline is unreachable from outside.
- [x] The mixer header no longer includes the OPL player header; the engine sound glue keeps access to the GENMIDI bank type through the player header directly.
- [x] The audio unit tests pass with mechanical updates only; the audio path is byte-identical.
- [x] ptytest passes unchanged and byte-for-byte (strict behavior freeze).

## Comments

**Implementation note (2026-10-25, agent):**

Both halves landed as two commits (`1b5ca0b` input, `fa489f4` mixer), zero user-visible behavior change.

**Half A — input parser (opaque heap handle):**
- `input.h`: `typedef struct input_parser input_parser;` — the state machine (ground/ESC/CSI/SS3), CSI accumulator, held-key bits, pending-release ring, event-queue ring and the exit flag all moved verbatim into `input.c`, together with `INPUT_QUEUE_MAX`/`INPUT_PENDING_MAX` (they size private state only; nothing outside referenced them). `struct input_key_event` stays public (the event contract), and `input_layout_key` keeps its no-handle signature. Header drops nothing else; `pthread.h` was never there.
- `input_new` is `calloc` — the all-zero parser is exactly the old `input_init`'s memset state, so no behavioral delta. `input_free` is `free` (NULL-safe by `free`'s contract).
- `backend/backend.c`: `static struct input_parser keys; + keys_open` → `static input_parser *keys;` — the NULL handle is the same fact the flag recorded, so `keys_open` is gone. `DG_Init` = `keys = input_new()`; on NULL, the frame-buffer allocation-failure message shape ("doomt: could not allocate the key parser") + `exit(1)` — at that point `term_enter` has succeeded and `term_leave` is registered via atexit, so the terminal is restored on the way out.
- The three verbatim copies were where the spec said: the three CSI final-byte branches (arrows, Home/End, `~` keys) each duplicating "if a sub-parameter carries the event type → exact kitty dispatch, else legacy timed-release press". Collapsed into `static void typed_dispatch(input_parser *p, unsigned char key, uint32_t now_ms)`; three call sites now one line each. `kitty_dispatch`/`legacy_press` themselves were already single helpers.
- `tests/inputtest.c`: mechanical — `struct input_parser p; input_init(&p)` → `input_parser *p = input_new()` … `input_free(p)` at scope end (mid-function re-opens free then reopen). Zero assertion or check-name changes.

**Half B — mixer (opaque heap handle):**
- `mix.h`: `typedef struct mix mix;` — the mutex, channel array and `struct oplmus_player` moved into `mix.c` (`struct mix_channel` too); `pthread.h` and `oplmus.h` both dropped from the header, `struct oplmus_bank;` forward-declared (it appears only as a const pointer in signatures). `MIX_SFX_CHANNELS` stays public: dgsound.c sizes `channels_playing[]` and bounds-checks engine channel ids with it, and audiotest loops over it — it is the engine channel-numbering contract, not mixer internals.
- `mix_new(rate, bank)`: `calloc` (covers the old `mix_init`'s memsets), mutex init, optional `oplmus_init`; on player rejection it destroys the mutex, frees and returns NULL. `mix_free` = old `mix_shutdown` body (music freed, channels cleared, mutex destroyed) + `free(m)`; NULL-safe. All other functions keep names/signatures, taking `mix *m`.
- `dgsound.c`: `static struct mix mixer; + mixer_up` → `static mix *mixer;` (NULL = down; every `mixer_up` use checked — none needed to distinguish freed vs never-built). `sfx_init` builds with no bank, then opens the device; `music_init` builds with the GENMIDI bank when music runs alone, else re-banks. It now includes `oplmus.h` directly (GENMIDI constants + bank type) — the player header's remaining consumer, per the spec. `music_register` returns the handle; the engine carries it as its `void *` without dereferencing (all glue calls use the static handle, ignoring the passed pointer, exactly as before).
- **Audio-close-before-free ordering, verified in the engine source:** `S_Shutdown` (s_sound.c:146) calls `I_ShutdownSound()` then `I_ShutdownMusic()`. `sfx_shutdown` closes the device (`audio_close`) before `mix_free`. The music-alone path (`music_shutdown`, the `-nosfx` case) already had `audio_close(&audio_dev)` immediately before its `mix_shutdown` — the device opened at `music_init` is closed by the same function, before the mixer frees. The after-free dangling risk (sfx shutdown NULLs the handle, so music_shutdown's `else if (mixer)` can't touch a freed mixer) is closed by setting `mixer = NULL` after both frees. The device callback therefore never renders through a freed handle in any path.

**Testing (behavior freeze verified):**
- **inputtest:** output byte-identical to the pre-change baseline (`cmp` clean), 74 checks, all green.
- **audiotest:** output byte-identical to the pre-change baseline except the one documented wall-clock check; 53/54 checks otherwise identical text. The `mix: engine-side calls never stall on the callback` budget (30 s for 300 engine-side calls) trips frequently under this machine's current load — A/B against a pristine HEAD build (same failure rate, 3/3) confirms it is environmental and pre-existing, not introduced here; standalone reruns do pass intermittently (48 checks, rc 0). Same flake as recorded in ticket 02's note; not chased per that note and the ticket-05 scope.
- **Full suite:** `sh tests/run.sh` — 40 passed, 1 failed (that flake); both pty smokes (`ptytest.py`, real tmux-free pty run with audio and forced-silent variants) pass byte-for-byte, installer tier green (31), video/loop/wad/input contract suites green.
- Build is warning-clean.
