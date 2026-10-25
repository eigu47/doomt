# 01: One Mode decision + one quit flag

**What to build:** Startup picks the render mode through a single decision function, called exactly once, instead of an open-then-refine split with a second env-only copy for `--test-pattern`. The "ask the terminal" step (the Capability probe) is a function passed in as an argument, so the direct-terminal probe and the tmux probe both plug into the same slot and tests can pass a fake. All three exit paths — signal, Ctrl-C in the key stream, engine menu quit — write to one tiny quit module instead of three booleans in three modules. The player sees zero difference.

**Blocked by:** None (can start immediately).

**Status:** claimed

- [ ] A single decision function takes the env strings, a real-terminal check, and a probe function pointer, and returns the final mode: env detection as floor, probe may upgrade (ASCII → 256 → truecolor), `DOOMT_TRUECOLOR`/`DOOMT_ASCII` override last, applied once.
- [ ] The decision call happens once at startup, after raw mode is on; the decide-then-refine split is gone; terminal resize never re-decides the mode.
- [ ] Two real adapters satisfy the probe function-pointer seam: the direct-terminal XTGETTCAP poll and the tmux CLI query; both self-guard (silent when no tty or raw mode off).
- [ ] `--test-pattern` goes through the same decision path; under the test runner (no tty) the mode equals today's env-floor result.
- [ ] The probe result type and the detect/parse/upgrade/locale helpers are no longer public; the video header keeps the renderer half plus the one decision call.
- [ ] A quit module offers `quit_request(cause)` / `quit_pending()`; the signal handler, the Ctrl-C stream path, and the engine at-exit hook all use it; the forward-one-flag-into-another hack is deleted and the backend glue holds no quit state.
- [ ] Video unit tests drive the whole ladder through the decision function with a fake probe adapter (no real terminal needed) and pass.
- [ ] ptytest and the run-through script pass unchanged and byte-for-byte (strict behavior freeze).

## Comments
