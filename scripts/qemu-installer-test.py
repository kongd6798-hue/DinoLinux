#!/usr/bin/env python3
"""DinoLinux - installer validation test in QEMU.

Phase 1: boot the Lite ISO, install to a virtual disk with the engine.
Phase 2: boot the installed disk without the ISO and check the system.

Checks (BIOS and UEFI):
  - the engine runs with DINO_CONFIRM=INSTALL and exits 0
  - the log has no ERROR line and has the final "Installation complete"
  - GRUB boots the installed disk (no live kernel command line)
  - the installed system has the expected hostname, root, fstab, users
  - s6 / the Lite init runs, the login manager starts, the desktop is drawn
  - the network comes up with DHCP
  - the live account "dino" and the installer desktop entry are removed
  - the installer password never appears in the engine log

    python3 scripts/qemu-installer-test.py --iso out/iso/x86_64/lite/latest.iso

Exit codes: 0 = PASS, 1 = failed check, 2 = missing configuration.
"""

import argparse
import os
import re
import select
import shutil
import subprocess
import sys
import time

PROMPT = "DINO> "
ANSI = re.compile(r"\x1b\[[0-9;]*m")
LIVE_PASSWORD = "Dinol1nux2026"
USER_NAME = "testuser"
USER_PASSWORD = "Testpass1"
ROOT_PASSWORD = "Rootpass1"


