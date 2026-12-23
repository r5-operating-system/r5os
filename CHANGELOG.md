# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W51](docs/changelog/2026-W51.md): 2026-12-14 to 2026-12-20, 155 entries
- [2026-W50](docs/changelog/2026-W50.md): 2026-12-07 to 2026-12-13, 987 entries
- [2026-W49](docs/changelog/2026-W49.md): 2026-11-30 to 2026-12-06, 116 entries
- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->


## 2026-12-23 - Kernel: a disk that refuses a write is reported, and does not stop the rest

**Problem.** When a disk refused a write, `fsync()` and unmount said that all was well, the log filled with a line for each page and each try, and the installer stayed at the same place ([#5808](https://github.com/r5-operating-system/r5os/issues/5808)).

**Cause.** Found by reading the code:

- `vm_page_write_modified_page_range()` and its low-memory variant dropped the error and returned `B_OK`. With that, `FlushAndRemoveAllPages()` never ended when a page could not be written.
- One bad block fails a write of up to 256 pages. The page writer built the same group again each time, so 255 good pages never got to the disk either.
- Those pages kept counting for the quota of modified pages, and `write()` waits for that quota without a time limit. This explains the installer that did not go on. It is not measured.
- `fsync()` skipped pages the page writer was writing at that time, so it could return before such a write failed.
- In low memory the kernel freed files whose pages could not be written, and the data with them.

**What changed.** `docs/KERNEL.md`, "Writes that fail", describes the rules. In short: pages of a failed group are written one by one, a page that still fails is marked and kept, tried again with pauses, logged in one line per 10 s, and no longer counts for the quota. `fsync()`, `msync()` and unmount return the error each time. More than 128 MB of such pages on one disk (1/32 of the memory if that is less) makes `write()` to it fail. In low memory a file with such pages is kept. `fsync()` and `sync()` give up after 16 failures in a row in a file, and `sync()` leaves a disk that took nothing for 30 s, so a shutdown ends. On exFAT a file with a bad page can be made shorter.

**Chosen path.** Haiku's current source has the same faults. RenkuOS (merged pull requests 1774 and 1593) ends the wait with an error when nothing could be written for 5 s, and logs once per 10 s; the log interval is the same here, no code was taken. It does not separate the bad page from the good ones. Linux reports the error once and then marks the page as written; R5 keeps the page, so a second `fsync()` fails too.

**A mistake on the way.** The first version left the group in the queue and tried its pages one by one later. The host test showed that good pages behind more than 32 bad ones then had to wait for a long time, or for ever. Now the group is written one by one at once. Two independent reviews of the second version found more: a bus reset of 1 s made the disk look so slow that `write()` waited for ever with nothing to write; `sync()` on a disk that fails by timeout could take hours; low memory could free a file while its last write was failing; and the page writer went through the whole queue for each 32 pages it tried again. The host test now has a clock and the quota, and fails for each of the old rules.

**Limits.** Errors of the disk's own write cache (`B_FLUSH_DRIVE_CACHE`) are still not reported by `sync` and `fsync()` on BFS. A forced unmount loses what could not be written. A disk that refuses metadata can still cause a kernel panic on BFS ([#5847](https://github.com/r5-operating-system/r5os/issues/5847)), and `fsync()` on BFS does not write the journal.

**Tested.** The host test `scripts/test-page-write-retry.cpp` passes; it covers the rules and a model of the page writer and of `sync()`, not the kernel code itself. Not built into an image, not run in QEMU or on hardware.

## 2026-12-23 - Intel graphics: hangs, turning the GPU off, and shared buffers as Linux does

**Problem.** The whole Intel path was read against Linux 6.18 and the reference trace before step I8 (#5628, #5263). Found, by reading:

- A batch with an illegal command raised the engine's error interrupt, and nothing handled it. The driver found out 10 s later.
- After a second hang the GPU was turned off, but the engine was not stopped: the hung batch could go on reading and writing memory that the driver then freed.
- After a hang the oldest job in the list was called guilty. On Intel, programs finish out of order, so that could be another program's job.
- Some calls still read GPU registers after the shutdown hook had put the GPU to sleep.
- A program that waited for a buffer it shares with another program (`GEM_WAIT`, `GEM_BUSY`, `SET_DOMAIN`) only waited for its own work ([#5586](https://github.com/r5-operating-system/r5os/issues/5586)).
- Display: with a bad signature in the firmware's video table the driver went on reading memory it had just unmapped; an entry size of 0 there was a division by zero; and a mode change with no memory left freed the same frame buffer twice.

**What changed.** The error interrupt starts the hang policy at once. Turning the GPU off resets the GT first (`intel_kernel: GT reset for gpu off ok`). The file whose context is on the engine is the guilty one. The register reads check that the GPU is on. New call `R5_GPU_BO_FENCE` (`+ 39`): the library tells the kernel which shared buffers a job uses, and asks which job still uses one. libdrm goes to `2.4.134-11`. The three display faults are fixed.

**AMD.** The new backend entry is empty on AMD, so its watchdog, reset and policy run the same code as before. The AMD library never sends the new call. No GFX9 file changed.

**Tested.** On the host: every changed kernel file compiles with the cross compiler (the AMD backend too); `test-r5-i915.sh` passes with a new case of two programs on one buffer; `test-ac-drm.sh`, the hang, scheduler, share and checks tests pass; `check-smap.py` 0 problems. libdrm `2.4.134-11` is built and published: the same calls are exported as in `-10`, the AMD library is the same byte for byte, the symbol check passes, and the downloaded file has the hash in `packages.sha256`. Then built together with the other three Intel pull requests of this day. In QEMU (KVM) R5 starts to the desktop with BIOS and with UEFI, without a kernel fault, and `r5-gl-test` and VulkanTeapot pass on the software renderer. QEMU has no Intel GPU, so the Intel code itself did not run. **Not tested:** no hardware yet, Intel or AMD. One hang, and two hangs, on the hardware are starts 2 and 3 of the I8 stick.

**Limits.** Two submits on one shared buffer are still only ordered when the programs use sync objects. Reads count as writes. No Intel GPU is on by default.

## 2026-12-23 - Design: touch screens and convertibles

**What.** `docs/design/TOUCH.md`, with mockups in `docs/design/touch-mockup/`. It describes what has to change to use R5 with a finger: scrolling and press and hold, more fingers, the right screen, turning the picture, a folded computer, an on-screen keyboard, sizes, and a Touch screen page in Settings ([#5671](https://github.com/r5-operating-system/r5os/issues/5671)). The owner approved it, with ten choices.

**Found while reading, not repaired.** Haiku's `TabletProtocolHandler.cpp` writes past `fSwitches[5]` when a report has more than five tip switches. A finger press has click count 0, and it is sent before the move to its place. This is step 1 of the design.

**Limits.** A design only: no code, no build, no test. How the reference convertible reports that it is folded is not known; that needs a Linux capture first.

## 2026-12-23 - Tracker: the packages that come with the image look like packages

**Problem.** In `/boot/system/packages` every `.hpkg` was a plain white file, and so was a copy of one ([#5782](https://github.com/r5-operating-system/r5os/issues/5782)). The image build copied the packages without a file type. Tracker looks at the contents of a file only on a disk that cannot store types, and R5's disk can.

**What changed.** `build_haiku_image` (now a copy in `distro/rest/build/scripts`) gives every package `BEOS:TYPE` `application/x-vnd.haiku-package` on the build machine, before it is copied into the image. A package that pkgman or HaikuDepot downloads already got it.

**Why not in Tracker.** It would have to read every file without a type in every folder that is opened, also on a network disk, and other programs would still not see the type.

**Limit.** An installed R5 keeps the plain packages it has until an update replaces them.

**Tested.** Built, and in QEMU (KVM): the packages in `/boot/system/packages` have the package icon in Tracker, and so has a copy on the Desktop. **Not tested:** the packages after an installation with the installer, and a real computer.

## 2026-12-23 - File types: an account keeps only its own changes

**Problem.** The first change to a file type, usually by a program and not by the person, copied the whole type into the account. The copy then hid the system's icon, name and extensions. The refresh at sign-in ([#5775](https://github.com/r5-operating-system/r5os/issues/5775)) repaired that afterwards, and could take an old value for the person's own ([#5777](https://github.com/r5-operating-system/r5os/issues/5777)).

**What changed.**

- An account has only the changed values, in `~/config/settings/mime_db_changes`; the Storage Kit reads every other value from the system (`DatabaseLocation`, `docs/design/MIME-OWN-CHANGES.md`). A value equal to the system's is not kept. A removed value leaves a mark, so it stays removed.
- `mimeset --mimedb`, which makes the types in packages, still writes complete types.
- Login converts an existing account once, at sign-in (`MimeDatabaseConversion.cpp`, in place of `MimeDatabaseRefresh.cpp`). The old folder stays as it is, and an older R5 still uses it. In doubt a value is kept. A type goes over as a whole or not at all; one that fails is tried again at the next sign-in, without touching the others.
- An account from before 23 Dec has no list of what the system had. Its old application icons are recognized by `distro/users/ShippedIcons.h`, the own icon of every application in the history of this repository (`scripts/generate-shipped-icons.py`), so an icon the person chose for an application stays.
- When a package is removed, a type of which the account only has the app hint is not installed any more.
- Settings, File types: Delete is disabled for a type that comes with R5 or a package. Defaults brings such a type back.
- Person, query template and print job are complete in `distro/mime_db`, so Tracker no longer adds to them in every account. New files `x-person` and `x-vnd.be-querytemplate` are Haiku's with that added.

**Limits.** A program that reads the files in `settings/mime_db` itself sees the state of the conversion; it has to use `BMimeType`. A change made later in an older R5 on the same home is not taken over. Where #5777 already happened, that one old value stays until Defaults is clicked. In an account from before 23 Dec the same holds for an old icon of an application that does not come from this repository, and for an old name.

**Mistakes found in the reviews,** before the first build: the Settings page did not link the library with the calls it uses; one type that failed made every sign-in convert everything again, so a value that had been set back returned; an old folder that was a link counted as a new account; an icon or name of the person on an application was dropped; a reader could see the system's value while a program changed the account's; the list of shipped icons also had flags and folders, so one of those on an application was dropped; an icon that could not be read came back as random memory; a value damaged by a power cut counted as taken over; and an account put back by a tool that loses file times lost all its changes.

**Mistakes found in the first test:** the step that collects the texts for translation could not find a header, so the File types page lost 30 of its 159 texts; the build went on. And the guest script did not change its old folder: the copies of package files are read-only, and `addattr` takes at most 4 MB. The script now checks its own preparation.

**Tested.** Built, and in QEMU (KVM) four sign-ins on one disk with `scripts/mime-own-changes-guest.sh`: the 89 rules of `mime_own_changes_test` pass. An old folder made by the test is converted: a name, a program and a type of the person go over, an old icon does not, a type that is too large waits and goes over at the next sign-in, a type that was set back stays so, and an old folder that is a link is left alone. The old folder stays as it was. In Settings, File types, a changed description is there at once and Defaults brings the system's value back. Recognizing a file 200 times takes 4.0 to 4.4 seconds; on an older image it was 3.1 to 4.2 seconds. On Linux, with a stand-in for the file system calls, the conversion also passed a power cut after each single step. **Not tested:** a real older account, the update from an older image, "previous state", a reset during the conversion and a full disk in R5, and a real computer.

## 2026-12-23 - The servers and daemons look like one family

**Problem.** power_daemon and print_server were a server with an object in front, but the other daemons still had Haiku's pictures: a croissant, monkeys, a dove, a hand with a parcel. A USB floppy drive showed a gray floppy disk.

**What changed.** package_daemon, app_server, input_server, launch_daemon, mail_daemon, media_server, media_addon_server, midi_server, mount_server, net_server, registrar, syslog_daemon, debug_server, bluetooth_server, keystore_server, notification_server, dns_resolver_server and nfs4_idmapper_server are the same server with an object of their own. The notification of new mail shows mail_daemon's icon and the window that asks for access to a key shows keystore_server's, so they change too. A USB floppy drive is a dark drive with a blue disk in it. New `scripts/generate-server-icons.py`; the rdefs and `icons.h` of the usb_disk driver are new copies of Haiku's with only the icon changed. Disks on the desktop keeps the NVMe board that mount_server had.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 34).

**Tested.** Built, and in QEMU (KVM): the new icons are in `/boot/system/servers` in Tracker. Icon-O-Matic's Check panel is green on every line for all of them, with an outline of 100 %. R5 starts, finds an address on the network and mounts a USB stick; that stick has the same icon on the Desktop as on an older image. The Settings pages Bluetooth and Notifications keep their icon. **Not tested:** a USB floppy drive (QEMU has none), the notification of new mail, the window that asks for a key, and a real computer.

## 2026-12-23 - New icons for seven old or double ones

**Problem.** A video file was a tape, the power service a lamp, and Input, Device Manager and Time had the same icon as Media, Devices and Clock.

**What changed.** Backgrounds is a painted landscape with a brush, a video file a clapperboard (also on the Videos folder), power_daemon a server with a bolt, VirtualMemory a memory module, Input a keyboard with a mouse, Device Manager a mainboard and Time a calendar with a clock. The Settings pages Wallpaper, Mouse, Virtual memory and Date and time show them too. New `scripts/generate-computer-icons.py`; four rdefs and the type file `video.super` are new copies of Haiku's with only the icon changed.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 33).

**Tested.** Drawn in Python at 16, 32 and 190 pixels; a Python copy of R5's icon renderer gives an outline of 96 to 100 % at 32 pixels (the limit is 90 %). `--check` passes. Built, and seen in QEMU (KVM, 1280x800) on the Settings pages, in Device Manager, in the Deskbar and in Tracker. Icon-O-Matic's Check panel is green on every line for all seven; the outline is 97 % for Backgrounds and 100 % for the other six. **Not tested:** the Touchpad page (QEMU has no touchpad) and a real computer.

## 2026-12-23 - Recovery: works only with its own R5, in the person's language and keyboard

**Problem.** Found by reading the code (installer audit, findings 1, 8 and 13).

- With two systems on BFS partitions, for example Haiku in front of R5, Recovery took the first one with a `system/packages` folder. "Erase everything and install R5 again" then erased the other system, and "Copy files" showed its accounts. This came with the fix that tried every BFS partition (audit A9, 9 Dec).
- Recovery started in English with a US keyboard. It read the settings in `/boot/home`, which are in root's own home since the home layout of 9 Dec. A password with other characters was then refused.
- The erase question said that all files on the computer go, also next to Windows, which stays.

**What changed.**

- The installer writes in the recovery marker which partition holds its R5: the place and the size on the disk. Recovery reads and erases only that one, and the installer's worker checks it again before it formats. A recovery partition from before this build has no such line; then it is the partition right before it. When that one is not there, Recovery says that R5 was not found and offers nothing.
- Recovery reads the language and keyboard from root's home, and from the old place on an older R5.
- Erase takes the language, the keyboard, the time zone and the clock setting along to the new R5.
- With another system on the disk, the erase question names R5 and says that the others stay.

**Chosen.** Place and size, not the partition's unique GUID: BPartition does not give that GUID, and on one disk two partitions never have the same place. Someone who removes R5 and makes another system's partition with exactly the same place and size still gets that one offered.

**Limit.** An R5 from before this build that used the recovery partition of an earlier R5 is not right before it, so Recovery does not find it. Installing R5 again repairs that.

**Tested.** In QEMU (KVM), with the eight installer and recovery pull requests of 23 December together. After an installation with the Swiss keyboard, Recovery starts with that keyboard and shows the account. On a disk with a Windows partition next to R5, the erase question says that the others stay; the partition table and the Windows partition are the same afterwards, and R5 starts as on the first day. After Erase, the language, keyboard, time zone and clock settings are on the new R5. The marker names the partition of R5. **Not tested:** Haiku in front of R5, a recovery partition without the new line, and a real computer.

## 2026-12-23 - Installer and Recovery: a copy that fails says so

**Problem.** Found by reading the code (installer audit, finding 2). The copy engine, Haiku's, writes in a thread of its own, and that thread only printed an error. So with a full or broken USB disk Recovery said "Your files are copied", and with a write error on the new disk the installer said that R5 is installed. After a read error the engine closed a file that the writing thread still used, which can crash the installer.

**What changed.** `CopyEngine` is now a file of R5 (`distro/rest/src/apps/installer`), with Haiku's code and these changes:

- The first write error stops the copy and is what the copy returns. So does an attribute that cannot be written on a volume that has attributes, and a folder that cannot be read to its end.
- After the copy every file is written to the disk with `fsync()`, which reports what the disk refused.
- A file is only closed once the writing thread is done with it.

Recovery compares the size of the files with the free space first. When they do not fit it says how much is needed and copies nothing. The installer compares every package on the new disk with the one on the medium, read from the disk and not from memory, for R5 and for the recovery partition.

**Limit.** The comparison reads all packages again, so an install takes longer; how much was not measured. FAT and exFAT USB disks still lose attributes in Recovery's copy (finding 3).

**Tested.** In QEMU (KVM). An installation compares all packages and finishes. A USB disk that is too full gives "The files need 200.26 KB, and this USB disk has 58.00 KB free. Nothing has been copied." **Does not work yet:** a disk that gives an error for a write during the installation. The kernel does not report that error to `fsync()`, and the installer stayed at the same place for more than three minutes (#5808). **Not tested:** how much longer an installation takes, and a real computer.

## 2026-12-23 - Installer: the keyboard comes before the password

**Problem.** Found by reading the code (installer audit, finding 7). The account screen came first, with the keyboard of that moment. On the next screen a person could choose a French or German keyboard. Sign in uses that one, so the same keys gave other characters and the password was refused.

**What changed.** "Choose your location and keyboard" comes before "Create your account" (owner, 23 Dec 2026), also in the step line and on "Check and install". If the keyboard changes when a password is typed already, from that screen or from the menu at the top right, the password is cleared and the hint asks for it again.

A language change builds the window again without the password. If one was typed, the cursor is now in the password field and the hint says "Type your password again."; it was in the name field, which was still filled in. Seen by the lead in the test of the split installer. `scripts/screenshots-guest.sh` follows the new order.

**Tested.** In QEMU (KVM). The order is How, Disk, Location, Account, Check, Install. Another keyboard in the menu at the top right clears a typed password and shows "The keyboard changed. Type your password again."; the check page then names the new keyboard, and signing in after the installation works with it. **Not tested:** a change of language on the account screen, and a real computer.

## 2026-12-23 - Installer: only the disk the erase question named is erased

**Problem.** Found by reading the code (installer audit, findings 4, 10, 14 and 15). The yes to "Erase this disk?" was tied to the disk's number. A memory card that is swapped in its reader keeps that number, so the new card could be erased. DriveSetup could be opened while the question was open. When the disk was gone, "Erase and install" did nothing and said nothing. And a late answer of the disk check could move the choice from "Erase" back to "next to Windows".

**What changed.** The yes holds the size and partitions of the disk too (`install_disk_layout()`). The window compares them, and the worker compares them with the disk again just before the first write. Starting DriveSetup closes the question, and no installation starts while it is open. A disk that is gone gives the message that the disks changed. A card that the person clicked stays chosen, also after a change of language.

**Limits.** Two empty cards of exactly the same size look the same. A click on a card that is already chosen is not seen as a choice.

**Tested.** In QEMU (KVM). With the question open, a USB disk was pulled out: "The disks changed while the question was open. Nothing was erased." Starting DriveSetup closes the question and nothing is installed. A normal installation works. **Not tested:** a card that is swapped in a card reader, and a real computer.

## 2026-12-23 - Installer: next to Windows, try again, and look before writing

**Problem.** Found by reading the code (installer audit, findings 6, 11 and 12). Next to Windows only free space could be chosen. After a stopped or failed installation that space held R5's half-finished partition, so there was nothing left to choose. A start partition without room for R5's start file was only noticed after everything was copied. And the installer knew when Windows was hibernated or shut down with Fast Startup, but only wrote the names of the systems in its log.

**What changed.** R5's own partition, right before its recovery partition, can be chosen again next to Windows, with the normal erase question. `install_is_earlier_r5()` is the rule for the window and the worker. The worker measures the free room on the start partition first. A disk on which Windows sleeps is gray, with a note that explains Shift + Shut down; the worker checks that too. The last two have their own text on the screen that says the installation failed.

**Limits.** When an installation stops in the short time between making R5's partition and the recovery partition, the first one has to be removed with DriveSetup. Erasing a whole disk does not ask about Fast Startup, because Windows goes away then.

**Tested.** In QEMU (KVM) with stand-in Windows disks. R5 installs next to Windows and starts from the menu. A second time only R5's own partition can be chosen, with the erase question; Windows' partition and loader are the same afterwards. With a full start partition the installer says that there is no room for R5's start file, and the disk is the same byte for byte. A Windows that is not fully shut down gives a gray disk with the explanation, and that disk is unchanged too. **Not tested:** a real Windows and a real computer.

## 2026-12-23 - Recovery: files copied to a FAT USB disk stay complete

**Problem.** Found by reading the code (installer audit, finding 3). Most USB disks have FAT or exFAT, which hold no attributes. "Copy files" lost them without a word: contacts came back empty and mail lost its state. A file name with `:` or `?` stopped the copy, and of two names that differ only in capitals one replaced the other.

**What changed.** On a drive without attributes each person's files go in one zip file, with attributes, links and names as they were. FAT ends a file at 4 GB, so a larger home becomes several zip files, each complete in itself. A single file that is too large for FAT is named before anything is copied. The drive is not formatted. A drive that has attributes gets ordinary folders, as before.

The Archive Kit's zip writer has a new option for this, `"attributes"`, and `AddFolder()` and `CountAttributesLeftOut()` (`docs/LIBR5.md`). It writes the extra field that Info-ZIP's `zip` and `unzip` use on BeOS and Haiku. The option is off for other programs, so Compress in Tracker makes the same zip as before. The writer now also returns the real error of a full or broken disk, and a file that cannot be read to its end is no longer stored as a shorter one.

**Chosen.** Zip per person, by the owner. Not `/bin/zip`: nothing in the image definitions installs it.

**Limits.** The attributes come back with Expander or `unzip`. Tracker, which opens a zip as a folder, does not show them yet, so the last screen says to use Expander. A zip has room for 64 KB of attributes per file, compressed; what does not fit is left out and the last screen says so. The progress bar stands still during one very large file.

**Tested.** In QEMU (KVM). On a FAT32 disk one zip file per person, without errors in `unzip -t`: the attributes of a contact, a link, a name with `:`, two names that differ only in capitals and a name with accents are all in it. On a BFS disk the files go in ordinary folders. `archive_writer_test` passes for zip, with its new check for attributes; it fails for tar and 7z on names with accents, which these formats already did (#5809). **Not tested:** exFAT, more than 4 GB of files, and a real computer.

## 2026-12-23 - Installer: "Save log" saves on a USB drive

**Problem.** Found by reading the code (installer audit, finding 9). After a failed installation "Save log" put the log on the Desktop of the installation media, readable by root only. Windows cannot read that part of the stick, and on a DVD the file is gone after a restart.

**What changed.** The log goes to the USB drive that is connected. With more than one a menu asks which. Without one it goes to the old place, and the message says to connect a USB drive and choose "Save log" again. The list of drives is the one Recovery uses for "Copy files"; it moved to `CopyTargets.cpp` for that.

**Tested.** In QEMU (KVM). With two USB drives a menu asks which one, and the log is on the chosen drive and readable from another system. Without a USB drive it goes to the installation medium, with the explanation. "Copy files" in Recovery still lists the drives. **Not tested:** a DVD and a real computer.

## 2026-12-23 - Recovery: Roll back and Restore work

**Problem.** "Roll back updates" and "Restore R5 Operating System" could be chosen in Recovery, but answered "This version of recovery cannot do this yet". The call they waited for, `r5_update_install_offline()`, has been in the tree since 13 Dec 2026.

**What changed.** `SystemRestore.cpp` in Recovery uses that call. Restore puts recovery's own packages on the R5 volume. Roll back makes the packages of the chosen state the newest again, as "Go back to before" in Settings does. Only packages that R5 has now are replaced; what is replaced is kept as an earlier state. The R5 volume is read-write only during this. The boot counter goes away after it, because the loader would otherwise keep starting the state in it. When nothing differs, Recovery says so. `r5_update_install_offline()` skipped a package whose file on the target was damaged; it is now known by its file name and replaced.

**Limits.** "Recover with the latest version" stays hidden. A package that recovery's build needs and that R5 does not have is not added. As with "previous state" in the boot menu, no post-install scripts run.

**Tested.** In QEMU (KVM, UEFI), on an installed disk where one package had been replaced by a newer one. Restore puts recovery's package back, and also a damaged one; R5 starts. A second time it says "Nothing had to be replaced". Roll back returns to the state before that, and R5 starts. A state with a damaged package is refused, and nothing changes. **Not tested:** a real update from the channel, the start after an update that failed, `r5update recovery` (it refuses a build that the update service did not install), and a real computer.

## 2026-12-23 - Recovery: a connected USB drive is found, and packages are listed once

**Problem.** Found in QEMU with the installer round.

- A USB drive with FAT that was connected before the start was not offered in "Copy files", nor for "Save log": `mount_server` skips it at the start, and only mounts a drive that is plugged in later.
- `package_daemon` wrote every package twice in `administrative/activated-packages` at the first boot: once as active, once as added. The system starts the same, but Restore then copied each package it replaced twice and left the second file in `system/packages`.
- On "Choose a disk" the note about a Windows that is not fully shut down ran out of the window, so nobody could read what to do.
- The two white cards of Restore and "Copy files" had a gray band behind their lines.

**What changed.**

- In recovery and on the installation medium `mount_server` mounts external drives at the start too, with the setting for removable drives. An installed R5 is unchanged.
- The list names every package once. Disks that have the old list are read right: by Restore, Roll back, `r5_update_install_offline()` and "Go back" of the update service.
- The note wraps.
- The lines take the color of their card.

**Tested.** In QEMU (KVM). A FAT drive that was connected before the start is in "Copy files" at once, also two drives. `activated-packages` has 127 lines, all different, on R5 and in recovery; Restore leaves one file per package. The lines have the color of their card. The note about Windows is on two lines and complete. **Not tested:** a real computer.

## 2026-12-23 - Archives look like folders in a color

**Problem.** ZIP, RAR and the other archives had Haiku's paper parcel ([#5758](https://github.com/r5-operating-system/r5os/issues/5758)), although Tracker opens most of them as a folder.

**What changed.** Twelve archive types have Haiku's folder with a colored back, a light front and the name of the format on it: ZIP, 7Z, RAR, TAR, GZ, BZ2, XZ, ZST, LZ, LHA, XAR and CAB. New `scripts/generate-archive-icons.py`; it writes the type files with the code of `scripts/generate-package-icons.py`. The Archives page of Settings shows the ZIP icon, so it changes too.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 32).

**Limits.** At 16 pixels the letters cannot be read. LZ, LHA and XAR, and a plain `.gz`, have the folder too but open in Expander.

**Tested.** Built (jam_exit 0) and seen in QEMU by the lead: the twelve types in Tracker, list and icon view; the types of real .zip, .tar, .tar.gz, .tar.xz and .tar.bz2 files are recognized as before, and a .zip opens as a folder with its icon in the count line; Settings, Archives shows the ZIP folder with the wrench. Icon-O-Matic's Check panel gives an outline of 96 % for all twelve. **Not run:** an existing account for these twelve types; the refresh of #5779 is the same for every type.

## 2026-12-23 - Network and Disks: a wider black line

**Problem.** The black line of these two icons was thinner than that of the others: 87 % and 86 % of the outline is dark at 32 pixels, where 90 % is the limit. Haiku's globe and drive are drawn smaller in them, and their line became thinner with them.

**What changed.** The line of the globe and of the drive is wider (`scripts/generate-modern-icons.py`). The drive moved half a unit to the right and the whole Disks icon 0.8 up, so the line stays inside the icon. The drawings are the same. The type file of Disks (`distro/mime_db/application/x-vnd.be-root`) follows (`scripts/generate-tracker-type-files.py`).

**Chosen.** By the owner, 23 Dec 2026.

**Tested.** Built (jam_exit 0) and seen in QEMU by the lead: Network in Settings and Disks in Tracker. Icon-O-Matic's Check panel gives an outline of 100 % for both, the other checks are green. `--check` passes for both scripts.

## 2026-12-23 - Accounts: the last four icons reach an existing account too

**Problem.** Four types had no icon in the system's file type database: files without a type, Disks, printers and print jobs. Tracker wrote its own into each account once, so an existing account kept the old printer and Disks icons ([#5778](https://github.com/r5-operating-system/r5os/issues/5778)).

**What changed.** The system has these types now, with the icons of `TrackerIcons.rdef` (`scripts/generate-tracker-type-files.py`). At the next sign-in an icon that R5 shipped before for one of them is replaced (`MimeDatabaseRefresh.cpp` has the list); an icon the person chose stays.

**Tested.** Built (jam_exit 0) and run in QEMU over two starts by the lead, with an account that had the old icons: Disks, printers and packages have the system's icon after the next sign-in, and an icon the person chose for print jobs stays. A new account gets no copy of its own for files, Disks and printers. `--check` passes.

## 2026-12-23 - Software packages: a cardboard box as their icon

**Problem.** Packages showed Haiku's paper parcel with a string ([#5758](https://github.com/r5-operating-system/r5os/issues/5758)).

**What changed.** A software package is a narrow cardboard box closed with tape. An `.hpkg` has the three blocks of Haiku's application icon in front of it. New `scripts/generate-package-icons.py`; the two type files in `distro/mime_db` are Haiku's with only the icon changed.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 31). ZIP, RAR and the other archives keep the parcel for now.

**Tested.** Built (jam_exit 0) and seen in QEMU by the lead: both boxes in Tracker (list and icon view) and on the File types page, the box for packages without an icon of their own in SoftwareUpdater and HaikuDepot, and an `.hpkg` opens HaikuDepot. Icon-O-Matic's Check panel gives an outline of 100 % for both. **Limit:** the packages that come with the image have no file type, so Tracker still shows those as plain files, as it did before ([#5782](https://github.com/r5-operating-system/r5os/issues/5782)).

## 2026-12-23 - The boot disk has no mark again

**Problem.** Since #5774, earlier today, Tracker showed the R5 pebble on the boot disk. The owner had only asked for new spare pictures without Haiku's logo, not to show them. The entry below says the choice of 20 Dec was replaced; that was wrong.

**What changed.** The boot disk shows the plain drive again, or the plain NVMe board. The two pictures with the pebble stay as spare pictures that nothing shows.

**Tested.** Built, and seen in QEMU (KVM, 1280x800) with an IDE and an NVMe boot disk, on the Desktop and in a Tracker window: no mark on either.

## 2026-12-23 - Accounts: new icons and file types reach an account that already exists

**Problem.** An account kept the old icons after R5 changed them ([#5775](https://github.com/r5-operating-system/r5os/issues/5775)): the Sound page showed the hand bell to an account from before the new icon. The account's own file type database hides the system's, type by type, and Login had copied the whole system database into it at the first sign-in (since week 44).

**What changed.** That copy is gone. At every sign-in, before the desktop starts, Login (`distro/users/MimeDatabaseRefresh.cpp`) compares each attribute of the types in the account's database with the system's. It keeps the hashes of what the system had at the previous sign-in in `~/config/settings/system/mime_db_base`. A value that still equals that gets the system's new value; one the person changed stays. A type the system dropped goes too, when the person did not change it.

**Why not only drop the copy.** Tried in QEMU: with an empty database, one sign-in made copies of 83 types again, because programs that set something on a type copy the whole type first. Those would get old as well.

**Accounts from before this build** have no hashes yet. Login finds the copy it made at the first sign-in, as the longest run of types created right after each other, and writes a first base for it before it changes a type. An application's own type gets the system's values, and so does a type of that copy that nothing wrote to later. So an icon the person had given to an application's own type is replaced once; a preferred application chosen for a document type stays. A newer account that lost its base keeps everything that differs; an old one is known by the two folder types, which every sign-in used to write.

**When something goes wrong.** A type that cannot be read or written keeps its old base, so it is tried again at the next sign-in. An attribute that a full disk left empty gets the system's value. What Login reads from a home has a limit (64 MB, 100,000 entries); over it, nothing is changed and the sign-in goes on. In a home only the person's own files and those of a package count, as in the Storage Kit.

**Limit.** When a type changes in the system twice between two sign-ins, and a program copied it in between, the copy looks like the person's choice and stays ([#5777](https://github.com/r5-operating-system/r5os/issues/5777)).

**Also.** The two folder types are no longer overwritten at every sign-in, so an icon the person gives a folder type stays.

**Tested.** Built, and run in QEMU (KVM) over six starts of one account. An account with the old full copy and the icons of 20 December gets the new icons at its next sign-in, and so does an old account without that copy. A preferred application for a document type, a changed description, and the name given to an application installed in the same session stay. A type the system dropped goes, and stays when the person changed it. With a damaged base nothing of the person changes. The base is 126 KB, mode 0600, owned by the person. Two independent reviews of the code; their findings are fixed. Not tested: a full disk, a power cut during a sign-in, and the time it adds to a sign-in.

**Not done here.** Tracker itself writes the icons of four types into each account ([#5778](https://github.com/r5-operating-system/r5os/issues/5778)); see the entry above.

## 2026-12-22 - Tracker and Deskbar icons: R5's windows

**Problem.** The windows in both icons had thick gray beveled frames, which no longer look like the windows on screen.

**What changed.** The windows are flat with a thin edge and a yellow tab, like R5's. Tracker's dog has light in its eyes and on its nose. The dog, the desk and the cubes are Haiku's and did not change: they come from BeOS. The preferences programs of both have the same icons. New `scripts/generate-desktop-icons.py`.

**Chosen.** By the owner from sketches (`docs/design/ICON-PERSPECTIVE.md`, section 26).

**Tested.** Drawn in Python at 16, 32, 64 and 256 pixels; the outline is 100 % on both. `--check` passes. Built, and seen in QEMU (KVM, 1280x800) on the desktop, in the Deskbar, in Tracker and on the Settings pages.

## 2026-12-22 - Shortcuts, Keymap and Login icons: the same black outline as the rest

**Problem.** These three had less black round them than the other icons, so they looked faint. Shortcuts had a blue line round two keys, Keymap a thinner line, and in Login the padlock's line shrank with the padlock.

**What changed.** All three have the normal black line. In Shortcuts the pressed keys themselves are blue, Haiku's leaf is gone, and the icon is as large as the others. New `scripts/generate-key-icons.py` writes Shortcuts and Keymap from Haiku's icons; `scripts/generate-login-icon.py` widens the padlock's line. `icons/` has the new Login icon.

**Also fixed.** `measure_icons.py` left a small gap where a closed line starts. That gap was only in its pictures, not in the icons.

**Chosen.** By the owner from sketches (`docs/design/ICON-PERSPECTIVE.md`, section 25).

**Tested.** Drawn in Python at 16, 32, 64 and 256 pixels: the outline is 100 % on all three, up from 70, 80 and 71 %. `--check` passes. Built, and seen in QEMU (KVM, 1280x800) on the desktop, in the Deskbar, in Tracker and on the Settings pages.

## 2026-12-23 - Notifications and the print servers: a wider black line

**Problem.** In R5 the black line of these icons was too light: Icon-O-Matic's Check panel measured 77 % for Notifications and 76 % for print_server, where 90 % is the limit. Haiku's renderer mixes colors with gamma 2.2, so a line narrower than a pixel comes out lighter than in the Python drawing.

**What changed.** The line is 2.5 units wide in place of 2, before the icon is made smaller. The drawings are the same. `print_addon_server` and `notification_server` use the same two icons.

**Tested.** Built, and seen in QEMU (KVM, 1280x800) on the Notifications page of Settings. Icon-O-Matic's Check panel in R5 measures the outline at 100 % for both. `--check` passes.

## 2026-12-23 - Shared, Downloads, System and the boot disk: new icons

**Problem.** Shared looked like any other folder, Downloads showed a floppy disk, and the system folder showed Haiku's leaf. The boot disk looked like every other drive.

**What changed.** Shared shows two people, Downloads a green arrow, and the system folder and the boot disk the R5 pebble as in WavePebble 3D's icon. An NVMe boot disk has the pebble too. Tracker knows Shared as one of its well-known folders, so the link on the Desktop shows the icon. `R_BootVolumeIcon` is one picture now, in place of Haiku's official and nightly ones. New: `scripts/generate-tracker-folder-icons.py`, `r5_nvme_boot_icon.h`, `R5_ICON_SHARED_FOLDER` (14) in `libr5icons.so`. The check `pebble-one-source` accepts the pebble in Tracker's two files only when its colours and paths are the pebble's own.

**Chosen.** By the owner from sketches (`docs/design/ICON-PERSPECTIVE.md`, section 30). This replaces the choice of 20 Dec 2026 to have no mark on the boot disk. The pebble in these icons is MIT (`docs/LICENSING.md`).

**Tested.** Built, and seen in QEMU (KVM, 1280x800) with an IDE and an NVMe boot disk: Shared on the Desktop and in Tracker, Downloads, the system folder and both boot disks. Icon-O-Matic's Check panel in R5 measures the outline at 92 to 97 % (the limit is 90 %). `--check` passes. Not tested: a second disk next to the boot disk, and a standard account.

## 2026-12-23 - Notifications, Printers and the print servers: new icons

**Problem.** Haiku's horn, round gray printer and tower computer looked dated next to the other icons.

**What changed.** Notifications and the notification server show two notifications with a red mark. A printer is a page that comes out of a slot: in Printers, in Tracker, on the printer drivers and on Sendan's Print button, and with the red PDF label on PDFWriter. The two print servers are a server of three layers with that page. New `scripts/generate-print-icons.py`. `generate-modern-icons.py` now reads R5's own copy of `TrackerIcons.rdef`, so the two scripts do not undo each other's icons.

**Chosen.** By the owner from three rounds of sketches (`docs/design/ICON-PERSPECTIVE.md`, section 28).

**Limits.** An account that already has the old printer icon in its MIME database may keep it.

**Tested.** Drawn in Python at 16, 32, 64 and 256 pixels; the outline is at least 96 % on all. `--check` of both scripts passes. Built, and seen in QEMU (KVM, 1280x800) on the Settings pages, with the wrench. The Print button of Sendan was not looked at.

## 2026-12-23 - Sounds: a wooden speaker as its icon

**Problem.** Haiku's hand bell did not fit the other icons.

**What changed.** Sounds and the Sound page of Settings show a wooden speaker with two blue sound waves. New `scripts/generate-sounds-icon.py`. The keys of the Shortcuts icon are 4 % smaller: the point of their shadow was cut off at the right edge.

**Chosen.** By the owner from two rounds of sketches (`docs/design/ICON-PERSPECTIVE.md`, section 29).

**Tested.** Icon-O-Matic's Check panel in R5 measured the first version at 65 % outline (QEMU, 1280x800), where the Python drawing said 100 %: Haiku's renderer mixes colors with gamma 2.2, so a black line narrower than a pixel comes out lighter. The line is wider now. A Python copy of that renderer gives 100 % for it, and 65 % for the first version. `--check` passes. **Not tested:** the wider line in R5.

## 2026-12-23 - Settings: no warning on a layout's own modifier keys

**Problem.** Keyboard, Special keys showed a warning next to Option and Command on the default layout. US-International has right Alt as Option, so that it works as AltGr; that is how the layout is meant, not a mistake (#5676).

**Change.** The page compares a role with the layout as R5 ships it. The same two keys get no warning. A mismatch the person made still does, and two roles on one key still get the stop icon.

**Tested.** QEMU, as uid 1001: no icon on the default layout, where the right Option and Command keys are swapped (0x5f and 0x67); Control with its right key taken away gets the warning; Control and Option on the same keys both get the stop icon.

**Checked, no change.** A program that crashes under an ordinary account shows the crash window, and Terminate ends it (#5500); the earlier silent kill did not come back on two builds of 22 Dec, and its cause was not found, so the issue stays open. The lock screen follows the person's 12 or 24 hour clock, also when it changes while the screen is locked (#4598). `BDatagramSocket::Bind()` does pass on `reuseAddr` (Haiku 18610).

**What's new.** Build 10117 covers this night's network round and icons.

## 2026-12-22 - BootManager and CharacterMap: new icons

**Problem.** Haiku's boot and treasure map did not fit the other icons.

**What changed.** BootManager is a disk with a blue power button. CharacterMap is four colored blocks with Å, ¥, é and &. `scripts/generate-modern-icons.py` writes both into copies of the programs' Haiku rdefs.

**Chosen.** By the owner from sketches (`docs/design/ICON-PERSPECTIVE.md`, section 27).

**Tested.** Drawn in Python at 16, 32, 64 and 256 pixels; the outline is 100 % on both. `--check` passes. Built, and seen in QEMU (KVM, 1280x800) in Tracker.

## 2026-12-22 - Kernel: three bugs in memory protection, NVMe and /dev/dprintf

**Memory (#5746).** When a program changed the protection of a writable area, pages it still shared copy-on-write with another program, or with a file, could become writable in place. A write then landed in the other program or in the file. Haiku fixed this in 16c2eb96b2, and R5 takes that fix over in `vm_set_area_protection()` and `_user_set_memory_protection()`: a page that belongs to a lower cache stays read-only until it is copied.

**NVMe (#5638).** The driver reported a request as finished and used it afterwards, when it may already be gone. It could also start on the rest of a request that had failed. R5 follows Haiku 146e6de6d9 in a smaller form: the return types stay as they were. A request that fails early (past the end of the disk, or memory that cannot be locked) is now reported as failed too.

**`/dev/dprintf` (#5657).** The driver read the program's buffer directly and walked past its end when the text held null bytes, which could stop the kernel. It now copies 511 bytes at a time and writes what is between the null bytes.

**Tested.** QEMU with KVM, once from an NVMe disk and once from IDE, as uid 1001. A test program forks and adds execute permission in the child, and does the same on a private file mapping. On the build before this change the child's write reached the parent and the private write reached the file; now neither happens, and code in a shared page still runs once execute is added. Written to `/dev/dprintf`: text around null bytes, 4 KB of only null bytes, and a line of 1500 characters. 48 MB written, copied and read back on each disk, then six copies at the same time, all with the same checksum. **Not tested:** an NVMe request that fails, and real hardware.

## 2026-12-22 - Disks and NetworkStatus: no more floppy disk and tower computer

**Problem.** Disks on the desktop still showed a floppy disk and a CD. NetworkStatus and its five pictures in the Deskbar showed a tower computer.

**What changed.** Disks is a drive with an NVMe board and a USB stick (`R_RootIcon` in R5's copy of `TrackerIcons.rdef`). NetworkStatus is a network plug; the light still shows the state. `scripts/generate-modern-icons.py` writes both.

**Chosen.** By the owner from six sketches (`docs/design/ICON-PERSPECTIVE.md`, section 24).

**Limits.** An account that already has the old Disks icon in its MIME database keeps it. The five pictures show only in the Deskbar's classic style; the modern style draws symbols. Correction to the entry below: MusicCollection is not in the regular image, so its new icon does not show there.

**Tested.** Drawn in Python at 16, 32 and 64 pixels. Disks and the program icon of NetworkStatus meet every number of the icon rule; the picture for no device is smaller than the rule asks, because it has no cable. `--check` passes. Built and seen in QEMU (KVM, 1280x800): NetworkStatus in Tracker. Not seen: Disks on the desktop, and the five pictures in the classic Deskbar.

## 2026-12-22 - Memory, MIDI Monitor, MusicCollection, Wi-Fi and Bluetooth: new icons

**Problem.** Memory, MIDI Monitor and MusicCollection had the icon of Pairs, the MIDI server and MediaPlayer. Wi-Fi's icon was flat, and Bluetooth's shadow was paler than that of the other icons.

**What changed.** Memory is four cards with a pair open, MIDI Monitor a keyboard with a note, MusicCollection three albums in a row. Wi-Fi and Bluetooth are the sign on a blue board. The bluetooth_server has the Bluetooth icon too. New `scripts/generate-program-icons.py` writes them. `Bluetooth.rdef` is now R5's copy, which `scripts/apply-bluetooth.py` puts over Haiku's.

**Chosen.** By the owner from fifteen sketches (`docs/design/ICON-PERSPECTIVE.md`, section 23).

**Limits.** The Wi-Fi and Bluetooth items in the Deskbar keep their own icons.

**Tested.** Drawn in Python at 16, 32 and 64 pixels: each meets every number of the icon rule. `--check` passes. Built and seen in QEMU (KVM, 1280x800): Memory, MIDI Monitor, Wi-Fi, Bluetooth and the bluetooth_server in Tracker, Wi-Fi and Bluetooth also on their Settings pages. MusicCollection was not seen: it is not in the regular image.

## 2026-12-22 - Installer, CodyCam, Network, RemoteDesktop and DriveSetup: new icons

**Problem.** Their icons showed a CD, a ball webcam, a tower computer, a torn picture and an open hard disk.

**What changed.** Installer has a USB stick next to Haiku's box, CodyCam is a webcam on a foot, Network a globe with a router, RemoteDesktop one desktop on a screen and a laptop, and DriveSetup a drive with a pie chart. The "Install R5" card of the welcome screen has the Installer's new icon too. New `scripts/generate-modern-icons.py` writes them into R5 copies of the programs' rdefs.

**Chosen.** By the owner from fifteen sketches (`docs/design/ICON-PERSPECTIVE.md`, section 22).

**Tested.** Drawn in Python at 16, 32 and 64 pixels: each meets every number of the icon rule. `--check` passes. Built and seen in QEMU (KVM, 1280x800): all five in Tracker, Network also on the Connections page of Settings. Not seen: the "Install R5" card on the installation medium, and Device Manager.

## 2026-12-22 - Icons for CPU Info and Quick Preview, a new mount_server and Godot

**Problem.** CPU Info and Quick Preview had no icon of their own; CPU Info's window showed ActivityMonitor's. The mount_server's icon had a floppy disk and a CD. Godot's flat logo did not look like the icons next to it.

**What changed.** CPU Info is a processor and Quick Preview a window with a picture. The mount_server has an NVMe board on Haiku's own drive; its rdef is now a copy in `distro/smb/src/servers/mount/`. Godot is its logo as a board standing on Haiku's floor axes. New `scripts/generate-info-icons.py` writes the first three, `scripts/generate-godot-icon.py` the last; `scripts/floor_icon.py` can keep some shapes of an existing icon (`subset()`).

**Chosen.** By the owner from sketches: C1, Q3, N2 and G1 (`docs/design/ICON-PERSPECTIVE.md`, section 21, which also lists the icons still left).

**License.** Godot's logo is CC-BY-4.0 (Andrea Calabró). `Godot.rdef` and `THIRD_PARTY_NOTICES.md` now say that it was changed.

**Limits.** Godot's icon is in the `godot` package, not in the image: it shows after that package is packed and uploaded again. The two new icons are not in `icons/` yet.

**Tested.** The four icons drawn in Python at 16, 32 and 64 pixels: each meets every number of the icon rule. `--check` of both scripts passes. Built and seen in QEMU (KVM, 1280x800): CPU Info in Tracker, the Deskbar and its own window, Quick Preview and the mount_server in Tracker. Godot was not seen; its package has to be packed again.

**Fixed in the first test.** Without the panel the canvas shrank along with the window and left an empty strip: the panel's grid column kept a share of the width. The canvas and the panel share one cell now. Settings › Check was not remembered after Alt+Q, and neither was any other window setting: the application saved before the window's closing message arrived. It reads them from the window itself now.

**Tested.** QEMU with KVM, 1280x800, the build of this branch together with #5757 and the network round. Writan: five check marks and a warning for size, 53 of 64. Login: a warning for its outline, 56 % (71 % in the Python measurement, which only approximates Haiku's renderer). All 29 Haiku icons of the design document, opened one by one, pass every row. An empty icon shows dashes. The panel off: the window is narrower, the canvas keeps its size, and the choice is still there after a restart. Readable in R5 dark. **Not tested:** the values following while a point is dragged, and after Undo.
## 2026-12-21 - Appsolutely: the store's look, second round

- **Problem:** after round 1 Appsolutely showed the engine's data in a plain list. The owner chose the store's look on 20 Dec 2026 (`docs/design/APPSOLUTELY.md`, "Store look", L1 to L25, option A) and, on 21 Dec 2026, everything of it except writing reviews and accounts, with the new pieces split between libr5ui and Appsolutely ("Mix").
- **What changed:** libr5ui: `BToolButton::SetCount()` (a count pill) and `SetFilledWhenOn()` (the chosen tab of a bottom bar filled with the accent); `BActionCard::SetPicture()` (a screenshot across the top of a card) and `SetFaintTags()` (a tag as a dot with gray text, for "Made for R5"); all archived and described in `docs/LIBR5.md`. Appsolutely (`distro/apps/appsolutely/`): a new window with Sendan's chrome (`BChromeMenuBar` with File: Sources…, Refresh, Quit; View; Help: About as `BAboutPanel`), the page, and a bottom `BChromeView` with Discover, Categories, the search field, Installed and Updates (with its count); glass while the frosted effect is on, the plain panel without it, round corners under R5 Modern; typing anywhere searches, Escape leaves an app's page. Pages: Discover (a banner that turns every 6 s, with a fade only while window effects are on; "Enhanced for R5 Operating System" and "Popular apps" as picture cards), Categories (one card per category, the category's apps below), Search (filters All, Made for R5, Installed and the categories; R5's apps score higher but stand among the others, P4), the app page (heading with the facts and the install block with progress and Stop; tabs About with screenshots, information and "More like this", Reviews read-only from Haiku's server, Versions with one row per source), Installed (Apps or Everything, sorted by name, size or date; Update, Uninstall, Show in Tracker) and Updates (Update all, "Now also from R5" with Switch to R5 and Not now, which is kept in `~/config/settings/Appsolutely/not_now`). File › Sources… opens Settings › Software update › Repositories through Haiku's Repositories launcher. Engine (snippets in `InstallPackageProcess.cpp`): Stop throws `BAbortedByUserException` from the download progress, so the Package Kit stops the download and no failure alert is shown; a version from a named source may now replace the installed one (an update, or the move to R5). HaikuDepot's rating views, star icons, `support.cpp` and `ScrollableGroupView` are copied unchanged; `RatingViews.h` holds `DiagramBarView` and `RatingSummaryView` from `PackageInfoView.cpp`. The Installed button uses `appsolutely-installed.hvif` from the design (resource 600 in `HaikuDepot.rdef`).
- **Limits:** not in this round: writing a review, accounts, installing from the R5 source (round 3, needs the real R5 package source), "Editor's pick" (no data yet), the licence fact and "Update R5…" for a version that needs a newer R5 (the engine has no licence or requires data for the page), the Free and sort filters of search, two screenshots per search row, and a colour per tag on the category cards. The category icons are Haiku program icons picked for this round. Whether libsolv allows the downgrade that "Switch to R5" can need is not proven.
- **Mistakes, fixed:** the lead's first build stopped in `distro/ui/ToolButton.cpp`: `count_pill_size()` called `px()` before it was declared; `px()` now comes first. A second reading found that the store compared an installed version with `==` on HaikuDepot's `PackageVersion`, whose `operator==` also compares when the package was made, so an installed version never matched a source's ("Installed" in Versions, the R5 check for "Now also from R5"); it now uses `BPackageVersion::Compare()`. `RatingViews.h` includes `<math.h>` and `<String.h>` itself.
- **Fixed after the first QEMU test (21 Dec 2026, 1280x800):** the window stopped answering after the first page (clicks, typing and `hey` got nothing; the app and window threads waited, the banner stopped). Reading of the code, not proven by a stack: the engine's processes sent every state change to the window's port with a send that waits when the port is full, and the window itself did the same when it started the next process (`_FinishCoordinator()` → `Start()` → `CoordinatorChanged()`); while the window built every page after each change, the screenshot downloads filled its port, and the window then waited on its own port for good. Now the engine's news (process states, the latest per process; screenshots that arrived; package changes) waits in lists under a lock, one message posted without waiting wakes the window, and the window takes the news after every message it handles; what it sends itself goes into a local list, and the views post without waiting. Only the page shown, and Updates for its count, are built again after a change; the others when they are shown. 36 "offscreen" threads: `BActionCard` (and `BPageHeader`) copied each icon into a bitmap that accepts views, an offscreen window with its own thread per card; the copy is a plain bitmap now. The page was wider than the window (four cards of at least 280 side by side): the cards are at least 200 wide now (`BActionCard::MinSize()` follows `SetExplicitMinSize()`), Discover, Categories and "More like this" put one to four of them in a row as the window's width allows, and the window's size limits follow its layout. The banner was about 40 high: `BCard` comes with a group layout, and Haiku places a view that has a layout by that layout's sizes, so `StoreBanner::MinSize()` was never asked; the banner has no layout now.
- **Second QEMU test (21 Dec 2026):** layout, banner and threads were right, but the window still answered nothing, drew its first page only after about 40 s, while HTTP downloads went on; no semaphore had a waiter. Reading of the code, not proven: the fix above took the engine's news until none was left, and the processes report all the time (each that ends starts the next), so the window did not return to its port. It now takes one batch per wake-up and posts a wake-up for what came meanwhile, so input gets its turn. A temporary timing log on stdout (`STORE_TRACE`, `APP_TRACE`: each message's start and end, each news batch, each page build and each process started) is in for the next test and is removed before the merge.
- **Third QEMU test (21 Dec 2026):** the trace showed the screenshot news doubling per batch (1, 2, 5, 11, 23, 46) at about half a second each. Proven by the code: the pages read a screenshot with HaikuDepot's `PackageScreenshotRepository::LoadScreenshot()`, which by its own comment by-passes the cache and downloads the picture again, on the window's thread, and every download (`_DownloadToLocalFile()`) is reported to the listener as a newly cached screenshot, once for each card that shows it. Now the process that caches a screenshot decodes it from the disk cache on its own thread (new `LoadCachedScreenshot()`, which never downloads), the news carries the finished bitmap, and the pages take it from the catalog (`StoreCatalog::Picture()`) without reading a file. A screenshot already on disk is reported by the same process, also without network. The screenshots come from the server at card size (640 by 480 at font size 12), so nothing is scaled on the window's thread. The timing log stays in for one more run.
- **Fourth QEMU test (21 Dec 2026):** the window answered; five findings, all fixed. No screenshots: Haiku's `BFileIO` has no `Flush()` of its own (`BDataIO`'s does nothing), so `_DownloadToLocalFile()` told the listener while the end of the picture was still in the stdio buffer, and the decode on that thread failed without a word; the file is now flushed with `fflush()` before the listener hears of it, and each decode writes a trace line. A click on a search, category, Installed or Updates row only selected it: one click on a row now opens the app page, as a card does; a row with a detail (Updates) shows that first, and a double click or Enter opens the page; the versions on an app page do not. The Search page left empty strips beside its two columns: a `BStringView` is at most as wide as its text, and Haiku makes a vertical group at most as wide as its narrowest child (`OneElementLayouter`), so the results column could not grow past its title; section titles now have no maximum width. Categories without apps (Fonts) are no longer shown. Settings starting slowly after the store: nothing in the `BActionCard` change waits (a plain bitmap copy and a size); not looked into further.
- **Fifth QEMU test (21 Dec 2026):** an install through the administrator prompt worked, then warned "Failed to remove transaction directory: Permission denied". Proven by the code, not by a log: for a system install by someone who is not uid 0, package_daemon gives the transaction directory to root before the commit (`Volume::HandleAdminCommitTransactionRequest()`, `SetOwner(0)`; it was made with mode 0700), so the client's `BDirectory::GetEntry()`, which looks up `..` inside it, fails with Permission denied, and the #4790 check, which needs that entry, never ran. `BPackageManager::_CommitPackageChanges()` (libpackage, MIT snippet) now, when the process is not uid 0, leaves the removal to package_daemon and only checks by name that the directory is gone; a directory that is really left behind still gives the warning. package_daemon now logs why its own removal failed, which it did without a word. This covers every program that installs through `BPackageManager` without being uid 0 (Appsolutely, HaikuDepot, Settings › Software update); `sudo pkgman` (uid 0) keeps the #4790 path. Escape on an app page now goes back also when the search field has the focus (the search text stays). The install's step text ("Preparing the installation…") was drawn in the search field's right end, squeezed; an app's install, update or removal now shows its step under the install button of that app's page, cut at the end when long, and the search field keeps only the store's own loading state.
- **Store look 1:1 and square corners (21 Dec 2026, owner):** every page was compared with the mockup (`docs/design/appsolutely/sources-mockup.html`) element by element; the table of what differs and what could not be matched is in the pull request. The owner's rule, recorded before: under R5 (the decorator) and Classic every control is square, only R5 Modern rounds. libr5ui: `BSegmentedControl`, `BToolButton` (face, now a red count pill, colour bar), `BAccentButton` (7 under R5 Modern, as R5 Modern's buttons) and `BActionCard` (tags, dots, picture) take their corners from `theme_corner_radius()`; they were round under R5 too. New in libr5ui: `BActionCard::SetPictureArea()`, `SetTitleNote()`, `AddTag(label, dot)` and a tinted highlight; `BSummaryTitleView::SetPlain()` for the head of a table on a card (`docs/LIBR5.md`). Appsolutely: the banner as the mockup (picture at the right, kicker, Get or Open, dots), Discover's shelves (For you, Games, Create, Work, Internet, Develop) with "See all", cards with the picture 128 high, the Categories header and three columns with the number of apps, Search with the filters at the left (Show, Category, Sort: best match, best rated, newest) and two screenshots on each row, Installed and Updates as a header card and a table card ("Update to …" as a link, What's new under a title), the app page's facts (24 icons, values in bold, captions), the install block (250 by 112, Made for R5 and Editor's pick), the screenshot viewer (372 high, a strip of 180), About and Information on one card, "More like this" with pictures and "See all", the Versions table with its source column, and the bottom bar's text ("Search apps, or what you want to do", "Type anywhere") and separators. The category page of its own waits for the owner's choice on `docs/design/appsolutely/category-page-mockup.html`.
- **Existing classes first (21 Dec 2026, owner: no own solutions or UI elements for what already exists):** every view of Appsolutely was checked against libr5ui, the Haiku kits and HaikuDepot. Replaced: the store's own link label by HaikuDepot's `LinkView` (copied unchanged), the app icon's picture view by HaikuDepot's `BitmapView` (copied unchanged), the page header cards of Categories, Installed and Updates by libr5ui's `BPageHeader`, and the app page's shown and hidden tabs by a `BSegmentedControl` over a `BCardLayout`, as the Tracker page in Settings. Kept, because nothing existing does it (the table in the pull request says why for each): the banner (a `BCard`), the install button with its progress (a `BAccentButton`), the screenshot view (cover, loading text, chosen outline), the facts and labels of the app page, and the rows with buttons and screenshots (`AppListView`). The search field (`BTextField`) now shows the magnifier at its left through Haiku's `BControl::SetIcon()` (`docs/LIBR5.md`), takes all the room between the two lines of the bottom bar and has the bar's height. Search has the mockup's Free box (on; every app here is free) and marks the search words in the rows in the colours of `BSummaryListItem::SetMatch()`.
- **Lead's QEMU round of c415603137 (21 Dec 2026):**
  - The window grew past the screen on Categories, Search and the app page, and the bottom bar went below the edge. Cause: the pages sit in one `BCardLayout`, whose least height is that of its tallest page. Categories (cards plus list) was not in a scrolling page, and after each rebuild the window grew to the layout's least size. Categories now scrolls as a whole, as Discover and the app page do. The window no longer grows past the screen.
  - Return in the search field opens the chosen result, or the first one.
  - App page:
    - the large screenshot is scaled to fit, not cut;
    - the column of thumbnails shows even when there is only one screenshot;
    - a fifth fact, License, comes from the package's own licence list: HaikuDepot's `PackageCoreInfo` got a licence field, filled where the local package data is read;
    - Information lists the licence;
    - the About text takes the card's colour on the dark theme.
  - Apps without screenshots show no empty boxes, in the result rows and on cards. The banner only takes apps with a screenshot.
  - Category icons are the twelve the mockup names. Games was Pairs, which R5 no longer ships; it is now Sudoku. A missing program falls back to the folder type.
  - libr5ui:
    - `BToolButton`, `BActionCard`, `BAccentButton`, `BSegmentedControl` and `BSummaryListView` take their corners from `theme_corner_radius()`.
    - Text on the accent comes from the new `r5_label_color_on()`.
    - The search marks are the new `r5_draw_text_matches()`, in the theme's tab colour. `BSummaryListItem` and the store share it.
  - The category tags keep two styles, because the mockup has them too: a gold dot for R5's own apps, a gray chip for the others.
- **Lead's QEMU round of ffc24b5701 (21 Dec 2026):**
  - **Return did not open a result.** The open was posted before the key was dispatched, so the field's own search message came after it and brought the search page back. The open is now posted after the dispatch.
  - **Leaving Search for a page of the bar empties the field**, so a new word starts a new search instead of being added to the old one ("nanonano"). An app opened from the results, and Escape back, keep the text. The emptied field does not open Search again.
  - **The app page was a narrow centred column.** Haiku's layout makes a vertical group no wider than its narrowest child, and the "About", "Information" and review texts were plain string views. They, the tabs and the page now stretch, so the page runs edge to edge with Discover's 12 margin.
  - **App page facts and thumbnails:**
    - the facts row has no panel band behind it;
    - its values are in the text colour;
    - License is always shown ("Not listed" when the package names none);
    - the thumbnails show the whole screenshot.
  - **Discover's banner** says App of the week, then New (the newest app), then the shelf of each, as the mockup's slides do. The lead's "GAMES" over Godot was the shelf label of the banner's second slide.
  - **The search field's magnifier** is the mockup's size (an 11 ring with a handle) in the field's gray. `BTextField` leaves 8 between the icon and the text.
- **Lead's QEMU round of 0189cda54b (21 Dec 2026):**
  - The lead found that install through the administrator prompt works with no transaction-directory warning, and that Uninstall from Installed works.
  - **Installed header:** Apps/Everything and Sort sat on a gray band that cut through the header card. The controls' group is now see-through, inside the card's line, so `BCard` gives the controls its face. Sort (a `BMenuField`, not a `BControl`) takes the card's colours, and is as wide as "Sort: Name".
  - **An app without screenshots** has no screenshot area on its page; About and Information move up.
  - **Install block:** without labels, the label row goes. The button and the link are centred in the block, and an empty install note takes no line.
  - **Uninstall** asks no administrator when the program already has a Yes. That is by design: the package kit asks with `BAdminRequest` (`distro/rest/src/kits/package/DaemonClient.cpp`), and a Yes is a grant for the program until it quits, the screen is locked, the person switches or logs out, as with Settings' lock. The mockup has no confirmation for Uninstall, so there is none.
- **Lead's QEMU round of 227b1cb40e (21 Dec 2026):**
  - **Crash on quit.** HaikuDepot's shared icons (`SharedIcons`, static `BitmapHolderRef`s; the star on the app page) were deleted by `exit()` after the app_server connection had closed, so `BBitmap::_CleanUp()` stopped the program. Proven by the lead's stack, not by a second run. This happens on every quit once an app page with ratings was shown, not only while installing. `~AppsolutelyApp()` now calls `SharedIcons::UnsetAllIcons()`, as HaikuDepot's `App` does; Appsolutely has no other static bitmaps.
  - **Closing while installing** already waited for the job: `QuitRequested()` empties the queue, asks the running job to stop and closes when it has ended. The job stopped quickly at 0 %, and "Stopping…" went to the search field. That was the wrong place since the step text moved to the app page. "Stopping…" now shows under the app's button, for Stop and for a close, and stays until the job ends.
  - **Stop stays until the job ends.** The page only looked at the app's own package, which is no longer pending once its own download is done while the other packages download. The window now tells the page which apps have a job running or waiting.
  - **Progress bar:** the bar showed only the app's own package. It now shows the whole job: every package the job downloads, weighted by size when all sizes are known (HaikuDepot's `InstallPackageProcess::Progress()`).
  - **Busy text:** the step text is now short enough for the 250 wide block: "Downloading 152 packages", "Downloading (1.2 MiB / 4 MiB)" for one package, "Preparing the installation…".
  - **More like this:** a card whose screenshot never arrived kept an empty picture area. A screenshot the server fails to give now marks the picture missing. Its cards there and on Discover drop the picture area, and the banner and rails leave that app out of their picture rule. The app page also fetches the pictures of cards that appear when it is built again (a new width, a package change).
- **Category page (lead's round 7, the owner's choice of `docs/design/appsolutely/category-page-mockup.html`):**
  - Categories shows only the cards; the list under them is gone, and no card is marked as chosen.
  - A card, a "See all" of a shelf and the category fact on an app page now open the category's own page. That page has a "Categories" button with the back glyph (`r5_button_set_glyph()`), a header card (the category's icon at 48, its name at 22 and its line, the number of apps over "APPS" after a line, and "Sort:" Best match, Best rated or Newest), then a table card like Installed: Name, Rating and Size. Every row has a 40 pixel icon, the name with Made for R5, what the app is in full, the rating, the size, and either Open with "Installed" under it or Install. Escape and the back button go back to the cards. Escape on an app opened from there goes back to the category.
  - `AppListView` gains the parts this needed: an icon size (`SetIconSide()`), the line under the name over at most two lines (`SetWrapsLines()`), the room above and under a row (`SetRowInset()`), a column with a note under it and the rating with HaikuDepot's blue star (`AddColumn(text, width, note, style)`), and a note under the buttons (`SetActionNote()`). The other lists are unchanged.
  - Left out: the mockup's line "7 of 88 shown; scroll for more". The list shows every app of the category and scrolls inside its card, as Installed does.
- **Category page, the lead's review of round 7 (QEMU, R5, R5 Modern, dark):**
  - **A word per line.** The description wrapped after every word. The rows were measured at a width the list did not have when they were drawn; why the list's resize did not measure them again is not found out. A list that wraps now measures its rows again at the width it draws them at, and wraps at the room the Name column really has, up to the Rating column. At most two lines; a longer description ends the second in "…". The icon stays centred on the name and the description.
  - **A click on a card did nothing.** The click landed on an app's chip in the card (Memory in Games). BActionCard sends nothing for a chip when the card has no tag message, and the store gave none. Found by the lead in QEMU. A chip now opens the app it names, through the same message as a click on an app elsewhere; the rest of the card opens the category. The faint Made for R5 label on the app cards (Discover, More like this) opens the app as the rest of the card does. Mistake: the first fix guessed another cause (the page built again during a click) and held rebuilds while a mouse button was down; that was not the cause and is removed again.
  - **Sort cut off under R5 Modern.** Its width was measured before the field was in the window, and R5 Modern's frame did not fit. It is now measured once it is attached, and again after a choice, on the category page and on Installed.
  - **Made for R5 and Installed:** a row of an R5 app has the faint Made for R5 after its name, and an installed app has Open with "Installed" under it, in every category. Not seen in Education; the lead checks Games next.
- **Category page, the lead's review round 2 (QEMU, R5, R5 Modern, dark):**
  - **Sort still cut off under R5 Modern.** The fix above was wrong. Measured in the lead's screenshots: under R5 Modern the field's frame stops at x 1126, 3 pixels before the room the layout gave it (1129, where R5 draws its right edge). The cause is the width fixed on the field: the layout gave the field's place its real minimum, but Haiku's `AlignInFrame()` shrinks a view to its own maximum, and that maximum was the width measured earlier. The field then laid its menu out at its real width, past its own right edge. Why R5 Modern's minimum grew after the measurement is not found out. The fixed width came from a time when the controls' group took half the header; the group and the field now take weight 0, so the layout gives the field exactly its minimum. The fixed width is gone on the category page and on Installed.
  - **Empty action cell.** Doubles, Godot, Memory and Patience showed nothing in the last column, because their source cannot install. The row now shows the gray Install of the app page (Get on Search), which does nothing when clicked; a click on it opens the app as the rest of the row does. Memory, Patience and Doubles are in the image, but inside the system package, not as packages of their own; the store's installed list (`BPackageRoster::GetActivePackages()`) and HaikuDepot's package state only know packages, so they do not see them as installed. No other detection was added.
  - **Row height.** The rows now follow the mockup's `.crow`, measured in it: the name 18 high, 2 under it, a description line 15.5, the note under the button 17, 10 above and under, and the line under the row. A row is 61 high, or 68 to 69 with "Installed" under the button (the mockup: 61 and 68). The lead's 72 is not what the mockup measures.
- **CI quality checks (cppcheck) on the copied HaikuDepot code, four findings:**
  - `PackageClassificationInfo.cpp`, `fIsDesktop` not set (uninitMemberVar): a real bug. The builder made from an existing classification did not set it, and `_Init()` did not copy it from the source either, so the first change to such a builder (another prominence, say) built a classification with an undefined desktop flag. Both are fixed: the constructor sets it, and `_Init()` copies it. Haiku's own HaikuDepot (`src/apps/haikudepot/packagemodel/PackageClassificationInfo.cpp`) has the same two lines.
  - `ServerIconExportUpdateProcess.cpp`, `inputFile` leaked (resourceLeak, twice): not a leak. `BFileIO(file, true)` takes the `FILE*` and closes it on every way out, which cppcheck cannot see. This is R5's own code (unpacking R5's compressed icon file, not in Haiku); it now uses `BFile`, which owns its file, instead of `fopen()` and `BFileIO`.
  - `StorageUtils.cpp`, `exists` not set (uninitvar): not a bug. `ExistsObject()` always sets it, and it is read only after that call succeeded. The two values are now set where they are declared. Haiku's own `util/StorageUtils.cpp` has the same lines.
  - Compiled with the tree's flags, without errors or warnings. cppcheck itself was not run here; the CI runs it.
- **Timing log removed:** the temporary `STORE_TRACE` and `APP_TRACE` lines on stdout (21 Dec, for the hang) are gone, as agreed before the merge.
- **Tested:** the changed files compile with the tree's own flags and the cross compiler, without errors or warnings. Round 7 was built and run in QEMU by the lead (four findings, above); the fixes are not built or run yet.

## 2026-12-21 - Files: a new folder no longer gets a removed folder's parent (#5539, #5546, #5576; not built yet)

- **Problem:** in the Godot E3 QEMU run of 15 Dec, `getcwd()` failed in a new folder under `/tmp` right after `pkgman uninstall` (`pwd: couldn't find directory entry in '..' with matching i-node`); later probes were fine again. Any program that calls `getcwd()` there broke, the Godot editor among them. The lead's E3 run of 20 Dec printed no such line, so the package path hits it only by chance.
- **Cause (code reading and review, not yet shown in a boot; the review rates it plausible to likely):** the VFS answers `..` from the entry cache first (`lookup_dir_entry()`), and nothing took a folder's `..` out of the cache when its inode was freed. On BFS a folder's ID is its inode's block, which is handed out again soon. `bfs_remove_dir()` takes the folder's `..` out, but `bfs_lookup()` put it back when something looked into the folder while it was removed but still in use; `bfs_rename()` over an existing empty folder left that folder's `..` behind. The next folder created in the freed block got the stale `..`, so `getcwd()` walked into the wrong folder or one that is gone. The probes were fine again because each probe's own `rm -rf` removed its folder, and `bfs_remove_dir()` took the stale `..` out with it (the cache has no timer). Stock Haiku has the same holes; R5's folders-by-reference walk (a `..` walk from the folder of each node monitor and live query notice for a signed-in account) makes lookups in removed folders common while a package change removes the package daemon's transaction folders.
- **What changed (VFS):** `free_vnode()` in `vfs.cpp` takes a removed folder's `..` out of the entry cache before the file system frees the inode, for every file system. A removed folder always goes through `free_vnode()`, because `remove_vnode()` needs the vnode loaded. `EntryCache::Add()` (new copy `distro/kernel/src/system/kernel/fs/EntryCache.cpp`) without memory for the new entry now removes an older entry for the same name instead of leaving it, so a failed add never leaves a stale "not found" or a stale node behind (#5576).
- **What changed (BFS, `kernel_interface.cpp`):** `bfs_lookup()` caches nothing found in a removed folder (the flag is set under the folder's write lock, our read lock keeps it stable); `bfs_rename()` drops the replaced folder's `..`, takes the moved folder's old `..` out before adding the new one, and takes it out again when the move is rolled back; `bfs_create_dir()` takes out any `..` for the new ID and adds the right one before the new name is cached, and takes it out if the transaction fails; a failed `bfs_remove_dir()` put back `..` as the folder itself, so `getcwd()` in it returned a cut-off path: it is the folder's parent now.
- **What changed (ext2, btrfs, #5546):** the same failed-removal line, copied into `distro/kernel/src/add-ons/kernel/file_systems/{ext2,btrfs}/kernel_interface.cpp` and fixed the same way. The ext2 copy also fixes `ext2_ioctl()` for `FIOSEEKDATA`/`FIOSEEKHOLE`: a program's own `ioctl()` passed its buffer, which ext2 read and wrote directly (a fault under SMAP, found by check smap); after review: a kernel buffer (from `lseek()`) is copied directly, any other address must be a user range and goes through `user_memcpy()`, else `B_BAD_ADDRESS` (the first version took every non-user address for a kernel one, and missed `#include <kernel.h>`, so it would not have compiled). `ext2_rename()` never updated a moved folder's cached `..`, so `getcwd()` in a folder moved to another parent could walk into the old one: it now takes the old `..` out, adds the new parent once nothing can fail, and takes it out again if `Done()` fails; it also drops a replaced folder's `..`, checks the `..` write, and puts the rollback entries under the right folders (Haiku had them swapped). `apply-kernel-bugs.py` copies the three new files. The R5 BFS `R5_BFS_IOCTL_GET_PARENT` also takes only a kernel buffer now (it was safe already, since a descriptor always has a cookie).
- **Checked and left:** FAT and NTFS remove a folder through `remove_vnode()`, so the VFS change covers them; xfs, reiserfs and exFAT are read-only (exFAT does cache names, but an ID is never handed out again); packagefs, ramfs, iso9660 and UDF do not use the entry cache. Other names cached for a removed folder (`.`, "not found" entries) are harmless: `.` is the same ID; in BFS and ext2 every create path overwrites a "not found" entry, and FAT and NTFS never cache "not found". Left: ext2's lookup takes no lock, so a lookup that read the old `..` just before a move could still cache it afterwards; that holds for every name in ext2 and is Haiku's design.
- **Test (for the lead):** `scripts/getcwd-5539-root.sh` (root) first makes the stale `..` on purpose, ten rounds: five "remove" rounds (sit in a folder, remove it, look at `..`) and five "rename" rounds (look at `..`, then `mv -T` an empty folder over it), each followed by new folders in the same allocation group until one reuses the old inode, and `pwd -P` there. Then ten `pkgman install`/`uninstall` rounds of a small package it builds, while `scripts/getcwd-5539-guest.sh` (the signed-in account) checks `getcwd()` every 100 ms in a `/tmp` folder and in a new one each time. Both run under `scripts/qemu-stability-tests.py`. A round that could not be set up says NOT TESTED, never PASS. Each way is counted on its own (`reuse remove PASS`, `reuse rename PASS`), and `reuse PASS` needs both. The checker's time for the package rounds starts when they begin (`pkgstart`), so slow reuse rounds can't cause a false FAIL; run with `STAB_DEADLINE=1800`. The harness gives QEMU 4096 MB, so the entry cache has its large size (16 × 8192 entries) and a round's folders don't push the stale `..` out. Expected on main: `reuse FAIL`; with the fix: `reuse PASS`, `package PASS` and `checker PASS`. On main, a run without `reuse FAIL` means "not reproduced", not "no bug".
## 2026-12-21 - Packages: a package dropped into the packages folder no longer waits for the network (#5553)

- **Problem:** a package put into `/boot/system/packages` by hand (Tracker, a script, a test) was activated only after the package daemon had refreshed every remote repository. In the Godot export test (#5535) that took about 75 s per package; part of that was the IPv6 timeout fixed in #5739. Without a network it was slow or failed, also for a package whose requirements were all installed.
- **What changed:** `PackageManager.{cpp,h}` of the package daemon are copied unchanged into `distro/rest/src/servers/package/` (first commit), and changed in SPDX snippets with `Root.cpp`. `Root::_ProcessNodeMonitorEvents()` first runs `PackageManager::HandleUserChangesLocally()`: `Init(B_ADD_INSTALLED_REPOSITORIES)` only, the user's additions and removals as before, then one `BSolver::VerifyInstallation()` without asking anyone. Without a problem it goes on to `VerifyInstallation()` and applies the change, with no network. A missing requirement, a conflict or a solver error stops it before anything changes, and a new `PackageManager` runs Haiku's path unchanged (`HandleUserChanges()` with the remote repositories and their refresh), so the problem window can still offer the missing packages. The syslog says which path was taken ("handled with the installed packages" or "requirements missing, adding the remote repositories"). Removing a package by hand was already handled with the installed packages only and is unchanged.
- **Limits:** a package that needs something from a repository still waits for the refresh, as before; offline it then gets the old repository cache, or the problem window. A package file the daemon cannot read is skipped in `Volume::_PackagesEntryCreated()`, as before. Only the system location runs this path.
## 2026-12-21 - Network: TCP, IPv6 and multicast fixes from open RenkuOS pull requests

- **Problem:** fourteen open network pull requests of RenkuOS (RenkuOS/Source, MIT) were compared with R5. Not in R5 yet: after `connect(AF_UNSPEC)` a UDP socket still counted as connected, so `sendto()` failed with `EISCONN` (#1766), and a send whose copy spanned more than one buffer node dropped the copy error, so a bad user address could count as sent (#1764). TCP ignored ICMP "destination unreachable" during `connect()` and retried the SYN until the 75 s timeout (#1665). IPv6 fragments got a new identification each, the last one carried the whole packet, and the others shared one rewritten header, so a large IPv6 datagram could not be put back together (#1661). `IP_MULTICAST_LOOP` looped multicast back through the loopback interface only, so a group member on the outgoing interface of the same host got nothing, and IPv6 had no `IPV6_MULTICAST_LOOP` at all (#1725, #1667). Neighbor solicitations were routed by their multicast destination and so left through the default route's interface to the router's multicast MAC, and after an address was replaced they still came from the old address (#1724). The flags of an interface address (auto-configured, configuring, tentative) could be set but not read back (#1662).
- **What changed:** `net_socket.cpp` and `net_buffer.cpp` take #1766 and #1764. `TCPEndpoint.cpp` takes #1665 with the merged RenkuOS #1554 it needs (`FLAG_CLOSED` only while the endpoint holds its own reference); in `SYN_RECEIVED` only a hard error (port or protocol unreachable, prohibited) resets, as a RenkuOS reviewer asked, and the quoted sequence number is checked (RFC 5927). `ipv6.cpp` takes #1661 and #1667, keeping R5's own fragment guards. `ipv4.cpp` takes #1725. For both families R5 adds the direct route of an interface (`SO_BINDTODEVICE`, `IPV6_MULTICAST_IF`), which has no local address, and checks the device's loopback flag too. `ipv6_datagram.cpp` takes the NDP commits of #1724 (its route-order commit was already in R5): solicitations go out of the interface of the entry through the stack's own route, the address being removed is no longer picked as the source, the old address is removed before the new one is added, and an entry's protocol is cleared when IPv6 stops. R5 also sends the neighbor advertisement out of the interface the solicitation came in on, and frees it if the send fails (it leaked). NDP's own socket and `IPv6Dad` turn multicast loop off, so duplicate address detection does not count its own solicitation. `interfaces.cpp` and `datalink.cpp` take #1662: `B_SOCKET_GET_ALIAS` returns the flags (R5's set includes `IFAF_TENTATIVE`), `SIOCSIFADDR` clears them, a change of the flags alone notifies listeners, and the KDL dump shows them. `vfs_net_boot.cpp` (new copy in `distro/rest`) clears its alias request, which went to the stack with random flags. Each commit carries `Ported-from:`; credit in `THIRD_PARTY_NOTICES.md`.
- **Not taken:** #1765 (no path found that sets the IPv4 checksum flag without the checksum; the RenkuOS reviewer's question is unanswered), #1723 (needs the open RenkuOS #1112 and a new protocol hook; R5 has its own `IPV6_MULTICAST_IF`), #1663 and #1664 (R5's net_server is its own and would need a rewrite of those parts), #1669 and #1670 (already in R5). Wi-Fi and Bluetooth pull requests were out of scope.
- **Limits:** the RenkuOS pull requests are open and may still change; the commits taken are listed in `THIRD_PARTY_NOTICES.md`. Found and left for later: R5 mixes the interface index and the device index for IPv6 multicast and scope ids (`ipv6_send_data()`, `IPv6Dad`, SLAAC), `r5_mdns` passes an index to `IPV6_MULTICAST_IF` which the kernel rejects, and `NetworkSettings` decides auto-configuration per interface instead of per family.
## 2026-12-21 - Network: walking a host's addresses of one family returns each one once

- **Problem:** `BNetworkAddressResolver::GetNextAddress(int family, uint32* cookie, BNetworkAddress&)` skipped entries of another family but then only added one to the cookie. The next call started at the entry it had just skipped past and found the same address again: with the list [IPv4, IPv6 a, IPv6 b] and `AF_INET6` it returned IPv6 a twice and never IPv6 b. Found while writing #5739. In this tree the only callers (`BNetworkAddress::SetTo()` in `NetworkAddress.cpp`) take the first match only, so nothing in R5 showed it; it is public API, so other programs can hit it.
- **What changed:** the cookie is now the index after the entry returned, as in the variant without a family. `distro/network/src/kits/network/libnetapi/NetworkAddressResolver.cpp` is a copy of Haiku's file with the change in an SPDX snippet; `scripts/apply-netservices.py` copies it in. The variant without a family was already right (it returns the entry at the cookie's index and sets the cookie one past it); the file has no other cookie loop. No header or ABI change.
- **Limits:** a cookie from the old code is still accepted: it is an index, and the next call searches forward from it.
## 2026-12-21 - Network: a host whose IPv6 address cannot be reached is reached over IPv4

- **Problem:** on a network without working IPv6 (QEMU usernet on 20 Dec 2026, `generated/a4/a4-facts.txt`), downloads from hosts that have both an IPv6 and an IPv4 address hung for about 75 s and then failed: r5-operating-system.github.io and haikuports-repository.cdn.haiku-os.org in the Appsolutely store (#5734), "error response from server [0]" and "Operation would block" from the package kit. depot.haiku-os.org, IPv4 only, worked, and curl in the same guest got HTTP 200 from all of them. `BNetworkAddress::SetTo(host, port)` takes the host's first IPv6 address whenever it has one, and `BAbstractSocket::Connect()` connected only to that address. 75 s is the TCP module's connect timeout (`TCP_CONNECTION_TIMEOUT`); that the hang was that timeout is a reading, not measured.
- **What changed:** `BAbstractSocket::Connect()` (`distro/network/src/kits/network/libnetapi/AbstractSocket.cpp`, a copy of Haiku's file copied in by `scripts/apply-netservices.py`) connects a stream socket whose address carries a host name the way RFC 8305 (Happy Eyeballs version 2) describes, the model curl uses too: the address the caller gave goes first; if it has not connected within 250 ms or fails, the host name is looked up again and its other addresses are started one by one every 250 ms, alternating IPv6 and IPv4, while the earlier attempts keep running. The first connection wins, the others are closed. All attempts together wait at most the caller's timeout, and never more than 75 s. The socket that wins is blocking again, bound and has the caller's timeout as before; `Peer()` is the address that answered and keeps the host name, so `BSecureSocket` still sends the right server name. A signal still ends the wait (`BNetworkRequest::Stop()`). This covers every user of `BSocket`, `BSecureSocket` and `BProxySecureSocket`: the HTTP classes of libnetservices (and so the package kit's `FetchFileJob`, HaikuDepot and the Appsolutely store), `BHttpSession` of libnetservices2, the mail protocols and IPP over TLS. No header, class layout or exported symbol changes.
- **Not changed:** `BNetworkAddress::SetTo()` still prefers IPv6, so on a working IPv6 network nothing changes. An address without a host name (`BNetworkAddress` from a socket address or `SetTo(family, ...)` without a name), a datagram socket and a zero timeout connect as before. Searched for the same single-address pattern: `BNetEndpoint::Connect()` (BeOS API) and the print transports' shared `Socket` (`gethostbyname()`) are IPv4 only and do not try IPv6 at all; telnet already walks its address list; AirPlay, Bluetooth, sudo and Cortex connect to a fixed address or a local socket; WebPositive uses curl, which already does Happy Eyeballs.
- **Limits:** when the first address does not connect within 250 ms the host name is looked up a second time. At most 16 addresses are tried. A host name that is a numeric address has nothing else to try.
## 2026-12-20 - Appsolutely: the app store, first round (engine and data)

- **Problem:** R5 has no app store of its own. The design (`docs/design/APPSOLUTELY.md`, #5732) builds Appsolutely on HaikuDepot's engine. The code review there found that HaikuDepot folds the versions of one name from different sources into one, knows only Haiku's depot server, answers every Package Kit question with yes, only prints errors to stderr, and opens `BAlert`s and calls `be_app` from inside the engine.
- **What changed:** HaikuDepot's engine is copied to `distro/apps/appsolutely/haikudepot/` (the first commit is the unchanged copy; R5 changes are in SPDX snippets). Versions are kept per source: `Model` holds every source of a name, the store's pick first (lower repository priority, then name). `ServerSettings` has a table of data servers: R5's files on GitHub Pages (from `scripts/appsolutely-pages.py`) and Haiku's server for HaikuPorts. Repository data, package data, icons and screenshots come from the server of their source. R5's server lists its source even when no repository of the computer carries it; those apps show as "listed only" and cannot be installed. Install takes the package of the chosen source (`BSolverPackageSpecifier` of that repository's package). `DecisionProvider` asks the person: the question goes to the window, which waits for the answer, and the answer is no when nobody can answer. `JobStateListener` keeps the failed job and its error; the repository refresh adds them to its message. `PackageManager::Warn` and the reboot notice go to the window. `ServerHelper` gives texts and the window shows them. The engine reports through `AppUtils::SetReportTarget()` instead of `be_app`. A HaikuDepot bug in `PackageBySystemInstalledFilename` (an inverted `IsEmpty()` and a shadowed name, so system dependencies were never marked) is fixed in the copy. A plain window (`StoreWindow`) lists the desktop apps per source, R5's first, and installs or removes one. `scripts/apply-appsolutely.py` copies it into the tree, adds it to the regular image and gives HaikuPorts priority 10 (R5's sources have 1). It has a link in the Deskbar Applications menu. R5 has no home packagefs (`docs/MULTIUSER.md`), so the engine reads and installs only the system location: HaikuDepot's package manager for the home location failed to start on R5 ("failed to add home packages by location") and left the list empty. In the bulk load a source or location that fails no longer stops the processes after it, so the list shows what did load. The icon is Appsolutely's own (owner's pick, 20 Dec 2026): a package box with HaikuDepot's green check. A repository that cannot be refreshed no longer stops the refresh of the ones after it, a failed refresh is shown (HaikuDepot logged "did update" and went on), and the status line names the repository being refreshed. Downloads no longer take their temporary file name from `tmpnam(NULL)`, whose one static buffer gave a broken path ("Invalid Argument") when two downloads started at the same moment; the name is now per thread, next to the target. HaikuDepot stays installed.
- **Limits:** no face yet (round 2). R5's data is not on GitHub Pages yet, so the R5 source shows nothing or its fetch fails. The Pages script writes no `hicn/info.json`, so R5's icons are fetched again at every start. R5's files are English only. When two data servers list the same source, the last one to finish wins. The Package Kit does not record which source an installed app came from, so every source of an installed name shows it as installed. ProblemWindow and ResultWindow (from the package daemon) still open from the engine. The app keeps HaikuDepot's icon and version number (Haiku's server checks the version). The new strings are not in the catalogs yet.
- **Tested:** lead build of the first version (jam_exit 0) and QEMU: Appsolutely starts and quits, HaikuPorts has priority 10 in its repository file and in `pkgman list-repos`; the list stayed empty (the home location, fixed since) and there was no Deskbar link (added since). A second QEMU run (f4daeb6dd3): no alert, the Deskbar link is there; R5's files and the HaikuPorts refresh timed out after about 75 s each in QEMU usernet (both hosts have IPv6 addresses, and the network kit tries only the first IPv6 address), and Haiku's repository list got the broken temporary path. The fixes after that run are desk-reviewed only. `apply-appsolutely.py` ran twice on a copy of the apps Jamfile, the regular image definition and the HaikuPorts repository info (the second run changed nothing). `check-pr-policy.py`.

## 2026-12-23 - app_server: what a frame still uses stays until the frame ends

**Problem.** An outside review of the GPU code gave thirteen findings on app_server ([#5633](https://github.com/r5-operating-system/r5os/issues/5633)). All were read against the code: eleven are right, two are partly right. This entry has the eight about lifetime and locking; the numbers are the review's.

**What changed.**

- 13: when a frame's fence never came, the wait gave up and the frame, slide and scanout buffers were freed anyway, while the GPU could still write to them. They now stay with the device until it goes. A failed allocation also left the number of a destroyed buffer behind, which was destroyed a second time later.
- 18: a program reading the screen held the screen's lock and waited for the compositor, while a mode change held the compositor and waited for the screen's lock. Neither went on. A screen read now waits for the frames themselves (new lock `fSlotWaitLock`, always the last one taken).
- 14: in Skia's CPU mode an offscreen bitmap freed its pixels before the surface that points at them.
- 15: the draw thread changed its list of work without the lock that a closing window reads it under.
- 17: with `gpu_multi_scanout`, a mode change of the second screen could free its buffer between reading the handle and using it. The handle is now used under the screen's lock, and an old buffer goes only when the display has stopped reading it.
- 20: leaving a lost device waited 15 seconds on a fence that no frame had used.
- 29: the switch to the CPU mode asked the display for a picture of 0 by 0 when the page flip had never started, and did it outside the compositor's lock.
- 40: a restart of the shared device leaked a fence, its scratch lists and an open file.

**Tested.** Every changed file compiles with the cross compiler. New guest script `scripts/compositor-modes-guest.sh` for QEMU: 20 mode changes with a screenshot beside each. In QEMU, without a GPU: 20 mode changes with 20 screenshots, app_server stayed the same team and the syslog has no compositor failure. A second start with `gpu_compositor_fail true` fell back to the CPU mode and kept the desktop. **Not tested:** on a GPU.

**Limits.** QEMU cannot show 17, 18 or 29: the software renderer has no frame in flight that writes the screen. 17 needs `gpu_multi_scanout` and 29 needs `gpu_page_flip`, both off by default. After a fence that never came the buffers are leaked on purpose, once per lost device.

## 2026-12-23 - Tests: three stale host tests run again

**Problem.** `test-r5-gpu.cpp`, `test-fault-signal.cpp` and `test-tls-generation.cpp` looked for source text that has changed, so the quality checks left them out ([#5527](https://github.com/r5-operating-system/r5os/issues/5527)).

**What changed.** All three are in `HOST_TESTS` now.

- `test-r5-gpu.cpp`: 15 of its text checks were stale, not only the one in the issue, because the program stops at the first. They follow the current code: the job queue (K14), shared buffers (M11), the interrupt ring and the sensor node. New: the GTT limit is asked for again after the memory is made. Gone: the `fsync()` check, because the self-test stopped doing that on 13 November, and three checks on sentences about M4 in the documents.
- `test-fault-signal.cpp` checks `send_signal_to_thread_forced()`, Haiku's version of the function R5 had.
- `test-tls-generation.cpp` no longer reads text. It runs the real `elf_tls.cpp` with a few stand-in headers (`scripts/tls-host`), and checks that a new thread keeps its first block, that an unload frees only the block of that library, and that a growing list keeps its blocks.

**Tested.** On the host with AddressSanitizer and UBSan: the whole `scripts` group passes. Twenty faults put in the guarded code one at a time (3 TLS, 3 signal, 14 GPU) are each caught. The checks on `docs/GRAPHICS.md` and `generated/` are skipped on GitHub, where those files are not checked out.

## 2026-12-23 - Tests: the TLS slot table test waits for its readers

**Problem.** `scripts/test-tls-slot-table.cpp` failed now and then in CI with "the readers looked something up" ([#5756](https://github.com/r5-operating-system/r5os/issues/5756)). The writer made a fixed number of loads. On a busy runner it was done before a reader thread had a turn.

**What changed.** After its 20,000 loads the writer goes on, one load per millisecond, until the readers have looked something up on both paths. It stops after 30 seconds, and the test then fails as before.

**Tested.** On the host, with the test and four busy loops on one processor: the old test failed 16 of 25 runs, the new one 0 of 25. Also 0 of 100 on one processor without load, 0 of 200 on all, 0 of 15 with AddressSanitizer and UBSan, 0 of 3 with ThreadSanitizer. With readers that never look anything up it fails after 30 seconds.

## 2026-12-23 - The last six servers get an icon

**Problem.** airplay_server, input_agent, osd_server, r5_thumbnailer, sudo_server and r5_vbox_clip had no icon of their own, so Tracker showed the general application icon between the new servers.

**What changed.** They are the same dark server with an object in front: the AirPlay sign, two keys, a volume level, four small pictures, a shield and a clipboard. sudo_server had no resource file; the new `SudoServer.rdef` has only the icon and no signature, so how the service starts does not change. airplay_deskbar and bluetooth_deskbar stay as they are.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 34).

**Tested.** Drawn in Python at 16, 32 and 160 pixels; a Python copy of R5's icon renderer gives an outline of 100 % at 32 pixels for all six (the limit is 90 %). `--check` passes. Built, and in QEMU (KVM): the six icons are in `/boot/system/servers` in Tracker. Icon-O-Matic's Check panel is green on every line for all of them, with an outline of 100 %. `sudo` asks for the password and works, the volume bar shows, the Print Screen key opens Screenshot, and a new screenshot gets its thumbnail in Tracker. **Not tested:** the VirtualBox clipboard and a real computer.

## 2026-12-23 - Monitor data: no reading past the EDID, and modes that fit

**Problem.** Two faults in the code that every graphics driver shares, both fixed first in RenkuOS.

- A monitor says in its EDID how many extra blocks it has. `edid_decode()` read those too, while callers that read over DDC (`intel_extreme`, `radeon_hd`) give it one block of 128 bytes. It read past the buffer, and lengths found there could write past `edid1_info` (RenkuOS `e4d315d6b0`).
- The check of a mode against the monitor's range worked out the horizontal frequency wrong, `h_total / v_total` times too high, so modes that fit were left out (RenkuOS `9c5ea08390`).

**What changed.** `edid_decode()` decodes the base block only. Only the log used the rest: the lines about extension data blocks are gone from the syslog, the number of blocks stays. The horizontal frequency is the pixel clock over the pixels of a line. Both files are R5 copies in `distro/graphics/src/add-ons/accelerants/common`, copied by `apply-intel-extreme.py`.

**What it means for AMD.** Display Core reads extension modes with its own code (`r5_display_edid_modes()`), which does not change. Without Display Core, the list may have more modes for a monitor that states a range.

**Tested.** On the host with AddressSanitizer, with one block and an EDID that says it has two: Haiku's code reads outside the buffer, R5's does not. Both files compile with the cross compiler. Then built together with the other three Intel pull requests of this day. In QEMU (KVM) R5 starts to the desktop with BIOS and with UEFI, without a kernel fault, and `r5-gl-test` and VulkanTeapot pass on the software renderer. QEMU has no Intel GPU. With BIOS the monitor is named and `screenmode -l` gives 88 lines, as many as on an older image; with UEFI the test firmware has no EDID. **Not tested:** no hardware; needs a start with an external monitor on AMD.

## 2026-12-23 - Intel graphics: hangs, turning the GPU off, and shared buffers as Linux does

**Problem.** The whole Intel path was read against Linux 6.18 and the reference trace before step I8 (#5628, #5263). Found, by reading:

- A batch with an illegal command raised the engine's error interrupt, and nothing handled it. The driver found out 10 s later.
- After a second hang the GPU was turned off, but the engine was not stopped: the hung batch could go on reading and writing memory that the driver then freed.
- After a hang the oldest job in the list was called guilty. On Intel, programs finish out of order, so that could be another program's job.
- Some calls still read GPU registers after the shutdown hook had put the GPU to sleep.
- A program that waited for a buffer it shares with another program (`GEM_WAIT`, `GEM_BUSY`, `SET_DOMAIN`) only waited for its own work ([#5586](https://github.com/r5-operating-system/r5os/issues/5586)).
- Display: with a bad signature in the firmware's video table the driver went on reading memory it had just unmapped; an entry size of 0 there was a division by zero; and a mode change with no memory left freed the same frame buffer twice.

**What changed.** The error interrupt starts the hang policy at once. Turning the GPU off resets the GT first (`intel_kernel: GT reset for gpu off ok`). The file whose context is on the engine is the guilty one. The register reads check that the GPU is on. New call `R5_GPU_BO_FENCE` (`+ 39`): the library tells the kernel which shared buffers a job uses, and asks which job still uses one. libdrm goes to `2.4.134-11`. The three display faults are fixed.

**AMD.** The new backend entry is empty on AMD, so its watchdog, reset and policy run the same code as before. The AMD library never sends the new call. No GFX9 file changed.

**Tested.** On the host: every changed kernel file compiles with the cross compiler (the AMD backend too); `test-r5-i915.sh` passes with a new case of two programs on one buffer; `test-ac-drm.sh`, the hang, scheduler, share and checks tests pass; `check-smap.py` 0 problems. libdrm `2.4.134-11` is built and published: the same calls are exported as in `-10`, the AMD library is the same byte for byte, the symbol check passes, and the downloaded file has the hash in `packages.sha256`. Then built together with the other three Intel pull requests of this day. In QEMU (KVM) R5 starts to the desktop with BIOS and with UEFI, without a kernel fault, and `r5-gl-test` and VulkanTeapot pass on the software renderer. QEMU has no Intel GPU, so the Intel code itself did not run. **Not tested:** no hardware yet, Intel or AMD. One hang, and two hangs, on the hardware are starts 2 and 3 of the I8 stick.

**Limits.** Two submits on one shared buffer are still only ordered when the programs use sync objects. Reads count as writes. No Intel GPU is on by default.

## 2026-12-23 - Intel graphics: the I8 stick, and what an HDMI port does

**Problem.** Step I8 needs four starts on the Intel laptop, and there was no stick for them. `check` still asked 508 of 508 draw cases on Intel, while the owner's rule is "no FAIL that RADV does not have too" (#5628). Nothing said what the HDMI port does when a screen is plugged in (#5263).

**What changed.**

- `plant-m10-stick.sh i8` and `boot-next`: one start on the AMD laptop (RADV's list of the draw compare), then six on the Intel laptop: the checks, one hang, two hangs, `gpu false`, the draw compare with the HDMI trial, and the three switches of #5578. A start that froze is noted and skipped. `check` judges each start, `check-pre-stick.py` walks them all, `read-stick-logs.py` copies `~/i8`.
- `check` compares ANV's failed cases with RADV's by name.
- New switch `intel_hotplug_log` (off by default): the driver logs the state of the display ports when it changes. No mode is set, nothing appears on the other screen.
- The five draw cases without a cause have one now (`docs/design/ANV-DRAW-COMPARE-5628.md`): three are R5's own drawing since 6 Dec, on every GPU; two sit exactly on the half-way line of the measure.

**Tested.** On the host: `check-pre-stick.py --paper` walks the AMD start and starts 1 to 6, with a freeze on 3; the driver files compile with the cross compiler. Then built together with the other three Intel pull requests of this day. In QEMU (KVM) R5 starts to the desktop with BIOS and with UEFI, without a kernel fault, and `r5-gl-test` and VulkanTeapot pass on the software renderer. QEMU has no Intel GPU, so the HDMI log and the starts of the stick did not run. **Not tested:** no hardware.

**Limits.** The Intel switches are on by name; the device row does not change, so the default itself is not tested by this stick. Start 3 needs the engine stop of the entry about hangs of today (#5790).

## 2026-12-23 - Intel graphics: two fixes from other Haiku systems

**Problem.** RenkuOS, air/OS and Haiku fixed things in `intel_extreme` that R5 still had.

**What changed.**

- `B_MOVE_DISPLAY` (a program that draws in a larger frame buffer and moves the visible part, as `BWindowScreen` does) wrote the start to register `0x70184`. From Broadwell on that register is not used: the call said OK and the picture stayed where it was. It now writes `0x701a4`, as Linux 6.18 does (`skl_plane_update_arm()`); the Linux trace of a Comet Lake laptop writes that register too. RenkuOS `d0235114cc` found it on Kaby Lake, Haiku `32e15a42c8` on Broadwell. R5 does it for every GPU from Skylake on.
- The driver offered a video overlay on Skylake and later, which have no overlay engine: a video could show as a dark green box. It no longer does (RenkuOS `ab50d5051b`). R5 already hid it with `intel_ring true`.

**Looked at and not taken:** see `docs/design/INTEL-GPU-PLAN.md`, "What the other Haiku forks have".

**Tested.** Both files compile with the cross compiler. Then built together with the other three Intel pull requests of this day. In QEMU (KVM) R5 starts to the desktop with BIOS and with UEFI, without a kernel fault, and `r5-gl-test` and VulkanTeapot pass on the software renderer. QEMU has no Intel GPU, so neither fix ran. **Not tested:** no hardware. R5's own desktop does not move the display, so no planned start shows the first fix.

## 2026-12-23 - Design: touch screens and convertibles

**What.** `docs/design/TOUCH.md`, with mockups in `docs/design/touch-mockup/`. It describes what has to change to use R5 with a finger: scrolling and press and hold, more fingers, the right screen, turning the picture, a folded computer, an on-screen keyboard, sizes, and a Touch screen page in Settings ([#5671](https://github.com/r5-operating-system/r5os/issues/5671)). The owner approved it, with ten choices.

**Found while reading, not repaired.** Haiku's `TabletProtocolHandler.cpp` writes past `fSwitches[5]` when a report has more than five tip switches. A finger press has click count 0, and it is sent before the move to its place. This is step 1 of the design.

**Limits.** A design only: no code, no build, no test. How the reference convertible reports that it is folded is not known; that needs a Linux capture first.

## 2026-12-23 - Tracker: the packages that come with the image look like packages

**Problem.** In `/boot/system/packages` every `.hpkg` was a plain white file, and so was a copy of one ([#5782](https://github.com/r5-operating-system/r5os/issues/5782)). The image build copied the packages without a file type. Tracker looks at the contents of a file only on a disk that cannot store types, and R5's disk can.

**What changed.** `build_haiku_image` (now a copy in `distro/rest/build/scripts`) gives every package `BEOS:TYPE` `application/x-vnd.haiku-package` on the build machine, before it is copied into the image. A package that pkgman or HaikuDepot downloads already got it.

**Why not in Tracker.** It would have to read every file without a type in every folder that is opened, also on a network disk, and other programs would still not see the type.

**Limit.** An installed R5 keeps the plain packages it has until an update replaces them.

**Tested.** Built, and in QEMU (KVM): the packages in `/boot/system/packages` have the package icon in Tracker, and so has a copy on the Desktop. **Not tested:** the packages after an installation with the installer, and a real computer.

## 2026-12-23 - File types: an account keeps only its own changes

**Problem.** The first change to a file type, usually by a program and not by the person, copied the whole type into the account. The copy then hid the system's icon, name and extensions. The refresh at sign-in ([#5775](https://github.com/r5-operating-system/r5os/issues/5775)) repaired that afterwards, and could take an old value for the person's own ([#5777](https://github.com/r5-operating-system/r5os/issues/5777)).

**What changed.**

- An account has only the changed values, in `~/config/settings/mime_db_changes`; the Storage Kit reads every other value from the system (`DatabaseLocation`, `docs/design/MIME-OWN-CHANGES.md`). A value equal to the system's is not kept. A removed value leaves a mark, so it stays removed.
- `mimeset --mimedb`, which makes the types in packages, still writes complete types.
- Login converts an existing account once, at sign-in (`MimeDatabaseConversion.cpp`, in place of `MimeDatabaseRefresh.cpp`). The old folder stays as it is, and an older R5 still uses it. In doubt a value is kept. A type goes over as a whole or not at all; one that fails is tried again at the next sign-in, without touching the others.
- An account from before 23 Dec has no list of what the system had. Its old application icons are recognized by `distro/users/ShippedIcons.h`, the own icon of every application in the history of this repository (`scripts/generate-shipped-icons.py`), so an icon the person chose for an application stays.
- When a package is removed, a type of which the account only has the app hint is not installed any more.
- Settings, File types: Delete is disabled for a type that comes with R5 or a package. Defaults brings such a type back.
- Person, query template and print job are complete in `distro/mime_db`, so Tracker no longer adds to them in every account. New files `x-person` and `x-vnd.be-querytemplate` are Haiku's with that added.

**Limits.** A program that reads the files in `settings/mime_db` itself sees the state of the conversion; it has to use `BMimeType`. A change made later in an older R5 on the same home is not taken over. Where #5777 already happened, that one old value stays until Defaults is clicked. In an account from before 23 Dec the same holds for an old icon of an application that does not come from this repository, and for an old name.

**Mistakes found in the reviews,** before the first build: the Settings page did not link the library with the calls it uses; one type that failed made every sign-in convert everything again, so a value that had been set back returned; an old folder that was a link counted as a new account; an icon or name of the person on an application was dropped; a reader could see the system's value while a program changed the account's; the list of shipped icons also had flags and folders, so one of those on an application was dropped; an icon that could not be read came back as random memory; a value damaged by a power cut counted as taken over; and an account put back by a tool that loses file times lost all its changes.

**Mistakes found in the first test:** the step that collects the texts for translation could not find a header, so the File types page lost 30 of its 159 texts; the build went on. And the guest script did not change its old folder: the copies of package files are read-only, and `addattr` takes at most 4 MB. The script now checks its own preparation.

**Tested.** Built, and in QEMU (KVM) four sign-ins on one disk with `scripts/mime-own-changes-guest.sh`: the 89 rules of `mime_own_changes_test` pass. An old folder made by the test is converted: a name, a program and a type of the person go over, an old icon does not, a type that is too large waits and goes over at the next sign-in, a type that was set back stays so, and an old folder that is a link is left alone. The old folder stays as it was. In Settings, File types, a changed description is there at once and Defaults brings the system's value back. Recognizing a file 200 times takes 4.0 to 4.4 seconds; on an older image it was 3.1 to 4.2 seconds. On Linux, with a stand-in for the file system calls, the conversion also passed a power cut after each single step. **Not tested:** a real older account, the update from an older image, "previous state", a reset during the conversion and a full disk in R5, and a real computer.

## 2026-12-23 - The servers and daemons look like one family

**Problem.** power_daemon and print_server were a server with an object in front, but the other daemons still had Haiku's pictures: a croissant, monkeys, a dove, a hand with a parcel. A USB floppy drive showed a gray floppy disk.

**What changed.** package_daemon, app_server, input_server, launch_daemon, mail_daemon, media_server, media_addon_server, midi_server, mount_server, net_server, registrar, syslog_daemon, debug_server, bluetooth_server, keystore_server, notification_server, dns_resolver_server and nfs4_idmapper_server are the same server with an object of their own. The notification of new mail shows mail_daemon's icon and the window that asks for access to a key shows keystore_server's, so they change too. A USB floppy drive is a dark drive with a blue disk in it. New `scripts/generate-server-icons.py`; the rdefs and `icons.h` of the usb_disk driver are new copies of Haiku's with only the icon changed. Disks on the desktop keeps the NVMe board that mount_server had.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 34).

**Tested.** Built, and in QEMU (KVM): the new icons are in `/boot/system/servers` in Tracker. Icon-O-Matic's Check panel is green on every line for all of them, with an outline of 100 %. R5 starts, finds an address on the network and mounts a USB stick; that stick has the same icon on the Desktop as on an older image. The Settings pages Bluetooth and Notifications keep their icon. **Not tested:** a USB floppy drive (QEMU has none), the notification of new mail, the window that asks for a key, and a real computer.

## 2026-12-23 - New icons for seven old or double ones

**Problem.** A video file was a tape, the power service a lamp, and Input, Device Manager and Time had the same icon as Media, Devices and Clock.

**What changed.** Backgrounds is a painted landscape with a brush, a video file a clapperboard (also on the Videos folder), power_daemon a server with a bolt, VirtualMemory a memory module, Input a keyboard with a mouse, Device Manager a mainboard and Time a calendar with a clock. The Settings pages Wallpaper, Mouse, Virtual memory and Date and time show them too. New `scripts/generate-computer-icons.py`; four rdefs and the type file `video.super` are new copies of Haiku's with only the icon changed.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 33).

**Tested.** Drawn in Python at 16, 32 and 190 pixels; a Python copy of R5's icon renderer gives an outline of 96 to 100 % at 32 pixels (the limit is 90 %). `--check` passes. Built, and seen in QEMU (KVM, 1280x800) on the Settings pages, in Device Manager, in the Deskbar and in Tracker. Icon-O-Matic's Check panel is green on every line for all seven; the outline is 97 % for Backgrounds and 100 % for the other six. **Not tested:** the Touchpad page (QEMU has no touchpad) and a real computer.

## 2026-12-23 - Recovery: works only with its own R5, in the person's language and keyboard

**Problem.** Found by reading the code (installer audit, findings 1, 8 and 13).

- With two systems on BFS partitions, for example Haiku in front of R5, Recovery took the first one with a `system/packages` folder. "Erase everything and install R5 again" then erased the other system, and "Copy files" showed its accounts. This came with the fix that tried every BFS partition (audit A9, 9 Dec).
- Recovery started in English with a US keyboard. It read the settings in `/boot/home`, which are in root's own home since the home layout of 9 Dec. A password with other characters was then refused.
- The erase question said that all files on the computer go, also next to Windows, which stays.

**What changed.**

- The installer writes in the recovery marker which partition holds its R5: the place and the size on the disk. Recovery reads and erases only that one, and the installer's worker checks it again before it formats. A recovery partition from before this build has no such line; then it is the partition right before it. When that one is not there, Recovery says that R5 was not found and offers nothing.
- Recovery reads the language and keyboard from root's home, and from the old place on an older R5.
- Erase takes the language, the keyboard, the time zone and the clock setting along to the new R5.
- With another system on the disk, the erase question names R5 and says that the others stay.

**Chosen.** Place and size, not the partition's unique GUID: BPartition does not give that GUID, and on one disk two partitions never have the same place. Someone who removes R5 and makes another system's partition with exactly the same place and size still gets that one offered.

**Limit.** An R5 from before this build that used the recovery partition of an earlier R5 is not right before it, so Recovery does not find it. Installing R5 again repairs that.

**Tested.** In QEMU (KVM), with the eight installer and recovery pull requests of 23 December together. After an installation with the Swiss keyboard, Recovery starts with that keyboard and shows the account. On a disk with a Windows partition next to R5, the erase question says that the others stay; the partition table and the Windows partition are the same afterwards, and R5 starts as on the first day. After Erase, the language, keyboard, time zone and clock settings are on the new R5. The marker names the partition of R5. **Not tested:** Haiku in front of R5, a recovery partition without the new line, and a real computer.

## 2026-12-23 - Installer and Recovery: a copy that fails says so

**Problem.** Found by reading the code (installer audit, finding 2). The copy engine, Haiku's, writes in a thread of its own, and that thread only printed an error. So with a full or broken USB disk Recovery said "Your files are copied", and with a write error on the new disk the installer said that R5 is installed. After a read error the engine closed a file that the writing thread still used, which can crash the installer.

**What changed.** `CopyEngine` is now a file of R5 (`distro/rest/src/apps/installer`), with Haiku's code and these changes:

- The first write error stops the copy and is what the copy returns. So does an attribute that cannot be written on a volume that has attributes, and a folder that cannot be read to its end.
- After the copy every file is written to the disk with `fsync()`, which reports what the disk refused.
- A file is only closed once the writing thread is done with it.

Recovery compares the size of the files with the free space first. When they do not fit it says how much is needed and copies nothing. The installer compares every package on the new disk with the one on the medium, read from the disk and not from memory, for R5 and for the recovery partition.

**Limit.** The comparison reads all packages again, so an install takes longer; how much was not measured. FAT and exFAT USB disks still lose attributes in Recovery's copy (finding 3).

**Tested.** In QEMU (KVM). An installation compares all packages and finishes. A USB disk that is too full gives "The files need 200.26 KB, and this USB disk has 58.00 KB free. Nothing has been copied." **Does not work yet:** a disk that gives an error for a write during the installation. The kernel does not report that error to `fsync()`, and the installer stayed at the same place for more than three minutes (#5808). **Not tested:** how much longer an installation takes, and a real computer.

## 2026-12-23 - Installer: the keyboard comes before the password

**Problem.** Found by reading the code (installer audit, finding 7). The account screen came first, with the keyboard of that moment. On the next screen a person could choose a French or German keyboard. Sign in uses that one, so the same keys gave other characters and the password was refused.

**What changed.** "Choose your location and keyboard" comes before "Create your account" (owner, 23 Dec 2026), also in the step line and on "Check and install". If the keyboard changes when a password is typed already, from that screen or from the menu at the top right, the password is cleared and the hint asks for it again.

A language change builds the window again without the password. If one was typed, the cursor is now in the password field and the hint says "Type your password again."; it was in the name field, which was still filled in. Seen by the lead in the test of the split installer. `scripts/screenshots-guest.sh` follows the new order.

**Tested.** In QEMU (KVM). The order is How, Disk, Location, Account, Check, Install. Another keyboard in the menu at the top right clears a typed password and shows "The keyboard changed. Type your password again."; the check page then names the new keyboard, and signing in after the installation works with it. **Not tested:** a change of language on the account screen, and a real computer.

## 2026-12-23 - Installer: only the disk the erase question named is erased

**Problem.** Found by reading the code (installer audit, findings 4, 10, 14 and 15). The yes to "Erase this disk?" was tied to the disk's number. A memory card that is swapped in its reader keeps that number, so the new card could be erased. DriveSetup could be opened while the question was open. When the disk was gone, "Erase and install" did nothing and said nothing. And a late answer of the disk check could move the choice from "Erase" back to "next to Windows".

**What changed.** The yes holds the size and partitions of the disk too (`install_disk_layout()`). The window compares them, and the worker compares them with the disk again just before the first write. Starting DriveSetup closes the question, and no installation starts while it is open. A disk that is gone gives the message that the disks changed. A card that the person clicked stays chosen, also after a change of language.

**Limits.** Two empty cards of exactly the same size look the same. A click on a card that is already chosen is not seen as a choice.

**Tested.** In QEMU (KVM). With the question open, a USB disk was pulled out: "The disks changed while the question was open. Nothing was erased." Starting DriveSetup closes the question and nothing is installed. A normal installation works. **Not tested:** a card that is swapped in a card reader, and a real computer.

## 2026-12-23 - Installer: next to Windows, try again, and look before writing

**Problem.** Found by reading the code (installer audit, findings 6, 11 and 12). Next to Windows only free space could be chosen. After a stopped or failed installation that space held R5's half-finished partition, so there was nothing left to choose. A start partition without room for R5's start file was only noticed after everything was copied. And the installer knew when Windows was hibernated or shut down with Fast Startup, but only wrote the names of the systems in its log.

**What changed.** R5's own partition, right before its recovery partition, can be chosen again next to Windows, with the normal erase question. `install_is_earlier_r5()` is the rule for the window and the worker. The worker measures the free room on the start partition first. A disk on which Windows sleeps is gray, with a note that explains Shift + Shut down; the worker checks that too. The last two have their own text on the screen that says the installation failed.

**Limits.** When an installation stops in the short time between making R5's partition and the recovery partition, the first one has to be removed with DriveSetup. Erasing a whole disk does not ask about Fast Startup, because Windows goes away then.

**Tested.** In QEMU (KVM) with stand-in Windows disks. R5 installs next to Windows and starts from the menu. A second time only R5's own partition can be chosen, with the erase question; Windows' partition and loader are the same afterwards. With a full start partition the installer says that there is no room for R5's start file, and the disk is the same byte for byte. A Windows that is not fully shut down gives a gray disk with the explanation, and that disk is unchanged too. **Not tested:** a real Windows and a real computer.

## 2026-12-23 - Recovery: files copied to a FAT USB disk stay complete

**Problem.** Found by reading the code (installer audit, finding 3). Most USB disks have FAT or exFAT, which hold no attributes. "Copy files" lost them without a word: contacts came back empty and mail lost its state. A file name with `:` or `?` stopped the copy, and of two names that differ only in capitals one replaced the other.

**What changed.** On a drive without attributes each person's files go in one zip file, with attributes, links and names as they were. FAT ends a file at 4 GB, so a larger home becomes several zip files, each complete in itself. A single file that is too large for FAT is named before anything is copied. The drive is not formatted. A drive that has attributes gets ordinary folders, as before.

The Archive Kit's zip writer has a new option for this, `"attributes"`, and `AddFolder()` and `CountAttributesLeftOut()` (`docs/LIBR5.md`). It writes the extra field that Info-ZIP's `zip` and `unzip` use on BeOS and Haiku. The option is off for other programs, so Compress in Tracker makes the same zip as before. The writer now also returns the real error of a full or broken disk, and a file that cannot be read to its end is no longer stored as a shorter one.

**Chosen.** Zip per person, by the owner. Not `/bin/zip`: nothing in the image definitions installs it.

**Limits.** The attributes come back with Expander or `unzip`. Tracker, which opens a zip as a folder, does not show them yet, so the last screen says to use Expander. A zip has room for 64 KB of attributes per file, compressed; what does not fit is left out and the last screen says so. The progress bar stands still during one very large file.

**Tested.** In QEMU (KVM). On a FAT32 disk one zip file per person, without errors in `unzip -t`: the attributes of a contact, a link, a name with `:`, two names that differ only in capitals and a name with accents are all in it. On a BFS disk the files go in ordinary folders. `archive_writer_test` passes for zip, with its new check for attributes; it fails for tar and 7z on names with accents, which these formats already did (#5809). **Not tested:** exFAT, more than 4 GB of files, and a real computer.

## 2026-12-23 - Installer: "Save log" saves on a USB drive

**Problem.** Found by reading the code (installer audit, finding 9). After a failed installation "Save log" put the log on the Desktop of the installation media, readable by root only. Windows cannot read that part of the stick, and on a DVD the file is gone after a restart.

**What changed.** The log goes to the USB drive that is connected. With more than one a menu asks which. Without one it goes to the old place, and the message says to connect a USB drive and choose "Save log" again. The list of drives is the one Recovery uses for "Copy files"; it moved to `CopyTargets.cpp` for that.

**Tested.** In QEMU (KVM). With two USB drives a menu asks which one, and the log is on the chosen drive and readable from another system. Without a USB drive it goes to the installation medium, with the explanation. "Copy files" in Recovery still lists the drives. **Not tested:** a DVD and a real computer.

## 2026-12-23 - Recovery: Roll back and Restore work

**Problem.** "Roll back updates" and "Restore R5 Operating System" could be chosen in Recovery, but answered "This version of recovery cannot do this yet". The call they waited for, `r5_update_install_offline()`, has been in the tree since 13 Dec 2026.

**What changed.** `SystemRestore.cpp` in Recovery uses that call. Restore puts recovery's own packages on the R5 volume. Roll back makes the packages of the chosen state the newest again, as "Go back to before" in Settings does. Only packages that R5 has now are replaced; what is replaced is kept as an earlier state. The R5 volume is read-write only during this. The boot counter goes away after it, because the loader would otherwise keep starting the state in it. When nothing differs, Recovery says so. `r5_update_install_offline()` skipped a package whose file on the target was damaged; it is now known by its file name and replaced.

**Limits.** "Recover with the latest version" stays hidden. A package that recovery's build needs and that R5 does not have is not added. As with "previous state" in the boot menu, no post-install scripts run.

**Tested.** In QEMU (KVM, UEFI), on an installed disk where one package had been replaced by a newer one. Restore puts recovery's package back, and also a damaged one; R5 starts. A second time it says "Nothing had to be replaced". Roll back returns to the state before that, and R5 starts. A state with a damaged package is refused, and nothing changes. **Not tested:** a real update from the channel, the start after an update that failed, `r5update recovery` (it refuses a build that the update service did not install), and a real computer.

## 2026-12-23 - Recovery: a connected USB drive is found, and packages are listed once

**Problem.** Found in QEMU with the installer round.

- A USB drive with FAT that was connected before the start was not offered in "Copy files", nor for "Save log": `mount_server` skips it at the start, and only mounts a drive that is plugged in later.
- `package_daemon` wrote every package twice in `administrative/activated-packages` at the first boot: once as active, once as added. The system starts the same, but Restore then copied each package it replaced twice and left the second file in `system/packages`.
- On "Choose a disk" the note about a Windows that is not fully shut down ran out of the window, so nobody could read what to do.
- The two white cards of Restore and "Copy files" had a gray band behind their lines.

**What changed.**

- In recovery and on the installation medium `mount_server` mounts external drives at the start too, with the setting for removable drives. An installed R5 is unchanged.
- The list names every package once. Disks that have the old list are read right: by Restore, Roll back, `r5_update_install_offline()` and "Go back" of the update service.
- The note wraps.
- The lines take the color of their card.

**Tested.** In QEMU (KVM). A FAT drive that was connected before the start is in "Copy files" at once, also two drives. `activated-packages` has 127 lines, all different, on R5 and in recovery; Restore leaves one file per package. The lines have the color of their card. The note about Windows is on two lines and complete. **Not tested:** a real computer.

## 2026-12-23 - Archives look like folders in a color

**Problem.** ZIP, RAR and the other archives had Haiku's paper parcel ([#5758](https://github.com/r5-operating-system/r5os/issues/5758)), although Tracker opens most of them as a folder.

**What changed.** Twelve archive types have Haiku's folder with a colored back, a light front and the name of the format on it: ZIP, 7Z, RAR, TAR, GZ, BZ2, XZ, ZST, LZ, LHA, XAR and CAB. New `scripts/generate-archive-icons.py`; it writes the type files with the code of `scripts/generate-package-icons.py`. The Archives page of Settings shows the ZIP icon, so it changes too.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 32).

**Limits.** At 16 pixels the letters cannot be read. LZ, LHA and XAR, and a plain `.gz`, have the folder too but open in Expander.

**Tested.** Built (jam_exit 0) and seen in QEMU by the lead: the twelve types in Tracker, list and icon view; the types of real .zip, .tar, .tar.gz, .tar.xz and .tar.bz2 files are recognized as before, and a .zip opens as a folder with its icon in the count line; Settings, Archives shows the ZIP folder with the wrench. Icon-O-Matic's Check panel gives an outline of 96 % for all twelve. **Not run:** an existing account for these twelve types; the refresh of #5779 is the same for every type.

## 2026-12-23 - Network and Disks: a wider black line

**Problem.** The black line of these two icons was thinner than that of the others: 87 % and 86 % of the outline is dark at 32 pixels, where 90 % is the limit. Haiku's globe and drive are drawn smaller in them, and their line became thinner with them.

**What changed.** The line of the globe and of the drive is wider (`scripts/generate-modern-icons.py`). The drive moved half a unit to the right and the whole Disks icon 0.8 up, so the line stays inside the icon. The drawings are the same. The type file of Disks (`distro/mime_db/application/x-vnd.be-root`) follows (`scripts/generate-tracker-type-files.py`).

**Chosen.** By the owner, 23 Dec 2026.

**Tested.** Built (jam_exit 0) and seen in QEMU by the lead: Network in Settings and Disks in Tracker. Icon-O-Matic's Check panel gives an outline of 100 % for both, the other checks are green. `--check` passes for both scripts.

## 2026-12-23 - Accounts: the last four icons reach an existing account too

**Problem.** Four types had no icon in the system's file type database: files without a type, Disks, printers and print jobs. Tracker wrote its own into each account once, so an existing account kept the old printer and Disks icons ([#5778](https://github.com/r5-operating-system/r5os/issues/5778)).

**What changed.** The system has these types now, with the icons of `TrackerIcons.rdef` (`scripts/generate-tracker-type-files.py`). At the next sign-in an icon that R5 shipped before for one of them is replaced (`MimeDatabaseRefresh.cpp` has the list); an icon the person chose stays.

**Tested.** Built (jam_exit 0) and run in QEMU over two starts by the lead, with an account that had the old icons: Disks, printers and packages have the system's icon after the next sign-in, and an icon the person chose for print jobs stays. A new account gets no copy of its own for files, Disks and printers. `--check` passes.

## 2026-12-23 - Software packages: a cardboard box as their icon

**Problem.** Packages showed Haiku's paper parcel with a string ([#5758](https://github.com/r5-operating-system/r5os/issues/5758)).

**What changed.** A software package is a narrow cardboard box closed with tape. An `.hpkg` has the three blocks of Haiku's application icon in front of it. New `scripts/generate-package-icons.py`; the two type files in `distro/mime_db` are Haiku's with only the icon changed.

**Chosen.** By the owner (`docs/design/ICON-PERSPECTIVE.md`, section 31). ZIP, RAR and the other archives keep the parcel for now.

**Tested.** Built (jam_exit 0) and seen in QEMU by the lead: both boxes in Tracker (list and icon view) and on the File types page, the box for packages without an icon of their own in SoftwareUpdater and HaikuDepot, and an `.hpkg` opens HaikuDepot. Icon-O-Matic's Check panel gives an outline of 100 % for both. **Limit:** the packages that come with the image have no file type, so Tracker still shows those as plain files, as it did before ([#5782](https://github.com/r5-operating-system/r5os/issues/5782)).

## 2026-12-23 - The boot disk has no mark again

**Problem.** Since #5774, earlier today, Tracker showed the R5 pebble on the boot disk. The owner had only asked for new spare pictures without Haiku's logo, not to show them. The entry below says the choice of 20 Dec was replaced; that was wrong.

**What changed.** The boot disk shows the plain drive again, or the plain NVMe board. The two pictures with the pebble stay as spare pictures that nothing shows.

**Tested.** Built, and seen in QEMU (KVM, 1280x800) with an IDE and an NVMe boot disk, on the Desktop and in a Tracker window: no mark on either.

## 2026-12-23 - Accounts: new icons and file types reach an account that already exists

**Problem.** An account kept the old icons after R5 changed them ([#5775](https://github.com/r5-operating-system/r5os/issues/5775)): the Sound page showed the hand bell to an account from before the new icon. The account's own file type database hides the system's, type by type, and Login had copied the whole system database into it at the first sign-in (since week 44).

**What changed.** That copy is gone. At every sign-in, before the desktop starts, Login (`distro/users/MimeDatabaseRefresh.cpp`) compares each attribute of the types in the account's database with the system's. It keeps the hashes of what the system had at the previous sign-in in `~/config/settings/system/mime_db_base`. A value that still equals that gets the system's new value; one the person changed stays. A type the system dropped goes too, when the person did not change it.

**Why not only drop the copy.** Tried in QEMU: with an empty database, one sign-in made copies of 83 types again, because programs that set something on a type copy the whole type first. Those would get old as well.

**Accounts from before this build** have no hashes yet. Login finds the copy it made at the first sign-in, as the longest run of types created right after each other, and writes a first base for it before it changes a type. An application's own type gets the system's values, and so does a type of that copy that nothing wrote to later. So an icon the person had given to an application's own type is replaced once; a preferred application chosen for a document type stays. A newer account that lost its base keeps everything that differs; an old one is known by the two folder types, which every sign-in used to write.

**When something goes wrong.** A type that cannot be read or written keeps its old base, so it is tried again at the next sign-in. An attribute that a full disk left empty gets the system's value. What Login reads from a home has a limit (64 MB, 100,000 entries); over it, nothing is changed and the sign-in goes on. In a home only the person's own files and those of a package count, as in the Storage Kit.

**Limit.** When a type changes in the system twice between two sign-ins, and a program copied it in between, the copy looks like the person's choice and stays ([#5777](https://github.com/r5-operating-system/r5os/issues/5777)).

**Also.** The two folder types are no longer overwritten at every sign-in, so an icon the person gives a folder type stays.

**Tested.** Built, and run in QEMU (KVM) over six starts of one account. An account with the old full copy and the icons of 20 December gets the new icons at its next sign-in, and so does an old account without that copy. A preferred application for a document type, a changed description, and the name given to an application installed in the same session stay. A type the system dropped goes, and stays when the person changed it. With a damaged base nothing of the person changes. The base is 126 KB, mode 0600, owned by the person. Two independent reviews of the code; their findings are fixed. Not tested: a full disk, a power cut during a sign-in, and the time it adds to a sign-in.

**Not done here.** Tracker itself writes the icons of four types into each account ([#5778](https://github.com/r5-operating-system/r5os/issues/5778)); see the entry above.

## 2026-12-22 - Tracker and Deskbar icons: R5's windows

**Problem.** The windows in both icons had thick gray beveled frames, which no longer look like the windows on screen.

**What changed.** The windows are flat with a thin edge and a yellow tab, like R5's. Tracker's dog has light in its eyes and on its nose. The dog, the desk and the cubes are Haiku's and did not change: they come from BeOS. The preferences programs of both have the same icons. New `scripts/generate-desktop-icons.py`.

**Chosen.** By the owner from sketches (`docs/design/ICON-PERSPECTIVE.md`, section 26).

**Tested.** Drawn in Python at 16, 32, 64 and 256 pixels; the outline is 100 % on both. `--check` passes. Built, and seen in QEMU (KVM, 1280x800) on the desktop, in the Deskbar, in Tracker and on the Settings pages.

## 2026-12-22 - Shortcuts, Keymap and Login icons: the same black outline as the rest

**Problem.** These three had less black round them than the other icons, so they looked faint. Shortcuts had a blue line round two keys, Keymap a thinner line, and in Login the padlock's line shrank with the padlock.

**What changed.** All three have the normal black line. In Shortcuts the pressed keys themselves are blue, Haiku's leaf is gone, and the icon is as large as the others. New `scripts/generate-key-icons.py` writes Shortcuts and Keymap from Haiku's icons; `scripts/generate-login-icon.py` widens the padlock's line. `icons/` has the new Login icon.

**Also fixed.** `measure_icons.py` left a small gap where a closed line starts. That gap was only in its pictures, not in the icons.

**Chosen.** By the owner from sketches (`docs/design/ICON-PERSPECTIVE.md`, section 25).

**Tested.** Drawn in Python at 16, 32, 64 and 256 pixels: the outline is 100 % on all three, up from 70, 80 and 71 %. `--check` passes. Built, and seen in QEMU (KVM, 1280x800) on the desktop, in the Deskbar, in Tracker and on the Settings pages.

## 2026-12-23 - Notifications and the print servers: a wider black line

**Problem.** In R5 the black line of these icons was too light: Icon-O-Matic's Check panel measured 77 % for Notifications and 76 % for print_server, where 90 % is the limit. Haiku's renderer mixes colors with gamma 2.2, so a line narrower than a pixel comes out lighter than in the Python drawing.

**What changed.** The line is 2.5 units wide in place of 2, before the icon is made smaller. The drawings are the same. `print_addon_server` and `notification_server` use the same two icons.

**Tested.** Built, and seen in QEMU (KVM, 1280x800) on the Notifications page of Settings. Icon-O-Matic's Check panel in R5 measures the outline at 100 % for both. `--check` passes.

## 2026-12-23 - Shared, Downloads, System and the boot disk: new icons

**Problem.** Shared looked like any other folder, Downloads showed a floppy disk, and the system folder showed Haiku's leaf. The boot disk looked like every other drive.

**What changed.** Shared shows two people, Downloads a green arrow, and the system folder and the boot disk the R5 pebble as in WavePebble 3D's icon. An NVMe boot disk has the pebble too. Tracker knows Shared as one of its well-known folders, so the link on the Desktop shows the icon. `R_BootVolumeIcon` is one picture now, in place of Haiku's official and nightly ones. New: `scripts/generate-tracker-folder-icons.py`, `r5_nvme_boot_icon.h`, `R5_ICON_SHARED_FOLDER` (14) in `libr5icons.so`. The check `pebble-one-source` accepts the pebble in Tracker's two files only when its colours and paths are the pebble's own.

**Chosen.** By the owner from sketches (`docs/design/ICON-PERSPECTIVE.md`, section 30). This replaces the choice of 20 Dec 2026 to have no mark on the boot disk. The pebble in these icons is MIT (`docs/LICENSING.md`).

**Tested.** Built, and seen in QEMU (KVM, 1280x800) with an IDE and an NVMe boot disk: Shared on the Desktop and in Tracker, Downloads, the system folder and both boot disks. Icon-O-Matic's Check panel in R5 measures the outline at 92 to 97 % (the limit is 90 %). `--check` passes. Not tested: a second disk next to the boot disk, and a standard account.

## 2026-12-23 - Notifications, Printers and the print servers: new icons

**Problem.** Haiku's horn, round gray printer and tower computer looked dated next to the other icons.

**What changed.** Notifications and the notification server show two notifications with a red mark. A printer is a page that comes out of a slot: in Printers, in Tracker, on the printer drivers and on Sendan's Print button, and with the red PDF label on PDFWriter. The two print servers are a server of three layers with that page. New `scripts/generate-print-icons.py`. `generate-modern-icons.py` now reads R5's own copy of `TrackerIcons.rdef`, so the two scripts do not undo each other's icons.

**Chosen.** By the owner from three rounds of sketches (`docs/design/ICON-PERSPECTIVE.md`, section 28).

**Limits.** An account that already has the old printer icon in its MIME database may keep it.

**Tested.** Drawn in Python at 16, 32, 64 and 256 pixels; the outline is at least 96 % on all. `--check` of both scripts passes. Built, and seen in QEMU (KVM, 1280x800) on the Settings pages, with the wrench. The Print button of Sendan was not looked at.

## 2026-12-23 - Godot: package 4.8-2 with the new icon

**What changed.** The Godot editor's icon got a black outline on 22 Dec (#5757), but the icon is in the `godot` package, not in the image. The package is packed again as 4.8-2 and published. The program is the same build as in 4.8-1 (godot-r5 `2e94225`); `godot_templates` stays 4.8-2.

**Tested.** `check-e4-host.sh` passes. In QEMU (KVM) both packages were installed: Tracker shows the new icon and the editor opens its project list. The published file was downloaded again and has the same sha256.

## 2026-12-23 - Network: TCP sockets that are used again, and four use after free paths

**Problem.** The issue list has kernel crashes around the end of a TCP socket: #4003 (Haiku #20398), #3364 (#19025) and #2608 (#17058). None has steps to reproduce. Reading the code from those traces turned up faults that explain that kind of crash, and two that lose data.

**What changed.**
- **Connecting a socket again.** `SetConnection()` changed an endpoint's addresses, which are its key in the connection table, before taking it out. The old entry stayed behind and pointed to freed memory once the socket was gone. It is taken out first now. The same socket can connect again to the same port, which failed with "Address already in use".
- **Data lost at close.** A socket that connected after a failed attempt kept the flag "delete on close", so `close()` threw away what was not sent yet.
- **Route of the old peer.** Such a socket also kept the route and the source address of the first peer. It takes new ones now; an address the program bound stays.
- **Sockets that are being deleted.** `socket_acquire()` and netstat's `socket_get_next_stat()` looked at the reference count and then raised it; in between the socket could be deleted. Both do it in one step now. The second also leaked a reference.
- **A listening socket that closes.** `RemoveFromParent()` and `socket_connected()` used the parent without the lock, and `_ListenReceive()` used a new connection without a reference.
- **`bind()`.** Two threads could bind one endpoint twice, and `socket->address` was written before the protocol had accepted it.

**Also checked.** Haiku's own fixes for #17058 (`53893f6339`, `fe8f7e314e`) are already in R5. For the deadlock of #2894 (Haiku #17802) the lock orders of endpoint, parent, manager and timers were read; no inversion was found.

**Limits.** No crash was seen in the old build either, so the link with the three tickets comes from the code. #2894 stays open.

**Tested.** A new test program in QEMU (KVM), on the build before and after. Before: connecting again fails, 61,440 of 126,975 bytes arrive after `close()`, and the stress threads hang. After: all bytes arrive, and 45 seconds of connecting again, resets, full backlogs, `bind()` races and netstat (about two million connections on a full backlog) end without a panic. 600 UNIX socket pairs and 50 UNIX clients work and have their addresses, and a socket that goes from 127.0.0.1 to another host takes the address of the network card. Two independent reviews of the code; the findings are fixed. Not tested on hardware.

## 2026-12-23 - Keyboard shortcuts: record a combination that is already in use

**Problem.** In Settings, pressing a combination that already is a shortcut ran that shortcut instead of recording it (#5659). input_server's Shortcuts filter took the keys before Settings saw them.

**What changed.** While the Keys field records, Settings asks input_server (`IS_R5_RECORD_KEYS`, through the Admin Kit, so the kernel names the sender) to leave shortcuts alone. input_server does this only for the person whose desktop is on screen, not under the lock or the administrator prompt, and for 60 seconds at most. It stops at the first recorded combination, when the program ends, and when another person comes on screen. The field stops after the same 60 seconds. `docs/MULTIUSER.md` describes it.

**Limits.** A shortcut that is recorded twice asks whether to replace the first one, as before.

**Tested.** Built, and run in QEMU (KVM). Ctrl+Alt+F9 opens DeskCalc; pressing it again in the Keys field of a new shortcut does not open DeskCalc, and Settings asks whether to replace it; after recording the shortcut works again.

## 2026-12-23 - Accounts: your own launch files run when you sign in

**Problem.** Jobs and services in `~/config/settings/launch` never ran (#5214). In Haiku the launch_daemon of the session runs as the user. In R5 the session is started by the system launch_daemon, which must not run a person's files as uid 0, so they were skipped.

**What changed.** After sign-in the system launch_daemon starts a second one for the person, with that person's groups, gid, uid, home and environment, and with no open files of the system one. It reads only the person's own files, so nothing of R5's desktop starts twice. It registers once with the system daemon, which passes `launch_roster` requests on to it. A person can suspend that daemon, so the system one waits at most a second for an answer and drops a session that keeps answering slowly. At log out Login ends it before the person's programs, or it would start them again.

`docs/MULTIUSER.md` and the R5Book page on porting to multi-user describe it.

**Limits.** In Safe Mode these files do not run. A dropped session comes back at the next sign-in.

**Tested.** Built, and run in QEMU (KVM) as uid 1001. A plain job, one with an environment script, one that waits for the network and a service all ran as uid 1001 with that person's groups, HOME and PATH, and without open files of the daemon. `launch_roster` lists, stops and starts them, and a killed service comes back. With the person's daemon suspended the system one answered in under a second. After log out nothing of the person was left, and after signing in again the jobs ran again. Two independent reviews of the code; their findings are fixed.

## 2026-12-23 - Media: the Channel EQ belongs to the computer and stays on

**Problem.** The Channel EQ was a node that the Media window built and connected. It was gone after a restart of the audio engine or the computer, and off when nobody had opened Media (#5687).

**What changed.** The media_server owns the equalizer. It puts it between the mixer and the output when it starts, and again when the output changes; without the add-on, or when a card refuses it, sound goes straight to the output. Media reads and sets the values with two new calls in `libr5media.so`, `r5_media_get_equalizer()` and `r5_media_set_equalizer()` (`docs/LIBR5.md`). A moving slider still goes to the running node, so you hear it at once.

**Chosen.** By the owner, 23 Dec 2026: one setting for the whole computer. The presets stay per person.

**Limits.** The gain and bands someone had set in Media before this build are not taken over; presets are.

**Tested.** Built, and run in QEMU (KVM, HD Audio): on, off, values out of range, and the equalizer still in place with the same values after the media server restarted. What it sounds like was not checked, and it was not tested on hardware.

## 2026-12-23 - Icon-O-Matic follows dark mode, and the crash window says R5

**Problem.** Icon-O-Matic's Properties list stayed white in dark mode (#5765). The crash window said "Haiku will terminate the application" (#5761).

**What changed.** The Properties list takes its background, text, lines and selection from the interface colors, and redraws when they change. The value fields had a white frame in dark mode, which is the background now. `PropertyListView.cpp`, `PropertyItemView.cpp/.h` and `TextInputValueView.cpp` are now in `distro/rest`. The crash window says R5 in both of its sentences.

**Also checked.** #5500 said that the crash window goes away by itself for a person's program. It does not: a program that crashes as uid 1001 keeps its window until someone answers it. In the test of #5500 the test harness pressed Enter every 20 seconds, and that is the window's default button. Nothing in R5 had to change.

**Tested.** Built, and run in QEMU (KVM, 1280x800): Icon-O-Matic in light and dark with an open icon and a selected shape, and a program that crashes on purpose; its window was still there after 28 seconds without a key.

## 2026-12-23 - Sounds: a wooden speaker as its icon

**Problem.** Haiku's hand bell did not fit the other icons.

**What changed.** Sounds and the Sound page of Settings show a wooden speaker with two blue sound waves. New `scripts/generate-sounds-icon.py`. The keys of the Shortcuts icon are 4 % smaller: the point of their shadow was cut off at the right edge.

**Chosen.** By the owner from two rounds of sketches (`docs/design/ICON-PERSPECTIVE.md`, section 29).

**Tested.** Icon-O-Matic's Check panel in R5 measured the first version at 65 % outline (QEMU, 1280x800), where the Python drawing said 100 %: Haiku's renderer mixes colors with gamma 2.2, so a black line narrower than a pixel comes out lighter. The line is wider now. A Python copy of that renderer gives 100 % for it, and 65 % for the first version. `--check` passes. **Not tested:** the wider line in R5.

## 2026-12-23 - Settings: no warning on a layout's own modifier keys

**Problem.** Keyboard, Special keys showed a warning next to Option and Command on the default layout. US-International has right Alt as Option, so that it works as AltGr; that is how the layout is meant, not a mistake (#5676).

**Change.** The page compares a role with the layout as R5 ships it. The same two keys get no warning. A mismatch the person made still does, and two roles on one key still get the stop icon.

**Tested.** QEMU, as uid 1001: no icon on the default layout, where the right Option and Command keys are swapped (0x5f and 0x67); Control with its right key taken away gets the warning; Control and Option on the same keys both get the stop icon.

**Checked, no change.** A program that crashes under an ordinary account shows the crash window, and Terminate ends it (#5500); the earlier silent kill did not come back on two builds of 22 Dec, and its cause was not found, so the issue stays open. The lock screen follows the person's 12 or 24 hour clock, also when it changes while the screen is locked (#4598). `BDatagramSocket::Bind()` does pass on `reuseAddr` (Haiku 18610).

**What's new.** Build 10117 covers this night's network round and icons.

## 2026-12-22 - BootManager and CharacterMap: new icons

**Problem.** Haiku's boot and treasure map did not fit the other icons.

**What changed.** BootManager is a disk with a blue power button. CharacterMap is four colored blocks with Å, ¥, é and &. `scripts/generate-modern-icons.py` writes both into copies of the programs' Haiku rdefs.

**Chosen.** By the owner from sketches (`docs/design/ICON-PERSPECTIVE.md`, section 27).

**Tested.** Drawn in Python at 16, 32, 64 and 256 pixels; the outline is 100 % on both. `--check` passes. Built, and seen in QEMU (KVM, 1280x800) in Tracker.

## 2026-12-22 - Kernel: three bugs in memory protection, NVMe and /dev/dprintf

**Memory (#5746).** When a program changed the protection of a writable area, pages it still shared copy-on-write with another program, or with a file, could become writable in place. A write then landed in the other program or in the file. Haiku fixed this in 16c2eb96b2, and R5 takes that fix over in `vm_set_area_protection()` and `_user_set_memory_protection()`: a page that belongs to a lower cache stays read-only until it is copied.

**NVMe (#5638).** The driver reported a request as finished and used it afterwards, when it may already be gone. It could also start on the rest of a request that had failed. R5 follows Haiku 146e6de6d9 in a smaller form: the return types stay as they were. A request that fails early (past the end of the disk, or memory that cannot be locked) is now reported as failed too.

**`/dev/dprintf` (#5657).** The driver read the program's buffer directly and walked past its end when the text held null bytes, which could stop the kernel. It now copies 511 bytes at a time and writes what is between the null bytes.

**Tested.** QEMU with KVM, once from an NVMe disk and once from IDE, as uid 1001. A test program forks and adds execute permission in the child, and does the same on a private file mapping. On the build before this change the child's write reached the parent and the private write reached the file; now neither happens, and code in a shared page still runs once execute is added. Written to `/dev/dprintf`: text around null bytes, 4 KB of only null bytes, and a line of 1500 characters. 48 MB written, copied and read back on each disk, then six copies at the same time, all with the same checksum. **Not tested:** an NVMe request that fails, and real hardware.

## 2026-12-22 - Disks and NetworkStatus: no more floppy disk and tower computer

**Problem.** Disks on the desktop still showed a floppy disk and a CD. NetworkStatus and its five pictures in the Deskbar showed a tower computer.

**What changed.** Disks is a drive with an NVMe board and a USB stick (`R_RootIcon` in R5's copy of `TrackerIcons.rdef`). NetworkStatus is a network plug; the light still shows the state. `scripts/generate-modern-icons.py` writes both.

**Chosen.** By the owner from six sketches (`docs/design/ICON-PERSPECTIVE.md`, section 24).

**Limits.** An account that already has the old Disks icon in its MIME database keeps it. The five pictures show only in the Deskbar's classic style; the modern style draws symbols. Correction to the entry below: MusicCollection is not in the regular image, so its new icon does not show there.

**Tested.** Drawn in Python at 16, 32 and 64 pixels. Disks and the program icon of NetworkStatus meet every number of the icon rule; the picture for no device is smaller than the rule asks, because it has no cable. `--check` passes. Built and seen in QEMU (KVM, 1280x800): NetworkStatus in Tracker. Not seen: Disks on the desktop, and the five pictures in the classic Deskbar.

## 2026-12-22 - Memory, MIDI Monitor, MusicCollection, Wi-Fi and Bluetooth: new icons

**Problem.** Memory, MIDI Monitor and MusicCollection had the icon of Pairs, the MIDI server and MediaPlayer. Wi-Fi's icon was flat, and Bluetooth's shadow was paler than that of the other icons.

**What changed.** Memory is four cards with a pair open, MIDI Monitor a keyboard with a note, MusicCollection three albums in a row. Wi-Fi and Bluetooth are the sign on a blue board. The bluetooth_server has the Bluetooth icon too. New `scripts/generate-program-icons.py` writes them. `Bluetooth.rdef` is now R5's copy, which `scripts/apply-bluetooth.py` puts over Haiku's.

**Chosen.** By the owner from fifteen sketches (`docs/design/ICON-PERSPECTIVE.md`, section 23).

**Limits.** The Wi-Fi and Bluetooth items in the Deskbar keep their own icons.

**Tested.** Drawn in Python at 16, 32 and 64 pixels: each meets every number of the icon rule. `--check` passes. Built and seen in QEMU (KVM, 1280x800): Memory, MIDI Monitor, Wi-Fi, Bluetooth and the bluetooth_server in Tracker, Wi-Fi and Bluetooth also on their Settings pages. MusicCollection was not seen: it is not in the regular image.

## 2026-12-22 - Installer, CodyCam, Network, RemoteDesktop and DriveSetup: new icons

**Problem.** Their icons showed a CD, a ball webcam, a tower computer, a torn picture and an open hard disk.

**What changed.** Installer has a USB stick next to Haiku's box, CodyCam is a webcam on a foot, Network a globe with a router, RemoteDesktop one desktop on a screen and a laptop, and DriveSetup a drive with a pie chart. The "Install R5" card of the welcome screen has the Installer's new icon too. New `scripts/generate-modern-icons.py` writes them into R5 copies of the programs' rdefs.

**Chosen.** By the owner from fifteen sketches (`docs/design/ICON-PERSPECTIVE.md`, section 22).

**Tested.** Drawn in Python at 16, 32 and 64 pixels: each meets every number of the icon rule. `--check` passes. Built and seen in QEMU (KVM, 1280x800): all five in Tracker, Network also on the Connections page of Settings. Not seen: the "Install R5" card on the installation medium, and Device Manager.

## 2026-12-22 - Icons for CPU Info and Quick Preview, a new mount_server and Godot

**Problem.** CPU Info and Quick Preview had no icon of their own; CPU Info's window showed ActivityMonitor's. The mount_server's icon had a floppy disk and a CD. Godot's flat logo did not look like the icons next to it.

**What changed.** CPU Info is a processor and Quick Preview a window with a picture. The mount_server has an NVMe board on Haiku's own drive; its rdef is now a copy in `distro/smb/src/servers/mount/`. Godot is its logo as a board standing on Haiku's floor axes. New `scripts/generate-info-icons.py` writes the first three, `scripts/generate-godot-icon.py` the last; `scripts/floor_icon.py` can keep some shapes of an existing icon (`subset()`).

**Chosen.** By the owner from sketches: C1, Q3, N2 and G1 (`docs/design/ICON-PERSPECTIVE.md`, section 21, which also lists the icons still left).

**License.** Godot's logo is CC-BY-4.0 (Andrea Calabró). `Godot.rdef` and `THIRD_PARTY_NOTICES.md` now say that it was changed.

**Limits.** Godot's icon is in the `godot` package, not in the image: it shows after that package is packed and uploaded again. The two new icons are not in `icons/` yet.

**Tested.** The four icons drawn in Python at 16, 32 and 64 pixels: each meets every number of the icon rule. `--check` of both scripts passes. Built and seen in QEMU (KVM, 1280x800): CPU Info in Tracker, the Deskbar and its own window, Quick Preview and the mount_server in Tracker. Godot was not seen; its package has to be packed again.

## 2026-12-22 - Network: the right card, and addresses that survive off and on

**Problem.** A round over the open network issues (owner, 22 Dec 2026), and what its test with two cards turned up.

**Multicast (#5742, #5743).** The kernel has two numbers for a card, that of the device and that of the interface; they differ with more than one card. IPv6 passed the interface's number where the device's is wanted: `ipv6_send_data()`, the multicast groups, and `SO_BINDTODEVICE` in DAD, SLAAC and DHCPv6. Each now uses the right one. `IPV6_MULTICAST_IF` takes an interface index (RFC 3493, section 5.2) next to Haiku's form with an address. Found in the test: UDP ignored both options and the scope id, for IPv4 too, because `datalink_send_data()` picks the route before the IP protocol is asked. The route of a device has no address of its own, so such a packet gets its source from the card: the first address for IPv4, the link-local one for a link-local IPv6 group. All mDNS left through the default route, so on a second card this computer could not be found. `net_socket::multicast_device` holds the choice now. A second card's DHCPv6 client could not bind its port ("Address already in use"); the clients share it with `SO_REUSEADDR`.

**Addresses (#4896, #4897, #5479, #5744, Haiku 17888).** A link-local IPv4 address is defended as RFC 3927, section 2.5 says: ARP announces it once, and when the other device goes on within ten seconds, net_server picks a new one (`ARP_CHECK_CONFLICT`, asked every 3 s while such an address is in use). mDNS no longer reports "Address already in use" when a port only changed its address: the socket was still in the group. Every account may read the ARP table, as the check below the wrong one already said. `BNetworkInterfaceSettings::IsAutoConfigure()` looks at the family's own entry first; it took the flag of the whole card, so IPv6 looked automatic because IPv4 was. A settings file with only an IPv6 entry left IPv4 off after a start; no entry now means automatic for both.

**Off and on (Haiku 17300, 19139, 18272).** Automatic configuration stops when a card is switched off and starts again when it comes back, with a new lease and default route. The switch in Settings and `ifconfig <card> down` set the card's flag directly and nobody noticed. The first version did not work: the notification carries the full path of the card, and `AutoconfigLooper` put "/dev/" before it for the Wi-Fi messages.

**DNS (Haiku 19277).** In `resolv.conf`, the servers of a network with a default route come before those of one without.

**ARP (Haiku 18816).** Checked, no change needed: an address that does not answer is marked "reject", becomes valid as soon as the device speaks, and is removed otherwise.

**Tested.** QEMU with KVM, virtio on usernet and an e1000 on a second network, where a script plays the other devices (ARP, DHCP, ping) and records every packet. Seen there: mDNS over IPv4 and IPv6 on the second card with that card's own address; one conflicting ARP claim defended, a new address after repeated ones; the ARP table read as uid 1001; both cards off and on, with a new DHCP request, the same address and the default route back, and no packets while off; names resolve with both cards on, and after off and on; the server without a default route is last in `resolv.conf`; IPv4 by DHCP with only an IPv6 entry in the settings, and next to a static IPv6 address; Settings ends after Connections is closed (Haiku 20405). **Not tested:** a real network, Wi-Fi, a DHCPv6 server on a second card, real hardware.

**Mistakes.** The first build took a full device path for a relative one, so nothing happened on off and on. The first multicast fix sent IPv4 with source 0.0.0.0 and IPv6 with `::`; the packet log showed both.

## 2026-12-22 - Icon-O-Matic: a Check panel for the icon rule

**Problem.** Step 1 (#5738) draws on Haiku's floor axes, but whether an icon keeps to the rule was only measured afterwards, by a Python script on Windows. The rule itself was still a draft in the design document.

**What changed.** Icon-O-Matic has a panel right of the canvas, on and off with Settings › Check. It measures the icon while it is drawn: outline, shadow direction, shadow strength, pure colors, floor axes and size, each with a check mark or a warning and the measured value. It only advises; saving is never stopped. `IconCheck.{h,cpp}` measures with Haiku's `IconRenderer` (32 and 64 px) and `Shape::Bounds()`; `gui/CheckView.{h,cpp}` is the panel, an `IconListener` like the previews. Changes within 0.1 s are measured once, and a hidden panel measures nothing. `MainWindow.h` is now copied from Haiku for the new members. The icon rule is in `docs/ICONS.md`, "The icon view", with the panel's numbers.

**Chosen.** By the owner after a mockup: the place, the menu item, a warning under 56 and advice only. The panel is on the first time. Opening it makes the window wider by the panel, as far as the screen has room, so the canvas keeps its size; closing it takes that back.

**Different from the design.** Size is the longest side, not the width: 17 of R5's 21 new icons are narrower than 56, such as the flat screens. A shadow that sticks out on neither side is "under", not "left".

**Limits.** The direction of the light, the height of the floor and gloss are not measured. The new words are not translated yet. The `icon-view` check of pull requests is not built.

**Fixed in the first test.** Without the panel the canvas shrank along with the window and left an empty strip: the panel's grid column kept a share of the width. The canvas and the panel share one cell now. Settings › Check was not remembered after Alt+Q, and neither was any other window setting: the application saved before the window's closing message arrived. It reads them from the window itself now.

**Tested.** QEMU with KVM, 1280x800, the build of this branch together with #5757 and the network round. Writan: five check marks and a warning for size, 53 of 64. Login: a warning for its outline, 56 % (71 % in the Python measurement, which only approximates Haiku's renderer). All 29 Haiku icons of the design document, opened one by one, pass every row. An empty icon shows dashes. The panel off: the window is narrower, the canvas keeps its size, and the choice is still there after a restart. Readable in R5 dark. **Not tested:** the values following while a point is dragged, and after Undo.

## 2026-12-22 - Packages: R5 remembers which source a package came from

**Problem.** The Package Kit knows the repository while it downloads a package and then forgets it. With two sources that have the same package, an update could move it to the other one. It showed already: the store offered HaikuPorts' coreutils 9.12 as the update of R5's own coreutils 9.11.r5.1. The owner asked for R5 to remember the source (22 Dec 2026).

**What changed, Package Kit.** New private class `PackageSource` (`headers/private/package/PackageSource.h`, in `libpackage.so`). `BPackageManager` writes the repository's name and identifier on each package file it downloads, as the attributes `SYS:PACKAGE_SOURCE` and `SYS:PACKAGE_SOURCE_ID`; they go with the file into the packages folder and away with it. `Update()` and `FullSync()` take the packages of that name in every other repository out of the solver, so pkgman, SoftwareUpdater and the store follow the same rule. A package whose source is not known is updated as before. Installing is not limited: that is how a person changes the source.

**What changed, image and R5's updates.** `r5_late_image` writes `/boot/system/non-packaged/data/r5/package-sources`, the source of each package in the image by file name: R5's own from `distro/packages/packages.sha256` and `r5servo.sha256`, the rest HaikuPorts. The update service and the offline install mark what they install as R5's.

**What changed, Appsolutely.** An update comes from the app's own source. "Now also from R5" is every app from another source that R5's source can install, with "from HaikuPorts" from the record and no longer guessed from the version. Source on the app page is where an installed app came from. When the update is not the version the page shows, the version and its source stand under Update. With the same version in two sources, Versions marks only the one it came from as installed.

**Limits.** A package already installed by an older R5, and one installed from a file, has no source until it is updated or installed again. A package R5 builds itself (Mesa, SDL, libarchive, coreutils, wpa_supplicant) now gets its updates, security fixes too, only from R5. libsolv keeps a package with its vendor on its own: R5's packages say "R5OS", the Godot editor "R5 Operating System". `package_repo` refuses a repository with two vendors, so R5's repository needs one.

**How tested.** Two AMD64 builds with `build-locked.sh` (jam exit 0); the last is the merged code. QEMU at 1280x800 with a test repository on the host that has R5's identifier and priority 1. The image's list has 127 packages, 32 from R5. `pkgman install tree` from HaikuPorts put both attributes on the file, and they were still there after the activation. With tree 99.0 (the same vendor) in the test source, `pkgman update` did not offer it and `pkgman update tree` had nothing to do; with the attributes removed it did offer 99.0. vision, with 0.10.9 in the test source, was offered HaikuPorts' 0.10.6-3, and coreutils 9.99 came from R5's identifier. In the store, tree showed "from HaikuPorts", and Switch to R5 installed 99.0 and marked it R5. No process or debugger left after quitting. The first control did not count: the test source had another vendor, and libsolv kept the package by itself. Not tested: SoftwareUpdater's window, R5's own update service with the mark, the offline install, a CD start, hardware.

## 2026-12-22 - Appsolutely: third review

**Problem.** The owner asked for another review of the store's code and for everything found to be fixed. The lead read the store's own files and the R5 changes in the engine, then compared the old and the new build in QEMU.

**What changed, actions.** Open looked for the program in the package file of the store's version, which is not on the computer while an update waits or when R5 lists the app too: "This package has no program to start". It now reads the installed package's own file (`StoreApp::installedPath`, `_FindInstalledApp()`); Show in Tracker does the same. A row's button answered to any mouse button, so a right click on an update started it (`AppListView::MouseDown()`). An update or "Switch to R5" is offered only from a source that can install (`StoreCatalog::CanInstallFrom()`): R5's source is only listed so far, and its switch could only fail; another source's newer version is no longer hidden behind it. A package installed from a file and then removed no longer stays in the store with Install. `PackageManager::Init()` can throw outside any `try`; an install or removal now reports it instead of stopping the store (read in the code, not provoked).

**What changed, screenshots and reviews.** A screenshot dropped from the 64 kept in memory never came back: the window remembered that it had asked. This was a mistake of the 21 Dec review, which added the limit. Screenshots were fetched in the order asked, so a fast scroll put a long queue before the rows on screen, an app's own screenshot, its reviews and Open; the newest now come first, after everything else, and at most 32 wait. File > Refresh lost the reviews of an app already opened and did not retry what had not come; both are asked for again. A screenshot the server cannot give leaves the app page and the banner instead of "Loading screenshot..." for good.

**What changed, look.** The app page's facts are cut when there is no room; before, the page was cut off at the right and the window grew (Vision: 1100 to 1180). Each tab is as high as itself (`TabLayout`); before, About was as high as the reviews and its cards were stretched. The cards of "More like this" fill the row. Information has the card's colour, not a gray box. What's new under Versions wraps at the list's width, not at 100 pixels. Headings in capitals also capitalize letters outside ASCII (`store_capitals()`; not tested with a French or German catalog).

**Mistakes on the way.** The first right-click test sent a left click (the test host's `drag` ignores the button; `rclick` is the verb), so its result did not count and was run again. The first version of the facts cut every one of them; the empty space beside them had the same weight. Two runs that never started were a syntax error in the lead's test script.

**Limits.** The Package Kit does not record which source an installed package came from. When R5's source can install and another source has the same app, an old installed version cannot be traced to its source; that is for the R5 repository round.

**How tested.** Six AMD64 builds with `build-locked.sh`; the last one is the merged code. QEMU at 1280x800, old and new build with the same steps: right click on an update (old: the update started; new: the menu), reviews of Vision after File > Refresh (old: "No reviews yet"; new: still there), window width with Vision open (old: grew; new: the same). Open on WavePebble 3D (old: the alert; new: it starts). Scrolled about 200 rows down and back up on an earlier build of this round with the same queue: the rows had their pictures. About, Reviews and Versions in light, About and Versions in dark. No process or debugger left after quitting. Not tested: hardware, a LAN, a missing screenshot on the app page, and a removed local package.

## 2026-12-22 - Appsolutely: the cases the reviews left untested

**Problem.** Three cases from the review round of 21 Dec were not tested: a screenshot cut short in the cache, a source that cannot be reached, and a search for one letter. Testing them in QEMU found two faults. A screenshot file cut short was removed, as intended, but its picture stayed away until the store was started again: the window marked it missing and never asked for it again. A source that cannot be reached gave two alerts at start: the store's own "These sources could not be refreshed:" and then a "Package problem" alert from the app load, with the same source and the text "No Error (1)".

**What changed.** `StoreWindow`: a cached file that does not decode (the repository has removed it) is fetched once more; a second bad file is marked missing as before (`fRefetchedScreenshots`). `PackageManager::Warn()` spells out only a real error (`error < B_OK`); the Package Kit passes a positive count now and then. New `PackageManager::DiscardWarnings()`; the app load (`LocalPkgDataLoadProcess`) calls it after `Init()`, whose warnings are only about sources without a cache, which the refresh before it has already reported.

**Found in QEMU (22 Dec, before the fix).** Discover after a restart with the four R5 screenshots cut to 300 bytes: cards without pictures; the files were gone and did not come back. Start with a source at `http://127.0.0.1:9`: two alerts, the second ending in "Skipping.: No Error (1)".

**How tested.** Built with `build-locked.sh` (jam exit 0), QEMU at 1280x800 with a planted source `BrokenSource` pointing at a closed port. At start one alert, "These sources could not be refreshed: BrokenSource: Connection refused (...)"; File > Refresh gives the same one alert. The store quit, all 25 cached screenshots were cut to 300 bytes, and the store started again: the four R5 pictures came back at full size (27342, 213419, 30504, 96195 bytes) and the chess results showed their thumbnails again. A search for "c" marks each c; in "a chess" the lone "a" is not marked. No debugger, no process left after quitting. Not tested: a download cut short by the network (the cache path is the same one), hardware, a LAN.

## 2026-12-21 - Appsolutely: fixes from two independent reviews

- **Problem:** the owner asked for two independent reviews of Appsolutely after #5734 merged, and for everything found to be fixed. Two reviewers (fresh Claude sessions, read-only, given the code and not the lead's conclusions) found 23 points; the second also checked the fixes of the first.
- **What changed (review 1):** Update, Update all, Switch to R5 and installing another version of an installed app did nothing: `PackageManager::_GetSolverPackage()` returns the installed package for an installed name, so the solver had nothing to do and `BNothingToDoException` ended as success. `RemoteSolverPackage()` now takes the chosen source's package. `AppListView::MakeEmptyAndDelete()` deleted the rows before `MakeEmpty()`, which deselects them: a use-after-free on every rebuild of a list with a selected row. "Now also from R5" named R5's source instead of the source of the installed version (`StoreApp::installedDepot`). The "Made for R5" label follows dark mode (the mockup's `.dark .made`). `BToolButton::SetCount()` uses `B_FAILURE_COLOR` instead of a fixed red. `r5_draw_text_matches()` marks a one-letter query; `BSummaryListItem` clips the plates to their line again (Sendan). `docs/LIBR5.md`: the picture card's minimum size is 180 by 181. Appsolutely sits after ActivityMonitor in `SYSTEM_APPS`.
- **What changed (review 2):** `RemoteSolverPackage()` takes the newest package of the source when the model's cache is older than the refreshed repository, and an update that finds nothing says so in an alert instead of ending quietly. `Model::ScreenshotCached()` tells its listeners outside the model's lock, so decoding a screenshot no longer stalls the window. The catalog keeps the 64 screenshots used last, and search rows fetch them at half size (320 by 240 at 12 points): a long search kept every full screenshot before. A screenshot cut short is removed from the cache and counts as missing, and rows show no gray box for one. A row whose app waits, installs, updates or is removed shows that on its last button, gray; the search field says what runs when the app's page is not shown. "Some app data could not be loaded." stays until the next load. Unticking Free no longer empties the search. A refresh that throws counts as failed; the failures of one load come in one alert naming each source, and the warnings of one install in one alert. The app page is made again after a theme change; the count pill's digits are bold; `store_copy_bitmap()` and `store_empty_group()` replace copies; `store_corner()` is gone.
- **Not changed, and why:** in the category mockup the whole page scrolls; in the app the head stays and the table scrolls. That is a design choice for the owner. The cards and the banner still keep a full-size copy of their screenshot (bounded by the number of cards). The subject of #5734's squash commit is 77 characters (limit 72); it is merged and is not rewritten.
- **Found in the lead's QEMU tests, fixed:** the list rows never showed Installing: the search used the catalog as its screenshot switch, so the other lists had none (`AppListView::SetBusySource()`). A package installed from a file showed "from Local", the engine's fake depot; it now names no source. The tabs: #5734 made `BSegmentedControl` square under R5 and Classic, which also changed the Theme page and Writan. The owner's rule is that tabs stay round in every theme (21 Dec 2026); the control is back as before #5734 and `docs/LIBR5.md` says so. Mistake: the square-corner rule was applied to the tabs without checking.
- **How this was tested:** four AMD64 builds (`scripts/build-locked.sh`) and QEMU at 1280x800 under R5 light, R5 dark and R5 Modern light. Install from a category row: the button turned gray "Installing…", the search field said "Preparing the installation…", the administrator prompt came, and 2048 then showed Open and Installed. Update from the Updates page: brotli's button turned gray "Updating…", the package changes window listed brotli 1.2.1-2 from HaikuPorts in place of 1.2.0-1, and after Apply brotli left the list (29 to 28 updates). Search for "chess" showed both screenshots on each row at the half size. Switching to dark with the app page open changed the labels at once. The tabs are round under R5. Quitting left no Appsolutely process and no debugger. Not tested: a download cut short, a source that cannot be reached, a one-letter search (the test script's select-all did not work), and real hardware or a LAN.

## 2026-12-21 - Appsolutely: the store's look, second round

- **Problem:** after round 1 Appsolutely showed the engine's data in a plain list. The owner chose the store's look on 20 Dec 2026 (`docs/design/APPSOLUTELY.md`, "Store look", L1 to L25, option A) and, on 21 Dec 2026, everything of it except writing reviews and accounts, with the new pieces split between libr5ui and Appsolutely ("Mix").
- **What changed:** libr5ui: `BToolButton::SetCount()` (a count pill) and `SetFilledWhenOn()` (the chosen tab of a bottom bar filled with the accent); `BActionCard::SetPicture()` (a screenshot across the top of a card) and `SetFaintTags()` (a tag as a dot with gray text, for "Made for R5"); all archived and described in `docs/LIBR5.md`. Appsolutely (`distro/apps/appsolutely/`): a new window with Sendan's chrome (`BChromeMenuBar` with File: Sources…, Refresh, Quit; View; Help: About as `BAboutPanel`), the page, and a bottom `BChromeView` with Discover, Categories, the search field, Installed and Updates (with its count); glass while the frosted effect is on, the plain panel without it, round corners under R5 Modern; typing anywhere searches, Escape leaves an app's page. Pages: Discover (a banner that turns every 6 s, with a fade only while window effects are on; "Enhanced for R5 Operating System" and "Popular apps" as picture cards), Categories (one card per category, the category's apps below), Search (filters All, Made for R5, Installed and the categories; R5's apps score higher but stand among the others, P4), the app page (heading with the facts and the install block with progress and Stop; tabs About with screenshots, information and "More like this", Reviews read-only from Haiku's server, Versions with one row per source), Installed (Apps or Everything, sorted by name, size or date; Update, Uninstall, Show in Tracker) and Updates (Update all, "Now also from R5" with Switch to R5 and Not now, which is kept in `~/config/settings/Appsolutely/not_now`). File › Sources… opens Settings › Software update › Repositories through Haiku's Repositories launcher. Engine (snippets in `InstallPackageProcess.cpp`): Stop throws `BAbortedByUserException` from the download progress, so the Package Kit stops the download and no failure alert is shown; a version from a named source may now replace the installed one (an update, or the move to R5). HaikuDepot's rating views, star icons, `support.cpp` and `ScrollableGroupView` are copied unchanged; `RatingViews.h` holds `DiagramBarView` and `RatingSummaryView` from `PackageInfoView.cpp`. The Installed button uses `appsolutely-installed.hvif` from the design (resource 600 in `HaikuDepot.rdef`).
- **Limits:** not in this round: writing a review, accounts, installing from the R5 source (round 3, needs the real R5 package source), "Editor's pick" (no data yet), the licence fact and "Update R5…" for a version that needs a newer R5 (the engine has no licence or requires data for the page), the Free and sort filters of search, two screenshots per search row, and a colour per tag on the category cards. The category icons are Haiku program icons picked for this round. Whether libsolv allows the downgrade that "Switch to R5" can need is not proven.
- **Mistakes, fixed:** the lead's first build stopped in `distro/ui/ToolButton.cpp`: `count_pill_size()` called `px()` before it was declared; `px()` now comes first. A second reading found that the store compared an installed version with `==` on HaikuDepot's `PackageVersion`, whose `operator==` also compares when the package was made, so an installed version never matched a source's ("Installed" in Versions, the R5 check for "Now also from R5"); it now uses `BPackageVersion::Compare()`. `RatingViews.h` includes `<math.h>` and `<String.h>` itself.
- **Fixed after the first QEMU test (21 Dec 2026, 1280x800):** the window stopped answering after the first page (clicks, typing and `hey` got nothing; the app and window threads waited, the banner stopped). Reading of the code, not proven by a stack: the engine's processes sent every state change to the window's port with a send that waits when the port is full, and the window itself did the same when it started the next process (`_FinishCoordinator()` → `Start()` → `CoordinatorChanged()`); while the window built every page after each change, the screenshot downloads filled its port, and the window then waited on its own port for good. Now the engine's news (process states, the latest per process; screenshots that arrived; package changes) waits in lists under a lock, one message posted without waiting wakes the window, and the window takes the news after every message it handles; what it sends itself goes into a local list, and the views post without waiting. Only the page shown, and Updates for its count, are built again after a change; the others when they are shown. 36 "offscreen" threads: `BActionCard` (and `BPageHeader`) copied each icon into a bitmap that accepts views, an offscreen window with its own thread per card; the copy is a plain bitmap now. The page was wider than the window (four cards of at least 280 side by side): the cards are at least 200 wide now (`BActionCard::MinSize()` follows `SetExplicitMinSize()`), Discover, Categories and "More like this" put one to four of them in a row as the window's width allows, and the window's size limits follow its layout. The banner was about 40 high: `BCard` comes with a group layout, and Haiku places a view that has a layout by that layout's sizes, so `StoreBanner::MinSize()` was never asked; the banner has no layout now.
- **Second QEMU test (21 Dec 2026):** layout, banner and threads were right, but the window still answered nothing, drew its first page only after about 40 s, while HTTP downloads went on; no semaphore had a waiter. Reading of the code, not proven: the fix above took the engine's news until none was left, and the processes report all the time (each that ends starts the next), so the window did not return to its port. It now takes one batch per wake-up and posts a wake-up for what came meanwhile, so input gets its turn. A temporary timing log on stdout (`STORE_TRACE`, `APP_TRACE`: each message's start and end, each news batch, each page build and each process started) is in for the next test and is removed before the merge.
- **Third QEMU test (21 Dec 2026):** the trace showed the screenshot news doubling per batch (1, 2, 5, 11, 23, 46) at about half a second each. Proven by the code: the pages read a screenshot with HaikuDepot's `PackageScreenshotRepository::LoadScreenshot()`, which by its own comment by-passes the cache and downloads the picture again, on the window's thread, and every download (`_DownloadToLocalFile()`) is reported to the listener as a newly cached screenshot, once for each card that shows it. Now the process that caches a screenshot decodes it from the disk cache on its own thread (new `LoadCachedScreenshot()`, which never downloads), the news carries the finished bitmap, and the pages take it from the catalog (`StoreCatalog::Picture()`) without reading a file. A screenshot already on disk is reported by the same process, also without network. The screenshots come from the server at card size (640 by 480 at font size 12), so nothing is scaled on the window's thread. The timing log stays in for one more run.
- **Fourth QEMU test (21 Dec 2026):** the window answered; five findings, all fixed. No screenshots: Haiku's `BFileIO` has no `Flush()` of its own (`BDataIO`'s does nothing), so `_DownloadToLocalFile()` told the listener while the end of the picture was still in the stdio buffer, and the decode on that thread failed without a word; the file is now flushed with `fflush()` before the listener hears of it, and each decode writes a trace line. A click on a search, category, Installed or Updates row only selected it: one click on a row now opens the app page, as a card does; a row with a detail (Updates) shows that first, and a double click or Enter opens the page; the versions on an app page do not. The Search page left empty strips beside its two columns: a `BStringView` is at most as wide as its text, and Haiku makes a vertical group at most as wide as its narrowest child (`OneElementLayouter`), so the results column could not grow past its title; section titles now have no maximum width. Categories without apps (Fonts) are no longer shown. Settings starting slowly after the store: nothing in the `BActionCard` change waits (a plain bitmap copy and a size); not looked into further.
- **Fifth QEMU test (21 Dec 2026):** an install through the administrator prompt worked, then warned "Failed to remove transaction directory: Permission denied". Proven by the code, not by a log: for a system install by someone who is not uid 0, package_daemon gives the transaction directory to root before the commit (`Volume::HandleAdminCommitTransactionRequest()`, `SetOwner(0)`; it was made with mode 0700), so the client's `BDirectory::GetEntry()`, which looks up `..` inside it, fails with Permission denied, and the #4790 check, which needs that entry, never ran. `BPackageManager::_CommitPackageChanges()` (libpackage, MIT snippet) now, when the process is not uid 0, leaves the removal to package_daemon and only checks by name that the directory is gone; a directory that is really left behind still gives the warning. package_daemon now logs why its own removal failed, which it did without a word. This covers every program that installs through `BPackageManager` without being uid 0 (Appsolutely, HaikuDepot, Settings › Software update); `sudo pkgman` (uid 0) keeps the #4790 path. Escape on an app page now goes back also when the search field has the focus (the search text stays). The install's step text ("Preparing the installation…") was drawn in the search field's right end, squeezed; an app's install, update or removal now shows its step under the install button of that app's page, cut at the end when long, and the search field keeps only the store's own loading state.
- **Store look 1:1 and square corners (21 Dec 2026, owner):** every page was compared with the mockup (`docs/design/appsolutely/sources-mockup.html`) element by element; the table of what differs and what could not be matched is in the pull request. The owner's rule, recorded before: under R5 (the decorator) and Classic every control is square, only R5 Modern rounds. libr5ui: `BSegmentedControl`, `BToolButton` (face, now a red count pill, colour bar), `BAccentButton` (7 under R5 Modern, as R5 Modern's buttons) and `BActionCard` (tags, dots, picture) take their corners from `theme_corner_radius()`; they were round under R5 too. New in libr5ui: `BActionCard::SetPictureArea()`, `SetTitleNote()`, `AddTag(label, dot)` and a tinted highlight; `BSummaryTitleView::SetPlain()` for the head of a table on a card (`docs/LIBR5.md`). Appsolutely: the banner as the mockup (picture at the right, kicker, Get or Open, dots), Discover's shelves (For you, Games, Create, Work, Internet, Develop) with "See all", cards with the picture 128 high, the Categories header and three columns with the number of apps, Search with the filters at the left (Show, Category, Sort: best match, best rated, newest) and two screenshots on each row, Installed and Updates as a header card and a table card ("Update to …" as a link, What's new under a title), the app page's facts (24 icons, values in bold, captions), the install block (250 by 112, Made for R5 and Editor's pick), the screenshot viewer (372 high, a strip of 180), About and Information on one card, "More like this" with pictures and "See all", the Versions table with its source column, and the bottom bar's text ("Search apps, or what you want to do", "Type anywhere") and separators. The category page of its own waits for the owner's choice on `docs/design/appsolutely/category-page-mockup.html`.
- **Existing classes first (21 Dec 2026, owner: no own solutions or UI elements for what already exists):** every view of Appsolutely was checked against libr5ui, the Haiku kits and HaikuDepot. Replaced: the store's own link label by HaikuDepot's `LinkView` (copied unchanged), the app icon's picture view by HaikuDepot's `BitmapView` (copied unchanged), the page header cards of Categories, Installed and Updates by libr5ui's `BPageHeader`, and the app page's shown and hidden tabs by a `BSegmentedControl` over a `BCardLayout`, as the Tracker page in Settings. Kept, because nothing existing does it (the table in the pull request says why for each): the banner (a `BCard`), the install button with its progress (a `BAccentButton`), the screenshot view (cover, loading text, chosen outline), the facts and labels of the app page, and the rows with buttons and screenshots (`AppListView`). The search field (`BTextField`) now shows the magnifier at its left through Haiku's `BControl::SetIcon()` (`docs/LIBR5.md`), takes all the room between the two lines of the bottom bar and has the bar's height. Search has the mockup's Free box (on; every app here is free) and marks the search words in the rows in the colours of `BSummaryListItem::SetMatch()`.
- **Lead's QEMU round of c415603137 (21 Dec 2026):**
  - The window grew past the screen on Categories, Search and the app page, and the bottom bar went below the edge. Cause: the pages sit in one `BCardLayout`, whose least height is that of its tallest page. Categories (cards plus list) was not in a scrolling page, and after each rebuild the window grew to the layout's least size. Categories now scrolls as a whole, as Discover and the app page do. The window no longer grows past the screen.
  - Return in the search field opens the chosen result, or the first one.
  - App page:
    - the large screenshot is scaled to fit, not cut;
    - the column of thumbnails shows even when there is only one screenshot;
    - a fifth fact, License, comes from the package's own licence list: HaikuDepot's `PackageCoreInfo` got a licence field, filled where the local package data is read;
    - Information lists the licence;
    - the About text takes the card's colour on the dark theme.
  - Apps without screenshots show no empty boxes, in the result rows and on cards. The banner only takes apps with a screenshot.
  - Category icons are the twelve the mockup names. Games was Pairs, which R5 no longer ships; it is now Sudoku. A missing program falls back to the folder type.
  - libr5ui:
    - `BToolButton`, `BActionCard`, `BAccentButton`, `BSegmentedControl` and `BSummaryListView` take their corners from `theme_corner_radius()`.
    - Text on the accent comes from the new `r5_label_color_on()`.
    - The search marks are the new `r5_draw_text_matches()`, in the theme's tab colour. `BSummaryListItem` and the store share it.
  - The category tags keep two styles, because the mockup has them too: a gold dot for R5's own apps, a gray chip for the others.
- **Lead's QEMU round of ffc24b5701 (21 Dec 2026):**
  - **Return did not open a result.** The open was posted before the key was dispatched, so the field's own search message came after it and brought the search page back. The open is now posted after the dispatch.
  - **Leaving Search for a page of the bar empties the field**, so a new word starts a new search instead of being added to the old one ("nanonano"). An app opened from the results, and Escape back, keep the text. The emptied field does not open Search again.
  - **The app page was a narrow centred column.** Haiku's layout makes a vertical group no wider than its narrowest child, and the "About", "Information" and review texts were plain string views. They, the tabs and the page now stretch, so the page runs edge to edge with Discover's 12 margin.
  - **App page facts and thumbnails:**
    - the facts row has no panel band behind it;
    - its values are in the text colour;
    - License is always shown ("Not listed" when the package names none);
    - the thumbnails show the whole screenshot.
  - **Discover's banner** says App of the week, then New (the newest app), then the shelf of each, as the mockup's slides do. The lead's "GAMES" over Godot was the shelf label of the banner's second slide.
  - **The search field's magnifier** is the mockup's size (an 11 ring with a handle) in the field's gray. `BTextField` leaves 8 between the icon and the text.
- **Lead's QEMU round of 0189cda54b (21 Dec 2026):**
  - The lead found that install through the administrator prompt works with no transaction-directory warning, and that Uninstall from Installed works.
  - **Installed header:** Apps/Everything and Sort sat on a gray band that cut through the header card. The controls' group is now see-through, inside the card's line, so `BCard` gives the controls its face. Sort (a `BMenuField`, not a `BControl`) takes the card's colours, and is as wide as "Sort: Name".
  - **An app without screenshots** has no screenshot area on its page; About and Information move up.
  - **Install block:** without labels, the label row goes. The button and the link are centred in the block, and an empty install note takes no line.
  - **Uninstall** asks no administrator when the program already has a Yes. That is by design: the package kit asks with `BAdminRequest` (`distro/rest/src/kits/package/DaemonClient.cpp`), and a Yes is a grant for the program until it quits, the screen is locked, the person switches or logs out, as with Settings' lock. The mockup has no confirmation for Uninstall, so there is none.
- **Lead's QEMU round of 227b1cb40e (21 Dec 2026):**
  - **Crash on quit.** HaikuDepot's shared icons (`SharedIcons`, static `BitmapHolderRef`s; the star on the app page) were deleted by `exit()` after the app_server connection had closed, so `BBitmap::_CleanUp()` stopped the program. Proven by the lead's stack, not by a second run. This happens on every quit once an app page with ratings was shown, not only while installing. `~AppsolutelyApp()` now calls `SharedIcons::UnsetAllIcons()`, as HaikuDepot's `App` does; Appsolutely has no other static bitmaps.
  - **Closing while installing** already waited for the job: `QuitRequested()` empties the queue, asks the running job to stop and closes when it has ended. The job stopped quickly at 0 %, and "Stopping…" went to the search field. That was the wrong place since the step text moved to the app page. "Stopping…" now shows under the app's button, for Stop and for a close, and stays until the job ends.
  - **Stop stays until the job ends.** The page only looked at the app's own package, which is no longer pending once its own download is done while the other packages download. The window now tells the page which apps have a job running or waiting.
  - **Progress bar:** the bar showed only the app's own package. It now shows the whole job: every package the job downloads, weighted by size when all sizes are known (HaikuDepot's `InstallPackageProcess::Progress()`).
  - **Busy text:** the step text is now short enough for the 250 wide block: "Downloading 152 packages", "Downloading (1.2 MiB / 4 MiB)" for one package, "Preparing the installation…".
  - **More like this:** a card whose screenshot never arrived kept an empty picture area. A screenshot the server fails to give now marks the picture missing. Its cards there and on Discover drop the picture area, and the banner and rails leave that app out of their picture rule. The app page also fetches the pictures of cards that appear when it is built again (a new width, a package change).
- **Category page (lead's round 7, the owner's choice of `docs/design/appsolutely/category-page-mockup.html`):**
  - Categories shows only the cards; the list under them is gone, and no card is marked as chosen.
  - A card, a "See all" of a shelf and the category fact on an app page now open the category's own page. That page has a "Categories" button with the back glyph (`r5_button_set_glyph()`), a header card (the category's icon at 48, its name at 22 and its line, the number of apps over "APPS" after a line, and "Sort:" Best match, Best rated or Newest), then a table card like Installed: Name, Rating and Size. Every row has a 40 pixel icon, the name with Made for R5, what the app is in full, the rating, the size, and either Open with "Installed" under it or Install. Escape and the back button go back to the cards. Escape on an app opened from there goes back to the category.
  - `AppListView` gains the parts this needed: an icon size (`SetIconSide()`), the line under the name over at most two lines (`SetWrapsLines()`), the room above and under a row (`SetRowInset()`), a column with a note under it and the rating with HaikuDepot's blue star (`AddColumn(text, width, note, style)`), and a note under the buttons (`SetActionNote()`). The other lists are unchanged.
  - Left out: the mockup's line "7 of 88 shown; scroll for more". The list shows every app of the category and scrolls inside its card, as Installed does.
- **Category page, the lead's review of round 7 (QEMU, R5, R5 Modern, dark):**
  - **A word per line.** The description wrapped after every word. The rows were measured at a width the list did not have when they were drawn; why the list's resize did not measure them again is not found out. A list that wraps now measures its rows again at the width it draws them at, and wraps at the room the Name column really has, up to the Rating column. At most two lines; a longer description ends the second in "…". The icon stays centred on the name and the description.
  - **A click on a card did nothing.** The click landed on an app's chip in the card (Memory in Games). BActionCard sends nothing for a chip when the card has no tag message, and the store gave none. Found by the lead in QEMU. A chip now opens the app it names, through the same message as a click on an app elsewhere; the rest of the card opens the category. The faint Made for R5 label on the app cards (Discover, More like this) opens the app as the rest of the card does. Mistake: the first fix guessed another cause (the page built again during a click) and held rebuilds while a mouse button was down; that was not the cause and is removed again.
  - **Sort cut off under R5 Modern.** Its width was measured before the field was in the window, and R5 Modern's frame did not fit. It is now measured once it is attached, and again after a choice, on the category page and on Installed.
  - **Made for R5 and Installed:** a row of an R5 app has the faint Made for R5 after its name, and an installed app has Open with "Installed" under it, in every category. Not seen in Education; the lead checks Games next.
- **Category page, the lead's review round 2 (QEMU, R5, R5 Modern, dark):**
  - **Sort still cut off under R5 Modern.** The fix above was wrong. Measured in the lead's screenshots: under R5 Modern the field's frame stops at x 1126, 3 pixels before the room the layout gave it (1129, where R5 draws its right edge). The cause is the width fixed on the field: the layout gave the field's place its real minimum, but Haiku's `AlignInFrame()` shrinks a view to its own maximum, and that maximum was the width measured earlier. The field then laid its menu out at its real width, past its own right edge. Why R5 Modern's minimum grew after the measurement is not found out. The fixed width came from a time when the controls' group took half the header; the group and the field now take weight 0, so the layout gives the field exactly its minimum. The fixed width is gone on the category page and on Installed.
  - **Empty action cell.** Doubles, Godot, Memory and Patience showed nothing in the last column, because their source cannot install. The row now shows the gray Install of the app page (Get on Search), which does nothing when clicked; a click on it opens the app as the rest of the row does. Memory, Patience and Doubles are in the image, but inside the system package, not as packages of their own; the store's installed list (`BPackageRoster::GetActivePackages()`) and HaikuDepot's package state only know packages, so they do not see them as installed. No other detection was added.
  - **Row height.** The rows now follow the mockup's `.crow`, measured in it: the name 18 high, 2 under it, a description line 15.5, the note under the button 17, 10 above and under, and the line under the row. A row is 61 high, or 68 to 69 with "Installed" under the button (the mockup: 61 and 68). The lead's 72 is not what the mockup measures.
- **CI quality checks (cppcheck) on the copied HaikuDepot code, four findings:**
  - `PackageClassificationInfo.cpp`, `fIsDesktop` not set (uninitMemberVar): a real bug. The builder made from an existing classification did not set it, and `_Init()` did not copy it from the source either, so the first change to such a builder (another prominence, say) built a classification with an undefined desktop flag. Both are fixed: the constructor sets it, and `_Init()` copies it. Haiku's own HaikuDepot (`src/apps/haikudepot/packagemodel/PackageClassificationInfo.cpp`) has the same two lines.
  - `ServerIconExportUpdateProcess.cpp`, `inputFile` leaked (resourceLeak, twice): not a leak. `BFileIO(file, true)` takes the `FILE*` and closes it on every way out, which cppcheck cannot see. This is R5's own code (unpacking R5's compressed icon file, not in Haiku); it now uses `BFile`, which owns its file, instead of `fopen()` and `BFileIO`.
  - `StorageUtils.cpp`, `exists` not set (uninitvar): not a bug. `ExistsObject()` always sets it, and it is read only after that call succeeded. The two values are now set where they are declared. Haiku's own `util/StorageUtils.cpp` has the same lines.
  - Compiled with the tree's flags, without errors or warnings. cppcheck itself was not run here; the CI runs it.
- **Timing log removed:** the temporary `STORE_TRACE` and `APP_TRACE` lines on stdout (21 Dec, for the hang) are gone, as agreed before the merge.
- **Tested:** the changed files compile with the tree's own flags and the cross compiler, without errors or warnings. Round 7 was built and run in QEMU by the lead (four findings, above); the fixes are not built or run yet.

## 2026-12-21 - Files: a new folder no longer gets a removed folder's parent (#5539, #5546, #5576; not built yet)

- **Problem:** in the Godot E3 QEMU run of 15 Dec, `getcwd()` failed in a new folder under `/tmp` right after `pkgman uninstall` (`pwd: couldn't find directory entry in '..' with matching i-node`); later probes were fine again. Any program that calls `getcwd()` there broke, the Godot editor among them. The lead's E3 run of 20 Dec printed no such line, so the package path hits it only by chance.
- **Cause (code reading and review, not yet shown in a boot; the review rates it plausible to likely):** the VFS answers `..` from the entry cache first (`lookup_dir_entry()`), and nothing took a folder's `..` out of the cache when its inode was freed. On BFS a folder's ID is its inode's block, which is handed out again soon. `bfs_remove_dir()` takes the folder's `..` out, but `bfs_lookup()` put it back when something looked into the folder while it was removed but still in use; `bfs_rename()` over an existing empty folder left that folder's `..` behind. The next folder created in the freed block got the stale `..`, so `getcwd()` walked into the wrong folder or one that is gone. The probes were fine again because each probe's own `rm -rf` removed its folder, and `bfs_remove_dir()` took the stale `..` out with it (the cache has no timer). Stock Haiku has the same holes; R5's folders-by-reference walk (a `..` walk from the folder of each node monitor and live query notice for a signed-in account) makes lookups in removed folders common while a package change removes the package daemon's transaction folders.
- **What changed (VFS):** `free_vnode()` in `vfs.cpp` takes a removed folder's `..` out of the entry cache before the file system frees the inode, for every file system. A removed folder always goes through `free_vnode()`, because `remove_vnode()` needs the vnode loaded. `EntryCache::Add()` (new copy `distro/kernel/src/system/kernel/fs/EntryCache.cpp`) without memory for the new entry now removes an older entry for the same name instead of leaving it, so a failed add never leaves a stale "not found" or a stale node behind (#5576).
- **What changed (BFS, `kernel_interface.cpp`):** `bfs_lookup()` caches nothing found in a removed folder (the flag is set under the folder's write lock, our read lock keeps it stable); `bfs_rename()` drops the replaced folder's `..`, takes the moved folder's old `..` out before adding the new one, and takes it out again when the move is rolled back; `bfs_create_dir()` takes out any `..` for the new ID and adds the right one before the new name is cached, and takes it out if the transaction fails; a failed `bfs_remove_dir()` put back `..` as the folder itself, so `getcwd()` in it returned a cut-off path: it is the folder's parent now.
- **What changed (ext2, btrfs, #5546):** the same failed-removal line, copied into `distro/kernel/src/add-ons/kernel/file_systems/{ext2,btrfs}/kernel_interface.cpp` and fixed the same way. The ext2 copy also fixes `ext2_ioctl()` for `FIOSEEKDATA`/`FIOSEEKHOLE`: a program's own `ioctl()` passed its buffer, which ext2 read and wrote directly (a fault under SMAP, found by check smap); after review: a kernel buffer (from `lseek()`) is copied directly, any other address must be a user range and goes through `user_memcpy()`, else `B_BAD_ADDRESS` (the first version took every non-user address for a kernel one, and missed `#include <kernel.h>`, so it would not have compiled). `ext2_rename()` never updated a moved folder's cached `..`, so `getcwd()` in a folder moved to another parent could walk into the old one: it now takes the old `..` out, adds the new parent once nothing can fail, and takes it out again if `Done()` fails; it also drops a replaced folder's `..`, checks the `..` write, and puts the rollback entries under the right folders (Haiku had them swapped). `apply-kernel-bugs.py` copies the three new files. The R5 BFS `R5_BFS_IOCTL_GET_PARENT` also takes only a kernel buffer now (it was safe already, since a descriptor always has a cookie).
- **Checked and left:** FAT and NTFS remove a folder through `remove_vnode()`, so the VFS change covers them; xfs, reiserfs and exFAT are read-only (exFAT does cache names, but an ID is never handed out again); packagefs, ramfs, iso9660 and UDF do not use the entry cache. Other names cached for a removed folder (`.`, "not found" entries) are harmless: `.` is the same ID; in BFS and ext2 every create path overwrites a "not found" entry, and FAT and NTFS never cache "not found". Left: ext2's lookup takes no lock, so a lookup that read the old `..` just before a move could still cache it afterwards; that holds for every name in ext2 and is Haiku's design.
- **Test (for the lead):** `scripts/getcwd-5539-root.sh` (root) first makes the stale `..` on purpose, ten rounds: five "remove" rounds (sit in a folder, remove it, look at `..`) and five "rename" rounds (look at `..`, then `mv -T` an empty folder over it), each followed by new folders in the same allocation group until one reuses the old inode, and `pwd -P` there. Then ten `pkgman install`/`uninstall` rounds of a small package it builds, while `scripts/getcwd-5539-guest.sh` (the signed-in account) checks `getcwd()` every 100 ms in a `/tmp` folder and in a new one each time. Both run under `scripts/qemu-stability-tests.py`. A round that could not be set up says NOT TESTED, never PASS. Each way is counted on its own (`reuse remove PASS`, `reuse rename PASS`), and `reuse PASS` needs both. The checker's time for the package rounds starts when they begin (`pkgstart`), so slow reuse rounds can't cause a false FAIL; run with `STAB_DEADLINE=1800`. The harness gives QEMU 4096 MB, so the entry cache has its large size (16 × 8192 entries) and a round's folders don't push the stale `..` out. Expected on main: `reuse FAIL`; with the fix: `reuse PASS`, `package PASS` and `checker PASS`. On main, a run without `reuse FAIL` means "not reproduced", not "no bug".
- **Tested:** desk review only: not compiled, not booted, the scripts were not run (both pass `bash -n`). `scripts/check-pr-policy.py origin/main HEAD` passes, smap included. The independent Claude review and the Gemini review of 21 Dec found 8 and 5 points, partly the same; all are fixed in the second round, which waits for a second review. `CHANGELOG.md` still holds weeks 50 and 51 (not archived here).

## 2026-12-21 - Icons: R5's icon set in icons/, as HVIF and SVG, with an overview

**Problem.** The icons drawn on 19 and 20 Dec 2026 lived only inside the programs' rdef, .hvif and C files, so nobody outside R5 could pick them up, and there was no picture of the whole set to show.

**What changed.** A new folder `icons/` at the top of the repository (owner, 21 Dec 2026): `hvif/` with 21 icons (Settings, Screen, Personalization, Terminal, ActivityMonitor (also ProcessController and Pulse), ScreenSaver, Screenshot, TV, SoundRecorder, ShowImage, SerialConnect, MediaConverter, Patience, Doubles, Login, the NVMe drive, Aomi, Writan, Sendan, and Appsolutely's program icon and "Installed"), `svg/` with the same icons as SVG, `overview.png` (1600 by 900, for posts), `LICENSE` (MIT, naming the Haiku parts in Login, Aomi and Appsolutely) and `README.md`. `scripts/export-icons.py` copies each icon from its source and writes the SVG; `--check` fails when a file differs, `--overview` writes the picture. The Appsolutely icons have no program yet: their HVIF in `icons/hvif/` is the source, made by `docs/design/icon-perspective/appsol_sketches.py` (I1, I2, byte for byte). `docs/ICONS.md` and `docs/LICENSING.md` describe the folder.

**Chosen.** Owner's choices in the question dialog: only the new set, MIT with the pebble left out (it has one source and is GPL-3.0-or-later), and `icons/hvif` plus `icons/svg`.

**Limits.** The SVG is a translation, not Haiku's renderer: shapes at the detail of 64 pixels, a growing contour becomes a stroke of the same paint, diamond and conic gradients become radial (only Aomi has one: a soft conic shade from the WebPositive icon). The overview is drawn with the Pillow approximation of `docs/design/icon-perspective/measure_icons.py`. Nothing runs `--check` automatically yet.

**Tested.** Windows Python: `scripts/export-icons.py` wrote the files and `--check` passed; the two Appsolutely files are equal to `appsol_sketches.py`'s I1 and I2. The 21 SVGs were looked at in a browser next to the overview and match it. Not built, no QEMU (no code in the image changes).

## 2026-12-21 - Packages: a package dropped into the packages folder no longer waits for the network (#5553)

- **Problem:** a package put into `/boot/system/packages` by hand (Tracker, a script, a test) was activated only after the package daemon had refreshed every remote repository. In the Godot export test (#5535) that took about 75 s per package; part of that was the IPv6 timeout fixed in #5739. Without a network it was slow or failed, also for a package whose requirements were all installed.
- **What changed:** `PackageManager.{cpp,h}` of the package daemon are copied unchanged into `distro/rest/src/servers/package/` (first commit), and changed in SPDX snippets with `Root.cpp`. `Root::_ProcessNodeMonitorEvents()` first runs `PackageManager::HandleUserChangesLocally()`: `Init(B_ADD_INSTALLED_REPOSITORIES)` only, the user's additions and removals as before, then one `BSolver::VerifyInstallation()` without asking anyone. Without a problem it goes on to `VerifyInstallation()` and applies the change, with no network. A missing requirement, a conflict or a solver error stops it before anything changes, and a new `PackageManager` runs Haiku's path unchanged (`HandleUserChanges()` with the remote repositories and their refresh), so the problem window can still offer the missing packages. The syslog says which path was taken ("handled with the installed packages" or "requirements missing, adding the remote repositories"). Removing a package by hand was already handled with the installed packages only and is unchanged.
- **Limits:** a package that needs something from a repository still waits for the refresh, as before; offline it then gets the old repository cache, or the problem window. A package file the daemon cannot read is skipped in `Volume::_PackagesEntryCreated()`, as before. Only the system location runs this path.
- **Tested:** desk review only; not built, not run. The lead's checklist is in the pull request.

## 2026-12-21 - Network: TCP, IPv6 and multicast fixes from open RenkuOS pull requests

- **Problem:** fourteen open network pull requests of RenkuOS (RenkuOS/Source, MIT) were compared with R5. Not in R5 yet: after `connect(AF_UNSPEC)` a UDP socket still counted as connected, so `sendto()` failed with `EISCONN` (#1766), and a send whose copy spanned more than one buffer node dropped the copy error, so a bad user address could count as sent (#1764). TCP ignored ICMP "destination unreachable" during `connect()` and retried the SYN until the 75 s timeout (#1665). IPv6 fragments got a new identification each, the last one carried the whole packet, and the others shared one rewritten header, so a large IPv6 datagram could not be put back together (#1661). `IP_MULTICAST_LOOP` looped multicast back through the loopback interface only, so a group member on the outgoing interface of the same host got nothing, and IPv6 had no `IPV6_MULTICAST_LOOP` at all (#1725, #1667). Neighbor solicitations were routed by their multicast destination and so left through the default route's interface to the router's multicast MAC, and after an address was replaced they still came from the old address (#1724). The flags of an interface address (auto-configured, configuring, tentative) could be set but not read back (#1662).
- **What changed:** `net_socket.cpp` and `net_buffer.cpp` take #1766 and #1764. `TCPEndpoint.cpp` takes #1665 with the merged RenkuOS #1554 it needs (`FLAG_CLOSED` only while the endpoint holds its own reference); in `SYN_RECEIVED` only a hard error (port or protocol unreachable, prohibited) resets, as a RenkuOS reviewer asked, and the quoted sequence number is checked (RFC 5927). `ipv6.cpp` takes #1661 and #1667, keeping R5's own fragment guards. `ipv4.cpp` takes #1725. For both families R5 adds the direct route of an interface (`SO_BINDTODEVICE`, `IPV6_MULTICAST_IF`), which has no local address, and checks the device's loopback flag too. `ipv6_datagram.cpp` takes the NDP commits of #1724 (its route-order commit was already in R5): solicitations go out of the interface of the entry through the stack's own route, the address being removed is no longer picked as the source, the old address is removed before the new one is added, and an entry's protocol is cleared when IPv6 stops. R5 also sends the neighbor advertisement out of the interface the solicitation came in on, and frees it if the send fails (it leaked). NDP's own socket and `IPv6Dad` turn multicast loop off, so duplicate address detection does not count its own solicitation. `interfaces.cpp` and `datalink.cpp` take #1662: `B_SOCKET_GET_ALIAS` returns the flags (R5's set includes `IFAF_TENTATIVE`), `SIOCSIFADDR` clears them, a change of the flags alone notifies listeners, and the KDL dump shows them. `vfs_net_boot.cpp` (new copy in `distro/rest`) clears its alias request, which went to the stack with random flags. Each commit carries `Ported-from:`; credit in `THIRD_PARTY_NOTICES.md`.
- **Not taken:** #1765 (no path found that sets the IPv4 checksum flag without the checksum; the RenkuOS reviewer's question is unanswered), #1723 (needs the open RenkuOS #1112 and a new protocol hook; R5 has its own `IPV6_MULTICAST_IF`), #1663 and #1664 (R5's net_server is its own and would need a rewrite of those parts), #1669 and #1670 (already in R5). Wi-Fi and Bluetooth pull requests were out of scope.
- **Limits:** the RenkuOS pull requests are open and may still change; the commits taken are listed in `THIRD_PARTY_NOTICES.md`. Found and left for later: R5 mixes the interface index and the device index for IPv6 multicast and scope ids (`ipv6_send_data()`, `IPv6Dad`, SLAAC), `r5_mdns` passes an index to `IPV6_MULTICAST_IF` which the kernel rejects, and `NetworkSettings` decides auto-configuration per interface instead of per family.
- **Tested:** desk review only; not built, not run. The lead's checklist is in the pull request. Multi-interface NDP, multicast loop between hosts and DAD on Wi-Fi need a real LAN.

## 2026-12-21 - Network: walking a host's addresses of one family returns each one once

- **Problem:** `BNetworkAddressResolver::GetNextAddress(int family, uint32* cookie, BNetworkAddress&)` skipped entries of another family but then only added one to the cookie. The next call started at the entry it had just skipped past and found the same address again: with the list [IPv4, IPv6 a, IPv6 b] and `AF_INET6` it returned IPv6 a twice and never IPv6 b. Found while writing #5739. In this tree the only callers (`BNetworkAddress::SetTo()` in `NetworkAddress.cpp`) take the first match only, so nothing in R5 showed it; it is public API, so other programs can hit it.
- **What changed:** the cookie is now the index after the entry returned, as in the variant without a family. `distro/network/src/kits/network/libnetapi/NetworkAddressResolver.cpp` is a copy of Haiku's file with the change in an SPDX snippet; `scripts/apply-netservices.py` copies it in. The variant without a family was already right (it returns the entry at the cookie's index and sets the cookie one past it); the file has no other cookie loop. No header or ABI change.
- **Limits:** a cookie from the old code is still accepted: it is an index, and the next call searches forward from it.
- **Tested:** desk review only; not built, not run. The lead's check is in the pull request.

## 2026-12-21 - Network: a host whose IPv6 address cannot be reached is reached over IPv4

- **Problem:** on a network without working IPv6 (QEMU usernet on 20 Dec 2026, `generated/a4/a4-facts.txt`), downloads from hosts that have both an IPv6 and an IPv4 address hung for about 75 s and then failed: r5-operating-system.github.io and haikuports-repository.cdn.haiku-os.org in the Appsolutely store (#5734), "error response from server [0]" and "Operation would block" from the package kit. depot.haiku-os.org, IPv4 only, worked, and curl in the same guest got HTTP 200 from all of them. `BNetworkAddress::SetTo(host, port)` takes the host's first IPv6 address whenever it has one, and `BAbstractSocket::Connect()` connected only to that address. 75 s is the TCP module's connect timeout (`TCP_CONNECTION_TIMEOUT`); that the hang was that timeout is a reading, not measured.
- **What changed:** `BAbstractSocket::Connect()` (`distro/network/src/kits/network/libnetapi/AbstractSocket.cpp`, a copy of Haiku's file copied in by `scripts/apply-netservices.py`) connects a stream socket whose address carries a host name the way RFC 8305 (Happy Eyeballs version 2) describes, the model curl uses too: the address the caller gave goes first; if it has not connected within 250 ms or fails, the host name is looked up again and its other addresses are started one by one every 250 ms, alternating IPv6 and IPv4, while the earlier attempts keep running. The first connection wins, the others are closed. All attempts together wait at most the caller's timeout, and never more than 75 s. The socket that wins is blocking again, bound and has the caller's timeout as before; `Peer()` is the address that answered and keeps the host name, so `BSecureSocket` still sends the right server name. A signal still ends the wait (`BNetworkRequest::Stop()`). This covers every user of `BSocket`, `BSecureSocket` and `BProxySecureSocket`: the HTTP classes of libnetservices (and so the package kit's `FetchFileJob`, HaikuDepot and the Appsolutely store), `BHttpSession` of libnetservices2, the mail protocols and IPP over TLS. No header, class layout or exported symbol changes.
- **Not changed:** `BNetworkAddress::SetTo()` still prefers IPv6, so on a working IPv6 network nothing changes. An address without a host name (`BNetworkAddress` from a socket address or `SetTo(family, ...)` without a name), a datagram socket and a zero timeout connect as before. Searched for the same single-address pattern: `BNetEndpoint::Connect()` (BeOS API) and the print transports' shared `Socket` (`gethostbyname()`) are IPv4 only and do not try IPv6 at all; telnet already walks its address list; AirPlay, Bluetooth, sudo and Cortex connect to a fixed address or a local socket; WebPositive uses curl, which already does Happy Eyeballs.
- **Limits:** when the first address does not connect within 250 ms the host name is looked up a second time. At most 16 addresses are tried. A host name that is a numeric address has nothing else to try.
- **Tested:** desk review only; not built, not run. The lead's checklist is in the pull request.

## 2026-12-20 - Appsolutely: the app store, first round (engine and data)

- **Problem:** R5 has no app store of its own. The design (`docs/design/APPSOLUTELY.md`, #5732) builds Appsolutely on HaikuDepot's engine. The code review there found that HaikuDepot folds the versions of one name from different sources into one, knows only Haiku's depot server, answers every Package Kit question with yes, only prints errors to stderr, and opens `BAlert`s and calls `be_app` from inside the engine.
- **What changed:** HaikuDepot's engine is copied to `distro/apps/appsolutely/haikudepot/` (the first commit is the unchanged copy; R5 changes are in SPDX snippets). Versions are kept per source: `Model` holds every source of a name, the store's pick first (lower repository priority, then name). `ServerSettings` has a table of data servers: R5's files on GitHub Pages (from `scripts/appsolutely-pages.py`) and Haiku's server for HaikuPorts. Repository data, package data, icons and screenshots come from the server of their source. R5's server lists its source even when no repository of the computer carries it; those apps show as "listed only" and cannot be installed. Install takes the package of the chosen source (`BSolverPackageSpecifier` of that repository's package). `DecisionProvider` asks the person: the question goes to the window, which waits for the answer, and the answer is no when nobody can answer. `JobStateListener` keeps the failed job and its error; the repository refresh adds them to its message. `PackageManager::Warn` and the reboot notice go to the window. `ServerHelper` gives texts and the window shows them. The engine reports through `AppUtils::SetReportTarget()` instead of `be_app`. A HaikuDepot bug in `PackageBySystemInstalledFilename` (an inverted `IsEmpty()` and a shadowed name, so system dependencies were never marked) is fixed in the copy. A plain window (`StoreWindow`) lists the desktop apps per source, R5's first, and installs or removes one. `scripts/apply-appsolutely.py` copies it into the tree, adds it to the regular image and gives HaikuPorts priority 10 (R5's sources have 1). It has a link in the Deskbar Applications menu. R5 has no home packagefs (`docs/MULTIUSER.md`), so the engine reads and installs only the system location: HaikuDepot's package manager for the home location failed to start on R5 ("failed to add home packages by location") and left the list empty. In the bulk load a source or location that fails no longer stops the processes after it, so the list shows what did load. The icon is Appsolutely's own (owner's pick, 20 Dec 2026): a package box with HaikuDepot's green check. A repository that cannot be refreshed no longer stops the refresh of the ones after it, a failed refresh is shown (HaikuDepot logged "did update" and went on), and the status line names the repository being refreshed. Downloads no longer take their temporary file name from `tmpnam(NULL)`, whose one static buffer gave a broken path ("Invalid Argument") when two downloads started at the same moment; the name is now per thread, next to the target. HaikuDepot stays installed.
- **Limits:** no face yet (round 2). R5's data is not on GitHub Pages yet, so the R5 source shows nothing or its fetch fails. The Pages script writes no `hicn/info.json`, so R5's icons are fetched again at every start. R5's files are English only. When two data servers list the same source, the last one to finish wins. The Package Kit does not record which source an installed app came from, so every source of an installed name shows it as installed. ProblemWindow and ResultWindow (from the package daemon) still open from the engine. The app keeps HaikuDepot's icon and version number (Haiku's server checks the version). The new strings are not in the catalogs yet.
- **Tested:** lead build of the first version (jam_exit 0) and QEMU: Appsolutely starts and quits, HaikuPorts has priority 10 in its repository file and in `pkgman list-repos`; the list stayed empty (the home location, fixed since) and there was no Deskbar link (added since). A second QEMU run (f4daeb6dd3): no alert, the Deskbar link is there; R5's files and the HaikuPorts refresh timed out after about 75 s each in QEMU usernet (both hosts have IPv6 addresses, and the network kit tries only the first IPv6 address), and Haiku's repository list got the broken temporary path. The fixes after that run are desk-reviewed only. `apply-appsolutely.py` ran twice on a copy of the apps Jamfile, the regular image definition and the HaikuPorts repository info (the second run changed nothing). `check-pr-policy.py`.
