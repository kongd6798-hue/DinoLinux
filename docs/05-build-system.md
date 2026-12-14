# 05 — Build system

## 1. Goal

One command produces a bootable ISO for an architecture/profile pair, in a repeatable
way.

```
make x86-core          # out/x86/core/dinolinux-core-x86-2026.12.iso
make x86_64-desktop
make all               # all 6 combinations
```

## 2. Pipeline

```
fetch ──> toolchain ──> kernel ──> packages ──> rootfs ──> iso ──> release
  │           │            │          │            │         │
sources/   out/toolchain  out/kernel out/repo    out/rootfs out/iso  out/release
```

| Stage | Script | Input | Output |
|---|---|---|---|
| 1. Fetch | `build/fetch.sh` | `sources.lock`, `packages/*/recipe.sh` | verified `sources/*.tar.*` |
| 2. Toolchain | `build/toolchain.sh` | `config/arch/*.conf` | `out/toolchain/<arch>/` |
| 3. Kernel | `build/kernel.sh` | `config/kernel/*.config` | `out/kernel/<arch>/vmlinuz`, modules |
| 4. Packages | `build/packages.sh` | recipes + profile | `out/repo/<arch>/*.dpk`, `INDEX` |
| 5. Rootfs | `build/rootfs.sh` | profile + repo | `out/rootfs/<arch>/<profile>/` |
| 6. ISO | `build/iso.sh` | rootfs + kernel + GRUB | `out/iso/*.iso` |
| 7. Release | `build/release.sh` | ISO + keys | checksums, signature, manifest |

Each stage is idempotent: if the output exists and the inputs did not change, it is
skipped (`.done` marker with the input hash). `make clean-<stage>` forces a rebuild.

## 3. `build/lib/common.sh`

Shared functions, ~200 lines:

```sh
die()        # message + exit 1
log()        # timestamp + stage
fetch()      # download into sources/, verify sha256, resume
apply_patches()
enter_chroot()  # bwrap or chroot with controlled mounts
pkg_install()   # install a .dpk into the working rootfs
run_recipe()    # source recipe.sh, run build/package
```

Rules:
- `set -eu` and `set -o pipefail` in every script.
- No `sudo`: the build runs as a normal user with `bwrap`; only `chroot` needs root.
- All paths are relative to the repository root
  (`ROOT="$(cd "$(dirname "$0")/.." && pwd)"`).
- `SOURCE_DATE_EPOCH` from `config/version` or the commit date.
- Full logs in `out/logs/<stage>-<arch>.log`; only the essentials on screen.

## 4. Fetch and source integrity

`sources.lock` (generated, tracked in git):

```
https://musl.libc.org/releases/musl-1.2.5.tar.gz  <sha256>
https://ftp.gnu.org/gnu/gcc/gcc-14.2.0/gcc-14.2.0.tar.xz  <sha256>
...
```

- Preferred mirror + fallback (for example `ftpmirror.gnu.org`).
- Verify `sha256` **always**, even in the cache.
- Extraction into `sources/build/`; patches live in `packages/<name>/patches/*.patch` and
  are applied in order.

## 5. Toolchain

`build/toolchain.sh <arch>`:
1. Reads `config/arch/<arch>.conf`.
2. Creates `out/toolchain/<arch>/` with a sysroot.
3. Builds binutils → linux-headers → GCC stage 1 → musl → GCC stage 2 (+libstdc++).
4. Creates a tarball `out/toolchain/<arch>.tar.zst` as a cache.
5. Checks it by compiling and running a C and a C++ "hello world".

The toolchain is not rebuilt on every build. Its version is in the name and the hash.

## 6. Kernel

`build/kernel.sh <arch>`:
1. `make O=out/kernel/<arch> <config>` with the repository configuration.
2. `make -jN` with `CROSS_COMPILE`, or natively in the chroot.
3. `make modules_install INSTALL_MOD_PATH=out/kernel/<arch>/modules`.
4. Filtered `make firmware_install`: only firmware for enabled drivers
   (`config/firmware.list`).
