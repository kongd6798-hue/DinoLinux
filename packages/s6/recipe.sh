# Recipe: s6, execline, skalibs.
# Three separate sources, built in order and installed together.
# s6-rc arrives in phase 2: in phase 1 the boot uses only s6-svscan.
#
# Static link: the phase 1 rootfs has no libc.
# The skarnet configure scripts enable static libraries by default:
# --disable-shared is enough.
pkgname=s6
pkgver=2.15.1.1
source_url=https://skarnet.org/software/s6/s6-2.15.1.1.tar.gz

S6_SOURCES="skalibs-2.16.0.0 execline-2.10.0.0 s6-2.15.1.1"

build() {
    prefix="$pkgdir/usr"
    mkdir -p "$prefix"

    for p in $S6_SOURCES; do
        dir="$WORK/src/$p"
        [ -d "$dir" ] || extract_tar "$SOURCES/$p.tar.gz" "$dir"

        echo "building $p"
        (
            cd "$dir"
            # skalibs installs its system description in
            # lib/skalibs/sysdeps: execline and s6 must find it there,
            # not in /usr/lib/skalibs (the configure default).
            set -- --prefix=/usr --disable-shared \
                --with-include="$prefix/include" \
                --with-lib="$prefix/lib"
            if [ "$p" != "skalibs"* ]; then
                set -- "$@" --with-sysdeps="$prefix/lib/skalibs/sysdeps"
            fi
            CFLAGS="${CFLAGS:-}" LDFLAGS="${LDFLAGS:-} -static" ./configure "$@"
            make -j"$JOBS"
            make DESTDIR="$pkgdir" install
        )
    done
}
