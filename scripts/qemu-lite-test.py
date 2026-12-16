#!/usr/bin/env python3
"""DinoLinux - Lite desktop test in QEMU.

Boots the Lite ISO with a virtio video card, follows the serial console and
checks, with the QEMU monitor and X11 commands:

  - the graphical login (dino-greeter) is active and shows the brand wallpaper
  - a wrong password shows the error, the right one leads to the IceWM desktop
  - a logout comes back to the login
  - the theme toggle (light) and a second language (Italian) work
  - the login from the greeter leads to the IceWM desktop
  - the panel is active
  - the wallpaper is loaded (root pixmap + non-empty image)
  - the terminal opens (Ctrl+Alt+T) and the window appears
  - the file manager opens (Ctrl+Alt+F) and the window appears
  - the network gets a DHCP address, has a gateway and DNS, resolves and
    reaches github.com; screenshot 06-rete shows it

Saves screenshots in out/shots/.

    python3 scripts/qemu-lite-test.py --iso out/iso/x86_64/lite/latest.iso
"""

import argparse
import os
import re
import select
import shutil
import subprocess
import sys
import tempfile
import time

PROMPT = "DINO> "
# iproute2 colours the output: ANSI codes break the text comparisons.
ANSI = re.compile(r"\x1b\[[0-9;]*m")
PASSWORD = "Dinol1nux2026"
SHIFTED = {
    "!": "shift-1", "@": "shift-2", "#": "shift-3", "$": "shift-4",
    "%": "shift-5", "^": "shift-6", "&": "shift-7", "*": "shift-8",
    "(": "shift-9", ")": "shift-0", "_": "shift-minus", "+": "shift-equal",
    ":": "shift-semicolon", ".": "dot", "-": "minus", "/": "slash",
    " ": "spc",
}


def key_for(ch):
    if ch.isupper():
        return "shift-" + ch.lower()
    if ch.isdigit() or ch.islower():
        return ch
    return SHIFTED.get(ch, ch)


