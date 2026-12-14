# DinoLinux

Distribuzione Linux leggera, costruita da sorgenti, per x86 (32 bit) e x86_64 (64 bit).

Questo repository contiene il **progetto tecnico** e la documentazione di architettura.
Il codice si aggiunge fase per fase, seguendo `docs/09-roadmap.md`.

---

## 1. Principi

1. **Una sola codebase.** Le due architetture condividono ricette, configurazione e servizi.
   Cambiano solo: toolchain, configurazione kernel, profilo di compilazione, nome degli artefatti.
2. **Niente superfluo.** Ogni processo in background deve avere una giustificazione scritta.
3. **Boot misurabile.** Obiettivi: 8 s su SSD moderno, 25 s su disco meccanico del 2006.
4. **RAM bassa.** Core: 40 MB. Lite: 120 MB. Desktop: 450 MB con browser chiuso.
5. **Aggiornamenti sicuri.** Repository firmati, transazioni con rollback.
6. **Manutenzione semplice.** Poche eccezioni, nessuna patch non documentata.

---

## 2. Decisioni principali

| Area | Scelta | Perché |
|---|---|---|
| Bootloader | GRUB 2 | BIOS, UEFI 64, UEFI 32 e ISO ibride con un solo strumento. |
| Kernel | Linux LTS, sorgente upstream | Scrivere un kernel è fuori scala. Vedi §4. |
| Init | s6 + s6-rc | PID 1 piccolo, supervisione reale, dipendenze tra servizi, RAM minima. |
| Device manager | udev (build standalone) | NVMe, USB 3, GPU e hotplug funzionano. `mdev` non basta su desktop. |
| Libc | musl | 600 KB, licenza MIT, avvio rapido, binari statici facili. |
| Compilatore | GCC | Migliore supporto cross per i686, kernel e pacchetti C++. |
| Shell | bash (login) + dash (`/bin/sh`) | Compatibilità interattiva e script veloci. |
| Package manager | `dino-pkg`, scritto in C11 | Un binario statico, nessun runtime da installare. |
| Formato pacchetto | `.dpk` = tar + zstd + `INFO` | Semplice, ispezionabile, firmabile. |
| Filesystem | ext4 (installato), squashfs (live) | Affidabile su hardware vecchio, live a bassa RAM. |
| Rete | ifupdown-ng + dhcpcd + wpa_supplicant | Nessun demone di rete permanente. |
| Desktop | IceWM (Lite), Xfce (Desktop) | 80 MB e 400 MB di RAM, con X11 stabile su GPU vecchie. |
| Installer | Motore shell + frontend TUI (dialog) e GUI (yad/GTK3) | Poco codice, una sola logica. |
| Firma | Ed25519, chiave master offline | Veloce, piccola, verificabile in C. |

---

## 3. Cosa NON costruire da zero

Questa è la correzione più importante al progetto.

| Componente | Verdetto | Motivo |
|---|---|---|
| Kernel | **Non scriverlo.** Usa Linux upstream con configurazione tua. | Un kernel proprio richiede anni, driver per ogni GPU, rete, filesystem. Nessun vantaggio per gli obiettivi. |
| Libc | **Non scriverla.** Usa musl. | musl è già "da zero" rispetto a glibc: piccola, pulita, MIT. |
| Compilatore | **Non scriverlo.** GCC + binutils. | Un compilatore C/C++ proprio è un progetto decennale. |
| Bootloader | **Non scriverlo.** GRUB 2. | Firmware, UEFI, partizionamento e catene di boot sono un campo minato. |
| Init | Scrivi **solo i servizi**; usa s6. | s6 dà supervisione e dipendenze corrette in 1 MB. |
| Package manager | **Scrivilo.** `dino-pkg` è il pezzo originale del sistema. | È il punto in cui una distro si differenzia davvero. |
| Installer | **Scrivilo.** | È piccolo e molto visibile all'utente. |
| Desktop environment | **Non scriverlo.** Configura IceWM e Xfce. | Un DE proprio è 5-10 anni/uomo. |
| Shell | **Non scriverla.** bash + dash. | Nessun valore aggiunto. |

"Da zero" qui significa: **toolchain e rootfs compilati da te, formato pacchetti e strumenti di sistema tuoi**.
Non significa riscrivere ciò che esiste e funziona meglio.

---

## 4. Limiti da accettare subito

1. **musl e driver NVIDIA proprietari non convivono.**
   I driver NVIDIA sono compilati contro glibc. Con musl servono Nouveau (lento su GPU nuove) o Mesa/AMD/Intel.
   Se NVIDIA proprietario è un requisito rigido, il profilo Desktop deve essere **glibc**: due build, doppio test.
   Raccomandazione: musl su tutto, NVIDIA non supportato ufficialmente nella fase 1-6. Vedi `docs/04-desktop.md`.
