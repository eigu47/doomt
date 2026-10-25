# Audio: engine sound modules over miniaudio + Nuked-OPL3

The engine's sound path (chocolate-doom lineage) is module-based: with
`FEATURE_SOUND` on, `i_sound.c` looks up a `DG_sound_module` (sfx) and
`DG_music_module` (music) that the port supplies. doomgeneric upstream
supplies SDL/SDL_mixer versions of these; we don't link SDL. Three
decisions shape how doomt fills the modules instead:

1. **The engine's sound source files compile unmodified with
   `FEATURE_SOUND` on.** The only SDL reference inside the compiled
   set is `i_sound.c`'s `#include <SDL_mixer.h>` (dead include — the
   SDL-using modules `i_sdlsound.c`/`i_sdlmusic.c` are excluded from
   the build). Rather than patch engine sources, the include is
   satisfied by a shim header, `backend/sdlshim/SDL_mixer.h`, that
   declares nothing. Engine sources stay pristine; the pin promise
   holds.

2. **Both audio libraries are fetched at build time at fixed pins,
   exactly like the engine** (miniaudio 9634bed, MIT, for the device;
   Nuked-OPL3 765ec96, LGPL-2.1, for the chip). Nothing is vendored
   into the repo; the pins live in the Makefile next to the Engine pin
   and record the upstream source, keeping "every external byte is
   reproducible from a recorded source" true. Nuked-OPL3's LGPL-2.1 is
   GPL-2.0-compatible (LGPL §3 permits distribution under GPL v2), and
   the library's full source is fetched from its pinned upstream, so
   the combined GPL-2.0 work stays compliant. Why Nuked-OPL3 despite
   the licensing paper cut: the spec names it, it is the accuracy
   reference for the OPL2/3, and it is genuinely single-file with a
   generate-samples API that fits an audio callback directly (no
   timer/callback plumbing needed).

3. **Music is MUS-native, not Chocolate's MUS→MIDI detour.** Chocolate
   Doom's OPL player parses MIDI after converting MUS with the engine's
   own `mus2mid` (which is part of our build anyway). We parse MUS
   directly — same event semantics, fixed 140 Hz tick rate (which is
   what the conversion resolves to through MIDI's default tempo) — so
   there is no `midifile.c` dependency and looping is a rewind. The
   voice allocation, frequency curve, volume mapping and GENMIDI bank
   handling are ported from Chocolate's `i_oplmusic.c` (GPL-2.0,
   attribution kept) in the vanilla 1.9 driver configuration: OPL2,
   nine voices, no pan. MIDI-format music lumps (rare; none in the
   Shareware WAD) are not supported in v1 — the game runs with a
   clear "not a MUS score; no music" note instead.

Two consequences worth recording:

- **The audio device can be absent**, and absence must never block
  play (headless, SSH, CI): device-open failure or `DOOMT_NOAUDIO=1`
  drops to a silent mode where the mixer exists but nothing renders.
  This also makes the Seam 2 pty smoke deterministic on any machine
  (`DOOMT_NOAUDIO=1`).
- **Everything audible is assertable without a device**: the chain is
  split into pure modules (SFX decode, MUS parse, OPL player, mixer)
  whose contract tests assert on samples — the Seam 1 the spec names.
