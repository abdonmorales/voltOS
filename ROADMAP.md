# VoltOS roadmap

VoltOS is a rolling system: installed machines follow `doas pacman -Syu`, and
each release is a snapshot of the ISOs and of VoltOS's own packages. Releases
below 1.0 are pre-releases.

## Schedule

| Release | Target | Notes |
|---|---|---|
| 0.3.0 | Released December 20, 2026 | See `NEWS.md`. |
| 1.0 | **December 31, 2026** | The bar below. |
| 2.0 | March or April 2027 | Scope to be defined after 1.0. |

## Where it stands

- **0.2.0** (released): safer updates, verifiable downloads, GNOME 2.32 and
  MATE, printing, science and engineering tool sets.
- **0.3.0** (released): CI robustness, the SunOS pieces (startup chime, server
  services, Apple disks, Mac QEMU runner), the `zfs-dkms` release gate and
  installer download retries. See `NEWS.md`.

- **1.0**: OpenSun, VoltOS's desktop based on GNOME 2.32, replaces MATE on the
  ISO and in the installers. MATE is deprecated.

## The 1.0 bar

VoltOS aims to be 1.0 on December 31, 2026. All five items below gate the
release, but item 1 (real hardware) is limited by the machines available:
results not in by about December 28 are published as known issues, and the
release still ships on the date.

The bar:

1. **Real hardware.** The x86_64 ISO (UEFI and BIOS) and the AArch64 ISO boot
   and install on real machines, recorded in a hardware matrix with results
   and fixes (issue #4).
2. **Secure Boot is smooth.** First boot with Secure Boot on does not require
   a hand-enrolment step in MokManager, or the step is unavoidable and clearly
   documented in the README and in `VOLTOS-SECUREBOOT-README.txt` on the
   medium (issue #5; for 1.0 this is accepted as documentation only, as
   MokManager cannot show text). Removing the step would need a shim carrying
   the VoltOS key signed by Microsoft; no submission is scheduled (see
   `docs/secure-boot-shim.md`, an optional future path). Installed-system keys
   keep working.
3. **Upgrades are safe.** `pacman -Syu` from any release since 0.2.0 does not
   leave a system unbootable; the `zfs-dkms` gate and the upgrade tests in CI
   stay green.
4. **CI is reliable.** A tag run passes without re-runs, and no job sits near
   GitHub's 6-hour limit.
5. **Docs match reality.** README, NEWS, this file and the upgrade guide are
   current.

### What must land for 1.0

Anything not done by about December 28 is cut or documented as a known issue
rather than moving the date.

- 0.3.0 tagged and published (issue #9): done.
- Issue #4: hardware matrix results, with fixes for what breaks. This needs
  real machines, so it is the item most at risk.
- Issue #5: the Secure Boot first-boot step removed, simplified or clearly
  documented.
- Issue #8: this file, the README and the upgrade guide current.
- Green tag run for 1.0 with no re-runs.

## Upgrade guide

Installed systems need no reinstall between releases.

- **0.2 to 0.3 to 1.0:** run `doas pacman -Syu` and reboot. (0.1 systems
  should reinstall.) Read the
  "Known issues" of each release in `NEWS.md` first.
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
