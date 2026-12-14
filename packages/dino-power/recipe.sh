# Ricetta: dino-power.
# Binario statico setuid root per spegnimento e riavvio dal desktop.
# Accetta solo "shutdown" e "reboot"; niente comandi arbitrari.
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
