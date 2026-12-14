# 09 — Roadmap

Estimates for **one expert working full time**. With a team of 3-4 people the work splits
by line (kernel/build, packages, desktop, installer), but the dependencies stay.

| Phase | Duration | Difficulty | Depends on |
|---|---|---|---|
| 1. Minimal system | 4-6 weeks | 4/5 | — |
| 2. Toolchain | 5-8 weeks | 5/5 | 1 |
| 3. Package manager | 8-10 weeks | 4/5 | 2 |
| 4. Desktop | 8-12 weeks | 4/5 | 2, 3 |
| 5. Installer | 5-8 weeks | 3/5 | 1, 3 |
| 6. Public release | 8-12 weeks + ongoing | 4/5 | all |

Realistic total: **10-14 months** for a public 1.0. Phases 3 and 4 can partly run in
parallel; 5 can start as soon as 1 is stable.

---

## Phase 1 — Minimal system

**Goal:** a system that boots in QEMU (BIOS and UEFI), has a console, network and a
kernel you built. No packages, no installer, no desktop.

### Development order

1. Repository and skeleton Makefile.
2. `build/lib/common.sh` + `sources.lock` + `fetch.sh`.
3. x86_64 kernel with a minimal config, busybox initramfs, boot with `rdinit=/bin/sh`.
4. Minimal rootfs by hand: static busybox + temporary `/etc/inittab` (busybox init).
5. s6 + s6-rc: replaces busybox init; `mount-local`, `getty` and `udevd` services.
6. Network: dhcpcd + ifupdown-ng, `ping` and `curl` tests.
7. Base overlay and `os-release`.
8. The same for x86 (32-bit kernel, i686 chroot).
9. Hybrid ISO with GRUB (BIOS + UEFI), boot test in QEMU.

### Files to create

```
Makefile
config/version
config/arch/x86.conf
config/arch/x86_64.conf
config/kernel/x86.fragment
config/kernel/x86_64.fragment
sources.lock
build/lib/common.sh
build/fetch.sh
build/kernel.sh
build/rootfs.sh
build/iso.sh
packages/busybox/recipe.sh
packages/linux/recipe.sh
packages/s6/recipe.sh
packages/base-files/recipe.sh
packages/dhcpcd/recipe.sh
overlay/base/etc/os-release
overlay/base/etc/s6/rc/default/contents.d/*
overlay/base/etc/sysctl.d/10-dino.conf
```

### Directories

`config/{arch,kernel,profile}`, `build/lib`, `packages/*`, `overlay/base/etc`, `out/`.

### Difficulty

**4/5.** The kernel and GRUB break most often. The static musl initramfs needs care with
paths. UEFI boot in QEMU (OVMF) has to be learned.

### Exit criteria

- Boot in QEMU i386 and x86_64, BIOS and UEFI.
- Login prompt, `dino` user created by hand.
- Working network with DHCP in QEMU.
- ISO < 250 MB.
- Boot ≤ 15 s in QEMU with a virtual SSD.

---

## Phase 2 — Toolchain

**Goal:** GCC + binutils + musl built by you, reproducible, for both architectures.
From here on, every package is built with your toolchain, not the host one.

### Development order

1. `musl-cross-make` as a reference, with our own script that calls it.
2. binutils → linux-headers → GCC stage 1 → musl → GCC stage 2 + libstdc++.
3. C and C++ "hello world" tests, static and dynamic, inside the chroot.
4. x86 (i686) toolchain on the x86_64 host.
5. `build/packages.sh` with recipes for: coreutils, bash, dash, util-linux, shadow, doas,
   udev, zlib, openssl, curl, tar, zstd.
6. Build root per architecture, with dependencies resolved by hand (before `dino-pkg`).
7. Complete Core rootfs for both architectures.
8. Test: the system builds itself (self-hosting) inside the chroot.

### Files to create

```
build/toolchain.sh
packages/{binutils,gcc,musl,linux-headers,libstdc++}/recipe.sh
packages/{coreutils,bash,dash,util-linux,shadow,doas}/recipe.sh
packages/{zlib,openssl,curl,tar,zstd,xz}/recipe.sh
packages/{e2fsprogs,dosfstools,iproute2,dhcpcd,wpa_supplicant,ca-certificates}/recipe.sh
packages/{s6,s6-rc,execline,skalibs,udev}/recipe.sh
```

