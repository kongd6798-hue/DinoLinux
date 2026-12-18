# 14 — Hardware test checklist (Live USB)

**Computer:** PC from 2015
**Architecture:** x86_64
**Mode:** Live USB, no installation
**Status:** to fill in during the test

## 1. Preparation

- [ ] The owner authorises the test.
- [ ] There is no important data to recover.
- [ ] A USB drive of at least 4 GB is ready, with no important data.
- [ ] Use the latest verified Lite ISO.
- [ ] Check the SHA-256 hash of the ISO.
- [ ] Write the ISO to the USB drive.
- [ ] Check if the computer uses Legacy BIOS or UEFI.
- [ ] Check the Secure Boot setting.

**ISO:** `dinolinux-lite-x86_64-2026.12.iso`

**Expected SHA-256:**

`92224b6f261286d16af6e134d8e69ceb0f81e60a475afa19ec0e65d631f19e32`

**Build id:** `dinolite-2026.12-20261218T172619Z`

Check the hash of the file before writing it to the USB drive, and check that
GRUB and the boot console show this build id. An old ISO does not show it.

## 2. Boot from USB

- [ ] The computer sees the USB drive.
- [ ] The boot menu shows DinoLinux.
- [ ] GRUB works.
- [ ] The kernel loads.
- [ ] No kernel panic appears.
- [ ] The Live system reaches the login screen.
- [ ] The DinoLinux wallpaper shows correctly.

**Result:** ☐ PASS ☐ FAIL

## 3. Keyboard and mouse

- [ ] The keyboard works at the login screen.
- [ ] The password can be typed.
- [ ] The mouse moves correctly.
- [ ] Left click works.
- [ ] Right click works.
- [ ] The scroll wheel works.
- [ ] Accented letters are accepted.
- [ ] The Italian keyboard layout works.

**Result:** ☐ PASS ☐ FAIL

## 4. DinoLinux desktop

- [ ] Login completes.
- [ ] Dino-shell starts.
- [ ] The dinosaur wallpaper is visible.
- [ ] The dock shows correctly.
- [ ] The bottom panel works.
- [ ] The application menu opens.
- [ ] Menu search works.
- [ ] Icons show correctly.
- [ ] The desktop context menu works.
- [ ] Windows can be moved.
- [ ] Windows can be resized.
- [ ] Closing an application does not remove the desktop.

**Result:** ☐ PASS ☐ FAIL

## 5. Applications

- [ ] The terminal opens.
- [ ] The DinoLinux ASCII banner shows.
- [ ] The file manager works.
- [ ] The text editor works.
- [ ] Settings opens.
- [ ] Dino Browser starts, if included in the ISO.
- [ ] `sudo` and `dino` commands work.
- [ ] Applications close normally.

**Result:** ☐ PASS ☐ FAIL

## 6. Hardware

- [ ] The CPU is detected.
- [ ] The RAM size is detected.
- [ ] The graphics card works.
- [ ] The screen resolution is correct.
- [ ] There are no graphics artefacts.
- [ ] USB ports work.
- [ ] The internal disk is detected and not changed.
- [ ] Audio works, if supported.
- [ ] Ethernet works, if available.
- [ ] Wi-Fi works, if supported.

**Result:** ☐ PASS ☐ FAIL ☐ PARTIAL

## 7. Performance

- [ ] The desktop responds quickly to clicks.
- [ ] The mouse has no major slowdowns.
- [ ] Windows move smoothly.
- [ ] The menu opens without freezes.
- [ ] The terminal responds quickly.
- [ ] The file manager does not freeze.
- [ ] The CPU is not constantly at 100% for no reason.
- [ ] No `dino-shell` crash.

**RAM idle:** __________ MB

**CPU idle:** __________ %

**Perceived smoothness:** ☐ Good ☐ Fair ☐ Acceptable ☐ Poor

## 8. Installer: interface check only

**Do not install on the disk during this test.**

- [ ] The Install DinoLinux icon is present.
- [ ] The graphical installer opens.
- [ ] The first screen is in English.
- [ ] The buttons work.
- [ ] The language change works.
- [ ] The internal disk is identified correctly.
- [ ] The disk information is readable.
- [ ] It is possible to go back.
- [ ] It is possible to cancel without changing the disk.
- [ ] Destructive operations ask for explicit confirmation.

**IMPORTANT:** stop before any confirmation that starts partitioning, formatting
or installation.

**Result:** ☐ PASS ☐ FAIL

## 9. Shutdown and reboot

- [ ] Logout works.
- [ ] Login works again.
- [ ] Shutdown works.
- [ ] Reboot works.
- [ ] The computer can boot from the USB drive again.

**Result:** ☐ PASS ☐ FAIL

## 10. Final report

**Computer model:** ____________________

**CPU:** ____________________

**RAM installed:** ____________________

**GPU:** ____________________

**Disk:** ____________________

**Firmware:** ☐ BIOS ☐ UEFI

**Problems found:**

1. ____________________
2. ____________________
3. ____________________

**Overall rating:**

☐ Everything works

☐ Works with small problems

☐ Works with important problems

☐ Not usable

**Ready to evaluate installation on disk?**

☐ Yes, after more safety checks

☐ No, fixes are needed
