# Reference Projects

Projects we studied (not forked) — each mapped to the part of doomt it informs.

## doomgeneric (ozkl) — engine seam
https://github.com/ozkl/doomgeneric
- The engine we build against. Read `doomgeneric.c` (the shim) and `doomgeneric_xlib.c` as the canonical example of the porting contract.
- Contract: `DG_Init`, `DG_DrawFrame`, `DG_GetKey`, `DG_SleepMs`, `DG_GetTicksMs`, `DG_SetWindowTitle`; entry via `doomgeneric_Create()` + `doomgeneric_Tick()` loop.
- Sound: `FEATURE_SOUND` with pluggable `DG_sound_module` / `DG_music_module`.
- Walkthrough blog: https://actuallytaylor.com/blog/portingdoomp1

## doom-ascii (wojciech-graj) — terminal video, C
https://github.com/wojciech-graj/doom-ascii
- doomgeneric → terminal in plain C; closest relative. ASCII/Unicode glyph shading, no sound.
- Reference for: framebuffer→cell mapping, glyph fallback, GH-release binary layout. Live demo: `telnet doom.w-graj.net 666`.

## terminal-doom (cryptocode) — terminal video + sound, Zig
https://github.com/cryptocode/terminal-doom
- Same core architecture as ours (doomgeneric + miniaudio + terminal graphics), in Zig with libvaxis.
- Reference for: frame-pacing/smoothness over SSH, miniaudio integration shape. Why we didn't copy Zig: see ADR 0003.

## kitty-doom (jserv) — input + SFX, C99
https://github.com/jserv/kitty-doom
- The best raw-C reference for the fiddly parts: VT escape-sequence parser, key press/release tracking with lock-free atomic bitmap, pthread input loop, miniaudio SFX.

## Chocolate Doom — OPL music reference
- `i_oplmusic.c`: MUS format parsing + OPL instrument handling, the one part no terminal project above has done. Pair with Nuked-OPL3 (single-file emulator) rendered into the miniaudio stream.

## Our gaps (novel vs. all of the above)
- `curl | bash` installer with prebuilt-first + pinned-source fallback (ADR 0002)
- Auto-download of the shareware WAD
- OPL music in a terminal Doom
