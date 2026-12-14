#!/bin/sh
# build/iso-lite.sh <arch> - Lite profile ISO.
#
# Difference from the Core profile: the root is not an initramfs but a
# read-only squashfs. The live initramfs (build/live-initrd.sh) mounts it.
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

log "creating the squashfs"
rm -f "$SQ"
mksquashfs "$R" "$SQ" -comp gzip -noappend -no-progress -all-root >/dev/null \
    || die "mksquashfs failed"

if [ ! -f "$INITRD" ]; then
    sh "$ROOT/build/live-initrd.sh" "$arch"
fi

rm -rf "$stage"
mkdir -p "$stage/boot/grub" "$stage/live"

cp "$K/bzImage" "$stage/boot/vmlinuz"
cp "$INITRD" "$stage/boot/initrd-live.img"
cp "$SQ" "$stage/live/rootfs.squashfs"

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
loadfont unicode
set gfxmode=auto
terminal_output gfxterm

menuentry "DinoLinux Lite ($arch)" {
    insmod all_video
    set gfxpayload=keep
    linux /boot/vmlinuz quiet loglevel=3 console=tty0 console=ttyS0,115200 dino.live=1 dino.profile=lite
    initrd /boot/initrd-live.img
}

menuentry "DinoLinux Lite ($arch) - debug" {
    linux /boot/vmlinuz loglevel=7 console=tty0 console=ttyS0,115200 dino.live=1 dino.profile=lite
    initrd /boot/initrd-live.img
}
EOF

if [ -f "$stage/boot/grub/theme/theme.txt" ]; then
    printf 'set theme=($root)/boot/grub/theme/theme.txt\nexport theme\n' \
        >> "$stage/boot/grub/grub.cfg"
fi

iso="$OUT/iso/$arch/$profile/dinolinux-$profile-$arch-$VERSION.iso"
log "creating the ISO $arch/$profile"
grub-mkrescue --compress=xz -o "$iso" "$stage" >/dev/null
ln -sfn "$(basename "$iso")" "$OUT/iso/$arch/$profile/latest.iso"
log "Lite ISO ready: $iso ($(du -h "$iso" | cut -f1))"
