#!/bin/sh
# installer/lib/partition.sh - partitioning helpers (erase-whole-disk scheme).
#
# Safety: these functions never run unless DINO_CONFIRM=INSTALL is set in the
# environment by the front end after the user types INSTALL.

partition_disk() {
    # partition_disk <disk> <firmware> <swap_mode>
    _disk=$1
    _fw=$2
    _swap=${3:-none}
    is_disk_safe "$_disk" || { log_error "disk not safe: $_disk"; return 1; }
    [ "${DINO_CONFIRM:-}" = "INSTALL" ] || { log_error "missing INSTALL confirmation"; return 1; }

    log_step "Wiping $_disk"
    wipefs -a "$_disk" 2>&1 | tee -a "$DINO_INSTALL_LOG" || true
    # remove old partition table
    dd if=/dev/zero of="$_disk" bs=1M count=10 2>/dev/null || true
    sync

    case "$_fw" in
        uefi)
            log_step "Creating GPT on $_disk (UEFI)"
            parted -s "$_disk" mklabel gpt
            parted -s "$_disk" mkpart ESP fat32 1MiB 301MiB
            parted -s "$_disk" set 1 esp on
            parted -s "$_disk" set 1 boot on
            if [ "$_swap" != "none" ]; then
                parted -s "$_disk" mkpart primary linux-swap 301MiB 2349MiB
                parted -s "$_disk" mkpart primary ext4 2349MiB 100%
                _rootpart=3
            else
                parted -s "$_disk" mkpart primary ext4 301MiB 100%
                _rootpart=2
            fi
            ;;
        *)
            log_step "Creating MBR on $_disk (BIOS)"
            parted -s "$_disk" mklabel msdos
            if [ "$_swap" != "none" ]; then
                parted -s "$_disk" mkpart primary ext4 1MiB 513MiB
                parted -s "$_disk" mkpart primary linux-swap 513MiB 2561MiB
                parted -s "$_disk" mkpart primary ext4 2561MiB 100%
                _rootpart=3
            else
                parted -s "$_disk" mkpart primary ext4 1MiB 100%
                parted -s "$_disk" set 1 boot on
                _rootpart=1
            fi
            ;;
    esac
    sync
    partprobe "$_disk" 2>/dev/null || true
    sleep 1

    # resolve partition device names (handle nvme p1 etc.)
    _p1=$(_part "$_disk" 1)
    _rootpartdev=$(_part "$_disk" "$_rootpart")
    if [ "$_fw" = "uefi" ]; then
        _esp=$_p1
        printf 'ESP=%s\nROOT=%s\n' "$_esp" "$_rootpartdev" >> "${DINO_PARTS_FILE:-/tmp/dino-parts}"
    else
        printf 'ROOT=%s\n' "$_rootpartdev" >> "${DINO_PARTS_FILE:-/tmp/dino-parts}"
    fi
    [ "$_swap" != "none" ] && {
        _swappart=$(_part "$_disk" 2)
        [ "$_fw" = "uefi" ] && _swappart=$(_part "$_disk" 2)
        printf 'SWAP=%s\n' "$_swappart" >> "${DINO_PARTS_FILE:-/tmp/dino-parts}"
    }
    log_step "Partitioning done: root=$_rootpartdev"
}

_part() {
    # _part <disk> <n>
    _d=$1; _n=$2
    case "$_d" in
        *nvme*|*mmcblk*) printf '%sp%s\n' "$_d" "$_n" ;;
        *) printf '%s%s\n' "$_d" "$_n" ;;
    esac
}

format_partitions() {
    # format_partitions <firmware>
    . "${DINO_PARTS_FILE:-/tmp/dino-parts}" 2>/dev/null || true
    if [ -n "${ESP:-}" ]; then
        log_step "Formatting ESP $ESP (FAT32)"
        mkfs.vfat -F 32 -n DINOLINUX "$ESP" >/dev/null 2>&1 || mkfs.fat -F 32 -n DINOLINUX "$ESP"
    fi
    log_step "Formatting root ${ROOT} (ext4)"
    mkfs.ext4 -F -L dinolinux-root "$ROOT" >/dev/null
    if [ -n "${SWAP:-}" ]; then
        mkswap -L dinolinux-swap "$SWAP" >/dev/null 2>&1 || true
    fi
    sync
}
