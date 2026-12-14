# 07 — Installer

## 1. Architecture

One engine, two interfaces. The engine does not talk to the user: it reads an answer
file.

```
dino-install-gui (yad/GTK3) ─┐
                             ├─> /tmp/dino-install.conf ─> dino-install (engine) ─> log + exit code
dino-install-tui (dialog) ───┘
```

| Piece | Language | Size | Notes |
|---|---|---|---|
| Engine | POSIX sh | ~800 lines | commands: parted, mkfs, mount, tar, grub-install |
| TUI front end | sh + dialog | ~400 lines | included in all ISOs |
| GUI front end | sh + yad (GTK3) | ~500 lines | Lite/Desktop, optional on Core |

Why shell: the operations are calls to standard tools, easy to check and to log.
A C++ engine (Calamares) would add 50 MB of dependencies for little extra safety.
Safety comes from: checks, explicit confirmation, logs, `set -eu`, and no destructive
automatism.

Why yad and not a custom toolkit: yad is a ~200 KB GTK3 binary that shows forms and
progress. GTK3 is already present on Lite/Desktop. A GTK installer written from scratch
is wasted work.

## 2. User flow

1. **Language and region.** Default: English (`en_US.UTF-8`). The screen
   `installer/screens/language-region.sh` proposes language, keyboard, country, date and
   time format, and timezone (full IANA list, with search). Values are detected from
   `LANG`, `XKBLAYOUT` and `/etc/localtime`, but the user always confirms them. See
   `docs/12-i18n.md` and `installer/lib/region.sh`.
2. **Profile.** Shows the ISO profile (Core/Lite/Desktop). It cannot be changed during
   installation.
3. **Hardware.** Summary: CPU, RAM, disks, network, GPU, firmware (BIOS/UEFI).
4. **Disk.**
   - "Erase the whole disk" (default, safe for inexperienced users);
   - "Install alongside" (resize an existing partition if space allows);
   - "Manual" (interactive parted, for experts).
5. **Layout.**
   - UEFI: GPT + 300 MB ESP + root.
   - BIOS: MBR + root (or GPT + 1 MB BIOS Boot partition).
   - Swap: none by default (zram); option for a 1-2 GB swap partition or a swap file.
6. **User.** Full name, username, password (double entry), hostname, root password.
7. **Summary.** Shows every destructive operation with the disk name and size. Requires
   typing `INSTALL` to confirm.
8. **Installation.** Progress bars for: partitioning, formatting, rootfs extraction,
   bootloader, configuration. Logs in `/var/log/dino-install.log` and on tty2.
9. **Done.** Summary, "Reboot". Eject the medium.

## 3. Collected data

`/tmp/dino-install.conf` (written by the front end, read by the engine):

```
LANG=en_US.UTF-8
KEYBOARD=us
COUNTRY=US
DATE_FORMAT=MM/DD/YYYY
TIME_FORMAT=h:mm AM/PM
PROFILE=lite
DISK=/dev/nvme0n1
SCHEME=erase
FS=ext4
SWAP=none
HOSTNAME=dino-pc
USERNAME=alex
USER_FULLNAME=Alex Taylor
TIMEZONE=Europe/Rome
INSTALL_BOOTLOADER=yes
```

Language, keyboard, country and timezone come from `installer/lib/region.sh`.
`region_write_conf` writes these lines; `region_apply <file> <root>` writes
`locale.conf`, `vconsole.conf`, `/etc/default/keyboard`, `/etc/localtime` and
`/etc/timezone`, including inside `/target`.

Passwords **do not** go into the file: the front end passes them to the engine on stdin,
or the engine asks with `read -s`. Never in `/tmp` and never in the command line (visible
in `ps`).

## 4. Hardware detection

| What | How |
|---|---|
| Firmware | `[ -d /sys/firmware/efi ]` |
| Disks | `/sys/block/*/device`, `lsblk -J` |
| SSD/NVMe | `/sys/block/*/queue/rotational == 0` |
| RAM | `/proc/meminfo` |
| GPU | `lspci -nnk` |
| Network | `ip link`, `iw dev` |
| Wi-Fi | `iw dev` + `rfkill list` |
| CPU | `/proc/cpuinfo` (flags, lm) |
| Laptop | `/sys/class/power_supply/BAT*` |

Output in `/tmp/hardware.txt`, shown to the user and attached to the log.

## 5. Partitioning

