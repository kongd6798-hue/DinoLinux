# 13 — Installer testing report

Status: **executed on QEMU (BIOS and UEFI) — PASS.** Verdict: the installer is
**READY for the first real-hardware installation test**, with the limits listed
at the end of this page.

Environment: WSL Debian, QEMU with KVM, OVMF 4M (`OVMF_CODE_4M.fd`), 1024 MB
RAM, 8 GB virtio raw disk, Lite ISO built from this tree.

Final ISOs:
`out/iso/x86_64/lite/dinolinux-lite-x86_64-2026.12.iso` (337 MB), SHA-256
`92224b6f261286d16af6e134d8e69ceb0f81e60a475afa19ec0e65d631f19e32`,
build id `dinolite-2026.12-20261218T172619Z` (includes the TEST 7 emergency
shell and partitioned/FAT32 live-media fixes).
`out/iso/x86_64/core/dinolinux-core-x86_64-2026.12.iso` (64 MB), SHA-256
`cf46869d2eb6aaa71dd7ae43ad062492396f8f222aa790df9050350d982cdcef`
(rebuilt with the supervised Core init).

## Commands and results

| Command | What it checks | Result |
|---|---|---|
| `make check` | Shell syntax and translation validation | PASS |
| `python3 scripts/qemu-installer-test.py --iso out/iso/x86_64/lite/latest.iso --mode bios` | Install on a virtual disk (BIOS/MBR), power off, boot the disk without the ISO, check GRUB, kernel, fstab, users, s6, greeter, X, network | PASS (28 checks) |
| the same with `--mode uefi` | Install on a virtual disk (UEFI/GPT + ESP), boot the disk with OVMF, check ESP files and mounted `/boot/efi` | PASS (30 checks) |
| `python3 scripts/qemu-installer-safety-test.py --iso out/iso/x86_64/lite/latest.iso` | Refuse unsafe installs (no confirmation, empty disk, live medium, missing device) and leave an existing partition table and data untouched | PASS (14 checks) |
| `python3 scripts/qemu-lite-test.py --iso out/iso/x86_64/lite/latest.iso` | Regression after the init and profile changes: login screen, desktop, menu, terminal, file manager, settings, wallpaper, logout, theme, Italian, network, reboot, poweroff, screenshots | PASS |

The logs are copied to `out/logs/` (not tracked in git).

## Scenarios

| Scenario | Result |
|---|---|
| A — Legacy BIOS, empty virtual disk | PASS. MBR, `/dev/vda1` ext4, GRUB installed, disk boots without the ISO. |
| B — UEFI, empty virtual disk | PASS. GPT, ESP `/dev/vda1`, root `/dev/vda2`, GRUB EFI, disk boots with OVMF. |
| C — disk with existing partition table and data | PASS. Without `DINO_CONFIRM=INSTALL` the engine refuses; partition table and marker are intact; full disk SHA-256 unchanged. |
| D — abort before the final confirmation | PASS at the engine guard: without `DINO_CONFIRM=INSTALL` the engine exits non-zero and does not touch the disk. The interactive TUI/GUI cancel button was not clicked in QEMU. |
| E — complete install, reboot from disk only | PASS for BIOS and UEFI: GRUB, kernel, s6 services, serial getty, user `testuser` (uid 1000, home persists), root remounted rw, `dino-greeter` and Xorg active, DHCP address and gateway, live `dino` account and installer desktop entry removed. The installed system boots with the expected hostname (`dino-test`) and no `dino.live=1` marker. |
| F — small disk, unsupported filesystem, missing device, failed GRUB | Partial: missing device and live medium are refused (PASS). A too-small disk and a forced GRUB failure were not tested separately. |

## Bugs found and fixed during validation

1. **`generate_fstab` exited with status 2.** The live image's `blkid` is the
   busybox applet, which has no `-s UUID -o value` options. With `set -e` the
   command substitution killed the engine after the kernel copy. Fixed in
   `installer/lib/extract.sh` with a `_fs_uuid` helper that tries the real
   `blkid` by absolute path, then busybox `blkid` output, then `lsblk`.
   `generate_fstab` now fails with an explicit error only when no UUID can be
   read.
2. **`grub-install` was missing from the Lite rootfs.** The package
   `grub-pc-bin` does not carry `grub-install`; it comes from `grub2-common`.
   Added `grub2-common` to `config/profile/lite.conf`.
