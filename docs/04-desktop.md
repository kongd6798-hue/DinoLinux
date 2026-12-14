# 04 — Desktop e profili

## 1. I tre profili

Un solo albero di pacchetti, tre elenchi. I profili sono file di testo, non build separate del codice.

```
config/profile/core.conf
config/profile/lite.conf
config/profile/desktop.conf
```

Ogni profilo elenca: pacchetti, overlay, servizi s6 abilitati, dimensione ISO attesa.

| | Core | Lite | Desktop |
|---|---|---|---|
| Interfaccia | console | X11 + IceWM | X11 + Xfce |
| RAM a riposo | ≤ 45 MB | ≤ 130 MB | ≤ 500 MB (senza browser) |
| Processi | ≤ 25 | ≤ 55 | ≤ 110 |
| Disco installato | ~700 MB | ~1.6 GB | ~4.5 GB |
| CPU minima | Pentium 4 | Pentium 4 | Core 2 Duo |
| RAM minima | 256 MB | 512 MB | 2 GB (1 GB possibile con zram) |

## 2. DinoLinux Core

Solo terminale. È la base di tutto e il profilo per server, VM e recupero.

Pacchetti principali:

| Categoria | Pacchetti |
|---|---|
| Base | musl, busybox (solo live/initramfs), bash, dash, coreutils, util-linux, shadow, doas |
| Testo | nano, vi, less, grep, sed, gawk, findutils, diffutils |
| Archivio | tar, gzip, xz, zstd, unzip |
| Sistema | s6, s6-rc, udev, e2fsprogs, dosfstools, util-linux (mount, agetty) |
| Rete | ifupdown-ng, dhcpcd, wpa_supplicant, iproute2, curl, ca-certificates, openssh (opzionale) |
| Monitor | htop, procps-ng, lsof, strace |
| Dino | dino-pkg, dino-net, dino-install (TUI) |

Servizi s6 attivi: `udevd`, `getty-tty1..3`, `mount-local`, `sysctl`, `nftables`.
Opzionali: `dhcpcd`, `wpa_supplicant`, `sshd`.

Uso tipico: server minimale, macchina virtuale, ambiente di recupero, base per container.

## 3. DinoLinux Lite

Ambiente grafico leggerissimo per 1 GB di RAM e GPU integrate vecchie.

Scelta del window manager: **IceWM**.

| WM | RAM | Pro | Contro |
|---|---|---|---|
| IceWM | ~15-25 MB | stabile, tema, menu, taskbar, X11 puro | aspetto datato |
| Fluxbox | ~10-20 MB | molto leggero | configurazione scomoda |
| Openbox | ~15-20 MB | pulito, standard | niente pannello incluso |
| i3 | ~20 MB | tiling, produttivo | richiede configurazione, non adatto a tutti |
| Xfce | ~250-400 MB | completo | troppo per 1 GB |

IceWM è la scelta giusta per un profilo "leggero ma usabile da chiunque".

Componenti:

| Funzione | Pacchetto | Note |
|---|---|---|
| Server X | xorg-server | 21.x, con `modesetting`, `intel`, `amdgpu` |
| Input | xf86-input-libinput | hotplug affidabile |
| WM | icewm | tema scuro leggero |
| Terminale | xterm | 2 MB, nessuna dipendenza |
| File manager | pcmanfm | GTK3, ~30 MB RAM |
| Editor | mousepad | GTK3, leggero |
| Immagini | feh | sfondo e viewer |
| PDF | zathura + mupdf | ~40 MB RAM |
| Browser | netsurf | ~40 MB RAM; Firefox ESR i686 opzionale se ancora disponibile |
| Video/audio | mpv + ALSA | niente PulseAudio/PipeWire |
| Rete | dino-net (TUI) + wpa_cli | nessun applet |
| Strumenti | lxrandr, arandr, xinput | schermo e input |

Audio: **ALSA diretto** con `dmix` in `/etc/asound.conf`. PipeWire costa 40-60 MB:
su 1 GB è troppo. Gli app che richiedono PulseAudio usano `apulse` (shim, ~1 MB).

Servizi s6: base + `dhcpcd`, `wpa_supplicant` se configurato, `zram` (RAM < 2 GB).
Nessun display manager: login su tty1, `startx` (Xorg con wrapper setuid) avvia IceWM.

## 4. DinoLinux Desktop

Ambiente completo ma leggero. Scelta: **Xfce 4.20** su X11.

