#!/bin/bash
#
# Build GNOME 2.32's Disk Utility and udisks 1 (the test packages
# gnome-disk-utility2 and udisks1) and exercise them on current Arch Linux.
#
# Run as root in a disposable, privileged archlinux container with the host's
# /dev (CI: .github/workflows/disks2-test.yml).  It formats disks, so it only
# ever touches loop devices it made itself from files under /var/tmp.
set -euo pipefail

top=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d /var/tmp/disks2.XXXXXX)
out=$top/out/disks2
mkdir -p "$out"

[ -e /.dockerenv ] || { echo "run this only in a disposable container" >&2; exit 1; }

pacman -Syu --noconfirm --needed base-devel git sudo
"$top/tools/build-packages.sh" gtk2 libunique libgnome-keyring udisks1 gnome-disk-utility2
cp "$top"/out/repo/{udisks1,gnome-disk-utility2}-[0-9]*.pkg.tar.zst "$out/"
pacman -U --noconfirm --needed "$top"/out/repo/{gtk2,libunique,libgnome-keyring,udisks1,gnome-disk-utility2}-[0-9]*.pkg.tar.zst
pacman -S --noconfirm --needed cryptsetup mdadm dosfstools ntfsprogs xfsprogs btrfs-progs \
    udisks2 xorg-server-xvfb xdotool imagemagick ttf-dejavu