5. Generates `System.map`, `config`, `vmlinuz`, `modules.tar.zst`.
6. Signs the modules with the build key (optional, for `module.sig_enforce`).

Optimisation: incremental builds between releases using the same `O=` directory.

## 7. Packages

`build/packages.sh <arch> <profile>`:

```
for each package of the profile, in topological order:
  if the .dpk exists and is up to date: skip
  run_recipe:
    fetch, extract, patch
    build() in the chroot with the architecture toolchain
    package() into $pkgdir
    generate INFO + FILES + hash
    create .dpk with tar --sort=name --mtime=@$SOURCE_DATE_EPOCH
    add to the local INDEX
```

- Topological order from `depends`/`makedepends`.
- Building a package requires its `depends` already installed in the build chroot: one
  "build root" per architecture, updated with each package.
- `packages.sh` accepts `--only=<pkg>` to iterate on one package.
- Errors are not ignored: a broken package stops the profile build.

## 8. Rootfs

`build/rootfs.sh <arch> <profile>`:
1. Creates an empty `out/rootfs/<arch>/<profile>/`.
2. Installs the profile packages with `dino-pkg --root`, offline, from the local repo.
   (In phases 1-2, before `dino-pkg`, `tar` + scripts are used; `dino-pkg` arrives in
   phase 3.)
3. Copies `overlay/base/` and `overlay/<profile>/` (configuration, scripts, default
   users).
4. Compiles the s6 database:
   `s6-rc-compile out/rootfs/.../etc/s6-rc/compiled out/rootfs/.../etc/s6/rc`.
5. Generates the default `/etc/fstab`, `/etc/hostname`, `/etc/os-release` and
   `/etc/dino/profile`.
6. Creates the base users (`root`, nobody else) and permissions (`chown -R 0:0` except
   `/home`).
7. `ldconfig` in the chroot, `depmod`, `fc-cache` on Desktop.
8. Checks: no file owned by the host user, no absolute path into `out/`, no private keys,
   no `.git`.
9. Creates `rootfs.tar.zst` for the installer and the squashfs version for the ISO.

## 9. ISO

`build/iso.sh <arch> <profile>`:

```
out/iso/dinolinux-<profile>-<arch>-<date>.iso
├── boot/grub/grub.cfg          # menu
├── boot/vmlinuz
├── boot/initramfs.img
├── boot/microcode.img
├── EFI/BOOT/BOOTX64.EFI        # x86_64
├── EFI/BOOT/BOOTIA32.EFI       # x86 and Macs with 32-bit EFI
├── isolinux/isolinux.bin       # legacy BIOS
├── isolinux/isolinux.cfg
├── dinolinux/rootfs.squashfs
├── dinolinux/rootfs.sha256
└── dinolinux/installer/        # (inside the rootfs, not duplicated)
```

Command: `grub-mkrescue` with `xorriso` and `mtools`, or `xorriso` directly for fine
control.

Live kernel parameters:
```
quiet loglevel=3 dino.live=1 dino.profile=lite root=live:CDLABEL=DINO_LITE
```

- Squashfs: `mksquashfs ... -comp gzip -b 128K -noappend` for x86;
  `-comp zstd -Xcompression-level 19` for x86_64.
- Unique ISO label: `DINO_CORE_X86`, `DINO_LITE_X86_64`, and so on.
- The ISO is hybrid: `isohybrid` (BIOS) + ESP for UEFI.

## 10. Reproducible build settings

| Variable | Value |
|---|---|
| `SOURCE_DATE_EPOCH` | release date, fixed |
| `TZ` | `UTC` |
| `LC_ALL` | `C` |
| `umask` | `022` |
| tar | `--sort=name --mtime=@$SOURCE_DATE_EPOCH --owner=0 --group=0 --numeric-owner` |
| squashfs | `-all-root -noappend`, no host timestamps |
| compilation | no host absolute paths in binaries (`-ffile-prefix-map`) |
| kernel module | `KBUILD_BUILD_TIMESTAMP`, `KBUILD_BUILD_USER=build` |

