# Recipe: base-files.
# Creates the minimal FHS structure and the usrmerge links.
# Configuration files come from the overlay.
pkgname=base-files
pkgver=1.0

package() {
    for d in \
        usr/bin usr/sbin usr/lib usr/share \
        etc dev proc sys run tmp \
        home/dino root var/log var/spool var/cache; do
        mkdir -p "$pkgdir/$d"
    done

    ln -sfn usr/bin "$pkgdir/bin"
    ln -sfn usr/sbin "$pkgdir/sbin"
    ln -sfn usr/lib "$pkgdir/lib"

    chmod 1777 "$pkgdir/tmp"
    chmod 0700 "$pkgdir/root"
}
