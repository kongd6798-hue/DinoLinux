# 05 — Build system

## 1. Obiettivo

Un comando produce una ISO avviabile per una coppia architettura/profilo, in modo ripetibile.

```
make x86-core          # out/x86/core/dinolinux-core-x86-2026.12.iso
make x86_64-desktop
make all               # tutte e 6 le combinazioni
```

## 2. Pipeline

```
fetch ──> toolchain ──> kernel ──> packages ──> rootfs ──> iso ──> release
  │           │            │          │            │         │
sources/   out/toolchain  out/kernel out/repo    out/rootfs out/iso  out/release
```

| Fase | Script | Input | Output |
|---|---|---|---|
| 1. Fetch | `build/fetch.sh` | `sources.lock`, `packages/*/recipe.sh` | `sources/*.tar.*` verificati |
| 2. Toolchain | `build/toolchain.sh` | `config/arch/*.conf` | `out/toolchain/<arch>/` |
| 3. Kernel | `build/kernel.sh` | `config/kernel/*.config` | `out/kernel/<arch>/vmlinuz`, moduli |
| 4. Pacchetti | `build/packages.sh` | ricette + profilo | `out/repo/<arch>/*.dpk`, `INDEX` |
| 5. Rootfs | `build/rootfs.sh` | profilo + repo | `out/rootfs/<arch>/<profilo>/` |
| 6. ISO | `build/iso.sh` | rootfs + kernel + GRUB | `out/iso/*.iso` |
| 7. Release | `build/release.sh` | ISO + chiavi | checksum, firma, manifest |

Ogni fase è idempotente: se l'output esiste e gli input non sono cambiati, si salta (marker `.done`
con hash degli input). `make clean-<fase>` forza la ricostruzione.

## 3. `build/lib/common.sh`

Funzioni condivise, ~200 righe:

```sh
die()        # messaggio + exit 1
log()        # timestamp + fase
fetch()      # download in sources/, verifica sha256, ripresa
apply_patches()
enter_chroot()  # bwrap o chroot con mount controllati
pkg_install()   # installa un .dpk nel rootfs di lavoro
run_recipe()    # source recipe.sh, esegue build/package
```

Regole:
- `set -eu` e `set -o pipefail` in ogni script.
- Nessun `sudo`: la build gira come utente normale, con `bwrap`; solo `chroot` richiede root.
- Tutti i percorsi sono relativi alla radice del repo (`ROOT="$(cd "$(dirname "$0")/.." && pwd)"`).
- `SOURCE_DATE_EPOCH` da `config/version` o dalla data del commit.
- Log completi in `out/logs/<fase>-<arch>.log`; a schermo solo l'essenziale.

## 4. Fetch e integrità dei sorgenti

`sources.lock` (generato, versionato):

```
https://musl.libc.org/releases/musl-1.2.5.tar.gz  <sha256>
https://ftp.gnu.org/gnu/gcc/gcc-14.2.0/gcc-14.2.0.tar.xz  <sha256>
...
```

- Mirror preferito + fallback (es. `ftpmirror.gnu.org`).
- Verifica `sha256` **sempre**, anche in cache.
- Estrazione in `sources/build/`; le patch stanno in `packages/<nome>/patches/*.patch` e sono applicate in ordine.

## 5. Toolchain

`build/toolchain.sh <arch>`:
1. Legge `config/arch/<arch>.conf`.
2. Crea `out/toolchain/<arch>/` con sysroot.
3. Compila binutils → linux-headers → GCC fase 1 → musl → GCC fase 2 (+libstdc++).
4. Crea un tarball `out/toolchain/<arch>.tar.zst` come cache.
5. Verifica con un "hello world" C e C++ compilato ed eseguito.

La toolchain non si ricostruisce a ogni build. La sua versione è nel nome e nell'hash.

## 6. Kernel

