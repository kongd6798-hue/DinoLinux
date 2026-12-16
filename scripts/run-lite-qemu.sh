#!/bin/sh
# run-lite-qemu.sh - boot the DinoLinux Lite ISO in QEMU.
#
# Default: full screen, GTK display, virtio-gpu, BIOS, 1 GB of RAM.
# Official full screen methods:
#   - QEMU option: -display gtk,full-screen=on  (or sdl,full-screen=on)
#   - at run time: Ctrl+Alt+F toggles full screen in the GTK and SDL windows
#
# Usage: scripts/run-lite-qemu.sh [options]
#   --iso FILE    ISO to boot (default out/iso/x86_64/lite/latest.iso)
#   --ram MB      memory in MB (default 1024)
#   --window      open in a window instead of full screen
#   --display D   gtk (default) or sdl
#   --vga V       virtio (virtio-gpu, default) or std (standard VGA)
#   --uefi        boot with UEFI (OVMF) instead of BIOS
#   --no-kvm      disable hardware acceleration
#   -h, --help    show this help
set -eu

ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
ISO="$ROOT/out/iso/x86_64/lite/latest.iso"
RAM=1024
FULLSCREEN=on
BACKEND=gtk
VGA=virtio
UEFI=0
KVM=1

while [ $# -gt 0 ]; do
    case "$1" in
    --iso) ISO=${2:?--iso needs a file}; shift 2 ;;
    --ram) RAM=${2:?--ram needs a number}; shift 2 ;;
    --window) FULLSCREEN=off; shift ;;
    --display) BACKEND=${2:?--display needs gtk or sdl}; shift 2 ;;
    --vga) VGA=${2:?--vga needs virtio or std}; shift 2 ;;
    --uefi) UEFI=1; shift ;;
    --no-kvm) KVM=0; shift ;;
    -h|--help) sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "run-lite-qemu.sh: unknown option: $1" >&2; exit 2 ;;
    esac
done

[ -f "$ISO" ] || { echo "run-lite-qemu.sh: ISO not found: $ISO" >&2; exit 1; }
case "$BACKEND" in gtk|sdl) ;; *) echo "run-lite-qemu.sh: bad display: $BACKEND" >&2; exit 2 ;; esac
case "$VGA" in virtio|std) ;; *) echo "run-lite-qemu.sh: bad vga: $VGA" >&2; exit 2 ;; esac

set -- qemu-system-x86_64 -m "$RAM" -cdrom "$ISO" \
    -netdev user,id=n0 -device virtio-net-pci,netdev=n0

if [ "$VGA" = virtio ]; then
    set -- "$@" -vga virtio
else
    set -- "$@" -vga std
fi

if [ "$UEFI" = 1 ]; then
    ovmf_code=""
    for f in /usr/share/OVMF/OVMF_CODE_4M.fd /usr/share/OVMF/OVMF_CODE.fd; do
        if [ -r "$f" ]; then
            ovmf_code=$f
            break
        fi
    done
    if [ -n "$ovmf_code" ]; then
        set -- "$@" -drive "if=pflash,format=raw,readonly=on,file=$ovmf_code"
    elif [ -r /usr/share/ovmf/OVMF.fd ]; then
        set -- "$@" -bios /usr/share/ovmf/OVMF.fd
    else
        echo "run-lite-qemu.sh: OVMF firmware not found (install the ovmf package)" >&2
        exit 1
    fi
fi

if [ "$KVM" = 1 ] && [ -r /dev/kvm ] && [ -w /dev/kvm ]; then
    set -- "$@" -enable-kvm -cpu host
fi

if [ "$FULLSCREEN" = on ]; then
    set -- "$@" -display "$BACKEND,full-screen=on"
else
    set -- "$@" -display "$BACKEND"
fi

echo "run-lite-qemu.sh: $*"
exec "$@"
