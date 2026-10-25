# 02: Video — Half-blocks + ASCII fallback

**What to build:** The video half of the Terminal backend, kept pure: a synthetic framebuffer in, terminal byte stream out. The renderer converts the engine's native-resolution framebuffer into Half-block rendering (two vertical pixels per cell, 24-bit truecolor), scaled and aspect-corrected with letterboxing to a given terminal size. On terminals without truecolor or Unicode it renders an ASCII-glyph shading fallback instead. Demo: `doomt --test-pattern` fills your terminal with the rendered pattern at your terminal's size.

**Blocked by:** 01 (Buildable skeleton at the Engine pin).

**Status:** resolved (implemented; see Comments)

- [x] Renderer is a pure module: framebuffer in → escape-sequence buffer out (Seam 1), unit-tested without a real terminal
- [x] Contract tests assert the exact byte stream for known framebuffers: truecolor half-block output, letterbox placement, aspect-correct scaling
- [x] `doomt --test-pattern` renders a recognizable pattern sized to the terminal
- [x] Non-truecolor / non-Unicode terminal detection switches to ASCII glyph shading; fallback path has its own contract tests
- [x] Output performance: a full frame renders fast enough for a 20fps+ game loop (benchmark smoke, not a strict gate)

## Comments

- Implemented on 2026-10-24, TDD at the spec's pre-agreed Seam 1. New files: `backend/video.h`/`video.c` (the pure renderer: `video_detect_mode`, `video_place`, `video_render`, `video_render_capacity`), `backend/backend.h` (terminal probe + capability detection shared by CLI and DG layer), `tests/videotest.c` (22 contract/benchmark checks, built by `make build/videotest`), and new sections in `tests/run.sh`.
- Byte-stream contract: per frame, one cursor move per cell row (`\x1b[<row>;1H`), truecolor SGR `38;2` (top pixel) + `48;2` (bottom pixel) + `▀` per image cell, reset+space for letterbox cells, trailing reset. ASCII mode emits no attribute escapes: one luminance glyph per cell from the fixed ramp ` .:-=+*#%@`, spaces for letterbox, VT100 cursor positioning only. `video_render` is all-or-nothing (returns 0 on truncation; callers size their buffer once from `video_render_capacity`).
- Placement: source display aspect is fixed at 4:3 (Doom's 320x200 stretched; the engine's 640x400 doubles it); fit is integer math with the caller's cell aspect (per-cell, measured from the pty's pixel size when available via `video_cell_aspect_pct`, else 200%). 80x24 at 200% cells → 64x24 image at x=8; narrower/taller terminals letterbox vertically.
- Capability detection is a pure function of TERM/COLORTERM/locale strings (truecolor = COLORTERM truecolor/24bit or TERM truecolor/direct/kitty; unicode = UTF-8 locale), so the fallback decision is contract-tested without a terminal.
- `--test-pattern` bypasses the engine: it paints a red-top/blue-bottom, white-bordered 640x400 buffer and renders one frame at the terminal's size (pct-probed TIOCGWINSZ, then COLUMNS/LINES, then 80x24). Verified through a real pty: 1536 half-block glyphs on an 80x24 pty (64x24 image).
- DG_DrawFrame is now wired: renders `DG_ScreenBuffer` to stdout through the same renderer, re-probing the terminal's size and mode every frame (`backend_video_refresh`), so a resize re-fits the picture on the next frame (spec stories 15–16).
- Review fixes folded in: capacity upper bound raised to the true worst case (all-white frame, 40 B/cell) with an all-white contract test; pty cell aspect corrected to per-cell math; the CLI and DG layer share one `video_output` state (probe + mode + sized buffer) instead of duplicated startup code; dead sample-clamps removed; `run.sh` gained a `check_not_match` helper.
- Performance: 100 full frames of 640x400 → 80x24 in ~85ms (~0.9ms/frame), far inside the 20fps+ budget.
- Follow-up (user report, colors missing in tmux): the detection only
  trusts what the environment says, and tmux drops `COLORTERM` in panes,
  so a truecolor setup over tmux/SSH mis-detects as ASCII. Added
  `DOOMT_TRUECOLOR=1` / `DOOMT_ASCII=1` overrides in `backend.c`
  (documented in `--help` and the README; `run.sh` pins both), keeping
  the detection itself unchanged.
- Superseded (2026-10-25): ticket 07 replaces the override-as-answer
  with layered detection — the terminal is asked for itself
  (XTGETTCAP) or, inside tmux, tmux is asked what the outer terminal
  reported (`client_termfeatures`). The overrides remain as the last
  word, not the fix.
