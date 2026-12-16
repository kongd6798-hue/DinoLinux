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

Current Lite build, measured in QEMU with 1 GB of RAM: **94 MB of RAM** (`free -m`).
That is inside the 130 MB budget. The process count was last measured at 73 before the
desktop shell landed (target 55); it was not re-measured in the last run. The process
budget is open and tracked in `docs/00-project-status.md`. In the 3F run, `dino-shell`
used 0.00% idle CPU over 5 s and 1.0 voluntary wakeup per second.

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
| Terminal welcome | dino-welcome + terminal.rc | ASCII logo, version, edition, kernel, RAM, language, host |
| Admin command | dino | front end for sudo: `dino poweroff`, `dino bash`; sudo unchanged |
| Terminal | xterm | 2 MB, no dependencies |
| File manager | pcmanfm | GTK3, ~30 MB RAM (windows only, no desktop) |
| Editor | mousepad | GTK3, light |
| Images | feh | wallpaper and viewer |
| PDF | zathura + mupdf | ~40 MB RAM |
| Browser | Dino Browser (GTK3 + WebKitGTK 4.1) | official browser; ~190 MB with 1 tab and ~280 MB with 5 light tabs (whole VM, `free -m`, benchmark ISO) |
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
| Session | a pill with the monitor glyph and the session name (`IceWM (X11)`) |
| Fields | user name and password: leading user and lock glyphs, amber focus, teal hover, text caret |
| Button | amber, with hover and press animation and an arrow glyph |
| Motif | the fossil mark of the logo, repeated faintly on the panel |
| System | shut down, restart and suspend as three round glass plates with line glyphs |
| Theme | sun or moon on the same round glass plate: dark and light |
| Language | the `login` group of the catalogue, 19 languages |

All icons use one line family: a 20-unit grid, 1.8 stroke, round caps and
corners, the same amber, teal and muted tones of the palette. Icon buttons
share one round glass plate with a subtle border that turns amber on hover.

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
| Right click | own context menu: on the desktop (new folder, open home, dark/light), on an icon (open, move to trash), on the dock (new window, close all), on the panel (close window); rounded glass panel with the amber active bar, like the dock |
| Dock | vertical, left: menu, files, browser, terminal, settings, power, plus the running applications; active mark and running dot |
| Panel | bottom: window buttons, updates, network, audio, battery, clock and date; one workspace, so no workspace switcher |
| Menu | own window: search box with keyboard, applications, recent files from `recently-used.xbel`, settings, updates, power |
| Settings | small own window: version from `/etc/os-release`, kernel, shell line, dark/light wallpaper swatches |
| Toast | short notice for items that are not in the image (browser, updates) |

The menu is translated with the `menu` group of the catalogue (19 languages).
`dino-wallpaper` writes `~/.config/dino/wallpaper`; the shell reads it at start and
checks it once a second, so a theme change applies to the desktop at once.
The update manager is not in the image: the shell says so with a toast instead
of opening an empty window. The dock and the menu open Dino Browser.

### Browser: Dino Browser

The official DinoLinux browser is **Dino Browser** (`dino-browser`). It uses the
existing **WebKitGTK 4.1** engine with a small **GTK3** interface written in C
(`packages/dino-browser/browser.c`). WebKitGTK does the HTML/CSS rendering,
JavaScript, network, media and PDF display through its built-in PDF.js viewer;
the project code only adds the Dino interface and browser functions. The other
options were rejected: Falkon and QtWebEngine bring the Qt stack and more RAM,
and a new web engine or HTML parser is out of scope.

| Part | Behaviour |
|---|---|
| Tabs | new tab, close tab, several URLs on the command line open as tabs |
| Navigation | address bar; plain words search with DuckDuckGo; back/forward/reload |
| History | `~/.config/dino-browser/history.txt`; History window (`Ctrl+H`) |
| Bookmarks | `~/.config/dino-browser/bookmarks.txt`; add (`Ctrl+D`), Bookmarks window (`Ctrl+B`) |
| Downloads | `~/Downloads` with unique names; Downloads window (`Ctrl+J`) |
| Homepage | `/usr/share/dino/browser/home.html`: inline Dino logo, DuckDuckGo search, docs, GitHub, releases, changelog |
| Edit and view | copy and paste, zoom (`Ctrl++`, `Ctrl+-`, `Ctrl+0`), find in page (`Ctrl+F`) |
| PDF | opened in the WebKitGTK PDF.js viewer |
| Engine | WebKitGTK 4.1 on GTK3; bubblewrap sandbox from the Debian package |

Desktop integration: `dino-shell` starts `dino-browser` from the dock and the
menu; IceWM has a Browser menu entry; `/usr/share/applications/dino-browser.desktop`
installs the icon and MIME types; `/etc/xdg/mimeapps.list` sets Dino Browser as
the default for HTTP, HTTPS, HTML, XHTML and PDF.

