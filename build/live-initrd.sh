#!/bin/sh
# build/live-initrd.sh - initramfs minimo per il root squashfs del profilo Lite.
#
# Contiene solo busybox statico e /init: monta il CD-ROM, aggancia il
# squashfs con un loop device e fa switch_root.
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:-x86_64}
load_arch "$arch"

CORE="$OUT/rootfs/$arch/core"
BUSYBOX="$CORE/bin/busybox"
[ -x "$BUSYBOX" ] || BUSYBOX="$CORE/usr/bin/busybox"
[ -x "$BUSYBOX" ] || die "busybox statico mancante: esegui make rootfs-x86_64"

WORKD="$OUT/live-initrd/$arch"
rm -rf "$WORKD"
mkdir -p "$WORKD/bin" "$WORKD/proc" "$WORKD/sys" "$WORKD/dev"
cp "$BUSYBOX" "$WORKD/bin/busybox"
chmod 0755 "$WORKD/bin/busybox"
cp "$ROOT/overlay/live/init" "$WORKD/init"
chmod 0755 "$WORKD/init"

out="$OUT/rootfs/$arch/live-initrd.cpio.gz"
rm -f "$out"
(
    cd "$WORKD"
    find . -print0 | LC_ALL=C sort -z | cpio --null -o -H newc --quiet
) | gzip -9 > "$out"
log "initramfs live pronto: $out ($(du -h "$out" | cut -f1))"
