# 16 — Boot test history

This page appends boot test results. Previous entries are never removed.
Tests on real hardware are performed by the owner; this project records only
data that was reported or directly observed. Missing dates and hashes are
left as "not verified" rather than guessed.

## Physical hardware

### TEST 1 — HP Pavilion 15

- Hardware: HP Pavilion 15 Notebook PC, BIOS F.07, UEFI, Secure Boot disabled
- Date: not verified
- Mode: UEFI, DinoLinux Lite live USB
- ISO build / SHA-256: not verified (the content of the USB stick was not read)
- Result: **FAIL**
- Error: `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`
- Diagnostics: kernel 6.12.121, panic about 4.1 s after kernel start
- Correction after this test: initramfs rewritten to scan all block devices
  (not only `/dev/sr0`), console order changed to
  `console=ttyS0,115200 console=tty0`, emergency shell loop, DinoDebug added.

### TEST 2 — HP Pavilion 15

- Hardware: HP Pavilion 15 Notebook PC, BIOS F.07, UEFI, Secure Boot disabled
- Date: not verified
- Mode: UEFI, DinoLinux Lite live USB
- ISO build / SHA-256: printed on screen: nothing; USB content not read
- Result: **FAIL**
- Error: `Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000`
- PID 1 command: `sh`
- Trace: `do_exit` / `__x64_sys_exit_group` / `entry_SYSCALL_64_after_hwframe`
- Kernel: 6.12.121 #2 SMP PREEMPT_DYNAMIC `@1796083200`, tainted 6.12.121 #2
- Timestamp: 4.143943 s (panic printed); not assumed to be total power-on time
- Diagnostics: the photograph shows no `DINOBOOT-*` markers and no build id.
- Investigation:
  - The file `out/iso/x86_64/lite/dinolinux-lite-x86_64-2026.12.iso` in the
    Windows working tree was dated 16 December 18:22 and had SHA-256
    `1ffa4c53e4421a38bbcc4f2b2cf49fd9afa7ae132b635c3856a0fffb65a4575a`.
    Its initramfs `/init` (SHA-256
    `a3eb5a0b669d334631276d1eeefb9b601a86c31fb44b649d4b3e85a590fe72ec`)
    searched only `/dev/sr0` and ran `exec sh` on every error path. Its GRUB
    entry ended with `console=ttyS0,115200`, making the serial port
    `/dev/console` on a PC without serial console.
  - In that old init, the `/dev/sr0` check loop used `sleep 0.1` and then
    `exec sh`; on a USB stick `/dev/sr0` is absent. A shell on an unusable
    serial console exits with status 0, which gives exactly
    `Attempted to kill init! exitcode=0x00000000` with `Comm: sh`.
  - The build script `build/iso-lite.sh` reused an existing
    `out/rootfs/x86_64/live-initrd.cpio.gz` instead of rebuilding it, so an
    old initramfs could be packed into a new ISO.
  - The content of the USB stick used for TEST 2 was not read directly, so
    this is the most likely cause, not a proven fact. The old ISO on Windows
    and the new ISO had different hashes and different `/init`.
- Correction after this test:
  - `build/live-initrd.sh` always builds a fresh initramfs; `build/iso-lite.sh`
    always calls it and writes a unique build id in the initramfs, squashfs,
    ISO and GRUB menu titles.
  - `overlay/live/init` and `overlay/lite/sbin/init` print numbered
    `DINOBOOT-000`…`012` markers at KERN_EMERG level, so they are visible on
    the physical console even with `quiet loglevel=3`.
  - PID 1 stays a shell script in an endless loop. The emergency shell and
    `s6-svscan` run as child processes. `exec` is used only for
    `switch_root` after `/sbin/init` has been checked.
  - No-media failure prints `LIVE MEDIA NOT FOUND` plus USB/block/console
    diagnostics and keeps PID 1 alive.
  - Verified in QEMU; the HP Pavilion 15 test is still **NOT VERIFIED**.

### TEST 7 — HP Pavilion 15 (third physical test)

- Hardware: HP Pavilion 15 Notebook PC, BIOS F.07, UEFI, Secure Boot disabled
- Date: 2026-12-18 (report received in the project session)
- Mode: UEFI, DinoLinux Lite live USB
- ISO build / SHA-256: not verified; the USB stick content was not read
- Result: **FAIL** — the boot did not reach the desktop; the initramfs
  emergency shell started.
- Observed on screen: `/bin/sh: can't access tty; job control turned off`
- Diagnostics reported by the owner: this line only. The preceding
  `DINOBOOT-ERR` line and the build id were not reported.
