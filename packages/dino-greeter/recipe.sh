# Recipe: dino-greeter.
#
# The Lite profile builds this program inside build/lite.sh: it needs the
# X11, Cairo and Pango headers of the build host and the same libraries in
# the rootfs. On Core there is no graphical login, so the recipe does
# nothing there.
pkgname=dino-greeter
pkgver=0.1
pkgrel=1

build() {
    :
}

package() {
    :
}
