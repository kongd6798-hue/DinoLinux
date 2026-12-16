#!/usr/bin/env python3
"""DinoLinux - desktop shell stability and stress test in QEMU.

Boots the Lite ISO, logs in through dino-greeter and checks that dino-shell
stays alive and keeps drawing the desktop, dock and panel while application
windows are opened and closed.

Tests:
  - open/close terminal, file manager and editor, check desktop after each
  - multiple windows open and close together
  - stress: 50 open/close cycles
  - continuous window drag
  - wallpaper change (light and dark)
  - logout and login again
  - CPU, wakeups, RSS and zombie children before/after the stress

Saves screenshots in out/shots-stability/.
"""
import argparse
import os
import re
import select
import shutil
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
XENV = "DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "


def key_for(ch):
    if ch.isupper():
        return "shift-" + ch.lower()
    if ch.isdigit() or ch.islower():
        return ch
    return SHIFTED.get(ch, ch)


class StabilityTest:
    def __init__(self, args):
        self.args = args
        self.log = []
        self.failures = []
        self.mon = None
        self.tmp = tempfile.mkdtemp(prefix="dino-shell-")
        self.share = os.path.join(self.tmp, "shots")
        os.makedirs(self.share, exist_ok=True)
        self.disk = os.path.join(self.tmp, "shots.img")
        with open(self.disk, "wb") as f:
            f.truncate(256 * 1024 * 1024)
        subprocess.run(["mkfs.ext4", "-q", "-F", self.disk], check=False,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.shell_pid = 0
        self.shots = []

    # -- helpers --------------------------------------------------------
    def write(self, text):
        self.log.append(text)
        if not self.args.quiet:
            sys.stdout.write(text)
            sys.stdout.flush()

    def ok(self, name, detail=""):
        print("PASS  %-34s %s" % (name, detail))

    def fail(self, name, detail=""):
        self.failures.append(name)
        print("FAIL  %-34s %s" % (name, detail))

    def check(self, name, good, detail=""):
        if good:
            self.ok(name, detail)
        else:
            self.fail(name, detail)
        return good

    # -- QEMU -----------------------------------------------------------
    def start(self):
        sock = os.path.join(self.tmp, "mon.sock")
        self.sock = sock
        cmd = [
            self.args.qemu,
            "-m", str(self.args.ram),
            "-display", "none",
            "-vga", "virtio",
            "-serial", "stdio",
            "-monitor", "unix:%s,server,nowait" % sock,
            "-drive", "file=%s,format=raw,if=virtio,cache=writeback" % self.disk,
            "-cdrom", self.args.iso,
            "-netdev", "user,id=n0",
            "-device", "virtio-net-pci,netdev=n0",
            "-enable-kvm", "-cpu", "host",
        ]
        print("test: %s" % " ".join(cmd))
        self.proc = subprocess.Popen(
            cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, bufsize=0)

    def monitor(self, command, wait=1.0):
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
        if self.mon is None:
            return ""
        self.mon.sendall((command + "\n").encode())
        time.sleep(wait)
        try:
            self.mon.setblocking(False)
            return self.mon.recv(65536).decode("utf-8", "replace")
        except (BlockingIOError, OSError):
            return ""

    def sendkey(self, keys):
        for k in keys:
            self.monitor("sendkey " + k, wait=0.1)

    # -- serial console -------------------------------------------------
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

    def serial_login(self):
        if self.read_until("login:", 240) is None:
            self.fail("boot / serial console", "no login prompt")
            return False
        self.send("root\n")
        self.read_until("assword:", 20)
        time.sleep(0.4)
        self.send(PASSWORD + "\n")
        time.sleep(3)
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        if self.read_until(PROMPT, 30) is None:
            self.fail("root login on serial")
            return False
        self.run("cp /run/dino-greeter.xauth /home/dino/.Xauthority 2>/dev/null; "
                 "chown dino:dino /home/dino/.Xauthority 2>/dev/null; "
                 "mkdir -p /run/shots; mount /dev/vda /run/shots 2>&1; "
                 "echo test > /run/shots/probe && echo SHOTS_OK")
        return True

    def greeter_login(self):
        for _ in range(60):
            if self.last_number(self.run("pgrep -x dino-greeter")) >= 1:
                break
            time.sleep(1.0)
        time.sleep(3)
        for _ in range(3):
            text = self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                            "xdpyinfo | sed -n 's/.*dimensions: *//p' | head -1")
            m = re.search(r"(\d+)x(\d+)", text)
            w, h = (int(m.group(1)), int(m.group(2))) if m else (1280, 800)
            self.run("export DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth; "
                     "xdotool mousemove %d %d click 1; sleep 1; "
                     "xdotool type --delay 60 '%s'; xdotool key Return"
                     % (w // 2, int(h * 0.635), PASSWORD), 20)
            for _ in range(15):
                if self.last_number(self.run("pgrep -x icewm")) >= 1:
                    time.sleep(3)
                    self.run("cp /run/dino-greeter.xauth /home/dino/.Xauthority "
                             "2>/dev/null; chown dino:dino "
                             "/home/dino/.Xauthority 2>/dev/null")
                    return True
                time.sleep(1.0)
        return False

    def login_greeter(self):
        self.greeter_login()

    # -- desktop helpers ------------------------------------------------
    def xdo(self, command, timeout=25):
        return self.run(XENV + command, timeout)

    def get_shell_pid(self):
        return self.last_number(self.run("pgrep -x dino-shell | head -1"))

    def desktop_counts(self):
        out = self.xdo("xwininfo -root -tree 2>/dev/null")
        return (out.count("DinoLinux desktop"),
                out.count("DinoLinux dock"),
                out.count("DinoLinux panel"))

    def desktop_ok(self):
        pid = self.get_shell_pid()
        desk, dock, panel = self.desktop_counts()
        return pid > 0 and pid == self.shell_pid and desk >= 1 and dock >= 1 and panel >= 1

    def check_desktop(self, name):
        pid = self.get_shell_pid()
        desk, dock, panel = self.desktop_counts()
        good = (pid > 0 and pid == self.shell_pid and desk >= 1 and
                dock >= 1 and panel >= 1)
        detail = "pid %d (was %d), desktop=%d dock=%d panel=%d" % (
            pid, self.shell_pid, desk, dock, panel)
        return self.check(name, good, detail)

    def stats(self, pid=None):
        pid = pid or self.shell_pid
        if not pid:
            return 0, 0, 0
        out = self.run("awk '{print \"T \" $14+$15}' /proc/%d/stat 2>/dev/null; "
                       "awk '/^voluntary_ctxt_switches/{print \"W \" $2}' "
                       "/proc/%d/status 2>/dev/null; "
                       "awk '/^VmRSS/{print \"R \" $2}' /proc/%d/status 2>/dev/null"
                       % (pid, pid, pid))
        ticks = wake = rss = 0
        for line in out.splitlines():
            parts = line.strip().split()
            if len(parts) >= 2 and parts[0] in ("T", "W", "R"):
                try:
                    val = int(parts[1])
                except ValueError:
                    continue
                if parts[0] == "T":
                    ticks = val
                elif parts[0] == "W":
                    wake = val
                elif parts[0] == "R":
                    rss = val
        return ticks, wake, rss

    def mem_used(self):
        return self.last_number(self.run("free -m | awk '/Mem:/{print $3}'"))

    def zombies(self):
        pid = self.shell_pid
        if not pid:
            return -1
        out = self.run("ps -eo ppid,stat,comm | awk -v p=%d "
                       "'$1==p && $2 ~ /^Z/{n++} END{print n+0}'" % pid)
        return self.last_number(out)

    def idle_benchmark(self, seconds=5):
        t0 = time.time()
        a = self.stats()
        self.run("sleep %d" % seconds)
        t1 = time.time()
        b = self.stats()
        dt = max(0.1, t1 - t0)
        ticks = b[0] - a[0]
        wake = b[1] - a[1]
        return ticks / 100.0 / dt * 100.0, wake / dt, b[2], b[2] - a[2]

    def screenshot(self, name):
        out = self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                       "xwd -root -silent -out /run/shots/%s.xwd; sync; "
                       "echo XWD_DONE" % name)
        if "XWD_DONE" not in out:
            print("xwd: %s" % out.strip().splitlines()[-1:])
        xwd = os.path.join(self.share, name + ".xwd")
        for _ in range(10):
            subprocess.run(["debugfs", "-R", "dump %s.xwd %s" % (name, xwd),
                            self.disk], check=False,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if os.path.exists(xwd) and os.path.getsize(xwd) > 1000:
                break
            time.sleep(1.0)
        if not os.path.exists(xwd):
            return None, None
        ppm = os.path.join(self.share, name + ".ppm")
        png = os.path.join(self.args.shots, name + ".png")
        with open(ppm, "wb") as f:
            subprocess.run(["xwdtopnm", xwd], stdout=f,
                           stderr=subprocess.DEVNULL, check=False)
        with open(png, "wb") as f:
            subprocess.run(["pnmtopng", ppm], stdout=f,
                           stderr=subprocess.DEVNULL, check=False)
        shutil.copyfile(ppm, os.path.join(self.args.shots, name + ".ppm"))
        self.shots.append(png)
        return ppm, png

    @staticmethod
    def stats_ppm(ppm):
        if not ppm or not os.path.exists(ppm):
            return 0, (0, 0, 0)
        data = open(ppm, "rb").read()
        if not data.startswith(b"P6"):
            return 0, (0, 0, 0)
        parts = data.split(b"\n", 3)
        try:
            width, height = [int(x) for x in parts[1].split()]
            maxval = int(parts[2].strip())
        except (IndexError, ValueError):
            return 0, (0, 0, 0)
        step = 2 if maxval > 255 else 1
        pix = parts[3]
        colors = set()
        total = [0, 0, 0]
        count = 0
        for y in range(0, height, max(1, height // 60)):
            for x in range(0, width, max(1, width // 60)):
                i = (y * width + x) * 3 * step
                if i + 2 * step >= len(pix):
                    continue
                px = (pix[i], pix[i + step], pix[i + 2 * step])
                colors.add(px)
                total[0] += px[0]
                total[1] += px[1]
                total[2] += px[2]
                count += 1
        if count == 0:
            return 0, (0, 0, 0)
        return len(colors), (total[0] // count, total[1] // count,
                             total[2] // count)

    def wait_window(self, pattern, timeout=10):
        deadline = time.time() + timeout
        while time.time() < deadline:
            text = self.xdo("xdotool search %s 2>/dev/null | head -1" % pattern)
            wid = self.last_number(text)
            if wid > 0:
                return wid
            time.sleep(0.25)
        return 0

    def wait_gone(self, pattern, timeout=8):
        deadline = time.time() + timeout
        while time.time() < deadline:
            text = self.xdo("xdotool search %s 2>/dev/null | head -1" % pattern)
            if self.last_number(text) == 0:
                return True
            time.sleep(0.25)
        return False

    def close_window_id(self, wid):
        self.xdo("wmctrl -i -c 0x%x" % wid)
        time.sleep(0.35)

    def wait_title(self, pattern, timeout=10):
        deadline = time.time() + timeout
        while time.time() < deadline:
            out = self.xdo("wmctrl -l 2>/dev/null")
            for line in out.splitlines():
                parts = line.split()
                if len(parts) >= 2 and re.search(pattern, line, re.I):
                    try:
                        return int(parts[0], 16)
                    except ValueError:
                        pass
            time.sleep(0.25)
        return 0

    def xterm_run(self, title):
        self.xdo("xterm -T %s -e sleep 60 >/dev/null 2>&1 &" % title)

    def open_from_dock(self, y, pattern, timeout=8):
        self.xdo("xdotool mousemove 29 %d click 1" % y)
        return self.wait_window(pattern, timeout)

    # -- test -----------------------------------------------------------
    def run_all(self):
        self.start()
        if not self.serial_login():
            self.stop()
            return 1
        self.login_greeter()

        self.shell_pid = self.get_shell_pid()
        self.check("dino-shell active after login", self.shell_pid > 0,
                   "pid %d" % self.shell_pid)
        desk, dock, panel = self.desktop_counts()
        self.check("desktop, dock and panel present",
                   desk >= 1 and dock >= 1 and panel >= 1,
                   "desktop=%d dock=%d panel=%d" % (desk, dock, panel))

        if self.args.debug_shell and self.shell_pid:
            self.run("pkill -x dino-shell; sleep 1")
            self.run("su - dino -c '%s /usr/bin/dino-shell "
                     ">/tmp/dino-shell.log 2>&1 &' " % XENV)
            time.sleep(2)
            self.shell_pid = self.get_shell_pid()
            print("debug shell pid: %d" % self.shell_pid)

        # Screen size: dock geometry gives the dock icon positions.
        text = self.xdo("xdpyinfo | sed -n 's/.*dimensions: *//p' | head -1")
        m = re.search(r"(\d+)x(\d+)", text)
        width, height = (int(m.group(1)), int(m.group(2))) if m else (1280, 800)
        y_dock = (height - 34 - 326) // 2 + 6
        y_files = y_dock + 1 * 50 + 22
        y_term = y_dock + 3 * 50 + 22
        print("screen: %dx%d, dock terminal y=%d, files y=%d"
              % (width, height, y_term, y_files))

        base = self.mem_used()
        pid0 = self.shell_pid
        cpu, wake, rss, _ = self.idle_benchmark(5)
        z0 = self.zombies()
        print("BASELINE closed used_mb=%d rss_kb=%d idle_cpu=%.2f%% "
              "idle_wakeups=%.1f/s zombies=%d"
              % (base, rss, cpu, wake, z0))
        ppm, _ = self.screenshot("s01-desktop")
        colors, mean = self.stats_ppm(ppm)
        self.check("desktop drawn before stress", colors > 40,
                   "%d colours mean %s" % (colors, mean))

        # Terminal: open from dock, close with the window manager.
        wid = self.open_from_dock(y_term, "--class xterm")
        self.check("terminal opens", wid > 0, "window 0x%x" % wid)
        if wid:
            self.close_window_id(wid)
            self.check("terminal closes", self.wait_gone("--class xterm"))
            self.check_desktop("desktop after terminal")
        self.check("same dino-shell pid after terminal",
                   pid0 > 0 and self.get_shell_pid() == pid0,
                   "pid %d" % self.get_shell_pid())

        # File manager: open from dock, close with the window manager.
        self.xdo("xdotool mousemove 29 %d click 1" % y_files)
        wid = self.wait_title(r"\bdino\s*$", 12)
        self.check("file manager opens", wid > 0, "window 0x%x" % wid)
        if wid:
            self.close_window_id(wid)
            self.check("file manager closes", self.wait_gone("--class pcmanfm"))
            self.check_desktop("desktop after file manager")
        self.check("same dino-shell pid after file manager",
                   pid0 > 0 and self.get_shell_pid() == pid0,
                   "pid %d" % self.get_shell_pid())

        # Editor: launch, then close with the window manager.
        self.run("touch /tmp/stability.txt; chown dino:dino /tmp/stability.txt")
        self.run("su - dino -c '%s mousepad /tmp/stability.txt "
                 ">/dev/null 2>&1 &' " % XENV)
        wid = self.wait_title("stability|mousepad", 12)
        self.check("editor opens", wid > 0, "window 0x%x" % wid)
        if wid:
            self.close_window_id(wid)
            closed = self.wait_title("stability|mousepad", 5) == 0
            self.check("editor closes", closed)
            self.check_desktop("desktop after editor")
        self.check("same dino-shell pid after editor",
                   pid0 > 0 and self.get_shell_pid() == pid0,
                   "pid %d" % self.get_shell_pid())

        # Short drag benchmark: shell CPU and wakeups while a window moves.
        self.xterm_run("DragBench")
        wid = self.wait_window("--name DragBench", 8)
        if wid:
            self.xdo("wmctrl -i -r %d -e 0,200,150,500,300" % wid)
            time.sleep(0.7)
            geo = self.xdo("xdotool getwindowgeometry --shell %d" % wid)
            def geo_num(geo, key):
                m = re.search(key + r"=(\d+)", geo)
                return int(m.group(1)) if m else 0
            gx = geo_num(geo, "X")
            gy = geo_num(geo, "Y")
            gw = geo_num(geo, "WIDTH")
            m0 = self.stats()
            t0 = time.time()
            self.xdo("xdotool mousemove %d %d mousedown 1"
                     % (gx + gw // 2, gy - 12))
            time.sleep(0.2)
            for _ in range(20):
                self.xdo("xdotool mousemove_relative --sync 10 5")
                time.sleep(0.03)
            self.xdo("xdotool mouseup 1")
            time.sleep(0.5)
            t1 = time.time()
            m1 = self.stats()
            dt = max(0.1, t1 - t0)
            print("DRAG baseline cpu=%.2f%% wakeups=%.1f/s" % (
                (m1[0] - m0[0]) / 100.0 / dt * 100.0, (m1[1] - m0[1]) / dt))
            self.xdo("pkill -x xterm")
            time.sleep(0.8)

        # Several windows open together, then close all.
        for i in range(3):
            self.xterm_run("Multi%d" % i)
        self.run("su - dino -c '%s pcmanfm >/dev/null 2>&1 &' " % XENV)
        time.sleep(1.5)
        w = self.xdo("wmctrl -l | wc -l")
        self.check("multiple windows open", self.last_number(w) >= 4,
                   "%d windows" % self.last_number(w))
        self.xdo("pkill -x xterm; pkill -x pcmanfm")
        time.sleep(1.5)
        self.check("multiple windows closed",
                   self.wait_gone("--class xterm") and
                   self.wait_gone("--class pcmanfm"), 4)
        self.check_desktop("desktop after multiple windows")
        self.check("same dino-shell pid after multiple windows",
                   pid0 > 0 and self.get_shell_pid() == pid0,
                   "pid %d" % self.get_shell_pid())

        # Stress: 50 open/close cycles launched from the dock.
        s0 = self.stats()
        t0 = time.time()
        stress_fail = 0
        for i in range(1, 51):
            wid = self.open_from_dock(y_term, "--class xterm", 5)
            if not wid:
                stress_fail = i
                print("stress: terminal did not open at cycle %d" % i)
                break
            if i % 2 == 0:
                self.close_window_id(wid)
            else:
                self.xdo("pkill -x xterm")
            if not self.wait_gone("--class xterm", 4):
                stress_fail = i
                print("stress: terminal did not close at cycle %d" % i)
                break
            if i % 5 == 0 or i == 50:
                pid_now = self.get_shell_pid()
                if pid_now != pid0:
                    stress_fail = i
                    print("stress: dino-shell lost at cycle %d (pid %d)"
                          % (i, pid_now))
                    break
        t1 = time.time()
        s1 = self.stats()
        dt = max(0.1, t1 - t0)
        stress_cpu = (s1[0] - s0[0]) / 100.0 / dt * 100.0
        stress_wake = (s1[1] - s0[1]) / dt
        z1 = self.zombies()
        self.check("50 open/close cycles", stress_fail == 0,
                   "fail at %d" % stress_fail if stress_fail else "all cycles done")
        self.check("dino-shell alive after stress",
                   pid0 > 0 and self.get_shell_pid() == pid0,
                   "pid %d" % self.get_shell_pid())
        print("STRESS cpu=%.2f%% wakeups=%.1f/s zombies_before=%d "
              "zombies_after=%d" % (stress_cpu, stress_wake, z0, z1))
        self.check("no zombie children", z1 == 0, "%d zombies" % z1)
        ppm, _ = self.screenshot("s02-after-stress")
        colors, mean = self.stats_ppm(ppm)
        self.check("desktop drawn after stress", colors > 40,
                   "%d colours mean %s" % (colors, mean))
        self.check_desktop("desktop windows after stress")

        # Window drag and resize.
        self.xterm_run("DragTest")
        wid = self.wait_window("--name DragTest", 8)
        if wid:
            self.xdo("wmctrl -i -r %d -e 0,200,150,500,300" % wid)
            time.sleep(0.7)
            geo = self.xdo("xdotool getwindowgeometry --shell %d" % wid)
            gx = self.last_number(re.search(r"X=(\d+)", geo).group(1)
                                  if re.search(r"X=(\d+)", geo) else "")
            gy = self.last_number(re.search(r"Y=(\d+)", geo).group(1)
                                  if re.search(r"Y=(\d+)", geo) else "")
            gw = self.last_number(re.search(r"WIDTH=(\d+)", geo).group(1)
                                  if re.search(r"WIDTH=(\d+)", geo) else "")
            gh = self.last_number(re.search(r"HEIGHT=(\d+)", geo).group(1)
                                  if re.search(r"HEIGHT=(\d+)", geo) else "")
            m0 = self.stats()
            t0 = time.time()
            self.xdo("xdotool mousemove %d %d mousedown 1"
                     % (gx + gw // 2, gy - 12))
            time.sleep(0.2)
            for step in range(20):
                self.xdo("xdotool mousemove_relative --sync 10 5")
                time.sleep(0.03)
            self.xdo("xdotool mouseup 1")
            time.sleep(0.5)
            t1 = time.time()
            m1 = self.stats()
            dt = max(0.1, t1 - t0)
            print("DRAG cpu=%.2f%% wakeups=%.1f/s" % (
                (m1[0] - m0[0]) / 100.0 / dt * 100.0,
                (m1[1] - m0[1]) / dt))
            geo2 = self.xdo("xdotool getwindowgeometry --shell %d" % wid)
            gx2 = self.last_number(re.search(r"X=(\d+)", geo2).group(1)
                                   if re.search(r"X=(\d+)", geo2) else "")
            gy2 = self.last_number(re.search(r"Y=(\d+)", geo2).group(1)
                                   if re.search(r"Y=(\d+)", geo2) else "")
            moved = (gx2 != gx or gy2 != gy)
            self.check("window drag", moved,
                       "(%d,%d) -> (%d,%d)" % (gx, gy, gx2, gy2))
            # Resize with the window manager and check the shell stays alive.
            self.xdo("wmctrl -i -r %d -e 0,%d,%d,560,360" % (wid, gx2, gy2))
            time.sleep(0.5)
            geo3 = self.xdo("xdotool getwindowgeometry --shell %d" % wid)
            gw2 = self.last_number(re.search(r"WIDTH=(\d+)", geo3).group(1)
                                   if re.search(r"WIDTH=(\d+)", geo3) else "")
            gh2 = self.last_number(re.search(r"HEIGHT=(\d+)", geo3).group(1)
                                   if re.search(r"HEIGHT=(\d+)", geo3) else "")
            self.check("window resize", gw2 != gw or gh2 != gh,
                       "%dx%d -> %dx%d" % (gw, gh, gw2, gh2))
            self.check("same dino-shell pid after drag/resize",
                       pid0 > 0 and self.get_shell_pid() == pid0,
                       "pid %d" % self.get_shell_pid())
            self.xdo("pkill -x xterm")
            time.sleep(0.8)
        else:
            self.fail("window for drag/resize", "not found")
        self.check_desktop("desktop after drag/resize")

        # Wallpaper change.
        self.run("su - dino -c '%s dino-wallpaper light' >/dev/null 2>&1"
                 % XENV)
        time.sleep(2.5)
        ppm, _ = self.screenshot("s03-light")
        c1, mean1 = self.stats_ppm(ppm)
        self.check("wallpaper light applied", c1 > 40 and mean1[0] > 90,
                   "%d colours mean %s" % (c1, mean1))
        self.check_desktop("desktop after light wallpaper")
        self.run("su - dino -c '%s dino-wallpaper dark' >/dev/null 2>&1"
                 % XENV)
        time.sleep(2.5)
        ppm, _ = self.screenshot("s04-dark")
        c2, mean2 = self.stats_ppm(ppm)
        self.check("wallpaper dark applied", c2 > 40 and mean2[0] < 80,
                   "%d colours mean %s" % (c2, mean2))
        self.check("same dino-shell pid after wallpaper",
                   pid0 > 0 and self.get_shell_pid() == pid0,
                   "pid %d" % self.get_shell_pid())

        # Logout and login again.
        self.run("pkill -u dino -x icewm")
        login_back = False
        for _ in range(40):
            time.sleep(1.0)
            if "dino-greeter" in self.run("pgrep -x dino-greeter"):
                login_back = True
                break
        self.check("logout back to login", login_back)
        time.sleep(2)
        relog = self.greeter_login()
        self.check("login again", relog)
        time.sleep(3)
        new_pid = self.get_shell_pid()
        self.check("new dino-shell active after login", new_pid > 0,
                   "pid %d" % new_pid)
        self.shell_pid = new_pid if new_pid else pid0
        desk, dock, panel = self.desktop_counts()
        self.check("desktop restored after login",
                   desk >= 1 and dock >= 1 and panel >= 1,
                   "desktop=%d dock=%d panel=%d" % (desk, dock, panel))
        ppm, _ = self.screenshot("s05-relogin")
        colors, mean = self.stats_ppm(ppm)
        self.check("desktop drawn after login", colors > 40,
                   "%d colours mean %s" % (colors, mean))
        count = self.last_number(self.run("pgrep -x dino-shell | wc -l"))
        self.check("one dino-shell process", count == 1, "%d processes" % count)

        if self.args.debug_shell:
            logtext = self.run("cat /tmp/dino-shell.log 2>/dev/null; echo LOG_END")
            print("shell stderr log:\n%s" % logtext[-2000:])

        self.send("poweroff -f\n")
        for _ in range(30):
            if self.proc.poll() is not None:
                break
            time.sleep(1)
        self.check("poweroff", self.proc.poll() is not None)
        self.stop()
        return 0 if not self.failures else 1

    def stop(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=10)

    def cleanup(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def save_log(self):
        if self.args.log:
            with open(self.args.log, "w", encoding="utf-8") as fh:
                fh.write("".join(self.log))


def main():
    ap = argparse.ArgumentParser(description="DinoLinux desktop shell stability test")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--ram", type=int, default=1024)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--log")
    ap.add_argument("--shots", default="out/shots-stability")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--debug-shell", action="store_true")
    args = ap.parse_args()
    if not os.path.isfile(args.iso):
        print("test: ISO does not exist: %s" % args.iso, file=sys.stderr)
        return 2
    os.makedirs(args.shots, exist_ok=True)
    test = StabilityTest(args)
    try:
        rc = test.run_all()
    finally:
        test.save_log()
        test.cleanup()
    print("screenshot: %s" % ", ".join(os.path.basename(s) for s in test.shots))
    print("result: %s" % ("PASS" if rc == 0 else "FAIL"))
    if test.failures:
        print("failures: %s" % ", ".join(test.failures))
    return rc


if __name__ == "__main__":
    sys.exit(main())
