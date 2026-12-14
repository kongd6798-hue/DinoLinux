# 02 — Toolchain

## 1. Selected chain

```
binutils 2.4x  →  GCC 14/15 (C, C++)  →  musl 1.2.x  →  linux-headers (LTS)
        ↑                                                        ↑
        └──────────── musl-cross-make (bootstrap) ───────────────┘
```

| Piece | Choice | Version |
|---|---|---|
| Compiler | GCC | latest stable (14 or 15) |
| Linker | GNU ld (bfd) + optional `gold` | from binutils |
| binutils | GNU binutils | latest stable |
| Libc | musl | 1.2.x |
| Kernel headers | linux-headers | selected LTS |
| C++ library | libstdc++ (only profiles with C++) | from GCC |
| Build system | GNU make + POSIX sh scripts | — |
| Bootstrap | `musl-cross-make` as a base, our script on top | — |

## 2. GCC versus Clang

| Criterion | GCC | Clang/LLVM |
|---|---|---|
| i686 cross + musl | mature, known path | works, more configuration |
| Kernel | full upstream support | good support, some drivers no |
| C++ (Mesa, Xfce, Qt) | standard libstdc++ | libc++/libstdc++ to manage |
| Old CPU optimisation | `-march=i686`, `-mtune` tested for 20 years | good, less tested on i686 |
| Error messages | decent | better |
| Compile speed | slower | better |
| Build dependencies | none (C) | needs LLVM for C too |

**Choice: GCC.** The weight of the final system does not change: the generated code
matters, not the compiler. Clang offers no measurable gain on i686 and adds risk.

## 3. musl versus glibc

| Criterion | musl | glibc |
|---|---|---|
| Size | ~600 KB | ~12 MB |
| Licence | MIT | LGPL |
| Process start | faster | slower |
| Static linking | simple and supported | discouraged (NSS, dlopen) |
| Thread local storage | fast | good |
| Locale/iconv | limited | complete |
| NSS (LDAP, mDNS) | absent (plugin) | complete |
| Proprietary NVIDIA drivers | **do not work** | work |
| Steam, some closed binaries | often no | yes |
| Open-source desktop (Xfce, Firefox, Mesa) | works (Alpine proves it) | works |
| Code surface and simplicity | excellent | large |

**Choice: musl on all profiles.**

Consequences to state clearly:
- Proprietary NVIDIA drivers are out of support. Use `nouveau`, or choose AMD/Intel.
- Some closed programs (Steam, some games, some VPNs) do not start. Partial remedy:
  `gcompat` (translates some glibc calls) and chroot environments.
- `locale` is almost absent: `C.UTF-8` is used; gettext translations work, `LC_*` does not.
- `iconv` covers UTF-8, ISO-8859-* and UTF-16. Exotic conversions are missing.

If the Desktop profile must support the proprietary NVIDIA driver in the future, the
clean solution is: **Desktop builds on glibc only**, with shared recipes but a separate
toolchain. Cost: +1 toolchain, +1 package set, double testing. Never mix the two libcs
in one rootfs.

## 4. Toolchain configuration

### 4.1 Components

- binutils: `--target=i686-linux-musl`, `--disable-nls`, `--disable-werror`,
  `--with-sysroot`.
- GCC: `--enable-languages=c,c++`, `--enable-__cxa_atexit`, `--disable-multilib`,
  `--with-sysroot`, `--enable-default-pie`, `--enable-default-ssp`.
- musl: `--prefix=/usr`, `--syslibdir=/lib`, `--enable-static --enable-shared`.
- libstdc++: needed for Xfce (C++), Mesa and Qt. Added from phase 4.
- No Python/Perl dependency to build: only make, sh, awk and sed.

### 4.2 Compiler flags

x86 (`config/arch/x86.conf`):

```
TARGET=i686-linux-musl
CFLAGS="-O2 -pipe -march=i686 -mtune=generic -fstack-protector-strong -D_FORTIFY_SOURCE=2"
CXXFLAGS="$CFLAGS"
LDFLAGS="-Wl,-O1 -Wl,--as-needed -Wl,-z,relro -Wl,-z,now"
```

x86_64:

```
TARGET=x86_64-linux-musl
CFLAGS="-O2 -pipe -march=x86-64 -mtune=generic -fstack-protector-strong -D_FORTIFY_SOURCE=2"
```

Notes:
- `-march=i686` excludes SSE. A Pentium 4 has SSE2, but a Pentium III/Celeron or a
  Geode does not. Staying on i686 costs little and widens support.
- `-march=x86-64` (baseline), not `x86-64-v2`: Core 2 Duo CPUs have no SSE4.2.
- No `-march=native`: the ISOs must work on other machines.
- No LTO by default: it reduces size, but makes builds longer and less predictable and
  breaks some packages. Consider it only for large, stable packages (Mesa, Firefox).
- `-fno-plt` not used: minimal gain, risk of incompatibility.
- PIE and SSP enabled: negligible RAM/CPU cost, real security.
- Strip by default; debug symbols in a separate `-dbg` package.

### 4.3 Native build per architecture

Building happens in a **native chroot per architecture**, not in pure cross-compilation:

| Architecture | Build host | How |
|---|---|---|
| x86_64 | x86_64 | x86_64 chroot |
| x86 | x86_64 with IA32 | native i686 chroot (no emulation) |

