# DinoLinux - visual identity

Ready-to-use assets. No dependency on online services.

```
branding/
├── logo/            logo, mark, icon, favicon (SVG + PNG)
├── palette/         colours in JSON, CSS and a table
├── fonts/           recommended fonts and rules
├── guidelines/      usage guidelines
├── wallpaper/       dark/light wallpapers with a dinosaur, 1080p, 1440p, 4K
│                    compare/ before/after comparison
├── boot/            GRUB theme and boot splash
├── icons/           "Dino" system icon theme
├── gtk/             GTK 3 and GTK 4 themes
├── qt/              Qt stylesheet and qt5ct profile
├── cursors/         X11 cursors (SVG sources + build)
├── desktop/         panel and themes for Xfce and IceWM
├── login/           greetd, login, lock and shutdown screens
├── installer/       HTML mockups of the installer screens
├── web/             brand CSS for the site and the mockups
└── install.sh       copies the assets into a rootfs
```

## Preview

`preview.html` shows the logo, palette, icons, wallpapers, boot screen, all mockups and
the languages. The mockups read the catalogues in `i18n/`, so they need the repository
root, not only `branding/`:

```sh
python -m http.server 8765 --bind 127.0.0.1
# then open http://127.0.0.1:8765/branding/preview.html
```

The selector at the top changes the language of every mockup (`?lang=it_IT`). Without the
selector the language comes from `navigator.language`, with `en_US` as the base.

## Regenerate

```sh
python scripts/brand/build_assets.py   # SVG (wordmark as outlines, needs fontTools)
node scripts/brand/render.mjs          # PNG (needs @resvg/resvg-js)
```

`scripts/brand/.cache/` holds the downloaded Inter font: it must not be committed.

## Rule

Every asset is light: SVG for the desktop, PNG only where a program requires it (GRUB,
splash, raster icons). No effect that needs modern GPUs.
