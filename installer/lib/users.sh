#!/bin/sh
# installer/lib/users.sh - utenti e password dell'installer.
#
# Funzioni pure: controllano i dati e scrivono solo in /tmp/dino-install.conf
# e, con users_apply, nei file di sistema di <radice>.
#
# La password e' obbligatoria. Nel file di risposte va solo l'hash SHA-512,
# mai la password in chiaro.
#
#   . installer/lib/users.sh
#   users_valid_name mario                     # 0 = valido
#   users_check_password 'Segreta123' mario    # stampa il problema, se c'e'
#   USER_NAME=mario users_write_conf /tmp/dino-install.conf

: "${DINO_MIN_PASSWORD:=8}"

# users_valid_name <nome> - lettere minuscole, cifre, - e _; non riservato.
users_valid_name() {
    _name=$1
    [ -n "$_name" ] || { echo "nome utente mancante"; return 1; }
    [ "${#_name}" -le 32 ] || { echo "nome utente troppo lungo"; return 1; }
    case "$_name" in
        [a-z]*) ;;
        *)
            echo "il nome deve iniziare con una lettera minuscola"
            return 1
            ;;
    esac
    case "$_name" in
        *[!a-z0-9_-]*)
            echo "usare solo lettere minuscole, cifre, - e _"
            return 1
            ;;
    esac
    case "$_name" in
        root | bin | daemon | sys | adm | tty | disk | lp | mail | news | uucp | \
            man | proxy | kmem | dialout | fax | voice | cdrom | floppy | tape | \
            sudo | audio | dip | www-data | backup | operator | list | irc | src | \
            shadow | utmp | video | sasl | plugdev | staff | games | users | wheel | \
            nogroup | nobody | dino)
            echo "nome utente riservato: $_name"
            return 1
            ;;
    esac
    return 0
}

# users_check_password <password> <nome> - stampa il problema, se c'e'.
users_check_password() {
    _pw=$1
    _user=$2
    [ -n "$_pw" ] || { echo "password mancante"; return 0; }
    [ "${#_pw}" -ge "$DINO_MIN_PASSWORD" ] ||
        { echo "troppo corta (minimo $DINO_MIN_PASSWORD caratteri)"; return 0; }
    [ "${#_pw}" -le 128 ] || { echo "troppo lunga (massimo 128)"; return 0; }
    case "$_pw" in *[0-9]*) ;; *) echo "serve almeno un numero"; return 0 ;; esac
    case "$_pw" in *[A-Za-z]*) ;; *) echo "serve almeno una lettera"; return 0 ;; esac
    case "$_pw" in *"$_user"*) echo "contiene il nome utente"; return 0 ;; esac
    _uniq=$(printf '%s' "$_pw" | sed 's/./&\n/g' | sort -u | wc -l)
    [ "$_uniq" -ge 4 ] || { echo "troppi pochi caratteri diversi"; return 0; }
    _low=$(printf '%s' "$_pw" | tr 'A-Z' 'a-z')
    for _bad in password 12345678 123456789 qwerty dinolinux letmein \
        iloveyou admin welcome abc12345; do
        [ "$_low" = "$_bad" ] && { echo "password troppo comune"; return 0; }
    done
    return 1
}

# users_hash <password> - hash SHA-512 con sale casuale.
users_hash() {
    _salt=$(dd if=/dev/urandom bs=8 count=1 2>/dev/null | od -An -tx1 | tr -d ' \n')
    printf '%s\n' "$1" | busybox mkpasswd -P 0 -m sha512 -S "$_salt"
}

# users_write_conf <file> - scrive le risposte. Password obbligatorie.
# Usa USER_NAME, USER_FULLNAME, USER_PASSWORD, ROOT_PASSWORD.
users_write_conf() {
    _conf=$1
    [ -n "${USER_NAME:-}" ] || { echo "manca USER_NAME" >&2; return 1; }
    [ -n "${USER_PASSWORD:-}" ] || { echo "manca USER_PASSWORD" >&2; return 1; }
    [ -n "${ROOT_PASSWORD:-}" ] || { echo "manca ROOT_PASSWORD" >&2; return 1; }
    users_valid_name "$USER_NAME" || return 1
    # La funzione stampa il problema e ritorna 0 se la password va bene?
    # No: ritorna 0 quando c'e' un problema, 1 quando la password e' valida.
    _p=$(users_check_password "$USER_PASSWORD" "$USER_NAME") &&
        { echo "password utente rifiutata: $_p" >&2; return 1; }
    [ -n "${ROOT_PASSWORD:-}" ] || { echo "password di root mancante" >&2; return 1; }
    [ "${#ROOT_PASSWORD}" -ge "$DINO_MIN_PASSWORD" ] ||
        { echo "password di root troppo corta" >&2; return 1; }

    {
        printf 'USER_NAME=%s\n' "$USER_NAME"
        printf 'USER_FULLNAME=%s\n' "${USER_FULLNAME:-$USER_NAME}"
        printf 'USER_PASSWORD_HASH=%s\n' "$(users_hash "$USER_PASSWORD")"
        printf 'ROOT_PASSWORD_HASH=%s\n' "$(users_hash "$ROOT_PASSWORD")"
    } >> "$_conf"
}

