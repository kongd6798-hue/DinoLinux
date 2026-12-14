#!/bin/sh
# installer/lib/users.sh - installer users and passwords.
#
# Pure functions: they check the data and write only to
# /tmp/dino-install.conf and, with users_apply, to the system files of <root>.
#
# The password is mandatory. Only the SHA-512 hash goes into the answer file,
# never the clear-text password.
#
#   . installer/lib/users.sh
#   users_valid_name alex                      # 0 = valid
#   users_check_password 'Secret123' alex       # prints the problem, if any
#   USER_NAME=alex users_write_conf /tmp/dino-install.conf

: "${DINO_MIN_PASSWORD:=8}"

# users_valid_name <name> - lowercase letters, digits, - and _; not reserved.
users_valid_name() {
    _name=$1
    [ -n "$_name" ] || { echo "missing user name"; return 1; }
    [ "${#_name}" -le 32 ] || { echo "user name too long"; return 1; }
    case "$_name" in
        [a-z]*) ;;
        *)
            echo "the name must start with a lowercase letter"
            return 1
            ;;
    esac
    case "$_name" in
        *[!a-z0-9_-]*)
            echo "use only lowercase letters, digits, - and _"
            return 1
            ;;
    esac
    case "$_name" in
        root | bin | daemon | sys | adm | tty | disk | lp | mail | news | uucp | \
            man | proxy | kmem | dialout | fax | voice | cdrom | floppy | tape | \
            sudo | audio | dip | www-data | backup | operator | list | irc | src | \
            shadow | utmp | video | sasl | plugdev | staff | games | users | wheel | \
            nogroup | nobody | dino)
            echo "reserved user name: $_name"
            return 1
            ;;
    esac
    return 0
}

# users_check_password <password> <name> - prints the problem, if any.
users_check_password() {
    _pw=$1
    _user=$2
    [ -n "$_pw" ] || { echo "missing password"; return 0; }
    [ "${#_pw}" -ge "$DINO_MIN_PASSWORD" ] ||
        { echo "too short (minimum $DINO_MIN_PASSWORD characters)"; return 0; }
    [ "${#_pw}" -le 128 ] || { echo "too long (maximum 128)"; return 0; }
    case "$_pw" in *[0-9]*) ;; *) echo "at least one digit is needed"; return 0 ;; esac
    case "$_pw" in *[A-Za-z]*) ;; *) echo "at least one letter is needed"; return 0 ;; esac
    case "$_pw" in *"$_user"*) echo "it contains the user name"; return 0 ;; esac
    _uniq=$(printf '%s' "$_pw" | sed 's/./&\n/g' | sort -u | wc -l)
    [ "$_uniq" -ge 4 ] || { echo "too few different characters"; return 0; }
    _low=$(printf '%s' "$_pw" | tr 'A-Z' 'a-z')
    for _bad in password 12345678 123456789 qwerty dinolinux letmein \
        iloveyou admin welcome abc12345; do
        [ "$_low" = "$_bad" ] && { echo "password too common"; return 0; }
    done
    return 1
}

# users_hash <password> - SHA-512 hash with a random salt.
users_hash() {
    _salt=$(dd if=/dev/urandom bs=8 count=1 2>/dev/null | od -An -tx1 | tr -d ' \n')
    printf '%s\n' "$1" | busybox mkpasswd -P 0 -m sha512 -S "$_salt"
}

# users_write_conf <file> - writes the answers. Passwords are mandatory.
# Uses USER_NAME, USER_FULLNAME, USER_PASSWORD, ROOT_PASSWORD.
users_write_conf() {
    _conf=$1
    [ -n "${USER_NAME:-}" ] || { echo "USER_NAME is missing" >&2; return 1; }
    [ -n "${USER_PASSWORD:-}" ] || { echo "USER_PASSWORD is missing" >&2; return 1; }
    [ -n "${ROOT_PASSWORD:-}" ] || { echo "ROOT_PASSWORD is missing" >&2; return 1; }
    users_valid_name "$USER_NAME" || return 1
    # Does the function print the problem and return 0 if the password is fine?
    # No: it returns 0 when there is a problem, 1 when the password is valid.
    _p=$(users_check_password "$USER_PASSWORD" "$USER_NAME") &&
        { echo "user password rejected: $_p" >&2; return 1; }
    [ -n "${ROOT_PASSWORD:-}" ] || { echo "root password missing" >&2; return 1; }
    [ "${#ROOT_PASSWORD}" -ge "$DINO_MIN_PASSWORD" ] ||
        { echo "root password too short" >&2; return 1; }

    {
        printf 'USER_NAME=%s\n' "$USER_NAME"
        printf 'USER_FULLNAME=%s\n' "${USER_FULLNAME:-$USER_NAME}"
        printf 'USER_PASSWORD_HASH=%s\n' "$(users_hash "$USER_PASSWORD")"
        printf 'ROOT_PASSWORD_HASH=%s\n' "$(users_hash "$ROOT_PASSWORD")"
    } >> "$_conf"
}

# users_apply <file> <root> - creates users, home, groups and passwords.
users_apply() {
    _conf=$1
    _root=${2:-/}
    _get() { sed -n "s/^$1=//p" "$_conf" | tail -n 1; }
    _user=$(_get USER_NAME)
    _full=$(_get USER_FULLNAME)
    _hash=$(_get USER_PASSWORD_HASH)
    _root_hash=$(_get ROOT_PASSWORD_HASH)

    [ -n "$_user" ] || { echo "users_apply: USER_NAME missing" >&2; return 1; }
    [ -n "$_hash" ] || { echo "users_apply: user password missing" >&2; return 1; }
    users_valid_name "$_user" || return 1

    mkdir -p "$_root/etc" "$_root/home/$_user"
    chmod 0755 "$_root/home"
    chown 1000:1000 "$_root/home/$_user" 2>/dev/null || true
    chmod 0700 "$_root/home/$_user"

    # Normal user, primary group 1000, member of the wheel and sudo groups.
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
        # Adds the user to the group line if not already there.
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

    # Root password: mandatory, no account without a password.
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
