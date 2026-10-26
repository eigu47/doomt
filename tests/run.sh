#!/bin/sh
# doomt test runner — build smoke, binary-CLI smoke, Seam 1 contract
# tests, and the Seam 2 pty end-to-end smoke.
#
# Ticket-01 acceptance tests (build, --version/--help, fail-fast
# paths), ticket-02 video contract tests, ticket-03 input/loop
# contract tests + pty smoke, ticket-04 WAD locating, and ticket-05
# audio contract tests:
#   - make fetches the engine at the Engine pin and compiles one doomt binary
#   - doomt --version prints the project version
#   - doomt --help lists known flags
#   - missing compiler / failed engine download fail fast with clear messages
#   - video contract: framebuffer in -> exact escape-stream out
#   - input contract: raw key bytes in -> key events out (fake clock)
#   - loop pacing: frames one frame-time apart under a fake clock
#   - wad contract: search order in -> chosen path or precise error out
#   - audio contract: lumps/scores in -> asserted samples out, no device
#   - installer: prebuilt->wad->idempotent->fallback->no-cc paths
#     (sandboxed, stubbed curl/make — no network)
#   - pty smoke: controls screen, WAD discovery, gameplay input, clean
#     teardown — with audio (real device or silent fallback) and forced
#     silent mode (DOOMT_NOAUDIO=1)
#
# Everything but the pty smokes runs without a terminal, a WAD, or an
# audio device; the pty smokes need python3 and a WAD (they skip with a
# clear note when either is missing).

set -u
cd "$(dirname "$0")/.."

pass=0
fail=0

ok()   { pass=$((pass + 1)); echo "ok - $1"; }
bad()  { fail=$((fail + 1)); echo "not ok - $1"; }
check() { # check <name> <condition...>
  name=$1; shift
  if "$@"; then ok "$name"; else bad "$name"; fi
}
check_match() { # check_match <name> <pattern> <output>
  if printf '%s\n' "$3" | grep -Eqi -- "$2"; then ok "$1"; else bad "$1"; fi
}
check_not_match() { # check_not_match <name> <pattern> <output>
  if printf '%s\n' "$3" | grep -Eqi -- "$2"; then bad "$1"; else ok "$1"; fi
}

# --- Build + binary CLI ------------------------------------------------------

check "make produces a doomt binary" make -s

if [ -x ./doomt ]; then
  ok "doomt is executable"
else
  bad "doomt is executable"
fi

version_out=$(./doomt --version 2>&1); version_rc=$?
check "--version exits 0" test "$version_rc" -eq 0
check_match "--version prints 'doomt <x.y.z>'" '^doomt [0-9]+\.[0-9]+\.[0-9]+' "$version_out"

help_out=$(./doomt --help 2>&1); help_rc=$?
check "--help exits 0" test "$help_rc" -eq 0
check_match "--help mentions --version" '--version' "$help_out"
check_match "--help mentions --help" '--help' "$help_out"
check_match "--help mentions --test-pattern" '--test-pattern' "$help_out"
check_match "--help mentions --controls" '--controls' "$help_out"
check_match "--help mentions --no-music" '--no-music' "$help_out"

# --- --test-pattern: the renderer demo, sized to the terminal -----------------
# COLUMNS/LINES stand in for a real terminal size (main.c probes the pty
# first, these env vars are the documented fallback).

tp_out=$(COLUMNS=100 LINES=10 TERM=xterm-256color COLORTERM=truecolor \
  LANG=C.UTF-8 ./doomt --test-pattern 2>&1); tp_rc=$?
check "--test-pattern exits 0" test "$tp_rc" -eq 0
check_match "--test-pattern emits the half-block glyph" '▀' "$tp_out"
check_match "--test-pattern emits truecolor foreground" '38;2;255;0;0' "$tp_out"
check_match "--test-pattern emits truecolor background" '48;2;0;0;255' "$tp_out"
check_match "--test-pattern positions rows from the terminal size" '\[10;1H' "$tp_out"

tp_ascii=$(TERM=vt100 LC_ALL=C ./doomt --test-pattern 2>&1); tp_ascii_rc=$?
check "--test-pattern on a dumb terminal exits 0" test "$tp_ascii_rc" -eq 0
check_not_match "ascii fallback emits no truecolor sequences" '38;2;' "$tp_ascii"
check_not_match "ascii fallback emits no unicode half-blocks" '▀' "$tp_ascii"
check_not_match "ascii fallback emits no palette sequences" '38;5;' "$tp_ascii"
check_match "ascii fallback emits the glyph ramp" '[.:=*#@]' "$tp_ascii"
check_match "ascii fallback positions rows" '\[1;1H' "$tp_ascii"

# The 256-color tier (ticket 08): a 256color TERM claims it with no
# COLORTERM — the environment is the whole decision (doomt-env-decision).
tp_256=$(env -u COLORTERM COLUMNS=100 LINES=10 \
  TERM=xterm-256color LANG=C.UTF-8 ./doomt --test-pattern 2>&1)
check "--test-pattern exits 0 on the 256 tier" test $? -eq 0
check_not_match "256 tier emits no truecolor sequences" '38;2;' "$tp_256"
check_match "256 tier emits palette sequences" '38;5;[0-9]+' "$tp_256"
check_match "256 tier emits the half-block glyph" '▀' "$tp_256"

