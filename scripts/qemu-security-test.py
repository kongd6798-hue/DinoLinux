#!/usr/bin/env python3
"""DinoLinux - test di sicurezza automatico in QEMU.

Controlla utenti, login, sudo, password e permessi sulla ISO avviata.

    python3 scripts/qemu-security-test.py --iso out/iso/x86_64/core/latest.iso
    python3 scripts/qemu-security-test.py --iso ... --log out/test-security.log

Il test modifica la password di dino dentro la macchina virtuale (la ISO
non viene toccata). Codici di uscita: 0 = PASS, 1 = controllo fallito,
2 = configurazione mancante.
"""

import argparse
import os
import re
import select
import subprocess
import sys
import time

PROMPT = "DINO> "


class SecurityTest:
    def __init__(self, args):
        self.args = args
        self.log = []
        self.failures = []

    # -- output ---------------------------------------------------------
    def write(self, text):
        self.log.append(text)
        if not self.args.quiet:
            sys.stdout.write(text)
            sys.stdout.flush()

    def ok(self, name, detail=""):
        print("PASS  %-22s %s" % (name, detail))

    def fail(self, name, detail=""):
        self.failures.append(name)
        print("FAIL  %-22s %s" % (name, detail))

    def check(self, name, good, detail=""):
        if good:
            self.ok(name, detail)
        else:
            self.fail(name, detail)
        return good

    # -- qemu -----------------------------------------------------------
    def qemu_cmd(self):
        return [
            self.args.qemu,
            "-m", str(self.args.ram),
            "-no-reboot",
            "-monitor", "none",
            "-display", "none",
            "-serial", "stdio",
            "-cdrom", self.args.iso,
            "-enable-kvm", "-cpu", "host",
        ]

    # -- serial ---------------------------------------------------------
    def read_until(self, pattern, timeout):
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
        return None

    def read_until_any(self, patterns, timeout):
        """Legge finche' compare uno dei pattern. Ritorna il testo o None."""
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
            low = seen.lower()
            if any(p.lower() in low for p in patterns):
                return seen
        return None

    def send(self, text):
        self.proc.stdin.write(text.encode())
        self.proc.stdin.flush()

    def run(self, command, timeout=20):
        """Esegue un comando e ritorna l'output fino al prompt."""
        self.send(command + "\n")
        return self.read_until(PROMPT, timeout) or ""

    def run_sudo(self, command, password, timeout=30):
        """Esegue 'sudo <command>' rispondendo alla richiesta di password."""
        self.send("sudo " + command + "\n")
        if self.read_until("password for", 20) is None:
            return ""
        time.sleep(0.4)
        self.send(password + "\n")
        return self.read_until(PROMPT, timeout) or ""

    # -- login ----------------------------------------------------------
    def wait_login(self, timeout=240):
        return self.read_until("login:", timeout) is not None

    def send_login(self, user, password):
        """Scrive utente e password: il prompt 'login:' deve essere gia' visibile."""
        self.send(user + "\n")
        if self.read_until("assword:", 20) is None:
            return False
        # Pausa breve: il programma deve poter spegnere l'eco dei tasti.
        time.sleep(0.4)
        self.send(password + "\n")
        return True

    def login(self, user, password, new_prompt=True):
        """Login completo. Con new_prompt attende un prompt nuovo."""
        if new_prompt and not self.wait_login():
            return None
        if not self.send_login(user, password):
            return None
        # Prompt di /etc/profile: utente@dinolinux:~# oppure ~$. Login e
        # getty possono svuotare la coda di input: si aspetta il prompt.
        if self.read_until_any(["~# ", "~$ "], 30) is None:
            return None
        return ""

    def start_shell(self):
        """Prompt fisso: lo stesso per root e per dino.

        Il marcatore non compare nel comando stesso (printf), altrimenti la
        lettura finirebbe sull'eco del comando invece che sul prompt.
        """
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        return self.read_until(PROMPT, 20) is not None

    def login_ok(self, user, password, label, new_prompt=True):
        if self.login(user, password, new_prompt) is None:
            return self.check(label, False, "shell non pronta")
        return self.check(label, self.start_shell())

    def logout(self):
        self.send("exit\n")
        return self.read_until("login:", 20) is not None

    # -- controlli ------------------------------------------------------
    def mode(self, path):
        text = self.run("stat -c '%%a %%u %%g' %s" % path)
        for line in text.splitlines():
            line = line.strip()
            if re.match(r"^[0-7]{3,4} \d+ \d+$", line):
                return line
        return ""

    def root_checks(self):
        self.check("shadow 600 root:root", self.mode("/etc/shadow") == "600 0 0",
                   self.mode("/etc/shadow"))
        self.check("passwd 644", self.mode("/etc/passwd").startswith("644"))
        self.check("group 644", self.mode("/etc/group").startswith("644"))
        self.check("sudoers 440", self.mode("/etc/sudoers").startswith("440"))
        self.check("/root 700 root:root", self.mode("/root") == "700 0 0")
        self.check("/home/dino 700 dino",
                   self.mode("/home/dino") == "700 1000 1000",
                   self.mode("/home/dino"))
        self.check("sudo setuid", self.mode("/usr/bin/sudo").startswith("4755"))
        self.check("/tmp 1777", self.mode("/tmp").startswith("1777"))

        text = self.run("find /etc -perm -002 | wc -l")
        self.check("no world-writable in /etc", "\n0" in text or text.strip().endswith("0"))

        text = self.run("awk -F: '$2==\"\"{n++} END{print n+0}' /etc/shadow")
        self.check("no empty passwords", self.field(text) == "0", self.field(text))

        text = self.run("id -nG dino")
        self.check("dino in wheel and sudo",
                   "wheel" in text and "sudo" in text)

        text = self.run("mount | grep ' /tmp '")
        self.check("tmp noexec nosuid nodev",
                   "noexec" in text and "nosuid" in text and "nodev" in text)

        text = self.run("mount | grep ' /dev/shm '")
        self.check("shm noexec nosuid nodev",
                   "noexec" in text and "nosuid" in text and "nodev" in text)

        text = self.run("cat /proc/sys/fs/suid_dumpable")
        self.check("suid_dumpable 0", self.field(text) == "0", self.field(text))

        text = self.run("su dino -c 'id -u'")
        self.check("su root->dino", "1000" in text)

    @staticmethod
    def field(text):
        for line in text.splitlines():
            line = line.strip()
            if line and (line.isdigit() or line.replace("-", "").isdigit()):
                return line
        return ""

    def dino_checks(self):
        text = self.run("id -u")
        self.check("login dino (uid 1000)", "1000" in text)

        text = self.run_sudo("id -u", self.args.password)
        self.check("sudo dino -> root",
                   re.search(r"\n0\s*\n", text) is not None
                   and "password errata" not in text)

        text = self.run_sudo("-u dino id -u", self.args.password)
        self.check("sudo -u dino", "1000" in text and "password errata" not in text)

        text = self.run_sudo("id", "sbagliata")
        self.check("sudo wrong password", "password errata" in text)

        # Cambio password: poi il login con quella nuova lo conferma.
        self.send("sudo passwd\n")
        if self.read_until("password for", 20) is None:
            return
        self.send(self.args.password + "\n")
        self.read_until("New password:", 20)
        self.send(self.args.new_password + "\n")
        self.read_until("Retype new password:", 20)
        self.send(self.args.new_password + "\n")
        text = self.read_until(PROMPT, 30) or ""
        self.check("passwd via sudo", "password aggiornata" in text)

        # Password debole: deve essere rifiutata.
        self.send("sudo passwd\n")
        if self.read_until("password for", 20) is not None:
            self.send(self.args.new_password + "\n")
            self.read_until("New password:", 20)
            self.send("12345678\n")
            text = self.read_until(PROMPT, 20) or ""
            self.check("weak password rejected", "non accettata" in text)

    # -- sequenza -------------------------------------------------------
    def run_all(self):
        print("test: %s" % " ".join(self.qemu_cmd()))
        self.proc = subprocess.Popen(
            self.qemu_cmd(),
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            bufsize=0,
        )

        if not self.wait_login():
            self.fail("login prompt", "assente")
            self.stop()
            return 1
        if not self.login_ok("root", self.args.password, "login root",
                             new_prompt=False):
            self.stop()
            return 1
        self.root_checks()

        self.check("logout root", self.logout())

        # Password errata: login rifiutato, poi nuovo prompt consumato.
        self.send_login("dino", "password-sbagliata")
        text = self.read_until("incorrect", 15) or ""
        self.check("wrong login rejected", "incorrect" in text.lower())
        self.wait_login(15)

        if not self.login_ok("dino", self.args.password, "login dino",
                             new_prompt=False):
            self.stop()
            return 1
        self.dino_checks()
        self.check("logout dino", self.logout())

        # La password nuova ora funziona.
        self.check("login with new password",
                   self.login_ok("dino", self.args.new_password, "new password",
                                 new_prompt=False))

        self.logout()
        if not self.login_ok("root", self.args.password, "login root (2)",
                             new_prompt=False):
            self.stop()
            return 1

        self.send("passwd dino\n")
        self.read_until("New password:", 20)
        self.send(self.args.password + "\n")
        self.read_until("Retype new password:", 20)
        self.send(self.args.password + "\n")
        text = self.read_until(PROMPT, 20) or ""
        self.check("root changes dino password", "password aggiornata" in text)

        self.send("poweroff -f\n")
        text = self.read_until("Power down", 60)
        self.check("poweroff", text is not None or self.proc.poll() is not None)

        self.stop()
        return 0 if not self.failures else 1

    def stop(self):
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=10)

    def save_log(self):
        if self.args.log:
            with open(self.args.log, "w", encoding="utf-8") as fh:
                fh.write("".join(self.log))


def main():
    ap = argparse.ArgumentParser(description="DinoLinux QEMU security test")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--password", default="Dinol1nux2026")
    ap.add_argument("--new-password", default="CoreSicuro42")
    ap.add_argument("--ram", type=int, default=512)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--log")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    if not os.path.isfile(args.iso):
        print("test: ISO inesistente: %s" % args.iso, file=sys.stderr)
        return 2
    if not os.access("/dev/kvm", os.R_OK):
        print("test: serve /dev/kvm", file=sys.stderr)
        return 2

    test = SecurityTest(args)
    try:
        rc = test.run_all()
    finally:
        test.save_log()
    print("")
    print("risultato: %s" % ("PASS" if rc == 0 else "FAIL"))
    return rc


if __name__ == "__main__":
    sys.exit(main())
