# 00 — Project status and evidence

This page is the single place where the project says what is done, what is tested and
what is only planned. If another document disagrees with this one, this page wins.

Last updated: 2026-12-15.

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
| Lite desktop | Yes | Yes | QEMU BIOS | No |
| Lite login screen (`dino-greeter`) | Yes | Yes | QEMU BIOS: login, wrong password, logout, light theme, Italian | No |
| Lite UI refresh | Yes | Yes | QEMU, screenshots, RAM | No |
| Lite desktop shell (`dino-shell`) | Yes | Yes | QEMU: dock, panel, desktop icons, menu, search, context menu, settings, drag (code), RAM 95 MB | No |
| x86 32-bit kernel and Core | Yes | Yes | QEMU BIOS | No |
| x86 32-bit Lite | Yes | No | No | No |
| Desktop profile (Xfce) | Yes | No | No | No |
| `dino-pkg` | Yes | No | No | No |
| Installer | Yes | No | No | No |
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
| `make test-lite` | Login screen, wrong password, dino-shell dock/panel/desktop, menu and search, context menu, terminal, file manager, settings window, light wallpaper, logout, light theme, Italian, network, reboot, poweroff, screenshots | PASS |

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

The 3E runs replace `pcmanfm --desktop` (87 MB of RSS) with `dino-shell` (20 MB).
The greeter now frees its pictures and closes its X connection when the session
starts. The total went from 153 MB to 95 MB, inside the 130 MB budget. The process
count was not re-measured in the 3E runs; the last number is 73 against a target of 55.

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
| `lite-terminal.png` | Terminal with the Dino colours and the `dino@dinolinux` prompt |
| `lite-file-manager.png` | File manager with centred title and amber window buttons |
| `lite-settings.png` | Settings window: version, kernel, shell line, dark/light swatches |
| `lite-network.png` | Terminal with real network output: address, route, DNS, ping |
| `lite-editor.png` | Text editor with the dark GTK theme (earlier UI run) |
| `ram-before.png`, `ram-after.png` | RAM readings of the earlier UI refresh |

### What is not proven

- No installation on real hardware, old or new.
- No suspend, hibernate or Wi-Fi test on real hardware.
- No browser test on x86.
- No test of the installer, because it does not exist yet.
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
