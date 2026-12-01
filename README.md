# doomt — the real Doom, in your terminal

The actual 1993 id Software Doom engine, rendered in truecolor half-blocks in your terminal,
with sound and OPL music. One command to install — no dependencies, no build system, no WAD hunt.

```
curl eiguchipablo.dev/doom | bash
```

Or
```
curl -fsSL https://raw.githubusercontent.com/eigu47/doomt/main/install.sh | bash
```

The installer downloads a ~4 MB Prebuilt for your platform and the free shareware
WAD (`doom1.wad`, ~4.2 MB), then launches the game; if no Prebuilt matches, it
compiles from source. Everything lands in `~/.cache/doomt` — deleting it uninstalls,
re-running the one-liner repairs or relaunches. No `sudo`, no PATH changes; install
and play are the same command.

## Platforms

| Platform            | Status   | Notes                                     |
| ------------------- | -------- | ----------------------------------------- |
| Linux x86_64        | Prebuilt | glibc-based distros                       |
| Linux aarch64       | Prebuilt | incl. ARM servers and SBCs                |
| macOS Apple silicon | Prebuilt |                                           |
| macOS Intel         | Prebuilt |                                           |
| Windows             | via WSL  | [Windows / WSL](#windows--wsl)            |
| SSH                 | works    | use `DOOMT_NOAUDIO=1` on headless servers |

Non-truecolor terminals get an automatic ASCII fallback; other architectures fall back to a source compile.

## Controls

| Action               | Keys                         |
| -------------------- | ---------------------------- |
| Move forward / back  | `W` / `S` (or `Up` / `Down`) |
| Strafe left / right  | `A` / `D`                    |
| Turn                 | `Left` / `Right`             |
| Fire                 | `Space` or `Ctrl`            |
| Use doors / switches | `E`                          |
| Run                  | `Shift`                      |
| Switch weapon        | `1` – `7`                    |
| In-game menu / quit  | `Escape`                     |

Shown once at first launch; `doomt --controls` brings it up any time.

## Flags and environment

Flags: `--version`, `--help`, `--controls`, `--no-music` — see `doomt --help`.

| Variable            | Meaning                                            |
| ------------------- | -------------------------------------------------- |
| `DOOMWADDIR`        | point at your own WAD collection (full game, mods) |
| `DOOMT_NOAUDIO=1`   | force silent mode                                  |
| `DOOMT_TRUECOLOR=1` | force the truecolor render                         |
| `DOOMT_ASCII=1`     | force the plain-ASCII render                       |

## Windows / WSL

1. Install WSL (PowerShell, as Administrator): `wsl --install`
2. Open a WSL terminal and run the one-liner above.

## Building from source

```
git clone https://github.com/eigu47/doomt
cd doomt && make
```

`make` fetches the pinned doomgeneric engine, compiles everything into one
self-contained binary, and leaves `./doomt` behind. `make test` runs the
test suite.

## License

GPL-2.0 (see [LICENSE](LICENSE)), inherited from the Doom engine lineage.
The shareware WAD is under id Software's shareware license, not the GPL.
