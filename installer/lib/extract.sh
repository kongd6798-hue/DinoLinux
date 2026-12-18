#!/bin/sh
# installer/lib/extract.sh - extract the rootfs and configure the target.

extract_rootfs() {
    # extract_rootfs <medium_mountpoint_or_empty> <target>
    _mp=${1:-}; _target=$2
    mkdir -p "$_target"
    log_step "Extracting rootfs to $_target"
    if [ -n "$_mp" ] && [ -f "$_mp/live/rootfs.squashfs" ] && command -v unsquashfs >/dev/null 2>&1; then
        unsquashfs -f -d "$_target" "$_mp/live/rootfs.squashfs" >/dev/null 2>&1 || \
            unsquashfs -d "$_target" "$_mp/live/rootfs.squashfs"
    else
        # Copy the running live root, excluding virtual and special mounts.
        for _d in /proc /sys /dev /run /tmp /mnt /target /media /cdrom /live; do
            mkdir -p "$_target$_d" 2>/dev/null || true
        done
        # rsync if available, else tar over the root.
        if command -v rsync >/dev/null 2>&1; then
            rsync -aHAX --exclude=/proc --exclude=/sys --exclude=/dev \
                --exclude=/run --exclude=/tmp --exclude=/mnt --exclude=/target \
                --exclude=/media --exclude=/cdrom --exclude=/live / "$_target"/
        else
            tar -C / -cf - \
                --exclude=./proc --exclude=./sys --exclude=./dev \
                --exclude=./run --exclude=./tmp --exclude=./mnt --exclude=./target \
                --exclude=./media --exclude=./cdrom --exclude=./live . 2>/dev/null \
                | tar -C "$_target" -xf -
        fi
    fi
    sync
    log_percent 40 "rootfs extracted"
}

mount_target() {
    # mount_target <rootdev> <espdev_or_empty> <target>
    _root=$1; _esp=$2; _target=$3
    mkdir -p "$_target"
    mount "$_root" "$_target"
    if [ -n "$_esp" ]; then
        mkdir -p "$_target/boot/efi"
        mount "$_esp" "$_target/boot/efi"
    fi
}

unmount_target() {
    _target=$1
    # unmount in reverse
    for m in "$_target/boot/efi" "$_target/boot" "$_target"; do
        mountpoint -q "$m" 2>/dev/null && umount "$m" 2>/dev/null || true
    done
}

install_kernel() {
    # install_kernel <medium_mountpoint_or_empty> <target>
    _mp=${1:-}; _target=$2
    _vmlinuz=
    if [ -n "$_mp" ] && [ -f "$_mp/boot/vmlinuz" ]; then
        _vmlinuz=$_mp/boot/vmlinuz
    elif [ -f /boot/vmlinuz ]; then
        _vmlinuz=/boot/vmlinuz
    fi
    [ -n "$_vmlinuz" ] || { log_warn "kernel not found"; return 0; }
    _ver=$(strings "$_vmlinuz" 2>/dev/null | grep -E '^[0-9]+\.[0-9]+' | head -n 1)
    [ -n "$_ver" ] || _ver=$(uname -r)
    mkdir -p "$_target/boot"
    cp "$_vmlinuz" "$_target/boot/vmlinuz-$_ver" 2>/dev/null || cp "$_vmlinuz" "$_target/boot/vmlinuz"
    # modules from rootfs already present; if medium has modules, copy
    if [ -d "$_mp/lib/modules" ]; then
        cp -a "$_mp/lib/modules/." "$_target/lib/modules/" 2>/dev/null || true
    fi
    log_step "Kernel installed"
}

