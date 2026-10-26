Status: ready-for-agent
Type: spec
Feature: doomt

# doomt — Doom in the Terminal

## Problem Statement

A terminal user wants to play the real Doom — the actual 1993 id Software game, not a lookalike — but every path today involves a clone kit: cloning a repo, installing system libraries, compiling a build system, and hunting down a WAD file. That's twenty minutes of friction and several failure points before the first frame. Terminal-native ports that do exist are ASCII-only, silent, or require a language toolchain ordinary users don't have. There is no one-line way to get real, graphical, sounding Doom in a terminal.

## Solution

`doomt`: a single command and a single binary. The user runs one `curl | bash` line; the installer fetches a Prebuilt binary for their OS/arch (falling back to a pinned-commit Source fallback compile if none matches), downloads the Shareware WAD, and the user plays real Doom in their terminal with Half-block rendering in truecolor, keyboard controls, sound effects, and OPL music — with no system dependencies, no `sudo`, and no build system. The game renders in the Terminal backend over any modern terminal, including over SSH and in WSL.

## User Stories

### Installation

1. As a terminal user, I want to install the game with a single `curl | bash` line, so that I can be playing within a minute of hearing about it.
2. As a terminal user, I want the installer to fetch a Prebuilt binary for my OS and architecture, so that I don't wait for a compile or need a toolchain.
3. As a terminal user on an unusual architecture or with no matching Prebuilt, I want the installer to fall back to a Source fallback build using my system C compiler, so that the one-liner still works for me.
4. As a terminal user, I want the Source fallback to download the engine at an Engine pin (a fixed upstream commit), so that upstream changes can never break my install.
5. As a terminal user without a compiler, I want a clear error message telling me exactly what's missing, so that I know my options instead of a cryptic gcc failure.
6. As a cautious user, I want the installer to explain what it downloads and where it writes, so that I can pipe it with confidence.
7. As a user re-running the installer, I want it to be idempotent — safe to run again — so that repairs don't require manual cleanup.
8. As a user, I want the game to launch immediately after installation completes, so that the install ends in play, not in reading instructions.

### Game data

9. As a user who doesn't own Doom, I want the installer to auto-download the Shareware WAD into the doomt home, so that I need nothing else to play episode one.
10. As a Doom owner, I want to point the `DOOMWADDIR` environment variable at my own WAD collection, so that I can play my full game and mods.
11. As a user on a metered connection, I want the WAD downloaded only once and reused, so that re-installing doesn't re-download data.
12. As a user with a corrupt or missing WAD, I want a precise error naming the file, its expected state, and how to fix it, so that I can recover without reading source.

### Video

13. As a player, I want the game rendered with Half-block rendering in 24-bit truecolor, so that the original Doom look appears in my terminal at doubled vertical resolution.
14. As a player on a terminal without truecolor or Unicode support, I want an automatic ASCII fallback, so that the game still runs (less pretty) on old or minimal terminals.
15. As a player with an odd terminal size, I want the framebuffer auto-fit and letterboxed to my terminal on every frame, so that the aspect ratio is correct at any window size.
16. As a player who resizes the terminal mid-game, I want the picture to re-fit on the next frame, so that resizing never breaks the display.
17. As a player, I want terminal state fully restored (raw mode off, screen state sane) when the game exits, so that my shell isn't left broken.

### Input

18. As a player, I want WASD to move and strafe, so that I can play without a mouse.
19. As a player, I want arrow keys to turn and Space or Ctrl to fire, so that the control scheme is discoverable.
20. As a player, I want E to use doors and switches, Shift to run, and 1–7 to select weapons, so that I have the full original Doom verb set.
21. As a player, I want Escape to reach the in-game menu and quit cleanly, so that I never have to kill the process from another terminal.
22. As a player, I want key press/release tracked correctly (with terminal auto-repeat disambiguated), so that turning and moving feel precise rather than sticky.
23. As a first-time player, I want a controls screen shown at first launch, so that I'm not guessing keys.

### Audio

24. As a player, I want sound effects played through the OS audio stack via a library compiled into the binary, so that I hear shotgun, pain, and pickup sounds with zero system dependencies.
25. As a player, I want music synthesized by OPL emulation — the original hardware's sound chip — so that the soundtrack sounds like Doom, not like a MIDI soundfont.
26. As a player on a headless server or SSH session without audio, I want a `--no-music`/silent mode and graceful degradation when no audio device exists, so that sound never prevents the game from running.

### Platforms

27. As a Linux user on x86_64 or aarch64, I want a Prebuilt for my platform, so that install is instant.
28. As a macOS user, I want a Prebuilt for my architecture, so that I get the same one-line experience.
29. As a Windows user, I want documented, working play inside WSL, so that I know the supported path before I try.
30. As a user playing over SSH, I want the game playable on a remote machine (video streaming, optional no-sound), so that the terminal is all I need.
31. As a user, I want `doomt --version` and `doomt --help`, so that I can report versions and discover flags.

### Distribution and development

