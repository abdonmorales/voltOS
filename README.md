# OpenSun OS

OpenSun OS is an Arch Linux–based desktop distribution with:

- **A GNOME 2-lineage desktop with the Nimbus look.** The desktop is
  [MATE](https://mate-desktop.org), the continuation of GNOME 2 that
  OpenIndiana also ships, with the Sun/OpenSolaris Nimbus GTK theme, Metacity
  window theme and icon set from
  [abdonmorales/nimbus](https://github.com/abdonmorales/nimbus). LightDM
  offers **GNOME Flashback (Metacity)** as a fallback session.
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
- **Secure Boot, with your own keys.** `doas voltos-secureboot enable` enrols
  machine-owner keys (plus Microsoft's) and signs ZFSBootMenu and the kernels;
  updates are re-signed automatically.
- **Tools for science and engineering, on request.** The installer can add
  `voltos-science` (GNU Octave, Python with Jupyter and the SciPy stack, R,
  Maxima) and `voltos-engineering` (UT Austin's LC3Tools for the LC-3,
  Icarus Verilog, Verilator, Yosys, GTKWave, ngspice, the Arm embedded
  toolchain, OpenOCD). On x86_64 they also bring **Install MATLAB** and
  **Install Vivado** to the menu, which install MathWorks' and AMD's
  software (not redistributable) with the vendors' own installers, for
  those licensed to use it.

OpenSun OS is built for x86_64 (UEFI and BIOS) and, as a newer port, AArch64
(64-bit ARM with UEFI). The logo is currently Tux. See `ROADMAP.md` for
what 1.0 means, the upgrade guide and the support policy.

## Status

| Piece | State |
| --- | --- |
| Package repository (`packages/`), incl. OpenZFS 2.4.4 | Builds on Arch Linux |
| Live ISO, MATE + Nimbus (`archiso/`) | Working: CI boots the live MATE desktop (UEFI and BIOS) and opens the installer, disks and file manager |
| Installer to ZFS + ZFSBootMenu | `make smoke-install`: unattended install, then the installed system boots from ZFS through ZFSBootMenu to the login screen |
| Live ISO on BIOS | Boots to the live desktop under SeaBIOS in QEMU (CI) |
| Graphical installer (OpenSolaris gui-install on GTK 3) | CI installs through the GUI (test mode), then boots the result to the login screen |
| AArch64 | Packages and ISO built in CI on an Arch Linux ARM root; CI boots the live desktop (virtio-gpu) and installs to ZFS, then boots the result through ZFSBootMenu to the login screen on a firmware-only framebuffer (ramfb). CI also installs with the graphical installer, and enables Secure Boot on an installed system (`voltos-secureboot enable`) and boots it with Secure Boot enforced (AAVMF). The ISO is signed with Fedora's shim-aa64 (Microsoft UEFI CA 2023) when the signing secrets are set. Runs under emulation in CI (QEMU TCG); newer and less tested on real hardware than x86_64 |
| OpenSun desktop, based on GNOME 2.32 (GTK 2) | Built: GTK 2 with Nimbus's engine, the GNOME 2 platform, the desktop (Metacity, panel, session, settings daemon, Nautilus, terminal, control center) and its applications, with OpenSun OS's defaults in `voltos-gnome2`. Both installers offer it as the desktop (downloaded during installation: it does not fit on the ISO). CI installs it that way, logs in to an OpenSun session, and restarts and powers off the machine from its shutdown dialog (gnome-session through logind). MATE stays the default |
| Science and engineering tools | `voltos-science`, `voltos-engineering`, `lc3tools`/`lc3tools-gui`, and on x86_64 `voltos-matlab` and `voltos-vivado`: offered by both installers (downloaded during installation). CI installs them and runs Octave, SciPy, R, an LC-3 program, a Verilog simulation and the Arm compiler |
| Printing and Bluetooth | CUPS (Print Settings), Gutenprint, Avahi, Blueman, on the ISO and on updated systems |
| Apache OpenOffice 4.1.17 | In the `[voltos]` repository (`doas pacman -S openoffice`). x86_64: Apache's build. AArch64: built from source with OpenSun OS's port (OpenOffice's own UNO bridge test passes; installed in an Arch Linux ARM root under qemu-user, Writer opens and edits a document). Too big for the ISO (2 GiB limit) |
| Updates (`[voltos]` repository) | Signed packages published by CI to GitHub releases after the tests pass; the install test checks that the installed system verifies them |
| CI (`.github/workflows/iso.yml`) | Builds, boots and installs both architectures; publishes both ISOs on `v*` tags (0.x tags as pre-releases) |

## Layout

```
archiso/                 live/install medium (archiso profile)
packages/
  nimbus-gtk-theme/      Nimbus GTK 3, Metacity and icon themes
  gnome-disk-utility/    Disks 46.1 with a normal title bar, for the GNOME 2 look
  gnome-help2/           help window and manuals of the GNOME 2.32 desktop
  voltos-branding/       os-release identity, Tux logo, shared Nimbus defaults
  voltos-desktop/        MATE + GNOME Flashback defaults, LightDM greeter
  voltos-chime/          the startup chime, played when the desktop starts
  voltos-server/         server services (Apache, PostgreSQL, mail, RADIUS)
  apache-mod-bw/         Apple's mod_bw bandwidth module for Apache 2.4
  chatserver/            Apple's ChatServer (jabberd2 XMPP) with PAM sign-in, systemd
  voltos-applefs/        Apple disks: hfsprogs, apfsprogs, linux-apfs-rw-dkms
  voltos-installer/      voltos-install (the installation itself) and the text installer
  voltos-gui-install/    the OpenSolaris graphical installer, ported to GTK 3
  voltos-live/           live user, autologin helpers, unattended install
  voltos-zfs-snapshots/  pacman hook: snapshot before every transaction
  voltos-secureboot/     Secure Boot enrolment and signing (sbctl)
  voltos-keyring/        the OpenSun OS package signing key, for pacman-key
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
  sign-iso.sh            sign the ISO for Secure Boot (shim + OpenSun OS key)
  make-secureboot-key.sh create the OpenSun OS Secure Boot key (run once)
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

Write the ISO to a USB stick (`dd`, or any image writer) and boot it in UEFI
mode (x86_64 also boots with BIOS).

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

On a Mac with Apple silicon, the AArch64 ISO runs at full speed in a window,
with sound (Homebrew's QEMU, `brew install qemu`):

```sh
tools/mac-qemu.sh opensun-os-<date>-aarch64.iso voltos.qcow2   # live desktop; install to voltos.qcow2
tools/mac-qemu.sh voltos.qcow2                              # boot what was installed
```

The x86_64 ISO works the same way, emulated and much slower.

## Server services (experimental)

The server set is **experimental (alpha)**: OpenSun OS follows Arch Linux's
rolling updates, which are not held back for servers, so expect to check
your services after each update.

`doas pacman -Syu voltos-server` installs the services of OS X Server 3.0.2
as current packages: Apache (with Apple's `mod_bw` bandwidth module),
ChatServer (Apple's XMPP server: jabberd2 with auto-buddy groups and sign-in
with system accounts in the `chat` group), PostgreSQL, Dovecot with Sieve, SpamAssassin, ClamAV and FreeRADIUS.  None of
them is enabled; the package prints how to start each one.

## Apple disks

`doas pacman -Syu voltos-applefs` adds HFS+ (the kernel's `hfsplus`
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

`packages/voltos-gui-install/gui-install` is the OpenSolaris (Caiman)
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
  slides. The Users screen also picks the desktop (MATE or OpenSun) and
  the optional science and engineering tools; what is not on the ISO is
  downloaded at the end of the installation (`voltos-install`'s `DESKTOP`,
  `SCIENCE` and `ENGINEERING`). Without a connection the installation still
  completes, with MATE, and says what is missing and why; `doas voltos-finish-install`
  installs it later from the installed system. Failed downloads are retried.

## MATLAB, Vivado and LC-3

- **MATLAB** (x86_64): menu **Install MATLAB**, or
  `doas voltos-matlab-install [--release R2026b] [--products "MATLAB Simulink"]`.
  It downloads MathWorks' package manager, `mpm`, and installs into
  `/opt/MATLAB/<release>`; MATLAB activates with your MathWorks account
  (personal, campus or trial license) when it first starts. `voltos-matlab`
  brings the libraries MathWorks lists for Ubuntu, and MATLAB uses Arch's
  C++ runtime instead of its older copy.
- **Vivado** (x86_64): download AMD's Unified Installer for Linux
  (`FPGAs_AdaptiveSoCs_Unified_SDI_*_Lin64.bin`, free AMD account) from
  [AMD's download page](https://www.xilinx.com/support/download.html), then
  menu **Install Vivado** (or `voltos-vivado-install <file>`), and choose
  `/opt/Xilinx`. `voltos-vivado` brings `libtinfo.so.5`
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
  zroot                    pool (feature set pinned to openzfs-2.2-linux
                           so ZFSBootMenu can always import it)
  zroot/ROOT/voltos        boot environment, mounted at /, contains /boot
  zroot/home               /home, shared by all boot environments
  ```

  ZFSBootMenu is installed to the EFI system partition as
  `EFI/zbm/zfsbootmenu.EFI` (plus the removable-media fallback path). Installs
  require UEFI; the live ISO itself boots on BIOS and UEFI.
- **Identity.** `filesystem` owns `/usr/lib/os-release` and `/etc/issue`;
  `voltos-branding` re-applies the OpenSun OS versions from a pacman hook
  whenever they change.
- **Desktop.** MATE is the default session: Marco draws window frames with
  the Nimbus Metacity theme, and MATE's GTK 3 applications, Caja's desktop
  and the panel follow the Nimbus GTK theme and icons (Nimbus ships MATE
  styling). The Applications menu carries the OpenSun OS logo. LightDM's GTK
  greeter uses Nimbus too. GNOME Flashback (gnome-panel + Metacity) is the
  fallback session, picked from the greeter's session menu. Both run on
  X11. The few GTK 4/libadwaita programs (such as the installer) get
  Nimbus colours from `~/.config/gtk-4.0/gtk.css` in new accounts.
- **OpenSun.** OpenSun OS's desktop based on GNOME 2.32, on GTK 2, with Nimbus's original
  GTK 2 engine, built as OpenSun OS's own packages (Arch no longer ships GTK 2
  or any of GNOME 2). OpenSun is OpenSun OS's own name for it and is not an
  official GNOME release; the packages keep their names. Its window manager and panel take the names GNOME
  Flashback's use, so the two cannot be installed together: OpenSun is
  planned to replace Flashback as the second session around OpenSun OS 1.5,
  after more testing; until then it is not on the ISO, and the installers
  download it when it is chosen as the desktop. To add it to an
  installed system, run `doas pacman -Syu voltos-gnome2` and answer yes to
  removing GNOME Flashback and the GNOME 3 programs OpenSun takes the place
  of (Metacity, gnome-panel, gnome-session, the settings daemon, Nautilus),
  then pick "OpenSun" in the greeter. To go back:
  `doas pacman -S gnome-flashback metacity` (it offers to remove OpenSun's packages). `voltos-gnome2` sets the same look
  as MATE's (Nimbus, the blue gradient, desktop icons) as GConf defaults.
  In the OpenSun session GNOME 2's own applications are the defaults,
  built as OpenSun OS packages from GNOME's 2.30/2.32 releases: Nautilus
  (folders and the desktop), GNOME Terminal, gedit (on GtkSourceView 2),
  Eye of GNOME, Evince, File Roller, gcalctool, System Monitor (on
  gtkmm 2.24) and GNOME Utilities (Screenshot, Dictionary, Disk Usage
  Analyzer, Search for Files, System Log), with File Roller's and Evince's
  Nautilus extensions (Extract Here and Compress, document properties).
  MATE's counterparts, which are
  their forks, are left out of OpenSun's menus, and GNOME 2's out of
  MATE's; each session opens files with its own. The session's volume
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
- **Office suite.** Apache OpenOffice, the line of Sun's StarOffice and
  OpenOffice.org, in /opt/openoffice4. It draws with GTK 2, so it matches
  the desktop; its launcher asks for that look in MATE too, where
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
  signed kernel. The firmware checks ZFSBootMenu, and `voltos-secureboot`
  signs both, but do not rely on ZFSBootMenu refusing an unsigned kernel:
  that needs kernel lockdown, which OpenSun OS does not turn on (the AArch64
  kernel is built without it). Put the firmware in Setup Mode first. The live ISO: see below.
- **Unattended installs.** Booting the live medium with
  `voltos.autoinstall=/dev/DISK` installs to that disk without asking, with
  user `volt` / password `volt`. It exists for CI and mass deployment; never
  use it on a machine whose disk you need.

## Secure Boot for the live ISO

CI signs the ISO when the repository has two Actions secrets,
`VOLTOS_SB_KEY` and `VOLTOS_SB_CERT`. Create them once, on your own machine:

```sh
tools/make-secureboot-key.sh                 # -> secureboot-key/voltos-sb.{key,crt,cer}
gh secret set VOLTOS_SB_KEY  --repo abdonmorales/voltOS < secureboot-key/voltos-sb.key
gh secret set VOLTOS_SB_CERT --repo abdonmorales/voltOS < secureboot-key/voltos-sb.crt
```

Keep `voltos-sb.key` offline after that; anyone holding it can sign software
that machines trusting the OpenSun OS key will boot.

`tools/sign-iso.sh` turns the built ISO's UEFI boot path into
Microsoft-signed shim (Fedora's build) -> systemd-boot and kernel signed with
the OpenSun OS key. On a PC with Secure Boot on, the first boot stops in shim's
MokManager (a blue "Perform MOK management" menu). This one-time step is
unavoidable on stock firmware, unless you put the OpenSun OS key in the firmware's
own key database or turn Secure Boot off, until a shim carrying the OpenSun OS key
is signed by Microsoft:

1. Choose *Enroll key from disk*.
2. Choose the disk that holds `VOLTOS-SECUREBOOT.cer` (the OpenSun OS medium).
3. Choose `VOLTOS-SECUREBOOT.cer`, then *Continue*, *Yes*, *Reboot*.

The medium also carries these steps as `VOLTOS-SECUREBOOT-README.txt`, for
reading on another computer (MokManager cannot show it). After that the
medium (and later releases signed with the same key) boots normally. Turning
Secure Boot off in the firmware settings skips the step. Without the secrets the ISO is
unsigned and still boots wherever Secure Boot is off. CI boots the signed
ISO with Secure Boot enforced (`tools/smoke-qemu.sh live-secureboot`).

## Administrator access: doas

OpenSun OS uses [doas](https://github.com/Duncaen/OpenDoas) instead of sudo.
The account made at installation is in `wheel`, which `/etc/doas.conf`
allows to run commands as root (`doas pacman -Syu`); root itself is locked.
The `voltos-doas` package provides it, replaces sudo on systems that had it
(`pacman -Syu` offers the swap) and keeps a small `sudo` command that hands
the usual forms (`sudo cmd`, `-u user`, `-i`/`-s`, `-n`) to doas, so scripts,
`makepkg -s` and AUR helpers keep working. Graphical prompts (the installer,
settings) use polkit as before.

## Updates

Installed systems get OpenSun OS's own packages (OpenZFS, ZFSBootMenu, Nimbus,
the `voltos-*` packages, and on AArch64 the kernel) from the `[voltos]`
repository, which the installer adds to `/etc/pacman.conf` ahead of `[core]`:

```ini
[voltos]
SigLevel = Required DatabaseRequired
Server = https://github.com/abdonmorales/voltOS/releases/download/repo-$arch
```

Everything else comes from Arch Linux (Arch Linux ARM on AArch64) as usual,
so `pacman -Syu` updates both.

Every pacman transaction first snapshots the boot environment
(`voltos-zfs-snapshots`; the newest ten are kept as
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

Packages and the database are signed with the OpenSun OS package key; the
`voltos-keyring` package carries its public half and `pacman-key --populate`
trusts it. CI needs one secret, `VOLTOS_REPO_KEY`. Create it once, on your own
machine:

```sh
tools/make-repo-key.sh                       # -> repo-key/voltos-repo.{key,asc}
gh secret set VOLTOS_REPO_KEY --repo abdonmorales/voltOS < repo-key/voltos-repo.key
```

Keep `voltos-repo.key` offline after that: anyone holding it can publish
packages that every OpenSun OS system installs. If the key is ever replaced, bump
`voltos-keyring`'s `pkgver`. Without the secret (forks, local builds) the
packages are unsigned, there is no `voltos-keyring`, and installed systems do
not get the `[voltos]` repository.

A system installed before the repository existed can add it by hand (check
the fingerprint against the one `tools/make-repo-key.sh` printed):

```sh
curl -fLO https://github.com/abdonmorales/voltOS/releases/download/repo-$(uname -m)/voltos-repo.asc
doas pacman-key --add voltos-repo.asc
doas pacman-key --lsign-key <fingerprint>
# add the [voltos] section above to /etc/pacman.conf, before [core], then:
doas pacman -Sy voltos-keyring
```

## Credits

- Nimbus theme: Sun Microsystems, the OpenIndiana project, and contributors
  (see `packages/nimbus-gtk-theme`).
- OpenZFS packaging recipes adapted from the AUR `zfs-utils` and `zfs-dkms`
  packages (maintainers credited in each `PKGBUILD`).
- ZFSBootMenu: the zbm-dev project (MIT).
- shim: the rhboot project, Microsoft-signed build from Fedora.
- Tux: Larry Ewing and The GIMP (see `packages/voltos-branding`).
