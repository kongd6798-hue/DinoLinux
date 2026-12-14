# 09 — Roadmap

Stime per **una persona esperta a tempo pieno**. Con un team di 3-4 persone si dividono per linea
(kernel/build, pacchetti, desktop, installer) ma le dipendenze restano.

| Fase | Durata | Difficoltà | Dipende da |
|---|---|---|---|
| 1. Sistema minimale | 4-6 settimane | 4/5 | — |
| 2. Toolchain | 5-8 settimane | 5/5 | 1 |
| 3. Package manager | 8-10 settimane | 4/5 | 2 |
| 4. Desktop | 8-12 settimane | 4/5 | 2, 3 |
| 5. Installer | 5-8 settimane | 3/5 | 1, 3 |
| 6. Release pubblica | 8-12 settimane + continuo | 4/5 | tutte |

Totale realistico: **10-14 mesi** per una 1.0 pubblica. Le fasi 3 e 4 si possono parallelizzare
in parte; 5 può iniziare appena la 1 è stabile.

---

## Fase 1 — Sistema minimale

**Obiettivo:** un sistema che avvia in QEMU (BIOS e UEFI), ha console, rete e un kernel compilato da te.
Niente pacchetti, niente installer, niente desktop.

### Ordine di sviluppo

1. Repo e Makefile scheletro.
2. `build/lib/common.sh` + `sources.lock` + `fetch.sh`.
3. Kernel x86_64 con config minimale, initramfs busybox, avvio con `rdinit=/bin/sh`.
4. Rootfs minimo a mano: busybox statico + `/etc/inittab` temporaneo (busybox init).
5. s6 + s6-rc: sostituisce busybox init; servizi `mount-local`, `getty`, `udevd`.
6. Rete: dhcpcd + ifupdown-ng, test `ping` e `curl`.
7. Overlay base e `os-release`.
8. Stessa cosa per x86 (kernel 32 bit, chroot i686).
9. ISO ibrida con GRUB (BIOS + UEFI), boot test in QEMU.

### File da creare

```
Makefile
config/version
config/arch/x86.conf
config/arch/x86_64.conf
config/kernel/x86.fragment
config/kernel/x86_64.fragment
sources.lock
build/lib/common.sh
build/fetch.sh
build/kernel.sh
build/rootfs.sh
build/iso.sh
packages/busybox/recipe.sh
packages/linux/recipe.sh
packages/s6/recipe.sh
packages/base-files/recipe.sh
packages/dhcpcd/recipe.sh
overlay/base/etc/os-release
overlay/base/etc/s6/rc/default/contents.d/*
overlay/base/etc/sysctl.d/10-dino.conf
```

### Cartelle

`config/{arch,kernel,profile}`, `build/lib`, `packages/*`, `overlay/base/etc`, `out/`.

### Difficoltà

**4/5.** Il kernel e GRUB sono la parte che rompe di più. L'initramfs con musl statico richiede
attenzione ai path. Il boot UEFI in QEMU (OVMF) va imparato.

### Criteri di uscita

- Boot in QEMU i386 e x86_64, BIOS e UEFI.
- Prompt di login, `dino` utente creato a mano.
- Rete funzionante con DHCP in QEMU.
- ISO < 250 MB.
- Boot ≤ 15 s su QEMU con SSD virtuale.

---

## Fase 2 — Toolchain

**Obiettivo:** GCC + binutils + musl compilati da te, riproducibili, per entrambe le architetture.
Da qui in poi tutti i pacchetti si compilano con la tua toolchain, non con quella dell'host.

### Ordine di sviluppo

1. `musl-cross-make` come riferimento, script proprio che lo invoca.
2. binutils → linux-headers → GCC fase 1 → musl → GCC fase 2 + libstdc++.
3. Test "hello world" C, C++, statico e dinamico, in chroot.
4. Toolchain x86 (i686) sull'host x86_64.
5. `build/packages.sh` con ricette per: coreutils, bash, dash, util-linux, shadow, doas, udev, zlib, openssl, curl, tar, zstd.
6. Build root per architettura, con dipendenze risolte a mano (prima di dino-pkg).
7. Rootfs completo Core per entrambe le architetture.
8. Test: il sistema compila sé stesso (self-hosting) dentro il chroot.

### File da creare

```
build/toolchain.sh
packages/{binutils,gcc,musl,linux-headers,libstdc++}/recipe.sh
packages/{coreutils,bash,dash,util-linux,shadow,doas}/recipe.sh
packages/{zlib,openssl,curl,tar,zstd,xz}/recipe.sh
packages/{e2fsprogs,dosfstools,iproute2,dhcpcd,wpa_supplicant,ca-certificates}/recipe.sh
packages/{s6,s6-rc,execline,skalibs,udev}/recipe.sh
```

