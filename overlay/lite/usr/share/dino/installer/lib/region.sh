#!/bin/sh
# installer/lib/region.sh - installer language, formats and timezones.
#
# Pure functions: they read from files or variables and write only to
# /tmp/dino-install.conf and, with region_apply, to the system files.
# They do not call dialog: the screen is in installer/screens/.
#
#   . installer/lib/region.sh
#   detected=$(region_detect_timezone)
#   region_write_conf /tmp/dino-install.conf
#   region_apply /tmp/dino-install.conf /target

: "${DINO_TZ_LIST:=/usr/share/dino/tz/timezones.txt}"
: "${DINO_REGIONS:=/usr/share/dino/tz/regions.tsv}"
: "${DINO_LOCALE_DIR:=/usr/share/dino/locale}"
: "${DINO_SYSTEM_TZ:=/etc/timezone}"
: "${DINO_SYSTEM_KEYBOARD:=/etc/default/keyboard}"
: "${DINO_LOCALE_CONF:=/etc/locale.conf}"

# region_detect_locale - LANG/LC_ALL, then /etc/locale.conf, then en_US.
region_detect_locale() {
    _lang=${DINO_LANG:-${LC_ALL:-${LANG:-}}}
    if [ -z "$_lang" ] && [ -r "$DINO_LOCALE_CONF" ]; then
        _lang=$(sed -n 's/^LANG=//p' "$DINO_LOCALE_CONF" | tr -d '"' | head -n 1)
    fi
    _lang=${_lang%%.*}
    [ -n "$_lang" ] || _lang=en_US
    if [ -r "$DINO_LOCALE_DIR/$_lang.sh" ] || [ -r "$DINO_LOCALE_DIR/$_lang.json" ]; then
        printf '%s\n' "$_lang"
        return 0
    fi
    printf 'en_US\n'
}

# region_detect_keyboard - XKBLAYOUT, then KEYMAP, then "us".
region_detect_keyboard() {
    _kb=
    if [ -r "$DINO_SYSTEM_KEYBOARD" ]; then
        _kb=$(sed -n 's/^XKBLAYOUT=//p' "$DINO_SYSTEM_KEYBOARD" | tr -d '"' | cut -d, -f1)
    fi
    if [ -z "$_kb" ] && [ -r /etc/vconsole.conf ]; then
        _kb=$(sed -n 's/^KEYMAP=//p' /etc/vconsole.conf | tr -d '"')
    fi
    printf '%s\n' "${_kb:-us}"
}

# region_detect_timezone - TZ, /etc/timezone, the /etc/localtime link, UTC.
region_detect_timezone() {
    if [ -n "${TZ:-}" ]; then
        printf '%s\n' "$TZ"
        return 0
    fi
    if [ -r "$DINO_SYSTEM_TZ" ]; then
        _tz=$(tr -d '[:space:]' < "$DINO_SYSTEM_TZ")
        [ -n "$_tz" ] && { printf '%s\n' "$_tz"; return 0; }
    fi
    if [ -L /etc/localtime ]; then
        _tz=$(readlink /etc/localtime | sed 's#^.*/zoneinfo/##')
        [ -n "$_tz" ] && { printf '%s\n' "$_tz"; return 0; }
    fi
    if command -v dino-tz >/dev/null 2>&1; then
        dino-tz detect
        return 0
    fi
    printf 'UTC\n'
}

# region_country_for_locale <language> - first country with that language.
region_country_for_locale() {
    [ -r "$DINO_REGIONS" ] || return 1
    awk -F'\t' -v want="$1" '$1 !~ /^#/ && $2 == want { print $1; exit }' "$DINO_REGIONS"
}

# region_lookup <country-code> - prints "locale keyboard timezone date time".
region_lookup() {
    [ -r "$DINO_REGIONS" ] || return 1
    awk -F'\t' -v want="$1" '$1 !~ /^#/ && $1 == want {
        print $2, $3, $4, $5, $6; exit
    }' "$DINO_REGIONS"
}

