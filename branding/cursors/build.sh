#!/bin/sh
# branding/cursors/build.sh - genera i cursori X11 con xcursorgen.
#
# Serve: rsvg-convert (o inkscape) e xcursorgen.
# I file .cursor (configurazione di xcursorgen) sono generati qui:
# un cursore per misura, con il punto attivo in alto a sinistra.
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
OUT=${1:-$HERE/Dino}
SIZES="24 32 48"
NAME=cursors

command -v xcursorgen >/dev/null 2>&1 || {
    echo "xcursorgen mancante (pacchetto x11-apps o xcursorgen)" >&2; exit 1
}

if command -v rsvg-convert >/dev/null 2>&1; then
    RSVG=rsvg-convert
elif command -v inkscape >/dev/null 2>&1; then
    RSVG=inkscape
else
    echo "serve rsvg-convert o inkscape per gli SVG" >&2
    exit 1
fi

# Nome X11 del cursore: file SVG sorgente.
CURSORS="left_ptr:left_ptr text:text wait:wait hand2:hand2 crosshair:crosshair
sb_v_double_arrow:sb_v_double_arrow sb_h_double_arrow:sb_h_double_arrow"

mkdir -p "$OUT/$NAME"

for entry in $CURSORS; do
    name=${entry%%:*}
    src=${entry##*:}
    : > "$HERE/.$name.cursor"
    for size in $SIZES; do
        png="$HERE/.$name-$size.png"
        if [ "$RSVG" = rsvg-convert ]; then
            rsvg-convert -w "$size" -h "$size" -o "$png" "$HERE/svg/$src.svg"
        else
            inkscape "$HERE/svg/$src.svg" -w "$size" -h "$size" -o "$png" >/dev/null 2>&1
        fi
        echo "$size 2 2 $png" >> "$HERE/.$name.cursor"
    done
    xcursorgen "$HERE/.$name.cursor" "$OUT/$NAME/$name"
    rm -f "$HERE/.$name.cursor" "$HERE/.$name-"*.png
    echo "cursore $name"
done

cp "$HERE/index.theme" "$OUT/$NAME/index.theme"
echo "pronto: $OUT/$NAME"
