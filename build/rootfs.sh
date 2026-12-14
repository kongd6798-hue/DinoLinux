#!/bin/sh
# build/rootfs.sh <arch> <profilo> - costruisce il rootfs.
#
# Fase 1: le ricette installano direttamente nel rootfs (niente dino-pkg).
# Il rootfs e' il disco di root in RAM: la ISO lo mette in un initramfs.
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:?uso: rootfs.sh <arch> <profilo>}
profile=${2:?uso: rootfs.sh <arch> <profilo>}
load_arch "$arch"
load_profile "$profile"

need_cmd cp tar gzip cpio zstd find sort ln chmod

JOBS=$(jobs)
export JOBS

R="$OUT/rootfs/$arch/$profile"
[ -n "$R" ] || die "percorso rootfs vuoto"

rm -rf "$R"
mkdir -p "$R"

for pkg in $PROFILE_PACKAGES; do
    run_recipe "$pkg" "$R"
done

log "copio gli overlay: $PROFILE_OVERLAY"
for ov in $PROFILE_OVERLAY; do
    src="$ROOT/overlay/$ov"
    [ -d "$src" ] || continue
    # usrmerge: /bin, /sbin e /lib sono link a usr/*. Se l'overlay ha una
    # cartella con lo stesso nome, il contenuto va dentro usr/*.
    for entry in "$src"/*; do
        [ -e "$entry" ] || continue
        name=${entry##*/}
        case $name in
            bin | sbin | lib)
                if [ -L "$R/$name" ] && [ -d "$entry" ]; then
                    mkdir -p "$R/usr/$name"
                    # --remove-destination: se un applet busybox ha gia' creato
                    # un link (per esempio /sbin/init), va tolto, o cp
                    # scriverebbe *dentro* il link.
                    cp -a --remove-destination "$entry/." "$R/usr/$name/"
                    continue
                fi
                ;;
        esac
        cp -a --remove-destination "$entry" "$R/"
    done
done

if [ -f "$ROOT/branding/install.sh" ]; then
    log "installo le risorse di marca ($profile)"
    sh "$ROOT/branding/install.sh" "$R" "$profile"
fi

printf '%s\n' "$profile" > "$R/etc/dino/profile"
chmod 0755 "$R/sbin/init"
chmod 0755 "$R"/etc/service/*/run 2>/dev/null || true
chmod 0755 "$R"/etc/service/*/ 2>/dev/null || true
chmod 0755 "$R/etc/udhcpc/default.script" 2>/dev/null || true
chmod 0755 "$R/usr/bin/passwd" 2>/dev/null || true
chmod 4755 "$R/usr/bin/sudo" 2>/dev/null || true

# Permessi dei file critici. L'overlay viene da Windows, che non
# conserva i bit: tutto si imposta qui, a ogni build.
setperm() {
    [ -e "$R/$1" ] || return 0
    chmod "$2" "$R/$1" || die "chmod $1"
}
setperm etc 0755
setperm etc/passwd 0644
setperm etc/group 0644
setperm etc/shadow 0600
setperm etc/sudoers 0440
setperm etc/securetty 0600
setperm etc/profile 0644
setperm etc/fstab 0644
setperm etc/hostname 0644
setperm etc/os-release 0644
setperm etc/resolv.conf 0644
setperm etc/udhcpc 0755
setperm etc/udhcpc/default.script 0755
setperm etc/service 0755
setperm root 0700
setperm home 0755
setperm home/dino 0700
setperm tmp 1777
setperm var 0755
setperm var/log 0755
setperm usr/bin/passwd 0755
setperm usr/bin/sudo 4755
setperm etc/dino 0755
for _f in "$R"/etc/dino/*; do
    [ -f "$_f" ] && chmod 0644 "$_f"
done

# Nessun file di sistema scrivibile da tutti.
world_write=$(find "$R/etc" "$R/root" -perm -002 2>/dev/null || true)
[ -z "$world_write" ] || die "file scrivibili da tutti: $world_write"

# Il setuid deve restare solo su sudo.
setuid_bins=$(find "$R" -perm -4000 2>/dev/null | grep -v -x "$R/usr/bin/sudo" || true)
[ -z "$setuid_bins" ] || die "binari setuid non previsti: $setuid_bins"

# /init e' il primo programma che il kernel esegue da un initramfs.
ln -sfn sbin/init "$R/init"

rm -f "$OUT/rootfs/$arch/$profile.initramfs.cpio.gz"
log "creo l'initramfs $arch/$profile"
(
    cd "$R"
    find . -print0 | LC_ALL=C sort -z \
        | cpio --null -o -H newc --owner=root:root --quiet
) | gzip -9 > "$OUT/rootfs/$arch/$profile.initramfs.cpio.gz"

rm -f "$OUT/rootfs/$arch/$profile.tar.zst"
log "creo il tarball $arch/$profile"
tar --sort=name --mtime="@$SOURCE_DATE_EPOCH" \
    --owner=0 --group=0 --numeric-owner \
    -C "$R" -cf - . \
    | zstd -19 -T0 -q -o "$OUT/rootfs/$arch/$profile.tar.zst"

log "rootfs pronto: out/rootfs/$arch/$profile/"
