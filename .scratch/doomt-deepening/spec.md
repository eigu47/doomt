# Spec: architecture deepening — one decision, closed headers

Status: ready-for-agent

## Problem Statement

An architecture review of the terminal backend (after tickets 07/08) found that the
work of recent tickets spread single concepts across several modules, and that three
modules publish their internals in their headers:

- **Picking the render mode** (the Mode decision: env strings, then the Capability
  probe may upgrade, then `DOOMT_TRUECOLOR`/`DOOMT_ASCII` overrides) is assembled in
  four places. A smaller copy of the decision already drifted: `--test-pattern`
  decides from the environment only and never probes. Anyone changing "when do we
  ask the terminal?" must remember every copy.
- "Wants to quit" is three booleans in three modules, merged in a fourth, with a
  cross-forwarding hack between them.
- Three headers (the video output struct, the input parser struct, the audio mixer
  struct) publish internal state that no caller reads — the callers reach in by hand
  and duplicate steps that the owning module should do internally.

The player sees none of this; the pain is for the maintainer and for the agent that
will implement future tickets: changes are not local, and the drift above shows the
copy problem is real, not theoretical.

## Solution

Deepen the flagged modules so each concept has one home and each header shows only
the small interface callers actually use. Three tickets, in order:

1. **One Mode decision.** A single function decides the mode, called exactly once at
   startup. The "ask the terminal" step is passed in as a function pointer (the
   Capability probe seam); `--test-pattern` uses the same decision. Along the same
   files: the three quit booleans collapse into one tiny quit module.
2. **Closed video output.** The video output struct becomes opaque; callers get
   open / draw-one-frame / close, and the drawing internals are the module's secret.
3. **Closed input and mixer.** The input parser and the audio mixer become opaque
   heap handles; their headers shrink to the functions callers use today.

Zero user-visible behavior change: the game renders, sounds, and quits identically.

## User Stories

1. As a maintainer, I want the Mode decision to live in one module, so that changing
   when or how we probe the terminal touches one file.
2. As a maintainer, I want `--test-pattern` to go through the same decision as the
   game, so that the two paths cannot drift apart again.
3. As a maintainer, I want "mode is decided once" enforced by construction, so that
   no comment-only rule can be forgotten.
4. As a maintainer, I want the terminal probes behind one seam, so that adding a new
   way to ask the terminal means adding an adapter, not editing the decision.
5. As a maintainer, I want one quit module, so that every exit path (signal,
   Ctrl-C, engine menu) is visible in one place.
6. As a maintainer, I want the video output struct opaque, so that buffer growth,
   diff refresh, and write ordering are changed in one module.
7. As a maintainer, I want the input parser's state private, so that no other file
   can accidentally corrupt parser invariants.
8. As a maintainer, I want the audio mixer's lock private, so that thread-safety is
   guaranteed by the module, not by every caller's discipline.
9. As an agent implementing a future ticket, I want each concept concentrated in one
   module, so that I can understand a change site without bouncing across files.
10. As an agent implementing a future ticket, I want headers that show only what
    callers use, so that I don't have to read internal state machines to call a
    module.
11. As a player, I want this refactor to change nothing, so that my game, controls,
    and terminal behavior stay exactly as they are.
12. As a tester, I want the ptytest suite to stay byte-for-byte green, so that the
    freeze is checked mechanically, not by trust.
13. As a test author, I want to test the whole mode ladder with a fake probe
    function, so that no real terminal is needed for decision tests.
14. As a builder (source-fallback path), I want no new compile-time dependencies, so
    that installs keep working on plain machines.

## Implementation Decisions

**Ticket 1 — Mode decision seam + quit module**

- A `video_decide` function: takes the environment strings, an is-a-real-terminal
  check, and a probe function pointer; returns the final mode. One call, made once
  at startup, after raw mode is on (the probe needs raw mode, which is why the
  decision happens there).
- Inside `video_decide`: the `DOOMT_TRUECOLOR`/`DOOMT_ASCII` override is decisive
  and applied once — a forced answer short-circuits the probe round (no query
  bytes, no wait), since probes only upgrade and could never improve a forced
  mode (settled during implementation: a forced answer short-circuits the probe
  round — probes only upgrade — restoring master's no-query behavior under
  `DOOMT_TRUECOLOR`; the double application becomes one application by
  construction).
- The probe seam is a **single function pointer** returning a probe result the video
  module parses. Two real adapters satisfy it: the direct-terminal XTGETTCAP poll
  and the tmux CLI query. A no-op adapter serves tests. The adapters self-guard
  (do nothing when there is no tty or raw mode is off).
