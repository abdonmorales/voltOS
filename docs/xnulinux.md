# xnulinux on OpenSun OS (1.0, experimental)

Status: experimental packaging, not yet booted on hardware. Nothing here is on the ISO.

## What xnulinux is

[xnulinux](https://github.com/AFK-surf/xnulinux) builds XNU (macOS's kernel) from Apple's published sources and runs it
as a loadable module (`xnu.ko`) inside an unmodified arm64 Linux. XNU drives the CPUs and MMU directly (no hypervisor);
Linux lends it memory, timers, files, network and GPU through `fki.ko`. macOS processes then run natively beside Linux
ones. It boots a macOS 27 disk to the desktop on an Apple Silicon Linux VM and on a bare-metal NVIDIA DGX Spark.

| Part | License | What it is |
|---|---|---|
| `fki-ko/` | GPL-2.0-only | Linux-side interface module |
| `xnu-ko/` | APSL-2.0 | loader/runner; non-GPL, taints the kernel (like ZFS); built on the host, not shipped prebuilt |
| `xnu-patches/`, `kexts/` | APSL-2.0 (+BSD) | XNU's LINUX64 machine layer and the hosted system's kexts; built into a kernel collection |
| `gpu/`, `scripts/` | various (GPL, MIT), see upstream's `LICENSE` | Metal over Vulkan, DRM bridge, boot and disk scripts |

No Apple binaries are in the repository. A user brings Apple's kexts and a macOS disk from their own installation. The
`PureDarwin` is a free alternative userland (nothing Apple's) that upstream supports as an opt-in path
(`scripts/mk-puredarwin-disk.sh`, `kc-free.bin` from upstream's kernel kit); upstream's own default is the macOS disk.
Upstream's `link.sh` fetches the macOS 27.3 kernelcache from Apple's IPSW on the user's machine, and only that build's
layout is supported, so a user's macOS disk must match it.

## Fit with OpenSun OS

OpenSun OS's AArch64 kernel (`linux-lts-aarch64`) config matches what upstream lists: 4 KiB pages, 48-bit VA/PA, pointer
authentication, CMA, `RANDOMIZE_BASE` off. `fki.ko` also needs `ZONE_DEVICE` (with memory hotplug), which the OpenSun OS
kernel enables from `6.18.60-4`. Not yet checked: stage 1 permission indirection (`TCR2_EL1.PIE`) must be off, and
upstream is tested on Ubuntu's 6.8/HWE kernels, so OpenSun OS's 6.18 is untested. Host conditions: Linux at EL1 (not a VHE bare-metal kernel;
`kvm-arm.mode=nvhe` on a DGX Spark), a PAC-capable CPU, and 16 GB RAM with 8 GB carved out via `mem=`, `carve_base`,
`carve_mb` on the kernel command line. x86_64 OpenSun OS cannot run it (XNU here is arm64 only).

Licensing mirrors what OpenSun OS already does with `zfs-dkms`: ship sources, build on the host, never ship `xnu.ko` prebuilt.

## What OpenSun OS ships

Two opt-in AArch64 packages in the `[opensun]` repository. Neither is on the ISO.

- **`xnulinux-dkms`**: `fki.ko` and `xnu.ko` as one DKMS tree pinned to an upstream commit.
- **`opensun-xnulinux`**: host preparation.

```
doas pacman -S opensun-xnulinux
doas opensun-xnulinux check      # is this machine suitable, and what gets reserved
doas opensun-xnulinux enable
doas opensun-xnulinux next && doas reboot
```

`enable` adds a firmware boot entry, **OpenSun OS (xnulinux)**, last in the boot order. It starts a second ZFSBootMenu image
whose boot hook adds the memory reservation to the chosen boot environment's kernel command line. Boot environments and
rollback work as usual, and the normal entry is unchanged. `fki.ko` is loaded only in such a boot
(`voltos-xnulinux-fki.service`). `opensun-xnulinux disable` removes all of it.

The reservation is 8156 MiB at the top of the largest RAM range, 1 GiB below its end, computed from `/proc/iomem`. For a
16 GB VM it gives upstream's own values (`mem=7168M`, `carve_base=0x200000000`). The values are fixed at `enable`; run
`enable` again after the RAM changes. The AArch64 kernel has neither lockdown nor
module signing, so Secure Boot does not block the locally built modules.

## Running the hosted system

OpenSun OS stops at the prepared host. Building the kernel collection, making the disk and starting XNU use upstream's
scripts from a checkout of xnulinux (PureDarwin: `scripts/mk-puredarwin-disk.sh`, then `scripts/xnulinux-boot.sh`).
Apple's kernel collection is linked on the user's machine by upstream's `scripts/apple-kc/link.sh`, which fetches Apple's
kernelcache itself; OpenSun OS never ships or mirrors it. Start with CPU rendering (`GPU=off`).

CI builds both modules against `linux-lts` and builds the second ZFSBootMenu image. Booting XNU needs PAC hardware at EL1,
so it stays a manual check.

## Decisions

- **Default demo: PureDarwin (OpenSun OS's choice, not upstream's default).** Running Apple's macOS is opt-in, with a disk
  the user makes from their own installation. Recommended, not yet confirmed by the maintainer.
- **Own boot entry.** xnulinux gets its own ZFSBootMenu entry, so the 8 GB carve-out applies only there, not to every boot
  environment. (Maintainer.)
- **Installed systems only.** Not on the live ISO. (Maintainer.)

## Schedule (1.0 releases 2026-12-31)

The work can't be tested on hardware from the build environment, so 1.0 ships xnulinux as an experimental, opt-in package:

1. By Dec 22: `xnulinux-dkms` merged (reviewed; an AArch64 CI build step added).
2. By Dec 27: `opensun-xnulinux` (host setup and the separate boot entry) and the CI build.
3. Dec 28-30: boot check in an AArch64 VM on the maintainer's Mac mini (`docs/xnulinux-mac-test.md`); until it runs, the release says "boot untested".
4. Dec 31: release notes mark it experimental. Anything unfinished moves to 1.1 and does not delay 1.0.

## Not verified

No boot has been tried: not the boot entry, the ZFSBootMenu hook on a real menu, the memory reservation across
ZFSBootMenu's kexec, or XNU itself. `docs/xnulinux-mac-test.md` is the plan for that.
