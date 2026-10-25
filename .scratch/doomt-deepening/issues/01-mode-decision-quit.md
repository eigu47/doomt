# 01: One Mode decision + one quit flag

**What to build:** Startup picks the render mode through a single decision function, called exactly once, instead of an open-then-refine split with a second env-only copy for `--test-pattern`. The "ask the terminal" step (the Capability probe) is a function passed in as an argument, so the direct-terminal probe and the tmux probe both plug into the same slot and tests can pass a fake. All three exit paths — signal, Ctrl-C in the key stream, engine menu quit — write to one tiny quit module instead of three booleans in three modules. The player sees zero difference.

**Blocked by:** None (can start immediately).

**Status:** resolved

- [x] A single decision function takes the env strings, a real-terminal check, and a probe function pointer, and returns the final mode: env detection as floor, probe may upgrade (ASCII → 256 → truecolor), `DOOMT_TRUECOLOR`/`DOOMT_ASCII` override last, applied once.
- [x] The decision call happens once at startup, after raw mode is on; the decide-then-refine split is gone; terminal resize never re-decides the mode.
- [x] Two real adapters satisfy the probe function-pointer seam: the direct-terminal XTGETTCAP poll and the tmux CLI query; both self-guard (silent when no tty or raw mode off).
- [x] `--test-pattern` goes through the same decision path; under the test runner (no tty) the mode equals today's env-floor result.
- [x] The probe result type and the detect/parse/upgrade/locale helpers are no longer public; the video header keeps the renderer half plus the one decision call.
- [x] A quit module offers `quit_request(cause)` / `quit_pending()`; the signal handler, the Ctrl-C stream path, and the engine at-exit hook all use it; the forward-one-flag-into-another hack is deleted and the backend glue holds no quit state.
- [x] Video unit tests drive the whole ladder through the decision function with a fake probe adapter (no real terminal needed) and pass.
- [x] ptytest and the run-through script pass unchanged and byte-for-byte (strict behavior freeze).

## Comments

**Implementation note (2026-10-25, agent):**

What landed, per the settled design:

