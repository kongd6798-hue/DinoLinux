# Ricetta: s6, execline, skalibs.
# Tre sorgenti separati, compilati in ordine e installati insieme.
# s6-rc arriva in fase 2: in fase 1 il boot usa solo s6-svscan.
#
# Link statico: il rootfs di fase 1 non ha libc.
# I configure di skarnet hanno le librerie statiche attive per default:
# basta --disable-shared.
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

        echo "compilo $p"
        (
            cd "$dir"
            # skalibs installa la sua descrizione di sistema in
            # lib/skalibs/sysdeps: execline e s6 la devono trovare li',
            # non in /usr/lib/skalibs (che e' il default di configure).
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
