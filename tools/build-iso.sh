#!/bin/bash
#
# Build the OpenSun OS live/install ISO from archiso/ and the package repository
# made by build-packages.sh.  Needs root (mkarchiso) on Arch Linux or in a
# privileged archlinux container.
#
#   tools/build-iso.sh            -> out/opensun-os-YYYY.MM.DD-<arch>.iso
#   VOLTOS_FLAVOR=hfsplus tools/build-iso.sh
#                                 -> out/opensun-os-hfsplus-YYYY.MM.DD-<arch>.iso
#
# The hfsplus flavor is experimental and separate from the release path: the
# same system, installed onto an HFS+ root (systemd-boot) instead of a ZFS
# boot environment (ZFSBootMenu).  The HFS+ volume lives in a ZFS volume
# (zvol), which is its crash protection: Linux cannot write an HFS+ journal.
# So OpenZFS stays; hfsprogs (mkfs and fsck.hfsplus) is added, and the boot
# environment snapshots and the Secure Boot tooling (which signs ZFSBootMenu)
# are left out.
#
# The ISO is for the host's architecture.  archiso/ describes the x86_64
# medium; for aarch64 (built in tools/alarm-buildroot.sh's root) the profile
# is adapted on the fly: UEFI-only boot (systemd-boot), no x86 microcode,
# syslinux or memtest, Arch Linux ARM's [alarm] repository, and ZFSBootMenu
# built at install time (zfsbootmenu) instead of the x86_64 release EFI.
#
set -euo pipefail

top=$(cd "$(dirname "$0")/.." && pwd)
carch=$(uname -m)
repo=$top/out/repo
[ "$carch" = x86_64 ] || repo=$top/out/repo-$carch
work=${VOLTOS_WORK:-$top/work}
flavor=${VOLTOS_FLAVOR:-}
case $flavor in
''|hfsplus) ;;
*) echo "build-iso.sh: unknown VOLTOS_FLAVOR '$flavor' (hfsplus)" >&2; exit 1 ;;
esac

[ "$(id -u)" -eq 0 ] || { echo "build-iso.sh: run as root" >&2; exit 1; }
[ -f "$repo/opensun.db" ] || { echo "build-iso.sh: run build-packages.sh first" >&2; exit 1; }
command -v mkarchiso >/dev/null || pacman -S --needed --noconfirm archiso

# mkarchiso reads the profile in place; build from a copy with the
# repository path filled in so the checkout stays clean.
profile=$(mktemp -d)
trap 'rm -rf "$profile"' EXIT
cp -a "$top/archiso/." "$profile/"
sed -i "s|@VOLTOS_REPO@|$repo|" "$profile/pacman.conf"

# opensun-keyring only exists when the packages were signed
# (build-packages.sh with the signing key); unsigned builds go without it,
# and their installed systems without the [opensun] update repository.
if ! ls "$repo"/opensun-keyring-*.pkg.tar.zst >/dev/null 2>&1; then
	echo "build-iso.sh: unsigned repository; the ISO has no opensun-keyring" >&2
	sed -i '/^opensun-keyring$/d' "$profile/packages.x86_64"
else
	# mkarchiso installs with this host's pacman keyring, and pacman checks
	# the repository's signatures.  build-packages.sh trusts the key where
	# it runs, but the ISO may be built somewhere else (CI's AArch64 ISO job
	# has a fresh build root), so trust the key opensun-keyring carries.
	keyrings=usr/share/pacman/keyrings
	pkgs=("$repo"/opensun-keyring-*.pkg.tar.zst)
	mkdir "$profile/.keyring"
	bsdtar -xf "${pkgs[-1]}" -C "$profile/.keyring" \
	    "$keyrings/opensun.gpg" "$keyrings/opensun-trusted"
	pacman-key --init
	pacman-key --add "$profile/.keyring/$keyrings/opensun.gpg"
	pacman-key --lsign-key "$(cut -d: -f1 "$profile/.keyring/$keyrings/opensun-trusted")"
	rm -rf "$profile/.keyring"
fi

