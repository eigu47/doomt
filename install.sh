#!/bin/sh
# doomt installer — the one-liner's other half.
#
#   curl -fsSL https://raw.githubusercontent.com/eigu47/terminal-doom/master/install.sh | bash
#
# What it does, announced in full before anything is downloaded:
#   1. installs the doomt binary: a Prebuilt for your OS/arch is
#      downloaded from GitHub Releases; if no Prebuilt matches or the
#      download fails, the source fallback fetches this repo at the
#      release tag and the Doom engine at the pinned upstream commit
#      (the Makefile owns the pin; this script never duplicates it),
#      then compiles everything with the system C compiler.
#      The binary goes into the doomt home (ADR-0005): one XDG-cache
#      directory holding the install and all data, never a bin dir on
#      your PATH — the one-liner is the run command.
#   2. downloads the freely redistributable Shareware WAD
#      (doom1.wad, episode one only) into the doomt home.
#   3. launches the game.
#
# Guarantees (spec, installer + ADR-0002 + ADR-0005): idempotent
# (re-runs repair instead of duplicating), no sudo, no package-manager
# calls, and everything it writes goes into the doomt home — one
# evictable XDG-cache tree; removing it uninstalls the game.
#
# Environment overrides (all optional):
#   DOOMT_VERSION    install this release tag instead of the latest
#                    (e.g. v0.1.0); also how tests pin the version
#   DOOMT_BIN_DIR    where the binary goes
#                    (default: inside the doomt home)
#   DOOMT_DATA_DIR   the doomt home: binary, WAD, and source-fallback
#                    tree all live here (default matches the backend:
#                    $XDG_CACHE_HOME/doomt or ~/.cache/doomt)
#   DOOMT_SRC_DIR    where the source fallback fetches and builds
#                    (default the doomt home's src/ subdirectory)
#   DOOMT_SOURCE_URL where the source tarball for the fallback build
#                    comes from (default this repo at DOOMT_VERSION)
#   DOOMT_NO_LAUNCH  set to 1 to skip launching the game at the end
#   DOOMT_WAD_MD5 / DOOMT_WAD_SIZE
#                    expected checksum/size of the shareware WAD
#                    (defaults are the canonical v1.9 shareware values;
#                    overrides are for tests and alternate mirrors)
#   DOOMWADDIR       if set to your own WAD collection, the shareware
#                    WAD is not downloaded (the game prefers your WADs)

set -u

PROJECT=doomt
REPO=eigu47/terminal-doom

# --- the Shareware WAD, pinned ----------------------------------------------
#
# Source: Debian's doom-wad-shareware package orig tarball, which
# contains the bare canonical Shareware IWAD (v1.9, id Software 1995,
# freely redistributable; see README "The WAD"). A plain .tar.gz on
# purpose: extraction needs only curl + tar, which the Prebuilt
# platforms all have (no unzip dependency).
WAD_NAME=doom1.wad
WAD_TAR_SUB=doom-wad-shareware-1.9.fixed/doom1.wad
WAD_URL_PRIMARY="https://deb.debian.org/debian/pool/non-free/d/doom-wad-shareware/doom-wad-shareware_1.9.fixed.orig.tar.gz"
WAD_URL_BACKUP="https://archive.org/download/doom-wad-shareware_1.9_11apr2025-mirror/doom-wad-shareware_1.9.fixed.orig.tar.gz"
WAD_SIZE_EXPECTED=${DOOMT_WAD_SIZE:-4196020}
WAD_MD5_EXPECTED=${DOOMT_WAD_MD5:-f0cefca49926d00903cf57551d901abe}

# --- destinations ------------------------------------------------------------
# The doomt home (ADR-0005): one XDG-cache directory — binary, WAD, and
# the source-fallback tree all live inside it. Same rule as the backend
# (backend/main.c): XDG_CACHE_HOME wins, else ~/.cache/doomt. Evictable
# by design: deleting the directory uninstalls the game, and the
# one-liner repairs it.
DATA_DIR=${DOOMT_DATA_DIR:-}
if [ -z "$DATA_DIR" ] && [ -n "${XDG_CACHE_HOME:-}" ]; then
	DATA_DIR="$XDG_CACHE_HOME/doomt"
