# 04 — Desktop and profiles

## 1. The three profiles

One package tree, three lists. Profiles are text files, not separate builds of the code.

```
config/profile/core.conf
config/profile/lite.conf
config/profile/desktop.conf
```

Each profile lists: packages, overlays, enabled s6 services and the expected ISO size.

| | Core | Lite | Desktop |
|---|---|---|---|
| Interface | console | X11 + IceWM | X11 + Xfce |
| Idle RAM | ≤ 45 MB | ≤ 130 MB | ≤ 500 MB (no browser) |
| Processes | ≤ 25 | ≤ 55 | ≤ 110 |
| Installed size | ~700 MB | ~1.6 GB | ~4.5 GB |
| Minimum CPU | Pentium 4 | Pentium 4 | Core 2 Duo |
| Minimum RAM | 256 MB | 512 MB | 2 GB (1 GB possible with zram) |

Current Lite build, measured in QEMU with 1 GB of RAM: **95 MB of RAM** (`free -m`).
That is inside the 130 MB budget. The process count was last measured at 73 before the
desktop shell landed (target 55); it was not re-measured in the last run. The process
budget is open and tracked in `docs/00-project-status.md`.

## 2. DinoLinux Core

Terminal only. It is the base of everything and the profile for servers, VMs and
recovery.

Main packages:

| Category | Packages |
|---|---|
| Base | musl, busybox (live/initramfs only), bash, dash, coreutils, util-linux, shadow, doas |
| Text | nano, vi, less, grep, sed, gawk, findutils, diffutils |
| Archive | tar, gzip, xz, zstd, unzip |
| System | s6, s6-rc, udev, e2fsprogs, dosfstools, util-linux (mount, agetty) |
| Network | ifupdown-ng, dhcpcd, wpa_supplicant, iproute2, curl, ca-certificates, openssh (optional) |
| Monitoring | htop, procps-ng, lsof, strace |
| Dino | dino-pkg, dino-net, dino-install (TUI) |

Active s6 services: `udevd`, `getty-tty1..3`, `mount-local`, `sysctl`, `nftables`.
Optional: `dhcpcd`, `wpa_supplicant`, `sshd`.

Typical use: minimal server, virtual machine, recovery environment, container base.

## 3. DinoLinux Lite

Very light graphical environment for 1 GB of RAM and old integrated GPUs.

Window manager choice: **IceWM**.

| WM | RAM | Pros | Cons |
|---|---|---|---|
| IceWM | ~15-25 MB | stable, theme, menu, taskbar, pure X11 | dated look |
| Fluxbox | ~10-20 MB | very light | awkward configuration |
| Openbox | ~15-20 MB | clean, standard | no panel included |
| i3 | ~20 MB | tiling, productive | needs configuration, not for everyone |
| Xfce | ~250-400 MB | complete | too much for 1 GB |

IceWM is the right choice for a profile that is "light but usable by anyone".

Components:

| Function | Package | Notes |
|---|---|---|
| X server | xorg-server | 21.x, with `modesetting`, `intel`, `amdgpu` |
| Input | xf86-input-libinput | reliable hotplug |
| WM | icewm | light dark theme; taskbar hidden, it only manages windows |
| Desktop shell | dino-shell | wallpaper, icons, dock, panel, menu, right click, settings; ~20 MB RSS |
| Terminal | xterm | 2 MB, no dependencies |
| File manager | pcmanfm | GTK3, ~30 MB RAM (windows only, no desktop) |
| Editor | mousepad | GTK3, light |
| Images | feh | wallpaper and viewer |
| PDF | zathura + mupdf | ~40 MB RAM |
| Browser | netsurf | ~40 MB RAM; Firefox ESR i686 optional if still available |
| Video/audio | mpv + ALSA | no PulseAudio/PipeWire |
| Network | dino-net (TUI) + wpa_cli | no applet |
| Tools | lxrandr, arandr, xinput | screen and input |

Audio: **direct ALSA** with `dmix` in `/etc/asound.conf`. PipeWire costs 40-60 MB: too
much for 1 GB. Apps that require PulseAudio use `apulse` (a shim, ~1 MB).

