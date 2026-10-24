#!/bin/sh
# doomt test runner — build smoke and binary-CLI smoke.
#
# These are the ticket-01 acceptance tests:
#   - make fetches the engine at the Engine pin and compiles one doomt binary
#   - doomt --version prints the project version
#   - doomt --help lists known flags
#   - missing compiler / failed engine download fail fast with clear messages
#
# (The spec's named seams — the DG contract and the pty smoke — get their
# own suites with topics 02 and 03; this file predates those hooks.)
#
# Everything here runs without a terminal, a WAD, or an audio device.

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
check_match "ascii fallback emits the glyph ramp" '[.:=*#@]' "$tp_ascii"
check_match "ascii fallback positions rows" '\[1;1H' "$tp_ascii"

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

# --- Seam 1: video module contract tests -------------------------------------

check "video contract tests compile" make -s build/videotest
video_out=$(./build/videotest 2>&1); video_rc=$?
check "video contract tests pass" test "$video_rc" -eq 0
if [ "$video_rc" -ne 0 ]; then
  printf '%s\n' "$video_out" | grep '^not ok' >&2 || true
fi

# Rest of the suite assumes a built binary; leave it behind.

echo
if [ "$fail" -eq 0 ]; then
  echo "all tests passed ($pass)"
  exit 0
fi
echo "$fail test(s) failed ($pass passed)"
exit 1
