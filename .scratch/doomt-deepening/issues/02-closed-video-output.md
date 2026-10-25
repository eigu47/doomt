# 02: Closed video output

**What to build:** The terminal backend's video output becomes a black box: callers get three calls — open, draw one frame, close — and the internals (half-block rendering, buffer growth, resize re-fit, diff refresh, writing to stdout, the one-shot screen clear) become the module's secret. The `--test-pattern` caller shrinks to those three calls instead of reaching into struct fields by hand. No visible change in what appears on the terminal.

**Blocked by:** 01 (one Mode decision + one quit flag) — same backend glue files; must land after it.

**Status:** resolved

- [x] The video output handle is opaque: grid, mode, buffer, and capacity are not reachable from outside the module.
- [x] Open allocates with the mode already decided by ticket 01; draw-one-frame renders, re-fits the grid on resize, and writes the frame internally; close releases.
- [x] The one-shot "clear screen" state lives inside the module.
- [x] The test-pattern caller becomes open → draw → close, with no field access and no duplicated render/write steps.
- [x] The video unit tests pass unchanged (the pure renderer and decision functions remain the test surface).
- [x] ptytest and the run-through script pass unchanged and byte-for-byte (strict behavior freeze).

## Comments

**Implementation note (2026-10-25, agent):**

What landed, per the settled design:

- **`backend/backend.h` (closed):** the public `struct video_output { grid, mode, buf, cap }` is replaced by `typedef struct video_output video_output;` — the handle is opaque, and the header says so (file-top comment cites the deepening spec, Ticket 2). The interface is three calls: `backend_video_open(enum video_mode mode, int wipe_first)` returning a handle or NULL, `backend_video_frame(video_output *vo, const pixel_t *src, int src_w, int src_h)`, and `backend_video_close(video_output *vo)` (NULL-safe). `backend_video_refresh` is deleted (absorbed). One open entry point, justified: `wipe_first` is a single boolean of per-handle state, not a variant of what open does — two wrappers would duplicate the doc, not the work.
- **`backend/backend.c` (the module's secret):** the full struct lives here with `int wipe_pending` added. `backend_video_open` probes the grid (`terminal_grid()`), sizes and allocates the buffer (NULL, handle freed, on malloc failure — today's -1), stores `wipe_pending = wipe_first`. `backend_video_frame` runs the old DG_DrawFrame sequence in order: NULL-handle/NULL-src guard → the one-shot wipe (`"\033[2J\033[H"` via raw write(2), flag cleared) → re-fit (`terminal_grid()`, update grid, realloc-grow when larger, -1 on realloc failure — grid is updated first, exactly as the old `backend_video_refresh` did, so the next frame retries the grow) → `video_render` into the internal buffer → raw write(2) of >0 bytes. Returns 0 when a frame was written, -1 when not (realloc failure or truncation — either way the old code wrote no bytes that pass, and callers ignore it). Raw write(2) semantics kept exactly: stdout is in raw mode; no stdio, no flushes.
- **`backend/backend.c` (DG layer):** `static video_output *screen;` (pointer, was by-value). `DG_Init` = `term_enter()` → `backend_decide_mode()` → `backend_video_open(mode, 1)`; on NULL, the existing "doomt: could not allocate the frame buffer" message + exit(1) (atexit `term_leave` still restores the terminal). `DG_DrawFrame` shrinks to one `backend_video_frame` call, return ignored (a lost frame is drawn again next tic, as before). The `cleared` static and the inline clear write moved into the module.
- **`backend/main.c`:** `run_test_pattern()` = `backend_video_open(backend_decide_mode(), 0)` → NULL → the existing "doomt: out of memory sizing the frame buffer" message + return 1 → `paint_test_pattern()` → one `backend_video_frame(vo, pattern, PATTERN_W, PATTERN_H)`; nonzero → close + the existing "doomt: frame did not fit the render buffer" message + return 1 → close → return 0. No field access; the render and fwrite steps left main.c (the bytes reach stdout via the same raw write(2) inside the module — byte-identical, see below).
- **`GLOSSARY.md`:** new "Video output" entry (open → draw one frame → close, internals private); the "Mode decision" entry's avoid line drops the open/refine split that ticket 01/02 removed.

Not touched (as scoped): video.{c,h}, tests/videotest.c, term.*, input.*, Makefile.

Testing (behavior freeze verified three ways):

- **videotest:** rebuilt unchanged, 71 checks, all green; its output is byte-identical to the pre-change baseline (`cmp` clean) — the pure renderer and decision functions remain the whole test surface.
- **`--test-pattern`:** byte-for-byte identical output to a binary built from the pre-change tree (`git archive` scratch build, `cmp` clean, 35514 bytes) — in particular no leading `\033[2J\033[H` gained (the `wipe_first = 0` path).
- **pty gate (raw stream):** scripted pty runs (80x24, fixed WAD, fresh temp HOME, probe answered, Ctrl-C quit) captured before and after. Baseline-vs-baseline established the only nondeterminism: the engine's own startup text contains an ASLR zone-memory pointer, and the capture's torn last frame differs with Ctrl-C timing. With pointers masked and torn tails excluded, every frame segment of the new builds matches the baseline pool exactly, and the wipe appears exactly once per run at the same offset (immediately before the first frame).
- **Full suite:** `sh tests/run.sh` — 40 passed; both pty smokes pass; the only failure is the known audiotest wall-clock flake (`mix: engine-side calls never stall on the callback`, real-WAD variant this run), which passes standalone on rerun (54 checks, rc 0; 3/3 direct reruns) — environmental on this loaded machine, ticket-05 scope, not chased per the ticket-01 note.
