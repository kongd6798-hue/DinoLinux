# Fonts

| Role | Font | Licence | Weight | Why |
|---|---|---|---|---|
| Interface | **Inter** | OFL 1.1 | 400, 500, 600 | Readable at 11 px, open shapes, good rendering without aggressive hinting |
| Terminal and code | **JetBrains Mono** | OFL 1.1 | 400, 700 | Distinguishable characters (0/O, 1/l/I), generous x-height |
| Fallback | DejaVu Sans / DejaVu Sans Mono | free | — | Already present on almost every X11 system |

## Why not other fonts

- Inter is variable: one file covers all weights. The `inter-font` package is ~1.2 MB
  with only the needed weights.
- JetBrains Mono replaces the system monospace only in the terminal: no cost for the rest
  of the interface.
- Core installs no fonts: it uses the kernel console and, when present, the firmware
  font. Not a single extra byte.

## Usage rules

1. Inter for everything: titles, labels, menus, installer.
2. JetBrains Mono for the terminal, logs, hashes, versions.
3. UI sizes: 10, 11, 13, 16, 20, 28 px. Line height 1.4.
4. Never amber text on Bone: 2.0:1 contrast, unreadable.
5. The wordmark is already outlines: the font is not needed for the logo.

## Installation (phase 4)

```
packages/inter-font/recipe.sh
packages/jetbrains-mono/recipe.sh
```

They install into `/usr/share/fonts/`. GTK and Qt find them through fontconfig, with no
extra configuration.
