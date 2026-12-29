#!/bin/bash
#
# Tests for opensun-xnulinux that need no hardware: the memory plan, and the
# ZFSBootMenu boot hook against stand-ins for ZFSBootMenu's functions.
#
#   tools/test-voltos-xnulinux.sh
set -euo pipefail
top=$(cd "$(dirname "$0")/.." && pwd)
pkg=$top/packages/opensun-xnulinux
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

expect()	# NAME WANT GOT
{
	if [ "$2" = "$3" ]; then
		echo "ok: $1"
	else
		echo "FAIL: $1: want '$2', got '$3'"
		failed=1
	fi
}

plan()
{
	bash -c '. "$1"; carve_plan "$2" 2>/dev/null || echo refused' _ "$pkg/voltos-xnulinux" "$1"
}

# Upstream's 16 GB VM: its own values.
cat >"$tmp/vm16" <<'MEM'
09000000-09000fff : pl011@9000000
40000000-43fffffff : System RAM
  40010000-41ffffff : Kernel code
MEM
expect "16 GB VM" "0x200000000 7168" "$(plan "$tmp/vm16")"

# A hole below the carve-out is not counted as Linux's memory.
cat >"$tmp/hole" <<'MEM'
40000000-7fffffff : System RAM
90000000-43fffffff : System RAM
MEM
expect "hole in RAM" "0x200000000 6912" "$(plan "$tmp/hole")"

printf '40000000-23fffffff : System RAM\n' >"$tmp/vm8"
expect "8 GB VM is refused" refused "$(plan "$tmp/vm8")"

# The boot hook.
cat >"$tmp/zbm.sh" <<'LIB'
load_be_cmdline() { if [ -r "$BASE/cmdline" ]; then paste -sd' ' "$BASE/cmdline"; else echo "rw quiet mem=4G loglevel=3"; fi; }
kcl_tokenize() { tr ' ' '\n'; }
kcl_suppress() { local a r; while read -r a; do for r in "$@"; do [ "${a%%=*}" != "$r" ] || continue 2; done; echo "$a"; done; }
LIB
mkdir -p "$tmp/base" "$tmp/be/etc/voltos/xnulinux" "$tmp/plain"
echo 'KCL="mem=7168M nokaslr log_buf_len=128M voltos.xnulinux"' >"$tmp/be/etc/voltos/xnulinux/boot.conf"
hook()
{
	BASE=$tmp/base ZBM_LIB=$tmp/zbm.sh ZBM_SELECTED_BE=zroot/ROOT/voltos \
	    ZBM_SELECTED_MOUNTPOINT=$1 bash "$pkg/boot-sel-xnulinux"
}
kcl() { [ -f "$tmp/base/cmdline" ] && paste -sd' ' "$tmp/base/cmdline" || echo none; }
want="rw quiet loglevel=3 mem=7168M nokaslr log_buf_len=128M voltos.xnulinux"

hook "$tmp/be"
expect "hook adds the reservation" "$want" "$(kcl)"
hook "$tmp/be"
expect "a second try does not add it twice" "$want" "$(kcl)"
hook "$tmp/plain"
expect "another boot environment is left alone" none "$(kcl)"
echo "rw single" | tr ' ' '\n' >"$tmp/base/cmdline"
hook "$tmp/plain"
expect "the user's own command line is kept" "rw single" "$(kcl)"
rm "$tmp/base/cmdline"
echo "rw single" | tr ' ' '\n' >"$tmp/base/cmdline"
hook "$tmp/be"
expect "the user's words are kept with the reservation" \
    "rw single mem=7168M nokaslr log_buf_len=128M voltos.xnulinux" "$(kcl)"
hook "$tmp/plain"
expect "then another environment gets the user's line back" "rw single" "$(kcl)"
rm "$tmp/base/cmdline"
echo 'KCL="$(reboot)"' >"$tmp/be/etc/voltos/xnulinux/boot.conf"
hook "$tmp/be"
expect "other characters are ignored" none "$(kcl)"

exit "$failed"
