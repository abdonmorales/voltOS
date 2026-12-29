#!/usr/bin/env bash
# Check that the version installed systems report (opensun-branding's
# os-release) is the one being released: check-release-version.sh vX.Y.Z[-suffix]
# VoltOS 0.3.0 was released still calling itself 0.2.0.
set -euo pipefail

tag=${1:?usage: check-release-version.sh vX.Y.Z}
want=${tag#v}
want=${want%%-*}
file=${OS_RELEASE:-$(dirname "$0")/../packages/opensun-branding/os-release}

rc=0
for line in "PRETTY_NAME=\"OpenSun OS $want\"" "VERSION=\"$want\"" "VERSION_ID=$want"; do
	grep -qxF "$line" "$file" || {
		echo "check-release-version: $file lacks the line $line" >&2
		rc=1
	}
done
[ "$rc" = 0 ] ||
	echo "check-release-version: set the version there and bump opensun-branding's pkgrel before tagging $tag" >&2
exit "$rc"
