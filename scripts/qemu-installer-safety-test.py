#!/usr/bin/env python3
"""DinoLinux - installer safety test in QEMU.

Boots the Lite ISO with a prepared virtual disk (existing partition table and
a marker in the data area) and checks that the engine refuses every unsafe
call without touching the disk:

  - no DINO_CONFIRM=INSTALL in the environment
  - empty DISK in the answer file
  - DISK points to the live medium (/dev/sr0)
  - DISK does not exist (/dev/vdz)

After each call the marker is still there; at the end the full disk SHA-256
is identical to the one before the boot.

    python3 scripts/qemu-installer-safety-test.py --iso out/iso/x86_64/lite/latest.iso
"""

import argparse
import hashlib
import os
import re
import select
import subprocess
import sys
import time

PROMPT = "DINO> "
ANSI = re.compile(r"\x1b\[[0-9;?]*[a-zA-Z]")
LIVE_PASSWORD = "Dinol1nux2026"
MARKER = "DINO-SAFETY-MARKER-1234567890"
MARKER_OFFSET = 2 * 1024 * 1024


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


class SafetyTest:
    def __init__(self, args):
        self.args = args
        self.log = []
        self.failures = []
        self.proc = None
        self.disk = args.disk

    def ok(self, name, detail=""):
        print("PASS  %-30s %s" % (name, detail))

    def fail(self, name, detail=""):
        self.failures.append(name)
        print("FAIL  %-30s %s" % (name, detail))

    def check(self, name, good, detail=""):
        if good:
            self.ok(name, detail)
        else:
            self.fail(name, detail)
        return good

    def write(self, text):
        self.log.append(text)
        if not self.args.quiet:
            sys.stdout.write(text)
            sys.stdout.flush()

    # -- serial ---------------------------------------------------------
    def read_until(self, pattern, timeout):
        deadline = time.time() + timeout
        seen = ""
        while time.time() < deadline:
            wait = min(0.4, max(0.05, deadline - time.time()))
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
            if pattern.lower() in seen.lower():
                return seen
        return None

    def drain(self):
        while select.select([self.proc.stdout], [], [], 0)[0]:
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk:
                return
            self.write(chunk.decode("utf-8", "replace"))

    def send(self, text):
        self.proc.stdin.write(text.encode())
        self.proc.stdin.flush()

    def run(self, command, timeout=30):
        self.drain()
        time.sleep(0.2)
        self.send(command + "\n")
        return ANSI.sub("", self.read_until(PROMPT, timeout) or "")

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=10)

    # -- disk preparation ----------------------------------------------
    def prepare_disk(self):
        subprocess.run(["rm", "-f", self.disk])
        subprocess.run(["qemu-img", "create", "-f", "raw", self.disk, "1G"],
                       check=True, stdout=subprocess.DEVNULL)
        # Existing partition table and data: the engine must not erase them.
        subprocess.run(["parted", "-s", self.disk, "mklabel", "msdos",
                        "mkpart", "primary", "ext4", "1MiB", "100%"],
                       check=True)
        with open(self.disk, "r+b") as fh:
            fh.seek(MARKER_OFFSET)
            fh.write((MARKER.encode() + b"\n") * 8)
        return sha256(self.disk)

    # -- test -----------------------------------------------------------
    def run_all(self):
        before = self.prepare_disk()

        # -boot order=d: the prepared disk has a valid MBR signature but no
        # boot code, so SeaBIOS would hang trying the hard disk first.
        cmd = ["qemu-system-x86_64", "-m", "1024", "-nographic", "-enable-kvm",
               "-cpu", "host", "-boot", "order=d", "-cdrom", self.args.iso,
               "-drive", "file=%s,format=raw,if=virtio,cache=writeback"
               % self.disk,
               "-netdev", "user,id=n0", "-device", "virtio-net-pci,netdev=n0"]
        print("qemu: %s" % " ".join(cmd))
        self.proc = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, bufsize=0)

        if self.read_until("login:", 240) is None:
            self.fail("serial login prompt", "missing")
            self.stop()
            return 1
        self.ok("serial login prompt")
        self.send("root\n")
        self.read_until("assword:", 20)
        time.sleep(0.4)
        self.send(LIVE_PASSWORD + "\n")
        time.sleep(3)
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        if self.read_until(PROMPT, 30) is None:
            self.fail("root shell", "no prompt")
            self.stop()
            return 1

        # Existing partition table and marker are visible.
        text = self.run("parted -s /dev/vda print 2>&1")
        self.check("existing partition table",
                   "Partition Table: msdos" in text and "primary" in text)
        marker_cmd = ("dd if=/dev/vda bs=1M skip=2 count=1 2>/dev/null | "
                      "grep -ao 'DINO-SAFETY-MARKER-[0-9]*' | head -n 1; "
                      "echo M_END")
        text = self.run(marker_cmd)
        self.check("data marker present", MARKER in text)

        # Valid answer file with DISK=/dev/vda.
        out = self.run(
            ". /usr/share/dino/installer/lib/region.sh; "
            ". /usr/share/dino/installer/lib/users.sh; "
            "rm -f /tmp/dino-install.conf; "
            "REGION_LANG=en_US REGION_KEYBOARD=us REGION_COUNTRY=US "
            "REGION_TIMEZONE=UTC REGION_DATE= REGION_TIME= "
            "region_write_conf /tmp/dino-install.conf; "
            "USER_NAME=testuser USER_PASSWORD=Testpass1 "
            "ROOT_PASSWORD=Rootpass1 users_write_conf /tmp/dino-install.conf; "
            "printf 'DISK=/dev/vda\\nFIRMWARE=bios\\nSWAP=none\\n"
            "SCHEME=erase\\nPROFILE=lite\\nHOSTNAME=dino-test\\n' "
            ">> /tmp/dino-install.conf; echo CONF_DONE")
        self.check("answer file written", "CONF_DONE" in out)

        # 1. No DINO_CONFIRM=INSTALL.
        out = self.run("dino-install /tmp/dino-install.conf; echo RC=$?")
        self.check("no confirmation: refused",
                   "RC=0" not in out and
                   "DINO_CONFIRM=INSTALL required" in out)
        self.check("no confirmation: disk intact",
                   MARKER in self.run(marker_cmd))

        # 2. Empty DISK.
        out = self.run(
            "sed '/^DISK=/d' /tmp/dino-install.conf > /tmp/no-disk.conf; "
            "printf 'DISK=\\n' >> /tmp/no-disk.conf; "
            "DINO_CONFIRM=INSTALL dino-install /tmp/no-disk.conf; echo RC=$?")
        self.check("empty disk: refused",
                   "RC=0" not in out and
                   ("not a block device" in out or "disk not safe" in out))
        self.check("empty disk: disk intact",
                   MARKER in self.run(marker_cmd))

        # 3. Live medium (/dev/sr0).
        out = self.run(
            "sed 's|^DISK=.*|DISK=/dev/sr0|' /tmp/dino-install.conf "
            "> /tmp/sr0.conf; "
            "DINO_CONFIRM=INSTALL dino-install /tmp/sr0.conf; echo RC=$?")
        self.check("live medium: refused",
                   "RC=0" not in out and
                   ("disk not safe" in out or "not a block device" in out))
        self.check("live medium: disk intact",
                   MARKER in self.run(marker_cmd))

        # 4. Missing device.
        out = self.run(
            "sed 's|^DISK=.*|DISK=/dev/vdz|' /tmp/dino-install.conf "
            "> /tmp/vdz.conf; "
            "DINO_CONFIRM=INSTALL dino-install /tmp/vdz.conf; echo RC=$?")
        self.check("missing device: refused",
                   "RC=0" not in out and "not a block device" in out)
        self.check("missing device: disk intact",
                   MARKER in self.run(marker_cmd))

        # 5. The answer file holds only hashes, never the clear password.
        conf = self.run("cat /tmp/dino-install.conf")
        self.check("no clear password in answer file",
                   "Testpass1" not in conf and "Rootpass1" not in conf
                   and "USER_PASSWORD_HASH=$6$" in conf)

        self.run("poweroff -f")
        for _ in range(30):
            if self.proc.poll() is not None:
                break
            time.sleep(1)
        self.stop()

        after = sha256(self.disk)
        self.check("disk unchanged (SHA-256)", before == after,
                   "%s.." % before[:16])
        print("")
        print("result: %s" % ("PASS" if not self.failures else "FAIL"))
        return 0 if not self.failures else 1

    def save_log(self):
        if self.args.log:
            with open(self.args.log, "w", encoding="utf-8") as fh:
                fh.write("".join(self.log))


def main():
    ap = argparse.ArgumentParser(description="DinoLinux installer safety test")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--disk", default="/tmp/dino-safety-disk.img")
    ap.add_argument("--ram", type=int, default=1024)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--log")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    if not os.path.isfile(args.iso):
        print("test: ISO does not exist: %s" % args.iso, file=sys.stderr)
        return 2
    if not os.access("/dev/kvm", os.R_OK):
        print("test: /dev/kvm is needed", file=sys.stderr)
        return 2

    test = SafetyTest(args)
    try:
        rc = test.run_all()
    finally:
        test.save_log()
    return rc


if __name__ == "__main__":
    sys.exit(main())
