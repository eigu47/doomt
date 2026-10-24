# doomt

`doomt` runs the real Doom engine inside a terminal: one `curl | bash` line installs a prebuilt binary (source fallback), downloads the shareware WAD, and plays with ANSI truecolor rendering.

## Language

**doomt**:
The command name and project name. Users run `doomt` after install.
_Avoid_: tdoom, terminal-doom (repo name only), doom (clashes with other tools)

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

**Shareware WAD**:
`doom1.wad`, the freely redistributable Doom episode 1 data file (~3.5MB), auto-downloaded at install time to `~/.local/share/doomt/`.
_Avoid_: ROM, game data

**OPL music**:
In-game music synthesized by emulating the original Yamaha OPL2 chip (single-file Nuked-OPL3 emulator) inside the miniaudio stream. No soundfonts or external deps.
_Avoid_: MIDI music, soundtrack
