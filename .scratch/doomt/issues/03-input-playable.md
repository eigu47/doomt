# 03: Input + playable loop

**What to build:** Real gameplay. The input half of the Terminal backend: raw-mode keyboard, terminal escape-sequence parsing into engine key events with press/release tracking and auto-repeat disambiguation, wired into the engine through the DG contract — plus the main loop (frame pacing, terminal setup/teardown). From the user's perspective: with a manually provided WAD, you launch `doomt` in your terminal, see the title screen, start a game, move with WASD and arrows, fire with Space/Ctrl, use doors with E, run with Shift, switch weapons 1–7, open the menu with Escape, and quit cleanly with the terminal exactly as you left it. A controls screen shows on first launch.

**Blocked by:** 01 (Buildable skeleton at the Engine pin), 02 (Video).

**Status:** ready-for-agent

- [ ] Input parser is a pure module: raw key byte stream in → engine key events out (Seam 1), unit-tested against recorded escape-sequence streams (arrows, modifiers, release events, auto-repeat)
- [ ] Full default layout works: WASD move/strafe, arrows turn, Space/Ctrl fire, E use, Shift run, 1–7 weapons, Escape menu
- [ ] Game exits (Escape-quit or Ctrl-C) leaving the terminal in a fully restored, sane state — no raw-mode residue
- [ ] Frame pacing keeps the engine ticking smoothly (~35fps feel, consistent with vanilla) under a fake clock in tests
- [ ] Controls screen appears at first launch; pty end-to-end smoke test: scripted keystrokes → visible game state changes → clean exit
