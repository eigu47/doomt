#!/bin/sh
# installer tests (ticket 06) — install.sh run end-to-end inside a
# sandbox: fake HOME, overridden install dirs, and stubbed curl/make
# on PATH so no real network is touched. The stub curl serves fixture
# files matched by URL shape (the same shapes the real endpoints have)
# and can be told to fail each URL class, which drives the Prebuilt →
# source-fallback path and the failure messages without a network.
#
# Scenarios:
#   - Prebuilt path: binary + verified WAD installed, game not launched
#   - idempotency: re-run downloads nothing and changes nothing
#   - corrupt-WAD repair: a bad WAD is deleted and re-verified
#   - Prebuilt 404 → source fallback compiles and installs
#   - Prebuilt 404 + no compiler → fails before downloading anything
#   - default destinations: the doomt home (XDG cache) with and without
#     XDG_CACHE_HOME
#   - release resolution failure → precise message, DOOMT_VERSION escape
#   - install.sh syntax parses (sh -n)
#
# The WAD fixture is the real shareware WAD when one is already in the
# user data dir, else a generated stub whose expected size/md5 are
# handed to the installer through its documented DOOMT_WAD_* overrides.

set -u
cd "$(dirname "$0")/.."

pass=0
fail=0
ok()   { pass=$((pass + 1)); echo "ok - $1"; }
bad()  { fail=$((fail + 1)); echo "not ok - $1"; }
check() {
  name=$1; shift
  if "$@"; then ok "$name"; else bad "$name"; fi
}

# md5_of <file> — the installer's own tool-portable hash helper.
md5_of() {
  if command -v md5sum >/dev/null 2>&1; then
    md5sum "$1" 2>/dev/null | cut -d ' ' -f 1
  elif command -v md5 >/dev/null 2>&1; then
    md5 -q "$1" 2>/dev/null
  fi
}

SANDBOX=$(mktemp -d /tmp/doomt-inst.XXXXXX)
trap 'rm -rf "$SANDBOX"' EXIT

FIXTURES=$SANDBOX/fixtures
FAKEBIN=$SANDBOX/fakebin
ONLYBIN=$SANDBOX/onlybin
LOG=$SANDBOX/log
BIN=$SANDBOX/bin
DATA=$SANDBOX/data
mkdir -p "$FIXTURES" "$FAKEBIN" "$ONLYBIN" "$SANDBOX/home"

: > "$LOG"

# --- fixtures ------------------------------------------------------------------

# A Prebuilt stand-in: small, executable, and answers --version the
# way the real binary does (the version the installer pins below).
cat > "$FIXTURES/prebuilt" <<'EOF'
#!/bin/sh
if [ "${1:-}" = "--version" ]; then
	echo "doomt ${DOOMT_TEST_FAKE_VERSION:?}"
	exit 0
fi
exit 0
EOF
chmod +x "$FIXTURES/prebuilt"

# A source-tree stand-in: the only file install.sh reads before make
# is the Makefile (for the engine pin), and the stub make below
# produces the binary.
mkdir -p "$FIXTURES/repo"
echo 'ENGINE_COMMIT := 0000000000000000000000000000000000000000' \
	> "$FIXTURES/repo/Makefile"
tar -czf "$FIXTURES/src.tar.gz" -C "$FIXTURES" repo

# A WAD-archive stand-in matching the real Debian orig-tarball layout:
# the real shareware WAD when one is around, else a generated stub
# whose size/md5 are handed to the installer via DOOMT_WAD_*.
mkdir -p "$FIXTURES/deb/doom-wad-shareware-1.9.fixed"
REAL_WAD="${XDG_CACHE_HOME:-$HOME/.cache}/doomt/doom1.wad"
[ -f "$REAL_WAD" ] || REAL_WAD="$HOME/.local/share/doomt/doom1.wad"
if [ -f "$REAL_WAD" ]; then
	cp "$REAL_WAD" \
		"$FIXTURES/deb/doom-wad-shareware-1.9.fixed/doom1.wad"
	WAD_SIZE=4196020
	WAD_MD5=f0cefca49926d00903cf57551d901abe
