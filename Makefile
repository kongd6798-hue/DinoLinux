# DinoLinux - build di fase 1.
# Primo obiettivo: x86_64 con boot in QEMU. Poi x86.
#
#   make x86_64-core     kernel + rootfs + ISO per x86_64
#   make x86-core        idem per x86 (32 bit)
#   make run-x86_64      avvia la ISO in QEMU (BIOS)
#   make run-x86_64-uefi avvia la ISO in QEMU (UEFI)
#   make help            elenco dei target
#
# Il build gira su un host Linux. Su Windows i target non funzionano.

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

# I target kernel-*/rootfs-*/iso-* usano le regole con modello qui sotto:
# non vanno elencati come .PHONY, o la regola esplicita vuota li coprirebbe.
.PHONY: help all image fetch run run-uefi check brand clean distclean \
        x86_64-core x86-core \
        run-x86_64 run-x86 run-x86_64-uefi run-x86-uefi i18n i18n-check \
        test test-bios test-uefi test-reboot test-net test-net-e1000 \
        test-security lite rootfs-lite iso-lite test-lite

help:
	@echo "DinoLinux - build di fase 1 (versione $(VERSION))"
	@echo ""
	@echo "  make x86_64-core        sistema Core x86_64 (kernel, rootfs, ISO)"
	@echo "  make x86-core           sistema Core x86 (32 bit)"
	@echo "  make image              usa ARCH=<arch> PROFILE=<profilo>"
	@echo ""
	@echo "  make fetch              scarica e verifica i sorgenti"
	@echo "  make kernel-x86_64      solo il kernel"
	@echo "  make rootfs-x86_64      solo il rootfs (PROFILE=core)"
	@echo "  make iso-x86_64         solo la ISO"
	@echo ""
	@echo "  make run-x86_64         ISO in QEMU, BIOS, console seriale"
	@echo "  make run-x86_64-uefi    ISO in QEMU, UEFI (serve OVMF)"
	@echo "  make test-bios          boot automatico BIOS: kernel, PID 1, login, poweroff"
	@echo "  make test-uefi          come test-bios, con UEFI (serve OVMF)"
	@echo "  make test-reboot        boot, riavvio, secondo boot, poweroff"
	@echo "  make test-net           rete: DHCP, DNS, ping (virtio-net)"
	@echo "  make test-net-e1000     come test-net, con scheda Intel e1000"
	@echo "  make test-security     utenti, login, sudo, password, permessi"
	@echo ""
	@echo "  make lite              rootfs + ISO del profilo grafico Lite"
	@echo "  make rootfs-lite       solo il rootfs Lite (serve root: debootstrap)"
	@echo "  make iso-lite          solo la ISO Lite (squashfs + initramfs)"
	@echo "  make test-lite         login grafico, desktop, wallpaper, app, screenshot"
	@echo "  make check              controlla la sintassi degli script"
	@echo "  make i18n               compila i cataloghi di traduzione"
	@echo "  make i18n-check         controlla traduzioni, chiavi e placeholder"
	@echo "  make brand              rigenera logo, sfondi e PNG del branding"
	@echo "  make clean              rimuove rootfs e ISO"
	@echo "  make distclean          rimuove tutto out/ e sources/"
	@echo ""
	@echo "Variabili: ARCH=x86_64|x86  PROFILE=core  FORCE=1 (ignora la cache)"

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

# Profilo Lite: rootfs Debian + X11 + IceWM, ISO con squashfs.
lite: rootfs-lite iso-lite

rootfs-lite:
	@build/lite.sh x86_64 lite

iso-lite:
	@build/iso-lite.sh x86_64

test-lite:
	@python3 scripts/qemu-lite-test.py --iso out/iso/x86_64/lite/latest.iso \
		--log out/test-lite.log

run-uefi: run-x86_64-uefi

run-x86_64-uefi:
	@test -f /usr/share/OVMF/OVMF_CODE.fd || \
		{ echo "manca /usr/share/OVMF/OVMF_CODE.fd (pacchetto ovmf)"; exit 1; }
	@qemu-system-x86_64 -m $(QEMU_RAM) -nographic \
		-drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE.fd \
		-cdrom out/iso/x86_64/$(PROFILE)/latest.iso

run-x86-uefi:
	@test -f /usr/share/OVMF/OVMF32_CODE.fd || \
		{ echo "manca /usr/share/OVMF/OVMF32_CODE.fd (OVMF 32 bit)"; exit 1; }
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
		i18n/lib/*.sh i18n/tz/dino-tz installer/lib/*.sh installer/screens/*.sh; do \
		sh -n "$$f" || { echo "errore di sintassi: $$f"; exit 1; }; \
	done
	@python3 i18n/tools/validate.py
	@echo "sintassi ok"

clean:
	rm -rf out/rootfs out/iso out/kernel

distclean:
	rm -rf out sources
