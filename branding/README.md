# DinoLinux - identità visiva

Risorse pronte all'uso. Niente dipendenze da servizi online.

```
branding/
├── logo/            logo, marchio, icona, favicon (SVG + PNG)
├── palette/         colori in JSON, CSS e tabella
├── fonts/           font consigliati e regole
├── guidelines/      linee guida d'uso
├── wallpaper/       sfondi dark/light con dinosauro, 1080p, 1440p, 4K
│                    compare/ confronto prima/dopo
├── boot/            tema GRUB e splash di avvio
├── icons/           tema icone di sistema "Dino"
├── gtk/             tema GTK 3 e GTK 4
├── qt/              foglio di stile Qt e profilo qt5ct
├── cursors/         cursori X11 (sorgenti SVG + build)
├── desktop/         pannello e temi per Xfce e IceWM
├── login/           greetd, schermate di accesso, blocco, spegnimento
├── installer/       mockup HTML delle schermate dell'installer
├── web/             CSS di marca per sito e mockup
└── install.sh       copia le risorse dentro un rootfs
```

## Anteprima

`preview.html` mostra logo, palette, icone, sfondi, avvio, tutti i mockup e le
lingue. I mockup leggono i cataloghi in `i18n/`, quindi serve la radice del
repository, non solo `branding/`:

```sh
python -m http.server 8765 --bind 127.0.0.1
# poi apri http://127.0.0.1:8765/branding/preview.html
```

Il selettore in alto cambia la lingua di tutti i mockup (`?lang=it_IT`). Senza
selettore la lingua viene da `navigator.language`, con `en_US` come base.

## Rigenerare

```sh
python scripts/brand/build_assets.py   # SVG (wordmark in tracciati, serve fontTools)
node scripts/brand/render.mjs          # PNG (serve @resvg/resvg-js)
```

`scripts/brand/.cache/` contiene il font Inter scaricato: non va versionato.

## Regola

Ogni asset è leggero: SVG per il desktop, PNG solo dove il programma li richiede
(GRUB, splash, icone raster). Nessun effetto che richieda GPU moderne.
