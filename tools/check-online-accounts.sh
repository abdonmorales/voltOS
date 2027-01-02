#!/bin/bash
# Run inside the disposable, logged-in OpenSun guest. Use a local rclone
# remote so the file manager's mount and writeback need no network account.
set -eu
for provider in google ms_graph owncloud webdav imap_smtp; do
    supported=$(gdbus call --session --dest org.gnome.OnlineAccounts \
        --object-path /org/gnome/OnlineAccounts/Manager \
        --method org.gnome.OnlineAccounts.Manager.IsSupportedProvider "$provider")
    [[ $supported == '(true,)' ]] || { echo "Unavailable provider: $provider" >&2; exit 1; }
done
gio mime x-scheme-handler/mailto | head -n1 | grep -Fq org.gnome.Evolution.desktop
for backend in webdavnotes caldav microsoft365; do
    test -s "/usr/lib/evolution-data-server/calendar-backends/libecalbackend$backend.so"
done
work=$(mktemp -d)
remote="OpenSun Test ${work##*.}"
instance=$(systemd-escape -- "$remote")
unit="opensun-cloud-drive@$instance.service"
drive="$HOME/Cloud/$instance"
cleanup() {
    systemctl --user stop "$unit" || return
    rclone config delete "$remote"
    rmdir "$drive" 2>/dev/null || true
    rm -rf "$work"
}
trap cleanup EXIT
rclone config create "$remote" alias remote "$work" >/dev/null
echo 'From the provider' >"$work/incoming.txt"
systemctl --user start "$unit"
grep -qx 'From the provider' "$drive/incoming.txt"
echo 'From OpenSun' >"$drive/note.md"
for ((i=0; i<60; i++)); do
    [ -s "$work/note.md" ] && break
    sleep 1
done
grep -qx 'From OpenSun' "$work/note.md"
# The drive opens again after rclone was killed.
systemctl --user kill --signal=KILL "$unit"
for ((i=0; i<30; i++)); do
    systemctl --user --quiet is-failed "$unit" && break
    sleep 1
done
systemctl --user start "$unit"
grep -qx 'From the provider' "$drive/incoming.txt"
echo ONLINE_ACCOUNTS_OK
