# 11 — Visual identity

All assets are in `branding/`. This page only has the rules and the integration points.

## 1. In one line

**Fossil amber on ink, a dinosaur footprint with a digital knot, the slogan "Evolve."**

| Element | Choice | File |
|---|---|---|
| Mark | Three-toe footprint + square knot | `branding/logo/dinolinux-mark.svg` |
| Main logo | Mark + Inter wordmark as outlines | `branding/logo/dinolinux-logo.svg` |
| Application icon | Ink squircle, amber mark | `branding/logo/dinolinux-icon.svg` |
| Favicon | Simplified mark, 16-32 px | `branding/logo/favicon.svg` |
| Colours | Amber, ink, bone, teal | `branding/palette/palette.json` |
| Fonts | Inter (UI), JetBrains Mono (terminal) | `branding/fonts/fonts.md` |
| Slogan | "Evolve." / "Light by nature." | `branding/guidelines/` |

The slogan is not translated. It is fixed English copy.

## 2. Why it is light

1. **SVG and CSS, not images.** The wallpapers are two 2 KB SVG files; PNGs exist only
   for GRUB, splash and raster icons.
2. **No font in the logo.** The wordmark is converted to outlines: zero dependencies.
3. **GTK theme as a Adwaita override.** One CSS file, not a complete theme with hundreds
   of images.
4. **IceWM with colours only.** No pixmap: the Lite theme is a text file plus small
   window-button images.
5. **One animation**: the boot progress bar. No blur, no mandatory compositing.

## 2b. The wallpaper

A low-poly sauropod silhouette takes the right side, from 20% to 35% of the width, and
stays under 15% coverage: it is recognisable without competing with icons, panel and
windows. Colours: only amber, deep amber and teal from the palette, with low-opacity
washes. No teeth, no attack pose, no cartoon effect.

| Version | File |
|---|---|
| Dark 1080p / 1440p / 4K | `wallpaper/png/dinolinux-dark-*.png` |
| Light 1080p / 1440p / 4K | `wallpaper/png/dinolinux-light-*.png` |
| Before/after comparison | `wallpaper/compare/index.html`, `compare.png` |

The GRUB background uses the same dark SVG. Logo, mark, icon, favicon and palette do not
change.

## 3. System integration

| Point | File | How |
|---|---|---|
| GRUB | `build/iso.sh` | Copies `branding/boot/grub/` into `/boot/grub/theme/` and sets `theme=` |
| Rootfs | `build/rootfs.sh` | Calls `branding/install.sh <rootfs> <profile>` |
| os-release | `overlay/base/etc/os-release` | `LOGO=` and `ANSI_COLOR` |
| Desktop | `branding/desktop/xfce/` | xfconf channels with theme, icons, cursors, wallpaper |
| Lite | `branding/desktop/icewm/` | Colour theme, start button and menu |
| Login | `branding/login/greeter/config.toml` | greetd + tuigreet |
| Installer | `branding/installer/` | HTML and CSS mockups; the shell engine stays separate |
| Website | `branding/web/brand.css` | Variables and components |

## 4. Application order

1. Packages (GTK, Qt, fonts, icons).
2. `branding/install.sh` copies theme, icons, wallpapers and GRUB.
3. The overlay writes the user configuration (`os-release`, xfconf, greetd).
4. `build/iso.sh` puts the GRUB theme in the ISO.

## 5. What is missing, and when it arrives

| Piece | Phase | Note |
|---|---|---|
| Compiled cursors | 4 | `branding/cursors/build.sh` needs `xcursorgen` on the build host |
| GTK theme on real Xfce | 4 | Must be tested on Xfce 4.20: some selectors change |
| More icons | 4 | The set covers system, packages, network and power |
| Public website | 6 | `branding/web/` is the base, without a framework |
| Real lock screen | 4 | Today it is a mockup; the locker depends on xscreensaver/light-locker |

## 6. Quick rules

- Amber is an accent: at most 10% of the surface.
- The logo is not rotated, deformed or coloured outside the palette.
- Below 24 px use the favicon, not the full logo.
- Every new screen uses `branding/web/brand.css`: no colours written by hand.
