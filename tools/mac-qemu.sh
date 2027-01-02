#!/bin/bash
#
# Run an OpenSun OS ISO, or a system installed from it, in a QEMU window on a Mac
# (Homebrew's QEMU: brew install qemu), with sound, so the desktop, the
# startup chime and the installer can be tried by hand.  Carried over from
# SunOS's test setup.
#
#   tools/mac-qemu.sh <opensun-os-*.iso> [disk.qcow2]   boot the ISO (live desktop;
#                                                   install to the disk from there)
#   tools/mac-qemu.sh <disk.qcow2>                  boot the installed system
#
# The architecture follows the ISO's name (opensun-os-*-aarch64.iso: AArch64) or
# MAC_QEMU_ARCH for a disk.  On Apple silicon AArch64 runs at native speed
# (HVF); x86_64 is emulated (TCG) and slow.  A missing disk.qcow2 is created
# (MAC_QEMU_DISK_SIZE, default 40G; it only takes the space it uses).  Each
# disk keeps its UEFI variables in <disk>.vars.fd next to it.
#
# Environment: MAC_QEMU_MEM (default 4G), MAC_QEMU_CPUS (default 4),
# MAC_QEMU_SIZE (display size, default 1920x1080), MAC_QEMU_SSH (host port
# forwarded to the guest's SSH port 22, default 2224; empty: none).
#
set -euo pipefail

usage() { sed -n '8,10p' "$0" | sed 's/^# \{0,1\}//' >&2; exit 2; }
[ $# -ge 1 ] || usage

iso= disk=
case "$1" in
*.iso) iso=$1; disk=${2:-} ;;
*) disk=$1 ;;
esac
[ -z "$iso" ] || [ -f "$iso" ] || { echo "mac-qemu.sh: no such ISO: $iso" >&2; exit 1; }

arch=${MAC_QEMU_ARCH:-}
if [ -z "$arch" ]; then
	case "${iso:-$disk}" in *aarch64*) arch=aarch64 ;; *) arch=x86_64 ;; esac
fi

command -v brew >/dev/null || { echo "mac-qemu.sh: needs Homebrew (https://brew.sh) and brew install qemu" >&2; exit 1; }
share=$(brew --prefix qemu)/share/qemu
[ -d "$share" ] || { echo "mac-qemu.sh: brew install qemu" >&2; exit 1; }

