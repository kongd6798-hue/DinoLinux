# DinoLinux

A light Linux distribution built from source, for x86 (32-bit) and x86_64 (64-bit).

This repository holds the **technical project** and the architecture documentation.
Code is added phase by phase, following `docs/09-roadmap.md`.

> **Project status: early development. Not ready for production.**
> The Core console system and the Lite desktop are built and tested in QEMU, and
> the Lite Live USB has now booted on real hardware (HP Pavilion 15: boot, login,
> desktop). Installation on physical hardware is still not tested. Read
> [Project status and proof](#8-project-status-and-proof) before you download anything.

---

## 1. How the project is made

DinoLinux is a **human-led project**. A person sets the goals, reviews each change,
runs the tests and decides what ships. AI is used as a development tool: it helps
write code, draft the design and edit the documentation. AI output is never
published without a human review and a real test.

We do not call DinoLinux "AI generated" or "an AI made operating system". That would
be wrong on two counts: it understates the human work and it overstates what the
tooling can do on its own.

| What | Who or what does it | Check before it lands |
|---|---|---|
| Goals, scope, priorities | Human maintainer | Roadmap review |
| Code and documentation drafts | Human, with AI assistance | Human review of the diff |
| Build and test | Automated scripts, run by a human | Logs stored in `out/logs/` |
| Bug fixing | Human, with AI assistance | Reproduce, fix, test again |
| Release decision | Human maintainer | Checklist in `docs/08-security.md` §10 |

## 2. Principles

1. **One codebase.** Both architectures share recipes, configuration and services.
   Only the toolchain, kernel configuration, build profile and artifact names differ.
2. **Nothing superfluous.** Every background process needs a written justification.
3. **Measurable boot.** Targets: 8 s on a modern SSD, 25 s on a 2006 mechanical disk.
4. **Low RAM.** Core: 40 MB. Lite: 120 MB. Desktop: 450 MB with no browser.
5. **Safe updates.** Signed repositories, transactions with rollback.
6. **Simple maintenance.** Few exceptions, no undocumented patches.

## 3. Main decisions

| Area | Choice | Why |
|---|---|---|
| Bootloader | GRUB 2 | BIOS, UEFI 64, UEFI 32 and hybrid ISOs with one tool. |
| Kernel | Linux LTS, upstream source | Writing a kernel is out of scope. See §5. |
| Init | s6 + s6-rc | Small PID 1, real supervision, service dependencies, minimum RAM. |
| Device manager | udev (standalone build) | NVMe, USB 3, GPU and hotplug work. `mdev` is not enough on a desktop. |
| Libc | musl | 600 KB, MIT licence, fast start, easy static binaries. |
| Compiler | GCC | Best cross support for i686, the kernel and C++ packages. |
| Shell | bash (login) + dash (`/bin/sh`) | Interactive compatibility and fast scripts. |
| Package manager | `dino-pkg`, written in C11 | One static binary, no runtime to install. |
| Package format | `.dpk` = tar + zstd + `INFO` | Simple, inspectable, signable. |
| Filesystem | ext4 (installed), squashfs (live) | Reliable on old hardware, low RAM when live. |
| Network | ifupdown-ng + dhcpcd + wpa_supplicant | No permanent network daemon. |
| Desktop | IceWM (Lite), Xfce (Desktop) | 80 MB and 400 MB of RAM, with stable X11 on old GPUs. |
| Browser (Lite) | Dino Browser on WebKitGTK 4.1 + GTK3 | Official browser; WebKit does rendering, JavaScript and network. Measured 193 MB with 1 tab and 281 MB with 5 light tabs in QEMU. |
| Installer | Shell engine + TUI (dialog) and GUI (yad/GTK3) front ends | Little code, one logic. |
| Signing | Ed25519, offline master key | Fast, small, verifiable in C. |

## 4. What NOT to build from scratch

This is the most important correction to the project.

| Component | Verdict | Reason |
|---|---|---|
| Kernel | **Do not write it.** Use upstream Linux with your own configuration. | A custom kernel needs years, drivers for every GPU, network and filesystem. No gain for the goals. |
| Libc | **Do not write it.** Use musl. | musl is already "from scratch" compared with glibc: small, clean, MIT. |
| Compiler | **Do not write it.** GCC + binutils. | A custom C/C++ compiler is a decade-long project. |
| Bootloader | **Do not write it.** GRUB 2. | Firmware, UEFI, partitioning and boot chains are a minefield. |
| Init | Write **only the services**; use s6. | s6 gives correct supervision and dependencies in 1 MB. |
| Package manager | **Write it.** `dino-pkg` is the original part of the system. | It is where a distribution really differs. |
| Installer | **Write it.** | It is small and very visible to the user. |
| Desktop environment | **Do not write it.** Configure IceWM and Xfce. | A custom DE is 5-10 person-years. |
| Shell | **Do not write it.** bash + dash. | No added value. |

"From scratch" here means: **your own toolchain and rootfs build, your own package
format and system tools**. It does not mean rewriting what already works better.

## 5. Limits accepted up front

1. **musl and the proprietary NVIDIA driver do not work together.**
   NVIDIA drivers are built against glibc. With musl you need Nouveau (slow on new GPUs)
   or Mesa/AMD/Intel. If the proprietary NVIDIA driver is a hard requirement, the Desktop
   profile must be **glibc**: two builds, double testing.
   Recommendation: musl everywhere, NVIDIA not officially supported in phases 1-6.
   See `docs/04-desktop.md`.
2. **32-bit and modern browsers.** The x86_64 Lite image ships Dino Browser on
   WebKitGTK 4.1; it has not been built for x86. Mozilla has reduced and is closing
   i686 builds; Chromium on 32-bit Linux is not supported. On x86 the reference browser
   is NetSurf until WebKitGTK is tested there. This limits the Desktop profile on 32-bit.
3. **1 GB of RAM and the modern web do not agree.** With 1 GB: Core and Lite.
   Desktop: 2 GB minimum.
4. **Without systemd, logind, timers and cgroup delegation are missing.**
   Consequences: suspend and seat management need workarounds; no systemd timers (use s6 or
   cron); user-space containers need manual configuration.
5. **Secure Boot** needs a Microsoft-signed key (shim) or manual key enrollment.
   In phases 1-5: Secure Boot off. Shim only in phase 6, if there is budget.

## 6. Documentation

| File | Content |
|---|---|
| `docs/01-architecture.md` | Component diagram, boot flow, init, network, shell, FHS, repo layout |
| `docs/02-toolchain.md` | GCC/Clang, musl/glibc, binutils, kernel config, flags, cross builds |
| `docs/03-dino-pkg.md` | `.dpk` format, database, resolver, transactions, signatures, C code |
| `docs/04-desktop.md` | Core, Lite, Desktop profiles: components and RAM budgets |
| `docs/05-build-system.md` | Pipeline, scripts, recipes, ISOs, releases, reproducibility |
| `docs/06-hardware.md` | Pentium 4 → Core 2 → Atom, UEFI, NVMe, USB 3, Wi-Fi, GPU |
| `docs/07-installer.md` | Install engine, partitioning, bootloader, users |
| `docs/08-security.md` | Signing, updates, permissions, sandboxing, firewall, hardening |
| `docs/09-roadmap.md` | Phases 1-6: goals, files, order, difficulty, dependencies |
| `docs/10-risks.md` | Known problems and solutions |
| `docs/11-branding.md` | Visual identity: logo, colours, themes, integration |
| `docs/12-i18n.md` | Translations, 19 languages, IANA timezones, QA, installer |

Project status and test evidence: `docs/00-project-status.md`.
Release notes: `docs/releases/`.

## 7. Repository tree (target)

```
DinoLinux/
├── README.md
├── Makefile
├── config/
│   ├── arch/x86.conf
│   ├── arch/x86_64.conf
│   ├── profile/core.conf
│   ├── profile/lite.conf
│   ├── profile/desktop.conf
│   ├── kernel/x86.fragment
│   └── kernel/x86_64.fragment
├── build/
│   ├── fetch.sh
│   ├── toolchain.sh
│   ├── kernel.sh
│   ├── packages.sh
│   ├── rootfs.sh
│   ├── iso.sh
│   ├── release.sh
│   └── lib/common.sh
├── packages/            # one recipe per package
│   ├── musl/recipe.sh
│   ├── busybox/recipe.sh
│   └── ...
├── overlay/             # files copied into the rootfs
│   ├── base/
│   ├── core/
│   ├── lite/
│   └── desktop/
├── pkg/dino-pkg/        # package manager source
├── installer/           # engine and front ends (language and region: lib/region.sh)
├── i18n/                # 19-language catalogue, IANA timezones, QA
├── branding/            # logo, colours, wallpapers, themes, mockups
├── scripts/brand/       # branding SVG and PNG generation
├── keys/                # public keys
├── docs/
├── sources/             # tarball cache (gitignored)
└── out/                 # artifacts (gitignored)
```

## 8. Project status and proof

Nothing below is a promise. Each line says what was built, what was tested and how.

| Area | Designed | Implemented | Really tested |
|---|---|---|---|
| Core console system (musl, s6, udev, network) | Yes | Yes | QEMU BIOS boot, login, DHCP, ping, reboot, poweroff |
| Lite desktop (X11, IceWM, dino-greeter) | Yes | Yes | QEMU boot, graphical login, desktop, file manager, editor, logout |
| Lite UI refresh (themes, menu, GTK) | Yes | Yes | Screenshots, RAM measurement, `make test-lite` PASS |
| Lite desktop shell (`dino-shell`: wallpaper, icons, dock, panel, menu, context menu, settings) | Yes | Yes | QEMU: screenshots of every part, light wallpaper, network terminal, RAM 94 MB, `make test-lite` PASS |
| Lite polish 3F (fluidity, login icons, terminal welcome, `dino` command, full screen QEMU) | Yes | Yes | QEMU: `make test-lite` PASS, idle CPU 0.00%, 1.0 wakeup/s, boot matrix 4/4 |
| Dino Browser (Lite, WebKitGTK 4.1 + GTK3) | Yes | Yes | QEMU: `make test-browser` PASS; dock/menu, HTTPS, Wikipedia, GitHub, search, copy/paste, find/zoom, bookmarks, history, download, PDF, five tabs; RAM benchmark vs Firefox ESR and Chromium |
| Desktop shell stability and fluidity (3F.2) | Yes | Yes | QEMU: `make test-shell` PASS; terminal/FM/editor open-close, multiple windows, 50 cycles, drag/resize, wallpaper, logout/login |
| Package manager `dino-pkg` | Yes | No | Not tested: no code yet |
| Installer | Yes | No | Not tested: no code yet |
| Desktop profile (Xfce) | Yes | No | Not tested |
| x86 (32-bit) build | Yes | Partly | Kernel and Core boot tested; Lite not built |
| UEFI boot | Yes | Yes | QEMU OVMF, log `out/logs/test-uefi.log` |
| Real hardware | Yes | Partly | Live boot verified on HP Pavilion 15 (Lite, 2026-12-18); installation not tested |
| Secure Boot, signing, repositories | Yes | No | Not tested |

### Evidence

All logs come from real QEMU runs on the development machine. They are build outputs and
are not tracked in git; the release notes quote the measured values.

| Check | Command | Result |
|---|---|---|
| BIOS boot, login, poweroff | `make test-bios` | PASS |
| UEFI boot | `make test-uefi` | PASS |
| Reboot cycle | `make test-reboot` | PASS |
| Network (virtio and e1000) | `make test-net`, `make test-net-e1000` | PASS |
| Users, login, sudo, permissions | `make test-security` | PASS |
| Lite: login screen, wrong password, logout, light theme, Italian, desktop shell, menu, search, context menu, terminal, file manager, settings, network, reboot, poweroff | `make test-lite` | PASS |
| Lite RAM before/after the UI work | `out/measure-ram.py` | 74 MB used, 72 → 73 processes |
| Lite desktop shell 3E: RAM in use | `make test-lite` (`free -m`) | 153 MB with `pcmanfm --desktop` → **95 MB** with `dino-shell` |
| Lite polish 3F: RAM, idle CPU, wakeups | `make test-lite` | **94 MB** RAM, 0.00% idle CPU over 5 s, 1.0 wakeup/s (`dino-shell`) |
| Lite 3F: `dino` command, `sudo`, terminal welcome | `make test-lite` | PASS |
| Lite 3F: BIOS/UEFI × standard VGA/virtio-gpu | `scripts/qemu-lite-video-test.py` | PASS (4 configurations) |
| Dino Browser: integration, HTTPS, Wikipedia, GitHub, search, copy/paste, find/zoom, bookmarks, history, download, PDF, five tabs, RAM | `make test-browser` | PASS |
| Browser RAM on one benchmark ISO: Dino Browser, Firefox ESR, Chromium (1 and 5 light tabs) | `scripts/qemu-browser-benchmark.py` | Dino 193/281 MB, Firefox 528/592 MB, Chromium 268/311 MB (`free -m`) |
| Shell stability: open/close terminal, file manager, editor, multiple windows, 50 cycles, drag/resize, wallpaper, logout/login | `make test-shell` | PASS; window drag CPU 0.17% (was 0.99%), no zombies |

Screenshots of the login screen (dark, error, light, Italian, after a logout), the
Lite desktop, menu, menu search, desktop context menu, light wallpaper, terminal
with the DinoLinux ASCII welcome, `dino --help`, file manager, settings window,
network terminal and editor are in `docs/images/`. Dino Browser screenshots
(homepage, HTTPS, Wikipedia, GitHub, search, find/zoom, bookmarks, history,
downloads, PDF, five tabs) are in the same folder as `browser-*.png`. They are
real QEMU screen dumps, not mockups.

Known unverified item: a light band behind windows in one QEMU screenshot. It is
probably a QEMU redraw artifact, but it has **not** been confirmed on real hardware.

## 9. Quantitative targets

| Metric | Core | Lite | Desktop |
|---|---|---|---|
| Idle RAM | ≤ 45 MB | ≤ 130 MB | ≤ 500 MB |
| Idle processes | ≤ 25 | ≤ 55 | ≤ 110 |
| ISO size | ~180 MB | ~450 MB | ~1.4 GB |
| Boot on SATA SSD | ≤ 8 s | ≤ 10 s | ≤ 15 s |
| Boot on 2006 HDD | ≤ 30 s | ≤ 35 s | ≤ 50 s |
| Architectures | x86, x86_64 | x86, x86_64 | x86, x86_64 (x86: Firefox ESR only) |

Measured on the current Lite build: **94 MB of RAM** inside QEMU with 1 GB of RAM
(`free -m`), after the desktop shell replaced `pcmanfm --desktop` (153 MB before).
RAM is inside the 130 MB budget. In the 3F run `dino-shell` used 0.00% idle CPU
over 5 s and 1.0 voluntary wakeup per second. The process count was last measured
at 73 before the desktop shell; it was not re-measured in the last run. The budget
is 55 processes, so that gap remains open. The budget is a target, not a result.

Dino Browser RAM benchmark (same temporary ISO with Firefox ESR and Chromium,
1536 MB VM, light pages): closed 98 MB; Dino Browser 193 MB with 1 tab and
281 MB with 5 tabs; Firefox ESR 528/592 MB; Chromium 268/311 MB.

Desktop shell 3F.2 benchmark (QEMU, 1024 MB, 1280x800): idle CPU 0.00% and
0.9-1.6 wakeups/s; window drag CPU 0.99% -> 0.17% and wakeups 9.8/s -> 5.2/s;
50 open/close cycles pass with 0.19% CPU and no zombie children. The old shell
died with `BadWindow` when application windows closed.

## 10. Build and run

Builds run on a Linux host (Debian or WSL Debian). Windows alone cannot build the ISOs.

```sh
make rootfs-lite            # Debian + X11 + IceWM rootfs (needs root: debootstrap)
make iso-lite               # squashfs + initramfs + hybrid ISO
make test-lite              # QEMU boot, graphical login, screenshots
make test-browser           # Dino Browser: pages, PDF, downloads, tabs, RAM
make test-shell             # Dino shell: stability, 50 cycles, drag, logout
make check                  # script syntax and i18n validation
```

The ISO lands in `out/iso/x86_64/lite/`. Run it in QEMU (full screen by default):

```sh
scripts/run-lite-qemu.sh                 # full screen, GTK, virtio-gpu, BIOS
scripts/run-lite-qemu.sh --window        # in a window
scripts/run-lite-qemu.sh --uefi          # UEFI (OVMF)
scripts/run-lite-qemu.sh --vga std       # standard VGA
scripts/run-lite-qemu.sh --display sdl   # SDL backend
```

In the QEMU window, `Ctrl+Alt+F` toggles full screen and `Ctrl+Alt+G` releases the
mouse. The equivalent manual option is `-display gtk,full-screen=on` (or
`sdl,full-screen=on`). The boot matrix (BIOS/UEFI with standard VGA and virtio-gpu)
is checked by `scripts/qemu-lite-video-test.py`.

Default live credentials: user `dino`, password `Dinol1nux2026`. Change the password
after the first login. In a terminal, `dino <command>` runs a command as
administrator like `sudo` (`dino poweroff`, `dino bash`); `sudo` remains available.

## 11. Contributing

Read `CONTRIBUTING.md`. In short: open an issue first, keep changes small, test the
change, and write in English. All documentation and code comments in this repository
are in English (`en_US`).

## 12. Licence

## 12. Licence

DinoLinux's original code, build scripts, configuration files, and documentation in this repository are released under the **MIT Licence** (see `LICENSE`).

Upstream software fetched and built by the pipeline (such as the Linux kernel under GPLv2, musl under MIT, and s6 under ISC) remains under its respective original licence.

