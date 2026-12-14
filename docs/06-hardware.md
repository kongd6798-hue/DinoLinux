# 06 — Hardware

## 1. Obiettivi

| Macchina | Anno | Architettura | Profilo | RAM |
|---|---|---|---|---|
| Pentium 4 | 2000-2008 | x86 | Core, Lite | 512 MB - 2 GB |
| Core 2 Duo | 2006-2011 | x86_64 | Lite, Desktop | 1-4 GB |
| Atom N270 / D410 | 2008-2012 | x86 (PAE) | Core, Lite | 1-2 GB |
| Atom Bay Trail | 2013-2016 | x86_64 con UEFI 32 | Lite | 2 GB |
| PC moderno | 2020+ | x86_64 | Desktop | 8 GB+ |

## 2. Hardware vecchio: ottimizzazioni

### 2.1 Compilazione

| Ottimizzazione | Effetto | Costo |
|---|---|---|
| `-march=i686` senza SSE | funziona su Pentium III, Celeron, Geode | nessuno |
| `-O2` e non `-O3` | codice più piccolo, meno cache miss | nessuno |
| `-Os` per i pacchetti di sistema più grandi | meno RAM e I/O | ~2-5% CPU |
| niente LTO | build più semplici | binari 3-8% più grandi |
| strip + `-g0` | meno spazio su disco | debug assente (pacchetti `-dbg` separati) |
| `-fno-asynchronous-unwind-tables` su C | binari più piccoli | backtrace C limitati |

Nessuna build "per CPU": una ISO per architettura, non una per modello. Il guadagno di `-mtune=pentium4`
sarebbe 1-2% e costerebbe il doppio dei test.

### 2.2 Kernel

- `CONFIG_M686`, `CONFIG_X86_PAE` (NX bit), `CONFIG_HIGHMEM4G`.
- `CONFIG_HZ_250`, `CONFIG_NO_HZ_IDLE`: meno wakeup a riposo.
- `CONFIG_PREEMPT_VOLUNTARY`: buona reattività senza il costo di `PREEMPT`.
- Moduli compressi con **gzip**: su Pentium 4 xz decompressa lentamente.
- `CONFIG_CC_OPTIMIZE_FOR_SIZE=y` per il kernel x86.
- Niente debug, niente tracing, niente KASAN.
- Driver di storage built-in (`ata_piix`, `ahci`, `ext4`) → nessun initramfs.

### 2.3 Boot

- GRUB timeout 1 s, menu nascosto con `SHIFT` per mostrarlo.
- Kernel `quiet loglevel=3`, console in framebuffer (`vga=791` solo se serve; meglio `nomodeset` come opzione di recupero).
- udev con `udev.children-max` basso e `--debug` disattivato.
- s6 avvia i servizi in parallelo; ogni servizio che non serve al boot è `oneshot` o assente.
- Niente `systemd-udev-settle`. Se un dispositivo è lento, si usa `wait-for` mirato.

### 2.4 Memoria

Configurazione `/etc/sysctl.d/10-dino-lowmem.conf`:

```
vm.swappiness = 100          # con zram: sposta pagine fredde in RAM compressa
vm.vfs_cache_pressure = 50
vm.dirty_ratio = 10
vm.dirty_background_ratio = 3
kernel.nmi_watchdog = 0
```

zram (`/etc/s6/.../zram`):
- dimensione 40% della RAM, massimo 1 GB;
- algoritmo `lzo-rle` (più veloce di zstd su CPU vecchie);
- swap su zram attivo subito;
- nessuna partizione swap su disco di default (usura e lentezza).

Effetto su 1 GB: circa 300-400 MB di memoria "extra" compressa, sufficienti per Lite con browser leggero.

### 2.5 Disco

- ext4 con `noatime`, journal standard (non `data=writeback`: rischio troppo alto).
- `commit=60` per ridurre le scritture (accetta di perdere 60 s in caso di crash).
- scheduler `mq-deadline` su HDD (regola udev).
- `fstrim` periodico solo su SSD, via servizio s6 settimanale (`snooze` o `s6` timer).

### 2.6 Grafica vecchia

- Intel GMA 950/965: driver `intel` (DDX) o `modesetting`; 3D via Mesa `i915` con `LIBGL_ALWAYS_SOFTWARE=1`
  se le prestazioni sono pessime.
- ATI Radeon Xpress/HD 2000-4000: `radeon` + Mesa. `amdgpu` solo da GCN 1.0 in su.
- NVIDIA GeForce 6/7/8: `nouveau`. Prestazioni 3D limitate; va detto all'utente.
- Compositing disattivato su Lite (IceWM non lo usa).
- Frame buffer console con font `ter-v16n` per leggibilità su 1024x768.

### 2.7 Cosa non fare

- Non disattivare le mitigazioni Spectre/Meltdown per guadagnare prestazioni: su hardware condiviso è irresponsabile.
  Su macchine single-user molto vecchie l'utente può farlo con un parametro kernel documentato (`mitigations=off`).