fi
if [ -z "$DATA_DIR" ]; then
	DATA_DIR="$HOME/.cache/doomt"
fi
BIN_DIR=${DOOMT_BIN_DIR:-$DATA_DIR}
SRC_DIR=${DOOMT_SRC_DIR:-$DATA_DIR/src}
WAD_PATH="$DATA_DIR/$WAD_NAME"

say()  { printf 'doomt: %s\n' "$*"; }
warn() { printf 'doomt: %s\n' "$*" >&2; }
die()  { printf 'doomt: %s\n' "$*" >&2; exit 1; }

# --- early tool checks (fail before any download) ----------------------------
command -v curl >/dev/null 2>&1 || \
	die "curl is required to download doomt — install curl and re-run this installer"

# --- platform detection ------------------------------------------------------
os=$(uname -s) || os=
arch=$(uname -m) || arch=
osname=
archname=
case $os in
Linux)    osname=linux ;;
Darwin)   osname=macos ;;
MINGW*|MSYS*|CYGWIN*|Windows_NT)
	die "Windows is not a supported target — doomt plays in WSL; install WSL, open a Linux shell in it, and run this installer there (see README, \"Windows / WSL\")" ;;
*) die "unsupported OS '$os' — doomt ships Prebuilts for Linux and macOS only" ;;
esac
case $arch in
x86_64|amd64)       archname=x86_64 ;;
aarch64|arm64)      archname=aarch64 ;;
*) die "unsupported architecture '$arch' — doomt ships Prebuilts for x86_64 and aarch64 only" ;;
esac

# --- release resolution ------------------------------------------------------
TAG=${DOOMT_VERSION:-}
if [ -z "$TAG" ]; then
	location=$(curl -fsSL --max-time 15 -o /dev/null -w '%{url_effective}' \
		"https://github.com/$REPO/releases/latest") || location=
	TAG=${location##*/tag/}
	case $TAG in
	v[0-9]*) ;;
	*) die "cannot determine the latest doomt release (network problem, or no release published yet); check https://github.com/$REPO/releases — or set DOOMT_VERSION=vX.Y.Z and re-run this installer" ;;
	esac
