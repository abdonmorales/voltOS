# OpenSun OS

OpenSun OS is an Arch Linux–based desktop distribution with:

- **OpenSun, a GNOME 2 desktop with the Nimbus look.** OpenSun OS builds its own
  desktop, based on GNOME 2.32 and GTK 2, with the Sun/OpenSolaris Nimbus GTK
  theme, Metacity window theme and icon set from
  [abdonmorales/nimbus](https://github.com/abdonmorales/nimbus).
- **A ZFS root with boot environments.** The system is installed on OpenZFS
  and booted by [ZFSBootMenu](https://zfsbootmenu.org). Every pacman
  transaction is preceded by a snapshot of the running boot environment, so
  any upgrade can be rolled back from the boot menu, the way Solaris and
  illumos boot environments work.
- **The OpenSolaris installer.** The live desktop's installer is
  OpenSolaris's own graphical installer (Caiman's gui-install, from
  OpenIndiana), ported to Linux and GTK 3: the same Welcome, Disk, Time Zone
  (with the world map), Locale, Users, Installation and Finish screens. A
  text-mode installer is the fallback. Both run `voltos-install`, which
  copies the tested live system onto the ZFS pool, so installing works
  offline.
- **Secure Boot, with your own keys.** `doas opensun-secureboot enable` enrols
  machine-owner keys (plus Microsoft's) and signs ZFSBootMenu and the kernels;
  updates are re-signed automatically.
- **Tools for science and engineering, on request.** The installer can add
  `opensun-science` (GNU Octave, Python with Jupyter and the SciPy stack, R,
  Maxima) and `opensun-engineering` (UT Austin's LC3Tools for the LC-3,
  Icarus Verilog, Verilator, Yosys, GTKWave, ngspice, the Arm embedded
  toolchain, OpenOCD). On x86_64 they also bring **Install MATLAB** and
  **Install Vivado** to the menu, which install MathWorks' and AMD's
  software (not redistributable) with the vendors' own installers, for
  those licensed to use it.

OpenSun OS is built for x86_64 (UEFI and BIOS) and, as a newer port, AArch64
(64-bit ARM with UEFI). See `ROADMAP.md` for
what 1.0 means, the upgrade guide and the support policy.

## Status

| Piece | State |
| --- | --- |
| Package repository (`packages/`), incl. OpenZFS 2.4.4 | Builds on Arch Linux |
| Live ISO, OpenSun + Nimbus (`archiso/`) | Working: CI boots the live OpenSun desktop (UEFI and BIOS) and opens the installer, disks and file manager |
| Installer to ZFS + ZFSBootMenu | `make smoke-install`: unattended install, then the installed system boots from ZFS through ZFSBootMenu to the login screen |
| Live ISO on BIOS | Boots to the live desktop under SeaBIOS in QEMU (CI) |
| Graphical installer (OpenSolaris gui-install on GTK 3) | CI installs through the GUI (test mode), then boots the result to the login screen |
| AArch64 | Packages and ISO built in CI on an Arch Linux ARM root; CI boots the live desktop (virtio-gpu) and installs to ZFS, then boots the result through ZFSBootMenu to the login screen on a firmware-only framebuffer (ramfb). CI also installs with the graphical installer, and enables Secure Boot on an installed system (`opensun-secureboot enable`) and boots it with Secure Boot enforced (AAVMF). The ISO is not signed for Secure Boot. Runs under emulation in CI (QEMU TCG); newer and less tested on real hardware than x86_64 |
| OpenSun desktop, based on GNOME 2.32 (GTK 2) | Built: GTK 2 with Nimbus's engine, the GNOME 2 platform, the desktop (Metacity, panel, session, settings daemon, Nautilus, terminal, control center) and its applications, with OpenSun OS's defaults in `opensun-gnome2`. It is the desktop on the ISO and the one both installers install. CI logs in to it on an installed system, and restarts and powers off the machine from its shutdown dialog (gnome-session through logind). It replaces MATE, which is deprecated since 1.0 |
| Science and engineering tools | `opensun-science`, `opensun-engineering`, `lc3tools`/`lc3tools-gui`, and on x86_64 `opensun-matlab` and `opensun-vivado`: offered by both installers (downloaded during installation). CI installs them and runs Octave, SciPy, R, an LC-3 program, a Verilog simulation and the Arm compiler |
| Printing and Bluetooth | CUPS (Print Settings), Gutenprint, Avahi, Blueman, on the ISO and on updated systems |
| Apache OpenOffice 4.1.17 | In the `[opensun]` repository (`doas pacman -S openoffice`). x86_64: Apache's build. AArch64: built from source with OpenSun OS's port (OpenOffice's own UNO bridge test passes; installed in an Arch Linux ARM root under qemu-user, Writer opens and edits a document). Too big for the ISO (2 GiB limit) |
| Updates (`[opensun]` repository) | Signed packages published by CI to GitHub releases after the tests pass; the install test checks that the installed system verifies them |
| CI (`.github/workflows/iso.yml`) | Builds, boots and installs both architectures; publishes both ISOs on `v*` tags (0.x tags as pre-releases) |

## Layout

```
archiso/                 live/install medium (archiso profile)
packages/
  nimbus-gtk-theme/      Nimbus GTK 3, Metacity and icon themes
  gnome-disk-utility2/   GNOME 2.32's Disk Utility (GTK 2), moved to udisks 2: on the ISO
  gnome-disk-utility/    Disks 46.1 (GTK 3) with a normal title bar: the alternative
  gnome-help2/           help window and manuals of the GNOME 2.32 desktop
  opensun-branding/       os-release identity, OpenSun logo, shared Nimbus defaults
  opensun-desktop/        LightDM greeter, printing, Bluetooth; mate-to-opensun
  opensun-chime/          the startup chime, played when the desktop starts
  opensun-server/         server services (Apache, PostgreSQL, mail, RADIUS)
  apache-mod-bw/         Apple's mod_bw bandwidth module for Apache 2.4
  chatserver/            Apple's ChatServer (jabberd2 XMPP) with PAM sign-in, systemd
  opensun-applefs/        Apple disks: hfsprogs, apfsprogs, linux-apfs-rw-dkms
  opensun-installer/      voltos-install (the installation itself) and the text installer
  opensun-gui-install/    the OpenSolaris graphical installer, ported to GTK 3
  opensun-live/           live user, autologin helpers, unattended install
  opensun-zfs-snapshots/  pacman hook: snapshot before every transaction
  opensun-secureboot/     Secure Boot enrolment and signing (sbctl)
  opensun-keyring/        the OpenSun OS package signing key, for pacman-key
  zfs-utils/, zfs-dkms/  OpenZFS 2.4.4 (from the AUR recipes)
  zfsbootmenu-efi/       ZFSBootMenu 3.1.0 release EFI (x86_64)
  zfsbootmenu/           ZFSBootMenu built with generate-zbm (AArch64)
  perl-boolean/          Perl module generate-zbm needs
  linux-lts-aarch64/     the LTS kernel for AArch64
tools/
  build-packages.sh      build packages into out/repo (out/repo-aarch64)
  build-iso.sh           build out/opensun-os-YYYY.MM.DD-<arch>.iso
  alarm-buildroot.sh     create an Arch Linux ARM root to build AArch64 in
  alarm-chroot.sh        run a command in that root
  smoke-qemu.sh          boot / install tests in QEMU
  mac-qemu.sh            try an ISO or installed system in a QEMU window on a Mac
  make-repo-key.sh       create the OpenSun OS package signing key (run once)
  publish-repo.sh        publish the package repository (CI)
```

## Downloading

Releases are on the [releases page](https://github.com/abdonmorales/voltOS/releases):
`opensun-os-<date>-x86_64.iso` and `opensun-os-<date>-aarch64.iso`
(`voltos-<date>-...` up to 0.3.0), with their
checksums (`SHA256SUMS`, `SHA256SUMS-aarch64`) and the checksums' signatures
(`.asc`) by the VoltOS signing key, the key installed systems trust for
updates:

```
5580 7487 EFAB 5F26 D4A3  2EFF 48A0 A16B EDE3 47A7
VoltOS Package Signing Key 2026
```

To check a download (the key is also attached to each release as
`voltos-signing-key.asc`; compare its fingerprint with the one above):

```sh
gpg --import voltos-signing-key.asc
gpg --verify SHA256SUMS.asc SHA256SUMS
sha256sum --check --ignore-missing SHA256SUMS
```

Write the ISO to a USB stick (`dd`, or any image writer), turn Secure Boot off
in the firmware settings, and boot it in UEFI mode (x86_64 also boots with
BIOS).

## Building

On Arch Linux:

```sh
sudo tools/install-build-deps.sh
sudo make iso            # packages, then the ISO in out/
make smoke               # boot the live desktop under UEFI in QEMU
make smoke-install       # unattended ZFS install, then boot it to the login screen
SMOKE_SECBOOT=1 make smoke-install   # ...then enable Secure Boot and boot again
```

On any other Linux host with Docker:

```sh
make docker-iso
```

For AArch64, on an AArch64 Linux host (or x86_64 with qemu-user-static
binfmt support):

```sh
sudo tools/alarm-buildroot.sh /var/tmp/alarm
sudo tools/alarm-chroot.sh /var/tmp/alarm 'cd /voltos && tools/build-packages.sh && tools/build-iso.sh'
```

Building and testing in QEMU without KVM works, but the desktop is slow
there; use a host with `/dev/kvm` for interactive testing.

### QEMU on Apple Silicon

Install QEMU with `brew install qemu`. The AArch64 image uses Apple's
Hypervisor.framework (HVF). The x86_64 image runs under slower emulation.

Use your ISO filename in the first command. Install to the virtual disk,
shut down, then run the second command. Keep `aarch64` in the disk name
so the launcher selects the right architecture on the next boot.

```sh
tools/mac-qemu.sh opensun-os-2026.12.30-aarch64.iso opensun-aarch64.qcow2
tools/mac-qemu.sh opensun-aarch64.qcow2
```

For an existing ARM disk named `voltos.qcow2`, run
`MAC_QEMU_ARCH=aarch64 tools/mac-qemu.sh voltos.qcow2`.

If the launcher cannot find `edk2-arm-vars.fd` when creating a VM, check
`$(brew --prefix qemu)/share/qemu/`. Homebrew QEMU 11.2.0 supplies
`edk2-aarch64-vars.fd`. Use that filename for the AArch64 `vars_template`
in `tools/mac-qemu.sh`. Keep any existing `.vars.fd` file for your disk.

#### Installed system hangs after ZFSBootMenu

If the live desktop works but the installed system hangs or reboots with
multiple CPUs, the serial log may show `CPU1: failed to come online`
followed by a kernel panic. This happened with OpenSun OS 1.0.0 Beta 1
and Homebrew QEMU 11.2.0 on Apple Silicon.

**Keep four virtual CPUs and limit only ZFSBootMenu to one.** Shut down
the VM and add this option to your existing `qemu-system-aarch64` command,
keeping `-accel hvf -cpu host -smp 4`.

```sh
-smbios type=11,value=io.systemd.stub.kernel-cmdline-extra=maxcpus=1
```

If you use [tools/mac-qemu.sh](tools/mac-qemu.sh), insert this block just
before the final `exec` in your local copy, then start the disk without
the ISO.

```bash
if [ "$arch" = aarch64 ] && [ "$accel" = hvf ] && [ -z "$iso" ]; then
    args+=(-smbios type=11,value=io.systemd.stub.kernel-cmdline-extra=maxcpus=1)
fi
```

ZFSBootMenu runs its own Linux kernel and starts OpenSun with `kexec`.
The symptoms match a [QEMU HVF issue with restarting secondary CPUs](https://www.mail-archive.com/qemu-devel%40nongnu.org/msg1238800.html).
The [EFI stub](https://man7.org/linux/man-pages/man7/systemd-stub.7.html#SMBIOS_TYPE_11_STRINGS)
passes `maxcpus=1` to the boot menu, leaving the other CPUs for OpenSun
to start for the first time. Putting `maxcpus=1` on the installed kernel's
command line would limit OpenSun itself.

After login, run `cat /sys/devices/system/cpu/online` in OpenSun. With
four CPUs it should print `0-3`. To retest after a QEMU update, remove
the added option or block and boot again.

## Server services (experimental)

The server set is **experimental (alpha)**: OpenSun OS follows Arch Linux's
rolling updates, which are not held back for servers, so expect to check
your services after each update.

`doas pacman -Syu opensun-server` installs the services of OS X Server 3.0.2
as current packages: Apache (with Apple's `mod_bw` bandwidth module),
ChatServer (Apple's XMPP server: jabberd2 with auto-buddy groups and sign-in
with system accounts in the `chat` group), PostgreSQL, Dovecot with Sieve, SpamAssassin, ClamAV and FreeRADIUS.  None of
them is enabled; the package prints how to start each one.

## Apple disks

`doas pacman -Syu opensun-applefs` adds HFS+ (the kernel's `hfsplus`
driver with `mkfs.hfsplus` and `fsck.hfsplus`) and APFS (the
`linux-apfs-rw` module, built by DKMS, with `apfsck` and `mkapfs`).  APFS
volumes mount read-only; `-o readwrite` turns on its experimental write
support, which can corrupt the volume.  HFS+ writes only to volumes without
a journal.

## Startup chime

The desktop plays a short chime when the session starts. The chime is fixed:
OpenSun OS has no setting to replace or turn it off.

## Boot loaders

| Stage | Boot loader | Why |
| --- | --- | --- |
| Live ISO, BIOS | syslinux | archiso's standard BIOS path for CD/USB |
| Live ISO, UEFI | systemd-boot | archiso's standard UEFI path; simple, no ZFS needed on the medium |
| Installed system | ZFSBootMenu (UEFI) | Reads kernels straight from ZFS boot environments |

ZFSBootMenu is a small Linux system packaged as one EFI executable, which
the firmware starts directly from the EFI system partition. It imports the
pool, finds every boot environment (and its snapshots), and loads
`/boot/vmlinuz-linux-lts` and the initramfs from inside the chosen one with
kexec. Because the kernel lives in the boot environment rather than on the
ESP, rolling back or cloning a boot environment also rolls back its kernel,
and no boot-loader configuration has to be regenerated after upgrades.
Press Escape at its countdown to pick another boot environment or snapshot.

GRUB was not used for installed systems: its own ZFS driver lags OpenZFS
features, and it has no built-in notion of boot environments.

## AArch64

Arch Linux has no official AArch64 port, so OpenSun OS for ARM sits on
[Arch Linux ARM](https://archlinuxarm.org) with three differences:

- **Kernel.** Arch Linux ARM ships only the newest mainline kernel, which
  OpenZFS does not support yet. OpenSun OS builds the same `linux-lts` series as
  x86_64 for AArch64 (Arch Linux ARM's generic multi-platform configuration),
  under the same package names, so the installer and DKMS work unchanged.
- **ZFSBootMenu.** There is no upstream AArch64 release EFI. The
  `zfsbootmenu` package runs `generate-zbm` on the installed system, using the
  installed kernel, its ZFS module and systemd's EFI stub, and a pacman hook
  rebuilds it after kernel or OpenZFS updates (and re-signs it when Secure
  Boot signing is set up).
- **Boot.** The live medium boots with UEFI only (systemd-boot, the
  removable-media path `EFI/BOOT/BOOTAA64.EFI`); installed systems boot
  ZFSBootMenu from the same paths as on x86_64.

`archiso` and `dkms` are architecture-independent packages that Arch Linux
ARM does not carry; `tools/alarm-buildroot.sh` takes them from Arch Linux and
checks their signatures against `archlinux-keyring`.

## The installer

`packages/opensun-gui-install/gui-install` is the OpenSolaris (Caiman)
graphical installer from OpenIndiana's slim_source, under the CDDL. Its
screens are kept; what is Solaris-specific underneath was replaced:

- **UI files and toolkit.** libglade files were converted to GtkBuilder
  (`tools/glade2builder.py`) and the code builds against GTK 3 through two
  small compatibility headers; the world map draws with cairo. The same
  sources are meant to build against GTK 2 for the OpenSun desktop.
- **Back end.** Solaris's liborchestrator becomes a Linux implementation of
  the same API: disks come from `lsblk`, and "Install" runs
  `pkexec voltos-install --config FILE` and turns its progress messages into
  the progress bar and slideshow. Time zones come from the IANA tz database.
- **OpenSun OS choices.** Whole-disk installs only (the fdisk partition editor and
  the upgrade screens are gone), no root password (the account created on the
  Users screen administers the system with doas), OpenSun OS branding, help and
  slides. The Users screen also picks the optional science and
  engineering tools, which are downloaded at the end of the installation
  (`voltos-install`'s `SCIENCE` and `ENGINEERING`). Without a connection the
  installation still completes and says what is missing and why; `doas voltos-finish-install`
  installs it later from the installed system. Failed downloads are retried.

## Firefox and online accounts

Update an installed OpenSun desktop with `doas pacman -Syu` and restart Firefox.
Metacity draws the title bar. Firefox uses the GTK theme's scrollbar colors
and accent, with visible tracks, square thumbs and arrow buttons where the
theme supplies them. You can still change Firefox's appearance. If you maintain
your own `/etc/firefox/policies/policies.json`, merge the desktop defaults from
pacman's `policies.json.pacnew`.

Open **System → Preferences → Online Accounts**, choose a provider, and sign in.
Enable the services you want for that account. Open **Applications → Office →
Evolution** for mail and calendars. An organization's Microsoft 365 tenant may
require its administrator's consent.

| Account | Mail and calendars | Notes | Cloud files |
| --- | --- | --- | --- |
| Google | Gmail and Google Calendar in Evolution | Google Keep in the Office menu opens your synced notes in the browser | Google Drive in Cloud Drives |
| Microsoft 365 | Outlook mail and calendars in Evolution | Microsoft OneNote in the Office menu opens your notebooks in the browser | Enable Files and open OneDrive in the file manager |
| Nextcloud or WebDAV | CalDAV calendars in Evolution. Add IMAP/SMTP separately for mail | In Evolution, choose **File → New → Memo List → WebDAV Notes** and enter your notes folder's WebDAV URL | Enable Files and open the account in the file manager |

For Google Drive or another rclone provider, open **Applications → Internet →
Cloud Drives**, select **Configure cloud drives…**, and create a named remote.
Choose `drive` for Google Drive or `onedrive` for OneDrive, and authorize it
in your browser. Reopen **Cloud Drives** and select its name. Files open in
Nautilus. You can save plain-text or Markdown notes there from gedit. Changes
upload after you close the file, so allow uploads to finish before logging out.
Cloud Drives and the Keep and OneNote web apps each use their provider's own
sign-in. Only accounts you connect are used.

## Telemetry

OpenSun OS collects nothing, and `opensun-branding` turns off what the software
it ships would send by itself:

- **Firefox**: telemetry, studies, settings changed remotely by Mozilla
  (rollouts), sponsored shortcuts and stories, and the
  parts of address-bar suggestions that go to Mozilla
  (`/etc/firefox/policies/policies.json`; edit it to change this, updates keep
  your version), and the crash reporter (`/etc/profile.d/voltos-privacy.sh`).
  Firefox still contacts servers for its features: among others, it looks for
  Wi-Fi login pages, updates its lists of dangerous sites, and suggests
  searches as you type.
- **NetworkManager**: the connectivity check, which asked
  `ping.archlinux.org` for a page every few minutes. To turn it on, put
  `[connectivity]` and `enabled=true` in
  `/etc/NetworkManager/conf.d/connectivity.conf`.

The clock is still set over the network (`systemd-timesyncd`), and `pacman`
contacts its mirrors when you run it. JupyterLab asks before it fetches news.
Two programs you can install yourself report usage to their makers: MATLAB
(turn it off in MATLAB's Preferences) and Vivado, where AMD lets only GOLD
licenses turn it off (`telemetry_data -disable` in the Tcl Console).

## MATLAB, Vivado and LC-3

- **MATLAB** (x86_64): menu **Install MATLAB**, or
  `doas opensun-matlab-install [--release R2026b] [--products "MATLAB Simulink"]`.
  It downloads MathWorks' package manager, `mpm`, and installs into
  `/opt/MATLAB/<release>`; MATLAB activates with your MathWorks account
  (personal, campus or trial license) when it first starts. `opensun-matlab`
  brings the libraries MathWorks lists for Ubuntu, and MATLAB uses Arch's
  C++ runtime instead of its older copy.
- **Vivado** (x86_64): download AMD's Unified Installer for Linux
  (`FPGAs_AdaptiveSoCs_Unified_SDI_*_Lin64.bin`, free AMD account) from
  [AMD's download page](https://www.xilinx.com/support/download.html), then
  menu **Install Vivado** (or `opensun-vivado-install <file>`), and choose
  `/opt/Xilinx`. `opensun-vivado` brings `libtinfo.so.5`
  (`ncurses5-compat-libs`) and other libraries Vivado loads, and udev rules
  that let the logged-in user program Digilent and AMD boards and cables
  (Basys 3, Nexys, Arty, Zybo) without AMD's cable drivers.
- **LC-3**: `lc3tools` has the command-line `lc3-assembler` and
  `lc3-simulator`, and the grader framework (`/usr/share/lc3tools/test`);
  `lc3tools-gui` (x86_64) is LC3Tools' editor and simulator, run by Arch's
  Electron.

## Design notes

- **Kernel.** OpenSun OS uses `linux-lts`. ZFS is an out-of-tree module (its
  CDDL licence is incompatible with the kernel's GPL), and OpenZFS releases
  can lag new kernels. The LTS kernel keeps the ZFS module (rebuilt by DKMS)
  supported across updates.
- **Pool layout.** `voltos-install` creates:

  ```
  zroot                    pool (feature set pinned to zol-0.8, lz4
                           compression: ZFSBootMenu can always import it,
                           and illumos's ZFS knows the same features)
  zroot/ROOT/voltos        boot environment, mounted at /, contains /boot
  zroot/home               /home, shared by all boot environments
  ```

  ZFSBootMenu is installed to the EFI system partition as
  `EFI/zbm/zfsbootmenu.EFI` (plus the removable-media fallback path). Installs
  require UEFI; the live ISO itself boots on BIOS and UEFI.
- **Identity.** `filesystem` owns `/usr/lib/os-release` and `/etc/issue`;
  `opensun-branding` re-applies the OpenSun OS versions from a pacman hook
  whenever they change.
- **OpenSun, the desktop.** OpenSun OS's desktop based on GNOME 2.32, on GTK 2,
  with Nimbus's original GTK 2 engine, built as OpenSun OS's own packages (Arch
  no longer ships GTK 2 or any of GNOME 2). OpenSun is OpenSun OS's own name for
  it and is not an official GNOME release; the packages keep their names.
  `opensun-gnome2` brings the whole desktop and sets its look (Nimbus, the
  blue gradient, desktop icons) as GConf defaults. The panel's menu carries
  its logo, and LightDM's GTK greeter uses Nimbus too. It runs on X11. GTK 3
  programs use Nimbus's GTK 3 theme, and the few GTK 4/libadwaita programs get
  Nimbus colours from `~/.config/gtk-4.0/gtk.css` in new accounts. Its
  packages take the names of GNOME 3's (Metacity, gnome-panel, gnome-session,
  the settings daemon, Nautilus), so it cannot be installed beside GNOME or
  GNOME Flashback.
  In the OpenSun session GNOME 2's own applications are the defaults,
  built as OpenSun OS packages from GNOME's 2.30/2.32 releases: Nautilus
  (folders and the desktop), GNOME Terminal, gedit (on GtkSourceView 2),
  Eye of GNOME, Evince, File Roller, gcalctool, System Monitor (on
  gtkmm 2.24) and GNOME Utilities (Screenshot, Dictionary, Disk Usage
  Analyzer, Search for Files, System Log), with File Roller's and Evince's
  Nautilus extensions (Extract Here and Compress, document properties).
  Notifications come from GNOME's notification-daemon and password prompts
  from polkit-gnome. The session's volume
  control (GNOME Media 2.32's, on PulseAudio/PipeWire), screensaver and
  locker (GNOME Screensaver 2.30) and power management (GNOME Power
  Manager 2.32: battery, lid, brightness, suspend and hibernate) are
  GNOME 2's too, patched to use logind and today's UPower where they used
  ConsoleKit and UPower 0.9. gedit's spell checker runs on Enchant 2. Left
  out of the GNOME 2 applications: Python plugins (PyGTK), Eye of GNOME's
  colour management (Little CMS 1), GNOME Media's sound recorder (GStreamer
  0.10) and the power statistics' processor wakeups (gone from UPower).
  The session uses logind, not ConsoleKit, for log out, restart, power off
  and suspend. Help > Contents opens the applications' original manuals
  in `gnome-help2`, a GTK 2 help window written for this desktop (GNOME 2's
  own, Yelp 2, needs a Mozilla engine that no longer exists).
- **MATE, deprecated.** MATE was the desktop before 1.0. It is not on the ISO
  or in the installers any more, and OpenSun OS no longer supports it. Installations
  that have it move to OpenSun when they are converted (below); home
  directories are left alone.
- **Office suite.** Apache OpenOffice, the line of Sun's StarOffice and
  OpenOffice.org, in /opt/openoffice4. It draws with GTK 2, so it matches
  the desktop; its launcher asks for that look in other desktops too, where
  OpenOffice would otherwise fall back to its plain X11 one. On x86_64 it
  is repackaged from Apache's own Linux build. Apache publishes no AArch64
  build and OpenOffice 4.1 does not support the CPU, so there it is built
  from Apache's source release with OpenSun OS's port
  (`packages/openoffice/0001-Linux-AArch64-port.patch`): the platform for
  OpenOffice's build system, and a C++ UNO bridge for the AArch64 calling
  convention (AAPCS64), the assembler-level code every OpenOffice
  component calls through. `packages/openoffice/aarch64-bridge-test.cxx`
  tests it against GCC-compiled virtual calls; OpenOffice's own bridge
  test runs in the build. `0002-Build-with-GCC-16.patch` and the recipe
  make 2010s code build with today's compilers. The build takes over an
  hour on GitHub's ARM runner, so it has its own workflow
  (`openoffice-aarch64.yml`); the ISO workflow publishes the result. It
  is installed from the repository, not the ISO, which has no room for it.
- **Secure Boot.** Installed systems: firmware -> signed ZFSBootMenu ->
  signed kernel. The firmware checks ZFSBootMenu, and `opensun-secureboot`
  signs both, but do not rely on ZFSBootMenu refusing an unsigned kernel:
  that needs kernel lockdown, which OpenSun OS does not turn on (the AArch64
  kernel is built without it). Put the firmware in Setup Mode first. The live ISO: see below.
- **Unattended installs.** Booting the live medium with
  `voltos.autoinstall=/dev/DISK` installs to that disk without asking, with
  user `volt` / password `volt`. It exists for CI and mass deployment; never
  use it on a machine whose disk you need.

## Secure Boot and the live ISO

The live ISO is not signed for Secure Boot. Turn Secure Boot off in the
firmware settings before booting it; with Secure Boot on, the firmware refuses
the medium. After installing, `doas opensun-secureboot enable` turns Secure
Boot on for the installed system with your own keys (put the firmware in Setup
Mode first).

## Administrator access: doas

OpenSun OS uses [doas](https://github.com/Duncaen/OpenDoas) instead of sudo.
The account made at installation is in `wheel`, which `/etc/doas.conf`
allows to run commands as root (`doas pacman -Syu`); root itself is locked.
The `opensun-doas` package provides it, replaces sudo on systems that had it
(`pacman -Syu` offers the swap) and keeps a small `sudo` command that hands
the usual forms (`sudo cmd`, `-u user`, `-i`/`-s`, `-n`) to doas, so scripts,
`makepkg -s` and AUR helpers keep working. Graphical prompts (the installer,
settings) use polkit as before.

## Updates

Installed systems get OpenSun OS's own packages (OpenZFS, ZFSBootMenu, Nimbus,
the `opensun-*` packages, and on AArch64 the kernel) from the `[opensun]`
repository, which the installer adds to `/etc/pacman.conf` ahead of `[core]`:

```ini
[opensun]
SigLevel = Required DatabaseRequired
Server = https://github.com/abdonmorales/voltOS/releases/download/repo-$arch
```

Everything else comes from Arch Linux (Arch Linux ARM on AArch64) as usual,
so `pacman -Syu` updates both.

Installations from before 1.0 have `voltos-*` packages and a `[voltos]`
repository (the same files, still published under that name). `doas pacman
-Syu` replaces the packages (`packages/voltos-transition`), and
`opensun-convert` does the rest once, in the background and at the next
start, and removes itself. What it did: `journalctl -u opensun-convert
-u opensun-convert-boot` and `/var/log/mate-to-opensun.log`.

Every pacman transaction first snapshots the boot environment
(`opensun-zfs-snapshots`; the newest ten are kept as
`zroot/ROOT/voltos@pacman-<date>`), so an update that goes wrong is undone
by booting that snapshot from ZFSBootMenu, or with `zfs rollback`.

The root file system needs the ZFS module, which DKMS builds for each
kernel, and each OpenZFS release supports kernels up to a version of its
own. `zfs-dkms` depends on a `linux-lts` below the first one it does not
support, so when Arch moves to a kernel OpenZFS cannot build for yet,
`pacman -Syu` stops with "installing linux-lts (…) breaks dependency
'linux-lts<…' required by zfs-dkms" instead of leaving a system that cannot
mount its root. Until OpenSun OS publishes a `zfs-dkms` for the new kernel,
update everything else:

```sh
doas pacman -Syu --ignore linux-lts,linux-lts-headers
```

**x86_64 systems installed before November 13, 2026** got Arch Linux's stock
mirrorlist, which lists every server commented out, so `pacman -Syu` stops
with "no servers configured for repository". Add a server once (AArch64
systems are not affected):

```sh
echo 'Server = https://geo.mirror.pkgbuild.com/$repo/os/$arch' | doas tee -a /etc/pacman.d/mirrorlist
```

Newer ISOs, and systems installed from them, start with Arch's geo-routed
mirror and two fallbacks (`archiso/airootfs/etc/pacman.d/mirrorlist`);
`reflector` ranks mirrors from where you are.

The repository is the files of two GitHub releases, `repo-x86_64` and
`repo-aarch64`, which CI updates on every push to `main` once that
architecture's build and tests have passed (`tools/publish-repo.sh`). A
package file that is already published is never replaced, so **to ship a
change, bump the package's `pkgver` or `pkgrel`**; a rebuild of an unchanged
version is not published. Old versions are removed when the database stops
listing them.

A CI run of an older commit that finishes after a newer one publishes nothing:
each release's notes record the commit it was published from. To go back to an
older version, revert the change on `main`.

Packages and the database are signed with the OpenSun OS package key; the
`opensun-keyring` package carries its public half and `pacman-key --populate`
trusts it. CI needs one secret, `VOLTOS_REPO_KEY`. Create it once, on your own
machine:

```sh
tools/make-repo-key.sh                       # -> repo-key/voltos-repo.{key,asc}
gh secret set VOLTOS_REPO_KEY --repo abdonmorales/voltOS < repo-key/voltos-repo.key
```

Keep `voltos-repo.key` offline after that: anyone holding it can publish
packages that every OpenSun OS system installs. If the key is ever replaced, bump
`opensun-keyring`'s `pkgver`. Without the secret (forks, local builds) the
packages are unsigned, there is no `opensun-keyring`, and installed systems do
not get the `[opensun]` repository.

A system installed before the repository existed can add it by hand (check
the fingerprint against the one `tools/make-repo-key.sh` printed):

```sh
curl -fLO https://github.com/abdonmorales/voltOS/releases/download/repo-$(uname -m)/voltos-repo.asc
doas pacman-key --add voltos-repo.asc
doas pacman-key --lsign-key <fingerprint>
# add the [opensun] section above to /etc/pacman.conf, before [core], then:
doas pacman -Sy opensun-keyring
```

## Credits

- Nimbus theme: Sun Microsystems, the OpenIndiana project, and contributors
  (see `packages/nimbus-gtk-theme`).
- OpenZFS packaging recipes adapted from the AUR `zfs-utils` and `zfs-dkms`
  packages (maintainers credited in each `PKGBUILD`).
- ZFSBootMenu: the zbm-dev project (MIT).
- OpenSun emblem: Abdon Morales (see `packages/opensun-branding`).
