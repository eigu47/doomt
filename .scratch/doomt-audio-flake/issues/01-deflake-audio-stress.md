# 01: Deflake the audiotest stress stall check

**What to build:** Rework `tests/audiotest.c`'s "mix: engine-side calls
never stall on the callback" check so it measures lock health, not the
scheduler's mood: pace the render thread (sleep between renders instead of
spinning unpaced) and assert on the maximum single engine-side call latency
across the 300 iterations instead of total loop wall time. A real
lock-ordering stall is unbounded and must still fail immediately. No
`mix.c` changes.

**Blocked by:** None (can start immediately).

**Status:** resolved

- [x] The stress render thread is paced (bounded sleep between renders, no unpaced spin).
- [x] The stall check keeps a max single-call latency across the 300 start/params/stop iterations and fails on a pathological per-call budget; the "never stall" intent (an unbounded hang cannot pass) survives.
- [x] `mix: no render call overruns its buffer's worth of time` untouched.
- [x] The budget comment in the test is rewritten to describe the new measurement (the old 30 s wall-time rationale is gone with the wall-time check).
- [x] audiotest passes 10/10 isolated runs on a previously-failing box; whole-binary runtime stops being bimodal (~5 s, never ~36 s).
- [x] Full `make test` green.

## Comments

**Implementation note (2026-10-26, agent):**

- `tests/audiotest.c` only; no production changes (`mix.c` untouched, as scoped).
- `render_thread` paces itself with a 1 ms `nanosleep` between renders (matching the interval the engine-side warmup loop already uses), so it no longer contends for the lock 100% of the time.
- The engine-side loop clocks around each of the 300 start/param/stop iterations and keeps the max; the check is now `max_call_ms < 250.0`. The 250 ms cap sits far above what a few scheduler timeslices can cost against a lock held for microseconds, while a real lock-ordering stall — being unbounded — still hangs the test or trips the cap immediately. The 30 s wall-time measurement and its budget-rationale comment are gone.
- `mix: no render call overruns its buffer's worth of time` (render-side 50 ms cap) is byte-identical; pacing only affects the gaps *between* renders, not the per-render timing it measures.
- Acceptance: 10/10 isolated audiotest runs green at 1.33–1.61 s each (previously ~4.7 s best case, ~36 s worst case); the run-to-run spread is gone. Full `make test` green end to end.

**Review-fix pass (2026-10-26, agent):**

- The budget comment now says "one engine-side iteration (start/param/stop)" rather than "one call" — the clock wraps each of the 300 iterations, which the spec's own parenthetical sanctions and which can only make the measurement more conservative.
- The pacing comment no longer claims device-buffer fidelity (the sleep is 1 ms, the buffer ~11.6 ms); it states the actual point — the thread wants the lock only between renders, and only the interleave is under test.
- Duplicated the timespec→ms delta twice in one file, so it's extracted to an `elapsed_ms(t0, t1)` helper (used by both `render_thread` and the engine-side loop; the pre-existing variant in `videotest.c` is out of scope for this ticket).
- Re-verified: audiotest 5/5 green at 1.40–1.54 s; full `make test` green.
- Left alone (standards review, judgement): the shared `{ 0, 1000000 }` literal (two sites, tiny); the `Status: resolved` label, which follows the wayfinding convention and the precedent in `doomt-env-decision` — a candidate tidy-up for `triage-labels.md` someday, not this ticket.