32. As the maintainer, I want prebuilt binaries produced automatically on a git tag via CI, so that releases require no manual upload.
33. As the maintainer, I want the contract-level and pty smoke tests run in CI on every supported platform, so that a platform break is caught before users hit it.
34. As a contributor, I want the vendored-at-install engine source clearly separated from the backend code we author, so that I know which half is ours to change.
35. As a user reading the README, I want the one-liner, supported platforms, and controls visible up front, so that I can evaluate the project in seconds.
36. As a downstream packager, I want the project under GPL-2.0 (matching the engine's license) with sources available, so that redistribution is compliant.

## Implementation Decisions

- **Engine**: the real Doom engine via doomgeneric. The Doom code is *not* vendored in the repo; the installer downloads it at a pinned upstream commit (ADR-0001, ADR-0002). The repo contains only the Terminal backend code we author plus install/CI assets.
- **Backend contract**: the backend implements doomgeneric's porting functions — init, draw frame, get key, sleep, ticks, window title. This contract is the project's central seam (see Testing Decisions).
- **Language**: C for the backend, compiled together with the downloaded engine into one `doomt` binary (ADR-0003). No TUI library, no system libraries.
- **Video**: Half-block rendering — two vertical pixels per terminal cell using Unicode half-blocks with 24-bit color — scaled, aspect-corrected, and letterboxed to the current terminal size every frame; recomputed on terminal resize. ASCII glyph shading is the fallback path when truecolor/Unicode is unsupported (detected at startup).
- **Input**: raw-mode keyboard via termios; WASD/arrows/Space/Ctrl/E/Shift/1–7/Escape as above; terminal escape sequences parsed with press/release tracking and auto-repeat disambiguation. Mouse aiming is explicitly not supported (terminal mouse is unsuitable for turning); the original's mouse support does not transfer.
- **Audio — SFX**: miniaudio compiled in; Doom's PCM sound effects are mixed through a single audio stream. No music soundfonts ever.
- **Audio — music**: OPL music via a single-file OPL chip emulator (Nuked-OPL3) parsing Doom's MUS format, rendered into the same audio stream; ships with a flag to disable music. SFX and music are both implemented, and no external synthesizer is used.
- **WAD handling**: installer downloads the Shareware WAD into the doomt home (`$XDG_CACHE_HOME/doomt`, else `~/.cache/doomt` — ADR-0005); the game checks a set `DOOMWADDIR` first (an explicit pointer at a WAD collection is user intent and must not be shadowed by the auto-download — story 10), then the doomt home, then the standard Doom WAD search behavior inherited from the engine.
- **Installer**: POSIX shell; order of preference is Prebuilt download → Source fallback (download engine at Engine pin + compile with system `cc`). Idempotent; installs the binary into the doomt home — one XDG-cache tree holding binary, WAD, and source-fallback sources; nothing lands on PATH or a bin directory (ADR-0005); launches the game at the end. Downloads are explained up front. No `sudo`, no package-manager calls, ever. The `DOOMT_BIN_DIR` / `DOOMT_DATA_DIR` / `DOOMT_SRC_DIR` overrides stay supported — the installer test seam and the opt-in classic two-location install.
- **CI/releases**: GitHub Actions builds on tag for Linux x86_64, Linux aarch64, and macOS (arm64 + x86_64 as runners allow) and attaches Prebuilts to the Release. Windows has no native target; WSL is the documented path (Linux prebuilts cover it).
- **Licensing**: GPL-2.0 for the whole project, inherited from the Doom engine lineage.
- **Naming**: command and project are `doomt` (per the glossary; avoid `doom`, `tdoom`, `terminal-doom` — the last is another existing project's name).

## Testing Decisions

- **What makes a good test here**: only external behavior — bytes that would go to the terminal, key events delivered into the engine, audio samples delivered to the device — never engine internals, which are vendored 1993 code we don't modify and don't test.
- **Seam 1 — the DG contract**: each backend function is exercised against captured buffers and fakes: a synthetic framebuffer in → assert the exact ANSI escape-stream out; raw key bytes in → assert `DG_GetKey` events out; a fake clock → assert frame pacing. Fast, deterministic, needs no terminal, no WAD, no audio device. Runs on every CI platform. The renderer and input parser are kept as pure modules (input = byte stream in, events out; video = framebuffer in, byte buffer out) precisely to make this seam testable.
- **Seam 2 — pty end-to-end smoke**: the real binary runs attached to a pseudo-terminal with a scripted key stream; the test asserts frames are produced, input changes state (e.g., menu opens on Escape), and terminal state is restored on exit. Requires a WAD (the Shareware WAD) and a pty; runs in CI on Linux and macOS runners.
- **Prior art**: none in-repo (greenfield). kitty-doom's approach of testing VT-sequence handling against recorded byte streams is the closest published analog and our stylistic reference.

## Out of Scope

- Multiplayer / netplay (single-player v1; network code is the engine's heaviest unused subsystem).
- Mouse aiming or any terminal mouse support.
- Native Windows / Git Bash targets (WSL only, per decision).
- MIDI/soundfont synthesis of music beyond the OPL emulation (no timidity, no fluidsynth).
- A config file or runtime key remapping (fixed layout in v1; a remap feature is a future idea).
- Graphics protocols beyond half-blocks/ASCII (no sixel, no Kitty graphics protocol — possible future work; kitty-doom covers that niche).
- Mods/TCs beyond pointing `DOOMWADDIR` at a WAD.
- A GUI launcher, daemon, or anything beyond one binary.

## Further Notes

- Design provenance: every decision above was settled by interview in this session and recorded as ADRs 0001–0005 (0005: the doomt home replaces the bin-dir + data-dir install) and `GLOSSARY.md`; the reference-project study (doomgeneric, doom-ascii, terminal-doom, kitty-doom, Chocolate Doom) lives in `docs/references.md`.
- The novel contribution vs. existing projects is the distribution half: one-line install, prebuilt-first, auto-WAD, and terminal OPL music (no terminal Doom project currently ships music).
- Performance expectations from the design phase: prebuilt install ≈ 4MB download, sub-10s to play; Source fallback ≈ 6MB + 5–15s compile on a modern machine.
