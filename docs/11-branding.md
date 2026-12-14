# 11 — Identità visiva

Tutte le risorse sono in `branding/`. Qui solo le regole e i punti di integrazione.

## 1. In una riga

**Ambra fossile su ink, impronta di dinosauro con un nodo digitale, slogan "Evolvi."**

| Elemento | Scelta | File |
|---|---|---|
| Marchio | Impronta a tre dita + nodo quadrato | `branding/logo/dinolinux-mark.svg` |
| Logo principale | Marchio + wordmark Inter in tracciati | `branding/logo/dinolinux-logo.svg` |
| Icona applicazione | Squircle ink, marchio ambra | `branding/logo/dinolinux-icon.svg` |
| Favicon | Marchio semplificato 16-32 px | `branding/logo/favicon.svg` |
| Colori | Ambra, ink, bone, teal | `branding/palette/palette.json` |
| Font | Inter (UI), JetBrains Mono (terminale) | `branding/fonts/fonts.md` |
| Slogan | "Evolvi." / "Leggero per natura." | `branding/guidelines/` |

## 2. Perché è leggero

1. **SVG e CSS, non immagini.** Gli sfondi sono due SVG da 2 KB; i PNG existono
   solo per GRUB, splash e icone raster.
2. **Nessun font nel logo.** Il wordmark è convertito in tracciati: zero dipendenze.
3. **Tema GTK come sovrascrittura di Adwaita.** Un file CSS, non un tema completo
   con centinaia di immagini.
4. **IceWM a soli colori.** Nessuna pixmap: il tema Lite è un file di testo.
5. **Una sola animazione**: la barra di avanzamento del boot. Niente blur, niente
   compositing obbligatorio.

## 2b. Lo sfondo

Una silhouette di sauropode a basso poligono occupa il lato destro, dal 20 al
35% della larghezza, e resta sotto il 15% di copertura: si riconosce senza
competere con icone, pannello e finestre. Colori: solo ambra, ambra scura e
teal della palette, con velature basse. Nessun dente, nessuna posa di attacco,
nessun effetto cartoon.

| Versione | File |
|---|---|
| Dark 1080p / 1440p / 4K | `wallpaper/png/dinolinux-dark-*.png` |
| Light 1080p / 1440p / 4K | `wallpaper/png/dinolinux-light-*.png` |
| Confronto prima/dopo | `wallpaper/compare/index.html`, `compare.png` |

Lo sfondo GRUB usa la stessa SVG scura. Logo, marchio, icona, favicon e palette
non cambiano.

## 3. Integrazione nel sistema

| Punto | File | Come |
|---|---|---|
| GRUB | `build/iso.sh` | Copia `branding/boot/grub/` in `/boot/grub/theme/` e imposta `theme=` |
| Rootfs | `build/rootfs.sh` | Chiama `branding/install.sh <rootfs> <profilo>` |
| os-release | `overlay/base/etc/os-release` | `LOGO=` e `ANSI_COLOR` |
| Desktop | `branding/desktop/xfce/` | Canali xfconf con tema, icone, cursori, sfondo |
| Lite | `branding/desktop/icewm/` | Tema a colori e menu |
| Login | `branding/login/greeter/config.toml` | greetd + tuigreet |
| Installer | `branding/installer/` | Mockup HTML e CSS; il motore shell resta separato |
| Sito | `branding/web/brand.css` | Variabili e componenti |

## 4. Ordine di applicazione

1. Pacchetti (GTK, Qt, font, icone).
2. `branding/install.sh` copia tema, icone, sfondi, GRUB.
3. L'overlay scrive la configurazione utente (`os-release`, xfconf, greetd).
4. `build/iso.sh` mette il tema GRUB nella ISO.

## 5. Cosa manca, e quando arriva

| Pezzo | Fase | Nota |
|---|---|---|
| Cursori compilati | 4 | `branding/cursors/build.sh` richiede `xcursorgen` sul host di build |
| Tema GTK su Xfce reale | 4 | Va provato su Xfce 4.20: alcuni selettori cambiano |
| Icone in più | 4 | Il set copre sistema, pacchetti, rete, energia |
| Sito pubblico | 6 | `branding/web/` è la base, senza framework |
| Schermata di blocco reale | 4 | Oggi è un mockup; il locker dipende da xscreensaver/light-locker |

## 6. Regole rapide

- L'ambra è un accento: massimo 10% della superficie.
- Il logo non si ruota, non si deforma, non si colora fuori palette.
- Sotto 24 px usare il favicon, non il logo completo.
- Ogni nuova schermata usa `branding/web/brand.css`: niente colori scritti a mano.
