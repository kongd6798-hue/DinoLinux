# Changelog

All notable changes to DinoLinux are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
calendar versions (`YYYY.MM`).

## [Unreleased]

### Added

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

### Changed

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
