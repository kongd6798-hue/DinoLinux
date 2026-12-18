# 00 — Project status and evidence

This page is the single place where the project says what is done, what is tested and
what is only planned. If another document disagrees with this one, this page wins.

Last updated: 2026-12-18 (first physical HP Pavilion 15 Live boot PASS; installer still QEMU-only).

## 1. How to read the labels

| Label | Meaning |
|---|---|
| Designed | Written in the documentation and accepted as a decision. No code or no full code. |
| Implemented | Code exists and builds. It may still fail. |
| Tested | A human ran the documented command and read the real output. |
| Verified on hardware | The result comes from a physical machine, not from QEMU. |

A feature can be implemented and not tested. A feature is never called "works"
because it compiled.

## 2. Current state

| Area | Designed | Implemented | Tested | Hardware |
|---|---|---|---|---|
| Core console system | Yes | Yes | QEMU BIOS + UEFI | No |
| Lite desktop | Yes | Yes | QEMU BIOS | Yes — HP Pavilion 15 Live boot, login, desktop (2026-12-18) |
| Lite login screen (`dino-greeter`) | Yes | Yes | QEMU BIOS: login, wrong password, logout, light theme, Italian | No |
| Lite UI refresh | Yes | Yes | QEMU, screenshots, RAM | No |
| Lite desktop shell (`dino-shell`) | Yes | Yes | QEMU: dock, panel, desktop icons, menu, search, context menu, settings, drag (code), RAM 94 MB | No |
| Lite polish 3F: fluidity, login icons, terminal welcome, `dino` command, full screen QEMU | Yes | Yes | QEMU: idle CPU 0.00%, 1.0 wakeup/s, welcome and `dino`/`sudo` PASS, boot matrix 4/4 | No |
| Dino Browser (Lite, WebKitGTK 4.1 + GTK3) | Yes | Yes | QEMU BIOS x86_64: dock/menu, default browser, homepage, HTTPS, Wikipedia, GitHub, search, copy/paste, zoom, find, bookmarks, history, download, PDF, five tabs; RAM benchmark vs Firefox ESR and Chromium | No |
| Desktop shell stability and fluidity (3F.2) | Yes | Yes | QEMU: terminal/FM/editor open-close, multiple windows, 50 cycles, drag/resize, wallpaper, logout/login; `make test-shell` PASS | No |
| x86 32-bit kernel and Core | Yes | Yes | QEMU BIOS | No |
| x86 32-bit Lite | Yes | No | No | No |
| Desktop profile (Xfce) | Yes | No | No | No |
| `dino-pkg` | Yes | No | No | No |
| Installer | Yes | Yes (engine, TUI, GUI, disk detection, partitioning, extraction, GRUB) | Yes: QEMU BIOS + UEFI install, reboot from disk, safety test, `make test-lite` regression | No — not tested on real hardware |
| Signed repositories | Yes | No | No | No |
| Secure Boot | Yes | No | No | No |

## 3. Test evidence

The build and test scripts write logs to `out/logs/`. That directory is not tracked
in git, because it holds large machine-specific output. The table gives the command,
what it checks and the result of the last run.

| Command | What it checks | Last result |
|---|---|---|
| `make test-bios` | GRUB, kernel, PID 1, login prompt, poweroff | PASS |
| `make test-uefi` | The same boot path with OVMF | PASS |
| `make test-reboot` | Boot, reboot, second boot, poweroff | PASS |
| `make test-net` | DHCP, DNS, ping with virtio-net | PASS |
| `make test-net-e1000` | The same network checks with Intel e1000 | PASS |
| `make test-security` | Users, login, sudo/doas, password rules, permissions | PASS |
| `make test-lite` | Login screen, wrong password, dino-shell dock/panel/desktop, menu and search, context menu, idle CPU and wakeups, terminal welcome, `dino` command, `sudo`, file manager, settings window, light wallpaper, logout, light theme, Italian, network, reboot, poweroff, screenshots | PASS |
| `make test-browser` | Dino Browser integration and functions: files, default browser, dock, homepage, HTTPS example.com, Wikipedia, GitHub, DuckDuckGo search, copy/paste, find/zoom, bookmark, history, real download from GitHub, downloads window, PDF, five tabs, close, poweroff, RAM | PASS |
| `make test-shell` | dino-shell stability: open/close terminal, file manager, editor, multiple windows, 50 open/close cycles, window drag/resize, light/dark wallpaper, logout/login; CPU, wakeups, RSS, zombies | PASS |
| `scripts/qemu-lite-video-test.py` | Boot matrix: BIOS/UEFI × standard VGA/virtio-gpu; X server and `dino-greeter` alive on each video device | PASS (4/4) |
| `scripts/qemu-installer-test.py --mode bios` | Install on a virtual disk (MBR/ext4), boot the disk without the ISO: GRUB, kernel, fstab, users, s6, greeter, X, network, live markers removed | PASS (28 checks) |
| `scripts/qemu-installer-test.py --mode uefi` | The same with OVMF, GPT + ESP; ESP files and `/boot/efi` mounted | PASS (30 checks) |
| `scripts/qemu-installer-safety-test.py` | Refuse installs without `DINO_CONFIRM=INSTALL`, with empty disk, live medium or missing device; existing partition table and data unchanged (SHA-256) | PASS (14 checks) |

