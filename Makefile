# DinoLinux - phase 1 build.
# First goal: x86_64 booting in QEMU. Then x86.
#
#   make x86_64-core     kernel + rootfs + ISO for x86_64
#   make x86-core        the same for x86 (32-bit)
#   make run-x86_64      boot the ISO in QEMU (BIOS)
#   make run-x86_64-uefi boot the ISO in QEMU (UEFI)
#   make help            list the targets
#
# The build runs on a Linux host. On Windows the targets do not work.

SHELL   := /bin/sh
ROOT    := $(CURDIR)
ARCH    ?= x86_64
PROFILE ?= core
FORCE   ?= 0
VERSION := $(shell . ./config/version && echo $$VERSION)
QEMU    := $(shell . ./config/arch/$(ARCH).conf && echo $$QEMU_BIN)
QEMU_RAM := 512
ISO     := out/iso/$(ARCH)/$(PROFILE)/latest.iso

export FORCE ROOT

# The kernel-*/rootfs-*/iso-* targets use the pattern rules below:
# do not list them as .PHONY, or the empty explicit rule would cover them.
.PHONY: help all image fetch run run-uefi check brand clean distclean \
        x86_64-core x86-core \
        run-x86_64 run-x86 run-x86_64-uefi run-x86-uefi i18n i18n-check \
        test test-bios test-uefi test-reboot test-net test-net-e1000 \
        test-security lite rootfs-lite iso-lite test-lite test-browser test-shell \
        run-lite run-lite-window run-lite-uefi

help:
	@echo "DinoLinux - phase 1 build (version $(VERSION))"
	@echo ""
	@echo "  make x86_64-core        Core x86_64 system (kernel, rootfs, ISO)"
	@echo "  make x86-core           Core x86 system (32-bit)"
	@echo "  make image              use ARCH=<arch> PROFILE=<profile>"
	@echo ""
	@echo "  make fetch              download and verify the sources"
	@echo "  make kernel-x86_64      kernel only"
	@echo "  make rootfs-x86_64      rootfs only (PROFILE=core)"
	@echo "  make iso-x86_64         ISO only"
	@echo ""
	@echo "  make run-x86_64         ISO in QEMU, BIOS, serial console"
	@echo "  make run-x86_64-uefi    ISO in QEMU, UEFI (needs OVMF)"
	@echo "  make test-bios          automatic BIOS boot: kernel, PID 1, login, poweroff"
	@echo "  make test-uefi          like test-bios, with UEFI (needs OVMF)"
	@echo "  make test-reboot        boot, reboot, second boot, poweroff"
	@echo "  make test-net           network: DHCP, DNS, ping (virtio-net)"
	@echo "  make test-net-e1000     like test-net, with an Intel e1000 card"
	@echo "  make test-security      users, login, sudo, passwords, permissions"
	@echo ""
	@echo "  make lite               rootfs + ISO of the Lite graphical profile"
	@echo "  make rootfs-lite        Lite rootfs only (needs root: debootstrap)"
	@echo "  make iso-lite           Lite ISO only (squashfs + initramfs)"
	@echo "  make test-lite          graphical login, desktop, wallpaper, apps, screenshots"
	@echo "  make test-browser       Dino Browser: tabs, pages, search, PDF, downloads, RAM"
	@echo "  make test-shell         Dino shell: stability, 50 open/close cycles, drag, wallpaper, logout"
	@echo "  make run-lite           Lite ISO in QEMU, full screen (GTK, virtio-gpu, BIOS)"
	@echo "  make run-lite-window    the same in a window"
	@echo "  make run-lite-uefi      the same in full screen with UEFI (OVMF)"
	@echo "  make check               check the script syntax"
	@echo "  make i18n                compile the translation catalogues"
	@echo "  make i18n-check          check translations, keys and placeholders"
	@echo "  make brand               regenerate the branding logo, wallpapers and PNGs"
	@echo "  make clean               remove rootfs and ISO"
	@echo "  make distclean           remove all of out/ and sources/"
	@echo ""
	@echo "Variables: ARCH=x86_64|x86  PROFILE=core  FORCE=1 (ignore the cache)"

all: x86_64-core x86-core

image:
	@build/fetch.sh
	@build/kernel.sh $(ARCH)
	@build/rootfs.sh $(ARCH) $(PROFILE)
	@build/iso.sh $(ARCH) $(PROFILE)

x86_64-core:
	@$(MAKE) --no-print-directory image ARCH=x86_64 PROFILE=core

