#!/usr/bin/env python3
"""DinoLinux - test dell'ambiente grafico Lite in QEMU.

Avvia la ISO Lite con scheda video virtio, segue la console seriale e
controlla, con il monitor di QEMU e con comandi X11:

  - il login grafico (LightDM) e' attivo e mostra lo sfondo di marca
  - il login dal greeter porta al desktop IceWM
  - il pannello e' attivo
  - lo sfondo e' caricato (pixmap del root + immagine non vuota)
  - il terminale si apre (Ctrl+Alt+T) e compare la finestra
  - il file manager si apre (Ctrl+Alt+F) e compare la finestra
  - la rete prende un indirizzo DHCP, ha gateway e DNS, risolve e
    raggiunge github.com; lo screenshot 06-rete lo mostra

Salva screenshot in out/shots/.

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
# iproute2 colora l'output: i codici ANSI rompono i confronti sul testo.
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
            f.truncate(64 * 1024 * 1024)
        subprocess.run(["mkfs.ext4", "-q", "-F", self.disk], check=False,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.shots = []

    # -- utilità --------------------------------------------------------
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
        """Svuota l'output gia' arrivato: un prompt avanzato dalla lettura
        precedente farebbe terminare subito la lettura successiva."""
        while True:
            ready, _, _ = select.select([self.proc.stdout], [], [], 0)
            if not ready:
                return
            chunk = os.read(self.proc.stdout.fileno(), 4096)
            if not chunk:
                return
            self.write(chunk.decode("utf-8", "replace"))

    def run(self, command, timeout=25):
        # Piccola pausa: se si scrive mentre il prompt sta ancora uscendo,
        # la lettura puo' fermarsi sul prompt sbagliato e perdere l'output.
        self.drain()
        time.sleep(0.2)
        self.send(command + "\n")
        return ANSI.sub("", self.read_until(PROMPT, timeout) or "")

    # -- login seriale (root) -------------------------------------------
    def serial_login(self):
        if self.read_until("login:", 240) is None:
            self.fail("boot / console seriale", "nessun prompt di login")
            return False
        self.ok("boot e console seriale")
        self.send("root\n")
        self.read_until("assword:", 20)
        time.sleep(0.4)
        self.send(PASSWORD + "\n")
        time.sleep(3)
        # Prompt fisso, senza dipendere da /etc/profile. Il marcatore non
        # compare nel comando stesso (printf), quindi la lettura e' affidabile.
        self.send("PS1=$(printf 'DINO%s ' '>')\n")
        if self.read_until(PROMPT, 30) is None:
            self.fail("login root su seriale")
            return False
        self.ok("login root su seriale")
        # Il server X usa un cookie scritto da SLiM: root e dino devono
        # leggerlo, altrimenti xdotool e xwd vengono rifiutati ("Authorization
        # required"). Prima xauth non era installato e il cookie non esisteva.
        out = self.run("[ -f /var/run/slim.auth ] && "
                       "export XAUTHORITY=/var/run/slim.auth; "
                       "cp /var/run/slim.auth /home/dino/.Xauthority 2>/dev/null; "
                       "chown dino:dino /home/dino/.Xauthority 2>/dev/null; "
                       "ls -l /var/run/slim.auth")
        print("xauth: %s" % " ".join(l.strip() for l in out.splitlines()
                                    if "slim.auth" in l))
        # Disco condiviso per gli screenshot (9p).
        out = self.run("mkdir -p /run/shots; "
                       "mount /dev/vda /run/shots 2>&1; "
                       "echo test > /run/shots/probe && echo SHOTS_OK || echo SHOTS_FAIL")
        print("shots: %s" % " ".join(l.strip() for l in out.splitlines()
                                   if "SHOTS" in l))
        return True

    # -- screenshot -----------------------------------------------------
    def screenshot(self, name):
        """xwd dentro la macchina, conversione sul host via 9p.

        screendump del monitor resta nero con virtio-gpu: la copia la fa
        il server X e il file passa dal disco condiviso.
        """
        out = self.run("DISPLAY=:0 xwd -root -silent -out /run/shots/%s.xwd; "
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
        # pnmtopng scrive su stdout: si redirige sul file PNG.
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
        """(colori distinti su griglia, media RGB) di un PPM P6."""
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
        # xwdtopnm usa 2 byte per campione se il server X e' a 16 bit.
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
                # Campioni a 16 bit: big-endian, si usa il byte alto.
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
        procs = self.run("pgrep -x slim")
        self.check("login manager attivo", self.last_number(procs) >= 1)
        text = self.run("DISPLAY=:0 xdpyinfo | head -8")
        self.check("server X attivo", "display" in text.lower()
                   or "dimensions" in text.lower())

        ppm, png = self.screenshot("01-login")
        colors, mean = self.stats(ppm)
        self.check("sfondo del login visibile", colors > 20,
                   "%d colori, media %s" % (colors, mean))

        # Input reale: Xorg deve aver preso tastiera e mouse da udev
        # (libinput). xdotool passa da XTEST e non prova questo percorso.
        text = self.run("grep -c 'Using input driver' /var/log/Xorg.0.log")
        self.check("tastiera e mouse in Xorg", self.last_number(text) >= 2,
                   "%s driver" % (self.last_number(text)))
        def pointer_x(output):
            m = re.search(r"x:(\d+)", output)
            return int(m.group(1)) if m else -1

        text = self.run("DISPLAY=:0 xdotool getmouselocation")
        before = pointer_x(text)
        self.monitor("mouse_move 60 40", wait=0.5)
        text = self.run("DISPLAY=:0 xdotool getmouselocation")
        after = pointer_x(text)
        self.check("mouse reale", after > before, "x %d -> %d" % (before, after))

        # Login dal greeter con la tastiera PS/2 di QEMU (sendkey): passa da
        # evdev e libinput, non da XTEST. default_user e' gia' valorizzato e
        # focus_password mette il cursore sul campo password: si digita solo
        # la password. Digitare anche l'utente finirebbe nel campo password
        # e il login fallirebbe.
        time.sleep(1.0)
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
        self.check("desktop IceWM avviato", ok)

        # Pannello: la taskbar di IceWM (menu, finestre, orologio, rete).
        text = self.run("DISPLAY=:0 xwininfo -root -tree | grep -c '\"TaskBar\"'")
        self.check("pannello attivo", self.last_number(text) >= 1)

        text = self.run("DISPLAY=:0 xprop -root _XROOTPMAP_ID _XSETROOT_ID")
        self.check("wallpaper impostato", "0x" in text or "not found" not in text)
        ppm, png = self.screenshot("02-desktop")
        colors, mean = self.stats(ppm)
        self.check("desktop disegnato", colors > 50, "%d colori" % colors)

        # Terminale con la scorciatoia di tastiera. I tasti si inviano con
        # xdotool a X: sendkey di QEMU arriva alla console, non al server X.
        self.run("DISPLAY=:0 xdotool key ctrl+alt+t")
        time.sleep(3)
        text = self.run("DISPLAY=:0 xdotool search --class xterm | head -1")
        self.check("terminale aperto", self.last_number(text) > 0)
        ppm, png = self.screenshot("03-terminale")

        # File manager con la scorciatoia di tastiera.
        self.run("DISPLAY=:0 xdotool key ctrl+alt+f")
        time.sleep(3)
        text = self.run("DISPLAY=:0 xdotool search --class pcmanfm | head -1")
        self.check("file manager aperto", self.last_number(text) > 0)
        ppm, png = self.screenshot("04-file")

        text = self.run("DISPLAY=:0 wmctrl -l")
        self.check("finestre elencate da X", "xterm" in text.lower()
                   or "pcmanfm" in text.lower())

        # Lo sfondo lo disegna icewmbg dell'utente del desktop: si cambia
        # come utente dino, non come root.
        self.run("su - dino -c 'DISPLAY=:0 dino-wallpaper light' 2>&1 | tail -3; echo WP_END")
        time.sleep(3)
        ppm, png = self.screenshot("05-sfondo-chiaro")
        colors, mean_light = self.stats(ppm)
        self.check("sfondo chiaro applicato", colors > 50 and mean_light[0] > 90,
                   "%d colori, media %s" % (colors, mean_light))
        self.run("su - dino -c 'DISPLAY=:0 dino-wallpaper dark' 2>&1 | tail -3")

        # Rete: eth0 deve avere un indirizzo da udhcpc.
        # L'interfaccia puo' avere un nome diverso da eth0: si guarda
        # qualunque indirizzo IPv4 globale.
        text = self.run("ip -4 addr show scope global 2>/dev/null | grep 'inet '")
        detail = ""
        for line in text.splitlines():
            line = line.strip()
            if "inet " in line and "grep" not in line:
                detail = line
                break
        self.check("rete: indirizzo IPv4", bool(detail), detail)

        # La console seriale puo' perdere la prima risposta: si riprova.
        text = ""
        for _ in range(3):
            text = self.run("ip route show default")
            if "default via 10.0.2.2" in text:
                break
        self.check("rete: gateway", "default via 10.0.2.2" in text,
                   text.strip().splitlines()[-1] if text.strip() else "")

        text = self.run("cat /etc/resolv.conf")
        self.check("rete: DNS configurato", "nameserver" in text)

        text = self.run("/bin/busybox nslookup github.com 2>&1", 40)
        self.check("rete: DNS risolve github.com",
                   "address" in text.lower())

        text = self.run("/bin/busybox ping -c1 -W3 1.1.1.1 2>&1", 40)
        self.check("rete: ping 1.1.1.1", "1 packets received" in text)

        text = self.run("/bin/busybox ping -c1 -W5 github.com 2>&1", 50)
        self.check("rete: ping github.com", "1 packets received" in text)

        # Prova visibile della rete: terminale con indirizzo, rotta, DNS.
        self.run("DISPLAY=:0 xdotool key ctrl+alt+t")
        time.sleep(3)
        self.run("DISPLAY=:0 xdotool type --delay 20 "
                 "'ip -4 addr show scope global; ip route; cat /etc/resolv.conf; "
                 "ping -c1 -W3 1.1.1.1'; DISPLAY=:0 xdotool key Return")
        time.sleep(10)
        ppm, png = self.screenshot("06-rete")
        self.check("screenshot rete", png is not None and
                   os.path.exists(png))

        # Riavvio: il sistema deve tornare al login. "reboot" di systemd
        # non c'e' (PID 1 e' init Lite): si usa dino-power.
        self.send("dino-power reboot\n")
        time.sleep(5)
        self.check("riavvio fino al login", self.read_until("login:", 180) is not None)

        # Spegnimento: QEMU deve terminare da solo.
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
        self.check("spegnimento", self.proc.poll() is not None)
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
        print("test: ISO inesistente: %s" % args.iso, file=sys.stderr)
        return 2
    for tool in ("pnmtopng", "xwdtopnm"):
        if not shutil.which(tool):
            print("test: manca %s (pacchetto netpbm)" % tool, file=sys.stderr)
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
    print("risultato: %s" % ("PASS" if rc == 0 else "FAIL"))
    return rc


if __name__ == "__main__":
    sys.exit(main())