# users_apply <file> <radice> - crea utenti, home, gruppi e password.
users_apply() {
    _conf=$1
    _root=${2:-/}
    _get() { sed -n "s/^$1=//p" "$_conf" | tail -n 1; }
    _user=$(_get USER_NAME)
    _full=$(_get USER_FULLNAME)
    _hash=$(_get USER_PASSWORD_HASH)
    _root_hash=$(_get ROOT_PASSWORD_HASH)

    [ -n "$_user" ] || { echo "users_apply: USER_NAME assente" >&2; return 1; }
    [ -n "$_hash" ] || { echo "users_apply: password utente assente" >&2; return 1; }
    users_valid_name "$_user" || return 1

    mkdir -p "$_root/etc" "$_root/home/$_user"
    chmod 0755 "$_root/home"
    chown 1000:1000 "$_root/home/$_user" 2>/dev/null || true
    chmod 0700 "$_root/home/$_user"

    # Utente normale, gruppo primario 1000, nei gruppi wheel e sudo.
    if ! grep -q "^$_user:" "$_root/etc/passwd"; then
        printf '%s:x:1000:1000:%s:/home/%s:/bin/sh\n' \
            "$_user" "${_full:-$_user}" "$_user" >> "$_root/etc/passwd"
    fi
    if ! grep -q "^$_user:" "$_root/etc/group"; then
        printf '%s:x:1000:\n' "$_user" >> "$_root/etc/group"
    fi
    for _g in wheel sudo; do
        grep -q "^$_g:" "$_root/etc/group" ||
            printf '%s:x:%s:\n' "$_g" "$([ "$_g" = wheel ] && echo 10 || echo 27)" \
                >> "$_root/etc/group"
        # Aggiunge l'utente alla riga del gruppo se non c'e' gia'.
        awk -F: -v OFS=: -v g="$_g" -v u="$_user" '
            $1 == g {
                if ($4 == "") { $4 = u }
                else if (index("," $4 ",", "," u ",") == 0) { $4 = $4 "," u }
            }
            { print }
        ' "$_root/etc/group" > "$_root/etc/group.new"
        mv -f "$_root/etc/group.new" "$_root/etc/group"
    done

    _days=$(( $(date +%s) / 86400 ))
    _tmp=$(mktemp "$_root/etc/.shadow.XXXXXX")
    if grep -q "^$_user:" "$_root/etc/shadow" 2>/dev/null; then
        awk -F: -v OFS=: -v u="$_user" -v h="$_hash" -v d="$_days" '
            $1 == u { $2 = h; $3 = d }
            { print }
        ' "$_root/etc/shadow" > "$_tmp"
    else
        cat "$_root/etc/shadow" > "$_tmp" 2>/dev/null || true
        printf '%s:%s:%s:0:99999:7:::\n' "$_user" "$_hash" "$_days" >> "$_tmp"
    fi
    chmod 0600 "$_tmp"
    mv -f "$_tmp" "$_root/etc/shadow"

    # Password di root: obbligatoria, nessun account senza password.
    if [ -n "$_root_hash" ]; then
        _tmp=$(mktemp "$_root/etc/.shadow.XXXXXX")
        awk -F: -v OFS=: -v h="$_root_hash" -v d="$_days" '
            $1 == "root" { $2 = h; $3 = d }
            { print }
        ' "$_root/etc/shadow" > "$_tmp"
        chmod 0600 "$_tmp"
        mv -f "$_tmp" "$_root/etc/shadow"
    fi

    chmod 0644 "$_root/etc/passwd" "$_root/etc/group"
    chmod 0600 "$_root/etc/shadow"
    return 0
}