Reason: many builds (autotools, Python, Rust) assume they can run their own binaries.
Pure cross-compilation is used **only** for the initial bootstrap and the kernel.
The x86 kernel is built with GCC `i686-linux-musl` from an x86_64 host: this is
supported and reliable.

The chroot is created with `bwrap` (bubblewrap) or `chroot`:
- mounts `sources/` at `/sources` (read-only), `out/` at `/out`, plus `/proc`, `/dev`
  and `/sys`;
- no network access during the build (sources are already downloaded and checked);
- fixed `SOURCE_DATE_EPOCH`.

## 5. Kernel configuration

### 5.1 x86 (32-bit)

```
CONFIG_M686=y                 # Pentium Pro / Pentium 4 / 32-bit Atom
CONFIG_X86_PAE=y              # NX bit, RAM > 4 GB
CONFIG_HIGHMEM4G=y
CONFIG_X86_32=y
CONFIG_SMP=y
CONFIG_PREEMPT_VOLUNTARY=y    # less latency without a high cost
CONFIG_HZ_250=y
CONFIG_NO_HZ_IDLE=y
CONFIG_CC_OPTIMIZE_FOR_SIZE=y
CONFIG_MODULE_COMPRESS_XZ=n
CONFIG_MODULE_COMPRESS_GZIP=y # fast decompression on a Pentium 4
CONFIG_DEBUG_INFO=n
CONFIG_KALLSYMS=y
CONFIG_IKCONFIG=y
CONFIG_IKCONFIG_PROC=y
```

### 5.2 x86_64

As above, plus:

```
CONFIG_GENERIC_CPU=y          # compatible with Core 2 and later
CONFIG_MODULE_COMPRESS_ZSTD=y
CONFIG_MICROCODE=y
CONFIG_RETPOLINE=y            # Spectre mitigations: 3-8% cost, required
```

### 5.3 What to disable always

- Unused filesystems (ReiserFS, OCFS2, GFS2, NILFS2; Btrfs optional).
- Exotic networking (DECnet, AppleTalk, AX.25, NFC, Bluetooth on Core).
- Debug (KASAN, KMSAN, PROVE_LOCKING) and unnecessary tracing.
- Support for hardware that no longer exists (ISA PnP can stay: it costs little).
- Modules for webcams and TV tuners outside the filtered `linux-firmware`.

## 6. Package build system

Choice: **GNU make + sh scripts per recipe**, not CMake as the distribution format
(CMake remains the internal build system of individual packages).

`packages/<name>/recipe.sh`:

```sh
pkgname=zlib
pkgver=1.3.1
pkgrel=1
source="https://zlib.net/fossils/zlib-1.3.1.tar.gz"
sha256="..."
depends=""
makedepends=""

build() {
    cd "$srcdir/$pkgname-$pkgver"
    ./configure --prefix=/usr --shared
    make -j"$JOBS"
}

package() {
    cd "$srcdir/$pkgname-$pkgver"
    make DESTDIR="$pkgdir" install
}
```

The builder:
1. Downloads and checks `sha256`.
2. Extracts into `/build/<name>`.
3. Runs `build` in the chroot.
4. Runs `package` with a temporary `$pkgdir`.
5. Generates `INFO`, `FILES`, computes hashes and creates the `.dpk` (tar + zstd).
6. Registers the package in the local repository index.

Why not Arch `makepkg` or Alpine `abuild`: both are tied to their own format and
conventions. A 30-line recipe is simpler and creates no dependencies.

## 7. Toolchain bootstrap order

1. Host compiler (only for the first step).
2. binutils for the target.
3. musl headers + kernel headers.
4. GCC stage 1 (C only, no libstdc++).
5. musl built with GCC stage 1.
6. GCC stage 2 (C + C++, with libstdc++) against the new musl.
7. Static `busybox` for the initramfs and the live image.
8. "Self-hosted" toolchain: from here, everything is rebuilt inside the chroot.

`musl-cross-make` automates steps 2-6; our `build/toolchain.sh` calls it with fixed
configurations and stores the result in `out/toolchain/<arch>/`. The toolchain is a
**cache artifact**: it is rebuilt only when the GCC/musl/binutils version changes.

## 8. Expected problems

| Problem | Effect | Solution |
|---|---|---|
| GCC stage 2 cannot find `libstdc++` | C++ builds fail | build libstdc++ in stage 2, not after |
| Missing `crt1.o` | link fails | `--with-sysroot` and a correct musl sysroot |
| Packages that test `__GLIBC__` | different behaviour | targeted patches, no `#define __GLIBC__` |
| Missing `iconv`/`locale` | programs localise badly | use gettext, accept `C.UTF-8` |
| Rust needs glibc for some crates | Firefox | use the musl target with explicit `-C target-feature` |
| Non-reproducible builds | different hashes | `SOURCE_DATE_EPOCH`, deterministic tar |
| `gold` linker removed in the future | broken builds | use `ld.bfd` by default |

## 9. Final choice in one line

**GCC + binutils + musl + make**, native chroot builds per architecture, with cross
builds only for the bootstrap and the kernel. It is the combination with the best
balance between weight, compatibility and maintenance cost.
