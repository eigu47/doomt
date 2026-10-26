# Playing and building — details

Reference detail trimmed from the README.

## Render modes

doomt never queries the terminal — startup is instant in every setup. The
render mode is picked once at startup from a three-tier ladder, each step
claimed only by what the environment actually advertises:

1. **Truecolor half-blocks** — the environment says truecolor
   (`COLORTERM=truecolor`/`24bit`, or a `truecolor`/`direct`/`kitty`
   TERM) plus a UTF-8 locale.
2. **256-color half-blocks** — no truecolor, but a `256color` TERM
   (tmux panes, ssh): same layout, palette colors. Visible banding in
   dark gradients.
3. **ASCII** — glyph shading, the last resort (for terminals without
   truecolor or Unicode).

When the environment lies or stays silent (tmux drops `COLORTERM` in
panes, ssh does not forward it by default), force the answer:

- `DOOMT_TRUECOLOR=1` renders truecolor half-blocks whatever the env
  said — the fix for setups that support truecolor and don't advertise it.
- `DOOMT_ASCII=1` forces the plain-ASCII render.

## The WAD in full

The installer auto-downloads the **Shareware WAD** (`doom1.wad`, v1.9 —
id Software's freely redistributable episode-one data file, ~4.2 MB) into
the doomt home, verified against the canonical checksum
(md5 `f0cefca49926d00903cf57551d901abe`). It is downloaded once and
reused on re-runs; clearing your cache re-downloads it.

Owners of the full game: set `DOOMWADDIR` to your WAD directory (e.g.
`export DOOMWADDIR=~/games/doom` in your shell profile) and doomt plays
your WAD — the auto-downloaded shareware file never shadows it.

## The doomt home

Everything installs into the doomt home: `~/.cache/doomt` (or
`$XDG_CACHE_HOME/doomt`), an XDG-cache tree holding the binary, the WAD,
and the build sources. All of it is evictable — deleting the directory
uninstalls the game, and re-running the one-liner repairs it. Re-running
is also how you play again: a cache hit launches instantly.

## Source build details

`make` downloads the doomgeneric engine at a pinned upstream commit
(never floating) plus the two single-file audio libraries, compiles
everything with your system C compiler into one self-contained binary.
The engine itself is not in the repo — it is fetched at the pin in the
`Makefile` (`ENGINE_COMMIT`) at build/install time.

Repo layout:

- `backend/` — the terminal backend we author: video, input, audio,
  WAD locating, and the doomgeneric porting layer
- `tests/` — the two test seams (contract tests + pty smoke) and the
  installer harness
