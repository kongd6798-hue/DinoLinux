#!/bin/sh
# build/lite.sh <arch> <profilo> - rootfs del profilo Lite (X11 + IceWM).
#
# Il profilo Lite usa pacchetti Debian (glibc) come base: compilare Xorg e
# GTK dai sorgenti non e' realistico per una ISO live. Sopra la base
# mettiamo i nostri binari statici (s6, busybox, sudo), gli utenti, la
# rete e le risorse di marca gia' esistenti.
#
# Il rootfs viene poi impacchettato in squashfs da build/iso-lite.sh.
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:-x86_64}
profile=${2:-lite}
load_arch "$arch"
load_profile "$profile"

[ "$arch" = x86_64 ] || die "il profilo Lite per ora e' solo x86_64"
[ "$(id -u)" = 0 ] || die "build/lite.sh richiede root (debootstrap e chroot)"

need_cmd debootstrap chroot mount umount chroot

SUITE=${LITE_SUITE:-trixie}
MIRROR=${LITE_MIRROR:-http://deb.debian.org/debian}
R="$OUT/rootfs/$arch/$profile"
CORE="$OUT/rootfs/$arch/core"
PW=${LITE_PASSWORD:-Dinol1nux2026}

[ -d "$CORE" ] || die "serve il rootfs Core: esegui make rootfs-x86_64"

# -- 1. base Debian -----------------------------------------------------------
if [ ! -d "$R/etc" ] || [ "$FORCE" = 1 ]; then
    log "debootstrap $SUITE in $R"
    rm -rf "$R"
    mkdir -p "$(dirname "$R")"
    debootstrap --variant=minbase --arch=amd64 "$SUITE" "$R" "$MIRROR"
fi

# -- 2. pacchetti del profilo -------------------------------------------------
cleanup_chroot() {
    for d in dev/pts dev proc sys; do
        mountpoint -q "$R/$d" 2>/dev/null && umount -lf "$R/$d" 2>/dev/null || true
    done
}
trap cleanup_chroot EXIT

prepare_chroot() {
    # La pulizia finale (sezione 8) cancella sources.list: senza questo
    # file una seconda build non trova i pacchetti.
    if [ ! -f "$R/etc/apt/sources.list" ]; then
        printf 'deb %s %s main\n' "$MIRROR" "$SUITE" > "$R/etc/apt/sources.list"
    fi
    # rm: nel rootfs /etc/resolv.conf e' un link a /run/resolv.conf, e cp
    # scriverebbe nel file del host.
    rm -f "$R/etc/resolv.conf"
    cp /etc/resolv.conf "$R/etc/resolv.conf"
    if ! mountpoint -q "$R/proc"; then mount -t proc proc "$R/proc"; fi
    if ! mountpoint -q "$R/sys"; then mount -t sysfs sysfs "$R/sys"; fi
    if ! mountpoint -q "$R/dev"; then mount --bind /dev "$R/dev"; fi
    if ! mountpoint -q "$R/dev/pts"; then mount --bind /dev/pts "$R/dev/pts"; fi
}

log "installo i pacchetti del profilo Lite"
prepare_chroot
# I servizi non devono partire durante il build (non c'e' un init attivo).
printf '#!/bin/sh\nexit 101\n' > "$R/usr/sbin/policy-rc.d"
chmod 0755 "$R/usr/sbin/policy-rc.d"
# LITE_PACKAGES e' su piu' righe: dentro il comando chroot le righe nuove
# separerebbero i pacchetti dai comandi. Si mettono su una riga sola.
PKGS=$(printf '%s' "$LITE_PACKAGES" | tr '\n' ' ')
# shellcheck disable=SC2086
chroot "$R" /bin/sh -c "set -e
export DEBIAN_FRONTEND=noninteractive
# ForceIPv4: con solo AAAA il resolver di alcuni host fa attendere apt
# per minuti (o lo blocca). Cosi' l'installazione non si pianta.
APT_OPTS='-o Acquire::ForceIPv4=true -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold'
apt-get \$APT_OPTS update -qq
apt-get install -y -qq --no-install-recommends \$APT_OPTS \\
    $PKGS
apt-get clean" < /dev/null || die "installazione pacchetti Lite non riuscita"
rm -f "$R/usr/sbin/policy-rc.d"

# -- 3. binari statici DinoLinux ---------------------------------------------
log "aggiungo init, s6, busybox, sudo e dino-power"
mkdir -p "$R/usr/bin" "$R/bin"
BUSYBOX="$CORE/bin/busybox"
[ -x "$BUSYBOX" ] || BUSYBOX="$CORE/usr/bin/busybox"
cp "$BUSYBOX" "$R/bin/busybox"
chmod 0755 "$R/bin/busybox"
for b in s6-svscan s6-supervise s6-svstat s6-svc; do
    [ -x "$CORE/usr/bin/$b" ] && cp "$CORE/usr/bin/$b" "$R/usr/bin/$b"
done
"${CC:-gcc}" -static -O2 -o "$R/usr/bin/sudo" \
    "$ROOT/packages/dino-sudo/sudo.c" -lcrypt
chmod 4755 "$R/usr/bin/sudo"
"${CC:-gcc}" -static -O2 -o "$R/usr/bin/dino-power" \
    "$ROOT/packages/dino-power/power.c"
chmod 4755 "$R/usr/bin/dino-power"

# -- 4. overlay del profilo ---------------------------------------------------
log "applico overlay/lite e overlay/base"
# Debian ha usrmerge: /sbin e /bin sono link a usr/*. Si copia nei percorsi
# veri, non nelle directory dell'overlay.
mkdir -p "$R/usr/sbin" "$R/usr/bin" "$R/usr/share/xsessions" \
    "$R/etc/udhcpc" "$R/etc/service"
cp "$ROOT/overlay/lite/sbin/init" "$R/usr/sbin/init"
cp -a "$ROOT/overlay/lite/etc/." "$R/etc/"
# Lite usa SLiM sul server X: niente getty sulla VT 1 e niente LightDM.
rm -rf "$R/etc/service/getty-tty1" "$R/etc/service/lightdm" \
    "$R/etc/lightdm"
cp -a "$ROOT/overlay/lite/usr/bin/." "$R/usr/bin/"
cp -a "$ROOT/overlay/lite/usr/share/xsessions/." "$R/usr/share/xsessions/"
cp "$ROOT/overlay/base/etc/udhcpc/default.script" \
    "$R/etc/udhcpc/default.script"
cp "$ROOT/overlay/base/etc/sudoers" "$R/etc/sudoers"
chmod 0755 "$R/usr/sbin/init" "$R"/etc/service/*/run \
    "$R/usr/bin/dino-session" "$R/usr/bin/dino-wallpaper" \
    "$R/usr/bin/dino-terminal" \
    "$R/etc/udhcpc/default.script" 2>/dev/null || true

# /etc e' dentro il squashfs di sola lettura: resolv.conf deve puntare a
# /run (tmpfs). init scrive il valore iniziale, udhcpc i DNS del DHCP.
# Il file di questo host (WSL, 10.255.255.254) non va nella ISO.
rm -f "$R/etc/resolv.conf"
ln -sfn /run/resolv.conf "$R/etc/resolv.conf"

# -- 5. icone, temi e sfondi di marca ----------------------------------------
log "installo le risorse di marca (lite)"
sh "$ROOT/branding/install.sh" "$R" lite

# IceWM: configurazione di sistema da /etc/X11/icewm, non /etc/icewm.
mkdir -p "$R/etc/X11/icewm"
cp "$ROOT/branding/desktop/icewm/preferences" "$R/etc/X11/icewm/preferences"
sed -i \
    -e 's|^Theme = .*|Theme = "Dino"|' \
    -e 's/^FontName = "Inter"/FontName = "DejaVu Sans"/' \
    -e 's/^FontNameXft = "Inter:size=10"/FontNameXft = "DejaVu Sans:size=10"/' \
    -e 's/^TitleFontNameXft = "Inter:bold:size=10"/TitleFontNameXft = "DejaVu Sans:bold:size=10"/' \
    -e 's/^MenuFontNameXft = "Inter:size=10"/MenuFontNameXft = "DejaVu Sans:size=10"/' \
    -e 's/^TaskBarFontNameXft = "Inter:size=9"/TaskBarFontNameXft = "DejaVu Sans:size=9"/' \
    -e 's/^ToolTipFontNameXft = "Inter:size=9"/ToolTipFontNameXft = "DejaVu Sans:size=9"/' \
    "$R/etc/X11/icewm/preferences"
cp "$ROOT/overlay/lite/etc/icewm/menu" "$R/etc/X11/icewm/menu"
cp "$ROOT/overlay/lite/etc/icewm/keys" "$R/etc/X11/icewm/keys"
printf '%s\n' '# Avvio sessione DinoLinux Lite.' 'dino-session &' \
    > "$R/etc/X11/icewm/startup"
chmod 0755 "$R/etc/X11/icewm/startup"

# SLiM carica un tema solo se nella sua directory trova panel.png: senza
# quel file torna al tema di default (sfondo verde, etichette inglesi).
# Il pannello e' il chrome generico di SLiM, non un'immagine di marca.
if [ -f "$R/usr/share/slim/themes/dino/slim.theme" ]; then
    cp "$R/usr/share/slim/themes/default/panel.png" \
        "$R/usr/share/slim/themes/dino/panel.png"
    # SLiM carica lo sfondo solo da <tema>/background.png.
    cp "$R/usr/share/dino/wallpaper/dark.png" \
        "$R/usr/share/slim/themes/dino/background.png"
fi

# Tema IceWM e tema GTK/icone: vengono da branding/install.sh.
mkdir -p "$R/usr/share/icewm/themes"
cp -a "$ROOT/branding/desktop/icewm/themes/Dino" "$R/usr/share/icewm/themes/" 2>/dev/null || true

# -- 6. utenti, gruppi, password ---------------------------------------------
log "configuro utenti e gruppi"
chroot "$R" /bin/sh -c "
set -e
for g in wheel sudo audio video plugdev netdev cdrom; do
    getent group \$g >/dev/null || groupadd \$g
done
id dino >/dev/null 2>&1 || \
    useradd -m -u 1000 -s /bin/sh -G wheel,sudo,audio,video,plugdev,netdev dino
usermod -aG wheel,sudo,audio,video,plugdev,netdev dino
printf 'root:%s\ndino:%s\n' '$PW' '$PW' | chpasswd
"
# Home e scheletro con l'avvio della sessione.
mkdir -p "$R/etc/skel/.icewm"
printf '%s\n' 'dino-session &' > "$R/etc/skel/.icewm/startup"
chmod 0755 "$R/etc/skel/.icewm/startup"
cp -a "$R/etc/skel/." "$R/home/dino/" 2>/dev/null || true
chown -R 1000:1000 "$R/home/dino"
chmod 0700 "$R/home/dino"

# -- 7. identita' e servizi di base ------------------------------------------
printf '%s\n' dinolinux > "$R/etc/hostname"
printf '127.0.0.1 localhost\n127.0.1.1 dinolinux\n::1 localhost\n' > "$R/etc/hosts"
chroot "$R" /bin/sh -c 'dbus-uuidgen > /etc/machine-id' 2>/dev/null || \
    printf 'dinolinux-lite-machine-id\n' > "$R/etc/machine-id"
printf 'LANG=C.UTF-8\n' > "$R/etc/default/locale"
ln -sfn /usr/share/zoneinfo/UTC "$R/etc/localtime" 2>/dev/null || true

cat > "$R/etc/os-release" <<EOF
NAME="DinoLinux"
PRETTY_NAME="DinoLinux $profile ($arch)"
ID=dinolinux
ID_LIKE=debian
VERSION="$VERSION"
VERSION_ID="$VERSION"
HOME_URL="https://dinolinux.org/"
PROFILE="$profile"
EOF

# Permessi dei file sensibili.
chmod 0600 "$R/etc/shadow"
chmod 0644 "$R/etc/passwd" "$R/etc/group" "$R/etc/os-release"
chmod 0440 "$R/etc/sudoers"
# iputils-ping ha bisogno di cap_net_raw: dpkg la mette come xattr, che
# qui non sempre arriva nel rootfs. setuid root funziona anche da squashfs.
chmod 4755 "$R/usr/bin/ping" 2>/dev/null || true
chmod 0700 "$R/root"
chmod 1777 "$R/tmp"
chmod 0751 "$R/var" 2>/dev/null || true

# -- 8. pulizia: via documentazione, cache e marche Debian ------------------
log "riduco il rootfs"
cleanup_chroot
trap - EXIT
chroot "$R" /bin/sh -c '
set -e
apt-get clean
rm -rf /var/lib/apt/lists/* /var/cache/apt/* /var/log/* /var/tmp/*
rm -rf /usr/share/doc/* /usr/share/man/* /usr/share/info/* /usr/share/lintian
rm -rf /usr/share/locale/* /usr/share/gnome/help
rm -rf /usr/share/backgrounds /usr/share/desktop-base /etc/desktop-base
rm -rf /usr/share/icons/Adwaita /usr/share/icons/HighContrast
rm -f /etc/apt/sources.list.d/* /etc/apt/sources.list 2>/dev/null || true
mkdir -p /usr/share/locale/C
' 2>/dev/null || true

log "rootfs Lite pronto: $R ($(du -sh "$R" | cut -f1))"
