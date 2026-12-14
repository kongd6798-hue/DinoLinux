# 02 — Toolchain

## 1. Catena scelta

```
binutils 2.4x  →  GCC 14/15 (C, C++)  →  musl 1.2.x  →  linux-headers (LTS)
        ↑                                                        ↑
        └──────────── musl-cross-make (bootstrap) ───────────────┘
```

| Pezzo | Scelta | Versione |
|---|---|---|
| Compilatore | GCC | ultima stabile (14 o 15) |
| Linker | GNU ld (bfd) + `gold` opzionale | da binutils |
| binutils | GNU binutils | ultima stabile |
| Libc | musl | 1.2.x |
| Headers kernel | linux-headers | LTS scelta |
| Libreria C++ | libstdc++ (solo profili con C++) | da GCC |
| Build system | GNU make + script POSIX sh | — |
| Bootstrap | `musl-cross-make` come base, script nostro sopra | — |

## 2. GCC contro Clang

| Criterio | GCC | Clang/LLVM |
|---|---|---|
| Cross i686 + musl | maturo, path noto | funziona, più configurazione |
| Kernel | supporto upstream completo | supporto buono, alcuni driver no |
| C++ (Mesa, Xfce, Qt) | libstdc++ standard | libc++/libstdc++ da gestire |
| Ottimizzazione CPU vecchie | `-march=i686`, `-mtune` testati da 20 anni | buona, meno testata su i686 |
| Messaggi di errore | discreti | migliori |
| Velocità di compilazione | più lenta | migliore |
| Dipendenze di build | nessuna (C) | richiede LLVM anche per C |

**Scelta: GCC.** La leggerezza del sistema finale non cambia: conta il codice generato, non il compilatore.
Clang non offre un vantaggio misurabile su i686 e aggiunge rischio.

## 3. musl contro glibc

| Criterio | musl | glibc |
|---|---|---|
| Dimensione | ~600 KB | ~12 MB |
| Licenza | MIT | LGPL |
| Avvio processo | più veloce | più lento |
| Static linking | semplice e supportato | sconsigliato (NSS, dlopen) |
| Thread local storage | veloce | buono |
| Locale/iconv | limitati | completi |
| NSS (LDAP, mDNS) | assente (plugin) | completo |
| Driver NVIDIA proprietari | **non funzionano** | funzionano |
| Steam, alcuni binari chiusi | spesso no | sì |
| Desktop open source (Xfce, Firefox, Mesa) | funzionano (Alpine lo dimostra) | funzionano |
| Superficie e semplicità del codice | ottima | grande |

**Scelta: musl su tutti i profili.**

Conseguenze da mettere in chiaro:
- I driver NVIDIA proprietari sono fuori supporto. Si usa `nouveau` o si sceglie AMD/Intel.
- Alcuni programmi chiusi (Steam, alcuni giochi, alcuni VPN) non partono. Rimedio parziale: `gcompat` (traduce alcune chiamate glibc) e ambienti chroot.
- `locale` è quasi inesistente: si usa `C.UTF-8`; le traduzioni gettext funzionano, `LC_*` no.
- `iconv` copre UTF-8, ISO-8859-*, UTF-16. Conversioni esotiche mancano.

Se in futuro il profilo Desktop deve supportare NVIDIA proprietario, la soluzione pulita è:
**build Desktop solo su glibc**, con ricette condivise ma toolchain separata. Costo: +1 toolchain, +1 set di pacchetti, doppio test. Non mescolare le due libc nello stesso rootfs.

## 4. Configurazione della toolchain

### 4.1 Componenti

- binutils: `--target=i686-linux-musl`, `--disable-nls`, `--disable-werror`, `--with-sysroot`.
- GCC: `--enable-languages=c,c++`, `--disable-libssp`? no, `--enable-__cxa_atexit`, `--disable-multilib`, `--with-sysroot`, `--enable-default-pie`, `--enable-default-ssp`.
- musl: `--prefix=/usr`, `--syslibdir=/lib`, `--enable-static --enable-shared`.
- libstdc++: necessaria per Xfce (C++), Mesa, Qt. Inclusa dalla fase 4.
- Nessuna dipendenza da Python/Perl per compilare: solo make, sh, awk, sed.

### 4.2 Flag di compilazione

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

Note:
- `-march=i686` esclude SSE. Un Pentium 4 ha SSE2, ma un Pentium III/Celeron o un Geode no.
  Restare su i686 costa poco e allarga il supporto.
- `-march=x86-64` (baseline) e non `x86-64-v2`: i Core 2 Duo non hanno SSE4.2.
- Niente `-march=native`: le ISO devono funzionare altrove.
- Niente LTO di default: riduce la dimensione, ma allunga e complica le build e rompe alcuni pacchetti.
  Si valuta solo per pacchetti grandi e stabili (Mesa, Firefox).
- `-fno-plt` non usato: guadagno minimo, rischio di incompatibilità.
- PIE e SSP attivi: costo RAM/CPU trascurabile, sicurezza reale.
- Strip di default; simboli di debug in pacchetto `-dbg` separato.

### 4.3 Build nativa per architettura

Si compila in un **chroot nativo per architettura**, non in cross-compilazione pura:

