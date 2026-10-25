# 07: Detection — ask the terminal, not just the environment

**What to build:** A layered capability decision. The env-string sniffing
(`video_detect_mode`, ticket 02) stays as the fast path and the floor;
on top of it, doomt *asks the terminal itself* when the env is silent,
the way ncurses ≥ 6.4, tmux 3.2+, and Neovim do:

1. **Direct terminals:** send an XTGETTCAP query (`DCS + q RGB;Tc ST`)
   and read the reply with a timeout. Terminals that answer (`RGB=8`,
   the 8-bits-per-channel spelling used by xterm/foot/kitty/ghostty,
   or a `Tc` boolean) are truecolor-capable even when `COLORTERM` was
   lost — the biggest case being SSH, which does not forward
   `COLORTERM` unless configured. Probes can only *upgrade* an
   env-detected ASCII mode; they never downgrade.
2. **Inside tmux** (`$TMUX` set): tmux eats XTGETTCAP (passthrough is
   off by default, tmux#3755), but tmux ≥ 3.2 probes the outer
   terminal itself at attach time and reports the answer as
   `#{client_termfeatures}` (containing `RGB`) plus `#{client_utf8}`.
   One `tmux display -p` call is the authoritative answer there.
3. **Overrides last:** `DOOMT_TRUECOLOR` / `DOOMT_ASCII` (added by the
   ticket-02 follow-up) still win over everything, for terminals that
   can answer no query honestly (tmux < 3.2, Apple Terminal, …).

**Blocked by:** 02 (video half-blocks + detection).

**Status:** resolved (implemented; see Comments)

- [x] Probe parsing is a pure, contract-tested function: reply bytes in
  → yes/no/unknown out (xterm's batched reply, kitty/foot's one-reply-
  per-name shape, `DCS 0 + r` = answered-no, silence = unknown)
- [x] The pure mode combiner upgrades ASCII → half-block only on a
  positive probe *and* a UTF-8-capable signal (locale, or tmux's
  `client_utf8`)
- [x] The impure probe runs once at DG_Init (after raw mode is on), not
  per resize; skipped entirely when the env already chose half-blocks
  and when stdout is not a tty
- [x] The reply, and any other pending bytes, are drained inside the
  probe window so nothing leaks into the input parser
- [x] pty end-to-end: a scripted terminal that answers XTGETTCAP gets
  half-blocks with only `TERM=xterm-256color` (no `COLORTERM`); a
  scripted terminal that stays silent keeps ASCII; a stub `tmux`
  binary + `$TMUX` gets half-blocks via the CLI path
- [x] README / `--help` tmux advice updated: override is now only for
  old tmux or detection misses, not the default answer

## Comments

- Implemented on 2026-10-25, layered as specified. Pure half in
  `backend/video.c`: `video_locale_unicode`, `video_parse_truecolor_reply`
  (hex-decoded `name=value` pairs, status-gated — a `DCS 0 + r` reply
  echoes names without values and must never read as a boolean yes),
  `video_mode_upgrade` (upgrade-only). Impure half in `backend/term.c`:
  `term_query_truecolor` sends `\033P+q524742;5463\033\\`, waits
  500 ms (`TERM_QUERY_TIMEOUT_MS`) for a definitive answer with
  `poll`, then a 50 ms drain so straggler replies cannot leak into the
  input parser. The combined decision (`backend_refine_video_mode` in
  `backend/backend.c`) runs once at DG_Init after `term_enter`: env
  detection first, then — only when still ASCII and both std fds are
  ttys — either the tmux CLI probe (`tmux display -p
  '#{client_termfeatures} #{client_utf8}'`, token-scanned for `RGB`
  and `1`) or the XTGETTCAP query; the env override is applied last.
- `backend_video_refresh` no longer recomputes the mode on resize
  (a resize re-fits the grid; the terminal's capabilities cannot
  change mid-game, and recomputing would clobber a probed upgrade).
- End-to-end in `tests/ptytest.py` (`test_probe_detection_flow`):
  responder answers → half-blocks on `TERM=xterm-256color` alone;
  silence → ASCII stays; `$TMUX` + stub tmux → half-blocks through the
  CLI path with no escape probe sent. Contract tests in
  `tests/videotest.c` cover the reply shapes (xterm batched, per-name,
  boolean, status-0, split-across-reads, noise), the locale helper,
  and the upgrade combiner (49 checks pass).
- Known limits, accepted: tmux < 3.2 reports no `client_termfeatures`
  (env/override still applies); terminals with no XTGETTCAP and no
  honest env (`st`, Apple Terminal) fall to ASCII after the 0.5 s
  window unless overridden; tmux's answer is only as good as its own
  attach-time detection.
