# 02: Closed video output

**What to build:** The terminal backend's video output becomes a black box: callers get three calls — open, draw one frame, close — and the internals (half-block rendering, buffer growth, resize re-fit, diff refresh, writing to stdout, the one-shot screen clear) become the module's secret. The `--test-pattern` caller shrinks to those three calls instead of reaching into struct fields by hand. No visible change in what appears on the terminal.

**Blocked by:** 01 (one Mode decision + one quit flag) — same backend glue files; must land after it.

**Status:** ready-for-agent

- [ ] The video output handle is opaque: grid, mode, buffer, and capacity are not reachable from outside the module.
- [ ] Open allocates with the mode already decided by ticket 01; draw-one-frame renders, re-fits the grid on resize, and writes the frame internally; close releases.
- [ ] The one-shot "clear screen" state lives inside the module.
- [ ] The test-pattern caller becomes open → draw → close, with no field access and no duplicated render/write steps.
- [ ] The video unit tests pass unchanged (the pure renderer and decision functions remain the test surface).
- [ ] ptytest and the run-through script pass unchanged and byte-for-byte (strict behavior freeze).

## Comments
