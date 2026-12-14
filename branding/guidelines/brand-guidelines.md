# DinoLinux guidelines

## 1. Slogan

- **Primary: "Evolve."**
- Secondary: "Light by nature."
- Descriptive (one line): "Essential Linux, for yesterday's hardware and today's."

Use: "Evolve." takes a capital letter only at the start, with the full stop. It is not
translated. It sits next to the logo only in the large version (poster, website, boot
screen).

## 2. The mark

A three-toe dinosaur footprint, with a square knot above the middle toe.
Meaning: fossil (robustness, long time) + knot (digital, network, packages).

- The mark alone is the "compact logo".
- With the "DinoLinux" wordmark it is the "main logo".
- The knot is always amber, except in the monochrome version.

## 3. Clear space and minimum sizes

- Clear space: at least 1/4 of the mark height on every side.
- Horizontal logo: minimum width 96 px (28 mm in print).
- Mark: minimum side 16 px. Below 24 px use `favicon.svg`.
- Application icon: 32 px minimum.
- Do not rotate, distort or change the proportions between mark and text.

## 4. Versions

| File | When |
|---|---|
| `dinolinux-logo.svg` | light backgrounds (Ink on Bone) |
| `dinolinux-logo-dark.svg` | dark backgrounds (Bone on Ink) |
| `dinolinux-logo-mono.svg` | one ink, print, engraving |
| `dinolinux-mark.svg` | square spaces, panels, avatars |
| `dinolinux-icon.svg` | launchers, .desktop files, packages |
| `favicon.svg` | 16-32 px, website and tabs |

## 5. Colour

Palette in `branding/palette/`. Rule: amber is the accent (at most 10% of the surface),
ink is the base, teal is the second voice. Never amber on bone for text.

## 6. Typography

Inter for the interface, JetBrains Mono for the terminal and logs. See
`branding/fonts/fonts.md`.

## 7. Motion

- Duration 120-200 ms, `ease-out`.
- Opacity and transforms only: no blur, no large shadows.
- The boot animates nothing beyond a bar: on a Pentium 4 an animation costs more than it
  is worth.
- Respect "reduce motion" when the system exposes it.

## 8. Icons

24×24 grid, 1.75 stroke, rounded ends, two tones (amber + neutral). No detail below
1.5 px. See `branding/icons/`.

## 9. What not to do

1. Do not use the logo as a full-opacity background: 8% maximum.
2. Do not add hard shadows or thick outlines.
3. Do not put the wordmark on photos or textures without a contrast panel.
4. Do not invent new colours outside the palette.
5. Do not use the mark to imply endorsement by a third party.
6. Do not translate "DinoLinux" and do not split it into "Dino Linux" in the logo.

## 10. Applications

| Where | File |
|---|---|
| GRUB | `branding/boot/grub/theme.txt` |
| Splash | `branding/boot/splash/` |
| Desktop | `branding/wallpaper/` |
| Icons | `branding/icons/Dino/` |
| GTK / Qt | `branding/gtk/`, `branding/qt/` |
| Login | `branding/login/` |
| Installer | `branding/installer/mockups/` |
| Website | `branding/web/brand.css` |