Check: `build/release.sh --reproducible` rebuilds and compares hashes. Accepted
differences: the signature (not deterministic by nature) and the order of some archives.

## 11. Release

```
out/release/2026.12/
├── dinolinux-core-x86-2026.12.iso
├── dinolinux-lite-x86-2026.12.iso
├── dinolinux-desktop-x86-2026.12.iso
├── dinolinux-core-x86_64-2026.12.iso
├── ...
├── SHA256SUMS
├── SHA256SUMS.sig           # Ed25519
├── manifest.json            # package, kernel, GCC and musl versions
└── CHANGELOG
```

`SHA256SUMS` is signed with the release key. `manifest.json` makes it possible to
rebuild the release exactly.

## 12. CI

Recommended pipeline (GitHub Actions or GitLab CI, x86_64 host with KVM for the tests):

1. Lint: `shellcheck`, `make -n`.
2. Toolchain build (cached).
3. Kernel build (cached).
4. Build of one Core profile per architecture (30-60 min).
5. Boot test in QEMU: `qemu-system-i386` and `qemu-system-x86_64`, check the prompt and
   `dino-pkg --version`.
6. Full build of the 6 artifacts only on tags.

Free runners are not enough for full Desktop builds (6-10 hours). A dedicated machine or
a self-hosted runner is needed: 8 cores, 16 GB of RAM, 100 GB of disk.

## 13. Files to create in phase 1 (minimum viable)

```
Makefile
config/version
config/arch/x86.conf
config/arch/x86_64.conf
config/profile/core.conf
config/kernel/x86.fragment
config/kernel/x86_64.fragment
sources.lock
build/lib/common.sh
build/fetch.sh
build/kernel.sh
build/rootfs.sh
build/iso.sh
overlay/base/etc/os-release
overlay/base/sbin/init
overlay/base/etc/service/getty-tty1/run
overlay/base/etc/service/getty-serial/run
packages/busybox/recipe.sh
packages/s6/recipe.sh
packages/base-files/recipe.sh
```

### Phase 1 decisions in the repository

The code in `Makefile`, `config/`, `build/`, `packages/` and `overlay/` follows these
rules:

1. **The kernel is configured with a fragment.** `kernel.sh` starts from
   `x86_64_defconfig` or `i386_defconfig` and adds `config/kernel/<arch>.fragment`. A
   complete hand-written config ages with every kernel version.
2. **The rootfs lives in an initramfs.** In phase 1 there is no squashfs and no root
   overlay: ~10 MB of busybox + s6 fit in RAM. Squashfs and overlays arrive in phase 2
   with Lite.
3. **Direct s6-svscan.** PID 1 mounts /proc, /sys, /dev, /run and /tmp and starts
   `s6-svscan /etc/service`. Only `skalibs`, `execline` and `s6` are built. `s6-rc` and
   its database arrive in phase 2, when services have dependencies.
4. **Kernel with the host GCC.** The kernel does not use the libc. For x86 you need
   `gcc-multilib` and the 32-bit static libraries. The musl toolchain serves the
   packages, not the kernel.
5. **Missing hashes are declared.** In `sources.lock` the skarnet sources have `-` as
   their hash: `fetch.sh` prints the value it found, and that value must be copied into
   the file.

## 14. Expected problems

| Problem | Solution |
|---|---|
| x86 build on an x86_64 host without multilib | full i686 chroot, not `-m32` with the host libc |
| `grub-mkrescue` missing `mtools`/`xorriso` | dependencies documented in `docs/05` and checked at start |
| Slow squashfs on a Pentium 4 | gzip on x86, 128K block size |
| ISO > 2 GB and old BIOS | ISO9660 partition with `-iso-level 3`; Core/Lite stay under 1 GB |
| Kernel modules missing in the live image | dedicated live initramfs with `modprobe` and udev |
| Signing: key on the server | the build produces unsigned artifacts; signing happens on a separate machine |
| Non-reproducible build caused by a package | `-ffile-prefix-map`, `--sort=name`, targeted patches |
| Disk space | 60 GB for 6 complete builds with cache; automatic cleanup of `out/` |