s6 services: base + `dhcpcd`, `wpa_supplicant` when configured, `zram` (RAM < 2 GB).
The graphical login is `dino-greeter`; after the password it starts IceWM through
`icewm-session`, and IceWM runs `dino-session`, which starts `dino-shell`.

### Login screen: `dino-greeter`

`dino-greeter` is one X11 client that draws its own screen with Cairo and Pango.
It replaces SLiM, which could only scale a background image and a fixed panel.

| Part | Design |
|---|---|
| Background | the official wallpaper, dark or light, with a soft vignette |
| Panel | rounded, translucent, frosted: the wallpaper under it is blurred in software |
| Clock | time and date at the top, from the date and time format of the catalogue |
| User | brand medallion as the avatar, user name and session (`IceWM (X11)`) |
| Fields | user name and password: amber focus, teal hover, text caret |
| Button | amber, with hover and press animation |
| Motif | the fossil mark of the logo, repeated faintly on the panel |
| System | shut down, restart and suspend, as three small buttons at the bottom |
| Theme | sun or moon button: dark and light |
| Language | the `login` group of the catalogue, 19 languages |

It starts its own X server on VT 1, reads `/etc/shadow` itself like `dino-sudo`,
and stops X when the session ends, so a logout comes back to the login.
`/etc/dino/greeter.conf` sets the theme, the user and, optionally, the language:
when the line is absent, `/etc/dino/locale` and then `LANG` decide.
The same binary can draw a frame without X: `dino-greeter --render out.png`
(for documentation and screenshots, not for the running system).
When the session starts, the greeter hides, closes its X connection and frees its
pictures and drawing buffers, so the session keeps that RAM.

### Desktop shell: `dino-shell`

`dino-shell` is one X11 client (Cairo + Pango) that draws the whole Lite interface.
It replaces `pcmanfm --desktop`, which cost 87 MB of RSS, and the old panel.
IceWM stays as the window manager only: its own taskbar is hidden.

| Part | Design |
|---|---|
| Desktop | wallpaper scaled once and cached, icons from `~/Desktop`, double click to open |
| Icons | PNG rasterised at build time from `branding/icons/Dino`; the glyphs of network, audio and battery are drawn with Cairo |
| Drag and drop | icons move by mouse; positions are saved in `~/.config/dino/desktop.conf`; drop on a folder moves the item into it |
| Right click | own context menu: on the desktop (new folder, open home, dark/light), on an icon (open, move to trash), on the dock (new window, close all), on the panel (close window) |
| Dock | vertical, left: menu, files, browser, terminal, settings, power, plus the running applications; active mark and running dot |
| Panel | bottom: workspaces (EWMH), window buttons, updates, network, audio, battery, clock and date |
| Menu | own window: search box with keyboard, applications, recent files from `recently-used.xbel`, settings, updates, power |
| Settings | small own window: version from `/etc/os-release`, kernel, shell line, dark/light wallpaper swatches |
| Toast | short notice for items that are not in the image (browser, updates) |

The menu is translated with the `menu` group of the catalogue (19 languages).
`dino-wallpaper` writes `~/.config/dino/wallpaper`; the shell reads it at start and
checks it once a second, so a theme change applies to the desktop at once.
The browser and the update manager are not in the image: the shell says so with a
toast instead of opening an empty window.

### Before and after the desktop shell

Both columns are real QEMU screen dumps from this repository (`docs/images/`).

| | Before (IceWM taskbar, lxpanel, PCManFM desktop) | After (`dino-shell`) |
|---|---|---|
| Desktop | PCManFM drew wallpaper and icons; 87 MB RSS | `dino-shell` draws wallpaper and icons; 20 MB RSS |
| Panel | IceWM taskbar visible at the top | own panel at the bottom: workspaces, windows, status, clock |
| Dock | none | vertical dock on the left with six pinned icons, running apps, active mark |
| Menu | IceWM menu with its own icons | own menu: search with keyboard, applications, recent files, settings, updates, power |
| Right click | PCManFM menus | own context menus on desktop, icon, dock and panel |
| Settings | none | own small window: version, kernel, shell line, dark/light swatches |
| RAM in use | 153 MB | **95 MB** |
| Screenshot | `lite-desktop-before.png`, `lite-menu-before.png` | `lite-desktop.png`, `lite-menu.png` |