size=${MAC_QEMU_SIZE:-1920x1080}
xres=${size%x*} yres=${size#*x}

if [ "$arch" = aarch64 ]; then
	code=$share/edk2-aarch64-code.fd vars_template=$share/edk2-aarch64-vars.fd
	# its name before QEMU 11.2
	[ -f "$vars_template" ] || vars_template=$share/edk2-arm-vars.fd
	accel=tcg cpu=neoverse-n1
	[ "$(uname -m)" = arm64 ] && accel=hvf cpu=host
	machine=(qemu-system-aarch64 -machine virt -accel "$accel" -cpu "$cpu"
	    -device "virtio-gpu-pci,xres=$xres,yres=$yres")
else
	code=$share/edk2-x86_64-code.fd vars_template=$share/edk2-i386-vars.fd
	accel=tcg
	[ "$(uname -m)" = x86_64 ] && accel=hvf
	machine=(qemu-system-x86_64 -machine q35 -accel "$accel" -cpu max
	    -device "virtio-vga,xres=$xres,yres=$yres")
fi
[ "$accel" = tcg ] && echo "mac-qemu.sh: emulating $arch (no HVF for it on this Mac): expect it to be slow" >&2

# new_vars <file>: start with empty UEFI variables.  QEMU 11.2 no longer comes
# with x86_64's template (edk2-i386-vars.fd), so make the same file here: erased
# flash (540672 bytes of 0xff) with the headers of the volume and of its
# variable store, and of the spare area the firmware writes through.
new_vars() {
	if [ "$arch" = aarch64 ] || [ -f "$vars_template" ]; then
		cp "$vars_template" "$1"
		return
	fi
	head -c 540672 /dev/zero | LC_ALL=C tr '\0' '\377' >"$1"
	printf '%b' '\0000\0000\0000\0000\0000\0000\0000\0000\0000\0000\0000\0000\0000\0000\0000\0000' \
	    '\0215\0053\0361\0377\0226\0166\0213\0114\0251\0205\0047\0107\0007\0133\0117\0120' \
	    '\0000\0100\0010\0000\0000\0000\0000\0000\0137\0106\0126\0110\0377\0376\0004\0000' \
	    '\0110\0000\0257\0270\0000\0000\0000\0002\0204\0000\0000\0000\0000\0020\0000\0000' \
	    '\0000\0000\0000\0000\0000\0000\0000\0000\0170\0054\0363\0252\0173\0224\0232\0103' \
	    '\0241\0200\0056\0024\0116\0303\0167\0222\0270\0377\0003\0000\0132\0376\0000\0000' \
	    '\0000\0000\0000\0000' |
	    dd of="$1" conv=notrunc 2>/dev/null
	printf '%b' '\0053\0051\0130\0236\0150\0174\0175\0111\0240\0316\0145\0000\0375\0237\0033\0225' \
	    '\0054\0257\0054\0144\0376\0377\0377\0377\0340\0017\0000\0000\0000\0000\0000\0000' |
	    dd of="$1" bs=1 seek=266240 conv=notrunc 2>/dev/null
}

# UEFI variables: one copy per disk, or a throwaway one for a live session
if [ -n "$disk" ]; then
	if [ ! -f "$disk" ]; then
		[ -n "$iso" ] || { echo "mac-qemu.sh: no such disk: $disk" >&2; exit 1; }
		qemu-img create -q -f qcow2 "$disk" "${MAC_QEMU_DISK_SIZE:-40G}"
	fi
	vars=$disk.vars.fd
	[ -f "$vars" ] || new_vars "$vars"
else
	vars=$(mktemp -t voltos-vars)
	new_vars "$vars"
	trap 'rm -f "$vars"' EXIT
fi

args=(-smp "${MAC_QEMU_CPUS:-4}" -m "${MAC_QEMU_MEM:-4G}"
    -drive "if=pflash,format=raw,readonly=on,file=$code"
    -drive "if=pflash,format=raw,file=$vars"
    -device qemu-xhci -device usb-kbd -device usb-tablet
    -audiodev coreaudio,id=snd0 -device intel-hda -device hda-duplex,audiodev=snd0
    -display cocoa,zoom-to-fit=on)
net=user,model=virtio-net-pci
[ -n "${MAC_QEMU_SSH-2224}" ] && net="$net,hostfwd=tcp:127.0.0.1:${MAC_QEMU_SSH-2224}-:22"
args+=(-nic "$net")
if [ -n "$iso" ]; then
	args+=(-drive "if=none,id=cd0,file=$iso,format=raw,media=cdrom,readonly=on"
	    -device virtio-scsi-pci,id=scsi0 -device scsi-cd,drive=cd0,bootindex=0)
fi
if [ -n "$disk" ]; then
	args+=(-drive "if=none,id=d0,file=$disk,format=qcow2"
	    -device "virtio-blk-pci,drive=d0,bootindex=1")
fi

# An installed system starts from ZFSBootMenu's own Linux by kexec, and QEMU's
# HVF (11.2) does not restart the CPUs that one has used: the system then hangs
# ("CPU1: failed to come online").  Give ZFSBootMenu one CPU; its EFI stub reads
# this, the system does not and gets them all.
if [ "$accel" = hvf ] && [ "$arch" = aarch64 ] && [ -z "$iso" ]; then
	args+=(-smbios type=11,value=io.systemd.stub.kernel-cmdline-extra=maxcpus=1)
fi

exec "${machine[@]}" "${args[@]}"