class InstallerTest:
    def __init__(self, args):
        self.args = args
        self.log = []
        self.failures = []
        self.proc = None
        self.disk = args.disk
        self.varstore = args.varstore

    # -- output ---------------------------------------------------------
    def write(self, text):
        self.log.append(text)
        if not self.args.quiet:
            sys.stdout.write(text)
            sys.stdout.flush()

    def ok(self, name, detail=""):
        print("PASS  %-28s %s" % (name, detail))

    def fail(self, name, detail=""):
        self.failures.append(name)
        print("FAIL  %-28s %s" % (name, detail))

    def check(self, name, good, detail=""):
        if good:
            self.ok(name, detail)
        else:
            self.fail(name, detail)
        return good

    @staticmethod
    def last_number(text):
        value = 0
        for line in text.splitlines():
            line = line.strip()
            if line.isdigit():
                value = int(line)
        return value

    # -- disk -----------------------------------------------------------
    def fresh_disk(self):
        subprocess.run(["rm", "-f", self.disk])
        subprocess.run(["qemu-img", "create", "-f", "raw", self.disk, "8G"],
                       check=True, stdout=subprocess.DEVNULL)

    # -- QEMU -----------------------------------------------------------
    def qemu_cmd(self, with_iso):
        cmd = [self.args.qemu, "-m", str(self.args.ram), "-nographic",
               "-enable-kvm", "-cpu", "host",
               "-drive", "file=%s,format=raw,if=virtio,cache=writeback"
               % self.disk]
        if with_iso:
            cmd += ["-cdrom", self.args.iso]
        if self.args.mode == "uefi":
            cmd += ["-drive", "if=pflash,format=raw,readonly=on,file=%s"
                    % self.args.ovmf_code,
                    "-drive", "if=pflash,format=raw,file=%s" % self.varstore]
        else:
            cmd += ["-netdev", "user,id=n0",
                    "-device", "virtio-net-pci,netdev=n0"]
        return cmd

    def start(self, with_iso):
        cmd = self.qemu_cmd(with_iso)
        print("qemu: %s" % " ".join(cmd))
        self.proc = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, bufsize=0)

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=10)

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
        while True:
            ready, _, _ = select.select([self.proc.stdout], [], [], 0)
            if not ready:
                return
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

    def login_root(self, timeout=240):
        if self.read_until("login:", timeout) is None:
            self.fail("serial login prompt", "missing")
            return False
        self.ok("serial login prompt")
        self.send("root\n")
        if self.read_until("assword:", 20) is None:
            self.fail("root password prompt", "missing")
            return False
        time.sleep(0.4)
        self.send(LIVE_PASSWORD + "\n")
        time.sleep(3)
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        if self.read_until(PROMPT, 30) is None:
            self.fail("root shell", "no prompt")
            return False
        return True

    def login_user(self, user, password, timeout=240):
        if self.read_until("login:", timeout) is None:
            self.fail("login prompt", "missing")
            return False
        self.ok("login prompt")
        self.send(user + "\n")
        if self.read_until("assword:", 20) is None:
            self.fail("password prompt", "missing")
            return False
        time.sleep(0.4)
        self.send(password + "\n")
        time.sleep(3)
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        if self.read_until(PROMPT, 30) is None:
            self.fail("shell after login", "no prompt")
            return False
        self.ok("login %s" % user)
        return True

    # -- phase 1: install ----------------------------------------------
    def install_phase(self):
        self.fresh_disk()
        self.start(with_iso=True)
        if not self.login_root():
            self.stop()
            return False

        # Build the answer file with the installer libraries.
        out = self.run(
            ". /usr/share/dino/installer/lib/region.sh; "
            ". /usr/share/dino/installer/lib/users.sh; "
            "rm -f /tmp/dino-install.conf; "
            "REGION_LANG=en_US REGION_KEYBOARD=us REGION_COUNTRY=US "
            "REGION_TIMEZONE=UTC REGION_DATE= REGION_TIME= "
            "region_write_conf /tmp/dino-install.conf; "
            "USER_NAME=%s USER_FULLNAME=\"Test User\" "
            "USER_PASSWORD=%s ROOT_PASSWORD=%s "
            "users_write_conf /tmp/dino-install.conf; "
            "printf 'DISK=/dev/vda\\nFIRMWARE=%s\\nSWAP=none\\nSCHEME=erase\\n"
            "PROFILE=lite\\nHOSTNAME=dino-test\\n' >> /tmp/dino-install.conf; "
            "echo CONF_DONE"
            % (USER_NAME, USER_PASSWORD, ROOT_PASSWORD, self.args.mode))
        self.check("answer file written", "CONF_DONE" in out)
        conf = self.run("cat /tmp/dino-install.conf")
        self.check("conf has hashes", "USER_PASSWORD_HASH=$6$" in conf
                   and USER_PASSWORD not in conf)

        # Run the engine.
        out = self.run(
            "DINO_CONFIRM=INSTALL dino-install /tmp/dino-install.conf; "
            "echo INSTALL_RC=$?", timeout=self.args.install_timeout)
        self.check("engine exit 0", "INSTALL_RC=0" in out,
                   self._rc_detail(out))
        self.check("installation complete", "Installation complete" in out)

        # Inspect the engine log.
        log = self.run("cat /var/log/dino-install.log")
        self.check("log has no ERROR", "\nERROR" not in log
                   and "ERROR:" not in log)
        self.check("password not in log", USER_PASSWORD not in log
                   and ROOT_PASSWORD not in log)
        self.check("bootloader installed", "Bootloader installed" in log)
        self.check("fstab generated", "fstab generated" in log)
        self.check("users created", "Users created" in log)

        self.run("poweroff -f")
        for _ in range(30):
            if self.proc.poll() is not None:
                break
            time.sleep(1)
        self.stop()
        return True

    @staticmethod
    def _rc_detail(out):
        m = re.search(r"INSTALL_RC=(\d+)", out)
        return "INSTALL_RC=%s" % (m.group(1) if m else "?")

    # -- phase 2: boot installed disk ----------------------------------
    def boot_installed(self):
        self.start(with_iso=False)
        if not self.login_user(USER_NAME, USER_PASSWORD):
            self.stop()
            return False

        text = self.run("hostname")
        self.check("hostname dino-test", "dino-test" in text)

        text = self.run("id")
        self.check("user account", "uid=%s" % text and USER_NAME in text)
        self.check("uid 1000", "uid=1000" in text)

        rootdev = "/dev/vda2" if self.args.mode == "uefi" else "/dev/vda1"
        text = self.run("mount | grep ' / '")
        self.check("root on %s" % rootdev, rootdev in text)

        text = self.run("cat /etc/fstab")
        self.check("fstab mounted", "UUID=" in text and " /  ext4" in text)
        if self.args.mode == "uefi":
            self.check("fstab has ESP", "/boot/efi  vfat" in text)

        if self.args.mode == "uefi":
            text = self.run("ls /boot/efi/EFI/BOOT/BOOTX64.EFI "
                            "/boot/efi/EFI/DinoLinux/grubx64.efi 2>&1")
            self.check("UEFI boot files on ESP",
                       "No such file" not in text, text.strip()[:80])

        text = self.run("test -f /boot/grub/grub.cfg && echo GRUB_OK")
        self.check("grub.cfg on disk", "GRUB_OK" in text)

        text = self.run("ls /boot/vmlinuz-* 2>/dev/null")
        self.check("kernel on disk", "vmlinuz" in text)

        # Installed system writes on disk: root must be remounted rw and the
        # user's home must survive (not covered by a tmpfs).
        text = self.run("mount | grep ' / '")
        self.check("root mounted rw", "rw," in text or " rw " in text,
                   text.strip().splitlines()[-1] if text.strip() else "")
        text = self.run("stat -c '%%u %%a' /home/%s 2>&1" % USER_NAME)
        self.check("home persists (uid 1000)", "1000" in text, text.strip())

        # Init and login manager (the installed system boots to the greeter).
        greeter = False
        for _ in range(25):
            text = self.run("pgrep -x dino-greeter")
            if self.last_number(text) >= 1:
                greeter = True
                break
            time.sleep(2)
        self.check("login manager active", greeter)
        if not greeter:
            for cmd in ("ps -eo pid,user,args | head -25",
                        "ls -l /dev/dri /dev/input 2>&1 | head",
                        "ls /var/service 2>&1"):
                print("  diag %s: %s" % (cmd, self.run(cmd, 20)[-400:]))

        text = self.run("pgrep -x Xorg")
        self.check("X server active", self.last_number(text) >= 1)

        # Live-only account and installer entry must be gone.
        text = self.run("grep -c '^dino:' /etc/passwd; echo END")
        self.check("live dino account removed", self.last_number(text) == 0)

        text = self.run("ls /usr/share/applications/dino-install.desktop "
                        "2>&1; echo END")
        self.check("installer entry removed",
                   "No such file" in text or "cannot access" in text)

        # No live kernel command line marker on the installed disk.
        text = self.run("cat /proc/cmdline")
        self.check("no live boot marker", "dino.live=1" not in text,
                   text.strip().splitlines()[-1] if text.strip() else "")

        # Network.
        text = self.run("ip -4 addr show scope global | grep 'inet '")
        self.check("network IPv4", "inet " in text)
        text = self.run("ip route show default")
        self.check("network gateway", "default via 10.0.2.2" in text)

        # Clean shutdown as the normal user through sudo.
        self.run("echo %s | sudo -S poweroff -f" % USER_PASSWORD, 20)
        for _ in range(30):
            if self.proc.poll() is not None:
                break
            time.sleep(1)
        self.stop()
        return True

    def run_all(self):
        # copy OVMF vars template for UEFI
        if self.args.mode == "uefi":
            if not os.path.isfile(self.args.ovmf_code):
                self.fail("OVMF code", "missing: %s" % self.args.ovmf_code)
                return 1
            shutil.copyfile(self.args.ovmf_vars, self.varstore)

        self.install_phase()
        self.boot_installed()
        print("")
        print("result: %s" % ("PASS" if not self.failures else "FAIL"))
        return 0 if not self.failures else 1

    def save_log(self):
        if self.args.log:
            with open(self.args.log, "w", encoding="utf-8") as fh:
                fh.write("".join(self.log))


def main():
    ap = argparse.ArgumentParser(description="DinoLinux installer QEMU test")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--disk", default="/tmp/dino-install-test.img")
    ap.add_argument("--mode", choices=["bios", "uefi"], default="bios")
    ap.add_argument("--ram", type=int, default=1024)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--install-timeout", type=int, default=420)
    ap.add_argument("--ovmf-code",
                    default="/usr/share/OVMF/OVMF_CODE_4M.fd")
    ap.add_argument("--ovmf-vars",
                    default="/usr/share/OVMF/OVMF_VARS_4M.fd")
    ap.add_argument("--varstore", default="/tmp/dino-ovmf-vars.fd")
    ap.add_argument("--log")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    if not os.path.isfile(args.iso):
        print("test: ISO does not exist: %s" % args.iso, file=sys.stderr)
        return 2
    if not os.access("/dev/kvm", os.R_OK):
        print("test: /dev/kvm is needed", file=sys.stderr)
        return 2

    test = InstallerTest(args)
    try:
        rc = test.run_all()
    finally:
        test.save_log()
    return rc


if __name__ == "__main__":
    sys.exit(main())
