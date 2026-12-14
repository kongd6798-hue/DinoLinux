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

Current Lite build, measured in QEMU: 74 MB of RAM and 73 processes. RAM is inside the
budget; the process count is not (target 55). The difference is open and tracked in
`docs/00-project-status.md`.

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
| WM | icewm | light dark theme |
| Terminal | xterm | 2 MB, no dependencies |
| File manager | pcmanfm | GTK3, ~30 MB RAM |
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
No display manager: login on tty1, `startx` (Xorg with the setuid wrapper) starts
IceWM. The current Lite build uses SLiM as the graphical login; the switch to `startx`
is a decision for the Core/Installer phase.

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
