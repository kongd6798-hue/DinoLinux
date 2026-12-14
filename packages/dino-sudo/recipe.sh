# Ricetta: dino-sudo.
# Binario statico /usr/bin/sudo: esegue comandi come un altro utente dopo
# aver verificato la password in /etc/shadow. Niente PAM, niente librerie
# dinamiche: il rootfs di fase 1 non le ha.
#
# /etc/sudoers arriva dall'overlay (gruppi wheel e sudo).
pkgname=dino-sudo
pkgver=1.0

build() {
    "${CC:-gcc}" -static -O2 -Wall -Wextra -o sudo \
        "${ROOT:-.}/packages/dino-sudo/sudo.c" -lcrypt
}

package() {
    install -d "$pkgdir/usr/bin"
    # 4755: solo sudo ha il bit setuid.
    install -m 4755 sudo "$pkgdir/usr/bin/sudo"
}
