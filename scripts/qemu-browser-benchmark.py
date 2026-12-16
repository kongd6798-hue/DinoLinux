#!/usr/bin/env python3
"""DinoLinux - browser RAM benchmark in one QEMU ISO.

Boots the benchmark ISO (Lite + Firefox ESR + Chromium) and measures:
  - RAM in use with the browser closed
  - Dino Browser: 1 tab and 5 tabs (multiple URLs on the command line)
  - Firefox ESR: 1 tab and 5 tabs
  - Chromium: 1 tab and 5 tabs

For each case it records `free -m` used memory and the sum of PSS of the
browser processes from /proc/<pid>/smaps_rollup.
"""
import argparse
import base64
import os
import re
import select
import socket
import subprocess
import sys
import tempfile
import time

PROMPT = "DINO> "
ANSI = re.compile(r"\x1b\[[0-9;]*m")
PASSWORD = "Dinol1nux2026"
SHIFTED = {
    "!": "shift-1", "@": "shift-2", "#": "shift-3", "$": "shift-4",
    "%": "shift-5", "^": "shift-6", "&": "shift-7", "*": "shift-8",
    "(": "shift-9", ")": "shift-0", "_": "shift-minus", "+": "shift-equal",
    ":": "shift-semicolon", ".": "dot", "-": "minus", "/": "slash",
    " ": "spc",
}
URL = "https://example.com/?tab=%d"


def key_for(ch):
    if ch.isupper():
        return "shift-" + ch.lower()
    if ch.isdigit() or ch.islower():
        return ch
    return SHIFTED.get(ch, ch)


