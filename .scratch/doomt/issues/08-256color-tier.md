# 08: Video — a 256-color tier between truecolor and ASCII

**What to build:** A middle render mode: the same half-block layout
(`▀`, two pixels per cell, same placement math) with 256-color SGRs
(`38;5;n` / `48;5;n`) instead of 24-bit ones. It lights up everywhere
256 colors are already known — tmux panes (`tmux-256color`), ssh
sessions — with **no probes, no tmux cooperation, no overrides**. The
detection becomes a three-step ladder: truecolor → 256 → ASCII, each
step claimed only by what the layer below actually advertises.

**Why:** ticket 02 specced exactly two modes; 256-color quantization
was judged a visible compromise (Doom's light tables produce smooth
dark falloffs that band on the xterm cube). But the two-mode ladder
leaves a huge cliff: tmux 3.4 witholds truecolor without config
(ticket 07's finding), and the fallback throws away *all* color.
A 256 tier costs banding, not the picture.

**Design notes:**
- RGB → palette: nearest level of the 6×6×6 cube (levels
  0/95/135/175/215/255), per channel, indices 16–231. The system
  colors 0–15 are theme-dependent — never used. The grayscale ramp
  232–255 is left alone for now (cube black/white edges cover the
  extremes).
- The probe (ticket 07) is extended, not duplicated: the XTGETTCAP
  query also asks `Co` (colors), and the reply parse fills both
  dimensions (truecolor and colors256); a `Co=256` answer claims the
  tier, an `RGB=8` answer still wins. Yes beats no beats unknown
  across per-name replies.
- Probe answers can upgrade 256 → truecolor (ssh with
  `TERM=xterm-256color` whose terminal answers `RGB=8`).

**Blocked by:** 07 (probe).

**Status:** resolved (implemented; see Comments)

- [x] `VIDEO_MODE_256` renders the same half-block stream with 256-color
  SGRs; exact-byte contract test; palette index helper contract-tested
- [x] Detection ladder: env (`256color` in TERM) claims the tier; the
  probe's `Co` answer claims it when TERM is silent; probes still
  upgrade it to truecolor
- [x] Letterbox and trailing reset behave like the truecolor mode
- [x] pty end-to-end: `TERM=xterm-256color` with no COLORTERM and no
  reply renders `38;5;` frames (probe still sent, hoping for a
  truecolor upgrade); a truecolor reply on the same env upgrades to
  `38;2;`
- [x] README documents the three-tier ladder

## Comments

- Implemented on 2026-10-25. The renderer gained `video_256_index`
  (nearest cube level per channel, thresholds 48/116/156/196/236) and
  `emit_cell_halfblock` now takes the mode: 256 emits
  `\x1b[38;5;<f>;48;5;<b>m▀`, truecolor as before; letterbox and
  trailing reset shared by both color modes. `video_render_capacity`
  needed no change (the 24-bit SGR is still the worst case).
- Detection: `video_detect_mode` claims the tier on a Unicode locale +
  `256color` in TERM (covers `tmux-256color`); the XTGETTCAP query was
  extended to `RGB;Co;Tc` (xterm answers the two it knows before
  echoing the unknown Tc; kitty/foot answer per name) and the parse
  now fills `struct video_probe { truecolor, colors256 }` — yes beats
  no beats unknown across replies, so an unknown-Tc echo cannot
  clobber an RGB=8. A truecolor yes ends the probe immediately; only
  the tier needs both answers.
- `backend_refine_video_mode` runs from ASCII *and* from the 256 tier
  (an ssh `TERM=xterm-256color` upgrades to truecolor when the real
  terminal answers `RGB=8`); the tmux CLI path maps the feature token
  `256` to the tier.
- Tests: videotest.c at 64 checks (mode ladder incl. tmux-256color and
  xterm-ghostty, probe reply shapes incl. Co, palette indices, exact
  256-tier byte stream, capacity); ptytest.py 37 (256 tier from env,
  truecolor upgrade over it, vt100 ASCII, tmux stub); run.sh pins the
  tier via --test-pattern (38;5 present, no 38;2).
- Known limit, accepted: the probe runs even when the tier was
  claimed from TERM, so a terminal with no XTGETTCAP and no truecolor
  (st, older alacritty-less setups) pays the 500 ms window once at
  startup before first frame; under tmux the CLI path keeps it cheap.
