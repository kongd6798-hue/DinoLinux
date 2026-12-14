# 01 — Architettura

## 1. Diagramma dei componenti

```
                         +------------------------------------------+
                         |  Firmware: BIOS legacy | UEFI 32/64      |
                         +---------------------+--------------------+
                                               |
                         +---------------------v--------------------+
                         |  GRUB 2                                  |
                         |  - i386-pc (BIOS)                        |
                         |  - x86_64-efi / i386-efi (UEFI)          |
                         |  - ISO ibrida: BIOS + UEFI               |
                         +---------------------+--------------------+
                                               |
                         +---------------------v--------------------+
                         |  Linux kernel LTS                        |
                         |  + moduli + firmware + microcode         |
                         |  + initramfs minimale (solo se serve)    |
                         +---------------------+--------------------+
                                               |
                         +---------------------v--------------------+
                         |  s6 (PID 1) + s6-rc                      |
                         |  database servizi compilata al build     |
                         +--+------+------+------+------+-----------+
                            |      |      |      |      |
                    +-------v-+ +--v---+ +v----+ +v----+ +v---------+
                    | udevd   | | getty| |rete | |nft  | | profilo  |
                    |         | |      | |     | |     | | desktop  |
                    +----+----+ +--+---+ +--+--+ +--+--+ +----+-----+
                         |         |        |       |         |
                         v         v        v       v         v
                    /dev nodes  login   dhcpcd  firewall  greetd/startx
                                        wpa_sup            Xorg -> WM
                                        dino-net
                                               |
                         +---------------------v--------------------+
                         |  dino-pkg  <->  repository HTTP(S)       |
                         |  database locale /var/lib/dino           |
                         +------------------------------------------+
```

Nessun demone di sistema è obbligatorio tranne `s6-svscan`, `s6-rc` e `udevd`.
Tutto il resto è un servizio del profilo, attivabile o disattivabile.

## 2. Flusso di boot

1. Firmware carica GRUB.
2. GRUB legge `/boot/grub/grub.cfg`, mostra il menu (timeout 1 s su Core, 3 s su Desktop).
3. GRUB carica kernel + initramfs.
4. Kernel monta il rootfs:
   - **Senza initramfs** se i driver necessari (NVMe, xHCI, ext4, GPT) sono compilati built-in.
     È il caso predefinito. Root su LUKS/LVM/RAID richiede initramfs.
   - **Con initramfs busybox** solo nei casi sopra.
5. `s6-svscan` avvia `s6-rc-init` con il database compilato in `/etc/s6-rc/compiled`.
6. `s6-rc start default`: monta i filesystem locali, avvia udevd, carica i moduli, avvia i servizi del profilo.
7. Console: `agetty` su tty1-3. Desktop: `greetd` su tty1.

Perché s6 e non systemd:

| Aspetto | s6-rc | systemd |
|---|---|---|
| RAM PID 1 + manager | ~1-2 MB | ~20-40 MB |
| Avvio parallelo | sì | sì |
| Dipendenze | grafo esplicito compilato | unit + transazioni |
| Log | s6-log (file rotanti) | journald |
| Ecosystem | piccolo | enorme, molti pacchetti lo assumono |
| Manutenzione servizi | manuale | dichiarativa |

Rischio reale: molti pacchetti upstream assumono systemd (elogind, dbus-broker, polkit).
Mitigazione: per Lite/Desktop si aggiunge `elogind` **solo se un'applicazione lo richiede**; D-Bus è un servizio normale.

## 3. Kernel e initramfs

- Versione: ultima LTS (6.12 o successiva). Le patch specifiche stanno in `packages/linux/`.
- Configurazione: `config/kernel/x86.fragment`, `config/kernel/x86_64.fragment`, applicati sopra
  la defconfig del kernel.
- Obiettivo: **zero initramfs** sul sistema installato.
  - Built-in: `CONFIG_EXT4_FS=y`, `CONFIG_BLK_DEV_NVME=y`, `CONFIG_USB_XHCI_HCD=y`, `CONFIG_USB_STORAGE=y`,
    `CONFIG_ATA=y`, `CONFIG_SATA_AHCI=y`, `CONFIG_PARTITION_ADVANCED=y`.
  - Moduli: tutto ciò che non serve al boot (suoni, webcam, filesystem secondari, GPU opzionali).
  - Eccezione: root su LUKS/LVM/RAID → l'installer genera un initramfs busybox con `cryptsetup`/`lvm`.
- Firmware: `linux-firmware` filtrato al build. Si includono solo i file dei driver abilitati.
  Riduzione: da ~600 MB a ~80 MB.
- Microcode: incluso come cpio separato, caricato da GRUB.

## 4. Bootloader

Scelta: **GRUB 2**.