### Cartelle

`out/toolchain/{x86,x86_64}/`, `out/repo/{x86,x86_64}/`, `out/buildroots/`.

### Difficoltà

**5/5.** È la fase più tecnica. Errori tipici: sysroot sbagliato, `crt1.o` mancante, libstdc++
compilata contro la libc dell'host, header kernel non installati, `--disable-multilib`.

### Criteri di uscita

- GCC 14/15 e musl 1.2.x ricostruiti dall'host, non presi dal sistema.
- Rootfs Core funzionante su entrambe le architetture.
- `gcc --version` nel sistema installato mostra la toolchain DinoLinux.
- Ricostruzione completa entro 24 h su 8 core.

---

## Fase 3 — Package manager

**Obiettivo:** `dino-pkg` gestisce tutto il software. Il rootfs si costruisce solo con `dino-pkg --root`.

### Ordine di sviluppo

1. Formato `.dpk` + `INFO` + `FILES` + generatore nel build system.
2. Parser/config/repo: lettura indici, download, cache.
3. Database locale e `owners.idx`.
4. `install`/`remove`/`upgrade` senza dipendenze (versione 0.1).
5. Risolutore dipendenze + `provides`/`conflicts`.
6. Transazione con staging e rollback.
7. Firma Ed25519, `index.sig`, `trust`.
8. Trigger (`ldconfig`, `desktop-database`, `icon-cache`).
9. `search`, `info`, `files`, `owns`, `verify`, `clean`, `history`.
10. Migrazione del build system da tar a `dino-pkg`; repository locale generato in `out/repo`.
11. Test di corruzione: indice manomesso, hash errato, disco pieno, transazione interrotta.

### File da creare

```
pkg/dino-pkg/Makefile
pkg/dino-pkg/src/{main,cli,config,repo,index,db,resolve,transaction,archive,verify,http,util}.c
pkg/dino-pkg/tests/{version_test.c,resolve_test.sh,fixtures/*}
build/packages.sh                # riscritto su dino-pkg
build/dino-build                  # wrapper per creare .dpk dalle ricette
keys/repo.pub
```

### Cartelle

`pkg/dino-pkg/{src,tests}`, `keys/`, `out/repo/<arch>/`.

### Difficoltà

**4/5.** Il risolutore è semplice; la parte difficile è la transazione atomica e i casi limite
(conflitti di file, upgrade parziale, permessi, symlink).

### Criteri di uscita

- Installazione di un sistema Core completo solo con `dino-pkg`.
- Upgrade di 50 pacchetti con rollback verificato.
- Indice manomesso rifiutato.
- `dino-pkg` < 1.5 MB statico, nessuna dipendenza runtime oltre musl.
- Tempo di `dino-pkg update`: < 2 s su 3000 pacchetti.

---

## Fase 4 — Desktop

**Obiettivo:** Lite e Desktop avviabili, usabili, con RAM nei budget.

### Ordine di sviluppo

1. Xorg: `xorg-server`, `libinput`, driver video (`modesetting`, `intel`, `amdgpu`, `nouveau`), Mesa.
2. Core: aggiunta di pacchetti console, ISO Core definitiva.
3. IceWM + xterm + pcmanfm + feh + zathura + NetSurf → ISO Lite.
4. Audio ALSA + mpv.
5. Rete TUI `dino-net` + wpa_supplicant.
6. GTK3 + Xfce: session, panel, thunar, terminal, settings → ISO Desktop (senza browser).
7. Firefox ESR con musl: build lunga, patch, test.
8. greetd + tuigreet, sessione Xfce.
9. Temi, font, icone (subset), localizzazione italiana.
10. Misura RAM/processi/boot; ottimizzazione.

### File da creare

```
config/profile/core.conf
config/profile/lite.conf
config/profile/desktop.conf
overlay/lite/etc/X11/xorg.conf.d/10-dino.conf
overlay/lite/home/dino/.icewm/{preferences,menu,startup}
overlay/desktop/etc/xdg/xfce4/...
overlay/desktop/etc/greetd/config.toml
packages/xorg-server/recipe.sh
packages/mesa/recipe.sh
packages/icewm/recipe.sh
packages/xfce4-*/recipe.sh
packages/firefox/recipe.sh
packages/{xterm,pcmanfm,feh,zathura,mpv,netsurf}/recipe.sh
packages/dino-net/recipe.sh        # script + dialog
```