x86-core:
	@$(MAKE) --no-print-directory image ARCH=x86 PROFILE=core

fetch:
	@build/fetch.sh

kernel-%:
	@build/kernel.sh $*

rootfs-%:
	@build/rootfs.sh $* $(PROFILE)

iso-%:
	@build/iso.sh $* $(PROFILE)

run:
	@$(QEMU) -m $(QEMU_RAM) -nographic -cdrom $(ISO)

run-%:
	@qemu-system-x86_64 -m $(QEMU_RAM) -nographic -cdrom out/iso/$*/$(PROFILE)/latest.iso

run-x86:
	@qemu-system-i386 -m $(QEMU_RAM) -nographic -cdrom out/iso/x86/$(PROFILE)/latest.iso

test: test-bios test-uefi

test-bios:
	@python3 scripts/qemu-boot-test.py --iso $(ISO) --log out/test-bios.log

test-uefi:
	@python3 scripts/qemu-boot-test.py --iso $(ISO) --uefi --log out/test-uefi.log

test-reboot:
	@python3 scripts/qemu-boot-test.py --iso $(ISO) --reboot --log out/test-reboot.log

test-net:
	@python3 scripts/qemu-net-test.py --iso $(ISO) --nic virtio \
		--log out/test-net-virtio.log

test-net-e1000:
	@python3 scripts/qemu-net-test.py --iso $(ISO) --nic e1000 \
		--log out/test-net-e1000.log

test-security:
	@python3 scripts/qemu-security-test.py --iso $(ISO) \
		--log out/test-security.log

# Lite profile: Debian rootfs + X11 + IceWM, ISO with squashfs.
lite: rootfs-lite iso-lite

rootfs-lite:
	@build/lite.sh x86_64 lite

iso-lite:
	@build/iso-lite.sh x86_64

test-lite:
	@python3 scripts/qemu-lite-test.py --iso out/iso/x86_64/lite/latest.iso \
		--log out/test-lite.log

test-browser:
	@python3 scripts/qemu-browser-test.py --iso out/iso/x86_64/lite/latest.iso \
		--log out/test-browser.log

test-shell:
	@python3 scripts/qemu-shell-stability-test.py --iso out/iso/x86_64/lite/latest.iso \
		--log out/test-shell.log

run-lite:
	@sh scripts/run-lite-qemu.sh

run-lite-window:
	@sh scripts/run-lite-qemu.sh --window

run-lite-uefi:
	@sh scripts/run-lite-qemu.sh --uefi

run-uefi: run-x86_64-uefi

run-x86_64-uefi:
	@test -f /usr/share/OVMF/OVMF_CODE.fd || \
		{ echo "/usr/share/OVMF/OVMF_CODE.fd is missing (ovmf package)"; exit 1; }
	@qemu-system-x86_64 -m $(QEMU_RAM) -nographic \
		-drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE.fd \
		-cdrom out/iso/x86_64/$(PROFILE)/latest.iso

run-x86-uefi:
	@test -f /usr/share/OVMF/OVMF32_CODE.fd || \
		{ echo "/usr/share/OVMF/OVMF32_CODE.fd is missing (32-bit OVMF)"; exit 1; }
	@qemu-system-i386 -m $(QEMU_RAM) -nographic \
		-drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF32_CODE.fd \
		-cdrom out/iso/x86/$(PROFILE)/latest.iso

i18n:
	@python3 i18n/tools/build.py
	@python3 i18n/tools/gen_tz.py

i18n-check:
	@python3 i18n/tools/validate.py

brand:
	@python scripts/brand/build_assets.py
	@node scripts/brand/render.mjs

check:
	@for f in build/*.sh build/lib/*.sh packages/*/recipe.sh branding/install.sh \
		scripts/run-lite-qemu.sh overlay/lite/usr/bin/dino \
		overlay/lite/usr/bin/dino-welcome overlay/lite/usr/bin/dino-terminal \
		overlay/lite/usr/bin/dino-session overlay/lite/usr/bin/dino-wallpaper \
		i18n/lib/*.sh i18n/tz/dino-tz installer/lib/*.sh installer/screens/*.sh \
		installer/engine/* installer/tui/* installer/gui/*; do \
		sh -n "$$f" || { echo "syntax error: $$f"; exit 1; }; \
	done
	@python3 i18n/tools/validate.py
	@echo "syntax ok"

clean:
	rm -rf out/rootfs out/iso out/kernel

distclean:
	rm -rf out sources
