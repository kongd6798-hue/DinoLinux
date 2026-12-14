#!/bin/sh
# branding/install.sh <rootfs> [core|lite|desktop]
# Copies the brand assets into an existing rootfs.
# It does not overwrite os-release: the overlay generates that file.
set -eu

ROOTFS=${1:?usage: branding/install.sh <rootfs> [profile]}
PROFILE=${2:-core}
HERE=$(cd "$(dirname "$0")" && pwd)

[ -d "$ROOTFS" ] || { echo "rootfs does not exist: $ROOTFS" >&2; exit 1; }
command -v install >/dev/null 2>&1 || { echo "install is needed (coreutils)" >&2; exit 1; }

put() { install -D -m "$2" "$1" "$ROOTFS$3"; }

# Logo and favicon.
for f in "$HERE"/logo/*.svg; do
    put "$f" 0644 "/usr/share/dino/logo/$(basename "$f")"
done
put "$HERE/logo/png/dinolinux-icon-256.png" 0644 /usr/share/pixmaps/dinolinux.png
put "$HERE/logo/png/dinolinux-mark-128.png" 0644 /usr/share/icons/hicolor/128x128/apps/dinolinux.png
put "$HERE/logo/favicon.svg" 0644 /usr/share/dino/logo/favicon.svg

# PNG copies of the logo and of the mark: the login screen (dino-greeter)
# draws them with Cairo, which reads PNG and not SVG.
put "$HERE/logo/png/dinolinux-logo-1024.png" 0644 \
    /usr/share/dino/logo/dinolinux-logo-1024.png
put "$HERE/logo/png/dinolinux-logo-dark-1024.png" 0644 \
    /usr/share/dino/logo/dinolinux-logo-dark-1024.png
put "$HERE/logo/png/dinolinux-mark-256.png" 0644 \
    /usr/share/dino/logo/png/dinolinux-mark-256.png

# Splash and wallpapers.
put "$HERE/boot/splash/splash-1920x1080.png" 0644 /usr/share/dino/splash.png
if [ "$PROFILE" = core ]; then
    exit 0
fi

put "$HERE/wallpaper/png/dinolinux-dark-1920x1080.png" 0644 /usr/share/dino/wallpaper/dark.png
put "$HERE/wallpaper/png/dinolinux-light-1920x1080.png" 0644 /usr/share/dino/wallpaper/light.png
put "$HERE"/wallpaper/png/dinolinux-dark-2560x1440.png 0644 /usr/share/dino/wallpaper/dark-1440p.png
put "$HERE"/wallpaper/png/dinolinux-dark-3840x2160.png 0644 /usr/share/dino/wallpaper/dark-4k.png

# Icon, GTK, Qt and cursor themes.
cp -a "$HERE/icons/Dino" "$ROOTFS/usr/share/icons/" 2>/dev/null || true
cp -a "$HERE/gtk/Dino" "$ROOTFS/usr/share/themes/" 2>/dev/null || true
mkdir -p "$ROOTFS/usr/share/dino/qt"
cp -a "$HERE/qt/." "$ROOTFS/usr/share/dino/qt/"

# GRUB: the theme also goes into /boot for disk installations.
mkdir -p "$ROOTFS/boot/grub/theme"
cp -a "$HERE/boot/grub/theme.txt" "$HERE/boot/grub/background.png" "$ROOTFS/boot/grub/theme/"

# Menu entries and launchers.
mkdir -p "$ROOTFS/usr/share/applications"
cp "$HERE/installer/xdg/." "$ROOTFS/usr/share/applications/" 2>/dev/null || true

if [ "$PROFILE" = desktop ]; then
    mkdir -p "$ROOTFS/etc/xdg/xfce4/xfconf/xfce-perchannel-xml"
    for f in xfce4-panel.xml xsettings.xml xfwm4.xml xfce4-desktop.xml; do
        cp "$HERE/desktop/xfce/$f" \
            "$ROOTFS/etc/xdg/xfce4/xfconf/xfce-perchannel-xml/$f"
    done
    mkdir -p "$ROOTFS/etc/greetd"
    cp "$HERE/login/greeter/config.toml" "$ROOTFS/etc/greetd/config.toml"
    cp "$HERE/login/greeter/greeting.txt" "$ROOTFS/etc/greetd/greeting.txt"
fi

if [ "$PROFILE" = lite ]; then
    mkdir -p "$ROOTFS/usr/share/icewm/themes" "$ROOTFS/etc/icewm"
    cp -a "$HERE/desktop/icewm/themes/Dino" "$ROOTFS/usr/share/icewm/themes/"
    cp "$HERE/desktop/icewm/preferences" "$ROOTFS/etc/icewm/preferences"
    cp "$HERE/desktop/icewm/menu" "$ROOTFS/etc/icewm/menu"
fi
