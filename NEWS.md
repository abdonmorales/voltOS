# OpenSun OS release notes

Each release is a snapshot of the rolling system: the ISOs of that day, with
OpenSun OS's own packages at that release's versions.  Installed systems keep
updating with `doas pacman -Syu` and need no reinstall between releases.
The release workflow takes the notes for a `vX.Y.Z` tag from the section
for `X.Y.Z` below.

## 1.0.0

In beta.  The final release is planned for January 2027, once the beta has
been tested.  Please report problems:
<https://github.com/abdonmorales/voltOS/issues>.

Since 0.3.0:

- **VoltOS is now called OpenSun OS**, in the boot menus, installers, login
  prompt, ISO file names (`opensun-os-*.iso`) and `/etc/os-release`'s `NAME`.
  Installed systems take the new name with `doas pacman -Syu`. `ID=voltos`,
  the signing key and the `voltos-*` commands are unchanged; the packages,
  the repository and the firmware boot entry are renamed too (below).
- **OpenSun has a new logo**, the words OPEN and SUN in a tilted square. It
  replaces the orange sun and, on the panel menu and in the installer, Tux.
  `fastfetch` shows it too, and now comes with the desktop.
- **Online Accounts, mail, calendars and cloud files.** System > Preferences >
  Online Accounts connects Google, Microsoft 365, Nextcloud, WebDAV and mail
  accounts. Evolution is the new mail and calendar program, Google Keep and
  OneNote open in the browser from the Office menu, and Applications >
  Internet > Cloud Drives opens Google Drive and other storage in the file
  manager. Signing in to real Google and Microsoft accounts has not been
  tested yet; please report how it goes. See the README for the setup.
- **Firefox follows the desktop**: Metacity's title bar, and the theme's
  accent and scrollbar colours with square, always visible scrollbars. You
  can change these settings in Firefox.
- **Disk Utility is GNOME 2.32's own** on new installs (`gnome-disk-utility2`),
  adapted to today's disk service, udisks 2. It partitions, formats, encrypts,
  checks and benchmarks disks and shows their SMART data. It also manages
  RAID arrays, including expanding RAID 4, 5 and 6 with more disks, and LVM
  volume groups. It has been tested on virtual disks only, not on real
  ones yet, so back up before you change a disk with it. Since the beta, its
  list no longer flickers, and the window keeps its size when you select
  another disk. It also lists network drives and the drives set up in
  Cloud Drives, with their free space, and can open, connect and disconnect
  them. Network drives mounted by the system are shown but not disconnected.
- **The GTK 3 Disks stays available** (`gnome-disk-utility`, OpenSun OS's build
  of 46.1), now with the window manager's title bar and a toolbar instead of
  the GNOME 3 header bars. Installed systems that have it keep it. To change
  from one to the other, `doas pacman -S gnome-disk-utility2` or
  `doas pacman -S gnome-disk-utility`; each replaces the other.
- **Help > Contents works in the OpenSun desktop.** It answered "Operation
  not supported": the manuals were not built and nothing could show them. The
  original manuals are back, with their translations, in a GTK 2 help window
  of our own (`gnome-help2`). System > Help opens it too.
- **Change your picture and password in System > Preferences > About Me**
  (`gnome-control-center2`). GNOME 2.32 had it, but it was left out because
  its address card needs Evolution. It is back without the card. The picture
  shows on the login screen, and a new password also becomes the login
  keyring's.
- **The reported version is right again.** 0.3.0 still called itself
  "VoltOS 0.2.0"; `doas pacman -Syu` corrects it on installed systems.
- **The live medium needs Secure Boot off.** The ISOs are no longer signed,
  so there is no blue MokManager key-enrolment menu. Secure Boot on an
  installed system still works: `doas voltos-secureboot enable`.
- **New installs use a more portable disk format.** The ZFS pool is limited to
  the `zol-0.8` feature set and lz4 compression, which illumos's ZFS also
  lists. System files take more space than with zstd, and files are copied
  in full instead of sharing blocks (no reflinks). Existing installs keep
  their format.
- **HFS+ work, experimental.** The separate HFS+ flavor gained a journaling
  driver; the release ISOs still install to ZFS.
- **Current terminal programs display properly in GNOME Terminal**
  (`vte-legacy`), Claude Code among them: escape sequences VTE does not know
  are no longer printed as text, 24-bit colour shows as the nearest of 256
  colours, cursor shapes and synchronized output work, and emoji written with
  a variation selector take two columns.