RAM benchmark in QEMU on one temporary ISO (Lite rootfs plus Firefox ESR and
Chromium, 1536 MB RAM, KVM, 1280x800, `https://example.com/?tab=N`, browser
closed at 98 MB; PSS is the sum of browser processes from
`/proc/<pid>/smaps_rollup`):

| Browser | 1 tab used | 1 tab PSS | 5 tabs used | 5 tabs PSS |
|---|---|---|---|---|
| Dino Browser (WebKitGTK 4.1) | 193 MB | 233,196 kB | 281 MB | 343,407 kB |
| Firefox ESR | 528 MB | 551,965 kB | 592 MB | 648,405 kB |
| Chromium | 268 MB | 399,313 kB | 311 MB | 440,186 kB |

The benchmark uses light pages; heavier sites use more RAM. The browser test
(`make test-browser`) runs at 1024 MB and uses the same Dino Browser checks:
homepage, HTTPS, Wikipedia, GitHub, search, copy/paste, find/zoom, bookmarks,
history, real download, PDF, five tabs and close. It passed on the final ISO.

### Fluidity and redraws

`dino-shell` runs on X events plus one timer per second (clock, wallpaper
check). The changes in phase 3F:

- Atoms are interned once at start, not looked up on every draw.
- Name, class and type of every client are read once in `refresh_clients` and
  cached; painting never sends a round trip to the X server for another window.
- A dirty bit per window (`DOCK`, `PANEL`, `MENU`, `CTX`, `TOAST`, `SETTINGS`,
  plus the desktop): hovering the dock repaints only the dock, typing in the
  menu repaints only the menu, a clock minute repaints only the panel.
- `PangoFontDescription` objects are reused in a small cache.
- The client list follows root `PropertyNotify` events instead of polling the X
  server every second. Network, audio, battery and updates are read every 5 s.
- The `select` timeout waits for the next second or the toast deadline, so the
  process wakes about once a second when idle (it was 150 ms in phase 3E).

Measured in the running QEMU Lite VM (`/proc/<pid>/stat` and
`/proc/<pid>/status`, 5 s window, `dino-shell`):

| Metric | Value |
|---|---|
| Idle CPU | 0.00% over 5 s |
| Voluntary wakeups | 1.0 per second |
| RSS of `dino-shell` | 19,380 kB |
| RAM in use (whole system) | 94 MB |

The first 3F build still called `refresh_clients()` every 2 s from the tick
(4 `XGetWindowProperty` round trips) and measured 4.6 wakeups/s. Removing that
poll and aligning the timer gave 1.0/s with the same visible behaviour.

### Stability and fluidity 3F.2

Closing a terminal, file manager or editor could make the desktop disappear.
The root cause was a `BadWindow` error on `X_GetProperty`: `dino-shell` read a
client window that had just been destroyed while IceWM was updating
`_NET_CLIENT_LIST`, and the default Xlib error handler terminated the process.
The phase 3F.2 changes are:

- An X error handler ignores transient `BadWindow`, `BadDrawable`, `BadMatch`
  and `BadPixmap` errors instead of exiting.
- `refresh_clients()` reuses the cached title, class and type for known
  windows and queries only new windows; it re-reads only the active window
  title. Root `PropertyNotify` events other than the four EWMH atoms are
  ignored.
- The shell no longer selects `SubstructureNotifyMask` on the root window, so
  window move, resize, map and destroy events do not wake it.
- A `SIGCHLD` handler reaps launched applications: 50 open/close cycles leave
  no zombie children.
- The desktop keeps a damage rectangle. Expose events and icon drags repaint
  only the damaged cells instead of the full 1280x800 wallpaper.
- Unknown Expose events no longer set all dirty bits.

Measured in QEMU, 1280x800, 1024 MB RAM:

| Metric | Before 3F.2 | After 3F.2 |
|---|---|---|
| `dino-shell` idle CPU (5 s) | 0.00% | 0.00% |
| `dino-shell` idle wakeups | 1.7/s | 0.9/s |
| `dino-shell` RSS | 19,012 kB | 18,884 kB |
| CPU during window drag | 0.99% | 0.17% |
| Wakeups during window drag | 9.8/s | 5.2/s |
| 50 open/close cycles | shell died (`BadWindow`) | PASS, 0.19% CPU, 0 zombies |

The new `make test-shell` run passed terminal, file manager and editor
open/close, multiple windows, 50 cycles, drag/resize, light/dark wallpaper and
logout/login. `make test-lite` and `make test-browser` also passed on the same
ISO.

### Terminal welcome screen: `dino-welcome`

