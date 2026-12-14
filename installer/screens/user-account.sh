#!/bin/sh
# installer/screens/user-account.sh - schermata "Utente".
#
# Raccoglie nome utente, nome completo, password (doppia conferma) e
# password di root. La password e' obbligatoria: senza di essa lo script
# esce con errore. Nel file di risposte finisce solo l'hash SHA-512.
#
#   user-account.sh [file-risposte]            interattivo (dialog o testo)
#   user-account.sh --check                    stampa solo lo stato attuale
#
# Con DINO_NONINTERACTIVE=1 accetta i valori da USER_NAME,
# USER_FULLNAME, USER_PASSWORD e ROOT_PASSWORD: serve ai test.
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
LIB="$HERE/../lib/users.sh"
CONF=${1:-/tmp/dino-install.conf}

[ -r "$LIB" ] || { echo "manca $LIB" >&2; exit 1; }
# shellcheck source=/dev/null
. "$LIB"

if [ -r /usr/share/dino/lib/i18n.sh ]; then
    # shellcheck source=/dev/null
    . /usr/share/dino/lib/i18n.sh
    i18n_init
else
    t() { printf '%s\n' "$1"; }
fi

want_dialog=0
if [ "${DINO_NONINTERACTIVE:-0}" != 1 ] && command -v dialog >/dev/null 2>&1; then
    want_dialog=1
fi

if [ "${1:-}" = --check ]; then
    printf 'noninteractive=%s dialog=%s\n' \
        "${DINO_NONINTERACTIVE:-0}" "$want_dialog"
    exit 0
fi

ask() {
    _prompt=$1
    _default=${2:-}
    if [ -n "$_default" ]; then
        printf '%s [%s]: ' "$_prompt" "$_default" >&2
    else
        printf '%s: ' "$_prompt" >&2
    fi
    IFS= read -r _answer || _answer=
    [ -n "$_answer" ] || _answer=$_default
    printf '%s\n' "$_answer"
}

ask_secret() {
    _prompt=$1
    printf '%s: ' "$_prompt" >&2
    if [ -t 0 ]; then stty -echo 2>/dev/null || true; fi
    IFS= read -r _answer || _answer=
    if [ -t 0 ]; then
        stty echo 2>/dev/null || true
        printf '\n' >&2
    fi
    printf '%s\n' "$_answer"
}

if [ "${DINO_NONINTERACTIVE:-0}" = 1 ]; then
    username=${USER_NAME:-}
    fullname=${USER_FULLNAME:-}
    password=${USER_PASSWORD:-}
    root_password=${ROOT_PASSWORD:-}
else
    username=$(ask "$(t installer.username)" "${USER_NAME:-}")
    fullname=$(ask "$(t installer.full_name)" "${USER_FULLNAME:-}")

    while :; do
        password=$(ask_secret "$(t installer.password)")
        problem=$(users_check_password "$password" "$username") || problem=
        if [ -n "$problem" ]; then
            printf '%s: %s\n' "$(t installer.password_rejected)" "$problem" >&2
            continue
        fi
        confirm=$(ask_secret "$(t installer.password_again)")
        if [ "$password" != "$confirm" ]; then
            t installer.password_mismatch >&2
            continue
        fi
        break
    done

    while :; do
        root_password=$(ask_secret "$(t installer.root_password)")
        [ "${#root_password}" -ge 8 ] && break
        printf '%s: %s\n' "$(t installer.password_rejected)" \
            "$(t installer.too_short)" >&2
    done
    printf '%s\n' "$root_password" >&2
fi

# Controlli finali: nessun campo obbligatorio vuoto.
users_valid_name "$username" >&2 ||
    { echo "utente non valido: $username" >&2; exit 2; }
[ -n "$password" ] || { echo "password obbligatoria" >&2; exit 2; }
[ -n "$root_password" ] || { echo "password di root obbligatoria" >&2; exit 2; }
[ "${#root_password}" -ge 8 ] ||
    { echo "password di root troppo corta" >&2; exit 2; }
problem=$(users_check_password "$password" "$username") || problem=
[ -z "$problem" ] || { echo "password rifiutata: $problem" >&2; exit 2; }

USER_NAME=$username USER_FULLNAME=$fullname \
USER_PASSWORD=$password ROOT_PASSWORD=$root_password \
    users_write_conf "$CONF"

echo "utente=$username home=/home/$username gruppi=wheel,sudo" >&2
