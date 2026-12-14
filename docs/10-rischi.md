# 10 — Problemi previsti e soluzioni

## 1. Rischi tecnici

| # | Problema | Probabilità | Impatto | Soluzione |
|---|---|---|---|---|
| 1 | Kernel configurato male: panic "VFS: Unable to mount root" | Alta | Alto | Driver storage ed ext4 built-in; test in QEMU dopo ogni modifica; `root=` da UUID |
| 2 | Initramfs mancante per LUKS/LVM | Media | Alto | L'installer rileva il caso e genera initramfs con busybox + cryptsetup |
| 3 | GRUB non installa su UEFI | Media | Alto | Fallback `efibootmgr`, copia manuale `.efi`, controllo ESP FAT32 |
| 4 | UEFI 32 bit non riconosciuto | Media | Medio | `BOOTIA32.EFI` in entrambe le ISO; GRUB `i386-efi` |
| 5 | ISO x86 non avvia su UEFI 64 | Certa | Medio | Documentato: serve x86_64 su quei PC, o CSM |
| 6 | Toolchain non self-hosting | Media | Alto | Test "hello world" C/C++ in chroot; build di GCC fase 2 contro musl appena compilata |
| 7 | libstdc++ compilata contro la libc dell'host | Media | Alto | Sysroot esplicito, `--with-sysroot`, controllo `ldd` dei binari |
| 8 | Pacchetti C++ non linkano | Media | Medio | `-L$SYSROOT/usr/lib`, `-Wl,-rpath-link`; test con Xfce presto |
| 9 | Firefox non compila con musl | Media | Alto | Seguire le patch Alpine; in caso di blocco usare NetSurf/Badwolf per la 1.0 |
| 10 | Mesa/LLVM build enorme o rotta su i686 | Media | Alto | Mesa con `-Dgallium-drivers=auto -Dllvm=disabled`? No: LLVM serve per radeonsi. Valutare Mesa senza LLVM su x86 (softpipe/llvmpipe minimale) |
| 11 | NVIDIA proprietario non funziona con musl | Certa | Medio | Documentato; `nouveau` di default; alternativa glibc per Desktop in futuro |
| 12 | Xorg non parte su GPU vecchie | Media | Alto | Driver `intel`/`radeon`/`nouveau`, `modesetting`, test su hardware reale; opzione `nomodeset` |
| 13 | Wi-Fi firmware mancante in live | Alta | Medio | `linux-firmware` filtrato con i driver comuni; test su 5 schede reali |
| 14 | Squashfs lento su Pentium 4 | Media | Medio | gzip su x86, block 128K; zram per la cache |
| 15 | RAM insufficiente in live Desktop | Alta | Medio | Requisito 2 GB dichiarato; Core/Lite per 1 GB |
| 16 | Boot lento per udev/servizi | Media | Medio | s6-rc compilato al build, parallelism, servizi minimi, GRUB timeout 1 s |
| 17 | `dino-pkg` corrompe il sistema su interruzione | Media | Alto | Staging + rename, backup, transazione, test di crash (kill -9 durante commit) |
| 18 | Conflitto di file tra pacchetti | Alta | Medio | Check esplicito prima del commit; elenco e scelta |
| 19 | Repo lento o offline | Media | Medio | Cache locale, mirror, download riprendibile, timeout chiari |
| 20 | Build non riproducibile | Media | Basso | `SOURCE_DATE_EPOCH`, tar deterministico, `-ffile-prefix-map` |
| 21 | Disco pieno in build | Media | Basso | Controllo spazio, pulizia `out/build`, 60 GB raccomandati |
| 22 | Installer cancella il disco sbagliato | Bassa | Critico | Conferma `INSTALL`, riepilogo con seriale, test su VM, nessun automatismo |
| 23 | Installer rompe l'ESP di Windows | Bassa | Critico | Mai formattare ESP esistente; aggiungere solo voce e file |
| 24 | Chiave di firma compromessa | Bassa | Critico | Master offline, chiave repo separata, rotazione, `trust` firmato |
| 25 | Pacchetto malevolo eseguito come root | Bassa | Alto | Niente script di maintainer; trigger whitelisted; repo firmato |
| 26 | Aggiornamento parziale | Media | Alto | Transazione unica, niente upgrade a metà, `dino-pkg verify` |
| 27 | Senza systemd alcune app non funzionano | Alta | Medio | `elogind` opzionale; test; documentare i limiti |
| 28 | Sospensione/ibernazione assenti o instabili | Alta | Basso | Documentato; supporto base via `pm-utils` o script; non promettere |
| 29 | 32 bit: browser e software moderno mancanti | Certa | Medio | NetSurf di default; Firefox ESR i686 solo se ancora disponibile; Desktop 32 bit limitato e dichiarato |
| 30 | Secure Boot blocca l'avvio | Certa (fase 1-5) | Medio | Istruzioni per disattivarlo; shim solo in fase 6 |
| 31 | Manutenzione a lungo termine | Alta | Alto | Poche eccezioni, LTS, CI, documentazione delle patch; 12 mesi per release |
| 32 | Team troppo piccolo | Alta | Alto | Scope ridotto: Core/Lite prima, Desktop dopo, niente DE proprio |

## 2. Scelte sbagliate da evitare

| Scelta tentante | Perché è sbagliata | Cosa fare |
|---|---|---|
| Scrivere un kernel proprio | anni di lavoro, nessun driver, nessun vantaggio | Linux LTS configurato |
| Scrivere una libc | idem; musl è già piccola e MIT | musl |
| Scrivere un bootloader | firmware e UEFI sono un incubo | GRUB 2 |
| Usare systemd "tanto è standard" | contraddice gli obiettivi RAM/processi | s6-rc |
| Usare NetworkManager su Core | 30 MB e 4 demoni per un DHCP | ifupdown-ng + dhcpcd |
| Package manager in shell | niente transazioni, hash, concorrenza | C11 + libarchive |
| Firmare solo i pacchetti | replay e downgrade possibili | firmare l'indice |
| Un'unica ISO con tutti i profili | 3 GB, RAM sprecata | 3 profili × 2 architetture |
| Wayland ovunque | GPU 2005-2010 senza driver completi | X11 di default, Wayland sperimentale |
| Compilare con `-march=native` | ISO non portable | `i686` e `x86-64` baseline |
| Supportare ogni CPU dal 1995 | test impossibili | Pentium 4+ su x86, Core 2+ su x86_64 |
| glibc "per compatibilità" | +12 MB, avvio più lento, contraddice lo scopo | musl, con eccezione Desktop solo se indispensabile |
| Installer con Calamares | 30+ MB di dipendenze Qt | motore sh + yad |
| Desktop environment proprio | 5-10 anni/uomo | Xfce/IceWM configurati |

## 3. Decisioni aperte (da prendere entro la fase indicata)

| Decisione | Entro | Default se non si decide |
|---|---|---|
| Desktop su glibc per NVIDIA | Fase 4 | No: musl, NVIDIA non supportato |
| Secure Boot con shim | Fase 6 | No: istruzioni per disattivarlo |
| PipeWire su Desktop | Fase 4 | Solo se RAM ≥ 2 GB; altrimenti ALSA |
| Btrfs come opzione | Fase 5 | No: ext4 default, Btrfs solo su richiesta |
| Wayland su Lite | Fase 6 | No: X11 |
| Firefox o NetSurf come browser default | Fase 4 | Firefox ESR se la build riesce, altrimenti NetSurf |
| Repository hosting | Fase 3 | Object storage + CDN, indici firmati |
| Cadenza release | Fase 6 | Semestrale, supporto 12 mesi |
