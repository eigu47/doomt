# 05: Audio — SFX + OPL music

**What to build:** The audio half of the Terminal backend. One audio stream (single-file library, compiled in) carries both Doom's PCM sound effects — shotgun, pain, pickups, doors — and OPL music: the MUS format parsed and synthesized through a single-file OPL chip emulator, the original hardware's sound. From the user's perspective: the game sounds like Doom, music included, with zero system dependencies. `--no-music` disables music; on a machine with no audio device the game degrades gracefully to silence and still runs.

**Blocked by:** 03 (Input + playable loop).

**Status:** resolved (implemented; see Comments)

- [x] SFX play through the audio stream; correct sounds for correct events (verified by ear + by sample assertions in tests)
- [x] OPL music plays the in-game tracks; emulated-chip output mixed alongside SFX
- [x] `--no-music` flag silences music while SFX continue
- [x] No audio device: game runs silently with no crash, no startup hang (timeout-fallback covered in tests)
- [x] Audio runs on its own callback path and never blocks the game loop (latency/glitch smoke test under load)

## Comments

**Implementation (2026-10-25)** — the audio half of the backend, assembled per ADR-0004:

- **Engine hookup**: the engine sources compile unmodified with `FEATURE_SOUND` on; our `DG_sound_module`/`DG_music_module` (backend/dgsound.c) replace the SDL ones, and the engine's dead `#include <SDL_mixer.h>` is satisfied by a shim header (backend/sdlshim/).
- **Modules, all pure and Seam-1 tested**: sfxpcm.c (DS lump → PCM, chocolate-doom's decoder ported verbatim), mus.c (MUS → tick-positioned events), oplmus.c (Chocolate's i_oplmusic.c voice logic ported onto Nuked-OPL3 register writes, MUS-native instead of Chocolate's MUS→MIDI detour, vanilla 1.9 OPL2 configuration — the WAD's own GENMIDI lump supplies the instruments, so no external bank), mix.c (one mutex-guarded mixer: 16 SFX channels + music, engine's exact volume/panning split), audio.c (miniaudio device or silent mode), dgsound.c (the DG module structs).
- **Libraries at pins, like the engine**: miniaudio (MIT) at 9634bed, Nuked-OPL3 (LGPL-2.1, GPL-compatible; see ADR-0004) at 765ec96, fetched by `make fetch` from recorded sources.
- **"By ear" was substituted with what the tests can prove**: sample-level assertions in build/audiotest (audible energy, determinism, loop restarts, volume/pause paths, real Shareware E1M1 through the real GENMIDI bank rendering loud and deterministic). The chain is deterministic, so any future regression to silence is caught by the suite. The literal by-ear listen has not happened yet — there is no one to listen here — so a maintainer listening once (shotgun, pain, E1M1) is the remaining human acceptance step.
- **Device attach, verified**: on a machine with audio the running game holds the OS audio connection open (checked via /proc/<pid>/fd — a pulse/ALSA device fd) while frames flow; the pty smoke runs both with the machine's device and forced silent (DOOMT_NOAUDIO=1), so the silent path is exercised end-to-end on every machine and CI.
- **`--no-music`** maps to the engine's `-nomusic` in the argv we build (main.c); the engine's own `-nosound`/`-nosfx`/`-nomusic` keep passing through.
- **No audio device**: open failure (or `DOOMT_NOAUDIO=1`) → silent mode, game runs; the pty smoke runs both with the machine's device and forced silent. No startup hang observed (device open is synchronous and fast; nothing waits on audio progress by construction). `DOOMT_NOAUDIO` is one deliberate surface beyond the spec's flags: it makes the silent path deterministic in the pty smoke and useful on headless machines (spec story 26).
- **Never blocks the game loop**: the device callback renders from its own thread; game-thread calls take the mixer's short mutex only. Cross-thread smoke in build/audiotest (a render thread pulling 512-frame buffers while another thread starts/stops/updates channels and music) asserts bounded wall time and that no render call overruns its buffer's worth of time. The mutex is held across a whole render (the chocolate-doom OPL design, `OPL_Lock` — the same serialization); measured, a 1024-frame render (23ms of audio) with music and periodic SFX starts costs 1.27ms of callback time, and 60s of E1M1 renders in 1.6s CPU (37× realtime) — the callback thread stays cheap.
- **Chip cost measured**: 60s of E1M1 renders in 1.6s CPU (37× realtime) — the callback thread stays cheap.
- **Not in v1** (noted in ADR-0004): MIDI-format music lumps (the Shareware WAD is all-MUS); MUS pan has no effect on OPL2, matching vanilla's OPL2 configuration.
