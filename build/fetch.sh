#!/bin/sh
# build/fetch.sh - download and verify the sources in sources.lock.
set -eu
. "$(dirname "$0")/lib/common.sh"

need_cmd curl tar sha256sum

fetch_all

log "sources ready in sources/"
while read -r _hash _url _rest; do
    case "${_hash:-}" in '' | '#'*) continue ;; esac
    printf '  %s %s\n' "$_hash" "${_url##*/}"
done < "$ROOT/sources.lock"
