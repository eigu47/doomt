# 01: Retire the Capability probe — env-only Mode decision

**What to build:** The Mode decision reads only the environment: `TERM`,
`COLORTERM`, the locale, and the `DOOMT_TRUECOLOR`/`DOOMT_ASCII` overrides.
No XTGETTCAP query, no reply parser, no tmux CLI adapter, no query window,
no probe seam. Overrides remain the fix for environments that lie.

**Blocked by:** None (can start immediately).

**Status:** resolved

- [x] `video_decide` takes only `struct video_env` and returns the mode: overrides decisive first, env floor otherwise (`video_detect_mode` + `video_locale_unicode` unchanged).
- [x] The probe result type, parser, and upgrade helper are gone; `backend/video_probe.h` is deleted and the Makefile prerequisite with it.
- [x] `term_query_truecolor`, its drain loop, `term_millis`, `TERM_QUERY_TIMEOUT_MS`, `TERM_DRAIN_MS`, and `term_raw_active` are gone from term.{c,h}.
- [x] `backend.c` holds no adapters and no `$TMUX` branch; `backend_decide_mode` builds the env and calls the decision; `DG_Init` and `--test-pattern` comments stop describing probing.
- [x] videotest: env ladder + overrides through the new decision; probe/parse/adapter tests removed.
- [x] ptytest: the tmux-stub flow is removed; the 256/ASCII flows now assert the XTGETTCAP query never appears in the stream (the decision is byte-silent).
- [x] run.sh drops `-u TMUX` and the probe-era comments; README, `--help`, and GLOSSARY describe env-only detection.

## Comments

**Implementation note (2026-10-26, agent):**

- Video decision surface after the change: `video.h` keeps `enum video_mode`, the renderer half, `struct video_env` and `video_decide(const struct video_env *)`.Overrides still short-circuit ahead of `video_detect_mode` — "decisive" now means "final", not "saves a probe round", and the wording was updated to drop the probe rationale.
- Deleted: `video_probe.h`; in `video.c`: `hexval`, `hex_decode`, `probe_claim`, `parse_reply_truecolor`, `video_parse_truecolor_reply`, `video_mode_upgrade`, and the probe-reply doc block; in `term.{c,h}`: `term_query_truecolor`, the drain, `term_millis` (probe-only), both timeout macros, `term_raw_active`, and the `video_probe.h` include; in `backend.c`: `backend_probe_direct`, `backend_probe_tmux`, the `$TMUX` pick, and the adapters doc block; in `backend.h`: the adapter sentence in `backend_decide_mode`'s contract comment.
- The decision still runs after `term_enter` in `DG_Init` (harmless order, minimal diff) but no longer needs raw mode — nothing touches the tty.
- videotest now: env-floor ladder (9) + overrides (6) through the env-only decision + the renderer contract suites. 42 checks, all green.
- ptytest: `test_probe_detection_flow` replaced by `test_env_detection_flow` — the same three env shapes (truecolor env, 256-floor env, ASCII floor) with the ladder asserted from the output bytes and, for every shape, an explicit "no `DCS +q` query bytes ever" check. The tmux stub, `PROBE_QUERY`/`PROBE_REPLY` handling, `answer_probe`, and the `TMUX` env pop are removed (nothing reads `$TMUX` anymore).
- README ladder rewritten (env-only, overrides as the honest fix for tmux panes / ssh-dropped `COLORTERM`); `--help` mentions overrides without promising probing; GLOSSARY: "Capability probe" entry removed, "Mode decision" and "256-color tier" rewritten.

**Review-fix pass (2026-10-26, agent):**

- ptytest `test_env_detection_flow`: the ASCII shape now asserts both `38;5;` and `38;2;` absent (was `38;5;` only) and every shape gets a positive frames-render check (`len(g.out)` growth, matching the other flows); a fourth shape covers the override floor — `DOOMT_ASCII=1` over a truecolor env renders ASCII and stays byte-silent. `must-not` became a tuple.
- Comment dedup: the "never asked anything" contract prose was restated five ways (GLOSSARY, README, backend.{c,h}, video.h); GLOSSARY stays canonical, the header copies now point at it (`video.h`, `backend.c` merged its two overlapping blocks).
- Cosmetic: doubled blank line in `term.c` excised with `term_raw_active`; garbled test-pattern comment in `main.c` rewritten.
- videotest's "42 checks" confirmed against the binary's own report (`all tests passed (42)` — an earlier grep count of 43 included a non-run site). ptytest: 42 passed, 0 skipped. Full suite green.
- Second pass: the comment rewordings inside `video_detect_mode` and `input.h` are comment-only (logic untouched — the ticket's "unchanged" means the logic); the pty suite gained a fifth shape, `DOOMT_TRUECOLOR=1` over a 256 floor, so both overrides are exercised at the byte level; `PROBE_QUERY` renamed `FORBIDDEN_QUERY` (nothing probes anymore — the constant asserts absence).