## 4. DinoLinux Desktop

Complete but light environment. Choice: **Xfce 4.20** on X11.

| DE | RAM | Pros | Cons |
|---|---|---|---|
| Xfce | ~250-400 MB | mature, GTK3, complete, configurable | not very modern |
| LXQt | ~250-350 MB | Qt, light | Qt dependencies, less polished |
| MATE | ~350-500 MB | classic and stable | heavier |
| GNOME/KDE | 800 MB-1.5 GB | complete | excluded by the RAM goal |

Desktop components:

| Function | Package |
|---|---|
| DE | xfce4-session, xfwm4, xfce4-panel, xfdesktop, thunar, xfce4-terminal |
| Utilities | mousepad, ristretto, xfce4-screenshooter, xfce4-power-manager, xfce4-settings |
| Display manager | greetd + tuigreet (text, ~1 MB) |
| Browser | Firefox ESR (musl build) |
| PDF | zathura + mupdf |
| Video | mpv |
| Audio | PipeWire + WirePlumber only if RAM ≥ 2 GB; otherwise ALSA |
| Network | dino-net; NetworkManager optional |
| Printing | cups (optional, not preinstalled) |
| Bluetooth | bluez (optional) |
| Fonts | DejaVu, Liberation, Noto Sans (subset) |
| Theme | Adwaita + Papirus icons (subset) |

Firefox ESR: needs a dedicated build, Rust and mozilla-central. It is the most expensive
package of the project (2-4 hours of build, 2-3 GB of sources). Alternatives: NetSurf
(light but incompatible with many sites) and Badwolf (WebKitGTK, 150-250 MB RAM).
Plan: Firefox ESR from phase 4 on x86_64; on x86, Mozilla is closing i686 support, so
NetSurf is the reference browser and Firefox depends on working i686 builds still
existing.

NVIDIA: **not supported** with musl (see README). On NVIDIA GPUs, `nouveau` with Mesa is
used. On recent GPUs the 3D performance is poor; the user is told.

Wayland: not the default. Xfce is still X11-first and old GPUs lack complete Wayland
drivers. A possible experimental Wayland session in phase 6 with `labwc` (Lite), if
requested.

## 5. RAM budget (estimated)

| Component | Core | Lite | Desktop |
|---|---|---|---|
| Kernel + slab | 25 | 30 | 40 |
| s6 + udev | 3 | 3 | 4 |
| Console/getty | 1 | 1 | 1 |
| Xorg | — | 25 | 35 |
| WM/DE | — | 20 | 180 |
| Network services | 0-10 | 0-10 | 0-10 |
| Other | 5 | 10 | 30 |
| **Total** | **~40** | **~90-110** | **~300-400** |

With a browser: +500-900 MB (Firefox). That is why Desktop declares 2 GB minimum.

## 6. What not to include

- LibreOffice (500 MB+ of RAM). Use a browser, or AbiWord/Gnumeric as an option.
- A Java runtime by default.
- Printer and scanner drivers: optional packages.
- Bluetooth on Core and Lite.
- Animated themes, 3D compositing, effects.
- Heavy display managers (GDM, SDDM, LightDM) on Lite.

## 7. Live image

- Read-only squashfs rootfs + tmpfs overlay.
- The live profile is the ISO profile (Core, Lite or Desktop): no runtime choice, smaller
  ISOs.
- `dino-install` is in every ISO: started from the terminal (Core) or the menu
  (Lite/Desktop).
- Live RAM requirement: ~150 MB (Core), ~350 MB (Lite), ~800 MB (Desktop).
- Optional persistence: a partition with the label `DINO_PERSIST`, mounted as the upper
  overlay.

## 8. Alternatives considered and rejected

| Alternative | Why not |
|---|---|
| Wayland + sway on Lite | Intel GMA and old AMD GPUs lack complete Wayland drivers; X11 is safer on 2005-2010 hardware |
| LXDE | barely maintained |
| Openbox + tint2 + pcmanfm as a "desktop" | more pieces to integrate, less coherent than IceWM |
| KDE Plasma | RAM and dependencies outside the goal |
| GNOME | same |
| Single image with profile choice at boot | huge ISO and wasted RAM; the choice is made at download time |
