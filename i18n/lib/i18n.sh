#!/bin/sh
# i18n/lib/i18n.sh - runtime di traduzione per gli script POSIX di DinoLinux.
#
#   . /usr/share/dino/lib/i18n.sh
#   i18n_init                      # usa DINO_LANG, LC_ALL o LANG
#   t common.ok                    # stampa "OK"
#   t installer.step step=2 total=6
#
# Regole:
#   - la lingua di base e' en_US; se una chiave manca si usa l'inglese;
#   - una stringa non e' mai vuota: se manca anche in inglese, si stampa la chiave;
#   - nessun fork: i cataloghi sono file .sh da sorgere, non programmi.

: "${DINO_LOCALE_DIR:=/usr/share/dino/locale}"

# i18n_norm <tag> - "it_IT.UTF-8" -> "it_IT", "it" -> "it_IT" se esiste.
i18n_norm() {
    _tag=${1:-}
    _tag=${_tag%%.*}
    _tag=${_tag%%@*}
    [ -n "$_tag" ] || return 1
    if [ -f "$DINO_LOCALE_DIR/$_tag.sh" ]; then
        printf '%s\n' "$_tag"
        return 0
    fi
    # Cerca una variante regionale: it -> it_IT, pt -> pt_BR.
    for _f in "$DINO_LOCALE_DIR/$_tag"_*.sh; do
        [ -f "$_f" ] || continue
        _base=${_f##*/}
        printf '%s\n' "${_base%.sh}"
        return 0
    done
    return 1
}

# i18n_init [lingua]
i18n_init() {
    _want=${1:-${DINO_LANG:-${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}}}
    _code=$(i18n_norm "$_want" 2>/dev/null || true)
    [ -n "${_code:-}" ] || _code=en_US
    # Prima l'inglese, poi la lingua scelta: le chiavi mancanti restano in inglese.
    # Il codice resta in _code: i file sorgenti impostano DINO_LANG da soli.
    if [ "$_code" != en_US ] && [ -f "$DINO_LOCALE_DIR/en_US.sh" ]; then
        # shellcheck source=/dev/null
        . "$DINO_LOCALE_DIR/en_US.sh"
    fi
    if [ -f "$DINO_LOCALE_DIR/$_code.sh" ]; then
        # shellcheck source=/dev/null
        . "$DINO_LOCALE_DIR/$_code.sh"
    else
        DINO_LANG=en_US
        DINO_LANG_NAME=English
        DINO_TEXT_DIR=ltr
    fi
    export DINO_LANG DINO_LANG_NAME DINO_TEXT_DIR
}

# t <chiave> [nome=valore]... - stampa la traduzione.
t() {
    _key=$1
    [ $# -gt 0 ] && shift
    _name=DINO_MSG_$(printf '%s' "$_key" | tr '.-' '__')
    eval "_text=\${$_name-}"
    [ -n "${_text:-}" ] || _text=$_key
    for _pair in "$@"; do
        _var=${_pair%%=*}
        _val=${_pair#*=}
        # Il valore puo' contenere / & o \: li si proteggono per sed.
        _esc=$(printf '%s' "$_val" | sed 's/[&/\\]/\\&/g')
        _text=$(printf '%s' "$_text" | sed "s/{$_var}/$_esc/g")
    done
    printf '%s\n' "$_text"
}

# t_has <chiave> - vero se la chiave esiste nel catalogo caricato.
t_has() {
    _name=DINO_MSG_$(printf '%s' "$1" | tr '.-' '__')
    eval "[ -n \"\${$_name-}\" ]"
}

# i18n_languages - elenca le lingue disponibili, una per riga.
i18n_languages() {
    for _f in "$DINO_LOCALE_DIR"/*.sh; do
        [ -f "$_f" ] || continue
        _code=${_f##*/}
        printf '%s\n' "${_code%.sh}"
    done | sort
}
