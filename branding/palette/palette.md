# Palette

No colour is copied from another distribution. The leading pair is **fossil amber** on
**ink** (a cool near-black), with **teal** as the second voice.

| Name | Value | Use | Contrast |
|---|---|---|---|
| Ink | `#161B22` | text on light, dark backgrounds | 14.8:1 on Bone |
| Ink soft | `#1B222C` | panels, raised surfaces | — |
| Basalt | `#0E1319` | deepest background | — |
| Bone | `#F4F1EA` | light surfaces, text on dark | 14.8:1 on Ink |
| Amber | `#E8A33D` | accent, focus, progress | 8.2:1 on Ink |
| Amber deep | `#C97F22` | pressed state | 5.4:1 on Ink |
| Teal | `#2F6E6E` | data, charts, details | 3.6:1 on Ink (borders only) |
| Text | `#D7DCE4` | normal text on dark | 11.5:1 |
| Muted | `#98A2B0` | secondary text | 6.4:1 |
| Line | `#2A323D` | borders | — |
| Success | `#4C9A6A` | confirmations | 4.6:1 on Ink |
| Warning | `#D8A431` | warnings | 7.0:1 |
| Danger | `#C0553F` | errors, destructive actions | 4.0:1 |

## Rules

1. Amber is an accent, not a background: at most 10% of the surface.
2. Teal is never used for small text: insufficient contrast.
3. On light backgrounds the mark uses Ink; on dark backgrounds it uses Bone.
4. Red (`Danger`) is reserved for errors and deletions.
5. No rainbow gradients. Only two gradients: Ink → Basalt and Bone → #E9E3D6.

## Files

- `palette.json`: for scripts and builds.
- `palette.css`: CSS variables (`--dino-*`), with an automatic light theme.