else
	printf 'IWAD' > "$FIXTURES/deb/doom-wad-shareware-1.9.fixed/doom1.wad"
	dd if=/dev/zero bs=1024 count=4 2>/dev/null \
		>> "$FIXTURES/deb/doom-wad-shareware-1.9.fixed/doom1.wad"
	WAD_SIZE=$(wc -c < "$FIXTURES/deb/doom-wad-shareware-1.9.fixed/doom1.wad")
	WAD_MD5=$(md5_of "$FIXTURES/deb/doom-wad-shareware-1.9.fixed/doom1.wad")
fi
tar -czf "$FIXTURES/wad.tar.gz" -C "$FIXTURES/deb" doom-wad-shareware-1.9.fixed

# --- stubs -----------------------------------------------------------------------

# Stub curl: mirrors the real curl's failure behavior (exit 22, the
# message on stderr) for URLs the harness tells it to fail, and
# otherwise copies the matching fixture into the -o destination.
cat > "$FAKEBIN/curl" <<'EOF'
#!/bin/sh
echo "curl $*" >> "${DOOMT_TEST_LOG:?}"
dest=
url=
w=
while [ $# -gt 0 ]; do
	case $1 in
	-o) shift; dest=$1 ;;
	-w) shift; w=$1 ;;
	*) url=$1 ;;
	esac
	shift
done
fail() {
	echo "curl: (22) The requested URL returned error: 404" >&2
	exit 22
}
case "$url" in
*/releases/latest)
	[ "${DOOMT_TEST_NO_VERSION:-0}" = 1 ] && fail
	if printf '%s' "$w" | grep -q url_effective; then
		printf '%s' "https://github.com/eigu47/terminal-doom/releases/tag/${DOOMT_TEST_TAG:-v9.9.9}"
	fi
	exit 0 ;;
