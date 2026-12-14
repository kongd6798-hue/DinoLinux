# Notifiche

Design di riferimento: `notification.html` e `notification.css`.

| Regola | Valore |
|---|---|
| Larghezza | 360 px massimo, 92vw su schermi piccoli |
| Posizione | alto a destra, 12 px dal bordo |
| Sfondo | `#1B222C`, bordo `#2A323D` |
| Accento | barra sinistra 2 px: ambra normale, rosso per messaggi critici |
| Icona | 20 px, tema Dino |
| Testo | titolo 13 px semibold Bone, corpo 12.5 px muted, massimo 2 righe |
| Durata | 4 s normali, 8 s critiche; si chiudono al passaggio del mouse |
| Animazione | solo opacità, 140 ms ease-out |

Su Xfce il servizio è `xfce4-notifyd`: usa il tema GTK Dino e queste regole
per colori e spaziature. Su Lite (IceWM) le notifiche non sono attive di
default: il pannello mostra solo data e stato di rete. Aggiungere
`dunst` costerebbe ~1 MB e un processo: si valuta in fase 4.

L'icona critica usa `dialog-warning` o `battery-caution` dal tema Dino.
