# Recipe: dino-i18n.
# Installs the catalogues, the shell runtime, timezones and the dino-tz tool.
# The .sh catalogues are compiled on the build host with i18n/tools/build.py.
pkgname=dino-i18n
pkgver=1.0

package() {
    _out="$ROOT/out/locale"
    if [ ! -f "$_out/en_US.sh" ]; then
        _py=
        for c in python3 python; do
            command -v "$c" >/dev/null 2>&1 && { _py=$c; break; }
        done
        [ -n "$_py" ] || { echo "python3 is needed to compile i18n" >&2; exit 1; }
        ( cd "$ROOT" && "$_py" i18n/tools/build.py )
    fi

    mkdir -p "$pkgdir/usr/share/dino/locale" \
             "$pkgdir/usr/share/dino/lib" \
             "$pkgdir/usr/share/dino/tz" \
             "$pkgdir/usr/share/dino/i18n/locales" \
             "$pkgdir/usr/bin" \
             "$pkgdir/usr/share/zoneinfo" \
             "$pkgdir/etc" \
             "$pkgdir/etc/default"

    for f in "$_out"/*.json "$_out"/*.sh; do
        [ -f "$f" ] && install -m 0644 "$f" "$pkgdir/usr/share/dino/locale/"
    done
    install -m 0644 "$ROOT/i18n/lib/i18n.sh" "$pkgdir/usr/share/dino/lib/i18n.sh"
    install -m 0644 "$ROOT/i18n/tz/timezones.txt" "$pkgdir/usr/share/dino/tz/"
    install -m 0644 "$ROOT/i18n/tz/timezones.json" "$pkgdir/usr/share/dino/tz/"
    install -m 0644 "$ROOT/i18n/tz/regions.json" "$pkgdir/usr/share/dino/tz/"
    install -m 0644 "$ROOT/i18n/tz/regions.tsv" "$pkgdir/usr/share/dino/tz/"
    install -m 0755 "$ROOT/i18n/tz/dino-tz" "$pkgdir/usr/bin/dino-tz"

    # The original catalogues stay readable: one language = one folder.
    for dir in "$ROOT"/i18n/locales/*/; do
        _code=$(basename "$dir")
        mkdir -p "$pkgdir/usr/share/dino/i18n/locales/$_code"
        install -m 0644 "$dir/messages.json" \
            "$pkgdir/usr/share/dino/i18n/locales/$_code/messages.json"
    done
    install -m 0644 "$ROOT/i18n/languages.json" "$pkgdir/usr/share/dino/i18n/"

    printf 'LANG=en_US.UTF-8\nLC_ALL=\n' > "$pkgdir/etc/locale.conf"
    printf 'XKBMODEL="pc105"\nXKBLAYOUT="us"\nXKBVARIANT=""\nXKBOPTIONS=""\n' \
        > "$pkgdir/etc/default/keyboard"
    printf 'KEYMAP=us\n' > "$pkgdir/etc/vconsole.conf"
}
