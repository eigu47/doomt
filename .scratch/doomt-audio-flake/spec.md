# Spec: deflake the audiotest stress stall check

Status: resolved

## Problem Statement

`tests/audiotest.c`'s stress check — "mix: engine-side calls never stall on
the callback" — is a scheduling lottery, not a lock-ordering test. It spawns
an unpaced spinning render thread, then measures the wall time of 300
engine-side mix calls against a 30 s budget. Whether the spinning thread
hogs the lock between each call is up to the scheduler, so the measured loop
time is bimodal: the whole binary finishes in ~4.7 s when the draws go the
test's way and ~36 s when they do not, tripping the budget in roughly 2 of
5 runs on an idle 8-vCPU box (load average ~1). The budget has been bumped
before — the check's own comment records a previous 10 s trip "under load" —
so widening it again only moves the cliff.

A genuine lock-ordering stall is unbounded and would hang or blow *any*
budget, so the check's intent is preserved by measuring how long one
engine-side call can wait, not how unlucky 300 calls get in aggregate.

## Solution

The stress test keeps its shape — one render thread, 300 start/param/stop
calls, both checks — but the flake source is removed:

- The render thread is paced: it sleeps a small interval between renders
  instead of spinning unpaced, so engine-side calls no longer race a thread
  that wants the lock 100% of the time.
- The stall check measures the **maximum single engine-side call latency**
  (clock around each of the 300 iterations, keep the max) against a budget
  sized to absorb scheduling noise — a lock-ordering stall, being unbounded,
  still fails it immediately.

No production code changes: `mix.c` and its locking are presumed correct;
the test is the suspect.

## Testing Decisions

- The stress check passes on repeated isolated runs (10/10 targeted) on the
  box that reproduced the flake, and the binary's runtime is no longer
  bimodal (~5 s, not ~36 s).
- `mix: no render call overruns its buffer's worth of time` stays as is —
  it bounds the render side and is not the flake.
- The rest of the audio suite runs unchanged.
- `make test` green end to end.

## Out of Scope

- Any change to mixer locking, pacing, or buffer behavior (ticket 03's
  contract).
- Reworking the other audiotest checks.
- Making the callback thread's cadence realistic in production — the test
  thread only.