The Lite test also checks that a light background is applied. Its first version
reported a false failure because the PPM screen dump was 16-bit; the parser was fixed,
the threshold was not changed.

### RAM measurement

Measured inside the running Lite VM with `free -m` and `ps`. The two runs use the same
ISO size and the same 1 GB of RAM.

| Run | Used RAM | Processes | Xorg RSS | Login RSS | IceWM RSS |
|---|---|---|---|---|---|
| Before the UI refresh | 74 MB | 72 | 100076 kB | 15024 kB | 11624 kB |
| After the UI refresh | 74 MB | 73 | 100628 kB | 15108 kB | 11636 kB |
| Desktop shell 3E (pcmanfm desktop) | 153 MB | not measured | 119012 kB | 39880 kB (dino-greeter) | 11388 kB |
| Desktop shell 3E (`dino-shell` desktop) | 95 MB | not re-measured | 102888 kB | 15052 kB (dino-greeter) | 11556 kB |
| Polish 3F (final) | 94 MB | not re-measured | 103272 kB | 14972 kB (dino-greeter) | 11476 kB |

The 3E runs replace `pcmanfm --desktop` (87 MB of RSS) with `dino-shell` (20 MB).
The greeter now frees its pictures and closes its X connection when the session
starts. The total went from 153 MB to 95 MB, inside the 130 MB budget. The process
count was not re-measured in the 3E or 3F runs; the last number is 73 against a
target of 55.

### Shell stability and fluidity (3F.2)

Root cause: `X_GetProperty` on a client window that had just been destroyed
returned `BadWindow`, and the default Xlib error handler terminated
`dino-shell`. That made the desktop, dock and panel disappear when an
application closed. Phase 3F.2 fixes it with a non-fatal X error handler, an
incremental client cache that queries only new windows, EWMH-only root property
filtering, no root `SubstructureNotifyMask`, child reaping with `SIGCHLD` and
desktop damage-region repainting.

Measured in QEMU, 1280x800, 1024 MB RAM:

| Metric | Before 3F.2 | After 3F.2 |
|---|---|---|
| `dino-shell` idle CPU (5 s) | 0.00% | 0.00% |
| `dino-shell` idle wakeups | 1.7/s | 0.9/s |
| `dino-shell` RSS | 19,012 kB | 18,884 kB |
| CPU during window drag | 0.99% | 0.17% |
| Wakeups during window drag | 9.8/s | 5.2/s |
| 50 open/close cycles | shell died (`BadWindow`) | PASS, 0.19% CPU, 0 zombies |

`make test-shell` PASS, `make test-lite` PASS and `make test-browser` PASS on
the final ISO.

### Browser RAM benchmark (4A)

Same temporary benchmark ISO built from the final Lite rootfs plus Debian
`firefox-esr` and `chromium`. One QEMU VM, KVM, 1536 MB RAM, 1280x800, same
light pages `https://example.com/?tab=N` in one window. `used` is `free -m`
for the whole VM (98 MB with the browser closed). PSS is the sum of
`/proc/<pid>/smaps_rollup` for the browser processes.

| Browser | 1 tab used | 1 tab PSS | 5 tabs used | 5 tabs PSS |
|---|---|---|---|---|
| Dino Browser | 193 MB | 233,196 kB | 281 MB | 343,407 kB |
| Firefox ESR | 528 MB | 551,965 kB | 592 MB | 648,405 kB |
| Chromium | 268 MB | 399,313 kB | 311 MB | 440,186 kB |

Command: `scripts/qemu-browser-benchmark.py --iso <bench.iso> --log ...`.
The benchmark ISO is temporary and is not shipped. The `make test-browser` run
on the final Lite ISO at 1024 MB measured 90 MB closed, 184 MB with 1 tab
(PSS 211,307 kB) and 473 MB with 5 tabs opened one by one (PSS 554,483 kB).