Safety rules:
1. Refuse disks with a mounted root (`/proc/mounts`).
2. Refuse disks in use as swap or as active RAID/LVM.
3. Refuse removable disks when a fixed disk is available (but allow it explicitly).
4. For "erase the whole disk": `wipefs -a`, then `parted mklabel`.
5. UEFI: format only the new ESP; if a Windows ESP exists, do **not** format it: mount
   it, copy `EFI/DinoLinux`, add an entry with `efibootmgr`, never touch
   `EFI/Microsoft`.
6. BIOS dual boot: GRUB detects Windows with `os-prober` (enabled only in this case).
7. `sync` and `partprobe` after every operation; check the result before continuing.

UEFI layout:

```
/dev/nvme0n1
├── p1  300 MB  FAT32   ESP        /boot/efi   flags: esp,boot
├── p2  512 MB  ext4    /boot                  (optional, recommended with LUKS)
└── p3  rest    ext4    /                      (or LUKS)
```

BIOS layout:

```
/dev/sda
├── p1  1 MB    (GPT only)  BIOS boot
├── p2  512 MB  ext4        /boot
└── p3  rest    ext4        /
```

LVM and LUKS: "advanced" option. If enabled, the installer generates a busybox initramfs
with `cryptsetup`/`lvm` (the only case where the installed system has an initramfs).

## 6. System installation

1. Format and mount the targets in `/target`.
2. Extract `rootfs.tar.zst` (or `unsquashfs` the squashfs) into `/target`.
   The rootfs already contains all profile packages: no network needed.
3. Copy the kernel to `/target/boot/vmlinuz-<ver>` and the modules.
4. Generate `/target/etc/fstab` with UUIDs (`blkid`).
5. Write `/etc/hostname`, `/etc/hosts`, `/etc/localtime` (symlink to zoneinfo) and
   `/etc/default/keyboard`.
6. Create the user: `useradd -m -G wheel,audio,video,input`, `chpasswd` through stdin.
   Set the root password. No user with an empty password.
7. Bootloader:
   - UEFI: `grub-install --target=x86_64-efi --efi-directory=/boot/efi --bootloader-id=DinoLinux`
     (or `i386-efi` on 32-bit UEFI).
   - BIOS: `grub-install --target=i386-pc /dev/sdX`.
   - `grub-mkconfig -o /boot/grub/grub.cfg`.
8. Initramfs only when required (LUKS/LVM/RAID).
9. `sync`, unmount in reverse order, remove `/target`.

## 7. Front ends

### TUI (dialog)

Screens: welcome → keyboard → disk → confirm → user → summary → progress → done.
Works on Core without X. It is the reference front end for automated tests.

### GUI (yad)

The same screens with GTK3 forms. Progress with `yad --progress`, fed by the engine
(which writes percentages to a FIFO). Look: simple, two columns, no animation.
RAM requirement: ~40 MB more, acceptable for the live Lite/Desktop images.

Why not Calamares: 30+ MB of Qt/KDE dependencies, complex branding, and less control
over "old hardware" cases. Drawback: fewer ready-made features (encryption, LVM) → they
are added by hand.

## 8. Installer files

```
installer/
├── engine/
│   ├── dino-install          # entry point
│   ├── lib/region.sh         # language, keyboard, timezone (shared)
│   ├── lib/detect.sh
│   ├── lib/partition.sh
│   ├── lib/extract.sh
│   ├── lib/bootloader.sh
│   ├── lib/user.sh
│   └── lib/log.sh
├── screens/
│   └── language-region.sh    # language and region screen
├── tui/
│   └── dino-install-tui
├── gui/
│   ├── dino-install-gui
│   └── dino-install.glade    # (or yad definition)
└── tests/
    ├── qemu-test.sh
    └── fixtures/
```

## 9. Expected problems

| Problem | Solution |
|---|---|
| User picks the wrong disk | summary with model, serial and size; `INSTALL` confirmation |
| NVMe disk with an unexpected name | use UUIDs and paths from `lsblk -J`, never a hard-coded `/dev/sda` |
| Damaged Windows ESP | never format an existing ESP; no need to back up `EFI/Microsoft`, but never write to it |
| GRUB does not install on buggy UEFI | `efibootmgr` fallback + manual copy of the `.efi` file |
| Interrupted installation | detailed log, no `rm -rf` on unverified paths; on reboot, install again from scratch |
| Wrong keyboard in the live image | selector first, `loadkeys` before the password |
| Missing Wi-Fi firmware in the live image | the filtered `linux-firmware` must include common drivers; test on real hardware |
| Fragile shell installer | `set -eu`, cleanup `trap`, small functions, QEMU tests on every change |
