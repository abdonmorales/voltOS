# VoltOS roadmap

VoltOS is a rolling system: installed machines follow `doas pacman -Syu`, and
each release is a snapshot of the ISOs and of VoltOS's own packages. Releases
below 1.0 are pre-releases.

## Where it stands

- **0.2.0** (released): safer updates, verifiable downloads, GNOME 2.32 and
  MATE, printing, science and engineering tool sets.
- **0.3.0** (next): CI robustness, the SunOS pieces (startup chime, server
  services, Apple disks, Mac QEMU runner), the `zfs-dkms` release gate and
  installer download retries. See `NEWS.md`.
- **1.0**: the bar below.

## The 1.0 bar

VoltOS is 1.0 when all of these hold:

1. **Real hardware.** The x86_64 ISO (UEFI and BIOS) and the AArch64 ISO boot
   and install on real machines, recorded in a hardware matrix with results
   and fixes (issue #4).
2. **Secure Boot is smooth.** First boot with Secure Boot on does not require
   a hand-enrolment step in MokManager, or the step is unavoidable and clearly
   documented in the installer (issue #5). Installed-system keys keep working.
3. **Upgrades are safe.** `pacman -Syu` from any release since 0.2.0 does not
   leave a system unbootable; the `zfs-dkms` gate and the upgrade tests in CI
   stay green.
4. **CI is reliable.** A tag run passes without re-runs, and no job sits near
   GitHub's 6-hour limit.
5. **Docs match reality.** README, NEWS, this file and the upgrade guide are
   current.

## Upgrade guide

Installed systems need no reinstall between releases.

- **0.2 to 0.3 to 1.0:** run `doas pacman -Syu` and reboot. (0.1 systems
  should reinstall or first update to 0.2.) Read the
  "Known issues" of each release in `NEWS.md` first.
- **x86_64 systems installed before 2026-11-13** have no Arch mirror
  configured; apply the one-line fix in the README's "Updates" section before
  updating.
- **ZFS systems:** do not hold back `zfs-dkms`. It keeps `linux-lts` within
  what OpenZFS supports. If `pacman -Syu` fails on a `linux-lts<` dependency,
  see "Updates" in the README for the `--ignore linux-lts,linux-lts-headers`
  workaround.

## Support policy

- Supported: the latest release and the rolling system after it.
- Architectures: x86_64 (UEFI and BIOS) is the primary target. AArch64 is a
  newer port, tested in QEMU until issue #4 is done.
- Pre-releases (0.x) carry no stability promise beyond the above.
- Server services are experimental (alpha).
