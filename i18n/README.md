# DinoLinux - i18n, l10n e timezone

Un solo catalogo per tutto il sistema. Inglese (`en_US`) e' la lingua di base e
il fallback: se una chiave manca, si mostra la versione inglese. Il sistema non
mostra mai una stringa vuota.

## Struttura

```
i18n/
├── languages.json            elenco lingue (nome nativo, direzione)
├── locales/
│   └── <lingua>/messages.json   catalogo completo della lingua (fonte)
├── lib/i18n.sh               runtime POSIX: i18n_init, t, t_has
├── tz/
│   ├── timezones.json        tutte le zone IANA, raggruppate per area
│   ├── timezones.txt         una zona per riga (per grep e shell)
│   ├── regions.json          paese -> lingua, tastiera, timezone, formati
│   ├── regions.tsv           stessa tabella in formato shell
│   └── dino-tz               current, detect, list, search, valid, set
├── tools/
│   ├── build.py              compila out/locale/<lingua>.{json,sh} + index
│   ├── validate.py           QA: chiavi, vuoti, duplicati, placeholder
│   └── gen_tz.py             rigenera timezones.* e regions.tsv
└── installer (fuori)         installer/lib/region.sh, installer/screens/
```

`out/locale/` e' generato e non va versionato.

## Comandi

```sh
python3 i18n/tools/validate.py          # QA
python3 i18n/tools/validate.py --strict # anche le stringhe duplicate sono errori
python3 i18n/tools/build.py             # compila i cataloghi
python3 i18n/tools/gen_tz.py            # rigenera le 598 zone IANA
make i18n-check                         # QA dal Makefile
```

## Formato del catalogo

Un file per lingua, gruppi ordinati: `common`, `errors`, `installer`, `session`,
`system`, `mockup`, `motd`. Le chiavi sono `gruppo.nome`. `_meta` contiene
lingua, nome nativo, direzione e formati di data e ora.

Regole:

- una chiave esiste in tutte le lingue;
- niente valori vuoti;
- gli stessi segnaposto `{nome}` in ogni lingua;
- niente stringhe duplicate nella stessa lingua: se serve lo stesso testo due
  volte, si riusa la stessa chiave;
- UTF-8, nessun carattere sostitutivo.

## Aggiungere una lingua

1. `mkdir i18n/locales/xx_YY`
2. copia `i18n/locales/en_US/messages.json` e traduci i valori;
3. aggiungi la voce in `i18n/languages.json`;
4. `python3 i18n/tools/validate.py --strict`
5. `python3 i18n/tools/build.py`

Il resto e' automatico: l'installer, la shell e i mockup leggono il catalogo.

## Uso negli script

```sh
. /usr/share/dino/lib/i18n.sh
i18n_init                       # DINO_LANG, LC_ALL o LANG
t common.ok                     # OK
t installer.timezone_detected zone=Europe/Rome
```

`i18n_init` carica prima `en_US.sh` e poi la lingua scelta. `t` non chiama
programmi esterni tranne `sed` per i segnaposto.

## Uso nelle pagine

```html
<script src="../../web/i18n.js"></script>
<h1 data-i18n="installer.welcome_title"></h1>
<input data-i18n-placeholder="installer.keyboard_hint">
<div data-i18n="installer.timezone_detected" data-i18n-vars='{"zone":"Europe/Rome"}'></div>
```

Lingua: `?lang=it_IT`, poi `localStorage.dino.lang`, poi `en_US`. L'installer
non usa la lingua del browser: parte sempre in inglese. Il cambio lingua
aggiorna il documento senza ricaricarlo. Il runtime imposta anche `lang` e
`dir` (arabo = RTL).

## Timezone

`dino-tz detect` legge `TZ`, `/etc/timezone` e il link di `/etc/localtime`.
`dino-tz set Europe/Rome` valida la zona contro l'elenco IANA, aggiorna il link
e `/etc/timezone`. L'installer mostra tutte le 598 zone, con ricerca, e propone
la zona rilevata: la conferma resta all'utente.
