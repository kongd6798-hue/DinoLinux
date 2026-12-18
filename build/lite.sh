#!/bin/sh
# build/lite.sh <arch> <profile> - Lite profile rootfs (X11 + IceWM).
#
# The Lite profile uses Debian packages (glibc) as a base: building Xorg
# and GTK from source is not realistic for a live ISO. On top of the base
# we put our static binaries (s6, busybox, sudo), the users, the network
# and the existing brand assets.
#
# build/iso-lite.sh then packs the rootfs into squashfs.
set -eu
. "$(dirname "$0")/lib/common.sh"

arch=${1:-x86_64}
profile=${2:-lite}
load_arch "$arch"
load_profile "$profile"

[ "$arch" = x86_64 ] || die "the Lite profile is x86_64 only for now"
[ "$(id -u)" = 0 ] || die "build/lite.sh needs root (debootstrap and chroot)"

need_cmd debootstrap chroot mount umount chroot

SUITE=${LITE_SUITE:-trixie}
MIRROR=${LITE_MIRROR:-http://deb.debian.org/debian}
R="$OUT/rootfs/$arch/$profile"
CORE="$OUT/rootfs/$arch/core"
PW=${LITE_PASSWORD:-Dinol1nux2026}

[ -d "$CORE" ] || die "the Core rootfs is needed: run make rootfs-x86_64"

# -- 1. base Debian -----------------------------------------------------------
if [ ! -d "$R/etc" ] || [ "$FORCE" = 1 ]; then
    log "debootstrap $SUITE in $R"
    rm -rf "$R"
    mkdir -p "$(dirname "$R")"
    debootstrap --variant=minbase --arch=amd64 "$SUITE" "$R" "$MIRROR"
fi

# -- 2. profile packages ------------------------------------------------------
cleanup_chroot() {
    for d in dev/pts dev proc sys; do
        mountpoint -q "$R/$d" 2>/dev/null && umount -lf "$R/$d" 2>/dev/null || true
    done
}
trap cleanup_chroot EXIT

prepare_chroot() {
    # The final cleanup (section 8) deletes sources.list: without this
    # file a second build cannot find the packages.
    if [ ! -f "$R/etc/apt/sources.list" ]; then
        printf 'deb %s %s main\n' "$MIRROR" "$SUITE" > "$R/etc/apt/sources.list"
    fi
    # rm: in the rootfs /etc/resolv.conf is a link to /run/resolv.conf,
    # and cp would write into the host file.
    rm -f "$R/etc/resolv.conf"
    cp /etc/resolv.conf "$R/etc/resolv.conf"
    if ! mountpoint -q "$R/proc"; then mount -t proc proc "$R/proc"; fi
    if ! mountpoint -q "$R/sys"; then mount -t sysfs sysfs "$R/sys"; fi
    if ! mountpoint -q "$R/dev"; then mount --bind /dev "$R/dev"; fi
    if ! mountpoint -q "$R/dev/pts"; then mount --bind /dev/pts "$R/dev/pts"; fi
}

log "installing the Lite profile packages"
prepare_chroot
# Services must not start during the build (there is no running init).
printf '#!/bin/sh\nexit 101\n' > "$R/usr/sbin/policy-rc.d"
chmod 0755 "$R/usr/sbin/policy-rc.d"
# LITE_PACKAGES spans several lines: inside the chroot command the newlines
# would separate the packages from the commands. Put them on one line.
PKGS=$(printf '%s' "$LITE_PACKAGES" | tr '\n' ' ')
# shellcheck disable=SC2086
chroot "$R" /bin/sh -c "set -e
export DEBIAN_FRONTEND=noninteractive
# ForceIPv4: with AAAA only, the resolver of some hosts makes apt wait
# for minutes (or blocks it). This way the installation does not hang.
APT_OPTS='-o Acquire::ForceIPv4=true -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold'
apt-get \$APT_OPTS update -qq
apt-get install -y -qq --no-install-recommends \$APT_OPTS \\
    $PKGS
# SLiM is not used any more: dino-greeter owns the login. Purge it so an
# older rootfs does not start two login managers.
apt-get purge -y -qq slim 2>/dev/null || true
rm -rf /usr/share/slim /etc/slim.conf /etc/service/slim
apt-get clean" < /dev/null || die "Lite package installation failed"
rm -f "$R/usr/sbin/policy-rc.d"

# -- 3. static DinoLinux binaries ---------------------------------------------
log "adding init, s6, busybox, sudo and dino-power"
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

# -- 3b. kernel modules ------------------------------------------------------
log "installing kernel modules"
MODSRC="$OUT/kernel/$arch/modules"
if [ -d "$MODSRC/lib/modules" ]; then
    mkdir -p "$R/lib/modules" "$R/boot"
    cp -a "$MODSRC/lib/modules/." "$R/lib/modules/"
    if [ -f "$OUT/kernel/$arch/bzImage" ]; then
        cp "$OUT/kernel/$arch/bzImage" "$R/boot/vmlinuz"
    fi
    log "modules: $(ls "$R/lib/modules")"
fi

# -- 4. profile overlay -------------------------------------------------------
log "applying overlay/lite and overlay/base"
# Debian ships /etc/X11/Xresources as a directory; our overlay has a file.
rm -rf "$R/etc/X11/Xresources"
# Debian uses usrmerge: /sbin and /bin are links to usr/*. Copy to the real
# paths, not to the overlay directories.
mkdir -p "$R/usr/sbin" "$R/usr/bin" "$R/usr/share/xsessions" \
    "$R/etc/udhcpc" "$R/etc/service"
# Remove the symlink shipped by Debian (/usr/sbin/init -> systemd), or cp
# would write our script into the target of the link.
rm -f "$R/usr/sbin/init"
cp "$ROOT/overlay/lite/sbin/init" "$R/usr/sbin/init"
chmod 0755 "$R/usr/bin/dino-debug" 2>/dev/null || true
cp -a "$ROOT/overlay/lite/etc/." "$R/etc/"
# Lite uses dino-greeter on the X server: no getty on VT 1 and no LightDM.
rm -rf "$R/etc/service/getty-tty1" "$R/etc/service/lightdm" \
    "$R/etc/lightdm"
cp -a "$ROOT/overlay/lite/usr/bin/." "$R/usr/bin/"
chmod 0755 "$R/usr/bin/dino-debug" 2>/dev/null || true
cp -a "$ROOT/overlay/lite/usr/share/xsessions/." "$R/usr/share/xsessions/"
mkdir -p "$R/usr/share/applications" "$R/usr/share/dino/browser" "$R/usr/share/dino/installer"
cp -a "$ROOT/overlay/lite/usr/share/applications/." "$R/usr/share/applications/"
cp -a "$ROOT/overlay/lite/usr/share/dino/browser/." "$R/usr/share/dino/browser/"
cp -a "$ROOT/overlay/lite/usr/share/dino/installer/." "$R/usr/share/dino/installer/"
chmod 0644 "$R/usr/share/dino/browser/home.html" \
    "$R/usr/share/applications/dino-browser.desktop"
cp "$ROOT/overlay/base/etc/udhcpc/default.script" \
    "$R/etc/udhcpc/default.script"
cp "$ROOT/overlay/base/etc/sudoers" "$R/etc/sudoers"
chmod 0755 "$R/usr/sbin/init" "$R"/etc/service/*/run \
    "$R/usr/bin/dino-session" "$R/usr/bin/dino-wallpaper" \
    "$R/usr/bin/dino-terminal" "$R/usr/bin/dino-welcome" \
    "$R/usr/bin/dino" "$R/usr/bin/dino-browser" \
    "$R/usr/bin/dino-install" "$R/usr/bin/dino-install-tui" \
    "$R/usr/bin/dino-install-gui" \
    "$R/etc/dino/terminal.rc" "$R/etc/udhcpc/default.script" 2>/dev/null || true
# installer scripts must be executable too
find "$R/usr/share/dino/installer" -type f \( -name '*.sh' -o -name 'dino-install*' \) \
    -exec chmod 0755 {} \; 2>/dev/null || true

# /etc is inside the read-only squashfs: resolv.conf must point to
# /run (tmpfs). init writes the initial value, udhcpc the DHCP DNS.
# The file of this host (WSL, 10.255.255.254) must not go into the ISO.
rm -f "$R/etc/resolv.conf"
ln -sfn /run/resolv.conf "$R/etc/resolv.conf"

# -- 5. brand icons, themes and wallpapers ------------------------------------
log "installing the brand assets (lite)"
sh "$ROOT/branding/install.sh" "$R" lite

# IceWM: system configuration from /etc/X11/icewm, not /etc/icewm.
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
printf '%s\n' '# DinoLinux Lite session startup.' 'dino-session &' \
    > "$R/etc/X11/icewm/startup"
chmod 0755 "$R/etc/X11/icewm/startup"

# -- 5b. login screen ---------------------------------------------------------
# dino-greeter is one X11 client (Cairo + Pango). It is compiled here on the
# build host, where the X11, Cairo and Pango headers are; the rootfs carries
# the same libraries as Debian packages.
log "building dino-greeter"
command -v "${CC:-gcc}" >/dev/null 2>&1 || \
    die "gcc is needed to build dino-greeter"
command -v pkg-config >/dev/null 2>&1 || \
    die "pkg-config is needed to build dino-greeter"
GREETER_CFLAGS=$(pkg-config --cflags cairo pangocairo x11 2>/dev/null) || \
    die "missing headers: install libcairo2-dev libpango1.0-dev libx11-dev"
GREETER_LIBS=$(pkg-config --libs cairo pangocairo x11 2>/dev/null) || \
    die "missing libraries: install libcairo2-dev libpango1.0-dev libx11-dev"
# shellcheck disable=SC2086
"${CC:-gcc}" -O2 -o "$R/usr/bin/dino-greeter" \
    "$ROOT/packages/dino-greeter/greeter.c" $GREETER_CFLAGS $GREETER_LIBS \
    -lcrypt -lm || die "dino-greeter did not build"
chmod 0755 "$R/usr/bin/dino-greeter"

# dino-shell: the dock on the left, the panel at the bottom, the menu.
log "building dino-shell"
SHELL_FLAGS=$(pkg-config --cflags cairo pangocairo x11 xext 2>/dev/null) || \
    die "missing headers: install libcairo2-dev libpango1.0-dev libx11-dev"
SHELL_LIBS=$(pkg-config --libs cairo pangocairo x11 xext 2>/dev/null) || \
    die "missing libraries: install libcairo2-dev libpango1.0-dev libx11-dev"
# shellcheck disable=SC2086
"${CC:-gcc}" -O2 -o "$R/usr/bin/dino-shell" \
    "$ROOT/packages/dino-shell/shell.c" $SHELL_FLAGS $SHELL_LIBS -lm || \
    die "dino-shell did not build"
chmod 0755 "$R/usr/bin/dino-shell"

# dino-browser: WebKitGTK does the web engine; packages/dino-browser adds the
# Dino interface and the browser basics. The rootfs carries the same
# WebKitGTK and GTK 3 libraries as Debian packages.
log "building dino-browser"
BROWSER_FLAGS=$(pkg-config --cflags gtk+-3.0 webkit2gtk-4.1 2>/dev/null) || \
    die "missing headers: install libgtk-3-dev libwebkit2gtk-4.1-dev"
BROWSER_LIBS=$(pkg-config --libs gtk+-3.0 webkit2gtk-4.1 2>/dev/null) || \
    die "missing libraries: install libgtk-3-dev libwebkit2gtk-4.1-dev"
# shellcheck disable=SC2086
"${CC:-gcc}" -O2 -o "$R/usr/bin/dino-browser" \
    "$ROOT/packages/dino-browser/browser.c" $BROWSER_FLAGS $BROWSER_LIBS -lm || \
    die "dino-browser did not build"
chmod 0755 "$R/usr/bin/dino-browser"

# The shell draws icons from PNG: Cairo has no SVG loader. Rasterise the
# Dino SVG set once, here on the build host.
log "rasterising the Dino icons"
command -v rsvg-convert >/dev/null 2>&1 || \
    die "rsvg-convert is needed for the icons: install librsvg2-bin"
mkdir -p "$R/usr/share/dino/icons/png"
for svg in "$ROOT"/branding/icons/Dino/scalable/*/*.svg; do
    [ -f "$svg" ] || continue
    name=$(basename "$svg" .svg)
    rsvg-convert -w 96 -h 96 -o "$R/usr/share/dino/icons/png/$name.png" "$svg" || \
        die "rsvg-convert failed on $svg"
done
cp "$ROOT/branding/logo/png/dinolinux-icon-128.png" \
    "$R/usr/share/dino/icons/png/dinolinux.png"

# The greeter reads the same catalogues as the rest of the system.
if command -v python3 >/dev/null 2>&1; then
    ( cd "$ROOT" && python3 i18n/tools/build.py >/dev/null )
    mkdir -p "$R/usr/share/dino/locale" "$R/usr/share/dino/lib"
    cp "$ROOT"/out/locale/*.json "$R/usr/share/dino/locale/"
    cp "$ROOT/i18n/lib/i18n.sh" "$R/usr/share/dino/lib/i18n.sh"
fi

# The chosen language lives in /etc/dino/locale. /etc is read-only on the
# live image, so the file points to /run like resolv.conf: an installer or a
# test can change it, and the greeter reads it at start.
mkdir -p "$R/etc/dino"
ln -sfn /run/dino-locale "$R/etc/dino/locale"
printf 'en_US\n' > "$R/etc/dino/locale.default"

# IceWM theme and GTK/icon theme: they come from branding/install.sh.
mkdir -p "$R/usr/share/icewm/themes"
cp -a "$ROOT/branding/desktop/icewm/themes/Dino" "$R/usr/share/icewm/themes/" 2>/dev/null || true

# -- 6. users, groups, passwords ----------------------------------------------
log "configuring users and groups"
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
# Home and skeleton with the session startup.
mkdir -p "$R/etc/skel/.icewm"
printf '%s\n' 'dino-session &' > "$R/etc/skel/.icewm/startup"
chmod 0755 "$R/etc/skel/.icewm/startup"
cp -a "$R/etc/skel/." "$R/home/dino/" 2>/dev/null || true
chown -R 1000:1000 "$R/home/dino"
chmod 0700 "$R/home/dino"

# -- 7. identity and base services --------------------------------------------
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

# Mount point for the installer target.
mkdir -p "$R/target"
chmod 0755 "$R/target"

# Permissions of the sensitive files.
chmod 0600 "$R/etc/shadow"
chmod 0644 "$R/etc/passwd" "$R/etc/group" "$R/etc/os-release"
chmod 0440 "$R/etc/sudoers"
# iputils-ping needs cap_net_raw: dpkg sets it as an xattr, which does not
# always reach the rootfs here. setuid root also works from squashfs.
chmod 4755 "$R/usr/bin/ping" 2>/dev/null || true
chmod 0700 "$R/root"
chmod 1777 "$R/tmp"
chmod 0751 "$R/var" 2>/dev/null || true

# -- 8. cleanup: remove docs, cache and Debian branding -----------------------
log "shrinking the rootfs"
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

log "Lite rootfs ready: $R ($(du -sh "$R" | cut -f1))"
