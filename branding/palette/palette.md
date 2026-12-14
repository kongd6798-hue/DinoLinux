# Palette

Nessun colore è copiato da altre distribuzioni. La coppia portante è
**ambra fossile** su **ink** (quasi nero freddo), con il **teal** come seconda voce.

| Nome | Valore | Uso | Contrasto |
|---|---|---|---|
| Ink | `#161B22` | testo su chiaro, sfondi scuri | 14.8:1 su Bone |
| Ink soft | `#1B222C` | pannelli, superfici elevate | — |
| Basalt | `#0E1319` | sfondo più profondo | — |
| Bone | `#F4F1EA` | superfici chiare, testo su scuro | 14.8:1 su Ink |
| Amber | `#E8A33D` | accento, focus, progresso | 8.2:1 su Ink |
| Amber deep | `#C97F22` | stato premuto | 5.4:1 su Ink |
| Teal | `#2F6E6E` | dati, grafici, dettagli | 3.6:1 su Ink (solo bordi) |
| Text | `#D7DCE4` | testo normale su scuro | 11.5:1 |
| Muted | `#98A2B0` | testo secondario | 6.4:1 |
| Line | `#2A323D` | bordi | — |
| Success | `#4C9A6A` | conferme | 4.6:1 su Ink |
| Warning | `#D8A431` | avvisi | 7.0:1 |
| Danger | `#C0553F` | errori, azioni distruttive | 4.0:1 |

## Regole

1. L'ambra è un accento, non uno sfondo: al massimo il 10% della superficie.
2. Il teal non si usa mai per il testo piccolo: contrasto insufficiente.
3. Su fondo chiaro il marchio usa Ink; su fondo scuro usa Bone.
4. Il rosso (`Danger`) è riservato a errori e cancellazioni.
5. Niente gradienti arcobaleno. Solo due gradienti: Ink → Basalt, Bone → #E9E3D6.

## File

- `palette.json`: per script e build.
- `palette.css`: variabili CSS (`--dino-*`), con tema chiaro automatico.
