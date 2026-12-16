#!/usr/bin/env bash
# Bump packages/zfs-utils and packages/zfs-dkms to a newer OpenZFS release.
#
#   tools/bump-zfs.sh            # newest stable OpenZFS release
#   tools/bump-zfs.sh 2.4.5      # that release
#
# Updates pkgver, resets pkgrel to 1 and replaces the source tarball's
# sha256 and b2 sums in both PKGBUILDs (they share one tarball and must stay
# at the same version), and the version named in README.md and the
# linux-lts-aarch64 comment.  It changes nothing else and never commits.
#
# Run by the zfs-kernel-check workflow when zfs-dkms blocks linux-lts; the
# result goes into a pull request for a maintainer to review, since a new
# OpenZFS release may need other changes (patches, new dependencies).
#
# Exit status: 0 = files changed, 10 = already at that release (nothing to
# do), 2 = error (usage, network, parse).
# Testing override: ZFS_TARBALL (a local file used in place of the download).
set -Eeuo pipefail
trap 'exit 2' ERR

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
dkms=$root/packages/zfs-dkms/PKGBUILD
utils=$root/packages/zfs-utils/PKGBUILD

die() { echo "bump-zfs: error: $*" >&2; exit 2; }
[[ $# -le 1 ]] || die "usage: $0 [VERSION]"

cur=$(sed -n 's/^pkgver=//p' "$dkms" | head -n1)
[[ $cur == "$(sed -n 's/^pkgver=//p' "$utils" | head -n1)" ]] || die "zfs-utils and zfs-dkms are at different versions"

new=${1:-}
if [[ -z $new ]]; then
    auth=()
    [[ -n ${GH_TOKEN:-} ]] && auth=(-H "Authorization: Bearer $GH_TOKEN")
    new=$(curl -fsS --connect-timeout 10 --max-time 30 --retry 3 "${auth[@]}" \
            "https://api.github.com/repos/openzfs/zfs/releases?per_page=50" \
        | jq -r '.[] | select(.prerelease == false and .draft == false) | .tag_name | select(test("^zfs-[0-9][0-9.]*$")) | ltrimstr("zfs-")' \
        | sort -V | tail -n1) || die "cannot list OpenZFS releases"
fi
[[ $new =~ ^[0-9]+(\.[0-9]+)+$ ]] || die "no usable OpenZFS version (got '${new}')"

if [[ $new == "$cur" ]]; then
    echo "zfs is already at $cur"
    exit 10
fi
[[ $(printf '%s\n%s\n' "$cur" "$new" | sort -V | tail -n1) == "$new" ]] || die "$new is older than $cur"

tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
tar=$tmp/zfs-$new.tar.gz
if [[ -n ${ZFS_TARBALL:-} ]]; then
    cp "$ZFS_TARBALL" "$tar"
else
    curl -fsSL --connect-timeout 10 --max-time 300 --retry 3 -o "$tar" \
        "https://github.com/openzfs/zfs/releases/download/zfs-${new}/zfs-${new}.tar.gz" \
        || die "cannot download zfs-${new}.tar.gz"
fi
sha=$(sha256sum "$tar" | cut -d' ' -f1)
b2=$(b2sum "$tar" | cut -d' ' -f1)

for f in "$dkms" "$utils"; do
    # pkgver, pkgrel, and the first (tarball) entry of each checksum array.
    sed -i -E \
        -e "s/^pkgver=.*/pkgver=$new/" \
        -e "s/^pkgrel=.*/pkgrel=1/" \
        -e "/^sha256sums=\(/ s/'[0-9a-f]{64}'/'$sha'/" \
        -e "/^b2sums=\(/ s/'[0-9a-f]{128}'/'$b2'/" \
        "$f"
    grep -q "^pkgver=$new\$" "$f" && grep -q "'$sha'" "$f" && grep -q "'$b2'" "$f" \
        || die "could not update $f"
done

sed -i "s/OpenZFS ${cur//./\\.}/OpenZFS $new/" "$root/README.md"

# The aarch64 kernel comment names the Linux range this release supports;
# take it from the release's own META.
meta=$(tar -xzOf "$tar" "zfs-$new/META" 2>/dev/null || true)
lmin=$(sed -n 's/^Linux-Minimum: *//p' <<<"$meta")
lmax=$(sed -n 's/^Linux-Maximum: *//p' <<<"$meta")
if [[ $lmin =~ ^[0-9.]+$ && $lmax =~ ^[0-9.]+$ ]]; then
    sed -i -E "s/OpenZFS [0-9.]+ supports Linux [0-9.]+-[0-9.]+/OpenZFS $new supports Linux $lmin-$lmax/" \
        "$root/packages/linux-lts-aarch64/PKGBUILD"
else
    echo "bump-zfs: warning: no Linux-Minimum/Maximum in META; update the Linux range in packages/linux-lts-aarch64/PKGBUILD by hand" >&2
fi

echo "zfs-utils and zfs-dkms: $cur -> $new"
echo "Check that the new release still builds, and that its META Linux-Maximum covers linux-lts (tools/check-zfs-kernel.sh)."
