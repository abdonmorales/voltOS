#!/bin/bash
#
# Build GNOME 2.32's Disk Utility on udisks 2 (the test package
# gnome-disk-utility2) and exercise it on current Arch Linux.  The operations
# go through its own library, libgdu, with tools/disks2-op.c.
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
"$top/tools/build-packages.sh" gtk2 libunique libgnome-keyring gnome-disk-utility2
cp "$top"/out/repo/gnome-disk-utility2-[0-9]*.pkg.tar.zst "$out/"
pacman -U --noconfirm --needed "$top"/out/repo/{gtk2,libunique,libgnome-keyring,gnome-disk-utility2}-[0-9]*.pkg.tar.zst
pacman -S --noconfirm --needed cryptsetup mdadm dosfstools exfatprogs ntfsprogs xfsprogs \
    btrfs-progs xorg-server-xvfb xdotool imagemagick ttf-dejavu
gcc -Wall -Wno-deprecated-declarations -o /usr/local/bin/disks2-op "$top/tools/disks2-op.c" \
    -DGDU_API_IS_SUBJECT_TO_CHANGE $(pkg-config --cflags --libs gdu)

loops=()
# Prints what the kernel made of a loop device or its partitions: RAID arrays
# and unlocked volumes, as md127 or dm-0.
holders() {     # device
    local base=${1#/dev/}
    find "/sys/block/$base/holders" "/sys/block/$base/$base"p*/holders \
        -mindepth 1 -maxdepth 1 -printf '%f\n' 2>/dev/null | sort -u || :
}
# Whether a RAID array consists only of this script's loop devices.
is_our_array() {    # device
    local slave name found=
    for slave in "/sys/block/${1#/dev/}"/slaves/*; do
        [ -e "$slave" ] || return 1
        name=${slave##*/}
        [[ $name =~ ^(loop[0-9]+)(p[0-9]+)?$ ]] || return 1
        [[ " ${loops[*]} " == *" /dev/${BASH_REMATCH[1]} "* ]] || return 1
        found=1
    done
    [ -n "$found" ]
}
cleanup() {
    cp /tmp/udisks2.log /tmp/palimpsest.log "$out/" 2>/dev/null || :
    local l h
    umount /run/media/*/disks2-* /media/disks2-* 2>/dev/null || :
    for l in "${loops[@]}"; do
        swapoff "$l"p* 2>/dev/null || :
        for h in $(holders "$l"); do
            case $h in
            dm-*) cryptsetup close "$(cat "/sys/block/$h/dm/name")" 2>/dev/null || : ;;
            md*)  ! is_our_array "/dev/$h" || mdadm --stop "/dev/$h" 2>/dev/null || : ;;
            esac
        done
        losetup -d "$l" 2>/dev/null || :
    done
    rm -rf "$work"
}
trap cleanup EXIT

mkdir -p /run/dbus /run/udev
dbus-daemon --system --fork
/usr/lib/systemd/systemd-udevd --daemon
/usr/lib/polkit-1/polkitd --no-debug >/tmp/polkit.log 2>&1 &
sleep 2
/usr/lib/udisks2/udisksd >/tmp/udisks2.log 2>&1 &
sleep 5

# Makes a disk and leaves its device in $disk (not in a subshell, so that
# cleanup knows about it).
new_disk() {    # name size
    truncate -s "$2" "$work/$1.img"
    disk=$(losetup -fP --show "$work/$1.img")
    loops+=("$disk")
}
# Runs an operation of the application's library.  Refuses anything but a loop
# device backed by one of this script's files, a partition of one, or the RAID
# array made of them.
op() {          # device operation args...
    local base
    if [ "$1" = "${md:-none}" ]; then
        is_our_array "$1" || { echo "not our array: $1" >&2; exit 1; }
    else
        [[ $1 =~ ^(/dev/loop[0-9]+)(p[0-9]+)?$ ]] || { echo "not a loop device: $1" >&2; exit 1; }
        base=${BASH_REMATCH[1]}
        [[ $(losetup -n -O BACK-FILE "$base") == "$work"/* ]] || { echo "not ours: $1" >&2; exit 1; }
    fi
    timeout 120 disks2-op "$@"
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

fails() { ! "$@"; }
# An operation has to fail with a message that matches, not crash or time out.
refused() {     # pattern device operation args...
    local pattern=$1 status=0 output
    shift
    output=$(op "$@" 2>&1) || status=$?
    echo "status $status: $output"
    [ "$status" = 1 ] && grep -q "^error.*$pattern" <<<"$output"
}
linux=0FC63DAF-8483-4772-8E79-3D69D8477DE4
windows=EBD0A0A2-B9E5-4433-87C0-68B6B72699C7
esp=C12A7328-F81F-11D2-BA4B-00A0C93EC93B

new_disk a 2G
a=$disk
check "disk is listed" bash -c "disks2-op list | grep -F '$a '"
for scheme in mbr gpt; do
    check "partition table: $scheme" op "$a" table "$scheme"
done
check "create partition with ext4" op "$a" partition 1048576 1073741824 $linux data ext4 disks2-ext4
p=${a}p1
check "partition is ext4" is "$p" TYPE ext4
check "check filesystem" op "$p" check
check "mount" op "$p" mount
check "is mounted" grep -q "^$p " /proc/mounts
exec 7<"$(findmnt -n -o TARGET "$p")"
check "open files are found" bash -c "disks2-op '$p' open-files | grep -q '^$$ '"
check "busy volume is not unmounted" refused "" "$p" unmount
check "mounted volume is not formatted" refused "" "$p" format ext4 no
check "mounted partition is not deleted" refused mounted "$p" delete
exec 7<&-
check "partition is still in the table" is "$p" PART_ENTRY_NUMBER 1
check "is still ext4" is "$p" LABEL disks2-ext4
check "unmount" op "$p" unmount
check "is unmounted" fails grep -q "^$p " /proc/mounts
check "change label" op "$p" label renamed
check "label is changed" is "$p" LABEL renamed
check "change partition type and name" op "$p" modify $windows newname required
check "type is changed" is "$p" PART_ENTRY_TYPE "${windows,,}"
check "name is changed" is "$p" PART_ENTRY_NAME newname
check "flag is set" is "$p" PART_ENTRY_FLAGS 0x1
# Its type says that firmware boots from it, whatever is on it.
check "make it an EFI system partition" op "$p" modify $esp esp ""
check "format it" op "$p" format vfat ESP
check "it stays one" is "$p" PART_ENTRY_TYPE "${esp,,}"
check "make it a Windows partition again" op "$p" modify $windows newname ""
for fs in vfat exfat ntfs xfs btrfs swap ext2 ext3; do
    check "format $fs" op "$p" format "$fs" disks2
    check "result is $fs" is "$p" TYPE "$fs"
done
check "format swap again" op "$p" format swap disks2
swapon "$p"
check "active swap is not deleted" refused swap "$p" delete
swapoff "$p"
check "encrypt the partition" op "$p" format ext4 disks2-inner disks2-test-passphrase
check "unlocked partition is not deleted" refused unlocked "$p" delete
check "lock the partition" op "$p" lock
check "second partition" op "$a" partition 1200000000 500000000 $linux two ext4 two
check "delete first partition" op "$p" delete
check "first partition is gone" fails test -e "$p"
check "second partition is untouched" is "${a}p2" LABEL two
check "delete second partition" op "${a}p2" delete

churn() {
    local i
    for i in {1..20}; do
        op "$a" partition 1048576 209715200 $linux "" ext4 "" || return 1
        op "$p" delete || return 1
    done
}
check "create and delete a partition 20 times" churn

# Logical partitions
check "MBR table" op "$a" table mbr
check "extended partition" op "$a" partition 1048576 1000000000 0x05 "" "" ""
check "logical partition" op "$a" partition 2097152 300000000 0x83 "" ext4 one
check "second logical partition" op "$a" partition 400000000 300000000 0x83 "" ext4 two
check "partition after it" op "$a" partition 1200000000 300000000 0x0c "" vfat THREE
check "set boot flag" op "${a}p2" modify 0x0c "" boot
check "boot flag is set" is "${a}p2" PART_ENTRY_FLAGS 0x80
check "extended partition with logical ones is not deleted" refused logical "${a}p1" delete
check "logical partitions are still there" is "${a}p6" LABEL two
check "delete a logical partition" op "${a}p5" delete
check "the other logical partition is untouched" is "${a}p5" LABEL two
check "the other partition is untouched" is "${a}p2" LABEL THREE

# The application offers all the free space, starting at the first byte
size=$(blockdev --getsize64 "$a")
check "new MBR table" op "$a" table mbr
check "partition on the whole disk" op "$a" partition 0 "$size" 0x83 "" ext4 whole
check "it has a file system" is "$p" LABEL whole
check "it starts after 1 MiB" is "$p" PART_ENTRY_OFFSET 2048
check "delete it" op "$p" delete
check "extended partition on the whole disk" op "$a" partition 0 "$size" 0x05 "" "" ""
check "logical partition at its start" op "$a" partition 1048576 500000000 0x83 "" ext4 one
end=$(( $(cat "/sys/class/block/${a#/dev/}p5/start") * 512 + $(blockdev --getsize64 "${a}p5") ))
check "logical partition in the rest" op "$a" partition "$end" $((size - end)) 0x83 "" ext4 two
check "first logical partition is untouched" is "${a}p5" LABEL one
check "second logical partition has a file system" is "${a}p6" LABEL two
check "mount the second one" op "${a}p6" mount
check "the first isn't deleted, which would renumber it" refused "another number" "${a}p5" delete
check "unmount the second one" op "${a}p6" unmount
# The second one becomes p5 when the first is deleted.
export DISKS2_MEANWHILE="disks2-op ${a}p5 delete"
check "deleting the wrong logical partition is refused" refused "no longer" "${a}p5" delete
unset DISKS2_MEANWHILE
check "the second logical partition is still there" is "${a}p5" LABEL two
check "nothing fits after it" refused space "$a" partition $((size - 1048576)) 1048576 0x83 "" "" ""

# Measuring must not change anything on the disk
new_disk b 1G
b=$disk
dd if=/dev/urandom of="$b" bs=1M count=1024 conv=fsync status=none
sum=$(sha256sum <"$b")
check "read and write benchmark" op "$b" benchmark 1
check "benchmark kept the data" test "$(sha256sum <"$b")" = "$sum"

check "encrypt (LUKS) and format" op "$b" format ext4 disks2-luks disks2-test-passphrase
check "result is LUKS" is "$b" TYPE crypto_LUKS
# Creating it leaves it unlocked.
check "encrypted volume is listed" bash -c "disks2-op list | grep '^      *disks2-luks'"
check "lock" op "$b" lock
check "wrong passphrase" refused "" "$b" unlock wrong
check "unlock" op "$b" unlock disks2-test-passphrase
check "lock again" op "$b" lock
check "change passphrase" op "$b" passphrase disks2-test-passphrase new-passphrase
check "old passphrase is refused" refused "" "$b" unlock disks2-test-passphrase
check "unlock with the new one" op "$b" unlock new-passphrase
check "lock at the end" op "$b" lock

new_disk c 1G
c=$disk
new_disk d 1G
d=$disk
new_disk e 1G
e=$disk
check "create RAID 1" op "$c" md-create raid1 disks2 "$c" "$d"
# Leaves the array made of $c and $d in $md.
find_array() {
    md=/dev/$(holders "$c" | grep -m 1 '^md') &&
        [ "/dev/$(holders "$d" | grep -m 1 '^md')" = "$md" ] && is_our_array "$md" ||
        { echo "FAIL  the array is not there" | tee -a "$out/results.txt"; exit 1; }
}
find_array
check "it is a RAID 1" grep -q raid1 "/sys/block/${md#/dev/}/md/level"
members() { [ "$(ls "/sys/block/${md#/dev/}/slaves" | wc -l)" = "$1" ]; }
check "array is listed" bash -c "disks2-op list | grep -F '$md '"
check "format the array" op "$md" format ext4 onraid
check "add a disk" op "$md" md-add "$e"
check "array has 3 disks" members 3
mdadm --wait "$md" || :
check "check the array" op "$md" md-check
check "remove a disk" op "$md" md-remove "$e"
check "array has 2 disks" members 2
check "removed disk is blank" bash -c "! blkid -p '$e'"
check "stop RAID 1" op "$md" md-stop
check "stopped array is listed" bash -c "disks2-op list | grep -i 'RAID-1'"
check "start RAID 1" op "$c" md-start "$c" "$d"
find_array
check "array kept its data" is "$md" LABEL onraid
check "stop it again" op "$md" md-stop
# Three primary partitions, then a fourth in the rest, which isn't to become a
# logical one.
check "MBR table again" op "$a" table mbr
for i in 0 1 2; do
    check "primary partition $((i + 1))" op "$a" partition $((1048576 + i * 209715200)) 209715200 0x83 "" "" ""
done
check "fourth primary partition in the rest" op "$a" partition 630194176 $((size - 630194176)) 0x83 "" ext4 fourth
check "it is the fourth" is "${a}p4" LABEL fourth
check "its size is all the rest" is "${a}p4" PART_ENTRY_SIZE $(((size - 630194176) / 512))

# A size that has room is kept, so that the partition is large enough for an
# array.
check "MBR table for a component" op "$e" table mbr
check "component of a given size" op "$e" partition 0 536871424 0xfd "" "" ""
check "it isn't smaller" is "${e}p1" PART_ENTRY_SIZE 1050624

check "partition for an array" op "$e" table gpt
check "partition is made" op "$e" partition 1048576 500000000 $linux "" "" ""
check "it isn't smaller either" is "${e}p1" PART_ENTRY_SIZE 976896
mdadm --create /dev/md/disks2-one --run --force --level=1 --raid-devices=1 "${e}p1" ||
    { echo "FAIL  can't make an array of a partition"; exit 1; }
check "partition in an array is not deleted" refused "another device" "${e}p1" delete
check "it is still in the table" is "${e}p1" PART_ENTRY_NUMBER 1
mdadm --stop /dev/md/disks2-one
check "partition is deleted after that" op "${e}p1" delete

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
