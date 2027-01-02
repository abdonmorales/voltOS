#!/bin/bash
#
# Boot the OpenSun OS ISO in QEMU and check that it reaches the graphical
# OpenSun live session.  Optionally run the unattended installer and boot
# the installed system through ZFSBootMenu.
#
# The architecture follows the ISO's name (opensun-os-*-aarch64.iso: AArch64,
# QEMU's "virt" machine with AAVMF; otherwise x86_64) or SMOKE_ARCH.  On
# AArch64 only the UEFI modes (live-uefi, install-gui,
# install) exist.
#
#   tools/smoke-qemu.sh live-bios  <iso>   SeaBIOS, live desktop
#   tools/smoke-qemu.sh live-uefi  <iso>   OVMF, live desktop
#   tools/smoke-qemu.sh install-gui <iso>  OVMF, install with the graphical
#                                          installer (test mode), then boot it
#   tools/smoke-qemu.sh install    <iso>   OVMF, install to a ZFS disk,
#                                          then boot it via ZFSBootMenu
#                                          (SMOKE_SECBOOT=1: then enrol keys
#                                          with voltos-secureboot and boot
#                                          again with Secure Boot enforced)
#
# Environment: SMOKE_TIMEOUT (seconds per boot, default 900 - QEMU without
# KVM is slow), SMOKE_STALL (seconds without console output after which a
# boot counts as hung, default 2700), SMOKE_SCREENSHOT (save a PNG of the desktop here), KVM=0/1,
# SMOKE_REPO=<dir> (install: the signed repository the ISO was built from;
# the installed system must have [opensun] enabled and fetch and verify
# updates from it, standing in for the published repository),
# SMOKE_GPU (AArch64 display device: virtio-gpu-pci, the default, or ramfb,
# a firmware-only framebuffer),
# SMOKE_GNOME2=1 (install, with SMOKE_REPO: then log in to the installed
# OpenSun desktop (GNOME 2.32), check its programs, and restart and power off
# the machine from its shutdown dialog),
# SMOKE_EXTRAS=science,engineering (install, with SMOKE_REPO: also choose
# those tools in the installer, and check that they work),
# SMOKE_FILESYSTEM=hfsplus (install; for the experimental HFS+ ISO, built
# with VOLTOS_FLAVOR=hfsplus: install to HFS+ and boot through systemd-boot,
# then check that / is a read-write HFS+ file system),
# SMOKE_UPGRADE=1 (install, with SMOKE_REPO and an earlier release's ISO:
# then update the installed system with pacman -Syu, OpenSun OS's packages from
# SMOKE_REPO, and check that it boots again; SMOKE_UPGRADE_WAIT: seconds the
# update may take, default 2400),
# SMOKE_CONVERT=1 (with SMOKE_UPGRADE, from a release of VoltOS, before 1.0:
# also check that opensun-convert turns the installation into OpenSun OS: the
# packages, the repository, the boot entry, and MATE; =login: and log in),
# SMOKE_ROLLBACK=1 (install, with SMOKE_REPO: then update the installed system,
# boot it, and roll it back to the snapshot taken before the update).
#
set -euo pipefail

mode=${1:?mode}
iso=${2:?iso}
timeout=${SMOKE_TIMEOUT:-900}
tmp=$(mktemp -d)
pids=()
cleanup()
{
	for p in "${pids[@]}"; do kill "$p" 2>/dev/null || true; done
	rm -rf "$tmp"
}
trap cleanup EXIT

arch=${SMOKE_ARCH:-}
if [ -z "$arch" ]; then
	case "$iso" in *-aarch64.iso) arch=aarch64 ;; *) arch=x86_64 ;; esac
fi
# The serial port the live and installed systems report on.
case $arch in
x86_64) console=ttyS0 ;;
aarch64) console=ttyAMA0 ;;
*) echo "smoke-qemu.sh: unknown architecture $arch" >&2; exit 1 ;;
esac

# KVM only runs guests of the host's own architecture.
accel=tcg
if [ "${KVM:-auto}" != 0 ] && [ -w /dev/kvm ] && [ "$(uname -m)" = "$arch" ]; then
	accel=kvm
fi
echo "smoke-qemu.sh: $arch guest, accel=$accel"

ovmf_code=
ovmf_vars=
ovmf_secboot=
if [ "$arch" = aarch64 ]; then
	# AAVMF: Arch's edk2-aarch64, Debian/Ubuntu's qemu-efi-aarch64.
	for c in /usr/share/edk2/aarch64/QEMU_CODE.fd /usr/share/edk2/aarch64/QEMU_EFI.fd \
	    /usr/share/AAVMF/AAVMF_CODE.fd; do
		[ -f "$c" ] && { ovmf_code=$c; break; }
	done
	for v in /usr/share/edk2/aarch64/QEMU_VARS.fd /usr/share/AAVMF/AAVMF_VARS.fd; do
		[ -f "$v" ] && { ovmf_vars=$v; break; }
	done
	# Secure Boot capable (Debian/Ubuntu); with the empty variable store
	# above it starts in Setup Mode.
	for c in /usr/share/AAVMF/AAVMF_CODE.secboot.fd /usr/share/edk2/aarch64/QEMU_CODE.secboot.fd; do
		[ -f "$c" ] && { ovmf_secboot=$c; break; }
	done
fi
for c in /usr/share/edk2/x64/OVMF_CODE.secboot.4m.fd \
    /usr/share/OVMF/OVMF_CODE_4M.secboot.fd; do
	[ "$arch" = x86_64 ] && [ -f "$c" ] && { ovmf_secboot=$c; break; }
done
for c in /usr/share/edk2/x64/OVMF_CODE.4m.fd /usr/share/OVMF/OVMF_CODE_4M.fd \
    /usr/share/edk2-ovmf/x64/OVMF_CODE.fd; do
	[ "$arch" = x86_64 ] && [ -f "$c" ] && { ovmf_code=$c; break; }
done
for v in /usr/share/edk2/x64/OVMF_VARS.4m.fd /usr/share/OVMF/OVMF_VARS_4M.fd \
    /usr/share/edk2-ovmf/x64/OVMF_VARS.fd; do
	[ "$arch" = x86_64 ] && [ -f "$v" ] && { ovmf_vars=$v; break; }
done

# qemu_boot <log> <extra args...>: start QEMU in the background with a
# serial log and a monitor socket for screenshots.
qemu_boot()
{
	local log=$1
	shift
	rm -f "$tmp/qga"
	local machine
	if [ "$arch" = aarch64 ]; then
		# virt has no legacy devices: a USB keyboard and tablet, a
		# virtio NIC, and either a virtio GPU or ramfb (a plain
		# firmware framebuffer, the display without a kernel driver).
		# Under TCG a fixed, common CPU model rather than "max": QEMU
		# 8.2's emulation of newer instructions "max" offers (FEAT_MOPS,
		# which the kernel's memset uses) corrupts memory, and the kernel
		# crashed loading the ZFS module.  SMOKE_CPU overrides.
		machine=(qemu-system-aarch64 -machine virt -cpu "${SMOKE_CPU:-neoverse-n1}"
		    -device "${SMOKE_GPU:-virtio-gpu-pci}"
		    -device qemu-xhci -device usb-kbd -device usb-tablet
		    -nic user,model=virtio-net-pci)
		[ "$accel" = kvm ] && [ -z "${SMOKE_CPU:-}" ] && machine[4]=host
	else
		machine=(qemu-system-x86_64 -machine q35 -cpu max -vga std)
	fi
	"${machine[@]}" -accel "$accel" -smp 4 -m 4G \
	    -display none -monitor "unix:$tmp/mon,server,nowait" \
	    -device virtio-serial \
	    -chardev "socket,path=$tmp/qga,server=on,wait=off,id=qga0" \
	    -device virtserialport,chardev=qga0,name=org.qemu.guest_agent.0 \
	    -serial "file:$log" -no-reboot "$@" >"$tmp/qemu.out" 2>&1 &
	pids+=($!)
}

# wait_qemu_exit <seconds>: wait for the guest to power off and QEMU to
# exit; stop QEMU (and say so) if it has not by then, so a guest that hangs
# while shutting down cannot stall the test until the CI job's time limit.
wait_qemu_exit()
{
	local i=0 pid=${pids[-1]}
	echo "smoke-qemu.sh: $(date -u +%T) waiting for the guest to power off"
	while kill -0 "$pid" 2>/dev/null; do
		if [ "$i" -ge "$1" ]; then
			echo "smoke-qemu.sh: guest still running after $1 s; stopping QEMU" >&2
			kill "$pid" 2>/dev/null || true
			sleep 5
			break
		fi
		sleep 5
		i=$((i + 5))
	done
	wait "$pid" 2>/dev/null || true
}