`build/kernel.sh <arch>`:
1. `make O=out/kernel/<arch> <config>` con la config del repo.
2. `make -jN` con `CROSS_COMPILE` o nativo nel chroot.
3. `make modules_install INSTALL_MOD_PATH=out/kernel/<arch>/modules`.
4. `make firmware_install` filtrato: solo i firmware dei driver abilitati (`config/firmware.list`).
5. Genera `System.map`, `config`, `vmlinuz`, `modules.tar.zst`.
6. Firma i moduli con la chiave di build (opzionale, per `module.sig_enforce`).

Ottimizzazione: build incrementale tra una release e l'altra usando la stessa directory `O=`.

## 7. Pacchetti

`build/packages.sh <arch> <profilo>`:

```
per ogni pacchetto del profilo, in ordine topologico:
  se il .dpk esiste ed è aggiornato: salta
  run_recipe:
    fetch, extract, patch
    build() nel chroot con la toolchain dell'arch
    package() in $pkgdir
    genera INFO + FILES + hash
    crea .dpk con tar --sort=name --mtime=@$SOURCE_DATE_EPOCH
    aggiunge all'INDICE locale
```

- Ordine topologico dalle dipendenze `depends`/`makedepends`.
- Costruire un pacchetto richiede i suoi `depends` già installati nel chroot di build:
  si usa un "build root" per architettura, aggiornato a ogni pacchetto.
- `packages.sh` può fare `--only=<pkg>` per iterare su un pacchetto.
- Gli errori non vengono ignorati: un pacchetto rotto ferma la build del profilo.

## 8. Rootfs

`build/rootfs.sh <arch> <profilo>`:
1. Crea `out/rootfs/<arch>/<profilo>/` vuoto.
2. Installa i pacchetti del profilo con `dino-pkg --root`, offline dal repo locale.
   (Nella fase 1-2, prima di dino-pkg, si usa `tar` + script; dino-pkg entra in fase 3.)
3. Copia `overlay/base/` e `overlay/<profilo>/` (configurazioni, script, utenti di default).
4. Compila il database s6: `s6-rc-compile out/rootfs/.../etc/s6-rc/compiled out/rootfs/.../etc/s6/rc`.
5. Genera `/etc/fstab` di default, `/etc/hostname`, `/etc/os-release`, `/etc/dino/profile`.
6. Crea utenti base (`root`, nessun altro) e permessi (`chown -R 0:0` tranne `/home`).
7. `ldconfig` nel chroot, `depmod`, `fc-cache` se Desktop.
8. Verifica: nessun file appartenente all'host, nessun percorso assoluto verso `out/`,
   niente chiavi private, niente `.git`.
9. Crea `rootfs.tar.zst` per l'installer e la versione squashfs per la ISO.

## 9. ISO

`build/iso.sh <arch> <profilo>`:

```
out/iso/dinolinux-<profilo>-<arch>-<data>.iso
├── boot/grub/grub.cfg          # menu
├── boot/vmlinuz
├── boot/initramfs.img
├── boot/microcode.img
├── EFI/BOOT/BOOTX64.EFI        # x86_64
├── EFI/BOOT/BOOTIA32.EFI       # x86 e Mac 32-bit EFI
├── isolinux/isolinux.bin       # BIOS legacy
├── isolinux/isolinux.cfg
├── dinolinux/rootfs.squashfs
├── dinolinux/rootfs.sha256
└── dinolinux/installer/        # (dentro il rootfs, non duplicato)
```

Comando: `grub-mkrescue` con `xorriso` e `mtools`, oppure `xorriso` diretto per controllo fine.

Parametri kernel live:
```
quiet loglevel=3 dino.live=1 dino.profile=lite root=live:CDLABEL=DINO_LITE
```

- Squashfs: `mksquashfs ... -comp gzip -b 128K -noappend` per x86;
  `-comp zstd -Xcompression-level 19` per x86_64.
- Label ISO univoca: `DINO_CORE_X86`, `DINO_LITE_X86_64`, ecc.
- La ISO è ibrida: `isohybrid` (BIOS) + ESP per UEFI.

## 10. Impostazioni di build riproducibili

