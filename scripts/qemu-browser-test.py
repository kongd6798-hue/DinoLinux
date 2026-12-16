#!/usr/bin/env python3
"""DinoLinux - Dino Browser test in QEMU.

Boots the Lite ISO in QEMU, logs in through dino-greeter and checks the
browser integration and its basic functions:

  - dock icon, menu entry, .desktop file, default URL handler
  - homepage, HTTPS, Wikipedia, GitHub, search engine
  - tabs, find in page, zoom, bookmarks, history, downloads
  - PDF opening with the WebKitGTK PDF.js viewer
  - copy and paste in the address bar
  - RAM with the browser closed, 1 tab and 5 light tabs

Saves screenshots in out/shots-browser/.
"""
import argparse
import base64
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
XENV = "export DISPLAY=:0 XAUTHORITY=/home/dino/.Xauthority; "


def key_for(ch):
    if ch.isupper():
        return "shift-" + ch.lower()
    if ch.isdigit() or ch.islower():
        return ch
    return SHIFTED.get(ch, ch)


def make_pdf():
    """Small valid one-page PDF with a line of text."""
    objs = []
    objs.append(b"<< /Type /Catalog /Pages 2 0 R >>")
    objs.append(b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
    objs.append(b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 400 240] "
                b"/Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >> >>")
    stream = b"BT /F1 20 Tf 40 130 Td (Dino Browser PDF OK) Tj ET"
    objs.append(b"<< /Length %d >>\nstream\n%s\nendstream" % (len(stream), stream))
    objs.append(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    out = b"%PDF-1.4\n"
    offs = [0]
    for i, body in enumerate(objs, start=1):
        offs.append(len(out))
        out += b"%d 0 obj\n%s\nendobj\n" % (i, body)
    xref = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objs) + 1)
    for off in offs[1:]:
        out += b"%010d 00000 n \n" % off
    out += (b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n"
            % (len(objs) + 1, xref))
    return out


