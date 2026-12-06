#!/usr/bin/env bash
# Check whether the repo's zfs-dkms would block the current Arch linux-lts.
#
# packages/zfs-dkms/PKGBUILD makes the package depend on
#   linux-lts<MAJOR.(MINOR+1)
# where MAJOR.MINOR is the "Linux-Maximum" field of OpenZFS's META file for
# the packaged release.  If Arch's linux-lts is already at or above that
# bound, pacman -Syu refuses the kernel until a newer zfs-dkms is published.
#
# Exit status: 0 = ok, 1 = zfs-dkms blocks linux-lts (publish a new zfs-dkms),
# 2 = could not determine (usage/network/parse error).
#
# Note: this reflects the repo's PKGBUILD, not what is currently published.
#
# Testing overrides: LINUX_LTS_VERSION, ZFS_LINUX_MAXIMUM.
set -Eeuo pipefail
# Any unexpected failure is "inconclusive" (2), never mistaken for a real block (1).
# -E makes the trap apply inside functions and command substitutions.
trap 'exit 2' ERR

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
pkgbuild="${PKGBUILD:-$root/packages/zfs-dkms/PKGBUILD}"

die() { echo "check-zfs-kernel: error: $*" >&2; exit 2; }

[[ -r $pkgbuild ]] || die "cannot read $pkgbuild"

zfs_ver=$(sed -n 's/^pkgver=//p' "$pkgbuild" | head -n1)
[[ $zfs_ver =~ ^[0-9]+(\.[0-9]+)+$ ]] || die "cannot parse pkgver from $pkgbuild"
grep -q 'Linux-Maximum' "$pkgbuild" || die "PKGBUILD no longer derives its linux-lts bound from META Linux-Maximum; update this script"

max=${ZFS_LINUX_MAXIMUM:-}
if [[ -z $max ]]; then
    meta_url="https://raw.githubusercontent.com/openzfs/zfs/zfs-${zfs_ver}/META"
    max=$(curl -fsS --connect-timeout 10 --max-time 30 --retry 3 --retry-connrefused "$meta_url" | sed -n 's/^Linux-Maximum: *//p') \
        || die "failed to fetch $meta_url"
fi
[[ $max =~ ^[0-9]+\.[0-9]+$ ]] || die "no usable Linux-Maximum for zfs-${zfs_ver} (got '${max}')"

lts=${LINUX_LTS_VERSION:-}
if [[ -z $lts ]]; then
    lts=$(curl -fsS --connect-timeout 10 --max-time 30 --retry 3 --retry-connrefused "https://archlinux.org/packages/core/x86_64/linux-lts/json/" \
        | tr ',' '\n' | sed -n 's/^ *"pkgver" *: *"\([^"]*\)".*/\1/p' | head -n1) \
        || die "failed to query archlinux.org for linux-lts"
fi
[[ $lts =~ ^[0-9]+\.[0-9]+(\.[0-9]+)*$ ]] || die "cannot parse linux-lts pkgver '${lts}'"

bound="${max%.*}.$((10#${max#*.} + 1))"
lts_mm=$(echo "$lts" | cut -d. -f1,2)

echo "zfs-dkms ${zfs_ver}: Linux-Maximum ${max}, depends on linux-lts<${bound}"
echo "Arch linux-lts: ${lts}"

# Blocked when linux-lts >= bound, i.e. its major.minor is not below the bound.
lowest=$(printf '%s\n%s\n' "$lts_mm" "$bound" | sort -V | head -n1)
if [[ $lts_mm != "$bound" && $lowest == "$lts_mm" ]]; then
    echo "OK: linux-lts ${lts} satisfies linux-lts<${bound}."
    exit 0
fi

echo "BLOCKED: linux-lts ${lts} violates linux-lts<${bound}; zfs-dkms ${zfs_ver} supports kernels only up to ${max}." >&2
echo "pacman -Syu will refuse this kernel. Publish a zfs-dkms that supports Linux ${lts_mm}." >&2
exit 1