| Variabile | Valore |
|---|---|
| `SOURCE_DATE_EPOCH` | data della release, fissa |
| `TZ` | `UTC` |
| `LC_ALL` | `C` |
| `umask` | `022` |
| tar | `--sort=name --mtime=@$SOURCE_DATE_EPOCH --owner=0 --group=0 --numeric-owner` |
| squashfs | `-all-root -noappend`, nessun timestamp del host |
| compilazione | nessun percorso assoluto del host nei binari (`-ffile-prefix-map`) |
| modulo kernel | `KBUILD_BUILD_TIMESTAMP`, `KBUILD_BUILD_USER=build` |

Verifica: `build/release.sh --reproducible` ricostruisce e confronta gli hash. Differenze accettate:
firma (non deterministica per natura) e ordine di alcuni archivi.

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
├── manifest.json            # versioni pacchetti, kernel, GCC, musl
└── CHANGELOG
```

`SHA256SUMS` firmato con la chiave di release. `manifest.json` permette di ricostruire
esattamente la release.

## 12. CI

Pipeline consigliata (GitHub Actions o GitLab CI, host x86_64 con KVM per i test):

1. Lint: `shellcheck`, `make -n`.
2. Build toolchain (cache).
3. Build kernel (cache).
4. Build di un profilo Core per architettura (30-60 min).
5. Boot test in QEMU: `qemu-system-i386` e `qemu-system-x86_64`, controllo del prompt e di `dino-pkg --version`.
6. Build completa dei 6 artefatti solo su tag.

I runner gratuiti non bastano per build complete con Desktop (6-10 ore). Serve una macchina dedicata
o un runner self-hosted con 8 core, 16 GB RAM, 100 GB disco.

## 13. File da creare in fase 1 (minimo vitale)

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

### Scelte della fase 1 nel repo

Il codice in `Makefile`, `config/`, `build/`, `packages/` e `overlay/` segue queste regole:

1. **Il kernel si configura con un frammento.** `kernel.sh` parte da `x86_64_defconfig` o
   `i386_defconfig` e aggiunge `config/kernel/<arch>.fragment`. Una config completa a mano
   invecchia a ogni versione del kernel.
2. **Il rootfs vive in un initramfs.** In fase 1 non ci sono squashfs e overlay di root:
   ~10 MB di busybox + s6 stanno in RAM. Squashfs e overlay entrano in fase 2 con Lite.
3. **s6-svscan diretto.** PID 1 monta /proc, /sys, /dev, /run, /tmp e avvia `s6-svscan /etc/service`.
   Si compilano solo `skalibs`, `execline` e `s6`. `s6-rc` e il suo database entrano in fase 2,
   quando i servizi hanno dipendenze.
4. **Kernel con il gcc dell'host.** Il kernel non usa la libc. Per x86 servono `gcc-multilib`
   e le librerie statiche 32 bit. La toolchain musl serve ai pacchetti, non al kernel.
5. **Hash mancanti dichiarati.** In `sources.lock` i sorgenti skarnet hanno `-` come hash:
   `fetch.sh` stampa il valore trovato e va copiato nel file.

## 14. Problemi previsti

| Problema | Soluzione |
|---|---|
| Build x86 su host x86_64 senza multilib | chroot i686 completo, non `-m32` con la libc dell'host |
| `grub-mkrescue` manca `mtools`/`xorriso` | dipendenze documentate in `docs/05` e controllo all'avvio |
| Squashfs lento su Pentium 4 | gzip su x86, block size 128K |
| ISO > 2 GB e BIOS vecchio | partizione ISO9660 con `-iso-level 3`; Core/Lite restano sotto 1 GB |
| Moduli kernel mancanti in live | initramfs live dedicato con `modprobe` e udev |
| Firma: chiave sul server | la build produce artefatti non firmati; la firma avviene su macchina separata |
| Build non riproducibile per colpa di un pacchetto | `-ffile-prefix-map`, `--sort=name`, patch mirate |
| Spazio disco | 60 GB per 6 build complete con cache; pulizia automatica di `out/` |
