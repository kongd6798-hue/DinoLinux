#!/bin/sh
# build/kernel.sh <arch> - compila il kernel Linux per l'architettura.
#
# Passi: fetch -> estrazione -> defconfig + frammento -> bzImage -> moduli.
# Il kernel non usa la libc: si compila con il gcc dell'host.
# Per x86 serve gcc-multilib (32 bit).
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:?uso: kernel.sh <arch>}
load_arch "$arch"

need_cmd make gcc tar xz sha256sum curl flex bison bc perl

JOBS=$(jobs)
out="$OUT/kernel/$arch"

if [ -f "$out/bzImage" ] && [ "$FORCE" != 1 ]; then
    log "kernel $arch gia pronto (FORCE=1 per ricostruire)"
    exit 0
fi

fetch_all
ensure_source "linux-$KERNEL_VERSION.tar.xz"

# Controllo anticipato: il kernel 32 bit richiede un gcc con -m32.
if [ "$DINO_BITS" = 32 ] && [ -z "${KERNEL_CROSS:-}" ]; then
    _probe="$OUT/.probe-m32.c"
    printf 'int main(void){return 0;}\n' > "$_probe"
    gcc -m32 -static "$_probe" -o "$OUT/.probe-m32" 2>/dev/null \
        || die "serve gcc con -m32 e librerie statiche 32 bit (gcc-multilib)"
    rm -f "$_probe" "$OUT/.probe-m32"
fi

src="$WORK/src/linux-$KERNEL_VERSION"
[ -d "$src" ] || extract_tar "$SOURCES/linux-$KERNEL_VERSION.tar.xz" "$src"

obj="$out/obj"
mkdir -p "$obj"

# I flag dei pacchetti non devono entrare nel kernel.
unset CFLAGS CXXFLAGS LDFLAGS

if [ ! -f "$obj/.config" ]; then
    log "configuro il kernel $arch ($KERNEL_DEFCONFIG + frammento)"
    make -C "$src" O="$obj" ARCH="$KERNEL_ARCH" "$KERNEL_DEFCONFIG"
    cat "$ROOT/config/kernel/$arch.fragment" >> "$obj/.config"
    make -C "$src" O="$obj" ARCH="$KERNEL_ARCH" olddefconfig
fi

set -- -C "$src" O="$obj" ARCH="$KERNEL_ARCH" -j"$JOBS" \
    KBUILD_BUILD_USER=build KBUILD_BUILD_HOST=dinolinux \
    KBUILD_BUILD_TIMESTAMP="@$SOURCE_DATE_EPOCH"
if [ -n "${KERNEL_CROSS:-}" ]; then
    set -- "$@" CROSS_COMPILE="$KERNEL_CROSS"
fi

log "compilo il kernel $arch"
if grep -q '^CONFIG_MODULES=y' "$obj/.config"; then
    # modules_install richiede modules.order: si compilano i moduli prima.
    make "$@" bzImage modules
else
    make "$@" bzImage
fi

if grep -q '^CONFIG_MODULES=y' "$obj/.config"; then
    log "installo i moduli"
    make "$@" modules_install INSTALL_MOD_PATH="$out/modules"
fi

mkdir -p "$out"
cp "$obj/arch/x86/boot/bzImage" "$out/bzImage"
cp "$obj/.config" "$out/config"
cp "$obj/System.map" "$out/System.map"
make -s -C "$src" O="$obj" ARCH="$KERNEL_ARCH" kernelrelease > "$out/kernelrelease"

log "kernel $arch pronto: out/kernel/$arch/bzImage ($(cat "$out/kernelrelease"))"