- **`backend/video_probe.h` (new, private):** `struct video_probe`, `VIDEO_PROBE_UNKNOWN`/`VIDEO_PROBE_INIT`, and the `video_parse_truecolor_reply` declaration moved here. Legitimate readers: video.c, term.{c,h}, backend.c, tests/videotest.c (which compiles with `-Ibackend`).
- **`backend/video.h` (shrunken):** keeps the renderer half (`enum video_mode`, `struct video_grid`, `struct video_place`, `video_place`, `video_cell_aspect_pct`, `video_render_capacity`, `video_render`, `video_256_index`) and adds the one decision call: `struct video_env { term, colorterm, locale, force_truecolor, force_ascii }`, forward-declared `struct video_probe` + `typedef void (*video_probe_fn)(struct video_probe *out, int *unicode)`, and `video_decide`. `video_detect_mode`, `video_locale_unicode`, `video_mode_upgrade` are now `static` in video.c.
- **`backend/video.c`:** `video_decide` = `video_detect_mode` floor → one probe round only when `real_terminal && probe &&` the floor is ASCII/256 (no query bytes when the env already chose half-blocks) → `DOOMT_TRUECOLOR`/`DOOMT_ASCII` override applied last, once (`s && *s && strcmp(s,"0")` logic, moved from backend.c's `video_env_override`).
- **`backend/quit.{c,h}` (new):** `quit_request(cause)` (idempotent, first cause wins, one `volatile sig_atomic_t` — async-signal-safe), `quit_pending()`, `quit_cause()`.
- **`backend/backend.{c,h}`:** `backend_probe_direct` (wraps `term_query_truecolor`, self-guards on raw mode) and `backend_probe_tmux` (the old `tmux_probe_truecolor` reshaped to the seam signature, self-guards on no tty) plug into the seam; `backend_decide_mode()` builds `video_env` from getenv/`locale_from_env()`, `real_terminal = isatty(stdin)&&isatty(stdout)`, picks the tmux adapter when `$TMUX` is set; `backend_video_open(vo, mode)` takes the decided mode; `backend_refine_video_mode` deleted; `backend_should_quit` deleted; `DG_Init` = `term_enter()` → `backend_decide_mode()` → `backend_video_open`; `DG_GetKey` checks `input_exit_requested` right after the drain loop and `quit_request(QUIT_CTRL_C)`s (before `input_poll`, so a lone Ctrl-C with no queued event is caught on the same tic — same cadence as the old loop-side poll); the `I_AtExit` hook requests `QUIT_ENGINE`. `backend_video_refresh` still never touches the mode.
- **`backend/term.{c,h}`:** signal handler → `quit_request(QUIT_SIGNAL)`; `exit_flag`, `term_request_exit`, `term_exit_requested` deleted from term.{c,h}; term.h includes video_probe.h for the probe type.
- **`backend/main.c`:** `--test-pattern` calls `backend_decide_mode()` then `backend_video_open(&vo, mode)`; `loop_quit` returns `quit_pending()`.
- **`Makefile`:** `backend/quit.c` added to `BACKEND_SRCS`; the videotest rule lists `backend/video_probe.h` as a prerequisite (dependency correctness only — nothing new is compiled into it).
- **`tests/videotest.c`:** `test_mode_detection`/`test_locale_unicode`/`test_mode_upgrade` replaced by ladder tests through `video_decide` with a fake probe adapter (call counter + canned answers, raise-only on `*unicode`): all nine env-floor cases with `real_terminal=0` (probe asserted uncalled), probe upgrades (ASCII→256, ASCII→halfblock, 256→halfblock, tier can't self-claim), exactly-once probe cadence, yes-probe vs non-Unicode locale, probe unicode raise over an empty locale, no-tty and half-block-floor probe guards, and override-last forcing over a no-probe plus the `"0"`/empty-is-unset spellings. The parse tests keep testing `video_parse_truecolor_reply` via `video_probe.h`. 67 checks, all green.

Testing: red first (the rewritten videotest failed to compile against the old headers), then green per piece. Full `sh tests/run.sh` passes (41 checks, including both pty smokes); `tests/ptytest.py` unchanged and byte-for-byte green. No file under tests/ was modified except videotest.c.

Deviation notes:

- The `--test-pattern` env-floor statement in the ticket ("equals today's env-floor result") holds exactly under the test runner (no tty). With a real tty the function now probes — the same ladder as the game, which is the ticket's point; today's `--test-pattern` never probed at all.
- Accepted corner drift from the override being applied once *after* the probe: with a real tty, an ASCII env floor and `DOOMT_TRUECOLOR=1` (or `DOOMT_ASCII=1`) the XTGETTCAP query is now sent and its answer discarded by the override (today: `DOOMT_TRUECOLOR=1` suppressed the probe, `DOOMT_ASCII=1` did probe and discard). Not observable through the frozen suites (both run override-free or tty-less), and any stray reply bytes are drained by the query window / wiped by the first frame's clear, as today.

**Follow-up (2026-10-25, agent): the override now short-circuits before the probe.** The follow-up reviewer flagged that "applied once, by construction" drifted: with an override set on a real tty the XTGETTCAP query was still sent and its answer discarded. `video_decide` now checks `DOOMT_TRUECOLOR`/`DOOMT_ASCII` FIRST: a forced answer returns immediately (half-blocks / ASCII), skipping the env detection work where it no longer matters and the whole probe round; only unforced decisions run floor → probe → upgrade. Precedence is unchanged — the override still beats env and probe — but the forcing override no longer spends query bytes or the probe wait on an answer it would discard. Side effect of today's double application is gone: under `DOOMT_ASCII=1` on a real tty, today's code ran one full probe round and discarded it; that round no longer happens. Mode output is identical in every case (a forced mode could never be improved by an upgrade-only probe); startup can only get faster when an override is set; nothing new is emitted. `test_override_last` in tests/videotest.c now asserts the fake probe's call counter is 0 under either forcing override on a real tty (`real_terminal=1`) — including the ASCII-floor `DOOMT_ASCII=1` case that really used to probe — not just at `real_terminal=0`. Ladder description updated in video.h, video.c, and the backend.c adapter comment. videotest: 71 checks, all green.
- The pre-existing audiotest flake (`mix: engine-side calls never stall on the callback`, a wall-clock budget on an unpaced spin thread, ~40% under load on this machine) reproduces identically on the untouched deepening tip; ticket-05 scope, not touched here.