- Analysis:
  - The message is printed by BusyBox `sh` (the initramfs `/bin/sh`).
    The Lite system `/bin/sh` is `dash`, which did not print this message in
    local tests. This identifies the initramfs emergency shell, not the
    later system init or the desktop.
  - The warning appears because the shell was started as a child of PID 1
    without a controlling terminal, even though stdin/stdout were
    `/dev/console`. It is a symptom of the emergency path, not the cause of
    the failed boot. PID 1 stayed alive and no kernel panic appeared.
  - The exact failure stage is the `DINOBOOT-ERR` / `last_step` value above
    the shell prompt. It was not reported, so the original trigger is not
    proven. Code review found two initramfs gaps:
    - the media scan skipped partition block devices (`/sys/class/block/*`
      with a `partition` file); a USB stick created by extracting the ISO on
      a FAT32 partition boots GRUB and the kernel, but the initramfs could
      not find `/live/rootfs.squashfs` on `/dev/sda1`;
    - only `iso9660` was tried, so FAT32/ext4 media were rejected even when
      the live files were present.
  - Both gaps are consistent with the observed emergency shell on real USB
    media and were not covered by the earlier raw-image QEMU tests. This is
    the most likely cause, not a proven fact for this test.
- Correction after this test:
  - `overlay/live/init` now scans whole disks and partitions, tries
    `iso9660`, `vfat` and `ext4`, and accepts a device only when
    `/live/rootfs.squashfs` is present. Diagnostics record
    `media_attempts`, and marker `DINOBOOT-008` shows the device and
    filesystem.
  - The emergency shell in the initramfs and in Lite `/sbin/init` runs as a
    child of PID 1 under `setsid` + BusyBox `cttyhack` on `/dev/console`,
    with `/dev/tty0`, `/dev/tty1` and `/dev/ttyS0` fallbacks. The shell gets
    a controlling terminal and job control; EOF or `exit` restarts it
    without ending PID 1.
  - New ISO built and verified in QEMU (TEST 8 below). The HP Pavilion 15
    remains **NOT VERIFIED** until it reaches the desktop on that machine.

### TEST 9 — HP Pavilion 15 (Live USB, first successful physical boot)

- Hardware: HP Pavilion 15 Notebook PC, BIOS F.07, UEFI, Secure Boot disabled
- Date: 2026-12-18 (reported by the owner in the project session)
- Mode: UEFI, DinoLinux Lite live USB (no installation)
- ISO build / SHA-256: reported as the latest verified build,
  `dinolinux-lite-x86_64-2026.12.iso`, SHA-256
  `92224b6f261286d16af6e134d8e69ceb0f81e60a475afa19ec0e65d631f19e32`,
  build id `dinolite-2026.12-20261218T172619Z`. The USB stick content was not
  read directly, so the on-stick image is not independently verified; the
  result is consistent with this build.
- Result: **PASS** — Live boot completed, graphical login succeeded, desktop
  (dino-shell) started and ran with good initial fluidity.
- Observed by the owner: boot completed, login performed, desktop graphics
  working, initial fluidity good. No kernel panic, no emergency shell.
- Scope of this result: **Live USB only**. It does not cover installation on
  the internal disk, which remains **NOT TESTED** on any real hardware.
- Relation to previous entries: TEST 1, TEST 2 and TEST 7 on the same machine
  remain **FAIL** and are not removed. They led to the initramfs, console and
  TTY fixes that made this test pass.

## QEMU / virtual hardware

### TEST 3 — QEMU matrix, Lite ISO `dinolite-2026.12-20261218T164810Z`

- Date: 2026-12-18 (host clock, WSL Debian)
- ISO: `out/iso/x86_64/lite/dinolinux-lite-x86_64-2026.12.iso`
- SHA-256: `fc80c11f924c081264cb9655c8c2837550daf8c0398eea55a704bde384cb82a5`
- Build id: `dinolite-2026.12-20261218T164810Z`
- Environment: QEMU with KVM, 1024 MB RAM, kernel 6.12.121 #2,
  SeaBIOS / OVMF 4M.
- Result: **PASS — 29 checks, 0 failed** (log `out/logs/matrix-final.out`).
  - BIOS CD: `DINOBOOT-000`…`012` visible on console, build id, no panic,
    PID 1 alive (`/proc/1/comm` = `init`), `s6-svscan` running as child,
    DinoDebug logs present.
  - UEFI (OVMF) boot from USB mass storage via xHCI: markers, found
    `/dev/sda`, no panic, PID 1 + s6.
  - BIOS boot from USB mass storage via EHCI: markers, found `/dev/sda`,
    no panic.
  - USB 1.1 via UHCI (kernel + initrd direct): markers, found `/dev/sda`,
    no panic.
  - Delayed USB (attached by QMP 8 s after initramfs start, xHCI): markers,
    `DINOBOOT-DIAG` lines (USB/block devices, last step), found `/dev/sda`,
    no panic.
  - No live medium: explicit `LIVE MEDIA NOT FOUND`, `DINOBOOT-ERR`,
    diagnostics (`last_step`, block devices, USB devices), no panic.
  - Emergency shell `exit` and EOF (Ctrl-D): PID 1 stays alive, QEMU still
    running, no panic (emergency shell restarts as child).
  - No console input (serial file, no keyboard): emergency shell stays
    waiting, QEMU alive, `LIVE MEDIA NOT FOUND` in log.
  - Diagnostic Boot selected through the real GRUB menu (Down + Enter on
    keyboard input; the menu accepts screen keyboard and serial input):
    kernel command line has `dino.debug=1`, markers show
    `MODE=diagnostic`, `DINOBOOT-DIAG` output present, no panic.
