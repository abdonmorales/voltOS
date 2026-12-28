# A Microsoft-signed shim for OpenSun OS (optional future path)

**Status: not scheduled.** OpenSun OS keeps the documented one-time MokManager step
on the live ISO, in 1.0 as before, and no submission to Microsoft is planned.
This page records what it would take if that changes.

The shim would remove the MokManager step. Today OpenSun OS boots Fedora's
Microsoft-signed shim, which only trusts the OpenSun OS key after the person enrols
it. A shim built by OpenSun OS with the OpenSun OS certificate embedded (`VENDOR_CERT`)
and signed by Microsoft would trust it at once. It is a months-long process
with steps only the project owner can do.

## What the process needs (as of the sources below)

1. **A shim review.** Open an issue in [rhboot/shim-review][review] with a
   tagged repository holding the exact source and patches, a `Dockerfile`
   that reproduces the `shim.efi` byte for byte, build logs, the SHA256, and
   answers to the review template. The reviewers state a wait of two to three
   months. Shim 16.1 or newer, built from the signed release tarball.
2. **An organization with a verified Microsoft account.** Submissions go
   through the Windows Hardware Dev Center (Partner Center). The company name
   must match the one on the EV code-signing certificate. The review also asks
   for company-register details and an EV certificate.
3. **Security contacts** (a primary and a secondary) with PGP keys; reviewers
   check them by encrypted email.
4. **Key protection.** Microsoft's page asks for a FIPS 140-2 Level 2 hardware
   module for the signing key and a revocation mechanism. It is not clear from
   the page whether this means the EV certificate used for the submission or
   OpenSun OS's own key (which signs systemd-boot and the kernel); ask
   uefisign@microsoft.com before buying hardware.
5. **Boot chain answers.** For the live ISO, OpenSun OS uses shim, then
   systemd-boot, then a signed `linux-lts` (and, on x86_64, a signed
   memtest86+, which needs justifying or dropping). Installed systems boot a signed
   ZFSBootMenu instead, and the HFS+ flavor uses systemd-boot; decide whether
   the review covers them. The review asks: SBAT entries for every binary (OpenSun OS's own
   appended to the downstream ones), kernel lockdown under Secure Boot, the
   NX bit question, embedded certificates (RSA 4096 or larger), and why an
   existing distribution's shim cannot be reused.
6. **Microsoft's signing.** After approval, submit the shim to Microsoft.
   Since June 27, 2026, new shims are signed only by the Microsoft UEFI CA
   2023. Microsoft may refuse at its discretion. A shim signed only by the
   2023 CA does not boot on firmware whose key database lacks that CA, so older
   machines may need the existing Fedora-shim path as a fallback. Decide
   how to keep them working before relying on the new one: firmware starts one
   `BOOTx64.EFI` per medium and does not try a second, so a fallback probably
   means a second ISO.

## Steps that can be done in the repository

- Make a 4096-bit certificate. `tools/make-secureboot-key.sh` makes RSA 2048
  today, too small to embed. Rotate the CI secrets and plan for people who
  enrolled the old certificate to enrol again. The private key is also an
  unencrypted PEM in GitHub Actions secrets; if it must live in a hardware
  module, CI signing has to be redesigned.
- Add kernel lockdown under Secure Boot. The AArch64 kernel config does not
  enable lockdown or module signing, and x86_64 (stock Arch `linux-lts`) needs
  checking. Enforcing it means signing modules too, including the DKMS-built
  OpenZFS ones, and may mean a custom x86_64 kernel.
- Build shim from the release tarball in a reproducible `Dockerfile`, with the
  OpenSun OS certificate embedded, and check it in `tools/` or a separate
  `voltos-shim` repository for the review.
- Draft the shim-review answers and the SBAT entries for systemd-boot and the
  kernel, and confirm the NX setting.
- Test the result in CI with a test certificate authority in place of
  Microsoft's. `tools/smoke-qemu.sh live-secureboot` today pre-enrols the
  OpenSun OS certificate, so it never reaches MokManager; the new test must start
  from a variable store holding only the test CA and assert that boot reaches
  the desktop with no MokManager stop.

## Maintainer-only steps

- Decide who the submitting organization is (a legal entity) and whether OpenSun OS
  can have one.
- Obtain the EV code-signing certificate and the Partner Center account, and
  the hardware module for the key.
- Name and publish the security contacts.
- Submit to Microsoft once the review is accepted.

## Without a Microsoft-signed shim

- The documented one-time MokManager step stays (on main, shipping in the next
  release after 0.3.0).
- For people who want no MokManager step on their own machine: add the
  OpenSun OS certificate to the firmware's key database (db), keeping the
  Microsoft UEFI CA already there (the live ISO starts through a
  Microsoft-signed shim, so removing that CA stops it booting). Append the
  certificate; do not clear the keys.

Sources: [shim-review][review], [Microsoft's UEFI signing requirements][ms],
read December 21, 2026.

[review]: https://github.com/rhboot/shim-review
[ms]: https://techcommunity.microsoft.com/blog/hardwaredevcenter/updated-uefi-signing-requirements/1062916