# wait_for <log> <regex> <seconds>
wait_for()
{
	local i=0 size=-1 now quiet=0 stalled=
	while [ "$i" -lt "$3" ]; do
		if grep -aqE "$2" "$1" 2>/dev/null; then
			echo "smoke-qemu.sh: $(date -u +%T) saw /$2/"
			return 0
		fi
		kill -0 "${pids[-1]}" 2>/dev/null || break
		# A guest that hangs writes nothing more: stop early enough to
		# report where it hung, before CI's own limit ends the step
		# without a word.
		now=$(stat -c %s "$1" 2>/dev/null || echo 0)
		if [ "$now" = "$size" ]; then quiet=$((quiet + 1)); else size=$now quiet=0; fi
		if [ "$quiet" -ge "${SMOKE_STALL:-2700}" ]; then
			stalled=1
			break
		fi
		sleep 1
		i=$((i + 1))
	done
	if kill -0 "${pids[-1]}" 2>/dev/null; then
		if [ -n "$stalled" ]; then
			echo "smoke-qemu.sh: no console output for $quiet s while waiting for /$2/: the guest seems hung" >&2
		else
			echo "smoke-qemu.sh: timed out waiting for /$2/" >&2
		fi
		# Where the processors are, twice: the same place both times
		# is a halted or stuck guest.
		for i in 1 2; do
			printf 'info status\ninfo cpus\ninfo registers -a\n' |
			    timeout 10 socat - "UNIX-CONNECT:$tmp/mon" 2>/dev/null |
			    grep -aE 'VM status|CPU ?#|PC=|RIP=|PSTATE' >&2 || true
			sleep 3
		done
		screenshot hung || true
	else
		echo "smoke-qemu.sh: QEMU exited before /$2/ appeared:" >&2
		cat "$tmp/qemu.out" >&2 || true
	fi
	tail -n 200 "$1" >&2 2>/dev/null || true
	return 1
}

# guest_sh <command>: run a shell command in the guest through the QEMU
# guest agent and print its output (empty if the agent is not up yet).
guest_sh()
{
	python3 -I - "$tmp/qga" "$1" "${SMOKE_GUEST_WAIT:-60}" <<'PY' 2>/dev/null || true
import base64, json, socket, sys, time
sock, cmd, wait = sys.argv[1], sys.argv[2], int(sys.argv[3])
def call(f, req):
    f.write(json.dumps(req) + "\n"); f.flush()
    while True:
        r = json.loads(f.readline())
        if "return" in r or "error" in r:
            return r
s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(sock)
f = s.makefile("rw")
call(f, {"execute": "guest-sync", "arguments": {"id": 7}})
pid = call(f, {"execute": "guest-exec", "arguments": {"path": "/bin/sh",
      "arg": ["-c", cmd], "capture-output": True}})["return"]["pid"]
for _ in range(wait):
    st = call(f, {"execute": "guest-exec-status", "arguments": {"pid": pid}})["return"]
    if st.get("exited"):
        sys.stdout.write(base64.b64decode(st.get("out-data", "")).decode())
        break
    time.sleep(1)
PY
}

# wait_greeter <seconds>: wait until the display manager shows its login
# screen, i.e. a greeter-class session exists in logind (LightDM's greeter
# runs as the lightdm user, GDM's as gdm).
wait_greeter()
{
	local i=0 out
	while [ "$i" -lt "$1" ]; do
		out=$(guest_sh 'for s in $(loginctl list-sessions --no-legend | awk "{print \$1}"); do loginctl show-session "$s" -p Class -p Name -p Type | tr "\n" " "; echo; done')
		if grep -q 'Class=greeter' <<<"$out"; then
			echo "smoke-qemu.sh: login screen is up ($out)"
			return 0
		fi
		sleep 5
		i=$((i + 5))
	done
	echo "smoke-qemu.sh: no greeter session after $1 s" >&2
	echo "last logind sessions: $out" >&2
	guest_sh 'findmnt -no FSTYPE,OPTIONS /; systemctl --failed --no-legend; journalctl -b -p warning --no-pager | tail -n 60; dmesg | grep -i "hfsplus\|journal:\|EXT4\|I/O error" | tail -n 30' >&2 || :
	tail -n 60 "$tmp/boot.log" "$tmp/boot2.log" >&2 2>/dev/null || :
	return 1
}

# screenshot [suffix]: save the screen to $SMOKE_SCREENSHOT (with -suffix
# inserted before the extension when given).
screenshot()
{
	local out
	[ -n "${SMOKE_SCREENSHOT:-}" ] || return 0
	out=$SMOKE_SCREENSHOT
	[ -n "${1:-}" ] && out="${SMOKE_SCREENSHOT%.*}-$1.${SMOKE_SCREENSHOT##*.}"
	echo "screendump $tmp/shot.ppm" | socat - "UNIX-CONNECT:$tmp/mon" >/dev/null
	sleep 2
	if command -v magick >/dev/null; then
		magick "$tmp/shot.ppm" "$out"
	elif command -v convert >/dev/null; then
		convert "$tmp/shot.ppm" "$out"
	else
		cp "$tmp/shot.ppm" "${out%.*}.ppm"
	fi
	echo "smoke-qemu.sh: screenshot $out"
}

# serve_repo <repo dir>: serve the repository to the guest at
# http://10.0.2.2:8089 (QEMU's user network) until stop_repo, standing in
# for the published [opensun] repository.
serve_repo()
{
	python3 -m http.server 8089 --bind 127.0.0.1 --directory "$1" \
	    >"$tmp/http-install.log" 2>&1 &
	repo_http=$!
	pids+=("$repo_http")
	sleep 2
}

stop_repo()
{
	[ -z "${repo_http:-}" ] || kill "$repo_http" 2>/dev/null || true
	repo_http=
}