- `make check`: PASS (exit 0).
- ISO content verified by extracting the final ISO: initramfs `/init`
  SHA-256 `5b2edb4ed3023288f6579c06322690f356f84e3712945041cb70e0b2351ed692`
  equals `overlay/live/init`; `/sbin/init` in rootfs SHA-256
  `be2b1650776ba7b6a65559b4767d063f62249dd475b53d82530620be4499e407`
  equals `overlay/lite/sbin/init`; `/build-id`, `/boot/dino-build-id` and
  `/etc/dino/build-id` all contain `dinolite-2026.12-20261218T164810Z`; old
  string `exec sh` is absent from `/init`; GRUB has both entries with the
  build id and the Diagnostic Boot entry.

### TEST 4 — QEMU desktop regression, same ISO

- Command: `python3 scripts/qemu-lite-test.py --iso .../dinolinux-lite-x86_64-2026.12.iso`
- Date: 2026-12-18 (host clock)
- Result: **PASS** (0 FAIL; `result: PASS` in `out/logs/test-lite-final3.out`).
- Checks: login, wallpaper, wrong password, desktop, dock, panel, menu,
  terminal, file manager, settings, wallpaper change, network (DHCP, DNS,
  ping, github.com), logout, language `it_IT`, reboot, poweroff.

### TEST 5 — QEMU Core boot after supervised init

- Core ISO SHA-256 after rebuild:
  `cf46869d2eb6aaa71dd7ae43ad062492396f8f222aa790df9050350d982cdcef`
- BIOS (`qemu-boot-test.py`): **PASS** — s6 running as child, kernel 6.12,
  keyboard, profile core, `svstat` up, poweroff.
- UEFI/OVMF (`qemu-boot-test.py --uefi`): **PASS** — same checks.
- Note: `qemu-boot-test.py` now checks that `s6-svscan` is running rather
  than requiring it to be PID 1.

### TEST 6 — QEMU Lite: s6-svscan failure

- Same final Lite ISO, root login on serial, `kill -9 $(pgrep -x s6-svscan)`.
- Result: **PASS** — `DINOBOOT-ERR-INIT: s6-svscan terminated unexpectedly`
  appears on console, PID 1 stays alive, no panic.

### TEST 8 — QEMU verification of the TEST 7 fixes

- Date: 2026-12-18 (host clock, WSL Debian)
- ISO: `out/iso/x86_64/lite/dinolinux-lite-x86_64-2026.12.iso`
- SHA-256: `92224b6f261286d16af6e134d8e69ceb0f81e60a475afa19ec0e65d631f19e32`
- Build id: `dinolite-2026.12-20261218T172619Z`
- `make check`: PASS (exit 0).
- ISO content verified by extraction: initramfs `/init` SHA-256
  `3291f8f5d74ae46d211638babd43c6e251230b076fe323263e43c0f8a7cea7c2`
  equals `overlay/live/init`; squashfs `/sbin/init` SHA-256
  `ed64fb545ccc06738c599118386252be19faf07ab327833d67229de4fc1f8069`
  equals `overlay/lite/sbin/init`; `/build-id`, `/boot/dino-build-id` and
  `/etc/dino/build-id` contain the same build id; `exec sh` is absent;
  GRUB has both entries and `grub-script-check` exits 0.
- Focused QEMU checks (`out/logs/verify-new.out`): **20 checks, 0 failed**.
  - No live medium, serial as `/dev/console`: `LIVE MEDIA NOT FOUND`,
    `DINOBOOT-ERR-EMERGENCY`, emergency shell accepts commands, no
    `can't access tty` warning, shell restarts after `exit`, PID 1 alive,
    no panic (`verify-emergency-tty.log`).
  - BIOS CD boot: markers `008`/`011`/`012`, found `/dev/sr0 (iso9660)`,
    root login, `s6-svscan` running, no panic (`verify-cd-bios.log`).
  - USB image with MBR + FAT32 partition containing only
    `/live/rootfs.squashfs`: found `/dev/sda1 (vfat)`, markers, login, no
    panic (`verify-usb-fat.log`).
  - UEFI (OVMF) raw hybrid ISO as USB via xHCI: found `/dev/sda`
    (iso9660), markers, login, no panic (`verify-usb-uefi-raw.log`).
- Full desktop regression `scripts/qemu-lite-test.py` on the ISO:
  **PASS**, `result: PASS`, 0 failed checks
  (`out/logs/test-lite-new.out`, `test-lite-new.log`): login, wallpaper,
  wrong password, desktop, dock, panel, menu, terminal, file manager,
  settings, wallpaper change, network (DHCP, DNS, ping), logout, Italian
  login, reboot, poweroff.
- HP Pavilion 15 physical test: still **NOT VERIFIED**.

Logs are in the WSL build tree `out/logs/`; they are not tracked in git.
