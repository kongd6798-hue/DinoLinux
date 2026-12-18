# Changelog

All notable changes to DinoLinux are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
calendar versions (`YYYY.MM`).

## [Unreleased]

### Added

- `dino` command: a small front end for `sudo` (`dino poweroff`, `dino reboot`,
  `dino pcmanfm`, `dino nano file.txt`, `dino bash`). `sudo` stays available.
- Terminal welcome screen `dino-welcome`: ASCII DINOLINUX logo plus version,
  edition, kernel, available RAM, language and hostname. `dino-terminal` starts
  bash with `/etc/dino/terminal.rc`, which prints it once.
- `scripts/run-lite-qemu.sh` (and `make run-lite`): boots the Lite ISO in QEMU in
  full screen by default (`-display gtk,full-screen=on`), with options for window,
  SDL, standard VGA, UEFI and no KVM.
- `scripts/qemu-lite-video-test.py`: boot matrix check for BIOS/UEFI with standard
  VGA and virtio-gpu.
- `lite-dino-command.png` screenshot and refreshed Lite and login screenshots.
- Desktop shell `dino-shell`: one small X11 client (Cairo + Pango) that draws the
  wallpaper, the desktop icons (double click, drag and drop, context menu), the
  vertical dock on the left, the panel at the bottom, the application menu with
  search and recent files, the right-click menus, a short notice (toast) and a
  small settings window. IceWM remains the window manager only.
- `menu` group in the translation catalogue (19 languages).
- `dino-shell` screenshot set: desktop, menu, menu search, desktop context menu,
  light wallpaper, terminal, settings, network.
- New login screen, `dino-greeter`: one X11 client (Cairo + Pango) with the brand
  wallpaper, a frosted rounded panel, a blurred backdrop, the clock, the user
  medallion, amber focus and hover states, a theme toggle (dark/light) and three
  system buttons (shut down, restart, suspend). It replaces SLiM.
- `login` group in the translation catalogue (19 languages): welcome text, user
  name label, wrong password, restart and suspend.
- English as the official repository language: all documentation, comments and
  user-facing script messages.
- `docs/00-project-status.md` with the status of every area and the test evidence.
- `CONTRIBUTING.md`, `SECURITY.md`, issue templates and a pull request template.
- Release notes in `docs/releases/`.
- Dino Browser: official Lite browser on WebKitGTK 4.1 and GTK3
  (`packages/dino-browser/browser.c`): tabs, history, bookmarks, downloads,
  homepage, address bar with DuckDuckGo search, copy and paste, zoom, find in
  page, PDF via WebKitGTK PDF.js, and multiple URLs as tabs.
- Dino Browser homepage `overlay/lite/usr/share/dino/browser/home.html` with
  inline logo, search, docs, GitHub, releases and changelog links.
- Dino Browser integration: dock and IceWM menu entries, `dino-browser.desktop`,
  `web-browser` icon, MIME associations and default browser in
  `/etc/xdg/mimeapps.list` for HTTP, HTTPS, HTML, XHTML and PDF.
- `make test-browser` and `scripts/qemu-browser-test.py`: QEMU test of browser
  integration, pages, search, copy/paste, zoom, find, bookmarks, history,
  download, PDF, tabs and RAM. PASS on the final Lite ISO.
- `scripts/qemu-browser-benchmark.py`: RAM benchmark on one temporary ISO with
  Dino Browser, Firefox ESR and Chromium (1 and 5 light tabs). Dino Browser:
  193 MB with 1 tab and 281 MB with 5 tabs (`free -m`; PSS 233,196 kB and
  343,407 kB).
- Browser screenshots in `docs/images/browser-*.png`.
- `make test-shell` and `scripts/qemu-shell-stability-test.py`: QEMU stability
  test for open/close terminal, file manager, editor, multiple windows, 50
  open/close cycles, window drag/resize, wallpaper change and logout/login.
- Shell stability screenshots in `docs/images/shell-stability-*.png`.

### Changed

- Lite image includes GTK3, WebKitGTK 4.1 and `xdg-utils`; `build/lite.sh`
  compiles `dino-browser`. ISO size is now 318 MB.
- `dino-shell` dock and IceWM menu launch Dino Browser; the browser is the
  default URL handler.
- Documentation and release notes updated for phase 4A with the WebKitGTK
  choice, test results and RAM benchmark.
- `dino-shell` 3F.2: root `SubstructureNotifyMask` removed, root property
  events filtered to the four EWMH atoms, client titles/classes cached for
  known windows, desktop repainted only in its damaged rectangle, unknown
  Expose events ignored. Window drag CPU 0.99% -> 0.17%, wakeups 9.8/s -> 5.2/s.
