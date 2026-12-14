# Ricetta: busybox.
# Binario statico con gli applet di base: sh, mount, getty, cpio, ...
pkgname=busybox
pkgver=1.38.0
source_url=https://busybox.net/downloads/busybox-1.38.0.tar.bz2

build() {
    make defconfig
    # Il defconfig puo' gia' contenere STATIC/TC: si modificano, non si duplicano.
    # scripts/config non e' sempre presente nel tarball: si agisce su .config.
    if grep -q '^# CONFIG_STATIC is not set' .config; then
        sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/' .config
    fi
    if grep -q '^CONFIG_TC=y' .config; then
        sed -i 's/^CONFIG_TC=y/# CONFIG_TC is not set/' .config
    fi
    # oldconfig puo' chiudere il pipe di yes: il SIGPIPE non e' un errore.
    ( set +o pipefail 2>/dev/null || true; yes '' | make oldconfig >/dev/null 2>&1 ) || true

    # Il Makefile di busybox legge CFLAGS dall'ambiente e aggiunge -static
    # da CONFIG_STATIC. -no-pie evita il link static-pie sulle distro
    # che compilano PIE per default.
    export CFLAGS="${CFLAGS:-} -fno-pie"
    make -j"$JOBS" EXTRA_LDFLAGS="${LDFLAGS:-} -no-pie"
}

package() {
    # I link degli applet sono relativi e corretti:
    # /bin/* -> busybox, /sbin/* -> ../bin/busybox.
    make install CONFIG_PREFIX="$pkgdir"
}
