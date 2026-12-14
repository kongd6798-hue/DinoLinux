#!/bin/sh
# build/kernel.sh <arch> - build the Linux kernel for the architecture.
#
# Steps: fetch -> extract -> defconfig + fragment -> bzImage -> modules.
# The kernel does not use the libc: it is built with the host gcc.
# x86 needs gcc-multilib (32-bit).
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:?usage: kernel.sh <arch>}
load_arch "$arch"

need_cmd make gcc tar xz sha256sum curl flex bison bc perl

JOBS=$(jobs)
out="$OUT/kernel/$arch"

if [ -f "$out/bzImage" ] && [ "$FORCE" != 1 ]; then
    log "kernel $arch already built (FORCE=1 to rebuild)"
    exit 0
fi

fetch_all
ensure_source "linux-$KERNEL_VERSION.tar.xz"

# Early check: the 32-bit kernel needs a gcc with -m32.
if [ "$DINO_BITS" = 32 ] && [ -z "${KERNEL_CROSS:-}" ]; then
    _probe="$OUT/.probe-m32.c"
    printf 'int main(void){return 0;}\n' > "$_probe"
    gcc -m32 -static "$_probe" -o "$OUT/.probe-m32" 2>/dev/null \
        || die "a gcc with -m32 and 32-bit static libraries is needed (gcc-multilib)"
    rm -f "$_probe" "$OUT/.probe-m32"
fi

src="$WORK/src/linux-$KERNEL_VERSION"
[ -d "$src" ] || extract_tar "$SOURCES/linux-$KERNEL_VERSION.tar.xz" "$src"

obj="$out/obj"
mkdir -p "$obj"

# Package flags must not leak into the kernel.
unset CFLAGS CXXFLAGS LDFLAGS

if [ ! -f "$obj/.config" ]; then
    log "configuring the $arch kernel ($KERNEL_DEFCONFIG + fragment)"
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

log "building the $arch kernel"
if grep -q '^CONFIG_MODULES=y' "$obj/.config"; then
    # modules_install needs modules.order: build the modules first.
    make "$@" bzImage modules
else
    make "$@" bzImage
fi

if grep -q '^CONFIG_MODULES=y' "$obj/.config"; then
    log "installing the modules"
    make "$@" modules_install INSTALL_MOD_PATH="$out/modules"
fi

mkdir -p "$out"
cp "$obj/arch/x86/boot/bzImage" "$out/bzImage"
cp "$obj/.config" "$out/config"
cp "$obj/System.map" "$out/System.map"
make -s -C "$src" O="$obj" ARCH="$KERNEL_ARCH" kernelrelease > "$out/kernelrelease"

log "$arch kernel ready: out/kernel/$arch/bzImage ($(cat "$out/kernelrelease"))"