# check_printing: printing and Bluetooth are set up on the installed system:
# CUPS (started by its socket), Avahi and BlueZ enabled, CUPS answers, and
# Gutenprint's drivers are there.
check_printing()
{
	local out
	out=$(guest_sh '
		systemctl is-enabled cups.socket avahi-daemon.socket bluetooth.service | tr "\n" " "; echo
		lpstat -r
		lpinfo -m 2>/dev/null | grep -q gutenprint && echo gutenprint-drivers
		command -v system-config-printer >/dev/null && echo print-settings
		command -v blueman-manager >/dev/null && echo blueman')
	printf 'smoke-qemu.sh: printing and Bluetooth: %s\n' "$(echo $out)"
	[ "$(echo $out)" = "enabled enabled enabled scheduler is running gutenprint-drivers print-settings blueman" ] || {
		echo "smoke-qemu.sh: printing or Bluetooth is not set up on the installed system" >&2
		exit 1
	}
}

# check_privacy: the installed system reports nothing by itself: Firefox runs
# with telemetry off (check-firefox-policy.py; x86_64 only, Firefox takes too
# long to start in an emulated AArch64 machine), its crash reporter is off in
# login shells, and NetworkManager does not check for connectivity.
check_privacy()
{
	local out want="connectivity b false crash-reports 1 FIREFOX_TELEMETRY_OFF" script
	script=$(base64 -w0 "$(dirname "$0")/check-firefox-policy.py")
	[ "$arch" = x86_64 ] || want="connectivity b false crash-reports 1 firefox-policy"
	out=$(SMOKE_GUEST_WAIT=400 guest_sh "
		echo connectivity \$(busctl get-property org.freedesktop.NetworkManager \
		    /org/freedesktop/NetworkManager org.freedesktop.NetworkManager \
		    ConnectivityCheckEnabled)
		echo crash-reports \$(env -i /bin/sh -lc 'echo \$MOZ_CRASHREPORTER_NO_REPORT')
		if [ \$(uname -m) = x86_64 ]; then
			export HOME=/tmp/check-firefox; mkdir -p \$HOME
			echo $script | base64 -d >/tmp/check-firefox.py
			python3 -I /tmp/check-firefox.py 2>&1
			rm -rf /tmp/check-firefox /tmp/check-firefox.py
		else
			grep -q '\"DisableTelemetry\": true' /etc/firefox/policies/policies.json && echo firefox-policy
		fi")
	printf 'smoke-qemu.sh: telemetry: %s\n' "$(echo $out)"
	[ "$(echo $out)" = "$want" ] || {
		echo "smoke-qemu.sh: telemetry is not off on the installed system" >&2
		exit 1
	}
}

# check_extras <list>: the science and engineering tools the installer
# installed (SMOKE_EXTRAS) work: an LC-3 program assembles and runs, Octave,
# Python's SciPy stack, R, Verilog, the Arm toolchain; and the MATLAB and
# Vivado installers are there with what they need.
check_extras()
{
	local out want=
	out=$(SMOKE_GUEST_WAIT=300 guest_sh '
		cd /tmp
		if pacman -Q opensun-science >/dev/null 2>&1; then
			octave-cli --eval "disp(6*7)" 2>/dev/null | grep -qx 42 && echo octave
			python -c "import numpy, scipy, matplotlib, pandas, sympy, sklearn, jupyterlab" && echo python
			Rscript -e "cat(6*7)" 2>/dev/null | grep -qx 42 && echo r
			[ "$(uname -m)" != x86_64 ] || { voltos-matlab-install --help | grep -q mpm && echo matlab-installer; }
		fi
		if pacman -Q opensun-engineering >/dev/null 2>&1; then
			printf ".ORIG x3000\nLEA R0, MSG\nPUTS\nHALT\nMSG .STRINGZ \"LC3 OK\"\n.END\n" >t.asm
			lc3-assembler t.asm >/dev/null && printf "run\nquit\n" |
			    timeout 30 lc3-simulator t.obj | grep -q "LC3 OK" && echo lc3
			printf "module t; initial begin \$display(\"verilog ok\"); \$finish; end endmodule\n" >t.v
			iverilog -o t.vvp t.v && vvp t.vvp | grep -q "verilog ok" && echo verilog
			if [ "$(uname -m)" = x86_64 ]; then
				[ -x /usr/bin/lc3tools ] && echo lc3tools-gui
				printf "int main(void){return 0;}\n" >t.c
				arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb --specs=nosys.specs t.c -o t.elf && echo arm-gcc
				# Loaded by name, as Vivado does (ldconfig lists it under
				# libncursesw.so.5, its soname).
				python -c "import ctypes; ctypes.CDLL(\"libtinfo.so.5\")" && echo libtinfo5
				udevadm verify /usr/lib/udev/rules.d/70-voltos-fpga-cables.rules >/dev/null 2>&1 && echo cable-rules
			fi
		fi')
	printf 'smoke-qemu.sh: tools: %s\n' "$(echo $out)"
	case ",$1," in
	*,science,*)
		want="octave python r"
		[ "$arch" != x86_64 ] || want="$want matlab-installer" ;;
	esac
	case ",$1," in
	*,engineering,*)
		want="$want lc3 verilog"
		[ "$arch" != x86_64 ] || want="$want lc3tools-gui arm-gcc libtinfo5 cable-rules" ;;
	esac
	[ "$(echo $out)" = "$(echo $want)" ] || {
		echo "smoke-qemu.sh: the installed tools do not work (want: $(echo $want))" >&2
		guest_sh 'grep -E "error|warning" /var/log/voltos-install.log | tail -n 20' >&2
		exit 1
	}
}

# check_doas PREFIX: administrators use doas, not sudo: PREFIX-doas installed,
# sudo gone, doas.conf valid, granting wheel but not the live user.
check_doas()
{
	local out
	out=$(guest_sh "pacman -Qq | grep -qx $1-doas && echo has-$1-doas"'
		# By name: pacman -Q sudo would find the doas package, which provides it.
		pacman -Qq | grep -qx sudo || echo no-sudo
		doas -C /etc/doas.conf && echo conf-valid
		grep -qx "permit persist setenv { EDITOR VISUAL } :wheel" /etc/doas.conf && echo wheel-rule
		grep -q liveuser /etc/doas.conf || echo no-live-rule
		id -nG volt | grep -qw wheel && echo volt-in-wheel')
	printf 'smoke-qemu.sh: doas: %s\n' "$(echo $out)"
	[ "$(echo $out)" = "has-$1-doas no-sudo conf-valid wheel-rule no-live-rule volt-in-wheel" ] || {
		echo "smoke-qemu.sh: the installed system's doas setup is wrong" >&2
		exit 1
	}
}

# check_pool: the pool has the portable format voltos-install gives it (its
# features are all in the zol-0.8 set, and lz4), and is healthy.
check_pool()
{
	local out
	out=$(guest_sh '
		p=$(findmnt -no SOURCE / | cut -d/ -f1)
		echo "compatibility=$(zpool get -H -o value compatibility "$p")"
		echo "compression=$(zfs get -H -o value compression "$(findmnt -no SOURCE /)")"
		zpool get -H -o property,value all "$p" |
		    sed -n "s/^feature@\([^[:space:]]*\)[[:space:]]*\(enabled\|active\)$/\1/p" | sort >/tmp/pool-features
		sed "/^#/d" /usr/share/zfs/compatibility.d/zol-0.8 | sort >/tmp/set-features
		echo "features=$(wc -l </tmp/pool-features)"
		echo "extra=$(comm -23 /tmp/pool-features /tmp/set-features | tr "\n" " ")"
		echo "health=$(zpool get -H -o value health "$p")"
		echo "ratio=$(zfs get -H -o value compressratio "$(findmnt -no SOURCE /)") used=$(zfs get -H -o value used "$(findmnt -no SOURCE /)")"')
	printf '%s\n' "$out" | sed 's/^/smoke-qemu.sh: pool: /'
	if grep -qx 'compatibility=zol-0.8' <<<"$out" &&
	    grep -qx 'compression=lz4' <<<"$out" &&
	    grep -q '^features=[1-9]' <<<"$out" &&
	    grep -q '^extra=$' <<<"$out" &&
	    grep -qx 'health=ONLINE' <<<"$out"; then
		return 0
	fi
	echo "smoke-qemu.sh: the pool does not have the portable format, or is not healthy" >&2
	exit 1
}

# check_rollback <repo dir>: update the installed system and boot it, then go
# back to the snapshot pacman's hook took before the update: a clone of it,
# promoted and made the default as ZFSBootMenu does it, is booted by
# ZFSBootMenu.  The kernel and the ZFS module are reinstalled as part of the
# update, as this build's own packages leave little else to update: so the
# initramfs and the module are built again, and the hook has run.
check_rollback()
{
	local out reinstall
	guest_sh '
		zfs list -H -t snapshot -o name | sort >/var/tmp/smoke-snapshots
		echo before >/etc/smoke-rollback; sync' >/dev/null
	# shellcheck disable=SC2016
	reinstall='pacman -S --noconfirm linux-lts zfs-dkms >>/tmp/upgrade.log 2>&1 || echo "rc-reinstall=$?"'
	check_upgrade "$1"
	out=$(guest_sh '
		set -e
		grep -q "reinstalled linux-lts " /var/log/pacman.log && echo updated
		ds=$(findmnt -no SOURCE /)
		snap=$(zfs list -H -t snapshot -o name -s creation "$ds" | grep "@pacman-" |
		    grep -vxFf /var/tmp/smoke-snapshots | head -n 1)
		[ -n "$snap" ]
		new=${ds%/*}/rolledback
		zfs clone -o canmount=noauto -o mountpoint=/ "$snap" "$new"
		zfs promote "$new"
		zpool set bootfs="$new" "${ds%%/*}"
		echo after >/etc/smoke-rollback
		echo "ROLLBACK_SET $snap"' 2>&1)
	printf '%s\n' "$out" | sed 's/^/smoke-qemu.sh: rollback: /'
	case $out in
	updated*ROLLBACK_SET*@pacman-*) ;;
	*) echo "smoke-qemu.sh: could not update and set up the rollback" >&2; exit 1 ;;
	esac
	guest_sh 'systemctl poweroff' >/dev/null
	wait_qemu_exit 900
	# shellcheck disable=SC2086
	qemu_boot "$tmp/rollback.log" $uefi \
	    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
	wait_for "$tmp/rollback.log" "$INSTALLED_RE" "$timeout"
	wait_greeter "$timeout"
	out=$(guest_sh '
		findmnt -no SOURCE /
		grep -q "reinstalled linux-lts " /var/log/pacman.log && echo still-updated
		cat /etc/smoke-rollback')
	printf '%s\n' "$out" | sed 's/^/smoke-qemu.sh: rolled back: /'
	case $out in
	*still-updated*) echo "smoke-qemu.sh: the update is still there after the rollback" >&2; exit 1 ;;
	*/ROOT/rolledback*before) echo "smoke-qemu.sh: the rolled-back system boots" ;;
	*) echo "smoke-qemu.sh: the system was not rolled back" >&2; exit 1 ;;
	esac
}

# check_updates <repo dir> PREFIX: the installed system has the [PREFIX] repository
# and the OpenSun OS key, and pacman downloads and verifies the signed database
# and a package from <repo dir> (served to the guest over QEMU's user
# network, as the published repository would be).
check_updates()
{
	local out http
	python3 -m http.server 8089 --bind 127.0.0.1 --directory "$1" \
	    >"$tmp/http.log" 2>&1 &
	http=$!
	sleep 2
	out=$(guest_sh "p=$2"'
		set -e
		grep -A3 "^\[$p\]" /etc/pacman.conf
		pacman-key --list-keys "VoltOS Package Signing Key" >/dev/null
		printf "[options]\nArchitecture = auto\n[$p]\nSigLevel = Required DatabaseRequired\nServer = http://10.0.2.2:8089\n" >/tmp/repo-test.conf
		mkdir -p /tmp/repo-test/cache
		pacman --config /tmp/repo-test.conf --dbpath /tmp/repo-test -Sy >/dev/null
		f=$(pacman --config /tmp/repo-test.conf --dbpath /tmp/repo-test --cachedir /tmp/repo-test/cache -Sddp "$p-branding")
		curl -fsS -o /tmp/repo-test/p "$f"
		curl -fsS -o /tmp/repo-test/p.sig "$f.sig"
		pacman-key --verify /tmp/repo-test/p.sig /tmp/repo-test/p 2>&1 | tail -n 1
		echo UPDATES_OK' 2>&1)
	kill "$http" 2>/dev/null || true
	printf '%s\n' "$out"
	case $out in
	*"[$2]"*UPDATES_OK*) echo "smoke-qemu.sh: [$2] updates verify on the installed system" ;;
	*)
		echo "smoke-qemu.sh: the installed system cannot verify [$2] updates" >&2
		cat "$tmp/http.log" >&2
		exit 1
		;;
	esac
}

# check_live_desktop: the live session is OpenSun, the only desktop on the
# medium, with its panel, window manager and desktop running, programs that
# show notifications and ask for passwords, and no screen lock or sleep.
check_live_desktop()
{
	local out i
	# The guest agent can still be starting when the desktop reports ready.
	for i in $(seq 1 6); do
		out=$(guest_sh 'ls /usr/share/xsessions; pacman -Qq | grep -E "^(mate-|caja|marco$|gnome-flashback)"')
		[ -z "$out" ] || break
		sleep 10
	done
	printf 'smoke-qemu.sh: sessions: %s\n' "$(echo $out)"
	# The desktop waits for this service: it must not wait for anything.
	i=$(guest_sh 't() { systemctl show -P ExecMain$1TimestampMonotonic voltos-live-setup.service; }; echo $((($(t Exit) - $(t Start)) / 1000000))')
	echo "smoke-qemu.sh: the live user was set up in $i s"
	[ "${i:-999}" -lt 90 ] || {
		echo "smoke-qemu.sh: voltos-live-setup.service delays the live desktop" >&2
		exit 1
	}
	[ "$(echo $out)" = gnome2.desktop ] || {
		echo "smoke-qemu.sh: OpenSun is not the only desktop on the medium" >&2
		exit 1
	}
	# The session is up before all its programs are.
	for i in $(seq 1 30); do
		out=$(guest_sh '
			for d in gnome-session gnome-settings-daemon metacity gnome-panel nautilus \
			    notification-daemon polkit-gnome-authentication-agent-1; do
				pgrep -u liveuser -f "^([^ ]*/)?$d( |$)" >/dev/null && echo "$d"
			done
			for k in gnome-screensaver/lock_enabled gnome-screensaver/idle_activation_enabled \
			    gnome-power-manager/timeout/sleep_display_ac gnome-power-manager/timeout/sleep_computer_ac; do
				runuser -u liveuser -- gconftool-2 --direct \
				    --config-source xml:readonly:/home/liveuser/.gconf --get "/apps/$k" 2>/dev/null
			done')
		[ "$(echo $out)" = "gnome-session gnome-settings-daemon metacity gnome-panel nautilus notification-daemon polkit-gnome-authentication-agent-1 false false 0 0" ] && break
		sleep 5
	done
	printf 'smoke-qemu.sh: live OpenSun session: %s\n' "$(echo $out)"
	[ "$(echo $out)" = "gnome-session gnome-settings-daemon metacity gnome-panel nautilus notification-daemon polkit-gnome-authentication-agent-1 false false 0 0" ] || {
		echo "smoke-qemu.sh: something is missing from the live OpenSun session" >&2
		guest_sh 'ps -u liveuser -o args; tail -n 40 /home/liveuser/.xsession-errors' >&2
		screenshot
		exit 1
	}
}

# app_screenshots: open the graphical installer, Disk Utility (GTK 2)
# and the file manager (Nautilus) in the live session, one after another,
# and photograph each to check the Nimbus styling.  Nautilus goes last because
# its window belongs to the desktop's Nautilus process and is not easily closed.
# Each app's output goes to /tmp/smoke-<app>.log in the guest and is shown
# when the app is not running.  Best effort: never fails the test.
app_screenshots()
{
	local env='runuser -u liveuser -- env DISPLAY=:0 XAUTHORITY=/home/liveuser/.Xauthority XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus'
	local app shot
	[ -n "${SMOKE_SCREENSHOT:-}" ] || return 0
	for app in gui-install:installer palimpsest:disks \
	    "nautilus --no-desktop /home/liveuser":files; do
		shot=${app##*:}
		app=${app%:*}
		guest_sh "$env setsid $app >/tmp/smoke-$shot.log 2>&1 &"
		sleep "${SMOKE_APP_WAIT:-25}"
		screenshot "$shot"
		# -x: match the process name, not this command line.
		if [ -z "$(guest_sh "pgrep -x '${app%% *}'")" ]; then
			echo "smoke-qemu.sh: $app is not running; its output:"
			guest_sh "cat /tmp/smoke-$shot.log"
		fi
		[ "$shot" = files ] || guest_sh "pkill -x '${app%% *}'" >/dev/null
	done
}

# gnome2_session: wait for volt's GNOME 2.32 session (LightDM autologin),
# and set g2env to the environment its programs need (display, X
# authority, session bus), taken from gnome-session itself.
gnome2_session()
{
	local i=0 pid
	while [ "$i" -lt 300 ]; do
		pid=$(guest_sh 'pgrep -u volt -x gnome-session | head -n 1')
		if [ -n "$pid" ] && [ -n "$(guest_sh 'pgrep -u volt -x gnome-panel')" ]; then
			g2env=$(guest_sh "tr '\\0' '\\n' </proc/$pid/environ | grep -E '^(DISPLAY|XAUTHORITY|DBUS_SESSION_BUS_ADDRESS|XDG_CURRENT_DESKTOP|XDG_DATA_DIRS|XDG_CONFIG_DIRS)=' | tr '\\n' ' '")
			echo "smoke-qemu.sh: GNOME 2.32 session up: $g2env"
			return 0
		fi
		sleep 5
		i=$((i + 5))
	done
	echo "smoke-qemu.sh: no GNOME 2.32 session" >&2
	guest_sh 'journalctl -b -u lightdm --no-pager | tail -n 40; tail -n 40 /home/volt/.xsession-errors' >&2
	return 1
}

# gnome2_shutdown_dialog: ask volt's session manager for its shutdown
# dialog (the panel's System > Shut Down; Shutdown is gnome-session's D-Bus
# method for it), and screenshot it.
gnome2_shutdown_dialog()
{
	guest_sh "runuser -u volt -- env $g2env dbus-send --session --type=method_call --dest=org.gnome.SessionManager /org/gnome/SessionManager org.gnome.SessionManager.Shutdown" >/dev/null
	sleep 10
	screenshot "$1"
}

# check_gnome2_installed: the installed system has OpenSun, without MATE or
# GNOME Flashback, and it is LightDM's default session.
check_gnome2_installed()
{
	local out
	out=$(guest_sh '
		pacman -Q opensun-gnome2 >/dev/null && echo opensun-gnome2
		pacman -Qq | grep -qE "^(mate-|caja|marco$|gnome-flashback)" || echo no-mate
		cat /usr/share/lightdm/lightdm.conf.d/*.conf /etc/lightdm/lightdm.conf.d/*.conf 2>/dev/null |
		    grep "^user-session=" | tail -n 1')
	printf 'smoke-qemu.sh: GNOME 2 installation: %s\n' "$(echo $out)"
	[ "$(echo $out)" = "opensun-gnome2 no-mate user-session=gnome2" ] || {
		echo "smoke-qemu.sh: OpenSun is not the installed system's desktop" >&2
		exit 1
	}
}

# check_gnome2: log volt in to the installed OpenSun desktop
# (LightDM's default session: autologin names no session), check its
# defaults, and restart and power off from its shutdown dialog:
# gnome-session asks systemd-logind (OpenSun OS's patch; GNOME 2 used
# ConsoleKit).  The machine must restart, then power off.
check_gnome2()
{
	local out log
	check_gnome2_installed
	out=$(SMOKE_GUEST_WAIT=600 guest_sh '
		pacman -S --noconfirm --needed xdotool xorg-xprop >/tmp/xdotool.log 2>&1
		echo "rc=$?"')
	grep -q '^rc=0$' <<<"$out" || {
		echo "smoke-qemu.sh: installing xdotool and xprop failed" >&2
		guest_sh 'tail -n 20 /tmp/xdotool.log' >&2
		exit 1
	}
	guest_sh '
		groupadd -rf autologin
		gpasswd -a volt autologin >/dev/null
		mkdir -p /etc/lightdm/lightdm.conf.d
		printf "[Seat:*]\nautologin-user=volt\n" >/etc/lightdm/lightdm.conf.d/99-smoke-gnome2.conf
		systemctl restart lightdm' >/dev/null
	gnome2_session || exit 1
	sleep 20
	screenshot gnome2

	# Exercise the account service and a writable cloud drive in the user's
	# actual session, including systemd notification, FUSE and writeback.
	local accounts_check
	accounts_check=$(base64 -w0 "$(dirname "$0")/check-online-accounts.sh")
	out=$(SMOKE_GUEST_WAIT=240 guest_sh "echo $accounts_check | base64 -d |
	    runuser -u volt -- env $g2env XDG_RUNTIME_DIR=/run/user/\$(id -u volt) bash 2>&1")
	grep -qx ONLINE_ACCOUNTS_OK <<<"$out" || {
		echo "smoke-qemu.sh: online accounts or cloud drive failed: $out" >&2
		exit 1
	}

	# GNOME 2's applications are the session's defaults (gnome2-session):
	# Nautilus, gedit, Evince, Eye of GNOME and File Roller open their
	# files, MATE's Pluma and terminal are not in the menus,
	# NetworkManager's applet runs in the panel, and so do GNOME 2's volume
	# control, power manager and screensaver, which answers the panel's
	# Lock Screen (gnome-screensaver-command).
	out=$(guest_sh "runuser -u volt -- env $g2env sh -c '
		echo desktop=\$XDG_CURRENT_DESKTOP
		for t in inode/directory text/plain application/pdf image/png application/zip; do
			gio mime \$t | head -n 1 | sed \"s|.*: |\$t=|\"
		done
		grep -qx Hidden=true /usr/share/voltos-gnome2/applications/pluma.desktop && echo pluma-hidden
		[ \"\$(readlink -e /usr/share/icons/nimbus/24x24/places/start-here.png)\" = /usr/share/icons/hicolor/24x24/apps/voltos-logo.png ] && echo menu-logo
		grep -qx Hidden=true /usr/share/voltos-gnome2/applications/mate-terminal.desktop && echo mate-terminal-hidden
		pgrep -u volt -x nm-applet >/dev/null && echo nm-applet
		[ -e /usr/lib/gedit-2/plugins/libspell.so ] && enchant-lsmod-2 -list-dicts | grep -q "^en_US" && echo spell-checker
		n=\$(pgrep -u volt -x nautilus | head -n 1)
		grep -q libnautilus-fileroller.so /proc/\$n/maps && echo fileroller-extension
		grep -q libevince-properties-page.so /proc/\$n/maps && echo evince-extension
		for d in gnome-volume-control-applet gnome-power-manager gnome-screensaver \
		    /usr/lib/notification-daemon-1.0/notification-daemon \
		    /usr/lib/polkit-gnome/polkit-gnome-authentication-agent-1; do
			pgrep -u volt -f \"^(/usr/bin/)?\$d\" >/dev/null && echo \${d##*/}
		done
		pgrep -u volt -f blueman-applet >/dev/null && echo blueman-applet
		pgrep -u volt -f system-config-printer-applet >/dev/null && echo print-applet
		gnome-screensaver-command --query >/dev/null 2>&1 && echo lock-command'")
	printf '%s\n' "$out" | sed 's/^/smoke-qemu.sh: GNOME 2 defaults: /'
	case $(echo $out) in
	"desktop=GNOME2:GNOME inode/directory=nautilus-folder-handler.desktop text/plain=gedit.desktop application/pdf=evince.desktop image/png=eog.desktop application/zip=file-roller.desktop pluma-hidden menu-logo mate-terminal-hidden nm-applet spell-checker fileroller-extension evince-extension gnome-volume-control-applet gnome-power-manager gnome-screensaver notification-daemon polkit-gnome-authentication-agent-1 blueman-applet print-applet lock-command") ;;
	*)
		echo "smoke-qemu.sh: GNOME 2's applications are not the session's defaults" >&2
		exit 1
		;;
	esac
	# gedit 2 and Eye of GNOME 2, opened as from Nautilus.
	guest_sh "runuser -u volt -- env $g2env sh -c 'gio open /usr/lib/os-release; gio open /usr/share/pixmaps/voltos-logo.svg' >/dev/null 2>&1 &" >/dev/null
	sleep 15
	screenshot gnome2-apps
	guest_sh 'pkill -u volt -x gedit; pkill -u volt -x eog' >/dev/null
	sleep 2
	# Help > Contents: the applications open ghelp: addresses.  The help
	# window must be what opens them, and the manuals must be there.
	guest_sh "runuser -u volt -- env $g2env gio open 'ghelp:user-guide?keyboard-skills' >/tmp/smoke-gnome2-help.log 2>&1 &" >/dev/null
	out=$(guest_sh "
		i=0
		while [ \$i -lt 45 ]; do
			w=\$(runuser -u volt -- env $g2env xdotool search --onlyvisible --class gnome-help2 | tail -n 1)
			[ -z \"\$w\" ] || break
			sleep 1
			i=\$((i + 1))
		done
		pgrep -u volt -x gnome-help2 >/dev/null && echo help-window
		runuser -u volt -- env $g2env xprop -id \"\$w\" WM_NAME | grep -q 'Desktop User Guide' && echo user-guide
		for m in eog evince file-roller gcalctool gedit gnome-terminal gnome-system-monitor gnome-search-tool; do
			[ -s /usr/share/gnome/help/\$m/C/\$m.xml ] || echo no-\$m
		done")
	sleep 3
	screenshot gnome2-help
	[ "$(echo $out)" = "help-window user-guide" ] || {
		echo "smoke-qemu.sh: Help > Contents does not open the manuals in GNOME 2.32 (got: $(echo $out)); its output:" >&2
		guest_sh 'cat /tmp/smoke-gnome2-help.log' >&2
		exit 1
	}
	guest_sh 'pkill -u volt -x gnome-help2' >/dev/null
	sleep 2
	# Disk Utility (GTK 2), which should have Metacity's title bar here: a
	# screenshot, and the frame Metacity gave it (left, right, top, bottom;
	# a title bar makes the top the largest).  Never fails the test.
	guest_sh "runuser -u volt -- env $g2env palimpsest --show-drive=/dev/vda >/tmp/smoke-gnome2-disks.log 2>&1 &" >/dev/null
	sleep 15
	screenshot gnome2-disks
	guest_sh "runuser -u volt -- env $g2env sh -c 'xprop -id \$(xdotool search --onlyvisible --class palimpsest | tail -n 1) _NET_WM_NAME _NET_FRAME_EXTENTS _MOTIF_WM_HINTS' 2>&1" |
	    sed 's/^/smoke-qemu.sh: Disk Utility in GNOME 2.32: /'
	[ -n "$(guest_sh 'pgrep -u volt -x palimpsest')" ] || {
		echo "smoke-qemu.sh: Disk Utility is not running in GNOME 2.32; its output:"
		guest_sh 'cat /tmp/smoke-gnome2-disks.log'
	}
	guest_sh 'pkill -u volt -x palimpsest' >/dev/null
	sleep 2

	# Restart: the dialog's Restart button.
	gnome2_shutdown_dialog gnome2-shutdown-dialog
	guest_sh "runuser -u volt -- env $g2env xdotool key alt+r" >/dev/null
	wait_qemu_exit 300
	grep -aq 'reboot: Restarting system' "$tmp/boot.log" || {
		echo "smoke-qemu.sh: GNOME 2.32's Restart did not restart the machine" >&2
		tail -n 60 "$tmp/boot.log" >&2
		exit 1
	}
	echo "smoke-qemu.sh: GNOME 2.32 restarted the machine"

	# Power off: the dialog's own timeout (60 s), whose action is Shut Down.
	log=$tmp/boot-gnome2.log
	# shellcheck disable=SC2086
	qemu_boot "$log" $uefi -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
	wait_for "$log" "$INSTALLED_RE" "$timeout"
	gnome2_session || exit 1
	sleep 20
	gnome2_shutdown_dialog gnome2-shutdown-timeout
	wait_qemu_exit 300
	grep -aq 'reboot: Power down' "$log" || {
		echo "smoke-qemu.sh: GNOME 2.32's Shut Down did not power the machine off" >&2
		tail -n 60 "$log" >&2
		exit 1
	}
	echo "smoke-qemu.sh: GNOME 2.32 powered the machine off"
}

# check_upgrade <repo dir>: upgrade the installed system (installed from an
# earlier release's ISO) with pacman -Syu, OpenSun OS's packages from <repo dir>
# and Arch's from its mirrors, as a user would; then check that the ZFS
# module was built for every kernel, that OpenSun OS's packages are the new
# ones, and that the system boots to the login screen again.
check_upgrade()
{
	local out pkg want have
	serve_repo "$1"
	out=$(SMOKE_GUEST_WAIT=${SMOKE_UPGRADE_WAIT:-2400} guest_sh '
		. /usr/lib/os-release; echo "from=${VERSION_ID:-0.1.0}"
		# The published repository, by its own address: opensun-convert
		# renames only that.
		cat >/usr/local/bin/smoke-xfer <<\XFER
#!/bin/sh
u=$1
case $u in
*/abdonmorales/voltOS/releases/download/repo-*) u=http://10.0.2.2:8089/${u##*/} ;;
esac
# A mirror that does not answer: wait, and ask again (Arch Linux ARM sends each
# request to one of its mirrors).  22: the server says no, as for the
# signatures that Arch does not publish.
for wait in 15 30 60 120 0; do
	curl -fsSL --retry 3 --connect-timeout 30 --speed-limit 1 --speed-time 60 \
	    -C - -o "$2" "$u"
	rc=$?
	case $rc in 0|22) exit "$rc" ;; esac
	sleep "$wait"
done
exit "$rc"
XFER
		chmod 755 /usr/local/bin/smoke-xfer
		sed -i "s|^\[options\]|&\nXferCommand = /usr/local/bin/smoke-xfer %u %o|" /etc/pacman.conf
		pacman -Syu --noconfirm >/tmp/upgrade.log 2>&1
		echo "rc=$?"
		'"${reinstall:-}"'
		tail -n 5 /tmp/upgrade.log
		for m in /usr/lib/modules/*/vmlinuz; do
			d=${m%/vmlinuz}
			if find "$d" -name "zfs.ko*" | grep -q .; then
				echo "zfs-module ${d##*/}"
			else
				echo "no-zfs-module ${d##*/}"
			fi
		done
		pacman -Q opensun-branding opensun-installer zfs-dkms linux-lts
		echo "services $(systemctl is-enabled cups.socket bluetooth.service | tr "\n" " ")"
		echo "upkeep $(systemctl is-enabled systemd-timesyncd.service zfs-scrub-monthly@zroot.timer | tr "\n" " ")"')
	printf '%s\n' "$out"
	grep -q '^rc=0$' <<<"$out" || {
		echo "smoke-qemu.sh: pacman -Syu failed on the installed system" >&2
		guest_sh 'tail -n 60 /tmp/upgrade.log' >&2
		exit 1
	}
	if grep -q '^no-zfs-module' <<<"$out"; then
		echo "smoke-qemu.sh: a kernel has no ZFS module after the upgrade" >&2
		guest_sh 'dkms status; grep -i -A5 dkms /tmp/upgrade.log | tail -n 40' >&2
		exit 1
	fi
	# Printing and Bluetooth come with the update (opensun-desktop).
	grep -q '^services enabled enabled $' <<<"$out" || {
		echo "smoke-qemu.sh: the update did not enable printing and Bluetooth" >&2
		exit 1
	}
	grep -q '^upkeep enabled enabled $' <<<"$out" || {
		echo "smoke-qemu.sh: the update did not enable time sync and the ZFS scrub" >&2
		exit 1
	}
	for pkg in opensun-branding opensun-installer; do
		want=$(cd "$1" && ls "$pkg"-[0-9]*.pkg.tar.zst | sort -V | tail -n 1 |
		    sed "s/^$pkg-//; s/-[^-]*\.pkg\.tar\.zst$//")
		have=$(printf '%s\n' "$out" | sed -n "s/^$pkg //p")
		[ "$have" = "$want" ] || {
			echo "smoke-qemu.sh: $pkg is $have after the upgrade, not $want" >&2
			exit 1
		}
	done

	[ -z "${SMOKE_CONVERT:-}" ] || check_converting
	stop_repo

	# The upgraded system boots: firmware -> ZFSBootMenu -> LightDM.
	guest_sh 'systemctl poweroff' >/dev/null
	wait_qemu_exit 900
	# shellcheck disable=SC2086
	qemu_boot "$tmp/upgraded.log" $uefi \
	    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
	wait_for "$tmp/upgraded.log" "$INSTALLED_RE" "$timeout"
	wait_greeter "$timeout"
	sleep 10
	screenshot upgraded
	out=$(guest_sh '. /usr/lib/os-release; echo "$PRETTY_NAME"; uname -r')
	printf '%s\n' "$out" | sed 's/^/smoke-qemu.sh: upgraded system: /'
	# It reports this tree's OpenSun OS version, not the earlier release's.
	want=$(sed -n 's/^PRETTY_NAME="\(.*\)"$/\1/p' \
	    "$(dirname "$0")/../packages/opensun-branding/os-release")
	grep -qF "$want" <<<"$out" || {
		echo "smoke-qemu.sh: the upgraded system does not report $want, got: ${out:-nothing}" >&2
		exit 1
	}
	check_privacy
}

# check_converting: opensun-convert started by itself after the update, with
# the desktop in use: the old package names go, OpenSun is downloaded, and MATE
# stays the default until the restart.
check_converting()
{
	local out want
	out=$(SMOKE_GUEST_WAIT=$((${SMOKE_UPGRADE_WAIT:-2400} + 60)) guest_sh "max=${SMOKE_UPGRADE_WAIT:-2400}"'
		i=0
		while [ "$i" -lt "$max" ] && { pacman -Q voltos-branding ||
		    systemctl is-active opensun-convert.service | grep "^activ"; } >/dev/null 2>&1; do
			sleep 5; i=$((i + 5))
		done
		journalctl -b -u opensun-convert.service --no-pager -o cat | grep "opensun"
		journalctl -b -u opensun-convert.service --no-pager -o cat | grep -q "OpenSun is downloaded" && echo desktop-downloaded
		pacman -Qq | grep "^voltos-" || echo no-old-packages
		grep -qx "\[opensun\]" /etc/pacman.conf && ! grep -q "^\[voltos\]" /etc/pacman.conf && echo repository-renamed
		grep -qrx "user-session=mate" /etc/lightdm/lightdm.conf.d && echo still-mate
		printf "[Desktop]\nSession=mate\n" >/home/volt/.dmrc
		chown volt: /home/volt/.dmrc
		efibootmgr | grep -q "OpenSun OS (ZFSBootMenu)" && ! efibootmgr | grep -q "VoltOS (" && echo boot-entry-renamed')
	printf '%s\n' "$out" | sed 's/^/smoke-qemu.sh: conversion: /'
	for want in no-old-packages repository-renamed desktop-downloaded still-mate boot-entry-renamed; do
		grep -qx "$want" <<<"$out" || {
			echo "smoke-qemu.sh: the conversion to OpenSun OS did not finish ($want)" >&2
			guest_sh 'efibootmgr; journalctl -b -u opensun-convert.service --no-pager | tail -n 60' >&2
			exit 1
		}
	done
}

# check_converted: after the restart.  Before the login screen, without the
# repository, opensun-convert replaced MATE with OpenSun and removed itself.
check_converted()
{
	local out
	out=$(guest_sh '
		pacman -Q opensun-convert >/dev/null 2>&1 || echo no-helper
		systemctl list-unit-files | grep -q opensun-convert || echo no-units
		pacman -Q opensun-gnome2 >/dev/null && echo opensun-desktop
		pacman -Qq | grep -qE "^(mate-|caja|marco$|gnome-flashback)" || echo no-mate
		grep -qx Session=gnome2 /home/volt/.dmrc && echo session
		doas -C /etc/doas.conf && echo doas-valid
		pacman -Dk >/dev/null && echo dependencies-met')
	printf 'smoke-qemu.sh: converted system: %s\n' "$(echo $out)"
	[ "$(echo $out)" = "no-helper no-units opensun-desktop no-mate session doas-valid dependencies-met" ] || {
		echo "smoke-qemu.sh: the conversion to OpenSun OS is not complete after a restart" >&2
		guest_sh 'journalctl -b -u opensun-convert-boot.service --no-pager | tail -n 40; tail -n 60 /var/log/mate-to-opensun.log' >&2
		exit 1
	}
	check_doas opensun
	check_gnome2_installed
	[ "$SMOKE_CONVERT" = login ] || return 0

	# A session saved as MATE's must start OpenSun.
	guest_sh '
		groupadd -rf autologin
		gpasswd -a volt autologin >/dev/null
		printf "[Seat:*]\nautologin-user=volt\n" >/etc/lightdm/lightdm.conf.d/99-smoke-gnome2.conf
		systemctl poweroff' >/dev/null
	wait_qemu_exit 900
	# shellcheck disable=SC2086
	qemu_boot "$tmp/converted.log" $uefi \
	    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
	wait_for "$tmp/converted.log" "$INSTALLED_RE" "$timeout"
	gnome2_session || exit 1
	sleep 20
	screenshot converted
	echo "smoke-qemu.sh: a VoltOS installation became OpenSun OS"
}

uefi_args()
{
	[ -n "$ovmf_code" ] || { echo "OVMF not found (install edk2-ovmf)" >&2; exit 1; }
	cp "$ovmf_vars" "$tmp/vars.fd"
	if [ "${SMOKE_SECBOOT:-0}" = 1 ]; then
		# Secure Boot capable firmware, no keys enrolled (Setup Mode).
		# The variable store must be SMM-protected for it to work.
		[ -n "$ovmf_secboot" ] || { echo "secure boot OVMF not found" >&2; exit 1; }
		if [ "$arch" = aarch64 ]; then
			# virt keeps the variables in its second flash device;
			# there is no SMM to protect them.
			echo "-drive if=pflash,format=raw,unit=0,readonly=on,file=$ovmf_secboot" \
			     "-drive if=pflash,format=raw,unit=1,file=$tmp/vars.fd"
			return
		fi
		echo "-machine smm=on -global driver=cfi.pflash01,property=secure,value=on" \
		     "-drive if=pflash,format=raw,unit=0,readonly=on,file=$ovmf_secboot" \
		     "-drive if=pflash,format=raw,unit=1,file=$tmp/vars.fd"
		return
	fi
	echo "-drive if=pflash,format=raw,unit=0,readonly=on,file=$ovmf_code" \
	     "-drive if=pflash,format=raw,unit=1,file=$tmp/vars.fd"
}

# cdrom_args: the ISO as a CD-ROM (virt has no IDE bus for -cdrom).
cdrom_args()
{
	if [ "$arch" = aarch64 ]; then
		echo "-device virtio-scsi-pci -device scsi-cd,drive=cd" \
		     "-drive if=none,id=cd,media=cdrom,readonly=on,file=$iso"
	else
		echo "-cdrom $iso"
	fi
}

# uefi_args runs in $(...), where its exit would not stop the script.
if [ "$mode" != live-bios ] && [ -z "$ovmf_code" ]; then
	echo "smoke-qemu.sh: no UEFI firmware for $arch (edk2-ovmf / edk2-aarch64, or ovmf / qemu-efi-aarch64)" >&2
	exit 1
fi

# virt's two flash devices must be the same size: pad a shorter AAVMF
# variable store to the size of the code image.  -L: distributions ship
# these files as symbolic links (Ubuntu's AAVMF_CODE.fd is one).
if [ "$arch" = aarch64 ] && [ -n "$ovmf_code" ]; then
	code_size=$(stat -L -c %s "$ovmf_code")
	if [ "$(stat -L -c %s "$ovmf_vars")" -lt "$code_size" ]; then
		cp -L "$ovmf_vars" "$tmp/aavmf-vars.fd"
		truncate -s "$code_size" "$tmp/aavmf-vars.fd"
		ovmf_vars=$tmp/aavmf-vars.fd
	fi
fi

# The live session reports on the serial port once LightDM has logged the
# live user into OpenSun (voltos-live-ready.service).  The installed system boots
# with a serial console (voltos.autoinstall.serial=1), so systemd's own
# status line shows when its graphical target is reached.
LIVE_RE='VOLTOS_LIVE_READY'
INSTALLED_RE='Reached target .*Graphical Interface'

case "$arch:$mode" in
aarch64:live-bios)
	echo "smoke-qemu.sh: $mode is x86_64 only" >&2
	exit 2
	;;
esac

case "$mode" in
live-bios)
	qemu_boot "$tmp/serial.log" -cdrom "$iso"
	wait_for "$tmp/serial.log" "$LIVE_RE" "$timeout"
	check_live_desktop
	sleep 30
	screenshot
	app_screenshots
	;;
live-uefi)
	# shellcheck disable=SC2046
	qemu_boot "$tmp/serial.log" $(uefi_args) $(cdrom_args)
	wait_for "$tmp/serial.log" "$LIVE_RE" "$timeout"
	check_live_desktop
	sleep 30
	screenshot
	app_screenshots
	;;
install-gui)
	# Mount a volume on the test disk, let gui-install drive its screens
	# through installation, then boot the result and wait for the login screen.
	qemu-img create -f qcow2 "$tmp/disk.qcow2" 20G >/dev/null
	uefi=$(uefi_args)
	# shellcheck disable=SC2086
	qemu_boot "$tmp/serial.log" $uefi $(cdrom_args) \
	    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
	wait_for "$tmp/serial.log" "$LIVE_RE" "$timeout"
	# Simulate a volume the live desktop mounted before the installer started.
	# Partition 3 must disappear when the installer creates its two-partition GPT.
	out=$(guest_sh 'set -e
	    sgdisk -n3:1M:+64M /dev/vda
	    udevadm settle
	    mkfs.ext4 -q /dev/vda3
	    mkdir -p "/mnt/previous volume"
	    mount /dev/vda3 "/mnt/previous volume"
	    mountpoint -q "/mnt/previous volume" && echo TARGET_VOLUME_MOUNTED')
	grep -qx TARGET_VOLUME_MOUNTED <<<"$out" || {
		echo "smoke-qemu.sh: could not mount the test volume on the install disk" >&2
		exit 1
	}
	env='runuser -u liveuser -- env DISPLAY=:0 XAUTHORITY=/home/liveuser/.Xauthority XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus'
	# The account screen waits 20 s (VOLTOS_INSTALLER_TEST_HOLD) for its
	# screenshot.
	guest_sh "$env VOLTOS_INSTALLER_TEST=/dev/vda VOLTOS_INSTALLER_TEST_HOLD=20 setsid gui-install >/tmp/installer-gui.log 2>&1 &"
	i=0
	while [ "$i" -lt 600 ] && [ -z "$(guest_sh 'cat /tmp/voltos-installer-test.screen 2>/dev/null')" ]; do
		sleep 2
		i=$((i + 2))
	done
	sleep 3
	screenshot account
	sleep 30
	screenshot progress
	i=0 result=
	while [ "$i" -lt "$timeout" ]; do
		result=$(guest_sh 'cat /tmp/voltos-installer-test.result 2>/dev/null')
		[ -n "$result" ] && break
		sleep 10
		i=$((i + 10))
	done
	echo "smoke-qemu.sh: graphical installer result: ${result:-none}"
	screenshot done
	case "$result" in
	ok*) ;;
	*)
		guest_sh 'cat /tmp/installer-gui.log /tmp/gui-install.log; tail -n 40 /var/log/voltos-install.log'
		exit 1
		;;
	esac
	out=$(guest_sh 'test ! -b /dev/vda3 && ! mountpoint -q "/mnt/previous volume" &&
	    mountpoint -q /run/archiso/bootmnt && echo TARGET_VOLUME_RELEASED')
	grep -qx TARGET_VOLUME_RELEASED <<<"$out" || {
		echo "smoke-qemu.sh: unexpected mount or partition state after installation" >&2
		exit 1
	}
	guest_sh 'systemctl poweroff' >/dev/null
	wait_qemu_exit 900

	# The installed system: firmware -> ZFSBootMenu -> LightDM.
	# shellcheck disable=SC2086
	qemu_boot "$tmp/boot.log" $uefi \
	    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
	wait_greeter "$timeout"
	sleep 10
	screenshot
	check_gnome2_installed
	;;
install)
	# Boot the ISO's kernel directly so the unattended-install option can
	# be added to its command line; OVMF still provides a real UEFI
	# environment for efibootmgr and ZFSBootMenu.
	command -v bsdtar >/dev/null || { echo "bsdtar required" >&2; exit 1; }
	bsdtar -xf "$iso" -C "$tmp" "voltos/boot/$arch/vmlinuz-linux-lts" \
	    "voltos/boot/$arch/initramfs-linux-lts.img"
	label=$(blkid -o value -s LABEL "$iso" 2>/dev/null || isoinfo -d -i "$iso" | sed -n 's/^Volume id: //p')
	qemu-img create -f qcow2 "$tmp/disk.qcow2" 30G >/dev/null
	uefi=$(uefi_args)
	# The software chosen at installation (SMOKE_EXTRAS), downloaded from
	# SMOKE_REPO.
	choices=
	if [ -n "${SMOKE_REPO:-}" ] && [ -n "${SMOKE_EXTRAS:-}" ]; then
		serve_repo "$SMOKE_REPO"
		choices="voltos.autoinstall.server=http://10.0.2.2:8089 voltos.autoinstall.extras=$SMOKE_EXTRAS"
	fi
	[ -z "${SMOKE_FILESYSTEM:-}" ] ||
	    choices="$choices voltos.autoinstall.filesystem=$SMOKE_FILESYSTEM"
	# The disk is given by its /dev/disk/by-id name, as a mass deployment
	# would: the installer has to resolve it.  (Not to an earlier release's
	# installer, which cannot.)
	target=/dev/disk/by-id/virtio-voltos-smoke
	[ "${SMOKE_UPGRADE:-0}" != 1 ] || target=/dev/vda
	# shellcheck disable=SC2086
	qemu_boot "$tmp/install.log" $uefi $(cdrom_args) \
	    -drive "if=none,id=target,file=$tmp/disk.qcow2,format=qcow2" \
	    -device virtio-blk-pci,drive=target,serial=voltos-smoke \
	    -kernel "$tmp/voltos/boot/$arch/vmlinuz-linux-lts" \
	    -initrd "$tmp/voltos/boot/$arch/initramfs-linux-lts.img" \
	    -append "archisobasedir=voltos archisolabel=$label console=$console voltos.autoinstall=$target voltos.autoinstall.reboot=poweroff voltos.autoinstall.serial=1 $choices"
	wait_for "$tmp/install.log" 'VOLTOS_AUTOINSTALL_(OK|FAILED)' "$timeout"
	stop_repo
	# Software the installer could not download is not fatal to it, but
	# is to the test.
	if grep -a '\[voltos-install\] Not installed:' "$tmp/install.log" >&2; then
		echo "smoke-qemu.sh: the installer could not install the chosen software" >&2
		exit 1
	fi
	if grep -aq VOLTOS_AUTOINSTALL_FAILED "$tmp/install.log"; then
		grep -a 'hfsplus\|journal:\|voltos-install\] [A-Za-z]' "$tmp/install.log" | head -n 80 >&2
		tail -n 60 "$tmp/install.log" >&2
		exit 1
	fi
	[ "${SMOKE_FILESYSTEM:-}" != hfsplus ] ||
	    grep -a 'hfsplus: ' "$tmp/install.log" | head -n 12 | sed 's/^/smoke-qemu.sh: installer kernel: /' >&2 || :
	# Processes the installer had to stop, or whose namespaces kept the
	# target mounted (none, as a rule): reported, to find what starts them.
	grep -a 'Stopping a process left in the target\|Unmounted the target in the namespace' "$tmp/install.log" |
	    sed 's/^.*\[voltos-install\] /smoke-qemu.sh: installer: /' >&2 || :
	wait_qemu_exit 900

	# Second boot: firmware -> ZFSBootMenu -> zroot/ROOT/voltos -> LightDM.
	# shellcheck disable=SC2086
	qemu_boot "$tmp/boot.log" $uefi \
	    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
	wait_for "$tmp/boot.log" "$INSTALLED_RE" "$timeout"
	wait_greeter "$timeout"
	sleep 10
	screenshot
	# An installation of a release before 1.0 has the old names.
	names=opensun
	[ -z "${SMOKE_CONVERT:-}" ] || names=voltos
	check_doas "$names"
	if [ "${SMOKE_FILESYSTEM:-}" = hfsplus ]; then
		# Read-write HFS+ root (mounted without a journal).
		fs=$(guest_sh 'findmnt -no FSTYPE,OPTIONS /')
		printf '%s\n' "$fs" | sed 's/^/smoke-qemu.sh: root: /'
		grep -q '^hfsplus rw' <<<"$fs" || {
			echo "smoke-qemu.sh: / is not a read-write HFS+ file system" >&2
			exit 1
		}
		if [ "$(guest_sh 'cat /sys/module/hfsplus/parameters/journal 2>/dev/null')" = Y ]; then
			hfs_journaled=1
		elif [ "$(guest_sh 'zfs get -H -o value sync $(zpool list -H -o name)/hfsroot')" = always ]; then
			hfs_journaled=0
		else
			echo "smoke-qemu.sh: the HFS+ volume has neither a journal nor sync=always" >&2
			exit 1
		fi
		[ "$(guest_sh 'findmnt -no FSTYPE /boot')" = vfat ] || {
			echo "smoke-qemu.sh: /boot is not the EFI system partition" >&2
			exit 1
		}
		[ "$(guest_sh 'touch /var/smoke-write && rm /var/smoke-write && echo ok')" = ok ] || {
			echo "smoke-qemu.sh: cannot write to the HFS+ root" >&2
			exit 1
		}
	fi
	if [ "${SMOKE_FILESYSTEM:-}" = hfsplus ] && [ "${hfs_journaled:-0}" = 1 ]; then
		# Crash test: let a transaction reach the journal's commit point
		# but not its home locations, cut the power, and check that the
		# next mount replays it.
		guest_sh 'echo Y > /sys/module/hfsplus/parameters/test_skip_home; mkdir -p /var/jtest && for i in 1 2 3 4 5 6 7 8; do : > /var/jtest/f$i; done; sync; echo o > /proc/sysrq-trigger' >/dev/null 2>&1 || :
		wait_qemu_exit 120
		# shellcheck disable=SC2086
		qemu_boot "$tmp/boot2.log" $uefi \
		    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
		wait_for "$tmp/boot2.log" "$INSTALLED_RE" "$timeout"
		wait_greeter "$timeout"
		[ "$(guest_sh 'dmesg | grep -c "journal replayed: [1-9]"')" -gt 0 ] || {
			echo "smoke-qemu.sh: the journal was not replayed after the crash" >&2
			guest_sh 'dmesg | grep -i "hfsplus\|journal"' >&2 || :
			exit 1
		}
		[ "$(guest_sh 'ls /var/jtest | wc -l')" = 8 ] || {
			echo "smoke-qemu.sh: files from the replayed transaction are missing" >&2
			exit 1
		}
		guest_sh 'rm -r /var/jtest; sync' >/dev/null
		hfs_fsck_pending=1
	fi
	# The installer leaves its log on the installed system (since 0.2.0;
	# not when SMOKE_UPGRADE installs an earlier release).
	[ "${SMOKE_UPGRADE:-0}" = 1 ] ||
	[ "$(guest_sh 'grep -c "\[voltos-install\] Finishing" /var/log/voltos-install.log')" = 1 ] || {
		echo "smoke-qemu.sh: no installation log in /var/log/voltos-install.log" >&2
		exit 1
	}
	[ "${SMOKE_UPGRADE:-0}" = 1 ] || { check_printing; check_privacy; check_gnome2_installed; }
	# Time sync and the monthly scrub (none without a pool: journaled HFS+).
	if [ "${SMOKE_UPGRADE:-0}" != 1 ]; then
		units=systemd-timesyncd.service
		[ "${hfs_journaled:-0}" = 1 ] || units="$units zfs-scrub-monthly@zroot.timer"
		# shellcheck disable=SC2086
		[ "$(guest_sh "systemctl is-enabled $units" | grep -cx enabled)" = "$(set -- $units; echo $#)" ] || {
			echo "smoke-qemu.sh: not enabled on the installed system: one of $units" >&2
			exit 1
		}
	fi
	[ -z "${SMOKE_REPO:-}" ] || [ -z "${SMOKE_EXTRAS:-}" ] || check_extras "$SMOKE_EXTRAS"
	[ -z "${SMOKE_REPO:-}" ] || check_updates "$SMOKE_REPO" "$names"
	[ "${SMOKE_UPGRADE:-0}" = 1 ] || [ "${SMOKE_FILESYSTEM:-}" = hfsplus ] || check_pool

	if [ "${SMOKE_SECBOOT:-0}" = 1 ]; then
		# Enrol the machine owner's keys and sign the boot chain from
		# inside the installed system, then boot with Secure Boot on.
		out=$(guest_sh 'voltos-secureboot enable 2>&1; echo "rc=$?"')
		printf '%s\n' "$out"
		grep -q '^rc=0$' <<<"$out" || {
			echo "smoke-qemu.sh: voltos-secureboot enable failed" >&2
			exit 1
		}
		guest_sh 'systemctl poweroff' >/dev/null
		wait_qemu_exit 900
		# shellcheck disable=SC2086
		qemu_boot "$tmp/sb.log" $uefi \
		    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
		wait_for "$tmp/sb.log" "$INSTALLED_RE" "$timeout"
		wait_greeter "$timeout"
		sb=$(guest_sh 'sbctl status 2>&1')
		printf '%s\n' "$sb"
		grep -Eq 'Secure Boot:.*Enabled' <<<"$sb" || {
			echo "smoke-qemu.sh: Secure Boot is not enabled after reboot" >&2
			exit 1
		}
		echo "smoke-qemu.sh: booted with Secure Boot enforced"
		screenshot secureboot
	fi

	# The journaled HFS+ root: shut down cleanly, then check the volume
	# from the live system (a mounted volume cannot be checked).
	if [ "${hfs_fsck_pending:-0}" = 1 ]; then
		guest_sh 'systemctl poweroff' >/dev/null
		wait_qemu_exit 300
		qemu_boot "$tmp/fsck.log" -boot d -cdrom "$iso" \
		    -drive "file=$tmp/disk.qcow2,if=virtio,format=qcow2"
		wait_for "$tmp/fsck.log" "$LIVE_RE" "$timeout"
		out=$(guest_sh 'p=$(lsblk -nlo PATH,FSTYPE /dev/vda | awk "\$2==\"hfsplus\"{print \$1}"); fsck.hfsplus -fn "$p" 2>&1; echo "rc=$?"')
		printf '%s\n' "$out" | sed 's/^/smoke-qemu.sh: fsck: /'
		grep -q '^rc=0$' <<<"$out" || {
			echo "smoke-qemu.sh: fsck.hfsplus found problems on the journaled volume" >&2
			exit 1
		}
		guest_sh 'systemctl poweroff' >/dev/null
		wait_qemu_exit 120
	fi

	# SMOKE_UPGRADE=1 (needs SMOKE_REPO; <iso> is an earlier release):
	# update the installed system to SMOKE_REPO's packages and boot it.
	if [ "${SMOKE_UPGRADE:-0}" = 1 ] && [ -n "${SMOKE_REPO:-}" ]; then
		check_upgrade "$SMOKE_REPO"
		[ -z "${SMOKE_CONVERT:-}" ] || check_converted
	fi
	if [ "${SMOKE_ROLLBACK:-0}" = 1 ] && [ -n "${SMOKE_REPO:-}" ]; then
		check_rollback "$SMOKE_REPO"
		check_pool
	fi

	# SMOKE_GNOME2=1 (needs SMOKE_REPO): log in to OpenSun on the installed
	# system; ends with the machine powered off.
	if [ "${SMOKE_GNOME2:-0}" = 1 ] && [ -n "${SMOKE_REPO:-}" ]; then
		check_gnome2
	fi
	;;
*)
	echo "unknown mode $mode" >&2
	exit 2
	;;
esac
echo "smoke-qemu.sh: $mode OK"
