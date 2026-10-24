# 04: WAD acquisition

**What to build:** The game finds its data by itself. On launch, `doomt` locates a WAD: user data directory first, then the `DOOMWADDIR` environment variable, then standard engine search behavior. From the user's perspective: after install, the game just runs with the Shareware WAD already in place; a Doom owner points `DOOMWADDIR` at their collection and plays their full game; someone with a missing or corrupt WAD gets a precise error naming the file and the fix instead of an engine crash.

**Blocked by:** 03 (Input + playable loop).

**Status:** ready-for-agent

- [ ] WAD search order per spec: user data dir → `DOOMWADDIR` → engine defaults
- [ ] Missing WAD: clear error naming the file, where it was looked for, and how to supply it
- [ ] Corrupt/invalid WAD: detected early with a precise message, no crash
- [ ] `DOOMWADDIR` pointing at full Doom WADs works (engine loads the user's game)
- [ ] pty smoke test covers both found-WAD and missing-WAD paths