3. **Bootloader errors were hidden.** `chroot ... | tee` returned `tee`'s
   status, so the engine reported success after a failed `grub-install`.
   `installer/lib/bootloader.sh` now captures the real exit code with
   `_run_logged` and stops on failure.
4. **The installed system booted with the live init.** `/sbin/init` mounted
   tmpfs over `/var`, `/home` and `/root` and never remounted the ext4 root
   read-write, so the installed system had a read-only root and an empty
   `/home/testuser`. `overlay/lite/sbin/init` now reads `/proc/cmdline`: with
   `dino.live=1` it keeps the live behaviour; otherwise it remounts `/` rw,
   keeps `/var`, `/home` and `/root` on disk, and mounts `/boot/efi` when fstab
   lists it.
5. **UEFI firmware could not find the bootloader without NVRAM.** The custom
   kernel has `CONFIG_EFI=y` but not `CONFIG_EFIVAR_FS`, so `grub-install`
   could not add a boot entry and OVMF found no removable loader. The UEFI
   `grub-install` call now uses `--force-extra-removable`, which also writes
   `EFI/BOOT/BOOTX64.EFI`; both `EFI/BOOT/BOOTX64.EFI` and
   `EFI/DinoLinux/grubx64.efi` are present on the ESP and the disk boots.
6. **`xwd` was missing from the Lite profile.** The existing screenshot tests
   (`qemu-lite-test.py`, `qemu-shell-stability-test.py`,
   `qemu-browser-test.py`) need `xwd`, which was installed by hand in an
   earlier build and lost on a clean rebuild. Added `x11-apps` to
   `config/profile/lite.conf`.
7. **The Lite live init only mounted `/dev/sr0`.** When the hybrid ISO was
   booted from a USB mass-storage device, GRUB, the kernel and the initramfs
   started, but `/init` could not mount the ISO and stopped at a shell. Fixed
   in `overlay/live/init`: it now tries the CD-ROM and the USB block devices,
   and checks for `/live/rootfs.squashfs` before accepting a device. Verified
   in QEMU with the ISO attached as USB mass storage under BIOS and UEFI.
8. **PID 1 could exit with status 0 on a failed boot (kernel panic
   `Attempted to kill init! exitcode=0x00000000`).** The initramfs and the
   real init called `exec sh` or ran a script that ended when a critical step
   failed. In addition, `console=tty0 console=ttyS0,115200` made `/dev/console`
   the serial port, so on a physical PC without serial console the emergency
   shell had no usable console and could exit at once. Fixed: the console
   order is now `console=ttyS0,115200 console=tty0` (the screen and keyboard
   are `/dev/console`), every failure path shows an error and opens an
   emergency shell in an infinite loop, so PID 1 never exits. Verified with
   negative QEMU tests (missing live device, missing squashfs, missing init,
   missing `s6-svscan`): emergency shell, no panic.
9. **Lite init hid `/dev/pts` under devtmpfs.** The rewritten init created
   `/dev/pts` before mounting devtmpfs, so devtmpfs covered the directory and
   `mount -t devpts` failed silently; `xterm` reported `get_pty: not enough
   ptys`. Fixed by creating `/dev/pts` and `/dev/shm` after devtmpfs. Caught by
   `qemu-lite-test.py` (terminal check); PASS after the fix.
10. **Core initramfs was out of date.** The generated Core initramfs lacked
    busybox and the current `/sbin/init`; the Core rootfs directory was newer.
    Rebuilt the Core initramfs from the rootfs and added DinoDebug. Core boots
    in QEMU BIOS and UEFI.
11. **The ISO build reused an old initramfs (second HP Pavilion failure).**
    The Windows `out/iso` Lite ISO was from 16 December and contained the old
    `/init` (searches only `/dev/sr0`, then `exec sh`, serial port as
    `/dev/console`). `build/iso-lite.sh` skipped `build/live-initrd.sh` when
    an initramfs file already existed. This can produce a kernel panic
    `Attempted to kill init! exitcode=0x00000000` with PID 1 named `sh` at
    about 4 s. Fixed: the initramfs and squashfs are always rebuilt, the ISO
    carries a unique build id visible in GRUB and on the console, and every
    boot prints numbered `DINOBOOT-000`…`012` markers at KERN_EMERG level.
    The USB stick of the HP test was not read, so the old ISO on disk is
    strong evidence but not proof of the stick content.
