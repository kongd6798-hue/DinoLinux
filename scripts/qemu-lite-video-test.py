#!/usr/bin/env python3
"""DinoLinux Lite - boot matrix test (BIOS/UEFI x standard VGA/virtio-gpu).

Boots the Lite ISO headless with one firmware and one video card, follows the
serial console, logs in as root, and checks that the X server and the login
screen (dino-greeter) are running on the chosen video device.

    python3 scripts/qemu-lite-video-test.py --iso out/iso/x86_64/lite/latest.iso \
        --firmware bios --vga std
"""

import argparse
import os
import re
import select
import subprocess
import sys
import time

PASSWORD = "Dinol1nux2026"
PROMPT = "DINO> "
ANSI = re.compile(r"\x1b\[[0-9;]*m")


class Boot:
    def __init__(self, args):
        self.args = args
        self.proc = None
        self.seen = ""

    def start(self):
        cmd = [self.args.qemu, "-m", "1024", "-display", "none",
               "-serial", "stdio", "-vga", self.args.vga, "-cdrom",
               self.args.iso]
        if self.args.firmware == "uefi":
            code = None
            for path in ("/usr/share/OVMF/OVMF_CODE_4M.fd",
                         "/usr/share/OVMF/OVMF_CODE.fd"):
                if os.path.isfile(path):
                    code = path
                    break
            if code:
                cmd += ["-drive",
                        "if=pflash,format=raw,readonly=on,file=%s" % code]
            elif os.path.isfile("/usr/share/ovmf/OVMF.fd"):
                cmd += ["-bios", "/usr/share/ovmf/OVMF.fd"]
            else:
                print("FAIL  uefi firmware not found", file=sys.stderr)
                sys.exit(2)
        if os.access("/dev/kvm", os.R_OK | os.W_OK):
            cmd += ["-enable-kvm", "-cpu", "host"]
        self.proc = subprocess.Popen(cmd, stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT, bufsize=0)

    def read_until(self, pattern, timeout):
        deadline = time.time() + timeout
        start = len(self.seen)
        while time.time() < deadline:
            ready, _, _ = select.select([self.proc.stdout], [], [], 0.2)
            if not ready:
                if self.proc.poll() is not None:
                    break
                continue
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk:
                break
            self.seen += chunk.decode("utf-8", "replace")
            if pattern.lower() in self.seen[start:].lower():
                return True
        return False

    def send(self, text):
        self.proc.stdin.write(text.encode())
        self.proc.stdin.flush()

    def run(self, command, timeout=20):
        self.seen = ""
        self.send(command + "\n")
        self.read_until(PROMPT, timeout)
        return ANSI.sub("", self.seen)

    def test(self):
        self.start()
        name = "%s/%s" % (self.args.firmware, self.args.vga)
        if not self.read_until("login:", 240):
            print("FAIL  %-14s boot: no login prompt" % name)
            return False
        self.send("root\n")
        if not self.read_until("assword:", 20):
            print("FAIL  %-14s login: no password prompt" % name)
            return False
        time.sleep(0.3)
        self.send(PASSWORD + "\n")
        time.sleep(2.0)
        self.seen = ""
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        if not self.read_until(PROMPT, 30):
            print("FAIL  %-14s root login" % name)
            return False
        self.seen = ""
        out = self.run("pgrep -x dino-greeter")
        greeter = any(l.strip().isdigit() for l in out.splitlines())
        self.seen = ""
        out = self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                       "xdpyinfo 2>&1 | sed -n 's/.*dimensions: *//p'")
        dims = ""
        for line in out.splitlines():
            if re.match(r"^\d+x\d+ pixels", line.strip()):
                dims = line.strip()
                break
        # Driver line from the X log: helps see which X driver took the card.
        self.seen = ""
        self.run("poweroff -f")
        ok = greeter and bool(dims)
        print("%s  %-14s greeter=%s x=%s" %
              ("PASS" if ok else "FAIL", name, greeter, dims or "none"))
        return ok

    def stop(self):
        try:
            if self.proc and self.proc.poll() is None:
                self.proc.kill()
                self.proc.wait(timeout=10)
        except Exception:
            pass


def main():
    ap = argparse.ArgumentParser(description="DinoLinux Lite video matrix")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--firmware", choices=("bios", "uefi"), default="bios")
    ap.add_argument("--vga", choices=("virtio", "std"), default="virtio")
    args = ap.parse_args()
    if not os.path.isfile(args.iso):
        print("test: ISO does not exist: %s" % args.iso, file=sys.stderr)
        return 2
    boot = Boot(args)
    try:
        ok = boot.test()
    finally:
        boot.stop()
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
