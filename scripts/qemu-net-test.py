#!/usr/bin/env python3
"""DinoLinux - test di rete automatico in QEMU.

Avvia la ISO con una scheda di rete in modalita' utente di QEMU (DHCP e DNS
li fornisce QEMU stesso), entra come root e controlla:

    loopback, hostname, indirizzo DHCP, rotta di default, DNS,
    ping verso il gateway, ping verso 1.1.1.1, risoluzione e ping github.com.

    python3 scripts/qemu-net-test.py --iso out/iso/x86_64/core/latest.iso
    python3 scripts/qemu-net-test.py --iso ... --nic e1000
    python3 scripts/qemu-net-test.py --iso ... --nic virtio --log out/test-net-virtio.log

Il test usa la rete reale dell'host solo per github.com e 1.1.1.1.
Codici di uscita: 0 = PASS, 1 = almeno un controllo fallito, 2 = config.
"""

import argparse
import os
import select
import subprocess
import sys
import time

SHELL_PROMPT = "# "
NICS = {
    "virtio": "virtio-net-pci",
    "e1000": "e1000",
}


class NetTest:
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
        print("PASS  %-18s %s" % (name, detail))

    def fail(self, name, detail=""):
        self.failures.append(name)
        print("FAIL  %-18s %s" % (name, detail))

    # -- qemu -----------------------------------------------------------
    def qemu_cmd(self):
        model = NICS[self.args.nic]
        return [
            self.args.qemu,
            "-m", str(self.args.ram),
            "-no-reboot",
            "-monitor", "none",
            "-display", "none",
            "-serial", "stdio",
            "-cdrom", self.args.iso,
            "-netdev", "user,id=n0",
            "-device", "%s,netdev=n0" % model,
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
        if pattern is None:
            return seen
        return None

    def send(self, text):
        self.proc.stdin.write(text.encode())
        self.proc.stdin.flush()

    def run_cmd(self, command, timeout=15):
        self.send(command + "\n")
        return self.read_until(SHELL_PROMPT, timeout)

    def wait_cmd(self, command, needle, timeout):
        """Ripete il comando finche' l'ago non compare (DHCP lento)."""
        deadline = time.time() + timeout
        text = ""
        while time.time() < deadline:
            text += self.run_cmd(command, 20) or ""
            if needle.lower() in text.lower():
                return text
            time.sleep(2)
        return None

    # -- controlli ------------------------------------------------------
    def login(self):
        if self.read_until("login:", self.args.timeout) is None:
            self.fail("login prompt", "assente entro %ds" % self.args.timeout)
            return False
        self.ok("login prompt")
        self.send("root\n")
        if self.read_until("assword:", 20) is not None:
            self.send(self.args.password + "\n")
        if self.read_until(SHELL_PROMPT, 20) is None:
            self.fail("shell", "nessun prompt dopo il login")
            return False
        self.ok("shell")
        return True

    def checks(self):
        text = self.run_cmd("ifconfig lo")
        (self.ok if text and "127.0.0.1" in text else self.fail)("loopback")

        text = self.run_cmd("hostname")
        (self.ok if text and "dinolinux" in text else self.fail)("hostname")

        text = self.wait_cmd("ip -4 addr show", "10.0.2.", 90)
        (self.ok if text else self.fail)("dhcp ip", "(10.0.2.x)")

        text = self.run_cmd("ip route")
        (self.ok if text and "default via 10.0.2.2" in text else self.fail)(
            "default route")

        text = self.run_cmd("cat /etc/resolv.conf")
        (self.ok if text and "nameserver" in text else self.fail)("dns config")

        text = self.run_cmd("ping -c1 -W3 10.0.2.2", 20)
        (self.ok if text and "1 packets received" in text else self.fail)(
            "ping gateway")

        text = self.run_cmd("ping -c1 -W3 1.1.1.1", 20)
        (self.ok if text and "1 packets received" in text else self.fail)(
            "ping 1.1.1.1")

        text = self.run_cmd("nslookup github.com", 25)
        (self.ok if text and "address" in text.lower() and "github.com" in text
         else self.fail)("dns github.com")

        text = self.run_cmd("ping -c1 -W5 github.com", 30)
        (self.ok if text and "1 packets received" in text else self.fail)(
            "ping github.com")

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

        if not self.login():
            self.stop()
            return 1

        self.checks()

        self.send("poweroff -f\n")
        text = self.read_until(None, 60)
        if text and "power down" in text.lower():
            self.ok("poweroff")
        elif self.proc.poll() is not None:
            self.ok("poweroff", "QEMU terminato")
        else:
            self.fail("poweroff")
            self.stop()

        rc = 0 if not self.failures else 1
        return rc

    def stop(self):
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=10)

    def save_log(self):
        if self.args.log:
            with open(self.args.log, "w", encoding="utf-8") as fh:
                fh.write("".join(self.log))


def main():
    ap = argparse.ArgumentParser(description="DinoLinux QEMU network test")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--nic", choices=sorted(NICS), default="virtio")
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
    if not os.access("/dev/kvm", os.R_OK):
        print("test: serve /dev/kvm per il test di rete", file=sys.stderr)
        return 2

    test = NetTest(args)
    try:
        rc = test.run()
    finally:
        test.save_log()
    print("")
    print("risultato: %s" % ("PASS" if rc == 0 else "FAIL"))
    return rc


if __name__ == "__main__":
    sys.exit(main())