12. **PID 1 could still exit on exec failure.** The Lite `/sbin/init` used
    `exec s6-svscan`; with dash a failed special builtin exits the script.
    Now PID 1 keeps running a shell loop; the emergency shell and
    `s6-svscan` are children. On Core, execlineb supervises
    `/usr/bin/dino-core-supervise`, which restarts s6-svscan in a loop.
    QEMU `qemu-boot-test.py` now checks that s6-svscan is running, not that
    it is PID 1.
13. **Diagnostic Boot GRUB selection and testability.** The GRUB menu now
    accepts keyboard input also from the serial port when a serial port is
    present, while output stays on the graphical console. The Diagnostic
    Boot entry was selected through the real menu in QEMU (not by direct
    kernel boot) and showed the `DINOBOOT-DIAG` details.
14. **Emergency shell without controlling tty and live-media scan gaps
    (third HP Pavilion test).** On real hardware the screen showed
    `/bin/sh: can't access tty; job control turned off` and the system did
    not reach the desktop. This message comes from BusyBox `sh` in the
    initramfs emergency path; the shell was a child of PID 1 without a
    controlling terminal. It is a symptom, not the boot failure. The exact
    `DINOBOOT-ERR` line was not reported, so the trigger is not proven;
    code review found that the initramfs skipped partition devices and
    tried only `iso9660`. A USB stick with the ISO files on a FAT32
    partition (extract-style writer) could therefore fail to find
    `/live/rootfs.squashfs` even after GRUB and the kernel started. Fixed:
    scan all block devices and partitions, mount `iso9660`, `vfat` or
    `ext4`, check `/live/rootfs.squashfs`, and run the emergency shell in
    both initramfs and Lite `/sbin/init` under `setsid` + BusyBox `cttyhack`
    on `/dev/console` with tty0/tty1/ttyS0 fallbacks. Verified in QEMU
    (normal ISO, FAT32 partition USB image, UEFI raw USB, no-media
    emergency shell, full desktop regression). The HP Pavilion 15 is still
    **NOT VERIFIED**.

## Limits and open items

- No installation on real hardware has been performed. The READY verdict is
  for the first real-hardware test, not for production use.
- Secure Boot is not supported and is not tested.
- NVRAM boot entries are not written while the kernel lacks `CONFIG_EFIVAR_FS`:
  UEFI boots through the removable path (`EFI/BOOT/BOOTX64.EFI`).
- The interactive TUI (`dino-install-tui`), GUI (`dino-install-gui`) and the
  language change through the screens were not clicked through in QEMU; the
  engine and the answer-file contract they use were tested.
- The full desktop application suite on the installed disk (dock, terminal,
  file manager, browser) was verified on the live ISO (`make test-lite`), not
  repeated after logging in through the greeter on the installed disk.
- Dual boot and partition resizing are intentionally not implemented.
- A too-small disk and a forced GRUB failure were not tested separately.
- The checklist for the first real-hardware test (Live USB, no installation) is
  in `docs/14-hardware-test-checklist.md`.

## Implemented pieces

- `installer/engine/dino-install` — main engine, reads `/tmp/dino-install.conf`.
- `installer/lib/detect.sh` — firmware, CPU, RAM, GPU, network, disk listing,
  safety checks, live-medium mounting.
- `installer/lib/partition.sh` — erase-whole-disk for BIOS (MBR) and UEFI (GPT +
  ESP), ext4 + optional swap.
- `installer/lib/extract.sh` — unsquashfs extraction, kernel copy, fstab with
  UUIDs, system configuration, user creation, removal of the shared test
  account.
- `installer/lib/bootloader.sh` — `grub-install` + `grub-mkconfig` for BIOS and
  UEFI, with a removable fallback.
- `installer/lib/region.sh`, `installer/lib/users.sh` — language/keyboard/timezone
  and user/password handling (already present).
- `installer/tui/dino-install-tui` — dialog or text flow over all screens.
- `installer/gui/dino-install-gui` — yad (GTK3) flow, falls back to the TUI when
  yad is missing.
- `installer/screens/language-region.sh`, `user-account.sh` — existing screens,
  extended with hostname.
- Desktop integration: `dino-install.desktop` in `/usr/share/applications` and
  `Install DinoLinux.desktop` in `/etc/skel/Desktop`.
