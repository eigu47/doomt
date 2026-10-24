# 02: Video — Half-blocks + ASCII fallback

**What to build:** The video half of the Terminal backend, kept pure: a synthetic framebuffer in, terminal byte stream out. The renderer converts the engine's native-resolution framebuffer into Half-block rendering (two vertical pixels per cell, 24-bit truecolor), scaled and aspect-corrected with letterboxing to a given terminal size. On terminals without truecolor or Unicode it renders an ASCII-glyph shading fallback instead. Demo: `doomt --test-pattern` fills your terminal with the rendered pattern at your terminal's size.

**Blocked by:** 01 (Buildable skeleton at the Engine pin).

**Status:** ready-for-agent

- [ ] Renderer is a pure module: framebuffer in → escape-sequence buffer out (Seam 1), unit-tested without a real terminal
- [ ] Contract tests assert the exact byte stream for known framebuffers: truecolor half-block output, letterbox placement, aspect-correct scaling
- [ ] `doomt --test-pattern` renders a recognizable pattern sized to the terminal
- [ ] Non-truecolor / non-Unicode terminal detection switches to ASCII glyph shading; fallback path has its own contract tests
- [ ] Output performance: a full frame renders fast enough for a 20fps+ game loop (benchmark smoke, not a strict gate)