class Bench:
    def __init__(self, args):
        self.args = args
        self.buf = []
        self.tmp = tempfile.mkdtemp(prefix="dino-bench-")
        self.sock = os.path.join(self.tmp, "mon.sock")
        self.mon = None
        self.proc = None

    def write(self, text):
        self.buf.append(text)
        if not self.args.quiet:
            sys.stdout.write(text)
            sys.stdout.flush()

    def start(self):
        cmd = [
            self.args.qemu,
            "-m", str(self.args.ram),
            "-display", "none",
            "-vga", "virtio",
            "-serial", "stdio",
            "-monitor", "unix:%s,server,nowait" % self.sock,
            "-cdrom", self.args.iso,
            "-netdev", "user,id=n0",
            "-device", "virtio-net-pci,netdev=n0",
            "-enable-kvm", "-cpu", "host",
        ]
        print("bench: %s" % " ".join(cmd))
        self.proc = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, bufsize=0)

    def monitor(self, command, wait=0.1):
        if self.mon is None:
            for _ in range(50):
                if os.path.exists(self.sock):
                    try:
                        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                        s.connect(self.sock)
                        self.mon = s
                        break
                    except OSError:
                        pass
                time.sleep(0.2)
        if self.mon is not None:
            self.mon.sendall((command + "\n").encode())
            time.sleep(wait)

    def read_until(self, pattern, timeout):
        deadline = time.time() + timeout
        seen = ""
        while time.time() < deadline:
            wait = min(0.3, max(0.05, deadline - time.time()))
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

    def send(self, text):
        self.proc.stdin.write(text.encode())
        self.proc.stdin.flush()

    def drain(self):
        while True:
            ready, _, _ = select.select([self.proc.stdout], [], [], 0)
            if not ready:
                return
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk:
                return
            self.write(chunk.decode("utf-8", "replace"))

    def run(self, command, timeout=30):
        self.drain()
        time.sleep(0.2)
        self.send(command + "\n")
        return ANSI.sub("", self.read_until(PROMPT, timeout) or "")

    @staticmethod
    def last_number(text):
        value = 0
        for line in text.splitlines():
            line = line.strip()
            if line.isdigit():
                value = int(line)
        return value

    def login(self):
        if self.read_until("login:", 240) is None:
            print("FAIL: no serial login prompt")
            return False
        self.send("root\n")
        self.read_until("assword:", 20)
        time.sleep(0.4)
        self.send(PASSWORD + "\n")
        time.sleep(3)
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        if self.read_until(PROMPT, 30) is None:
            print("FAIL: root login")
            return False
        self.run("cp /run/dino-greeter.xauth /home/dino/.Xauthority 2>/dev/null; "
                 "chown dino:dino /home/dino/.Xauthority 2>/dev/null")
        for _ in range(60):
            if "dino-greeter" in self.run("pgrep -x dino-greeter"):
                break
            time.sleep(1.0)
        time.sleep(2)
        for ch in PASSWORD:
            self.monitor("sendkey " + key_for(ch), wait=0.06)
        self.monitor("sendkey ret", wait=0.2)
        for _ in range(45):
            if self.last_number(self.run("pgrep -x icewm")) >= 1:
                break
            time.sleep(1.0)
        time.sleep(4)
        return True

    def mem_used(self):
        return self.last_number(self.run("free -m | awk '/Mem:/{print $3}'"))

    def pss(self, pattern):
        cmd = ("ps -eo pid,args | grep -E '%s' | grep -v grep | "
               "awk '{print $1}' | while read p; do "
               "grep '^Pss:' /proc/$p/smaps_rollup 2>/dev/null; done | "
               "awk '{s+=$2} END {print s+0}'" % pattern)
        text = self.run(cmd)
        nums = [int(x) for x in re.findall(r"\d+", text)]
        return nums[-1] if nums else 0

    def proc_count(self, pattern):
        cmd = "ps -eo pid,args | grep -E '%s' | grep -v grep | wc -l" % pattern
        return self.last_number(self.run(cmd))

    def prepare_profiles(self):
        ff_prefs = [
            'user_pref("browser.shell.checkDefaultBrowser", false);',
            'user_pref("browser.aboutwelcome.enabled", false);',
            'user_pref("browser.startup.homepage_override.mstone", "ignore");',
            'user_pref("toolkit.telemetry.enabled", false);',
            'user_pref("datareporting.policy.dataSubmissionEnabled", false);',
            'user_pref("browser.tabs.warnOnClose", false);',
        ]
        js = ("\n".join(ff_prefs) + "\n").encode()
        b64 = base64.b64encode(js).decode()
        self.run("echo %s | /bin/busybox base64 -d > /root/ff-user.js" % b64)

    def prep_ff(self, tabs):
        prof = "/tmp/ffprof%d" % tabs
        self.run("rm -rf %s; mkdir -p %s; cp /root/ff-user.js %s/user.js; "
                 "chown -R dino:dino %s" % (prof, prof, prof, prof))

    def prep_chr(self, tabs):
        prof = "/tmp/chrprof%d" % tabs
        self.run("rm -rf %s; mkdir -p %s; chown -R dino:dino %s"
                 % (prof, prof, prof))

    def launch(self, command):
        self.run("su - dino -c 'HOME=/home/dino DISPLAY=:0 "
                 "XAUTHORITY=/home/dino/.Xauthority %s "
                 ">/tmp/bench-browser.log 2>&1 &' " % command, 10)

    def kill_all(self):
        self.run("pkill -u dino -f dino-browser 2>/dev/null; "
                 "pkill -u dino -f WebKit 2>/dev/null; "
                 "pkill -u dino -f firefox-esr 2>/dev/null; "
                 "pkill -u dino -f chromium 2>/dev/null; "
                 "pkill -u dino -f chrome_crashpad 2>/dev/null; "
                 "sleep 4; pkill -9 -u dino -f WebKit 2>/dev/null; "
                 "pkill -9 -u dino -f firefox 2>/dev/null; "
                 "pkill -9 -u dino -f chromium 2>/dev/null; "
                 "pkill -9 -u dino -f chrome_crashpad 2>/dev/null; "
                 "rm -rf /tmp/ffprof* /tmp/chrprof* /tmp/bench-browser.log "
                 "2>/dev/null; sleep 3", 30)

    def measure(self, label, pattern, tabs, wait):
        time.sleep(wait)
        windows = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                           "wmctrl -l 2>/dev/null | wc -l")
        used = self.mem_used()
        pss = self.pss(pattern)
        procs = self.proc_count(pattern)
        line = ("RESULT %-16s tabs=%d used_mb=%d pss_kb=%d procs=%d windows=%d"
                % (label, tabs, used, pss, procs, self.last_number(windows)))
        print(line)
        self.buf.append(line + "\n")

    @staticmethod
    def urls(n):
        return " ".join(URL % (i + 1) for i in range(n))

    def run_all(self):
        self.start()
        if not self.login():
            return 1
        self.prepare_profiles()
        self.kill_all()
        time.sleep(3)

        base = self.mem_used()
        line = "RESULT %-16s tabs=0 used_mb=%d pss_kb=0 procs=0 windows=0" % (
            "closed", base)
        print(line)
        self.buf.append(line + "\n")

        cases = [
            ("dino", "dino-browser|WebKit"),
            ("firefox", "firefox-esr"),
            ("chromium", "chromium|chrome_crashpad"),
        ]
        for name, pattern in cases:
            for tabs in (1, 5):
                if name == "dino":
                    cmd = "dino-browser %s" % self.urls(tabs)
                elif name == "firefox":
                    self.prep_ff(tabs)
                    prof = "/tmp/ffprof%d" % tabs
                    cmd = ("firefox-esr --new-instance --no-remote "
                           "--profile %s --width 1024 --height 700 %s"
                           % (prof, self.urls(tabs)))
                else:
                    self.prep_chr(tabs)
                    prof = "/tmp/chrprof%d" % tabs
                    cmd = ("chromium --no-sandbox --disable-gpu "
                           "--disable-dev-shm-usage --no-first-run "
                           "--no-default-browser-check --disable-sync "
                           "--disable-background-networking "
                           "--user-data-dir=%s --window-size=1024,700 %s"
                           % (prof, self.urls(tabs)))
                self.launch(cmd)
                wait = 18 if tabs == 1 else 28
                self.measure("%s-%dtabs" % (name, tabs), pattern, tabs, wait)
                self.kill_all()
                time.sleep(2)
                after = self.mem_used()
                line = "RESULT %-16s used_after_close_mb=%d" % (
                    name + "-%dtabs" % tabs, after)
                print(line)
                self.buf.append(line + "\n")

        self.send("poweroff -f\n")
        for _ in range(30):
            if self.proc.poll() is not None:
                break
            time.sleep(1)
        return 0

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=10)

    def save_log(self):
        if self.args.log:
            with open(self.args.log, "w", encoding="utf-8") as fh:
                fh.write("".join(self.buf))


def main():
    ap = argparse.ArgumentParser(description="DinoLinux browser RAM benchmark")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--ram", type=int, default=1536)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--log")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()
    if not os.path.isfile(args.iso):
        print("bench: ISO does not exist: %s" % args.iso, file=sys.stderr)
        return 2
    bench = Bench(args)
    try:
        rc = bench.run_all()
    finally:
        bench.save_log()
        bench.stop()
    return rc


if __name__ == "__main__":
    sys.exit(main())
