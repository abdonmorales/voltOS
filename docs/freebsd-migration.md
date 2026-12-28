# Moving OpenSun OS from Arch Linux to FreeBSD

OpenSun OS moves its base from Arch Linux to FreeBSD with **OpenSun OS 2.0**, due
in March or April 2027. OpenSun OS 1.0 (December 31, 2026) stays on Arch Linux
(with the xnulinux experiment), and the Arch release line keeps shipping
until 2.0 replaces it. This document is
the plan for the move and the record of where it stands.

Everything for FreeBSD lives in `freebsd/` and in
`.github/workflows/freebsd.yml`. None of it touches the Arch build: the
Arch ISO workflow (`iso.yml`) does not run it and never waits for it.

## What carries over, and what does not

OpenSun OS already looks a lot like a BSD system in the places users notice:
a ZFS root with boot environments, `doas` instead of `sudo`, the
OpenSolaris installer, a GNOME 2 lineage desktop. Those carry over well.
The parts that are Linux-specific are underneath.

| Piece today (Arch) | On FreeBSD | Effort |
| --- | --- | --- |
| `linux-lts`, `linux-lts-aarch64` | The FreeBSD kernel (GENERIC) for amd64 and arm64, from base | None |
| `zfs-dkms`, `zfs-utils`, the `zfs-dkms`/`linux-lts` release gate | OpenZFS is in the base system (OpenZFS 2.4.x in FreeBSD 15.1 and later). The kernel/module mismatch that needed the gate cannot happen | Removes work |
| ZFSBootMenu (`zfsbootmenu`, `zfsbootmenu-efi`) | FreeBSD's `loader.efi` boots ZFS directly and has a boot-environment menu; `bectl` manages boot environments | Removes work |
| pacman snapshot hook (`opensun-zfs-snapshots`) | `freebsd-update` already makes a boot environment before it upgrades. `pkg` has no pre-transaction hook like pacman's, so OpenSun OS needs a small `pkg` wrapper (or a pkg trigger) that runs `bectl create` first | Small |
| pacman, PKGBUILDs, `[voltos]` repository | pkg and ports: OpenSun OS keeps a **ports overlay** (`freebsd/ports/`), built with poudriere into a signed pkg repository. The base system comes from FreeBSD's own pkgbase packages | Medium |
| `opensun-keyring` (GPG keyring for pacman) | A pkg repository signing key (`pkg repo` with a key, a fingerprint file on installed systems) | Small |
| mkarchiso (`archiso/`) | `poudriere image` or FreeBSD's release tooling (`release/release.sh`, `mkisoimages.sh`) for the live ISO; the live system needs a memory-backed root (as NomadBSD and GhostBSD do) | Large |
| systemd units (20 in `packages/`), `sysusers`, `tmpfiles`, `systemctl` in the installers | rc.d scripts and `rc.conf` (`sysrc`), `pw` for users, `newsyslog` | Medium |
| logind (OpenSun OS patches GNOME 2's session, screensaver and power manager to use it) | ConsoleKit2 and seatd. GNOME 2 was written for ConsoleKit, so these patches mostly go away | Small |
| NetworkManager and its applet | No NetworkManager on FreeBSD. `rc.conf` + `wpa_supplicant`, with `networkmgr` (GhostBSD's tray tool) for the desktop | Medium |
| PipeWire, BlueZ, Blueman | FreeBSD's sound system (OSS), PipeWire optional; Bluetooth through `bluetooth-config` and `hcsecd`, no Blueman | Medium |
| MATE, LightDM, CUPS, Avahi, doas | All in ports (MATE 1.28, `x11/lightdm`, `print/cups`, `net/avahi-app`, `security/doas`) | Small |
| GNOME 2.32 stack (about 40 packages) | About a third are still in ports at the 2.x version (GTK 2.24, gconf2, libglade2, libgnomecanvas, libwnck 2.30, vte 0.28). The rest are either at GNOME 40+ in ports or were removed (libgnome, libgnomeui, libbonobo, ORBit2, gnome-vfs): OpenSun OS carries them in its overlay | Large |
| The installers (`voltos-install`, the text installer, the OpenSolaris gui-install) | Keep the gui-install user interface; add `compat/orchestrator-freebsd.c` beside `orchestrator-linux.c`. `voltos-install` moves from `sgdisk`, `efibootmgr`, `arch-chroot`, `pacman`, `mkinitcpio` to `gpart`, `efibootmgr(8)`, `chroot`, `pkg`, and no initramfs | Large |
| Secure Boot (`opensun-secureboot`, shim, MOK) | **Not available the same way.** FreeBSD has no Microsoft-signed shim or loader. Machine-owner keys still work: OpenSun OS can sign `loader.efi` and the kernel with its own key, but a stock PC with Microsoft's keys only will not boot OpenSun OS with Secure Boot on | Decided: own keys only |
| MATLAB, Vivado (`opensun-matlab`, `opensun-vivado`) | No FreeBSD builds from MathWorks or AMD. Linux binary compatibility (the Linuxulator) might run MATLAB; Vivado is unlikely. Dropped from the FreeBSD tool sets | Dropped |
| Apple disks (`hfsprogs`, `apfsprogs`, `linux-apfs-rw-dkms`) | Read-only: `fusefs-hfsfuse`, `libfsapfs` (`fsapfsmount`). No HFS+ or APFS writer on FreeBSD | Reduced |
| Science and engineering tools | Octave, SciPy, JupyterLab, R, Maxima, Icarus Verilog, Verilator, Yosys, GTKWave, ngspice, OpenOCD, the Arm toolchain are all in ports. LC3Tools needs an overlay port | Small |
| Server services | Apache 2.4, PostgreSQL, Dovecot, FreeRADIUS are in ports. Apple's ChatServer (jabberd2) and `mod_bw` need overlay ports | Medium |
| Apache OpenOffice | `editors/openoffice-4` (amd64). arm64 needs OpenSun OS's AArch64 UNO bridge port, as on Arch | Medium |
| CI on GitHub (QEMU TCG for AArch64, the 6-hour cap) | No FreeBSD runners on GitHub, so builds run in a FreeBSD VM (`vmactions/freebsd-vm`). poudriere fetches FreeBSD's prebuilt packages for every dependency and builds only OpenSun OS's ports, which also takes the AArch64 builds off the 6-hour edge | Medium |

The per-package detail is in **`freebsd/package-map.tsv`**: one row for each
directory in `packages/` (plus `xnulinux-dkms`, from the 1.0 experiment,
ahead of its merge), with what replaces it on FreeBSD and the phase that
does the work. Today: 3 come from the base system, 18 are existing ports, 16
are ports OpenSun OS must keep at an older (GNOME 2) version, 15 are new overlay
ports, 17 are OpenSun OS's own code to rewrite, and 8 are dropped. CI fails when
a package is added to `packages/` without a row, so the map keeps up with the
Arch line.

## Target

OpenSun OS 2.0 ships on FreeBSD in **March or April 2027** (Abdon, 2026-12-18).
OpenSun OS 1.0, on Arch Linux, ships on December 31, 2026.

- **FreeBSD 15.2** (released December 15, 2026; supported until
  September 30, 2027) is the base of 2.0. 2.0 point releases move to 15.3
  when it comes out (expected mid-2027) and stay on the 15 branch, which is
  supported for years. FreeBSD 16.0 (planned for December 2027) is too late
  for 2.0 and becomes a later major update.
- **Vanilla FreeBSD** plus OpenSun OS's overlay, not a derivative such as
  GhostBSD: it gets FreeBSD's security updates and package builds directly,
  and OpenSun OS already has its own desktop and installer.
- amd64 and arm64, both Tier 1 on FreeBSD.

## Phases and schedule

About fifteen weeks separate the start of this work from 2.0, so 2.0 is the
MATE desktop on FreeBSD with the installer, ZFS boot environments, own-key
Secure Boot and the tool sets. The GNOME 2.32 desktop, the largest single
piece (about 40 packages, a third of them no longer in FreeBSD's ports),
follows in a 2.x update (decided, see below).

Each phase lands on `main` behind `freebsd/` and its own workflow, so the
Arch release line is never blocked. A phase is done when its rows in
`package-map.tsv` are at phase 0 and CI builds and tests them.

| Phase | Done by | What |
| --- | --- | --- |
| 0 | December 2026 | Groundwork (this change): the package map, the overlay layout, the CI workflow, the first port (`audio/voltos-chime`, which installs the same chime the Arch package does) |
| 1 | mid-January 2027 | Build and repository: poudriere builds the overlay for amd64 and arm64 into a signed pkg repository, published the way the `[voltos]` repository is today. The pkg signing key replaces `opensun-keyring`. Base system from pkgbase |
| 2 | late February 2027 | A bootable OpenSun OS on FreeBSD: branding, Nimbus themes, MATE with OpenSun OS's defaults, doas, the boot-environment snapshot wrapper, the live ISO, `voltos-install` and the graphical installer. QEMU smoke tests as on Arch: boot the live desktop, install to ZFS, boot the installed system, roll back a boot environment |
| 4 | mid-March 2027 | The rest that 2.0 carries: science and engineering tool sets, server services, Apple disks (read-only), OpenOffice. ChatServer (jabberd2, not in ports) and OpenOffice on arm64 are the riskiest and move to 2.x if they are not ready |
| 5 | release candidate late March, 2.0 by April 2027 | Secure Boot with own keys, a hardware pass on real machines, release notes, and the move for existing users |
| 3 | after 2.0 (a 2.x update) | GNOME 2.32: the GNOME 2 stack in the overlay, without the logind patches (ConsoleKit2), and `opensun-gnome2` |

Phase numbers are kept as they are in `package-map.tsv`; phase 3 now comes
last.

## Moving existing installations

There is no in-place conversion from Arch Linux to FreeBSD. Because both use
OpenZFS 2.4, a FreeBSD system can import an OpenSun OS pool, so the 2.0 installer
can offer to install into the existing pool as a new boot environment and
keep the users' home datasets, leaving the Arch boot environment in place to
fall back to. This needs testing: pool features enabled by the Linux side
must all be supported by FreeBSD's OpenZFS, and user IDs must match.

## Decided

- **Secure Boot on 2.0: own keys only** (Abdon, 2026-12-18).
  `opensun-secureboot` signs `loader.efi` and the kernel with the machine's
  own key, as it signs ZFSBootMenu today, and the installer says plainly that
  Secure Boot needs that key enrolled. OpenSun OS on FreeBSD does not boot with
  Microsoft's keys alone.
- **GNOME 2.32 comes after 2.0, in a 2.x update** (Abdon, 2026-12-18).
  2.0 ships with MATE as its desktop.

## Open design decisions

These are for Abdon to decide; the plan above assumes the recommendation.

1. **Base:** vanilla FreeBSD (recommended) or a derivative.
2. **Existing users:** install into the existing pool as a new boot
   environment (recommended, needs testing) or reinstall only.

## Working on it

```sh
# Does every Arch package have a row? (any Linux or FreeBSD machine)
freebsd/tools/check-package-map.sh

# Build, lint, package, install and test the overlay ports (FreeBSD, as root,
# with the ports framework in /usr/ports)
freebsd/tools/test-ports.sh
freebsd/tools/test-ports.sh audio/opensun-chime
```

A new overlay port goes in `freebsd/ports/<category>/<name>`, with an
optional test in `freebsd/tests/<name>.sh`, and its row in the package map
moves to phase 0. Where a port can share files with the Arch package (as
`opensun-chime` does), it installs them from `packages/` rather than keeping a
copy.
