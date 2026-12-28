#!/bin/sh
#
# The installed opensun-chime package: files in /usr/local, the script finds
# the chime there (not in /usr/share, which is Linux's path), and it runs
# to the end without a sound server or a sound card, as in CI.

set -eu

prefix=/usr/local
script=$prefix/bin/voltos-startup-chime
chime=$prefix/share/sounds/voltos/startup-chime.ogg
desktop=$prefix/etc/xdg/autostart/voltos-startup-chime.desktop

for f in "$script" "$chime" "$desktop"; do
	[ -f "$f" ] || { echo "missing $f" >&2; exit 1; }
done
[ -x "$script" ] || { echo "$script is not executable" >&2; exit 1; }
sh -n "$script"

grep -q "$prefix/share/sounds/voltos" "$script" ||
    { echo "$script does not look in $prefix/share/sounds" >&2; exit 1; }
if grep -q '/usr/share/sounds' "$script"; then
	echo "$script still looks in /usr/share/sounds" >&2
	exit 1
fi
grep -q '^Exec=voltos-startup-chime$' "$desktop"
command -v canberra-gtk-play >/dev/null ||
    { echo "canberra-gtk-play (the FreeBSD player) is not installed" >&2; exit 1; }

# Run the script with a stand-in player first on PATH, which records what
# it was asked to play (CI has no display and no sound card).
stub=$(mktemp -d)
trap 'rm -rf "$stub"' EXIT
cat >"$stub/canberra-gtk-play" <<STUB
#!/bin/sh
echo "\$*" >"$stub/played"
STUB
chmod 755 "$stub/canberra-gtk-play"
HOME=$stub XDG_CONFIG_HOME=$stub/.config PATH=$stub:/usr/bin:/bin timeout 30 "$script"
[ -f "$stub/played" ] || { echo "the script did not run the player" >&2; exit 1; }
grep -q -- "-f $chime" "$stub/played" ||
    { echo "the script played '$(cat "$stub/played")', not $chime" >&2; exit 1; }
echo "opensun-chime: ok"
