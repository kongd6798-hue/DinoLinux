# 06 — Hardware

## 1. Targets

| Machine | Year | Architecture | Profile | RAM |
|---|---|---|---|---|
| Pentium 4 | 2000-2008 | x86 | Core, Lite | 512 MB - 2 GB |
| Core 2 Duo | 2006-2011 | x86_64 | Lite, Desktop | 1-4 GB |
| Atom N270 / D410 | 2008-2012 | x86 (PAE) | Core, Lite | 1-2 GB |
| Atom Bay Trail | 2013-2016 | x86_64 with 32-bit UEFI | Lite | 2 GB |
| Modern PC | 2020+ | x86_64 | Desktop | 8 GB+ |

## 2. Old hardware: optimisations

### 2.1 Compilation

| Optimisation | Effect | Cost |
|---|---|---|
| `-march=i686` without SSE | works on Pentium III, Celeron, Geode | none |
| `-O2` instead of `-O3` | smaller code, fewer cache misses | none |
| `-Os` for the larger system packages | less RAM and I/O | ~2-5% CPU |
| no LTO | simpler builds | 3-8% larger binaries |
| strip + `-g0` | less disk space | no debug info (separate `-dbg` packages) |
| `-fno-asynchronous-unwind-tables` for C | smaller binaries | limited C backtraces |

No per-CPU builds: one ISO per architecture, not one per model. `-mtune=pentium4` would
gain 1-2% and cost twice the testing.

### 2.2 Kernel

- `CONFIG_M686`, `CONFIG_X86_PAE` (NX bit), `CONFIG_HIGHMEM4G`.
- `CONFIG_HZ_250`, `CONFIG_NO_HZ_IDLE`: fewer wakeups at rest.
- `CONFIG_PREEMPT_VOLUNTARY`: good responsiveness without the cost of `PREEMPT`.
- Modules compressed with **gzip**: xz decompresses slowly on a Pentium 4.
- `CONFIG_CC_OPTIMIZE_FOR_SIZE=y` for the x86 kernel.
- No debug, no tracing, no KASAN.
- Storage drivers built in (`ata_piix`, `ahci`, `ext4`) → no initramfs.

### 2.3 Boot

- GRUB timeout 1 s, menu hidden with `SHIFT` to show it.
- Kernel `quiet loglevel=3`, console on framebuffer (`vga=791` only if needed; better
  `nomodeset` as a recovery option).
- udev with a low `udev.children-max` and `--debug` off.
- s6 starts services in parallel; every service not needed at boot is `oneshot` or
  absent.
- No `systemd-udev-settle`. If a device is slow, use a targeted `wait-for`.

### 2.4 Memory

Configuration `/etc/sysctl.d/10-dino-lowmem.conf`:

```
vm.swappiness = 100          # with zram: move cold pages to compressed RAM
vm.vfs_cache_pressure = 50
vm.dirty_ratio = 10
vm.dirty_background_ratio = 3
kernel.nmi_watchdog = 0
```

zram (`/etc/s6/.../zram`):
- size 40% of RAM, maximum 1 GB;
- algorithm `lzo-rle` (faster than zstd on old CPUs);
- swap on zram enabled at boot;
- no swap partition on disk by default (wear and slowness).

Effect on 1 GB: about 300-400 MB of "extra" compressed memory, enough for Lite with a
light browser.

### 2.5 Disk

- ext4 with `noatime`, standard journal (not `data=writeback`: risk too high).
- `commit=60` to reduce writes (accepts losing 60 s after a crash).
- `mq-deadline` scheduler on HDDs (udev rule).
- Periodic `fstrim` only on SSDs, through a weekly s6 service (`snooze` or an s6 timer).

### 2.6 Old graphics

- Intel GMA 950/965: `intel` (DDX) or `modesetting` driver; 3D through Mesa `i915` with
  `LIBGL_ALWAYS_SOFTWARE=1` if performance is poor.
- ATI Radeon Xpress/HD 2000-4000: `radeon` + Mesa. `amdgpu` only from GCN 1.0 onward.
- NVIDIA GeForce 6/7/8: `nouveau`. Limited 3D performance; the user is told.
- Compositing off on Lite (IceWM does not use it).
- Console framebuffer with the `ter-v16n` font for readability at 1024x768.

### 2.7 What not to do

- Do not disable the Spectre/Meltdown mitigations to gain performance: on shared
  hardware it is irresponsible. On very old single-user machines the user can do it with
  a documented kernel parameter (`mitigations=off`).
- Do not use `prelink`: deprecated and fragile.
- Do not build the kernel with `-O3`.
- Do not use Btrfs on old HDDs: CoW and compression raise latency and RAM use.

