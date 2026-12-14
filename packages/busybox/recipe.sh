# Recipe: busybox.
# Static binary with the base applets: sh, mount, getty, cpio, ...
pkgname=busybox
pkgver=1.38.0
source_url=https://busybox.net/downloads/busybox-1.38.0.tar.bz2

build() {
    make defconfig
    # The defconfig may already contain STATIC/TC: change them, do not duplicate.
    # scripts/config is not always in the tarball: act on .config instead.
    if grep -q '^# CONFIG_STATIC is not set' .config; then
        sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/' .config
    fi
    if grep -q '^CONFIG_TC=y' .config; then
        sed -i 's/^CONFIG_TC=y/# CONFIG_TC is not set/' .config
    fi
    # oldconfig may close the yes pipe: SIGPIPE is not an error here.
    ( set +o pipefail 2>/dev/null || true; yes '' | make oldconfig >/dev/null 2>&1 ) || true

    # The busybox Makefile reads CFLAGS from the environment and adds -static
    # from CONFIG_STATIC. -no-pie avoids the static-pie link on distros
    # that build PIE by default.
    export CFLAGS="${CFLAGS:-} -fno-pie"
    make -j"$JOBS" EXTRA_LDFLAGS="${LDFLAGS:-} -no-pie"
}

package() {
    # The applet links are relative and correct:
    # /bin/* -> busybox, /sbin/* -> ../bin/busybox.
    make install CONFIG_PREFIX="$pkgdir"
}