### Fluidity measurement (3F)

Inside the running Lite VM, 5 s window on `dino-shell`:

| Metric | Source | Value |
|---|---|---|
| Idle CPU | `/proc/<pid>/stat` utime+stime | 0.00% |
| Voluntary wakeups | `/proc/<pid>/status` voluntary_ctxt_switches | 1.0/s |
| RSS of `dino-shell` | `ps` | 19,380 kB |

The first 3F build polled the client list every 2 s (4 `XGetWindowProperty` round
trips) and measured 4.6 wakeups/s. The final build follows root `PropertyNotify`
events and paints only the dirty window; it measured 1.0/s.

### Screenshots

Real QEMU screen dumps, stored in `docs/images/`:

| File | Content |
|---|---|
| `login-dark.png` | Login, dark theme: frosted panel, clock, user medallion, amber focus |
| `login-error.png` | Login after a wrong password: red message, field cleared |
| `login-light.png` | Login, light theme, after the sun button |
| `login-it.png` | Login in Italian (`Bentornato`, `Nome utente`, `Accedi`) |
| `login-logout.png` | Login again after a logout from IceWM |
| `lite-desktop.png` | Desktop: wallpaper, Home icon, vertical dock, bottom panel with workspaces, clock and status glyphs |
| `lite-menu.png` | Shell menu: search box, applications, recent files, settings, updates, power |
| `lite-menu-search.png` | Menu search: typing `term` lists UXTerm and XTerm |
| `lite-desktop-menu.png` | Right-click context menu on the desktop (new folder, open home, dark, light) |
| `lite-desktop-light.png` | Light wallpaper applied to the desktop from `dino-wallpaper light` |
| `lite-terminal.png` | Terminal with the Dino colours, the ASCII DinoLinux welcome and the `dino@dinolinux` prompt |
| `lite-dino-command.png` | Terminal after `dino --help` |
| `lite-file-manager.png` | File manager with centred title and amber window buttons |
| `lite-settings.png` | Settings window: version, kernel, shell line, dark/light swatches |
| `lite-network.png` | Terminal with real network output: address, route, DNS, ping |
| `lite-editor.png` | Text editor with the dark GTK theme (earlier UI run) |
| `browser-home.png` | Dino Browser homepage with inline logo, search, docs, GitHub, releases, changelog |
| `browser-https.png` | HTTPS page in Dino Browser (`example.com`) |
| `browser-wikipedia.png` | Wikipedia article in Dino Browser |
| `browser-github.png` | GitHub repository in Dino Browser |
| `browser-search.png` | DuckDuckGo search results from the address bar |
| `browser-find-zoom.png` | Find bar open and page zoom applied |
| `browser-bookmarks.png` | Bookmarks window |
| `browser-history.png` | History window |
| `browser-downloads.png` | Downloads window with the downloaded archive |
| `browser-pdf.png` | PDF opened in the WebKitGTK PDF.js viewer |
| `browser-five-tabs.png` | Five tabs open in Dino Browser |
| `shell-stability-desktop.png` | Desktop before the 3F.2 stress test |
| `shell-stability-after-stress.png` | Desktop after 50 open/close cycles |
| `shell-stability-light.png` | Light wallpaper after the stress test |
| `shell-stability-dark.png` | Dark wallpaper restored after the stress test |
| `shell-stability-relogin.png` | Desktop after logout and login |
| `ram-before.png`, `ram-after.png` | RAM readings of the earlier UI refresh |

### What is not proven

- No installation on real hardware, old or new.
- No suspend, hibernate or Wi-Fi test on real hardware.
- No browser test on x86.
- No browser test on real hardware, and no heavy-site stress test: the RAM benchmark uses light example.com pages.
- No shell stability or fluidity stress test on real hardware: the 3F.2 results are from QEMU.
- No installer run on real hardware: the installer is tested on QEMU BIOS and UEFI only. The TUI/GUI screens were not clicked through in QEMU, and the full desktop application suite was not repeated after login on the installed disk.
- The light band behind windows in one QEMU screenshot is not explained. It is
  probably a redraw artifact of the emulated video card, but nobody has checked it on a
  real screen.

## 4. Rules for status claims

1. A new feature gets "tested" only with a command, a log and a readable result.
2. Screenshots must come from a real boot, not from a mockup.
3. Numbers come from a measurement, with the method written next to them.
4. When a test is skipped, say so, and say why.
5. When a budget is missed, publish the real number. The Lite process budget is one
   example: the target is 55 and the build shows 73.