- Non usare `prelink`: deprecato e fragile.
- Non compilare il kernel con `-O3`.
- Non usare Btrfs su HDD vecchi: CoW e compressione aumentano latenza e RAM.

## 3. Hardware moderno

### 3.1 UEFI e Secure Boot

- GRUB `x86_64-efi`, ESP FAT32.
- Secure Boot:
  - Fase 1-5: **disattivato**. L'installer avvisa e spiega come disattivarlo.
  - Fase 6: shim firmato Microsoft + chiave MOK, oppure enroll manuale della nostra chiave.
    Il primo richiede un processo con Microsoft (settimane/mesi); il secondo è fattibile subito
    ma l'utente deve enrollare la chiave al primo boot.
- Firmware bug (Alienware, alcuni Lenovo): GRUB può richiedere `--no-nvram` o `efibootmgr -c`.
  L'installer prova GRUB e, se fallisce, usa `efibootmgr` direttamente.

### 3.2 NVMe e SSD

- `CONFIG_BLK_DEV_NVME=y` built-in.
- Scheduler `none` (multiqueue) via udev.
- `discard` non nei mount options: si usa `fstrim` periodico (meno impatto).
- Hibernation non supportata di default (richiede swap ≥ RAM e initramfs con resume).

### 3.3 USB 3

- `CONFIG_USB_XHCI_HCD=y`, `CONFIG_USB_STORAGE=y`, `CONFIG_USB_UAS=y`.
- Alimentazione: `usbcore.autosuspend=-1` su Desktop se mouse/tastiere si disconnettono.
- Live USB: la ISO è ibrida, scrivibile con `dd`. Avvio da USB 2 e 3.

### 3.4 Wi-Fi moderno

- Driver: `iwlwifi` (Intel), `ath10k`/`ath11k`/`ath12k` (Qualcomm), `rtw88`/`rtw89` (Realtek),
  `mt76` (MediaTek), `brcmfmac` (Broadcom).
- Firmware in `linux-firmware`, filtrato. `regulatory.db` incluso.
- `wpa_supplicant` 2.11 con `nl80211`.
- Wi-Fi 6/6E: funziona se il kernel e il firmware la supportano. Wi-Fi 7: solo kernel recenti.
- `iwd` come alternativa a wpa_supplicant: più moderno ma più RAM. Non default.

### 3.5 GPU

| GPU | Driver kernel | Userspace | Note |
|---|---|---|---|
| Intel integrata (HD, Iris, Arc) | `i915` / `xe` | Mesa | buon supporto |
| AMD (GCN, RDNA) | `amdgpu` | Mesa RADV | ottimo supporto open |
| NVIDIA (nouveau) | `nouveau` | Mesa NVK (nuovo) o nv50 | 3D limitato |
| NVIDIA proprietario | `nvidia` | driver closed | **non con musl** |

Vulkan: `vulkan-radeon`, `vulkan-intel`, `vulkan-nouveau` (sperimentale). Su Lite non necessario.
VA-API per decodifica video: `intel-media-driver` o `mesa-va` (radeonsi). Su Pentium 4 non serve.

### 3.6 Altro hardware moderno

- Bluetooth: `bluez` opzionale, non preinstallato.
- Audio moderna: PipeWire su Desktop con RAM ≥ 2 GB; ALSA altrove.
- Stampa: CUPS opzionale.
- Lettore impronte: `fprintd` opzionale, non default.
- Thunderbolt: driver kernel, nessun demone.

## 4. Matrice di supporto

| Componente | x86 | x86_64 | Note |
|---|---|---|---|
| BIOS legacy | sì | sì | |
| UEFI 64 | no | sì | una ISO x86 non avvia su UEFI 64 senza CSM |
| UEFI 32 | sì | sì (con `BOOTIA32.EFI`) | Atom, Mac 2006-2007 |
| NVMe | sì | sì | |
| USB 3 | sì | sì | |
| Wi-Fi | sì | sì | dipende dal firmware |
| Intel/AMD GPU | sì | sì | |
| NVIDIA proprietario | no | no | solo nouveau |
| Secure Boot | no (fase 1-5) | no (fase 1-5) | |

**Attenzione:** una ISO x86 (32 bit) non è avviabile su un PC UEFI 64-bit senza CSM.
È un limite del firmware, non della distro. L'utente deve scegliere la ISO x86_64.

## 5. Test hardware minimo prima di una release

1. QEMU i386 con 512 MB RAM, disco IDE.
2. QEMU x86_64 con 1 GB RAM, disco SATA.
3. QEMU x86_64 con 4 GB, NVMe, UEFI (OVMF).
4. Macchina reale Pentium 4 (o Pentium III) con 1 GB: boot, rete, `dino-pkg`.
5. Core 2 Duo reale: Desktop, browser, audio.
6. Portatile Atom Bay Trail: UEFI 32, Wi-Fi, sospensione (o limite documentato).
7. PC moderno: NVMe, USB 3, Wi-Fi 6, GPU Intel/AMD.

Senza almeno i punti 4, 5 e 6 il supporto "hardware vecchio" è una dichiarazione, non un fatto.
