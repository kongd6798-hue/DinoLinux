# 10 — Expected problems and solutions

## 1. Technical risks

| # | Problem | Likelihood | Impact | Solution |
|---|---|---|---|---|
| 1 | Bad kernel configuration: "VFS: Unable to mount root" panic | High | High | Storage and ext4 drivers built in; QEMU test after every change; `root=` by UUID |
| 2 | Missing initramfs for LUKS/LVM | Medium | High | The installer detects the case and generates an initramfs with busybox + cryptsetup |
| 3 | GRUB does not install on UEFI | Medium | High | `efibootmgr` fallback, manual `.efi` copy, FAT32 ESP check |
| 4 | 32-bit UEFI not recognised | Medium | Medium | `BOOTIA32.EFI` in both ISOs; GRUB `i386-efi` |
| 5 | x86 ISO does not boot on UEFI 64 | Certain | Medium | Documented: such PCs need x86_64, or CSM |
| 6 | Toolchain is not self-hosting | Medium | High | C/C++ "hello world" test in the chroot; GCC stage 2 built against the new musl |
| 7 | libstdc++ built against the host libc | Medium | High | Explicit sysroot, `--with-sysroot`, `ldd` check of the binaries |
| 8 | C++ packages do not link | Medium | Medium | `-L$SYSROOT/usr/lib`, `-Wl,-rpath-link`; test with Xfce early |
| 9 | Firefox does not build with musl | Medium | High | Follow the Alpine patches; if blocked, use NetSurf/Badwolf for 1.0 |
| 10 | Mesa/LLVM build huge or broken on i686 | Medium | High | Study Mesa without LLVM on x86 (minimal softpipe/llvmpipe), or accept a reduced 3D stack |
| 11 | Proprietary NVIDIA does not work with musl | Certain | Medium | Documented; `nouveau` by default; glibc Desktop alternative in the future |
| 12 | Xorg does not start on old GPUs | Medium | High | `intel`/`radeon`/`nouveau` drivers, `modesetting`, real hardware tests, `nomodeset` option |
| 13 | Missing Wi-Fi firmware in the live image | High | Medium | Filtered `linux-firmware` with common drivers; test on 5 real cards |
| 14 | Squashfs slow on a Pentium 4 | Medium | Medium | gzip on x86, 128K block; zram for the cache |
| 15 | Not enough RAM in the live Desktop | High | Medium | 2 GB requirement stated; Core/Lite for 1 GB |
| 16 | Slow boot because of udev or services | Medium | Medium | s6-rc compiled at build time, parallelism, minimal services, GRUB timeout 1 s |
| 17 | `dino-pkg` corrupts the system on interruption | Medium | High | Staging + rename, backup, transaction, crash tests (`kill -9` during commit) |
| 18 | File conflict between packages | High | Medium | Explicit check before the commit; list and choice |
| 19 | Slow or offline repository | Medium | Medium | Local cache, mirrors, resumable downloads, clear timeouts |
| 20 | Non-reproducible build | Medium | Low | `SOURCE_DATE_EPOCH`, deterministic tar, `-ffile-prefix-map` |
| 21 | Disk full during build | Medium | Low | Space check, `out/build` cleanup, 60 GB recommended |
| 22 | Installer wipes the wrong disk | Low | Critical | `INSTALL` confirmation, summary with serial number, VM tests, no automatism |
| 23 | Installer breaks the Windows ESP | Low | Critical | Never format an existing ESP; add only a file and an entry |
| 24 | Signing key compromised | Low | Critical | Offline master, separate repository key, rotation, signed `trust` |
| 25 | Malicious package run as root | Low | High | No maintainer scripts; allowlisted triggers; signed repository |
| 26 | Partial upgrade | Medium | High | Single transaction, no half upgrade, `dino-pkg verify` |
| 27 | Some apps do not work without systemd | High | Medium | Optional `elogind`; tests; documented limits |
| 28 | Suspend/hibernate missing or unstable | High | Low | Documented; basic support through `pm-utils` or scripts; do not promise |
| 29 | 32-bit: no modern browser and software | Certain | Medium | NetSurf by default; Firefox ESR i686 only if still available; 32-bit Desktop limited and stated |
| 30 | Secure Boot blocks boot | Certain (phases 1-5) | Medium | Instructions to turn it off; shim only in phase 6 |
| 31 | Long-term maintenance | High | High | Few exceptions, LTS, CI, patch documentation; 12 months per release |
| 32 | Team too small | High | High | Reduced scope: Core/Lite first, Desktop later, no custom DE |

## 2. Bad choices to avoid

| Tempting choice | Why it is wrong | What to do |
|---|---|---|
| Write a custom kernel | years of work, no drivers, no advantage | Configured Linux LTS |
| Write a libc | same; musl is already small and MIT | musl |
| Write a bootloader | firmware and UEFI are a nightmare | GRUB 2 |
| Use systemd "because it is standard" | contradicts the RAM/process goals | s6-rc |
| Use NetworkManager on Core | 30 MB and 4 daemons for DHCP | ifupdown-ng + dhcpcd |
| Package manager in shell | no transactions, hashes or concurrency | C11 + libarchive |
| Sign only the packages | replay and downgrade are possible | sign the index |
| One ISO with all profiles | 3 GB, wasted RAM | 3 profiles × 2 architectures |
| Wayland everywhere | 2005-2010 GPUs lack complete drivers | X11 by default, experimental Wayland |
| Build with `-march=native` | ISOs are not portable | `i686` and `x86-64` baseline |
| Support every CPU since 1995 | testing is impossible | Pentium 4+ on x86, Core 2+ on x86_64 |
| glibc "for compatibility" | +12 MB, slower start, contradicts the goal | musl, with a Desktop exception only if essential |
| Installer with Calamares | 30+ MB of Qt dependencies | sh engine + yad |
| Custom desktop environment | 5-10 person-years | Configured Xfce/IceWM |

## 3. Open decisions (to settle by the stated phase)

| Decision | By | Default if undecided |
|---|---|---|
| Desktop on glibc for NVIDIA | Phase 4 | No: musl, NVIDIA not supported |
| Secure Boot with shim | Phase 6 | No: instructions to turn it off |
| PipeWire on Desktop | Phase 4 | Only if RAM ≥ 2 GB; otherwise ALSA |
| Btrfs as an option | Phase 5 | No: ext4 default, Btrfs only on request |
| Wayland on Lite | Phase 6 | No: X11 |
| Firefox or NetSurf as the default browser | Phase 4 | Firefox ESR if the build works, otherwise NetSurf |
| Repository hosting | Phase 3 | Object storage + CDN, signed indexes |
| Release cadence | Phase 6 | Every 6 months, 12 months of support |
