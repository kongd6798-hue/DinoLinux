#!/bin/sh
# build/iso.sh <arch> <profilo> - crea la ISO ibrida con GRUB 2.
#
# Fase 1: il sistema vive in un initramfs (rootfs in RAM).
# Fase 2: squashfs + overlay per i profili Lite e Desktop.
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:?uso: iso.sh <arch> <profilo>}
profile=${2:?uso: iso.sh <arch> <profilo>}
load_arch "$arch"
load_profile "$profile"

need_cmd grub-mkrescue xorriso xz mformat cp mkdir ln

K="$OUT/kernel/$arch"
RF="$OUT/rootfs/$arch/$profile"
stage="$OUT/iso/$arch/$profile/stage"

[ -f "$K/bzImage" ] || die "kernel mancante: esegui make kernel-$arch"
[ -f "$RF.initramfs.cpio.gz" ] || die "rootfs mancante: esegui make rootfs-$arch"

rm -rf "$stage"
mkdir -p "$stage/boot/grub"

cp "$K/bzImage" "$stage/boot/vmlinuz"
cp "$RF.initramfs.cpio.gz" "$stage/boot/initramfs.cpio.gz"

# Tema GRUB: marchio, colori e menu coerenti con l'identita' visiva.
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
    linux /boot/vmlinuz quiet loglevel=3 console=tty0 console=ttyS0,115200 dino.live=1 dino.profile=$profile
    initrd /boot/initramfs.cpio.gz
}

menuentry "DinoLinux $profile ($arch) - debug" {
    linux /boot/vmlinuz loglevel=7 console=tty0 console=ttyS0,115200 dino.live=1 dino.profile=$profile
    initrd /boot/initramfs.cpio.gz
}
EOF

if [ -f "$stage/boot/grub/theme/theme.txt" ]; then
    printf 'set theme=($root)/boot/grub/theme/theme.txt\nexport theme\n' \
        >> "$stage/boot/grub/grub.cfg"
fi

if [ "$arch" = x86 ] && [ ! -d /usr/lib/grub/i386-efi ]; then
    warn "manca grub-efi-ia32-bin: la ISO x86 avvia in BIOS, non in UEFI 32"
fi

iso="$OUT/iso/$arch/$profile/dinolinux-$profile-$arch-$VERSION.iso"
log "creo la ISO $arch/$profile"
grub-mkrescue --compress=xz -o "$iso" "$stage" >/dev/null

ln -sfn "$(basename "$iso")" "$OUT/iso/$arch/$profile/latest.iso"
log "ISO pronta: $iso ($(du -h "$iso" | cut -f1))"