loops=()
cleanup() {
    cp /tmp/udisksd.log /tmp/palimpsest.log "$out/" 2>/dev/null || :
    local l
    umount /run/media/*/disks2-* /media/disks2-* 2>/dev/null || :
    cryptsetup close "$(ls /dev/mapper 2>/dev/null | grep -m1 '^udisks-luks')" 2>/dev/null || :
    mdadm --stop /dev/md/disks2 2>/dev/null || :
    for l in "${loops[@]}"; do losetup -d "$l" 2>/dev/null || :; done
    rm -rf "$work"
}
trap cleanup EXIT

mkdir -p /run/dbus /run/udev
dbus-daemon --system --fork
/usr/lib/systemd/systemd-udevd --daemon
udevadm trigger --subsystem-match=block
udevadm settle
/usr/lib/polkit-1/polkitd --no-debug >/tmp/polkit.log 2>&1 &
sleep 2
G_MESSAGES_DEBUG=all /usr/lib/udisks/udisks-daemon >/tmp/udisksd.log 2>&1 &
# udisks2 runs beside it, as on an installed VoltOS.
/usr/lib/udisks2/udisksd >/tmp/udisks2.log 2>&1 &
sleep 5

# Makes a disk and leaves its device in $disk (not in a subshell, so that
# cleanup knows about it).
new_disk() {    # name size
    truncate -s "$2" "$work/$1.img"
    disk=$(losetup -fP --show "$work/$1.img")
    loops+=("$disk")
}
# Refuses anything but a loop device backed by one of this script's files,
# or a partition of one.
obj() {         # /dev/loopN[pM] -> udisks object path
    local base
    [[ $1 =~ ^(/dev/loop[0-9]+)(p[0-9]+)?$ ]] || { echo "not a loop device: $1" >&2; exit 1; }
    base=${BASH_REMATCH[1]}
    [[ $(losetup -n -O BACK-FILE "$base") == "$work"/* ]] || { echo "not ours: $1" >&2; exit 1; }
    echo "/org/freedesktop/UDisks/devices/${1#/dev/}"
}
call() {        # object method args...
    local o=$1 m=$2
    shift 2
    gdbus call --system --timeout 120 --dest org.freedesktop.UDisks \
        --object-path "$o" --method "org.freedesktop.UDisks.$m" "$@"
}
failed=0
check() {       # description command...
    local d=$1
    shift
    udevadm settle
    if "$@" >"$work/check.log" 2>&1; then
        echo "PASS  $d" | tee -a "$out/results.txt"
    else
        echo "FAIL  $d: $(tail -n 3 "$work/check.log" | tr '\n' ' ')" | tee -a "$out/results.txt"
        failed=1
    fi
}
is() {          # device blkid-tag value
    udevadm settle
    [ "$(blkid -p -s "$2" -o value "$1")" = "$3" ]
}

new_disk a 2G
a=$disk
ao=$(obj "$a")
for scheme in mbr gpt; do
    check "partition table: $scheme" call "$ao" Device.PartitionTableCreate "$scheme" '[]'
done
check "create partition with ext4" call "$ao" Device.PartitionCreate \
    1048576 1073741824 0FC63DAF-8483-4772-8E79-3D69D8477DE4 data '[]' '[]' ext4 "['label=disks2-ext4']"
p=${a}p1
po=$(obj "$p")
check "partition is ext4" is "$p" TYPE ext4
check "check filesystem" call "$po" Device.FilesystemCheck '[]'
check "mount" call "$po" Device.FilesystemMount ext4 '[]'
check "is mounted" grep -q "^$p " /proc/mounts
check "unmount" call "$po" Device.FilesystemUnmount '[]'
for fs in vfat ntfs xfs btrfs swap ext2 ext3; do
    check "format $fs" call "$po" Device.FilesystemCreate "$fs" "['label=disks2']"
    case $fs in
        swap) check "result is swap" is "$p" TYPE swap ;;
        *) check "result is $fs" is "$p" TYPE "$fs" ;;
    esac
done
check "delete partition" call "$po" Device.PartitionDelete '[]'
check "partition is gone" bash -c "! blkid -p '$p'"

# udisks 1 and udev used to race here (udev-partition-race.patch), so this
# does not wait for udev in between.
churn() {
    local i
    for i in {1..20}; do
        call "$ao" Device.PartitionCreate 1048576 209715200 \
            0FC63DAF-8483-4772-8E79-3D69D8477DE4 '' '[]' '[]' ext4 '[]' || return 1
        call "$po" Device.PartitionDelete '[]' || return 1
    done
}
check "create and delete a partition 20 times" churn

new_disk b 1G
b=$disk
bo=$(obj "$b")
check "encrypt (LUKS) and format" call "$bo" Device.FilesystemCreate ext4 \
    "['label=disks2-luks', 'luks_encrypt=disks2-test-passphrase']"
check "result is LUKS" is "$b" TYPE crypto_LUKS
# Creating it leaves it unlocked.
check "lock" call "$bo" Device.LuksLock '[]'
check "unlock" call "$bo" Device.LuksUnlock disks2-test-passphrase '[]'
check "lock again" call "$bo" Device.LuksLock '[]'

new_disk c 1G
c=$disk
new_disk d 1G
d=$disk
co=$(obj "$c")
do_=$(obj "$d")
check "create RAID 1" call /org/freedesktop/UDisks LinuxMdCreate \
    "[objectpath '$co', '$do_']" raid1 0 disks2 '[]'
check "RAID 1 running" grep -q '^md.*raid1' /proc/mdstat
md=$(sed -n 's/^\(md[0-9]*\) .*raid1.*/\1/p' /proc/mdstat | head -n 1)
check "stop RAID 1" call "/org/freedesktop/UDisks/devices/$md" Device.LinuxMdStop '[]'

# The application itself: it starts, lists the disks and stays up.
export DISPLAY=:9 DBUS_SESSION_BUS_ADDRESS=unix:path=$work/session
Xvfb :9 -screen 0 1100x800x24 >/dev/null 2>&1 &
sleep 2
dbus-daemon --session --fork --address="$DBUS_SESSION_BUS_ADDRESS"
palimpsest >/tmp/palimpsest.log 2>&1 &
app=$!
sleep 10
xdotool search --name "Disk Utility" windowmove 0 0 windowsize 1100 800 || :
sleep 2
xdotool mousemove 100 145 click 1
sleep 3
check "Palimpsest is running" kill -0 "$app"
check "screenshot" import -window root "$out/palimpsest.png"
kill "$app" 2>/dev/null || :

exit "$failed"
