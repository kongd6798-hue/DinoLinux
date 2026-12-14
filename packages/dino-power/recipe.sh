# Recipe: dino-power.
# Static setuid root binary for shutdown and reboot from the desktop.
# Accepts only "shutdown" and "reboot"; no arbitrary commands.
pkgname=dino-power
pkgver=1.0

build() {
    "${CC:-gcc}" -static -O2 -Wall -Wextra -o dino-power \
        "${ROOT:-.}/packages/dino-power/power.c"
}

package() {
    install -d "$pkgdir/usr/bin"
    install -m 4755 dino-power "$pkgdir/usr/bin/dino-power"
}
