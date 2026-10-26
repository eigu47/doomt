# doomt

`doomt` runs the real Doom engine inside a terminal: one `curl | bash` line installs a Prebuilt (Source fallback otherwise) into the doomt home, downloads the Shareware WAD, and plays with ANSI truecolor rendering.

## Language

**doomt**:
The command name and project name. Nothing lands on PATH (ADR-0005): the one-liner is the run command — re-running it launches the game; `doomt --controls` and `doomt --version` name the binary's flags directly.
_Avoid_: tdoom, terminal-doom (another project's name; our repo is eigu47/doomt), doom (clashes with other tools)

**Terminal backend**:
The platform layer implementing doomgeneric's four functions (draw frame, poll keys, sleep, time) using terminal I/O instead of SDL.
_Avoid_: renderer (that's the video half of the backend)

**Half-block rendering**:
Drawing two vertical pixels per terminal cell using `▀`/`▄` Unicode half-blocks with 24-bit color. Doubles effective vertical resolution.
_Avoid_: ASCII mode (that's the fallback path for terminals without Unicode/truecolor)

**Prebuilt**:
A binary for a specific OS/arch produced by GitHub Actions on a git tag and attached to a Release. The installer tries a Prebuilt first.
_Avoid_: release binary, artifact

**Source fallback**:
The installer path when no Prebuilt matches the platform: download the engine code at a pinned upstream commit and compile it together with the backend using the system C compiler.

**Engine pin**:
The specific upstream doomgeneric commit the installer downloads. Floating upstream would let upstream changes break installs.
_Avoid_: version pinning of the WAD (the WAD is data, never versioned with the engine)

**doomt home**:
The single per-user directory holding the whole install and all data — binary, Shareware WAD, source-fallback tree, controls marker: `$XDG_CACHE_HOME/doomt`, else `~/.cache/doomt`. An XDG-cache tree by convention: evictable by any cache cleaner; deleting it uninstalls the game, and the installer repairs it. The one-liner is the run command; nothing lands on PATH.
_Avoid_: bin dir, install directory, data dir / per-user data directory (the old two-location model the cache home replaced)

**Shareware WAD**:
`doom1.wad`, the freely redistributable Doom episode 1 data file (~3.5MB), auto-downloaded at install time into the doomt home and verified against the canonical checksum.
_Avoid_: ROM, game data

**OPL music**:
In-game music synthesized by emulating the original Yamaha OPL2 chip (single-file Nuked-OPL3 emulator) inside the miniaudio stream. No soundfonts or external deps.
_Avoid_: MIDI music, soundtrack

**Audio stream**:
The one audio stream the whole game plays through: miniaudio's device callback pulls mixed sound effects and OPL music from the pure mixer (mix.c) on its own thread. When no device exists the game runs silent; `DOOMT_NOAUDIO=1` forces that path.
_Avoid_: sound server, audio backend (that's miniaudio, the compiled-in library)

**Controls screen**:
The key-layout help shown once at first launch (a marker file in the doomt home records having seen it), before the engine starts, waiting on Enter. Also available with `doomt --controls`.
_Avoid_: tutorial, splash screen

**Kitty keyboard protocol**:
The terminal extension doomt requests at startup (`CSI >11u`) so keys arrive as codes with explicit press/repeat/release event types. Without it, terminals send only legacy bytes and presses, and the parser falls back to timed releases extended by auto-repeat.
_Avoid_: kitty protocol support claims (we only *request* it; unsupported terminals ignore the request)

**256-color tier**:
The middle render mode (ticket 08): the same half-block layout with xterm-256 palette SGRs (`38;5;n`/`48;5;n`), claimed wherever a `256color` TERM (tmux panes, ssh) already proves 256 colors from the environment alone. Quantizes to the 6×6×6 cube (indices 16–231, nearest level per channel); bands in dark gradients; strictly between truecolor and ASCII.
_Avoid_: 256-color truecolor (that is the palette tier, not 24-bit), fallback (that is ASCII mode)

**Mode decision**:
The one call that picks the render mode, made once at startup: the `DOOMT_TRUECOLOR`/`DOOMT_ASCII` override is decisive and applied first — a forced answer is final. Otherwise env strings (TERM, COLORTERM, the locale's Unicode-ness) set the floor: truecolor half-blocks, the 256-color tier, or ASCII. The environment is never asked anything — no capability queries, no reply windows (doomt-env-decision); where it lies or stays silent (tmux panes, ssh), the overrides are the fix. The decision is made exactly once and every caller (game init, `--test-pattern`) uses the same one; nothing re-decides on resize.
_Avoid_: detection split across steps, re-probing (sizing) per resize, env-only copies of the ladder, override-last phrasing, tmux-specific branches ($TMUX couplings), asking the terminal itself

**Video output**:
The terminal backend's closed video half (deepening ticket 02): callers open it against the terminal's current grid at the decided Mode, hand it one frame at a time (it renders, re-fits the grid on resize, and writes the escape bytes to stdout itself), and close it. The grid, Mode, buffer, capacity, and the one-shot clear-screen state are the module's secret; the pure renderer and the Mode decision remain the test surface.
_Avoid_: open/refresh/close split, reaching into the frame buffer by hand, test-pattern caller doing its own render/write

**Input parser**:
The terminal backend's closed input half (deepening ticket 03): an opaque heap handle the caller feeds the terminal's raw key bytes and a time in milliseconds; poll delivers one engine key event per call and a flag answers the Ctrl-C question. The escape state machine, held-key bits, pending-release ring, event queue rings, and their size constants are the module's secret; the layout table (`input_layout_key`) and the key-event struct remain the test surface.
_Avoid_: caller-sized parser structs, reaching into parser state

**Mixer**:
The backend's closed audio half (deepening ticket 03): an opaque heap handle opened at a rate (optionally with the GENMIDI bank attached) that the device callback renders through and the engine's sound modules drive — sfx channel start/params/stop, the music controls, render. The mutex and the OPL player state are the module's secret; the GENMIDI bank type reaches the engine sound glue through the player header (`oplmus.h`) directly.
_Avoid_: locking the mixer's mutex from outside, mixer structs by value, the mixer header pulling in the OPL player
