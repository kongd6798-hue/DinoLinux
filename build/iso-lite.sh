#!/bin/sh
# build/iso-lite.sh <arch> - Lite profile ISO.
#
# Difference from the Core profile: the root is not an initramfs but a
# read-only squashfs. The live initramfs (build/live-initrd.sh) mounts it.
# The initramfs and the squashfs are always rebuilt and carry a unique
# build id, shown on the console, in GRUB and in /etc/dino/build-id.
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:-x86_64}
profile=lite
load_arch "$arch"
load_profile "$profile"

need_cmd grub-mkrescue xorriso mksquashfs cp mkdir ln

[ "$arch" = x86_64 ] || die "the Lite profile is x86_64 only for now"

K="$OUT/kernel/$arch"
R="$OUT/rootfs/$arch/$profile"
SQ="$OUT/rootfs/$arch/$profile.squashfs"
INITRD="$OUT/rootfs/$arch/live-initrd.cpio.gz"
stage="$OUT/iso/$arch/$profile/stage"

[ -d "$R" ] || die "Lite rootfs missing: run make rootfs-lite"
[ -f "$K/bzImage" ] || die "kernel missing: run make kernel-x86_64"

BUILD_ID=${DINO_BUILD_ID:-dinolite-$VERSION-$(date -u +%Y%m%dT%H%M%SZ)}
DINO_BUILD_ID="$BUILD_ID"
export DINO_BUILD_ID
log "build id: $BUILD_ID"

# Always rebuild the live initramfs from the current overlay.
sh "$ROOT/build/live-initrd.sh" "$arch"

# Build id inside the squashfs.
mkdir -p "$R/etc/dino"
printf '%s\n' "$BUILD_ID" > "$R/etc/dino/build-id"
chmod 0644 "$R/etc/dino/build-id"

log "creating the squashfs"
rm -f "$SQ"
mksquashfs "$R" "$SQ" -comp gzip -noappend -no-progress -all-root >/dev/null \
    || die "mksquashfs failed"

rm -rf "$stage"
mkdir -p "$stage/boot/grub" "$stage/live"

cp "$K/bzImage" "$stage/boot/vmlinuz"
cp "$INITRD" "$stage/boot/initrd-live.img"
cp "$SQ" "$stage/live/rootfs.squashfs"
printf '%s\n' "$BUILD_ID" > "$stage/boot/dino-build-id"

if [ -f "$ROOT/branding/boot/grub/theme.txt" ]; then
    mkdir -p "$stage/boot/grub/theme"
    cp "$ROOT/branding/boot/grub/theme.txt" "$stage/boot/grub/theme/"
    cp "$ROOT/branding/boot/grub/background.png" "$stage/boot/grub/theme/"
fi

cat > "$stage/boot/grub/grub.cfg" <<EOF
set timeout=3
set default=0

insmod all_video
insmod gfxterm
insmod serial
loadfont unicode
set gfxmode=auto
# The menu also accepts keys from the serial port (for diagnostics and tests).
# Output stays on the graphical console, so the theme is never drawn on serial.
if serial --unit=0 --speed=115200; then
    terminal_input console serial
fi

menuentry "DinoLinux Lite ($arch) [$BUILD_ID]" {
    insmod all_video
    set gfxpayload=keep
    linux /boot/vmlinuz quiet loglevel=3 console=ttyS0,115200 console=tty0 dino.live=1 dino.profile=lite dino.build=$BUILD_ID
    initrd /boot/initrd-live.img
}

menuentry "DinoLinux Lite ($arch) - Diagnostic Boot [$BUILD_ID DIAG]" {
    linux /boot/vmlinuz loglevel=7 console=ttyS0,115200 console=tty0 dino.live=1 dino.profile=lite dino.debug=1 dino.build=$BUILD_ID
    initrd /boot/initrd-live.img
}
EOF

if [ -f "$stage/boot/grub/theme/theme.txt" ]; then
    printf 'set theme=($root)/boot/grub/theme/theme.txt\nexport theme\n' \
        >> "$stage/boot/grub/grub.cfg"
fi

iso="$OUT/iso/$arch/$profile/dinolinux-$profile-$arch-$VERSION.iso"
rm -f "$iso" "$iso.sha256"
log "creating the ISO $arch/$profile"
grub-mkrescue --compress=xz -o "$iso" "$stage" >/dev/null
ln -sfn "$(basename "$iso")" "$OUT/iso/$arch/$profile/latest.iso"
sha256_file "$iso" > "$iso.sha256"
log "Lite ISO ready: $iso ($(du -h "$iso" | cut -f1)) sha256=$(cat "$iso.sha256") build=$BUILD_ID"
