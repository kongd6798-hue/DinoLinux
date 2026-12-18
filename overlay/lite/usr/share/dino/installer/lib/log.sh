#!/bin/sh
# installer/lib/log.sh - logging for the DinoLinux installer.
#
# The engine writes every step to /var/log/dino-install.log and mirrors a
# short status line to the terminal (and to tty2 when available).

: "${DINO_INSTALL_LOG:=/var/log/dino-install.log}"
: "${DINO_INSTALL_TTY:=/dev/tty2}"

log_init() {
    mkdir -p "$(dirname "$DINO_INSTALL_LOG")" 2>/dev/null || true
    : > "$DINO_INSTALL_LOG" 2>/dev/null || true
    log_info "DinoLinux installer started: $(date -u 2>/dev/null || echo unknown)"
}

log_info() { printf '%s\n' "$*" | tee -a "$DINO_INSTALL_LOG" 2>/dev/null || printf '%s\n' "$*"; }
log_warn() { printf 'WARNING: %s\n' "$*" | tee -a "$DINO_INSTALL_LOG" >&2; }
log_error() { printf 'ERROR: %s\n' "$*" | tee -a "$DINO_INSTALL_LOG" >&2; }
log_step() { printf '==> %s\n' "$*" | tee -a "$DINO_INSTALL_LOG"; }
log_cmd() {
    printf '+ %s\n' "$*" >> "$DINO_INSTALL_LOG" 2>/dev/null || true
    "$@"
}
log_to_tty() {
    if [ -w "$DINO_INSTALL_TTY" ]; then
        printf '%s\n' "$*" > "$DINO_INSTALL_TTY" 2>/dev/null || true
    fi
}
log_percent() {
    # log_percent <percent> <message>
    _p=$1; shift
    printf 'PROGRESS %s %s\n' "$_p" "$*" | tee -a "$DINO_INSTALL_LOG"
    [ -n "${DINO_PROGRESS_FIFO:-}" ] && [ -p "$DINO_PROGRESS_FIFO" ] && \
        printf '%s\n' "$_p" > "$DINO_PROGRESS_FIFO" 2>/dev/null || true
}
