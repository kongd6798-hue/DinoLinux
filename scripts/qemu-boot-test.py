#!/usr/bin/env python3
"""DinoLinux - test di boot automatico in QEMU.

Avvia la ISO, segue la console seriale, entra come root, esegue comandi di
prova, riavvia (opzionale) e spegne il sistema.

    python3 scripts/qemu-boot-test.py --iso out/iso/x86_64/core/latest.iso
    python3 scripts/qemu-boot-test.py --iso ... --uefi
    python3 scripts/qemu-boot-test.py --iso ... --reboot
    python3 scripts/qemu-boot-test.py --iso ... --log out/test-bios.log

Codici di uscita: 0 = tutti i controlli superati, 1 = almeno uno fallito,
2 = errore di configurazione (file o comandi mancanti).

Richiede solo Python 3 e QEMU: nessun modulo esterno.
"""

import argparse
import os
import select
import shutil
import subprocess
import sys
import tempfile
import time

LOGIN_PROMPT = "login:"
SHELL_PROMPT = "# "
POWEROFF_MARKER = "Power down"


class BootTest:
    def __init__(self, args):
        self.args = args
        self.log = []
        self.failures = []
        self.tmp = None

    # -- output ---------------------------------------------------------
    def write(self, text):
        self.log.append(text)
        if not self.args.quiet:
            sys.stdout.write(text)
            sys.stdout.flush()

    def ok(self, name, detail=""):
        print("PASS  %-18s %s" % (name, detail))

    def fail(self, name, detail=""):
        self.failures.append(name)
        print("FAIL  %-18s %s" % (name, detail))

    # -- qemu -----------------------------------------------------------
    def qemu_cmd(self):
        cmd = [
            self.args.qemu,
            "-m", str(self.args.ram),
            "-monitor", "none",
            "-display", "none",
            "-serial", "stdio",
            "-cdrom", self.args.iso,
        ]
        if not self.args.reboot:
            # Con --reboot la macchina deve poter ripartire una seconda volta.
            cmd += ["-no-reboot"]
        if self.args.uefi:
            code = "/usr/share/OVMF/OVMF_CODE_4M.fd"
            vars_src = "/usr/share/OVMF/OVMF_VARS_4M.fd"
            if not (os.path.exists(code) and os.path.exists(vars_src)):
                raise SystemExit("test: manca OVMF in /usr/share/OVMF (pacchetto ovmf)")
            self.tmp = tempfile.mkdtemp(prefix="dino-ovmf-")
            vars_copy = os.path.join(self.tmp, "OVMF_VARS.fd")
            shutil.copyfile(vars_src, vars_copy)
            cmd += [
                "-drive", "if=pflash,format=raw,readonly=on,file=%s" % code,
                "-drive", "if=pflash,format=raw,file=%s" % vars_copy,
            ]
        if self.args.kvm:
            cmd += ["-enable-kvm", "-cpu", "host"]
        return cmd

    # -- serial ---------------------------------------------------------
    def read_until(self, pattern, timeout):
        """Legge dalla seriale finche' pattern non compare. Ritorna il testo
        letto, oppure None se il pattern non arriva entro il tempo dato."""
        deadline = time.time() + timeout
        seen = ""
        while time.time() < deadline:
            wait = min(0.5, max(0.05, deadline - time.time()))
            ready, _, _ = select.select([self.proc.stdout], [], [], wait)
            if not ready:
                if self.proc.poll() is not None:
                    break
                continue
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk:
                break
            text = chunk.decode("utf-8", "replace")
            seen += text
            self.write(text)
            if pattern is not None and pattern.lower() in seen.lower():
                return seen
        if pattern is None:
            return seen
        return None

    def send(self, text):
        self.proc.stdin.write(text.encode())
        self.proc.stdin.flush()

    def run_cmd(self, command):
        """Esegue un comando nella shell di root e ritorna l'output letto."""
        self.send(command + "\n")
        return self.read_until(SHELL_PROMPT, 15)

    # -- passi ----------------------------------------------------------
    def login(self, tag):
        """Attende il prompt, entra come root. True se la shell risponde."""
        text = self.read_until(LOGIN_PROMPT, self.args.timeout)
        if text is None:
            self.fail("login prompt" + tag, "assente entro %ds" % self.args.timeout)
            return False
        self.ok("login prompt" + tag)

        self.send("root\n")
        # Il login chiede sempre la password (fase 2A).
        if self.read_until("assword:", 20) is not None:
            self.send(self.args.password + "\n")
        text = self.read_until(SHELL_PROMPT, 20)
        if text is None:
            self.fail("shell" + tag, "nessun prompt dopo il login")
            return False
        self.ok("shell" + tag)
        return True

    def checks(self, tag=""):
        text = self.run_cmd("cat /proc/1/comm")
        (self.ok if text and "s6-svscan" in text else self.fail)("pid1" + tag)

        text = self.run_cmd("uname -r")
        (self.ok if text and "6.12" in text else self.fail)("kernel" + tag)

        text = self.run_cmd("echo KEYBOARD_OK")
        (self.ok if text and "KEYBOARD_OK" in text else self.fail)("keyboard" + tag)

        text = self.run_cmd("cat /etc/dino/profile")
        (self.ok if text and "core" in text else self.fail)("profile" + tag)

        text = self.run_cmd("s6-svstat /etc/service/getty-serial")
        (self.ok if text and "up (pid" in text else self.fail)("svstat" + tag)

    # -- test -----------------------------------------------------------
    def run(self):
        cmd = self.qemu_cmd()
        print("test: %s" % " ".join(cmd))
        self.proc = subprocess.Popen(
            cmd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )

        if not self.login(""):
            self.stop()
            self.cleanup()
            return 1
        self.checks("")

        if self.args.reboot:
            self.send("reboot -f\n")
            if self.login("-2"):
                self.ok("reboot")
                self.checks("-2")
            else:
                self.fail("reboot")
                self.stop()
                self.cleanup()
                return 1

        self.send("poweroff -f\n")
        text = self.read_until(None, 60)
        if text and POWEROFF_MARKER.lower() in text.lower():
            self.ok("poweroff")
        elif self.proc.poll() is not None:
            self.ok("poweroff", "QEMU terminato")
        else:
            self.fail("poweroff", "kernel senza '%s'" % POWEROFF_MARKER)

        try:
            self.proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            self.fail("qemu exit", "QEMU non termina")
            self.stop()
        self.cleanup()
        return 0 if not self.failures else 1

    def stop(self):
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=10)

    def cleanup(self):
        if self.tmp and os.path.isdir(self.tmp):
            shutil.rmtree(self.tmp, ignore_errors=True)

    def save_log(self):
        if self.args.log:
            with open(self.args.log, "w", encoding="utf-8") as fh:
                fh.write("".join(self.log))


def main():
    ap = argparse.ArgumentParser(description="DinoLinux QEMU boot test")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--uefi", action="store_true")
    ap.add_argument("--reboot", action="store_true",
                    help="prova anche il riavvio, poi spegne")
    ap.add_argument("--kvm", action="store_true", default=True)
    ap.add_argument("--no-kvm", dest="kvm", action="store_false")
    ap.add_argument("--password", default="Dinol1nux2026")
    ap.add_argument("--ram", type=int, default=512)
    ap.add_argument("--timeout", type=int, default=300)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--log")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    if not os.path.isfile(args.iso):
        print("test: ISO inesistente: %s" % args.iso, file=sys.stderr)
        return 2
    if not shutil.which(args.qemu):
        print("test: QEMU non trovato: %s" % args.qemu, file=sys.stderr)
        return 2

    test = BootTest(args)
    try:
        rc = test.run()
    finally:
        test.save_log()
    print("")
    print("risultato: %s" % ("PASS" if rc == 0 else "FAIL"))
    return rc


if __name__ == "__main__":
    sys.exit(main())
