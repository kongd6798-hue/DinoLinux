# DinoLinux - i18n, l10n and timezones

One catalogue for the whole system. English (`en_US`) is the base language and the
fallback: if a key is missing, the English text is shown. The system never shows an empty
string.

## Layout

```
i18n/
├── languages.json            language list (native name, direction)
├── locales/
│   └── <language>/messages.json   full catalogue for the language (source)
├── lib/i18n.sh               POSIX runtime: i18n_init, t, t_has
├── tz/
│   ├── timezones.json        all IANA zones, grouped by area
│   ├── timezones.txt         one zone per line (for grep and shell)
│   ├── regions.json          country -> language, keyboard, timezone, formats
│   ├── regions.tsv           the same table in shell format
│   └── dino-tz               current, detect, list, search, valid, set
├── tools/
│   ├── build.py              compiles out/locale/<language>.{json,sh} + index
│   ├── validate.py           QA: keys, empty values, duplicates, placeholders
│   └── gen_tz.py             regenerates timezones.* and regions.tsv
└── installer (outside)       installer/lib/region.sh, installer/screens/
```

`out/locale/` is generated and must not be committed.

## Commands

```sh
python3 i18n/tools/validate.py          # QA
python3 i18n/tools/validate.py --strict # duplicate strings are errors too
python3 i18n/tools/build.py             # compile the catalogues
python3 i18n/tools/gen_tz.py            # regenerate the 598 IANA zones
make i18n-check                         # QA from the Makefile
```

## Catalogue format

One file per language, with ordered groups: `common`, `errors`, `installer`, `session`,
`login`, `system`, `mockup`, `motd`. Keys are `group.name`. `login` holds the strings
of the login screen (`dino-greeter`). `_meta` holds the language, native
name, direction and date and time formats.

Rules:

- a key exists in every language;
- no empty values;
- the same `{name}` placeholders in every language;
- no duplicate strings in one language: if the same text is needed twice, reuse the key;
- UTF-8, no replacement characters.

## Adding a language

1. `mkdir i18n/locales/xx_YY`
2. copy `i18n/locales/en_US/messages.json` and translate the values;
3. add the entry in `i18n/languages.json`;
4. `python3 i18n/tools/validate.py --strict`
5. `python3 i18n/tools/build.py`

The rest is automatic: the installer, the shell and the mockups read the catalogue.

## Use in scripts

```sh
. /usr/share/dino/lib/i18n.sh
i18n_init                       # DINO_LANG, LC_ALL or LANG
t common.ok                     # OK
t installer.timezone_detected zone=Europe/Rome
```

`i18n_init` loads `en_US.sh` first and then the chosen language. `t` calls no external
program except `sed` for the placeholders.

## Use in pages

```html
<script src="../../web/i18n.js"></script>
<h1 data-i18n="installer.welcome_title"></h1>
<input data-i18n-placeholder="installer.keyboard_hint">
<div data-i18n="installer.timezone_detected" data-i18n-vars='{"zone":"Europe/Rome"}'></div>
```

Language: `?lang=it_IT`, then `localStorage.dino.lang`, then `en_US`. The installer does
not use the browser language: it always starts in English. A language change updates the
document without reloading it. The runtime also sets `lang` and `dir` (Arabic = RTL).

## Timezones

`dino-tz detect` reads `TZ`, `/etc/timezone` and the `/etc/localtime` link.
`dino-tz set Europe/Rome` checks the zone against the IANA list and updates the link and
`/etc/timezone`. The installer shows all 598 zones, with search, and proposes the detected
zone: the user always confirms.
