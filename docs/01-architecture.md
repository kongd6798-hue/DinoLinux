# 01 — Architecture

## 1. Component diagram

```
                         +------------------------------------------+
                         |  Firmware: legacy BIOS | UEFI 32/64     |
                         +---------------------+--------------------+
                                               |
                         +---------------------v--------------------+
                         |  GRUB 2                                  |
                         |  - i386-pc (BIOS)                        |
                         |  - x86_64-efi / i386-efi (UEFI)          |
                         |  - hybrid ISO: BIOS + UEFI               |
                         +---------------------+--------------------+
                                               |
                         +---------------------v--------------------+
                         |  Linux kernel LTS                        |
                         |  + modules + firmware + microcode        |
                         |  + minimal initramfs (only when needed)  |
                         +---------------------+--------------------+
                                               |
                         +---------------------v--------------------+
                         |  s6 (PID 1) + s6-rc                      |
                         |  service database compiled at build time |
                         +--+------+------+------+------+-----------+
                            |      |      |      |      |
                    +-------v-+ +--v---+ +v----+ +v----+ +v---------+
                    |  udevd  | | getty| |net  | |nft  | | desktop  |
                    |         | |      | |     | |     | | profile  |
                    +----+----+ +--+---+ +--+--+ +--+--+ +----+-----+
                         |         |        |       |         |
                         v         v        v       v         v
                    /dev nodes  login   dhcpcd  firewall  greetd/startx
                                        wpa_sup            Xorg -> WM
                                        dino-net
                                               |
                         +---------------------v--------------------+
                         |  dino-pkg  <->  HTTP(S) repository       |
                         |  local database /var/lib/dino            |
                         +------------------------------------------+
```

No system daemon is mandatory except `s6-svscan`, `s6-rc` and `udevd`. Everything
else is a profile service that can be started or stopped.

## 2. Boot flow

1. The firmware loads GRUB.
2. GRUB reads `/boot/grub/grub.cfg` and shows the menu (1 s timeout on Core, 3 s on
   Desktop).
3. GRUB loads the kernel and the initramfs.
4. The kernel mounts the rootfs:
   - **Without initramfs** when the required drivers (NVMe, xHCI, ext4, GPT) are built in.
     This is the default. Root on LUKS/LVM/RAID needs an initramfs.
   - **With a busybox initramfs** only in the cases above.
5. `s6-svscan` starts `s6-rc-init` with the database compiled in `/etc/s6-rc/compiled`.
6. `s6-rc start default` mounts local filesystems, starts udevd, loads modules and starts
   the profile services.
7. Console: `agetty` on tty1-3. Desktop: `greetd` on tty1.

Why s6 and not systemd:

| Aspect | s6-rc | systemd |
|---|---|---|
| RAM of PID 1 + manager | ~1-2 MB | ~20-40 MB |
| Parallel start | yes | yes |
| Dependencies | explicit compiled graph | units + transactions |
| Logs | s6-log (rotating files) | journald |
| Ecosystem | small | very large, many packages assume it |
| Service maintenance | manual | declarative |

Real risk: many upstream packages assume systemd (elogind, dbus-broker, polkit).
Mitigation: Lite and Desktop add `elogind` **only if an application requires it**.
D-Bus is a normal service.

## 3. Kernel and initramfs

- Version: latest LTS (6.12 or later). Specific patches live in `packages/linux/`.
- Configuration: `config/kernel/x86.fragment` and `config/kernel/x86_64.fragment`,
  applied on top of the kernel defconfig.
- Goal: **zero initramfs** on the installed system.
  - Built in: `CONFIG_EXT4_FS=y`, `CONFIG_BLK_DEV_NVME=y`, `CONFIG_USB_XHCI_HCD=y`,
    `CONFIG_USB_STORAGE=y`, `CONFIG_ATA=y`, `CONFIG_SATA_AHCI=y`,
    `CONFIG_PARTITION_ADVANCED=y`.
  - Modules: everything not needed at boot (sound, webcams, secondary filesystems,
    optional GPUs).
  - Exception: root on LUKS/LVM/RAID → the installer generates a busybox initramfs with
    `cryptsetup`/`lvm`.
- Firmware: `linux-firmware` filtered at build time. Only files for enabled drivers are
  included. Reduction: from ~600 MB to ~80 MB.
- Microcode: included as a separate cpio, loaded by GRUB.

## 4. Bootloader

Choice: **GRUB 2**.

