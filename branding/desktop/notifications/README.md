# Notifications

Reference design: `notification.html` and `notification.css`.

| Rule | Value |
|---|---|
| Width | 360 px maximum, 92vw on small screens |
| Position | top right, 12 px from the edge |
| Background | `#1B222C`, border `#2A323D` |
| Accent | 2 px left bar: amber for normal, red for critical messages |
| Icon | 20 px, Dino theme |
| Text | title 13 px semibold Bone, body 12.5 px muted, 2 lines maximum |
| Duration | 4 s normal, 8 s critical; they close on mouse hover |
| Animation | opacity only, 140 ms ease-out |

On Xfce the service is `xfce4-notifyd`: it uses the Dino GTK theme and these rules for
colours and spacing. On Lite (IceWM) notifications are not active by default: the panel
shows only the date and the network state. Adding `dunst` would cost ~1 MB and one
process: it is considered in phase 4.

The critical icon uses `dialog-warning` or `battery-caution` from the Dino theme.
