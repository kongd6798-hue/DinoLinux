#!/bin/sh
# build/iso.sh <arch> <profile> - create the hybrid ISO with GRUB 2.
#
# Phase 1: the system lives in an initramfs (rootfs in RAM).
# Phase 2: squashfs + overlay for the Lite and Desktop profiles.
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:?usage: iso.sh <arch> <profile>}
profile=${2:?usage: iso.sh <arch> <profile>}
load_arch "$arch"
load_profile "$profile"

need_cmd grub-mkrescue xorriso xz mformat cp mkdir ln

K="$OUT/kernel/$arch"
RF="$OUT/rootfs/$arch/$profile"
stage="$OUT/iso/$arch/$profile/stage"

[ -f "$K/bzImage" ] || die "kernel missing: run make kernel-$arch"
[ -f "$RF.initramfs.cpio.gz" ] || die "rootfs missing: run make rootfs-$arch"

rm -rf "$stage"
mkdir -p "$stage/boot/grub"

cp "$K/bzImage" "$stage/boot/vmlinuz"
cp "$RF.initramfs.cpio.gz" "$stage/boot/initramfs.cpio.gz"

# GRUB theme: mark, colours and menu consistent with the visual identity.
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

menuentry "DinoLinux $profile ($arch)" {
    insmod all_video
    set gfxpayload=text
    linux /boot/vmlinuz quiet loglevel=3 console=ttyS0,115200 console=tty0 dino.live=1 dino.profile=$profile
    initrd /boot/initramfs.cpio.gz
}

menuentry "DinoLinux $profile ($arch) - Diagnostic Boot" {
    linux /boot/vmlinuz loglevel=7 console=ttyS0,115200 console=tty0 dino.live=1 dino.profile=$profile dino.debug=1
    initrd /boot/initramfs.cpio.gz
}
EOF

if [ -f "$stage/boot/grub/theme/theme.txt" ]; then
    printf 'set theme=($root)/boot/grub/theme/theme.txt\nexport theme\n' \
        >> "$stage/boot/grub/grub.cfg"
fi

if [ "$arch" = x86 ] && [ ! -d /usr/lib/grub/i386-efi ]; then
    warn "grub-efi-ia32-bin is missing: the x86 ISO boots in BIOS, not in 32-bit UEFI"
fi

iso="$OUT/iso/$arch/$profile/dinolinux-$profile-$arch-$VERSION.iso"
log "creating the ISO $arch/$profile"
grub-mkrescue --compress=xz -o "$iso" "$stage" >/dev/null

ln -sfn "$(basename "$iso")" "$OUT/iso/$arch/$profile/latest.iso"
log "ISO ready: $iso ($(du -h "$iso" | cut -f1))"
