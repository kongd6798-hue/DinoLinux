#!/bin/sh
# build/lib/common.sh - functions shared by the build scripts.
# Include it, do not run it:  . "$(dirname "$0")/lib/common.sh"
#
# Requires: POSIX sh, curl, tar, sha256sum, cpio, zstd.
# All paths are relative to the repository root.

set -eu
if (set -o pipefail) 2>/dev/null; then set -o pipefail; fi

ROOT=${ROOT:-$(cd "$(dirname "$0")/.." && pwd)}
OUT=${OUT:-$ROOT/out}
SOURCES=${SOURCES:-$ROOT/sources}
WORK=${WORK:-$OUT/work}
FORCE=${FORCE:-0}

log() { printf '[%s] %s\n' "$(date -u +%H:%M:%S)" "$*"; }
warn() { printf '[%s] WARNING: %s\n' "$(date -u +%H:%M:%S)" "$*" >&2; }
die() { warn "$*"; exit 1; }

need_cmd() {
    for _c in "$@"; do
        command -v "$_c" >/dev/null 2>&1 || die "missing command: $_c"
    done
}

load_version() {
    [ -f "$ROOT/config/version" ] || die "config/version missing"
    # shellcheck source=/dev/null
    . "$ROOT/config/version"
}

load_arch() {
    _arch=$1
    [ -f "$ROOT/config/arch/$_arch.conf" ] || die "unknown architecture: $_arch"
    load_version
    # shellcheck source=/dev/null
    . "$ROOT/config/arch/$_arch.conf"
}

load_profile() {
    [ -f "$ROOT/config/profile/$1.conf" ] || die "unknown profile: $1"
    # shellcheck source=/dev/null
    . "$ROOT/config/profile/$1.conf"
}

jobs() {
    if command -v nproc >/dev/null 2>&1; then
        nproc
    elif command -v getconf >/dev/null 2>&1; then
        getconf _NPROCESSORS_ONLN
    else
        echo 2
    fi
}

sha256_file() { sha256sum "$1" | cut -d' ' -f1; }

# fetch_one <sha256|-> <url>
fetch_one() {
    _hash=$1
    _url=$2
    _file="$SOURCES/${_url##*/}"
    mkdir -p "$SOURCES"
    if [ ! -f "$_file" ]; then
        log "downloading ${_url##*/}"
        curl -fL --retry 3 --continue-at - -o "$_file.part" "$_url" \
            || die "download failed: $_url"
        mv "$_file.part" "$_file"
    fi
    if [ "$_hash" = "-" ]; then
        warn "sha256 not recorded for ${_url##*/}: $(sha256_file "$_file")"
        return 0
    fi
    [ "$(sha256_file "$_file")" = "$_hash" ] \
        || { rm -f "$_file"; die "wrong sha256: $_url"; }
}

# Download and verify everything in sources.lock.
fetch_all() {
    [ -f "$ROOT/sources.lock" ] || die "sources.lock missing"
    while read -r _hash _url _rest; do
        case "${_hash:-}" in '' | '#'*) continue ;; esac
        fetch_one "$_hash" "$_url"
    done < "$ROOT/sources.lock"
}

# ensure_source <file-name>: the tarball must already be in sources/.
ensure_source() {
    [ -f "$SOURCES/$1" ] || die "source missing: sources/$1 (run make fetch)"
}

# extract_tar <tarball> <destination>
extract_tar() {
    _tar=$1
    _dest=$2
    mkdir -p "$_dest"
    case "$_tar" in
        *.tar.xz) tar -xJf "$_tar" -C "$_dest" --strip-components=1 ;;
        *.tar.gz | *.tgz) tar -xzf "$_tar" -C "$_dest" --strip-components=1 ;;
        *.tar.bz2) tar -xjf "$_tar" -C "$_dest" --strip-components=1 ;;
        *.tar.zst) tar --zstd -xf "$_tar" -C "$_dest" --strip-components=1 ;;
        *) tar -xf "$_tar" -C "$_dest" --strip-components=1 ;;
    esac
}

# run_recipe <package> <destination>
# Runs packages/<package>/recipe.sh and installs into <destination>.
run_recipe() {
    _pkg=$1
    _dest=$2
    _recipe="$ROOT/packages/$_pkg/recipe.sh"
    [ -f "$_recipe" ] || die "recipe missing: packages/$_pkg/recipe.sh"

    unset pkgname pkgver source_url build package 2>/dev/null || true
    # shellcheck source=/dev/null
    . "$_recipe"
    [ -n "${pkgname:-}" ] || die "recipe without pkgname: $_pkg"

    _src="$WORK/src/${pkgname}-${pkgver:-1}"
    if [ ! -d "$_src" ]; then
        if [ -n "${source_url:-}" ]; then
            ensure_source "${source_url##*/}"
            log "extracting ${source_url##*/}"
            extract_tar "$SOURCES/${source_url##*/}" "$_src"
        else
            mkdir -p "$_src"
        fi
    fi

    mkdir -p "$_dest"
    log "package $_pkg"
    (
        cd "$_src"
        srcdir=$_src
        pkgdir=$_dest
        export srcdir pkgdir
        if command -v build >/dev/null 2>&1; then build; fi
        if command -v package >/dev/null 2>&1; then package; fi
    )
}
