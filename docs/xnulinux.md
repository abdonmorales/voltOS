# xnulinux on VoltOS (1.0, experimental)

Status: design and first packaging. Nothing here is on the ISO, in the default package list or in a release.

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

## Fit with VoltOS

VoltOS's AArch64 kernel (`linux-lts-aarch64`) config matches what upstream lists: 4 KiB pages, 48-bit VA/PA, pointer
authentication, CMA, `RANDOMIZE_BASE` off. Not yet checked: stage 1 permission indirection (`TCR2_EL1.PIE`) must be off, and
upstream is tested on Ubuntu's 6.8/HWE kernels, so VoltOS's 6.18 is untested. Host conditions: Linux at EL1 (not a VHE bare-metal kernel;
`kvm-arm.mode=nvhe` on a DGX Spark), a PAC-capable CPU, and 16 GB RAM with 8 GB carved out via `mem=`, `carve_base`,
`carve_mb` on the kernel command line. x86_64 VoltOS cannot run it (XNU here is arm64 only).

Licensing mirrors what VoltOS already does with `zfs-dkms`: ship sources, build on the host, never ship `xnu.ko` prebuilt.

## Integration plan

1. **Package `xnulinux-dkms`** (this change): `fki.ko` and `xnu.ko` as one DKMS tree pinned to an upstream commit,
   AArch64 only, no autoinstall (unlike `zfs-dkms`), modules loaded by the boot script rather than `modprobe`, not in `tools/build-packages.sh`'s default order.
2. **Host prep** (`voltos-xnulinux`, next): a script that checks the requirements above, writes the carve-out into the
   ZFSBootMenu command line (`org.zfsbootmenu:commandline`) rather than a bootloader file, and installs
   `xnulinux.service`/`/etc/xnulinux.conf` as upstream does. The Apple kernel collection is linked on the user's machine by
   upstream's `scripts/apple-kc/link.sh`, which fetches Apple's kernelcache itself; VoltOS never ships or mirrors it.
   Carve-out values are computed per host from its RAM layout, not copied.
3. **Kernel kit**: decide whether VoltOS builds upstream's `apple-kc-kit` itself (needs a Darwin toolchain) or consumes
   upstream's release tarball with a checksum. Recommend consuming the release (pinned sha256).
4. **Smoke test**: planned: build the DKMS modules in the AArch64 CI job (not wired up yet) and run upstream's user-space tests. Booting XNU
   needs PAC hardware at EL1 and the carve-out; QEMU TCG cannot do it, so booting stays a manual/hardware check.
5. **Display/GPU**: start with CPU rendering (`GPU=off`); the DRM bridge needs virglrenderer/Venus and can follow.

## Decisions

- **Default demo: PureDarwin (VoltOS's choice, not upstream's default).** Running Apple's macOS is opt-in, with a disk
  the user makes from their own installation. Recommended, not yet confirmed by the maintainer.
- **Own boot entry.** xnulinux gets its own ZFSBootMenu entry, so the 8 GB carve-out applies only there, not to every boot
  environment. (Maintainer.)
- **Installed systems only.** Not on the live ISO. (Maintainer.)

## Schedule (1.0 releases 2026-12-31)

The work can't be tested on hardware from the build environment, so 1.0 ships xnulinux as an experimental, opt-in package:

1. By Dec 22: `xnulinux-dkms` merged (reviewed; an AArch64 CI build step added).
2. By Dec 27: host-prep script and the separate ZFSBootMenu entry (`voltos-xnulinux`), PureDarwin as the default demo.
3. Dec 28-30: boot check in an AArch64 VM on the maintainer's Mac mini (`docs/xnulinux-mac-test.md`); until it runs, the release says "boot untested".
4. Dec 31: release notes mark it experimental. Anything unfinished moves to 1.1 and does not delay 1.0.

## Not verified

This was written and packaged without an AArch64 host with PAC at EL1, so the DKMS build against `linux-lts-aarch64`
and any boot are untested. Upstream's CI builds the modules against Ubuntu's generic arm64 headers.
