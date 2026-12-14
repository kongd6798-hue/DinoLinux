# 07 — Installer

## 1. Architettura

Un solo motore, due interfacce. Il motore non parla con l'utente: legge un file di risposte.

```
dino-install-gui (yad/GTK3) ─┐
                             ├─> /tmp/dino-install.conf ─> dino-install (motore) ─> log + exit code
dino-install-tui (dialog) ───┘
```

| Pezzo | Linguaggio | Dimensione | Note |
|---|---|---|---|
| Motore | POSIX sh | ~800 righe | comandi: parted, mkfs, mount, tar, grub-install |
| Frontend TUI | sh + dialog | ~400 righe | incluso in tutte le ISO |
| Frontend GUI | sh + yad (GTK3) | ~500 righe | Lite/Desktop, opzionale in Core |

Perché shell: le operazioni sono chiamate a strumenti standard, facili da controllare e registrare.
Un motore in C++ (Calamares) aggiungerebbe 50 MB di dipendenze per poca sicurezza in più.
La sicurezza viene da: controlli, conferma esplicita, log, `set -eu`, e nessun automatismo distruttivo.

Perché yad e non un toolkit proprio: yad è un binario GTK3 di ~200 KB che mostra form e progress.
GTK3 è già presente su Lite/Desktop. Un installer GTK scritto da zero è lavoro inutile.

## 2. Flusso utente

1. **Lingua e regione.** Default: inglese (`en_US.UTF-8`). La schermata
   `installer/screens/language-region.sh` propone lingua, tastiera, paese, formato
   data e ora, e timezone (elenco IANA completo, con ricerca). I valori sono
   rilevati da `LANG`, da `XKBLAYOUT` e da `/etc/localtime`, ma l'utente li
   conferma sempre. Vedi `docs/12-i18n.md` e `installer/lib/region.sh`.
2. **Profilo.** Mostra il profilo dell'ISO (Core/Lite/Desktop). Non si cambia in fase di installazione.
3. **Hardware.** Riepilogo: CPU, RAM, dischi, rete, GPU, firmware (BIOS/UEFI).
4. **Disco.**
   - "Cancella tutto il disco" (default, sicuro per utente inesperto);
   - "Installazione affiancata" (ridimensiona una partizione esistente se lo spazio lo consente);
   - "Manuale" (parted interattivo, per esperti).
5. **Schema.**
   - UEFI: GPT + ESP 300 MB + root.
   - BIOS: MBR + root (o GPT + partizione BIOS Boot 1 MB).
   - Swap: nessuna di default (zram); opzione swap 1-2 GB o file di swap.
6. **Utente.** Nome completo, username, password (doppia conferma), hostname, password di root.
7. **Riepilogo.** Mostra ogni operazione distruttiva con il nome del disco e la dimensione.
   Richiede di digitare `INSTALL` per confermare.
8. **Installazione.** Barre di avanzamento per: partizionamento, formattazione, estrazione rootfs,
   bootloader, configurazione. Log in `/var/log/dino-install.log` e su tty2.
9. **Fine.** Riepilogo, "Riavvia". Espulsione del supporto.

## 3. Dati raccolti

`/tmp/dino-install.conf` (generato dal frontend, letto dal motore):

```
LANG=en_US.UTF-8
KEYBOARD=us
COUNTRY=US
DATE_FORMAT=MM/DD/YYYY
TIME_FORMAT=h:mm AM/PM
PROFILE=lite
DISK=/dev/nvme0n1
SCHEME=erase
FS=ext4
SWAP=none
HOSTNAME=dino-pc
USERNAME=mario
USER_FULLNAME=Mario Rossi
TIMEZONE=Europe/Rome
INSTALL_BOOTLOADER=yes
```

Lingua, tastiera, paese e timezone arrivano da `installer/lib/region.sh`.
`region_write_conf` scrive queste righe; `region_apply <file> <radice>` scrive
`locale.conf`, `vconsole.conf`, `/etc/default/keyboard`, `/etc/localtime` e
`/etc/timezone` anche dentro `/target`.

Le password **non** stanno nel file: il frontend le passa al motore su stdin, o il motore le chiede
con `read -s`. Mai in `/tmp` né nella riga di comando (visibile in `ps`).

## 4. Rilevamento hardware

| Cosa | Come |
|---|---|
| Firmware | `[ -d /sys/firmware/efi ]` |
| Dischi | `/sys/block/*/device`, `lsblk -J` |
| SSD/NVMe | `/sys/block/*/queue/rotational == 0` |
| RAM | `/proc/meminfo` |
| GPU | `lspci -nnk` |
| Rete | `ip link`, `iw dev` |
| Wi-Fi | `iw dev` + `rfkill list` |
| CPU | `/proc/cpuinfo` (flags, lm) |
| Portatile | `/sys/class/power_supply/BAT*` |

Output in `/tmp/hardware.txt`, mostrato all'utente e allegato al log.

## 5. Partizionamento