fi
case $TAG in
v*) ;;
*) TAG="v$TAG" ;;
esac
VERSION=${TAG#v}

PREBUILT_URL="https://github.com/$REPO/releases/download/$TAG/$PROJECT-$osname-$archname"
SOURCE_URL=${DOOMT_SOURCE_URL:-"https://github.com/$REPO/archive/refs/tags/$TAG.tar.gz"}

# --- helpers -----------------------------------------------------------------
fetch() { # fetch <url> <dest> — the single download shape, everywhere
	curl -fsSL --retry 2 -o "$2" "$1"
}

md5_of() { # md5_of <file> — prints the hash, or nothing when no tool
	if command -v md5sum >/dev/null 2>&1; then
		md5sum "$1" 2>/dev/null | cut -d ' ' -f 1
	elif command -v md5 >/dev/null 2>&1; then
		md5 -q "$1" 2>/dev/null
	fi
}

wad_matches() { # wad_matches <path> — right size, and right md5 when a tool exists
	[ -f "$1" ] || return 1
	[ "$(wc -c < "$1")" -eq "$WAD_SIZE_EXPECTED" ] || return 1
	got=$(md5_of "$1")
	if [ -z "$got" ]; then
		return 0 # no md5 tool available: the size check stands alone
	fi
	[ "$got" = "$WAD_MD5_EXPECTED" ]
}

# The source fallback (ADR-0002): this repo's backend at the release
# tag, the engine at the Makefile's pin, compiled by the system cc.
# The compiler check runs before any download so a missing compiler
# fails fast with the fix spelled out (story 5).
source_fallback() {
	if ! command -v cc >/dev/null 2>&1 && \
	   ! command -v gcc >/dev/null 2>&1 && \
	   ! command -v clang >/dev/null 2>&1; then
		die "no C compiler found on PATH — the Prebuilt download failed and compiling from source needs cc; install one (Linux: 'sudo apt install build-essential', macOS: 'xcode-select --install') and re-run this installer"
	fi
	say "downloading the doomt source at tag $TAG from:"
	say "    $SOURCE_URL"
	if [ -z "$SRC_DIR" ] || [ "$SRC_DIR" = "/" ]; then
		die "refusing to use an empty or root source directory (DOOMT_SRC_DIR='$SRC_DIR')"
	fi
	rm -rf "$SRC_DIR"
	mkdir -p "$SRC_DIR"
	src_tmp="$DATA_DIR/.src.tar.gz.$$"
	if ! fetch "$SOURCE_URL" "$src_tmp"; then
		rm -f "$src_tmp"
		die "could not download the doomt source (tag $TAG) from:
doomt:    $SOURCE_URL
doomt: check your network connection, then re-run this installer"
	fi
	tar -xzf "$src_tmp" -C "$SRC_DIR" --strip-components=1 || {
		rm -rf "$SRC_DIR" "$src_tmp"
		die "failed to extract the doomt source tarball — removed $SRC_DIR; re-run this installer"
	}
	rm -f "$src_tmp"
	ENGINE_PIN=$(sed -n 's/^ENGINE_COMMIT := //p' "$SRC_DIR/Makefile")
	[ -n "$ENGINE_PIN" ] || \
		die "the downloaded source tree has no engine pin in its Makefile — the tarball is not a doomt tree"
	say "building from source: the Doom engine (doomgeneric) is downloaded pinned to"
	say "    commit $ENGINE_PIN"
	say "and compiled together with the terminal backend by your system compiler."
	( cd "$SRC_DIR" && make ) || \
		die "the source build failed — see the make output above; fix the cause and re-run this installer"
	[ -x "$SRC_DIR/$PROJECT" ] || \
		die "the source build produced no $PROJECT binary — see the make output above"
	cp -f "$SRC_DIR/$PROJECT" "$BIN_DIR/$PROJECT"
	chmod 0755 "$BIN_DIR/$PROJECT"
	say "installed $BIN_DIR/$PROJECT (built from source)"
}

# --- current state (so the plan can be exact) --------------------------------
have_bin=0
if [ -x "$BIN_DIR/$PROJECT" ]; then
	installed_version=$("$BIN_DIR/$PROJECT" --version 2>/dev/null | head -n 1) || installed_version=
	if [ "$installed_version" = "$PROJECT $VERSION" ]; then
		have_bin=1
	fi
fi

# --- the plan, announced before anything is downloaded ------------------------
echo "doomt installer — installing version $VERSION"
echo ""
echo "this installer will:"
if [ "$have_bin" -eq 1 ]; then
	echo "  1. keep the existing $BIN_DIR/$PROJECT (already version $VERSION)"
else
	echo "  1. download the $osname-$archname Prebuilt (~4 MB) from:"
	echo "       $PREBUILT_URL"
	echo "     and install it to $BIN_DIR/$PROJECT"
	echo "     if that download fails, fetch the source and compile it with the"
	echo "     system C compiler (needs cc; engine fetched at a pinned commit)"
fi
if [ -n "${DOOMWADDIR:-}" ]; then
	echo "  2. skip the shareware WAD — DOOMWADDIR points at your own WADs:"
	echo "       $DOOMWADDIR"
elif wad_matches "$WAD_PATH"; then
	echo "  2. keep the existing shareware WAD at $WAD_PATH"
else
	echo "  2. download the shareware WAD ($WAD_NAME, ~4.2 MB, freely redistributable,"
	echo "     episode one only) from:"
	echo "       $WAD_URL_PRIMARY"
	echo "     (fallback: $WAD_URL_BACKUP)"
	echo "     and place it at $WAD_PATH"
fi
if [ "${DOOMT_NO_LAUNCH:-}" != "1" ]; then
	echo "  3. launch doomt in this terminal"
else
	echo "  3. skip launching (DOOMT_NO_LAUNCH is set)"
fi
echo "everything lands in the doomt home ($DATA_DIR) — an XDG-cache tree:"
echo "no sudo, no package manager, nothing written outside that tree, and"
echo "deleting it uninstalls the game."
echo ""

# --- step 1: the binary -------------------------------------------------------
mkdir -p "$BIN_DIR" "$DATA_DIR"

if [ "$have_bin" -eq 0 ]; then
	bin_tmp="$DATA_DIR/.doomt-download.$$"
	say "downloading the Prebuilt from $PREBUILT_URL"
	if fetch "$PREBUILT_URL" "$bin_tmp"; then
		chmod 0755 "$bin_tmp"
		mv -f "$bin_tmp" "$BIN_DIR/$PROJECT"
		say "installed $BIN_DIR/$PROJECT (Prebuilt)"
	else
		rm -f "$bin_tmp"
		warn "the Prebuilt download failed — falling back to compiling from source"
		source_fallback
	fi
else
	say "doomt $VERSION is already installed at $BIN_DIR/$PROJECT — skipping the download"
fi

# --- step 2: the Shareware WAD -------------------------------------------------
if [ -n "${DOOMWADDIR:-}" ]; then
	say "DOOMWADDIR is set — not downloading the shareware WAD"
elif wad_matches "$WAD_PATH"; then
	say "shareware WAD already present at $WAD_PATH — skipping the download"
else
	wad_ok=0
	for wadurl in "$WAD_URL_PRIMARY" "$WAD_URL_BACKUP"; do
		say "downloading the shareware WAD from:"
		say "    $wadurl"
		command -v tar >/dev/null 2>&1 || \
			die "tar is required to unpack the WAD — install tar and re-run this installer"
		wad_tmp="$DATA_DIR/.wad.tar.gz.$$"
		wad_work="$DATA_DIR/.wad-extract.$$"
		rm -f "$WAD_PATH"
		if ! fetch "$wadurl" "$wad_tmp"; then
			rm -rf "$wad_tmp" "$wad_work"
			continue
		fi
		mkdir -p "$wad_work"
		if ! tar -xzf "$wad_tmp" -C "$wad_work"; then
			warn "failed to extract the WAD archive — trying the next mirror"
			rm -rf "$wad_tmp" "$wad_work"
			continue
		fi
		rm -f "$wad_tmp"
		if [ -f "$wad_work/$WAD_TAR_SUB" ]; then
			mv "$wad_work/$WAD_TAR_SUB" "$WAD_PATH"
		else
			warn "the WAD archive did not contain $WAD_TAR_SUB — trying the next mirror"
			rm -rf "$wad_work"
			continue
		fi
		rm -rf "$wad_work"
		if wad_matches "$WAD_PATH"; then
			wad_ok=1
			break
		fi
		warn "the downloaded $WAD_NAME failed verification:"
		warn "    expected: size $WAD_SIZE_EXPECTED, md5 $WAD_MD5_EXPECTED"
		warn "    got:      size $(wc -c < "$WAD_PATH"), md5 $(md5_of "$WAD_PATH" || echo none)"
		warn "trying the next mirror"
		rm -f "$WAD_PATH"
	done
	if [ "$wad_ok" -ne 1 ]; then
		die "could not download a verified shareware WAD; check your network connection, then re-run this installer — or set DOOMWADDIR to your own WAD collection"
	fi
	say "shareware WAD installed at $WAD_PATH"
fi

# --- step 3: launch -------------------------------------------------------------
# No PATH note: by default the binary lives in the doomt home (the XDG
# cache, ADR-0005) and the one-liner is the run command.

if [ "${DOOMT_NO_LAUNCH:-}" = "1" ]; then
	say "installed — run '$BIN_DIR/$PROJECT' to play"
	exit 0
fi

say "launching doomt (Escape opens the menu; quit from there)..."
if [ -t 0 ]; then
	exec "$BIN_DIR/$PROJECT" "$@"
fi
# The one-liner pipes this script, so stdin is the curl pipe, not the
# terminal: hand the game the controlling terminal instead (story 8).
( exec 0</dev/tty ) 2>/dev/null || {
	say "no terminal attached to this shell — install finished; run '$BIN_DIR/$PROJECT' to play"
	exit 0
}
exec "$BIN_DIR/$PROJECT" "$@" < /dev/tty