`dino-terminal` starts interactive bash with `/etc/dino/terminal.rc`, which
sets the `\u@\h:\w\$` prompt and runs `/usr/bin/dino-welcome` once. The screen
shows the ASCII DINOLINUX logo in the Dino palette and, below it, version,
edition (Core, Lite or Desktop from `/etc/os-release`), kernel, memory available
(`MemAvailable`), current language and hostname. It uses only `sh`, `sed`,
`awk`, `uname` and `/proc`, takes a few milliseconds, and has no dependency.
The terminal opens with a geometry clear of the dock (`86x30+70+36`), so the
logo and the prompt are fully visible.

### The `dino` command

`/usr/bin/dino` is a small front end for `/usr/bin/sudo`: every argument is
passed through, so options `-u`, `-i`, `-s`, `-S`, `-n` work the same. `sudo`
stays installed and unchanged.

```sh
dino poweroff
dino reboot
dino pcmanfm
dino nano file.txt
dino bash
dino --help
```

### Before and after the desktop shell

Both columns are real QEMU screen dumps from this repository (`docs/images/`).

| | Before (IceWM taskbar, lxpanel, PCManFM desktop) | After (`dino-shell`) |
|---|---|---|
| Desktop | PCManFM drew wallpaper and icons; 87 MB RSS | `dino-shell` draws wallpaper and icons; 20 MB RSS |
| Panel | IceWM taskbar visible at the top | own panel at the bottom: windows, status, clock |
| Dock | none | vertical dock on the left with six pinned icons, running apps, active mark |
| Menu | IceWM menu with its own icons | own menu: search with keyboard, applications, recent files, settings, updates, power |
| Right click | PCManFM menus | own context menus on desktop, icon, dock and panel |
| Settings | none | own small window: version, kernel, shell line, dark/light swatches |
| RAM in use | 153 MB | **94 MB** |
| Screenshot | `lite-desktop-before.png`, `lite-menu-before.png` | `lite-desktop.png`, `lite-menu.png` |

### QEMU full screen

The official way to run Lite in QEMU is `scripts/run-lite-qemu.sh` (also
`make run-lite`). It starts in full screen with GTK and virtio-gpu, and enables
KVM when `/dev/kvm` is available:

```sh
scripts/run-lite-qemu.sh                  # full screen, GTK, virtio-gpu, BIOS
scripts/run-lite-qemu.sh --window         # window instead of full screen
scripts/run-lite-qemu.sh --uefi           # full screen with UEFI (OVMF)
scripts/run-lite-qemu.sh --vga std        # full screen with standard VGA
scripts/run-lite-qemu.sh --display sdl    # SDL backend
scripts/run-lite-qemu.sh --no-kvm         # without hardware acceleration
```

Full screen is a QEMU display option: `-display gtk,full-screen=on` or
`-display sdl,full-screen=on`. In the running window, `Ctrl+Alt+F` toggles full
screen and `Ctrl+Alt+G` releases the mouse. The same options can be given by
hand:

```sh
qemu-system-x86_64 -m 1024 -cdrom out/iso/x86_64/lite/latest.iso \
  -vga virtio -display gtk,full-screen=on -enable-kvm -cpu host
```

Boot matrix verified on the final Lite ISO with `scripts/qemu-lite-video-test.py`
(headless serial login as root, then `dino-greeter` alive and `xdpyinfo` working):

| Firmware | Video card | Result | Resolution |
|---|---|---|---|
| BIOS | virtio-gpu | PASS | 1280x800 |
| BIOS | standard VGA | PASS | 800x600 |
| UEFI (OVMF) | virtio-gpu | PASS | 1280x800 |
| UEFI (OVMF) | standard VGA | PASS | 1280x800 |

The full-screen display options were accepted by QEMU (GTK and SDL) on the host.
The visible full-screen window itself was not viewed on a physical monitor; the
matrix above checks the X server and the login screen on each video device.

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
| Browser | Dino Browser (WebKitGTK 4.1, GTK3) |
| PDF | zathura + mupdf |
| Video | mpv |
| Audio | PipeWire + WirePlumber only if RAM ≥ 2 GB; otherwise ALSA |
| Network | dino-net; NetworkManager optional |
| Printing | cups (optional, not preinstalled) |
| Bluetooth | bluez (optional) |
| Fonts | DejaVu, Liberation, Noto Sans (subset) |
| Theme | Adwaita + Papirus icons (subset) |

Dino Browser is the official browser and is already built and tested in Lite.
The Desktop profile does not exist yet; when it is built it will use the same
Dino Browser. Firefox ESR and Chromium are not included in Lite: they were used
only in a temporary benchmark ISO for the RAM comparison. On x86, Mozilla is
closing i686 support, so NetSurf remains the reference browser there until a
WebKitGTK build is tested.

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

With a browser: the phase 4A benchmark measured +95 MB (1 tab) to +183 MB
(5 light tabs) for Dino Browser, +430-494 MB for Firefox ESR and +170-213 MB
for Chromium (`free -m` minus the 98 MB closed baseline). Heavy sites use more;
Desktop still declares 2 GB minimum.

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