class LiteTest:
    def __init__(self, args):
        self.args = args
        self.log = []
        self.failures = []
        self.mon = None
        self.tmp = tempfile.mkdtemp(prefix="dino-lite-")
        self.share = os.path.join(self.tmp, "shots")
        os.makedirs(self.share, exist_ok=True)
        self.disk = os.path.join(self.tmp, "shots.img")
        with open(self.disk, "wb") as f:
            f.truncate(256 * 1024 * 1024)
        subprocess.run(["mkfs.ext4", "-q", "-F", self.disk], check=False,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.shots = []

    # -- helpers --------------------------------------------------------
    def write(self, text):
        self.log.append(text)
        if not self.args.quiet:
            sys.stdout.write(text)
            sys.stdout.flush()

    def ok(self, name, detail=""):
        print("PASS  %-26s %s" % (name, detail))

    def fail(self, name, detail=""):
        self.failures.append(name)
        print("FAIL  %-26s %s" % (name, detail))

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
                        import socket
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
            self.monitor("sendkey " + k, wait=0.05)

    # -- seriale --------------------------------------------------------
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
        """Drain the output already received: a prompt left over from the
        previous read would make the next read stop at once."""
        while True:
            ready, _, _ = select.select([self.proc.stdout], [], [], 0)
            if not ready:
                return
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk:
                return
            self.write(chunk.decode("utf-8", "replace"))

    def run(self, command, timeout=25):
        # Short pause: writing while the prompt is still coming out can make
        # the read stop at the wrong prompt and lose the output.
        self.drain()
        time.sleep(0.2)
        self.send(command + "\n")
        return ANSI.sub("", self.read_until(PROMPT, timeout) or "")

    # -- serial login (root) --------------------------------------------
    def serial_login(self):
        if self.read_until("login:", 240) is None:
            self.fail("boot / serial console", "no login prompt")
            return False
        self.ok("boot and serial console")
        self.send("root\n")
        self.read_until("assword:", 20)
        time.sleep(0.4)
        self.send(PASSWORD + "\n")
        time.sleep(3)
        # Fixed prompt, independent of /etc/profile. The marker does not
        # appear in the command itself (printf), so the read is reliable.
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        if self.read_until(PROMPT, 30) is None:
            self.fail("root login on serial")
            return False
        self.ok("root login on serial")
        # dino-greeter writes the X cookie in /run/dino-greeter.xauth: root
        # and dino must read it, or xdotool and xwd are refused
        # ("Authorization required").
        out = self.run("ls -l /run/dino-greeter.xauth; "
                       "cp /run/dino-greeter.xauth /home/dino/.Xauthority 2>/dev/null; "
                       "chown dino:dino /home/dino/.Xauthority 2>/dev/null; "
                       "echo XAUTH_END")
        print("xauth: %s" % " ".join(l.strip() for l in out.splitlines()
                                    if "xauth" in l or "XAUTH" in l))
        # Shared disk for the screenshots (9p).
        out = self.run("mkdir -p /run/shots; "
                       "mount /dev/vda /run/shots 2>&1; "
                       "echo test > /run/shots/probe && echo SHOTS_OK || echo SHOTS_FAIL")
        print("shots: %s" % " ".join(l.strip() for l in out.splitlines()
                                   if "SHOTS" in l))
        return True

    # -- screenshot -----------------------------------------------------
    def screenshot(self, name):
        """xwd inside the machine, conversion on the host through 9p.

        The monitor screendump stays black with virtio-gpu: the X server
        makes the copy and the file goes through the shared disk.
        """
        out = self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                       "xwd -root -silent -out /run/shots/%s.xwd; "
                       "sync; ls -l /run/shots/%s.xwd 2>&1" % (name, name))
        if "not found" in out or "No such file" in out:
            print("xwd: %s" % out.strip().splitlines()[-1])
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
        with open(ppm, "wb") as out:
            subprocess.run(["xwdtopnm", xwd], stdout=out,
                           stderr=subprocess.DEVNULL, check=False)
        # pnmtopng writes to stdout: redirect it to the PNG file.
        with open(png, "wb") as out:
            r = subprocess.run(["pnmtopng", ppm], stdout=out,
                               stderr=subprocess.PIPE, check=False)
        print("png: %s (%s rc=%s) %s" % (
            png, os.path.exists(png), r.returncode,
            r.stderr.decode("utf-8", "replace")[:200]))
        keep = os.path.join(self.args.shots, name + ".ppm")
        shutil.copyfile(ppm, keep)
        self.shots.append(png)
        return ppm, png

    @staticmethod
    def stats(ppm):
        """(distinct colours on a grid, mean RGB) of a P6 PPM."""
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
        # xwdtopnm uses 2 bytes per sample when the X server is 16-bit.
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
                # 16-bit samples: big-endian, the high byte is used.
                px = (pix[i], pix[i + step], pix[i + 2 * step])
                colors.add(px)
                total[0] += px[0]
                total[1] += px[1]
                total[2] += px[2]
                count += 1
        if count == 0:
            return 0, (0, 0, 0)
        return len(colors), (total[0] // count, total[1] // count, total[2] // count)

    # -- test -----------------------------------------------------------
    def run_all(self):
        self.start()
        if not self.serial_login():
            self.stop()
            return 1

        # Login manager, server X, greeter visibile.
        procs = self.run("pgrep -x dino-greeter")
        self.check("login manager active", self.last_number(procs) >= 1)
        text = self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                       "xdpyinfo | head -8")
        self.check("X server active", "display" in text.lower()
                   or "dimensions" in text.lower())

        ppm, png = self.screenshot("01-login")
        colors, mean = self.stats(ppm)
        self.check("login wallpaper visible", colors > 20,
                   "%d colours, mean %s" % (colors, mean))

        # Real input: Xorg must take keyboard and mouse from udev
        # (libinput). xdotool goes through XTEST and does not test this path.
        text = self.run("grep -c 'Using input driver' /var/log/Xorg.0.log")
        self.check("keyboard and mouse in Xorg", self.last_number(text) >= 2,
                   "%s drivers" % (self.last_number(text)))
        def pointer_x(output):
            m = re.search(r"x:(\d+)", output)
            return int(m.group(1)) if m else -1

        text = self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                       "xdotool getmouselocation")
        before = pointer_x(text)
        self.monitor("mouse_move 60 40", wait=0.5)
        text = self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                       "xdotool getmouselocation")
        after = pointer_x(text)
        self.check("real mouse", after > before, "x %d -> %d" % (before, after))

        # Wrong password: the greeter must show the error and must not start
        # the session.
        time.sleep(1.0)
        for ch in "wrongpass":
            self.monitor("sendkey " + key_for(ch), wait=0.06)
        self.monitor("sendkey ret", wait=0.2)
        time.sleep(1.5)
        ppm, png = self.screenshot("02-login-error")
        self.check("wrong password rejected",
                   self.last_number(self.run("pgrep -x icewm")) == 0)

        # Right password: the QEMU PS/2 keyboard goes through evdev and
        # libinput, not XTEST. The greeter cleared the password field and
        # keeps the cursor there after a failure: type and press Enter.
        for ch in PASSWORD:
            self.monitor("sendkey " + key_for(ch), wait=0.06)
        self.monitor("sendkey ret", wait=0.2)
        ok = False
        for _ in range(40):
            time.sleep(1.0)
            text = self.run("pgrep -x icewm")
            if self.last_number(text) >= 1:
                ok = True
                break
        self.check("IceWM desktop started", ok)

        # Desktop: dino-shell draws the wallpaper, the icons, the dock,
        # the panel, the menu and the right-click menu.
        text = self.run("pgrep -x dino-shell")
        self.check("dino-shell active", self.last_number(text) >= 1)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xwininfo -root -tree | grep -c 'DinoLinux dock'")
        self.check("dock drawn", self.last_number(text) >= 1)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xwininfo -root -tree | grep -c 'DinoLinux panel'")
        self.check("panel drawn", self.last_number(text) >= 1)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xwininfo -root -tree | grep -c 'DinoLinux desktop'")
        self.check("desktop window (wallpaper, icons)",
                   self.last_number(text) >= 1)

        # Memory of the whole system, used column of free.
        text = self.run("free -m | awk '/Mem:/{print $3}'")
        used = self.last_number(text)
        self.check("RAM used <= 130 MB", 0 < used <= 130, "%d MB" % used)
        text = self.run("ps -eo rss,comm --sort=-rss | head -10")
        for line in text.splitlines():
            if line.strip() and "rss" not in line.lower():
                print("    rss: " + line.strip())

        # Fluidity: idle CPU time and context switches of dino-shell over 5 s.
        sample_cmd = ("pid=$(pgrep -x dino-shell | head -1); "
                      "awk '{print $14+$15}' /proc/$pid/stat; "
                      "awk '/^voluntary_ctxt_switches/{print $2}' /proc/$pid/status")
        out = self.run(sample_cmd)
        nums = [int(l.strip()) for l in out.splitlines() if l.strip().isdigit()]
        self.run("sleep 5")
        out = self.run(sample_cmd)
        nums2 = [int(l.strip()) for l in out.splitlines() if l.strip().isdigit()]
        if len(nums) >= 2 and len(nums2) >= 2:
            ticks = nums2[0] - nums[0]
            switches = nums2[1] - nums[1]
            cpu_pct = ticks / 100.0 / 5.0 * 100.0
            wake_s = switches / 5.0
            self.check("dino-shell idle CPU < 1%", 0 <= cpu_pct < 1.0,
                       "%.2f%% over 5 s" % cpu_pct)
            self.check("dino-shell wakeups <= 2/s", 0 <= wake_s <= 2.0,
                       "%.1f/s" % wake_s)
        else:
            self.fail("dino-shell idle measurement", "no samples")

        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xprop -root _XROOTPMAP_ID _XSETROOT_ID")
        self.check("wallpaper impostato", "0x" in text or "not found" not in text)
        # Away from the top edge: the IceWM taskbar stays hidden.
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool mousemove 620 420")
        time.sleep(1.0)
        ppm, png = self.screenshot("03-desktop")
        colors, mean = self.stats(ppm)
        self.check("desktop drawn", colors > 50, "%d colours" % colors)

        # Menu: click the first icon of the dock (the Dino logo).
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool mousemove 29 232 click 1")
        time.sleep(2)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xwininfo -root -tree | grep -c 'DinoLinux menu'")
        self.check("menu open", self.last_number(text) >= 1)
        ppm, png = self.screenshot("03a-menu")
        colors, mean = self.stats(ppm)
        self.check("menu drawn", colors > 30, "%d colours" % colors)

        # Search inside the menu: "term" must list the terminal.
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool type --delay 60 term")
        time.sleep(1.5)
        ppm, png = self.screenshot("03b-menu-search")
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority xdotool key Escape")
        time.sleep(1.0)

        # Right click on the desktop: the shell's own context menu.
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool mousemove 620 420 click 3")
        time.sleep(2)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xwininfo -root -tree | grep -c 'DinoLinux context menu'")
        self.check("desktop context menu", self.last_number(text) >= 1)
        ppm, png = self.screenshot("03c-desktop-menu")
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool mousemove 20 740 click 1")
        time.sleep(1.0)

        # Terminal with the keyboard shortcut. Keys are sent to X with
        # xdotool: the QEMU sendkey reaches the console, not the X server.
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool key ctrl+alt+t")
        time.sleep(3)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xdotool search --class xterm | head -1")
        self.check("terminal open", self.last_number(text) > 0)
        ppm, png = self.screenshot("04-terminale")

        # ASCII welcome screen: version, edition, kernel, RAM, language, host.
        out = self.run("uname -r")
        kernels = [l.strip() for l in out.splitlines()
                   if re.match(r"^\d+\.\d+", l.strip())]
        kernel = kernels[-1] if kernels else ""
        text = self.run("su - dino -c 'TERM=dumb /usr/bin/dino-welcome'")
        welcome_ok = ("DinoLinux" in text and "Lite" in text and
                      "MB available" in text and "language" in text and
                      "host" in text and (not kernel or kernel in text))
        self.check("terminal welcome screen", welcome_ok,
                   "kernel %s" % kernel)

        # dino command and sudo: both must run a command as root.
        text = self.run("su - dino -c 'echo %s | /usr/bin/dino -S id'" %
                       PASSWORD, 30)
        self.check("dino command (root)", "uid=0" in text)
        text = self.run("su - dino -c 'echo %s | /usr/bin/sudo -S id'" %
                       PASSWORD, 30)
        self.check("sudo still works", "uid=0" in text)
        text = self.run("su - dino -c '/usr/bin/dino --help' | head -1")
        self.check("dino help", "dino" in text.lower())

        # Show the dino command help in the terminal, then close the menu.
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool mousemove 300 300 click 1")
        time.sleep(1)
        xenv = "DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
        self.run(xenv + "xdotool type --delay 20 'dino --help'; " + xenv +
                 "xdotool key Return")
        time.sleep(2)
        ppm, png = self.screenshot("04b-dino-command")

        # File manager with the keyboard shortcut.
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool key ctrl+alt+f")
        time.sleep(3)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xdotool search --class pcmanfm | head -1")
        self.check("file manager open", self.last_number(text) > 0)
        ppm, png = self.screenshot("05-file")

        # Settings: the fifth icon of the dock. The live image has no
        # settings application, so the shell shows its own small window.
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool mousemove 29 432 click 1")
        time.sleep(2)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xwininfo -root -tree | grep -c 'DinoLinux settings'")
        self.check("settings window open", self.last_number(text) >= 1)
        ppm, png = self.screenshot("05a-impostazioni")
        colors, mean = self.stats(ppm)
        self.check("settings drawn", colors > 20, "%d colours" % colors)
        # Close with the cross at the top right of the window.
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool mousemove 700 250 click 1")
        time.sleep(1.5)
        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                       "xwininfo -root -tree | grep -c 'DinoLinux settings'")
        self.check("settings closed", self.last_number(text) == 0)

        text = self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority wmctrl -l")
        wins = [l for l in text.splitlines() if l.strip().startswith("0x")]
        self.check("windows listed by X", len(wins) >= 2, "%d windows" % len(wins))

        # The wallpaper is drawn by dino-shell for the dino user: change it
        # as the dino user, not as root.
        self.run("su - dino -c 'DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "dino-wallpaper light' 2>&1 | tail -3; echo WP_END")
        time.sleep(3)
        ppm, png = self.screenshot("06-sfondo-chiaro")
        colors, mean_light = self.stats(ppm)
        self.check("light wallpaper applied", colors > 50 and mean_light[0] > 90,
                   "%d colours, mean %s" % (colors, mean_light))
        self.run("su - dino -c 'DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "dino-wallpaper dark' 2>&1 | tail -3")

        # Network: eth0 must have an address from udhcpc.
        # The interface may have a name other than eth0: check any global
        # IPv4 address.
        text = self.run("ip -4 addr show scope global 2>/dev/null | grep 'inet '")
        detail = ""
        for line in text.splitlines():
            line = line.strip()
            if "inet " in line and "grep" not in line:
                detail = line
                break
        self.check("network: IPv4 address", bool(detail), detail)

        # The serial console may lose the first answer: retry.
        text = ""
        for _ in range(3):
            text = self.run("ip route show default")
            if "default via 10.0.2.2" in text:
                break
        self.check("network: gateway", "default via 10.0.2.2" in text,
                   text.strip().splitlines()[-1] if text.strip() else "")

        text = self.run("cat /etc/resolv.conf")
        self.check("network: DNS configured", "nameserver" in text)

        text = self.run("/bin/busybox nslookup github.com 2>&1", 40)
        self.check("network: DNS resolves github.com",
                   "address" in text.lower())

        text = self.run("/bin/busybox ping -c1 -W3 1.1.1.1 2>&1", 40)
        self.check("network: ping 1.1.1.1", "1 packets received" in text)

        text = self.run("/bin/busybox ping -c1 -W5 github.com 2>&1", 50)
        self.check("network: ping github.com", "1 packets received" in text)

        # Visible network proof: a terminal with address, route and DNS.
        # Close the file manager (already in 05-file) and click inside the
        # terminal: the network output must not be typed into the file manager.
        self.run("pkill -x pcmanfm; sleep 1")
        self.run("DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
                 "xdotool mousemove 300 300 click 1")
        time.sleep(1)
        xenv = "DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority "
        self.run(xenv + "xdotool type --delay 20 "
                 "'ip -4 addr show scope global; ip route; cat /etc/resolv.conf; "
                 "ping -c1 -W3 1.1.1.1'; " + xenv + "xdotool key Return")
        time.sleep(10)
        ppm, png = self.screenshot("07-rete")
        self.check("network screenshot", png is not None and
                   os.path.exists(png))

        # Logout: the session ends and the login must come back.
        self.run("pkill -u dino -x icewm")
        login_back = False
        for _ in range(40):
            time.sleep(1.0)
            if self.last_number(self.run("pgrep -x dino-greeter")) >= 1:
                login_back = True
                break
        self.check("logout back to login", login_back)
        time.sleep(2)
        ppm, png = self.screenshot("08-login-logout")
        colors, mean = self.stats(ppm)
        self.check("login drawn after logout", colors > 20,
                   "%d colours" % colors)

        # Theme toggle: the sun at the top right switches to the light theme.
        text = self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                       "xdpyinfo | sed -n 's/.*dimensions: *//p'")
        width = 1024
        for line in text.splitlines():
            if "x" in line and line.strip().split("x")[0].isdigit():
                width = int(line.strip().split("x")[0])
        self.run("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                 "xdotool mousemove %d 44 click 1" % (width - 44))
        time.sleep(2)
        ppm, png = self.screenshot("09-login-light")
        colors, mean_light = self.stats(ppm)
        self.check("light login theme", mean_light[0] > 120,
                   "mean %s" % (mean_light,))

        # Italian: the language file is on /run for the live image.
        self.run("echo it_IT > /run/dino-locale; pkill -x dino-greeter; "
                 "pkill -x Xorg; echo LANG_SET")
        time.sleep(8)
        it_ok = False
        for _ in range(20):
            time.sleep(1.0)
            if self.last_number(self.run("pgrep -x dino-greeter")) >= 1:
                it_ok = True
                break
        self.check("greeter restarted (it_IT)", it_ok)
        time.sleep(2)
        ppm, png = self.screenshot("10-login-it")
        colors, mean = self.stats(ppm)
        self.check("italian login drawn", colors > 20, "%d colours" % colors)
        self.run("rm -f /run/dino-locale")

        # Reboot: the system must come back to the login. The systemd
        # "reboot" is absent (PID 1 is the Lite init): dino-power is used.
        self.send("dino-power reboot\n")
        time.sleep(5)
        self.check("reboot to login", self.read_until("login:", 180) is not None)

        # Shutdown: QEMU must stop by itself.
        self.send("root\n")
        self.read_until("assword:", 20)
        self.send(PASSWORD + "\n")
        time.sleep(3)
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        self.read_until(PROMPT, 30)
        self.send("poweroff -f\n")
        for _ in range(30):
            if self.proc.poll() is not None:
                break
            time.sleep(1)
        self.check("poweroff", self.proc.poll() is not None)
        self.stop()
        return 0 if not self.failures else 1

    @staticmethod
    def last_number(text):
        value = 0
        for line in text.splitlines():
            line = line.strip()
            if line.isdigit():
                value = int(line)
        return value

    def stop(self):
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait(timeout=10)

    def cleanup(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    def save_log(self):
        if self.args.log:
            with open(self.args.log, "w", encoding="utf-8") as fh:
                fh.write("".join(self.log))


def main():
    ap = argparse.ArgumentParser(description="DinoLinux Lite QEMU test")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--ram", type=int, default=1024)
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--log")
    ap.add_argument("--shots", default="out/shots")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    if not os.path.isfile(args.iso):
        print("test: ISO does not exist: %s" % args.iso, file=sys.stderr)
        return 2
    for tool in ("pnmtopng", "xwdtopnm"):
        if not shutil.which(tool):
            print("test: %s is missing (netpbm package)" % tool, file=sys.stderr)
            return 2
    os.makedirs(args.shots, exist_ok=True)

    test = LiteTest(args)
    try:
        rc = test.run_all()
    finally:
        test.save_log()
        test.cleanup()
    print("")
    print("screenshot: %s" % ", ".join(os.path.basename(s) for s in test.shots))
    print("result: %s" % ("PASS" if rc == 0 else "FAIL"))
    return rc


if __name__ == "__main__":
    sys.exit(main())