*/releases/download/*)
	[ "${DOOMT_TEST_NO_PREBUILT:-0}" = 1 ] && fail
	cp "${DOOMT_TEST_FIXTURES:?}/prebuilt" "$dest" ;;
*/archive/refs/tags/*)
	[ "${DOOMT_TEST_NO_SOURCE:-0}" = 1 ] && fail
	cp "${DOOMT_TEST_FIXTURES:?}/src.tar.gz" "$dest" ;;
*doom-wad-shareware*)
	[ "${DOOMT_TEST_NO_WAD:-0}" = 1 ] && fail
	cp "${DOOMT_TEST_FIXTURES:?}/wad.tar.gz" "$dest" ;;
*) fail ;;
esac
EOF
chmod +x "$FAKEBIN/curl"

# Stub make: "compiles" by writing a version-answering binary into the
# source tree, the way the real make leaves ./doomt behind.
cat > "$FAKEBIN/make" <<'EOF'
#!/bin/sh
echo "make $*" >> "${DOOMT_TEST_LOG:?}"
cat > ./doomt <<'BIN'
#!/bin/sh
if [ "${1:-}" = "--version" ]; then
	echo "doomt 9.9.9"
	exit 0
fi
exit 0
BIN
chmod +x ./doomt
EOF
chmod +x "$FAKEBIN/make"

# A compiler-free PATH for the no-compiler fallback scenario: the
# system copies of the tools install.sh uses, minus cc/gcc/clang.
for c in sh tar sed grep cp mv rm mkdir chmod md5sum md5 wc head cat \
	uname cut tr; do
	if p=$(command -v "$c" 2>/dev/null); then
		ln -s "$p" "$ONLYBIN/$c"
	fi
done

# --- helpers ---------------------------------------------------------------------

# run_install [scenario env=value ...] — one sandboxed install.sh run.
run_install() {
	env PATH="$FAKEBIN:$PATH" \
		HOME="$SANDBOX/home" \
		DOOMT_BIN_DIR="$BIN" \
		DOOMT_DATA_DIR="$DATA" \
		DOOMT_SRC_DIR="$DATA/src" \
		DOOMT_NO_LAUNCH=1 \
		DOOMT_VERSION=v9.9.9 \
		DOOMT_TEST_FAKE_VERSION=9.9.9 \
		DOOMT_WAD_SIZE="$WAD_SIZE" \
		DOOMT_WAD_MD5="$WAD_MD5" \
		DOOMT_TEST_LOG="$LOG" \
		DOOMT_TEST_FIXTURES="$FIXTURES" \
		"$@" \
		sh install.sh 2>&1
}

downloads() { grep -c '^curl ' "$LOG"; }
downloads_matching() { grep -c "^curl .*$1" "$LOG"; }

# --- syntax ----------------------------------------------------------------------

if sh -n install.sh; then
	ok "install.sh parses as POSIX sh"
else
	bad "install.sh parses as POSIX sh"
fi

# --- scenario 1: Prebuilt path ---------------------------------------------------
out=$(run_install); rc=$?
check "prebuilt install succeeds" test "$rc" -eq 0
check "prebuilt installed at the bin dir" test -x "$BIN/doomt"
check "WAD installed in the data dir" test -f "$DATA/doom1.wad"
if printf '%s\n' "$out" | grep -q 'downloading the Prebuilt'; then
	ok "prebuilt download was announced"
else
	bad "prebuilt download was announced"
fi
if printf '%s\n' "$out" | grep -q 'shareware WAD'; then
	ok "WAD download was announced"
else
	bad "WAD download was announced"
fi
check "WAD matches the expected md5" test "$(md5_of "$DATA/doom1.wad")" = "$WAD_MD5"
check "prebuilt path makes no make call" \
	sh -c "! grep -q '^make ' '$LOG'"

prebuilt_downloads=$(downloads_matching 'releases/download')
check "exactly one prebuilt download" test "$prebuilt_downloads" -eq 1
wad_downloads=$(downloads_matching 'doom-wad-shareware')
check "exactly one WAD download" test "$wad_downloads" -eq 1

# --- scenario 2: idempotent re-run -----------------------------------------------
before_bin=$(md5sum "$BIN/doomt" | cut -d ' ' -f 1)
before_wad=$(md5sum "$DATA/doom1.wad" | cut -d ' ' -f 1)
before_downloads=$(downloads "$LOG")
out=$(run_install); rc=$?
check "re-run succeeds" test "$rc" -eq 0
check "re-run downloads nothing" test "$(downloads "$LOG")" -eq "$before_downloads"
check "re-run leaves the binary alone" \
	test "$before_bin" = "$(md5_of "$BIN/doomt")"
check "re-run leaves the WAD alone" \
	test "$before_wad" = "$(md5_of "$DATA/doom1.wad")"
if printf '%s\n' "$out" | grep -q 'already installed'; then
	ok "re-run reports the binary is already installed"
else
	bad "re-run reports the binary is already installed"
fi

# --- scenario 3: corrupt-WAD repair ----------------------------------------------
before_downloads=$(downloads "$LOG")
printf 'this is not a wad' > "$DATA/doom1.wad"
out=$(run_install); rc=$?
check "re-run after WAD corruption succeeds" test "$rc" -eq 0
check "corrupt WAD was re-downloaded" \
	test "$(downloads_matching 'doom-wad-shareware')" -eq $((wad_downloads + 1))
check "repaired WAD matches the expected md5" \
	test "$(md5_of "$DATA/doom1.wad")" = "$WAD_MD5"

# --- scenario 4: Prebuilt 404 → source fallback -----------------------------------
rm -rf "$BIN" "$DATA" "$LOG"; : > "$LOG"
out=$(run_install DOOMT_TEST_NO_PREBUILT=1); rc=$?
check "source fallback install succeeds" test "$rc" -eq 0
check "fallback binary installed" test -x "$BIN/doomt"
check "fallback binary answers --version" \
	test "$(DOOMT_TEST_FAKE_VERSION=9.9.9 "$BIN/doomt" --version | head -n 1)" = "doomt 9.9.9"
check "fallback ran make" test "$(grep -c '^make ' "$LOG")" -ge 1
if printf '%s\n' "$out" | grep -q 'falling back to compiling from source'; then
	ok "fallback is announced as a fallback"
else
	bad "fallback is announced as a fallback"
fi
if printf '%s\n' "$out" | grep -q '0000000000000000000000000000000000000000'; then
	ok "fallback announces the engine pin before building"
else
	bad "fallback announces the engine pin before building"
fi
check "fallback installs a verified WAD" \
	sh -c "echo '$WAD_MD5' | grep -q \"\$(md5sum '$DATA/doom1.wad' | cut -d ' ' -f 1)\""

# --- scenario 5: Prebuilt 404 + no compiler → fail before any download ------------
rm -rf "$BIN" "$DATA"   # fresh so the binary step must run (and fail)
out=$(run_install \
	"PATH=$FAKEBIN:$ONLYBIN" \
	DOOMT_TEST_NO_PREBUILT=1); rc=$?
check "no-compiler fallback exits nonzero" test "$rc" -ne 0
if printf '%s\n' "$out" | grep -qi 'no C compiler'; then
	ok "no-compiler message names the problem"
else
	bad "no-compiler message names the problem"
fi
if printf '%s\n' "$out" | grep -qi 'build-essential\|xcode-select'; then
	ok "no-compiler message names the fix"
else
	bad "no-compiler message names the fix"
fi
if printf '%s\n' "$out" | grep -q 'doomt source'; then
	bad "no-compiler failure happens before the source download"
else
	ok "no-compiler failure happens before the source download"
fi

# --- scenario 6: default destinations (the doomt home / XDG cache) ----------------
# With no dir overrides at all, everything lands in the doomt home: the
# XDG cache. XDG_CACHE_HOME wins; its absence falls back to ~/.cache/doomt.
out=$(run_install XDG_CACHE_HOME="$SANDBOX/cache" \
	DOOMT_BIN_DIR= DOOMT_DATA_DIR= DOOMT_SRC_DIR=); rc=$?
check "cache-home install succeeds" test "$rc" -eq 0
check "binary installed in the doomt home (XDG cache)" \
	test -x "$SANDBOX/cache/doomt/doomt"
check "WAD in the doomt home (XDG cache)" \
	test -f "$SANDBOX/cache/doomt/doom1.wad"
out=$(run_install XDG_CACHE_HOME= \
	DOOMT_BIN_DIR= DOOMT_DATA_DIR= DOOMT_SRC_DIR=); rc=$?
check "cache-home install succeeds without XDG_CACHE_HOME" test "$rc" -eq 0
check "binary in ~/.cache/doomt under the fake HOME" \
	test -x "$SANDBOX/home/.cache/doomt/doomt"
check "WAD in ~/.cache/doomt" test -f "$SANDBOX/home/.cache/doomt/doom1.wad"
# The default destination covers the source fallback too: engine tree
# at <home>/src, binary at <home>/doomt (no dir overrides anywhere).
out=$(run_install DOOMT_TEST_NO_PREBUILT=1 XDG_CACHE_HOME="$SANDBOX/cache2" \
	DOOMT_BIN_DIR= DOOMT_DATA_DIR= DOOMT_SRC_DIR=); rc=$?
check "cache-home source fallback succeeds" test "$rc" -eq 0
check "fallback binary lands in the doomt home" \
	test -x "$SANDBOX/cache2/doomt/doomt"
check "fallback source tree lives in the doomt home" \
	test -d "$SANDBOX/cache2/doomt/src"
check "fallback WAD lands in the doomt home" \
	test -f "$SANDBOX/cache2/doomt/doom1.wad"

# --- scenario 7: release resolution failure --------------------------------------
out=$(run_install DOOMT_TEST_NO_VERSION=1 DOOMT_VERSION=); rc=$?
check "release-resolution failure exits nonzero" test "$rc" -ne 0
if printf '%s\n' "$out" | grep -q 'DOOMT_VERSION'; then
	ok "resolution failure names the DOOMT_VERSION escape"
else
	bad "resolution failure names the DOOMT_VERSION escape"
fi

# --- summary ---------------------------------------------------------------------
echo
if [ "$fail" -eq 0 ]; then
	echo "all installer tests passed ($pass)"
	exit 0
fi
echo "$fail installer test(s) failed ($pass passed)"
exit 1
