#!/bin/bash
# Install everything needed to build and smoke-test OpenSun OS on Arch Linux
# (used by CI inside an archlinux container).
set -euo pipefail
pacman -Syu --noconfirm --needed \
    base-devel git archiso sudo \
    qemu-system-x86 qemu-img edk2-ovmf \
    socat libarchive imagemagick python \
    sbsigntools mtools dosfstools openssl virt-firmware
