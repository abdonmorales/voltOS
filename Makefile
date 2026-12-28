#
# OpenSun OS build entry points.
#
# On Arch Linux (as root, or with sudo):
#   make packages      build every package into out/repo
#   make iso           build out/opensun-os-*.iso (needs root)
#   make smoke         boot the ISO in QEMU (UEFI live desktop)
#   make smoke-install unattended ZFS install + boot via ZFSBootMenu
#   make iso-hfsplus   experimental: out/opensun-os-hfsplus-*.iso (HFS+ root)
#   make smoke-install-hfsplus  unattended HFS+ install + boot via systemd-boot
#
# On any Linux host with Docker:
#   make docker-iso    run packages + iso inside a privileged archlinux container
#

ISO = $(lastword $(sort $(wildcard out/opensun-os-[0-9]*-x86_64.iso)))
ISO_HFSPLUS = $(lastword $(sort $(wildcard out/opensun-os-hfsplus-[0-9]*-x86_64.iso)))

.PHONY: packages iso iso-hfsplus smoke smoke-bios smoke-install \
    smoke-install-hfsplus docker-iso clean

packages:
	tools/build-packages.sh

iso: packages
	tools/build-iso.sh

iso-hfsplus: packages
	VOLTOS_FLAVOR=hfsplus tools/build-iso.sh

smoke:
	tools/smoke-qemu.sh live-uefi $(ISO)

smoke-bios:
	tools/smoke-qemu.sh live-bios $(ISO)

smoke-install:
	tools/smoke-qemu.sh install $(ISO)

smoke-install-hfsplus:
	SMOKE_FILESYSTEM=hfsplus tools/smoke-qemu.sh install $(ISO_HFSPLUS)

docker-iso:
	docker run --rm --privileged -v "$(CURDIR)":/voltos -w /voltos \
	    archlinux:latest bash -c \
	    'tools/install-build-deps.sh && tools/build-packages.sh && tools/build-iso.sh'

clean:
	rm -rf out work