- **HFS+ tools fixed** (`hfsprogs`). `fsck.hfsplus` no longer reports a false
  "Volume header needs minor repair" on clean volumes. An HFSX volume made
  with the earlier `mkfs.hfsplus -s` lacks the root folder count:
  `doas fsck.hfsplus -fy` on the unmounted volume adds it.
- **No telemetry.** Firefox's telemetry, studies, sponsored content and
  crash reports are off, on installed systems too after an update; Firefox
  says it is "managed by your organization" because of it. The settings are
  in `/etc/firefox/policies/policies.json`. NetworkManager no longer contacts
  `ping.archlinux.org` every few minutes, so the network icon cannot tell
  when a connection has no Internet access. MATLAB and Vivado, if you install
  them, have their own usage reporting: see the README.
- **The GNOME 2.32 desktop is now called OpenSun**, "based on GNOME 2.32",
  in the login screen and both installers, with its own logo in place of the
  GNOME foot (the screensaver "Floating Feet" is now "Floating Suns"). It
  is not an official GNOME release. The `gnome2` session keeps its name.
- **Installed VoltOS systems become OpenSun OS** with a normal
  `doas pacman -Syu`. The `voltos-*` packages are now `opensun-*`. After the
  update, a one-time converter (`opensun-convert`) finishes in the
  background: it renames the `[voltos]` repository in `/etc/pacman.conf` to
  `[opensun]` and the firmware's boot entry, removes the old package names
  and downloads the OpenSun desktop. At the next start, before the login
  screen, it replaces MATE, and then it removes itself. That one start takes
  longer; do not switch the machine off (if it happens, the next start goes
  on from there). Not renamed: the boot environment (`zroot/ROOT/voltos`),
  the host name, the signing key and the `voltos-*` commands; `opensun-*`
  names of the commands work too. A `[voltos]` repository with a server of
  your own stays as it is.
- **OpenSun replaces MATE.** The live medium starts OpenSun, and both
  installers install it, without a download. MATE and GNOME Flashback are
  off the ISO and are no longer supported; `voltos-install` refuses
  `DESKTOP=mate`. Existing installations move to OpenSun with the
  conversion above: it installs OpenSun, makes it the login session and then
  removes MATE. An installation with GNOME Shell keeps its desktops.
  GNOME 3 programs that OpenSun has its own version of (Evince, gedit, Eye
  of GNOME, File Roller, Nautilus and others) are replaced by those.
  Home directories are left alone, but MATE's panel layout and settings do
  not carry over.
- **OpenSun no longer leans on MATE.** It shows notifications, asks for
  a password when a program needs administrator rights, and opens ZIP files
  without MATE's packages installed.
- **Disks can format NTFS again.** Arch moved `mkntfs` out of `ntfs-3g`; the
  ISO now has `ntfsprogs` too. On an existing installation:
  `doas pacman -S ntfsprogs`.
- **The panels keep their layout when the screen changes size**
  (`gnome-panel2`). The workspace switcher could stop short of the right
  edge, and the clock and the notification area change places, mostly in
  virtual machines. A panel already in disorder has saved it: reset the
  panels to their defaults once, as the user (this also removes what you
  added to them):
  `pkill -STOP gnome-panel; gconftool-2 --recursive-unset /apps/panel; pkill -KILL gnome-panel`
