# Spec: env-only Mode decision — the Capability probe retired

Status: resolved

## Problem Statement

Ticket 07 added a Capability probe (and later, a tmux CLI adapter) to upgrade
detection: when the environment stayed silent about truecolor, doomt asked the
terminal itself — one XTGETTCAP poll to direct terminals, one `tmux display -p`
call inside tmux. Working through the deepening review, the maintainer rejected
the design on its own merits:

- Checking specifically for tmux (`$TMUX` set → run a `tmux display` command)
  is coupling to one muxer's private interface. tmux is not standard enough to
  deserve its own detection branch, and misses render as 256 palette colors —
  which the maintainer explicitly accepts.
- No mainstream TUI app waits synchronously on a capability query the way
  doomt's 500 ms window did. ncurses trusts terminfo; most modern apps trust
  `COLORTERM`; Neovim applies query answers asynchronously, mid-session.
  A bounded synchronous window at every launch pays its full cost precisely
  on terminals that silently cannot answer — the wrong terminals.

The environment can lie or stay silent (`tmux-256color`, ssh dropping
`COLORTERM`). The `DOOMT_TRUECOLOR`/`DOOMT_ASCII` overrides already exist as
the honest fix for exactly those cases.

## Solution

The decision becomes env-only, the ncurses-classic shape: `TERM`, `COLORTERM`,
and the locale set the floor; the overrides force the answer. No query bytes
are ever sent, no reply parser exists, no window is ever waited out, and no
adapter seam is needed — `video_decide` keeps its signature minus the
real-terminal flag and the probe function pointer.

- The probe type, reply parser, upgrade step, query, both adapters,
  `term_raw_active`, and both timeout macros are deleted outright.
- Tests keep the env ladder and the overrides; the probe/parse/tmux-stub
  suites go with the code, and the pty smoke now asserts the negative:
  the XTGETTCAP query never appears in the output stream.
- GLOSSARY loses the "Capability probe" entry; "Mode decision" and the
  256-color tier are rewritten around the env.

Player-visible consequence (the accepted one): a terminal whose env does not
advertise truecolor renders at the 256 tier or ASCII even when it could do
truecolor; `DOOMT_TRUECOLOR=1` remains the fix.

## Testing Decisions

- videotest keeps the env-floor ladder and override tests through
  `video_decide`; probe upgrade/guard/parse tests are removed with the code.
- The pty smoke asserts the decision is byte-silent: no `DCS +q` query bytes
  on the wire for any env, on any floor.
- The rest of the suite runs unchanged; the renderer contract tests are
  untouched (they already took the mode explicitly).
- README and `--help` no longer describe probing; the overrides are the
  documented answer for environments the ladder cannot see.

## Out of Scope

- Any rendering change in any mode; the renderer is byte-frozen.
- A generic probe with a shorter window (rejected alternative).
- Probing "only from an ASCII floor" (rejected alternative).
- Engine, WAD, installer, and audio changes of any kind.
