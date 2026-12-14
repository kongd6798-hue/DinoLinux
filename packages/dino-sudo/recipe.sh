# Recipe: dino-sudo.
# Static /usr/bin/sudo binary: runs commands as another user after checking
# the password in /etc/shadow. No PAM, no dynamic libraries: the phase 1
# rootfs does not have them.
#
# /etc/sudoers comes from the overlay (wheel and sudo groups).
pkgname=dino-sudo
pkgver=1.0

build() {
    "${CC:-gcc}" -static -O2 -Wall -Wextra -o sudo \
        "${ROOT:-.}/packages/dino-sudo/sudo.c" -lcrypt
}

package() {
    install -d "$pkgdir/usr/bin"
    # 4755: only sudo has the setuid bit.
    install -m 4755 sudo "$pkgdir/usr/bin/sudo"
}