| DE | RAM | Pro | Contro |
|---|---|---|---|
| Xfce | ~250-400 MB | maturo, GTK3, completo, configurabile | non modernissimo |
| LXQt | ~250-350 MB | Qt, leggero | dipendenze Qt, meno curato |
| MATE | ~350-500 MB | classico e stabile | più pesante |
| GNOME/KDE | 800 MB-1.5 GB | completi | esclusi per obiettivo RAM |

Componenti Desktop:

| Funzione | Pacchetto |
|---|---|
| DE | xfce4-session, xfwm4, xfce4-panel, xfdesktop, thunar, xfce4-terminal |
| Utility | mousepad, ristretto, xfce4-screenshooter, xfce4-power-manager, xfce4-settings |
| Display manager | greetd + tuigreet (testuale, ~1 MB) |
| Browser | Firefox ESR (build musl) |
| PDF | zathura + mupdf |
| Video | mpv |
| Audio | PipeWire + WirePlumber solo se RAM ≥ 2 GB; altrimenti ALSA |
| Rete | dino-net; NetworkManager opzionale |
| Stampa | cups (opzionale, non preinstallato) |
| Bluetooth | bluez (opzionale) |
| Font | DejaVu, Liberation, Noto Sans (subset) |
| Tema | Adwaita + icone Papirus (subset) |

Firefox ESR: richiede build dedicata, Rust e mozilla-central. È il pacchetto più costoso del progetto
(2-4 ore di build, 2-3 GB di sorgenti). Alternative: NetSurf (leggero ma incompatibile con molti siti),
Badwolf (WebKitGTK, 150-250 MB RAM). Piano: Firefox ESR dalla fase 4 su x86_64; su x86 il supporto i686
di Mozilla è in chiusura, quindi NetSurf è il browser di riferimento e Firefox è condizionato alla
presenza di build i686 funzionanti.

NVIDIA: **non supportato** con musl (vedi README). Su GPU NVIDIA si usa `nouveau` con Mesa.
Su GPU recenti le prestazioni 3D sono scarse; l'utente è avvisato.

Wayland: non predefinito. Xfce è ancora X11-first e le GPU vecchie non hanno driver Wayland completi.
Possibile sessione Wayland sperimentale in fase 6 con `labwc` (Lite) se richiesto.

## 5. Budget RAM misurato (stima)

| Componente | Core | Lite | Desktop |
|---|---|---|---|
| Kernel + slab | 25 | 30 | 40 |
| s6 + udev | 3 | 3 | 4 |
| Console/getty | 1 | 1 | 1 |
| Xorg | — | 25 | 35 |
| WM/DE | — | 20 | 180 |
| Servizi rete | 0-10 | 0-10 | 0-10 |
| Altro | 5 | 10 | 30 |
| **Totale** | **~40** | **~90-110** | **~300-400** |

Con browser: +500-900 MB (Firefox). Per questo il Desktop dichiara 2 GB minimi.

## 6. Cosa non includere

- LibreOffice (500 MB+ di RAM). Uso: browser o AbiWord/Gnumeric come opzione.
- Java runtime di default.
- Stampanti e scanner driver: pacchetti opzionali.
- Bluetooth su Core e Lite.
- Temi animati, compositing 3D, effetti.
- Display manager pesanti (GDM, SDDM, LightDM) su Lite.

## 7. Immagine live

- Rootfs squashfs read-only + overlay tmpfs.
- Il profilo live è quello dell'ISO (Core, Lite o Desktop): niente scelta a runtime, ISO più piccole.
- `dino-install` è incluso in ogni ISO: si avvia dal terminale (Core) o dal menu (Lite/Desktop).
- RAM richiesta in live: ~150 MB (Core), ~350 MB (Lite), ~800 MB (Desktop).
- Persistenza opzionale: partizione con label `DINO_PERSIST`, montata come overlay superiore.

## 8. Alternative valutate e scartate

| Alternativa | Perché no |
|---|---|
| Wayland + sway su Lite | GPU Intel GMA e vecchie AMD non hanno driver Wayland completi; X11 è più sicuro su hardware 2005-2010 |
| LXDE | poco mantenuto |
| Openbox + tint2 + pcmanfm come "desktop" | più pezzi da integrare, risultato meno coerente di IceWM |
| KDE Plasma | RAM e dipendenze fuori obiettivo |
| GNOME | idem |
| Immagine unica con scelta del profilo al boot | ISO enorme e RAM inutile; la scelta si fa al download |