### Cartelle

`overlay/{core,lite,desktop}/`, `packages/xfce4-*`, `packages/firefox/patches/`.

### Difficoltà

**4/5.** Xorg e GPU vecchie richiedono test reali. Firefox su musl è un progetto nel progetto.
Mesa con LLVM è una build da 1-2 ore e molti GB.

### Criteri di uscita

- Lite: ≤ 130 MB RAM a riposo, Wi-Fi da TUI, browser NetSurf funzionante.
- Desktop: ≤ 500 MB RAM, Xfce usabile, Firefox apre 10 siti comuni.
- Boot Lite ≤ 12 s su SSD, ≤ 35 s su HDD 2006.
- Nessuna schermata nera su Intel GMA 950, Radeon HD 4000, nouveau.

---

## Fase 5 — Installer

**Obiettivo:** installazione completa da ISO su disco, BIOS e UEFI, senza terminale (GUI) e con TUI.

### Ordine di sviluppo

1. Motore con config file: partizionamento automatico, estrazione, fstab, utente.
2. Bootloader BIOS + UEFI, incluso dual boot con Windows.
3. TUI con dialog, test in QEMU su 6 scenari.
4. GUI yad, stesse schermate.
5. Casi avanzati: LUKS, LVM, swap file, installazione affiancata.
6. Log, gestione errori, conferma `INSTALL`.
7. Test su hardware reale (disco NVMe, SSD SATA, HDD IDE).
8. Integrazione nell'ISO: voce di menu "Installa DinoLinux".

### File da creare

```
installer/engine/dino-install
installer/engine/lib/{detect,partition,extract,bootloader,user,log}.sh
installer/tui/dino-install-tui
installer/gui/dino-install-gui
installer/tests/qemu-test.sh
overlay/base/usr/share/applications/dino-install.desktop
```

### Difficoltà

**3/5.** Concettualmente semplice, ma le scritture su disco sono irreversibili: serve disciplina
nei controlli. Il partizionamento manuale e il dual boot sono i punti delicati.

### Criteri di uscita

- 6 installazioni automatiche in QEMU (BIOS/UEFI × Core/Lite/Desktop) senza errori.
- Dual boot con Windows 10 su UEFI: Windows ancora avviabile.
- Installer su HDD IDE reale.
- Log completo e nessun dato cancellato fuori dal disco scelto.

---

## Fase 6 — Release pubblica

**Obiettivo:** 1.0 scaricabile, firmata, documentata, aggiornabile.

### Ordine di sviluppo

1. Repository pubblico (server o object storage) con indici firmati.
2. Chiavi: master offline, chiave repo, procedura di rotazione.
3. CI con build dei 6 artefatti, boot test QEMU, pubblicazione su tag.
4. Sito web: download, checksum, istruzioni, note hardware.
5. Documentazione utente: installazione, rete, pacchetti, troubleshooting.
6. Politica di supporto: kernel LTS, 12 mesi per release, aggiornamenti sicurezza mensili.
7. Secure Boot: shim o enroll chiave (opzionale, decidere in base al tempo).
8. Canali: `stable` e `testing`.
9. Bug tracker e processo di segnalazione sicurezza.
10. Prima release 1.0, poi cadenza semestrale.

### File da creare

```
docs/user/install.md
docs/user/network.md
docs/user/packages.md
docs/user/troubleshooting.md
SECURITY.md
CONTRIBUTING.md
build/release.sh
build/ci/{build.yml,qemu-test.sh}
keys/README.md
```

### Difficoltà

**4/5.** Non è codice: è processo, firma, hosting, supporto e comunicazione. La parte tecnica
più rischiosa è Secure Boot.

### Criteri di uscita

- 6 ISO pubblicate, firmate, con checksum.
- Installazione da zero su hardware reale e in VM.
- `dino-pkg update && dino-pkg upgrade` funzionante su una release precedente.
- Almeno 20 tester esterni su hardware diverso.
- Nessuna chiave privata fuori dal supporto offline.

---

## Piano di lavoro consigliato (primo mese)

| Settimana | Attività |
|---|---|
| 1 | Repo, Makefile, fetch, kernel x86_64 con initramfs, boot in QEMU |
| 2 | s6, udev, rete, overlay base, rootfs a mano |
| 3 | GRUB BIOS+UEFI, ISO ibrida, kernel x86, chroot i686 |
| 4 | Consolidamento: script, log, test automatici di boot, documentazione |

Alla fine del mese si deve poter dire: "avvio una ISO in QEMU e ho un sistema con rete".
Se non è vero, non passare alla fase 2.
