# Boot check for xnulinux on an Apple Silicon Mac

Plan for the manual boot check (Dec 28-30). Based on upstream's README; not yet run.

Why a VM works: upstream boots on an Apple Silicon Mac inside an arm64 Linux VM (`krunkit`, or `tart`, which uses
Apple's Virtualization.framework). A guest kernel runs at EL1 and a M1-or-later guest sees pointer authentication, which
are two of the things `fki.ko` insists on (it also needs 4K pages, 48-bit VA, no `TCR2_EL1.PIE`, and the carve-out). This still has to be confirmed in the OpenSun OS guest: `fki.ko` refuses to load
otherwise, and `grep -o paca /proc/cpuinfo` should show it.

## Needs
- The Mac mini (M1 or later), about 16 GB free RAM for the guest (8 GB is reserved for XNU), and free disk.
- An OpenSun OS AArch64 install in a VM using `linux-lts-aarch64` (4K pages, 48-bit VA: already its config).
- For the Apple-macOS path only: a macOS 27 VM disk made with Apple's installer on the Mac (upstream
  `scripts/mk-macvm-disk.sh`). The default PureDarwin path needs no Apple files (`scripts/mk-puredarwin-disk.sh`).

## Steps
1. Run the OpenSun OS AArch64 ISO in `krunkit` (GPU via Venus) or `tart`; install to ZFS as usual.
2. Check: `uname -m` = aarch64, `getconf PAGESIZE` = 4096, `grep -c paca /proc/cpuinfo` > 0, 16 GB RAM visible.
3. `doas pacman -S opensun-xnulinux`; `doas opensun-xnulinux check`.
4. `doas opensun-xnulinux enable`, then `doas opensun-xnulinux next && doas reboot`. After the reboot,
   `opensun-xnulinux status` should say the memory is reserved and `fki.ko` is loaded. If the VM's firmware does not keep
   the boot entry, start `EFI/zbm/voltos-xnulinux.EFI` from the firmware's boot-from-file menu.
5. Build the kernel collection (`scripts/vm-xnu-build.sh`, `vm-xnu-rebuild.sh`) and the PureDarwin disk; start with
   `scripts/xnulinux-boot.sh`.
   Also check `dmesg`: fki must load without refusing (EL2/VHE, PAC, PIE).
6. Pass = `xnu.ko` loaded and the hosted console prints Darwin's boot log; the desktop on the Apple path.

## Open risks
- Which of `krunkit` and `tart` OpenSun OS's guest kernel suits better is unmeasured.
- Building XNU natively on arm64 takes a while and needs upstream's toolchain; budget a day.
