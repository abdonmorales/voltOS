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
pacman -S --noconfirm --needed cryptsetup dosfstools exfatprogs ntfsprogs xfsprogs \
    btrfs-progs xorg-server-xvfb xdotool imagemagick ttf-dejavu
gcc -Wall -Wno-deprecated-declarations -o /usr/local/bin/disks2-op "$top/tools/disks2-op.c" \
    -DGDU_API_IS_SUBJECT_TO_CHANGE $(pkg-config --cflags --libs gdu)

loops=()
# Whether a device is one of this script's loop devices, a partition of one, or
# made only of those.
is_ours() {     # device
    local name=${1#/dev/} slave found=
    if [[ $name =~ ^(loop[0-9]+)(p[0-9]+)?$ ]]; then
        [[ " ${loops[*]} " == *" /dev/${BASH_REMATCH[1]} "* ]]
        return
    fi
    [[ $name =~ ^(dm-|md)[0-9]+$ ]] || return 1
    for slave in "/sys/block/$name"/slaves/*; do
        [ -e "$slave" ] && is_ours "/dev/${slave##*/}" || return 1
        found=1
    done
    [ -n "$found" ]
}
# Prints what the kernel made of a loop device or its partitions: RAID arrays
# and unlocked volumes, as md127 or dm-0.
holders() {     # device
    local base=${1#/dev/}
    find "/sys/block/$base/holders" "/sys/block/$base/$base"p*/holders \
        -mindepth 1 -maxdepth 1 -printf '%f\n' 2>/dev/null | sort -u || :
}
cleanup() {
    cp /tmp/udisks2.log /tmp/palimpsest.log "$out/" 2>/dev/null || :
    local l h
    umount /run/media/*/disks2-* /media/disks2-* 2>/dev/null || :
    # Its name is unlikely enough to be another one's, but check the devices too.
    for h in $(vgs --noheadings -o vg_name -S 'vg_name=~"^disks2vg"' 2>/dev/null); do
        for l in $(vgs --noheadings -o pv_name "$h" 2>/dev/null); do
            is_ours "$l" || continue 2
        done
        for l in $(lvs --noheadings -o lv_dm_path "$h" 2>/dev/null); do
            l=$(basename "$(readlink -f "$l")")
            for l in $(ls "/sys/block/$l/holders" 2>/dev/null); do
                cryptsetup close "$(cat "/sys/block/$l/dm/name")" 2>/dev/null || :
            done
        done
        vgchange -an "$h" >/dev/null 2>&1 || :
    done
    for l in "${loops[@]}"; do
        swapoff "$l"p* 2>/dev/null || :
        for h in $(holders "$l"); do
            case $h in
            dm-*) cryptsetup close "$(cat "/sys/block/$h/dm/name")" 2>/dev/null || : ;;
            md*)  ! is_ours "/dev/$h" || mdadm --stop "/dev/$h" 2>/dev/null || : ;;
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
# Runs an operation of the application's library, as $user if that is set.
# Refuses anything but this script's loop devices and what was made of them, and
# a disk with a ZFS pool that the caller made for this.
user=
op() {          # device operation args...
    [ "$1" = "${DISKS2_ZFS_DISK:-none}" ] || is_ours "$1" || { echo "not ours: $1" >&2; exit 1; }
    timeout 170 ${user:+sudo -u "$user"} disks2-op "$@"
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
        [ "/dev/$(holders "$d" | grep -m 1 '^md')" = "$md" ] && is_ours "$md" ||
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

# RAID 5: expanding it, also while it is in use, and with a missing disk
raid=()
for i in 0 1 2 3 4; do
    new_disk "raid$i" 300M
    raid+=("$disk")
done
check "create RAID 5" op "${raid[0]}" md-create raid5 disks2-five "${raid[@]:0:3}"
md=/dev/$(holders "${raid[0]}" | grep -m 1 '^md') && is_ours "$md" ||
    { echo "FAIL  the RAID 5 is not there"; exit 1; }
sys=/sys/block/${md#/dev/}
mdadm --wait "$md" || :
check "it is a RAID 5" grep -q raid5 "$sys/md/level"
check "format it" op "$md" format ext4 disks2-five
check "mount it" op "$md" mount
dir=$(findmnt -n -o TARGET "$md")
dd if=/dev/urandom of="$dir/data" bs=1M count=200 conv=fsync status=none
sum=$(sha256sum <"$dir/data")
size5=$(blockdev --getsize64 "$md")
# Everything but this test's programs needs a password for this user.
useradd -m disks2-user
cat >/etc/polkit-1/rules.d/00-disks2-test.rules <<'EOF'
polkit.addRule(function(action, subject) {
    if (subject.user == "disks2-user" &&
        (action.id.indexOf("org.freedesktop.udisks2.") == 0 || action.id == "org.gnome.palimpsest.grow-array"))
        return polkit.Result.YES;
});
EOF
sleep 2
check "the user can't run others as root" fails sudo -u disks2-user pkexec /usr/bin/true
user=disks2-user
check "mounted disk isn't added" refused mounted "$md" md-expand "$md"
check "expand the RAID 5 with a 4th disk" op "$md" md-expand "${raid[3]}"
user=
check "it has 4 devices" grep -q '^4' "$sys/md/raid_disks"
check "the data is there while it is expanded" test "$(sha256sum <"$dir/data")" = "$sum"
mdadm --wait "$md" || :
for i in {1..60}; do [ "$(cat "$sys/md/sync_action")" = idle ] && break; sleep 1; done
check "expanding it is finished" grep -q idle "$sys/md/sync_action"
check "it is larger" test "$(blockdev --getsize64 "$md")" -gt $((size5 * 14 / 10))
sync
echo 3 >/proc/sys/vm/drop_caches
check "the data is there afterwards" test "$(sha256sum <"$dir/data")" = "$sum"
check "no part of it is out of step" op "$md" md-check
mdadm --fail "$md" "${raid[1]}"
check "broken array is listed" bash -c "disks2-op list | grep -F '$md '"
check "broken array isn't expanded" refused degraded "$md" md-expand "${raid[4]}"
check "the new disk wasn't added to it" fails test -e "$sys/slaves/$(basename "${raid[4]}")"
check "the broken disk is removed" op "$md" md-remove "${raid[1]}"
check "the data is there without it" test "$(sha256sum <"$dir/data")" = "$sum"
check "unmount it" op "$md" unmount
check "stop the array with a missing disk" op "$md" md-stop
check "start it without the disk" op "${raid[0]}" md-start "${raid[0]}" "${raid[2]}" "${raid[3]}"
md=/dev/$(holders "${raid[0]}" | grep -m 1 '^md') && is_ours "$md" ||
    { echo "FAIL  the RAID 5 is not there again"; exit 1; }
sys=/sys/block/${md#/dev/}
check "it kept its file system" is "$md" LABEL disks2-five
check "add a disk in place of the broken one" op "$md" md-add "${raid[4]}"
mdadm --wait "$md" || :
check "it is complete again" grep -qx 0 "$sys/md/degraded"
check "stop the RAID 5" op "$md" md-stop

check "RAID 1 for expanding" op "$c" md-create raid1 disks2-one "$c" "$d"
find_array
check "RAID 1 isn't expanded" refused RAID-5 "$md" md-expand "${raid[1]}"
mdadm --wait "$md" || :
check "stop this RAID 1" op "$md" md-stop

# LVM.  f and g have a partition for it, h is used whole.
vg=disks2vg$$
new_disk f 1G; f=$disk
new_disk g 1G; g=$disk
new_disk h 1G; h=$disk
lvm=E6D6D379-F507-44C2-A23C-238F2A3DF928
for l in "$f" "$g"; do
    check "partition table for LVM" op "$l" table gpt
    check "partition for LVM" op "$l" partition 0 1073741824 $lvm "LVM2: a name that is much too long for this table" "" ""
done
group() {       # vgs-field value [group]
    [ "$(vgs --noheadings --units b --nosuffix -o "$1" "${3:-$vg}" | tr -d ' ')" = "$2" ]
}
volume() {      # lvs-field value volume
    [ "$(lvs --noheadings -o "$1" "$vg/$3" | tr -d ' ')" = "$2" ]
}
blank() { local found; found=$(wipefs "$1") && [ -z "$found" ]; }   # blkid tells of the partition table too
check "group with a bad name is refused" refused name "${f}p1" vg-create -ff "${f}p1"
check "disk with partitions is not used for LVM" refused partitions "$f" vg-create "$vg" "$f"
check "create a volume group" op "${f}p1" vg-create "$vg" "${f}p1" "${g}p1"
check "it has 2 devices" group pv_count 2
check "group is listed" bash -c "disks2-op list | grep '$vg \[Volume Group\]'"
check "a second group with this name is refused" refused already "$h" vg-create "$vg" "$h"
check "disk in a group isn't used for another" refused "volume group" "${f}p1" vg-create "${vg}x" "${f}p1"
check "disk in a group isn't added to an array" refused "volume group" "${f}p1" md-create raid1 x "${f}p1" "$h"
check "partition in a group without volumes is not deleted" refused "volume group" "${f}p1" delete
check "nor formatted" refused "volume group" "${f}p1" format ext4 no
check "its disk doesn't get a new partition table" refused "volume group" "$f" table gpt
lv() { op "$@" >"$work/lv" && cat "$work/lv"; }
check "create a volume with ext4" lv "${f}p1" lv-create data 700000000 ext4 disks2-lv
lv=$(tail -n 1 "$work/lv")
is_ours "$lv" || { echo "FAIL  the volume $lv is not there"; exit 1; }
check "it is ext4" is "$lv" LABEL disks2-lv
check "it is large enough" test "$(blockdev --getsize64 "$lv")" -ge 700000000
check "volume is listed in the group" bash -c "disks2-op list | grep '^    .* $lv '"
check "volume with the same name is refused" refused "" "${f}p1" lv-create data 10000000 "" ""
check "mount the volume" op "$lv" mount
dir=$(findmnt -n -o TARGET "$lv")
dd if=/dev/urandom of="$dir/data" bs=1M count=500 conv=fsync status=none
sum=$(sha256sum <"$dir/data")
check "mounted volume is not deleted" refused mounted "${f}p1" lv-delete data
check "mounted volume is not stopped" refused mounted "${f}p1" lv-stop data
check "its group is not stopped" refused mounted "${f}p1" vg-stop
check "group with volumes is not deleted" refused "logical volumes" "${f}p1" vg-delete
check "disk of the group is not formatted" refused "volume group" "${f}p1" format ext4 no
check "volume is still active" volume lv_active active data
check "add a disk to the group" op "${f}p1" vg-add "$h"
check "group has 3 devices" group pv_count 3
check "remove the disk with the volume, while it is mounted" op "${f}p1" vg-remove
check "group has 2 devices" group pv_count 2
check "removed device is blank" blank "${f}p1"
echo 3 >/proc/sys/vm/drop_caches
check "the volume kept its data" test "$(sha256sum <"$dir/data")" = "$sum"
check "partition is deleted then" op "${f}p1" delete
check "create a large volume" op "$h" lv-create big 900000000 "" ""
check "device without room elsewhere is not removed" refused "free space" "$h" vg-remove
check "unmount the volume" op "$lv" unmount
check "stop the volume" op "$h" lv-stop data
check "it is stopped" volume lv_active "" data
check "stopped volume is listed" bash -c "disks2-op list | grep 'Volume.* - 7[0-9]*$'"
check "rename the stopped volume" op "$h" lv-rename data data2
check "start the volume" op "$h" lv-start data2
check "it is active" volume lv_active active data2
check "rename the active volume" op "$h" lv-rename data2 data3
check "volume with a bad name is refused" refused name "$h" lv-rename data3 "a b"
check "rename the group" op "$h" vg-rename "${vg}n"
vg=${vg}n
check "stop the group" op "$h" vg-stop
check "nothing is active" bash -c "! lvs --noheadings -o lv_active '$vg' | grep -q active"
check "disk of the stopped group is not formatted" refused "volume group" "$h" format ext4 no
check "start the group" op "$h" vg-start
check "all is active" test "$(lvs --noheadings -o lv_active "$vg" | grep -c active)" = 2
check "file system is still there" is "/dev/$vg/data3" LABEL disks2-lv
check "delete the large volume" op "$h" lv-delete big
lvcreate -y -s -n snap -L 50M "$vg/data3" >/dev/null || { echo "FAIL  can't make a snapshot"; failed=1; }
sleep 2
check "volume with a snapshot is not deleted" refused snapshots "$h" lv-delete data3
check "delete the snapshot" op "$h" lv-delete snap
check "create an encrypted volume" lv "$h" lv-create secret 100000000 ext4 disks2-secret disks2-test-passphrase
clear=$(tail -n 1 "$work/lv")
is_ours "$clear" || { echo "FAIL  the unlocked volume $clear is not there"; exit 1; }
check "it is LUKS" is "/dev/$vg/secret" TYPE crypto_LUKS
check "its content is listed" bash -c "disks2-op list | grep '^      .* $clear '"
check "unlocked volume is not deleted" refused unlocked "$h" lv-delete secret
check "lock it" op "$(readlink -f "/dev/$vg/secret")" lock
check "delete the locked volume" op "$h" lv-delete secret

# A group with a missing disk: nothing may be lost, and it comes back.
check "volume on both disks" op "$h" lv-create both 1100000000 "" ""
check "stop the group for the missing disk" op "$h" vg-stop
losetup -d "$g"
udevadm settle
for i in {1..20}; do [ -e "${g}p1" ] || break; sleep 0.5; done
sleep 3
check "group with a missing disk is listed" bash -c "disks2-op list | grep '$vg'"
check "volume with a missing part is not started" refused "" "$h" lv-start both
check "no disk is removed from it" refused missing "$h" vg-remove
check "all volumes are still there" test "$(lvs --noheadings -o lv_name "$vg" | wc -l)" = 2
losetup -P "$g" "$work/g.img"
udevadm settle
sleep 3
check "group is complete again" group vg_missing_pv_count 0
check "start the group again" op "$h" vg-start
check "the data is still there" is "/dev/$vg/data3" LABEL disks2-lv
check "delete one volume" op "$h" lv-delete both
check "delete the other" op "$h" lv-delete data3
check "delete the group" op "$h" vg-delete
check "group is gone" fails vgs "$vg"
check "its disk is blank" blank "$h"
check "disk is shown as unused" bash -c "disks2-op list | grep -F ' $h ' | grep -q Unknown"
check "its partition can be deleted" op "${g}p1" delete

# Disks that are in use in other ways
check "partition to be mounted" op "$f" partition 0 500000000 $linux "" ext4 inuse
check "mount it" op "${f}p1" mount
check "mounted partition is not used for LVM" refused mounted "${f}p1" vg-create "$vg" "${f}p1"
check "mounted partition is not used for RAID" refused mounted "${f}p1" md-create raid1 x "${f}p1" "$h"
check "unmount it" op "${f}p1" unmount
if [ -n "${DISKS2_ZFS_DISK:-}" ]; then
    z=$DISKS2_ZFS_DISK
    # It was there before this udevd, which knows nothing of it yet
    udevadm trigger --settle "$z"
    sleep 2
    check "disk of a ZFS pool is listed" bash -c "disks2-op list | grep -F ' $z '"
    check "disk of a ZFS pool is not used for LVM" refused "busy\|in use" "$z" vg-create "$vg" "$z"
    check "disk of a ZFS pool is not used for RAID" refused "busy\|in use" "$z" md-create raid1 x "$z" "$h"
    check "disk of a ZFS pool is not formatted" refused "busy\|in use" "$z" format ext4 no
    check "it still has the pool" is "$z" TYPE zfs_member
fi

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