_fs_uuid() {
    # _fs_uuid <device> - print the filesystem UUID, or nothing on failure.
    _dev=$1
    # util-linux / e2fsprogs blkid via absolute paths: the live image's
    # busybox blkid has no -s/-o options and would make us exit with set -e.
    for _b in /sbin/blkid /usr/sbin/blkid /bin/blkid /usr/bin/blkid; do
        [ -x "$_b" ] || continue
        _u=$("$_b" -s UUID -o value "$_dev" 2>/dev/null || true)
        [ -n "$_u" ] && { printf '%s\n' "$_u"; return 0; }
    done
    _u=$(busybox blkid "$_dev" 2>/dev/null | sed -n 's/.*UUID="\([^"]*\)".*/\1/p')
    [ -n "$_u" ] && { printf '%s\n' "$_u"; return 0; }
    _u=$(lsblk -no UUID "$_dev" 2>/dev/null | head -n 1 | tr -d '[:space:]')
    [ -n "$_u" ] && { printf '%s\n' "$_u"; return 0; }
    return 1
}

generate_fstab() {
    # generate_fstab <target> <rootdev> <espdev_or_empty> <swapdev_or_empty>
    _target=$1; _root=$2; _esp=$3; _swap=$4
    _root_uuid=$(_fs_uuid "$_root" || true)
    [ -n "$_root_uuid" ] || { log_error "cannot read UUID of $_root"; return 1; }
    {
        printf '# /etc/fstab - DinoLinux\n'
        printf 'UUID=%s  /  ext4  defaults,noatime  0 1\n' "$_root_uuid"
        if [ -n "$_esp" ]; then
            _esp_uuid=$(_fs_uuid "$_esp" || true)
            [ -n "$_esp_uuid" ] &&
                printf 'UUID=%s  /boot/efi  vfat  defaults  0 2\n' "$_esp_uuid"
        fi
        if [ -n "$_swap" ]; then
            _swap_uuid=$(_fs_uuid "$_swap" || true)
            [ -n "$_swap_uuid" ] &&
                printf 'UUID=%s  none  swap  sw  0 0\n' "$_swap_uuid"
        fi
        printf 'tmpfs  /tmp  tmpfs  defaults,nosuid,nodev  0 0\n'
    } > "$_target/etc/fstab"
    log_step "fstab generated"
}

configure_system() {
    # configure_system <target> <conf_file>
    _target=$1; _conf=$2
    # hostname
    _host=$(sed -n 's/^HOSTNAME=//p' "$_conf" | tail -n 1)
    [ -n "$_host" ] || _host=dino-pc
    printf '%s\n' "$_host" > "$_target/etc/hostname"
    printf '127.0.0.1 localhost\n127.0.1.1 %s\n::1 localhost\n' "$_host" > "$_target/etc/hosts"
    # apply region (locale, keyboard, timezone)
    if [ -f installer/lib/region.sh ]; then
        . installer/lib/region.sh
    elif [ -f /usr/share/dino/installer/lib/region.sh ]; then
        . /usr/share/dino/installer/lib/region.sh
    elif [ -f /usr/lib/dino/installer/lib/region.sh ]; then
        . /usr/lib/dino/installer/lib/region.sh
    fi
    region_apply "$_conf" "$_target" 2>/dev/null || true
    # remove live-only default dino account with shared test password
    if grep -q '^dino:' "$_target/etc/passwd" 2>/dev/null; then
        sed -i '/^dino:/d' "$_target/etc/passwd"
        sed -i '/^dino:/d' "$_target/etc/shadow" 2>/dev/null || true
        sed -i '/^dino:/d' "$_target/etc/group" 2>/dev/null || true
        rm -rf "$_target/home/dino" 2>/dev/null || true
    fi
    # remove installer desktop entry from installed system
    rm -f "$_target/usr/share/applications/dino-install.desktop" 2>/dev/null || true
    rm -rf "$_target/etc/skel/Desktop" 2>/dev/null || true
    log_step "System configured"
}

configure_users() {
    # configure_users <target> <conf_file>
    _target=$1; _conf=$2
    if [ -f installer/lib/users.sh ]; then
        . installer/lib/users.sh
    elif [ -f /usr/share/dino/installer/lib/users.sh ]; then
        . /usr/share/dino/installer/lib/users.sh
    elif [ -f /usr/lib/dino/installer/lib/users.sh ]; then
        . /usr/lib/dino/installer/lib/users.sh
    fi
    users_apply "$_conf" "$_target"
    log_step "Users created"
}