| Option | Pros | Cons |
|---|---|---|
| GRUB 2 | BIOS+UEFI, hybrid ISOs, scripting, encryption, boot chains | large code base, complex config, slow theme if used |
| syslinux/isolinux | very simple, ideal on old BIOS | UEFI only with another loader, project barely active |
| Limine | modern, simple | less tested, less documentation |
| Custom bootloader | no advantage | huge cost, risk of bricking |

Configuration:
- BIOS: `i386-pc`, 1 MB BIOS Boot partition only with a GPT disk; with MBR no extra
  partition is needed.
- UEFI: 100–300 MB FAT32 ESP partition, `/EFI/DinoLinux/grubx64.efi`.
- 32-bit UEFI (Atom Bay Trail, 2006-2007 Macs): `i386-efi`, `BOOTIA32.EFI`.
- The x86_64 ISO contains both `BOOTX64.EFI` and `BOOTIA32.EFI` (Macs with a 64-bit CPU
  and 32-bit firmware).
- Timeout: 1 s on Core, 3 s on Desktop. `GRUB_TIMEOUT_STYLE=menu`.

## 5. Service management (s6)

Layout:

```
/etc/s6/
├── servicedirs/            # definitions (s6-svscan)
│   ├── udevd/
│   ├── getty-tty1/
│   ├── dhcpcd/
│   └── ...
├── rc/                     # s6-rc sources
│   ├── default/            # bundle
│   ├── core/
│   ├── lite/
│   └── desktop/
└── s6-rc/compiled/         # generated at build time, not at runtime
```

- `/etc/s6/rc` is compiled with `s6-rc-compile` during the build. The first boot
  compiles nothing: faster and deterministic start.
- Each service has `type` (oneshot or longrun), `dependencies` and optional `up`/`down`.
- Logs: `s6-log` into `/var/log/<service>/current`, with a size limit.
- Base services (always): `udevd`, `getty-tty1..3`, `mount-local`, `sysctl`, `nftables`.
- Profile services: `dhcpcd`/`wpa_supplicant` (when the network is configured), `greetd`
  (Desktop), `zram` (when RAM < 2 GB).

Project rule: **max 3 permanent daemons** on Core (s6-svscan, udevd, getty), plus the
network if it is active.

## 6. Device management

Choice: **udev** (systemd source, built standalone as Alpine does), not `mdev`, not
`eudev`.

- `eudev` is barely maintained.
- `mdev` does not handle GPUs, input hotplug, NVMe and complex rules reliably.
- udev costs one process and a few MB, but avoids dozens of problems on the desktop.

Own rules in `/usr/lib/udev/rules.d/`:
- `audio`, `video`, `input` permissions for the matching group;
- `i915`, `amdgpu`, `nouveau` without automatic modprobe on Core;
- I/O scheduler `mq-deadline` on HDDs, `none` on NVMe/SSD (udev rule).

## 7. Standard filesystem

FHS 3.0 with **usrmerge**: `/bin`, `/sbin` and `/lib` are symlinks to `/usr/...`.

```
/
├── boot/            kernel, grub, microcode
├── dev/             devtmpfs
├── etc/
│   ├── dino/
│   │   ├── repos.d/         core.conf, extra.conf
│   │   ├── keys/            public keys
│   │   ├── profile            "core" | "lite" | "desktop"
│   │   └── dino-pkg.conf
│   ├── s6/
│   ├── network/interfaces
│   ├── doas.conf
│   └── ...
├── home/
├── mnt/  media/  opt/  srv/
├── proc/  sys/  run/
├── usr/
│   ├── bin/  sbin/  lib/  share/  include/  src/
├── var/
│   ├── cache/dino/pkg/
│   ├── lib/dino/db/
│   ├── log/
│   └── tmp/
└── tmp/
```

Decisions:
- `/usr/lib/dino/` for internal helpers (triggers, hooks, network scripts).
- `/etc/dino/` for distribution configuration, separate from package `/etc` files.
- No populated `/usr/local`: it stays empty for the administrator.
- `/var/lib/dino/db` is the `dino-pkg` database (details in `03-dino-pkg.md`).

Recommended mounts (`/etc/fstab` generated by the installer):
- `/` ext4 `noatime`
- `/tmp` tmpfs `nosuid,nodev,noexec` (max 25% of RAM, but ≥ 64 MB)
- `/home` ext4 `nosuid,nodev` (no `noexec`: some programs need it)
- swap: no partition by default; `zram` at 40% of RAM (max 1 GB).
  A swap partition only for hibernation or RAM < 512 MB.

## 8. Users and permissions

- `root` with a password set by the installer.
- One primary user, with a group of the same name, member of `wheel`.
- Groups: `wheel`, `audio`, `video`, `input`, `plugdev` (only when needed), `network`.
- `doas` instead of `sudo`: a ~10 KB binary, config `/etc/doas.conf` with
  `permit persist :wheel`.