2. **32 bit e browser moderni.** Mozilla ha ridotto e sta chiudendo le build i686; Chromium su Linux 32 bit non è supportato.
   Su x86 il browser di riferimento è NetSurf, con Firefox ESR i686 solo se le build esistono ancora. Questo limita il profilo Desktop a 32 bit.
3. **1 GB di RAM e web moderno non vanno d'accordo.** Con 1 GB: Core e Lite. Desktop: minimo 2 GB.
4. **Senza systemd mancano logind, timer, cgroup delegation.**
   Conseguenze: sospensione e gestione seat richiedono workaround; niente timer systemd (si usa s6 o cron); i container user-space richiedono configurazione manuale.
5. **Secure Boot** richiede una chiave firmata da Microsoft (shim) o enroll manuale delle chiavi.
   Nella fase 1-5: Secure Boot disattivato. Shim solo in fase 6, se c'è budget.

---

## 5. Struttura della documentazione

| File | Contenuto |
|---|---|
| `docs/01-architettura.md` | Diagramma componenti, flusso di boot, init, rete, shell, FHS, struttura repo |
| `docs/02-toolchain.md` | GCC/Clang, musl/glibc, binutils, kernel config, flag, cross build |
| `docs/03-dino-pkg.md` | Formato `.dpk`, database, risolutore, transazioni, firme, codice C |
| `docs/04-desktop.md` | Profili Core, Lite, Desktop: componenti e budget RAM |
| `docs/05-build-system.md` | Pipeline, script, ricette, ISO, release, riproducibilità |
| `docs/06-hardware.md` | Pentium 4 → Core 2 → Atom, UEFI, NVMe, USB 3, Wi-Fi, GPU |
| `docs/07-installer.md` | Motore di installazione, partizionamento, bootloader, utenti |
| `docs/08-sicurezza.md` | Firma, aggiornamenti, permessi, sandbox, firewall, hardening |
| `docs/09-roadmap.md` | Fasi 1-6: obiettivi, file, ordine, difficoltà, dipendenze |
| `docs/10-rischi.md` | Problemi previsti e soluzioni |
| `docs/11-branding.md` | Identità visiva: logo, colori, temi, integrazione |
| `docs/12-i18n.md` | Traduzioni, 19 lingue, timezone IANA, QA, installer |

---

## 6. Albero del repository (obiettivo finale)

```
DinoLinux/
├── README.md
├── Makefile
├── config/
│   ├── arch/x86.conf
│   ├── arch/x86_64.conf
│   ├── profile/core.conf
│   ├── profile/lite.conf
│   ├── profile/desktop.conf
│   ├── kernel/x86.fragment
│   └── kernel/x86_64.fragment
├── build/
│   ├── fetch.sh
│   ├── toolchain.sh
│   ├── kernel.sh
│   ├── packages.sh
│   ├── rootfs.sh
│   ├── iso.sh
│   ├── release.sh
│   └── lib/common.sh
├── packages/            # una ricetta per pacchetto
│   ├── musl/recipe.sh
│   ├── busybox/recipe.sh
│   └── ...
├── overlay/             # file copiati nel rootfs
│   ├── base/
│   ├── core/
│   ├── lite/
│   └── desktop/
├── pkg/dino-pkg/        # sorgente del package manager
├── installer/           # motore e frontend (lingua e regione: lib/region.sh)
├── i18n/                # catalogo 19 lingue, timezone IANA, QA
├── branding/            # logo, colori, sfondi, temi, mockup
├── scripts/brand/       # generazione SVG e PNG del branding
├── keys/                # chiavi pubbliche
├── docs/
├── sources/             # cache tarball (gitignored)
└── out/                 # artefatti (gitignored)
```

---

## 7. Obiettivi quantitativi

| Metrica | Core | Lite | Desktop |
|---|---|---|---|
| RAM a riposo | ≤ 45 MB | ≤ 130 MB | ≤ 500 MB |
| Processi a riposo | ≤ 25 | ≤ 55 | ≤ 110 |
| Dimensione ISO | ~180 MB | ~450 MB | ~1.4 GB |
| Boot su SSD SATA | ≤ 8 s | ≤ 10 s | ≤ 15 s |
| Boot su HDD 2006 | ≤ 30 s | ≤ 35 s | ≤ 50 s |
| Architetture | x86, x86_64 | x86, x86_64 | x86, x86_64 (x86: solo Firefox ESR) |
