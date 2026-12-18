#!/bin/sh
# build/rootfs.sh <arch> <profile> - build the rootfs.
#
# Phase 1: recipes install straight into the rootfs (no dino-pkg).
# The rootfs is the root disk in RAM: the ISO puts it in an initramfs.
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:?usage: rootfs.sh <arch> <profile>}
profile=${2:?usage: rootfs.sh <arch> <profile>}
load_arch "$arch"
load_profile "$profile"

need_cmd cp tar gzip cpio zstd find sort ln chmod

JOBS=$(jobs)
export JOBS

R="$OUT/rootfs/$arch/$profile"
[ -n "$R" ] || die "empty rootfs path"

rm -rf "$R"
mkdir -p "$R"

for pkg in $PROFILE_PACKAGES; do
    run_recipe "$pkg" "$R"
done

log "copying the overlays: $PROFILE_OVERLAY"
for ov in $PROFILE_OVERLAY; do
    src="$ROOT/overlay/$ov"
    [ -d "$src" ] || continue
    # usrmerge: /bin, /sbin and /lib are links to usr/*. If the overlay has a
    # folder with the same name, its content goes inside usr/*.
    for entry in "$src"/*; do
        [ -e "$entry" ] || continue
        name=${entry##*/}
        case $name in
            bin | sbin | lib)
                if [ -L "$R/$name" ] && [ -d "$entry" ]; then
                    mkdir -p "$R/usr/$name"
                    # --remove-destination: if a busybox applet already created
                    # a link (for example /sbin/init), remove it, or cp would
                    # write *inside* the link.
                    cp -a --remove-destination "$entry/." "$R/usr/$name/"
                    continue
                fi
                ;;
        esac
        cp -a --remove-destination "$entry" "$R/"
    done
done

if [ -f "$ROOT/branding/install.sh" ]; then
    log "installing the brand assets ($profile)"
    sh "$ROOT/branding/install.sh" "$R" "$profile"
fi

printf '%s\n' "$profile" > "$R/etc/dino/profile"
chmod 0755 "$R/sbin/init"
chmod 0755 "$R"/etc/service/*/run 2>/dev/null || true
chmod 0755 "$R"/etc/service/*/ 2>/dev/null || true
chmod 0755 "$R/etc/udhcpc/default.script" 2>/dev/null || true
chmod 0755 "$R/usr/bin/passwd" 2>/dev/null || true
chmod 4755 "$R/usr/bin/sudo" 2>/dev/null || true

# Permissions of the critical files. The overlay comes from Windows, which
# does not keep the bits: everything is set here, on every build.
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
setperm usr/bin/dino-debug 0755
setperm usr/bin/dino-init-debug 0755
setperm usr/bin/dino-core-supervise 0755
setperm etc/dino 0755
for _f in "$R"/etc/dino/*; do
    [ -f "$_f" ] && chmod 0644 "$_f"
done

# No system file writable by everyone.
world_write=$(find "$R/etc" "$R/root" -perm -002 2>/dev/null || true)
[ -z "$world_write" ] || die "files writable by everyone: $world_write"

# The setuid bit must stay on sudo only.
setuid_bins=$(find "$R" -perm -4000 2>/dev/null | grep -v -x "$R/usr/bin/sudo" || true)
[ -z "$setuid_bins" ] || die "unexpected setuid binaries: $setuid_bins"

# /init is the first program the kernel runs from an initramfs.
ln -sfn sbin/init "$R/init"

rm -f "$OUT/rootfs/$arch/$profile.initramfs.cpio.gz"
log "creating the initramfs $arch/$profile"
(
    cd "$R"
    find . -print0 | LC_ALL=C sort -z \
        | cpio --null -o -H newc --owner=root:root --quiet
) | gzip -9 > "$OUT/rootfs/$arch/$profile.initramfs.cpio.gz"

rm -f "$OUT/rootfs/$arch/$profile.tar.zst"
log "creating the tarball $arch/$profile"
tar --sort=name --mtime="@$SOURCE_DATE_EPOCH" \
    --owner=0 --group=0 --numeric-owner \
    -C "$R" -cf - . \
    | zstd -19 -T0 -q -o "$OUT/rootfs/$arch/$profile.tar.zst"

log "rootfs ready: out/rootfs/$arch/$profile/"
