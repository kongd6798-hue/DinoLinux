# Linee guida DinoLinux

## 1. Slogan

- **Principale: "Evolvi."**
- Secondario: "Leggero per natura."
- Descrittivo (una riga): "Linux essenziale, per hardware di ieri e di oggi."

Uso: "Evolvi." va in maiuscolo solo l'iniziale, con il punto. Non si traduce.
Accanto al logo solo nella versione grande (poster, sito, schermata di avvio).

## 2. Il marchio

Un'impronta di dinosauro a tre dita, con un nodo quadrato sopra il dito centrale.
Significato: fossile (robustezza, tempo lungo) + nodo (digitale, rete, pacchetti).

- Il marchio da solo è il "logo compatto".
- Con il wordmark "DinoLinux" è il "logo principale".
- Il nodo è sempre ambra, tranne nella versione monocromatica.

## 3. Spazio libero e dimensioni minime

- Spazio libero attorno: almeno 1/4 dell'altezza del marchio su ogni lato.
- Logo orizzontale: larghezza minima 96 px (stampa 28 mm).
- Marchio: lato minimo 16 px. Sotto 24 px usare `favicon.svg`.
- Icona applicazione: 32 px minimo.
- Non ruotare, non deformare, non cambiare le proporzioni tra marchio e testo.

## 4. Versioni

| File | Quando |
|---|---|
| `dinolinux-logo.svg` | fondi chiari (Ink su Bone) |
| `dinolinux-logo-dark.svg` | fondi scuri (Bone su Ink) |
| `dinolinux-logo-mono.svg` | una sola tinta, stampa, incisione |
| `dinolinux-mark.svg` | spazi quadrati, pannelli, avatar |
| `dinolinux-icon.svg` | launcher, .desktop, pacchetti |
| `favicon.svg` | 16-32 px, sito e schede |

## 5. Colore

Palette in `branding/palette/`. Regola: l'ambra è accento (massimo 10%
della superficie), l'inchiostro è la base, il teal è la seconda voce.
Mai ambra su bone per il testo.

## 6. Tipografia

Inter per l'interfaccia, JetBrains Mono per terminale e log. Vedi
`branding/fonts/fonts.md`.

## 7. Movimento

- Durata 120-200 ms, `ease-out`.
- Solo opacità e trasformazioni: niente blur, niente ombre grandi.
- Il boot non anima nulla oltre una barra: su un Pentium 4 un'animazione
  costa più di quanto valga.
- Rispettare "riduci animazioni" quando il sistema lo espone.

## 8. Icone

Griglia 24×24, tratto 1.75, estremità arrotondate, due toni (ambra + neutro).
Nessun dettaglio sotto 1.5 px. Vedi `branding/icons/`.

## 9. Cosa non fare

1. Non usare il logo come sfondo a piena opacità: massimo 8%.
2. Non aggiungere ombre nette o contorni spessi.
3. Non mettere il wordmark su foto o textures senza pannello di contrasto.
4. Non inventare nuovi colori fuori dalla palette.
5. Non usare il marchio per indicare approvazione di terzi.
6. Non tradurre "DinoLinux" e non spezzarlo in "Dino Linux" nel logo.

## 10. Applicazioni

| Dove | File |
|---|---|
| GRUB | `branding/boot/grub/theme.txt` |
| Splash | `branding/boot/splash/` |
| Desktop | `branding/wallpaper/` |
| Icone | `branding/icons/Dino/` |
| GTK / Qt | `branding/gtk/`, `branding/qt/` |
| Login | `branding/login/` |
| Installer | `branding/installer/mockups/` |
| Sito | `branding/web/brand.css` |
