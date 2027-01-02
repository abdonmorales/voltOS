# OpenSun OS roadmap

OpenSun OS is a rolling system: installed machines follow `doas pacman -Syu`, and
each release is a snapshot of the ISOs and of OpenSun OS's own packages. Releases
below 1.0 are pre-releases.

## Schedule

| Release | Target | Notes |
|---|---|---|
| 0.3.0 | Released December 20, 2026 | See `NEWS.md`. |
| 1.0 | **Early January 2027** | The beta came out on December 30, 2026. The bar below. |
| 2.0 | Around November or December 2027 | Based on illumos, x86_64 only. AArch64 stays on the Arch-based 1.x, which keeps getting updates. |

## Where it stands

- **0.2.0** (released): safer updates, verifiable downloads, GNOME 2.32 and
  MATE, printing, science and engineering tool sets.
- **0.3.0** (released): CI robustness, the SunOS pieces (startup chime, server
  services, Apple disks, Mac QEMU runner), the `zfs-dkms` release gate and
  installer download retries. See `NEWS.md`.

- **1.0**: OpenSun, OpenSun OS's desktop based on GNOME 2.32, replaces MATE on the
  ISO and in the installers. MATE is deprecated.

## The 1.0 bar

OpenSun OS aims to be 1.0 in early January 2027, once the beta has been tested. All
five items below gate the release, but item 1 (real hardware) is limited by the
machines available: what the beta was not tested on is published as a known
issue.

The bar:

1. **Real hardware.** The x86_64 ISO (UEFI and BIOS) and the AArch64 ISO boot
   and install on real machines, recorded in a hardware matrix with results
   and fixes (issue #4).
2. **Secure Boot is predictable.** The live medium needs Secure Boot off (no
   MokManager step), and this is documented. An installed system can turn
   Secure Boot on with its owner's keys. A signed live medium would need a
   Microsoft-signed shim; none is scheduled (`docs/secure-boot-shim.md`, an
   optional future path).
3. **Upgrades are safe.** `pacman -Syu` from any release since 0.2.0 does not
   leave a system unbootable; the `zfs-dkms` gate and the upgrade tests in CI
   stay green.
4. **CI is reliable.** A tag run passes without re-runs, and no job sits near
   GitHub's 6-hour limit.
5. **Docs match reality.** README, NEWS, this file and the upgrade guide are
   current.

### What must land for 1.0

1.0 waits for these; what a test could not cover is published as a known issue.

- 0.3.0 tagged and published (issue #9): done.
- Issue #4: hardware matrix results, with fixes for what breaks. This needs
  real machines, so it is the item most at risk.
- Issue #5: no Secure Boot first-boot step (the live medium is unsigned).
- Issue #8: this file, the README and the upgrade guide current.
- Green tag run for 1.0 with no re-runs.

## Upgrade guide

Installed systems need no reinstall between releases.

- **0.2 to 0.3 to 1.0:** run `doas pacman -Syu` and reboot. (0.1 systems
  should reinstall.) Read the
  "Known issues" of each release in `NEWS.md` first.
- **From VoltOS (before 1.0):** after the update, the conversion goes on in
  the background and downloads the OpenSun desktop. Wait until `systemctl
  is-active opensun-convert` no longer says `active`, then reboot. That start
  replaces MATE with OpenSun and takes longer; do not switch the machine off
  during it. If you reboot sooner, MATE stays until a later start, which is
  then the long one. An installation with GNOME Shell keeps its desktops.
  See "Updates" in the README.
- **x86_64 systems installed before 2026-11-13** have no Arch mirror
  configured; apply the one-line fix in the README's "Updates" section before
  updating.
- **ZFS systems:** do not hold back `zfs-dkms`. It keeps `linux-lts` within
  what OpenZFS supports. If `pacman -Syu` fails on a `linux-lts<` dependency,
  see "Updates" in the README for the `--ignore linux-lts,linux-lts-headers`
  workaround.

## Support policy

- Supported: the latest release and the rolling system after it. Upgrades
  from 0.2.0 and later are supported.
- Architectures: x86_64 (UEFI and BIOS) is the primary target. AArch64 is a
  newer port, tested in QEMU until issue #4 is done.
- Pre-releases (0.x) carry no stability promise beyond the above.
- Server services are experimental (alpha).
