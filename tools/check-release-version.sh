#!/usr/bin/env bash
# Check that the version installed systems report (opensun-branding's
# os-release) is the one being released: check-release-version.sh vX.Y.Z[-suffix]
# VoltOS 0.3.0 was released still calling itself 0.2.0.
set -euo pipefail

tag=${1:?usage: check-release-version.sh vX.Y.Z}
want=${tag#v}
want=${want%%-*}
display=$want
# v1.0.0-beta1 is displayed as "1.0 Beta". Keep a nonzero patch number.
if [[ $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+-beta[0-9]*$ ]]; then
	display="${want%.0} Beta"
fi
file=${OS_RELEASE:-$(dirname "$0")/../packages/opensun-branding/os-release}

rc=0
for line in "PRETTY_NAME=\"OpenSun OS $display\"" "VERSION=\"$display\"" "VERSION_ID=$want"; do
	grep -qxF "$line" "$file" || {
		echo "check-release-version: $file lacks the line $line" >&2
		rc=1
	}
done
[ "$rc" = 0 ] ||
	echo "check-release-version: set the version there and bump opensun-branding's pkgrel before tagging $tag" >&2

# The release's notes are its section of NEWS.md, and a final release's do not
# still say that it is to come.
news=$(awk -v v="$want" '$1 == "##" { f = ($2 == v); next } f' "$(dirname "$0")/../NEWS.md")
if [ -z "$news" ]; then
	echo "check-release-version: NEWS.md has no section for $want" >&2
	rc=1
elif [ "$tag" = "v$want" ] && head -n 5 <<<"$news" | grep -E '^(In beta|Not released yet)' >&2; then
	echo "check-release-version: date the $want section of NEWS.md before tagging $tag" >&2
	rc=1
fi
exit "$rc"