if [ "$flavor" = hfsplus ]; then
	[ "$carch" = x86_64 ] || { echo "build-iso.sh: the hfsplus flavor is x86_64 only" >&2; exit 1; }
	sed -i -e '/^\(zfs-dkms\|opensun-zfs-snapshots\|opensun-secureboot\)$/d' \
	    -e '/^# --- ZFS /c # --- HFS+ (experimental flavor; on a ZFS volume) ---\nhfsprogs' \
	    "$profile/packages.x86_64"
	# The journaling hfsplus module (replaces the kernel's) in place of OpenZFS.
	sed -i 's/^hfsprogs$/hfsprogs\nhfsplus-journal-dkms/' "$profile/packages.x86_64"
	grep -q '^hfsprogs$' "$profile/packages.x86_64" ||
	    { echo "build-iso.sh: hfsprogs did not make it into the package list" >&2; exit 1; }
	# The installer's default file system (voltos-install) and the name.
	install -Dm644 /dev/stdin "$profile/airootfs/usr/share/voltos/default-filesystem" <<<hfsplus
	sed -i -e 's/^iso_name=.*/iso_name="opensun-os-hfsplus"/' \
	    -e 's/^iso_application=.*/iso_application="OpenSun OS Live\/Install Medium (experimental HFS+ flavor)"/' \
	    "$profile/profiledef.sh"
fi

case $carch in
x86_64) ;;
aarch64)
	sed -e '/^zfsbootmenu-efi$/c zfsbootmenu' \
	    -e '/^\(amd-ucode\|intel-ucode\|syslinux\|memtest86+\|memtest86+-efi\)$/d' \
	    "$profile/packages.x86_64" >"$profile/packages.aarch64"
	# Arch Linux ARM signs its packages with its own keys.
	echo archlinuxarm-keyring >>"$profile/packages.aarch64"
	# Arch Linux ARM's own mirrorlist (its pacman-mirrorlist package)
	# names its servers; the profile's is Arch Linux's (x86_64).
	rm -f "$profile/airootfs/etc/pacman.d/mirrorlist"
	# memdisk is syslinux's (BIOS) RAM-disk helper; it does not exist here.
	sed -i 's/ memdisk / /' "$profile/airootfs/etc/mkinitcpio.conf.d/archiso.conf"
	rm "$profile/packages.x86_64"
	sed -i -e 's/^arch=.*/arch="aarch64"/' \
	    -e "s/^bootmodes=.*/bootmodes=('uefi.systemd-boot')/" \
	    -e '/^ *.uefi.systemd-boot.)$/d' "$profile/profiledef.sh"
	rm -rf "$profile/syslinux" "$profile"/efiboot/loader/entries/*memtest*
	printf '\n[alarm]\nInclude = /etc/pacman.d/mirrorlist\n' >>"$profile/pacman.conf"
	;;
*)
	echo "build-iso.sh: unsupported architecture $carch" >&2
	exit 1
	;;
esac

# pacman caches packages by file name; a rebuilt OpenSun OS package with an
# unchanged version would otherwise be served stale from the host cache.
for f in "$repo"/*.pkg.tar.zst; do
	find /var/cache/pacman/pkg -maxdepth 1 -name "$(basename "$f")*" -delete
done

rm -rf "$work"
mkarchiso -v -r -w "$work" -o "$top/out" "$profile"
ls -l "$top"/out/*.iso

# GitHub refuses release files of 2 GiB or more; fail here, not hours later
# when the release job uploads the ISO.
iso=$(ls -t "$top"/out/opensun-os-${flavor:+$flavor-}[0-9]*-"$carch".iso | head -n 1)
size=$(stat -c %s "$iso")
limit=$((2 * 1024 * 1024 * 1024))
echo "build-iso.sh: $(basename "$iso") is $((size / 1048576)) MiB" \
     "($(((limit - size) / 1048576)) MiB under GitHub's 2 GiB release-file limit)"
if [ "$size" -ge "$limit" ]; then
	echo "build-iso.sh: the ISO is too large to publish as a GitHub release file" >&2
	exit 1
fi