# region_countries - list "code<TAB>language<TAB>keyboard".
region_countries() {
    [ -r "$DINO_REGIONS" ] || return 1
    awk -F'\t' '$1 !~ /^#/ { print $1 "\t" $2 "\t" $3 }' "$DINO_REGIONS"
}

# region_timezones [text] - all IANA zones, with an optional filter.
region_timezones() {
    [ -r "$DINO_TZ_LIST" ] || return 1
    if [ -n "${1:-}" ]; then
        grep -i -- "$1" "$DINO_TZ_LIST" || true
    else
        cat "$DINO_TZ_LIST"
    fi
}

region_valid_timezone() {
    [ -r "$DINO_TZ_LIST" ] && grep -Fxq -- "$1" "$DINO_TZ_LIST"
}

# region_valid_locale <language> - does the catalogue exist?
region_valid_locale() {
    [ -r "$DINO_LOCALE_DIR/$1.json" ] || [ -r "$DINO_LOCALE_DIR/$1.sh" ]
}

# region_write_conf <file> - writes the answers for the engine.
# Uses REGION_LANG, REGION_KEYBOARD, REGION_COUNTRY, REGION_TIMEZONE,
# REGION_DATE, REGION_TIME; missing values are detected.
region_write_conf() {
    _file=$1
    _lang=${REGION_LANG:-$(region_detect_locale)}
    _kb=${REGION_KEYBOARD:-$(region_detect_keyboard)}
    _tz=${REGION_TIMEZONE:-$(region_detect_timezone)}
    _country=${REGION_COUNTRY:-$(region_country_for_locale "$_lang")}
    _row=$(region_lookup "${_country:-}") || _row=
    _date=${REGION_DATE:-$(printf '%s\n' "$_row" | cut -d' ' -f4)}
    _time=${REGION_TIME:-$(printf '%s\n' "$_row" | cut -d' ' -f5)}
    {
        printf 'LANG=%s.UTF-8\n' "$_lang"
        printf 'KEYBOARD=%s\n' "$_kb"
        printf 'COUNTRY=%s\n' "${_country:-}"
        printf 'TIMEZONE=%s\n' "$_tz"
        printf 'DATE_FORMAT=%s\n' "${_date:-}"
        printf 'TIME_FORMAT=%s\n' "${_time:-}"
    } >> "$_file"
}

# region_apply <file> <root> - applies language, keyboard and timezone.
# <root> is / on the live system and /target during installation.
region_apply() {
    _conf=$1
    _root=${2:-/}
    _get() { sed -n "s/^$1=//p" "$_conf" | tail -n 1; }
    _lang=$(_get LANG)
    _kb=$(_get KEYBOARD)
    _tz=$(_get TIMEZONE)
    _country=$(_get COUNTRY)

    [ -n "$_lang" ] || _lang=en_US.UTF-8
    [ -n "$_kb" ] || _kb=us
    [ -n "$_tz" ] || _tz=UTC

    mkdir -p "$_root/etc/default" "$_root/usr/share/dino/tz"
    printf 'LANG=%s\nLC_ALL=\n' "$_lang" > "$_root/etc/locale.conf"

    printf 'XKBMODEL="pc105"\nXKBLAYOUT="%s"\nXKBVARIANT=""\nXKBOPTIONS=""\n' \
        "$_kb" > "$_root/etc/default/keyboard"
    printf 'KEYMAP=%s\n' "$_kb" > "$_root/etc/vconsole.conf"

    if [ -f "$_root/usr/share/zoneinfo/$_tz" ]; then
        ln -sfn "/usr/share/zoneinfo/$_tz" "$_root/etc/localtime"
        printf '%s\n' "$_tz" > "$_root/etc/timezone"
    elif [ "$_root" = / ] && command -v dino-tz >/dev/null 2>&1; then
        dino-tz set "$_tz"
    fi

    # The chosen language becomes the system default at first boot.
    printf 'LANG=%s.UTF-8\n' "${_lang%%.*}" > "$_root/etc/dino/locale" 2>/dev/null || true
    printf '%s\n' "${_country:-}" > "$_root/etc/dino/country" 2>/dev/null || true
}
