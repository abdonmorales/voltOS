#!/bin/bash
#
# Build every OpenSun OS package and assemble the local pacman repository
# out/repo/opensun.db (and voltos.db, the same under its old name).  Run on
# Arch Linux (or in an archlinux container),
# as root or as a user with sudo.
#
#   tools/build-packages.sh [package ...]
#
# The repository is for the host's architecture: out/repo on x86_64,
# out/repo-<arch> elsewhere (aarch64: build inside tools/alarm-buildroot.sh's
# root).  Packages whose arch=() excludes the host are skipped, so the same
# list serves both (zfsbootmenu-efi is x86_64-only; OpenSun OS's own linux-lts
# build is AArch64-only, x86_64 uses Arch's).
#
# Packages are built in dependency order with makepkg.  Build-time
# dependencies (makedepends) come from the Arch repositories or, for the
# OpenSun OS packages built before them (GTK 2 and the GNOME 2 stack build on
# each other), from this run's repository, which is listed first in a
# private pacman configuration while building.
#
# Packages named in VOLTOS_SKIP are not built (see the loop below).
#
# The OpenZFS tarballs are pinned by sha256 in their PKGBUILDs; their PGP
# signatures are not checked because a fresh build host has no keys for
# the OpenZFS release managers (pass VOLTOS_PGP=1 to require them).
#
# With VOLTOS_REPO_KEY_FILE set to the package signing key (tools/make-repo-key.sh;
# the VOLTOS_REPO_KEY secret in CI), every package and the database are signed
# and opensun-keyring is built with the key's public half.  Without it the
# repository is unsigned and opensun-keyring is skipped.
#
set -euo pipefail

top=$(cd "$(dirname "$0")/.." && pwd)
carch=$(uname -m)
repo=$top/out/repo
[ "$carch" = x86_64 ] || repo=$top/out/repo-$carch
order=(opensun-keyring linux-lts-aarch64 nimbus-gtk-theme gtk2 gtk-engine-nimbus
       gtk-engine-murrine gtk-engines orbit2 gconf libbonobo
       gnome-mime-data gnome-vfs libart-lgpl libglade libgnomecanvas libgnome
       libgnome-keyring libbonoboui libgnomeui libwnck
       libunique vte-legacy gnome-menus2 gnome-desktop2 libgnomekbd2 libcanberra-gtk2
       metacity2 libsoup2 libgweather2 gnome-panel2 gnome-session2
       gnome-settings-daemon2 gnome-terminal2 nautilus2 gnome-control-center2
       gtksourceview2 gedit2 eog2 evince2 file-roller2 gcalctool2 gtkmm2
       gnome-system-monitor2 gnome-utils2 gnome-media2 gnome-screensaver2
       gnome-power-manager2 gnome-help2
       gnome-disk-utility gnome-disk-utility2 pico ncurses5-compat-libs lc3tools lc3tools-gui opensun-matlab opensun-vivado
       opensun-science opensun-engineering apache-mod-bw chatserver opensun-server
       hfsprogs hfsplus-journal-dkms apfsprogs linux-apfs-rw-dkms opensun-applefs
       xnulinux-dkms opensun-xnulinux
       opensun-chime opensun-branding opensun-desktop opensun-gnome2 openoffice zfs-utils zfs-dkms
       zfsbootmenu-efi perl-boolean zfsbootmenu
       opensun-zfs-snapshots opensun-secureboot opensun-doas opensun-installer opensun-gui-install
       opensun-live opensun-convert voltos-transition)
[ "$#" -gt 0 ] && order=("$@")

if [ "$(id -u)" -eq 0 ]; then
	# makepkg refuses to run as root; build as an unprivileged user.
	id voltos-build >/dev/null 2>&1 || useradd -m voltos-build
	echo 'voltos-build ALL=(ALL) NOPASSWD: ALL' >/etc/sudoers.d/voltos-build
	as_builder() { sudo -u voltos-build --preserve-env=https_proxy,HTTPS_PROXY "$@"; }
	chown -R voltos-build "$top/packages"
	SUDO=
else
	as_builder() { "$@"; }
	SUDO=sudo
fi

# shellcheck source=tools/repo-key.sh
. "$top/tools/repo-key.sh"
repo_key_import
trap repo_key_cleanup EXIT
if [ -n "$REPO_KEY" ]; then
	gpg --batch --export "$REPO_KEY" >"$top/packages/opensun-keyring/opensun.gpg"
	echo "$REPO_KEY:4:" >"$top/packages/opensun-keyring/opensun-trusted"
	chmod 644 "$top/packages/opensun-keyring/opensun.gpg" "$top/packages/opensun-keyring/opensun-trusted"
	# pacman checks signatures that are present even where they are
	# optional (the build repository below, build-iso.sh, pacman -U), so
	# the build host trusts the key it signs with.  --init only makes the
	# local master key that --lsign-key needs where there is none (the
	# archlinux container image ships its keyring without one); it keeps
	# an existing keyring.
	$SUDO pacman-key --init
	$SUDO pacman-key --add "$top/packages/opensun-keyring/opensun.gpg"
	$SUDO pacman-key --lsign-key "$REPO_KEY"
fi