### Directories

`out/toolchain/{x86,x86_64}/`, `out/repo/{x86,x86_64}/`, `out/buildroots/`.

### Difficulty

**5/5.** This is the most technical phase. Typical errors: wrong sysroot, missing
`crt1.o`, libstdc++ built against the host libc, kernel headers not installed,
`--disable-multilib`.

### Exit criteria

- GCC 14/15 and musl 1.2.x rebuilt from the host, not taken from the system.
- Working Core rootfs on both architectures.
- `gcc --version` on the installed system shows the DinoLinux toolchain.
- Full rebuild within 24 h on 8 cores.

---

## Phase 3 — Package manager

**Goal:** `dino-pkg` manages all software. The rootfs is built only with `dino-pkg --root`.

### Development order

1. `.dpk` format + `INFO` + `FILES` + generator in the build system.
2. Parser/config/repo: index reading, download, cache.
3. Local database and `owners.idx`.
4. `install`/`remove`/`upgrade` without dependencies (version 0.1).
5. Dependency resolver + `provides`/`conflicts`.
6. Transaction with staging and rollback.
7. Ed25519 signing, `index.sig`, `trust`.
8. Triggers (`ldconfig`, `desktop-database`, `icon-cache`).
9. `search`, `info`, `files`, `owns`, `verify`, `clean`, `history`.
10. Migrate the build system from tar to `dino-pkg`; local repository generated in
    `out/repo`.
11. Corruption tests: tampered index, wrong hash, full disk, interrupted transaction.

### Files to create

```
pkg/dino-pkg/Makefile
pkg/dino-pkg/src/{main,cli,config,repo,index,db,resolve,transaction,archive,verify,http,util}.c
pkg/dino-pkg/tests/{version_test.c,resolve_test.sh,fixtures/*}
build/packages.sh                # rewritten on dino-pkg
build/dino-build                  # wrapper to create .dpk from recipes
keys/repo.pub
```

### Directories

`pkg/dino-pkg/{src,tests}`, `keys/`, `out/repo/<arch>/`.

### Difficulty

**4/5.** The resolver is simple; the hard part is the atomic transaction and edge cases
(file conflicts, partial upgrade, permissions, symlinks).

### Exit criteria

- A complete Core system installed only with `dino-pkg`.
- Upgrade of 50 packages with verified rollback.
- Tampered index refused.
- `dino-pkg` < 1.5 MB static, no runtime dependency beyond musl.
- `dino-pkg update` time: < 2 s for 3000 packages.

---

## Phase 4 — Desktop

**Goal:** Lite and Desktop bootable and usable, with RAM inside the budgets.

### Development order

1. Xorg: `xorg-server`, `libinput`, video drivers (`modesetting`, `intel`, `amdgpu`,
   `nouveau`), Mesa.
2. Core: add console packages, final Core ISO.
3. IceWM + xterm + pcmanfm + feh + zathura + NetSurf → Lite ISO.
4. ALSA audio + mpv.
5. `dino-net` TUI + wpa_supplicant.
6. GTK3 + Xfce: session, panel, thunar, terminal, settings → Desktop ISO (no browser).
7. Firefox ESR with musl: long build, patches, tests.
8. greetd + tuigreet, Xfce session.
9. Themes, fonts, icons (subset), localisation (English base, 19 languages).
10. Measure RAM, processes and boot; optimise.

### Files to create

```
config/profile/core.conf
config/profile/lite.conf
config/profile/desktop.conf
overlay/lite/etc/X11/xorg.conf.d/10-dino.conf
overlay/lite/etc/skel/.icewm/{preferences,menu,startup}
overlay/desktop/etc/xdg/xfce4/...
overlay/desktop/etc/greetd/config.toml
packages/xorg-server/recipe.sh
packages/mesa/recipe.sh
packages/icewm/recipe.sh
packages/xfce4-*/recipe.sh
packages/firefox/recipe.sh
packages/{xterm,pcmanfm,feh,zathura,mpv,netsurf}/recipe.sh
packages/dino-net/recipe.sh        # script + dialog
```