| Opzione | Pro | Contro |
|---|---|---|
| GRUB 2 | BIOS+UEFI, ISO ibride, script, crittografia, catene di boot | codice grande, config complessa, tema lento se usato |
| syslinux/isolinux | semplicissimo, ideale su BIOS vecchio | UEFI solo con altro loader, progetto poco attivo |
| Limine | moderno, semplice | meno testato, meno documentazione |
| Bootloader proprio | nessun vantaggio | costo enorme, rischio di brick |

Configurazione:
- BIOS: `i386-pc`, partizione BIOS Boot da 1 MB solo se disco GPT; con MBR nessuna partizione extra.
- UEFI: partizione ESP FAT32 100–300 MB, `/EFI/DinoLinux/grubx64.efi`.
- UEFI 32 bit (Atom Bay Trail, Mac 2006-2007): `i386-efi`, `BOOTIA32.EFI`.
- L'ISO x86_64 contiene sia `BOOTX64.EFI` sia `BOOTIA32.EFI` (i Mac con CPU 64 bit e firmware 32 bit).
- Timeout: 1 s Core, 3 s Desktop. `GRUB_TIMEOUT_STYLE=menu`.

## 5. Gestione servizi (s6)

Struttura:

```
/etc/s6/
├── servicedirs/            # definizioni (s6-svscan)
│   ├── udevd/
│   ├── getty-tty1/
│   ├── dhcpcd/
│   └── ...
├── rc/                     # sorgenti s6-rc
│   ├── default/            # bundle
│   ├── core/
│   ├── lite/
│   └── desktop/
└── s6-rc/compiled/         # generato al build, non a runtime
```

- `/etc/s6/rc` è compilato con `s6-rc-compile` durante la build.
  Il primo boot non compila nulla: avvio più rapido e deterministico.
- Ogni servizio ha `type` (oneshot o longrun), `dependencies`, `up`/`down` opzionali.
- Log: `s6-log` in `/var/log/<servizio>/current`, con limite di dimensione.
- Servizi di base (sempre): `udevd`, `getty-tty1..3`, `mount-local`, `sysctl`, `nftables`.
- Servizi per profilo: `dhcpcd`/`wpa_supplicant` (se rete configurata), `greetd` (Desktop), `zram` (se RAM < 2 GB).

Regola di progetto: **max 3 demoni permanenti** in Core (s6-svscan, udevd, getty) più la rete se attiva.

## 6. Device management

Scelta: **udev** (sorgente systemd, build standalone come fa Alpine), non `mdev`, non `eudev`.

- `eudev` è poco mantenuto.
- `mdev` non gestisce in modo affidabile GPU, input hotplug, NVMe e regole complesse.
- udev costa un processo e pochi MB, ma evita decine di problemi su Desktop.

Regole proprie in `/usr/lib/udev/rules.d/`:
- permessi `audio`, `video`, `input` per il gruppo corrispondente;
- `i915`, `amdgpu`, `nouveau` senza modprobe automatico su Core;
- scheduler I/O `mq-deadline` su HDD, `none` su NVMe/SSD (regola udev).

## 7. Filesystem standard

FHS 3.0 con **usrmerge**: `/bin`, `/sbin`, `/lib` sono symlink a `/usr/...`.

```
/
├── boot/            kernel, grub, microcode
├── dev/             devtmpfs
├── etc/
│   ├── dino/
│   │   ├── repos.d/         core.conf, extra.conf
│   │   ├── keys/            chiavi pubbliche
│   │   ├── profile            "core" | "lite" | "desktop"
│   │   └── dino-pkg.conf
│   ├── s6/
│   ├── network/interfaces
│   ├── doas.conf
│   └── ...
├── home/
├── mnt/  media/  opt/  srv/
├── proc/  sys/  run/
├── usr/
│   ├── bin/  sbin/  lib/  share/  include/  src/
├── var/
│   ├── cache/dino/pkg/
│   ├── lib/dino/db/
│   ├── log/
│   └── tmp/
└── tmp/
```

Scelte:
- `/usr/lib/dino/` per helper interni (trigger, hook, script di rete).
- `/etc/dino/` per la configurazione della distro, separata da `/etc` dei pacchetti.
- Niente `/usr/local` popolato: resta vuoto per l'amministratore.
- `/var/lib/dino/db` è il database di `dino-pkg` (dettagli in `03-dino-pkg.md`).

