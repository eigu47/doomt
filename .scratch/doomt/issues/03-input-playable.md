# 03: Input + playable loop

**What to build:** Real gameplay. The input half of the Terminal backend: raw-mode keyboard, terminal escape-sequence parsing into engine key events with press/release tracking and auto-repeat disambiguation, wired into the engine through the DG contract — plus the main loop (frame pacing, terminal setup/teardown). From the user's perspective: with a manually provided WAD, you launch `doomt` in your terminal, see the title screen, start a game, move with WASD and arrows, fire with Space/Ctrl, use doors with E, run with Shift, switch weapons 1–7, open the menu with Escape, and quit cleanly with the terminal exactly as you left it. A controls screen shows on first launch.

**Blocked by:** 01 (Buildable skeleton at the Engine pin), 02 (Video).

**Status:** resolved (implemented; see Comments)

- [x] Input parser is a pure module: raw key byte stream in → engine key events out (Seam 1), unit-tested against recorded escape-sequence streams (arrows, modifiers, release events, auto-repeat)
- [x] Full default layout works: WASD move/strafe, arrows turn, Space/Ctrl fire, E use, Shift run, 1–7 weapons, Escape menu
- [x] Game exits (Escape-quit or Ctrl-C) leaving the terminal in a fully restored, sane state — no raw-mode residue
- [x] Frame pacing keeps the engine ticking smoothly (~35fps feel, consistent with vanilla) under a fake clock in tests
- [x] Controls screen appears at first launch; pty end-to-end smoke test: scripted keystrokes → visible game state changes → clean exit

## Comments

Implemented on top of 01/02. Four new backend pieces, each at its own seam:

- `backend/input.{c,h}` — the pure parser (Seam 1): byte stream in, engine key
  events out, all timing from a caller-passed `now_ms` so tests run under a fake
  clock. Handles both shapes a terminal produces, distinguished by the byte
  stream itself (no capability probe needed): kitty keyboard protocol `CSI u`
  sequences give exact press/repeat/release events (repeats ignored — the
  engine holds keys by state between down/up), and legacy bytes/CSI/SS3 get a
  timed release (~2 frames) that terminal auto-repeat keeps extending, with
  distinct re-presses (up+down) arriving past a 25ms slack so menus still step.
  The doomt layout maps onto the engine's virtual keys at this layer: W/S/A/D →
  forward/back/strafe (the engine binds verbs to its virtual keys, single-key
  bindings, so the parser must do the mapping), Space/Ctrl → FIRE, E → USE,
  Shift → RSHIFT, 1–7 and other letters/digits pass through, Ctrl-C asks out.
- `backend/term.{c,h}` — terminal lifecycle: raw termios (VMIN=0, non-blocking
  reads, ISIG off), hidden cursor, alternate screen, kitty protocol request
  (`CSI >11u`), and the mirror-image teardown, idempotent and registered with
  atexit(3) so menu quit, Ctrl-C, I_Error, and kill -TERM all restore the
  terminal. Exit requests aggregate here (signal handlers) and in the parser.
- `backend/loop.{c,h}` — frame pacing: one frame per 1/35s anchored on the
  clock, fully injected (frame/should_exit/now/sleep hooks) so looptest drives
  the production loop with a fake clock: exact cadence, exit-before-first-frame,
  re-anchor on slow frames, no burst after a clock jump.
- `backend/backend.c` + `main.c` — wiring: DG_Init opens video and enters game
  mode; DG_GetKey drains the tty, feeds the parser, delivers one event per call
  on the engine's tic clock; menu quit is detected via I_AtExit (this doomgeneric
  variant's I_Quit runs the engine exit list and *returns* — the process ends
  when we see the flag and stop the loop); main.c shows the controls screen at
  first launch (marker file in the game data dir; `--controls` always shows it),
  then runs the paced loop around doomgeneric_Tick until quit.

Notable engine facts learned: this pinned doomgeneric's main loop is the *port's*
to own (`doomgeneric_Tick()` per call, as its own SDL/allegro ports do), and the
pinned `d_iwad.c` searches only `FILES_DIR` ("." — DOOMWADDIR is under ORIGCODE),
so a manually provided WAD reaches the engine via `-iwad` passthrough today;
ticket 04 owns the data-dir search and auto-download wiring.

Tests: `tests/inputtest.c` (58 checks: layout, legacy press/release/extends/
re-presses, lone-Escape timeout, sequence swallowing, kitty press/repeat/release,
exit requests, a recorded whole-session stream), `tests/looptest.c` (8 checks),
and `tests/ptytest.py` (Seam 2 smoke: controls screen + marker, title frames,
menus, W-hold changes the view, menu quit exits 0, Ctrl-C exits 0, teardown
sequences, no output after teardown; WAD-less flow + second-launch marker skip;
skips the playable part with a clear note when no WAD is present). Verified
~36 frames/s steady state on the real binary via strace.

Ran the review pass after implementation; fixed: contract-test boilerplate
factored into one helper, no more hard-fail on missing python3, the flaky
menu-quit path hardened (fresh data home per run, timing notes), marker-file

Ran the code-review pass after implementing; fixed: test-harness boilerplate
factored into one helper, no more hard-fail on missing python3, the flaky
menu-quit check hardened (fresh data dir per run), marker-file test ordering,
and a `.gitignore` entry for Python caches. The keyboard-quit behaviors that
differ between real terminals and the rest are noted above.