Regole di sicurezza:
1. Rifiuta dischi con root montata (`/proc/mounts`).
2. Rifiuta dischi in uso come swap o RAID/LVM attivi.
3. Rifiuta dischi rimovibili se c'è un disco fisso disponibile (ma permette esplicitamente).
4. Per "cancella tutto": `wipefs -a`, poi `parted mklabel`.
5. UEFI: formatta solo l'ESP nuova; se esiste un ESP di Windows, **non** formattarlo:
   monta, copia `EFI/DinoLinux`, aggiunge voce con `efibootmgr`, non tocca `EFI/Microsoft`.
6. BIOS dual boot: GRUB rileva Windows con `os-prober` (attivato solo in questo caso).
7. `sync` e `partprobe` dopo ogni operazione; controlla l'esito prima di procedere.

Layout UEFI:

```
/dev/nvme0n1
├── p1  300 MB  FAT32   ESP        /boot/efi   flags: esp,boot
├── p2  512 MB  ext4    /boot                  (opzionale, consigliato con LUKS)
└── p3  resto   ext4    /                      (o LUKS)
```

Layout BIOS:

```
/dev/sda
├── p1  1 MB    (solo GPT)  BIOS boot
├── p2  512 MB  ext4        /boot
└── p3  resto   ext4        /
```

LVM e LUKS: opzione "avanzate". Se attivi, l'installer genera un initramfs busybox con
`cryptsetup`/`lvm` (unico caso in cui il sistema installato ha initramfs).

## 6. Installazione del sistema

1. Formatta e monta i target in `/target`.
2. Estrae `rootfs.tar.zst` (o `unsquashfs` della squashfs) in `/target`.
   Il rootfs contiene già tutti i pacchetti del profilo: nessuna rete richiesta.
3. Copia il kernel in `/target/boot/vmlinuz-<ver>` e i moduli.
4. Genera `/target/etc/fstab` con UUID (`blkid`).
5. Scrive `/etc/hostname`, `/etc/hosts`, `/etc/localtime` (link a zoneinfo), `/etc/default/keyboard`.
6. Crea l'utente: `useradd -m -G wheel,audio,video,input`, `chpasswd` via stdin.
   Imposta la password di root. Nessun utente con password vuota.
7. Bootloader:
   - UEFI: `grub-install --target=x86_64-efi --efi-directory=/boot/efi --bootloader-id=DinoLinux`
     (o `i386-efi` su UEFI 32).
   - BIOS: `grub-install --target=i386-pc /dev/sdX`.
   - `grub-mkconfig -o /boot/grub/grub.cfg`.
8. Initramfs solo se richiesto (LUKS/LVM/RAID).
9. `sync`, smonta in ordine inverso, rimuove `/target`.

## 7. Frontend

### TUI (dialog)

Schermate: benvenuto → tastiera → disco → conferma → utente → riepilogo → progresso → fine.
Funziona su Core senza X. È il frontend di riferimento per i test automatici.

### GUI (yad)

Stesse schermate con form GTK3. Progresso con `yad --progress` alimentato dal motore
(che scrive percentuali su un FIFO). Aspetto: semplice, due colonne, nessuna animazione.
Requisiti RAM: ~40 MB in più, accettabili in live Lite/Desktop.

Motivo per non usare Calamares: 30+ MB di dipendenze Qt/KDE, branding complesso, e meno controllo
sui casi "hardware vecchio". Contro: meno funzioni pronte (crittografia, LVM) → si aggiungono a mano.

## 8. File dell'installer

```
installer/
├── engine/
│   ├── dino-install          # entry point
│   ├── lib/region.sh         # lingua, tastiera, timezone (condiviso)
│   ├── lib/detect.sh
│   ├── lib/partition.sh
│   ├── lib/extract.sh
│   ├── lib/bootloader.sh
│   ├── lib/user.sh
│   └── lib/log.sh
├── screens/
│   └── language-region.sh    # schermata lingua e regione
├── tui/
│   └── dino-install-tui
├── gui/
│   ├── dino-install-gui
│   └── dino-install.glade    # (o definizione yad)
└── tests/
    ├── qemu-test.sh
    └── fixtures/
```

## 9. Problemi previsti

| Problema | Soluzione |
|---|---|
| Utente sbaglia disco | riepilogo con modello, seriale e dimensione; conferma `INSTALL` |
| Disco NVMe con nome inatteso | usare UUID e percorsi da `lsblk -J`, mai `/dev/sda` hardcoded |
| ESP Windows danneggiata | mai formattare ESP esistente; backup del file `EFI/Microsoft` non necessario, ma nessuna scrittura |
| GRUB non installa su UEFI buggato | fallback `efibootmgr` + copia manuale del file `.efi` |
| Installazione interrotta | log dettagliato, nessun `rm -rf` su percorsi non verificati; al riavvio si reinstalla da capo |
| Tastiera sbagliata in live | selettore subito, `loadkeys` prima della password |
| Firmware Wi-Fi mancante in live | `linux-firmware` filtrato deve includere i driver comuni; test su hardware reale |
| Shell installer fragile | `set -eu`, `trap` di pulizia, funzioni piccole, test in QEMU a ogni modifica |