# The DOOMT_TRUECOLOR/DOOMT_ASCII overrides force the mode regardless of
# what the environment says (tmux drops COLORTERM in panes; ssh does not
# forward it).
tp_force=$(TERM=vt100 LC_ALL=C DOOMT_TRUECOLOR=1 ./doomt --test-pattern 2>&1)
check_match "DOOMT_TRUECOLOR=1 forces the truecolor render" '38;2;255;0;0' "$tp_force"
tp_noforce=$(TERM=vt100 LC_ALL=C DOOMT_ASCII=1 ./doomt --test-pattern 2>&1)
check_match "DOOMT_ASCII=1 forces the plain-ASCII render" '[.:=*#@]' "$tp_noforce"

# --- Fail-fast paths ---------------------------------------------------------

# No compiler on PATH -> clear message, nonzero exit.  A mostly-empty PATH
# keeps make itself runnable while hiding cc; this must fail before any
# download happens, even on a tree that hasn't fetched the engine yet.
fakebin=$(mktemp -d /tmp/doomt-fakebin.XXXXXX)
ln -s "$(command -v make)" "$fakebin/make"
no_cc=$(PATH="$fakebin" HOME=/nonexistent make -s 2>&1); no_cc_rc=$?
rm -rf "$fakebin"
check "build fails without a compiler" test "$no_cc_rc" -ne 0
check_match "no-compiler message names the problem" compiler "$no_cc"
if printf '%s\n' "$no_cc" | grep -qi 'downloading'; then
  bad "no-compiler failure happens before any download"
else
  ok "no-compiler failure happens before any download"
fi

# Unreachable upstream -> clear message, nonzero exit.  A scratch
# ENGINE_DIR forces the fetch to actually run; the real build is untouched.
scratchdir="build/test-fail.$$"
bad_net=$(make ENGINE_DIR="$scratchdir" ENGINE_URL='https://codeload.invalid/doomgeneric/tar.gz/pin' -s 2>&1)
bad_net_rc=$?
rm -rf "$scratchdir" "$scratchdir".tar.gz
check "engine download failure exits nonzero" test "$bad_net_rc" -ne 0
check_match "failed-fetch message names the problem" 'download|network' "$bad_net"

# --- Seam 1: contract tests (pure modules, fake clock) -------------------------

# contract_suite <name> <target>
contract_suite() {
  name=$1; target=$2
  if make -s "$target"; then
    out=$("./$target" 2>&1); rc=$?
    check "$name contract tests pass" test "$rc" -eq 0
    if [ "$rc" -ne 0 ]; then
      printf '%s\n' "$out" | grep '^not ok' >&2 || true
    fi
  else
    bad "$name contract tests compile"
  fi
}

contract_suite video build/videotest
contract_suite input build/inputtest
contract_suite "loop pacing" build/looptest
contract_suite "wad locating" build/wadtest
contract_suite audio build/audiotest

# The audio contract tests also take a real WAD when one is around:
# the GENMIDI bank, a real MUS score, and a real DS lump decoded and
# rendered for real. Several WAD names are probed — the Shareware WAD
# is the expected one, but a full game's WAD carries the same data.
for name in doom1.wad doom.wad doom2.wad freedoom1.wad; do
  for wad in "${XDG_CACHE_HOME:-$HOME/.cache}/doomt/$name" \
	"$HOME/.local/share/doomt/$name" \
	"${DOOMWADDIR:-}/$name" "$name"; do
    if [ -f "$wad" ]; then
      if out=$(./build/audiotest "$wad" 2>&1); then
        ok "audio contract tests pass on the real WAD"
      else
        bad "audio contract tests pass on the real WAD"
        printf '%s\n' "$out" | grep '^not ok' >&2 || printf '%s\n' "$out" >&2
      fi
      break 2
    fi
  done
done

# --- Seam 2: pty end-to-end smoke ----------------------------------------------

# pty_suite <name> [env prefix assignments] — the pty smoke run in a
# given audio configuration (the machine's own device, or forced
# silent via DOOMT_NOAUDIO=1).
pty_suite() {
  name=$1; shift
  if command -v python3 >/dev/null 2>&1; then
    pty_out=$(env "$@" python3 tests/ptytest.py 2>&1); pty_rc=$?
    if [ "$pty_rc" -eq 0 ]; then
      ok "$name"
    else
      bad "$name"
      printf '%s\n' "$pty_out" | grep -E '^(not ok|Traceback)' >&2 || printf '%s\n' "$pty_out" >&2
    fi
  else
    echo "skip - $name (python3 not on PATH)"
  fi
}

pty_suite "pty smoke passes"
pty_suite "silent-mode pty smoke passes" DOOMT_NOAUDIO=1

# --- Installer (ticket 06) ------------------------------------------------------

# The installer harness is fully sandboxed (stubbed curl/make, fake
# HOME), so it runs with no network and touches no real paths.
if sh tests/installtest.sh; then
  ok "installer tests pass"
else
  bad "installer tests pass"
fi

# Rest of the suite assumes a built binary; leave it behind.

echo
if [ "$fail" -eq 0 ]; then
  echo "all tests passed ($pass)"
  exit 0
fi
echo "$fail test(s) failed ($pass passed)"
exit 1