- `dino-shell` fluidity: atoms interned once, client name/class/type cached,
  per-window dirty bits, cached Pango font descriptions, root `PropertyNotify`
  instead of polling the X server, status read every 5 s, timer aligned to 1 s.
  Idle CPU 0.00% over 5 s and 1.0 wakeup/s (4.6/s in the first 3F build).
- Login screen icons: one line-glyph family on a 20-unit grid (user, lock, monitor,
  sun, moon, power, restart, suspend, arrow), shared round glass plates for all
  icon buttons, leading field icons, session pill and arrow on the sign-in button.
  Power, restart and suspend redrawn: clean open ring, attached arrow head and
  closed crescent moon.
- IceWM: one workspace (`WorkspaceNames = "1"`), no workspace popup and no
  move/resize coordinates (`ShowMoveSizeStatus = 0`); the panel hides the
  workspace buttons when there is only one workspace.
- Context menus: rounded 16 px glass panel clipped with XShape, 32 px rows and
  the amber active bar, like the dock.
- `dino-terminal` opens clear of the dock (`-geometry 86x30+70+36`) so the ASCII
  logo and prompt are fully visible.
- Lite RAM in use at rest in QEMU: 94 MB (95 MB in 3E); `dino-shell` RSS 19,380 kB.
- Docs: fluidity, login icons, terminal welcome, `dino` command, QEMU full screen
  and the boot matrix in `docs/04-desktop.md`, `README.md` and project status.
- Lite session: `dino-session` starts `dino-shell`; the desktop icons, the dock and
  the panel no longer come from `pcmanfm --desktop` or `lxpanel`.
- IceWM taskbar hidden and emptied; the shell draws the panel and the workspaces.
- `dino-wallpaper` only writes the wallpaper choice and the root pixmap; the shell
  follows the choice without a restart.
- `dino-terminal` starts bash interactively with the Dino prompt and colours.
- `dino-greeter` frees its pictures and closes its X connection when the session
  starts. RAM in use at rest in QEMU: 153 MB before, **95 MB** after.
- README rewritten with project status, limits and verified results.
- Documentation files renamed to English names (`01-architecture.md`,
  `08-security.md`, `10-risks.md`).
- First physical hardware test: HP Pavilion 15 Live USB boot, graphical login
  and desktop (dino-shell) PASS on 2026-12-18, with good initial fluidity.
  Installation on physical hardware remains NOT TESTED. Previous physical
  tests on the same machine (kernel panic, emergency shell) remain in the
  test history and led to the initramfs, console and TTY fixes.

### Fixed

- Desktop disappearing when a terminal, file manager, editor or other window
  closed: `dino-shell` no longer exits on transient X errors (`BadWindow`,
  `BadDrawable`, `BadMatch`, `BadPixmap`) returned by `X_GetProperty` while a
  window is being destroyed.
- Launched applications are reaped by a `SIGCHLD` handler, so repeated
  open/close cycles leave no zombie children.
- Desktop icon drag and window Expose events repaint only the damaged region
  instead of the whole wallpaper.

### Removed

- The Italian versions of the documentation. No duplicated files are kept.
- SLiM and its theme (`/etc/slim.conf`, `/usr/share/slim`): the login is
  `dino-greeter`.
- `pcmanfm --desktop` and `lxpanel` from the Lite session (replaced by `dino-shell`).

## [2026.12] - 2026-12-13

First public development snapshot, Lite x86_64 only.

### Added

- Lite desktop: X11, IceWM, SLiM, PCManFM, Mousepad, xterm, feh.
- DinoLinux UI refresh: dark IceWM theme, teal active border, centred titles,
  custom window buttons, amber start button, dark menu with internal icons.
- GTK 3, GTK 4 and GTK 2 themes with rounded buttons, hover and focus states.
- DejaVu Sans in the interface; no new package added.
- `make test-lite`: graphical login, desktop, wallpaper, apps, network and
  screenshots in QEMU.
- 16-bit PPM support in the Lite test screen analysis.

### Changed

- Lite taskbar raised to 30 px, menu icons to 20 px.
- RAM before/after the UI work: 74 MB in both runs.

### Fixed

- Input hotplug: wait for `ID_INPUT` and run udev coldplug before X starts.
- 16-bit screen dumps no longer produce a false "light background" failure.

### Known problems

- No installer.
- Not tested on real hardware.
- Lite is x86_64 only.
- The Lite process count (73) is above the 55 target.
- `dino-pkg`, the Desktop profile and signed repositories do not exist yet.