mkdir -p "$repo"
# The packages built so far, as a repository pacman can install
# makedepends from (voltos-build.db; not published).
buildconf=$(mktemp)
trap 'repo_key_cleanup; rm -f "$buildconf"' EXIT
awk -v repo="$repo" '
	!done && /^\[/ && !/^\[options\]/ {
		print "[voltos-build]"
		print "SigLevel = Optional TrustAll"
		print "Server = file://" repo
		print ""
		done = 1
	}
	{ print }' /etc/pacman.conf >"$buildconf"
rm -f "$repo"/voltos-build.*
# Seeded with what earlier runs left in the repository, so a partial build
# (build-packages.sh <package>) finds the OpenSun OS packages it builds on.
existing=("$repo"/*.pkg.tar.zst)
[ -e "${existing[0]}" ] || existing=()
repo-add -q -R "$repo/voltos-build.db.tar.gz" "${existing[@]}"
pgp=--skippgpcheck
[ "${VOLTOS_PGP:-0}" = 1 ] && pgp=

for pkg in "${order[@]}"; do
	dir=$top/packages/$pkg
	[ -f "$dir/PKGBUILD" ] || { echo "no package $pkg" >&2; exit 1; }
	archs=$(cd "$dir" && bash -c 'source ./PKGBUILD; echo " ${arch[*]} "')
	if [[ $archs != *" any "* && $archs != *" $carch "* ]]; then
		echo "==> Skipping $pkg (not for $carch)"
		continue
	fi
	if [ "$pkg" = opensun-keyring ] && [ -z "$REPO_KEY" ]; then
		echo "==> Skipping $pkg (no signing key)"
		continue
	fi
	# VOLTOS_SKIP: packages built elsewhere (CI builds OpenOffice for
	# aarch64 in its own workflow); a copy put in the repository
	# beforehand is signed and included.
	if [[ " ${VOLTOS_SKIP:-} " == *" $pkg "* ]]; then
		echo "==> Skipping $pkg (VOLTOS_SKIP)"
		for f in "$repo/$pkg"-[0-9]*.pkg.tar.zst; do
			[ -e "$f" ] || continue
			[ -z "$REPO_KEY" ] || [ -e "$f.sig" ] || repo_sign "$f"
			repo-add -q -R "$repo/voltos-build.db.tar.gz" "$f"
		done
		continue
	fi
	echo "==> Building $pkg"
	# Install what the build needs.  makepkg runs with --nodeps, so this
	# is the only place dependencies are installed: makedepends and
	# checkdepends always, and for packages that compile something
	# (a build() function) their depends too, which are the libraries
	# they compile and link against.  OpenSun OS's own system packages
	# (opensun-*) are left out: nothing compiles against them, and
	# installing them would change the build host (opensun-doas replaces
	# the sudo this script uses).
	# The arrays for this architecture (makedepends_aarch64, ...) too.
	mapfile -t mk < <(cd "$dir" && CARCH=$carch bash -c '
	    source ./PKGBUILD
	    a() { local n="$1[@]" na="$1_$CARCH[@]"; printf "%s\n" "${!n}" "${!na}"; }
	    a makedepends; a checkdepends
	    if declare -F build >/dev/null; then a depends; fi' |
	    sed -e '/^$/d' -e '/^opensun-/d' | sort -u)
	if [ "${#mk[@]}" -gt 0 ]; then
		$SUDO pacman --config "$buildconf" -Sy --needed --noconfirm "${mk[@]}"
	fi
	# Fetch the sources first, trying again when a server drops the
	# connection; if all tries fail, the build below reports it.
	for wait in 20 60 0; do
		(cd "$dir" && as_builder makepkg --nodeps --verifysource --force \
		    --noconfirm $pgp) && break
		sleep "$wait"
	done
	(cd "$dir" && as_builder makepkg --nodeps --clean --cleanbuild --force \
	    --noconfirm $pgp)
	# Only the files this build made (makepkg --packagelist), not ones an
	# earlier build of another version left in the directory.
	mapfile -t built < <(cd "$dir" && as_builder makepkg --packagelist)
	for f in "${built[@]}"; do
		[ -e "$f" ] || continue	# a -debug package with no symbols to hold
		# The files are published as GitHub release files and CI
		# artifacts: no ":" (an epoch) and no "+" in the name.
		[[ ${f##*/} =~ ^[A-Za-z0-9._-]+$ ]] || {
			echo "${f##*/}: GitHub cannot publish this file name (no epoch or + in versions)" >&2
			exit 1
		}
		cp "$f" "$repo/"
		[ -z "$REPO_KEY" ] || repo_sign "$repo/${f##*/}"
		repo-add -q -R "$repo/voltos-build.db.tar.gz" "$repo/${f##*/}"
	done
done
rm -f "$repo"/voltos-build.*

rm -f "$repo"/{opensun,voltos}.{db,files}*
sign=()
[ -z "$REPO_KEY" ] || sign=(--sign --key "$REPO_KEY")
repo-add -q -n -R "${sign[@]}" "$repo/opensun.db.tar.gz" "$repo"/*.pkg.tar.zst
# The same database as voltos.db: installations made before the system was
# renamed, and their installers, ask for [voltos].
for f in "$repo"/opensun.{db,files}.tar.gz{,.sig}; do
	[ -e "$f" ] || continue
	n=${f##*/}
	cp "$f" "$repo/voltos${n#opensun}"
	link=${n/.tar.gz/}
	ln -sf "voltos${n#opensun}" "$repo/voltos${link#opensun}"
done
echo "==> Repository: $repo"
ls -1 "$repo"