### Directories

`overlay/{core,lite,desktop}/`, `packages/xfce4-*`, `packages/firefox/patches/`.

### Difficulty

**4/5.** Xorg and old GPUs need real tests. Firefox on musl is a project inside the
project. Mesa with LLVM is a 1-2 hour build and many GB.

### Exit criteria

- Lite: ≤ 130 MB idle RAM, Wi-Fi from the TUI, working NetSurf browser.
- Desktop: ≤ 500 MB RAM, usable Xfce, Firefox opens 10 common sites.
- Lite boot ≤ 12 s on SSD, ≤ 35 s on a 2006 HDD.
- No black screen on Intel GMA 950, Radeon HD 4000 or nouveau.

---

## Phase 5 — Installer

**Goal:** full installation from ISO to disk, BIOS and UEFI, with GUI and with TUI.

### Development order

1. Engine with a config file: automatic partitioning, extraction, fstab, user.
2. BIOS + UEFI bootloader, including dual boot with Windows.
3. TUI with dialog, QEMU tests on 6 scenarios.
4. yad GUI, same screens.
5. Advanced cases: LUKS, LVM, swap file, installation alongside another system.
6. Logs, error handling, `INSTALL` confirmation.
7. Real hardware tests (NVMe disk, SATA SSD, IDE HDD).
8. ISO integration: menu entry "Install DinoLinux".

### Files to create

```
installer/engine/dino-install
installer/engine/lib/{detect,partition,extract,bootloader,user,log}.sh
installer/tui/dino-install-tui
installer/gui/dino-install-gui
installer/tests/qemu-test.sh
overlay/base/usr/share/applications/dino-install.desktop
```

### Difficulty

**3/5.** Conceptually simple, but disk writes are irreversible: the checks need
discipline. Manual partitioning and dual boot are the delicate parts.

### Exit criteria

- 6 automatic installations in QEMU (BIOS/UEFI × Core/Lite/Desktop) without errors.
- Dual boot with Windows 10 on UEFI: Windows still boots.
- Installer on a real IDE HDD.
- Full log and no data deleted outside the chosen disk.

---

## Phase 6 — Public release

**Goal:** a 1.0 that can be downloaded, signed, documented and updated.

### Development order

1. Public repository (server or object storage) with signed indexes.
2. Keys: offline master, repository key, rotation procedure.
3. CI with the 6 artifacts, QEMU boot tests, publish on tag.
4. Website: download, checksums, instructions, hardware notes.
5. User documentation: installation, network, packages, troubleshooting.
6. Support policy: kernel LTS, 12 months per release, monthly security updates.
7. Secure Boot: shim or key enrollment (optional, decide by available time).
8. Channels: `stable` and `testing`.
9. Bug tracker and security reporting process.
10. First 1.0 release, then a twice-yearly cadence.

### Files to create

```
docs/user/install.md
docs/user/network.md
docs/user/packages.md
docs/user/troubleshooting.md
SECURITY.md
CONTRIBUTING.md
build/release.sh
build/ci/{build.yml,qemu-test.sh}
keys/README.md
```

### Difficulty

**4/5.** This is not code: it is process, signing, hosting, support and communication.
The riskiest technical part is Secure Boot.

### Exit criteria

- 6 ISOs published, signed, with checksums.
- Installation from scratch on real hardware and in a VM.
- `dino-pkg update && dino-pkg upgrade` working from a previous release.
- At least 20 external testers on different hardware.
- No private key outside the offline medium.

---

## Suggested work plan (first month)

| Week | Activity |
|---|---|
| 1 | Repository, Makefile, fetch, x86_64 kernel with initramfs, QEMU boot |
| 2 | s6, udev, network, base overlay, rootfs by hand |
| 3 | GRUB BIOS+UEFI, hybrid ISO, x86 kernel, i686 chroot |
| 4 | Consolidation: scripts, logs, automated boot tests, documentation |

At the end of the month it must be true that "I boot an ISO in QEMU and I have a system
with network". If that is not true, do not move to phase 2.
