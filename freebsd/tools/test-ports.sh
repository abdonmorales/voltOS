#!/bin/sh
#
# Build, lint, package and install every port in OpenSun OS's overlay
# (freebsd/ports/<category>/<name>), then run its test, if it has one
# (freebsd/tests/<name>.sh).  Runs as root on FreeBSD, with the ports
# framework in /usr/ports (CI checks out only Mk/, Templates/ and Keywords/:
# dependencies are installed from FreeBSD's package repository).
#
# Usage: freebsd/tools/test-ports.sh [category/name ...]

set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
overlay=$root/freebsd/ports
export BATCH=yes

if [ $# -eq 0 ]; then
	set -- $(cd "$overlay" && ls -d */*/ | sed 's|/$||')
fi

for origin in "$@"; do
	dir=$overlay/$origin
	name=${origin#*/}
	echo "==> $origin"
	[ -f "$dir/Makefile" ] || { echo "no port at $dir" >&2; exit 1; }

	# The origin of each *_DEPENDS entry, without a flavour (@...) or a
	# subpackage (~...).
	deps=$(make -C "$dir" -V BUILD_DEPENDS -V RUN_DEPENDS -V LIB_DEPENDS |
	    tr ' ' '\n' | sed -n 's|^[^:]*:\([^:]*\).*|\1|p' |
	    sed -e "s|^/usr/ports/||" -e 's/[@~].*//' | sort -u)
	if [ -n "$deps" ]; then
		# portlint and the ports framework read the dependencies' port
		# directories: check out their whole categories (master ports
		# come along) when /usr/ports is a sparse checkout.
		if [ -d /usr/ports/.git ] &&
		    git -C /usr/ports sparse-checkout list >/dev/null 2>&1; then
			# shellcheck disable=SC2046
			git -C /usr/ports sparse-checkout add \
			    $(for d in $deps; do echo "${d%%/*}"; done | sort -u)
		fi
		echo "--> installing dependencies: $(echo $deps)"
		# shellcheck disable=SC2086
		pkg install -y $deps
	fi

	portlint -AC "$dir"
	make -C "$dir" clean
	make -C "$dir" stage stage-qa check-plist package
	pkgfile=$(make -C "$dir" -V WRKDIR)/pkg/$(make -C "$dir" -V PKGNAME).pkg
	[ -f "$pkgfile" ] || { echo "no package at $pkgfile" >&2; exit 1; }
	pkg delete -y "$(make -C "$dir" -V PKGBASE)" >/dev/null 2>&1 || true
	pkg add "$pkgfile"
	pkg info -l "$(make -C "$dir" -V PKGBASE)"

	if [ -f "$root/freebsd/tests/$name.sh" ]; then
		echo "--> freebsd/tests/$name.sh"
		sh "$root/freebsd/tests/$name.sh"
	fi
	make -C "$dir" clean
done
echo "all overlay ports passed"