## 3. Modern hardware

### 3.1 UEFI and Secure Boot

- GRUB `x86_64-efi`, FAT32 ESP.
- Secure Boot:
  - Phases 1-5: **off**. The installer warns and explains how to turn it off.
  - Phase 6: Microsoft-signed shim + MOK key, or manual enrollment of our key. The first
    needs a process with Microsoft (weeks or months); the second is possible at once, but
    the user must enroll the key at first boot.
- Firmware bugs (Alienware, some Lenovo): GRUB may need `--no-nvram` or `efibootmgr -c`.
  The installer tries GRUB and, if it fails, uses `efibootmgr` directly.

### 3.2 NVMe and SSD

- `CONFIG_BLK_DEV_NVME=y` built in.
- `none` scheduler (multiqueue) through udev.
- `discard` not in the mount options: periodic `fstrim` is used (lower impact).
- Hibernation not supported by default (needs swap ≥ RAM and an initramfs with resume).

### 3.3 USB 3

- `CONFIG_USB_XHCI_HCD=y`, `CONFIG_USB_STORAGE=y`, `CONFIG_USB_UAS=y`.
- Power: `usbcore.autosuspend=-1` on Desktop if mice or keyboards disconnect.
- Live USB: the ISO is hybrid and can be written with `dd`. Boot from USB 2 and 3.

### 3.4 Modern Wi-Fi

- Drivers: `iwlwifi` (Intel), `ath10k`/`ath11k`/`ath12k` (Qualcomm), `rtw88`/`rtw89`
  (Realtek), `mt76` (MediaTek), `brcmfmac` (Broadcom).
- Firmware in `linux-firmware`, filtered. `regulatory.db` included.
- `wpa_supplicant` 2.11 with `nl80211`.
- Wi-Fi 6/6E: works if the kernel and firmware support it. Wi-Fi 7: recent kernels only.
- `iwd` as an alternative to `wpa_supplicant`: more modern but uses more RAM. Not the
  default.

### 3.5 GPU

| GPU | Kernel driver | Userspace | Notes |
|---|---|---|---|
| Intel integrated (HD, Iris, Arc) | `i915` / `xe` | Mesa | good support |
| AMD (GCN, RDNA) | `amdgpu` | Mesa RADV | excellent open support |
| NVIDIA (nouveau) | `nouveau` | Mesa NVK (new) or nv50 | limited 3D |
| NVIDIA proprietary | `nvidia` | closed driver | **not with musl** |

Vulkan: `vulkan-radeon`, `vulkan-intel`, `vulkan-nouveau` (experimental). Not needed on
Lite. VA-API for video decoding: `intel-media-driver` or `mesa-va` (radeonsi). Not needed
on a Pentium 4.

### 3.6 Other modern hardware

- Bluetooth: `bluez` optional, not preinstalled.
- Modern audio: PipeWire on Desktop with RAM ≥ 2 GB; ALSA elsewhere.
- Printing: CUPS optional.
- Fingerprint reader: `fprintd` optional, not default.
- Thunderbolt: kernel driver, no daemon.

## 4. Support matrix

| Component | x86 | x86_64 | Notes |
|---|---|---|---|
| Legacy BIOS | yes | yes | |
| UEFI 64 | no | yes | an x86 ISO does not boot on UEFI 64 without CSM |
| UEFI 32 | yes | yes (with `BOOTIA32.EFI`) | Atom, 2006-2007 Macs |
| NVMe | yes | yes | |
| USB 3 | yes | yes | |
| Wi-Fi | yes | yes | depends on the firmware |
| Intel/AMD GPU | yes | yes | |
| NVIDIA proprietary | no | no | nouveau only |
| Secure Boot | no (phases 1-5) | no (phases 1-5) | |

**Warning:** an x86 (32-bit) ISO does not boot on a 64-bit UEFI PC without CSM. This is
a firmware limit, not a distribution limit. The user must choose the x86_64 ISO.

## 5. Minimum hardware test before a release

1. QEMU i386 with 512 MB of RAM, IDE disk.
2. QEMU x86_64 with 1 GB of RAM, SATA disk.
3. QEMU x86_64 with 4 GB, NVMe, UEFI (OVMF).
4. Real Pentium 4 (or Pentium III) with 1 GB: boot, network, `dino-pkg`.
5. Real Core 2 Duo: Desktop, browser, audio.
6. Atom Bay Trail laptop: UEFI 32, Wi-Fi, suspend (or a documented limit).
7. Modern PC: NVMe, USB 3, Wi-Fi 6, Intel/AMD GPU.

Without at least points 4, 5 and 6, "old hardware support" is a claim, not a fact.
