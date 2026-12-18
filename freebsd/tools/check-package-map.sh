#!/bin/sh
#
# Check freebsd/package-map.tsv against packages/: every Arch package has
# exactly one row, and each row has five fields with a known action and
# phase.  A row for a package that is not in packages/ is only a warning, so
# a row can be added before the package's own pull request merges.  Runs on
# Linux and FreeBSD.
#
# Usage: freebsd/tools/check-package-map.sh [repository root]

set -eu

root=${1:-$(cd "$(dirname "$0")/../.." && pwd)}
map=$root/freebsd/package-map.tsv
[ -f "$map" ] || { echo "missing $map" >&2; exit 1; }

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

status=0
fail() { echo "package-map: $*" >&2; status=1; }

# Rows without comments and the header line.
grep -v '^#' "$map" | grep -v '^[[:space:]]*$' | sed 1d >"$tmp/rows"

lineno=0
while IFS= read -r row; do
	lineno=$((lineno + 1))
	nf=$(printf '%s\n' "$row" | awk -F'\t' '{print NF}')
	[ "$nf" -eq 5 ] || { fail "row $lineno has $nf fields, not 5: $row"; continue; }
	arch=$(printf '%s\n' "$row" | cut -f1)
	action=$(printf '%s\n' "$row" | cut -f2)
	freebsd=$(printf '%s\n' "$row" | cut -f3)
	phase=$(printf '%s\n' "$row" | cut -f4)
	case $action in
	base|port|port-old|overlay|rewrite|drop) ;;
	*) fail "$arch: unknown action '$action'" ;;
	esac
	case $phase:$action in
	[0-5]:*|-:drop) ;;
	*) fail "$arch: phase must be 0 to 5 ('-' only for drop), not '$phase'" ;;
	esac
	case $action in
	drop) [ "$freebsd" = - ] || fail "$arch: a dropped package has '-' as its FreeBSD origin" ;;
	*) [ "$freebsd" != - ] && [ -n "$freebsd" ] || fail "$arch: action $action needs a FreeBSD origin" ;;
	esac
	# Phase 0 means ported: the overlay port must be in freebsd/ports/.
	case $action in
	overlay|rewrite|port-old)
		if [ "$phase" = 0 ] && [ ! -f "$root/freebsd/ports/$freebsd/Makefile" ]; then
			fail "$arch: phase 0 says it is ported, but freebsd/ports/$freebsd/Makefile is missing"
		fi ;;
	esac
	printf '%s\n' "$arch" >>"$tmp/mapped"
done <"$tmp/rows"

touch "$tmp/mapped"
sort "$tmp/mapped" >"$tmp/mapped.sorted"
dups=$(uniq -d "$tmp/mapped.sorted")
[ -z "$dups" ] || fail "more than one row for: $(echo $dups)"

find "$root/packages" -mindepth 1 -maxdepth 1 -type d -exec basename {} \; |
    sort >"$tmp/packages"
missing=$(comm -23 "$tmp/packages" "$tmp/mapped.sorted")
stale=$(comm -13 "$tmp/packages" "$tmp/mapped.sorted" | sort -u)
[ -z "$missing" ] || fail "no row for: $(echo $missing) (add them to freebsd/package-map.tsv)"
[ -z "$stale" ] ||
    echo "package-map: warning: rows for packages not in packages/: $(echo $stale)" >&2

if [ "$status" -eq 0 ]; then
	echo "package-map: $(wc -l <"$tmp/mapped" | tr -d ' ') packages mapped"
	cut -f2 "$tmp/rows" | sort | uniq -c | sed 's/^/  /'
fi
exit "$status"
