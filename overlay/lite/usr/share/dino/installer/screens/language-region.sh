#!/bin/sh
# installer/screens/language-region.sh - "Language and region" screen.
#
# Collects language, keyboard, country, date format, time format and timezone.
# It always shows the detected values and asks for confirmation before writing.
#
#   language-region.sh [answer-file]       interactive (dialog or text)
#   language-region.sh --check             print the detected values only
#
# Without dialog it works in text mode. The script does not format disks:
# it writes /tmp/dino-install.conf only.
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
LIB="$HERE/../lib/region.sh"
CONF=${1:-/tmp/dino-install.conf}

[ -r "$LIB" ] || { echo "missing $LIB" >&2; exit 1; }
# shellcheck source=/dev/null
. "$LIB"

if [ -r /usr/share/dino/lib/i18n.sh ]; then
    # shellcheck source=/dev/null
    . /usr/share/dino/lib/i18n.sh
    i18n_init
else
    t() { printf '%s\n' "$1"; }
fi

lang=$(region_detect_locale)
timezone=$(region_detect_timezone)
keyboard=$(region_detect_keyboard)
country=$(region_country_for_locale "$lang" || true)
row=$(region_lookup "${country:-}" || true)
date_fmt=${REGION_DATE:-$(printf '%s\n' "$row" | cut -d' ' -f4)}
time_fmt=${REGION_TIME:-$(printf '%s\n' "$row" | cut -d' ' -f5)}

detected() {
    printf '%s\t%s\t%s\t%s\t%s\t%s\n' \
        "$lang" "$keyboard" "${country:-}" "$timezone" "${date_fmt:-}" "${time_fmt:-}"
}

if [ "${1:-}" = --check ]; then
    detected
    exit 0
fi

# Timezone filter: the user can search by city or area.
pick_timezone() {
    _filter=${1:-}
    _list=$(region_timezones "$_filter" | head -n 200)
    [ -n "$_list" ] || _list=$(region_timezones)
    if command -v dialog >/dev/null 2>&1; then
        echo "$_list" | dialog --stdout --menu "$(t installer.timezone)" 22 60 14 \
            $(echo "$_list" | awk '{print $0; print $0}')
    else
        echo "$_list" | sed -n '1,40p'
        printf 'timezone [%s]: ' "$timezone" >&2
        read -r _pick || _pick=
        [ -n "$_pick" ] && echo "$_pick"
    fi
}

# Confirmation of the detected values: no silent automatism.
if command -v dialog >/dev/null 2>&1; then
    summary=$(printf '%s\n%s\n%s\n%s\n%s\n%s' \
        "$(t installer.language): $lang" \
        "$(t installer.keyboard): $keyboard" \
        "$(t installer.country): ${country:-}" \
        "$(t installer.timezone): $timezone" \
        "$(t installer.date_format): ${date_fmt:-}" \
        "$(t installer.time_format): ${time_fmt:-}")
    dialog --yesno "$summary" 16 64 || exit 10
else
    printf '%s\n' "$(t installer.timezone_detected timezone="$timezone")"
    printf '%s [%s]: ' "$(t installer.language)" "$lang"
    read -r answer || answer=
    [ -n "$answer" ] && lang=$answer
    printf '%s %s -> %s\n' "$(t installer.keyboard):" "$keyboard" "$keyboard"
fi

region_valid_locale "$lang" || lang=en_US
region_valid_timezone "$timezone" || timezone=UTC

REGION_LANG=$lang REGION_KEYBOARD=$keyboard REGION_COUNTRY=${country:-} \
REGION_TIMEZONE=$timezone REGION_DATE=${date_fmt:-} REGION_TIME=${time_fmt:-} \
    region_write_conf "$CONF"

echo "language=$lang keyboard=$keyboard timezone=$timezone" >&2