- The previous open-then-refine split disappears: the mode is decided first, then
  the video output opens (allocates) with the decided mode. Mode is never re-decided
  on resize; resize re-fits the grid only.
- The probe result struct and the existing detect/parse/upgrade/locale helper
  functions stop being part of the video module's public interface; the header keeps
  the renderer half and the one decision call.
- `--test-pattern` calls the same decision path. Behavior under `make test` is
  unchanged (no tty → probe silent → env floor stands).
- A quit module with `quit_request(cause)` / `quit_pending()`, its own small files.
  Writers: the terminal signal handler, the Ctrl-C-in-stream path, the engine's
  at-exit hook. The forward-one-flag-into-another hack is deleted; the backend glue
  holds no quit state.
- Ticket 1's changes land in the same modules Ticket 2 touches; Ticket 2 is blocked
  by it.

**Ticket 2 — opaque video output** (blocked by Ticket 1)

- The video output struct becomes opaque. Interface: open (returns a handle or
  fills one pointer out), `frame(handle, source pixels, width, height)` — renders,
  re-fits on resize, writes the frame to stdout, all internally — and close.
- Grid, mode, buffer, and capacity stop being public. The one-shot "clear screen"
  state moves inside the module.
- The test-pattern caller becomes open → frame → close.

**Ticket 3 — opaque input parser, opaque mixer** (independent halves, one ticket)

- The input parser becomes a heap handle: new/free plus the existing five functions
  (feed, poll, exit-requested, layout key, event struct). The parser state machine
  (CSI accumulator, held bits, pending-release ring, queue rings, escape timeouts)
  and its size constants become private. A single internal dispatch helper replaces
  the three verbatim copies of the typed-event dispatch.
- The audio mixer becomes a heap handle: new/free plus the existing control
  functions and the render entry point. Its header stops including the OPL player
  header; the OPL player's header remains available to the engine sound glue, which
  is its remaining consumer (the GENMIDI bank type).
- The one-call-per-pass-through mixers stay (they mirror the engine's fixed
  music-module contract) but as implementation detail, not public face.

**Cross-cutting**

- Strict behavior freeze: no escape-sequence, timing, ordering, or output changes.
- Heap-handle style chosen over caller-declared storage: the malloc failure paths
  are trivial (hundreds of bytes) and the interface stays clean.
- No new compile-time or vendored dependencies; the single-file-library rule
  (per ADR-0003) is untouched.

## Testing Decisions

- Good tests here check external behavior through a module's interface, not
  internal fields; the interface is the test surface. After this work, the private
  state is unreachable from tests by construction — that is the point.
- **Decision ladder**: the existing video unit tests drive the decision through
  `video_decide` with a fake probe adapter, covering env floor, probe upgrade,
  overrides, unicode, and the no-tty path — no real terminal needed. Prior art:
  the existing pure-function ladder tests they replace.
- **Freeze enforcement**: the ptytest end-to-end suite runs unchanged and must stay
  green, including its exact escape-sequence teardown assertions and the tmux stub
  coverage (the tmux CLI parser keeps only this end-to-end coverage, by decision).
- **Mechanical updates**: the input unit tests and audio unit tests keep their
  current interfaces, adjusting for opaque handles. The loop and WAD tests are
  untouched. The run-through script's `--test-pattern` tier pinning stays green.
- Untested after this work (as before, accepted): the engine sound glue and the
  audio device open; they remain thin glue around tested pieces.

## Out of Scope

- The tty stream module (one owner for stdin reads/drains and stdout writes) —
  explicitly skipped: with only today's consumers it would be a seam with one
  adapter. Revisit if a fourth terminal-I/O consumer appears.
- Any behavior change, feature, performance work, or new escape sequences.
- The stale build-comment about the sound feature flag (a one-line doc fix anyone
  can do; not part of these tickets).
- The mixer render lock's granularity (whole-render hold is fine while game calls
  are short; revisit only if audio glitches appear).
- Engine, WAD, installer, and distribution changes of any kind.

## Further Notes

- Vocabulary for the tickets: module / interface / implementation / depth / seam /
  adapter / leverage / locality (codebase-design), and the domain terms in
  `GLOSSARY.md` — in particular the new **Mode decision** entry, which records the
  decided-once rule this spec turns into code.
- Respects ADR-0001 (doomgeneric + terminal backend), ADR-0003 (C, hand-rolled VT
  layer), and ADR-0004 (audio over the pinned libraries). No ADR is reopened.
- The review that produced these candidates is preserved as an HTML report
  (temporary file, not in the repo); the six candidates, of which five are in scope
  here and one (tty stream) is out of scope.
