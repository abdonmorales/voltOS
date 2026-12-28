# A Microsoft-signed shim for OpenSun OS (optional future path)

**Status: not scheduled.** From 1.0 the live ISO is not signed: it needs Secure
Boot off, and there is no MokManager step. No submission to Microsoft is
planned. This page records what a signed live ISO without a MokManager step
would take, if that changes.

It needs a shim built by OpenSun OS with the OpenSun OS certificate embedded
(`VENDOR_CERT`) and signed by Microsoft. It is a months-long process with
steps only the project owner can do. The ISO signing that used Fedora's shim
(`tools/sign-iso.sh`, `tools/make-secureboot-key.sh` and the CI Secure Boot
test of the live ISO) was removed; commit `b867bce` is the last on `main`
before the removal.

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
5. **Boot chain answers.** A signed live ISO would use shim, then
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
   machines may need the former Fedora-shim path, restored, as a fallback. Decide
   how to keep them working before relying on the new one: firmware starts one
   `BOOTx64.EFI` per medium and does not try a second, so a fallback probably
   means a second ISO.

## Steps that can be done in the repository

- Make a 4096-bit certificate and key. The key of the old signed ISOs was RSA
  2048, too small to embed. Restore ISO signing in CI for the new key; if the
  key must live in a hardware module, CI signing has to be designed around it.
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
  Microsoft's, from a variable store holding only that CA, and assert that boot
  reaches the desktop with no MokManager stop.

## Maintainer-only steps

- Decide who the submitting organization is (a legal entity) and whether OpenSun OS
  can have one.
- Obtain the EV code-signing certificate and the Partner Center account, and
  the hardware module for the key.
- Name and publish the security contacts.
- Submit to Microsoft once the review is accepted.

Sources: [shim-review][review], [Microsoft's UEFI signing requirements][ms],
read December 21, 2026.

[review]: https://github.com/rhboot/shim-review
[ms]: https://techcommunity.microsoft.com/blog/hardwaredevcenter/updated-uefi-signing-requirements/1062916
