# doomt — the real Doom, in your terminal

The actual 1993 id Software Doom engine (doomgeneric, pinned), rendered
into your terminal with half-block truecolor graphics, driven by your
keyboard, with sound effects and OPL music synthesized by the original
sound chip. One command to install; no system dependencies, no build
system, no WAD hunt.

```
curl -fsSL https://raw.githubusercontent.com/eigu47/terminal-doom/master/install.sh | bash
```

The installer downloads the right Prebuilt (~4 MB, sub-10s to play) for
your platform, the free shareware WAD (~4.2 MB), and launches the game.
If no Prebuilt matches your machine, it compiles from source instead
(needs a C compiler — see [Building from source](#building-from-source)).
Everything installs into the **doomt home**: `~/.cache/doomt` (or
`$XDG_CACHE_HOME/doomt`), an XDG-cache tree holding the binary, the WAD,
and the build sources. All of it is evictable — deleting the directory
uninstalls the game, and re-running the one-liner repairs it. Re-running
is also how you play again: a cache hit launches instantly. No `sudo`, no
package manager, no PATH changes — install and play are the same command.

## Platforms

| Platform           | Status      | Notes                                        |
| ------------------ | ----------- | -------------------------------------------- |
| Linux x86_64       | Prebuilt    | glibc-based distros                          |
| Linux aarch64      | Prebuilt    | incl. ARM servers and SBCs                   |
| macOS Apple silicon | Prebuilt   |                                              |
| macOS Intel        | Prebuilt    |                                              |
| Windows            | via WSL     | [Windows / WSL](#windows--wsl) below          |
| SSH                | works       | video streams to your terminal; use `DOOMT_NOAUDIO=1` on headless servers |

Terminals without truecolor or Unicode get an automatic ASCII fallback
(less pretty, still playable). Other architectures fall back to a
source compile.

## Controls

| Action                | Keys                                  |
| --------------------- | ------------------------------------- |
| Move forward / back   | `W` / `S` (or `Up` / `Down`)          |
| Strafe left / right   | `A` / `D`                             |
| Turn                  | `Left` / `Right`                      |
| Fire                  | `Space` or `Ctrl`                     |
| Use doors / switches  | `E`                                   |
| Run                   | `Shift`                               |
| Switch weapon         | `1` – `7`                             |
| In-game menu / quit   | `Escape`                              |

The controls screen shows once at first launch and is always available
with `doomt --controls`.

## Flags and environment

```
doomt --version       print the version and the engine pin
doomt --help          list all flags
doomt --controls      show the controls screen
doomt --no-music      disable OPL music (sound effects stay on)
```

| Variable         | Meaning                                                              |
| ---------------- | -------------------------------------------------------------------- |
| `DOOMWADDIR`     | point at your own WAD collection (full game, mods); wins over the auto-downloaded shareware WAD |
| `DOOMT_NOAUDIO=1`| force silent mode (headless servers, SSH without audio)              |
| `DOOMT_TRUECOLOR=1` | force the truecolor half-block render, overriding detection |
| `DOOMT_ASCII=1`  | force the plain-ASCII render                                         |

Detection is a three-tier ladder, each step claimed only by what the
environment actually advertises:

1. **Truecolor half-blocks** — the environment says truecolor
   (`COLORTERM=truecolor`/`24bit`, or a `truecolor`/`direct`/`kitty`
   TERM) plus a UTF-8 locale.
2. **256-color half-blocks** — no truecolor, but a `256color` TERM
   (tmux panes, ssh): same layout, palette colors. Visible banding in
   dark gradients.
3. **ASCII** — glyph shading, the last resort.

Nothing else is asked: doomt never queries the terminal, so startup is
instant in every setup. When the environment lies or stays silent
(tmux drops `COLORTERM` in panes, ssh does not forward it by default),
force the answer:

- `DOOMT_TRUECOLOR=1` renders truecolor half-blocks whatever the env
  said — the fix for setups that support truecolor and don't
  advertise it.
- `DOOMT_ASCII=1` forces the plain-ASCII render.

## Windows / WSL

doomt has no native Windows target; WSL is the supported path:

1. Install WSL (PowerShell, as Administrator): `wsl --install`
2. Open a WSL terminal (e.g. Ubuntu) and run the one-liner above.

Everything works inside WSL, including sound through the Windows audio
stack.

## The WAD

The installer auto-downloads the **Shareware WAD** (`doom1.wad`, v1.9 —
id Software's freely redistributable episode-one data file, ~4.2 MB) into
the doomt home (`~/.cache/doomt/`, or `$XDG_CACHE_HOME/doomt` when set),
verified against the canonical checksum
(md5 `f0cefca49926d00903cf57551d901abe`). It is downloaded once and
reused on re-runs; clearing your cache re-downloads it. Owners of the
full game: set `DOOMWADDIR` to your WAD directory (e.g.
`export DOOMWADDIR=~/games/doom` in your shell profile) and doomt plays
your WAD — the auto-downloaded shareware file never shadows it.

## Building from source

```
git clone https://github.com/eigu47/terminal-doom
cd terminal-doom && make
```

`make` downloads the doomgeneric engine at a pinned upstream commit
(never floating) plus the two single-file audio libraries, compiles
everything with your system C compiler into one self-contained binary,
and leaves `./doomt` behind. `make test` runs the full test suite.

## Layout

- `backend/` — the terminal backend we author: video, input, audio,
  WAD locating, and the doomgeneric porting layer
- `tests/` — the two test seams (contract tests + pty smoke) and the
  installer harness
- The Doom engine itself is *not* in the repo — it is fetched at the
  pin in `Makefile` (`ENGINE_COMMIT`) at build/install time

## License

GPL-2.0 (see [LICENSE](LICENSE)), inherited from the Doom engine
lineage that doomgeneric carries. The Doom shareware WAD is distributed
under id Software's shareware license, not the GPL.