class BrowserTest:
    def __init__(self, args):
        self.args = args
        self.log = []
        self.failures = []
        self.mon = None
        self.tmp = tempfile.mkdtemp(prefix="dino-browser-")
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

    # -- QEMU -----------------------------------------------------------
    def start(self):
        sock = os.path.join(self.tmp, "mon.sock")
        self.sock = sock
        cmd = [
            self.args.qemu,
            "-m", str(self.args.ram),
            "-display", "none",
            "-vga", self.args.vga,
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

    def screenshot(self, name, window=None):
        if window:
            cmd = (XENV + "wid=$(xdotool search --name '%s' | head -1); "
                   "xwd -id $wid -silent -out /run/shots/%s.xwd; "
                   "sync; echo XWD_DONE" % (window, name))
        else:
            cmd = ("DISPLAY=:0 XAUTHORITY=/run/dino-greeter.xauth "
                   "xwd -root -silent -out /run/shots/%s.xwd; "
                   "sync; echo XWD_DONE" % name)
        out = self.run(cmd)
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
            r = subprocess.run(["pnmtopng", ppm], stdout=f,
                               stderr=subprocess.PIPE, check=False)
        print("png: %s (%s rc=%s)" % (png, os.path.exists(png), r.returncode))
        shutil.copyfile(ppm, os.path.join(self.args.shots, name + ".ppm"))
        self.shots.append(png)
        return ppm, png

    @staticmethod
    def stats(ppm):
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

    # -- browser actions -------------------------------------------------
    def xdo(self, command, timeout=25):
        return self.run(XENV + command, timeout)

    def wait_browser(self, timeout=30):
        deadline = time.time() + timeout
        while time.time() < deadline:
            text = self.run("pgrep -x dino-browser")
            if self.last_number(text) >= 1:
                return True
            time.sleep(1.0)
        return False

    def activate(self):
        self.xdo("wmctrl -a 'Dino Browser' 2>/dev/null || "
                 "xdotool search --class dino-browser windowactivate --sync "
                 "2>/dev/null", 10)
        time.sleep(0.4)

    def navigate(self, url, wait=10):
        self.activate()
        self.xdo("xdotool key ctrl+l")
        time.sleep(0.3)
        self.xdo("xdotool key ctrl+a; xdotool type --delay 12 '%s'; "
                 "xdotool key Return" % url)
        time.sleep(wait)

    def history(self):
        return self.run("cat /home/dino/.config/dino-browser/history.txt 2>/dev/null")

    def windows(self):
        return self.xdo("wmctrl -l")

    def mem_used(self):
        text = self.run("free -m | awk '/Mem:/{print $3}'")
        return self.last_number(text)

    def browser_rss(self):
        # PSS is the fair share of shared libraries: RSS counts them for
        # every WebKit process.
        text = self.run("ps -eo pid,comm | grep -E 'dino-browser|WebKit' | "
                        "awk '{print $1}' | while read p; do "
                        "grep '^Pss:' /proc/$p/smaps_rollup 2>/dev/null; done | "
                        "awk '{s+=$2} END {print s+0}'")
        nums = [int(x) for x in re.findall(r"\d+", text)]
        return nums[-1] if nums else 0

    # -- test -----------------------------------------------------------
    def run_all(self):
        self.start()
        if not self.serial_login():
            self.stop()
            return 1

        # Wait for the greeter, then log in through the real keyboard path.
        if self.read_until("DinoLinux", 1) is None:
            pass
        for _ in range(60):
            if "dino-greeter" in self.run("pgrep -x dino-greeter"):
                break
            time.sleep(1.0)
        time.sleep(2)
        for ch in PASSWORD:
            self.monitor("sendkey " + key_for(ch), wait=0.06)
        self.monitor("sendkey ret", wait=0.2)
        ok = False
        for _ in range(45):
            if self.last_number(self.run("pgrep -x icewm")) >= 1:
                ok = True
                break
            time.sleep(1.0)
        self.check("desktop login", ok)
        time.sleep(3)

        # Integration files.
        text = self.run("ls -l /usr/bin/dino-browser "
                        "/usr/share/applications/dino-browser.desktop "
                        "/usr/share/dino/browser/home.html "
                        "/usr/share/dino/icons/png/web-browser.png 2>&1")
        self.check("browser files installed", "dino-browser" in text and
                   "home.html" in text and "web-browser.png" in text)
        text = self.run("su - dino -c 'HOME=/home/dino "
                        "xdg-mime query default x-scheme-handler/https' 2>&1", 20)
        self.check("default browser for https",
                   "dino-browser.desktop" in text, text.strip().splitlines()[-1:])
        text = self.run("su - dino -c 'HOME=/home/dino "
                        "xdg-mime query default x-scheme-handler/http' 2>&1", 20)
        self.check("default browser for http",
                   "dino-browser.desktop" in text)
        text = self.run("grep -c 'dino-browser' /etc/xdg/mimeapps.list")
        self.check("mimeapps default", self.last_number(text) >= 1)

        # Browser closed RAM baseline.
        time.sleep(2)
        ram_closed = self.mem_used()

        # Open the browser from the dock (3rd icon: menu, files, browser).
        self.xdo("xdotool mousemove 29 332 click 1")
        opened = self.wait_browser(35)
        if not opened:
            diag = self.run("su - dino -c 'DISPLAY=:0 "
                            "XAUTHORITY=/home/dino/.Xauthority timeout 6 "
                            "dino-browser >/tmp/browser.log 2>&1'; "
                            "tail -30 /tmp/browser.log 2>/dev/null", 20)
            print("browser diagnostic:\n" + diag)
        self.check("browser opens from dock", opened)
        if not opened:
            self.stop()
            return 1
        time.sleep(8)
        text = self.windows()
        self.check("browser window", "Dino Browser" in text or
                   "dino-browser" in text.lower())
        ppm, png = self.screenshot("01-home")
        colors, mean = self.stats(ppm)
        self.check("homepage drawn", colors > 30,
                   "%d colours mean %s" % (colors, mean))

        ram_1tab = self.mem_used()
        rss_1tab = self.browser_rss()
        print("benchmark: closed %d MB, 1 tab %d MB (browser+WebKit PSS %d kB)"
              % (ram_closed, ram_1tab, rss_1tab))

        # HTTPS: example.com
        self.navigate("https://example.com", 12)
        h = self.history()
        self.check("HTTPS example.com", "https://example.com" in h,
                   "history entries %d" % h.count("\n"))
        ppm, png = self.screenshot("02-https-example")
        colors, mean = self.stats(ppm)
        self.check("HTTPS page drawn", colors > 20, "%d colours" % colors)

        # Wikipedia
        self.navigate("https://en.wikipedia.org/wiki/Linux", 14)
        h = self.history()
        self.check("Wikipedia page", "en.wikipedia.org/wiki/Linux" in h)
        ppm, png = self.screenshot("03-wikipedia")
        colors, mean = self.stats(ppm)
        self.check("Wikipedia drawn", colors > 30, "%d colours" % colors)

        # GitHub
        self.navigate("https://github.com/kongd6798-hue/DinoLinux", 16)
        h = self.history()
        self.check("GitHub repository", "github.com/kongd6798-hue/DinoLinux" in h)
        ppm, png = self.screenshot("04-github")
        colors, mean = self.stats(ppm)
        self.check("GitHub drawn", colors > 20, "%d colours" % colors)

        # Search engine through the address bar (plain words -> DuckDuckGo).
        self.activate()
        self.xdo("xdotool key ctrl+l; xdotool type --delay 15 "
                 "'DinoLinux Linux'; xdotool key Return")
        time.sleep(14)
        h = self.history()
        self.check("search engine (DuckDuckGo)", "duckduckgo.com" in h)
        ppm, png = self.screenshot("05-search")
        colors, mean = self.stats(ppm)
        self.check("search results drawn", colors > 20, "%d colours" % colors)

        # Copy and paste in the address bar.
        self.activate()
        self.xdo("xdotool key ctrl+l")
        time.sleep(0.3)
        self.xdo("xdotool type --delay 12 'https://example.com/copy-test'")
        time.sleep(0.3)
        self.xdo("xdotool key ctrl+a; xdotool key ctrl+c; xdotool key BackSpace")
        time.sleep(0.3)
        self.xdo("xdotool key ctrl+v")
        time.sleep(0.4)
        self.xdo("xdotool key Return")
        time.sleep(8)
        h = self.history()
        self.check("copy and paste in address bar",
                   "https://example.com/copy-test" in h)

        # Zoom and find in page.
        self.navigate("https://example.com", 10)
        self.activate()
        self.xdo("xdotool key ctrl+plus ctrl+plus ctrl+plus")
        time.sleep(1.0)
        self.xdo("xdotool key ctrl+f")
        time.sleep(0.5)
        self.xdo("xdotool type --delay 30 'Example Domain'")
        time.sleep(1.5)
        ppm, png = self.screenshot("06-find-zoom")
        colors, mean = self.stats(ppm)
        self.check("find bar and zoom drawn", colors > 20, "%d colours" % colors)
        self.xdo("xdotool key Escape")
        self.xdo("xdotool key ctrl+0")

        # Bookmark and bookmarks window.
        self.activate()
        self.xdo("xdotool key ctrl+d")
        time.sleep(1.0)
        bm = self.run("cat /home/dino/.config/dino-browser/bookmarks.txt 2>/dev/null")
        self.check("bookmark saved", "example.com" in bm)
        self.xdo("xdotool key ctrl+b")
        time.sleep(2.0)
        w = self.windows()
        self.check("bookmarks window", "Bookmarks" in w)
        ppm, png = self.screenshot("07-bookmarks", "Bookmarks")
        self.xdo("wmctrl -c 'Bookmarks' 2>/dev/null")
        time.sleep(1.0)

        # History window.
        self.xdo("xdotool key ctrl+h")
        time.sleep(2.0)
        w = self.windows()
        self.check("history window", "History" in w)
        ppm, png = self.screenshot("08-history", "History")
        self.xdo("wmctrl -c 'History' 2>/dev/null")
        time.sleep(1.0)

        # Local HTTP server for download and PDF tests.
        pdf_b64 = base64.b64encode(make_pdf()).decode()
        self.run("mkdir -p /tmp/dl; printf 'DinoBrowserDownloadOK\\n' "
                 "> /tmp/dl/sample.bin; echo '%s' | /bin/busybox base64 -d "
                 "> /tmp/dl/test.pdf; (cd /tmp/dl && /bin/busybox httpd -p "
                 "127.0.0.1:8080); sleep 1; /bin/busybox wget -q -O - "
                 "http://127.0.0.1:8080/sample.bin" % pdf_b64, 20)
        self.run("rm -rf /home/dino/Downloads; mkdir -p /home/dino/Downloads; "
                 "chown dino:dino /home/dino/Downloads")

        # Download a real archive (Content-Disposition: attachment).
        self.navigate("https://github.com/kongd6798-hue/DinoLinux/archive/"
                      "refs/heads/main.tar.gz", 20)
        time.sleep(4)
        dl = self.run("n=$(ls /home/dino/Downloads 2>/dev/null | head -1); "
                      "if [ -n \"$n\" ] && [ -s \"/home/dino/Downloads/$n\" ]; "
                      "then echo DL_OK \"$n\" $(wc -c < "
                      "\"/home/dino/Downloads/$n\"); else echo DL_MISSING; "
                      "ls -l /home/dino/Downloads 2>&1; fi")
        ok_lines = [l.strip() for l in dl.splitlines()
                    if l.strip().startswith("DL_OK ")]
        self.check("file download", bool(ok_lines), ok_lines[-1:])
        self.activate()
        self.xdo("xdotool key ctrl+j")
        time.sleep(2.0)
        w = self.windows()
        self.check("downloads window", "Downloads" in w)
        ppm, png = self.screenshot("09-downloads", "Downloads")
        colors, mean = self.stats(ppm)
        self.check("downloads window drawn", colors > 20, "%d colours" % colors)
        self.xdo("wmctrl -c 'Downloads' 2>/dev/null")
        time.sleep(1.0)

        # PDF in the browser (WebKitGTK PDF.js viewer).
        self.navigate("http://127.0.0.1:8080/test.pdf", 14)
        time.sleep(3)
        ppm, png = self.screenshot("10-pdf")
        colors, mean = self.stats(ppm)
        self.check("PDF opened in browser", mean[0] > 140,
                   "mean %s, %d colours" % (mean, colors))

        # Five light tabs and RAM.
        self.navigate("https://example.com", 10)
        for _ in range(4):
            self.activate()
            self.xdo("xdotool key ctrl+t")
            time.sleep(1.2)
            self.xdo("xdotool key ctrl+l; xdotool type --delay 10 "
                     "'https://example.com'; xdotool key Return")
            time.sleep(5)
        time.sleep(3)
        ram_5tabs = self.mem_used()
        rss_5tabs = self.browser_rss()
        ppm, png = self.screenshot("11-five-tabs")
        colors, mean = self.stats(ppm)
        self.check("five tabs drawn", colors > 20, "%d colours" % colors)
        print("benchmark: closed %d MB, 1 tab %d MB"
              " (browser+WebKit PSS %d kB), 5 tabs %d MB"
              " (browser+WebKit PSS %d kB)"
              % (ram_closed, ram_1tab, rss_1tab, ram_5tabs, rss_5tabs))

        # Back to dock state: close the browser, then power off.
        self.activate()
        self.xdo("xdotool key ctrl+q")
        time.sleep(2)
        text = self.run("pgrep -x dino-browser")
        self.check("browser closes", self.last_number(text) == 0)

        self.send("poweroff -f\n")
        for _ in range(30):
            if self.proc.poll() is not None:
                break
            time.sleep(1)
        self.check("poweroff", self.proc.poll() is not None)
        self.stop()
        return 0 if not self.failures else 1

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
    ap = argparse.ArgumentParser(description="DinoLinux Dino Browser QEMU test")
    ap.add_argument("--iso", required=True)
    ap.add_argument("--ram", type=int, default=1024)
    ap.add_argument("--vga", default="virtio")
    ap.add_argument("--qemu", default="qemu-system-x86_64")
    ap.add_argument("--log")
    ap.add_argument("--shots", default="out/shots-browser")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()
    if not os.path.isfile(args.iso):
        print("test: ISO does not exist: %s" % args.iso, file=sys.stderr)
        return 2
    os.makedirs(args.shots, exist_ok=True)
    test = BrowserTest(args)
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