- No PAM: `login` from shadow built `--without-pam`, `sshd` without PAM.
  This reduces dependencies and attack surface, as on Alpine.
- Passwords: SHA-512 in `/etc/shadow`. No account with an empty password.
- `umask 022`. Minimal `/etc/skel`.

## 9. Network

Choice: **ifupdown-ng + dhcpcd + wpa_supplicant**, no NetworkManager.

| Function | Tool |
|---|---|
| Interface configuration | `/etc/network/interfaces` (ifupdown-ng) |
| DHCP | `dhcpcd` (started by the interface, stops when not needed) |
| Wi-Fi | `wpa_supplicant` + `wpa_cli` |
| DNS | `/etc/resolv.conf` written by dhcpcd, or optional `unbound` |
| Wi-Fi TUI | `dino-net` (dialog, 150 lines of shell) |
| Wi-Fi GUI | none by default; NetworkManager is an option on Desktop |

Why not NetworkManager: ~30 MB of RAM, 4 daemons, D-Bus/polkit dependencies.
Cost: no graphical network applet; the user runs `dino-net` or `wpa_cli`.

Example configuration:

```
# /etc/network/interfaces
auto lo
iface lo inet loopback

auto eth0
iface eth0 inet dhcp
```

For Wi-Fi, `dino-net` writes `/etc/wpa_supplicant/wpa_supplicant.conf` and starts the
s6 service. The Desktop profile can install `network-manager` as an optional package,
with `nm-applet`.

## 10. Shell

- `/bin/sh` → `dash`: small, fast, POSIX. All system scripts use it.
- Login and interactive shell: `bash` 5.x with a minimal `/etc/bash.bashrc`.
  Reason: completion, history, compatibility with user scripts.
- `Core` includes: `bash`, `dash`, `coreutils`, `util-linux`, `findutils`, `grep`,
  `sed`, `gawk`, `tar`, `gzip`, `xz`, `zstd`, `less`, `nano`, `vi` (busybox), `htop`,
  `tmux`, `links`, `git`, `ca-certificates`.
- No `busybox` on the installed system: only in the initramfs and the live image.
  Reason: applets that behave differently from coreutils confuse users and break
  scripts.

## 11. Repository layout

```
DinoLinux/
├── Makefile                 # orchestration: make x86-core, make x86_64-desktop...
├── config/
│   ├── arch/
│   │   ├── x86.conf         # i686-linux-musl target, kernel config, compression
│   │   └── x86_64.conf
│   ├── profile/
│   │   ├── core.conf        # package list + overlay
│   │   ├── lite.conf
│   │   └── desktop.conf
│   └── kernel/
├── build/
│   ├── lib/common.sh        # log, die, fetch, sha256 check, chroot helper
│   ├── fetch.sh
│   ├── toolchain.sh
│   ├── kernel.sh
│   ├── packages.sh
│   ├── rootfs.sh
│   ├── iso.sh
│   └── release.sh
├── packages/
│   └── <name>/
│       ├── recipe.sh        # fetch, build, install, files
│       ├── patches/
│       └── files/           # package configuration files
├── overlay/
│   ├── base/etc/...         # shared by all profiles
│   ├── core/
│   ├── lite/
│   └── desktop/
├── pkg/
│   └── dino-pkg/
├── installer/
│   ├── engine/
│   ├── tui/
│   └── gui/
├── keys/
├── docs/
├── sources/                 # cache, gitignored
└── out/
    ├── x86/{core,lite,desktop}/
    └── x86_64/{core,lite,desktop}/
```

Rule: **no architecture-specific file outside `config/arch` and
`packages/*/patches`**. If an `#ifdef` is needed, the difference is not architectural.

## 12. 32-bit / 64-bit compatibility

| Element | x86 | x86_64 |
|---|---|---|
| Userland target | `i686-linux-musl` | `x86_64-linux-musl` |
| Minimum CPU | Pentium Pro / Pentium 4 | Core 2 Duo / K8 |
| Kernel | 32-bit, PAE, `CONFIG_M686` | 64-bit, `CONFIG_GENERIC_CPU` |
| UEFI | 32-bit (`i386-efi`) + 32-bit kernel | 64-bit + 32-bit EFI for Macs |
| Squashfs | gzip (faster decompression on P4) | zstd |
| Packages | `.dpk` arch `x86` | `.dpk` arch `x86_64` |

Shared code is 100% of the sources and recipes. The x86 build uses an i686 chroot on
the same x86_64 host (the Linux kernel emulates IA32 natively), so no emulation is
needed.
