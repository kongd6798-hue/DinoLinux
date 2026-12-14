#!/bin/sh
# i18n/lib/i18n.sh - translation runtime for the DinoLinux POSIX scripts.
#
#   . /usr/share/dino/lib/i18n.sh
#   i18n_init                      # uses DINO_LANG, LC_ALL or LANG
#   t common.ok                    # prints "OK"
#   t installer.step step=2 total=6
#
# Rules:
#   - the base language is en_US; a missing key falls back to English;
#   - a string is never empty: if it is missing in English too, print the key;
#   - no fork: the catalogues are .sh files to source, not programs.

: "${DINO_LOCALE_DIR:=/usr/share/dino/locale}"

# i18n_norm <tag> - "it_IT.UTF-8" -> "it_IT", "it" -> "it_IT" if it exists.
i18n_norm() {
    _tag=${1:-}
    _tag=${_tag%%.*}
    _tag=${_tag%%@*}
    [ -n "$_tag" ] || return 1
    if [ -f "$DINO_LOCALE_DIR/$_tag.sh" ]; then
        printf '%s\n' "$_tag"
        return 0
    fi
    # Look for a regional variant: it -> it_IT, pt -> pt_BR.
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
    # English first, then the chosen language: missing keys stay in English.
    # The code stays in _code: the source files set DINO_LANG themselves.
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

# t <key> [name=value]... - print the translation.
t() {
    _key=$1
    [ $# -gt 0 ] && shift
    _name=DINO_MSG_$(printf '%s' "$_key" | tr '.-' '__')
    eval "_text=\${$_name-}"
    [ -n "${_text:-}" ] || _text=$_key
    for _pair in "$@"; do
        _var=${_pair%%=*}
        _val=${_pair#*=}
        # The value may contain / & or \: protect them for sed.
        _esc=$(printf '%s' "$_val" | sed 's/[&/\\]/\\&/g')
        _text=$(printf '%s' "$_text" | sed "s/{$_var}/$_esc/g")
    done
    printf '%s\n' "$_text"
}

# t_has <key> - true if the key exists in the loaded catalogue.
t_has() {
    _name=DINO_MSG_$(printf '%s' "$1" | tr '.-' '__')
    eval "[ -n \"\${$_name-}\" ]"
}

# i18n_languages - list the available languages, one per line.
i18n_languages() {
    for _f in "$DINO_LOCALE_DIR"/*.sh; do
        [ -f "$_f" ] || continue
        _code=${_f##*/}
        printf '%s\n' "${_code%.sh}"
    done | sort
}
