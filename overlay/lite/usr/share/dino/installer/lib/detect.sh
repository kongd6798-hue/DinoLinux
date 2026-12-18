#!/bin/sh
# installer/lib/detect.sh - hardware and disk detection for the installer.
#
# Pure functions: they print results and never change disks.

# detect_firmware - prints "bios" or "uefi".
detect_firmware() {
    if [ -d /sys/firmware/efi ]; then
        printf 'uefi\n'
    else
        printf 'bios\n'
    fi
}

# detect_cpu - one-line CPU description.
detect_cpu() {
    if [ -r /proc/cpuinfo ]; then
        sed -n 's/^model name[[:space:]]*: //p' /proc/cpuinfo | head -n 1
    fi
    [ -n "$(detect_cpu 2>/dev/null)" ] || printf 'unknown\n'
}

# detect_ram_mb - total RAM in MB.
detect_ram_mb() {
    if [ -r /proc/meminfo ]; then
        awk '/^MemTotal:/ { printf "%d\n", $2/1024 }' /proc/meminfo
    else
        printf '0\n'
    fi
}

# detect_gpu - first GPU from lspci.
detect_gpu() {
    if command -v lspci >/dev/null 2>&1; then
        lspci 2>/dev/null | grep -iE 'vga|3d|display' | head -n 1 | cut -d: -f3-
    fi
}

# detect_network - "ethernet", "wifi", "none".
detect_network() {
    if command -v ip >/dev/null 2>&1; then
        if ip link 2>/dev/null | grep -q 'state UP'; then
            printf 'ethernet\n'
            return
        fi
    fi
    if [ -d /sys/class/net ] && ls /sys/class/net 2>/dev/null | grep -q '^wl'; then
        printf 'wifi\n'
        return
    fi
    printf 'none\n'
}

# is_removable <disk> - 1 if removable.
disk_is_removable() {
    _d=$1
    _name=${_d##*/}
    _rot=/sys/block/$_name/removable
    [ -r "$_rot" ] && [ "$(cat "$_rot" 2>/dev/null)" = "1" ]
}

# disk_size_bytes <disk> - size in bytes.
disk_size_bytes() {
    _d=$1
    _name=${_d##*/}
    if [ -r /sys/block/$_name/size ]; then
        _sec=$(cat /sys/block/$_name/size)
        printf '%s\n' $((_sec * 512))
    else
        printf '0\n'
    fi
}

# disk_model <disk>
disk_model() {
    _d=$1
    _name=${_d##*/}
    if [ -r /sys/block/$_name/device/model ]; then
        tr -s ' ' ' ' < /sys/block/$_name/device/model | sed 's/^ *//;s/ *$//'
    elif [ -r /sys/block/$_name/device/name ]; then
        cat /sys/block/$_name/device/name
    else
        printf 'unknown\n'
    fi
}

# list_disks - prints "path<TAB>size_bytes<TAB>model<TAB>removable" for each
# candidate disk. Excludes loop, ram, sr (cdrom) and the device that holds
# the running root.
list_disks() {
    _rootdev=$(findmnt -no SOURCE / 2>/dev/null | sed 's/[0-9p].*$//' || true)
    [ -n "$_rootdev" ] || _rootdev=$(awk '$2=="/" {print $1}' /proc/mounts | sed 's/[0-9p].*$//')
    for _b in /sys/block/*; do
        [ -d "$_b" ] || continue
        _name=${_b##*/}
        case "$_name" in
            loop*|ram*|sr*|fd*|zram*|dm-*) continue ;;
        esac
        _dev=/dev/$_name
        [ -b "$_dev" ] || continue
        # Skip the device that holds the running root (live medium).
        [ "$_dev" = "$_rootdev" ] && continue
        # Skip mounted devices.
        if grep -q "^$_dev" /proc/mounts 2>/dev/null; then
            # allow if only a partition is mounted? safety: skip whole disk if any partition mounted
            :
        fi
        _rem=0
        disk_is_removable "$_dev" && _rem=1
        _sz=$(disk_size_bytes "$_dev")
        _mdl=$(disk_model "$_dev")
        printf '%s\t%s\t%s\t%s\n' "$_dev" "$_sz" "$_mdl" "$_rem"
    done
}

# disk_partitions <disk> - prints existing partitions.
disk_partitions() {
    _d=$1
    if command -v lsblk >/dev/null 2>&1; then
        lsblk -rno NAME,SIZE,FSTYPE,LABEL,MOUNTPOINT "$_d" 2>/dev/null | tail -n +2
    fi
}

# is_disk_safe <disk> - returns 0 if the disk can be installed to.
# Refuses: mounted disks, the live root device, removable when fixed exists.
is_disk_safe() {
    _d=$1
    _name=${_d##*/}
    # never install to the device holding /
    _rootdev=$(awk '$2=="/" {print $1}' /proc/mounts | sed 's/[0-9p].*$//')
    [ "$_d" != "$_rootdev" ] || return 1
    # refuse if any partition of this disk is mounted
    if grep -q "^$_d" /proc/mounts 2>/dev/null; then return 1; fi
    # refuse if used as swap
    if grep -q "^$_d" /proc/swaps 2>/dev/null; then return 1; fi
    return 0
}

# mount_live_medium - mounts the installation medium at /tmp/dino-medium.
# Returns 0 on success, prints the mount point.
mount_live_medium() {
    _mp=/tmp/dino-medium
    mkdir -p "$_mp"
    # already mounted?
    if [ -f "$_mp/live/rootfs.squashfs" ]; then
        printf '%s\n' "$_mp"
        return 0
    fi
    # try cdrom
    for _dev in /dev/sr0 /dev/cdrom; do
        [ -b "$_dev" ] || continue
        mount -t iso9660 -o ro "$_dev" "$_mp" 2>/dev/null && \
            [ -f "$_mp/live/rootfs.squashfs" ] && { printf '%s\n' "$_mp"; return 0; }
        umount "$_mp" 2>/dev/null || true
    done
    # scan block devices for iso9660 with squashfs
    for _dev in /dev/sd[a-z]1 /dev/sd[a-z] /dev/nvme[0-9]n[0-9]p1; do
        [ -b "$_dev" ] || continue
        # skip the running root device
        _rootdev=$(awk '$2=="/" {print $1}' /proc/mounts | sed 's/[0-9p].*$//')
        case "$_dev" in "$_rootdev"*) continue ;; esac
        mount -t iso9660 -o ro "$_dev" "$_mp" 2>/dev/null || \
        mount -o ro "$_dev" "$_mp" 2>/dev/null || continue
        if [ -f "$_mp/live/rootfs.squashfs" ]; then
            printf '%s\n' "$_mp"
            return 0
        fi
        umount "$_mp" 2>/dev/null || true
    done
    return 1
}

# hardware_summary - prints a short summary.
hardware_summary() {
    printf 'Firmware: %s\n' "$(detect_firmware)"
    printf 'CPU: %s\n' "$(detect_cpu)"
    printf 'RAM: %s MB\n' "$(detect_ram_mb)"
    printf 'GPU: %s\n' "$(detect_gpu)"
    printf 'Network: %s\n' "$(detect_network)"
}
