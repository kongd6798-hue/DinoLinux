# 15 — DinoDebug (boot diagnostics)

DinoDebug collects technical information about the boot process, the initramfs,
the services and fatal errors. It does not send data over the network and does
not change any disk automatically.

## Log path and files

Current session:

```
/var/log/dinolinux/debug/
├── boot.log
├── kernel.log
├── init.log
├── services.log
├── hardware.log
├── errors.log
├── initramfs.log                 (Lite profile, when available)
└── sessions/<session-id>/
    └── boot.log kernel.log init.log services.log hardware.log errors.log ...
```

- `<session-id>` is the kernel boot id (`/proc/sys/kernel/random/boot_id`,
  without dashes).
- The files in `/var/log/dinolinux/debug/` are symlinks to the current session.
  Old sessions stay in `sessions/<session-id>/` until removed.
- Line format:
  `timestamp|sid=...|arch=...|kernel=...|profile=...|component=...|level=...|op=...|result=...|code=...|message`
- Levels: `DEBUG`, `INFO`, `WARNING`, `ERROR`, `CRITICAL`.
- `errors.log` receives every `ERROR` and `CRITICAL` line.
- Files rotate to `<file>.1` when they reach `DINO_DEBUG_MAX_BYTES`
  (default 1 MiB).

## Access

The directory and its files are owned by root and readable only by root
(directories `0700`, files `0600`). There is no graphical viewer and no hidden
account. Read the logs as root:

```
sudo ls -l /var/log/dinolinux/debug/
sudo cat /var/log/dinolinux/debug/init.log
sudo cat /var/log/dinolinux/debug/errors.log
sudo ls /var/log/dinolinux/debug/sessions/
```

## Live ISO behaviour

- On the **Lite** live ISO `/var` is a tmpfs: logs stay in RAM for the current
  session and disappear at shutdown.
- The initramfs writes its early log in RAM and passes it to the real system
  through `/run/dinolinux-debug/initramfs.log`; the real init copies it into
  `boot.log` and `initramfs.log`.
- On an **installed** system `/var` is on disk, so sessions persist across
  boots.
- On **Core** the root is an initramfs in RAM: logs stay in RAM for the
  current session.
- DinoDebug never writes to internal disks to save logs.

To export logs manually, copy them to an already-mounted USB drive, for
example (replace `/mnt/usb` with your mount point):

```
sudo mkdir -p /mnt/usb/dinolinux-logs
sudo cp -a /var/log/dinolinux/debug/. /mnt/usb/dinolinux-logs/
sync
```

## Configuration

`/etc/dino/debug.conf`:

```
DINO_DEBUG=1
DINO_DEBUG_MAX_BYTES=1048576
DINO_DEBUG_CONSOLE=0
```

- `DINO_DEBUG=0`: disables logging completely.
- `DINO_DEBUG_MAX_BYTES`: rotation size per file.
- `DINO_DEBUG_CONSOLE=1`: also prints lines to stderr.
- Environment variables with the same names override the file.

Do not log passwords, tokens, credentials or personal file contents. The
logger only receives the message arguments given by the boot scripts.

## Build id and boot markers

Every Lite ISO has a unique build id, for example
`dinolite-2026.12-20261218T172619Z`. It is in the GRUB menu titles, in the
kernel command line (`dino.build=...`), in `/boot/dino-build-id`, in `/etc/dino/build-id`
inside the squashfs and in the initramfs (`/build-id`).

The initramfs and the real init print numbered markers to `/dev/kmsg` at
KERN_EMERG level, so they are visible on the physical console even with
`quiet loglevel=3`:

```
DINOBOOT-000: BUILD=<id> MODE=normal|diagnostic
DINOBOOT-001: initramfs started
DINOBOOT-002: proc mounted
DINOBOOT-003: sysfs mounted
DINOBOOT-004: devtmpfs mounted
DINOBOOT-005: USB enumeration started
DINOBOOT-006: block devices detected: ...
DINOBOOT-007: searching live media
DINOBOOT-008: SquashFS located on <device> (<iso9660|vfat|ext4>)
DINOBOOT-009: root filesystem mounted
DINOBOOT-010: executing switch_root
DINOBOOT-011: starting system init
DINOBOOT-012: starting s6-svscan
```

The initramfs searches every whole block device and partition (not only
`/dev/sr0` or whole disks) and tries `iso9660`, `vfat` and `ext4`; it accepts
the medium only if `/live/rootfs.squashfs` is present. This covers raw hybrid
USB images and USB sticks with the ISO files extracted on a FAT32/ext4
partition.

Error paths print `DINOBOOT-ERR-*`; a missing live medium prints exactly
`LIVE MEDIA NOT FOUND`. In Diagnostic Boot every marker is followed by
`DINOBOOT-DIAG` lines with the command line, consoles, USB devices, block
devices, media mount attempts (`media_attempts`), last critical step and the
failed device. PID 1 is a protected shell loop; the emergency shell and
`s6-svscan` are child processes, so EOF, `exit` or a failed service cannot
make PID 1 exit. The emergency shell runs under `setsid` + BusyBox
`cttyhack` on `/dev/console`, with `/dev/tty0`, `/dev/tty1` and `/dev/ttyS0`
fallbacks, so it has a controlling terminal and does not print
`can't access tty; job control turned off`.

## Diagnostic Boot

The GRUB menu has the entry **DinoLinux ... - Diagnostic Boot [<build-id> DIAG]**. It adds
`dino.debug=1` and `loglevel=7` to the kernel command line. The normal entry is
unchanged. The menu accepts keys from the screen keyboard and, when present,
from the serial port.

In diagnostic mode:

- the kernel prints detailed messages on tty0 and ttyS0;
- the initramfs and `/sbin/init` print each boot stage;
- `DEBUG` lines are written to the logs;
- if a critical step fails, DinoLinux shows an error and opens a local
  emergency shell on the console. PID 1 stays alive in a loop, so the kernel
  does not panic with `Attempted to kill init!`.
- no disk is changed automatically.

The kernel command line uses `console=ttyS0,115200 console=tty0`: the last
console is the default `/dev/console`, so on a physical PC without serial port
the messages and the emergency shell go to the screen and keyboard. Kernel
messages still go to both consoles.

## Kernel crash information

- `dmesg` is copied into `kernel.log` at boot.
- The current kernel has `CONFIG_PSTORE` disabled, so persistent crash logs
  across a panic are **not** guaranteed. `pstore`/`ramoops` are not available
  in this build. Use the Diagnostic Boot console output, or connect a serial
  cable and set `console=ttyS0` as the last console, to capture an early panic.
- Kernel panic messages are also shown on the console by `printk`.