- **System > About OpenSun is back in the panel's menu** (`gnome-desktop2`).
- **xnulinux, experimental** (`opensun-xnulinux` and `xnulinux-dkms`, AArch64
  only, opt-in, not on the ISO). Prepares a machine for
  [xnulinux](https://github.com/AFK-surf/xnulinux), which runs macOS's kernel
  (XNU) inside Linux: DKMS modules, the memory reservation and a separate
  "OpenSun OS (xnulinux)" boot entry. The AArch64 kernel now has `ZONE_DEVICE`.
  Boot untested. See `docs/xnulinux.md`.

### Known issues

- **Secure Boot does not lock down the running kernel**, on either
  architecture. The x86_64 `linux-lts` kernel, which the installed
  system boots, supports lockdown but it is not switched on; the AArch64
  kernel is built without it and without module signing. Secure Boot therefore checks what the firmware starts, but on
  installed systems do not rely on ZFSBootMenu refusing an unsigned kernel.
  (On x86_64, ZFSBootMenu is upstream's prebuilt image with its own kernel;
  whether it locks down is untested.)
- The live medium does not boot with Secure Boot on.
- Tested on few real machines: the beta was installed on two x86_64 PCs
  with UEFI, a Dell OptiPlex 9010 and a Dell Latitude 7420 laptop. Starting with legacy BIOS has been tested in
  QEMU only, and so has AArch64.
- If the power fails twice in the last seconds of the conversion from VoltOS,
  pacman's lock file can be left behind, and `pacman` says it is "unable to
  lock database". With no other `pacman` running, remove it:
  `doas rm /var/lib/pacman/db.lck`.
- xnulinux has not been booted on OpenSun OS.
- OpenSun does not scale itself for high-resolution (HiDPI) screens: make
  its text larger in System > Preferences > Appearance > Fonts > Details
  (Resolution). Its Mouse preferences have no tap-to-click for touchpads
  (they predate libinput), and it has no menu editor.

### Fixes to the installed system

- `voltos-install` accepts a `/dev/disk/by-id` or `by-path` name in an
  unattended configuration. Before, it erased the disk and then failed, and
  such a name got past the check that protects the live medium.
- Both installers unmount the target disk's volumes, and turn off swap on
  them, before they partition it. Before, an installation onto a disk with a
  mounted volume could stop because the kernel could not read the new
  partitions.
- `voltos-install` no longer stops services of the live system (D-Bus and
  logind among them) when the new pool is still busy at the end. That could
  leave the graphical installer hanging although the installation was done.
- The clock is now synchronized (`systemd-timesyncd`), and ZFS systems
  scrub their pool monthly. The update to 1.0 turns both on for existing
  installations.
- Laptops no longer go back to sleep a second after the lid is opened. The
  lid follows System > Preferences > Power Management, also when that says
  not to suspend, and the screen is locked before the laptop sleeps, not
  after it wakes up (`gnome-power-manager2`).
- Security: a crafted comic book (`.cbt`) could run commands when Evince
  opened it or a folder showed its thumbnail (CVE-2017-1000083), and a
  crafted TIFF picture could write outside its memory (CVE-2019-1010006,
  CVE-2019-11459). Evince no longer opens `.cbt` files; it opens `.cbz`,
  `.cbr` and `.cb7` ones again, which it did not recognize or crashed on
  (`evince2`).
- The startup chime can no longer wait for ever on a stalled sound server.
- The Murrine and Clearlooks GTK 2 engines that `mate-themes` uses are in
  the repository (`gtk-engine-murrine`, `gtk-engines`), for installations
  that still have MATE.

## 0.4.0

Experimental work, with no release of its own; the HFS+ flavor's ISO is not
published.

- **Experimental HFS+ variant.** A separate ISO flavor
  (`VOLTOS_FLAVOR=hfsplus tools/build-iso.sh`, CI workflow "VoltOS ISO
  (experimental HFS+)", `voltos-hfsplus-*.iso`) installs VoltOS on an HFS+
  root file system (inside a ZFS volume, see Journaling) instead of a ZFS
  boot environment, booted by systemd-boot. The release ISOs
  and their ZFS install are unchanged; `voltos-install` takes
  `FILESYSTEM=hfsplus` (or `voltos.autoinstall.filesystem=hfsplus`), and the
  flavor makes it the default. The volume is case-sensitive HFS+ (HFSX).
  **True journaling (`hfsplus-journal-dkms`):** the flavor installs a DKMS
  build of Linux's `hfsplus` driver, with journal replay on mount and
  write-ahead logging in Apple's journal format (TN1150), and the installer
  formats the root with `mkfs.hfsplus -J` straight onto a partition (no ZFS
  volume). Only metadata is journaled (as on macOS), and a crash is repaired
  by replaying the journal at the next mount. Limits: file data is not
  journaled; metadata in overflow extents, HFS wrapper volumes and journals
  on another device are not supported (the module then refuses to journal and
  mounts read-only); a commit is capped at 4 MiB or half the journal, and a larger one is split into several transactions (the volume header goes in the last, so a crash between them leaves a consistent but older header). It is experimental
  and runs only on this flavor's kernel build. CI crashes the guest after a
  journal commit and checks the replay and that `fsck.hfsplus` finds nothing.
  **hfsprogs 540.1.linux3-2:** `fsck.hfsplus` no longer reports "Volume
  header needs minor repair" on clean volumes (a strict-aliasing bug, exposed
  by `-O2` and LTO, made it hold on to the volume header while checking the
  journal; it is now built with `-fno-strict-aliasing` and releases the
  header on every path). The same bug made `fsck.hfsplus -n` on journaled
  volumes skip the HFSX folder-count check, which hid a
  `mkfs.hfsplus -s` bug, also fixed: the root folder now gets its folder
  count, as on macOS. A volume made with the earlier `mkfs.hfsplus` lacks it;
  `fsck.hfsplus -fy` on the unmounted volume adds it.
  **Fallback layout:** where the module is not available, the installer
  uses the zvol layout described next. Linux's own driver cannot write an
  HFS+ journal (it mounts a
  journaled volume read-only, and the 2014 replay patches were never merged),
  so the HFS+ volume then lives inside a ZFS volume (a zvol, `zroot/hfsroot`,
  `sync=always`, 80% of the pool, sparse; when the pool fills up, HFS+ sees write errors). ZFS makes acknowledged writes
  durable and keeps them in order, and checksums them, which removes torn
  writes and losses from a disk cache. HFS+ itself still has no journal, so a
  crash can leave inconsistent metadata; the boot hook `voltos-hfsroot`
  imports the pool and runs `fsck.hfsplus` when the volume was not unmounted
  cleanly (otherwise the driver would mount it read-only), which usually
  repairs it. This is not journal-grade protection, `sync=always` costs write
  speed, and macOS sees no journal (nor can it mount a volume inside a ZFS
  pool). A snapshot of the mounted volume (`zfs snapshot`) is a crash image
  and needs `fsck.hfsplus` after a rollback; the `@install` snapshot is
  clean. The pool is not exported at shutdown, so importing it elsewhere
  needs `zpool import -f`. What else it costs:
  - **No boot environments or rollback** by booting a snapshot, no
    `voltos-zfs-snapshots`; `voltos-secureboot` (which signs ZFSBootMenu) is
    not in the flavor. The ZFS pool is for the volume only: it is not the
    root file system.
  - **No POSIX ACLs and no copied extended attributes.** The driver keeps
    only the `user.`, `trusted.`, `security.` and `osx.` namespaces and
    fails listing them on some files, so the copy step (rsync) copies none (`unsquashfs` may still write some): file
    capabilities are not set (`ping` works through `ping_group_range`).
  - **Dates stop in February 2040** (HFS+ keeps 32-bit seconds since 1904),
    names are stored decomposed Unicode, and the driver is far less used
    for a Linux root than ext4, so expect slower metadata and rougher edges.
  - The ESP is `/boot` (systemd-boot reads the kernel from it), so the
    kernel and initramfs sit on FAT32.
  Not for data you care about; use the ZFS ISO for that.

## 0.3.0

Released December 19, 2026.  Build reliability, the ZFS packages, and the
pieces brought over from SunOS.

- **xnulinux, experimental** (`xnulinux-dkms`, AArch64 only). Packages the
  sources of [xnulinux](https://github.com/AFK-surf/xnulinux), which runs
  macOS's kernel (XNU) inside Linux, as a DKMS package. Not in the default
  build or on the ISO; boot untested on VoltOS. Design: `docs/xnulinux.md`.
- **Time limits on the AArch64 boot and install tests.** Each step of the
  AArch64 boot and install tests gets its own time limit.
- **AArch64 CI split into shorter jobs.** The AArch64 packages, the ISO,
  each boot test and the package-repository publishing run as separate jobs,
  so none comes near GitHub's 6-hour job limit.
- **`libcanberra-gtk2` builds reliably.** The package installs without a
  parallel-make race.
- **Startup chime** (`voltos-chime`, from SunOS). The desktop plays a
  short chime when it starts. The chime is fixed: VoltOS has no setting
  to replace or turn it off, and `voltos-branding`, which every VoltOS
  system has, requires it. The earlier per-user files
  (`~/.config/voltos/startup-chime.*` and `.noStartupChime`) are ignored
  from this release on.
- **Server services, experimental** (`voltos-server`, from SunOS's server
  edition; alpha, as a rolling system is no stable server base).
  Apache with Apple's `mod_bw` (`apache-mod-bw`), PostgreSQL, Dovecot with
  Sieve, SpamAssassin, ClamAV, FreeRADIUS and ChatServer (`chatserver`:
  Apple's jabberd2-based XMPP server with auto-buddy groups and PAM sign-in,
  as systemd units), installed but not enabled.
- **Apple disks** (`voltos-applefs`). HFS+ tools and the APFS module
  (DKMS), read-only by default.
- **Try VoltOS on a Mac** (`tools/mac-qemu.sh`). Boots an ISO or an
  installed disk in a QEMU window with sound, at full speed on Apple silicon.
- **Weekly `zfs-dkms` check, and a release gate.** The packaged `zfs-dkms`
  keeps `pacman -Syu` from installing a `linux-lts` newer than OpenZFS
  supports, which would otherwise leave a ZFS system unable to boot. When
  Arch's `linux-lts` moves past that limit, a weekly check opens a pull
  request that updates OpenZFS (`tools/bump-zfs.sh`), so the fix is ready to
  review and publish. A release is not cut while `zfs-dkms` blocks
  `linux-lts`.
- **Failed downloads at the end of installation are handled.** The installer
  repeats a failed download of the desktop or tool sets up to three times,
  then tries each package alone so one failure does not block the others.
  It says which packages are missing and why (no connection or a failed
  download), and leaves the list on the installed system. Once connected,
  `doas voltos-finish-install` installs what is missing.

## 0.2.0

Safer updates and verifiable downloads, GNOME 2.32 as a choice of desktop,
printing, and tools for science and engineering.

- **Choose the desktop and tools when installing.** The graphical
  installer's account screen and the text installer offer MATE (the
  default) or GNOME 2.32 as the desktop, and two optional sets of tools.
  They do not fit on the ISO, so the installer downloads them at the end
  (VoltOS's packages from the `[voltos]` repository, the rest from Arch's
  mirrors). Without an Internet connection the installation still
  completes, with MATE, and says what to install later.  Unattended
  installs take `DESKTOP=gnome2`, `SCIENCE=yes` and `ENGINEERING=yes`.
- **Science tools** (`voltos-science`): GNU Octave, Python with JupyterLab,
  NumPy, SciPy, Matplotlib, pandas, SymPy and scikit-learn, R, Maxima
  (x86_64) and gnuplot.
- **Engineering tools** (`voltos-engineering`): LC3Tools, UT Austin's LC-3
  assembler and simulator, as `lc3-assembler` and `lc3-simulator` with its
  grader framework (`lc3tools`), and its editor and simulator (`lc3tools-gui`,
  x86_64, on Arch's Electron); Icarus Verilog, Verilator, Yosys, GTKWave,
  ngspice; OpenOCD, GDB, openFPGALoader, picocom; and on x86_64 the Arm
  embedded toolchain (`arm-none-eabi-gcc`).
- **MATLAB and Vivado, for those licensed to use them** (x86_64). Neither
  may be redistributed, so VoltOS installs them with the vendors' own
  installers: **Install MATLAB** (`voltos-matlab-install`) downloads
  MathWorks' `mpm` and installs the chosen release (R2026b by default) and
  products into `/opt/MATLAB`, which activates with your MathWorks account;
  **Install Vivado** (`voltos-vivado-install`) runs AMD's Unified Installer,
  downloaded with a free AMD account, into `/opt/Xilinx`. Their packages
  bring the libraries these programs expect (`libtinfo.so.5` from the new
  `ncurses5-compat-libs`, `libcrypt.so.1`), and udev rules let the
  logged-in user program Digilent and AMD boards (Basys 3, Nexys, Arty,
  Zybo) without AMD's cable drivers. They come with the science and
  engineering tools, or on their own (`voltos-matlab`, `voltos-vivado`).
- **Printing and Bluetooth.** CUPS with Gutenprint's drivers and driverless
  (IPP Everywhere) printing, Avahi to find network printers, Print Settings
  (System > Administration) and its tray icon; BlueZ with Blueman's
  manager and tray icon. On the ISO, and on systems updated from 0.1.0
  (`voltos-desktop` brings them and enables their services once).
- **Smaller ISO.** Its root image is compressed harder (zstd level 19,
  about 95 MB smaller, as fast to unpack), leaving room under GitHub's 2 GiB
  limit for release files.

- **Kernel updates OpenZFS cannot build for are refused.** `zfs-dkms`
  depends on a `linux-lts` below the first kernel its OpenZFS release does
  not support, so `pacman -Syu` stops with an error instead of installing a
  kernel that leaves the next boot without its root file system.  Update the
  rest with `doas pacman -Syu --ignore linux-lts,linux-lts-headers` until a
  new `zfs-dkms` is published.
- **Signed checksums.** `SHA256SUMS` and `SHA256SUMS-aarch64` are signed with
  the VoltOS signing key (fingerprint
  `5580 7487 EFAB 5F26 D4A3 2EFF 48A0 A16B EDE3 47A7`); see "Downloading" in
  the README.
- **VoltOS's logo on GNOME 2's main menu.** The Nimbus icon theme's
  `start-here` icon, which GNOME 2's panel shows on its menu button, was
  OpenIndiana's logo; it is VoltOS's now (as MATE's menu already was).
- **pico is the only text editor on the ISO.** Vim is no longer installed;
  `pico` has been the default editor (`EDITOR`, `VISUAL`, `editor`) since
  0.1.0.  Systems installed from earlier ISOs keep Vim until they remove it
  (`doas pacman -Rs vim`), and `doas pacman -S vim` brings it back.
- **Version in os-release.** `/usr/lib/os-release` gives the VoltOS version
  (`VERSION_ID=0.2.0`).
- **GNOME 2's applications in the GNOME 2 session.** New packages, from
  GNOME's 2.30/2.32 releases: gedit (`gedit2`, with `gtksourceview2`), Eye
  of GNOME (`eog2`), Evince (`evince2`), File Roller (`file-roller2`),
  gcalctool (`gcalctool2`), System Monitor (`gnome-system-monitor2`, with
  `gtkmm2`) and GNOME Utilities (`gnome-utils2`: Screenshot, Dictionary,
  Disk Usage Analyzer, Search for Files, System Log).  `voltos-gnome2`
  installs them, and in the GNOME 2.32 session they, Nautilus and GNOME
  Terminal open their files and replace MATE's counterparts in the menus;
  the MATE session keeps MATE's applications and its defaults.
  In GNOME 2's Nautilus, File Roller's extension adds Extract Here and
  Compress to files' menus, and Evince's a Document tab to their
  properties (`nautilus2` keeps its development files aside for them, in
  `/usr/include/nautilus2` and `/usr/lib/nautilus2`).
  gedit 2 checks spelling again (its plugin moved to Enchant 2), with US
  English installed with GNOME 2 (`hunspell-en_us`; other `hunspell-*`
  dictionaries add languages).
  NetworkManager's icon now shows in GNOME 2's panel (its autostart entry
  skipped sessions named GNOME).
- **Volume, power management and screen locking in GNOME 2.** The GNOME
  2.32 session had no volume icon, no power management and no screen lock.
  Now it has GNOME 2's own: the volume control and its panel icon
  (`gnome-media2`, on PulseAudio, which PipeWire provides), GNOME
  Screensaver 2.30 (`gnome-screensaver2`; the panel's Lock Screen and
  `loginctl lock-session` lock it) and GNOME Power Manager 2.32
  (`gnome-power-manager2`: battery and AC policy, lid, brightness, suspend
  and hibernate, power statistics).  Both were written for ConsoleKit and
  the screensaver/power manager for UPower 0.9; VoltOS's patches move them
  to logind and today's UPower.
- **Installer.** It keeps its log on the installed system
  (`/var/log/voltos-install.log`), and stops processes left running in the
  new system before it exports the pool, which on AArch64 could fail with
  "pool is busy".

### Known issues

- The ISOs are signed for Secure Boot (Microsoft-signed shim, then VoltOS's
  key). With Secure Boot on, the first boot stops in shim's MokManager:
  choose *Enroll key from disk*, pick `VOLTOS-SECUREBOOT.cer` from the
  medium, confirm and reboot (once; later releases are signed with the same
  key). Installed systems use their own keys: `voltos-secureboot enable`.
- x86_64 systems installed from ISOs before November 13, 2026 have no Arch
  mirror configured; see "Updates" in the README for the one-line fix.
- AArch64 is tested in an emulated machine (QEMU, AAVMF) only.

## 0.1.0

The first release.

- Arch Linux base for x86_64 (UEFI and BIOS) and AArch64 (UEFI), with the
  MATE desktop in the Nimbus look, and GNOME Flashback as a second session.
- ZFS root with boot environments, booted by ZFSBootMenu; a snapshot before
  every pacman transaction.
- Installers: the OpenSolaris graphical installer, ported to GTK 3, and
  `voltos-install` for the text console.
- Secure Boot: signed ISOs (when the signing secrets are set), and
  `voltos-secureboot enable` for installed systems.
- `doas` instead of `sudo`; `pico` as the default editor.
- The signed `[voltos]` package repository for updates, with the GNOME 2.32
  desktop on GTK 2 (`voltos-gnome2`) and Apache OpenOffice 4.1.17
  (`openoffice`, built from source for AArch64).