Mount consigliati (`/etc/fstab` generato dall'installer):
- `/` ext4 `noatime`
- `/tmp` tmpfs `nosuid,nodev,noexec` (max 25% RAM, ma ≥ 64 MB)
- `/home` ext4 `nosuid,nodev` (no `noexec`: alcuni programmi lo richiedono)
- swap: nessuna partizione di default; `zram` al 40% della RAM (max 1 GB).
  Partizione swap solo per ibernazione o RAM < 512 MB.

## 8. Utenti e permessi

- `root` con password impostata dall'installer.
- Un utente primario, gruppo primario omonimo, membri di `wheel`.
- Gruppi: `wheel`, `audio`, `video`, `input`, `plugdev` (solo se serve), `network`.
- `doas` al posto di `sudo`: binario di ~10 KB, config `/etc/doas.conf` con `permit persist :wheel`.
- Nessun PAM: `login` da shadow compilato `--without-pam`, `sshd` senza PAM.
  Questo riduce dipendenze e superficie d'attacco, come su Alpine.
- Password: SHA-512 in `/etc/shadow`. Nessun account con password vuota.
- `umask 022`. `/etc/skel` minimale.

## 9. Rete

Scelta: **ifupdown-ng + dhcpcd + wpa_supplicant**, nessun NetworkManager.

| Funzione | Strumento |
|---|---|
| Configurazione interfacce | `/etc/network/interfaces` (ifupdown-ng) |
| DHCP | `dhcpcd` (avviato dall'interfaccia, si ferma se non serve) |
| Wi-Fi | `wpa_supplicant` + `wpa_cli` |
| DNS | `/etc/resolv.conf` scritto da dhcpcd, oppure `unbound` opzionale |
| TUI Wi-Fi | `dino-net` (dialog, 150 righe di shell) |
| GUI Wi-Fi | assente di default; opzione NetworkManager su Desktop |

Perché non NetworkManager: ~30 MB RAM, 4 demoni, dipendenze D-Bus/polkit.
Costo: niente applet grafico di rete; l'utente usa `dino-net` o `wpa_cli`.

Configurazione di esempio:

```
# /etc/network/interfaces
auto lo
iface lo inet loopback

auto eth0
iface eth0 inet dhcp
```

Per il Wi-Fi, `dino-net` scrive `/etc/wpa_supplicant/wpa_supplicant.conf` e avvia il servizio s6.
Il profilo Desktop può installare `network-manager` come pacchetto opzionale, con `nm-applet`.

## 10. Shell

- `/bin/sh` → `dash`: piccola, veloce, POSIX. Tutti gli script di sistema la usano.
- Shell di login e interattiva: `bash` 5.x con `/etc/bash.bashrc` minimale.
  Motivo: completamento, storia, compatibilità con script degli utenti.
- `Core` include: `bash`, `dash`, `coreutils`, `util-linux`, `findutils`, `grep`, `sed`, `gawk`,
  `tar`, `gzip`, `xz`, `zstd`, `less`, `nano`, `vi` (busybox), `htop`, `tmux`, `links`, `git`, `ca-certificates`.
- Niente `busybox` nel sistema installato: solo nell'initramfs e nell'immagine live.
  Motivo: applet con comportamenti diversi da coreutils confondono e rompono script.

## 11. Struttura del repository

```
DinoLinux/
├── Makefile                 # orchestrazione: make x86-core, make x86_64-desktop...
├── config/
│   ├── arch/
│   │   ├── x86.conf         # target i686-linux-musl, kernel config, compressione
│   │   └── x86_64.conf
│   ├── profile/
│   │   ├── core.conf        # elenco pacchetti + overlay
│   │   ├── lite.conf
│   │   └── desktop.conf
│   └── kernel/
├── build/
│   ├── lib/common.sh        # log, die, fetch, verifica sha256, chroot helper
│   ├── fetch.sh
│   ├── toolchain.sh
│   ├── kernel.sh
│   ├── packages.sh
│   ├── rootfs.sh
│   ├── iso.sh
│   └── release.sh
├── packages/
│   └── <nome>/
│       ├── recipe.sh        # fetch, build, install, files
│       ├── patches/
│       └── files/           # file di configurazione del pacchetto
├── overlay/
│   ├── base/etc/...         # comune a tutti i profili
│   ├── core/
│   ├── lite/
│   └── desktop/
├── pkg/
│   └── dino-pkg/
├── installer/
│   ├── engine/
│   ├── tui/
│   └── gui/
├── keys/
├── docs/
├── sources/                 # cache, gitignored
└── out/
    ├── x86/{core,lite,desktop}/
    └── x86_64/{core,lite,desktop}/
```

Regola: **nessun file specifico di un'architettura fuori da `config/arch` e `packages/*/patches`**.
Se serve un `#ifdef`, la differenza non è architetturale.

## 12. Compatibilità 32 bit / 64 bit

| Elemento | x86 | x86_64 |
|---|---|---|
| Target utente | `i686-linux-musl` | `x86_64-linux-musl` |
| CPU minima | Pentium Pro / Pentium 4 | Core 2 Duo / K8 |
| Kernel | 32 bit, PAE, `CONFIG_M686` | 64 bit, `CONFIG_GENERIC_CPU` |
| UEFI | 32 bit (`i386-efi`) + 32 bit kernel | 64 bit + 32 bit EFI per Mac |
| Squashfs | gzip (decompressione più veloce su P4) | zstd |
| Pacchetti | `.dpk` arch `x86` | `.dpk` arch `x86_64` |

Il codice condiviso è il 100% dei sorgenti e delle ricette. La build x86 usa un chroot i686
sullo stesso host x86_64 (il kernel Linux emula IA32 nativamente), quindi non serve emulazione.