| Architettura | Host di build | Come |
|---|---|---|
| x86_64 | x86_64 | chroot x86_64 |
| x86 | x86_64 con IA32 | chroot i686 nativo (nessuna emulazione) |

Motivo: molte build (autotools, Python, Rust) assumono di poter eseguire i propri binari.
La cross-compilazione pura si usa **solo** per bootstrap iniziale e kernel.
Il kernel x86 si compila con GCC `i686-linux-musl` da host x86_64: è supportato e affidabile.

Il chroot si crea con `bwrap` (bubblewrap) o `chroot`:
- monta `sources/` in `/sources` (read-only), `out/` in `/out`, `/proc`, `/dev`, `/sys`;
- nessun accesso alla rete durante la build (i sorgenti sono già scaricati e verificati);
- `SOURCE_DATE_EPOCH` fisso.

## 5. Configurazione kernel

### 5.1 x86 (32 bit)

```
CONFIG_M686=y                 # Pentium Pro / Pentium 4 / Atom 32 bit
CONFIG_X86_PAE=y              # NX bit, RAM > 4 GB
CONFIG_HIGHMEM4G=y
CONFIG_X86_32=y
CONFIG_SMP=y
CONFIG_PREEMPT_VOLUNTARY=y    # meno latenza senza costo eccessivo
CONFIG_HZ_250=y
CONFIG_NO_HZ_IDLE=y
CONFIG_CC_OPTIMIZE_FOR_SIZE=y
CONFIG_MODULE_COMPRESS_XZ=n
CONFIG_MODULE_COMPRESS_GZIP=y # decompressione veloce su Pentium 4
CONFIG_DEBUG_INFO=n
CONFIG_KALLSYMS=y
CONFIG_IKCONFIG=y
CONFIG_IKCONFIG_PROC=y
```

### 5.2 x86_64

Come sopra, più:

```
CONFIG_GENERIC_CPU=y          # compatibile Core 2 e successivi
CONFIG_MODULE_COMPRESS_ZSTD=y
CONFIG_MICROCODE=y
CONFIG_RETPOLINE=y            # mitigazioni Spettro: costo 3-8%, necessarie
```

### 5.3 Cosa disabilitare sempre

- Filesystem non usati (ReiserFS, OCFS2, GFS2, NILFS2, Btrfs opzionale).
- Networking esotico (DECnet, AppleTalk, AX.25, NFC, Bluetooth su Core).
- Debug (KASAN, KMSAN, PROVE_LOCKING), tracing non necessario.
- Supporto per hardware che non esiste più (ISA PnP si può tenere: costa poco).
- Moduli per webcam e TV tuner fuori da `linux-firmware` filtrato.

## 6. Sistema di compilazione dei pacchetti

Scelta: **GNU make + script sh per ricetta**, non CMake come formato della distro (CMake resta
il build system interno dei singoli pacchetti).

`packages/<nome>/recipe.sh`:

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

Il builder:
1. Scarica e verifica `sha256`.
2. Estrae in `/build/<nome>`.
3. Esegue `build` nel chroot.
4. Esegue `package` con `$pkgdir` temporaneo.
5. Genera `INFO`, `FILES`, calcola hash, crea `.dpk` (tar + zstd).
6. Registra il pacchetto nell'indice del repository locale.

Perché non usare `makepkg` di Arch o `abuild` di Alpine: sono legati al loro formato e alle loro
convenzioni. Una ricetta da 30 righe è più semplice e non crea dipendenze.

## 7. Ordine di bootstrap della toolchain

1. Compilatore dell'host (solo per il primo passo).
2. binutils per il target.
3. Header musl + header kernel.
4. GCC fase 1 (C only, senza libstdc++).
5. musl compilata con GCC fase 1.
6. GCC fase 2 (C + C++, con libstdc++) contro musl appena compilata.
7. `busybox` statico per initramfs e live.
8. Toolchain "self-hosted": a questo punto si ricompila tutto dentro il chroot.

`musl-cross-make` automatizza i passi 2-6; il nostro `build/toolchain.sh` lo invoca con
configurazioni fisse e salva il risultato in `out/toolchain/<arch>/`. La toolchain è un
**artefatto cache**: si ricostruisce solo quando cambia versione di GCC/musl/binutils.

## 8. Problemi previsti

| Problema | Effetto | Soluzione |
|---|---|---|
| GCC fase 2 non trova `libstdc++` | build C++ falliscono | compilare libstdc++ nella fase 2, non dopo |
| `crt1.o` mancante | link fallisce | `--with-sysroot` e sysroot musl corretto |
| Pacchetti che usano `__GLIBC__` | comportamenti diversi | patch mirate, niente `#define __GLIBC__` |
| `iconv`/`locale` mancanti | app che localizzano male | usare gettext, accettare `C.UTF-8` |
| Rust richiede glibc per alcuni crate | Firefox | usare target musl, `-C target-feature` esplicito |
| Build non riproducibili | hash diversi | `SOURCE_DATE_EPOCH`, tar deterministico |
| Linker `gold` rimosso in futuro | build rotte | usare `ld.bfd` di default |

## 9. Scelta finale in una riga

**GCC + binutils + musl + make**, build nativa in chroot per architettura, cross solo per bootstrap
e kernel. È la combinazione con il miglior rapporto tra leggerezza, compatibilità e costo di manutenzione.
