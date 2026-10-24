# 05: Audio — SFX + OPL music

**What to build:** The audio half of the Terminal backend. One audio stream (single-file library, compiled in) carries both Doom's PCM sound effects — shotgun, pain, pickups, doors — and OPL music: the MUS format parsed and synthesized through a single-file OPL chip emulator, the original hardware's sound. From the user's perspective: the game sounds like Doom, music included, with zero system dependencies. `--no-music` disables music; on a machine with no audio device the game degrades gracefully to silence and still runs.

**Blocked by:** 03 (Input + playable loop).

**Status:** ready-for-agent

- [ ] SFX play through the audio stream; correct sounds for correct events (verified by ear + by sample assertions in tests)
- [ ] OPL music plays the in-game tracks; emulated-chip output mixed alongside SFX
- [ ] `--no-music` flag silences music while SFX continue
- [ ] No audio device: game runs silently with no crash, no startup hang (timeout-fallback covered in tests)
- [ ] Audio runs on its own callback path and never blocks the game loop (latency/glitch smoke test under load)
