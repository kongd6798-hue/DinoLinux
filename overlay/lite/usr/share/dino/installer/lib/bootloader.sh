#!/bin/sh
# installer/lib/bootloader.sh - GRUB installation for BIOS and UEFI.

_run_logged() {
    # _run_logged <outfile> <command...> - run, copy the output to the log,
    # and return the command's real exit code (a plain "| tee" would hide it).
    _out=$1; shift
    if "$@" > "$_out" 2>&1; then _rc=0; else _rc=$?; fi
    cat "$_out" 2>/dev/null | tee -a "$DINO_INSTALL_LOG" || true
    return $_rc
}

install_bootloader() {
    # install_bootloader <target> <disk> <firmware>
    _target=$1; _disk=$2; _fw=$3
    log_step "Installing GRUB ($_fw)"
    mount --bind /dev "$_target/dev" 2>/dev/null || true
    mount --bind /proc "$_target/proc" 2>/dev/null || true
    mount --bind /sys "$_target/sys" 2>/dev/null || true
    _out=$(mktemp)
    if [ "$_fw" = "uefi" ]; then
        # mount efivars if not mounted
        if [ ! -d /sys/firmware/efi/efivars ] || ! mountpoint -q /sys/firmware/efi/efivars 2>/dev/null; then
            mount -t efivarfs efivarfs /sys/firmware/efi/efivars 2>/dev/null || true
        fi
        _grubtarget=x86_64-efi
        [ "$(uname -m)" = "i686" ] && _grubtarget=i386-efi
        # --force-extra-removable also writes EFI/BOOT/BOOTX64.EFI: the
        # firmware boots it even when the NVRAM entry cannot be set
        # (for example when efivarfs is not available).
        if ! _run_logged "$_out" chroot "$_target" grub-install --target="$_grubtarget" \
            --efi-directory=/boot/efi --bootloader-id=DinoLinux \
            --force-extra-removable --recheck "$_disk"; then
            log_warn "grub-install efi failed; trying removable"
            if ! _run_logged "$_out" chroot "$_target" grub-install --target="$_grubtarget" \
                --efi-directory=/boot/efi --removable --recheck "$_disk"; then
                log_error "grub-install (UEFI) failed"
                rm -f "$_out"
                for m in dev proc sys; do umount "$_target/$m" 2>/dev/null || true; done
                return 1
            fi
        fi
    else
        if ! _run_logged "$_out" chroot "$_target" grub-install --target=i386-pc "$_disk"; then
            log_error "grub-install (BIOS) failed"
            rm -f "$_out"
            for m in dev proc sys; do umount "$_target/$m" 2>/dev/null || true; done
            return 1
        fi
    fi
    # generate config
    if ! _run_logged "$_out" chroot "$_target" grub-mkconfig -o /boot/grub/grub.cfg; then
        if ! _run_logged "$_out" chroot "$_target" update-grub; then
            log_warn "grub configuration failed"
        fi
    fi
    rm -f "$_out"
    # cleanup binds
    for m in dev proc sys; do umount "$_target/$m" 2>/dev/null || true; done
    sync
    log_step "Bootloader installed"
}

check_bootloader() {
    # check_bootloader <target> <firmware>
    _target=$1; _fw=$2
    if [ "$_fw" = "uefi" ]; then
        [ -f "$_target/boot/efi/EFI/DinoLinux/grubx64.efi" ] || \
        [ -f "$_target/boot/efi/EFI/BOOT/BOOTX64.EFI" ]
    else
        [ -f "$_target/boot/grub/i386-pc/core.img" ] || [ -f "$_target/boot/grub/grub.cfg" ]
    fi
}
