# Font

| Ruolo | Font | Licenza | Peso | Perché |
|---|---|---|---|---|
| Interfaccia | **Inter** | OFL 1.1 | 400, 500, 600 | Leggibile a 11 px, forme aperte, ottima resa senza antialiasing aggressivo |
| Terminale e codice | **JetBrains Mono** | OFL 1.1 | 400, 700 | Caratteri distinguibili (0/O, 1/l/I), altezza x generosa |
| Fallback | DejaVu Sans / DejaVu Sans Mono | libera | — | Già presente su quasi ogni sistema X11 |

## Perché non altri font

- Inter è variabile: un solo file copre i pesi. Il pacchetto `inter-font` pesa ~1.2 MB
  con i soli pesi necessari.
- JetBrains Mono sostituisce il monospace di sistema solo nel terminale: nessun
  costo per il resto dell'interfaccia.
- Core non installa font: usa la console del kernel e, se presente, il font del
  firmware. Nessun byte in più.

## Regole d'uso

1. Inter per tutto: titoli, etichette, menu, installer.
2. JetBrains Mono per terminale, log, hash, versioni.
3. Dimensioni UI: 10, 11, 13, 16, 20, 28 px. Interlinea 1.4.
4. Mai testo in ambra su Bone: contrasto 2.0:1, illeggibile.
5. Il wordmark è già in tracciati: non serve il font per il logo.

## Installazione (fase 4)

```
packages/inter-font/recipe.sh
packages/jetbrains-mono/recipe.sh
```

Installano in `/usr/share/fonts/`. GTK e Qt li trovano con fontconfig,
nessuna configurazione aggiuntiva.
