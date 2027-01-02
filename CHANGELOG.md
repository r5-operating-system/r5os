# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W52](docs/changelog/2026-W52.md): 2026-12-21 to 2026-12-27, 314 entries
- [2026-W51](docs/changelog/2026-W51.md): 2026-12-14 to 2026-12-20, 156 entries
- [2026-W50](docs/changelog/2026-W50.md): 2026-12-07 to 2026-12-13, 337 entries
- [2026-W49](docs/changelog/2026-W49.md): 2026-11-30 to 2026-12-06, 102 entries
- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 238 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->

## 2027-01-02 - Disks - pulling out a stick while it is written is safe (#3168)

**Problem.** Pulling out a card or a stick with FAT while a file was being written could stop the computer with "node wasn't used!". The kernel had already given up the data that could not be written. FAT then tried to write it once more, for a file that no longer existed. Haiku ticket 18531 is a panic of this kind, with a USB card reader.

**What changed.** Once the kernel gives up the data, a later attempt to write it fails at once.

**Limits.** What was not written yet is lost, as it always is when you pull out a disk too early.

**Tested.** Built and run in QEMU (AMD64). Before this change, pulling out an SD card while a 40 MB file was copied to it gave the panic. With it, four times in a row: the copy ends, and the next card shows up. A USB stick that is unplugged during a copy gives no panic either.

## 2027-01-02 - Tracker - pictures on a USB stick show their thumbnail (#2965)

**Problem.** Files on a disk that keeps no file types, such as a FAT or NTFS stick, all showed as "Generic file". Pictures had no thumbnail. On FAT, each file with a long name was even shown as an application. This is Haiku ticket 18025.

**What changed.**

- On these disks Tracker takes the kind from the name of the file, and makes thumbnails for pictures.
- The FAT driver marks only files without an extension as executable. It looked at the extension only when the short name had a space left.

**Limits.** After you give a file another extension, the new kind shows when you open the folder again. Thumbnails were tried on FAT, not on NTFS.

**Tested.** Built and run in QEMU (AMD64). On a FAT card a text file shows as "Text file", and a PNG with a short and one with a long name both show their thumbnail. A folder with 1500 text files opens at once.

## 2027-01-02 - SD cards - a card that does not answer no longer blocks (#3542)

**Problem.** The driver for SD card readers waited without a limit for the card, added the same waiter twice to a list, and ignored several errors of the controller. A bad card, or one that was pulled out, could stop the computer or keep a program waiting for ever. These are Haiku tickets 19449 and 19869, and 19081 for one of the panics.

**What changed.**

- Every wait has a limit: 10 seconds, and 5 minutes for erasing.
- All errors of the controller are looked at, and it is reset after one.
- After a transfer that fails, the card is told to stop.
- When the card is pulled out, everything that waits for it ends at once.
- A controller that is still busy gets a reset. This was a panic.
- The driver no longer writes a log line for every read and write.

**Limits.** Not run on a real card reader. On a reader without interrupts for a card that is removed, a program can still wait 10 seconds. Two independent reviews of the code were done and their findings are fixed. The last two changes, the reset and the quiet log, were compiled but came after the test run.

**Tested.** Built and run in QEMU (AMD64). An SD card shows up, a 40 MB file is written and read back with the same checksum. The card is pulled out four times while it is being written: each time the copy ends, and the next card shows up.

## 2027-01-02 - MediaPlayer - turning off "always on top" keeps one workspace (#6830)

**Problem.** "Always on top" shows the MediaPlayer window in every workspace. When you turned it off again, the window stayed in all of them.

**What changed.** The window goes back to the workspace you are in.

**Tested.** Built and run in QEMU (AMD64). With Workspaces open, Alt+A shows the window in all four workspaces and a second Alt+A leaves it in the first one only. `hey` reports the same.

## 2027-01-02 - Network - a program that stops watching no longer hangs (#3348)

**Problem.** The kernel module that reports network changes was unloaded as soon as the last program stopped listening. If a change was being reported in that moment, the two waited for each other and the network stood still. This is Haiku ticket 18991.

**What changed.** The module stays loaded once it has been used.

**Limits.** The hang itself was never seen here; it was found by reading the code.

**Tested.** Built and run in QEMU (AMD64). A test program starts and stops listening 2000 times as the only listener: no errors, and the slowest round takes 37 microseconds.

## 2027-01-02 - Kernel - all tracing options build again (#2712)

**Problem.** Several of the kernel's tracing options, which developers switch on to find a fault, no longer compiled. This is Haiku ticket 17364. Ticket 18904 is about the same.

**What changed.** Every option in `tracing_config.h` compiles again. Nothing changes as long as tracing is off, which is how R5 is built.

**Limits.** The kernel was not started with the options on.

**Tested.** Compiled the kernel, BFS, the network stack, TCP and ATA with every tracing option switched on: no errors and no warnings. The normal build runs in QEMU (AMD64).

## 2027-01-02 - Tracker - a locked file shows up as soon as it is free (#3290)

**Problem.** A file that a program had locked when Tracker first looked at it did not show in the folder, also not after the program was done. You had to open the folder again. This is Haiku ticket 18824.

**What changed.** Tracker tries these files again until they are free.

**Tested.** Built and run in QEMU (AMD64). A test program makes a file in the Desktop folder and locks it for 8 seconds while the folder is open. The file appears after that, without opening the folder again.

## 2027-01-02 - Workspaces - dragging a window past the edge is safe (#6824)

**Problem.** When you dragged a small window in Workspaces past the edge of the picture, app_server used the number -1 for the workspace. With a second screen on the left or above, the small windows were also in the wrong place.

**What changed.** Outside the picture the window stays where it is. The place of the first screen is taken into account.

**Tested.** Built and run in QEMU (AMD64). Dragging a small window out of the picture and back moves it only inside the picture, also to another workspace. With a second screen on the left, the small windows are in the same place as the real ones.

## 2027-01-02 - Interface Kit - BWindowStack gives the right answers (#2226)

**Problem.** A program that stacks windows with `BWindowStack` got wrong answers after one mistake, such as removing a window that is not in the stack. Each later call then read the answer of the one before. A test program got a count of 5908 and hung, and by leaving its answers unread it stopped the whole desktop. This is Haiku ticket 16004.

**What changed.** `BWindowStack` returns the error that the server gives, and the server no longer sends an answer that nobody waits for.

**Limits.** A program that never reads its answers can still make app_server wait. That is an older weakness and not part of this change. `CountWindows()` of a window that has just left its stack gives -1, as before.

**Tested.** Built and run in QEMU (AMD64). A test program makes right and wrong calls and repeats them 300 times. All counts are right, each wrong call gets an error, and the program ends. Stacking windows by hand and changing tabs works as before.

## 2027-01-02 - Tracker - a search is named in your own date and time format (#3172)

**Problem.** A search in Tracker gets the date and time in its name, always as "Jan 02, 01:21:58 PM", whatever you chose in Locale. This is Haiku ticket 18543.

**What changed.** The name uses your own date and time format from Locale. It also has the year now.

**Limits.** Searches that were saved earlier keep their name.

**Tested.** Built and run in QEMU (AMD64). A search for "locked" opens as "Name = locked - Jan 2, 2027, 1:21:58 PM" and is saved under that name. Only English was tried. A slash in the date of another language becomes an underscore in the file name, as Tracker already did.

## 2027-01-02 - app_server - a computer without a screen starts (#3003)

**Problem.** On a computer without a graphics card or screen app_server found no output, stopped and was started again, without end. Every program that needs the desktop ended up in the debugger. This is Haiku ticket 18165.

**What changed.** app_server tries the graphics card a few more times. If there is still nothing, it makes a desktop of 1280 by 800 that exists only in memory. The computer then starts as usual, so you can use it over the network.

**Limits.** A screen that is connected later is not picked up before the next start. There is no way yet to see this desktop from another computer.

**Tested.** Built and run in QEMU (AMD64). A start without a graphics card: app_server, Tracker, Deskbar and all servers run and no program ends up in the debugger. Before, app_server restarted without end. A start with a screen is the same as before.

## 2027-01-02 - pidof - works for everybody (#6823)

**Problem.** `pidof registrar` ended with "Operation not allowed" for a normal user. It looked for the name in a list of the program's files, which only an administrator may read.

**What changed.** It uses the name that the system gives for every program.

**Tested.** Built and run in QEMU (AMD64). `pidof` gives the right number for app_server and Tracker, as root and as a normal user, and nothing for a name that does not exist.

## 2027-01-02 - app_server - changing the window frame no longer crashes (#2423)

**Problem.** Changing the window frame could stop app_server, and with it the desktop. A window that is just being opened or closed at that moment still used the old frame, whose code was already gone. This is Haiku ticket 16508.

**What changed.** The code of a window frame stays loaded until the computer stops. There are only a few, and each is loaded once, also when its path is written in another way.

**Limits.** A window that opens at the very moment of the change can keep the old frame until the next change.

**Tested.** Built and run in QEMU (AMD64). A test opens and closes windows while the frame changes 550 times between five frames. Before, app_server crashed within seconds. Now it keeps running, and a window opened after that has the right frame.

## 2027-01-02 - Services - a later setting of a variable counts (#2709)

**Problem.** A service can set an environment variable that a script of the system sets too, such as `PATH`. The program then got the variable twice and used the first one, so the setting of the service did nothing. This is Haiku ticket 17360.

**What changed.** `launch_daemon` replaces the earlier value. The values of the scripts come first, then those of the service itself.

**Tested.** Built and run in QEMU (AMD64). A test service runs `SetupEnvironment` and sets its own `PATH` and one new variable. Its program sees `PATH` once, with the value of the service, the new variable with its space, and the language settings from the script.

## 2027-01-02 - Kernel - a different interrupt number no longer stops the start (#3256)

**Problem.** The kernel works out the interrupt of a PCI device from ACPI. When the firmware had noted another number for it, the kernel stopped with "calculated irq routing doesn't match bios". UEFI firmware may leave any number there. This is Haiku ticket 18754.

**What changed.** The kernel writes both numbers to the log, uses the one from ACPI and goes on.

**Limits.** QEMU does not have such firmware, so this path itself was not seen running.

**Tested.** Built and run in QEMU (AMD64). The start is the same as before, and disks, network, sound and USB get their interrupts.

## 2027-01-02 - Sound - a screen on HDMI or DisplayPort can play sound, on Intel (#4665, #6461)

**Problem.** A screen with speakers stayed silent. Intel's own graphics driver offers its part for sound, but nothing in R5 asked for it, and R5's HD Audio driver did not do the steps that HDMI needs.

**What changed.**

- Each screen that takes sound is an output of its own in Media, with the screen's name, while it is plugged in. "HD Audio" stays the default. Both can play at the same time.
- A small kernel module, `generic/display_audio`, connects a graphics driver and the HD Audio driver. It knows no maker, so AMD's driver can use it later. `i915` uses it now.
- The HD Audio driver sends Intel's codec what it needs at each start: format, channel order, infoframe and stream, in the order of Intel's manual. A cable that comes out while it plays stops the sound and frees the program that waits.
- Two streams that started at the same moment could turn off each other's interrupt. A codec that was found before the setup failed stayed in memory. Both are fixed.
- The syslog says what the codec showed and which pin, converter and stream a screen got (`docs/HDMI-AUDIO.md`).

**Limits.** Stereo, at 44.1 or 48 kHz. No sound yet for a screen on a dock or a DisplayPort hub (#6796), and none on AMD. With two screens with sound on Intel graphics from Tiger Lake on, the sound can come from the other one; the log then says that it is a guess. An update of the HD Audio driver counts from the next start.

**Tested.** On a PC, without hardware: `scripts/test-hda-screens.sh` (what a screen says about its sound, channel order, infoframe, screens that come and go while they play, and the module with several threads) and `CORE=i915_screen scripts/test-linux-i915.sh` with a made-up card. The drivers compile and link for R5. Nobody has heard it on a real screen yet, and no image was started with it.

## 2027-01-02 - Graphics - small repairs after a review (#6805)

**Problem.** A review of the graphics code found some small faults. All were found by reading.

**What changed.**

- `intel_extreme` looks at every call whether the buffer is large enough and belongs to the program, as `radeon_hd` does. Before, a program could let the driver write to an address in the kernel.
- A program can only give back graphics memory of `intel_extreme` that it asked for itself. Root can give back that of every program, and nobody can give back what the driver for rendering has.
- A program that uses a `BGPUDevice` without a device gets `NULL`, `false` or 0 from it, and does not crash. `InitCheck()` says why there is no device.
- `BVulkanView` waits for its thread again when a signal interrupts that.
- The computer does not go to sleep while the driver of the card maker reads a sensor. Before, it could begin in the middle of it.
- app_server looks up the window of a program in one place, not in seven. No functional change.

**Left as it is.** Three lines over 100 columns in `r5_gpu_core.cpp`, because no card uses that file any more, and the long functions.

**One test repaired.** A part of `scripts/test-linux-layer.sh` counted on a thread that starts within 10 ms. On a busy PC it could start later, and then the test stood still. It waits for that thread now. The layer did not change.

**Tested.** `scripts/test-r5-shell.cpp` has a new part for the sensors, and `scripts/test-intel-share.cpp` one for the memory and the buffers of `intel_extreme`. The host tests, the test of the layer and a compile of the drivers, app_server and the Graphics Kit pass. Not run in an image or on a card.

## 2027-01-02 - Graphics - one program can no longer hold up the desktop (#6803)

**Problem.** A review of the graphics code found four places without a limit for one program. All were found by reading.

- The drivers of the card makers have places for 64 jobs. Programs whose jobs wait for something that never comes could take all of them, and then app_server waited up to 15 seconds for a place and could be refused.
- Followed through to the compositor: the refusal (`B_BUSY`) reaches Mesa as an error of the submit. RADV and ANV both make a lost device of it, and Mesa keeps a lost device lost. So the compositor starts again once, and after a second time the desktop is rendered by the processor.
- A program whose jobs hang the GPU again and again always got a new context. The count that Intel's driver keeps itself is set to zero, because R5's part should decide, and that did not count.
- One program could take all 128 places for shared window images in app_server.
- The driver kept a small record for every child that used a file of its parent, until that file closed.

**What changed.**

- app_server has 16 places for jobs that no program can take. Ring 0 has 64 for programs, and each other ring 16 of its own. One program may have 32 jobs waiting on a ring.
- After three hangs, each within two minutes of the one before, a program gets no new context until two minutes have passed. app_server is left out, because it has its own steps after a hang.
- One program can share 64 window images at the same time. A window above that is copied, as on a computer without zero-copy.
- A child that has ended is forgotten when the next one comes.

**Chosen.** The review suggested that the compositor treats "busy" as a late frame. That cannot work: Mesa refuses everything on that device afterwards. So the kernel keeps places free instead.

**Limits.** Two programs with such waiting jobs can still keep other programs waiting for up to 15 seconds, but not the desktop. R5's own part for AMD in `radeon_hd` did not change: no card uses it any more.

**Tested.** `scripts/test-r5-shell.cpp` has new parts for the places, the hangs and the children, and passes with the address and undefined sanitizers. The host tests and a compile of the drivers and app_server pass. `scripts/test-linux-layer.sh` stood still twice on a busy PC, in a part that counts on a thread that starts within 10 ms; #6805 repairs that test. Not run in an image or on a card.

## 2027-01-02 - Appsolutely - pictures without a tab, and a banner in the colours of the app

**Problem.** The store was to show only what a program draws (L10, 20 Dec 2026), but 27 of the 30 pictures of R5's own apps had a tab, and most also a piece of the desktop. A card showed the top of the window: for a game that was the score and an empty strip of its board.

**What changed.**

- The 27 pictures are cut to the content of the window. TowerUp's picture also lost the window that lay over the game. Godot's two pictures and that of ClipUp had no tab and are the same files.
- `apps.json` names the piece that a card shows ("card"). A game shows its whole board, and the colours of its window go on beside it. The cards on Discover, "More like this", search and the categories show the same piece. The app's page shows the whole content.
- The banner has a blurred and turned piece of the app as its background, and the piece itself on it with a soft shadow. Coloured parts count more than white and gray, so a pale program gets colours too. It is made on the processor, in about 5 ms for each app on the build computer.
- `libr5ui.so`: new `r5_draw_picture_whole()` and `BActionCard::SetPictureWhole()`.
- `appsolutely-pages.py` named a picture online after its place in the list and not after its file. A changed picture kept its name, and a store that had the old one went on showing that. It now takes the name of the file.

**Limits.** Apps of HaikuPorts keep their own pictures, also those with a tab, and fill the card from the top; their banner does get the background. An almost white program with only a little colour, such as Mr. Peeps, keeps an almost white banner. In the dark look the pictures stay light, because they were made in the light look. The pictures online change only after the owner's yes; the cards and the banner need a new version of R5.

**Tested.** The changed files and the classes made from the JSON schema compile with R5's compiler, without warnings. `StoreBackdrop.cpp` ran on the build computer with the pictures of six apps, two of them also in the dark look, with the address and undefined behaviour checks on. The result looks like the mockup. `appsolutely-pages.py` builds the data, with stand-ins for the packages and icons. None of this has run in R5 yet. That the store of today skips the new fields was only read in the code.

## 2027-01-02 - app_server - a hanging program no longer delays the others (#4009)

**Problem.** app_server collects some messages for programs and sends them a moment later, for example when the colors of the system change. One program that hangs could hold up these messages for all the others, and some came too late or not at all. This is Haiku ticket 20406.

**What changed.** app_server waits a very short time for a program that does not take its messages, goes on with the others and tries again later. The list of waiting messages is sorted the right way, so the earliest one goes first, and no program in the list is skipped.

**Tested.** Built and run in QEMU (AMD64). StyledEdit was stopped with `kill -STOP`, and the theme was switched between light and dark five times. All other programs followed within two seconds; StyledEdit kept the old colors. It was not measured whether the message queue of StyledEdit was full.

## 2027-01-02 - Keymap - changing a key keeps the other keys as they are (#3997)

**Problem.** Changing one key in Keymap preferences could change or damage others, because several keys can share the same text. This is Haiku ticket 20381.

**What changed.** A key that shares its text gets its own first. Keys without text and damaged keymap files are handled.

**Tested.** Built and run in QEMU (AMD64). In Settings, Keyboard, Q and E were swapped by dragging. Only those two changed, with and without Shift; the other letters, the digits and the signs that were typed came out right. Revert put the layout back. A damaged keymap file was not tried.

## 2027-01-02 - TextSearch - results are no longer mixed up (#2372)

**Problem.** TextSearch runs several searches at once. Their output came through in pieces, so now and then half a line of one file ended up in the line of another, and names or text in the list were wrong. This is Haiku ticket 16360.

**What changed.** Every search now hands over whole lines, and the file name is separated in a way that also works for a name with a colon. Very long lines are cut off in the list.

**Tested.** Built and run in QEMU (AMD64). Several searches at once write 90000 lines. The old way damaged between 27 and 43 of them per run, the new way none. In TextSearch itself, 1200 hits in three files with a colon in the name are listed under the right file.

## 2027-01-02 - Disks - asking for the geometry works for older programs (#3823)

**Problem.** A program that asks a disk for its geometry without saying how large its buffer is got the answer "fine" and an empty buffer. Older programs and ports do that. This is Haiku ticket 20064.

**What changed.** Without a length the driver fills in the fields that the structure always had. With a length it fills in what fits, as before.

**Tested.** Built and run in QEMU (AMD64). A test program asks two disks with no length, the full length and 4 bytes. Before, the call without a length left the buffer untouched. Now it has the real values, and the part behind the old fields is left alone.

## 2027-01-02 - UDF - a damaged disc no longer stops the computer (#2395)

**Problem.** The UDF driver trusted what a disc says about itself. A damaged disc could make it read outside its memory, go around in circles, or stop the computer in the kernel debugger. This is Haiku ticket 16429, "crash in calculate_crc".

**What changed.** The driver checks lengths, block sizes and partition numbers before it uses them. A list of blocks that points back to itself ends with an error. File data goes to a program with the calls that are meant for a program's memory.

**Limits.** A file whose list of blocks is very long but does not loop is still followed to its end.

**Tested.** Built and run in QEMU (AMD64). A disc image with normal, scattered and damaged files: the good files have the right checksum and the damaged ones give an error. Then 1234 copies of that image, each with random damage, 1131 of which could be mounted and read. The computer stayed up. Before the last repair the same run stopped it.

## 2027-01-02 - Text fields - pasting over a selection goes in the right place (#3551)

**Problem.** When a program had selected text by itself and somebody pasted over it, the new text could land in another place. With "two" selected in "one two" the result was "XYZone " instead of "one XYZ". This is Haiku ticket 19470.

**What changed.** `BTextView::Delete()` puts the cursor where the selected text was before it removes that text.

**Tested.** Built and run in QEMU (AMD64). A test program does the example above with a real `BTextView`. The build before gave "XYZone ", this one gives "one XYZ". The cursor ends behind the pasted text, also when pasting at the end.

## 2027-01-02 - MediaPlayer - says why a web address does not open (#3321)

**Problem.** A web address that does not exist gave a message about a missing decoder. An address that leads to something other than media left the connection open. This is Haiku ticket 18911.

**What changed.** The Media Kit passes on the real error, such as "No such file or directory" for a page that is not there, and MediaPlayer shows it. An address that holds no media is closed again.

**Tested.** Built and run in QEMU (AMD64). An address that does not exist gives "No such file or directory". A text file of 1 MB gives the message that there is no decoder for it, and MediaPlayer stays usable. A video of ten minutes plays from a web address in the same session.

## 2027-01-02 - Kernel - start messages on the screen no longer wait for a key (#377)

**Problem.** With "Enable on screen debug output" on, the start stopped after every page until somebody pressed a key. A USB keyboard does not work that early, so a computer without another keyboard never got past the first page. This is Haiku ticket 5087.

**What changed.** The first page waits 15 seconds for a key, the next ones 3, and then the start goes on by itself. After a key was pressed a page stays for a minute. The keys still work where the keyboard does: a key for the next page, S to skip the output, P to turn the pages off.

**Limits.** The kernel debugger itself still waits for a key, as it should.

**Tested.** Built and run in QEMU (AMD64). Started with `debug_screen true` and without pressing a key. Every page goes on by itself and the start reaches the desktop.

## 2027-01-02 - Mouse pointer - keeps its shape when a notification opens (#2763)

**Problem.** With the pointer over text, it turned from a text cursor back into a hand as soon as a window opened anywhere on the screen, such as a notification. This is Haiku ticket 17495.

**What changed.** app_server tells a new window that the mouse is over it only when that is so. Before, it told every new window, and that reset the pointer.

**Tested.** Built and run in QEMU (AMD64). The pointer stands still over the text in StyledEdit while a notification opens in the corner. In the build before, it turned into a hand. Now it stays a text cursor.

## 2027-01-02 - Packages - mounting a package folder no longer stops a service (#2154)

**Problem.** When somebody mounted a packagefs volume of their own, `package_daemon` crashed. It looks for the system or home folder a new volume belongs to, finds none for such a volume, and used the result anyway. This is Haiku ticket 15805.

**What changed.** `package_daemon` leaves a volume alone that it does not manage.

**Tested.** Built and run in QEMU (AMD64). `mount -t packagefs -p "type custom"` on a folder with one package. In the build before, `package_daemon` crashed. Now the folder is mounted and `package_daemon` runs on.

## 2027-01-02 - app_server - asking about a window that is still opening is safe (#2536)

**Problem.** A program that asks for the details of a window, as Deskbar and `get_window_info()` do, could reach app_server just before the window itself existed. app_server then used a window that was not there yet. This is Haiku ticket 16845.

**What changed.** app_server answers "no such window" until the window is ready, and also when it could not be made.

**Limits.** The crash did not happen in the test on the build before the change either, so the cause comes from reading the code.

**Tested.** Built and run in QEMU (AMD64). A test program opens and closes windows for 20 seconds while other threads ask for window details, 28560 times. app_server kept running.

## 2027-01-02 - Kernel - shared memory cannot shrink under another program (#6802)

**Problem.** A program could make a shared memory area smaller while another program still had it open. The pages were freed, and the next time the other program touched them it crashed. The graphics review of 2 January found this in `vm_resize_area()`; the kernel's own areas were already protected.

**What changed.** `resize_area()` gives `B_NOT_ALLOWED` when another program maps the same memory, or when a forked child still reads it. Growing is allowed as before, and so is shrinking memory that one program has for itself.

**Tested.** Built and run in QEMU (AMD64). A test program shares an area with a second program and shrinks it. Before the change the shrink worked and the second program crashed. Now it gets "Operation not allowed", the second program reads its memory without trouble, growing still works, and an area that is not shared still shrinks.

## 2027-01-02 - HDR - the switch is in Settings, Display by default

**Problem.** HDR for the desktop could only be turned on after a line in a settings file.

**What changed.** On a screen and a graphics card that can show HDR, Settings, Display has the check box "On" in the row HDR. HDR itself stays off until somebody turns it on, with the lock and the question whether to keep the picture. `gpu_hdr_desktop false` in the settings of the graphics driver hides the check box. The owner chose this on 2 January; the plan was to wait until films in HDR work.

**Limits.** Films and games do not get brighter light yet (step H4), and HDR uses more power. It ran on one computer, with AMD graphics and its built-in screen. It has not been on a screen with Intel graphics or on an HDR screen on a cable.

**Tested.** It compiles, and an image with it starts in QEMU, which has no HDR screen. The switch itself ran on a computer with AMD graphics before, with the line in the settings file that is no longer needed.

## 2027-01-02 - Sleep - the touchpad, special keys and temperature sensor of an Intel laptop sleep and wake (#4669)

**Problem.** On the Intel test laptop three drivers still refused the sleep, once Intel's own graphics driver could do it: the I2C controller of the touchpad (`pch_i2c`), the special keys (`acpi_thinkpad`) and the temperature of the chipset (`pch_thermal`). The touchpad driver (`i2c_hid`) could not sleep either, and the check did not notice: it did not count a device on an I2C bus as hardware. The touchpad would have stayed silent after the wake.

**What changed.**

- All five drivers have a suspend and a resume hook, `i2c_elan` too. What each one does is in `docs/POWER.md`, section 6.
- The check counts a device on an I2C bus. A driver on it without hooks keeps the computer awake, with its name. That now goes for the speaker amplifier `cs35l41` on I2C as well.
- A touchpad or touch screen is set up by the first program that reads it, so a slow one does not hold the whole computer.
- An AMD I2C controller that is found through ACPI is switched off for the sleep (`_PS3`) and on after it.
- Intel's I2C controllers that are found through ACPI (Haswell to Braswell, Bay Trail, Cherry Trail) still keep the computer awake, with the name of the driver. Their private registers are not put back, and some share their bus with the P-Unit.
- A touchpad that stays dead after the wake is tried five times. The driver pauses between reads, and a signal ends the pause.

**Three bugs found on the way.**

- `pch_thermal` looked at an old value after it switched the sensor on. A sensor that the firmware had left off always failed.
- A touchpad that no longer answered, or whose ready line stayed on, kept `input_server` in a loop in the kernel without a pause, and filled the syslog. That did not need a sleep. The review found it.
- `i2c_hid` packed a report that it sends into the buffer for input reports. Another thread can be reading into that, and a large report did not fit.

**The firmware's memory and power resources (#5940).** Nothing was open for this laptop: both were built in December, and its firmware is newer than 2012, which Linux leaves alone too.

**Limits.** Sleep stays off by default, and R5 from a USB disk does not sleep (#5941). There is no recording of what Linux writes to the I2C controller and the touchpad around a sleep. The order comes from the registers R5 writes at its own start and from the HID over I2C specification. `docs/design/SLEEP-INTEL-CARD.md` says what to record when the touchpad does not come back. A touchpad on I2C does not wake the computer. On AMD the settings of the pad for the ready line are not kept.

**Tested.** On a host: the new `scripts/test-i2c-sleep.sh` runs the real code of the controller on played registers, and of the touchpad on a played device (also one that refuses, needs a reset, answers late, or stays dead). `scripts/test-sleep-order.sh` has the tree of such a laptop. Both pass. The changed drivers compile with the cross compiler. **Not tested:** no build, not in QEMU, not on a computer.

## 2027-01-02 - Problem Reports - see why an app stopped (build 10141)

**Problem.** When an app stopped, a window said "Oh no!" with a list of choices for programmers, and a report landed on the Desktop only if you asked for one. Nothing showed them together, or said what to do with them.

**What changed.**

- **The window after a crash** says which app stopped, and has the buttons Show report, Close and Open again. Debug and Write core file are two small links in it. R5 saves a report by itself; that can be turned off.
- **Problem Reports** is a new app that lists the reports with what happened, where and in which build. Reports go away after 30 days, or what you choose.
- **A report** shows names of people, folders, networks and addresses replaced, in yellow. "Report a problem..." copies it and opens a new issue for R5 in the browser. R5 sends nothing.
- **The text debugger on the whole screen stays** for a crash of `app_server`, `input_server` or `registrar`. `debug_server` first tries, for three seconds at most, to save a short report.
- **After a kernel panic** the next start makes a report from the log that the kernel kept, when the memory still had it.

**Limits.** A name that a program writes in the log itself can stay in a report, so read it before you share it. A program of the system gets a short report, with the stack and the log. After the power was off there is no report of a panic. The Dutch, German and French texts were not read by a native speaker. The first version has no checks of disks or drivers.

**Tested.** In QEMU, with a program that stops on purpose: the window comes, Open again starts it and the list counts two times, Show report opens the report with the folder names replaced, and Report a problem opens R5's page for a new issue in WebPositive, which asks to sign in first. A program of the system and `app_server` each left a short report, and the text debugger on the whole screen still came. Not tried: a report after a kernel panic on a real computer, and the 30 days.

## 2027-01-02 - Screenshot - the right picture with a screen on the left

**Problem.** With a screen to the left of the main one, or above it, the Screenshot window showed parts of both screens through each other, and choosing one screen showed the other or a garbled picture.

**What changed.**

- Screenshot took a picture of the whole desktop with negative coordinates: a screen on the left begins at a negative place. The code that crops the picture or shows it starts at (0, 0). The picture now starts there as well, and the places of the screens, the active window and the pointer are moved with it.
- "Select area" opens over every screen, not over the main one only.
- When the picture can't be taken, the pointer comes back.

`ScreenshotApp.cpp`, `SelectAreaView.cpp` and `Utility` come from Haiku; the first commit has them unchanged.

**Tested.** In QEMU, with a second screen of 1920x1080 to the left of the main one: All screens, Screen 1, Screen 2, Active window and Selected area each show the right picture, also after going back and forth. With one screen the window is as before. The fault was there in the same test before the change. Not tried on a computer with two real screens.

## 2027-01-02 - Menus - an open menu no longer uses the processor

**Problem.** An open menu with keyboard shortcuts in it, such as the one you get with a right click on the desktop, laid itself out and drew itself again about 20 times a second, for as long as it was open. On a laptop the processor went up by 20 percent.

**What changed.** The R5 menu style draws a shortcut in a slightly smaller font. It set that font with `BMenu::SetFont()`, which also throws the layout away, so every draw asked for the next one. It now sets the font of the view only. Tracker's "Copy to" menu had the same fault for the folders in italics, from Haiku; `IconMenuItem.cpp` is now in `distro/desktop`, first unchanged and then with that one line.

**Tested.** In QEMU, with the menu of the desktop open: the thread of that menu in Tracker used 6.7 milliseconds in 4 seconds, which is 0.2 percent of one processor core. Haiku's `top` measured it. The owner saw the 20 percent on a laptop; the repair has not been on that laptop yet.

## 2027-01-02 - MIDI - music plays without installing sounds first (build 10140)

**Problem.** MidiPlayer opened a MIDI file and stayed silent: the image had no sound font, so the software synthesizer had no instruments.

**What changed.** The regular image has HaikuPorts' package `timgmsoundfont` (TimGM6mb, 5.3 MB). The synthesizer looks for that file by itself.

**Licence.** The package says "Public Domain", but Debian and MuseScore give GPL version 2 for the same sounds. R5 follows GPL-2.0-only, in License info, `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`. The owner approved it with that licence.

**Limits.** The minimum image does not have it.

**Tested.** In QEMU, in the full image, with a recording of the sound card: opening a MIDI file played its notes, and the recorded pitches are those of the file. Not tested on a real computer.

## 2027-01-02 - R5Book - Alt+SysRq+D opens the kernel debugger (#2904)

**Problem.** The keys Alt+SysRq+D stop the system and open the kernel debugger, which is how you look at a computer that hangs. That was written down nowhere.

**What changed.** The page Debug flags of the R5Book has a line for it, with the setting that turns the keys off (`emergency_keys`).

**Tested.** The text comes from the keyboard drivers and `debug.cpp`: both the USB and the PS/2 driver pass the key on, and the setting is on by default. The keys were used in QEMU before, for the PS/2 tests in November.

## 2027-01-02 - Game Kit - a sound can be deleted while it plays (#219)

**Problem.** Event sounds and games use the Game Kit. Deleting a sound that played, or had just ended, took away what its thread was still using. A file that could not be opened crashed the program that asked for its volume.

**What changed.**

- A sound waits for its thread before it goes away.
- A file without sound, or no media server, gives an error.
- A short sound that repeats stays inside its own memory. So does a file that holds more than it says.
- A sound slot is free again after an error.

**Tested.** In QEMU with a test program and guarded memory: 30 sounds deleted while they play, 30 deleted right at their end, and a repeated sound of 100 frames. Before, the program crashed at the first step, asking the volume of a file that is not a sound. The other faults were found by reading the code.

## 2027-01-02 - Printing - no black bar over selected text (#6786)

**Problem.** Select text, print it, and there was a black bar over it on paper. The text view that programs share painted the selection and the cursor on the page as on the screen.

**What changed.** While a page is printed, the text view leaves both out. It asks `IsPrinting()`, which was there already.

**Limits.** A program that paints its own selection is not changed. I did not see the cursor on a page; that part comes from reading the code.

**Tested.** In QEMU with "Save as PDF" from StyledEdit, with all text selected. Before: a black rectangle as wide as the text. Now the text is readable, and it is still selected on the screen.

## 2027-01-02 - Save as PDF - the right letters for every font (#6438)

**Problem.** Save a page as PDF with a font that only has bold letters, and the PDF had other letters than the screen. A page names the family first and the style after it. When the family had no style like the one before, the PDF writer kept the old font.

**What changed.** The writer takes the first style of the family in that case, as the screen does. The style of the page comes right after it.

**Limits.** Found while testing an OpenType font for #6438, but it is not about OpenType: any font without a regular style had it. A font in your own folder is not found yet; that is #6784.

**Tested.** In QEMU with Frank Ruehl CLM Bold, a font in OpenType (CFF) format, in StyledEdit. Before, the PDF had Manrope Bold. Now the PDF has the same letters as the screen.

## 2027-01-02 - What's new: build 10139

- **What changed:** What's new has a section for build 10139: mail rules (#6731), folders that open while you drag (#6743), the side buttons of the mouse (#6758), mail links (#6774) and the cookie manager (#6750) in WebPositive, and playlists with a missing file (#6756). `distro/BUILD` is 10139.

## 2027-01-02 - Network - secure connections end as they should (#3799)

**Problem.** When a server was done and closed a secure connection, R5 gave "I/O error" in place of the end of the data. A page over https without a length could fail that way. A connection that broke off gave "Operation not allowed". And a server that took the call but then said nothing kept a program waiting forever, whatever time limit it had set.

**What changed.**

- `BSecureSocket::Read()` gives 0 when the other side is done, as `BSocket` does.
- A connection that breaks off gives "Connection reset by peer". It stays an error, so a cut-off page is not taken for a whole one.
- The time limit of `Connect()` also counts while the two sides agree on the encryption.
- The list of errors of OpenSSL is emptied before each call, as OpenSSL asks. An error of another connection in the same thread cannot be taken for a new one.
- The error is read before the socket closes, which can change it.

**Limits.** The mix-up between two connections did not show in the test, before or after.

**Tested.** In QEMU, against a server that misbehaves on purpose, before and after this change. Closed properly after 1000 bytes: first "I/O error", now 0. Broken off: first "Operation not allowed", now "Connection reset by peer". A server that says nothing, with a limit of 3 seconds: first no answer after 25 seconds, now "Operation timed out" after 3.0 seconds. An unknown certificate is refused, before and after.

## 2027-01-02 - hid_decode - can be built again (#3575)

**Problem.** `hid_decode` shows what the description of a mouse, keyboard or joystick means. It could not be built: the files it needs had moved to another folder, and one of them asked for a part of the driver.

**What changed.**

- It takes the files from `hid_shared`.
- The part of the driver is left out, as the file already does for the rest.

**Limits.** The tool is not in the image. Build it with `jam hid_decode`.

**Tested.** `jam hid_decode` builds it. In QEMU it reads the description of a mouse with three buttons: one report of 3 bytes with 6 items, the buttons 1, 2 and 3 among them.

## 2027-01-02 - ActivityMonitor - the real speed of the processor (#3927)

**Problem.** The speed of a processor came out far too low when nobody had asked for it for a while: the calculation no longer fitted in 64 bits. At 4200 MHz it gives 1520 after three seconds of work and 47 after a minute. In a virtual machine where the counters stand still, it was 0.

**What changed.**

- The calculation fits, however long ago the last question was.
- When the counters stand still, R5 gives the normal speed of the processor.

**Limits.** QEMU on this computer does not pass on the two counters this is about, so the new code was not run with counters that move. That needs a real computer.

**Tested.** The old and the new calculation side by side, with the numbers of 0.01 seconds up to 10 hours: the new one gives 4200 MHz every time. R5 with this change starts in QEMU, and `sysinfo` gives the same speed as before, at rest and after 15 seconds of work.

## 2027-01-02 - Boot - the log names processors that are not used (#80)

**Problem.** R5 uses 64 processors at most. When a computer has more, the boot loader left the rest out without a word. With x2APIC on, the loader for UEFI didn't stop at 64 at all, and wrote past the end of its table.

**What changed.**

- The log has a line for each processor that is not used, with its number and the reason.
- The UEFI loader stops at 64 with x2APIC too.

**Limits.** Entries that the firmware marks as switched off get no line in the UEFI loader: there can be hundreds of them. I did not test a computer whose firmware has x2APIC on already, so the repaired limit is read and compiled only.

**Tested.** In QEMU with 80 processors, once with BIOS and once with UEFI: 16 lines, for the numbers 64 to 79, and R5 starts with 64. With 4 processors there is no such line.

## 2027-01-02 - pkgman - info shows the version, license and website (#3472)

**Problem.** `pkgman info` showed the name and the description of a package. Which version you have, and who made it, was not there.

**What changed.** Below the description come the versions that are installed and available, each with its repository, and the vendor, packager, license, copyright and website.

**Tested.** In QEMU: `pkgman info wget` shows 1.24.5-2 as installed and available, the license (GNU GPL v3) and the website. `pkgman info haiku` shows the installed version.

## 2027-01-02 - Profiler - readable function names for KCachegrind (#3543)

**Problem.** `profile -v` writes files for KCachegrind. C++ functions were in there under the names that the compiler gives them, such as `_ZN12BApplication8_InitGUIEv`.

**What changed.** The files have the readable names, as the normal output of `profile` already had.

**Tested.** In QEMU: `profile -f -v` on `mimeset` gives a file with 45 lines with a readable C++ name and none with the other kind. I did not open the file in KCachegrind.

## 2027-01-02 - WebPositive - one message when nothing can be reached (#6778)

**Problem.** Start WebPositive without a network and every tab that it opens showed an error window of its own. Reload did nothing on a page that had never arrived.

**What changed.**

- While one message is open, the other tabs do not add theirs. They keep their address.
- Reload tries the address of such a page again.
- The message names the address that did not open.

**Tested.** In QEMU: three addresses on a server that doesn't answer give one message, and each tab shows its own address. After the server came up, Reload in the second tab shows the page.

## 2027-01-02 - ShowImage - a clean background beside the picture (#4030)

**Problem.** ShowImage has a thin frame along the edge of its gray background. When you scrolled a picture that leaves some background free, that frame moved along and left lines behind. The background was also gray one time and black the next: nothing gave that setting a start value.

**What changed.**

- After scrolling, the background beside the picture is filled again.
- The background is gray, unless you watch a full screen slide show.

**Limits.** The lines come from reading the code. I did not see them in the old version, which had the black background at that moment.

**Tested.** In QEMU: a picture at 89 percent, scrolled up, down and back, with a clean gray background on both sides. Opened twice in a row, the background is gray both times. In the older version it was black the second time.

## 2027-01-02 - Terminal - does not freeze on a lot of odd output (#378)

**Problem.** `cat /dev/urandom` froze Terminal for good. Some control codes ask Terminal a question, and it wrote the answer while holding everything else. When the program does not read, or a lot of text comes in, that write waits for room that only Terminal itself can make.

While testing I found a second fault: `reset` made room for 8 tab stops instead of the width of the window, so later tabs used memory that is not Terminal's.

**What changed.**

- Answers go through a thread of their own. When more than 4 KB waits, new answers are dropped.
- `reset` makes room for every column.
- Very large numbers in control codes are cut off, and erasing stays inside the line.

**Tested.** In QEMU, with guarded memory too: random data for half a minute, then a reset and three questions. Every answer is right. Before, Terminal froze within seconds; I looked at the waiting threads with the debugger.

## 2027-01-02 - WebPositive - no extra windows with only the start page (#3700)

**Problem.** WebPositive opens the windows of last time again, also those where you never left the start page.

**What changed.** Such a window stays away when there is another one to open.

**Limits.** A start page that sends you on to another address is not recognized.

**Tested.** In QEMU: two windows, one with only the start page. After a restart only the other one came back. With only the start page, it did come back.

## 2027-01-02 - WebPositive - the close button of a tab (#3251)

**Problem.** The tab also closed when you clicked a few pixels beside the cross. And after closing the last tab, its cross stayed on the screen, because nothing cleared the strip beside the tabs.

**What changed.**

- The cross reacts where you see it.
- The strip beside the tabs gets the color of the window.

**Tested.** In QEMU, before and after: a click beside the cross, a click on it, and the strip after closing the last tab.

## 2027-01-02 - WebPositive - a mail link opens Mail (#3613)

**Problem.** The web engine took a link to `someone@example.com` for the web site example.com and went there.

**What changed.** A mail link opens Mail with the address and the subject filled in, and a phone link goes to the program for it. The page you were on stays.

**Limits.** Links to other kinds of programs are not handed on from a page, as in Aomi.

**Tested.** In QEMU: clicked a mail link with a subject. Mail opens with both, and the page is still there. There is no program for phone links in the image, so I did not try one.

## 2027-01-02 - ShowImage - says what is wrong with a picture (#3504)

**Problem.** A damaged picture gave "General system error". Stepping to a damaged picture in a folder gave no message at all: the window did not know which file the answer was about.

**What changed.** The message names the file and says that it is damaged, or not a picture ShowImage knows. Other errors, such as a missing permission, keep the text of the system.

**Tested.** In QEMU: a file with random bytes opened directly, and the arrow to a damaged PNG next to a good one. Both give the message, and the good picture stays.

## 2027-01-02 - Debugger - the command line version ends properly (#1046)

**Problem.** `Debugger -c` froze when the program you debug came to its end. Enter brought no prompt back: the debugger crashed, because its line editor was already gone. It also crashed in a plain `quit`, letting go of threads after the program's files were cleaned up, and Ctrl+D left it waiting forever.

**What changed.**

- When the program ends, the debugger says so and quits by itself.
- `quit` lets go of the threads while the program is still there.
- Ctrl+D quits and lets the program go on.
- The prompt waits for a key and for the end of the debugger at the same time, and the debugger waits until the prompt has stopped.

**Limits.** Questions that need a choice, such as where a missing file with debug information is, are still not asked on the command line. They are only printed.

**Tested.** In QEMU, before and after, with a program that ends by itself, `quit`, and the end of the input. Also with guarded memory. By hand in Terminal: typing, backspace, the history with arrow up, and Ctrl+D.

## 2027-01-02 - Windows - resize twice without moving the mouse (#2716)

**Problem.** You can resize a window by holding Ctrl and Alt and dragging with the right mouse button. Doing that a second time from the same spot did not know which border was near, so it resized in the wrong direction.

**What changed.** The second drag looks for the nearest border again, like the first one.

**Tested.** In QEMU: dragged the right border, let go, pressed again without moving the mouse, and dragged further. The right border follows both times.

## 2027-01-02 - Interface Kit - a list lets go of the rows it loses (#2127)

**Problem.** Lists with columns kept pointing at rows that were gone. Removing a row left the rows below it selected, and clearing a list kept the focus on a deleted row. DriveSetup does the first: it removes the disk while one of its partitions is selected, and then asks the list for the selection.

**What changed.**

- A row that leaves the list takes the rows below it out of the selection, and out of everything else the list remembers.
- Clearing a list forgets the focus too.
- DriveSetup clears its list in one go, which also frees the partition rows it used to leave behind.

**Limits.** The list code is linked into each program. A program from a package gets this when it is built again.

**Tested.** In QEMU with a test program and guarded memory, before and after. Before, the selected partition stayed selected and its parent was the deleted disk, and the focus stayed after clearing. Now both are empty. I did not delete a real partition.

## 2027-01-02 - Interface Kit - a menu field can go away when used (#348)

**Problem.** A program that replaces a menu field as soon as you choose something in it could stop forever. The field waited for its own helper thread, and that thread waited for the window the field held.

**What changed.** The helper thread looks again every 20 ms whether the field is still in the window, and stops when it is not.

**Tested.** In QEMU with a small program that deletes and makes its menu field at every choice. Before, it hung at the first choice. Now it goes on, twice in a row.

## 2027-01-02 - Terminal - a font without letter widths is safe (#1352)

**Problem.** Terminal takes the width of a column from the letters of the chosen font. With a font that has no width for them it divided by zero, and worked on with a number of columns that makes no sense.

**What changed.** Without a width, Terminal uses half the font size.

**Tested.** It builds, and Terminal works as before in QEMU. I did not see the crash itself: Terminal did not take the font without widths that I made for it. The fault was found by reading the code.

## 2027-01-02 - File types - drop an icon file to use its picture (#3309)

**Problem.** An icon saved by Icon-O-Matic is a file with the picture inside. Dropped on a file type, only the icon that the file itself wears was used, so nothing useful came through.

**What changed.** The File types page and the FileTypes program look inside the dropped file. If it holds an icon, that picture becomes the icon of the type.

**Limits.** Only icons in the vector format (HVIF). Files over 1 MB are not read this way.

**Tested.** In QEMU: an `.hvif` file dragged from the desktop to the icon of a type in Settings, File types. The picture shows at once, in the list too, and is still there after opening another page and coming back.

## 2027-01-02 - MIDI - a sound font you copy is found (#2767)

**Problem.** A sound font in the folder `synth` was only used when the system already knew its file type. A file that was just copied has none yet, so MidiPlayer stayed silent.

**What changed.** The Midi Kit looks inside the file, and skips files that are not a sound font.

**Limits.** The list in the Media settings of Haiku is not changed.

**Tested.** In QEMU: a sound font without a file type, next to a text file, in `~/config/non-packaged/data/synth`. MidiPlayer plays with it.

## 2027-01-02 - Game Kit - a sound can be deleted while it plays (#3085)

**Problem.** Event sounds and games use the Game Kit. Deleting a sound that played, or had just ended, took away what its thread was still using. A file that could not be opened crashed the program that asked for its volume.

**What changed.**

- A sound waits for its thread before it goes away.
- A file without sound, or no media server, gives an error.
- A short sound that repeats stays inside its own memory. So does a file that holds more than it says.
- A sound slot is free again after an error.

**Tested.** In QEMU with a test program and guarded memory: 30 sounds deleted while they play, 30 deleted right at their end, and a repeated sound of 100 frames. Before, the program crashed at the first step, asking the volume of a file that is not a sound. The other faults were found by reading the code.

## 2027-01-02 - Media Kit - BSound plays files to the end (#666)

**Problem.** `BSound` reads a sound file for `BSoundPlayer`. It could write past the buffer it was given, left out the last piece of a file, and gave a wrong length. A sound from memory never ended. Waiting for a sound failed at once.

**What changed.**

- Reads stay inside the buffer, and the last piece is played.
- It only seeks when it has to, which could be heard with compressed files.
- The length comes from the sound and not from the size of the file.
- `WaitForSound()` waits until the sound is done. `StopPlaying()` wakes everyone who waits.
- Sounds that still play are released together with the player.

**Limits.** `BSoundPlayer` still plays one sound at a time.

**Tested.** In QEMU with a test program and guarded memory. A WAV file of 882000 bytes gave 880640 bytes before and all of them now. Waiting for a sound of 453 ms came back after 1 ms with an error before, and after 471 ms without one now. Only WAV files were tried.

## 2027-01-02 - MIDI - stopping a song is safe and quick (#2579)

**Problem.** Closing MidiPlayer while a song played could end in a crash, because the player was deleted while notes still came in. Stopping also took up to 8 seconds: the song was sent far ahead, and Stop waited for all of it.

**What changed.**

- The player waits for its own threads before it goes away, and lets no note in after that.
- A song is sent at most 0.2 seconds ahead. Stop, pause and closing react at once.
- Play in MidiPlayer starts the same song again.

**Limits.** An R5 image has no MIDI sound font. Without one MidiPlayer stays silent.

**Tested.** In QEMU with the `timgmsoundfont` package. Before: opening one song over another and quitting crashed within five tries, and with only part of this change quitting took 8 seconds each time. Now: no crash, and quitting takes less than a second, six times in a row. A test program that deletes a playing song runs clean with guarded memory. This also covers Haiku ticket 1886.

## 2027-01-02 - Packages - closing the problems window is safe (#2486)

**Problem.** The window that asks what to do about a package problem went away when you closed it, while the program behind it still used it. That ends in a crash.

**What changed.**

- Closing the window counts as Cancel, and the window stays until the program is done with it.
- It also shows up again when a second problem follows a canceled one.

**Limits.** The problem was found by reading the code. It was not provoked in an image.

**Tested.** Compiled and in an image that starts normally in QEMU.

## 2027-01-02 - Sound - what a crashed program leaves is cleaned up (#1974)

**Problem.** When a program without a window stopped in the middle of playing, its sound nodes stayed in the media server until the next restart.

**What changed.** The media server now hears from the kernel that a program is gone, and cleans up.

**Tested.** In QEMU: three test programs play sound and are killed. Before, 7 nodes were left. Now it is back to the 4 that were there at the start.

## 2027-01-02 - Mail - every new account gets its own number (#3177)

**Problem.** A mail account is known by a number, and that number was the time in seconds. Two accounts made in the same second got the same one, and then only one of them was used.

**What changed.** A new account takes the next free number. Accounts you already have keep theirs.

**Tested.** In QEMU with a test program that saves four accounts in one second: each has its own number, also when they are read back. Saving the first one again does not change it.

## 2027-01-02 - WebPositive - the wheel scrolls the tab you see (#3403)

**Problem.** After changing tabs with the keyboard, the wheel still went to the tab you left, until the mouse moved.

**What changed.** The wheel goes to the tab that is on screen.

**Tested.** In QEMU with two long pages in two tabs: after Alt+1 and after Alt+2 the wheel scrolls the visible page, without moving the mouse. The page in the other tab stays where it was.

## 2027-01-02 - WebPositive - the side buttons of the mouse go back and forward (#3052)

**Problem.** Many mice have two buttons on the side for the previous and the next page. WebPositive did nothing with them.

**What changed.** The fourth button goes back, the fifth goes forward.

**Limits.** Not tried with a real mouse.

**Tested.** In QEMU with a mouse that has these buttons: back goes to the first page, forward to the second.

## 2027-01-02 - Shortcuts - Alt and the plus key work again (#2677)

**Problem.** On a US keyboard the plus sign is Shift and the equals key. A shortcut with a plus, such as "Zoom in", did not react to Alt, Shift and that key, because R5 sends the character without Shift while Alt is down.

**What changed.** When no shortcut fits the character, the window asks the keymap what the key gives with Shift and looks again.

**Limits.** A shortcut that an application made for Shift itself goes first, as before.

**Tested.** In QEMU with WebPositive: Alt+Shift+= makes the page larger each time. Before it did nothing.

## 2027-01-02 - MediaPlayer - save a playlist with a missing file (#793)

**Problem.** A playlist with a file that is gone, or on a disk that is not mounted, could be opened but not saved again.

**What changed.**

- The list is saved, and the missing file stays in it, so it plays again when the disk is back.
- The list shows the name of such a file.

**Limits.** Lists in text form (M3U) are read by other code, which did not change.

**Tested.** In QEMU: a list with one file, one on a disk that is not there and one that was deleted. Saved under a new name, the new list has all three.

## 2027-01-02 - WebPositive - tabs keep their address without a network (#2818)

**Problem.** WebPositive opens the tabs of last time. Without a network every tab was called "New tab" and had no address, and after closing WebPositive the pages were lost.

**What changed.**

- A tab that cannot load shows the address it was asked for.
- That address is saved, so the page is there again the next time.

**Limits.** Each tab still shows its own error window.

**Tested.** In QEMU with a small web server and four tabs: WebPositive started without the server, closed, and started again with it. The addresses were there, and the four pages came back.

## 2027-01-02 - Applications - a script gets an answer about a hidden window (#2346)

**Problem.** A script that asked an application about a window that was never shown waited for ever. The message went round inside the application.

**What changed.** The application answers at once that this is not possible.

**Tested.** In QEMU with a test program that has a hidden window: three questions got no answer within 3 seconds before. Now each gets its answer in less than a millisecond.

## 2027-01-02 - pkgman - one bad repository no longer stops the rest (#2898)

**Problem.** When one repository could not be reached, `pkgman refresh` and everything that refreshes first stopped there. The other repositories were not looked at.

**What changed.**

- `pkgman refresh` warns about the repository and goes on with the next.
- It still ends with an error, so a script can see that something went wrong.

**Limits.** Appsolutely and Software updates use their own code, which this does not change.

**Tested.** In QEMU with a repository whose address does not exist, next to HaikuPorts and R5 apps: both others are refreshed and the command ends with 1. Without the bad one it ends with 0.

## 2027-01-02 - Programs - a missing LD_PRELOAD library is skipped (#2785)

**Problem.** With a library in `LD_PRELOAD` that is not there, no program started any more, not even `ls`.

**What changed.**

- The loader says that it ignores the library, and starts the program.
- Libraries in the same list that do exist are still loaded.

**Limits.** A library that is found but is damaged is skipped as well. That case was not tried.

**Tested.** In QEMU: with a missing library `/bin/true` ended with a crash before. Now `/bin/echo` prints its text, also with two missing libraries in the list. `libroot_debug.so` still loads.

## 2027-01-02 - ext4 - open volumes with spread descriptors (#5856)

**Problem.** Linux can spread the group descriptors of an ext4 volume over the disk (`meta_bg`), which it does for very large volumes. R5 looked for them in one place.

**What changed.**

- R5 finds the descriptors where Linux puts them, for reading and for writing.
- A volume with a damaged value in its super block is refused. One of those values could make the kernel read outside its memory.
- The test of attribute memory compiles again.

**Limits.** Not tried with a real disk of many terabytes.

**Tested.** 118 tests outside R5 with the real ext4 code pass. Eight of them write to a volume with spread descriptors, after which `e2fsck` finds no fault. With a wrong place on purpose, those eight fail. Two try the damaged values. Reviewed separately.

## 2027-01-02 - WebPositive - the cookie manager shows your cookies (#2992)

**Problem.** The cookie manager was always empty, and said so, while sites did keep cookies.

**What changed.**

- It lists the cookies that WebPositive uses.
- Delete removes them, and the site no longer gets them.

**Limits.** Cookies of an address without a dot, like `localhost`, are not listed.

**Tested.** In QEMU with a small web server: a page sets two cookies, and both are in the window. One is deleted. The next page only gets the other.

## 2027-01-02 - Sound - the volume of each program is kept (#2963)

**Problem.** The mixer remembers the volume of the last 50 programs and lets the oldest go. It measured the age from the start of the computer, so after a restart the newest looked like the oldest.

**What changed.** The age comes from the clock and the calendar.

**Tested.** Found by reading the code. Compiled and in an image. The place for a 51st program was not tried.

## 2027-01-02 - FAT - files with a very long name show up (#3483)

**Problem.** A name on a FAT disk can have 255 characters. In Chinese or Japanese that is up to 765 bytes, and R5 has room for 255. Such a file did not appear in the folder at all.

**What changed.**

- The file is listed with its short DOS name, and opens.
- Listing a folder no longer changes the first letter of a short name that starts with a special Japanese character. The changed letter could reach the disk, where it means "deleted".

**Limits.** On a disk with Japanese short names the file is listed, but it may not open.

**Tested.** In QEMU with a FAT image: two files with 90 and 120 Chinese characters were missing before. Now both are in the list and can be read, like the seven others.

## 2027-01-02 - Pictures - save as AVIF in every format (#2804)

**Problem.** Saving a picture as AVIF only worked with the setting 4:4:4. The other three gave "General system error". The standard quality was low, and every AVIF picture that was opened left some memory behind.

**What changed.**

- 4:2:2, 4:2:0 and gray work too.
- The standard quality is higher.
- "Lossless" really keeps every pixel, and the quality slider is gray then.
- The memory of a picture is given back.

**Tested.** In QEMU with a test program that saves a picture in each format and quality and reads it back: every one of the 20 combinations works. Lossless gives the same pixels. In 4:4:4 the mean difference is below 1 of 255 with the standard quality.

## 2027-01-02 - Translators - the system's own stay with user add-ons off (#2847)

**Problem.** Start R5 with "Disable user add-ons" and programs could not open pictures anymore. The option also skipped the translators of R5 itself.

**What changed.**

- "Disable user add-ons" skips only the translators in your own folders. Safe mode uses only the ones of the system.
- A list of folders that a program gives itself is read right. The last letter of the last folder was lost.

**Limits.** I read the two start options in the code and did not start R5 with them.

**Tested.** Compiled and in an image. In QEMU, pictures are still read and written by the translators in a normal start.

## 2027-01-02 - Mail - one refused message does not hold up the others (#2863)

**Problem.** When the mail server refused a message, for instance for a wrong address, Mail stopped sending. Everything that waited behind it stayed in the queue, at every next try too.

**What changed.** Mail goes on with the next message. It still shows an error for the one that was refused, and keeps that one.

**Limits.** When the connection itself breaks, sending still stops.

**Tested.** In QEMU with a small mail server that refuses one address: with two messages waiting, the first is refused, the second arrives, and the window with the error opens.

## 2027-01-02 - Mail - a saved message opens in Mail (#3022)

**Problem.** A message that you saved as a file, or got from another mail program, opened as plain text. R5 did not see that it is an e-mail.

**What changed.**

- R5 looks at the first lines: one of the usual fields at the start, and a second one further down.
- Files that end with `.eml` are e-mails as well when the text does not tell.

**Limits.** A page that WebPositive saves starts with "From:" too. It stays a page.

**Tested.** In QEMU: seven files were recognized again with `mimeset`. Messages that start with From, To, Return-Path or Received are e-mails, also with HTML in them. A letter that starts with "Dear Ann" stays text, and a saved web page stays HTML. Two of the messages opened in Mail.

## 2027-01-02 - Tracker - a folder opens while you drag a file over it (#3641)

**Problem.** Hold a file over a folder for a moment and its folders should show in a menu, so that you can drop the file deeper down. That menu did not open. Where it did, dropping the file on a folder in it did nothing.

**What changed.**

- The menu opens after a short wait, with the folders in it. Files are gray.
- The file goes to the folder in the menu where you let go. Tracker forgot what you were dragging as soon as the pointer was over the menu.
- The folder on the Desktop is no longer left selected when you go on without choosing.

**Tested.** In QEMU on build 201 of the lead: a text file dragged from the Desktop over Home and dropped on Documents in the menu is in Documents, and no longer on the Desktop. Dragging on without choosing closes the menu, and the file stays where it was.

## 2027-01-02 - ProcessController - no crash when a program stops in its menu (#3244)

**Problem.** The menu of ProcessController shows the threads of a program in a submenu. When that program stopped while its submenu was open, the submenu was deleted under the mouse, and the Deskbar could go down with it.

**What changed.**

- The line of a program that stopped stays until its submenu closes.
- The list of programs no longer reads one place past its end.

**Limits.** I found the cause by reading the code and did not see the crash itself.

**Tested.** In QEMU: the submenu of a program was open when the program stopped. It became empty, the line went away after the mouse moved on, and the menu still worked after that.

## 2027-01-02 - Desktop - a tab in a text is a blank space again (#6729)

**Problem.** A tab in the text of a button or a list showed as a small gray block, for instance in the list of accounts in the E-mail settings. The font has no picture for a tab, and R5 rendered the block for a missing letter.

**What changed.** A letter that is blank by nature stays blank when no font has it: a tab, a line feed or a space without width.

**Limits.** A real letter that no font has still shows the block.

**Tested.** In QEMU with a test window: a tab, a line feed, a thin space and a space without width are blank, and an emoji still shows the block.

## 2027-01-02 - Mail - keep every letter in the mail you send (#3606)

**Problem.** Letters such as the Japanese ones were lost in a message from Mail. The subject went out in a Western European encoding, and the text did not say which encoding it was in. "Encoding" in the settings was empty too. The number that R5 uses for Unicode also means "nothing chosen" in Mail.

**What changed.** Mail uses Unicode (UTF-8) when nothing was chosen.

**Limits.** If you chose another encoding in the settings, it stays.

**Tested.** In QEMU with a small mail server: a message with German, Czech and Japanese letters and a euro sign arrives in UTF-8, in the subject and in the text, and says so. The same message from the older image had lost the Japanese letters.

## 2027-01-02 - Mail - a safe name for every attachment (#6722)

**Problem.** An attachment got its file name from the message as it was written there. A name with folders in it, or a very long one, made Mail open or save the file under another name than you saw, or not at all.

**What changed.**

- Mail uses only the last part of the name, without folders.
- A name that is too long for a file is cut.
- The message shows the same name that the file gets.

**Tested.** In QEMU with two messages: an attachment with a path in its name shows as its last part and opens from the temporary folder, with nothing new on the Desktop. An attachment with a name of hundreds of letters shows a name that fits.

## 2027-01-02 - Icon-O-Matic - the color field reaches pure black (#3116)

**Problem.** Drag to the black corner of the color field and the color was almost black, because the field counted one pixel too many.

**What changed.** The last pixel is the end of the field now.

**Tested.** In QEMU: a drag to the corner and past it gives a swatch of exactly 0, 0, 0.

## 2027-01-02 - Icon-O-Matic - an object keeps its name when you clear it (#3198)

**Problem.** A shape, path or style with an empty name is an empty line in the list, hard to see and hard to choose.

**What changed.** When you leave the name empty, the old name comes back.

**Tested.** In QEMU: clear the name in the properties and press Return, and the old name is there again.

## 2027-01-02 - Icon-O-Matic - Delete removes the chosen transformer (#3199)

**Problem.** Choose a transformer, press Delete, and its name was gone instead of the transformer. The program went to the name field each time you chose one.

**What changed.** Choosing a transformer leaves the keyboard with the list.

**Tested.** In QEMU: Delete and Backspace both remove a chosen Stroke, and undo brings it back.

## 2027-01-02 - Network - secure pages work through a proxy (#3697)

**Problem.** With a proxy in the network settings, http pages worked and https pages did not. R5 looked up the address of the site itself, which a network with a proxy often does not allow, and then asked the proxy for a number instead of a name.

**What changed.**

- R5 connects to the proxy and gives it the name and the port of the site. The certificate is checked against that name.
- The request that goes to the site itself has only its path.

**Limits.** Programs with their own network code, such as Aomi, do not change.

**Tested.** In QEMU with a small proxy on the host and names that only the proxy knows: an http page, an https page and an https page on another port all arrive. The log of the proxy shows the names and the right request.

## 2027-01-02 - PoorMan - answers browsers that send more than 600 bytes (#3578)

**Problem.** PoorMan, the small web server, read a request once, with room for 600 bytes. Browsers send more than that, with cookies and a long name for themselves, and then got no page. Also, a person who is not the system cannot use port 80, so PoorMan did not start for them.

**What changed.**

- PoorMan reads on until the request is complete, up to 64 KiB.
- It uses port 8080 when it may not use port 80, and shows the address with that number.

**Limits.** A request that is larger is refused.

**Tested.** In QEMU, signed in as a normal person: PoorMan starts on port 8080, and `wget` gets the page with a short request, with a header of 3,000 bytes and with one of 30,000 bytes.

## 2027-01-02 - Mail - a reply can use the account the message came to (#3526)

**Problem.** Mail has the setting "Account from mail" for replies. It never worked: Mail read the name of the account as if it was a number, and then took the default account.

**What changed.**

- Mail reads the number of the account, which R5 stores with every message.
- A sent message shows the name of its account.
- A mail rule that answers with a certain account is followed again.

**Limits.** The setting itself does not change: a reply uses the default account until you choose otherwise.

**Tested.** In QEMU with two accounts and the setting on: a reply to a message of the first account is from the first, and a reply to a message of the second is from the second. The rule that chooses an account only compiles.

## 2027-01-02 - Mail - moving an unread message no longer says new mail (#3725)

**Problem.** Dragging an unread message to another folder gave the notice of a new message. The mail service saw the message leave one folder and come into another, and took it for a new one.

**What changed.** The mail service asks for real moves now, and leaves a message alone that it already knew.

**Limits.** A message that goes to another disk is a new file, and is still announced.

**Tested.** In QEMU: a new message is announced once; moving it to another folder and to the Trash says nothing, and the number of new messages stays right when the Trash is emptied.

## 2027-01-02 - Mail - rules for incoming messages work (#3150)

**Problem.** In the E-mail settings you can add a rule: move a message with a certain subject, or set it as read. The rules did nothing. They looked for a field called "Subject" in a place where it has another name, and the message got its place before the rule had its turn.

**What changed.**

- A rule reads the field from the message itself, so every field works, also `List-Id`.
- "spam" is found in the middle of a subject too. `*` and `?` still work, and `REGEX:` does as well.
- The message really goes to the folder of the rule, and keeps its name unless that one is taken there.
- "Set as read" stays set.

**Limits.** The folder must be on the same disk as the mail. The part for IMAP compiles, and was not tried with an IMAP server.

**Tested.** In QEMU with a small POP3 server and four messages: two with "spam" in the subject (one of them encoded) went to `mail/spam`, one from "boss" was set as read, and one stayed new in `mail/in`. The next check did not fetch them again.

## 2027-01-02 - app_server - windows with thousands of parts open fast (#3451)

**Problem.** Every new view in a window made the window server go over all the views that were already there. With 4,000 of them that took 27 seconds.

**What changed.** A new view only takes its own place out of its parent's. The rest is not looked at again.

**Tested.** In QEMU with a test program that adds views to one parent: 1,000 take 8 ms instead of 1 s, 4,000 take 51 ms instead of 27 s, and 8,000 take 206 ms.

## 2027-01-01 - PowerStatus - one message for a low battery, not one every time (#3443)

**Problem.** The message "Battery low" came back again and again. R5 also looks at the time that is left, and that goes up and down with what the computer does.

**What changed.** There is one message for the charge and one for the time. After that it is quiet until the battery charges again. A time that is not known no longer counts as low.

**Tested.** It compiles. It was not tried on a laptop.

## 2027-01-01 - Kernel - the system cannot be unmounted, not even by force (#3696)

**Problem.** `unmount -f /boot/system` took the running system away. After that not even `ls` worked, and R5 could not shut down the normal way.

**What changed.** The kernel answers "busy" for the system, the disk R5 started from and the root, also with force.

**Limits.** A start disk that is pulled out is still handled as before.

**Tested.** In QEMU, as root: `unmount -f /boot/system` and `unmount -f /boot` answer "Device/File/Resource busy", and the computer shuts down as usual. Without this change the system was gone and `ls` no longer worked.

## 2027-01-01 - Headers - netinet/ip6.h can be used on its own (#3350)

**Problem.** A program that includes `netinet/ip6.h` first did not compile: the header uses types from two others without including them.

**What changed.** It includes `netinet/in.h` and `stdint.h`.

**Tested.** A file with only this header compiles as C99, C11 and GNU C11. The other public C headers were tried the same way and were fine.

## 2027-01-01 - ramfs - shows how large it is and how much is used (#3346)

**Problem.** `df` showed 0 bytes in total for a disk in memory, and never any used space. Programs that look at the space before they copy did not trust it.

**What changed.** The size is what its files use plus the memory that is free. Writing, shortening and deleting files changes what is used.

**Limits.** The total goes up and down with the free memory, because ramfs has no size of its own.

**Tested.** In QEMU, on a ramfs disk: `df` shows 1.6 GiB in total and nothing used, 3 MiB used after a file of 3 MB is written, and nothing again after it is deleted.

## 2027-01-01 - Kernel - a debug kernel accepts an address that does not fit (#3853)

**Problem.** When a program asks for memory at a place where the whole area does not fit, a debug build of the kernel stopped on its own check. The address was moved by a random amount in a range that was smaller than nothing.

**What changed.** The kernel only picks a random place when there is room for one. The program gets "no memory" or another place, as it asked.

**Limits.** The normal R5 does not have that check, and did not stop.

**Tested.** It compiles, and in QEMU the test program that asks for such addresses ends without an error. A debug kernel was not built.

## 2027-01-01 - Kernel - a program gets the result of every child it started (#6704)

**Problem.** A program that started many others and only then waited for them did not get all results: of 200 children, `waitpid()` gave 35. After that it said that there were none.

**What changed.**

- The kernel kept at most 32 ended children for a program and then threw the oldest away. That is 4096 now. An entry goes away when the program asks for it, so the limit only matters for a program that never asks.
- A child whose parent is gone belongs to the kernel, and nobody asks for its result. There the limit stays 32.
- After `waitpid()` for one child, the kernel searched its list once more for the same child. It no longer does.

**Limits.** A program that never waits keeps up to 4096 small entries until it ends.

**Tested.** In QEMU: 200 children started, and 200 results.

## 2027-01-01 - Kernel - no branch predictor barrier on bad early microcode (#6581)

**Problem.** In January 2018 Intel brought out microcode with a new barrier against Spectre. On some processors it could restart the computer, and Intel took it back. R5 would use the barrier on a computer that still has that version.

**What changed.** At the start, R5 compares the processor and its microcode with the list that Linux uses, 20 kinds from Sandy Bridge to Coffee Lake, and leaves the barrier off for those versions. A line in the log says so. With newer microcode nothing changes. This was the last open point of the issue.

**Limits.** On such a computer there is less protection against Spectre, until its firmware is updated. A virtual machine does not show the real version, so the check is skipped there.

**Tested.** It compiles, and R5 starts in QEMU as before. The list itself could not be tried: that needs a processor with the bad version. The numbers were compared with `arch/x86/kernel/cpu/intel.c` of Linux 6.12.

## 2027-01-01 - Packages - a missing file no longer spoils the first start (#4007)

**Problem.** At the first start, R5 sets up every installed package. When one package names a settings file that is not in it, that setup never counted as done, and it ran again at every start.

**What changed.** Only the missing file is left out, with a line in the log that names the package. The rest of that package and all other packages are set up, and the first start is finished.

**Limits.** The crash of package_daemon in the Haiku ticket did not happen in R5.

**Tested.** In QEMU, with a package that names a file it does not have. Before: "Failed to prepare 1 first boot packages" and the mark of the first start stayed. Now: the setup is done and the mark is gone.

## 2027-01-01 - Find - says when a file on a bad disk can't be read (#6696)

**Problem.** When a disk gives an error, a file that cannot be read was left out of the results without a word. There were two places: Tracker left out a file that it could not open, and BFS skipped a file during the search.

**What changed.**

- Find shows its note "The search stopped early. Some files may be missing." in both cases. A file that was deleted in the meantime does not count.
- BFS reports at the end of a search that a file could not be read. It still gives every other file.
- Opening a file on a bad spot gives "I/O error" now. BFS said "No such file or directory", which is not true: the file is there, the disk is bad.

**Limits.** Other file systems were not changed.

**Tested.** In QEMU, with a BFS disk of 1,201 files. A read error on the description of one file: the other 1,200 are listed and the note is there; without this change there was no note. A read error in the name index gave the note too, as before.

## 2027-01-01 - Terminal - a typed newline shows when a program asks for it (#3971)

**Problem.** A program in Terminal that sets its own mode did not see a typed Enter on screen. R5's terminal driver left the newline out unless a special setting (`ECHONL`) was on, and Terminal turned that on for everybody. By POSIX it is the other way around: with `ECHO` every character shows, and `ECHONL` is for showing only the newline.

**What changed.**

- The driver follows POSIX for `ECHO` and `ECHONL`.
- Terminal and the text console no longer turn on `ECHONL`. Otherwise the newline would show twice where a program turns `ECHO` off, such as a question for a password.

**Limits.** The text console was only compiled, not tried.

**Tested.** In QEMU, a test program read back what the driver writes for each setting: with echo, without, only the newline, and raw mode. All passed. Terminal itself works as before. An independent review of the code found nothing that has to change.

## 2027-01-01 - Discs - small files and folders on UDF discs open (#3897)

**Problem.** On a UDF disc, a very small file or folder can be kept inside its own description instead of in a block of its own. R5 could not read those: such files gave an error and such folders looked empty.

**What changed.**

- The UDF add-on reads data that is kept in the description, for files and for folders. The lengths come from the disc, so they are checked against the block first.
- A damaged folder gives an error now. Before this, R5 could keep asking for the same entry without an end. A checksum length from the disc that goes past what was read is refused too.

**Limits.** UDF stays read-only. Tried with disk images that our own script made, not with a real disc.

**Tested.** In QEMU, with two test images (the older and the newer kind of description). Files of 0, 19, 1832 and 1872 bytes had the same checksum as on the PC, read at once and in pieces, and a file in a small folder opened too. An image with a damaged folder gave an error and R5 went on. An independent review of the code found the two points about damaged folders.

## 2027-01-01 - Packages - a failed download stops instead of repeating forever (#3506)

**Problem.** A package download that failed with a server error or a broken line was started again at once, without an end. And when a server ignores the request for the rest of a file, the whole file was written after the part that was there, so the checksum never matched.

**What changed.**

- After five attempts in a row that bring nothing new, the download stops with an error. The pause between attempts doubles, from two seconds on. An attempt that did bring new data starts the count again, so a large file over a bad line still arrives.
- An answer like 404 (4xx) stops at once: the same question gets the same answer.
- When the server sends the whole file again, it replaces the part that was there.
- The text of an error page is no longer kept as part of the file.
- A file from an earlier attempt with a wrong checksum is removed, so the next install does not pick it again.

**Limits.** Only HTTP and HTTPS can go on halfway; other addresses start over.

**Tested.** In QEMU, `pkgman install` from a test server on the PC that misbehaves on purpose. All five packages came in and were installed: the line broken halfway, error 500 twice, the whole file sent again after a broken line, and two bad files left from before. The server's log shows the requests that belong to that. An independent review of the code found nothing that has to change.

## 2027-01-01 - pkgman - no question on screen with -y (#3751)

**Problem.** `pkgman install -y` answers every question with yes, but still showed "Continue? [yes/no]" with the answer after it. In a script's log that looks as if somebody typed it.

**What changed.** With `-y` the question is not written. What will change is still listed.

**Tested.** In QEMU, `pkgman install -y` and `pkgman uninstall -y` with five small packages: no question in the output, and the packages were installed.

## 2027-01-01 - Color control - keeps its size when the screen's colors change (#3918)

**Problem.** The color picker in programs got larger each time the number of colors of the screen changed, or when a program saved and restored it. Its size was made larger for the font each time, also when that was done already.

**What changed.** `BColorControl` takes the size of an existing control as it is.

**Limits.** The switch of the screen itself was not tried; the save and restore that goes through the same code was.

**Tested.** In QEMU, a small program saved and restored a color control twice, with three sizes. The size stayed the same.

## 2027-01-01 - StyledEdit - save after the folder got another name (#3842)

**Problem.** When you renamed the folder of a document that was open in StyledEdit, saving gave "General system error".

**What changed.** StyledEdit watches the folder for a new name or place, and saves there.

**Tested.** In QEMU: opened a document, renamed its folder, changed the text and pressed Alt+S. It was saved in the renamed folder, without a message.

## 2027-01-01 - libroot - wide text groups numbers in every language (#3586)

**Problem.** `swprintf()` with the `'` flag left out the separator in languages where that is more than one byte, such as the narrow space in French or the apostrophe in Swiss German.

**What changed.** libroot reads the whole separator now. It only looked at the first byte.

**Tested.** In QEMU, a whole number and one with decimals in English, German, French, Swiss German and Dutch. All came out the same as with `printf()`.

## 2027-01-01 - libroot - a character can be read in parts from a copied state (#3739)

**Problem.** `mbrtowc()` can read a character that arrives in parts and keeps what it has in an `mbstate_t`. A program may copy that state and go on with the copy. In R5 the copy forgot the first bytes, and the character was lost.

**What changed.** The first bytes of an unfinished character are kept in the state itself, in the last 8 bytes of its data. A copy gives them to its own converter. The size of `mbstate_t` stays the same.

**Tested.** In QEMU, characters of 2, 3 and 4 bytes, cut at every place, with a copied state for each part, and one byte at a time. All gave the right character.

## 2027-01-01 - Aomi - type right away in a new tab (#6586)

**Problem.** After Alt+T in Aomi, what you typed went nowhere, although the search field looked ready.

**What changed.** When a tab comes to the front, the keyboard goes to what it shows: the search field of a new tab, or the page.

**Tested.** In QEMU: Alt+T and then typing, without a click, puts the text in the search field.

## 2027-01-01 - Menus - shortcut symbols grow with the text in classic menus (#3962)

**Problem.** In the classic menus, the small keys for Alt, Shift and Ctrl stayed as small as they are at font size 12, also with a large menu font.

**What changed.** The symbols grow with the menu font, and the menu keeps room for that. Below size 12 they stay as they are. The R5 menus write the keys as text, so nothing changes there.

**Limits.** The symbols are small pictures that are made larger, so they are a bit soft at a large size.

**Tested.** In QEMU, with the Classic theme: at size 12 the menu looks as before, and at size 72 the symbols are as high as the text and nothing overlaps.

## 2027-01-01 - MediaPlayer - a song no longer starts the film with its name (#3936)

**Problem.** MediaPlayer puts a sound file and a film together when they have the same name, for films that come as two files. It did that for every pair, so opening `song.wav` next to `song.avi` also showed the film.

**What changed.** Two files with the same name only belong together when one has only sound and the other only picture. In every other case MediaPlayer plays the one you opened.

**Limits.** To know this, MediaPlayer opens both files. That only happens when there are two with the same name.

**Tested.** In QEMU: a song next to a film with sound played only the song. A song next to a film without sound was still put together with it.

## 2027-01-01 - Kernel - a child that ends no longer interrupts other work (#3900)

**Problem.** When a program started another one and that ended, a `read()`, `poll()` or `sleep()` in the first program could stop with "interrupted", although it did not ask for the signal. POSIX says that an ignored signal does not do that, and SIGCHLD is ignored by default.

**What changed.** The kernel only sends SIGCHLD when the parent can notice it: with a handler, when the signal is blocked (so for `sigwait()` too), or under a debugger. `wait()` and `waitpid()` do not need the signal; they have a condition variable of their own.

**Limits.** When one thread of a program blocks SIGCHLD, the signal still goes to the program as before, and another thread can be interrupted by it.

**Tested.** In QEMU, a test program for each case: `read()`, `poll()`, `waitpid()`, `sigtimedwait()` before and after the child ended, a handler that does interrupt, `sigsuspend()`, and a child that is stopped and goes on. All passed. An independent review of the code found nothing that has to change; the limit above comes from it.

## 2027-01-01 - Network - a multicast socket only gets its own port (#3682)

**Problem.** A UDP socket that joined a multicast group got every packet for that group, also those for another port. Two programs that used the same group with different ports got each other's packets.

**What changed.** `UdpEndpoint::DeliverData()` checks what the rest of UDP checks already: the port, the address that the socket is connected to, and the interface it is bound to. Before this, only the group was looked at, because joining is done in the IP layer, which has no ports.

**Limits.** The check for the interface has not been tried by itself: the test computer has one network card.

**Tested.** In QEMU, three sockets in one group: each of the two on port 5001 got the 3 packets that were sent there, and the one on port 5002 got none. An independent review found that the interface was missing; that is the second commit.

## 2027-01-01 - Fonts - a font comes back when its double is removed (#3847)

**Problem.** When two font files have the same family and style, app_server uses the first and leaves out the other. After the first was removed, the font was gone until the next start, although the second file was still there.

**What changed.**

- `GlobalFontManager` remembers for each folder whether a font in it was left out. When a font is removed, those folders are looked through again, and the other file takes its place.
- A font folder that is removed now takes its fonts with it. That was a TODO in Haiku's code.

**Limits.** The other file appears at the next time a program asks for the font list, not at the moment of the removal.

**Tested.** In QEMU, with a small program that counts the styles of a family: two files with the same names gave 1, without the first file it stayed 1, and without both it was 0.

## 2027-01-01 - The installer: nobody can mount Windows' partition while it gets smaller

- **What changed:** before `install_ntfs_shrink()` asks `ntfsresize` for the smallest size, it holds the partition. Until `ntfsresize` has ended, a mount gives "busy", and so does a change with DriveSetup, of that partition and of the partition table it is in.
- **What was open before:** the time between the three runs of `ntfsresize`, other file systems, and changes of the partition table. An NTFS mount during the write itself was probably refused already: R5's NTFS add-on and `ntfsresize` both take a lock (`F_SETLK`) on the device.
- **How:** a new `ioctl()` on an open partition, `R5_DEVFS_HOLD_PARTITION` (`r5_devfs_defs.h`), for root only. The kernel keeps the hold apart from the busy mark of its own changes of a disk (`KPartitionHold`), so nothing else can take it off. No partition is added or removed around it, so its name in `/dev/disk` stays the same. The hold belongs to the open file: `ntfsresize` gets it too, so it lasts when the installer is stopped halfway, and it ends by itself with the last program that has it, or with `R5_DEVFS_RELEASE_PARTITION`. `ntfsresize` ignores SIGPIPE, so it then also finishes its work. A whole disk cannot be mounted either while a part of it is held, and a disk image cannot be taken away.
- **A shutdown waits for the write.** The program that holds the partition says when it begins and ends (`R5_DEVFS_BEGIN_WRITE`, `R5_DEVFS_END_WRITE`). The registrar waits for that after the apps have quit and before it ends the other programs; the window says so and Cancel still works. The kernel waits as well, for programs that restart without the registrar. While the installer runs it still refuses a shutdown itself, as before.
- **A write that fails has a result of its own,** `kInstallNtfsWriteFailed`. The volume can then be half moved, and R5's NTFS add-on does not look at the mark that asks for a check. So the partition stays held until the installer ends. A shutdown does not wait for that.
- **Looked at again once it is held:** the content, the place and the size of the partition, next to its path. A disk whose medium can be taken out, such as a memory card, is refused, because the kernel does not notice another card while a part is held.
- **Also:** when a package adds a file system, `RescanDiskSystems()` leaves the busy mark of others alone. It used to clear every mark on every disk.
- **Limits:** root can still write to the device by itself, and can mount it with `B_MOUNT_VIRTUAL_DEVICE`, for which the kernel does not look up the partition. When the installer is killed and `ntfsresize` then fails as well, the hold ends with `ntfsresize`. R5's driver for memory cards also calls built-in eMMC storage removable, so Windows on that cannot be made smaller. Shrinking is not in the installer's screens yet, so nobody can start it from there today.
- **Tested:** the changed files compile with R5's compiler. A new host test (`scripts/test-ntfs-shrink.cpp`) runs the steps with a made-up `ntfsresize`: held in every step, free afterwards and after a step that fails before the write, held after a write that fails, nothing started without a hold or when the partition has changed, and held until the end when the installer is killed. **In QEMU** on 31 Dec, together with the repair of #6589 (2 GB, 2 processors), `scripts/installer-next-to-guest.sh` with `next-to-shrink` made a real NTFS volume smaller, on a disk that is a file. It ran nine times, and eight times all 13 checks passed: a real disk was refused, the partition was held during the write, the volume was sound with the same data afterwards, also when the installer's side was killed during the write, a write that failed because `ntfsresize` was killed left the partition held, `installer-check --hold` passed on that disk, and both restarts waited until the write had ended. **Open:** once R5 stood still, right after the test disk was mounted after the first restart. The cause is not known, and it has not come back in 400 mounts and 16 starts (#6599). On 1 Jan main was merged, and the changed files compile again and the host tests pass. **Not run:** anything in QEMU with that merge, `next-to-resize`, the first part of the script with the three disks, the new `next-to-package` (a package that adds a file system while a partition is held), and DriveSetup and a USB stick by hand.

## 2027-01-01 - Settings names the graphics card, also with the maker's screen code

**Problem.** With Intel's or AMD's own driver, which is the default now, Settings showed "R5 screen" where the name of the card belongs, on Display and on Information. `r5_screen.accelerant` gave that text for every card. `intel_extreme` gave only "Intel" for every card from Skylake on, and called Broadwell an Atom.

**What changed.**

- **Haiku's list of PCI devices names the card,** the list that Device Manager shows (`src/data/ids/pci.ids`). `pci_card_name()` in `accelerants/common` takes the short name from it, for `intel_extreme` and for `r5_screen.accelerant`: Comet Lake (`8086:9b41`) is "Intel UHD Graphics" now. The build makes the header with Haiku's own script, from Intel's and AMD's part of the list. There is no table of R5.
- **Names that were there stay.** All of `radeon_hd` (`1002:15e7` is "Radeon Renoir (Barcelo)"), and "Intel GMA", "Intel HD/Iris" and the like for the older families. The maker's screen code gives the same names, because both tables moved, row for row the same, from `driver.cpp` to a header (`radeon_hd_devices.h`, `intel_extreme_devices.h`).
- `r5_screen.accelerant` asks the driver for the PCI numbers of the card with the new `r5_display_kernel_card()` in `R5DisplayKernel.h`. `intel_extreme` puts the number in its shared memory.
- `scripts/gpu-cards.py`, which makes the list of cards that the makers' drivers know, reads R5's two tables from their new place. The list it makes is the same.
- A card that is in none of these gets no name, and both pages say "Unknown", as before.

**Limits.** Many cards can have one PCI number, and there are 31 letters: a long name keeps the first ones ("Radeon RX 7900 XT/7900 XTX"). The two accelerants grow by about 360 KB each. With two graphics cards ActivityMonitor still shows the name that the driver gives: "AMD Radeon Graphics" for every AMD card.

**Tested.** On a PC, after the merge with `main` of 1 January: every changed file compiles for R5, and the build's own `jam` ran the new rule. The lookup gave the expected name for 31 cards, and none of the 7037 names in the list is too long. `gpu-cards.py check` against the makers' tables, `test-linux-screen.sh` and the host tests of `scripts/` pass. **Not tested:** an image, a graphics card, and the pages themselves.

## 2027-01-01 - Appsolutely: signing in and writing reviews, off until there is a server

**Problem.** Appsolutely showed reviews but nobody could write one for an app from R5's own source. That source is a set of files on a server, which cannot take a review.

**What changed.** The store can talk to R5's review server (repository `appsolutely-reviews`). A person signs in with a code by e-mail, chooses a name and agrees to the terms. After that there is "Write a review" on the Reviews tab, with Edit and Remove for the own review and Report for the others. File, Account… signs out, saves the person's data and deletes the account. Reviews of HaikuPorts' apps still come from Haiku's server and cannot be written here.

- `R5_REVIEW_BASEURL` in `ServerSettings.cpp` is empty: there is no public server yet. The store then shows none of this. For a test, one line with an address in `~/config/settings/Appsolutely/review_server` turns it on. Only https is accepted, or http to 127.0.0.1.
- The session is in the key store (keyring "Appsolutely"), under the address of the server it belongs to.
- The calls have a class of their own, `ReviewServer`. HaikuDepot's `WebAppInterface` writes requests and headers to its trace log, so also codes and sessions, and it follows redirects.
- `ReviewServer` writes its JSON itself. When this was written, `BJsonTextWriter` in Haiku's shared kit still turned an emoji into another character (fixed in #5905).

**Limits.** Deleting the account needs a sign-in of less than ten minutes ago; the window says so. Closing the store closes a review that was not posted. The new texts are English only.

**Tested.** A whole image, and the store in it with no address set: no Account in the File menu, no Write a review, and the Reviews tab as before. An independent review of the code found nothing that matters while it is off; the points for later are in #6701. The requests the store makes were sent with curl to the review server on Windows: signing in, the name, the terms, writing, changing, removing, the person's data and signing out, and a review with an emoji comes back unchanged. **Not tested:** the new windows have not been seen in R5, and the store's own network code, the key store and reporting another person's review have not run.

## 2027-01-01 - Kernel: making a mapped file shorter no longer stands still

**Problem (point 1 of [#5929](https://github.com/r5-operating-system/r5os/issues/5929)).** One program reads a file through `mmap()`, another makes it shorter. Overwriting a program while it runs is enough. Making it shorter has the lock of the file, and waited for a page that was on its way from the disk. Reading that page needed the same lock. Both waited forever, with the journal of BFS locked, so nothing on that disk could be written any more. ext2 takes its locks in the same order.

**What changed.** `fault_get_page()` marks the page it reads with `busy_io`, as the file cache already does. Who makes the file shorter takes the page out of the cache and does not wait, and the page fault frees it when it is done. Only for caches of files: memory and swap have no such locks, and `find_page_being_read()` keeps waiting for those.

This is the part of #6096 that was not in `main` yet. The rest of it came with #6291, #6171, #6142 and #6181.

**Limits.** `read()` of a file into memory that is the same file mapped, while another thread cuts it, can still wait (#6093).

**Tested.** `scripts/mapped-shrink-guest.sh` in QEMU (2 processors, 2 GB) on BFS: six threads read a file through `mmap()` while it gets shorter, and every round starts with an empty cache. Without the change R5 stood still in the first round. With it, 2835 rounds in 30 seconds ended with the right contents in every page that was read. A first form of the test passed without the change too, because `mmap()` and `ftruncate()` fill the cache by themselves.

An independent review found that the first form of this change could crash the kernel: a file that is unmapped and deleted during the read was freed too early. The page fault now holds the file while it reads (`AcquireStoreRef()`), and that was reviewed again. **Not tested:** that case itself, ext2, and a real computer.

## 2027-01-01 - Disks: USB sticks open without a question, and Windows and Linux disks say why R5 asks (#4667)

- **Problem:** R5 asked "mount read-only?" for every disk that is not BFS, with one general sentence. That included FAT and exFAT, so nearly every USB stick.
- **What changed:** `AutoMounter::_SuggestMountFlags()` mounts FAT and exFAT read/write without the question. For NTFS and for ext2, ext3 and ext4 the question stays, with the real reason.
- **Limits:** pulling a stick out while R5 writes to it can still damage the file being written (#5922, #6215). A check of a dirty NTFS volume before the question, and a write test for NTFS and ext4, are still open on #4667.

## 2027-01-01 - Settings: the list and the window grow with larger text (#6008)

- **Problem:** the list was 200 wide and the window 1030 by 610 whatever the size of the text. At 2560x1600 R5 uses text of 18 points, and names such as Personalization and Date and time were cut off.
- **What changed:** both sizes, and the smallest size of the window, are for text of 12 points and grow with larger text (owner's choice from two mockups). At 18 points the list is 300 wide and the window opens at 1545 by 915. The window gets no larger than the screen has room for, and where it is too small for both, the page comes before a wider list. An open window follows when the size of the text changes.
- **Not changed:** with text of 12 points or smaller everything has the size it had.

## 2027-01-01 - Appsolutely: the owner's design choices are in the repository (#5732)

- **Problem:** the store was built from the design in #5732, and its code names choices such as L17 and P3 and a mockup. That pull request was never merged, so neither was in `main`.
- **What changed:** `docs/design/APPSOLUTELY.md` has the choices, and `docs/design/appsolutely/` has the mockup with its pictures. Two comments in `HaikuDepot.rdef` point to where the icons are now. The pictures of the finished pages, the directions that were not chosen and the research stay in #5732.

## 2027-01-01 - Godot: a project file has its own icon (#5592)

- **What changed:** `project.godot` shows Haiku's empty sheet with Godot's logo on it in Tracker (owner's choice), in place of the sheet without a picture. `scripts/generate-godot-icon.py` writes it into `distro/godot/x-godot-project.rdef`, from the same board as the program icon.
- **The package:** the type is part of the package `godot`, so it needs revision 3 (`distro/godot/pack-godot.sh`). That package is not online yet.

## 2027-01-01 - What's new: build 10137

- **What changed:** What's new has a section for build 10137: one question for reading and saving passwords (#6429), and the note in Find (#6257). `distro/BUILD` is 10137.

## 2027-01-01 - Tracker: Find says when files can be missing (#6257)

- **Problem:** when a disk gives an error halfway a search, the list was just shorter. Programs can see that since #6285, but Tracker's Find window did not show it.
- **What changed:** a note above the list says "The search stopped early. Some files may be missing." (owner's choice). `QueryEntryListCollection` remembers that a volume gave an error and still searches the other volumes. The note goes when the search is done again and reaches its end.
- **Limits:** a volume that refuses the search at the start is still left out without a note.

## 2027-01-01 - Key store: one question for reading and saving (#6429)

- **Problem:** signing in to an online account for the first time gave two questions, one after the other: may the program get keys, and may it add one.
- **What changed:** a program that wants to read or to save a key gets one question for both (owner's choice). "Allow always" stores both. After "Allow once" the other half goes without a question one time, for the same running program and keyring, within a minute.
- **Not changed:** removing keys, listing all keys and everything about keyrings are still asked on their own. So a program that replaces a key that is already there still asks to remove the old one.

## 2027-01-01 - The medium no longer carries an old compiler (#6609)

- **Problem:** the installation medium had a folder `_packages_` with GCC 13.3, binutils, the autotools and development files, more than 100 MB. R5's installer does not copy it and `pkgman` does not look there, so nobody could use them.
- **What changed:** `distro/UserBuildConfig` asks for `DevelopmentMin` in place of `Development`. `haiku_devel`, `makefile_engine`, `make` and `mkdepend` stay part of R5.
- **For programmers:** `pkgman install gcc` gets GCC 15.3 from HaikuPorts, as before.

## 2027-01-01 - HaikuDepot is not in R5 any more (#4576)

- **Why:** Appsolutely does the same work, and since #6675 it also opens a package file. HaikuDepot never worked well on R5 (#5249) and had no menu item since Alpha 1. The owner chose to take it out.
- **What changed:** `distro/desktop/build/jam/packages/Haiku` leaves HaikuDepot out of the system package when Appsolutely is in the image. Its source in Haiku's tree stays. The engine that Appsolutely took from it is not touched.
- **Limits:** SoftwareUpdater stays in the image, without a menu item, as before.

## 2027-01-01 - Games: the screen stays on while you play (#5543)

- **Problem:** the code that keeps the screen on for SDL 3 programs was written on 15 December (#5537), but the package in the image was still the one from before it.
- **What changed:** R5 uses `libsdl3` and `libsdl3_devel` 3.4.22-2, which have that code. SDL 2 programs get it too: `libsdl2` on R5 is sdl2-compat, which runs on SDL 3, so SDL 2 needs no change of its own.
- **How you can see it:** `powerhold --list` in Terminal names the program while it runs.
- **Tested:** in QEMU a small SDL 3 program is in that list while it runs, is gone after `SDL_EnableScreenSaver()`, and is gone after it quits. An SDL 2 game was not tried.

## 2027-01-01 - ext4: a disk that Linux left in the middle of something is read correctly (#5980, part)

- **Problem:** when Linux stops without unmounting, the last changes are only in the log of the volume, and the next system that mounts it puts them in their place. R5 did that wrong. With the format that `mke2fs` has used for years (64-bit block numbers, checksums of version 3) it read the block numbers from the wrong place. In the host test the mount failed for five kinds of ext4 volume, and for one without checksums it read past the end of a buffer.
- **This could destroy the volume.** The block numbers came out as 0, so blocks from the log went over the start of the disk, with the super block. In QEMU, an ext4 disk with such a log had no file system left after R5 had tried to mount it for writing. Haiku has the same code.
- R5 also kept what it had read before the log was put back: the super block, the first block of the group descriptors and the first inodes. Later it could write those old blocks over the new ones.
- **Changed:** `Journal.cpp` reads the block tags in all sizes that Linux writes, checks their checksums (version 2 and 3), and reads the records of freed blocks with their real length. The blocks go through the block cache, so there is one copy of each. After that `Volume::Mount()` reads the super block and the group descriptors again. A last transaction that was written only partly is the end of the log, and no error. The first number of the new log is not in the old one.
- R5 writes its own log with short tags and without checksums, so it takes those features out of the super block of the log. Linux turns them on again when it mounts the volume.
- While Linux has a volume mounted, the numbers of free blocks and inodes in the super block are behind. R5 took them over, and then refused to write to the volume. After such a mount it now counts them from the block groups.
- A log that changed the size of the volume is put back, and the next mount has the right size. That part is not tested.
- **Not done:** the log that R5 writes itself is still not replayed after a power cut (#5946).

## 2027-01-01 - Network: an IPv6 address stays reachable when another one goes (#6622, part)

- **Problem 1:** another computer finds an IPv6 address by asking a group that is made from its last 24 bits. The address that a computer makes for itself often ends the same as its link-local one, so both share a group. Removing one left the group for both, and nobody found the other one any more.
- **Problem 2:** an address that was set while the interface was down never joined its group, because the interface counts as busy while it goes up. For the same reason an interface that went down did not leave its groups.
- **Problem 3:** with two network cards, the answer to such a question could leave through the wrong card, so on one of the networks nobody found the computer over IPv6. The question comes to a group, and then the buffer has no interface address, only the number of the device. The answer then followed the routing table.
- **What changed:** neighbour discovery only leaves the group when no other address of the interface needs it (`ndp_shares_group()`). `Interface::fBusy` now holds the thread that takes the interface up or down, and that thread can use the interface. `ndp_receive_solicitation()` takes the interface from the device number. `Interface::SetDown()` closes the device after all protocols, so that they can still leave their groups.
- **Problem 4:** `virtio_net` resets the card when the last user closes it, and then forgot that it has to let the messages for groups through. That lasted until every program had left its groups.
- **Also changed:** `virtio_net_open()` sets the receive filter again, as after a sleep. `ipv6_datagram` writes a line in the log when an address can't join its group.
- **Still open in the issue:** PPP, which is not in the build, and a tunnel with an open connection that can't be added again.

## 2027-01-01 - WebPositive: Restart in the Downloads window no longer opens an empty window (#6417, part)

- **Problem:** the Restart button opened a new window for every download, because WebKit needs a page for the cookies. That window stayed open with nothing in it.
- **What changed:** the application gives the download to a page that is already open (`DOWNLOAD_URL`, `BWebPage::RequestDownload()`). The page keeps showing what it shows. A new window only opens when there is no browser window left.

## 2027-01-01 - NFS4: old data no longer comes back after a file was made shorter (#5938)

- **Problem:** the pages of a file go to the server through a queue. A file could become shorter while such a write waited, and then longer again with a hole. The old data then still went to the server, and came back where zeros should be.
- **What changed:** every queued write remembers the smallest size that the file had since it was queued (`QueuedWrite::fLimit`), and stops there. `WriteStat()` also waits until the pages that it took out of the cache are done, before the file can grow again (`file_cache_wait_for_removed_pages()`, as in BFS, ext2, FAT and exFAT).
- **Also:** `JobIO()` never freed its arguments, so every read and write of pages on an NFS4 share left a small piece of kernel memory behind. Haiku has the same fault.
- **From the review:** when the server refused to make a file shorter, the end of one page could be lost, because its write had already been cut off at the new size. And the node of a deleted file could be gone before the last job for it was counted off. Both are repaired.
- **Limit:** a file that another computer makes shorter is not covered.
- **Tested:** compiled with R5's compiler. The run in R5 follows with the next build.

## 2027-01-01 - NFS4 and the live system: two programs can append to one file (#6094)

- **NFS4:** two programs on one computer that append to the same file at the same time could get the same place in it, and then one overwrote the other. A write now finds its place, and makes the file longer, under a lock of that file (`Inode::fAppendLock`), and keeps it until the data is in the cache. Making the file shorter takes that lock too, and so does taking over the size from the server (`RevalidateFileCache()`). Before, both could throw away data that was just written. The independent review found those two. Two computers that append to the same file on a server can still do this to each other. That is a limit of NFS.
- **Live system (`write_overlay`):** when two programs appended at the same time, the data went to the right place, but the file cache could keep old pages of it. It now reads everything again that came after the old end.
- **Third point of the issue:** `fcntl(F_SETFL, O_APPEND)` on the live system was repaired before.
- **Tested:** compiled with R5's compiler. The run in R5 follows with the next build.

## 2027-01-01 - What's new: build 10136

- **What changed:** What's new has a section for package files in Appsolutely (#5933), Pe (#5242), the sliders for Epson printers (#5105) and the dates in Find (#6658). The build number goes to 10136.
- **Limits:** the prints themselves were not tried on a real Epson printer. The other three were tried in QEMU with their own pull requests.

## 2027-01-01 - NTFS: a full disk says so, and a deleted file is gone at once (#6494)

- **Problem 1:** a program could write more to an NTFS disk than fits, without an error. In QEMU `dd` wrote 3.5 GB to a disk of 3 GB before it stopped, and then with "I/O error". The file only got a hole at the end, and its clusters came later, from the file cache, when no program could be told that they did not fit. What did not fit was lost.
- **Problem 2:** when such a file was deleted, the disk stayed busy, and its space was not free. The kernel still had pages of the file, could not write them and tried again. In QEMU unmounting took 5 seconds.
- **What changed:** `fs_write()` gives the file its clusters when it gets longer (`extend_for_write()`), so a program gets "No space left on device" at the write that does not fit. What lies between the old end and the new data stays a hole. Compressed files work as before.
- **Deleted files:** pages of a file that is deleted, and that no program has open or mapped, are not written any more. Such a file cannot be opened again, and its hidden name cannot become a real one, because part of its data may be missing.
- **Limit:** data that is written into a hole inside a file, and all data of a compressed file, still gets its clusters later.
- **Tested:** `scripts/test-ntfs.sh`, with two new parts: `space` and `deleted`. The run in R5 follows with the next build.

## 2027-01-01 - MIDI 2.0: a program can read a MIDI 1.0 device as packets (#4520)

- **What is new:** `midi2_input_init()` and `midi2_input_add()` in `libmidi2.so` (`<Midi2Input.h>`) turn MIDI 1.0 bytes into Universal MIDI Packets. A MIDI 2.0 program calls them from its own `Data()`, and then reads every device in the same way. It chooses between packets with the MIDI 1.0 values (type 0x2) and with scaled values (type 0x4).
- **What stays:** `Data()` gets the same bytes as before, so nothing changes for programs that do not call it. `B_MIDI_READ_UMP` still gives `B_UNSUPPORTED` on a USB MIDI 1.0 endpoint.
- **One translation:** the scaling, and the rules for banks and controllers, are the ones that the USB driver already uses for a MIDI 2.0 device.
- **Tested:** `scripts/test-midi2-input.cpp` with AddressSanitizer and UBSan: 14 messages, and 20,000 rounds of random bytes that give the same packets in one piece and byte by byte. `midi2test` has a check for it. No MIDI device was used.

## 2027-01-01 - exFAT: writing to a file in many pieces waits less (#5504)

- **Problem:** the data of a file goes past the block cache. That cache can still have changed blocks of a folder that was there before, so the driver told it to drop those before every write. Telling it waits for every block that is being written at that moment, and a file in many pieces needs one such call for each piece.
- **What changed:** the volume remembers which clusters were in the block cache since it was mounted (`CachedClusters.h`). Every place that asks that cache for a block goes through it. The data path only calls `block_cache_discard()` for a cluster that is in there. A bit never goes back, and on a large volume some clusters share one (128 KiB of memory at most). Both only cost a call that was not needed.
- **Another way that was looked at:** to drop the blocks when a folder gives its clusters back, as the issue proposed. Then every place that frees clusters has to do it right, also after an error. This way nothing else has to change.
- **Tests:** `scripts/exfat-host/vfs` has a new test, `reuse-folder`. It fills the disk over the place of 40 removed folders and reads everything back. The disk of these tests now stops the run when file data goes below a block that is still in the cache. `driver_test` checks that a new volume needs no such call.

## 2027-01-01 - exFAT: the host test ends clean with a newer fsck (#6456)

- **Problem:** `scripts/exfat-write-test.sh` stopped with exfatprogs 1.3.2. Two of its tests leave a folder that they damaged on purpose, and the newer `fsck.exfat` reports that. The large test also made too few files for a disk with 1 MiB clusters, so its folder never grew twice.
- **What changed:** the script now expects `fsck.exfat` to find the damage in those two images, in that one folder and nowhere else. Every other image still has to be clean. The number of files in the large test follows from the cluster size.
- **No change in R5 itself:** only the test and its script.

## 2027-01-01 - Build: a pull request with a new compiler warning is pointed out (#5551, step 1)

- **What is new:** GitHub's compile check now fails when a line that a pull request adds or changes gives a compiler warning, and marks that line (`scripts/ci/new-warnings.py`). The about 2200 warnings of Haiku's own code stay as they are.
- **A copied Haiku file:** a line that Haiku's own file has too does not count. So a file can still be copied to `distro/` first.
- **Limits:** a warning that the change causes on a line it does not touch is not found, and GitHub gives no lines for a file with a very large change. The compile check is not a required check.
- **Tested:** the script's own test (`--test`), which the check also runs each time, and the script on real build logs.

## 2027-01-01 - Kernel: the table of write-combined pages gets smaller again (#6392)

- **Problem:** the kernel keeps a table of RAM pages that are write-combined or uncached. It grew with the largest number of such pages and stayed that size: at least 12 MiB after 1 GiB at once.
- **What changed:** when less than one slot in eight is needed, the next request for such pages makes the table smaller, with four to eight slots for each page. It grows again at the same point as before, so it does not go back and forth. It never goes below 96 KiB. If there is no memory for the smaller table, the old one stays.
- **Limit:** it only happens at the next request. When nothing asks for such pages any more, the table stays as it is.
- **Tests:** the code of the table ran on a PC with 1 GiB of pages, without memory for a new table, and with 20,000 random steps: every page was found with the right count. The self-test in the kernel (`r5_wc_direct_map_test`) prints the size of the table after 64 MiB and after the next small request.

## 2027-01-01 - Appsolutely opens package files (#5933)

- **What changed:** a double-click on a package file (`.hpkg`) opens it in Appsolutely, no longer in HaikuDepot. The file has the page every app has: name, version, size, license, description, and a button to install it. Information says which file it is. When another version of the app is on the computer, the page says which. When the store has the app too, its versions are under Versions.
- **How it works:** `StoreCatalog::AddFile()` reads the file and keeps it next to the apps of the sources, under its path. It is in none of the lists. `InstallPackageAction::SetPackageFile()` hands it to the engine, which already knew how to install a file (HaikuDepot did that). The file type `application/x-vnd.haiku-package` names Appsolutely as its program.
- **Limits:** the page does not say beforehand which other packages come with a file. You still get a question when something has to be removed. HaikuDepot is still in the image; it can leave now (#4576, step 5).

## 2027-01-01 - Printing: brightness, contrast and saturation for Epson printers (#5105)

- **What changed:** the print window of the Epson Inkjet driver has three sliders, from -50 to 50, with 0 in the middle (`EpsonInkjetCap.cpp`). The printer does the work: R5 passes the three numbers on with the job (`EscprJob.c`).
- **A fault in the print window, also in Haiku:** a slider for whole numbers always began at its lowest value, whatever was set, because its place was worked out with a division of whole numbers (`JobSetupView::AddIntSlider()`). Anyone who only clicked OK then printed with the lowest value. The Gutenprint driver has such sliders too. It begins at the right value now, an arrow key moves it by one, and a value no longer drops by one each time the window opens.
- **Limits:** not printed yet. What the numbers look like on paper is up to the printer.

## 2027-01-01 - ext2, ext3, ext4: names with accents are found on disks made on ARM (#5856, part)

- **Problem:** a large folder on these file systems has an index, sorted by a number made from each name. Linux on ARM makes that number with unsigned characters, and on x86 with signed ones. The super block says which one a disk uses, but the driver always used the signed way. On a disk made on a Raspberry Pi, for example, R5 did not find a name with an accent in a large folder, and put new ones in the wrong place in the index.
- **What changed:** the driver looks at that flag (`HTree::_Character()`). `HTree.cpp` and `HTree.h` are now in `distro/rest`.
- **Tested:** new cases in the ext2 tests rename, delete and make files with accents in a large folder, on a disk of each kind, and let `e2fsck` check the index. The test for the disk made on ARM fails with the old code.
- **Limits:** a name that R5 put in the wrong place before stays there until `e2fsck -fD` has made the index again.

## 2027-01-01 - Packages: the cache for unpacked parts is gone again (#6212)

- **What it was:** the changelog of 26 November (`docs/changelog/2026-W48.md`, "Phase 2") says that the package file system keeps unpacked parts of packages, 4 MiB at most. That was never true. The file was never copied to the tree that is built, so no version of R5 had it.
- **Measured now:** I built it in with counters. After starting the desktop, listing and reading part of the system folder and starting WebPositive, a part had been unpacked before 17 times out of 6750. Unpacking took 5.6 seconds of processor time, so the cache saved about 15 milliseconds, and keeping it up took 44. The pages of a file already stay in memory, which is why a part is hardly ever unpacked twice.
- **What changed:** the file is removed. Nothing changes in R5 itself.
- **Tested:** QEMU, AMD64, one run.

## 2027-01-01 - Connections fits with Apply, and a service that gave up is not announced (#5921)

- **Connections:** with IPv4 or IPv6 on Manual, the Apply button made the page taller than the window. A scroll bar came and the search domain was cut off. The rows of both boxes now stand as close together as in the card above, and the page fits.
- **Discovery:** SSH with a mistake in `sshd_config` is off in Settings, but the computer still announced it. net_server now announces SSH and FTP only while they run. It asks itself, and hears it when a service stops (`kMsgServicesChanged`).

## 2027-01-01 - HDR comes back after a workspace switch, and the second screen's mode is seen (#6625)

- **Workspaces:** `Desktop::_SetCurrentWorkspaceConfiguration()` looks again at which screens are to be in HDR, also when a mode did not go in. Trying it had ended HDR.
- **Second screen:** the loop over the changed screens shifted the bits and also the test for them (an old Haiku fault). A new mode on the second screen with another workspace was never seen: the windows and the picture stayed as they were for the old mode.
- **Brightness:** a step of the slider takes the window lock for reading only, and no longer reads the settings of the graphics driver (`HDRScreen::GetLight()`). Only the last step, which is saved, still takes it for writing.

## 2027-01-01 - ext2, ext3, ext4: a damaged file can no longer overwrite the file system's own tables (#5980)

- **Problem:** a damaged file can say that one of its blocks is a block where the file system keeps its own things: a bitmap, the table with all files, the journal, or a copy of the superblock. R5 only checked that the block was on the disk. Writing to such a file then spoiled the table, and making the file shorter marked the table's block as free, so a later file could be put on top of it.
- **What changed:** when a volume is mounted for writing, the driver makes a list of the blocks of every group's tables and of the journal (`BlockAllocator::_FindSystemBlocks()`). `Inode::FindBlock()`, `BlockAllocator::Free()` and the places that read the map of a file refuse a block from that list with "bad data". So does `AllocateBlocks()`, for a volume whose bitmap calls such a block free, and the code that reads the blocks with block numbers. The list is sorted and joined, so most volumes have only a few entries. A volume that is mounted read-only has no list, because nothing is written there.
- **A damaged folder:** creating something in a folder without any block stopped R5 in the kernel debugger (`We need to add the first node`). It is an error now.
- **Tested:** new cases in the ext2 tests point a file at each kind of table, on every kind of volume, and let `e2fsck` look afterwards. With the new check switched off, these tests find the damage.
- **Limits:** a damaged file can be deleted, but its blocks stay in use until `e2fsck` runs. The journal's own map blocks and the orphan file are not in the list.
- **Still open in #5980:** the extra inode size that the superblock asks for, two threads that share one folder position, and removing an entry while another thread reads the folder.

## 2027-01-01 - ext2, ext3, ext4: a program can't wipe blocks with a test call any more (#5856, part)

- **Problem:** `ext2_ioctl()` had a test for the block allocator (call 56742) in the normal driver. It took all free blocks, filled them with zeros and never gave them back. It also counted the start of the block group twice, so it cleared blocks that are in use. Every program that could open a file on the disk could call it.
- **What changed:** the call is gone. Nothing in R5 used it. BFS has the same test, but only in a debug build.
- Two more points of #5856 turned out to be solved already: a new file has its change time, and `ext2_write_stat()` returns the error when it can't fill the new part of a file.

## 2027-01-01 - ext2, ext3, ext4: three spots of undefined behaviour are gone (#5839)

- **Bit masks:** `BitmapBlock.cpp` made its masks with a signed `1`, which overflows at bit 31. They are unsigned now.
- **Block numbers of a file:** the copy of the inode in memory (`Inode::fNode`) is a packed structure, and could stand at any address. `DataStream` has 32-bit pointers into it, so it is aligned now.
- **Array of zero elements:** this one in `ExtentStream.cpp` was already gone since the repair of the extents.
- None of the three was seen to give a wrong result. The host test of ext2 no longer hides them: `scripts/quality/ubsan-ext2.supp` is removed.

## 2027-01-01: Network - changing an address can't freeze the network any more (#6622, parts 1 and 5)

- **Two locks in both orders.** `update_interface_address()` adds and removes routes while it holds the lock of the address table, so it takes the lock of the domain second. `get_buffer_route()`, which runs for every packet that is sent, took the same two the other way around. An address that changed while a packet was sent could stop both threads for good, and with them the network. `get_buffer_route()` now looks up the address before it locks the domain.
- **A network card that did not come up.** When `Interface::_SetUp()` failed after the device itself was up, it turned the device off but left the count of `up_device_interface()` as it was. The next try then took the device for up and did not start it. When a protocol had already turned the device off, it was turned off twice. Now the count is put back, and the device goes down once.
- Found by reading the code; neither was seen to happen. Points 2, 3, 4 and 6 of the issue are still open.

## 2027-01-01 - Pe and other programs from HaikuPorts start again (#5242)

- **Problem:** the text editor Pe did not start on R5: `Permission denied`. Its program and library have the mode 0711 in the package, which is what Jam gives a program it installs. So other accounts may run it, but not read it. The runtime loader works with the rights of the account, and has to read a program to start it. Haiku does not notice, because everyone is root there.
- **What changed:** packagefs lets everyone who may run a file from a package read it as well (`Package.cpp`). The package itself can be read by everyone, so this gives nothing away. Programs that run with the rights of their owner or group (setuid, setgid) keep their mode. This goes for every package with such files, not only for Pe.
- **Pe is part of the image again.** It was left out on 10 December because it did not work.

## 2027-01-01 - Intel: HWP also works on firmware that has nothing to be told (#5637)

- **Problem:** before the kernel turns on HWP (the processor picks its own speed), it tells the firmware so with `_OSC` or `_PDC`. When that does not work, HWP stays off, because some ThinkPads hang otherwise (#5614). Firmware without either method, such as coreboot, got the same answer as firmware that refused, so HWP stayed off for nothing.
- **What changed:** the handshake now has its own result for this, `R5_ACPI_PROCESSOR_NO_METHODS`, and `intel_pstates` uses HWP then. Linux does the same. One processor with a method is enough for the old, careful way.

## 2027-01-01 - Disks: a disk image on a share that does not answer no longer holds up the disks (#6210)

- **Problem:** to find the disk of an image file, the disk device manager looked up the file's path while it held its lock. On a network share that does not answer, everything that asks for the disks had to wait, such as DriveSetup and the Disks window.
- **What changed:** the manager takes a reference to the disk, lets its lock go and looks up the path after that. This is so when an image is found, removed or registered a second time.
- `_RemoveDevice()` changed the list of disks without the manager's lock. It takes it now, after the lock of the disk, as `KPartition::RemoveChild()` does.
- **Left:** registering an image for the first time still opens its file with the lock held. `FindFileDevice()` already works with the node alone.

## 2027-01-01 - Kernel: memory stays reserved when a program frees a piece in the middle of an area (#5920)

- **Problem:** R5 reserves memory for what a program may write to. When a program had changed the access rights of part of an area and then freed a piece in the middle, the last part became an area of its own, and its reservation was computed before it had its access rights. Only the pages that were present counted, so memory the program could write to was not reserved any more. Haiku has the same code.
- **What changed:** the second area gets its access rights before that step.
- **Also:** a lock was taken twice when there was no memory left to move pages in the swap space to the second area. The lower locks are released first now.
- **Left in the issue:** the panic when the pages cannot be moved back either. The other point of the issue, pages and bytes that were mixed up, was repaired before.

## 2027-01-01 - DVD: attributes on a disc are seen under the write layer too (#6280)

- **Problem:** a disc can carry attributes in a `_HAIKU` folder next to the files. `attribute_overlay` finds it through ".." of the file. With `write_overlay` in between, as when R5 starts from a DVD, a file did not know its folder. The syslog had `lookup of ".." failed` for each file, and the attributes were not seen.
- **What changed:** the lookup that finds a file tells it which folder it is in. A rename still sets the folder itself.
- R5's own discs have no such folders, so nothing was missing there.

## 2027-01-01 - WebPositive: the address bar shows its text again (#6417)

- **Cause:** `URLInputGroup::DrawAfterChildren()` asks the control look for the border of the field, after the icon, the address and the Go button are there. Haiku's look leaves the inside alone. R5 Modern fills it, so all three disappeared under the fill. Only the two pixels of the border are left to the look now.
- **Tabs:** a page without a title gave its tab an empty label. The tab shows the address of the page then.
- **Downloads:** a second download of the same address no longer takes the place of the first while that one still runs.
- **Seen in QEMU** on build b182: the text in the bar could be typed and the caret moved along, but nothing showed.

## 2027-01-01 - Safe mode: old programs that stop because of UMIP can run (#6581)

- **Problem:** since 30 December a program that uses `SGDT`, `SIDT`, `SLDT`, `SMSW` or `STR` stops with an error, on processors with UMIP. There was no way to turn that off for an old program.
- **What changed:** the safe mode menu has "Disable UMIP" on those processors, for UEFI and BIOS. In the `kernel` settings file it is `disable_umip true`.
- **Left in the issue:** the microcode versions of early 2018 on which the branch predictor barrier must stay off.

## 2027-01-01 - Find: "2 minutes ago" works, and a date that can't be read no longer finds everything (#6658)

- **Problem:** a search such as `last_modified>=%2 minutes ago%` found every file on the disk. R5 did not know "ago", got -1 for the date, and every file is newer than -1. A `%` without a second one made the program that searches hang.
- **What changed:** `parsedate()` knows "ago" after an amount ("2 minutes ago", "1 hour 30 minutes ago"); "1 day ago" is "-1 day", so it starts at midnight.
- `BQuery::Fetch()` returns `B_BAD_VALUE` for a date it can't read. A single `%` is an ordinary character, and so is a character after a backslash.
- The date was passed on with the closing `%` behind it. With that, `%2026-12-31%` could not be read either.

## 2027-01-01 - Drawing: a picture that is drawn smaller keeps its alpha (#6433)

- **Problem:** `DrawBitmap()` with `B_OP_COPY` and `B_FILTER_BITMAP_BILINEAR` into a `B_RGBA32` bitmap left the alpha at what it was, mostly 0. The picture was there, but nobody saw it when the bitmap was drawn on the screen. Without the filter, and at the same size, the alpha was copied.
- **Cause:** the scaler for `B_OP_COPY` in `DrawBitmapBilinear.h` wrote blue, green and red, and never the fourth byte. Haiku has the same code.
- **What changed:** all its versions (SSE2, the plain one and the one for 1.5, 2, 2.5 and 3 times) scale the alpha too. It is rounded, so that opaque stays 255. The colours are computed as before.
- A `B_RGB32` bitmap has no alpha, so its copy is opaque there. The classic Skia shader does the same as Painter for this copy.
- The hand-written MMX code for 32-bit x86 isn't changed.

## 2027-01-01 - Films from a web address: going to another place, and the end (#6431)

- **Problem:** seeking in a film from an http address did nothing. A read at the end of the film waited ten seconds and then failed, also when everything had arrived, as `HTTPMediaIO` never said that the download was over. The decoder takes that for an error, not for the end.
- **What changed:** a read at the end gives the end at once. After the download a read gets what is there.
- **Also, in `BAdapterIO::Seek()`:** a place counted from the end was computed the wrong way round, and counted from the end of what had arrived. A place counted from the start was not checked. Going to a place that has not arrived yet does not wait any more; reading there does.
- **Limits:** R5 loads the whole film into memory from start to end. It does not ask the server for another part, so going far ahead while the film still loads waits ten seconds at most and then stops.
- Haiku has the same code.

## 2027-01-01 - The ext2 tests run on GitHub too (#6535)

- `quality-checks.yml` has a second job, "ext2 tests". The first one skips them, because its checkout has no `haiku/.../file_systems/ext2`, and it has too little time left for them.

## 2027-01-01 - Online accounts: a new account works at once after signing in (#6429)

- **Problem:** the account was put in the list first and its token stored after that. A program such as Postan saw the account, asked for the token, did not find it and said "You have to sign in again."
- **What changed:** the token or password is stored first, and the account appears in the list when that worked. If anything fails, the token is taken away again. This is the same for a server account, a sign-in in the browser and an account with a password.
- **The question of the key store** stays in front of other windows. A click on the program that asked hid it, and the sign-in seemed to hang.
- **Still open in #6429:** the key store asks twice, once to read and once to save a key.

## 2027-01-01 - Writan and the Power page use the units of your language (#6520)

- **Writan:** a length such as the margin of a page was always written with a point ("2.54 cm"). It has the decimal sign of the person's language now ("2,54 cm"). A point and a comma are both still read.
- **Power page:** "full in about 1 h 20 min" had English units in every language. They come from `BDurationFormat` now, as in ActivityMonitor.
- **Still open in #6520:** the other places where the same code is there twice. Nobody sees those.

## 2027-01-01 - Spelling: the personal word list survives a full disk (#6518)

- **Problem:** the list was emptied and then written again. When the disk was full, or the computer stopped in between, the words were gone.
- **What changed:** the new list is written next to the old one, brought to the disk and then put in its place. If that fails, the old list stays.
- **For programs:** `r5_save_file()` in `libr5storage.so` does this (`docs/LIBR5.md`). Bluetooth, Aomi and the Skia cache each have their own code for the same thing. They keep it, as it works.
- `libr5spell.so` links `libr5storage.so` now.

## 2027-01-01 - app_server: a cursor is no longer deleted with its twin, and three smaller faults (#6525)

- **Cursors:** two `BCursor`s made from the same data were one cursor in app_server. When a program deleted one, the other was gone too. Each is its own now. Ported from RenkuOS #2462 (DruSatori).
- **Gradients:** `LinkReceiver::ReadGradient()` lost the gradient when a message stopped halfway. It gives the gradient to the caller only when it is complete, and deletes it otherwise.
- **Glyph shapes:** app_server lost the other shapes when one did not fit in the answer.
- **Shapes:** `LinkReceiver::ReadShape()` refuses a negative number of points.
- **Still open in #6525:** the picture that a window is still recording, and the notice that a window with a full port misses.

## 2027-01-01 - AirPlay: the name is on the network only while a device can connect (#6534)

- **Problem:** the computer showed its AirPlay name while nobody was signed in or the screen was locked. A phone that chose it got no connection.
- **What changed:** `airplay_server` has a port named "r5 airplay listens" as long as its network port is open. `net_server` looks for it every second. Without that port it takes AirPlay's names back (the same records with no time left, RFC 6762 section 10.1) and no longer answers questions about them. The port goes by itself when the server stops or the person logs out.
- **Not changed:** the `.local` name of the computer, SSH and FTP stay on the network, as they work without anybody signed in.
- **Limits:** it can take a second before the name comes or goes.
- **Tested:** both files compile. Not tried with a phone.

## 2027-01-01 - Ethernet cards get their own PHY driver (#6501)

- **Problem:** the PHY is the chip that handles the cable. When more than one FreeBSD driver fits it, R5 chose the one that fits worst, so a chip with a driver of its own got the generic one (`ukphy`).
- **Cause:** R5's header has FreeBSD's values without the minus sign, so the lowest value is the best. `__haiku_probe_drivers()` took the highest. `BUS_PROBE_LOW_PRIORITY` was also better than `BUS_PROBE_DEFAULT`, and is worse in FreeBSD.
- **What changed:** the lowest value wins, and `BUS_PROBE_LOW_PRIORITY` is 40, as in FreeBSD. Where a card has two drivers (`de` and `dc`, `le` and `pcn`), the same one is chosen as before.
- **Limits:** not tried on a real Ethernet card. A card that used the generic driver until now gets another one.

## 2027-01-01 - Network: a secure connection to an address with a port or in brackets works (#6489)

- **Cause 1:** `BNetworkAddress("192.0.2.1:465", ...)` connected, as the resolver takes the port off, but `HostName()` still had the port. `BSecureSocket` checks the certificate against that name and refused it. `HostName()` is now the host alone.
- **Cause 2:** the brackets of `https://[2001:db8::1]/` went to `getaddrinfo()`, which does not take them. They are removed now.
- `BProxySecureSocket` puts the brackets back in its request to the proxy, where they are needed before the port.
- **For programs:** `BNetworkAddress::HostName()` no longer has the port in it. `Port()` has it, as before.
- **Tested:** the split of host and port, 15 cases on the build computer. Not against a server.

## 2027-01-01 - Tracker: two older lock problems in folder windows (#6545)

Found by reading, in Haiku's code as well. Neither was seen in use.

- **A query with a relative date** ("today") is done again at the next minute, hour or day. Tracker's task loop did that, and locked the window while it held its own lock. When the thread that fills the same window asked for the next time at that moment, each waited for the other, and Tracker stood still. The window now gets a message at that time (`BMessageRunner`).
- **Looking for the window of a folder** reads the folder of every window without the lock of that window. A window that opened another folder in the same window deleted the old one meanwhile. `BPoseView` has a small lock for that now (`fModelLock`), for the five places that read it (`Represents()` and `CloseWindowAndChildren()`, closing duplicate windows, and an archive without windows) and the two places that change it.
- **Limits:** neither fault was made to happen, before or after.

## 2027-01-01 - Virtual machines: a virtio 1 device hears what R5 accepted (#5936)

- **Problem:** the driver wrote its choice of features to `device_feature`, which can only be read. The place for it is `driver_feature`. So a virtio 1 device never heard which features R5 uses. Haiku has the same code.
- **What changed:** the choice goes to the right place. A ring that is smaller than the device proposed is now told to the device as well.
- **Flush:** `virtio_block` accepted the feature for it and never sent one. A host may then keep writes in its cache, so they were lost when the host lost power. `B_FLUSH_DRIVE_CACHE` has the host write them now. This is for every virtio disk, also the older kind.
- The features are about devices with a PCI ID of 0x1040 or higher. The older kind, which QEMU uses for a disk and a network card, did not have this.

## 2027-01-01 - R5 Setup for Windows: your own file works without internet (#6415)

- **Problem:** R5 Setup has "I already have the file", but only on the last screen before the install. Without a connection to GitHub the check before it stopped, because it asked GitHub how large the image is. Once a file was chosen, there was no way back to the download either.
- **What changed:** when GitHub can't be reached, the check screen has the link as well. The size comes from the file itself: of an `.iso.xz` from its index, with the new tool `download size <file>`. After a choice the link says "Download R5 instead". That starts the checks again, as a download needs more disk space.
- As before, `SHA256SUMS` and `SHA256SUMS.sig` have to be next to the file.
- **Left in the issue:** how `sudo_server` compares the start entry, and the panel that was black once.

## 2027-01-01 - R5 Setup for Windows shows the name of the release (#5520)

- The overview had "R5 2026.1 · Build 10102", without "Alpha 1". R5 Setup takes the name from the tag of the release now (`r5-2026.1-alpha1-build10102`), so it does not have to ask GitHub for anything more.
- #5519 is not needed any more: Stop ends the download at once since #6436.

## 2027-01-01 - Appsolutely: the version and size of an app stay whole in a narrow window (#6010)

- **Problem:** the facts under the name of an app were cut to the same width. In a narrow window Koder showed "0.6…" and "494…".
- **What changed:** the rating, the version and the size keep more room than the category and the license. Those two are words, and they are on the Information card as well.

## 2027-01-01 - fatfixname starts (#5949)

- **Problem:** the tool that repairs wrongly encoded file names on a FAT disk needed `libkernelland_emu.so`. That is a library for Haiku's kernel tests and it is not in the image, so the tool did not start.
- **What changed:** it only used two functions of that library, for turning UTF-8 into UTF-16 and back. They are built into the tool now.

## 2027-01-01 - Disks with sectors of 4096 bytes: a new partition map clears the whole first sector (#5876)

- **Problem:** the first sector of such a disk is 4096 bytes, and only the 512 bytes of the table were written. An old partition map from an image for 512-byte sectors could stay at byte 512. R5 does not look there, but another program might.
- **What changed:** a new map writes the whole first sector, with zeros behind the table, in one write. This is the same for an MBR and a GUID partition map. A change in an existing MBR leaves the rest of the sector alone.

## 2027-01-01 - Disks over 2 TiB get a right protective partition table (#5875)

- **Problem:** a GUID partition map starts with a small old partition table that covers the whole disk, so that old programs leave the disk alone. Its size has 32 bits. On a disk over 2 TiB only the low 32 bits were written, so on a disk of 3 TiB it covered about 1 TiB.
- **What changed:** the size is `0xFFFFFFFF` when it does not fit, as UEFI asks.
- When the first sector can't be written, making the partition map stops there and says so. The result of that write was ignored, while the sector also holds the code that starts R5 on a BIOS computer.

## 2027-01-01 - FAT: files can be added to a folder that Windows gave its own icon (#5923)

- **Problem:** Windows sets the read-only bit on a folder with its own icon or view. R5 took it to mean that nothing may change in the folder, so a person could not add, rename or delete a file there.
- **What changed:** the bit counts for files only, as it already did on exFAT (#5703). R5 leaves the bit on the folder as it is.

## 2027-01-01 - Appsolutely: no Open button for a package without a program (#6382)

- **Problem:** every installed package had Open, also a library. A press gave "This package has no program to start."
- **What changed:** such a package shows a grey "Installed" in its place: in the search results, in a category, on its own page, in the list of versions and on the banner.
- The store sees it from the links in Deskbar's menu and the package each link belongs to (`SYS:PACKAGE`), so no package file is read for it. Open starts the same links.

## 2027-01-01 - The text console no longer writes to a picture that is gone (#6502)

- **Problem:** app_server gives the kernel's text console the address of its picture. After a crash of app_server the graphics driver removed that picture and did not tell the console. `consoled` then wrote to the old address. That ends in the kernel debugger, which writes to the same address, so the computer hangs without a line in the syslog.
- **What changed:** `radeon_hd`, `intel_extreme` and `virtio_gpu` tell the console before the picture goes. The console gets the firmware's picture back, if there is one. The console takes its lock while it writes, so the picture cannot be replaced halfway. The kernel debugger does not wait for that lock. The console also checks its size again, as the next picture can be smaller.
- **Also:** a console that could not be opened once, as there was no picture, can be opened again later.
- **Ported from** RenkuOS #2503 (DruSatori). In `intel_extreme` the console is told earlier than there, before the memory of the picture is freed.
- **And:** `virtio_gpu` removed the pictures of all 16 screens it can have, also of those that are off. With one screen that crashed the kernel at the moment app_server was gone. Haiku has the same code.
- **Limits:** the hang was not made to happen in R5.

## 2027-01-01 - Network shares: no folder stays behind, and a failed share is readable when selected (#6541)

- **A folder that stayed behind:** after R5 stopped, the folder of a share in `/boot/system/var/r5-shares` was still there while the share was not mounted. A file that somebody put in it landed on this computer and not on the server. `mount_server` removes such folders when it starts. One that has something in it stays, and the syslog names it.
- **Settings:** the red "failed" of a share was hard to read on the blue row of the selected share. It has the color of the other text there.
- **Not changed:** Settings still asks up to three times for the keyring "Network shares". The key store asks once for each kind of access (read, add, remove), for every program.

## 2027-01-01 - Play on: four small things from its review (#6557)

- **A paused film or a photo on the TV** kept the computer awake for ever. After half an hour of that, `cast_server` lets the computer sleep. Play on a paused film holds it awake again.
- **Settings, Find devices** called a device that does not say whether it has a picture a speaker, while "Play on" offers it for films. It also listed groups of speakers, which "Play on" leaves out. Both follow `BCastRoster` now.
- **A device that is found twice** in the "Play on" window got a new name only. Its second line, its icon and whether it can be chosen follow as well.
- **The Deskbar item** writes the time with the function of MediaPlayer, so a short film no longer shows hours.
- **Limits:** half an hour is a choice, not a measurement. Nothing of this was tried with a TV.

## 2027-01-01 - Try R5: the account without a password can get one, and sudo says why it refuses (#6610)

- **Problem:** Try R5 signs in with an account that has no password. Settings asked for its current password and then said "That password is not right.", whatever was typed, and `sudo` said "Sorry, try again.".
- **The first password:** "Change password…" in Settings, Users and accounts no longer asks for a current password when there is none. The lock has to be open. Otherwise any program could give the account a password by itself and use that with `sudo`; the lock asks a person for a Yes.
- **sudo** says "Your account has no password yet. Set one in Settings, Users and accounts." and does not ask for one. The administrator prompt says the same when such an account is chosen in it.
- **Not changed:** an account without a password still cannot use `sudo` or `su` (9 Dec 2026). The guest gets no password this way.
- **Shared code:** `r5_admin_has_no_password()` in `libr5admin.so` (`docs/LIBR5.md`). Login's own copy of that check is gone.

## 2026-12-31 - Writing to the raw disk of a disk image no longer cuts off its file

- **Problem:** after `dd of=/dev/disk/virtual/files/N/raw` the file behind that disk was only as large as what `dd` had written. Seen in QEMU on BFS and exFAT: 2.5 GB before, 256 MB after. The rest of the disk was gone.
- **Cause:** `FileDevice::Open()` opened the file with the flags of the program that opened the disk, so `O_TRUNC` emptied it. `O_APPEND` went through too, and would have written at the end.
- **What changed:** both flags are left out there. `FileDevice.cpp` is copied from Haiku for it.
- **Limits:** a file that was cut off does not come back.
- **Tested:** the file compiles with R5's compiler. The repair has not run in R5 yet.

## 2027-01-01 - The changelog of December had entries two and three times (#6556)

- **Problem:** merges of long-lived branches put blocks of old entries back in `CHANGELOG.md`, and the weekly script then moved them to the archive again. Week 50 had 987 entries, of which 338 are different ones.
- **What changed:** every entry is in the archive once, word for word. `scripts/changelog-archive.py` skips an entry that is already there, and one that is in a file twice.
- **Week 52** has moved to `docs/changelog/2026-W52.md`.
- **Tested:** the set of different entries is the same before and after, compared by text.

## 2027-01-01 - Test sticks: HDR on a computer with AMD graphics

- **Problem:** there was no stick that asks whether HDR for the desktop works on a real screen.
- **What changed:** `plant-m10-stick.sh amd-hdr` makes that stick: the stick of `amd-default` with the HDR check box shown in Settings, Display. On it `amd-check hdr` takes two starts. In the first, a person turns HDR on, and the command reads the log for the bits on the cable, waits 40 seconds, and turns the screens off and on. In the second it looks whether HDR came back, and a person turns it off. `check-pre-stick.py` checks the settings of the stick.
- **Tested on a real computer** with AMD graphics, its built-in HDR screen and a second screen: every step passed. The first stick asked for more than HDR; that is out.
- **Limits:** nobody measured the light, the colours or the battery.

## 2026-12-31 - What's new: build 10135

- **For users:** the new MediaPlayer (#6612), search in the Deskbar menu from the first letter (#6597) and a resolution for each screen (#6603).
- **Limits:** HDR (#6624) is not named, because it is off by default and has not been on a real screen yet.
- **Tested:** the changes in their own pull requests. Another size on a second screen with AMD's own driver also on a real computer with two screens (1 Jan 2027): 1280 x 720, back to 1920 x 1080, and again.

## 2026-12-31 - Programs that use thread-local data no longer crash when there is no room behind the stack (#6615)

gcc crashed on R5, and so did other programs that were started with `DISABLE_ASLR=1`, also a small one like `env`.

- **Cause:** the runtime loader keeps the thread-local data of programs and libraries behind the stack of each thread. It made the memory area of the stack larger for that. With `DISABLE_ASLR=1`, which gcc sets for its compiler, the commpage is right behind the main stack, so that failed. The loader then still gave out an address there, where no memory was.
- **Room from the start:** the kernel now gives every thread 1 MB of address space for this data when it makes the thread. Only the pages that are used take memory. Nothing has to grow any more.
- **A stack that the program made itself:** the loader wrote the data in the program's own memory behind that stack. Such a thread now gets a separate area for it, and has its whole stack for itself. This fault was found by reading.
- **What does not fit:** a library that is larger than the room, or larger than 64 KB and loaded while the program runs, gets a block of its own in each thread that uses it. If another library of the same load needs that data in the fixed room, it is put there. A library that can only work in the fixed room (initial-exec) and does not fit is refused: `dlopen()` and `load_add_on()` return an error. 128 KB is kept for such libraries that are loaded while the program runs. When there is no memory for a block, the program stops with that message.
- **Initial-exec libraries load:** the linker marks a library with initial-exec data (`DF_STATIC_TLS`), and the loader refused every library with that mark, with "Static TLS model is not supported". On x86_64 it now loads them. **Mistake:** the first version of this change left that refusal in, so its code for such libraries was never reached; the test in QEMU found it, the host test cannot.
- **Speed:** a call for thread-local data still takes no lock and does not look at the memory areas.
- **Limits:** the 1 MB holds the data of all images together, and nothing of it is kept back while a program starts. So a program does not start if its initial-exec data is more than 1 MB, and also if a small initial-exec library comes after other images that have almost filled the room. If a library with initial-exec data is loaded while other threads run, those threads do not see its first values, and can lose a value they wrote there (#6619). Until now the loader refused such a library, so this case is new. On ARM64 and RISC-V such a library is still refused. The block of an unloaded library is freed when the thread makes its next block, or when it ends.
- **Tests:** `scripts/test-tls-blocks.cpp` runs the real loader file with a forbidden page behind the room; it replaces `test-tls-generation.cpp`, whose code is gone. In R5: `scripts/tls-room-guest.sh`, with and without `DISABLE_ASLR=1`, and with gcc if the image has it.
- **Tested:** the host tests pass, also with the address, undefined-behaviour and thread sanitizers. The changed files compile with R5's compiler for x86_64. In QEMU, `tls_leak_test` passes with and without `DISABLE_ASLR=1`. **Not tested:** `tls_room_test` stopped at the refused library and has not run again since the repair, gcc has not run, and ARM64 and RISC-V were not compiled.

## 2026-12-31 - Network: a connection that is off stays off

RenkuOS found two faults in how net_server reads the saved settings (#6580). Neither was reproduced in R5.

- **A connection that is off** in the `interfaces` file came back when R5 started. net_server skipped it, forgot that, and then set it up as a card without settings. It now counts as done: it is listed, and it is down. The same holds for a card that is plugged in later, which also gets its saved fixed address now.
- **Wi-Fi networks listed with a connection** were never joined. The loop asked for a network without a name, and it ran before anything was scanned. They are now the first ones that the automatic join tries, after a scan. A listed network that needs a password and is not saved is skipped.
- **Settings, Connections:** turning a card on removes the "off" from the file, and Revert puts it back. Without that, a card that is really off could not be turned on for good. Changing the address of a card used to drop "off" and the listed networks from the file; Settings and the Network program keep them.
- **Found on the way:** when a card is gone, its settings go to another card. Every driver has a folder of its own, and the search went on in the next one, so two cards could get the same fixed address. Now one does.
- **Found on the way:** the list of what a "network" line in `interfaces` may hold had no end mark, so the reader went on into other memory.
- **The switch of a card (found in review):** the Wi-Fi page could not turn on a card that is "disabled" in the file. It only set the card's "up" flag: no address was asked for, and the "disabled" stayed. The kernel also lets only root set that flag (`Interface::Control()`), and Settings runs as the signed-in person, so by the code this switch and the one on Connections could not work at all. That was not tried on a computer. Both now ask net_server (`kMsgSetInterfaceUp`). It takes "disabled" out of the file and sets the card up as saved. For a Wi-Fi card the person must be an administrator, as for saving a network. For other cards the lock must be open, as before.
- **A lost card that comes back** kept the defaults until a restart when its settings had gone to another card. net_server now forgets that as soon as the other card is unplugged or has settings of its own.
- **Not changed:** turning a card off in Settings still lasts until R5 stops. It is not written to the file.
- **Limits:** a standard account cannot turn Wi-Fi on or off. When the lost card comes back while the other card still uses its settings, it gets the defaults, and any later change of the `interfaces` file gives it its own settings too, so both then have the same address.
- **Test:** `scripts/net-disabled-root.sh`, with two cards (`TRTEST_NIC2` of `scripts/qemu-tracker-cleanup.py`).
- **Tested:** the changed files compile with R5's compiler, and the script passes in QEMU: a connection that is off stays off. **Not tested:** the listed networks, which need a computer with Wi-Fi, because QEMU has none. The switches in Settings and a card that is plugged in have no test.

## 2026-12-31 - Restarting the network after a card was removed no longer stops R5 (#6621)

- **Problem:** net_server stopped, both network cards removed with `ifconfig --delete`, net_server started again: the kernel stopped with a page fault in the `ipv6` add-on, in `JoinGroup()` or `LeaveGroup()`. In QEMU this happened in 2 of 4 runs of an older image and in 3 of 3 of a newer one. The change of #6606 is not the cause.
- **Cause:** a multicast group keeps a pointer to its interface, without a reference. Neighbour discovery could not leave its groups when a card was removed, because the interface is marked busy at that moment, and sockets of programs stayed in theirs. The interface was freed, and the next join or leave of any group read it. IPv4 has the same pointer. It did not crash, because every IPv4 join and leave forgot to give back a reference, so a removed interface was never freed; the same card could then not get an IPv4 address again.
- **Changed, the groups:** the network stack tells IPv4 and IPv6 that an interface goes, while it still exists, and they leave all groups on it (`net_interface_listener`, at the end of `net_stack_module_info`). After that no group can be joined on it. The groups of a socket now change under the lock of the groups; for IPv6 that was only a part of the work. IPv4 gives its references back. The IPv6 `multicast.cpp` and `multicast.h` are now in `distro/rest`; the filter mode was not initialised there.
- **A removed card can be added again at once:** the kernel refused it for as long as anything still had a reference to the old interface, such as an open TCP connection or a packet that nobody read yet. ARP and neighbour discovery kept their packet handlers at the card until then, and a card has one handler for each type of packet. They now let go when the card is removed. In QEMU, cards did not come back after the second restart of net_server. The IPv4 references above fit that: the mDNS service in net_server joins a group as soon as a card has an IPv4 address. This was not seen in R5 itself.
- **An old interface is freed in a thread of its own:** the last one to use it can be a TCP connection that closes, a timer, or the thread that hands out the packets of that same card. Freeing it there could freeze the network, or free the card under its own thread. A review found this before it was built. The stack module is never unloaded any more, because that thread could not unload its own code; it was not unloaded in practice either, as the loop interface always uses it.
- **Routes** to an interface or an address that was removed are refused, and are removed once more at the end.
- **Also from the review:** ARP and neighbour discovery drop the entries of a removed card, and do not send for it any more. ARP knew at most 32 cards.
- **net_server** writes to the syslog when the kernel refuses a card. Before, that went to a place nobody sees.
- **Changed, other places that kept an interface or an address too long:** the route from `get_device_route()` now keeps the interface; an interface or an address that two callers remove at the same time is removed once; an interface that is being removed can't be set up or get an address; an interface that was never up takes its routes along; a link socket put its device twice; ARP published a record before it was filled in.
- **Also:** neighbour discovery no longer answers a request that has one of our own addresses as its sender. The answer would stay in a queue with a pointer to a stack that is gone. Any computer in the same network could send one.
- **Tested on a PC:** `scripts/test-net-remove.sh` links R5's real interface, routing, IPv4, IPv6, ARP and neighbour discovery code, built with R5's compiler, and runs it on Linux. All checks pass. The code from before stops with a memory fault while a group is joined, and fails in the IPv4, route, never-up and still-in-use parts, too. The version from before the review fails in the parts for a closing connection, a packet, a late route and card number 40.
- **Tested in QEMU:** `scripts/net-delete-root.sh`, with six rounds of 3 seconds and two of 1 second and `ping` all the time. R5 did not stop, and both cards came back with an address in all eight rounds.
- **Not tested:** the part of that script with a TCP connection that stays open over the removal. It could not open one, because R5's bash has no `/dev/tcp`; it uses `nc` now and has not run again. The test on a PC has one thread, so it does not show what happens when two programs do this at the same moment. The changes to link sockets, the order in which ARP publishes a record, the line in the syslog and the request with our own address were only read and compiled.
- **Limits:** the loop interface and tunnels still keep their packet handler until nobody uses the old interface, so a tunnel with an open connection can't be added again until that is closed. That and other older faults nearby are in #6622.

## 2027-01-01 - Settings, Display: the HDR check box works

- **Problem:** on the first real screen with HDR, a click on "On" did nothing: no change of the picture, no question and no error.
- **Cause:** `DisplayView::AttachedToWindow()` did not name the page as the target of the check box and the brightness slider. A control without a target sends its message to the window, and the Settings window does not know these messages. The log of that start has no line about HDR at all, so app_server was never asked.
- **What changed:** both controls have the page as their target, like the others on it. The other pages of Settings were searched for the same mistake; there is none.
- **Tested on a real computer** with AMD graphics, its built-in HDR screen and a second screen without HDR: the check box turns HDR on (1920 x 1080, 10 bits), it stays on for 40 seconds and after the screens were off for 5 seconds, it comes back by itself after a restart, and it goes off again with the ordinary picture back.
- **Limits:** QEMU has no screen with HDR, so the row with the check box is never there. Nobody measured the light or the colours.

## 2026-12-31 - HDR, step H3: the desktop on a screen in HDR (off)

- **What changed:** app_server can show the ordinary desktop on a screen in HDR. A new last step, apart from the compositor, turns what changed in the picture into BT.2020 with the PQ curve in 10 bits (`HDRScreen.cpp`, `hdr.comp`). The accelerant shows that picture, the pointer gets the same colours, and the kernel debugger can write on it. The design is `docs/design/HDR.md`.
- **Settings, Display:** the row "HDR" has a check box "On" and, while it is on, a slider "Brightness" on the same line (owner's choice). The check box waits for the lock; turning HDR on asks to keep the picture and goes back after 12 seconds. The slider is for the person and works at once.
- **Off by default:** without `gpu_hdr_desktop true` in the settings of the graphics driver the row stays "HDR: Supported". With HDR off, app_server only looks at one number after each copy to the screen.
- **Ways back:** a new mode, sleep, a failing card, an old full-screen program (`BWindowScreen`), Safe mode, and a start that did not get far with HDR (section "H3 as it is written").
- **After a review of the code:** when the display does not take the ordinary picture back, R5 asks three times, the driver turns HDR off on all screens, and Settings shows the error. A screen that cannot have HDR any more does not stop the others. HDR that fails four times in an hour stays off until somebody turns it on. Storing HDR, or anything else that is no place of a screen, does not set the mode of another screen again. The colours of the pointer are worked out once for each brightness, and R5's own driver for AMD refuses a 10-bit screen buffer.
- **Limits:** the ordinary desktop only; a film or a game in HDR gets no brighter light yet (H4). It uses more memory traffic and power while it is on. After a start that does not get 30 seconds far with HDR, also because the computer was switched off, HDR stays off until somebody turns it on in Settings. The new texts are not translated yet.
- **Mistakes, found before a build:** the makers' drivers refused a screen buffer from a program that does not say the format, as R5's own screen test; that is an ordinary picture again. And app_server had no monitor key for the main screen, so HDR would never have started there.
- **Tested on a PC:** `scripts/test-hdr-shader.sh` runs the shader on llvmpipe: every number is within one step of 1023 of the standards. The host tests of the screens, of Linux's screen code and of the drivers pass (`test-r5-screens.cpp`, `test-display-edid.c`, `test-linux-screen.sh`, `test-linux-amdgpu.sh`, `test-linux-i915.sh`, `test-linux-layer.sh`). The changed files of app_server and Settings compile with R5's compiler.
- **Not tested:** nothing of this has run in R5, in QEMU or on a real screen. No picture in HDR was seen.

## 2026-12-31 - HDR, step H2: the makers' drivers can send a picture in HDR (off)

- **What changed:** the calls between the accelerant and the makers' screen drivers (`r5_screen_calls.h`, version 7) know a 10-bit picture and the settings of HDR: BT.2020, the depth and the note about the light. The answer says how many bits really go to the screen, because `amdgpu` takes 8 when 10 do not fit and does not say so. The design is `docs/design/HDR.md`.
- **Nothing stays behind:** every commit puts the settings of each connector right, also of a screen that goes off and when app_server ends. Linux keeps them until somebody writes them.
- **For every maker:** what a card can do is asked from its driver and the screen; there is no list. The depth is read back on AMD only.
- **A test picture:** `gpu_hdr_test true` in the settings `radeon_hd` (AMD) or `intel_extreme` (Intel) shows one for ten seconds, and then the desktop comes back by itself (`distro/graphics/gpu-driver/README.md`). It comes once for each time that the settings are written, and only after the start has passed its checks. The log lines start with `radeon_hd: HDR test:` or `intel_extreme: HDR test:`. Off by default. Without that line no screen gets HDR.
- **Limits:** app_server and Settings do not use it yet. `i915` does not tell its depth yet. The screen goes black for a moment at each change.
- **Tested on a PC:** R5's screen code on Linux's own DRM with a made-up card, with new cases for HDR (`scripts/test-linux-screen.sh`, also with the address and thread sanitizers); Intel's screen code on its made-up panel; AMD's driver on its made-up cards, 43 of 43 starts, with sleep; and `amd_gpu` and `intel_gpu_screen` compile and link against Haiku's kernel.
- **Not tested:** nothing of this has run in R5, in QEMU or on a real screen. No test picture was seen.

## 2026-12-31 - Settings, Display says when a screen can show HDR

- **Problem:** nothing in R5 told whether a screen can show HDR. R5 decoded only the first block of a screen's EDID, and the facts about HDR are in a later one. This is step H1 of `docs/design/HDR.md`.
- **What changed:** `r5_display_edid_hdr()` in `libr5display` reads them, the same for every maker. The accelerant passes them on with the new private hook `R5_GET_DISPLAY_HDR`, and Settings, Display shows the row "HDR: Supported" as the last one of the selected screen (owner's choice). The design no longer begins with a recording from Linux, because R5 runs the makers' own drivers; the measuring is done in R5 in H2 and H3.
- **Limits:** it is only information. The desktop is not shown in HDR yet. A screen whose driver does not give its EDID to R5's screen code, as in Safe mode and in QEMU, never has the row. The new texts are not translated yet.
- **Tested:** on a host, `scripts/test-display-edid.c` with the blocks of two real screens and with damaged and cut-off ones, also with the address and undefined behaviour sanitizers, and `scripts/test-r5-screens.cpp` for the hook. The changed files compile with R5's compiler. Not run in R5 yet: neither the row nor the hook on a real screen.

## 2026-12-31 - The new MediaPlayer

The owner's design of 18 November, with the choices of 31 December. The approved picture is `docs/design/mediaplayer-mockup/`.

- **Controls:** one row of buttons of one size (previous, play, next, stop, and full screen with a film), the place in the file above them, the volume and "Play on" at the right. The time that has passed is at the left and what is left at the right; a click on that shows the whole length. The place and the volume are the new `BAppearanceKit::BThinSlider` (libr5ui). In a narrow window the peak meter goes first, then the volume gets shorter, then Stop goes.
- **Music:** the cover, or the icon of the file, with the title and under it the artist and the kind of file. While a TV or speaker plays the song that line says where. A cover inside a song counted as a film: `AVFormatReader` now marks it (the bool `cover` in the metadata of the track), and a song with a cover opens as a song: the player leaves covers, the poster in a film and a picture beside a song out of the video tracks (`MediaFileTrackSupplier`), so nothing decodes them as a film. Before, it always took the first video track, also when that was a poster.
- **Full screen:** the controls are a window of their own over the film (`FullScreenBar`), dark in every theme, on glass with a graphics card. It fades out after 3 seconds without the mouse, or after 6 when the mouse lies still on it, counted from the last move of the mouse (the view looks twice a second, so it can be up to a second later). Before, the controls slid over the film as a part of the window.
- **File info:** a card with the cover or icon, the name and the length; the place of the file wraps instead of being cut off; an HDR film says that it is shown as an ordinary picture. The bit rate is in kb/s (a thousand bits): it was a number of bits with the label KB/s.
- **Peak meter:** off, with a checkbox in the settings. While it is off nothing listens to the sound.
- **Threads:** the bar in full screen has a thread of its own. The player window only posts messages to it, and quits it before the playlist and the controller go. `MainApp` quits it first when the whole program quits, because a window that refuses to quit would stop that, and makes no new one while it quits. A cover is read in a thread; the program waits for it at the end, and it stops at its next step.
- **Changed with it:** a song in a playlist leaves full screen, where nothing was to be seen. In full screen the window is not "always on top"; that comes back after it. After the last song or film the player goes back to the start, as with Stop; before, the time said 0:00 while the line was still full.
- **The catalogs** were brought up to date by a script with the functions of `scripts/catalogs.py`, without a build. The next build's export has to give the same texts.
- **Tested:** in QEMU without a graphics card: a song with a cover, a film in a window, seeking, the bar in full screen, and Alt+Q in full screen while playing. A script also opened a song with a cover eight times and quit 0.1 to 0.8 seconds after MediaPlayer answered: exit code 0 each time, no MediaPlayer left and no crash report. **After that test, only compiled:** the time after which the bar goes (about 6 seconds in that test), the start after the end, and in File info the whole path, kb/s and the length. **Not tested:** the glass over a film that the graphics card shows, and "Play on" with the new controls.

## 2026-12-31 - The headers and libraries to build a program are part of R5 (#6609)

- **Problem:** `pkgman install haiku_devel` said "Name not found". The installation medium did have `haiku_devel` and `makefile_engine`, in `/boot/_packages_`, but R5's installer does not offer that folder and does not copy it, and no package source has them.
- **What changed:** both are installed packages of the regular image (the owner, 31 Dec 2026), with `make` and `mkdepend`, which `makefile_engine` asks for. They moved from `_packages_` (`OptionalPackages`): with a package in both places, the check at the end of `build_haiku_image` stops the build, which happened in the first try. Together about 5 MB. They have to be of the same build as the system; an R5 update already brings every package of the build.
- **Limits:** the compiler still comes from HaikuPorts (`sudo pkgman install gcc`), and it does not work on R5 before #6615 is repaired. The minimum image does not have them. GCC 13.3 and binutils are still in `_packages_` on the medium.
- **Tested:** not yet; with the next image.

## 2026-12-31 - FAT: a computer without free memory no longer stops R5

- **Problem (#6578, RenkuOS #2509):** for every file, the FAT driver asks the kernel for a file cache and a file map, and did not look whether it got them. Without memory it got nothing and went on, and the first read or write used an address of zero in the kernel. A file or folder that could not be opened for lack of memory was also reported as "not found", which a program can take for "make a new one".
- **What changed in FAT:** the driver makes the map first, then the cache, and gives an error when one of them is missing. A new file that cannot be finished is taken off the disk again; before, an empty file could stay behind. When the entry cannot be removed either, the empty file stays and can be opened later. The error is now "out of memory", not "not found". `deget()` in the BSD part checks its memory too, and so does a new folder.
- **Moving and removing a file needs no new memory in the inode map (`vcache.cpp`).** The old code took the entry out, freed it and asked memory for a new one. When that failed, the number of an open file was gone and could go to another file. Now the entry itself moves. R5 has its own copy of `vcache.cpp` for this.
- **Map first, everywhere:** the kernel keeps a reference of its own to a cache once it is made. When the map came second and failed, that cache stayed in memory for good. exFAT, UDF, btrfs, UFS2, ext2 and BFS now make the map first too (found in review).
- **The same mistake elsewhere:** exFAT, UDF, ISO 9660, btrfs and UFS2 did not check either. They now refuse the file with "out of memory". UDF also lost the map when it had no cache. BFS, ext2 and NTFS already checked, and NFS4 gives an error for each read and write of a file without a cache.
- **Limits:** a new folder whose node cannot be made stays on the disk, on purpose: freeing its cluster could give it to a file while an entry still points to it.
- **Tested on a PC only:** `scripts/test-fat-vcache.cpp` compares the inode map with a simple one over 20,000 random changes, a quarter of them without memory. The old file fails it, the new one passes. The changed files compile with R5's compiler. **Not tested:** nothing ran in R5. The crash was not reproduced: nothing in R5 can take the memory away from one driver. `scripts/fat-move-root.sh` checks the ordinary use in QEMU.

## 2026-12-31 — Stack and Tile: windows that close while they are used (#6576)

**Problem.** Stack and Tile kept pointers to windows that were closed, and app_server used them later. Then the whole desktop goes down. Found by reading the code after Haiku's `2733eb2f35`; not reproduced here. These cases are repaired:

- the window that is being dragged with the Option key closes;
- the window or group where it would snap to closes, is hidden or gets another shape;
- a window that was moved by its program during such a drag remembered a place to snap to, and used it at its own next drag;
- the active window of a group closes, and Option with Page Up or Page Down then goes to that group;
- a window went from one group to another with `BWindowStack::AddWindow()` or a saved group. The first group kept it in its list.

**Changed.** A group forgets its active window when that leaves, as in Haiku. All places to snap to are forgotten when a window leaves its group, when a window closes and when the drag ends. If another window closed, the search for a place runs again and the drag goes on. A window that enters a group first leaves the one it was in. `GroupIterator` skips a window for which there was no memory.

A window that is to come after itself in a stack is refused (found in review). The search for its place never ended, and app_server stopped. A saved group that names the same window twice in a row got there; that entry is skipped now.

One part is not as in Haiku. There, the dragged window snaps at the moment that any window closes, and is made active. When the closed window is the dragged one, `Desktop::ActivateWindow()` puts it back into the lists of windows, just before it is deleted. R5 does not snap then.

The files `SATGroup.cpp`, `SATWindow.cpp`, `SATWindow.h`, `StackAndTile.h`, `Stacking.h` and `Tiling.h` are now in `distro/rest`.

**#2829** (Haiku #17661) is a crash report about Stack and Tile without any detail in our issue. These faults can give such a crash, but nothing shows that it is the same one. It stays open.

**Tested.** Compiled only. `scripts/stack-tile-close-guest.sh` with `stack_tile_close_test` is ready for QEMU and has not run yet.

## 2026-12-31 — BFS: reading a page of a file that the same thread has locked (#6577)

**Problem.** `bfs_io()` takes the read lock of the file, and another thread releases it when the disk is ready. That does not work when the caller already has the write lock of that file: the count of the lock goes wrong and the kernel stops, or the file stays locked. Not reproduced here. Haiku found the same in `9d5d73b3f0`.

**Where R5 can get there.** Found by reading the code; both need a page to leave memory at the wrong moment, so they are rare.

- `Inode::WriteAttribute()` read the data of the program a second time for the index, after the folder of the attributes was made. Making that folder locks the file. When the data is a mapped part of the same file and its page is not in memory, the page fault asks BFS for that file again.
- A live query that names two attributes. To make space in the inode, BFS can move one of them to a file of its own in the same transaction, which locks it, and the query then reads it.

An ordinary write is not one of them: it lets go of its locks before it uses the file cache.

**Changed.** `bfs_io()` returns `B_UNSUPPORTED` when the caller has the write lock, and the VFS then reads or writes the pages in the same thread, where the lock may be taken again. `WriteAttribute()` copies what the index needs before anything is locked. That also takes away a wait for ever: another thread could be reading that same page and wait for the lock. An address that is not valid is now refused before the attribute is changed.

FAT, exFAT, btrfs, UDF and ISO 9660 were looked at for the same mistake. FAT and exFAT let go of their lock before they use the file cache, and the others only read. They are not changed.

**Tested.** Compiled only, plus the BFS host tests (`scripts/quality/host-tests.py --only bfs`), which pass; those do not run `bfs_io()` itself. `scripts/bfs-attr-mapped-root.sh` with `bfs_attr_mapped_test` is ready for QEMU and has not run yet.

## 2026-12-31 - Kernel: fork() and memory areas, threads that exit under a CPU-time timer, and a forced unmount that ends

Three faults that RenkuOS described or repaired. None of them was reproduced in R5; they were found by reading.

- **fork() with a locked area (#6574):** the copy of a locked area always got a cache that can go to swap, while the parent's cannot. When only one of the two is left, the kernel merges the caches, and it stops (panic) when they are of two kinds. The copy is now of the same kind as its source.
- **A clone that fails (#6574):** `clone_area()` marked the source area as shared before it was sure of the clone. When a later step failed, the mark stayed, and the next `fork()` shared the memory where it had to copy it. The mark is now set at the very end. RenkuOS takes the write lock of the source's address space for the whole clone. R5 does not: it sets the mark under the read lock and the lock of the cache. `fork()` reads the mark under that same cache lock.
- **Found on the way:** when an area could not be given to another team (`_kern_transfer_area()`), it stayed open to clones by every team. Its rights are now put back.
- **Threads and timers (#6575):** `thread_exit()` changed the CPU-time timers and the thread list of a team under the lock of another team, the kernel's. Another processor could change the same timer at that moment. It now holds the team's own lock, and changes to the kernel team's lock before the thread moves there. It never holds both.
- **Forced unmount (#6579):** `unmount -f` closes the open files and then waits until nothing uses the volume. A running program that was started from it, or a mapped file, is not an open file, so that wait never ended, and nothing else could be mounted or unmounted. It now gives up after 10 seconds with "busy", and killing `unmount` ends it at once. The volume then stays mounted and works, but the files that were open on it stay closed. When the disk itself is gone, it waits as before.
- **Shares at log-out:** mount_server unmounts a person's shares by force. It now tries that up to three more times while the share is busy, because Login ends the person's programs at the same time.
- **Disk images at log-out:** these had no second attempt, so an image with a running program stayed mounted until the next sign-in or log-out. The forced unmount is done once; after that mount_server tries an ordinary unmount after 3 seconds, and then less often, up to once a minute, until it works.
- **Tests:** `fork_area_test`, `cpu_timer_thread_exit_test` (from RenkuOS) and `forced_unmount_test`, all run by `scripts/kernel-fork-timer-unmount-root.sh`.
- **Tested:** the changed files and the tests compile with R5's compiler. **Not tested:** nothing ran in R5 yet, the later attempts at log-out (shares and disk images) have no test, and neither has a disk that is pulled out during the wait.

## 2026-12-31 - The icons in Settings no longer have the wrench

- **Problem (the owner):** Haiku's preferences wrench lay over the lower left of the icons in Settings and covered the pictures.
- **What changed:** no icon in Settings has it now: the home cards, the category pages, the pages and the page index that the Deskbar's search reads. `r5_settings_apply_prefs_overlay()`, `SettingsIcon.cpp` and `overlay-prefs.hvif` are gone; `r5_icon_apply_overlay()` of `libr5icons.so` stays. Online accounts keeps the people on its globe.
- **Two pairs were then the same:** System and Display, and Information and About R5. The owner chose the motherboard of Device Manager for System and the processor of CPU Info for Information. Settings has copies of them, as the minimum image does not have those programs.
- **The page index:** Settings writes it again when `settings-index` is newer too, not only when a page add-on is, so the Deskbar does not keep the old pictures after an update.
- **Tested:** all page and category icons beside each other at 24, 44 and 48 pixels, on light and dark, outside R5. **Not tested:** nothing is built or seen in R5 yet.

## 2026-12-31 - Five Settings pages have an icon of their own

- **Problem:** in Settings, Theme and Fonts both had the glasses of Haiku's Appearance, Connections and Discovery the icon of the Network category, and Game controllers the icon of Devices.
- **What changed:** Theme is a window that is half light and half dark, Fonts the blue A of Haiku's FontDemo, Connections a network switch with cables, Discovery a radar, and Game controllers a light controller (owner's choice from sketches). They are in `distro/settings/page_icons.inc`, written by `scripts/generate-settings-page-icons.py`, and `module_page_icon()` draws them. The Deskbar's search takes them from the index that Settings writes. They are in `icons/` too, which now has 157.
- **Tested:** the scripts' own checks; at 32 pixels the black line goes round the whole edge of each icon. **Not tested:** nothing is built or seen in R5 yet.

## 2026-12-31 - Intel's own driver has the screens too, by default

- **What changed:** `intel_gpu_screen` is in the image, and on without a setting for every Intel card that `r5_gpu_maker.h` has on (owner, 31 Dec 2026). Intel's own driver then runs the built-in panel and the other screens, renders, and can let the card sleep. Until now `intel_extreme` had the screen there, with `intel_gpu` rendering beside it.
- **`intel_extreme` stays** for the cards that are off, in safe mode, with `gpu false` or `gpu_maker_screen false`, when a card of another maker shows the firmware's picture, and for a card on which Intel's own driver did not pass the checks at the start. Then `intel_gpu` renders beside it, except in safe mode, with `gpu false` and on a card that is off. Nobody sees a message; the log says why.
- **One driver has the card,** in whatever order the kernel loads the three. `intel_maker_screen.h` said "no" without a file of settings, and did not look for a card of another maker, while `intel_gpu_screen` itself does. With both on, a laptop whose picture is on another card would have had no driver at all for the Intel one. Both ask the same question now (`r5_gpu_picture.h`).
- **On by default with it:** the compositor's copy goes straight into the picture of the screen, and with one screen each picture comes with a flip. On the test stick a setting turned these two on. `false` still turns one off. The other three settings of that stick were already the default for such a card, so Mesa stays as it is.
- **Turned off stays off:** Device Manager named `intel_gpu` as the driver of a card that `intel_gpu_screen` runs, so "Turn off driver" would have turned off the wrong one. It names the right one now. Who turned `intel_gpu` off before this does not get the same core back through `intel_gpu_screen`: `intel_extreme` has the card, and the processor renders.
- **An update no longer takes the driver away:** after an update and before the restart, a crash of app_server made the kernel load the driver's new file. `intel_gpu_screen` takes the card once in each start, so there was no driver and no picture until the restart (read in the code, not seen). The makers' drivers now stay in memory until the computer restarts (`r5_driver_stays`, `legacy_drivers.cpp`). `amd_gpu` and `intel_gpu` stay as well: the new file is for the kernel of the next start.
- **Settings, Display** no longer says that the driver did not start when it only waits for a restart, as after a changed setting.
- **Licences:** `LICENSES/Linux-graphics-core-Intel.txt` now covers the 905 files with the screen code, 360 more. All are under a free licence; the build checks that.
- **Test stick:** `plant-m10-stick.sh hang` plants no setting for the driver any more, only `gpu_debug true`, so it tests what every R5 does. `intel-next extreme` gives one start to `intel_extreme` to compare, and `intel-next again` lets Intel's driver try again after a bad start.
- **Seen on a real card before this change,** with settings: `8086:9b41`, the panel and an HDMI screen together, a smaller size and back, and four times the card's sleep.
- **Limits:** when Intel's driver fails after it took the card, the screen can stay dark in that start. That can happen twice; from the third start on `intel_extreme` has the screen. When the fault is in the engines, `intel_gpu` can freeze that third start too; it then has one try and not two, and from the fourth on the processor renders. Before this the picture stayed. When the disk is full, the firmware's picture stays in that start. There is no sound over HDMI and DisplayPort with this driver (#6461).
- **Tested on a PC only:** the new test `test-intel-one-driver.cpp` loads the three Intel drivers in all six orders, in 22 cases: with and without settings, safe mode, a start that failed, a missing file, a card that is off, and a second card. Exactly one has the screens each time; when the core fails with the card in its hands, nobody takes it over in that start. All 67 host tests pass. `intel_gpu_screen`, `intel_gpu`, `amd_gpu`, `intel_extreme`, `radeon_hd`, app_server and the accelerants compile and link against Haiku's kernel. The made-up cards still start, of Intel with the screen code and of AMD. `intel-next` ran on a PC in each kind of start, also as somebody who is not root.
- **Not tested:** an image with this, a start without any setting on a real card, and every Intel card except `8086:9b41`.

## 2026-12-31 - Appsolutely: the check for apps from other makers

- **What it does:** nothing for people who use R5 yet. A maker who wants to put an app in Appsolutely gets a program that says what is wrong with the app's folder, which file, and how to repair it. GitHub will run the same program for a pull request.
- **Where:** in the local repository `appsolutely-apps`, which is not public: `check/check.py`, its tests, the workflow, `docs/recipe.md`, and clearer steps in the README. The owner decides when it becomes public.
- **Here:** `scripts/appsolutely-names.py` writes the list of names that are taken, about 20,000, from HaikuPorts, R5's own apps and R5's programs and libraries. `docs/design/APPSOLUTELY-MAKERS.md` says how the check works and what the build on GitHub (S3) needs.
- **Limits:** the check reads a recipe as text, so a person reads every line that is more than `NAME="text"`. A pull request can change the workflow for its own run; the person who merges looks at the list of changed files.
- **Tested on a PC:** 57 tests with good and bad submissions pass on Windows (Python 3.15; the two tests with links and pipes can't run there) and in WSL (Python 3.14, all of them), in about 10 seconds. One real download from GitHub went well. The commands of the workflow ran on a merge commit on this computer. **In R5 in QEMU,** build 10134: the 57 tests pass in 7 seconds, and the example app Tally counts, resets and remembers its number. It was compiled by calling the parts of the compiler by hand. **Open:** `make`, the recipe and HaikuPorter cannot work on R5 until #6609 (two packages that cannot be installed) and #6615 (the compiler crashes) are repaired. The repository stays private until then. **Not tested:** the workflow on GitHub, and a package that HaikuPorter made.

## 2026-12-31 - A design for apps from other makers in Appsolutely (documents only)

- `docs/design/APPSOLUTELY-MAKERS.md`: how somebody outside the R5 team gets an app into the store. The maker sends in the source on GitHub, a check says what is wrong, R5 builds the package, and a person looks at every version. It also says what an ordinary package may not do, and why.
- A line "Works on" on the page of an app names R5, Haiku, RenkuOS and air/OS (the owner's wish), with the answer that the maker gives when the app is sent in; the check compares it.
- Two mockups in `docs/design/appsolutely/`. Nothing of it is built.

## 2026-12-31 - Settings, Display: a second screen gets its own sizes

- **Problem (the owner):** on a laptop with an HDMI screen and Intel's own screen code, the size of the laptop's panel could be changed. For the HDMI screen, Apply said "Couldn't set the screen mode. Invalid Argument".
- **Cause:** `AS_GET_MODE_LIST` in app_server read the id of the screen and did not use it. It always gave the modes of the main screen, so Settings offered the panel's modes for the HDMI screen, which refused them. The comment in Haiku's code says "TODO: use this screen id"; Haiku has one screen. This is the same with every graphics driver.
- **What changed:** the list of modes, `BScreen::ProposeMode()` and `BScreen::GetPixelClockLimits()` ask the screen that the program means. The name of the graphics card, the timing constraints, the retrace semaphore and the power state still come from the main screen.
- **Also:** `R5OutputHWInterface` made its list with `malloc()`, and app_server frees it with `delete[]`. It uses `new[]` now, as the main screen does.
- **Tested:** in QEMU with R5's made-up second screen: the first screen offers 1280x800 and the second 1280x720, each its own. Not tested yet: choosing a size on a real HDMI screen.

## 2026-12-31 - OpenGL programs no longer crash on a bitmap's address (#3968)

- **Problem:** Settings crashed when somebody switched quickly between Flurry, GLife and Gravity (QEMU, no graphics card). It still did with Mesa 26.3.2-18, the repair in the entry below.
- **Cause:** without a graphics card, Mesa renders an OpenGL window straight into a `BBitmap`. It asks for memory at a multiple of 64 bytes, and its generated code needs a multiple of 16. The app_server handed out bitmap memory to the byte (`ClientMemoryAllocator`), so where a bitmap began depended on the sizes of the bitmaps before it. In the report the four threads were at addresses inside `server_memory` that are a multiple of 8 and not of 16. Every OpenGL program could hit this.
- **What changed:** the app_server rounds each block up to 64 bytes, so every bitmap in that memory begins at a multiple of 64. It costs at most 63 bytes for each bitmap.
- **Limits:** a program that makes a `BBitmap` in an area of its own still chooses the address itself. Mesa does not do that.
- **Tested:** the fault was repeated on Linux with Mesa 26.0.8's llvmpipe: with the window's memory moved by 4 or 8 bytes, its threads stop with a general protection fault at one address in generated code, as in the report; moved by 0, 16 or 32 bytes it renders. In QEMU without a graphics card, on an image with this repair and Mesa 26.3.2-18: Flurry, GLife and Gravity in turn, 0.6 seconds between the clicks, 30 switches. Settings stayed open with no crash report, and all three previews showed their picture afterwards. Before the repair it crashed within a few switches. GLTeapot was resized four times without a crash. Not tested on a computer with a graphics card.

## 2026-12-31 - OpenGL windows no longer become multisample by accident (#3968)

- **Problem:** the first crash report of #3968 has llvmpipe's threads in `lp_rast_triangle_ms_1` and `_ms_2`, which are only for multisample. R5 has no multisample windows.
- **Cause:** Mesa's `hgl_get_st_visual()` fills a struct that lies on the caller's stack, but never sets the number of samples and adds bits to a mask that nobody cleared. With a leftover number above 1, Mesa renders the window as multisample into textures with one sample.
- **What changed:** `distro/mesa/patches/haiku-egl-visual.patch` clears the struct first, for all three callers. `MESA_REVISION` is 18. `build-radv.sh` also makes its build folder again when the worktree it was made from is gone.
- **Limits:** on a real Intel graphics card GLife ran with this Mesa (31 Dec 2026). It has not run on a real AMD card yet.
- **Mistake:** this was first named as the cause of the crash. It is a real fault, but it did not stop the crash; the entry above has the cause.
- **Tested:** in QEMU, on an image with Mesa 26.3.2-18 but without the app_server repair: the threads no longer go through the multisample functions, and Settings still crashed.

## 2026-12-31 - GLife shows its game again (#3968)

- **Problem:** the preview of the GLife screen saver was only white (QEMU, no graphics card). Upstream ticket: Haiku #20340.
- **Cause:** `GLifeView` had a `Draw()` of its own with OpenGL calls. Since libglvnd, `BGLView::Draw()` is what puts a finished frame in the window, so GLife's replaced it and no frame was ever shown.
- **What changed:** GLife's function is now `_DrawFrame()` and no longer replaces `BGLView`'s. The angle and the step count start at 0; they had whatever was in memory. The view is black until the first frame.
- **Also checked:** every class in the tree that is a `BGLView`. Flurry, Gravity, GLTeapot and Haiku3D do not replace `Draw()`, and glut calls `BGLView`'s from its own. The places that stop a screen saver (the runner, the Settings page, `screen_blanker`) wait for the thread before they delete the view, and unload the add-on last. Nothing changed there.
- **Tested:** the changed files compile with R5's compiler, and GLife's class now points at `BGLView::Draw()`. In QEMU without a graphics card the preview shows the game, both sliders work, and the full screen test renders and ends with Escape. Not tested on a computer with a graphics card.

## 2026-12-31 - AMD's and Intel's own drivers are on by default for the cards they know

- **What changed:** `amd_gpu` and `intel_gpu` were on for one card each. Now they are on for every card that AMD's `amdgpu` or Intel's `i915` knows, except the families that `r5_gpu_maker.h` turns off, each with its reason (owner, 31 Dec 2026). There is no setting for it. When a card does not pass the checks at the start, the processor renders.
- **On:** AMD from GCN 1 (2012) to RDNA 4. Of Intel: Skylake, Broxton, Gemini Lake, Kaby Lake, Coffee Lake, Comet Lake, Ice Lake, Jasper Lake, Tiger Lake and two models of Alder Lake-P, where `intel_extreme` can show the picture.
- **Off:** AMD before GCN, its compute cards and the first Cyan Skillfish; Intel before Skylake, DG1, everything for `xe` (Arc, Lunar Lake and later), and every Intel card that `intel_extreme` or `intel_gart` has no row for.
- **The list is not typed by hand:** `scripts/gpu-cards.py` writes `r5_gpu_cards.h` from the makers' own tables, and the build of the image stops when the two differ.
- **Video** is on for those Intel cards, and on AMD from VCN 2 on. Elsewhere the processor decodes.
- **Two cards:** of two AMD cards `amd_gpu` takes the one that shows the firmware's picture, not the first on the bus. When a card of another maker shows it, as in a laptop with an Intel processor and a small AMD chip, the AMD card is not used. `gpu_maker_core true` still turns it on.
- **A bad start counts for that card only:** the files that remember it now have the number of the card. Before, a stick that failed in one computer kept the driver off in the next one, and so did a new card in the place of a bad one.
- **Broxton, Gemini Lake and Jasper Lake** also start without video. They were refused without it, so one bad start with video would have turned off the driver; now they get two tries like the others.
- **Limits:** only two cards have run on a real computer, `1002:15e7` and `8086:9b41`. An AMD card that fails after its driver took the screens leaves the screen dark until the computer is switched off. That can happen in two starts; from the third on the picture of the computer's firmware is there, in one size, and the processor renders. On Intel the picture stays. On GCN 1 and 2 that costs the choice of resolution, which `radeon_hd` gave, until a new version of R5 or of the firmware tries again. `radeon_hd` never takes such a card back. app_server copies pictures with the card only on graphics 9.3; on the others the processor does it.
- **Tested on a PC only:** a card of every family, on and off (95 cases); a start that is cut off twice, and the mark of another card; a second card of another maker; the driver `intel_extreme` on a model of a card. Both makers' drivers compile and link against Haiku's kernel, and `radeon_hd` compiles. The made-up cards still start: three of Intel, of which Meteor Lake now also without video, and 43 of 43 starts of AMD, with sleep. Not in an image, not in QEMU and not on a real computer yet. No Ice Lake, Broxton, Gemini Lake or Jasper Lake has started with `i915`, also not a made-up one.

## 2026-12-31 - All sizes and rates of a screen with the maker's driver

Intel's own screen code ran on a real laptop, with a panel and an HDMI screen. Settings showed one resolution for both.

- **HDMI:** the driver found 38 modes, but the accelerant had room for 8. Linux puts the largest size first, so those 8 were all 1920x1080 at different rates. Now there is room for 128, with one entry for each size and rate (`r5_mode_list.h`). `r5_display_outputs.h` is shared, so `radeon_hd`'s Display Core and app_server have the larger list too. `radeon_hd` itself still reads only the detailed timings of a screen.
- **Built-in panel:** it says one size, at two rates, and `i915` lists only that. `intel_extreme` also listed the usual smaller sizes, from Haiku's own table. `i915` takes a smaller size when a program asks for one: its panel fitter makes the picture as large as the panel. R5 now lists the usual sizes from 800x600 up that fit in the panel, with the panel's own size first. This is in the part that all makers share. `amdgpu` lists sizes up to 1920x1200 itself, without 1600x900 and 1366x768; those come with it now.
- **Limits:** a size of another shape than the panel has black bars, as in Linux.
- **Settings, Display:** 59.9 and 60 Hz counted as the same choice, so Apply stayed gray between them. They are two choices now.
- **A mode that the card refuses on a second screen** took that screen off the desktop, and Undo in Settings did not bring it back. With the longer list that is easier to reach. The accelerant had already cleared the picture and forgotten which buffer was shown before the card answered. Now the screen keeps its mode, its picture and its place, and Settings says that the mode could not be set. Only when the old picture cannot come back either, the screen goes off. This holds for `radeon_hd` too.
- **Main screen:** 1920x1080 at 50 and at 60 Hz have the same pixel clock, so 50 could give 60. The whole timing counts now.
- **Settings, Display:** another size takes the nearest rate that it has. "60 Hz" could stay chosen for a size with only 59.9.
- **Stick commands:** `intel-next` and `amd-next` remove the marks that a driver keeps of its last start. An administrator who is not root got "Operation not allowed", because Login had a list of names without them. Login now removes such a mark for an administrator, by its form and only to remove it (`MachineFiles.h`), and all marks go with one Yes. `check-pre-stick.py` ran these commands as root and missed it; it now also runs them as somebody who is not, `intel-next sleep` too, with Login's own rule.
- **Tested on a PC only:** a list of 38 modes in Linux's order: the first 8 have one size, the whole list 14 (`scripts/test-r5-mode-list.cpp`). A refused mode, with the code of the accelerant and an engine that says no (`scripts/test-r5-screens.cpp`). DRM's own code with a made-up HDMI screen that says 44 modes, and with a panel of one size. `i915` itself, on the made-up card with a 1920x1200 panel (`CORE=i915_screen scripts/test-linux-i915.sh`): it takes all 11 smaller sizes, and sets its scaler to the size of the panel or, for another shape, to the largest that fits. `scripts/test-linux-amdgpu.sh`, the host tests, and a compile with R5's compiler.
- **Not tested:** nothing ran in R5 or on a real card since the change. What app_server does after a refusal was compiled and read, not run. The smaller sizes of AMD's own driver were read in its source and tested only in the part that all makers share.

## 2026-12-31 - Kernel: writing a lot to a mounted disk image no longer stops the system

- **Problem:** a copy of 200 MB to an NTFS volume in a disk image stopped for ever, two times out of two, in QEMU with 2 GB (#6589). The kernel debugger showed the page writer of the image. It held the lock of the volume and waited for the quota of modified pages, in the write to the file of the image. What it waited for were the pages that it had to write itself.
- **What changed:** the pages of a disk image no longer count in the quota of all disks together. A write to an image waits for that image and for the disks, as before. A write to a disk never waits for an image. `docs/KERNEL.md`, "Writes that fail", has the rule.
- **Why not a mark on the thread:** the page writer would then not wait for the disk at all, and a program that writes to the image as a raw disk would still wait for pages of the image. On ext2 and exFAT it keeps a lock meanwhile that the page writer of the image needs. So does any other write to an ext2 disk that has a mounted image on it. The new rule covers these, and the block cache, zeros and images inside images, because they all go through the same wait.
- **Limits:** with several images mounted, each has its own quota of 3 s, and nothing limits them together except the disks below them. Swap is chosen at the start, before there are images, and counts as before. The behaviour with very little memory is not changed.
- **Tested on a PC:** `test-page-write-retry.cpp` has an image and its disk: with the old rule the image is never written once its pages need more than 5 s, with the new one it is. The changed files compile with R5's compiler. **In QEMU** on 31 Dec, together with the installer's hold on a partition (2 GB, 2 processors): the test with the copy that stopped two times out of two ran nine times. That copy went well every time, and eight times all 13 checks of the test passed. **Open:** once R5 stood still at another place, right after a disk was mounted after a restart. The cause is not known, and it has not come back in 400 mounts and 16 starts (#6599). A second test, on BFS and on exFAT, wrote 256 MB with `dd` to the raw image, formatted it, and wrote 1 GB to a volume in the image and 1 GB beside it on the same disk at the same time. After an unmount and a new mount all data was the same: 28 checks, 0 failed. `fsck.exfat` on a PC found the exFAT disk clean. That `dd` had `conv=notrunc`: without it, the file behind the image was cut off, which has its own repair (#6600). **Not tried:** ext2 below an image, a disk that fills up, or two images at once.

## 2026-12-31 - MediaPlayer says when a film is in HDR

- **What it does:** a small round label "HDR" at the top right of the film, for 4 seconds after it is opened, and in full screen again with the controls (the owner's wish). No setting.
- **How:** `AVFormatReader` adds the bool `hdr` to the metadata of the track (`BMediaTrack::GetMetaData()`), for PQ and HLG. MediaPlayer's `VideoView` shows the label the way it shows a subtitle. When the graphics card shows the film, `BVideoView` takes one overlay, so the label and the subtitle go into one bitmap.
- **Limits:** the label says that the film is in HDR, not that the screen shows it in HDR; R5 shows it as an ordinary picture. No label while a TV plays the film.
- **Tested** in QEMU, without a graphics card: a film in PQ and one in HLG show the label for about 4 seconds, and an ordinary film shows none. In full screen it comes and goes with the controls. **Not tested:** a subtitle beside it, a window that changes size while it shows, and a film that the graphics card shows (label and subtitle in one bitmap).

## 2026-12-31 - Deskbar: the first letter in the menu's search shows results at once

- **Problem (the owner):** after the first letter it took about half a second before results came. There is no delay in the search. The first letter loads all apps, and `BLocaleRoster::GetLocalizedFileName()` took 13 ms for each name: `BRoster::FindApp()` has the registrar write the app's MIME type again on every call (`create_app_meta_mime()`).
- **What changed:** `GetLocalizedFileName()` uses the app hint of the signature, where `FindApp()` starts too, and calls `FindApp()` only when there is no valid hint. Everything that asks for a translated file name uses this call.
- **Also:** the name entries of Aomi, MIDI Monitor, Sendan and Writan began with `application/`, which the call adds itself, so their names were never looked up.
- **In QEMU** the results for "t" were on the screen 0.15 s after the key. **Measured there,** with a small program that makes the same calls: names of the 52 apps of the menu 666 to 765 ms; finding the files, the Settings pages and ten icons together under 7 ms. For the apps in Applications, `FindApp()` 325 to 328 ms and the hint 4 ms.

## 2026-12-31 - The plan for real HDR (a document only)

- `docs/design/HDR.md`: how R5 can show the whole desktop in HDR on an HDR screen, with a switch and a brightness slider for each screen, as the owner chose. It has one way of working for all AMD and Intel cards, where colours are mixed, what each part of the desktop does, an ordinary screen beside an HDR one, the cost as far as it can be counted, the ways back to an ordinary picture, what programs get, and the steps with their risks. Nothing in the image changes. The facts about cards were read in Linux 7.3.11, in files with a free licence; no card was tested.

## 2026-12-30 - Intel Wi-Fi: Haiku's and OpenBSD's newest code under R5's own

**What was missing.** The Haiku merge of 27 Dec brought a newer version of the Intel Wi-Fi driver and its network code, but R5's own copies in `distro/rest` hid it (#6328).

**What changed.** Both were compared part by part. `docs/design/WIFI6-COMPARE.md` has the table, with what was chosen and why.

- **A crash repaired.** When a connection ended while frames were waiting for an earlier one, a timer went on in memory that was then wiped. Haiku had this repair. A timer that was already due could still run after the end; that one Haiku and OpenBSD have too, and it is repaired here.
- **Memory that was lost** at the end of a connection, and with every encrypted frame that is refused, is freed now. The first is a repair of OpenBSD of 26 Dec that Haiku does not have yet.
- **New from Haiku:** channels of 160 MHz, power save (on by default), newer firmware commands, more kinds of hardware errors, and the first Wi-Fi 7 cards, with their firmware.
- **R5's own work stays:** roaming, joining, scanning, the restart after an error, the checks on Wi-Fi 6 data.
- **Newer Intel firmware (owner).** R5 packs its own `intel_wifi_firmwares` from linux-firmware `20261224` (`distro/wifi-firmware`). Cards of the kind `ma` go from version 83 to 89, Bz gets 100, and every other card keeps the file it had. The packing stops when the driver asks for a file that is not there.
- **Wi-Fi 6 is on for Intel cards that report it (owner),** up to 160 MHz. The access point's answer decides, not its beacon. When two joins in a row give no link, the next one is without Wi-Fi 6, and that stays so for an hour. The code that was off had faults that would have stopped it: a command in the wrong form, and one that newer firmware does not have.
- The antennas are set on Bz cards too. Their firmware has a newer version of that command, and the driver skipped it.
- **The firmware name for one kind of card was wrong** (`iwx-ma-a0-hr-b0-83`, which was not in the package).
- When it joins, the log says which mode, width, streams and power save were agreed, and which firmware runs.
- **Haiku's GPIO drivers stay out of the image.** They make no touchpad work that does not work today.

**Tested.** On a PC only. `scripts/test-wifi-openbsd.sh` is new: thirteen tests and 4.6 million random frames in the last run through the whole network code, with a memory checker, without an error. The code from before fails it. The stack and its three drivers compile with Haiku's compiler (36 files). The Intel firmware files of the new package fit what the driver reads.

**Tested on a real card, 31 Dec.** An Intel laptop (`hw rev 0x350`, firmware 77) joined a WPA2 network on 5 GHz with Wi-Fi 6 in four starts out of four: channel 40, 160 MHz, two streams, power save on. The owner saw no problem with it, and the driver logged no error.

**Limits.** Only that card was tried, on one network. Not tried: 2.4 GHz, networks without Wi-Fi 6, long downloads, and waking up after sleep. QEMU has no Wi-Fi card. An Intel card still cannot join a network that only takes WPA3.

## 2026-12-31 - Sleep with AMD's own graphics driver, and the pace of the screen

**Problem.** With AMD's own driver (`amd_gpu`) the computer always refused to sleep. And with the makers' own screen code app_server got no signal when the screen begins a new picture, so it went by the clock ("compose paced by the clock: no retrace", #6402).

**What changed.**

- **`amd_gpu` can sleep,** in S3 and in S0ix, with the steps of `amdgpu` in Linux's order (`r5_amdgpu_suspend()`, `r5_amdgpu_resume()`). A card of its own gets a reset before every sleep. Linux does that before S3 and takes the power away in S0ix; R5 leaves the power on there.
- **Two kinds refuse, and say why.** Vega in S3: at the wake `amdgpu` must know whether the computer really was in S3, and R5's kernel does not tell its drivers. A processor in S0ix whose power controller the kernel does not know.
- **The kernel's debugger lets go of the picture** before a sleep and takes it again after the wake. Memory that is held in its place is lost on a card without power. This goes for Intel's screens too.
- **The retrace semaphore.** The new call `R5_SCREEN_WAIT_BLANK` waits for the card's own interrupt, and `r5_screen.accelerant` wakes app_server with it. It is the same for AMD and Intel. The version of these private calls is 5. That call is in the core without the lock of the others, so a shutdown counts the ones under way and waits for them, for its usual 5 seconds at most.
- **`intel-next sleep` for a test stick.** R5 that runs from a USB disk does not sleep (#5941), and on an Intel laptop the drivers of its keys, touchpad and temperature refuse as well (`docs/POWER.md`, section 6). So this lets only the card go to sleep and wake up, four times, while the computer stays on. The card keeps its power in that test. It is only in a driver that was made for a stick.

**Already solved.** "A start with Intel's own screen code that showed no picture is never tried again" (#6402): `intel_maker_screen_is_wanted()` compares the versions of R5 and of the firmware since #6493, and `test-intel-share.cpp` checks it.

**Defaults.** Nothing changes: sleep stays off. The makers' drivers are on for the cards they were on for.

**What this changes for a card that is on by default** (`1002:15e7`, AMD's own driver), also with sleep off: a thread waits for the card's interrupt at every blank, so that interrupt stays on, and with one screen the compositor starts a picture at the blank and not by the clock. `display_retrace false` in the settings of `radeon_hd` turns that off. This has not run on a card yet.

**Limits.** With two screens app_server still goes by the clock: it only waits for a blank when there is one screen. While a separate card sleeps in S0ix it keeps its power; what that costs is not measured.

**Tested.** On a PC, on seven made-up AMD cards (`SLEEP=1` and `SLEEP=2` of `test-linux-amdgpu.sh`). The five separate cards sleep three times in S3 and three times in S0ix, also when the computer does not get as far as S3; the two processors do that in S0ix and refuse S3. A buffer in the card's memory is the same afterwards, and a program's jobs run. No screen was on in that test. The wait for a blank is in `test-linux-screen.sh`, also while the screen goes off.
**Not tested:** an image, QEMU, and any real computer.

## 2026-12-30 - Sleep with Intel's own graphics driver

**Problem.** With Intel's own driver the computer always refused to sleep, because nobody called the steps that driver has for it.

**What changed.**

- **`intel_gpu_screen` has a sleep hook.** It waits for the last job, holds back the calls of app_server, and lets `i915` do Linux's own steps: screens off and engines to rest, and after the wake the same picture, mode and light. That goes for S3, where the card loses its power, and for S0ix.
- **The computer stays awake and says why** when a job does not end within 5 seconds, or when the card was given up after a hang.
- **After the wake** the driver counts frames. When a screen moved before and none does now, the computer restarts. When only the engines fail, programs render in software.
- The part for the screens (`Screen.cpp`) and the shell (`Card::Sleep()`) is the same for every maker. AMD's own driver has its two calls since 31 Dec 2026 (above).

**Defaults.** Nothing changes: sleep, `gpu_maker_core` and `gpu_maker_screen` stay off, and this driver is not in the normal image.

**Limits.** `intel_gpu` beside `intel_extreme` still refuses to sleep, and so does `intel_extreme`. When the screen was already off before the sleep, the driver cannot tell afterwards whether it works. In S0ix the card stays in D0, where Linux uses D3hot; what that costs is not measured. Sound over HDMI and DisplayPort is not there (#6461).

**Tested.** On a PC, with a made-up Comet Lake: it sleeps six times, four of them without power, and shows the same picture with the same light again; programs and their jobs go on. A job that hangs is ended first. While the card sleeps nothing touches it, and the screen and the panel are off then. `test-r5-shell.cpp` has the waiting jobs, also after a long sleep. All three drivers link against R5's kernel.
**Not tested:** an image, QEMU, and any real computer.

## 2026-12-31 - r5servo 0.9.0-7: the engine no longer names the build folder

- `libr5servo.so` contained the path of the folder it was built in. servo-haiku's `scripts/build-r5servo.sh` now maps that folder to a fixed name (servo-haiku PR 8). The engine itself is the same.
- `distro/servo/servo-haiku.ref`, `r5servo.sha256` and the package lists point to the new release. `distro/servo/BUILD.md` names a link the build needs.
- **Tested:** the old path is in no file of the package, and the downloaded release has the recorded sha256. An image with it started in QEMU and Aomi showed web pages. Not tested on a real computer.

## 2026-12-31 - HDR films look right on an ordinary screen

- **Problem:** a film in HDR (PQ or HLG, with the colors of BT.2020) was shown as if it were an ordinary film: gray, dull and with weak colors.
- **What changed:** the FFmpeg add-on converts it: the curve, the brightness and the colors, as the ITU texts BT.2100, BT.2390, BT.2407 and BT.2408 describe. The brightness follows the film's own numbers, or 1000 cd/m2 when it has none. It works the conversion out once for each film, as a table of 65 x 65 x 65 colors. The processor uses that table, and so does the graphics card when `BVideoView` shows the film. There is nothing in it for one maker of cards.
- **WebM:** there often only the file says that a film is HDR. `AVFormatReader` (now a file of R5's) hands that on to the decoder.
- **Ordinary films** keep their road and their numbers.
- **Cost on the processor**, on a busy PC, without decoding: 6 ms for a 1080p picture and 25 ms for a 4K one with four threads or more; 20 and 86 ms with one. An ordinary film takes 4 and 17 ms. **4K with 50 or 60 pictures a second is too slow this way:** MediaPlayer leaves pictures out and the audio goes on.
- **Licence:** R5's own code, MIT. FFmpeg 8's own conversion (LGPL-2.1-or-later) was measured and not taken: 7.5 to 9 s of processor time before a film starts, and FFmpeg 6 does not have it.
- **Limits:** no HDR on an HDR screen yet. The information for each scene of HDR10+ and Dolby Vision is not read, and Dolby Vision profile 5 still has wrong colors. Between the places of the table a color can be a little off; the numbers are in `docs/FFMPEG.md`, "HDR films".
- **Found on the way, repaired:** `scripts/test-media-encoder.sh` did not compile since #6516, because its stand-ins for Haiku's headers lacked what that change uses.
- **Tested on a PC only:** `scripts/test-hdr-colors.cpp` compares the table with the formulas and the fast code with the plain code. `scripts/test-media-encoder.sh` ran with FFmpeg 8.1.4 (also with video decoding on Vulkan, by the processor) and with 6.1.5: 36 kinds of HDR picture were at most 1 of 255 apart between the two roads, at most 3 off FFmpeg's own curves, and an ordinary film had exactly the numbers of libswscale. R5's compiler builds the changed files with the warnings of the add-on as errors. **Not tested:** nothing ran in R5 itself, no real film and no real graphics card. That `AVFormatReader` reads the colors of a WebM file was compiled, not run.

## 2026-12-31 - Only the system tells input_server which devices there are

input_server looks at who sent a message, or at the disk, before it acts on it. Until now a few internal messages were taken as they came.

- **Devices that come and go.** A message of `BPathMonitor` now only means "look again". input_server reads the device folders itself (`DeviceFolders.h`) and tells the keyboard, mouse and tablet add-ons what is really different, each device once: an add-on opens a device again when it hears of it a second time.
- **Add-ons in the system folders.** The kernel's message about a changed folder now only means "look again". input_server reads the folders itself at the next pulse and loads or unloads what is really different. A file that appears while its folder is being read is loaded once.
- **The keyboard's number, the end of the server and the return of app_server.** The number comes only from the keyboard add-on, which marks its message. input_server, its add-on manager and the screen saver filter do not end on a message. input_server registers with app_server again only when the one it knew is gone.
- **The screen saver filter** asks the registrar whether the screen saver runs.
- **`BPathMonitor` (in `libbe`)** checks that an entry is really gone before it reports it as removed, as it already did for a new one. `PathMonitor.cpp` is now R5's copy of Haiku's file, with this one change.

**Mistake, fixed before the merge.** The first version let the kernel name the sender of the `BPathMonitor` messages, through a port of their own (`r5_admin_proxy_start()`). In QEMU a USB keyboard or mouse that was connected after the start then did not work. `BPathMonitor` runs inside input_server, and `BMessage` puts a message for a handler of the same team straight into its queue, past every port, so all of them were refused. The other servers with such a port do not depend on it for messages to a handler of their own. The texts about the port proxy (`R5Admin.h`, `docs/LIBR5.md`, R5Book) now say this.

**Tested.** The changed source files compile with R5's compiler, and `scripts/test-input-devices.cpp` runs the comparison of the folders on the host. This version has not been started yet: a mouse and a keyboard that are connected later, an add-on that is put in the folder or taken out, and the screen saver still have to be tried.

## 2026-12-31 - Bluetooth links need a full key, and small guards in the kernel, the graphics driver and USB MIDI

- **Bluetooth.** A Classic link counts as encrypted only after `bluetooth_server` has read the size of its key, and the key has 16 bytes. That was already the rule for Low Energy. Otherwise the link ends, and a pairing that was busy is reported as failed in the way it always was. Only a key that this pairing made is dropped then: a device that was paired before stays paired. When the device starts encryption itself, before the authentication has ended here, the pairing is reported as done at once. **Limits:** a device that can only do a shorter key no longer connects. The command that tells the size came with Bluetooth Core 3.0 + HS. An older radio does not have it in its list of commands (octet 20, bit 4): its links are allowed without the check, and the log says so once. A radio that has the command in its list but answers it with an error gets no encrypted Classic link. Linux has an exception for one such radio (Actions ATS2851), R5 has none.
- **Kernel, x86.** UMIP is on when the processor has it. When a CPU goes from a program of one account to a program of another, the kernel gives the branch predictor barrier (IBPB) first. That includes a program that changes its account while it runs, as Sign in and `launch_daemon` do. With one person at work it never happens. Root is not counted as an account, so system services do not get the barrier. **Limits:** with UMIP on, a program that uses SGDT, SIDT, SLDT, SMSW or STR stops with an error, and there is no switch for it in safe mode (#6581).
- **Graphics driver.**
  - The areas without contents and the fence pages are counted per file and per account, not in one table for all programs. The shell for the makers' drivers has the same rule for its fence pages.
  - `R5_GPU_LOG_REGS`, which writes the state of the card in the log, works only with the self-test or the debug switch on in the driver settings.
- **USB MIDI.** Opening a port finds it and counts it under one lock, and the port stays until the last call on it has ended, also when the device is pulled out. The list of names is made under the same lock as its size. An open directly after a close can give "busy" for a moment longer than before, until the last call has ended.
- **Tested:** the changed files compile with R5's compiler. The host tests of the GPU core and the shell pass (`test-r5-gpu`, `test-r5-rings`, `test-r5-shell`), with new cases for two accounts with 40 programs each, and for two files with their own areas. A new host test (`test-bt-link-key`) tries the orders of the Bluetooth events: a new pairing, a PIN, a device that was paired before, and a device that starts encryption first. **Not tested:** no image was built and nothing was started. No radio, no MIDI device and no graphics card was used, and the cost of the barrier was not measured.

## 2026-12-31 - A safe way around seven faults of Lunar Lake and Arc B, off by default

**No real card has run this, and the cards stay off.** The driver `intel_xe` is not in the image, and R5 has no computer with one of these cards ([#6398](https://github.com/r5-operating-system/r5os/issues/6398)).

**Why.** No free source says which of Intel's chips need seven of the repairs in `xe`. The owner chose on 31 Dec to do without the parts of the chip that go wrong. Only for graphics 20.x; an Arc A keeps what it had.

- **Damaged memory (22022079272).** GuC, the small processor of the card, is never asked to forget a range of addresses, always all of them. The engine also forgets them before each job of a program. That is likely to cover the fault, but it is not certain: nothing free says more about it than the name of the request.
- **Sleep (14022866841, 13011645652, 14020001231).** The card does not sleep, as a whole or in parts.
- **Two resets soon after each other (14022293748, 22019794406).** After a hang `xe` resets that whole half of the card, and GuC resets no engine by itself. A program that only waits for the engine keeps its queue, and its jobs are done after the reset. One whose job had begun loses its queue, and is told that it was innocent.
- **The clock of a job (16010904313)** is read again at each start of a context.

**What it costs.** Speed after memory is given back, power when nobody renders, and time after a hang: everything on that engine stands still for up to 10 seconds. With a reset of one engine that is about 0.65 seconds when another program wants it, and 5 when nobody does. `docs/design/GPU-LINUX-CORE.md`, section 18, has it per fault, with what the code cannot prove.

**Tested.** Only on a PC, with made-up cards under the unchanged Linux driver. `test-linux-xe.sh`: all 26 runs on Lunar Lake, Arc A and Arc B passed. The card now reports steps off the safe way. With that way switched off in a copy it reported all but one: GuC, which would reset one engine, does not run there. A job that hangs ended after 10.0 seconds, and after 5.0 with the safe way off. A review found that programs that only waited lost their queue and were called guilty; the made-up card gave everyone a turn and could not show it. Now a job that hangs can keep its engine there. Without the repair the waiting program lost its queue there and was called guilty, on Lunar Lake and Arc B. With the repair the one that waited 9.0 seconds got both its jobs done and kept its queue. `test-linux-i915.sh`, which shares the made-up card, passed with the check for threads. `check-linux-layer-haiku.sh` linked `intel_xe` against Haiku's kernel. Not tested: speed, power, and whether the faults stay away.

## 2026-12-31 - Intel: after a start with the new screen code that failed, video and the card are right

- **Problem:** `intel_gpu` and `intel_gpu_screen` shared one mark for video, `intel_extreme_video_start`. After a start with Intel's own screen code that failed, `intel_gpu` had no video engine in the next start. And in the start that failed, `intel_extreme` or `intel_gpu` could take the card when the kernel asked them later, while `i915` may have left it half set up. Both were found in a review, not on a computer.
- **What changed:** each add-on has marks of its own (`marks` in `gpu_driver_maker`); those of `intel_gpu_screen` begin with `intel_extreme_screen_`. That holds for the marks of the start checks too: with one set for both, a bad start with the screens would have kept `intel_gpu` off, and `intel_extreme` would have removed the mark of `intel_gpu` at each start. And from the moment that `i915` gets the card with the screens, a semaphore of the kernel keeps the other two away until the computer starts again. A card that `i915` refuses by its number is free at once (`intel_maker_screen.h`).
- **Limits:** in a start that failed the screen can stay black, as before; the next start is with `intel_extreme`.
- **Together with the start checks:** they guard `intel_gpu_screen` too. A bad start now gets a second try before `intel_extreme` has the card again, except where `i915` refuses the card, or the settings say `gpu_maker_screen_once true`: then the mark that keeps it off is there from the first moment, and a good start does not remove it.
- **Tested on a PC:** `test-gpu-start-check.cpp` has the start that is the only one, with seven ways to end. `test-intel-share.cpp` asks the question with and without the semaphore, and the drivers compile and link against Haiku's kernel. Not tested on a computer.

## 2026-12-30 - Intel: a shader that writes to the screen's picture keeps out of the L3

- **What the card showed (boot 61, the test of the entry below, #5649):** the picture that stays was right 8 of 8 times in every step of every way. The first frame after a copy was sometimes wrong, and only with the ways that write through the card's data port with the L3: compute as app_server does it 2 of 8, a piece of each row 1 of 8, a shader that writes 1 of 8. Together 4 of 24. With 3D, the blitter and the processor 0 of 24, and with the L3 off for that buffer 0 of 32.
- **Fault in that test:** the L3 half of the MOCS table was never put back. The processor read another value there than the card has, and the test wrote that back as "what it was". So its last two ways ran without the L3 too: "entry 63 without a cache" says nothing about entry 63, and "as at the start" was not a repeat. They count above as "with the L3 off". Why it read that: Linux's `intel_workarounds.c` says that the processor reads these registers from one chosen part of the card. That fits, but was not measured.
- **Cause:** ANV gives a buffer from outside MOCS entry 1, which asks the page table about the last cache, but allows the L3. What the L3 writes out later goes by entry 63, and Linux has the last cache there (`intel_mocs.c`: "used by the L3 for all of its evictions"). Intel's screen does not read that cache. This is also why #6496 did not help: it chose entry 1. The numbers of boot 61 were small; those of boot 62 below are clear.
- **What changed:** `haiku-anv-outside-write.patch`. A write by a shader to a buffer from outside takes the entry without a cache, on every card of Gfx9 and Gfx11 with a last cache. That holds for storage buffers, storage images, push descriptors, and what Vulkan copies and fills with compute. `vkCmdCopyImageToBuffer`, `vkCmdUpdateBuffer` and `vkCmdFillBuffer` know their buffer again, as `vkCmdCopyBuffer` does since #6496. It needs a new Mesa package, 26.3.2-17.
- **Left alone:** Gemini Lake, Elkhart Lake, DG1, DG2, Meteor Lake and later have no last cache in common with the processor. Gfx12.0 has an entry that Linux calls "Displayable" for these buffers. Reading as a texture keeps its entry. A program that uses an address instead of a buffer (a pointer in a shader, a descriptor of an address) is as before, because nobody knows there where the memory comes from. ANV itself does that for a storage buffer with 64-bit atomics or an index that differs within one group; the shaders of the compositor have none of those.
- **The test:** it now knows the table from Linux's source, lets the card read it before and after each change, and stops with a line that starts with STOPPED when it is not right. 100 pictures each, in turns, for the copy of now, the copy as before the repair, and that one with only entry 63 without a cache. Four rounds for the ways that are settled.
- **Limits:** this may cost speed on Intel, and that is not measured. app_server composes in a back buffer that Vulkan also gets from outside, so composing with compute now writes and reads that buffer without the caches, and the pictures of windows too. The same for a program that writes its window's picture with a shader. To spare them, the kernel would have to tell Mesa which buffer a screen shows.
- **Tested on a card (boot 62, 30 Dec), with Mesa 26.3.2-17: the streaks are gone.** Of 100 pictures each, in turns: 0 wrong with the repair, 14 wrong with the copy as before the repair, 0 wrong with that copy and only entry 63 without a cache. So what the L3 writes out goes by entry 63, as the source says. The other ways were right 4 of 4 times. The test found the table as Linux has it, and gave the screen back after 49 seconds. The owner saw streaks at the start of the test, where the copy as before was wrong 7 of 20 times, and none on the desktop. That desktop was rendered, copied and flipped by the card. `scripts/read-stick-logs.py` now takes the report of the test also when nobody typed `intel-next`. The tests of the driver on a PC are in #6493. **Not tested:** other cards of Gfx9 and Gfx11, and the speed.

## 2026-12-30 - A test that finds where the streaks on Intel's screen come from

- **Problem:** in boot 60 the card rendered with Intel's own screen code and the new Mesa (-16), and the owner still saw short streaks of old picture. So the change of the entry below is not the whole answer (#5649). The first start of that boot was clean: `intel_extreme` had the screen there, and the processor copied the back buffer to it.
- **What changed:** `intel-next streaks` on a test stick. In the next start `r5-screen-test` copies pictures to the screen in ten ways and reads the CRC of the pipe, which is what the screen really gets. Nobody has to look. The test takes at most two minutes. `distro/graphics/gpu-driver/README.md`, "The test for streaks", says how to read the log.
- **What it may find, from the source and not proven:** in compute mode ANV copies through the card's L3, and Linux's `intel_mocs.c` says that L3 uses entry 63 of the MOCS table for what it throws out. That entry allows the last cache, whatever the page table says, and the screen does not read that cache.
- **Not in the image:** the node and the program are only in what `check-linux-layer-haiku.sh` builds for a stick, and the node is off without `gpu_screen_test true`.
- **Tested:** the driver and the program compile and link for R5, the stick was made on a copy of an image, and `check-pre-stick.py --paper` runs the command. The tests of `i915` with and without screens, `xe`, the layer and the shell still pass. **Not tested then:** the measuring itself. It ran on the card later that day; the entry above has the result, and a fault in the test.

## 2026-12-30 - Test stick: one copy of a graphics driver, not two

- **Problem:** since #6474 the image has `intel_gpu` in its own package, and `plant-m10-stick.sh` put a second one in `non-packaged`. The kernel loads the first, and 0.2 seconds later the other ("devfs: reload driver"). On a real card Intel's driver would have started, stopped and started again. Found on the image of 30 Dec, before a stick ran with it.
- **What changed:** the script looks in the package of the image. When the driver is there, that one is used and the given file is left out. `OWN_COPY=intel_gpu` plants a file that differs after all, and blocks the one of the image. It works the same for `amd_gpu` when that is in the image one day.
- **`check-pre-stick.py`** refuses an image with two that can both start, and one where the only copy is blocked.
- **Tested** on a copy of the image of 30 Dec, on a PC: with and without a file, with `OWN_COPY`, one stick after another on the same image, and an image with two copies, which is refused. No computer started from it.

## 2026-12-29 - Icons for fonts, e-books, old Office files and Recovery

- **Problem:** fonts, DOC, XLS and PPT files and the program Recovery had no icon of their own. OpenType fonts (`OTTO`), WOFF2 and EPUB were not known as types; an EPUB was a ZIP archive.
- **Found on the way:** R5 looks at the contents before the name, and Haiku's rule for Word matches every old Office file (compound file). So an XLS and a PPT were Word documents.
- **What changed:** new icons for fonts, e-books, DOC, XLS, PPT and Recovery, chosen by the owner (`docs/design/ICON-PERSPECTIVE.md`, section 35), written by `scripts/generate-file-type-icons.py`. New types (#6438) `application/x-font-otf`, `application/font-woff2` and `application/epub+zip`. DOC, XLS and PPT each have a rule for their own first sector; without that mark the extension decides.
- **Limits:** a file that already has a type keeps it until its type is found again. An old Word file without the mark and without `.doc` is now a plain file. An EPUB no longer opens as a folder, and R5 has no program for e-books. XLSX and PPTX keep Haiku's flag.
- **Tested:** the generators' `--check` and the measured black line at 32 pixels. Not built, and the rules were not tried on files in R5.

## 2026-12-29 - Intel's own driver renders the desktop on the panel that it runs itself (step L4b), off by default

- **Problem:** Intel's own screen code showed R5 on a real panel, but the processor rendered. With the card rendering too, app_server would have copied each picture to the screen with the processor.
- **What changed:** `i915` now answers `R5_GPU_SCANOUT_BO`, as AMD's core does. The compositor's Vulkan copy goes straight into what the panel shows, or into a second picture that comes on the panel with a flip. The accelerant and the screen part are the ones for every maker.
- **The caches:** Intel's screen reads memory and does not look in the caches. A buffer for the screen is made without them from the start, which is what Linux does when it shows one. The scanout of 15 Dec on `intel_extreme` had damaged pictures (#5649). Its cause was not proven, so there it stays off.
- **When:** `gpu_compositor_scanout true` and `gpu_page_flip true` in the settings, and only where the maker's own driver renders. app_server asks the driver for that. Without these lines nothing changes. The copy with a packet for AMD's graphics 9.3 is still only for that.
- **The pointer:** the card shows it, through the same calls as with AMD.
- **After a black start:** `intel_extreme` only looked whether the mark of it was there, so a new version of R5 or of the firmware was never tried again, while the text in the log says it is. The mark's contents now have one rule (`r5_start_mark.h`), for the driver that writes it and for those that read it (#6402).
- **"failed to add audio component (-19)":** read in the source of `i915`. It writes the line and goes on; only the part for sound is not there. AMD's driver gave up its screens at the same answer (#6471), `i915` does not.
- **For the test stick:** `intel-next screen` is now one start with the card rendering. `intel-next screen cpu` is the one with the processor. `intel-next` also shows the lines about the compositor, the flips and the pointer. After that one start it puts the usual settings back, so that a test with the processor does not leave the card off.
- **Found in the test:** the hook that hears of a cable was read without a mark while the start wrote it (`r5_drm_entry.c`, also for AMD). The first version of the check on caches made the made-up card so slow that a flip took a second; it now looks only at what is written.
- **Tested on a PC,** with the made-up card and panel: the card renders in the picture on the panel and in one that flips to it, a picture that goes while it is shown, and the pointer that moves, changes and stays right during flips. The made-up card fails the test when a program writes to the shown picture through the caches. `i915` with and without screens passes with memory checks and with thread checks, and so do the tests of the layer, the shell and `intel_extreme`. The three drivers link against Haiku's kernel, and the two changed files of app_server compile with Haiku's compiler.
- **Not tested:** no image was built. The card and the panel together did not run on a real computer, and the speed is not measured.

## 2026-12-29 - Intel's own driver shows the built-in panel itself (step L4b), off by default

- **Problem:** with Intel's own driver, `intel_extreme` kept the screen. R5 is weakest there on Intel: no second screen, and an external one was never tried.
- **What changed:** a second add-on, `intel_gpu_screen`, is Linux's `i915` with all of its screen code. It has the whole card, its interrupt and its screens. app_server reaches it through the same accelerant and the same calls as AMD's (`r5_screen`). This first part is one screen, the built-in panel first, with one picture.
- **`intel_gpu` stays as it ran on the real card,** for who leaves the screen with `intel_extreme`.
- **On:** `gpu_maker_core true` and `gpu_maker_screen true` in the settings of `intel_extreme`. All three drivers ask one question (`intel_maker_screen.h`), so that two of them never have the card.
- **The way back:** a start without a picture happens once. `intel_extreme_screen_start` is written before it and removed when a screen shows a picture. While it is there, `intel_extreme` has the card. In the start that fails the screen can be black until a restart. Safe mode never uses it.
- **Engines that do not start:** the panel still shows its picture, and programs hear that there is no card to render with. A video firmware that causes it is not tried again at the next start.
- **GPL files:** none is in it. R5 wrote its own for the slow wires to a screen (I2C) and for what the screen code asks of ACPI. Left out are panels on DSI, protected films and sound over HDMI (#6461).
- **A picture that would stand still:** `i915` lets the card and the panel keep a copy of the picture (FBC and PSR), and has to hear when it changes. The processor renders in it and tells nobody, so both are off with the screens. That costs some battery. Found while reading; the test's card now watches for it.
- **A panel that would stay dark:** `i915` goes on with the light that it finds. When that is off at 0, on Linux another program raises it. R5 has none, so the driver starts it at full. Found in the test.
- **In the layer:** a message of a driver without an end of line gets one, so the next message no longer sticks to it.
- **Found in the test of `i915`:** the clock of "the card is lost" ran before the card had started. A slow start left no time for a job to hang, and the test failed without a fault in the driver.
- **Found in the test of the layer:** its memory had grown to 192 MB, but its table of cache settings still counted for 64 MB. So two pages could share a place in it, and a good page looked wrong.
- **In the scripts:** the check with Haiku's compiler builds `i915` with and without screens one after the other; the second used to fail on the files of the first. `test-linux-layer.sh` says when it ran out of time, and `LIMIT` gives it more.
- **For the test stick:** `INTEL_GPU_SCREEN=FILE` with `plant-m10-stick.sh hang`, and the command `intel-next screen` after the starts of `gpu-check`. It is for one start (`gpu_maker_screen_once true`): a panel can stay dark while the card counts pictures, and a start that counts pictures used to be a good one. `check-pre-stick.py` knows the settings.
- **The log of a black start** goes to the disk as for AMD, in a start for once for a whole minute.
- **Found on the way:** programs that hang at the same time share the engine, so the ten seconds that each may take add up. Four of them needed 45 seconds on the PC. A healthy program behind them was told after 15 seconds that the card is busy. Now it waits as long as the ring works.
- **Two add-ons for one card:** the one whose turn it is not no longer writes in the log and for Settings that the driver failed.
- **Limits:** no second screen, no cable that comes or goes, no pointer in hardware, no change of brightness, no sleep.
- **Tested on a PC,** with a made-up card and panel (1920 x 1200): the picture at its corners and in the middle, the light, the screen off at a stop and at a power off, engines that do not start, and `i915`'s rendering tests with the picture on. Memory and threads were watched, for `i915` with and without screens. `intel_gpu_screen`, `intel_gpu` and `amd_gpu` link against Haiku's kernel, without a GPL file. The tests of the layer, the shell and `intel_extreme` pass.
- **Not tested:** no image was built, and nothing ran in R5 or on a real card. A real cable, a real panel and the way back after a black start are not proven.

## 2026-12-31 - The policy check looks only at a pull request's own commits

**Problem.** A pull request that had merged `main` could fail on a commit that somebody else had put in `main`: #6493 failed on the long subject of #6582. The check took the base commit that GitHub sends with the event, and that can be older than what the pull request merged since.

**What changed.** `.github/workflows/policy-checks.yml` asks for the newest commit of the base branch and compares with that.

**Tested.** On GitHub, in the pull request of this change itself, and by comparing the commits that #6493 counted before and after.

## 2026-12-31 - Kernel: a clone of a read-only file mapping cannot be made writable

- **Problem (#6573):** a program could open a file for reading only, map it, make a writable clone of that mapping with `clone_area()`, and change the file through the clone. `vm_clone_area()` compared the rights with the limit of the area (`protection_max`) only for an area of another program, and for areas that a driver fills. RenkuOS found this (GHSA-9j6h-2635-7qv3) and repaired it on 30 December; Haiku's code has the same gap.
- **What changed:** the limit now counts for a program's own areas too, as it already did for `set_area_protection()` and `mprotect()`. The clone is refused with `B_NOT_ALLOWED`. It is checked before the area is marked as shared, so a refused clone changes nothing, and again under the lock that the clone is made with. A clone keeps the limit of its source, so a clone of a clone is refused as well. The kernel and the debugger make clones as before, and so do programs with memory that has no limit, such as an area from `create_area()` or a private mapping. A program that made a writable clone of a read-only file on purpose now gets an error. The code is R5's own.
- **Limits:** This covers `clone_area()`; other kernel paths are looked at separately.
- **Tested:** `vm.cpp` compiles with the cross compiler for x86_64, with the flags of the image build (not with kernel asserts). The new test `distro/tests/kernel/clone_rights_test.cpp`, for `scripts/clone-rights-guest.sh`, compiles for R5. **Not tested:** nothing was started yet, no image was built, and the fault was not reproduced on a kernel without the change.

## 2026-12-31 - The Intel share test no longer fails now and then

**Problem.** `scripts/test-intel-share.cpp` sometimes failed on GitHub with a memory leak, also for changes that have nothing to do with Intel (#6582). The made-up card keeps its registers in a map. An interrupt handler that is installed looks at them, and that did not take the card's lock, while the test does this from several threads.

**What changed.** The three functions in `scripts/intel-host/driver_model.h` that look which interrupt waits now take that lock. The driver is not changed.

**Tested.** On a PC, with AddressSanitizer: 18 runs pass, six at a time. How often it failed there before was not measured.

## 2026-12-31 - The compile check no longer picks an old test program by its name

**Problem.** The compile check of #6493 failed on `WidthBufferTest`, an old test program of Haiku that has nothing to do with the change. The change has a new file `ScreenTest.cpp`, and Haiku has a test program with that name. The check looked only at the name and compiled the whole folder of that test.

**What changed.** `scripts/ci/compile-plan.py` no longer guesses a test program of Haiku from a file name alone, unless the changed file is a test itself. A file with the same contents is still found.

**Tested.** On a PC with a small made-up tree: the new file finds nothing, a file in `distro/tests` still finds the test, and an ordinary file still finds its program.

## 2026-12-31 - Four of our own packages, built again without the build folder

- **Problem:** `vulkan_loader`, `vulkan_tools`, `wpa_supplicant` and `pdfium_devel` were built before #6564 took the folder of the build out of the programs. They still named it, and `PDFTranslator` in the system package with them.
- **What changed:** new versions from the same sources and options, with only that folder gone: `vulkan_loader` 1.4.367-6, `vulkan_tools` 1.4.367-4 (from 1.4.367-3, which has no vkcube yet), `wpa_supplicant` 2.11.r5.10-1 and `pdfium_devel` 8206.0-2.
- **Found on the way, repaired:** a new pin of `pdfium_devel` or Skia did nothing on a computer that had built before. `pin-mesa-packages.sh` unpacked the library only when there was none, so the old one stayed in use. It now remembers which version it unpacked and does that again after a change.
- **Mesa 26.3.2-17** goes in too: on Intel a shader that writes into a buffer from outside keeps out of the L3 cache (`haiku-anv-outside-write.patch`). Without that, short streaks of old picture stayed on the screen when the card renders straight into it (boot 62, #5649, #6493). What it costs in speed on Intel was not measured.
- **Limits:** the packages do not say how they differ on the inside; nothing about what they do should change.

## 2026-12-31 - Appsolutely: Atomic Tanks

- **What changed:** Atomic Tanks 1.0 is in the store, a new version of a BeOS game of 2000 (r5-apps pull request 27). What's new has a section (build 10134), which also names AMD's own driver (#6551).
- **Licence:** the program, the pictures and the sounds are R5's own, MIT. No licence was found for the original, so nothing of it is used but the name, the idea and the names of the weapons. The report is in `docs/LICENSING.md` of r5-apps.
- **Tested:** in QEMU with software rendering, the package that is published: the game started from the Deskbar menu and played turns against two computer players, in R5 light. **Not tested:** the sound, a game controller, the translations on the screen, and a real graphics card.

## 2026-12-30 - AMD's own driver is in the image, and on by default for one card

- **What changed:** `amd_gpu` goes in the package with the kernel, made by the build of the image as `intel_gpu` is. It is on without a setting for Barcelo (`1002:15e7`), with the screens and video. The owner decided on 31 Dec, after the test on a card, that it stays the default.
- **One driver for each card.** Until now a stick had to block `radeon_hd`. Now both drivers read `r5_gpu_maker.h`: `radeon_hd` never takes a card that is on there, also not with `gpu false`, in safe mode, or after a start of `amd_gpu` without a picture. Then the picture is the firmware's and the processor renders. For every other AMD card nothing changes. No setting brings `radeon_hd` back on this card, as with Intel.
- **Found on the way, repaired:**
  - `amd_gpu` and `intel_gpu` looked for a card that is on by default of any maker. With two makers in the table, each would have started on the other's computer, failed, and left a message in Settings, Display. Each looks at its own maker now.
  - app_server did not look at the generation of the card when there was no settings file, so on an Intel card without one the copy with AMD's commands stayed wanted.
  - `play-test`, part 3 (two films) has never tested two films. MediaPlayer starts only once: the second one hands its film to the first and ends, and the script took that for "closed by hand". It starts a copy of the program now.
- **Flips** (`gpu_page_flip`) are on by default on an AMD card of the release with one screen. That is only this driver now.
- **The build:** compiling and linking are two steps. `amd_gpu` took 80 seconds to compile here, `intel_gpu` 13, and only when an input changed; a new kernel links them again in less than a second. The driver is 13.6 MB, about 4.9 MB packed (an estimate with zlib).
- **The stick:** `plant-m10-stick.sh amd-default` and the command `amd-check`. `check-pre-stick.py` knows the settings of `amd`, `amd-flips` and `amd-default`: it only knew an older version of `amd`.
- **Tested on a PC:** see pull request #6551. **Tested on the card (boot 65, 31 Dec 2026, one start):** the driver came up from its package without a setting, and the start check found the test picture right in 47 ms. The brightness, the screens off and on with one and with two, and a second screen with the cable in and out went well. Films in H.264 and HEVC 10 bit played on the card, two at once too, and the processor went on when the card was told to stop. There was no restart between the two parts of `amd-check`, so its line about the card at rest failed for lack of one; the restarts of boots 63 and 64 went well with the same driver. app_server writes `device lost` four times as the last lines at shutdown, as on boot 64; the cause was not looked into. **Not tested:** a start with a second screen already plugged in, and a hang of an AMD card.
- **Sleep:** a computer with this driver does not go to sleep. The driver refuses it and says which card is the reason.
- **Limits:** every computer reads the 13.6 MB once at the start, because the kernel asks each graphics driver whether it knows a card; how long that takes was not measured. The minimum image has no firmware for it, so there this card gets the firmware's picture.

## 2026-12-31 - The plan: a maker's driver is on for every card it knows (documents only)

- The owner decided on 31 Dec that AMD's and Intel's own drivers are to be on by default on every card they know, with checks at each start that nobody sees (#6561). `docs/design/GPU-LINUX-CORE.md`, section 16, has the order and the cards that stay off. Nothing in the image changes: only the cards in `r5_gpu_maker.h` are on. The rule in `AGENTS.md` changes later, with the owner's yes on the text.

## 2026-12-31 - Intel's Arc A cards start in a test on a PC, off by default

**No real card has run this.** R5 has no computer with an Arc card, and the driver `intel_xe` is not in the image ([#6398](https://github.com/r5-operating-system/r5os/issues/6398)).

**Arc A goes through Intel's driver `xe`,** the one for Arc B and Lunar Lake, by the owner's choice. Linux itself takes `i915` for it and has `xe` for this chip as an experiment only. What that gives up is in `docs/design/GPU-LINUX-CORE.md`, section 18, "Arc A on `xe`".

- **Repairs for faults in the chip.** `xe` lacks six that `i915` has. Five are in R5 now (`r5_xe_wa.c`, `r5_xe_lrc.c`, `r5_xe_gt.c`). The sixth only saves power at rest, and is left out.
- **Memory in pieces of 64 KB.** The picture that the computer's firmware left stays on the screen on such a card, too.
- **R5's library for Mesa** gives the answers that belong to the older version: a clock of 36 bits, other numbers for types of memory, no "do not compress", and a spare page behind empty addresses, without which Vulkan would not start there.
- **Not taken:** DG1, the card before Arc A, and the cards for servers with the same chip.

**The open repairs for Lunar Lake and Arc B are sorted.** Intel's compute driver, media driver, `gmmlib` and compiler were read, and the history of the firmware. None has one of the twelve numbers. One repair is not for these chips, four are for things that R5 does not do yet, and seven R5 can reach. Section 18 says what each may do to a person: one can damage memory, most of the others can hang the card. It also has four ways around them. None is built; no real card starts before that is decided.

**Tested.** Only on a PC, with made-up cards under the unchanged Linux drivers, on 31 December 2026. `test-linux-xe.sh`: 26 runs on Lunar Lake, Arc A and Arc B passed; on the Arc A 40 jobs, a job that hangs, six programs at once, a card that is lost, Mesa's calls, and memory that the processor does not see. The nine runs of Arc A were also done once as its smaller chip (G11), before the spare page was there. `test-linux-amdgpu.sh`, `test-linux-layer.sh`, `test-linux-screen.sh` and `check-linux-layer-haiku.sh` passed. In `test-linux-i915.sh` every program passed, but the thread check, run twice, reported three races that it did not know, each once. Two are in Linux as it is, while `i915` stops: a word that says whether GuC may be used is changed and read without a mark. In the third the made-up card reads a page that was just emptied. None is from this change. All three are on the list in `races.py` now, with the reason. The i915 test ran in full again after the last change to that list; the entry for Intel's newer cards has the result. Not tested: an image, QEMU, Mesa itself, or a real card.

## 2026-12-31 - Intel's newer cards start in a test on a PC, off by default

**No real card has run this.** R5 has no computer with one of these cards, and none of them is on the list of cards that start by themselves (`r5_gpu_maker.h`). This is the part of step L6h that a PC can show ([#6398](https://github.com/r5-operating-system/r5os/issues/6398)).

**The shared parts change for Comet Lake, too.** `r5_i915*.c`, `r5_work.c` and `r5_wait.c` are also in the driver `intel_gpu`, which is on by default on the card `8086:9b41`. This version of them has not started on a real card yet.

**Intel's driver `i915`, on made-up cards:**

- **Alder Lake-P.** A small processor on the card (GuC) hands out the jobs. The driver starts with it, runs jobs of several programs at once, ends a job that hangs, survives a card that is lost, and stops.
- **Meteor Lake.** The same, with the engines for video in a second part of the card. R5's side looked at one part only: interrupts, the state of the firmware for H.265 and "is the card lost" now go through all parts.
- **The job behind a job that hung could still run.** R5 ends a job that takes longer than 10 seconds with `i915_request_cancel()`. When GuC reset that job at the same moment, Linux switched the context on again, and the next job of the program ran after all. The full test found it. With GuC, R5 now ends the whole context, as Linux does after a hang (`r5_i915_jobs.c`). Before: 13 failures in 192 hangs on the made-up Meteor Lake, with eight tests at once. After: none in 192.
- **The first picture.** On Meteor Lake `i915` asks the card itself for the memory that the computer's firmware set apart, and the picture on the screen is in it. R5 keeps `i915` out of it.
- **The third small processor (GSC) stays off.** It is for protected video, and only a reset of the whole card stops it. Without it the video part does not sleep as deep.
- **A thread that stayed behind** on Meteor Lake and Arrow Lake: without GSC Linux forgets a work queue, and its thread sleeps in the code of the driver. After a start that fails the kernel unloads that code, and waking the thread would stop the whole system. R5 now ends the queue at every stop and after every start that fails, also an early one.
- **Raptor Lake and Arrow Lake** go the same way in the code. They were not tried by themselves.

**Intel's driver `xe`, three points of [#6402](https://github.com/r5-operating-system/r5os/issues/6402):**

- **A read of freed memory when a card is lost.** There were two causes. The scheduler of jobs could free a job while `xe` went through its list: `xe` started a queue again when the card gave no answer for 5 seconds, at the moment that it was being stopped, and the end of a job could put work in a queue after the stop. That is repaired around Linux's files (`r5_xe_gpu_scheduler.c`, `r5_sched_main.c`). The second one is in R5's layer, so under `i915` and `amdgpu` too: `destroy_workqueue()` freed a queue while the end of a job could still use it. Linux waits for that, and now R5 does (`r5_work.c`). With the timing forced by a delay, the test read freed memory in four runs of four before the second repair, and in two of four before the first. With both, four of four passed.
- **Memory that the processor does not see.** A made-up Arc B with 1 GB, of which the processor sees 256 MB: buffers behind that part take the work of a job, and a copy brings it back.
- **A job no longer waits for room.** A job whose buffers have no place now hears "busy", and the shell asks again, as with AMD. In the test, with the card's memory full and two jobs that hang, two jobs were handed over in 1 ms. A change of the addresses may still wait. So may a job, when the memory for `xe`'s own small jobs is full.

**Also changed:** the mark that a thread was woken (`r5_wait.c`) is set in one piece. The thread check found it. No lost wake-up was seen.

**Tested.** Only on a PC, with made-up cards under the unchanged Linux drivers, on 31 December 2026. `test-linux-xe.sh`: 17 runs passed. `test-linux-i915.sh`: Comet Lake, Alder Lake-P and Meteor Lake passed, each with the memory check and the thread check. The first full run failed: it found the job behind a hang, and two mistakes in the made-up card and the test. In the second one every program passed, but the thread check reported three races on Meteor Lake, all between the test's own program and the made-up card; after that pair went on the list in `races.py`, only that run was repeated, and it passed. The test now counts the threads that stay after a start that fails: one on the made-up Meteor Lake before the repair of the work queue, none after. After that repair the i915 test ran in full twice more, together with the change for Arc A. The first time the test of a lost card failed on Alder Lake: the healthy job had the engine first, and the test did not allow for that. It does now. The thread check also found a race that is in Linux as it is; that one is on the list. The second time everything passed except the thread check, which found one race on each card, all in the new wait of the test itself. After that was repaired only the thread check was repeated, on the three cards, and it passed. `test-linux-amdgpu.sh`, `test-linux-layer.sh`, `test-linux-screen.sh` and `check-linux-layer-haiku.sh` passed. Not tested: an image, QEMU, or a real card.

**Limits.** With GuC a job that hangs is ended after about 12 seconds on the made-up cards. When the card is lost, `i915` does not know whose job it was, so every program hears that it was not its own. The registers that R5's screen driver shares with `i915` on these cards, and Intel's real firmware, need a real card.

## 2026-12-31 - A program no longer holds the folder it was built in

- **Problem:** GCC writes the full path of a source file into a program for `__FILE__`. `app_server`, `libr5display_amd.so`, `PDFTranslator` and the makers' drivers had the home folder of the build in them, and so had the packages `vulkan_tools`, `vulkan_loader`, `wpa_supplicant` and `pdfium_devel`.
- **Change:** the whole build uses `-ffile-prefix-map=$HOME/=`, also the scripts that build those packages. `vulkan_loader` was configured with the folder of the build as its install folder, and looked there for its own settings; it now uses `/boot/system`. How it finds drivers does not change. `wpa_supplicant` and `vulkaninfo` no longer carry the debug information of GCC's own library.
- **Limits:** the packages that are already published have not been built again. `PDFTranslator` takes its code from the published `pdfium_devel`, so it keeps the old paths until there is a new one. Jam does not compile a file again when only the options change: a build folder from before this change needs the old objects of `app_server` and `libr5display_amd.so` compiled again.

## 2026-12-31 - What's new for build 10133

- One section, for what came in since build 10132 and what a user notices: a click anywhere in a row selects the file (#6546), the Overview page of Activity Monitor (#6516), and network shares with a password (#6537). The network shares were tested in QEMU with a Samba server, not with Windows or a NAS.
- **The page showed old texts.** In an image of 31 Dec it began at build 10128, while the file had 10133: Jam linked `AboutSystem` again when the text changed, and kept the compiled resources that hold it (from 29 Dec). `r5_whatsnew.txt` and `r5_licenses.txt` are now inputs of those resources. This only went wrong in a build folder that was used before.
- Play on (#6542) is in the image and not in What's new: no real TV has played anything from it yet.

## 2026-12-31 - R5 checks at each start that the graphics card really works

For cards that use the maker's own driver (`intel_gpu`, `amd_gpu`). Design, with the reasons: `docs/design/gpu-linux-core/START-CHECKS.md`. Nothing of it is visible, and no other card is turned on by it.

**What R5 looks at.**

- **A test picture.** Before the first frame of the desktop, app_server has the card render 64 by 64 pixels into memory and compares them with what they have to be. Three wrong pictures in a row, or a card that does not finish, and this same start goes on with the processor.
- **The link to the built-in panel.** After each new mode the panel is asked whether it receives the signal. `amdgpu` goes on after a failed link without telling anybody, so R5 reads the panel's own answer.
- **How the start ended.** A start has passed when somebody signed in, after three minutes, or when the computer restarted or went off in order. So has a start without a monitor, once the card rendered the test picture or something else renders the desktop. When it was switched off with the button before that, it has not.

**What happens then.** A wrong picture or a panel without a signal turns the maker's driver off for that card. After anything else, such as a freeze or a power cut, it is tried once more, and turned off after the second one in a row. The reason is in the syslog, in lines with `start check`. A new version of R5 or of the firmware tries again, and so does one start with `gpu_maker_core false`.

**What is different from before.**

- AMD's screens were not tried again after one start without a picture. Now they get a second try, so a card that freezes the computer does that twice. In return, one power cut no longer turns off a good card.
- For Intel nothing kept a card off that froze the start. Now two such starts do.
- `radeon_hd_screen_start` keeps its name and its text. New is `<driver>_start_try`, for a start that has not passed yet. A failure report has it too.
- On a full or read-only disk a driver that has the screens does not start, as before. That does not count against the card.
- With two cards, a wrong picture counts only for the card that rendered it.

**Left out:** the checksum of the pipe (`amdgpu_dm_crc.c`). R5 cannot calculate what it should be, and it says nothing about the panel.

**Tested on a PC:** the decision (`scripts/test-gpu-start-check.cpp`), the judgement of the picture (`scripts/test-start-picture.cpp`) and the question about the link with a made-up card (`scripts/test-linux-screen.sh`). **Not tested:** a real card, an image, and how long the test picture takes on one. The panel's answer on AMD was asked of a made-up panel (`scripts/test-linux-amdgpu.sh`), also after a failed training.

## 2026-12-31 - Four more kinds of AMD cards start on the PC

**What changed.** AMD's own driver now also starts on a made-up GCN 1 (Verde), Vega 10, RDNA 1 (Navi 10) and RDNA 3.5 (Strix). With the seven from 30 December that makes eleven kinds. Each one starts, tests its rings, runs the jobs of a program, comes to rest and stops. This is step L7.3 of `docs/design/gpu-linux-core/AMD-FAMILIES.md`. Nobody has started a real card of these four, and nothing is on by default because of this.

**One fault in R5's layer.** On GCN 1 the driver hung when it stopped. `amdgpu` waits there for a piece of work that it never set up when the power part is off, and `flush_work()` in `r5_work.c` waited for ever. Such a piece of work now counts as finished, with one line in the log the first time; a cancel already did that. `promises.c` checks it. The other three found nothing in R5's own code.

**The made-up card.** It plays GCN 1's own packets for copying, compute rings without a doorbell, registers in the second window, the messages of the newer power firmware (14.0), and the table of clocks that DCN 3.5 asks for.

**app_server's copies on GFX 10 to 12 (L7.5)** are worked out on paper in the same document, section 5. It is the same packet as on GFX 9, with other choices for the caches, and pieces of at most 32,736 bytes from GFX 11 on. The code is not written: a made-up card has no caches and cannot show whether the screen gets the copy. The processor keeps copying on those cards.

**How this was tested.** On a PC, without an image and without a real card. The driver made 29 starts on the eleven kinds, and each kind also came to rest. The tests of the layer, the screen part, i915 and xe passed, and all the drivers link against Haiku's kernel.

**Limits.** GCN 1, Vega 10 and Navi 10 start without their part for video. The video BIOS is that of a test computer with other tables. The picture, the clocks and the fan need a real card.

## 2026-12-31 - The build scripts look up the home folder themselves (#5037)

- **Problem:** about 110 scripts had one fixed home folder in them, so they only worked for one login name.
- **What changed:** scripts that run in WSL use `$HOME`. `check-pre-stick.py`, `publish-release.py`, `write-stick.py` and `run-vbox-r5.ps1` run on Windows and ask WSL for it. The machine files of Mesa name the folders with `@R5_HAIKU@` and so on, and `build-radv.sh` fills them in as `build-libdrm.sh` already did. The documents say `~`.
- **Checked:** the machine files for Mesa come out with the same text as before, so nothing is built again for this. Every changed script parses, and the three Windows scripts in Python find the same folders. The first image built with it is noted in the pull request.

## 2026-12-30 - Tracker: click anywhere in a row to select the file

- **Problem:** in a list the whole row is blue when a file is selected, but only the icon and the text itself reacted to a click (`BPose::PointInPose()`).
- **What changed:** a click or a double click counts in the whole row (`BPoseView::FindPoseInRow()`). From the name up to and including the size, a press that moves drags the file and the right button opens the menu of the file. In the empty part after that, a press that moves draws the selection rectangle and the right button opens the menu of the window, as before. A name is still only renamed by a click on the name. With Shift or Command, a click in the empty part counts when the button is let go, so a rectangle from there still adds to the selection. An open or save panel drags no files, so there the rectangle still starts right after a name.
- **Unchanged on purpose:** a drop still asks `FindPose()`. In a full list, a file dropped next to a name goes to the folder of the window and not into the folder of that row.
- **Tested in QEMU** with b162 and b163: a click and a double click on an empty part and on a date, Shift and Command, the right button, the rectangle, dragging, renaming, and the file window of MediaPlayer. All as described. **Not tried:** a real computer.

## 2026-12-31 - The commits since 26 October have new numbers

- **What changed:** the history of this repository was written again on 31 December 2026. Every commit since 26 October has a new number, with the same files and dates. The commits of Haiku itself did not change. The commit numbers in the documents, the tracker and the comments are now the new ones, also in the archived changelogs; no other word in them changed.
- **If you have a copy:** make a new clone. A pull from an old copy brings the two histories together.
- **How this was tested:** each rewritten commit was compared with the one before it: 10,314 changed, none is missing, and `main` has the same files as before.

## 2026-12-30 - Play a film, a song or a picture on a TV

**What was missing.** R5 could send the sound of the computer to an AirPlay speaker, and nothing to a TV.

**What changed.**

- **MediaPlayer** has a button "Play on" beside the volume. The window finds the Chromecasts and TVs with Google TV in the home network. The film goes on there at the same place, and the controls, keys and menus of MediaPlayer work the TV. "This computer" brings it back.
- **On the TV** the R5 pebble comes first, once for each connection, and then the film.
- **When it goes wrong** a red note says why: the TV can't be reached, can't play the file, or something else plays on it. It offers Try again, Play here or Choose another device.
- **ShowImage** has "Play on…" in the File menu.
- **The Deskbar item of AirPlay is now "Play on".** It shows what the TV plays, with Pause and Stop, and below it where the sound of the computer goes. Its menu opens at once. Before, it searched for 0.9 seconds first, in the Deskbar itself.
- **Settings, Discovery** also finds these devices.
- **For programs:** the Cast Kit in `libr5media.so` (`<CastKit.h>`), `B_SUMMARY_ONE_LINE` for `BSummaryListView`, and three symbols: a TV, a computer and a speaker.

**How it works.** The TV fetches the file itself. `cast_server` hands out that one open file, only to the address of the TV, under an address with 128 random bits, and only while it plays. It runs as the person, never as root, and quits when the TV is done. The code is our own; the field numbers of a message come from Open Screen (BSD-3-Clause). Google's SDK is not used.

**Tested on a PC.** `scripts/test-cast-message.cpp` and `scripts/test-cast-file-server.cpp` (new, in `host-tests.py`), with 60 seconds of broken messages. The made-up TV `scripts/cast-test-receiver.py` with a small made-up sender. Every changed file was read by R5's compiler, without linking.

**First run in QEMU (30 Dec).** The made-up TV was found, a picture from ShowImage reached it, the Deskbar showed it and Stop ended it. Three mistakes, repaired since:

- MediaPlayer stopped at every start. It asked for glass after `Show()`, which unlocks the window, and `set_view_glass()` needs the lock. It now asks before `Show()`. The other calls run with the window locked.
- The seek bar and the volume bar stood in an opaque box on the glass, because `BSlider::Draw()` fills the space around its bar. The two sliders leave that to app_server, as Writan's zoom slider does, and the ends of the bar blend with what is behind them.
- The Deskbar item showed a time and Pause for a picture. It now has only the name and Stop (`BCastStatus::IsPicture()`).

**Second run in QEMU (31 Dec), again with the made-up TV.** A film of ten minutes, pause, play, seek, volume, the Deskbar item with its time, Stop from the Deskbar (the film goes on here at the right place), a TV that goes away, a TV that refuses the file, Try again, the next film of the playlist, and `cast_server` killed. All worked, and the boxes around the sliders are gone. One mistake, repaired since:

- Small dashes stayed in the volume slider where the knob had been. The round knob of R5 Modern is one pixel larger than `BSlider::ThumbFrame()` and has a shadow under it, and `BSlider::SetValue()` redrew only that frame. It now redraws two pixels more on each side. That is in `libbe`, so it holds for every slider with this knob. `BChannelSlider` always redraws everything.

**Third run in QEMU (31 Dec, b164).** A film and a song in two windows, the lock, and the volume slider, which leaves no dashes now. All worked.

**Independent review (31 Dec).** Repaired, tested on a PC and not run in R5 yet:

- "Quieter" could make the TV very loud: until the film played, MediaPlayer took 1.0 for the TV's volume and counted from there. It now sends no volume and no mute before the TV has told its own (`BCastStatus::HasVolume()`), and shows the TV's volume as soon as it is known.
- A file in a playlist that does not open ended the TV, and the next film started on the computer with sound. The TV now goes on with the next one. It stops when nothing follows.
- The red note stayed when the film went on here with the space bar, the play button or the menu, and "Try again" then went back to the old place. The note now goes away, and "Try again" starts where the film is.
- A TV that refuses a film after it began to load it left MediaPlayer on "Playing on" for ever. The made-up TV can do this too (`--fail late`).
- An older status of the TV pulled the volume knob back while it was dragged. The slider now keeps its place under the hand, and `cast_server` skips what the TV said before it answered the last volume.

**Catalogs.** MediaPlayer, ShowImage, `libr5media.so` and `cast_server` are new in `distro/catalogs`, in Dutch, German and French. Haiku's translations are kept. The new texts are drafts, marked "Needs editing", so they stay English until someone checks them. A text in a catalog may end in a space, such as "Error: ", so `scripts/check-pr-policy.py` lets that pass in a `.catkeys` file.

**Limits.** Log out while a film plays on the TV was not tried in R5 yet, and no real TV was contacted. Only files that the TV can play as they are: no `.mkv` or `.avi`. The film goes over the home network without encryption. No playlists on the TV, no subtitles. The design: `docs/design/CHROMECAST.md`.

## 2026-12-30 - Play on a Chromecast: research, plan and mockup

**What was missing.** R5 can send the sound of the computer to an AirPlay speaker. It cannot play a film, song or picture on a Chromecast. The owner asked for that.

**What changed.** Only documents: `docs/design/CHROMECAST.md` with how casting works, what R5 has and misses, the licences, Google's terms, the safety of a small file server on the home network, a plan in steps and a test plan. The mockup is `docs/design/chromecast-mockup/index.html`.

**Limits.** No program code. No device was contacted. What a real device asks from the file server, and what Google's terms mean for a sender without its SDK, is open; the document says so.

## 2026-12-30 - Video from AMD's own driver: right on the card, and one repair

**Seen on the card.** On an AMD test computer (VCN 2.2) AMD's own driver decoded ten of ten test films right, 120 of 120 pictures each: H.264, H.265 and VP9, with 8 and 10 bits, 1080p and 2160p. In MediaPlayer one film gave 598 pictures from the card. When the card stopped after 300 pictures, the processor went on. Two films at once was closed by hand and is not judged. The hang was not tested.

**What was wrong.** The part of `play-test` that shows a film without a copy failed: the film came from the processor, and the log said "not a format of the graphics card". That was not the reason. The settings of that start kept the card out of windows (`gpu_present false`), so the window got software rendering. The Graphics Kit then gave the whole program that software device, the decoder too, and it has no video.

**What changed.**

- A program can ask the Graphics Kit for a device with a certain queue: `BGPUDevice(B_GPU_QUEUE_VIDEO_DECODE)`. It gets the card, also when the card does not render in windows. The FFmpeg add-on does this now.
- `BGPUDevice::IsForViews()` says whether the windows of the program can show an image of that device. When they cannot, the add-on copies the picture. Before, such a picture would have been black.
- The log says whether the card renders the film in the window or each picture is copied, and that a card's Vulkan driver has no video when that is the reason.
- `play-test` judges "without a copy" by that line. When the card does not render in windows it says so and does not judge that part, but the film still has to come from the card.
- **Two refused jobs in the same log** were not from a film. They came 28 seconds after `amd-next` in the start before, where the test plan has `r5-gpu-isolation`. It sends two lists of 14 words, and AMD's own driver only takes a multiple of 8. The list has 16 words now, and the test accepts a job that goes on after its fault, as long as it has not seen the other program's page. app_server's copy to the screen had the same fault and would have fallen back to the processor; it is filled up to a multiple of 8 too. The log now says "size or place of the commands" for this and not "mapped".

**Tested.** On a PC, with software in the place of the card: the Graphics Kit with a card that decodes and does not render in windows, and the FFmpeg add-on with a window on another device. The kit, the add-on (FFmpeg 8.1 and 6.1) and MediaPlayer's view compile with R5's compiler. `play-test` ran on a PC with a made-up player, once for each answer. Four tests of a lost card failed before this change too, because they expected the card to be tried again in the same program. The design says it is not, so the tests follow the design now.

**Limits.** The repair ran on the card on 30 Dec 2026, in a start with video on: 563 and 592 pictures, and the check passed. That start had `gpu_present` off, so whether AMD's card shows a film without a copy is still open.

## 2026-12-30 - AMD's own driver renders the desktop on a real card, off by default

- **On the card (boot 64, 30 Dec 2026, an image of `main` with #6470 and #6509):** three starts. In the first two the card rendered the desktop, with shadow and glass, and showed it with page flips (`scanout through vulkan 1920x1080`, `the first flip: No error`). None of the flips in 21 measurements of 10 seconds came late. The card shows the pointer itself.
- **The screen firmware:** no `DMCUB error` any more, now that `udelay()` waits the whole time.
- **Resolution:** 1680x1050 and back. How long the change took was not measured.
- **Restart:** twice with programs open. The card was at rest in 397 and 410 ms and no call was left behind. app_server logs "device lost" when that happens; the card refuses calls then on purpose.
- **Stack:** a program's call left 9,848 bytes at least, the screen code 10,312.
- **Not tested on a card:** a second screen, pulling a cable, the brightness, screens off and on, sleep, and a film in a window without a copy.

## 2026-12-30 - AMD's own driver shows the picture on a real card, off by default

**Tested on a card (boot 63, 30 Dec 2026, `main` `0d11435923`).** The black screen of 29 Dec is gone. The driver started three times in a row, each time with a picture of 1920x1080 on the built-in panel, and both restarts went well. Ten films of ten were the same as from the processor, 120 of 120 pictures each. In those starts the processor rendered the desktop.

**What was found in the logs, and what changed.**

- **"DMCUB error" in each start.** The screen's firmware refused nothing: a command took longer than Display Core waits. The times point to "panel power off", which took up to 133 ms in the recording of Linux. R5's layer waited shorter than Linux, because `udelay(1)` ended at the next whole microsecond. It waits the full time now, also for Intel's drivers. That the line goes away is not shown yet; the steps of a start now name each command and the long waits.
- **"Failed to create cec notifier" and "BO_CREATE refused, vram" are harmless:** R5 has no remote control over HDMI, and a film that does not fit in video memory goes to the computer's memory.
- **The next stick would have shown no flip.** `plant-m10-stick.sh amd-flips` turned `gpu_page_flip` on, but not the two settings it needs. It does now. `amd-next flips` is new, `amd-next amd` lets the processor render the desktop, and `amd-next r5` takes the test lines for the desktop away.

**What an independent review found, repaired.**

- **A program could crash the kernel.** Between making a buffer and giving the program its number, the lock of the card was free for a moment. When that last step failed, another thread could free the same number, or get it for a buffer of its own that then went away. It was only on this branch. Making, giving the number and taking it back are one step again. A test with two threads crashes with the code from before and passes now.
- **The kernel's debugger could write in memory that was no longer the screen's.** amdgpu keeps a picture in its place only while a screen shows it. The debugger's picture now stays in its place for as long as the debugger has the address.
- **The accelerant for the makers' drivers:** when a card refuses a mode, the picture that was there is no longer cleared; an output has the driver's own name, so a monitor in DP-2 is DP-2 also when it is alone; and the memory for the pictures goes back when the start fails.
- The accelerant's Jamfile did not name the directory of `r5_screen_calls.h`.

**What two more reviews found, repaired.**

- **With `gpu_debug` each new mode took a second longer from the second minute on.** The log of a start ends after a minute, but the screens still waited half a second for each of its lines. After the end nobody waits, and the last lines are still written.
- **At a restart, programs could still call a card that was being stopped.** app_server asks for its screens twice a second until the end. Now the screens and the calls of programs are closed first, for Intel's drivers too, and only then does the card stop. That waits ten seconds at most.
- **A start that failed late could count as "not a card for this driver".** Then nothing remembered the failure, and each start would fail in the same way without a picture. That answer is only given now when the card was not touched. The drivers `i915` and `xe` had the same.
- **`amd-next` said that the next start is with AMD's driver, also after a No** at the administrator prompt, when the mark of a failed start was still there. It stops with an error now.
- With `gpu_debug` the log says how much of the stack a program's call left. That was only known for the start and the screens.

`docs/design/gpu-linux-core/AMD-START.md` has the comparison with Linux, the path of the desktop with flips, and why the streaks of Intel's screen cannot come from the copy here.

**Tested on a PC:** the driver compiles for R5, and the tests of the layer, the screens and the made-up cards pass. **Not tested:** the longer wait and the new lines on a card, a desktop that the card renders, flips, an external screen.

## 2026-12-30 - Tracker no longer hangs when you go up a folder (#6543)

- **Problem:** open a folder, click the Up arrow, and Tracker could stop for good, with nothing in the log. Seen on a computer in `mail/in`; in QEMU it hung on the fourth try.
- **Cause:** the line from #11029 that keeps the folder you left selected (in the tree since 3 Nov 2026) starts a delayed task while the window is locked. The task loop runs its tasks with its own lock held, and that task waited for the window. Each waited for the other. `Navigator.cpp` already warned about this order. It was easy to hit: after opening a folder, the task looked every 0.2 seconds, for 5 seconds, for a folder that could not be there.
- **What changed:** the window asks for the selection with a message (`kSelectChildSoon`) and no longer starts the task itself while it is locked. The three tasks of Tracker's task loop (`SelectChildInParent()`, `CloseParentWaitingForChild()`, `SelectPoseAtLocationInParent()`) no longer wait for a window. When it is busy they run again a moment later. The way into a folder starts no task any more.
- **Tested in QEMU:** into a folder and up with the arrow, 58 times on two guests, with 0.05 to 1.2 seconds in between. Tracker went on every time and the folder that was left is selected, with Alt+Up too. After Delete the next item is selected. Not run on a computer yet.

## 2026-12-29 - A refused screen mode changes nothing (step L5, #6400), off by default

- **Problem:** with `amd_gpu` and `intel_gpu`, a new shape for the picture in a buffer (`width`, `height`, `bytes_per_row` in `R5_SCREEN_COMMIT`) took the place of the old one before DRM had answered, also when the commit was only a question. After a refusal a flip to that buffer failed, the kernel debugger got the wrong length of a row, and deleting the buffer left the screen on. Found in a review.
- **What changed:** a buffer gets its new picture only after a commit that went through (`keep_pictures()` in `screen/r5_drm_screen.c`). Two screens that show one buffer in the same size share a picture, and deleting a buffer takes it from every screen, also when they show it in different sizes.
- **Also:** the accelerant `r5_screen` copied the first connector before it looked whether there was one. The copy was not used.
- **Tested:** on Linux, `scripts/test-linux-screen.sh`, with checks on memory and on threads: a question, a refusal, a flip, a delete, and one buffer on two screens. The check on threads found one race in DRM itself, in a test that was there already: `drm_gem_object_handle_put_unlocked()` looks at a counter before it takes the lock, only for a warning. It is on the list of known ones now.
- **Not tested:** a graphics card.

## 2026-12-29 - AMD's own driver turns the screens off and sets the brightness (step L5, #6400), off by default

- **Problem:** with `amd_gpu` the screens stayed on when the timer or the lid asked for off, and the brightness of a laptop's panel could not change.
- **The same code as `radeon_hd`:** the accelerant `r5_screen` now uses `accelerants/common/r5_screens.cpp` for the outputs, the flips, the pointer and the screens off and on. Its own file has the start, the main screen and its modes, and the brightness.
- **Screens off and on:** a change to no screens at all, as `radeon_hd` with Display Core does it. The light and the power of the panel go too. What app_server changes meanwhile comes on the screens later. When they do not come on together, the main screen comes on alone, and app_server starts the others again.
- **Brightness:** AMD's code gives the light of the panel to Linux's class for it. R5 keeps it there (`screen/r5_drm_light.c`) and finds it by the connector. The lowest value is the lowest light that AMD's code allows for the panel, not off. A panel that is off keeps the value for later.
- **No self refresh of the panel:** AMD's code can let the panel show its own copy of the picture (PSR and Panel Replay, on by default on the newer chips). Such a panel does not see what app_server draws into a picture that stands still, so it is off (`amdgpu_dc_debug_mask` in `amdgpu/r5_amdgpu.c`).
- **Limits:** only the main screen has a brightness. The sleep of the whole computer is not there. The kernel keeps a computer awake when its graphics driver has no part for sleep (`docs/POWER.md`).
- **Tested:** on Linux, 29 Dec 2026. `scripts/test-linux-screen.sh` sets and reads the light of a made-up panel and turns two screens off and on, with checks on memory and on threads. `amd_gpu` and `intel_gpu` compile and link against R5's kernel, and the accelerant and the engine compile with R5's compiler.
- **First start on a card, 29 Dec 2026 (the version of #6445, one screen):** black screen, and the computer stood still within about a second. The log has no line of the driver, so the cause is not known. The firmware's picture always goes away halfway through AMD's start, so a black screen does not say which part stopped. `gpu_maker_screen false` leaves the screen part out and keeps the firmware's picture.
- **Not tested:** the accelerant with app_server, a build with Jam, an image, and any graphics card.

## 2026-12-29 - AMD's own driver shows more screens and sees a cable come and go (step L5, #6400), off by default

- **Problem:** `amd_gpu` showed one screen. A monitor on another connector stayed dark.
- **What changed:** every connector of the card is a screen for app_server, as with `radeon_hd`. The main screen is the built-in panel, or else the first one that is there. The extended desktop, the Display page and the places of the screens work through the same hooks (`r5_display_outputs.h`), and app_server does not change. Another mode is a mode from the screen's own list.
- **A cable:** AMD's code hears of it from the card and tells DRM. R5 counts that, and the accelerant asks for the count twice a second. Only when it is another number does it ask the driver what is there. A screen whose cable is out goes off; the others stay as they are.
- **What app_server draws into is named:** it was the first screen of the last change. Now the accelerant says which buffer it is (`main_buffer` in `R5_SCREEN_COMMIT`), also while a flip shows another one.
- **Another screen's mode and flips:** a change on one screen keeps what the others were flipped to. The driver remembers the last picture of each screen, so this also works when the program that drew it has given the buffer back.
- **Limits:** at most four screens on at once. When the main screen itself is unplugged, app_server keeps it; it lights again when the same screen comes back. A screen behind a dock or another screen that splits one DisplayPort cable (MST) is not found: DRM makes a connector for it later, and R5 looks for connectors once. No sleep and no brightness.
- **Tested:** on Linux, 29 Dec 2026. `scripts/test-linux-screen.sh` runs two screens with flips on both, one that goes while the other flips, and a cable that comes and goes, with checks on memory and on threads. The accelerant, the engine and `Screen.cpp` compile with R5's compiler.
- **Not tested:** the accelerant with app_server, a build with Jam, an image, and any graphics card.

## 2026-12-29 - AMD's own driver draws the pointer and shows pictures without a copy (step L5, #6400), off by default

- **Problem:** with `amd_gpu` on the screen, app_server drew the pointer itself and copied every picture to the screen. A frame could show half old and half new.
- **What changed:** the card draws the pointer over the picture. app_server can have the screen show a picture that the card drew, from the next blank on.
- **How the pointer works:** three images take turns, as with `radeon_hd`. A new image waits for the driver's answer, so app_server can draw the pointer itself when the card refuses. A move waits for nobody, and only the last place counts. `hardware_cursor false` turns it off.
- **How a flip works:** `R5_GPU_SCANOUT_BO` now works with a maker's own driver. The core makes the buffer (`scanout()`, new in `gpu-shell/r5_core.h`) and the shell gives it an address. app_server's side does not change. A card inside the processor without memory of its own gets the buffer in the computer's memory. It flips only with `gpu_page_flip true` and the compositor, both off by default.
- **One thread for the screens:** every call had a new thread of the kernel. Now one thread takes them one after the other, because flips and the pointer come many times in a second.
- **One piece of memory for the main screen:** it is made once, for the largest mode, so app_server keeps its buffer when the mode changes. With a new one the part that draws would have gone on in the old buffer. The accelerant says at each change how the picture lies in the memory.
- **Found by the test:** DRM leaves the pointer of a screen that goes off where it is, and its memory with it. R5 now takes it off.
- **A flip right after another change:** DRM refuses a flip while the change before it is not on the screen, also when that was a new mode. app_server gives flips up after a refusal. The driver now waits for that change, for a second at most.
- **For the test stick:** `AMD_GPU=FILE scripts/plant-m10-stick.sh amd` for the pointer; `amd-flips` also lets the card draw the desktop and flips every picture.
- **Limits:** one screen. During a flip the kernel's debugger draws in a picture that nobody sees. There is no retrace semaphore, so the compositor keeps its pace by the clock.
- **Tested:** on Linux, 29 Dec 2026. `scripts/test-linux-screen.sh` runs flips, the pointer and both at once on DRM's real code with a made-up card, with checks on memory and on threads. A second report about threads is known and is Linux's own (`__drm_atomic_helper_crtc_duplicate_state`). `scripts/test-linux-layer.sh` asks the shell for buffers for a screen, also in vain. `amd_gpu` and `intel_gpu` compile and link against R5's kernel, and the accelerant and the engine compile with R5's compiler. The tests of `i915` still pass.
- **Not tested:** a build with Jam, an image, and any graphics card.

## 2026-12-30 - Network shares: the password is in your own key store, and a share runs as you

- **Problem (#5151):** a network share with a user name and a password could not be saved ("Permission denied"). The mount server runs as uid 0 and asked the key store of the person who is signed in, which only answers that person. `smbfs` would have been refused in the same way, and what a server sends was read as uid 0.
- **The password:** Tracker puts it in the person's own key store, in the keyring "Network shares". The mount server never gets it: a request only says whether there is one. No exception was made in the key store. It asks the person first, with "Allow always" as one of the answers: the mount server once, Settings once for each kind of access (add, read, remove), and again after an update of those programs.
- **How `smbfs` gets it:** not by itself, as was the plan in #5151. The kernel mounts and unmounts nothing else during a mount, so a question that nobody answers would have held up every disk. The mount server starts itself once more before the mount. That program becomes the person, asks their key store, and hands the password over through a FIFO that only uid 0 can open. It is not an argument, and not in a log or a settings file.
- **`smbfs` runs as the person** (`r5_admin_become()`) before it sends anything, with one server for each share. As such a server can be changed by the person it runs as, the kernel ignores set-uid and set-gid on every userlandfs volume. That holds for archives too.
- **When it is mounted:** "Mount when the system starts" now happens after Sign in, and is tried again for 15 minutes, also while the key store is not open yet. Each person has a thread of their own in the mount server, so a question to one does not hold up another.
- **Log out:** Login has the shares of that person unmounted before it stops their programs, by force when something still has them open, and waits 10 seconds at most. Switching to another person and locking leave them mounted; only their owner can open them. A notification about a share only appears for its owner.
- **Changing a share:** when the server, the share or the user name changes, the password moves along. A password that no share uses any more is removed, and when the share could not be saved, the old password is put back.
- **Shares from before:** they stay in the list. Their password was in uid 0's key store, which nothing opens since the stores are encrypted, so it has to be entered again: Edit, type the password, Save. A share without an owner is not mounted until an administrator saves it, as before; then it is theirs.
- **The list was empty after a restart:** since 9 Dec 2026 `mount_server` wrote the list of shares, but put the closing zero on the first character when it read it back. Every share was gone after a restart, with or without a password, and the next change wrote over the file. The zero goes behind the text now.
- **Tested in QEMU** with a Samba server, by an administrator and a standard person: a wrong password and then the right one, a signed and an encrypted share, a guest share, a file open at Log out, opening a zip archive while the key store waits for an answer, and switching to another person, who cannot open the share. After a restart and Sign in both shares come back without a question. Removing a share removes its password. The password is not in the syslog.
- **Tested on a PC:** `scripts/test-network-share-rules.cpp` (new, in `host-tests.py`): Tracker and the mount server make the same key of every way to write an address, and who came and who left. The changed files compile with R5's compiler.
- **Limits:** not run on a computer, and not tried with Windows or a NAS. A share from before that had no owner was not tried. An empty folder can stay behind after a restart (#6541). A server that does not answer still holds up other mounts until `smbfs` gives up, as before. The new sentences of Settings are in the catalogs, but not translated yet.

## 2026-12-30 - Activity Monitor shows what the graphics card does

**What was missing.** Nothing in R5 showed in one place whether the graphics card renders the desktop, runs Vulkan and decodes the film that is playing. The owner asked for that, in the program that is there.

**What changed.**

- **Activity Monitor has a second page, Overview.** It says for the desktop, Vulkan and video whether the card or the processor does it, with the card, the driver, the version and the film. Below are the processor, each graphics card, memory, network, screen, disk and battery, and a list of the programs with their share of the processor and the card. Copy puts all of it on the clipboard. Graphs opens first; its cards are white now, as those on Overview. The first window is 720 by 636, it was 640 by 620.
- **The answer about the desktop comes from app_server.** `r5_is_gpu_accelerated()` worked it out from the driver, and could still say yes after app_server had gone on with the processor. Settings uses the same call.
- **A film says what decodes it.** The decoder tells media_server, and `r5_media_get_video_decoders()` in `libr5media` gives the list.
- **With two graphics cards** Settings named the driver of the wrong one: the sensors were sorted by the name of the driver. They now have the order that app_server uses.
- **A bar that got shorter kept two thin lines of its old length,** in every program with the R5 or R5 Modern look. `BStatusBar` had only the inside of the bar drawn again, and these looks fill it to the edge. It now has the whole bar drawn again.
- `power_battery_info` has the power use (`rate`), and the names of the card and its driver moved from Settings to `libr5ui`. Information says "Rendered by the processor".

**Limits.** A program with a decoder of its own is not under Video. An Intel processor has no temperature here, because its sensor is that of the chipset. A second card of the same maker is still not seen. The desktop has no memory in the list: the kernel tells that only to root. The new texts have no translation yet: Activity Monitor uses Haiku's catalogs.

**Tested.** The first version in QEMU, 30 Dec 2026, light and dark with glass: both pages, Copy and "Add graph", and "Rendered by the processor" in Settings. That run found six faults: no row for the desktop, a last column under the scroll bar, a scroll bar with nothing to scroll, rows that changed places, the lines in the bar, and gray cards on Graphs. All six are repaired and looked at again in QEMU, also in R5 Modern, dark. **Not tested:** a film, a graphics card, a battery. How long the question to Vulkan takes was not measured.

## 2026-12-30 - Documents: `docs/` says again what is in R5

**Why.** The owner asked which documents still hold, checked against the code. Many said "design only, nothing is built" about things that shipped weeks ago, and some described R5 of early November.

**What changed.**

- **Brought up to date:** the roadmap, and the documents that were wrong about what is built, on by default or tested. Mostly a status line; the design under it stays as history. The contracts (`GRAPHICS.md`, `GPU-ARCHITECTURE.md`, `ICONS.md`, `LIBR5.md`, `SETTINGS.md`) got new status text only; nothing changed in the fixed GFX9 sections, except the path of one document.
- **Moved to `docs/archive/`:** `GPU-M6`, `M13-PLAN`, `R5-VS-HAIKU`, `LADYBIRD-PORT`, `GPU-ROUND1-STICK1`, the brief `INSTALL-UPDATE`, and the first plan for Aomi (WebKit), which was in `AOMI.md`. What M13 left open is on #4501.
- **Removed:** `AMD64-PROMPTS`, `REVIEW-PROMPTS`, `WEBSITE-IDEAS`, `briefs/drivers/rtsx`, and 213 old screenshots that no document, script or changelog names. They stay in git's history.
- `POWER.md` had the section "The screens (26 Dec 2026)" twice. The older copy, which said that turning the display off does nothing on AMD, is gone.
- One comment in the code and four in scripts name the new places. No code changed.

**`AGENTS.md`** (the owner's go, 30 Dec 2026): there is a page Fonts and no page Appearance, four preference programs only open their page, the other R5 libraries are named, and two pointers say what is really there.

**Limits.** Where no test is recorded, the document says so. Nothing was built or run for this.

**Checked.** Links between the documents, the old paths in the whole tree, and `scripts/check-pr-policy.py`.

## 2026-12-30 - Block cache: a change that was taken back leaves nothing behind

- **Problem (#6504):** a file system can start a small change inside a larger one and take only the small one back. The block cache then put the old contents back, but kept its own copy of them when the block also belonged to an earlier change that was not on the disk yet. The contents stayed right. But the block stayed "to be written" after it was written: it went to the disk again at the next sync, and could not be freed when memory was low until then.
- **Correction:** the first text here said that a later change could then be taken back to contents that were too old. That is not so: the copy that was kept was the same as the block.
- **Older faults beside it,** found by the review and by reading, none of them seen on a computer:
  - Without memory for the copy of a block that the larger change had changed, taking the small one back also lost what the larger one did to that block. The memory for the copies is taken first now, and without it nothing changes, in both caches. A block that was discarded also stays discarded then.
  - In `fs_shell`, a block of a change that was taken back whole stayed "to be written". A sync could then write it over the data of a file that had got the block.
  - In both caches, such a block was not put with the unused ones, so it was not freed when memory was low.
  - In `fs_shell`, the end of a change ignored it when an earlier change of a block could not be written, and the block came into two lists. The error is returned now, before anything has changed, and the change can end later. The kernel has that order already, but takes the block out of the earlier change instead.
- **And one more in `fs_shell`,** found by the check on GitHub: a read that ends too soon, at the end of a disk that is cut off, does not set an error number. The cache could then say that all was well and hand out a block that is not there. It gives an I/O error now, as the kernel does already.
- **Where from:** the first repair is Haiku's own, commit 188dac8a88 by Augustin Cavalier. The others are not in Haiku (looked up on 30 Dec), and are R5's.
- **Windows:** `windows/setup` has a third copy of this cache, with the same repairs.
- **Tested:** on a PC, with `bfs_shell` on both block caches: `r5cacheabort` (new) fails on the old code of both and passes now, and so does the whole BFS run, power cuts included (359 checks; only "ntfs, removed pages" did not compile, which #6532 repairs). The kernel's file compiles with R5's compiler without warnings.
- **Tested in QEMU:** 10,007 files copied to a BFS volume are the same after a restart, and a volume of 40 MB that was filled and emptied three times has no faults in `checkfs`.
- **Limits:** not tried on a computer. In the kernel, "no memory for a copy" still stops in the kernel debugger first, as before (`FATAL`). In the real `bfs_shell` and in the program for Windows, `FATAL` ends the program: there a failed write or no memory still stops it before the repaired part is reached. Only the test goes on. What a file system did not write in a new block before it took the change back can still be read from the cache until the block is freed, as before.

## 2026-12-30 - AMD's own driver knows every card from 2012 on, off by default

**What was missing.** AMD's own driver was only looked at for the graphics chip of the test computer. For other cards R5 refused some questions, or gave a wrong answer (#6400).

**What changed.**

- **Every family of `amdgpu` is in the build,** with the cards of GCN 1 and 2 and the screen code for all cards before Raven, which was missing.
- **A card with memory of its own:** it ran at the limits for a battery, because R5 did not say that it has mains power. Programs heard that the processor sees all of its memory, where that can be 256 MB. Both are right now.
- **Cards before Vega:** Mesa asks how pictures lie in memory, and R5 refused that. The questions now go to `amdgpu`, which has the list of what may be read. A buffer may have more than one address, as RADV needs on GCN 1 and 2.
- **GFX 11** gets its counters for streamout, and from GFX 10 on "do not cache this" is passed on.
- **The interface grew, so libdrm needs a new package** from the same source: 2.4.134-14. Mesa goes to 26.3.2-16 with it, for Intel's newest cards (#6492) and for the streaks on Intel's screen (#6496). RADV needs no change, also not for AMD video. `r5_gpu_info` and `r5_gpu_read_reg` are 8 bytes longer, for every driver. With the libdrm package from before this, programs are drawn in software on AMD and on Intel. `radeon_hd` gives the same answers as before; `docs/GPU-ARCHITECTURE.md` says what changed.
- `docs/design/gpu-linux-core/AMD-FAMILIES.md` has all families with their driver, screens, firmware, licences and sizes, and the steps in order. `radeon`, the driver for the cards from before 2012, is not taken over (the owner's decision): those cards keep the picture they have now, and the processor draws.

**Mistakes on the way.** "Do not cache this" and Intel's "type of memory" (#6492) had the same number in the interface, from two branches at the same time. Git saw it only because the lines are next to each other. It is 32 now, and 16 is Intel's.

**Tested.** On a PC only, with made-up cards: `scripts/test-linux-amdgpu.sh` starts, uses, stops and rests seven kinds (GCN 2, GCN 4, Raven, Renoir, RDNA 2, 3 and 4). On each a program gets memory, puts one buffer at two addresses, and its jobs end. The tests of the shell and of the DRM library have cases for these cards.

**Limits.** No card of these families has been started. GCN 1, Vega 10 to 20, RDNA 1 and RDNA 3.5 are only compiled. The made-up card draws nothing and does not read the tables of a program. app_server copies with the card on GFX 9.3 only. Nothing changed for a computer that does not turn AMD's own driver on.

## 2026-12-30 - A copied picture or a broken text request no longer crashes the desktop

- **Problem (#6503, found by RenkuOS):** a program could crash app_server, and the desktop with it. A copy of a picture did not have the pictures nested in it: what they draw was missing, and clipping to one of them read a list that was not there. In a request for the bounds of several strings, a string that was missing in the message was freed all the same. And a count below zero or far too large stopped app_server in the same way in other requests.
- **Pictures:** a copy now has copies of its nested pictures. Pictures can be nested 64 levels deep, and one copy takes along at most 4096 pictures: the same picture nested twice on each level doubles the number each time. A picture that a program sends no longer stays in app_server until the program quits, and one that arrives incomplete is dropped.
- **Requests:** `ServerApp.cpp` and `ServerWindow.cpp` check counts before they make an array of that size, for strings, glyphs, polygons and shapes, and answer with an error when the text is missing. The same goes for the size of a mouse pointer and of a bitmap that a program connects again, and for the font names of the menu settings. The path of a font that a program adds was never freed; it is now.
- **Where it comes from:** pictures and the bounds of strings follow DruSatori's pull requests 2433 and 2462 of RenkuOS (MIT). The other checks are R5's.
- **Tested:** `scripts/test-server-picture.sh` runs app_server's own `ServerPicture.cpp` on a PC. With the code from before this, clipping to a missing picture crashes and a copy does not play its nested pictures; now all cases pass. The changed files compile without a warning.
- **Tested in QEMU:** the desktop, a picture inside a picture, clipping to a picture and a program's own pointer.
- **Not tested:** the checks of the requests, which are only read and compiled.

## 2026-12-30 - Intel: one fault in the copy to the screen repaired, the streaks are still there

- **Problem:** with Intel's own screen code and the card drawing (`intel-next screen`), everything that was just drawn had short horizontal streaks on the panel: a menu, an icon, the blue button. Seen on the test stick of 30 Dec. The logs of that start show no error; drawing, page flips and the pointer worked.
- **A fault, read in the source of Mesa 26.3.2 (not the whole cause, see Tested):** `vk_common_CmdCopyBuffer2()` turns a copy between two buffers into a copy between two addresses. ANV then no longer knows that the target came from outside (`anv_address.bo` is NULL), and `anv_mocs()` chooses the last cache for it. That choice overrules the page table, where the kernel had the cache off for this buffer. Intel's screen reads memory and not that cache.
- **What changed:** `haiku-anv-copy-buffer.patch` gives ANV an `anv_CmdCopyBuffer2()` that keeps the buffer. It goes into the next Mesa package (-16).
- **An older fault may be the same one:** #5649 of 17 Dec has the same streaks, with the same copy, on `intel_extreme`. Not checked there.
- **Tested on 30 Dec (boot 60), with Mesa 26.3.2-16: the streaks are still there.** The compositor copied through Vulkan and flipped in that start, so the repaired copy ran. The repair stays, because Linux chooses the cache the same way for such a buffer. The rest of the cause is not known. The next start measures it: what the screen reads, before and after each cache is emptied.

## 2026-12-30 - A key or mouse button no longer stays down when a program is busy

- **Problem (#6505, found by RenkuOS):** app_server does not wait for a program that is busy. When the program's message port was full, the event was thrown away. If that was the release of a key or a mouse button, the program thought that it was still down.
- **What changed:** such an event now waits in app_server (`WaitingEvents.h`) and goes out when there is room, in order. Of mouse moves only the last one waits, and scrolling is still dropped. A pinch or a touch always gets its end. The drop at the end of a drag waits as well.
- **A program that never reads:** it keeps at most 128 events, all programs together 1024. Presses get half of that room, so a key that repeats cannot take the place of its release. app_server tries again after 20 ms, and after 320 ms at most when that does not help. When the window or the program is gone, its events are dropped at the next try. No other program waits for it.
- **The same mistake one step earlier:** input_server threw an event away when app_server's own port was full. It now waits up to a second for a release or a key, once: when app_server hangs, the next events do not wait.
- **Where it comes from:** the way the events wait follows DruSatori's pull request 2456 of RenkuOS (MIT). What is kept of moves, pinches and touches, the limit for all programs together, the longer pauses and input_server are R5's.
- **Tested:** `scripts/test-waiting-events.sh` runs `WaitingEvents.h` on a PC with libbe's own messages and made-up ports: order, limits, a program that is gone, moves, pinches, touches and the pauses. The changed files compile without a warning.
- **Tested in QEMU:** StyledEdit was stopped for 40 seconds and got 300 keys and 40 clicks. After that no key or button stayed down, and typing went on as usual. The keys over the limit are dropped.
- **Not tested:** input_server's wait.

## 2026-12-30 - Appsolutely: BeBattle, Abombniball and 4 Wins

- **What changed:** three games are in the store: BeBattle 2.1.r5.1, Abombniball 1.0 and 4 Wins 1.0. They are new versions of games of 1999 and 2001 (r5-apps pull requests 23, 24 and 25). What's new has a section (build 10132). The games need build 10121 or newer.
- **Licences:** the programs, pictures and sounds are R5's own, MIT. BeBattle follows the rules of the original, whose author allows that; nothing of the other two originals is used. The reports are in `docs/LICENSING.md` of r5-apps.
- **Tested:** in QEMU with software drawing, the published packages: each game started and played for a few turns, in English and Dutch, and in R5 light; earlier builds of the same games in R5 Modern dark, and 4 Wins in Classic. Their sounds reach the sound card (peaks measured in QEMU's recording). **Not tested:** how they sound, a game controller, German and French, and a real graphics card.

## 2026-12-30 - Lines, gradients and bitmaps land in the right place inside a layer

- **Problem (#6506, found by RenkuOS):** a layer (`BView::BeginLayer()`) has a bitmap that is only as large as what is drawn in it, so it starts somewhere inside the view. Painter's fast paths did not count with that. A straight line, the outline of a rectangle, a vertical gradient, an inverted or see-through rectangle and a bitmap came out too far to the right and down, or not at all. They could also write outside the layer's memory, which can crash app_server.
- **What changed:** all those paths in `Painter.cpp` and the ones for bitmaps count with the start of the layer, and so does `Painter::Bounds()`. Masks made of a picture or a shape are drawn the same way, so they are right now as well.
- **Skia was right already:** it places everything through the origin of its target and does not use this offset. In QEMU, a build without this change renders the test window on an ordinary desktop at 100 % exactly as R5 does now. The fault is in Painter's own path, which Safe mode uses.
- **Where it comes from:** DruSatori's pull request 2453 of RenkuOS (MIT). A bitmap at its own size and a rectangle in a given colour had the same mistake and are not in that change; those two are R5's.
- **Tested:** case 8 of `scripts/test-painter-detached.sh` draws 15 things with app_server's own Painter, once in the whole picture and once in a layer, and compares every pixel. With the code from before this, lines, outlines, the filled region and the gradient are wrong, and the test crashes at the inverted rectangle. Now all 15 are the same, and the older cases still pass.
- **Tested in QEMU:** a window with lines, outlines, gradients, bitmaps and pictures in layers, at 100 %, at 150 % and in Safe mode. Everything is in the right place.
- **Limits:** text in a layer is a little lighter than outside one, and at 150 % the outline of a rectangle is two pixels wide in a layer and one outside it.

## 2026-12-30 - What Vulkan asks about Intel's newest cards gets an answer

**What was missing.** Intel's driver `xe` ran under R5's shell on a PC, but no program could use it: Mesa asks these cards other questions than the older ones, and R5's library said that there was no such card (#6398, step L6d).

**What changed.**

- The R5 DRM library has a third front end, `r5_translate_xe.c`. It turns the calls that Intel's Vulkan driver makes to `xe` into R5's own.
- Three additions to R5's GPU interface, no new call: the type of memory of a mapping, a buffer that no program looks into, and a buffer taken away from all its addresses at once. `docs/GPU-ARCHITECTURE.md` has them.
- `xe` under the shell tells what the card is in full: the masks of its parts, the version of its firmware, how much of its memory the processor sees, and Intel's table of facts. A buffer that no program looks into may now be in the part of an Arc B's memory that the processor does not see.
- A patch for Mesa, `haiku-anv-xe.patch`, for what R5 does in another way than Linux: seeing a buffer, memory of the program itself, and sparse resources.
- `r5gpuinfo` reads an answer of any size, and prints the line about AMD's chip only for AMD.

**Mistakes on the way.** The made-up card took all 64 bits of an address, while Intel's manual says that the card leaves out the upper 16. Mesa sets those bits, so its jobs would have failed there and not on a real card.

**Tested.** On a PC with the made-up cards: `scripts/test-linux-xe.sh` passed all 16 runs, eight per card. New is "library": a program with Mesa's calls, in Mesa's order, through R5's real library, R5's shell and the real `xe`; its jobs count, wait for each other, and one hangs. `test-linux-i915.sh` (with its check for threads), `test-linux-amdgpu.sh`, `test-r5-i915.sh` and `test-r5-fence-page.sh` passed too. All three drivers link against Haiku's kernel, and the library and `r5gpuinfo` compile with Haiku's compiler. The three files of Mesa that the patch changes compile as well.

**Limits.** Mesa itself has not run on it, only its calls, and no card has. No package of libdrm or Mesa was built, so the image does not have this. The processor sees all memory of the made-up Arc B, so buffers in the part that it does not see are compiled and not tried. One engine, for drawing, does everything. The driver stays off, and twelve repairs for faults of the chips are open (below).

## 2026-12-30 - AirPlay: receiving runs as the person at the screen, with limits

- **Problem (#6510):** the AirPlay receiver was a service of the system. It ran as root, from the start of the computer, also before anyone signed in, and read what anybody on the network sent. There was no limit on the number of connections, and none on the time that one could stay open without a word.
- **It stays on (owner, 30 Dec 2026).** Receiving is on by default and there is no new switch.
- **As the person:** Login starts `airplay_server` for each person who signs in, next to the AirPlay item of the Deskbar, and no longer launch_daemon. In Safe mode it does not start, as before.
- **One person at a time:** there is one port, so only the person whose desktop is on the screen receives. Login already told the notification server when a desktop comes on the screen or leaves it, and now tells AirPlay too. At the lock screen, at a switch and at log out, the port closes and the music stops. Sending to a speaker stops then as well: it sends the sound of the whole computer.
- **Limits:** at most 8 connections. 30 seconds without a word when nothing plays. The connection that plays may be silent for hours, so there it counts from the last sound: 120 seconds. A request has to be complete in 10 seconds, and an answer has to be taken in 10. A header or a body that does not fit, or a body that stops halfway, ends the connection.
- **Sound ends with its connection.** Before, a sender that vanished without saying goodbye left its session open.
- **The Deskbar item:** the server also put it there, once a second until it worked. `airplay_deskbar` does that for each person already, so that part is gone.
- **Sending has its own thread.** A speaker that did not answer could hold the whole server.
- **Tested:** on a PC, `scripts/test-airplay-connections.cpp` (in `host-tests.py --only scripts`): the limits above, with short times. The changed files compile with R5's compiler without warnings.
- **Tested in QEMU:** the server runs as the person who signed in, once for each person, and answers after Sign in. It closes the ninth connection and quiet ones, refuses within a second when the screen is locked, and is gone after Log out. Not tried with a phone or a computer that plays music.
- **Limits:** not started in R5 yet, and no real sender or speaker was used. The computer still shows its AirPlay name on the network while nobody is signed in or the screen is locked; a phone that picks it then gets no connection.

## 2026-12-30 - Fewer open questions about faults in Intel's newest cards

**What was missing.** Of 29 repairs for faults in Intel's chips nobody knew whether Lunar Lake and Arc B need them, because the list in Linux has no licence text and R5 does not open it ([#6398](https://github.com/r5-operating-system/r5os/issues/6398)).

**What changed.**

- 17 of the 29 have an answer from a free source, and the lists say which. Three are on for a chip where `xe` or `i915` says so, two are on for all new chips because they do no harm, and twelve stay off because these chips do not need them.
- Twelve are open for these two chips. `docs/design/GPU-LINUX-CORE.md`, section 18, says what each could do on a card and where we looked. Intel has not published a manual for these chips.
- When the start of a card fails on a job that hangs, the driver cleans up on another thread for a moment longer. R5 took the driver's memory away in that time, which could crash the computer. It waits now, at most 30 seconds, for `i915` and `amdgpu` too.

**Mistakes on the way.** The entry below says that seven runs per card passed. They did, but not every time: with a busy PC two of them failed now and then, before this change too. One was the clean-up above. The other was the made-up card, which went on reading a queue that the driver had taken away; the real one only looks after a signal.

**Tested.** On a PC with the made-up cards: `test-linux-xe.sh` passed all 14 runs (seven for each kind of card), and before that 112 runs of its hardest parts, sixteen at a time, passed too. `test-linux-amdgpu.sh` passed. `check-linux-layer-haiku.sh` linked `intel_gpu` and `amd_gpu` against Haiku's kernel, and then stopped at `intel_xe`: AMD's files for the screen were still in the folder and went along. The script now takes only the files of the driver itself. With that all three link, tested together with the next step of this work. `test-linux-i915.sh` passed its programs and then stopped in the check for threads, on two places in Intel's own `i915` that use the error of a job at the same time (`i915_request_set_error_once` and `__i915_request_submit`). That check stopped now and then on `main` as well, on other pairs (#6402).

**Limits.** Nothing of this has run on a card, and R5 has no computer with one. The driver stays off, and it may not be turned on for a real card while the twelve are open.

## 2026-12-30 - Network: getting an address no longer pauses for a minute

- **Problem (#6507):** without an answer, R5 asked for an address seven times in the first 16 seconds, and then said nothing for a whole minute. A router or a Wi-Fi network that was ready one second later was only noticed after that minute. The long wait is meant for a computer that has an address and wants to keep it (RFC 2131, section 4.4.5). After a round without an answer came another silent minute before the next one.
- **What changed:** without an address, the time between two questions keeps doubling, up to 32 seconds, within the 64 seconds of a round (RFC 2131, section 4.1). The next round starts after 10 seconds, not 60. The client also went from "no answer" to asking for a longer lease, which it did not have; now it starts over. A lease is renewed at the same times as before.
- **From RenkuOS:** commit 32bf4413c8 by Alan Shearer, MIT. The 10 seconds are R5's. The two rules are in a file of their own, `DHCPTiming.h`, so a PC can test them.
- **Tested:** on a PC, `scripts/test-dhcp-timing.cpp` (in `host-tests.py --only scripts`): 9 questions in a round, at most 32 seconds apart, and at most one a minute for a renewal. The changed files compile with R5's compiler without warnings.
- **Tested in QEMU:** started without a network cable, R5 had an address within five seconds after the cable went in.
- **Limits:** not tried with a router that answers late. The first round still ends after 64 seconds, and only then the computer gives itself an address (169.254.x.x).

## 2026-12-30 - NTFS: saving over a file and little memory no longer stop the system (#6446, #6447)

**Problem ([#6446](https://github.com/r5-operating-system/r5os/issues/6446)).** Renaming a file over another one, as many programs do to save, could end in the kernel panic `ntfs_inode_close: N already in cache!`. The driver opened the folder and the file, and then asked the VFS for the vnode of that file. If it was not in memory, loading it opened both a second time, which the NTFS library does not allow. Removing a file or an empty folder took the same path.

**Problem ([#6447](https://github.com/r5-operating-system/r5os/issues/6447)).** With little free memory the file cache hands the memory of the program to the file system. The driver used it with a plain `memcpy()` while the volume was locked: a "SMAP violation" panic, or a lock taken twice when that memory is a mapped file on the same volume.

**What changed.**

- The vnode is fetched before anything is opened.
- A vnode that is just being evicted or loaded needs the lock of the volume. The operation now gives up at once, lets go of the lock until the vnode is gone or loaded, and starts again, for at most ten minutes. This holds for removing, renaming and looking up. The last two gave the program an error before, and a rename could give one after it was done on the disk.
- The memory of a program is copied through a buffer of the kernel, 64 KiB at a time, with `user_memcpy()` and without the lock.
- An open file that is removed keeps a hidden name (`.ghost-ntfs-3g-...`) until it is closed. That name stayed on the disk; now it goes. A new hidden name no longer deletes a file that has that name already.
- A file with more than one name (a hard link, which Windows can make) lost data that was not on the disk yet when one of its names was removed or replaced: the driver told the VFS that the file itself was gone. The same happened when a removal or a rename over a file failed halfway. Now only the last name makes a file go, and only after it is removed. A short 8.3 name does not count as one.
- When a removal fails, the hidden name goes again. When it is not sure that the old name is still there, the hidden name stays, so the data can still be found.
- Renaming one name of a file to another name of the same file does nothing, as POSIX asks.

**Also repaired, found in three reviews of this change.**

- A stick that is pulled out, or another forced unmount, during a rename could block every later mount and unmount: the driver gave back a vnode while it had locked the volume, and the VFS then wrote its pages, which needs that lock. Such a vnode now waits until the lock is free. A removed one still goes at once, because nothing of it is written.
- A file more than 20 folders deep, or with a path of more than 255 bytes, could not be opened, because the driver built the whole path to get the last name. With the change above it could not be removed or moved either. The driver reads only the name now.
- `rmdir()` on a file deleted the file, `unlink()` removed an empty folder, and a folder could be renamed over a file. They get "not a directory" and "is a directory" now, as on BFS.
- A file made by Windows can have a long and a short name, which are removed together. The entry cache of the VFS kept the other one, which could lead to another file later. Both leave it.
- On a full disk there can be no room for the hidden name, and then nothing could be removed. The file now goes without it when no program has it open and it is not mapped. (A running program has its file mapped, not open, so "not open" is not enough.)
- A file that is replaced gets such a hidden name from the start. It was called `<name>.ntfs-3g-<number>`, could be seen after a failure, could be met again after a mount, and was too long for names of more than 236 characters.
- `$MFT` and the other files of the volume itself cannot be renamed or replaced.
- When the driver cannot find out whether a name is still there after an error, it leaves everything as it is.
- The NTFS library can delete a file and still return an error. The driver then kept the vnode of a file that was gone. It now looks whether the file still exists.
- A hidden name that a program had looked up stayed in the entry cache after the file was gone, and could lead to another file later.
- Asking for the name of a file during a rename could read memory that was free already.
- A file called `.ghost-ntfs-3g-18446744073709551615` stayed after it was removed: the driver uses that number for "no hidden name".

Ported from RenkuOS pull requests 2383 and 2403 by Coldfirex and fitted to R5's driver. The new start for a look-up, the fetching of the source before a rename, and the rename between two names of one file are R5's.

**Tested.** On a PC, `scripts/test-ntfs.sh` (new): the whole driver with its NTFS library on a small volume in a file, with a made-up VFS around it. The driver from before this change stops there with both panics of the issues; this one passes all thirteen parts. They include two names, a short name, and removals and renames that fail at each step, all with data that is not on the disk yet. The version of this change without the repair for several names fails 27 of those checks. The version before the last review fails in all five new parts: a forced unmount during a rename (the lock is taken twice), long and deep paths, files and folders mixed up, short names, and a full disk. The version before the third review fails in the thirteenth part, which is about its four findings. The two changed source files compile with R5's compiler.

**Limits.** Not run in R5 yet. A file that the driver cannot load can no longer be removed; before, that was possible for some damaged files. Hidden names (`.ghost-ntfs-3g-<number>`) that a crash or an older R5 left on a disk stay there. After a power cut in the middle of replacing a file, the old file can be there only under such a name, which does not say which file it was. So look inside before you delete one. When only the short name of a file could be removed because of a disk error, R5 cannot delete the file by its long name. Replacing a file still needs room for its hidden name, so on a disk that is completely full it can be refused. An open or mapped file cannot be removed there either.

## 2026-12-30 - Terminal: other people on the computer cannot write into it

- **Problem (#6512):** `grantpt()` gave a Terminal's device to the person with write access for the group. POSIX asks for that, for the programs `write` and `wall`. In R5 all accounts have the same first group, so another account could put text in someone's Terminal.
- **What changed:** the device is for the person only (`0600`). R5 does not have `write`, `wall` or `mesg`, and nothing else uses the right of the group. Linux makes these devices `0600` too, unless the system asks for something else.
- **Looked at as well:** Terminal, Expander, `sudo`, `telnetd` and `openpty()` all get their device through this call, and the person who owns it opens it. The other devices that R5 gives to a person were `0600` already.
- **Tested:** `pty/driver.cpp` compiles with R5's compiler without warnings. In QEMU, a second person cannot write into the Terminal of the first, and `su`, `sudo` and Terminal itself work.

## 2026-12-30 - AMD's own driver does not start on a card that cannot copy

**What was wrong.** Two seconds after a start `amdgpu` sends a job through each ring of the card. When the rings that copy do not do it, it only writes that down, and R5 counted the start as good. Without those rings nobody can fill the tables of a program, so every job of every program failed. On a card with two of them, opening the node ran into a NULL pointer, which stops the kernel.

**What changed.** The start waits for that test. When no ring that copies does its work, the start fails, the log says so, and the processor draws. A good start is the same as before and takes as long.

**Tested.** On a PC with a made-up card: `scripts/test-linux-amdgpu.sh` has a card whose ring answers and does no job. Before the change the start was good and the jobs of a program failed; now the start fails and leaves nothing behind. The NULL pointer was seen on a made-up card of GCN 2 (#6488).

**Limits.** No real card has shown this. The driver is off by default.

## 2026-12-30 - Printing: the old way to find network printers is gone

- **Problem (#6511):** the IPP add-on of the print server listened on UDP port 631 for the messages in which older CUPS servers told the network about their printers. It kept every address it was sent, without a limit, and two threads used that list without a lock.
- **What changed:** it is removed. CUPS stopped sending these messages in version 1.6, of 2012. Printers and today's CUPS servers say that they are there with mDNS, and R5 finds them that way (`_ipp._tcp`, `_ipps._tcp`, and AirPrint).
- **Tested:** `Ipp.cpp` compiles with R5's compiler without warnings. In QEMU nothing listens on UDP port 631 any more. Not tried with a printer.
- **Limits:** a CUPS server from before 2012 is no longer found by itself. Its printer can still be added with its address.

## 2026-12-30 - Intel's driver for its newest cards starts in a test on a PC

**What was missing.** R5 has no driver for Intel's newest graphics cards: Lunar Lake and the Arc B series. Linux has `xe` for them, a different driver from `i915`. This is step L6 of the plan (`docs/design/GPU-LINUX-CORE.md`, section 18, [#6398](https://github.com/r5-operating-system/r5os/issues/6398)).

**What changed.**

- The design answers which cards it is about, what `xe` needs, which licences its files have, and what Mesa asks.
- `xe`, unchanged, compiles and links against R5's kernel, without its screen code. R5 has its own text for the files under the GPL. Of the list of faults in these chips, which has no licence text, R5 wrote its own.
- `xe` runs under the same shell as `i915` and `amdgpu`, in an add-on of its own, `intel_xe`. It is off, and it is not in the image.
- The picture that the computer's firmware left stays on the screen. `xe` without its screen code would have made the screen black; that came out while the test was made.
- R5's library for programs says that there is no such card, so programs draw in software. It would have given the answers for `i915`, which are wrong here.
- For all three drivers: a line in the log now always ends, also when the driver forgot that.

**Tested.** On a PC, `scripts/test-linux-xe.sh`, with Intel's firmware files: a made-up Lunar Lake and a made-up Arc B with 1 GB of its own, seven runs each. The driver starts, does 40 jobs that wait for each other, and stops with all memory given back. A job that never ends or writes to a wrong address costs only its own program its queue. A card whose small processor does not start or does not answer, or whose engines do nothing, is given up. Under R5's shell six programs use the card at the same time, share buffers, hang, and end in the middle; when the card stops answering under them, each of them hears it. The picture of the firmware was still there after every run; with that part turned off the test fails.

**Limits.** Nothing of this has run on a card, and R5 has no computer with one. The made-up cards do not run the firmware and know nothing of the faults in the chips; part of R5's list of those is still open, so the driver may not be turned on for a real card yet. No screen code, no video, no Vulkan or OpenGL on these cards.

## 2026-12-30 - Network: names, DNS servers and lists from the network are checked (#6513)

**Problem.** From the network audit of December; read again in the code of
`main` on 30 December, all still there:

- N13: `MdnsService.cpp` answered every question for this computer's name at
  once, on every network, however fast the questions came.
- N16: `r5_mdns.c` put the host name and the resource path that a printer
  announces in its address as they were. The three record counts of an answer
  were added in 16 bits.
- N17: `SLAACClient.cpp` took the DNS servers that a router announces without
  looking at their lifetime, so a server that was taken back stayed, and
  without the address check that DHCPv6 has.
- N18: the answer of a printer had no limit in all, and was kept whole with
  the printer. The build id in the list of the update site was only checked
  for its length, and it becomes part of a file name.
- N14, second half: `smbfs` remembered a file type for every extension a
  server showed, without end.

**What changed.**

- `MdnsPacing.h` (new): at least a second between two answers (RFC 6762
  section 6). A question that comes sooner is answered when that second is
  over, and one answer serves everyone who asked in the meantime.
- `MdnsNames.h` (new): a host name is letters, digits, `-`, `_`, dots and
  UTF-8; a path has no control character, space, `?`, `#`, `@`, `\` or `..`,
  also not written as `%xx`. A printer that announces anything else is not
  listed. A value with a control character in it counts as empty, so an LPR
  queue name cannot carry a line end either.
- `RdnssList.h` (new): every DNS server from a router has the lifetime its
  router gave it (RFC 8106). When it is over, or is 0, `NetServer` takes only
  that line out of `resolv.conf`. DHCPv6 uses the same address check.
- An IPP answer is at most 1 MiB, and at most 256 KiB of it is kept with the
  printer. A build id is letters, digits, `.`, `_` and `-`.
- `smbfs` remembers at most 1024 extensions of at most 32 characters.

**Limits.** SMB signing (the first half of N14) is a pull request of its own.
A DNS server that both the router and DHCPv6 gave goes when the router takes
it back, until DHCPv6 renews.

**Tested.** New host tests `test-mdns-rules.cpp` and `test-rdnss-list.cpp`.
`scripts/dhcpv6-host-test` did not compile any more (two headers had no
stand-in); it does again and passes. Every changed file compiles with R5's
compiler. In QEMU, names are found and websites load. Not tried on a network
with printers or with DNS servers over IPv6.

## 2026-12-30 - Kernel: an interrupt takes less of the stack on processors with AVX-512 (#6451)

**Problem ([#6451](https://github.com/r5-operating-system/r5os/issues/6451)).** When an interrupt came while the kernel was working, all registers of the processor went on the kernel stack. With AVX-512 that is up to 2,688 bytes each time, on a stack of 16 KiB, and it can overflow. Found by reading; no overflow was seen in R5.

**What changed.**

- An interrupt in the kernel saves only the x87 and SSE registers, 512 bytes. That is all the kernel uses. This is Haiku's change `517805b82c`. An interrupt in a program still saves everything.
- The kernel's debug exception (`debug_kernel_bottom`, which Haiku does not have) does the same.
- The kernel and its add-ons are built with `-mno-avx`, so the compiler refuses AVX in C and C++ there. The two scripts that build kernel add-ons outside jam use it too.
- `scripts/check-kernel-avx.sh` (new) looks for AVX, AVX-512 and AMX in the built kernel and add-ons. It also finds assembly, which `-mno-avx` does not stop. `scripts/jam-r5-raw.sh` runs it after each image, and the build fails when it finds any. It took 17 seconds here. The VirtualBox modules are built elsewhere and need their path given.

**Checked before the change.** No kernel code of R5 uses AVX: 2,219 objects of the last build (the kernel, all add-ons, the Intel graphics driver), two builds of AMD's `amd_gpu`, and the four VirtualBox modules. The stubs `_vzeroall` and `_vzeroupper` are only used on the way to or from a program. Virtual machines (`nvmm`) switch to the guest's registers with interrupts off. Firmware calls (EFI) save everything themselves, also with interrupts off.

**Tested.** `interrupts.S` compiles with R5's compiler, and the disassembly shows the short save and restore in both places. `sem.cpp` gives the same object with and without `-mno-avx`.

**Limits.** Not built as a whole and not started yet. Every interrupt goes this way, so it needs a start on a real computer. None of the test computers has AVX-512, so the gain itself cannot be measured there.

## 2026-12-30 - Kernel: buffers of programs, and Bluetooth keyboards and mice (#6515)

**Problem.** Points K13 and K14 of the audit of the kernel boundary (December).

- K13 says that calls which look only at the start of a program's buffer can
  run into the kernel on ARM64 and RISC-V. For the seven files it names that
  is not so: they copy with `user_memcpy()`, and `validate_memory_range()` in
  `vm.cpp` refuses a range that wraps around or that starts in a program and
  ends in the kernel. ARM64 and RISC-V do have a gap between the two as well
  (`USER_TOP` and `KERNEL_BASE` in their `arch_kernel.h`). A search of all of
  `distro/` (347 checks of a start address) found four places where that
  protection does not see the whole buffer:
  - `usb_raw.cpp`, isochronous transfer: the buffer goes to the USB stack as
    it is. There, `Transfer::InitKernelAccess()` compared start plus length,
    which a very large length makes wrap around.
  - `usb_raw.cpp`, reading a stream: copied in pieces.
  - `thread.cpp`, `_user_get_thread_affinity()`: the mask and the zeros behind
    it are two copies.
  - `Stream.cpp` of USB audio: the copy starts further on than the address
    that was checked.
- K14: `bluetooth_hid` looked at the user only when its control file was
  opened. When the answer to "create a device" could not be written back, the
  device stayed until the file was closed. Both were still so.

**What changed.** Those four places check the whole buffer with
`is_user_address_range()`, and `Transfer.cpp` compares without adding.
`bluetooth_hid` asks for uid 0 at every request on its control file, and
removes a device whose ID could not be given to the caller. The other files
that K13 names are unchanged.

**Tested.** The five changed files compile with R5's compiler for AMD64
without warnings. R5 starts and works in QEMU with them. Not tried with a
Bluetooth keyboard or mouse, and not compiled for ARM64 or RISC-V.

## 2026-12-30 - Secure connections to an IP address accept the right certificate (#6450)

**Problem ([#6450](https://github.com/r5-operating-system/r5os/issues/6450)).** For a connection such as `https://192.0.2.1/`, `BSecureSocket` looked for the address among the DNS names in the certificate. IP addresses have their own place there, so a certificate that was right was refused. The address was also sent to the server as its name, which RFC 6066 does not allow.

**What changed.** An IP address is compared with the addresses in the certificate, and is not sent as a name. An IPv6 address may come in brackets, or with a zone (`fe80::1%2`); the zone is not compared. Host names work as before. `BProxySecureSocket`, mail with STARTTLS and printing over TLS use the same code.

**Different from before.** A certificate that has the IP address only as a DNS name or as its common name was accepted, and is refused now. That is what the standard asks and what browsers do. A program that shows a question about a certificate it cannot check, still shows it.

Ported from RenkuOS pull request 2388 by Ian Dumych. In R5 it is a function of its own, so that it can be tested apart.

**Tested.** On a PC, `scripts/test-secure-socket.sh` (new) makes 22 TLS connections in memory with the real OpenSSL and certificates made for the test: addresses, names, and names that look like an address. All 22 go as they should; the code from before this change gets 11 of them wrong. The changed file compiles with R5's compiler.

**Limits.** Not run in R5 yet, and not tried with a real router or NAS. A `BNetworkAddress` that was made from a bare socket address has no host name, and then no name or address is checked, as before.

- A server at home whose certificate comes from an authority of its own, and has the address only as a name, worked before when that authority was installed. It needs a certificate with the address in it now.
- A printer over `ipps://` that was added by its address is refused when it also sends the certificate of its own authority, and its own certificate has the address only as a name. R5 then sees two certificates without a known authority and keeps only one per printer, on purpose (#5273). "Trust new certificate" does not help there. A printer that made its certificate itself works as before.
- An address with a port in the host name, and an IPv6 address in an URL, fail for another reason that was already there (#6489).

## 2026-12-30 - NTFS: its test on a PC runs again, now on GitHub too

**Problem.** The NTFS part of the host tests (`removed_pages.py`) did not
compile any more since #6480. The driver asks more of the kernel since then,
and the stand-in for the kernel did not have it: `VMCache` and the vnode calls
of the VFS, `IS_USER_ADDRESS()` and `B_COUNT_OF()`. GitHub did not notice: the
quality checks fetch only a part of `haiku/`, NTFS was not in it, and the test
then prints "skipped" and passes.

**What changed.** The stand-in has them. The driver also sets `errno` itself
now. It shares that with its NTFS library, which leaves the errors of Linux
there, so the stand-in translates them. Without that two tests failed on a
driver that is right. `quality-checks.yml` fetches the NTFS folder. The driver
did not change.

**Tested.** On a PC: the NTFS part passes, 11 cases, and so does
`scripts/test-ntfs.sh`, 13 parts.

**Limits.** ext2 is still skipped on GitHub. It takes four minutes on a PC, and
the job there needs eight of its fifteen already.

## 2026-12-30 - USB floppy drives: one status request per command (#6449)

**Problem ([#6449](https://github.com/r5-operating-system/r5os/issues/6449)).** A USB floppy drive reports the end of each command on an interrupt endpoint. `usb_disk` asked for that report twice per command, once for the command and once more when a report came in. So one request stayed behind after every command. The xHCI driver takes eight for an endpoint and then refuses, which `usb_disk` did not notice. A command could get the report of an earlier one. RenkuOS saw waits of ten seconds, and on UHCI a drive that stopped answering during the second read of a disk.

**What changed.**

- Only the command itself asks, once.
- How the transfer ended is kept. A failed, canceled or short one is an error now and no longer an answer, and a request that the controller refuses is an error at once.
- When the interrupt endpoint stalls, that endpoint is cleared (it was the one for data) and the drive is asked what went wrong.
- After another error the drive is reset, without asking a second time.

Ported from RenkuOS pull request 1171 by David Beckman, fitted to R5's wait, which already let go of the device. The other drivers that listen on an interrupt endpoint (network, serial, MIDI, HID, tablet, Bluetooth) were read: each has one request at a time, so they do not have this fault.

**Tested.** On a PC, `scripts/test-usb-floppy.sh` (new) runs this part of the driver with a made-up drive. For 320 reads the old driver has 312 requests refused and 319 commands with the status of another one; the new one has none of either. The changed file compiles with R5's compiler.

**Limits.** Not run in R5, and not tried with a real USB floppy drive: there was none here. USB sticks and CD drives do not use this code.

## 2026-12-30 - Network shares: with a password, every answer of the server is checked

- **Problem (#6513):** `smbfs` checked the signature of an answer only when the answer said that it had one, and did not ask the server to sign. Someone on the same network could change what a share gave, or pretend to be the server. A server could also turn a sign-in with a name and a password into a guest session, and nothing said so.
- **Now, with a password:** the session has to be signed. An answer without a valid signature is refused, the last one of the sign-in and every part of a chain included. Not checked are only the three that MS-SMB2 3.2.5.1.3 leaves out: encrypted, a notification (message id -1), and "pending". A guest session is refused as a wrong name or password.
- **With encryption asked for:** an answer that is not encrypted is refused, and so is a server without SMB 3. An encrypted answer in a session that is not encrypted is refused too.
- **As before:** a guest, or a name without a password, works without signatures. There is no setting to turn the check off.
- **Older fault beside it:** a signed chain of answers that came in more than one read was called wrong. That was rare, as few servers were asked to sign. The header is looked up now.
- **In words:** Tracker's Network shares and the notification say that the answers are not signed correctly, or that the name or password was not accepted. The new sentence has no translation yet: `catalogs.py export` after a build adds it.
- **Tested:** on a PC, `scripts/test-smb-signing.c` (new, in `host-tests.py`): the real library against a made-up server, 33 cases, with SMB 2.1, 3.0.2 and 3.1.1. The old library fails 21 of them. The changed files compile with R5's compiler.
- **Tested with Samba 4.23:** the same library on a PC signs in and reads with SMB 2.1, 3.0, 3.0.2 and 3.1.1, also encrypted, and refuses a wrong password. In QEMU, R5 opens a share without a password.
- **Limits:** not tried with Windows or a NAS. In R5 a share with a password cannot be added yet, because the password cannot be saved ([#5151](https://github.com/r5-operating-system/r5os/issues/5151)). With SMB 3.0 and 3.0.2 the client does not ask the server to confirm the version it chose (`VALIDATE_NEGOTIATE_INFO`); with 3.1.1 the sign-in covers that.

## 2026-12-30 - Disk images: one in use is no longer unmounted when memory is short (#6448)

**Problem ([#6448](https://github.com/r5-operating-system/r5os/issues/6448)).** Every second the kernel checks whether the file of a disk image is still there, by looking up its path. That can fail while the file is there, for example when a folder on the way has to be read again and there is no memory for it. The kernel then took the disk for removed and unmounted the volume by force, also in the middle of a write. Renaming a mounted image did the same.

**What changed.**

- The virtual disk keeps its file open and asks the VFS whether that file was removed. This needs no memory and no disk. It counts when it is seen twice in a row, because a file system can mark a file as removed and take that back.
- A virtual disk belongs to the file and no longer to the path. A renamed image keeps its disk, and a program that asks for the disk of a file gets the right one, also by another path.
- A new file with the name of a deleted image still gets a disk of its own (#6180). The disk of an image that was only renamed is now left alone.
- When a path leads to another file by the time the disk is made, that is an error and no longer a disk for the wrong file.
- `_kern_unregister_file_device()` with a path works with a relative path, and for a deleted image whose folder is gone too.

**Different from before.** When the file of a mounted image is deleted, its volume is unmounted within about two seconds, now also when a new file with the same name was made at once. Before, the volume stayed then.

Ported from RenkuOS pull request 2351 by Alan Shearer and fitted to R5, which already knew the node of the file. The check for a removed file in `RemoveReplacedFileDevices()` and the check for a regular file after opening are R5's.

**Tested.** On a PC, `scripts/test-disk-image.sh` (new) runs `KFileDiskDevice.cpp` with real files: no memory, renamed, replaced, deleted, the volume gone. The file from before this change fails ten checks there, this one none. The three changed source files compile with R5's compiler.

**Limits.** Not run in R5 yet. The lookup in `KDiskDeviceManager.cpp` is only compiled and read. A file system that never tells the VFS about a removed file would keep the disk of a deleted image. After an image was renamed, `_kern_unregister_file_device()` no longer finds it by its old path, only by the new path or its number. `diskimage` and DriveSetup still compare the old path, so removing a renamed image there needs its number.

## 2026-12-29 - R5's own drawing driver for Intel leaves R5

**Why.** The owner decided on 29 Dec 2026: when Intel's own driver works on a card and is on by default, R5's own drawing driver for that card goes to the archive. It knew one card, Comet Lake (`8086:9b41`), so all of it goes. The archive has the source of 29 Dec 2026, its documents and a test image of the day before.

**What goes.** The ring, the R5 GPU interface, reset, power and page tables of `intel_extreme` (`intel_gpu*`), its tests at the start, the settings `intel_ring`, `intel_fence`, `intel_kernel` and `intel_power`, the stick modes `i8`, `intel` and `p6x1d` to `p6x1h`, and their checks. A setting that is still in someone's file does nothing.

**What stays.** The screen side of `intel_extreme` and the module with which it shares the card, `r5gpu` for `radeon_hd`, the Intel part of the R5 DRM library, and Haiku's old ring for older cards.

**Tested.** On a PC: `test-intel-share.cpp`, `test-intel-gart.cpp`, `test-intel-icelake-pll.cpp` and `test-r5-shell.cpp` passed, and `check-pre-stick.py --paper` walked every stick mode that is left. `intel_extreme` and `intel_gpu` built and linked with `jam` in a copy of the Haiku tree, and no name of the removed files is left in `intel_extreme`.

**Limits.** Not in an image and not on a card. Without Intel's own driver a Comet Lake computer draws with the processor after this.

## 2026-12-30 - AMD: memory limits a program, not 512 buffers

**Why.** `radeon_hd` let one program hold 512 buffers and all programs together 1024, and at most a quarter of the computer's memory (#6385, #6444). app_server makes more buffers with every window. On Intel the desktop ran into such a number and stopped drawing on the GPU (#6383). On AMD that has not been seen.

**What changed.**

- **The rule of a maker's own driver** (#6425) is now also in R5's own GPU core. All programs together may hold half of the memory. The last 1 GB of that half is only for app_server (with less than 4 GB in the computer a quarter of all), so a program that asks too much is refused and not the desktop.
- **The number of buffers follows from the memory.** A buffer counts 8 KB for what it costs the kernel. A computer with 8 GB has 32768 places, a quarter of them only for app_server.
- **The tables grow** by 1024 places at a time, and a slot stays where it is. A start takes no more memory than before.
- **A buffer that is too large is "no memory", not "a wrong size"**, so that Mesa tries another way.
- **The log** says once what the limits are, once per file that it met one, and each time that app_server holds 64 MB more than ever before.
- `buffer_limits` is gone from the driver's hooks. R5's own Intel driver was the only one that used it, and now has the same limits.

**Tested.** On a PC: `test-r5-shell.cpp` gives R5's own core and the shell the same calls and now also runs the limits of the core (tables that grow, the part of app_server, a program that says it is app_server, a child of app_server). `test-r5-share.cpp`, `test-r5-gpu.cpp`, `test-r5-gpu-checks.cpp`, `test-r5-rings.cpp`, `test-r5-hang.cpp`, `test-r5-sched.cpp` and `test-r5-vm-pool.cpp` passed. `radeon_hd` and `intel_extreme` built and linked with `jam` in a copy of the Haiku tree.

**Limits.** Not in an image and not on a card. One program can use about 2 GB of the computer's memory at the same time on AMD, because its page tables have 1024 pages; that was so. Memory of the card (VRAM) keeps its own limit.

## 2026-12-30 - Video by AMD's own driver, off by default

**What was missing.** AMD's own driver gave programs no engine for video. A job for that engine is a list of writes to registers on VCN 2 and 3, and nothing in Linux checks that list (#6265).

**What changed.**

- With `gpu_maker_video true` the driver offers the video engine on cards with VCN 2 to 5. The formats, the version of the engine and that of its firmware come from `amdgpu` itself.
- R5 checks each job before the card gets it. On VCN 2 and 3 only the five registers and the ten commands that RADV uses go through, on VCN 4 and 5 only the packages for decoding. The card runs a copy that no program can change.
- UVD and VCN 1 get no jobs. On VCN 1 a list cannot tell a program's command from the one with which the kernel writes a register. The processor decodes there.
- The DRM library answers RADV under the three names that AMD's engines have: `UVD`, `VCN_DEC` and `VCN_ENC`.
- `amd-next video` turns it on for a test stick, and `plant-m10-stick.sh amd` takes `FILMS` and `PLAY`.

**Tested.** On a PC, with `amdgpu` on the made-up card of VCN 2.2: jobs from two programs, jobs that must be refused, commands that change after the check, too many jobs at once, a job that hangs, and a program that ends while its jobs run. A card without a video engine starts and draws without a ring for video. The answers of the DRM library were tested for all three names. The driver compiles and links with R5's compiler.

**Limits.** No card has decoded a picture this way yet, and it stays off. The made-up card has VCN 2.2 only; for the newer engines the lists were tested by themselves. Without the `vcn` firmware file AMD's driver does not start at all, as in Linux; the package has the file. What AMD's firmware does with a wrong message inside a job is not known. `docs/design/VIDEO-DECODE.md`, section 3, has the details.

## 2026-12-29 - Intel's own driver draws and decodes video by default on Comet Lake

**Why.** The owner decided on 29 Dec 2026 that Intel's own driver may be on by default before the computer can sleep with it (#6402). After the test stick of that day ([the result](https://github.com/r5-operating-system/r5os/issues/6402#issuecomment-8201164973)) the owner said yes for Comet Lake GT2 (`8086:9b41`), with video. `intel_extreme` keeps the screen.

**On by default.**

- **`intel_gpu` is in the image,** the ordinary and the minimum one, in the package with the kernel. The build of the image makes it, against the kernel of that same image. `scripts/apply-gpu-maker.py` fetches Linux 7.3.11 from kernel.org once, checks its SHA-256 and keeps the 545 files that the driver needs in `~/src/linux-7.3.11`. A source that cannot be had, a wrong checksum, a file that is not free or a failed link stops the build.
- **The row of `8086:9b41` is on, with video** (`r5_gpu_maker.h`). No line in the settings is needed. `gpu_maker_core false` does not turn it off; `gpu false` and safe mode do, and then the processor draws.
- **MediaPlayer uses the card for a film** when the driver names an engine for video. On every other computer nothing changes, and Vulkan is not started for a film. `hardware false` in `Media/video_decoding` keeps the processor.
- **Licences.** `LICENSES/Linux-graphics-core-Intel.txt` has every notice of copyright and every licence text of the files. A script writes it from them, and the build stops when it does not match. It is in the image, under Settings, About R5, License info.
- **`check-pre-stick.py`** looks in the finished image: the driver is there, it is the one of the last build, it is not older than the kernel, and the kernel has every name that it asks for.

**What changed.**

- **The limit of 10 seconds counts only the time that a job runs.** `i915` also counted the time that it waited behind others, so a job could be ended for the work of another program, and its program heard that it was its own fault. R5 now asks `i915` once a second how long the context of a job was on an engine (`i915_watch_jobs()`); Linux's own limit is off.
- **A program can wait longer for a place.** When all 64 places for jobs were taken, a new job was refused after 15 seconds. Now it waits for as long as the card still works on the jobs before it. This is the shell, so it goes for AMD's own driver too.
- **The card comes to rest at restart and power off**, as on Linux (`r5_i915_rest()`). The next start says in the log how long it took.
- **The add-on shows only the hooks of a driver.** It showed the thousands of names of the core. The check after the link stops at any other name.
- **`r5-gpu-hang`** hangs the card on purpose and looks whether another program goes on. It is an ordinary program, only on a test stick (`plant-m10-stick.sh hang`, command `gpu-check`). `check-pre-stick.py` knows the settings of that stick and of the one for AMD's own driver.
- **A table of tested cards** (`r5_gpu_maker.h`) with a switch per card. Once a card is on, R5's own drawing driver is off for it, and no setting brings that back (owner). `gpu false` still turns all use of the card off.
- **When the driver does not start or stops,** the processor draws, and Settings, Display says why: "Did not start: " with the error, or "Stopped until the next start".
- **Clock and temperature.** Intel's driver gives the real clock of the card. AMD's also gives the temperature of the card's own memory, where it has that. Intel's core reads a temperature on separate cards only. `r5gpuinfo` shows these values, and `gpu-check` keeps them.
- **Two small repairs** from an outside review: `i915` gets no job whose size or place in its buffer does not fit in 32 bits, and the list of devices of the driver ends with NULL.
- **Safe mode** does not start Intel's own driver any more, as it already was for AMD's.

**Tested.** On the Intel test computer (Comet Lake GT2), with a test stick of main, #6465, #6466 and Intel's screen code, four starts: three hangs of 3D and two of video ended only the job that hung, the card came to rest before a restart and a power off, and a film in H.264 at 1920x1080 was decoded by the card (#6402). On a PC: `scripts/test-linux-i915.sh`, with the check of the memory and with the check for threads, the tests of the layer and of the shell, and `scripts/test-media-encoder.sh` with FFmpeg 6.1.5 and 8.1.4. In a copy of the Haiku tree jam built the kernel and `intel_gpu` against it, in 25 seconds with six processors. With nothing changed jam does not build it again. A wrong source, no network and a link that fails each stopped the build.

**Limits.** The stick had the driver as an extra file and turned it on in the settings. An image with the driver in its package, and the default without settings, have not started anywhere yet. Two films at once and an hour of playing were not tried. Programs that hang at the same time share the card, so together they can hold up the others for 10 seconds each. The first build on a computer fetches 160 MB. The computer does not sleep with this driver, and says why.

## 2026-12-29 - Video: MediaPlayer uses the graphics card where a driver offers video

**What changed.** MediaPlayer lets the graphics card decode H.264, H.265, VP9 and AV1 without a line in `Media/video_decoding`. The owner said yes to this on 29 December, together with Intel's own driver on Comet Lake (`8086:9b41`).

- There is no list of cards in the player. It asks the kernel whether a card has a video engine that takes work now. Only a maker's driver with video on says yes.
- Without such an engine no Vulkan driver is loaded and the log gets no line, so opening a film is as before. That goes for other cards, Lavapipe, Safe mode and `gpu false`.
- R5's own check of the card with a short film, and the way back to the processor, are as they were.
- Other programs, such as the one that makes thumbnails, use the processor unless the file says `hardware true`. `hardware false` turns the card off for every program.
- Showing the picture without a copy (`show`) stays off.

**Tested.** On a PC: who gets the card by default, with and without a line in the file, and nine answers of a kernel, from no driver at all to a driver with a video engine. Only a usable video engine makes the player load Vulkan. With a driver that turns out not to have H.264, no picture is lost. Asking took 30 microseconds. All tests of the add-on pass with FFmpeg 8.1.4 and 6.1.5, and it compiles with R5's compiler for both.

**Limits.** Not run in R5 yet. On the Intel card one film played for a minute with `hardware true`. Two films at once, a hang during a film, an hour of playing, jumping, a change of size and the power it takes were not tried there.

## 2026-12-29 - Test stick: play-test takes less than three minutes

**What was wrong.** On its first run on an Intel card `play-test` said that MediaPlayer was gone while the film was playing. It looked for MediaPlayer in what `ps` prints. By the source of `ps` and of the kernel that line has to be there: the path and the arguments, cut at 63 characters. Why it was not found is not known. So the check that MediaPlayer closes always passed too. The run also took ten minutes of the same film, and a player that a person closed counted as a failure. Stopping the test left its settings for films behind.

**What changed.**

- `play-test` keeps the number of each MediaPlayer it starts and asks the kernel whether that program is still there. With two players it asks both to quit; `quit` reaches only one at a time.
- The six parts take less than three minutes in all. The hour is only in `play-test hour`. The test says at the start how long it takes and that nobody has to watch.
- A player closed by hand is written down as that, and the next part starts at once. A MediaPlayer that ends with an error is still a failure.
- Ctrl+C closes the players and puts the settings for films back. A next start also finds the settings that a cut-off start left behind.

**From that first run.** One H.264 film of 1920x1080 played for a minute in MediaPlayer from the Intel card: 1777 pictures, without help of the processor.

**Tested.** On a PC with made-up programs, also with a player closed by hand (one, and one of two), a MediaPlayer that crashes, a card that gives no pictures, and Ctrl+C in three places. The six parts took 133 seconds.

**Limits.** This version has not run on R5 yet.

## 2026-12-29 - AMD's own driver: the black screen of the first start

**What was wrong.** On its first start on a card, AMD's own driver gave a black screen, and the computer stood still. The log ended before the first line of the driver. `amdgpu`, unchanged and with R5's layer, now also runs on a made-up card in a program on a PC, and there every start with the screens failed at the same place. The layer refused `component_add()`, with which `amdgpu` offers the sound of a screen to a sound driver. `amdgpu` then gives up its screens, after the first picture is gone, and its way out read address 0. In R5's kernel that stops the computer. This fits what was seen; a card has not confirmed it yet.

**What changed.** The layer answers as Linux does without a sound driver. A start that fails no longer touches screens that did not start. Objects that live inside each other go in the right order, and the list of parts is given back after a failed start. A panel no longer shows its own copy of the picture. With `gpu_debug true` each step of the start is written to `/boot/system/var/log/r5-gpu/start.txt` before it begins, by a thread of its own, and `amd-next` shows the last one. Nothing changes in the normal image, where this driver is not used.

**Tested.** On a PC, `scripts/test-linux-amdgpu.sh`, with the video BIOS and the firmware of this chip: a whole start and stop, one without the screens, one that only rests, and one where the video engine does not answer. Four of four passed with the check of the memory, and four of four compiled as the driver is; the deepest thread used 5,312 bytes of its stack. With the old answer put back, the start failed as before and no longer read address 0. The tests of the layer and of R5's screen part pass, and the add-on `amd_gpu` links against R5's kernel.

**Limits.** Not started on R5 or on a card since this change. The made-up card has no screen and does not run its firmware, so it says nothing about a picture. `start.txt` has not been written on R5 yet.

## 2026-12-29 - Test stick: AMD's own driver, and back

**What changed.** `scripts/plant-m10-stick.sh amd` puts AMD's own driver (`amd_gpu`) on a test stick, turns it on and hides `radeon_hd`, because the two cannot be on one card. The command `amd-next` says which driver runs, keeps the log, and changes between the two for the next start. The steps and the lines of the log are in `docs/design/gpu-linux-core/AMD-START.md`, "The stick". The desktop is drawn by the processor on that stick, so that only the screen is new.

With `gpu_debug true` the driver now also writes the log to the disk once a second until there is a picture, a minute at most. Otherwise the log of a start with a black screen is lost when somebody turns the power off. Nothing changes in the normal image.

**Tested.** On a PC: the script on a small empty disk image, in the mode `amd`, and before the merge with the screen part also `maker`, and `amd-next` with a stand-in for `r5-machine-file`, also when the administrator says no.

**Limits.** When this was written no stick had been made; the first start on a card is in the entry above. The writing of the log has only been compiled. It keeps what R5 wrote up to a second before a freeze, not more.

## 2026-12-29 - Scale: lines have the same width everywhere (#6460)

**Problem ([#6460](https://github.com/r5-operating-system/r5os/issues/6460)).** At 125, 150, 175 and 250 % a line of one unit was one pixel in one place and two in another. A button, a text field or a window could have one thick side. The buttons on a window tab were enlarged bitmaps and looked soft or uneven.

**What changed.**
- A line of one unit has one width everywhere: 1 pixel at 125, 150 and 175 %, 2 at 250 %. This is done in app_server's painter, so it reaches all programs. It remembers the last lines and fills of a window, and gives the pixel that is left over next to a line to what touches it (`R5ThinLines.h`).
- The close and zoom buttons are drawn at the real size in R5, R5 Modern and Classic. The pixel left over inside a window border of one line has the panel colour.
- Round corners: the line is as thick in the arc as on the sides, and a small corner (up to three units, such as the frame of a list in R5 Modern) closes. The round corners of the active tab in Classic follow too.
- The compositor's edge along round window corners has the same width as the other lines. It was 2 pixels at 150 and 175 % and 3 at 250 %.
- A line that is made of two fills, a shape in the colour of the line and a smaller one over it, has one width too. The cards of Settings are drawn so.
- A window border that is drawn again in part is given to the decorator as a whole at these steps; the clipping leaves out the rest.
- At 100, 200 and 300 % nothing should change.

**Limits.** Points, very short lines, other pen widths, special drawing modes, transforms and masks are as before. The table, the rule and all limits are in `docs/design/SCALING.md`, "Lines of one width".

**Mistakes on the way.** The first version gave the innermost line of a Classic border all spare pixels, 3 at 150 %. In R5 Modern the frame of a list no longer closed at its corners at 125 %: the square contents covered the arc, which the thicker line had hidden before. The test did not look at corners of round frames; it does now, and it fails when any of the three repairs is taken out. In QEMU at 125 %, in the R5 theme, the lower line of the title block in Settings was still 2 pixels, and on Display the upper line of the Arrangement card. Those cards are two fills. The painter knew that way of drawing for round shapes only, and the test drew the square one as a round shape with radius 0, which is another call. It uses the right call now, and it fails at the four uneven steps without the repair. A limit of 256 remembered rectangles was too low: with the new tab buttons a part drawn again differed from the whole. It is 1024 now.

**Tested on the host.** `scripts/test-r5-thin-lines.cpp` at all seven steps, and with address and undefined behaviour sanitizers at the four uneven ones. It fails when the old way of drawing is put back. R5's compiler read the changed files of app_server, the decorators and the control looks for errors, with the warning flags of the build. An earlier version did not compile, because a comment in `ServerWindow.cpp` had lost its end; the check then ran without `-Werror` and missed it. **Not tested:** a build, QEMU, a real screen, and the speed.

## 2026-12-29 - The screens of radeon_hd's accelerant in a file for every maker (#6400)

- **Problem:** the accelerant `r5_screen`, for a card that its maker's own driver runs, needs what `radeon_hd` already has: more screens, flips, the pointer, the retrace semaphore, and the screens off and on. A second copy would have to be fixed twice.
- **What changed:** that part of `radeon_hd/r5_display_core.cpp` moved to `accelerants/common/r5_screens.cpp`, with the same statements in the same order. It only calls `R5Display.h`. An accelerant gives it memory for pictures, the size of that memory, a line for the log, and a mark around a change that may hang the computer (`r5_screens.h`). Nothing changes for a person.
- **What stayed in `radeon_hd`:** `outputs_after_boot()` and `retrace_start()`. They read the shared info and the settings of that driver.
- **Tested:** both versions built with R5's compiler, 29 Dec 2026, and compared per function without inlining: 62 of 68 have the same instructions. The others differ in the call for memory, in the new names of two functions, and in how the compiler copies `sMain`, whose place in memory is no longer known to be a multiple of 16.
- **Not tested:** a build with Jam, an image, and any graphics card.

## 2026-12-29 - Graphics: Mesa 26.3.2-15, Intel's Vulkan driver offers video when the kernel can

**What changed.** The four Mesa packages are at -15. The only new code is in Intel's Vulkan driver: it offers video as soon as the kernel names a video engine (#6462), without a variable in the environment. The contents of `mesa`, `mesa_radv` and `mesa_lavapipe` are the same as in -14; the versions stay equal because the packages are made together.

**For users.** Nothing changes yet. R5's kernel names a video engine only with `gpu_maker_video true`, and MediaPlayer does not use it by itself.

**Tested.** Built with `distro/mesa/build-radv.sh`. The unpacked packages were compared with -14: only `libvulkan_intel.so` differs. The four files were downloaded again from GitHub and have the right checksums.

**Limits.** Not started in an image yet, and not tried on an Intel card. That is for the next image and the next test stick.

## 2026-12-29 - Test stick: the log reader takes screenshots and the start marks of AMD's driver

**What changed.** `scripts/read-stick-logs.py` also copies the screenshots a person made on the stick. The list of log files has the two marks that AMD's own driver writes before it starts the screen and the video engine, and the file that names turned-off drivers.

**Tested.** Used on two test sticks on 29 December: the screenshot of the lines at 125 % and the mark of the AMD start came along.

## 2026-12-29 - Test stick: MediaPlayer with films from the graphics card

**Problem.** The ten films were compared by a test program. MediaPlayer itself never played one from a graphics card, not for long, not two at once, and not while the card hangs.

**What changed.**
- `play-test` on the test stick does this with one command, and keeps the answers in `~/m10/video`. `plant-m10-stick.sh` puts it on a stick with `PLAY` set, and `scripts/make-play-films.sh` makes its two films of ten minutes.
- The log says when the graphics card decodes a film, and how many pictures it gave when the film is closed.
- Whether video on the graphics card is on by default is one line in `HardwareVideo.cpp`. It is off.

**Tested.** `play-test` ran on the host with made-up programs: all good, a MediaPlayer that stops, and a card that gives no pictures. It said each time what was wrong, and put the settings back. The host tests of the add-on pass with FFmpeg 8.1.4, and it compiles with R5's compiler for FFmpeg 8 and 6.

**Limits.** Not run in R5 yet. The stick needs Mesa -15, which is not built, and `r5-gpu-hang` of the Driver Kit.

## 2026-12-29 - Video: R5 checks a graphics card before it uses it (off by default)

**Problem.** The video decoder has to work on all cards, and nobody can test every one. A card that decodes wrongly would show a broken film without any error.

**What changed.**
- The first time a card is used for a format, the FFmpeg add-on lets it decode a film of 12 small pictures and compares each with a known checksum. There are seven: H.264, H.265, VP9 and AV1 with 8 bits, and the last three with 10 bits.
- When something is wrong the processor decodes that format. The person sees nothing of it, and the log has one line with the reason.
- The answer is kept per person. The check is done again when R5, Mesa, the card or its firmware changes. A check that never ended, because the computer stopped, counts as failed.
- `scripts/make-video-check.sh` makes the films, from FFmpeg's own test pictures.

**Tested.** On the host with `scripts/test-media-encoder.sh`, with FFmpeg 8.1.4 and 6.1.5. FFV1 on Lavapipe stands in for a card there: a good card, a wrong picture, a missing picture, a damaged film, a lost device, a check that did not end, another R5, another program that is busy and a folder that is not there. With a card that fails, the program gets every picture from the processor. FFmpeg's own decoders give the checksums of the films of H.264, H.265 and VP9. The add-on compiles with R5's compiler for both versions of FFmpeg.

**Limits.** Not tried on a real card. The two films of AV1 were decoded only by the library that made them. A film of one kind cannot show every fault. Kinds without a film, such as 4:4:4, go to the processor. Video on the graphics card is still off by default.

## 2026-12-29 - Intel: Mesa offers video when the kernel has a video engine (not built yet)

**Problem.** Mesa's Intel driver hides its video decoder behind `ANV_DEBUG=video-decode`. `r5-video-test` sets that for itself, so the ten films ran. MediaPlayer does not, and would never see the decoder.

**What changed.**
- `distro/mesa/patches/haiku-anv-video-engine.patch`: ANV offers video when the kernel names a video engine. R5's kernel does that only with `gpu_maker_video true`. The flag still works.
- VP9 is offered only with the HuC firmware, because its decoder uses commands of the HuC. H.265 already was. The video queue names the same formats as the extensions.
- The recipe is Mesa -15.

**Tested.** The patch applies to the full recipe, and the two changed files compile with R5's compiler. ANV with this patch, built for Linux, was asked what it offers on a made-up Comet Lake and Tiger Lake. Without a video engine: no video. With an engine: H.264, and AV1 on Tiger Lake. With the HuC as well: H.265 and VP9 too. `ANV_DEBUG=video-decode` still works. A device could be made in all twelve cases.

**Limits.** No package is built or published, so the image still has -14 and nothing changes for anyone yet. Not tried on a real card.

## 2026-12-29 - exFAT: the last fixes of RenkuOS pull request 1309

**Problem.** RenkuOS pull request [1309](https://github.com/RenkuOS/Source/pull/1309) (12akakor), which began with R5's exFAT writing, had 44 commits by 29 December. R5 has or solves almost all of them already. Three small things were missing:

- The kernel calls `fsync()` for every file and folder it forgets. `exfat_fsync()` flushed the write cache of the stick each time, also for files that were only read.
- When a program set only the access time of an open file that still had data to write, closing the file replaced that time with the current one.
- When a program still used a removed folder, and the folder above it was removed too, making, moving or removing a file there gave the error of the missing folder above, not `B_ENTRY_NOT_FOUND`.

**What changed.**

- The volume counts its writes (from `cc068c0dc2`). `exfat_fsync()` does nothing when nothing was written since the last successful flush. R5 reads the counter after the entry is written, so a second `fsync()` costs nothing either.
- An access time that a program sets is kept when the file is closed. The modification time still becomes that of the write: the inode remembers for each of the two whether it was set after the last write.
- `hold_folder_above()` in `exfat_vfs.cpp` replaces four copies of the same code, and gives `B_ENTRY_NOT_FOUND` for a removed folder (from `943051ba6b`).

**The two points of the last review of 1309.** R5 already had both right. When a rename fails while the old name is taken away, R5 restores the old entry, or stops writing to the volume and leaves the new entry (`deactivate_set()`, `exfat_rename()`). A file opened with `O_NOCACHE` gets its file cache back when it is closed (`exfat_free_cookie()`). The first one now has a test of its own.

**Tested.** The steps of `scripts/exfat-write-test.sh` with exfatprogs 1.3.2, on a disk in memory and on image files: all 68 driver tests pass. fsck reports errors on two images that their tests damage on purpose, and the optional 5 GiB step fails. All of that is the same without this change ([#6456](https://github.com/r5-operating-system/r5os/issues/6456)). New tests: `access-time`, `removed-folder-above`, `rename-rollback` and `fsync-read-only`. Each fails when its mistake is put back; for `O_NOCACHE`, `user-memory` does. The older test `names` failed before this change too: it changed the table of capital letters as if it was not packed, and exfatprogs 1.3.2 packs it. The test now looks at the size of the table first.

**Limits.** Not built for R5 and not run in QEMU yet. Not tried on a real USB stick, nor with a power cut on real hardware. [#5922](https://github.com/r5-operating-system/r5os/issues/5922), [#5504](https://github.com/r5-operating-system/r5os/issues/5504) and [#6215](https://github.com/r5-operating-system/r5os/issues/6215) stay open: 1309 has no fix for them.

## 2026-12-29 - Video: an Intel card decodes ten test films correctly in R5

**What was tested.** On the Intel test computer (Comet Lake, 8086:9b41), with Intel's own driver, `gpu_maker_video true`, libdrm 2.4.134-13 and Mesa 26.3.2-14, `r5-video-test` decoded ten films with the card and with the processor: H.264 8 bit, H.265 8 and 10 bit, VP9 8 and 10 bit, each in 1080p and 2160p. In every film 120 of 120 pictures were the same, and the processor's had the recorded checksums. The firmware for H.265 loaded. The syslog has no hang, reset or panic.

**What changed.** Only text: `docs/design/VIDEO-DECODE.md` has the result and a list of what is left before MediaPlayer uses the card by itself, and `docs/design/GPU-LINUX-CORE.md` points to it.

**Limits.** Off by default. MediaPlayer has not played a film this way. Speed, power, a hang during a film, damaged files and other cards were not tested. H.264 above level 5.1 (4K at 60 pictures per second) stays on the processor.

## 2026-12-29 - Settings, Display: the driver that really draws (#6455)

**Problem.** On a card that Intel's own driver draws on, Display showed "R5 driver".

**Cause.** Display asks the driver on `/dev/sensors/gpu/<driver>/<n>`. Since the devices got a mode of their own (audit C1, 8 Dec 2026) only root may open a device that the table in `devfs.cpp` does not name, and this one was not in it. A program of a person got no answer, on AMD too. When the question failed, Display wrote "R5 driver".

**What changed.** Everyone may read `sensors/gpu/`. The driver opens it for reading only, and gives the same answers on the render node, which was open to everyone. When the driver does not answer, Display leaves that line out.

**Tested.** `DisplayModule.cpp` compiles. Not started in R5 yet, and not run on a card.

**Limits.** The cause comes from the code: the log of the stick has no line about it. The missing temperature and graphics card in ActivityMonitor of 13 December may have the same cause; that is not checked. In a virtual machine, where no driver answers, Display no longer shows a driver.

## 2026-12-29 - The makers' drivers: memory that was freed too early

**Problem.** In a test on a PC, `i915` once wrote in memory that was free already (`signal_irq_work()`, a timeline). On a card that would damage memory of the kernel. The makers' drivers are off by default.

**Cause.** Work that a driver asks for with `irq_work_queue()` begins at once on Linux, so RCU cannot free memory in between. In our layer that work runs in a thread, and on a busy computer the memory could be gone before the thread began.

**What changed.** RCU now waits for all such work that was asked for before. The work has a queue of its own, because work in the other queues may wait for RCU itself.

**Tested.** On a PC. A new test asks for such work while the threads are busy, in three ways; with the old code it fails in all three. The tests of the layer and of `i915` pass, with the checks for memory and for races. In the first run, with the computer very busy, four checks of times failed; they did not come back in the runs after it.

**Limits.** Not run on a card. The first find came by chance and was not repeated with `i915` itself.

## 2026-12-29 - AMD's own driver shows the first picture itself (step L5, #6400), off by default

- **Problem:** `amd_gpu` starts AMD's own driver in the kernel, but nobody asked it for a picture. The screen would stay the one of the computer's firmware: one size, one screen.
- **What changed:** app_server gets the screen from AMD's own screen code. It finds the panel, takes its best size and shows a picture in memory of the card. The built-in panel comes first; without one, the first screen that answers.
- **How:** a second engine behind `R5Display.h`, which passes the calls to the driver in the kernel. New are `linux-layer/screen/r5_drm_screen.c` (on DRM's own way to change screens, no maker's name in it), `gpu-driver/Screen.cpp` (the node for app_server) and the accelerant `r5_screen`. app_server itself does not change. The calls are named `R5_SCREEN_*`; the design said `R5_DISPLAY_*`, but those names are numbers of app_server's hooks already.
- **Not in the way of `radeon_hd`:** that driver and its Display Core do not change and stay the default. `amd_gpu` still needs `gpu_maker_core true` and a system where `radeon_hd` is turned off. `gpu_maker_screen false` leaves only the screen part out.
- **The way back:** a start that does not reach a picture happens once. A file next to the settings is written before the start and removed when the card counts frames. When it is still there, AMD's core does not start and the firmware's picture stays. In the start that fails, the screen can be black until a restart.
- **The stack:** every call has a thread of its own, and the lowest number of free bytes goes to the log. Counted from the compiled code, 6 to 8.5 KiB of the 16 KiB should stay free (`docs/design/gpu-linux-core/KERNEL-FLOAT.md`).
- **Found by the test:** when a program deletes the picture that is shown, DRM keeps the screen on without a picture. R5 turns the screens off itself when its user goes.
- **For the test stick:** `AMD_GPU=FILE scripts/plant-m10-stick.sh amd`.
- **Limits:** one screen, one picture that app_server copies to with the processor, a pointer drawn by app_server. No cable that comes or goes, no sleep, no brightness. BWindowScreen does not work on this driver, because the accelerant has no clone.
- **Tested:** on Linux, 29 Dec 2026. `scripts/test-linux-screen.sh` (new) runs R5's part on DRM's real code with a made-up card with three sockets, once with checks on memory and once on threads: what is there, one picture, more screens, no memory at every step, many calls at once, and a program that goes. One report about threads is known and is Linux's own (`drm_calc_timestamping_constants`). `amd_gpu` and `intel_gpu` compile and link against R5's kernel, no file refused for its licence. The tests of the layer and of `i915` still pass, because the start of `intel_gpu` changed with it. The accelerant and the engine compile with R5's compiler. `apply-display.py` ran twice on a small copy of the tree.
- **Not tested:** a build with Jam, an image, and any graphics card. AMD's screen code has never run in R5.

## 2026-12-29 - Graphics packages: libdrm 2.4.134-13 and Mesa 26.3.2-14

**Problem.** On a test computer with Intel graphics and the maker's driver, app_server stopped twice, after 49 and 66 seconds. The kernel refused a new buffer (`buffer limit 512 reached`). ANV, the Intel driver of Mesa, sets an error on the command buffer then, but gives its own code the address NULL, and `mi_builder` writes there.

**What changed.**
- ANV: a refused batch or state gives memory that the GPU never reads. `vkEndCommandBuffer` returns the error (`distro/mesa/patches/haiku-anv-refused-memory.patch`).
- app_server's compositor did not look at the result of `vkBeginCommandBuffer` and `vkEndCommandBuffer`, and would have sent commands without an end to the GPU. Such a frame now counts as failed, and the restart or the CPU mode follows.
- ANV takes the memory limit that R5 reports as it is. It took half or three quarters of it, because Linux reports all memory. R5 reports a quarter, so programs got an eighth on a computer with little memory.
- The packages also bring what was in the source already: the decoders of H.264 and H.265 (#6278), `HUC_STATUS` (#6428), small buffers in a large one (#6383) and the late picture (#6316).

**Limits.** The limit of 512 itself is in the driver under `distro/graphics/linux-layer` and is repaired apart from this. Only the calls above are covered: ANV can still fail in another way without memory. A request over 64 KB still gets NULL.

## 2026-12-28 - Intel graphics: small buffers share a large one (#6383)

**Problem ([#6383](https://github.com/r5-operating-system/r5os/issues/6383)).** On a laptop with Intel graphics the desktop stopped drawing on the GPU after four minutes with several programs and a game open. The log says `buffer limit 4096 reached` for app_server: 4032 of its 4096 buffers were 64 KB or smaller. The restart of the GPU drawing then ended with "window memory", so glass and animations stayed off until the next start.

**Cause.** ANV, the Intel driver of Mesa, puts small allocations together in buffers of 2 MB. It only does so when the kernel can map a part of a buffer, which it asks with `I915_PARAM_MMAP_GTT_VERSION`: 5 or more means yes. The R5 DRM library answered 4, with the comment "no partial maps". So every descriptor pool, batch and small allocation became a kernel buffer of its own. Mapping a part has worked since the R5 patch `haiku-anv-bo-cpu-map.patch`: the whole buffer is mapped once, and the driver adds the offset.

**What changed.** The library answers 5 (libdrm 2.4.134-13). A batch now often starts inside a larger buffer; the library and the kernel already took `batch_start_offset`. The limit of 4096 stays. When a window gets no memory, app_server now logs its size, the window memory in use and the budget, because the old log does not say why the restart failed. The kernel logs when a file comes to hold 128, 256, 512 and more buffers, on AMD too ([#6385](https://github.com/r5-operating-system/r5os/issues/6385)).

**Cost.** ANV gives no length for a batch, so the kernel checks every page up to the end of the 2 MB buffer, at most 512 for each submit, where it was a few.

**Tested.** `scripts/test-r5-i915.sh`: the new answer, and a batch at an offset with and without a length. Test build 126 starts in QEMU with the new library, where Lavapipe draws. Not run on an Intel GPU yet; QEMU has none.

## 2026-12-28 - Vulkan: a picture is not lost when the window is busy (#6316)

**Problem ([#6316](https://github.com/r5-operating-system/r5os/issues/6316)).** Without a shared GPU image the Vulkan window code copies a picture into a bitmap and shows it under the window's lock. When the window was busy for longer than one refresh, it dropped the picture and still returned `VK_SUCCESS`. A program that draws once, such as a paused film, then kept the old picture. This was read in the code and not seen on a screen.

**What changed.** The picture waits, and a thread of the swapchain shows it when the window is free (`distro/mesa/wsi/r5_late_picture.h`). A newer picture takes its place. When both images are in use, an acquire gets the waiting one back, so a program never waits for its own window. The thread is made the first time that a window is busy. A shared picture no longer needs the window either: it goes to app_server without the wait for the retrace that one time. The window code now also checks that the view still exists before it touches it.

**Limits.** The Mesa packages are not rebuilt and keep their version, so the installed drivers still have the old behaviour.

**Tested on the host.** `scripts/test-r5-late-picture.cpp` runs the header with real threads and locks, with address, undefined behaviour and thread sanitizers: a program that draws once, newer pictures, two images that are both in use, the end of a swapchain with the window locked, a new swapchain, a window that goes away, a picture that is taken back at the moment that it would be shown, and 24 random runs. The first test fails with the old behaviour. `wsi_common_haiku.cpp` compiles for R5 in Lavapipe, RADV and ANV. **Not tested:** the drivers themselves, in R5 or on a graphics card.

## 2026-12-29 - r5-video-test compares films from the graphics card with the processor's (step V1, #6265)

- **Problem:** `r5-video-test` only listed the formats that Vulkan offers. Nothing in R5 could say whether the pictures of a card are right.
- **What changed:** `r5-video-test <film or folder>` decodes each film twice, with the graphics card and with the processor, and compares every picture before any change of colors. When a `framemd5` file is next to the film, the processor's pictures are compared with that too. For a wrong picture it prints the number, the plane and the lines. The exit code is 0 when all films that the card takes are right, 2 when it takes none, and 1 for a mistake.
- **The same way as the player:** it uses `HardwareVideo` of the FFmpeg add-on, on the device of the Graphics Kit. The player goes on with the processor when the card fails; the test reports that as a mistake. A picture that did not come from Vulkan never counts as one of the card.
- **Mesa's switches:** the program sets `ANV_DEBUG=video-decode` and `RADV_EXPERIMENTAL=video_decode` for itself, unless they are set already.
- **Fixed in the list of formats:** it now looks at the driver's extensions as well. ANV names H.264 and H.265 at its video queue also when Mesa was built without them, so the list would have promised too much.
- **Fixed in the tests:** the stand-in between the tests and Vulkan (`scripts/graphics-host`) did not see FFmpeg's own calls, so a test could not make the card fail in the middle of a film. Now it can.
- **Limits:** H.264 and H.265 on Intel need new Mesa and libdrm packages; the ones in the image are from before the video work (`docs/design/VIDEO-DECODE.md`, section 9). The films are not in the image.
- **Tested:** on Linux with FFmpeg 8.1.4 and Lavapipe (`scripts/test-media-encoder.sh`): a film that is right, a wrong checksum, a format that the card does not have, a card that stops halfway, and a missing file. The processor gives the right checksums for all ten test films. The list of formats on a stand-in loader, seven cases. The program compiles and links with R5's compiler and R5's FFmpeg.
- **Not tested:** a build with Jam, an image, and a real graphics card. Lavapipe has no video engine, so its film is FFV1, which FFmpeg decodes with shaders.

## 2026-12-29 - R5 Setup for Windows: second round after the outside review

- **A finished install is never undone:** when the power went right after the last step, or the journal could not be deleted, R5 Setup offered Undo for an R5 that may be in use. The last step is now in the journal before anything else. The next start does the rest of the work and shows that R5 is installed. When only that note is missing, R5's entry in the firmware's list says it (`r5-start entered`).
- **An uninstall that stopped goes on:** it keeps its own journal (`remove.journal`), so it still knows a lone R5 partition or the space that Windows should get back. The window says whether Windows has the space, whether it is only free, or whether there were no R5 partitions. Windows' own size limits are asked for after the deletion, so a volume that needs a repair no longer stops an uninstall.
- **DLLs beside the program:** `R5Setup.exe` runs as administrator, often from Downloads. It is now only linked to DLLs that Windows always takes from System32; the others are loaded from there by name (`system/SystemLibrary.h`). The first test run found one more: the C library loads `cryptbase.dll` before the program itself starts. That one now comes from System32 too.
- **Uninstall and install again before a restart:** Windows deleted the new uninstaller at the restart, because it had the name of the old one. Every copy now has a name of its own.
- **Start entries:** Undo looks whether the entry is still R5's before it changes it. Uninstall also removes `R5BootTry`. Firmware without the Secure Boot variable counts as Secure Boot off.
- **R5's own BFS:** the program was built from Haiku's BFS and fs_shell. It now takes R5's repaired files from `distro/kernel` wherever R5 has one. The two copies for Windows are made again from R5's files, and the build stops when those change. A check of a BFS volume that BFS itself calls incomplete is an error now.
- **Largest size:** what the download still needs is subtracted before a size is offered, and the window and the tool use one calculation. After a failed or stopped install the checks run again.
- **Stop:** the download ends at once and can go on later. A Stop up to the last step is carried out; after that there is nothing to stop and the question closes.
- **Texts:** the PowerShell lines have the quotes and braces they need, and R5 Setup no longer says that it turns Fast Startup off by itself.
- **Limits:** no way back to the download after "I already have the file" (#6415). `docs/design/WINDOWS-SETUP.md` is in #5496 and does not describe these changes yet.
- **Tested:** in the `windows setup` workflow on GitHub's Windows (29 Dec 2026, `89756cc81f`), with virtual disks and the firmware's variables as files. New there: an uninstall that stopped after the first partition, and one that stopped before Windows had its space back, both go on; an install that stopped after its last step is completed; a copy that runs goes at the restart and the new one stays; another system's entry with R5's number stays; every way to remove 10 elements from fs_shell's hash table; 199,955 made-up disks on which the largest size always fits; 2 GiB still to come gives 2,112 MiB less to choose; and `R5Setup.exe` works with 14 files that are no DLLs next to it. Three runs before it failed: two on `cryptbase.dll`, one on a wrong name in the build.
- **Not tested:** on a real PC, with real firmware or BitLocker. In the window itself: Stop during the download, the screen after a power cut, and the texts after an uninstall. One of the 28 pictures of the last two runs, "Done", had a black panel; the other run of the same commit drew it well. The cause is not known yet (#6415).

## 2026-12-29 - R5 Setup for Windows: fixes after an outside review

**Problem.** An outside review of #5501 named one blocker, nine serious points and a list of smaller ones. Each was checked against the code. Most were right, and those are fixed here.

**Not right.** The blocker: a cut-off download was said to make the unpacker run forever. XZ Embedded returns `XZ_BUF_ERROR` when it gets no further, so it stopped, but it called a read error damage. Also not right: files that FirstBootPrompt leaves as root's (Login gives the whole home to the person at the first Sign in; read, not run).

**What changed.**

- **BitLocker:** when Windows gives no answer about encryption, or none about its own volume, R5 Setup stops. It went on before. Only a Windows without BitLocker goes on.
- **Disk questions:** an error halfway a list from Windows is an error, not a shorter list. The undo keeps its journal when Windows doesn't say which partitions there are.
- **Uninstall:** the R5 and Recovery partitions are only a pair when nothing is between them. The start entry is also found when the firmware wrote a longer path in it, by the partition's GUID and the file. The lists (BootOrder, BootNext) change before the entry goes, and the loader stays while an entry still starts it.
- **Writes outside R5's partition:** a very large size could get past the check, and a copied file handle could be left without one. Neither happened in R5 Setup.
- **A file you already have:** it is hashed and unpacked from one open handle. An `.iso` is copied to R5 Setup's own folder while it is hashed, so nobody can change it in between. That needs room for one more image. R5 Setup no longer deletes your own file when it is wrong.
- **R5 Setup's folder:** it is used only when it belongs to the administrators and nobody else has rights on it. A download folder that others can write in is emptied and made again.
- **After a failed undo:** the window no longer says that all changes were undone, and "Try again" undoes first. A second install could write over the journal and forget how big Windows was; found while checking the review.
- **One at a time:** a second R5 Setup shows the first one's window.
- **Keyboard:** when Windows doesn't say which keyboard it has, R5 gets US-International. The install failed before.
- **Start entry:** a write that fails is put back, and when that fails too the journal remembers it. Start entries larger than 4 KB are read whole. The loader is on the disk before it gets its name.
- **Download:** the answer to a continued download is checked, and a short one is not taken for a whole one.
- **Window:** Enter presses the button with the focus. Screen readers know the tick boxes and the slider. "Minimum 5 GB" is 4 GB when 4 GB is enough.
- **Smaller:** copies of the password are cleared in more places, Windows hears why it has to wait before somebody shuts down, a Windows that waits for a restart after servicing is noticed, and a PC with an ARM processor gets its own message.

**Limits.** The same exact match of the start entry is in `sudo_server` (`distro/sudo/EfiBootEntry.cpp`); that is for #5502. Whether a firmware really rewrites the path was not seen here.

**Tested** in the `windows setup` workflow on GitHub's Windows (29 Dec 2026, `76024984c2`), with virtual disks. New there: a wrong `.xz` and `.iso` of your own are refused and stay, a right `.iso` is copied and has the release's checksum; a download folder open to everyone is emptied, a link in its place is not followed, and a journal's folder open to everyone is refused; an earlier journal is not written over; a start entry with a longer path and other capitals is removed, and the one of another disk's R5 stays. The install, the undo and the uninstall on the test disk still pass, with Windows' files unchanged. The screen shots show the tick boxes and "Minimum 4 GB". The first run stopped in the new test itself: it used `cmp`, which is not installed there.

**Not tested:** the failure paths of BitLocker, WMI, the firmware and the download (read only), a failed undo in the window, a second R5 Setup, the keyboard, a screen reader, the shutdown message, ARM, and a real PC.

## 2026-12-29 - Settings and Device Manager: which graphics card, and whose driver

- **Problem:** nothing in R5 showed which driver a graphics card uses. With the makers' own drivers coming (`docs/design/GPU-LINUX-CORE.md`), that has to be visible.
- **What changed:** Settings, Display has a box Graphics under Workspaces: the card, its driver, and "Hardware accelerated" only when the card draws the desktop. With a maker's driver the second line is for example "Intel driver (i915)", otherwise "R5 driver". Device Manager's Driver tab has a line Provider, and names a maker's driver the same way.
- **For programs:** `r5_gpu_activity_info` has a new field `driver` and `libr5power.so` a call `r5_gpu_maker_name()` (`docs/LIBR5.md`). The answer of the kernel, `r5_gpu_activity`, grew by 32 bytes; every caller is in this repository and changed with it.
- **Also:** Information and Display take the card's name from one function. The basic drivers `vesa`, `framebuffer` and `virtio` report their own name in that place, so there the name now comes from the video BIOS, or is "Unknown".
- **Mistake and fix:** in the first test image the Workspaces box had lost its lower border, because the text in it wraps to a second line that a `BBox` does not count. The text now asks for two lines. This image also showed "VESA driver" as the card.
- **Tested:** `scripts/test-r5-shell.cpp` on Linux. In R5 in QEMU: Device Manager shows the provider (test image b140), and in b141 the box fits at 1030 by 610 without a scrollbar, the Workspaces box has its border, and the card is named from the video BIOS.
- **Limits:** the texts are English until the drafts in Dutch, German and French are approved. No maker's driver has shown its name on a real card yet.

## 2026-12-29 - Graphics cards: their firmware in two packages (#6265)

- **Problem:** the makers' drivers need files that the makers write for their cards. AMD's driver does not start without them. R5 had twelve files, for one chip.
- **What changed:** `distro/gpu-firmware/pack-gpu-firmware.sh` takes the files for AMD and Intel cards from linux-firmware 20261224 and makes `r5_amd_gpu_firmware` (43.6 MB) and `r5_intel_gpu_firmware` (16.6 MB). `firmware.tsv` has the size, SHA-256 and licence of each of the 1,125 files. A file that is not the one of the list, or a licence that nobody has read, stops the script.
- **Decided by the owner (29 Dec 2026):** the firmware for all cards goes into the image and is not fetched after the first start (`docs/design/VIDEO-DECODE.md`, section 8).
- **In the image:** the packages are GitHub Release assets, published with the owner's yes, and `distro/UserBuildConfig` installs both. Settings names them under License info.
- **Limits:** the Linux layer does not compare the files with the list yet. One file for a camera (`isp_4_1_1.bin`) is left out: its licence allows it for one series of chips only, and AMD can end that. The owner chose to leave it out. Linux 7.3.11 names 38 files that linux-firmware does not have.
- **Tested:** on the build computer; no image was built with them yet. Every file in both packages is the same as in linux-firmware, and only the camera file is missing. A changed file and an unknown licence each stop the script. No driver has loaded a file from these packages.
- **Mistakes:** the first version (`20261224-1`) was a selection, while the owner had asked for all firmware. Compute cards, second names of older `radeon` files and older versions of Intel's files were left out, and five of those are files that `i915` can ask for. `make-list.py` makes no selection now, and stops at a file that `WHENCE` does not name. That version also named the wrong vendor, so the build refused it. Version `20261224-2` replaces both packages, and the step that refused them takes these.

## 2026-12-29 - Intel's own driver names the engines for video (step V1, #6265)

- **Problem:** Linux's `i915` in R5 starts every engine of the card, but R5's part between it and the programs named only the one for drawing and sent every job there. H.265 also needs firmware that `i915` does not load by itself on most cards.
- **What changed:** with `gpu_maker_video true` in the settings of `intel_extreme`, next to `gpu_maker_core true`, the engines for video are rings of their own. A program has a line of jobs for each, so a film does not hold up its window. `i915` is asked to load the firmware (`enable_guc` 2). The R5 GPU interface says whether the processor for H.265 runs (`huc`, in the place of padding), and the R5 DRM library passes it on as `HUC_STATUS`. The engines, the platform and the MOCS table come from `i915`'s own tables, for every card that it knows from Broadwell to Alder Lake. Broxton, Gemini Lake, Elkhart Lake and Jasper Lake are taken with the setting on.
- **Without the setting:** one engine, no firmware, and the same cards as before. The numbers for platform and MOCS are filled in for all of them now.
- **In the shell:** a job that `i915` refuses as "busy" also waits while another job of the same program runs, on any ring. Before, only jobs of the same ring counted, and with two rings a program could be called lost after 100 ms.
- **Mistake found by the test:** the first version started the card again without video when the firmware did not start. That can never work. `i915` refuses a card on which firmware was tried until the computer starts again. It is gone, and the log says what to do.
- **After a start that failed (#6427):** before a start with video, `VideoStart` in `distro/graphics/gpu-driver` writes a small file next to the driver settings, and makes sure that it is on the disk. It goes away when the card is up and has done a job on every engine. When it is still there at the next start, that start is without video, and the card draws. A new build of R5 or other firmware files are one new try. Nobody has to change a setting.
- **Limits:** the start in which the card refuses a firmware file still draws in software. A power cut in the second of the start counts as a failure. Gemini Lake, Elkhart Lake and Jasper Lake have no drawing by `i915` without video, so there the next start draws in software too. The firmware files are in the packages of #6423. The check of a file against the list of R5 is in #6425. ANV still hides video behind `ANV_DEBUG=video-decode`. Meteor Lake, Cherryview and Intel's separate cards stay refused.
- **Tested:** `scripts/test-linux-i915.sh` with Linux 7.3.11 on the made-up card, once with the check of the memory and once with the one for threads. The card has two engines that take jobs now, and a small processor that checks firmware. Covered: a job on each engine, a long job that does not hold up the other engine, a job that waits for one on the other engine, a buffer that moves while the other engine uses it, a hang on the engine for video while a second program works on, random programs on both engines, the firmware there, missing, wrong for video, and refused; a start after a refused file and after one that stopped halfway, both without video, and one new try with new firmware and with a new R5; Skylake, Kaby Lake, Coffee Lake, Comet Lake and Gemini Lake; and the start without the setting. `scripts/test-r5-i915.sh`, `scripts/test-linux-layer.sh` and `scripts/test-r5-shell.cpp` pass. `scripts/check-linux-layer-haiku.sh` builds and links `intel_gpu` against Haiku's kernel. Earlier runs showed pairs of threads that `i915` has in Linux too; `races.py` names them now, with the reason, and six more runs of that test pass. One of them can read a job just after it was let go (#6430). One more was in R5's own layer: `rb_next()` read a word without protection that another thread can write at that moment. It reads it once now.
- **Not tested:** a real card, a real firmware file and a decoded picture. Broxton and graphics versions 11 and 12 ran on no card, made up or real.

## 2026-12-29 - Appsolutely: Postan 1.0 and TowerUp 1.8

- **What changed:** Postan, R5's own program for Mastodon, is in the store. TowerUp 1.8 takes the place of 1.7: remodeling, places under the ground, dogs and cats, and window cleaners. Both have a new picture, and What's new has a section (build 10129). Postan needs build 10128 or newer.
- **Repaired before it went out:** pictures in Postan were invisible (r5-apps pull request 21). `DrawBitmap()` with `B_OP_COPY` and `B_FILTER_BITMAP_BILINEAR` into a smaller off-screen bitmap leaves alpha 0 in software drawing. Postan now composites with `B_OP_ALPHA`. The fault in the drawing code itself is still there.
- **Tested:** in QEMU with software drawing. Postan with a made-up server: sign in, read, write, change and delete a post, a conversation, notifications, and pictures. TowerUp: a tower of 1.7 opens, remodeling of one room and of all rooms, a bank vault and the sale of its gold, and the page of a dog, in R5 Modern dark and R5 light. **Not tested:** a real Mastodon server, two accounts at once, sending a picture, high contrast, and a real graphics card.

## 2026-12-29 - Web fonts: no wrong letters, and no crash when programs open fonts at once

- **Problem:** two faults in app_server with fonts that a program brings itself, such as the web fonts of WebPositive. Every program has its own list of fonts, but they open them in one FreeType library, and nothing locked that: programs that start or end at the same moment could break its list and crash app_server, and with it the desktop. And the store of drawn letters told fonts apart by numbers that start over in every program, so one program's text could be drawn and measured with the letters of another's font, or read memory that was given back.
- **What changed:** one lock around opening and closing a font (`FontManager::OpenFace()`, `OpenMemoryFace()`, `CloseFace()`). Each font has a number that is never used again (`FontStyle::UniqueID()`), and its letters are removed when it goes. R5's Skia drawing (`SkiaText.cpp`) had the same mistake for fonts loaded from a file; it uses that number too.
- **From others:** both repairs are RenkuOS pull request 2372 by DruSatori (`THIRD_PARTY_NOTICES.md`). The Skia part and the clearing when the data of a font is replaced are R5's.
- **Limits:** the tests of that pull request are not taken over; R5's build does not run them. A second web font with the same name as one that is open is still refused, so a site that splits a font in parts gets another font for some letters (#6417). Whether these faults caused a report about strange letters (#3327, #3548) is not looked into yet.
- **Tested:** in QEMU, without a GPU, in a test image with this change: the desktop, WebPositive on r5os.org with its own web fonts, MediaPlayer and Settings ran, and app_server did not crash. **Not tested:** the crash itself, which needs programs that start and end at the same moment, a real GPU, and two programs whose fonts got the same number.

## 2026-12-29 - WebPositive: remembered logins stay, and fewer crashes and lost files

- **Problem:** WebPositive lost things and hid errors. The remembered web logins were written when it ended, also when they had never been read, so a session without a login prompt emptied the file. The history was written again on every page, over the old file; a power cut left half of it, and a second start emptied it. A key or a wheel turn that still waited when it quit used a page that was gone (Haiku #20105). Dragging the page icon to the bookmark bar or the desktop used the memory of a bitmap that was gone. A download that broke off said "Download finished", in green. "Save page as" failed without a word, and always for a title with a slash (Haiku #20326, #20327). A file with a space, `#` or `?` in its name did not open. "Page source" left a copy of the page in the temporary folder for everyone to read.
- **What changed:** each of these is repaired. History, logins and the download list go through one call, `save_settings_file()`: written beside the old file, put in its place when complete, readable only by the person's own account. A login is saved when it is remembered, the history at most every five seconds. A broken download shows what a cancelled one shows: red, "Download aborted" and Restart. An address that is pasted stays when the page before it is still loading. New, both chosen by the owner: the Stop button turns into Reload when nothing loads, and Settings has "Remove finished downloads on exit", which is off. `BUrl(const BPath&)` in `libbnetapi.a` encodes the path now; WebPositive is its only user in this tree.
- **From others:** the quit crash (Thomas Lindell), history, pasted address, Reload and the new setting (Alan Shearer), `BUrl(const BPath&)` (Ian Dumych) and the check before the logins are written (DruSatori) come from RenkuOS. `THIRD_PARTY_NOTICES.md` names the commits.
- **Limits:** when a server gives no size, or sends the file compressed, a broken download can still say it is finished (#6417). Saving a page can't use the status that WebKit 1.10.0 returns, because it adds to a size it never set; only an empty page counts as an error of WebKit. The new message "Save page error" and the new setting are English until they are translated. The dark area on a page (#6416) is not solved here.
- **Tested:** the eleven changed source files of WebPositive and `Url.cpp` pass a syntax check with R5's compiler and the WebKit 1.10.0 headers. Nothing was linked, no image was built, and none of it has run yet.

## 2026-12-29 - Drawing: a transparent fill and see-through colours come out right (#6416)

- **Problem:** WebPositive showed a solid black area over r5os.org. Every CSS `filter: drop-shadow()` got a black rectangle as large as the reach of the shadow. The lead's QEMU pictures of a test page showed it from a shadow of 1 pixel on, and showed that text and web fonts were right. On a second page a canvas that should be light blue came out as `28,61,105`.
- **Cause 1, black:** WebKit makes the bitmap of a filter transparent with `FillRect()` in `B_OP_COPY` and the colour (0, 0, 0, 0), after it moved and scaled the view. `FillRect()` writes the colour with its alpha only without a transform and without a clipping mask. With one of them it takes the path of all shapes, which writes alpha 255: opaque black. `SkiaPainter` copies Painter in this, and Haiku's Painter has the same fault.
- **Cause 2, wrong colours:** app_server keeps straight colours, not multiplied with their alpha. The twelve `B_ALPHA_COMPOSITE_*` functions after source-over used AGG's formulas, which want premultiplied ones. On a half transparent pixel "destination over" got more than 255, and the byte started again from 0. Haiku has this fault too.
- **What changed:** `FillRect()` with `B_OP_COPY` and exactly (0, 0, 0, 0) uses the existing "clear" blend (`B_ALPHA_COMPOSITE_CLEAR`) on that path, in Painter and in `SkiaPainter`; an opaque window image keeps alpha 255. The twelve functions are one new file, `drawing/comp_op.h`, with the formulas for straight colours. Painter and the Skia blend on the processor use it, and the shader for the graphics card has the same lines.
- **What a program can notice:** pixels with alpha 0 or 255 on both sides give the same colour, to one step of rounding. Half transparent ones no longer come out too dark or in another colour. "Destination in" and "destination out" with a half transparent source used to darken the colour and now only change the alpha, so on an opaque window, where nobody looks at the alpha, they no longer darken. In R5's own source no program uses these twelve; WebKit does.
- **Limits:** other colours than (0, 0, 0, 0) with an alpha below 255 still become opaque in `B_OP_COPY` under a transform, as in Haiku, because programs may count on it. WebKit itself reads and writes these bitmaps as premultiplied. So its blur, opacity and brightness filters can still be too dark, and that needs a new WebKit package.
- **Tested:** `scripts/test-painter-detached.sh` runs the real `Painter.cpp`, `PixelFormat.cpp` and `SkiaRasterBlend.cpp` on the host, and the shader's lines compiled as C++. All twelve functions with 4096 pairs of colours are within rounding of the W3C formulas and the same in all three. The old files fail eleven of the twelve and give `28,61,105`. The real Skia library accepts the shader. It has not run on a graphics card, and WebPositive has not been looked at with this change.

## 2026-12-28 - Media: MediaPlayer shows video without the extra copy, step A7 (off by default)

**What changed.** MediaPlayer can give the picture of the decoder to the graphics card, which makes the colours and the size. A picture that the card decoded stays there. This works for every video, also one that the processor decodes (owner, 28 Dec 2026). It is off. The line `show true` in `Media/video_decoding` in the person's settings folder turns it on (`docs/FFMPEG.md`).

- **Graphics Kit.** The new classes `BVideoPicture` and `BVideoView` in `libr5graphics.so`. Other programs can use them. `BMediaTrack::Perform()` passes the question to the decoder; `libmedia` has no new symbol.
- **One device.** The FFmpeg add-on now decodes on the device of `BGPUDevice`, not on one of its own.
- **MediaPlayer** keeps its timing: a frame still travels in a media buffer, and only its pixels do not. Without a supported card, or when the card fails, it goes back to bitmaps and shows the same frame again, also while the film is paused. That frame can take long, because the decoder starts again at a key frame, so a paused film gives it a new time and it does not count as late. A view without a picture gives all its pictures back to the decoder, also when nobody sees it.

**Limits.** The full-screen controls over the video, and the subtitle on a real screen, still have to be looked at. The kernel part of this step, so that a picture does not wait for the decoding of a later one, is a change of its own.

**Tested on the host.** With FFmpeg 6.1.5 and 8.1.4, address and undefined behaviour sanitizers on: 342 kinds of pixels and colours against libswscale (at most 3 of 255 off) and against the BT.709 formula (at most 1), decoding on Lavapipe, a lost device after 0, 1, 2 and 5 frames, MediaPlayer's switch between pictures and bitmaps, and a film that is closed in a view that is seen and in a hidden one. The kit test also with the thread sanitizer. MediaPlayer, the add-on and the libraries compile with the R5 cross compiler.

**Tested in R5** with the setting off (images b118 and b119, QEMU, no graphics card). MediaPlayer plays H.264, H.265 10-bit and VP9 films to the last picture and seeks, with menus in Dutch.

**Not tested.** `show true` in R5, the new time of a paused frame, and anything of this on a graphics card.

## 2026-12-28 - GPU: a finished picture does not wait for the video decoder

**Problem.** When a program shows an image, the kernel records on it the last job of the program, and app_server waits for that job. It did so for every ring. A video player decodes ahead on the video ring, so a finished picture would also wait for the decoding of a later one, and come too late.

**What changed.** `BO_PRESENT_MARK` records only the last job on ring 0, where everything that is shown is drawn. The layout of the call is the same, so Mesa and the R5 DRM library do not change. The shell for the makers' own drivers (`gpu-shell`, 29 Dec 2026) has the same rule. `r5_sched_last()` had no other user and is gone. This is a part of step A7 of `docs/design/VIDEO-DECODE.md`.

**Limits.** Nothing uses a second ring yet, so nobody sees a difference now.

**Tested on the host** with the real `r5_gpu_core.cpp`: the mark names the drawing and not a video job after it, a file that only decodes has no mark, and app_server's reader needs one wait. `scripts/test-r5-shell.cpp` gives the shell and R5's core the same calls, and has a test of its own for this rule; with the old rule in the shell it fails. The file compiles with the R5 cross compiler. In R5 (images b118 and b119, QEMU, no graphics card; those images also had #6306 and #6339) the desktop, VulkanTeapot and WavePebble 3D are as before. The call is in the driver of the graphics card, so that test does not reach the change itself. **Not tested:** on a graphics card.

## 2026-12-29 - R5 Setup for Windows: the design document (#5495)

- **Problem:** the design of R5 Setup for Windows was only in a pull request, and the review of the program (#5501) changed four things in it.
- **What changed:** `docs/design/WINDOWS-SETUP.md` and its mockup, from 14 Dec 2026, with four points brought up to date: a finished install is never undone, an uninstall that stopped goes on from its own journal, every copy of the program has a name of its own, and Setup asks to turn off Fast Startup instead of saying that it does so.
- **Limits:** the mockup itself is unchanged and still has the old line about Fast Startup. Not verified: whether SignPath accepts R5, and Artifact Signing's price and countries.
- **Tested:** nothing; a document. The tests of the program are in the entries of #5501.

## 2026-12-29 - Video on the graphics card: a new plan on the makers' own drivers (#6265, #5282)

- **What changed:** documents only. `docs/design/VIDEO-DECODE.md` is rewritten for the choice of 29 Dec 2026 to go on with Linux's `i915` and `amdgpu` (`docs/design/GPU-LINUX-CORE.md`). The kernel code that R5 was going to write for the video engines (steps A3, A6, I1 and most of I2 and I4) is no longer planned. `radeon_hd` gets no video. The finished pieces above the driver stay as they are.
- **Found in the code:** Intel's core starts every engine, but R5's part between it and the programs names only the one for drawing and sends every job there. AMD's core does not start at all without the video firmware, which R5 does not have. ANV hides video behind a flag since 2023; R5's own recording of Linux gave the right pictures with it. RADV hides it on every AMD card up to VCN 1.
- **Decided by the owner (29 Dec 2026):** Intel first, then AMD. The GuC and HuC files for Comet Lake and AMD's `green_sardine_vcn`, `_asd`, `_ta` and `_sdma` may be in R5; they are not added yet. Video has to work on all cards and not only on the test computers, so the plan has a check that each card does by itself, and a way to bring the firmware for all cards (at most about 150 MB).
- **Order in it:** Intel on the stick that the open checks of step L4 need anyway. Three sticks where the old plan had six.
- **Limits:** nothing was built or run. No video engine has decoded a picture in R5. What nobody has looked up says so in the document.

## 2026-12-29 - Online accounts: signing in at a Mastodon server, and two crashes by hostile answers

- **Problem:** Postan, the Mastodon program that is being written, needs a sign-in at a server that the person chooses. The Online Accounts Kit knew only providers with a fixed address and a token that is refreshed. Two parts below it were not safe for an answer from any server: `BJson` calls itself for each object or array inside another, so a small text of only `[` used up the stack of the thread and crashed the program. `BHttpRequest` kept reading headers that never end, kept a whole chunk in memory whatever size the server named, and never stopped, at full processor use, when a server closed the connection in the middle of a line or a chunk.
- **What changed:** `libr5online.so` has `BServerSignInRequest`, `r5_online_server_name()`, `r5_online_get_server_token()` and `r5_online_sign_out()` (`docs/LIBR5.md`, "Online accounts"). Nothing that shipped changed its meaning. The token and the name of its server are one key in the key store. Settings › Online accounts shows such an account, signs it in again and removes it; it is added in the program. `BJson` refuses more than 256 objects and arrays inside each other. `BHttpRequest` takes 256 KB of headers at most, hands a chunk on in parts, and ends with `B_IO_ERROR` when the connection was closed too early.
- **Decision:** `HtmlToText` of Sendan stays where it is. It makes plain text of a letter and drops the links, and posts are links, names and tags. Postan reads the short list of tags of a post itself.
- **Limits:** The sign-in is not in a program yet. When the network is unreachable while an account is removed, closing Settings can wait up to 15 seconds. The mail sign-ins of Microsoft and Google still wait for R5's registration.
- **Tested:** `scripts/test-online.sh` on Linux: the kit with the real `BHttpRequest` and `BJson` against a made-up server on `127.0.0.1`, 30 names of servers, and 26 servers that are good, broken or hostile. With the old `BHttpRequest` the same test does not end, with the old `BJson` it crashes. In QEMU the desktop, Online accounts with its Add account form, and Appsolutely with its list from the internet work as before, and the log has no crash. No Mastodon server was contacted.
- **Not tested:** A real sign-in, and an account of this kind on the Settings page. The host test has no TLS, so the check of certificates is `BSecureSocket`'s, unchanged.

## 2026-12-29 - Intel graphics: Ice Lake is driven as graphics version 11

- **Problem:** the six Ice Lake chips stand in Haiku's device table as Coffee Lake (Haiku `7f2dcab0e6`, which gives no reason). So `intel_extreme` used the interrupt registers of graphics version 9 and never turned on the master interrupt of version 11 (`0x190010`). Without it the screen's blank interrupts should not arrive. That is read in the code; nobody has seen it on a computer.
- **What changed:** Ice Lake has its own group, `INTEL_GROUP_ICL`, version 11, in `intel_extreme` and `intel_gart` (`intel_device_model()`; Haiku's rows stay as they are). The interrupt of panel self refresh is masked and cleared before the handler comes. Another drawing driver can now share the card (#6399 refused Ice Lake because of this table).
- **DisplayPort:** the table alone was not enough. As version 9 the driver read the link rate from registers of Skylake, which Linux does not use on Ice Lake; as version 11 it would have assumed 2.7 Gbit/s. An external screen that works today could have gone dark. On ports A and B the driver now reads the rate from the PLL that the firmware set. On ports C to F (USB-C) it leaves the firmware's values alone.
- **Mistake on the way:** the first report on this said that a laptop's own panel could go dark. It runs on the eDP transcoder, and the driver does not write the link values there.
- **Limits:** an HDMI mode other than the firmware's still does not get its own clock on Ice Lake and Jasper Lake. Jasper Lake did not change. `docs/GRAPHICS.md`, "Ice Lake in intel_extreme".
- **Tested:** no Ice Lake computer was available, so none of this has run on one. On a PC: `scripts/test-intel-share.cpp` runs every case on a model of an Ice Lake too, `scripts/test-intel-gart.cpp` starts with each of the six, and the new `scripts/test-intel-icelake-pll.cpp` reads back every DisplayPort rate from the register values in Linux's tables. Twelve faults put in on purpose were all found. The changed files pass a syntax check with R5's compiler. Nothing was linked and no image was built.

## 2026-12-29 - Postan: design for a Mastodon client of R5's own

- **What changed:** design only, no code. `docs/design/mastodon-mockup/` has a page and pictures of signing in, the timeline, a conversation, writing, notifications, a profile, the menus, and the empty, loading and offline states. In R5, R5 Modern and Classic, light and dark, with glass and without a GPU, in English, Dutch and German. Its `README.md` has the owner's choices, the facts about Mastodon's API, what R5 already has and what is missing.
- **License:** the labels are Mastodon's own, AGPL-3.0-or-later. `words.js` keeps that license. Nothing of it is in the image.
- **Mistake:** the first pictures had line drawings for icons and a heading above the timeline. The owner asked for Haiku's icons and no heading.
- **Limits:** nothing is built, and no Mastodon server was contacted.

## 2026-12-29 - Postan: its icon and the icons of its sign-in windows (#6409)

- **Problem:** The design of Postan, the Mastodon client, had Haiku's chat icon in place of an icon of its own, in all four sign-in windows too.
- **What changed:** Five icons in Haiku's perspective, chosen by the owner: two speech balloons for the program, a server with a balloon for Login, a browser window with a globe, a code with a key, and a server with a warning sign for a server that is not found. `scripts/generate-postan-icons.py` writes them; they are in `icons/` as HVIF and SVG, which now has 143 icons.
- **Limits:** Postan itself is not built, so nothing in R5 shows them yet.
- **Tested:** Drawn with R5's icon reader on a PC at 48, 32, 20 and 16 pixels, on light and dark. The outline at 32 pixels is 91 to 100 % (the rule is 90 %). Not looked at in R5.

## 2026-12-29 - Tracker: a tidier window

**Problem.** A folder window had many lines and bevels, a tight list, long dates and scroll bars that stood there without need. The names did not stand out. The owner chose a new layout from pictures (#6405).

**What changed.**

- List view: quiet column names with one line under them, a selected row as a band in a light tint of the accent, lighter text beside the name, and a Kind column in a folder without saved columns. Rows are 30 high at font size 12. Settings > Personalization > Tracker has Row height: Compact (18), Normal (24) and Spacious.
- The Name column takes the room the others leave, never under 145. A width the person sets stays, and a folder with saved columns keeps them. Long names end in "…"; on the desktop they are still cut in the middle.
- Dates are short: "Today, 9:12 AM", "Yesterday, 6:05 PM", "Dec 4", "Aug 16, 2025". Get info shows the full date. The new call `r5_recent_date_string()` in `libr5ui.so` makes them; an open list changes them after midnight.
- Icon view: a chosen name has a plate in the same tint instead of inverted colors.
- The count became a status line over the whole width: the number of items at the left, the selection and its size at the right. The scroll bars stand beside the list and are gone when everything fits.
- No line between the menu and the path bar. `BMenuBar::SetBorders()` without `B_BOTTOM_BORDER` now leaves that line out; it was always drawn. The theme Classic keeps all of Haiku's lines.
- With glass on, the menu, path bar, column names and status line of a folder window are glass. The list never is.
- The same holds for the Open and Save panels, without the glass. The desktop keeps its names as they are.
- `DraggableContainerIcon`, `QueryContainerWindow` and `VirtualDirectoryWindow` are now in `distro/`, copied from Haiku with the changes marked.
- The sizes and colors have one place, `TrackerLook.h`. `docs/LOOK.md`, "Tracker", describes them.

**After the first look (QEMU, build `71f0f5f277`).**

- Each column beside the name was lighter than the one before it: `SetHighColor()` makes a view forget its UI color, so the next column mixed from the color the last one had set. `BTextWidget::Draw()` now puts the view's color back.
- The arrow after the number of items is the same flat triangle as in the column names (`tracker_draw_arrow()`).
- An Open or Save panel that has no saved size opens wide enough for its columns, never wider than the screen. A panel whose size was saved keeps it.
- Settings, Tracker: "Show navigator" and "Show shared volumes on Desktop" stood in the middle of the box; they are one step in again.
- Second look: a selected long name in icon view covers the short name under it; its first letter and last dot stuck out.
- A folder without a saved size opens at 640 by 388 at font size 12, so that its four columns fit. It was 463 by 228, with a scroll bar under the list.

**Removed.** The off-screen drawing of the column names and of a column that is resized (`ColumnRedraw()`): both are drawn by a normal update now.

**Limits.**

- A file panel of another program that is open takes a new theme or row height only as far as that program hears of it; glass is for folder windows alone.
- The page Tracker in Settings has no translations yet, so Row height is English there too. "3 selected" in French is a draft and shows in English until someone checks it.
- Whether a program from elsewhere counts on the fixed place of the scroll bars in a file panel is not known. Nothing in this repository does.

**Tested.** The changed files and all other files of Tracker compile with the cross compiler, without warnings. The date text passed 25 checks on a PC: seven languages, midnight, a clock change and new year. The English texts for the translations were taken from the code with the build's own tool. In QEMU the lead session looked at list view in R5, R5 Modern and Classic, dragging a column, scrolling, compact rows, the Settings page and an Open panel. A second image showed the first four repairs, icon view, a cut row, type-ahead, Trash, and the Open and Save panels; a third one the two repairs of the second look. Not looked at: the results of a query and moving columns.

## 2026-12-28 - GPU Driver Kit: the design (#4597)

- **Problem:** The website announces the GPU Driver Kit, but there was only a short plan. The owner wants a card to need as little work as possible, without borrowing laptops: a Linux stick, its data, the driver, and it works.
- **What changed:** `docs/design/GPU-DRIVER-KIT.md`, with the owner's seven answers of 28 Dec 2026. A volunteer records with a Linux stick that makes one small result file; it goes to R5 through a GitHub issue. R5 replays the recording against its driver on a PC, and the volunteer tests with an R5 stick. The work is split into ten pull requests. Whether R5 keeps its own drivers or uses Linux's is compared in a round of its own.
- **Found:** 94% of the lines of our own Intel recording (`trace-x1-gpu-1`) are writes to the picture memory, with the text of the screen in them. The existing masking does not look there. That recording is not published.
- **Limits:** A design only. No code, no stick, nothing sent or published.
- **Tested:** Nothing to run. The counts come from the source and from the recording.
- **Compared:** R5's own drivers with Linux's MIT files (`docs/design/GPU-DRIVER-CHOICE.md`). OpenBSD ships AMD's and Intel's drivers without a GPL file, and air/OS has a layer for this kernel under MIT. The advice is a proof on the two test computers first. No choice is made. Counted by a script; nothing was built.
- **Designed:** `docs/design/GPU-LINUX-CORE.md`, how a Linux graphics core can sit inside an R5 driver with nothing of Linux visible outside. By the source, Intel's can leave the screen to `intel_extreme`. For new AMD cards the screen code belongs with the core. app_server recognises a card by the driver's name; that has to become the vendor. Read only. An outside review found ten points; each was checked in the source and the design was corrected (its section 15). The largest: `intel_extreme` lets go of the card when app_server stops, and air/OS's floating point in the kernel is not safe on R5. A second review found nine more, five of them in this design: the GPU copy must ask for the graphics generation, and `intel_extreme` never clears the `GU_MISC` interrupt it switches on from Gen 11 (read, not seen; to be repaired apart). Section 16 is the plan for updates: one a month, mostly by a script, from a repository of its own; starts on hardware and the merge stay with people.
- **Decided (owner):** the proof starts on Linux 7.3 at once, and this way is the goal for every AMD and Intel card when the proof succeeds. A person or a program must not see that anything is translated. `AGENTS.md` and `docs/GPU-ARCHITECTURE.md` have a temporary exception for the proof, with its limits; it ends with the owner's choice after step L4. By name, FreeBSD and OpenBSD miss three of the 30 functions that 7.3's drivers call from Linux's GPL fence files (section 17).
- **Designed:** `docs/design/GPU-NVIDIA.md` (#4596). NVIDIA's own open kernel driver, without its Linux part, inside an R5 driver, for Turing and later. By a script, no GPL text in the three folders R5 would build. The version is 570.144, because `linux-firmware` has the firmware for it. The owner decided that the firmware is not in the image: R5 fetches it after a yes. Open: Rust for the Mesa build, and a computer to test on. Nothing built.
- **Third review:** seven findings. `docs/design/GPU-NVIDIA.md` was read for the first time: R5's interface needs four additions for Mesa's NVK, not one field, and NVK needs small Haiku patches as RADV and ANV do. The separate kernel stack that NVIDIA's code mentions is not used by its open driver, so step N1 measures R5's own stack. Step L1 is 3 to 5 sessions. Source read only; nothing built.
- **Studied:** `docs/design/GPU-GFX8.md`, whether the native GFX8 driver of RenkuOS (MIT, author Ian, `idumych`; pull requests 739 to 749, 1542 and 2308) fits behind R5's GPU core. It does, for one chip (`1002:98e4`). R5's DRM library refuses the registers RADV reads on that family, and the AMD backend describes GC 9.3 only. No code taken. It waits: the owner has no such computer to test on.
- **Later on 28 Dec:** the design says how native the driver has to be (the layer is Haiku code without GPL files), and describes a trial with air/OS's published live image on the Intel test computer. R5 ships nothing of it. Run once by the owner, under ten minutes: picture, `i915_drm` loaded, GLTeapot at 60 frames per second (its own limit), clean power off. No log, and no long run.
- **Step L1 begun:** `scripts/linux-core.py` lists which files of Linux 7.3.11 the Intel core needs and refuses a file that is not under a free licence, also by what the compiler read. Six GPL source files need a replacement, and each has a free one. The screen code of `i915` is left out first and comes along in a later step (L4b), for external screens. Lists: `docs/design/gpu-linux-core/`; licence report: `docs/LICENSING.md`. Tested: its selftest, and a run on the Linux source. Nothing is compiled.
- **The base of the layer:** `distro/graphics/linux-layer/` and `distro/third_party/linux-layer/` have small headers, locks, waiting, threads, timers, work queues, RCU and fences, for AMD and Intel alike, without a GPL file. From air/OS (MIT) and FreeBSD (BSD-2-Clause), with R5's own headers. Two faults of air/OS are repaired: waiting for readers could last for ever, and a lock read the stack of another thread. Tested on a PC with `scripts/test-linux-layer.sh`, also 20 seconds with 16 threads; with air/OS's way put back, both faults show. **Mistake:** the first form of the test stopped threads before they began and so tested less than it said; it waits for them now. Not built for Haiku, not in an image, and no driver uses it.
- **The memory of the layer:** small memory, caches, pages, mappings, scatter lists, ordered trees and the tables behind xarray and IDR. R5's own code, except the scatter lists (FreeBSD, BSD-2-Clause). Unlike air/OS's, neighbouring pages are neighbours, and a driver is asked to give memory back when it runs short. An array of fences now passes on an error, and a fence that goes away unsignalled wakes who waits. Tested on a PC with `scripts/test-linux-layer.sh`, against plain arrays and with eight faults put in on purpose: seven were found, the eighth only makes a search slower. Linux 7.3's own `drm_mm.c` runs on it unchanged. **Mistake:** the first test of giving memory back did not notice a driver that asked itself; it does now. Not built for Haiku, not in an image, and no driver uses it.
- **The part that reaches a card:** devices, PCI, registers, addresses of memory for the card and interrupts. Devices and PCI are from air/OS (MIT); the rest is R5's own code. The addresses go through Haiku's DMA module, so the layer is ready for an IOMMU that translates. Repaired in air/OS's files: a wait for an interrupt could end before that interrupt was handled, a group of a device's things took later ones with it, and the state of a card was not kept over a reset. Tested on a PC with `scripts/test-linux-layer.sh` on a made-up card, with and without an IOMMU; sixteen faults put in on purpose were all found. No real card was used. Only interrupts that a card sends as a message (MSI) work. Not built for Haiku, not in an image, and no driver uses it.
- **Files and sharing in the layer:** a program's memory, files and their pages, firmware (R5's own code), and sharing a buffer or a fence (FreeBSD, BSD-2-Clause, changed). No program gets a file: it gets a token, and the drivers' own code for sharing stays as it is. Linux's own `dma-resv.c` (MIT, not in this repository) runs unchanged on the layer; it showed that our array of fences had an argument more than Linux 7.3 gives. Mistake found and repaired: some functions in FreeBSD's files stand almost word for word in Linux's, which is GPL, also in the fence files of the first part, already in this pull request. A script compared all of them; R5 wrote its own for mapping a buffer, waiting for fences, letting a chain go and walking a group. An array of fences could also be done without its error. Tested on a PC only. Of 26 faults put in on purpose, 22 were found at once, three after the test was made stricter, and one only shows now and then. Showing a buffer in a program's memory (`mmap`) is still to come.
- **The layer on Haiku's kernel:** `lx_haiku_*()` in C++. Locks, waiting, threads, PCI and interrupts are from air/OS (MIT, commit `c3868fd`), with repairs; pages, mappings and addresses for a card are R5's own. An allocation says "no" where Haiku would wait, except for a moment when others take the pages in between; pages count as memory in use; mapped pages get the type of memory that was asked for, where air/OS uses the usual type without saying so; a copy between two kernel addresses is refused. Mistake found and repaired: the layer had an `add_timer()` and a `close_fd()`, and so has Haiku's kernel, which gives an add-on its own function (`elf_resolve_symbol()`), so our timers would have called Haiku's. The first version of the check for this compared the names wrongly and found nothing. New: `scripts/check-linux-layer-haiku.sh`, which compiles the layer with Haiku's compiler, links it against the kernel and looks for such names; it stopped at both faults put in on purpose. **Not run yet:** compiled and linked only, not in QEMU and not on a card.
- **A test of the layer in R5's own kernel:** `scripts/check-linux-layer-haiku.sh -o <folder>` makes a driver with the tests of the PC and a program that starts them; `scripts/linux-layer-root.sh` runs both in QEMU, with QEMU's `edu` card as a real card on the bus. `scripts/qemu-stability-tests.py` can plant a driver, set the kernel's settings and add a device for it. Mistake found while writing it: a mapping with another type of memory left the kernel's own map of those pages as it was, so a page had two types; that is the fault `docs/KERNEL.md` warns for. The layer now uses the kernel's own call for it. Also checked against Haiku's coding guidelines. **Not run yet:** built only.
- **Two independent reviews of the layer** found 41 points, some of them the same. The worst: one item of work could run on two threads at once, stopping an item that queues itself again could last for ever, a wait of more than 71 minutes ended at once, and small memory waited instead of asking the drivers to give some back. The part for work queues is R5's own now (`r5_work.c`), and so are the formats that only Linux writes (`r5_format.c`). Every point is repaired, except what the README lists as open: read/write locks that end at a signal, the bitmap formats, and the SHA-256 table for firmware, which comes with the core. **Mistake:** the first repair could lose a delayed item when its timer was started again at the moment somebody waited for it; the new test found that. Tested on a PC only, with `scripts/test-linux-layer.sh`, also 25 seconds with many threads. Eleven repairs were taken out again one by one, and the tests failed each time. **Second mistake:** the comparison with Linux's GPL files had missed the folders `kernel/`, `lib/` and `mm/`. Four pieces from air/OS and FreeBSD stood there almost word for word, already in this pull request; R5 wrote its own (`r5_wait.c`, the scatter lists, tasklets, one lock function). It compiles and links for R5's kernel; not run there.
- **First run in R5's own kernel (QEMU, no IOMMU):** no panic, and one check failed: a reader in "tables with readers". The log does not say whether it saw something wrong or found nothing. The test was wrong in any case: on the table as it begins, one of the four readers never finds anything (0 in a million rounds), so it needed a processor while the writer was busy. The readers now look at random places, the writer goes on until each has found enough, and both numbers are printed. Two more tests counted on a thread starting in time; they wait for it now. Freeing a mapping of another type also wrote `no range known` in the log, because it asked for the usual type by name instead of for none. **Found while testing this:** a sleep could end at once although nobody woke the thread, when an earlier wake-up came too late for the wait it was meant for. That was in air/OS's code; a new test shows it every time without the repair. Tested on a PC, twelve runs at the same time; it compiles for R5's kernel and has not run there again.
- **Passed in R5's own kernel (QEMU, 28 Dec 2026, commit `2603c8291c`):** twice, with every check. On the `pc` machine with a 32-bit `edu` card: 21,146,305 rounds in 20 seconds, and the four readers found 6,578, 17,174, 17,470 and 6,850 entries, none of them wrong. On `q35` with OVMF and an AMD IOMMU that translates the test's card (`iommu_translate linux_layer_test`): 20,180,169 rounds, nothing wrong. The line `no range known` is gone. Not run: Intel's IOMMU, and a real card.
- **A buffer in a program's memory (`mmap`):** `r5_mmap.c` and `haiku/Mmap.cpp`, R5's own code. The driver puts pages there when the program touches them, while it holds the lock of the buffer, and takes them away in every program before it moves the buffer. The area is an ordinary one of the program: it can delete it, unmap a part, and share it with a child after a fork. When the driver goes, its areas go first. Four changes in the kernel go with it. `arch_vm_direct_map_set_pages()` gives loose pages a type of memory (`docs/KERNEL.md`). A page that a driver may take away at any time cannot be locked in its place any more, and its rights cannot be changed for a part of the area; no driver of today has such pages. A large read or write of a file that uses such memory goes through the file cache, where it would have failed. **Limits:** a lock between programs in such a buffer, uncached disk access to it and a debugger's look at it are refused, and a page that is not there gives `SIGSEGV`, not `SIGBUS`. Tested on a PC with `scripts/test-linux-layer.sh`: moves while three threads use the buffer, a fork, a hole in the middle, all types of memory. Ten faults were put in on purpose; the tests found eight, and the other two after the test was made stricter. The test for R5 also has files, locks and rights. **Not run yet:** the kernel's side and the changes in the kernel compile, but have not run.
- **A review of the kernel side of that part** (29 Dec 2026) found five points, all repaired before it ran anywhere. **Mistakes:** `set_area_protection()` gave write-combined and uncached pages the usual type again, so a page could have two types. The pages now go, and come back with the new rights and their own type; the calls that set one type for an area refuse such an area. Closing the last mapping gave types back without the lock that a driver's move of the buffer holds. A program could get a writable view of a read-only buffer with `clone_area()`; the kernel refuses that for these buffers now, and the layer remembers the rights. A fault asked for memory while it held locks and could not be ended; it now fails at once, lets go of the locks and tries again, and it ends when the thread is killed. The count of what still exists went down while code of the driver still ran; the kernel lowers it now, afterwards (`VMCache::SetLiveCount()`). Found with it: after `transfer_area()` a fork would have given the child an empty copy instead of the buffer. **Visible to programs:** a read or write of a file with a bad buffer and 64 KiB or more to go now makes a second pass through the file cache before it fails, and can return the part that did work. New tests: the type of every page after its rights changed, 300 mappings that end while the buffer moves, a writable clone that must be refused, and in R5 a look at the type of every page that is freed. The tests pass on a PC, where a stand-in plays the kernel; the kernel's own part compiles and has not run yet.
- **A second review** (29 Dec 2026) found two faults in those repairs. **Mistakes:** when the kernel's heap had nothing at once while a program touched a buffer, the fault said `B_NO_MEMORY`, and after a second the out-of-memory killer could close the largest program although there was memory enough. The layer now lets go of all locks, waits a moment and lets the program touch the page again. It ends when the thread is killed, and a copy by the kernel gives up after 10 seconds; only then it says `B_NO_MEMORY`. A driver that has no memory itself still says so. The table of a mapping was made before the driver had checked the size, so a program that asked for 1 TiB made the kernel try 2 GiB; it is made afterwards now. Found with it: a driver that asked for a page while few were free, as during a large file copy, got none, and in a fault that had the same result. The layer now waits up to two seconds for the page daemon, unless the driver said that it cannot wait. New tests for all three. They pass on a PC, and the kernel's side links; it has not run yet, and the end after 10 seconds has no test.
- **First run of that part in R5** (29 Dec 2026, by the lead, QEMU, commit 5c339769a7, so without the repairs of the second review): passed on pc without an IOMMU and on q35 with an AMD IOMMU that translates. Free memory was 35 and 54 MiB lower afterwards, and 15 MiB higher in the run before this part existed. **The cause is not known yet.** Reading the paths that give memory back showed no leak: the test counts its blocks, pages and mappings, and waits until every buffer is gone. To find out, the test now runs its parts in three rounds in one boot, and logs free, cached and needed memory after each part, before the start and after the program is gone. On a PC the layer keeps nothing more after the second round than after the first.
- **Three rounds of that test in R5** (29 Dec 2026, by the lead, QEMU, commit e41e08fb9d on the kernel of 5c339769a7): passed on pc without an IOMMU and on q35 with an AMD IOMMU that translates, with the repairs of the second review. Round 1 cost about 60 MiB, 23 MiB of it file cache; rounds 2 and 3 cost 3 to 4 MiB each. The 252 semaphores and 36 threads more, and those 23 MiB, all came in one part of round 1, and the log of both machines shows Tracker, Deskbar and the first-login script starting in that same part. So they most likely belong to the desktop and not to the layer; the next run has to confirm it. **Mistakes in the measuring:** the test waited for a Deskbar, which was there before the desktop was ready, and "needed" was always 0. The heap also keeps empty blocks and gives them back slowly, so a round could look like a leak. The test now waits until no program starts any more, and lists each program's threads and semaphores before, between and after. It then runs every part again on its own in three equal stretches, and has the heap give back what it can before each number. `scripts/linux-layer-memory.py` shows which part grows every time. On a PC no part leaves blocks or pages behind; the fence groups seemed to, until the test waited for work that they do afterwards. **Not run in R5 yet,** so whether the 3 to 4 MiB is a leak is still open.
- **A third review** (29 Dec 2026) of 5c339769a7 to e41e08fb9d found nothing that is not given back, and three faults. **Mistakes:** the refusal of the kernel's heap still reached a driver that gives its pages their type itself, as TTM does while a program touches a buffer (`ttm_bo_vm.c`, `ttm_pool.c`), and the program would have crashed. `set_pages_array_wc()` and `set_pages_array_uc()` now try again for about two seconds, but not for who gives memory back or is being killed. `get_pid_task()` gave a task without a reference, so the caller's `put_task_struct()` could free one in use; `pid_task()` and `get_pid_task()` are two functions now. Found with it: both named the calling program whatever was asked, so a hang could get the wrong program's name; for another program they now say that it is gone. The wait for free pages went on for up to two seconds after a kill; it stops now, and a fault that failed for that reason no longer asks the kernel for memory. Written down: the kernel's table of pages with a special type does not shrink (12 MiB after 1 GiB at once), and the shell has to tell the layer when a program ends (`docs/design/GPU-LINUX-CORE.md`, section 7). New tests for the three faults. They pass on a PC and the kernel's side links; the end of the wait for pages can only be tested in R5, and that has not run yet.
- **All of it in R5 again** (29 Dec 2026, by the lead, QEMU, commit e539f719f3): passed on pc without an IOMMU and on q35 with an AMD IOMMU that translates, now with Linux's own `dma-buf.c`, `dma-resv.c` and `drm_mm.c`. The kernel's heap and the stacks do not grow from round to round. Only the part with buffers in a program's memory lowers "free" each time, by about 3 MiB. **What it probably is, not measured yet:** page tables. Haiku gives every new area an address of its own, far from the last, a page table covers 2 MB of addresses, and `X86VMTranslationMap64Bit::Unmap()` does not free one; the kernel does that when the program ends. That part makes some 650 areas a run, so about 2.6 MiB. `linux_layer_buffers` is a short run that measures it: with areas of the program alone, without the layer, then with the layer in one program and in ten programs, with "free" after each has gone. The repeat of all parts takes 17 minutes and is now behind `linux_layer_repeat`.
- **R5's own `drm_device.h` and `drm_managed.c`** (29 Dec 2026): the description of a graphics card that DRM and its drivers share, and what goes away together with it. Linux's first has no free licence and its second is GPL-2.0, so nobody opened them for this; the fields come from what the MIT files use. One header serves `i915` and `amdgpu`, with and without the screen. Linux's own `drm_vma_manager.c`, which says which program may show a buffer, runs on the layer unchanged and is tested. The tests now take Linux's real headers from the checked list (`linux-core.py headers`), and refuse one that is not free. **Mistake:** until now the check of licences skipped everything in the folder of Linux's source. Limits: the other shared files and `i915` do not build yet, because ordinary kernel names are still missing. The new tests pass on a PC, and eight planted faults were all found. The driver for R5 builds and links; it has not run there yet.
- **The many small names** (29 Dec 2026): of the 1,114 kernel names that `i915` and the shared files call, 300 had no place in the layer; at most 137 are left. New are bits and maps of bits, fields of a register, text and numbers, sorting and lists that are read without the lock, variables that end by themselves, limits on messages, and the numbers of calls. All 22 shared files of Linux 7.3 (DRM and TTM) now compile on the layer; they are not linked or run yet, except for the three that are tested. `capable()` asks Haiku whether the calling program is root. What Linux has only to find faults (debugfs, reference tracking) is empty, and nothing of it is visible. Limits: `i915` itself does not build yet. What is left are mostly the options of its build, power and processor questions, and the parts of Intel's cards that are devices of their own. The tests pass on a PC and found all twelve planted faults; the driver for R5 builds and links, and has not run there yet.
- **Two results from R5** (29 Dec 2026, by the lead, QEMU, commit 99adafd6e3 on the kernel of 5c339769a7). First: R5's own `drm_device.h` and `r5_drm_managed.c`, and Linux's own `drm_vma_manager.c`, passed three rounds in R5's kernel, on pc without an IOMMU and on q35 with an AMD IOMMU that translates. Second: the 3 MiB that buffers in a program's memory cost each time are page tables, not memory of the layer. The short run on pc made 20,000 areas a step without the layer. At one address they cost 12 KiB, each 2 MiB further 80,160 KiB, which is 4 KiB an area, and at random addresses 67,028 KiB. 147,528 KiB came back when the program was gone. Ten rounds of buffers in one program gave 29,252 KiB back at its end; after each of ten programs one after the other, "free" stayed between 3,685,396 and 3,685,468 KiB. The heap went from 62,660 to 63,076 KiB over the whole run. One program can let its page tables grow this way for as long as it runs; that is in Haiku's kernel and is [#6393](https://github.com/r5-operating-system/r5os/issues/6393). **Limits:** QEMU only; no real card and no Intel IOMMU.
- **"There is no screen", and the rest of the names** (29 Dec 2026): two files answer for the screen code that is not built, one for every DRM driver and one for `i915`. Nothing in them can write a register. Linux 7.3's own DRM core now runs on the layer on a PC: a made-up card comes, programs open it, make and share buffers and fences, and the card goes while they use it. TTM builds and links, and is not tested. The layer also knows the processor, and what is not there. By hand, with a PC's compiler, 158 files of `i915`, the 25 shared files and the layer linked into one piece, with only functions of Haiku open; **nothing of `i915` has run**. The list of files missed three (`buddy.c`, `ttm_module.c`, `ttm_sys_manager.c`), because the script only knew exported names. Repaired. **A mistake:** the session that writes the layer opened 70 lines of Linux's `i915_trace.h` and two lines of its three `Kconfig` files, all GPL. Nothing was taken from them, and somebody else writes the replacement of `i915_trace.h`. **Tested:** on a PC, with checks for memory and races; 13 of 14 planted faults were found. The fourteenth leaves out a check of `pci_iomap_range()` that the next function makes too. Builds and links for R5; has not run there yet.
- **`i915` builds from this repository, and TTM is tested** (29 Dec 2026): `check-linux-layer-haiku.sh` compiles the 158 files of `i915` with Haiku's compiler and links them against Haiku's kernel; **nothing of `i915` has run**. The session that leads this work wrote the replacement of the GPL header `i915_trace.h`, from the calls in the MIT files. TTM, which decides where a card's buffers are, runs on the layer on a PC: buffers move, make room, go to files and come back, while programs use them. **Found and repaired:** the layer did not say that it is for x86. Linux's files built, but left out what only that processor needs: memory of another type was not kept for later, and caches would not have been emptied. The last bit of the number 0, which TTM asks for, had no fixed answer. Haiku's kernel and `i915` both have a `cancel_timer()`. And the test script only printed a mistake in arithmetic; now it fails. **Tested:** on a PC, with checks for memory and races, two rounds of every part, and planted faults. Builds and links for R5; these tests have not run there yet.
- **A review, and the first run of a driver on Linux's DRM in R5** (29 Dec 2026): it failed there without an IOMMU, because of the test. The part in which two programs share a buffer ran in a thread of the kernel, which has no program's memory; the stand-in for Haiku on a PC hid that. It now runs in a second program with memory and numbers of its own, and the stand-in refuses such a thread. With an IOMMU R5 did not reach its desktop (#5986), so there is no result; the script now says FAIL then and runs no tests. An independent review found six points, all repaired. The one that mattered: rounding 0 to the nearest (`DIV_ROUND_CLOSEST`) gave 1431655765 for a number without a sign, which `i915` uses for its clock speeds. The layer now asks Haiku's kernel for the processor, its clock, random numbers, `bsearch()` and clearing a program's memory, instead of doing it itself. **Tested:** on a PC, with checks for memory and races, and five faults put in on purpose were all found. Builds and links for R5; not run there yet.
- **The shell** (29 Dec 2026): `distro/graphics/gpu-shell/` answers R5's GPU calls on top of a core that is not R5's own: contexts, buffers and their addresses, jobs, waiting, sync objects, the fence page, sharing with app_server, sensors. It asks the core through `r5_core.h`, which names nothing of Linux. `scripts/test-r5-shell.cpp` gives the same random calls to R5's own core and to the shell: 40 series of 48,000 steps give the same answers. The README lists where the two differ on purpose. In a second test six programs with real threads use a card made with the layer, about half of them end in the middle of their work, and nothing of them is left. **Mistakes found by these tests or while reading for them, repaired:** a buffer kept a pointer to the program that made it after that had closed; an object of a closed file could still be signalled by another file's job; a job for a ring that had stopped still went to the core; the program was not told on its fence page that its last job was done, when that came by another file's job; a program could lose its file because the ring was full for 100 ms, although the card worked; the fence page did not show a new job that had waited for a place; and when two jobs ended while the shell looked for them, the later one could be reported first, so that the next chain of the program ran out of order and its result was wrong. That last one showed only with several copies of the test at once. **A limit found, not repaired:** jobs that wait in the queue take the places of their ring, so one program can keep ring 1 from all others for 15 seconds. R5's own core has the same rule; the test with threads keeps away from it. **Planted faults:** of 61 in the shell the first test finds 60, some only after it got special cases; the last one changes nothing that can be seen. Of 14 more, for the test with threads, one of the two tests finds 13, and the last one changes nothing either. `scripts/check-pr-policy.py` has a new check, `layer-inside`. The shell compiles with Haiku's compiler and links against the kernel. **It has not run in R5,** no real core is under it yet, and the list of buffers with a job is left out because it changes `r5_gpu.h`.
- **AMD's core on the same layer** (29 Dec 2026): `amdgpu` of Linux 7.3.11, without its screen code, compiles with Haiku's compiler and links against Haiku's kernel, 370 files with 4.7 MB of code, no GPL file among the 1,428 that the compiler read. Of these, 363 are Linux's own files of `amdgpu`. `scripts/linux-core.py` knows two drivers now, and the list is `docs/design/gpu-linux-core/amdgpu-7.3.11.tsv`. New in the layer, all R5's own: a row of bytes between threads, the slow bus on a card, tables of the firmware through Haiku's ACPI module, addresses in a row for TTM (Linux's file for that is GPL), and "there is no screen" for `amdgpu`. `docs/design/gpu-linux-core/README.md` says what is left out and what is missing: among others, nobody tells the core about wall power, and a card that is much too hot only gives a line in the log. A comparison by script with 20,496 files of Linux showed one loop in our new code that was too much like Linux's (`rb_add_cached()`); it is written again. **Tested:** on a PC, with checks for memory and races; of 47 faults put in on purpose the tests find 44, seven of them only after we made the tests stricter. **Nothing of `amdgpu` has run,** on a card or in R5, and the kernel did not change. The display choice for AMD is still open.
- **Floating point for AMD's screen code** (29 Dec 2026, `docs/design/gpu-linux-core/KERNEL-FLOAT.md`): AMD's Display Core calculates in the kernel in step L5. R5's kernel does not have to change: it keeps the registers in an interrupt and the settings per thread, and the layer already put right what a system call leaves. AMD's `dc_fpu.c` counts per processor, which goes wrong when a thread moves, so `r5_dc_fpu.c` counts per thread. **Tested on a PC:** twelve threads with different ways of rounding, that wait and begin again halfway, and AMD's own calculation for DCN 2.1 in twelve threads at once, the same to the bit each time; without the repair it comes to something else. **Passed in R5's own kernel** (29 Dec 2026, by the lead, QEMU, commit e00d9b2011, first run): three rounds, with 70, 68 and 98 times that a thread was on another processor halfway. The kernel and a program come to the same bits, a program finds its own settings back and nothing of the kernel in its registers, and 13,096 bytes of the stack stay free during AMD's calculation. Nothing uses this code yet, and there is no screen code of AMD in the kernel.
- **AMD's driver with its screen code builds** (29 Dec 2026): `amdgpu` of Linux 7.3.11 with Display Core compiles with Haiku's compiler and links against Haiku's kernel: 963 files, 11.6 MB of code. **Nothing of it has run**, and nothing asks it for a picture yet. No image has it. Six more shared files of Linux are GPL and have an answer of R5's own; nobody opened them. Four files of the screen code have no licence text, in Linux or in the other places where we looked, and were not opened either. For the power module R5 has a header of its own, written from AMD's free files, and AMD's module is built as it is. For the registers of DCN 4.1 the build uses the list of umr, AMD's own MIT tool; for DCN 3.2.1 the same script gives exactly the 48,984 names and values of Linux's MIT header. The last part saves power on OLED panels of newer chips; that is not done. Protection against copying (HDCP) is not offered, and Linux's lists of computers whose panel needs something else are not there. `gpu-linux-core/AMD-START.md` says what R5 still has to write before a first start. **Tested:** the layer's tests on a PC, with checks for memory and races, among them the new small names; Linux's `i915` on a made-up card; and the builds of `i915` and `amdgpu` for R5.
- **AMD's driver behind R5's shell** (29 Dec 2026): `amdgpu` is connected to the same shell as Intel's driver, and the add-on `amd_gpu` starts it, **for every card from Vega on**. The engines and formats of a card come from `amdgpu`, not from a list of ours. **Nothing of it has run**, on any card, and no image has it. It is off unless `gpu_maker_core true` is in the settings of `radeon_hd`, and it leaves the card alone as long as `radeon_hd` is installed, because the two cannot share one. The screen would stay the picture of the computer's firmware. `radeon_hd` did not change. What the connections to Intel's and AMD's driver have in common is now one file. The layer now gives a driver only firmware that is on R5's list, with the right SHA-256. app_server copies pictures with an AMD card only on graphics 9.3; before, it went by the name of the driver. **Tested:** on a PC, with checks for memory and races: the layer with Linux's files and the check of the firmware, and Linux's `i915` with video on a made-up card. A damaged firmware file there gives no H.265, and drawing goes on; the list in that test is made up, like its files. The shell and R5's own core give equal answers. `i915` (with `intel_gpu`) and `amdgpu` (with `amd_gpu`) build and link for R5, no file refused by the licence check. No image was built with this, so app_server's change is not compiled yet. On a busy computer the test of TTM could write a buffer of the test before it to a file and fail; it now waits until that one is gone.
- **Memory is the limit for a program, not a number of buffers** (29 Dec 2026, in the shell, so for Intel's and AMD's own driver; `radeon_hd` and `intel_extreme` keep their limits): on the Intel test computer app_server crashed after 49 and 66 seconds with Intel's own driver. The log says `buffer limit 512 reached`: the shell still had the numbers of `radeon_hd`, 512 buffers for a program and 64 MB for one buffer. Now all programs together have half of the computer's memory, as in Linux, and the last 1 GB of that is only for app_server. A program that takes too much is refused, and the desktop goes on. A high stop stays, 32768 buffers with 8 GB, so that a program with a fault cannot fill the kernel. **Where the 1 GB comes from:** the most that a log shows for app_server is 679 MB, with five programs on a screen of 1920x1080 (#6383), and half as much again. That is one measurement on one screen size; the log now says each time that app_server holds 64 MB more than before. **The other line in that log,** `BO_CREATE refused, size`, came from the 64 MB: the check refuses only that or a size of 0, and Skia asked for a buffer of 102 MB in the same way on 16 December. The log does not have the size itself. Such a refusal is `B_NO_MEMORY` now, as in Linux, so Mesa can try another way. **Tested on a PC:** 9,000 buffers in one file, one program and two together that take all they can while app_server still gets its 1 GB, a program that pretends to be app_server, and everything given back; with `i915` on the made-up card a job with 5,000 buffers and a buffer of 102 MB. **Not tested:** in R5, or on a card. The limit counts per card, so two cards could lock all memory together (#6402).
- **The run in R5, and a second review** (29 Dec 2026): the tests of commit `910394795e`, with the driver on Linux's DRM and the one on TTM, passed in R5 in QEMU, three rounds each, once without an IOMMU and once with an AMD IOMMU that translates. What the layer holds is the same after every round. An independent review found no crash, leak or fault with locks in the layer, and three weak places in its tests, all repaired. `scripts/check-linux-layer-haiku.sh` checked the licences only of what the cores read; now also of the layer, "there is no screen" and the tests. A signal that ended the second program at the wrong moment looked like a test that had passed. And the tests of TTM went on after a failure with a pointer that was not there, which in R5 stops the computer instead of writing FAIL. **Tested:** a GPL header planted in the layer, in "there is no screen" and in a test stops the build each time. On a PC 53 calls that were made to fail each gave a line FAIL and no crash. The repair for the signal compiles; it has not been tried with a signal. The new tests and the shell have not run in R5.
- **A review of the shell** (29 Dec 2026): six faults, none of them seen happening. Four are in R5's own core as well; that repair is its own change (#6396, #6397). In the shell only: a job that hung after its context was destroyed took the file, and with it the next context, or left a file that could make no context any more until it was closed. And a program could open the card again while the core was still forgetting it; a failed open, and a child that uses a file of its parent, were not counted. That mattered for no core yet. `team_gone()` in `r5_core.h` now promises that the program has nothing and cannot come back before it returns. The rule who is app_server is in one place for both cores, `r5_share.h`. The README names the calls that answer differently and was wrong about one: a lost file does not always say so in `SYNCOBJ_WAIT_LIST`. **Tested:** on a PC. The comparison of the two cores has a case for each repair and gives equal answers. It has more random rounds now, and those found one fault more, in both cores: the number on the fence page stayed behind when a job ended in the queue. Our test had allowed that difference. The earlier state of this branch also failed in 15 of 301 random rounds. The cases we looked at were faults of the test: it stopped the ring or moved the clock at a moment when the two cores may differ, as the README says. With those repaired, 1,500 of 1,500 random rounds pass. Of 30 faults planted in the new code and in the old places it touches, 29 give a failure; without the last one a page is only given back a little later. The race between closing and opening shows in the test with threads, after we repaired that test: at first it looked at the wrong program and saw nothing. The shell has not run in R5.
- **The repaired tests in R5** (29 Dec 2026): the tests of the layer, built from commit `665caf6a9b`, passed in R5 in QEMU, on the image of `5c339769a7`: a pc without an IOMMU and a q35 with an AMD IOMMU that translates, three rounds each. The new parts for AMD's core ran too ("names for amdgpu"). What the layer holds was the same after every round, and no reader saw a wrong value. The kernel's heap after rounds 1, 2 and 3 was 72,384, 73,372 and 73,464 KiB on the pc, and 49,112, 52,524 and 49,704 KiB on the q35. **Not covered:** a signal that ends the second program, and the shell.
- **Intel's driver under the shell** (29 Dec 2026): Linux 7.3's `i915`, with its files unchanged, starts under R5's shell on a PC, on a made-up card with graphics version 9 (`scripts/linux-layer-test/intel_card.c`). `scripts/test-linux-i915.sh` runs it, once with a check of the memory and once with a check for threads that get in each other's way. Opening, buffers and their addresses, jobs and their fences, a job that hangs, and closing while a job runs all go through `i915`'s own code. **What `i915` cannot do is refused at once:** a part of a buffer, a second address for one buffer, and more than one piece of commands in a job get `B_NOT_SUPPORTED` in the call that asks for it, and the file still works. `r5_core.h` has two facts for that, `whole_buffers` and `max_ibs`. A job that hangs ends after 10 seconds, or after 3 when it lets no other job go first. **Known fault:** `i915` also counts the time that a job waits for the engine, so a job behind more than 10 seconds of other work is ended too, and its program is told that it was its own fault. Running it showed faults of the layer that our tests had missed: `kfree()` of an object of a cache, a bit that got lost when two threads set bits in one word, a folder in `/sys` that was missing so that `i915` gave its own object back twice, and timers that were read without their lock and without a mark. **Three more came out when many copies of the test ran at once.** What an interrupt handler asks for could begin before the handler was done, and the next event was lost then (seen in 2 of about 630 starts). A tasklet that was asked for while it was off never ran again after a reset, so closing the card waited for ever. And memory could be freed while the code that had just marked a fence was still using it: on Linux the holder of a spinlock, an interrupt handler, a tasklet and a timer count as RCU readers, and here they did not. One cause was in the made-up card itself: its copy engine never sent an interrupt. **Not tested:** R5's kernel, a real card, graphics versions 11 and 12, power, speed, and one card together with `intel_extreme`. It is not in an image, and R5's own Intel driver has not changed.
- **A review of the layer** (29 Dec 2026): fifteen faults, all read in the code; nobody has seen them happen. The layer: the event of an interrupt went away while another thread could still use it; `flush_delayed_work()` took work out of the queue that somebody else waited for; tables asked for memory with their lock, which a driver that gives memory back may need; pages waited for memory where the caller may not wait; registers that do not begin at a page stayed mapped; the pages of a scatter list ended with a crash after an IOMMU had joined entries; `FIELD_FIT()` accepted a number that is too large; `wait_event_interruptible_locked()` looked at its condition without the lock; `msleep_interruptible()` did not end at a signal; and a few small ones. 79 names that nobody used and that did nothing are gone. The shell and R5's own core: `VA_CLEAR` of a part of an area without contents did not give that part back (#6397). The new test found one more itself, a list link that was written in two steps. **Tested:** on a PC, 29 faults were put into the layer on purpose, and the tests find them all. Of 32 in the connection with `i915` they find 30; the other two change nothing on the made-up card. Several of the tests were made stricter for that. After the last repairs, twelve copies of the test with programs ran at once, three rounds each, without a fault. The layer, the shell, `i915` and `amdgpu` compile and link with Haiku's compiler. The changed layer has not run in R5.
- **The test tools, and all cards in the plan** (29 Dec 2026): a review of the tests found seven faults, all repaired; none was in code that R5 runs. **Mistake:** the first repair of the licence check was too strict. It refused `lx/atomic.h`, which has Haiku's line "Distributed under the terms of the MIT License.", and the build of the tests stopped there. The check now takes that line in the opening comment and nothing looser. **Planned (owner):** the goal is every AMD and Intel card, old and new. The design has two more steps, L6 for Intel with Linux's `xe` (#6398) and L7 for AMD with `radeon` (#6400), and a table of all families with what is missing for each. Both steps begin with finding out what is needed; nothing of them is built. **Tested on a PC:** the tests of the layer, of `i915` with its made-up card, and of the shell. Nothing ran in R5.
- **The largest files split** (29 Dec 2026): R5's own files in the layer and the shell that were about more than one subject are now a file per subject; the tables in both README files name them. Code was only moved. By a comparison of all lines before and after, what differs is the head of each new file and the names that two files now share, which are in private headers. What the compiler gets from `r5_linux.h` is the same as before. Whole on purpose, because each is about one thing: `r5_xarray.c`, `r5_work.c`, `r5_file.c`, `haiku/Mmap.cpp`, `Sync.cpp`, `Card.cpp`, `Buffers.cpp`, `r5_i915.c`, `r5_i915_no_screen.c`, `r5_linux.h` and `r5_memory.h`, all between 500 and 750 lines. **Tested on a PC:** the same tests as above.
- **The driver that loads Intel's core** (29 Dec 2026): `distro/graphics/gpu-driver/` builds the kernel add-on `intel_gpu`. It takes the drawing side of the card from `intel_extreme`, which keeps the screen and the interrupt (#6399), starts `i915` on the layer, and gives programs the same nodes as R5's own drawing side. Off, until the settings of `intel_extreme` say `gpu_maker_core true`. The messages of Linux's code come out only with `gpu_debug true`. While it runs the computer refuses to sleep. With it: a thread that is new to the layer when there is no memory gets `B_NO_MEMORY` instead of stopping the computer, and a card that cannot be used is refused by its number, before `i915` touches it. **Tested on a PC,** on the made-up card: `i915` under the shell, both refusals, and closing a file while there is no memory. The add-on itself is only compiled and linked against Haiku's kernel. **It has not run in R5's kernel or on a card.** What waits until after that is in #6402.
- **A driver that could not be loaded:** the first `intel_gpu` was linked against a kernel without `arch_vm_direct_map_set_pages()`, which `KERNEL_NEW` allows. R5 refused it ("wrong type"). `check-linux-layer-haiku.sh` no longer makes a driver or the tests for R5 that way. Linked against the kernel of this branch it loads in QEMU, finds no Intel card and says so, and the desktop comes up.
- **Intel's core draws the desktop on a real card** (29 Dec 2026): `intel_gpu` with `gpu_maker_core true` on the Intel test computer (Comet Lake, 8086:9b41), one start of about five and a half minutes, at the first try, with a normal shutdown. `i915` was up 5 ms after it got the card. The compositor and Skia ran on ANV, VulkanTeapot showed 1,399 frames a second in its title, and Zink started twice. The log has no hang, reset or panic. **Found, not repaired yet:** the driver does not pass on its limits for buffers, so the shell keeps those of AMD: 64 MB for one buffer, 512 buffers for one program and 1,024 in all. R5's own Intel driver has a quarter of the memory, 4,096 and 8,192. Six buffers were refused as too large or empty. They fit the block of 128,593,920 bytes that Skia asks for first (W51, boot i7); the log does not name the size. Drawing went on. The limit of 512 was not reached in this start, but R5's own driver did reach it once within two minutes, and then drawing failed. **Slow first pipelines:** the warm-up took 22.4 s and the slowest pipeline 18.2 s, all of it processor time and 19% of that in the kernel. R5's own driver took 28.6 s, and up to 10 s for one pipeline with 15 to 25% in the kernel. These may be different pipelines, so this does not say which driver is slower. **Not shown yet:** repair after a hang, app_server that starts again, the refusal to sleep, two programs kept apart, and the speed against R5's own driver.
- **Decided (owner, 29 Dec 2026):** after that start R5 goes on this way, for AMD too. On new AMD cards AMD's own driver will run the screen as well, behind R5's `R5Display.h` (`docs/design/GPU-LINUX-CORE.md`, section 6). The AMD computer that works today keeps `radeon_hd` as the default.

## 2026-12-29 - Tracker: design for a tidier window

- **What changed:** design only, no code. `docs/design/tracker-window-mockup/` has a page and pictures of the window today beside the new one: quiet headings, rows of 30 (18 and 24 as choices), the selection as a band, a Kind column, short dates, names cut at the end, a status line, and scroll bars that come only when needed. In R5, R5 Modern and Classic, light and dark, with glass and without a GPU. Its `README.md` has the owner's choices and the class each part is in.
- **Mistake:** the first pictures showed names with their extension. Tracker hides it by default.
- **Limits:** nothing is built or tested. Not found out yet: whether other programs count on the fixed place of Tracker's scroll bars.

## 2026-12-29 - Intel graphics: the screen can share the card with another drawing driver

- **Problem:** step L2b of `docs/design/GPU-LINUX-CORE.md` needs a second kernel driver on the Intel card. `intel_extreme` took the whole card when the screen opened and turned it off when it closed: a restart of app_server would have cleared the other driver's page table entries and its interrupt.
- **What changed:** the aperture, the registers and the interrupt have one counter, raised by the open screen and by the new private module `drivers/bin/intel_extreme/share/v1`. The one interrupt handler passes the GT bits on to a hook, also from Gen 11 on. The master interrupt then stays off until the other driver calls `interrupt_done()`. With the card taken, the screen opens without the old ring. `docs/GRAPHICS.md`, "Sharing an Intel card", has the rules and the refusals.
- **Also changed for the screen alone:** from Gen 11 on `GU_MISC` stays masked; Haiku switched on an event there that nothing cleared. So does pipe D on Gen 12. On Gen 8 and 9 the interrupts of the drawing engines are masked when the screen opens; one that the firmware left on would have come back without end. An interrupt that cannot be installed gives its MSI back. The blank semaphore is deleted at the last close, and the driver frees the PCI record of each card when it unloads. The clock gating is now set before the ring memory is reserved, not after.
- **After review:** `acquire()` masks and clears the GT interrupts before the handler is on. A shared interrupt line is passed on while the master is held. `intel_gart` refuses a second aperture; a driver file replaced while the card was taken would have written over the page table. A module put away without `release()` loses its hook and keeps the card until a restart. The longest time the interrupt was held is logged. Two older Haiku faults: freeing aperture memory that begins in the reserved part also cleared the page table entries of what lies after it, and `find_cards()` lost a PCI record when memory ran out.
- **Limits:** nothing uses the module yet. Ice Lake, Cherryview, and chips outside graphics versions 8 to 12.0 are refused. The module does not read `gpu false`; the driver that calls it must.
- **Tested:** `scripts/test-intel-share.cpp` on a PC, with the driver's own sources on a model of the card: every order of six steps, several threads, a hook taken away while it runs, an `interrupt_done()` from a thread, early, twice or never, each refusal, a start that fails halfway. It also has what the firmware may leave on, a line without MSI that another device shares, and a module put away without `release()`. `scripts/test-intel-gart.cpp` runs `agp_gart` and `intel_gart` on a page table in memory. Faults put in on purpose, 36 in the first version and 27 for the review below, were all caught. An image with it starts in QEMU, which has no Intel card, so the changed code did not run there. Not run on an Intel card.

## 2026-12-29 - Graphics: small faults in the GPU calls for fences and sync objects (#6396)

**Problem.** A review of the shell of the GPU Driver Kit (#6374) found three faults that R5's own GPU core has too. The repair came to a fourth. A second review found the one of `VA_CLEAR`. All were read in the code; nobody has seen them happen.

**What changed.**

- `SYNCOBJ_FENCE` with GET answers 0, "signalled now", for a job that is done and that the retire thread has not taken off the list yet. It answered `B_BAD_VALUE`, which `r5_gpu.h` keeps for a point that nobody submitted, so exporting a sync file could fail now and then.
- The fence page of a program stays while the program lives. Its entry and its pages went when its last file closed, and the old mapping stayed in the program, so a program that opened the card often used more memory each time. When the table (32 programs) is full, the entry of a program without an open file still goes.
- A job has 16 places for sync objects instead of 8: 8 for those of its submit and 8 for those that join it later. A place whose object is gone is used again. Objects of other files never get the last four.
- A job that fails in the queue after the last context of its file was destroyed no longer loses the file. Before, a new context on that file was lost for a job of the old one, and without a new context the file could not make one any more until it was closed. The number on the fence page up to which all jobs are done now counts a job that ended in the queue.
- `CS_SUBMIT` can wait for a place for its job. When another thread destroys the context during that wait, the call now answers `B_BAD_VALUE`, also when a new context came in its place. The job went in the queue without a context, and if it failed there, the file could not be used again until it was closed.
- After `exec()` the new program gets fence pages of its own, unless a file from before is still open. A child of the old program can still read the old pages. The number that tells one file on a page from the next (`generation`) now counts for all programs together, so an old file cannot pass for a new one when a program gets other pages.
- The path of app_server is now compared in one place, `r5_share_app_server_path()` in `r5_share.h`. The rule is the same.
- `VA_CLEAR` of a part of an area without contents (`VA_PRT`) gives that part back. The page tables were emptied, but the area stayed in the list as a whole, so a new `VA_MAP` there was refused as an overlap. Clearing the middle of an area needs one more of the 32 places in that list; without one the call answers `B_NO_MEMORY` and changes nothing. All programs share those 32 places, so a `VA_CLEAR` that always worked can now be refused when they are full.

**Limits.** The GPU interface did not change. After a reset of the GPU every file with a context is still lost, also when the job was of an older context. In a file with two contexts the GPU core does not know which one a job belongs to, so a job that fails in the queue still loses that file while the other context is there.

**Tested.** On a PC only: `scripts/test-r5-rings.cpp`, `test-r5-sched.cpp` and `test-r5-share.cpp` have a case for each, and the faults planted in the new code are all found: twelve at first, and ten for what a second review of this change found. The case for `VA_CLEAR` fails with the code of before. The core and the two drivers compile with R5's compiler. An image with the first three commits starts in QEMU, which has no such card, so this code did not run there. Not on a graphics card.

## 2026-12-29 - Kernel: the processor's clock speed is known on more processors

- **Problem:** the kernel can take the speed of the time stamp counter from an MSR (AMD families 0x17 and 0x19) or from CPUID leaf 0x15 (Intel) instead of measuring it. The first way did not set `gCPUClockSpeed` at all, the second only when leaf 0x16 exists, and then to the base frequency. `get_cpu_info()` and `get_cpu_topology_info()` then give 0 as the clock speed, and the deadline timer of the APIC is not used, or counts with the base frequency.
- **What changed:** both ways in `arch_timer.cpp` set `gCPUClockSpeed` to the speed of the counter that they found.
- **Found by** an independent review of the GPU Driver Kit (#6374), which reads the same variable.
- **Tested:** the kernel compiles, and an image with it started in QEMU: desktop, network, the right clock speed. QEMU does not take these two ways, and the logs that we have of real computers show a measured speed, so the repair has not been seen at work.

## 2026-12-29 - Tests: a start in QEMU that stands still says what it waits for (#5986)

- **Problem:** on 29 Dec 2026 a guest stood still on the boot screen, the second time after 25 Dec (#5986). Both times nothing was recorded, so the cause is not known.
- **What changed:** when no session comes up, `scripts/qemu-stability-tests.py` stops the kernel in the kernel debugger and writes the threads, and the stacks of app_server, launch_daemon, the registrar, Login and FirstBootPrompt, to `kdl-no-session.log`. `STAB_SESSION` sets how long it waits (400 s, as before). The debugger code comes from `scripts/bfs-phase0-test.py` and is now in `scripts/r5_kdl.py`, for both.
- **Limits:** this does not repair the hang. `scripts/writan-hostile-qemu.py` keeps its own shorter version.
- **Tested:** QEMU, pc machine, with `STAB_SESSION=9`, so that the limit came during a normal start: the log has 20 threads with their stacks and function names. `scripts/bfs-phase0-test.py` was only compiled.

## 2026-12-28 - Libraries: a file can be saved on a disk without attributes (#6390)

**Problem.** Writan could not save a document on a USB stick with FAT: "General system error", and no file.

**Cause.** `r5_admin_replace_file()` in libr5admin sets the file type (`BEOS:TYPE`) on the new file before it gets its name, and counted a failure as a failed save. FAT, exFAT, NTFS and ext2 have no call to write an attribute. It also returned the -1 of `fs_write_attr()` as the error. On NTFS the step before it fails too: that driver shows every file as 0666 and refuses to change a mode, so `r5_replace_file()` without a type could not save there either.

**What changed.**

- A type that cannot be stored no longer stops the save, here and in `r5_admin_replace_home_file()`.
- A mode that cannot be stored no longer stops it when the file belongs to the caller and everyone may read it (0644, what `r5_replace_file()` uses). A private file, or one for a named owner, is still refused on such a disk.
- Device Manager calls `r5_replace_file_typed()` again for an exported report; #6389 had worked around this.
- What's new has a section, build 10126.

**Limits.** On NTFS the saved file is readable and writable for everyone, as every file there.

**Tested.** In QEMU, with the new library beside a build of 28 December. Before: Writan and Device Manager both failed on a FAT stick. After: Writan saved a document on FAT, saved it again over the first, and saved it on NTFS; the files unpack without errors and no temporary file stays behind. Device Manager exported to FAT and to the home folder, where the file has the type `text/plain`. Not tested: exFAT, ext2, a whole image with this change, and a real stick.

## 2026-12-28 - Device Manager: the Properties window is whole again (#6387)

**Problem.** Properties of a device with lines in the system log was cut off at the right. "Turn off driver" on the Driver tab, the scroll bars on Details and Events and the arrow of the Property menu fell outside the window. A review with the new interface skill found this and the points below.

**Cause.** The text on Events does not wrap, and a `BTextView` without word wrap asks for the width of its longest line as its smallest width. The scroll view and the tab view pass that on, and a tab view gives all tabs one width. The explicit smallest size of the tab view then hid that from the window, so the tabs were wider than the window.

**What changed.**

- The scroll view on Events has a smallest size of its own. The tab view asks its tabs what they need before it gets its smallest size, so a long text in another language makes the window wider instead of cutting it off.
- Properties and Turned-off drivers can be made wider. A lone line of text above the list kept them as narrow as that line; Turned-off drivers opened about 240 wide instead of 460.
- The main window keeps a usable list at its smallest size. `SetSizeLimits()` did not last, because the window takes its limits from the views at every layout.
- Return on the question about turning a driver off now answers Cancel. The main window goes on with its work while the question is open.
- "No drivers are turned off." can no longer be selected.
- The list has the focus when the main window or Turned-off drivers opens. Tab reaches the texts on General and Events.
- Command+C copies from the view with the focus. It always took the value chosen on Details.
- The list stays where it is when a device comes or goes.
- A thread reads the driver file, its package and up to 2 MB of the log. The main window did that before Properties opened.
- The icons follow the font size and the scale of the desktop, and the arrow on "Scan for hardware changes" follows the colors.
- Command+Q in every window saves the place of the main window. Windows open inside the screen.
- The settings and an exported report are written beside the old file first (`r5_replace_file()`).
- Properties has "Close" instead of "OK", and About names the R5 Operating System Contributors.

**Limits.** Toolbar buttons as in Sendan, right-aligned labels, the badges in the list and the message after turning a driver off are design questions and stay as they were. The devices are still read in the main window's thread.

**Tested.** In QEMU on a build of this change, 1280 by 800, in English, themes R5 light and R5 Modern dark:

- All four tabs of the network card, at the first size and wider.
- Tab to Events, then select all and copy while a value was selected on Details: the log lines were on the clipboard.
- The question answered with Return, then with Turn off. The driver was listed under Turned-off drivers and was turned on again there. The empty list could not be selected.
- The smallest size of the main window. A long list, scrolled, kept its place after a scan and while a USB keyboard was plugged in and out.
- From font size 12 to 14 with both windows open, and Properties opened with the main window in the lower right corner.
- Command+Q in Properties: the next start had the same size and view.
- Export of the full details to a USB stick with FAT and to the home folder, where the file has the type `text/plain`. An earlier build of this change failed on the stick, because it set the type before the file had its name and FAT has no attributes; an independent review found that.

Not tested: other languages, another scale of the desktop, a restart with the driver off, a device tree that cannot be read, and a real computer.

## 2026-12-28 - Input: a touchpad scrolls and taps without a settings file (#5266)

**Problem.** Two fingers did not scroll on a laptop with an I2C touchpad (06cb:cd8c). Nothing was wrong with the touchpad: its log shows two fingers told and two used, twenty times, and input_server never began to scroll.

**Cause.** `BMessage::FindBool()` and its kin first clear the value and then look for the field. `MouseDevice::_UpdateTouchpadSettings()` starts with the defaults and calls them for each field, as Haiku does. Somebody who never changed a touchpad setting has no file, so the message is empty (since #5194) and every setting became 0 or false: no scrolling, and a tap sensitivity of 0, which means no tapping. This holds for every touchpad, not only this one. Changing anything on the Touchpad page wrote a file with all fields, which hid it.

**What changed.** Both readers of the settings now use `GetBool()`, `GetInt16()` and so on, with the default as the answer for a missing field: the mouse add-on of input_server, and the Touchpad page in Settings, which had the same fault for a file without all fields.

**The log.** The i2c_hid driver logs a change in the number of fingers, at most 60 lines: how many the touchpad told about and how many it trusts to be fingers. input_server logs the first 40 gestures: a pinch, or how many steps were scrolled.

**Tested.** In QEMU with a made-up touchpad, a small kernel driver that sends the same reports over and over: one finger moves, two fingers sweep, one finger taps. Before the fix (build of the stick) one finger moved the pointer and input_server logged no gesture. With the fix it logs `scrolled 11 steps` for each sweep, a long text in Terminal moves 33 lines, and a tap opens the Deskbar menu and brings a window to the front, all without a settings file. The Touchpad page was compiled and not opened. Not run on the laptop with the fix yet.

## 2026-12-28 - Kernel: waiting for a file while its disk is forced off

**Problem ([#6341](https://github.com/r5-operating-system/r5os/issues/6341)).** `select_fd()` releases the lock of the I/O context while it calls the select hook of the file. A forced unmount in that moment disconnects the descriptor and takes its list of waiting programs away. The new one was added to the list after that, and removing it later could use the hooks of the file after they were gone. Haiku has the same fault.

**What changed.** After it has the lock again, `select_fd()` also looks whether the descriptor was disconnected. If so it does what it does for a file that was closed in between: it undoes the select and returns `B_FILE_ERROR`.

**A file that programs share.** After a `fork()` or a `dup()` one descriptor is in more than one slot, and each slot has its own list of waiting programs. A forced unmount only did the first slot it found; the others were passed over because the descriptor was marked as disconnected by then. Those programs were never told. `disconnect_shared_fd()` now does every slot of every team, before the descriptor loses its hooks.

**Closed once.** An independent review of this change found that a forced unmount could now be the last one that has such a descriptor, after every program closed it. `put_fd()` then called the close hook a second time. The open count now decides who closes: `put_fd()` claims it with a compare and swap, and `close_fd()` first gives up its open and only then uses the file. The flags are changed atomically, so `F_SETFL` in one team cannot erase that another team's unmount disconnected the descriptor.

**Two more in the same code.** `fcntl(F_DUPFD)` took the lock of the I/O context after it had the descriptor. When another thread closed the file in between, the new slot had a closed file, and closing that called the hook again; it now looks again in the lock. `dup_foreign_fd()` gave its own reference to the new slot, so for a moment there were more opens than references; the slot now gets its own. A second independent review found four more, two of them in this change:

- The search of a forced unmount went on from the slot where it stopped, after it had unlocked the table. A `dup2()` can move a file to a lower slot in that moment, and the unmount then waited until the program closed it. It now starts again at the first slot, and looks again each time it has waited.
- `deselect_fd()` did nothing for a disconnected descriptor. An event queue then freed an entry that was still on the list of a second program that shares the file. It now always leaves the list. Haiku has this fault too.
- A `put_fd()` that read the mode just before the unmount changed it did not close the descriptor, and nobody else did. The next search does that now.
- `put_fd()` read its two counters one after the other, so a `dup()` in between could make it close too early. It now reads the first one again.

**Tested.** The new test `shared_fd_unmount_test` in QEMU on test build 124, on small BFS disks that are unmounted by force. Three runs where programs wait for a file with `poll()` and `wait_for_objects()`, five where the unmount can be the last one that has the file, and twenty where programs copy, move and queue their files meanwhile. All 28 passed and the kernel log has no panic. The version before the second review also passed them, so the test does not show those four faults; they were found and checked by reading. The reviewer read the last version of the kernel code and found nothing new. Nobody has seen the crash of #6341. Not tested on real hardware.

## 2026-12-28 - Appsolutely - the button stays whole while an app installs (#6379)

**Problem.** While an app installed from the list with screenshots, the screenshots covered the left end of its button, which then read "nstalling…". The owner saw it on a real computer.

**Cause.** The button's column was always 90 wide. The button is as wide as its label: "Get" and "Open" fit in 90, "Installing…" does not. The tables (a category, Installed, Updates, "Now also from R5" and the versions of an app) had a fixed width too.

**What changed.**

- `AppListView::ActionsWidth()` gives the width of that column for the rows, the titles above them and the room for the text. It is as wide as the widest label the button can have in the current language and font, "Waiting…", "Installing…", "Updating…" and "Removing…" included, and never less than the old fixed width. It is worked out once, before there are rows, so nothing moves when an install starts.
- The four labels are in one place, `StoreCatalog::BusyText()`.
- In Installed, the version in "Update to …" gets as much room as the Version column has. A longer one ends in "…" there too, where it could run over the date before.

**Limits.** Some of the tables' button columns can be a little wider than before, and their name column narrower. Appsolutely has no translations in this repository yet, so it is in English in every language. The versions of an app do not show that an install runs; that is as it was.

**Tested.** In QEMU on test build 122, theme R5, 1280 by 800, in English: installs from the search list and from a category, an update from Updates and one from Installed. The labels were whole and the screenshots stayed clear of the button, also with the smallest window. Not seen: "Waiting…" and "Removing…", the versions of an app, "Now also from R5", R5 Modern, and a real computer.

## 2026-12-28 - Timers - setting the clock no longer hangs the system (#6351, #6364, #6365)

**Problem ([#6351](https://github.com/r5-operating-system/r5os/issues/6351)).** When the clock was set while a timer with an absolute time on that clock was set or went off on another processor, the two could wait for each other for ever, with interrupts off. Haiku has the same fault.

**Seen.** The new test `timer_clock_test` sets the clock all the time while four threads set such timers. On test image b117 the kernel stopped within half a minute: `acquire_spinlock(): Failed to acquire spinlock`, in `RealTimeUserTimer::TimeWarped()`.

**What changed.** Setting the clock holds the list of these timers and then needs each timer. A timer that was set or went off had itself, and then needed the list. Now:

- `TimeWarped()` does not wait for a timer that is in use. The list is given free, and the walk starts again; what was done already is left alone.
- A timer that goes off no longer needs the list. It stays in it until it is set again, cancelled or deleted. This is needed as well, because `cancel_timer()` waits for whatever timer goes off on the other processor.

- `Schedule()` takes the lock of the list before it reads the clock. A timer that was set at the moment that the clock changed could keep the old time. The review found that.

**A second fault ([#6364](https://github.com/r5-operating-system/r5os/issues/6364)).** With that repair the same test stopped image b118 again, now in `PendingSignals::AddSignal()`. The signal of a timer could be in the queue twice, and then the list has no end. `TeamSignalEvent::DoDPC()` and `ThreadSignalEvent::DoDPC()` looked whether the signal was in the queue after they had given the lock free. A thread that had just taken it out was not ready with it yet, but it was marked as unused, and could be queued again. They look before the lock is free now. Haiku has this fault too.

**A third fault ([#6365](https://github.com/r5-operating-system/r5os/issues/6365)).** Found by the review, by reading. A timer that repeats adds itself again while it goes off. When another processor cancelled it at that moment, `cancel_timer()` only waited and left it in the list. After that it was added to a second list, or freed. It is taken out of the list now, before and after the wait. Haiku has this fault too.

**Tested.** `timer_clock_test` in QEMU with four processors, on test images. It stopped the kernel on b117 and, with only the first repair, on b118. With all repairs it passed four times on b119 and four times on b120, with about 950 to 1600 clock changes and 200000 to 260000 timers in each run. The third fault was only found by reading. Not tested on real hardware or with one processor.

## 2026-12-28 - Apps - a window does not start above the screen (#6370)

- **Problem:** StyledEdit opened its first window with the top of the tab above the edge of the screen. The place comes from Haiku (y 26), where the tab is lower. The tab of the theme R5 is 32 pixels high. GLTeapot (y 25) and FontDemo (y 30) did the same.
- **What changed:** the three call `BWindow::MoveOnScreen()` before they show the window, as CharacterMap, ActivityMonitor and Terminal do. It asks for the size of the tab, so it is right in every theme. In StyledEdit this also counts for the place that a document remembers.
- **Where:** `StyledEditWindow.cpp`, and copies of Haiku's `glteapot/TeapotApp.cpp` and `fontdemo/FontDemo.cpp`, in `distro/rest/src/apps`.
- **Tested:** in QEMU on build 120, theme R5: the three windows start at y 32, with the whole tab on the screen. Not tested with another theme, or with a document that remembers its place.

## 2026-12-28 - Haiku - the fixes of December, up to the 27th

**What changed.** The `haiku/` tree goes from hrev60600 (`91410713bc3`) to Haiku's master of 27 December (`02bdb0f45ae`), 350 commits. Every fix that touches a file R5 keeps a copy of is ported into that copy by hand; without that it would never reach R5. That is 195 files in `distro/`. The list of what Haiku fixed is in #6325.

- **File systems:** BFS checks that an inode is the one that was asked for, keeps a tree node while a folder is read, and can move more than one small attribute out of the way. packagefs removes all nodes of a package that failed to load. The FUSE server (SMB, sshfs) uses plain read/write locks and gives a file system its own open handle back.
- **Kernel:** fixes in the page writer, the block cache, user timers, signals, the scheduler, file descriptors and forced unmounts.
- **Drivers:** xHCI, UHCI, USB disks, NVMe, SCSI, HD Audio, ACPI and the network drivers.
- **Network:** an interface or a tunnel is taken down in the right order, and socket calls check their addresses.
- **Kits, servers and applications:** see the pull request.

**Where R5 keeps its own code.** Wi-Fi (`openbsd_wlan`, `iaxwifi200`), I2C HID and the GPIO module: Haiku now has its own versions, and choosing between them needs hardware (#6328). Haiku's four GPIO drivers are not in the image. R5 also keeps its rights on `/dev`, its rwlock, its `O_APPEND` and disk check in BFS, and refusing `O_TRUNC` on a read-only FAT file. Files on a share do not go through the file cache, which Haiku turned on again: saving over a file would have left it empty.

**Faults in Haiku's new code that R5 repairs.** Three reviews of the merge found them. Haiku still has them on 27 December.

- **Threads:** a thread that was never resumed has a new state, which signals did not know. A program with such a thread could not exit, and `kill_thread()` did nothing. It counts as suspended again, also in what `get_thread_info()` tells.
- **Event queues:** closing a queue freed its valid events twice, and an object that went away at the wrong moment led to a NULL pointer, or to a one-shot event that was removed twice.
- **Swap:** a page that was moved or taken away while it was written led to a NULL pointer, and the size of the swap space went wrong. A failed reservation leaked memory.
- **Page faults:** the last reference to a cache was given up before its page was looked up again.
- **Memory that is split while it is swapped** (#6343, #6347): `munmap()` of a piece in the middle moves the pages behind it to a new cache. The page writer told the old cache when it was done, so a program could wait for ever, and nothing kept the new cache while the disk still used the page. The new cache now stays until the write is over, and the page writer goes to the cache where the page is (`VMMovedPage`). Pages that are being read back are waited for before the split. Without that, a program could get a segmentation fault on memory that it has.
- **runtime_loader:** a loop over the symbol table did not end when all buckets were empty.
- **Timers:** `alarm(0)` said that a second was left after the alarm had gone off.
- **First start:** when one package failed, the start counted as complete and the package was not tried again. The other packages are done now, and the next start tries it again.
- **`BBufferIO::SetSize()`** could write past the end of the buffer, **`BNetBuffer::AppendMessage()`** always failed, **`BMimeType::SetTo()`** kept an old error, and **`BFont::GetStringWidths()`** used a value that was never set when the link to the app_server was broken.
- **E-mail settings** had a German label in every language, and **PowerStatus** showed the current rate in mWh instead of mW.

Haiku lets only uid 0 change the scheduler mode. R5 does not take that, because nobody at the desktop has uid 0 and ProcessController offers it.

**Compatibility.** Haiku removed the copy constructors of `BSocket`, `BDatagramSocket`, `BSecureSocket` and `BProxySecureSocket`, and R5 follows. A program that copies such an object no longer compiles, and an old binary that does it does not start. Keep a pointer to the socket instead. Nothing in the image was found to use them.

**Mistakes on the way.** The automatic merge gave no conflict in several files and was still wrong: a block marked as read twice, a cache made twice, clean-up code that could never run, a UHCI call done twice. They were found by reading the whole difference.

**Tested.** GitHub compiles it, and the BFS, ext2, FAT and NTFS host tests pass. `scripts/test-kits-merge.sh` tests `BBufferIO`, `BNetBuffer` and `BMimeType`. `scripts/haiku-merge-guest.sh` tests the threads, event queues, timers and splitting of swapped memory in QEMU.

In QEMU, on build 117 (`main` with this and #6332), two processors, no GPU:

- `scripts/haiku-merge-guest.sh`: the threads, event queues and timers pass. In the swap part all 13621 pieces were cut out of memory that was being swapped, with 0 failures. Build 115, without these changes, passes the swap part too. So it does not show #6343 or #6347; those faults and their repair were only read in the code.
- 6000 files made, half of them deleted and 1000 renamed, an attribute of 300 KB, `mimeset` on three file types, and `checkfs -c` on the running boot volume without errors.
- A USB mouse and keyboard plugged in and out, HTTP and ping over virtio-net, NVMe with injected errors, and a disk that was forced off while programs waited for it.

The swap part of the test first seemed to hang. That was the test: it counted the cached pages as free twice and asked for all memory and all swap space. It now asks for 64 MB more than is free and has a time limit.

**Not tested.** Real hardware, one processor, a USB disk, sleep, a VPN tunnel and SMB. A lock order in `UserTimer.cpp` can still stop the system (#6351): a test stops build 117 in `TimeWarped()`. The repair is separate.

**Later on 28 December.** Haiku's new size check in `AVCodecDecoder` stops a film whose picture size changes. Git merged it without a conflict. R5 scales such a picture, so the check is left out. On build 120, with the newest `main`, `scripts/haiku-merge-guest.sh` passes again: 11762 of 13633 pieces were cut out before the time was up, with 0 failures.

## 2026-12-28 - Launch daemon - a launch event reaches its jobs after its program restarts (#5873)

**Problem ([#5873](https://github.com/r5-operating-system/r5os/issues/5873)).** When a program that registered a launch event stopped and registered it again, the jobs that wait for the event no longer got it. Haiku has the same fault. Found by reading the code.

**Cause.** `ExternalEvent::Resolve()` answers only the first time, and nothing made the event free again when its source was removed.

**What changed.** Removing a source frees the events that were linked to it, so the next registration finds them. A sticky event that already started its jobs does not start them again: `initial_volumes_mounted` is one, and the jobs of a session must not run twice when the mount server restarts. After the event is reset it works again. The other half of the issue, an event that stayed in the list of its source, was repaired with [#5874](https://github.com/r5-operating-system/r5os/pull/5874).

**A job that waited for ever ([#5844](https://github.com/r5-operating-system/r5os/issues/5844)).** A job that requires a job that is turned off was ignored, or waited for ever, depending on which of the two names comes first in the alphabet. `LaunchDaemon::_InitJobs()` now removes the jobs that are turned off before it looks at the others, so such a job is always ignored.

**Tested.** In QEMU, test image b117, with a test program and test jobs. A job on a plain event runs both times, also after the program went away and came back. A job on a sticky event runs once, and again after the event was reset. A job that requires a job that is turned off is ignored, with both orders of the names; a job that requires an ordinary one runs. The desktop starts as before. Build 115 lost the event.

## 2026-12-28 - Policy check - Haiku's own commits and lines pass in an upstream merge (#6329)

**Problem.** #6329 brings in Haiku's fixes of December, and the policy check refused it on things that are Haiku's: 30 commit subjects of more than 72 characters, and six lines in three files. Those lines are in Haiku's new files word for word. The check did not find them, because it compares a copy in `distro/` with one `haiku/` file, and these copies are too different from it or have more than one file of that name.

**What changed (owner's OK, 28 Dec 2026).** Only with the label `upstream-merge`: `subject-length` skips a commit of Haiku's own history, which is a commit whose tree has no `distro/`. `spdx-snippet` passes a line that the same pull request adds to a `haiku/` file with the same name. R5's own commits and lines are checked as before, also in such a pull request.

**Tested.** `scripts/test-check-pr-policy.py` has five new tests: each of the two passes with the label, fails without it, and still fails for something of R5's own. On #6329 the 30 subjects and the six lines pass. What is left there is one subject of R5's own that is too long.

## 2026-12-28 - Media: video on the graphics card, step A5 (off by default)

The FFmpeg add-on can let the graphics card decode H.264, H.265, VP9 and AV1 through FFmpeg's Vulkan decoder (`docs/design/VIDEO-DECODE.md`, step A5). It is off. The file `Media/video_decoding` in the person's settings folder turns it on, with `hardware true`; `docs/FFMPEG.md` has the test settings. No R5 driver offers video decoding yet, so on a computer it changes nothing today.

- **One Vulkan device per program**, made for the first video that could use it and gone with the last one. The picture is copied to memory of the processor and converted as before, so applications see no difference.
- **When the card fails**, the software codec gets the packets since the last key frame again and leaves out the pictures that the application already has. At most 64 MiB or 2048 packets are kept. With more than that, the picture stays until the next key frame.
- **A new size halfway (#6307).** The application made its bitmap for the first size. With a larger picture Haiku's code copied more into that bitmap than fits: the test with the old decoder writes 240 KiB into a buffer of 60 KiB. A damaged or hostile file could use that. Later pictures are now made to fit, with black at two sides when the shape differs.
- **Interlaced video.** The deinterlace filter gives nothing for the first picture, and its result was not looked at. The picture is now shown as it is.
- **Tested on the host** with FFmpeg 6.1.5 and 8.1.4, address and undefined behaviour sanitizers on. H.264, H.265 and VP9 files of 1080p, made videos and seeks give the same pictures and times as the processor alone, with a failure at the first, a middle and the last picture. The set of 25 damaged files passes: the same pictures with one thread for the three with wrong bits. With eight threads FFmpeg's own repair of a damaged part differs from run to run. FFV1 through Vulkan on Lavapipe, with 8.1.4, gives the same pictures as the processor, also after a failure and a seek.
- **A second track in the same decoder** starts without the packets that were kept of the first one. The first version of this change did not do that, and could show pictures of the first track. Chunks that come one by one (`BMediaBufferDecoder`) go on after an end, also after the card has failed. Both have a test that fails without the repair.
- **Tested in R5** (images b118 and b119, QEMU, no graphics card; those images also had the changes of #6306 and #6359, and MediaPlayer's part of step A7). MediaPlayer plays H.264, H.265 10-bit and VP9 files to the last picture, and seeks. Files that change size halfway and damaged files play, and the window keeps its size. With the pretended failure of the card the syslog says "the processor goes on after 50 pictures" and the film goes on. One H.264 file that was made by hand gave 15 to 17 of its 30 pictures, and films gave 120 of 120. Every IDR picture in that file has the same `idr_pic_id`, which may be the reason; that is not proven.
- **Not tested:** a video engine, and FFV1 through Vulkan in R5. The add-on compiles and links with the R5 cross compiler against both FFmpegs.
- **Found on the way:** FFmpeg 8.1.4 decodes FFV1 with its Golomb coder wrongly through Vulkan on Lavapipe, also without the add-on. FFV1 is only used with a test setting.

## 2026-12-28 - Website pictures: more Settings pages, and no computer's name

**Problem.** Information showed the processor of the computer that made the pictures. The picture of Network showed Home, because that page is called `connections` now. Sound, Keyboard, Mouse and Keyboard shortcuts were not in the set. Two files got half a name (`aomi-ligh.png`): the script read a line that the guest was still writing.

**What changed.** `scripts/qemu-screenshots.py` starts QEMU with the processor name "Virtual processor", opens Network by its new id, and makes the four extra pages. It and the five other test scripts with the same loop (`qemu-admin-prompt`, `qemu-deskbar-styles`, `qemu-mount-owner`, `qemu-notifications`, `qemu-theming`) read whole lines only.

**Limits.** The page Touch screen is only there when a touch screen is, so it is not in the set.

**Tested.** The whole set on build 115: 83 pictures, no window warnings. With the reading of whole lines, on image b119, the same set without the installer and recovery: 78 pictures, all with their full name, no window warnings, and I looked at them. The five other test scripts were not run again.

## 2026-12-28 - Drawing - a clipping region is kept in a recorded picture (#5950)

**Problem ([#5950](https://github.com/r5-operating-system/r5os/issues/5950)).** A region that a program sets with `BView::ConstrainClippingRegion()` while it records a `BPicture` did not get into the picture. When the picture was played, nothing was clipped. Haiku has the same fault.

**Cause.** `libbe` sends whether there is a region, and then the region. `ServerWindow::_DispatchPictureMessage()` read a number of rectangles first, so the rest of the message no longer lined up.

**What changed.** It reads the message as the code for drawing on the screen does. When a picture is played, an empty region means that nothing may be drawn; it counted as no region (`CanvasCallbacks::SetClippingRects()`). The protocol, `libbe` and the format of a picture stay the same.

**Tested.** In QEMU, without a GPU: a small program draws the same thing straight and through a picture, and compares every pixel. A region, an empty region, no region, a region that is cleared again and one inside `PushState()`, each also at another place. On image b117, without the change, six of the ten are different. On b118 all are the same. `r5-draw-compare` prints 460 of 508 ok, the number it had before.

## 2026-12-28 - Graphics Kit: `BVulkanView` and `BGPUDevice` (#6265)

- **Problem:** WavePebble 3D, Doubles (with Memory and Sudoku) and VulkanTeapot each have their own code to find a GPU, make a device and a swapchain, follow the size of the window and stop. None of them goes on after a lost device. A video player needs one device for the decoder and the window (`docs/design/VIDEO-DECODE.md`).
- **What changed:** The new library `libr5graphics.so` (MIT, both images) has `BGPUDevice`, the program's shared Vulkan device, and `BVulkanView`, a view with its own drawing thread. A lost device gives a new one, three lost ones in ten seconds give Lavapipe. `VulkanTeapot --window` draws with it and prints the same lines as before. Design: `docs/design/GRAPHICS-KIT.md`; calls: `docs/LIBR5.md`, "Graphics Kit"; R5Book: `graphics-kit.html`.
- **Limits:** The `vulkanteapot` package is not rebuilt, so the installed VulkanTeapot is still the old one until `scripts/build-vkcube.sh` has run. On the copy path the driver can skip a frame when the window is busy, and a program that draws once can miss it (#6316). The other programs move to the kit later.
- **Tested:** `scripts/test-vulkan-view.sh` runs the real library on Lavapipe on a Linux host, with stand-ins for `libbe` and the R5 surface: frames, a new size, hidden and minimised, present modes, several views, lost devices (also when only a hook of one view sees it), a GPU that cannot present, no Vulkan, errors, semaphores, queues, and 140 windows that close at any moment. VulkanTeapot goes on when the device is lost in any of the Vulkan calls it makes. It passes with ASan and UBSan, and with TSan (without what TSan reports inside Lavapipe, which is not built for it). The library and VulkanTeapot compile for R5. In R5 (images b118 and b119, QEMU, no graphics card): the library is in the image, and the rebuilt `VulkanTeapot --window` draws on Lavapipe at 74 pictures a second for 25 seconds, says that no device was lost, and ends. Zoom, hide, show and close while it draws work, and the picture has the new size at once. Those images also had the changes of #6339 and #6359. Not tested: a real graphics card, `gpu_present false` on a stick, and the minimum image.

## 2026-12-28 - BFS - an index keeps the value that an attribute has (#6360)

**Problem ([#6360](https://github.com/r5-operating-system/r5os/issues/6360)).** Found by the review of #6340. An index could have another value than the attribute itself, and stay that way:

- A write changed the data of an attribute that has a file of its own, and then the index refused the new value, for example without memory. BFS takes the transaction back, but the data is not in it. The new data stayed, and the index had the old value.
- On a volume of an older build, a write behind the start of an attribute did not change the index. `checkfs` saw that and called it valid, and a later write added a second entry for the same file.
- A number that was made longer lost its entry in the index with the next small change.

**What changed.**

- `Inode::WriteAttribute()` puts the first bytes back when the write ends with an error. The attribute is locked for the transaction after the index now, not before it.
- `checkfs` compares every entry of an attribute's index with the attribute. With repair it puts the right value in the place of the old one, both in one transaction, after the block bitmap is right. It says how many it found. At most 4096 for each index in one run; it says when there are more.
- An attribute that is not in the index at all is still no damage: an index only gets what is written after it was made.
- A longer number stays in the index with its first bytes, which is what `checkfs` and the resize expect.

**Limits.** The bytes behind the first 255 are not put back after an error. Neither is anything when the journal cannot write the whole change to the disk. When the disk fails, putting back can fail too; the syslog says so then. `checkfs` repairs the index in those cases.

**Tested.** On the build computer: "an index refuses the new value of an attribute", "checkfs replaces an old value in an index" and a longer number in "searches after a part of an attribute was written". The first and the last fail without the repair. An independent review found that `checkfs -c`, which may only look, put new values in the index as well; it no longer does, and the test looks twice before it repairs. In QEMU on image b119, a write halfway into an attribute is found by its new value, and `checkfs -c`, `checkfs` and `checkfs -c` again on the system disk find nothing wrong. A damaged index was only tried on the build computer.

## 2026-12-28 - Windows - the tab of a stacked window is drawn at once (#6327)

**Problem ([#6327](https://github.com/r5-operating-system/r5os/issues/6327)).** After stacking a window on another one, the second tab was black, the active tab brown, and black lines ran along the frame. A click on the other tab repaired it.

**Cause.** Stacked windows share one decorator, which draws into the buffer of the window on top. `Window::AddWindowToStack()` put the added window on top, but the decorator kept the buffer of the window below. In Haiku every window draws straight to the screen, so there it makes no difference. In R5 each window has a buffer of its own, and the one that was shown stayed empty where the tabs and the frame are. The brown was the color that shows during the drag where a window will go.

**What changed.** `AddWindowToStack()` gives the decorator the drawing engine of the added window, as `DetachFromWindowStack()` and `MoveToTopStackLayer()` do already.

It also tells the decorator that the tab has the focus before the layers are made. Without that the active tab stayed glass, and pale, until the next click.

**Tested.** In QEMU on images b118 and b119, without a GPU: stacking StyledEdit and CharacterMap, a click on both tabs, closing one of the two and taking the stack apart, in R5, R5 Modern and Classic. The tabs and the frame were drawn each time. On b119 the active tab is yellow at once. **Not tested:** a GPU.

## 2026-12-28 - bfs_shell: a part of a disk has its own size (#6234)

**Problem ([#6234](https://github.com/r5-operating-system/r5os/issues/6234)).** `bfs_shell` can work on a part of a disk, with `--start-offset` and `--end-offset`. For an image file it knew the size of that part. For a real disk it used the size of the whole disk, so a new volume, or `resizefs`, could go past the end of the part.

Three more faults came out of the test:

- With only `--start-offset`, nothing on a real disk could be read or written: the end was taken from the stat data, and a disk has no size there.
- A read or write that crossed the end of the part was not cut off. The code did that in a copy of the number.
- On a computer with 64 bits, the size of a disk above 2 TB lost its upper part.

**What changed.** The four files of `fs_shell` are copies in `distro/` now. The size that the shell gives to BFS is that of the part, or of the disk when the limit is behind its end. A read or write stops at the end; one with more than one buffer is refused. The 2 TB limit is read in the code, not tested.

**Limits.** Only the host tool. R5 itself does not use this code.

**Tested.** On the build computer: `run_bfs_part_of_disk` makes an image look like a disk of 96 MiB with an `ioctl()` of its own. It makes a volume in a part of it, writes a file, asks for a larger size, which has to fail, and compares every byte around the part. With both limits, with only the start, and with an end behind the disk. Without the change no volume can be made. Not tested with a real disk, or on FreeBSD and macOS.

## 2026-12-28 - BFS: a search finds an attribute that was changed halfway

**Problem.** BFS changed the index of an attribute only for a write at its start. After a write from a later position the index kept the old value, so a search found the file by what it had before and not by what it has now ([#6340](https://github.com/r5-operating-system/r5os/issues/6340)). The same happened when the start of a long attribute was written and the rest stayed. Haiku has this fault too.

**What changed.** `Inode::WriteAttribute()` puts the new part into the first 255 bytes that were there and gives that to the index and to open searches. A write behind those bytes changes nothing in the index. A program that opened an attribute and wrote to it also gave it a type by chance, because `Attribute::Open()` left that empty: it keeps its own type now. And an open search with a pattern read past the end of the value.

**Tested.** `run_bfs_attribute_search` in `scripts/quality/host-tests.py`, on the live volume and after mounting it again: in the middle, over the end, in a file, on the way from the inode to a file, and behind the key. Without the change six of the nine cases fail, and the case for the type. All 365 BFS host tests pass. In QEMU on image b118: after a write halfway, a search finds the new value and not the old one.

## 2026-12-28 - Media - HD video has the right colours (#6312)

**Problem ([#6312](https://github.com/r5-operating-system/r5os/issues/6312)).** Video was converted with the colour matrix of SD video (BT.601), whatever the file said. HD video is normally BT.709 and many 4K files are BT.2020, so reds and greens were a little off. Haiku has the same fault. Saving had it too: an HD video was written with BT.601 and the file did not say so, and other players show such a file with the wrong colours.

**What changed.** The FFmpeg plug-in takes the matrix and the range from each decoded picture. When the file names no matrix, a video of 1280 pixels wide or more, or higher than 576 lines, is BT.709, and a smaller one BT.601. Saving uses the same rule and names the matrix in the file when the format can. Motion JPEG stays BT.601, as JPEG prescribes. Both sides use `VideoColors.h`.

**Limits.** An HD video that R5 saved before this change, in a format that does not name its colours, now looks a little different in R5. It already did in other players. HDR (PQ and HLG) is still shown without its own tone curve.

**The time of pictures in an MPEG-2 file.** With the names of the colours the sequence header is longer. FFmpeg's MPEG writer then gives a packet the time of the wrong picture when that header is still in the packet before, and a picture came up to two pictures too early. In MPEG-1 and MPEG-2 the decoder no longer takes a time that is not after the last picture, and counts on by itself. `scripts/test-media-file.cpp` failed with the names of the colours alone and passes now, with FFmpeg 6.1.5 and 8.1.4. With files of 41 to 86 pictures (8.1.4), 24 of 736 results were wrong before and none after. Tested on the host only.

**Tested.** In QEMU on images b117 and b118, without a GPU, with videos of eight pure colours: SD, HD, HD in the full range, and files that name BT.601, BT.709 or BT.2020. Every colour is within 4 of 255. After saving as MPEG-4, Motion JPEG and MPEG-1 it is the same. On build 115 the HD video was wrong. H.264, H.265 and VP9 files of 120 pictures gave all 120. Saving as VP8 or VP9 is not possible in this image. **Not tested in R5:** the time of the pictures in an MPEG file.

## 2026-12-28 - Media - Routing shows every cable once (#6361)

**Problem ([#6361](https://github.com/r5-operating-system/r5os/issues/6361)).** With the Routing page of Media open, a program that started to play could get two outputs and two cables to the Audio Mixer, while there was one.

**What changed.** A program that starts to play gives two messages, a new node and a new connection. When the node manager had seen both before the page handled the first, `_addMissingWires()` added the cable and the second message added it again. `MediaRoutingView::_addWireFor()` now looks whether the page has the cable.

**Tested.** In QEMU on image b118 with the Routing page open: two MediaPlayers together gave two cards with one cable each, MediaPlayer started and stopped three times left nothing behind, and after the last one its card and its cable were gone.

## 2026-12-28 - Disks: an NVMe disk reports a read or write error

**Problem ([#6342](https://github.com/r5-operating-system/r5os/issues/6342)).** `nvme_disk_read()` and `nvme_disk_write()` returned `B_OK` with a length of 0 when the disk reported an error, because `nvme_disk_io()` always returns `B_OK`. A program that reads the disk directly saw the end of the disk. Haiku has the same fault.

**What changed.** Both wait for their own request and return its status, like `devfs_read_pages()`. When a part was read or written, they return that part and no error, as POSIX asks.

**Tested.** In QEMU, test image b117, with an NVMe disk that gives errors on chosen blocks. A good file reads. A file with a bad part gives an I/O error after the good 512 KB, and `fsync()` on a bad block fails. Writes elsewhere and a copy are fine. Not tried on a real NVMe disk.

## 2026-12-28 - Attributes, disks and old messages - four fixes from air/OS and RenkuOS (#6318, #6322, #6323, #6324)

**Problem.** Found while comparing R5 with the recent work in RenkuOS and air/OS. The code comes from Haiku, whose newest version still has all four.

- **BFS (#6318):** an attribute that a program writes in several pieces could lose what it already had. When it became too large for the inode, only the new piece was put in its own file and the rest became zeros. A small write into a large attribute threw the rest away. A write into the middle of a small one cut off its end.
- **Disks (#6322):** `IOSchedulerSimple::AbortRequest()` was empty. A request that could not be prepared was tried again and again with the scheduler's lock held, and every other request for that disk waited.
- **`swap_data()` (#6323):** with a length that is not a multiple of the type's size it swapped one value too many, up to 7 bytes past the end. The length can come from a resource file or an old BeOS message.
- **Old BeOS messages (#6324):** a damaged message left the fields that were read before the damage in the `BMessage`.

**What changed.**

- BFS: only a write at the start replaces an attribute, as `fs_write_attr()` says. Every other write keeps the rest, also when the attribute moves to a file of its own. Such a move is now reported as a change, not as a new attribute. From air/OS `73e2afb`. R5 adds that a short write during the move is an error.
- BFS, found in the review of this fix: a write at 4 GiB or behind it lost the high bits of its position, passed the check for the inode and wrote outside the block. Any program could do that. A size so close to the largest number that its blocks cannot be counted is refused with `B_FILE_TOO_LARGE`. An attribute of 65536 bytes or more got a wrong key in its index, because its length was cut to 16 bits.
- Disks: the request fails with the error. When some of its operations are still running, the last of them finishes it. From RenkuOS' draft #2178, which was closed there and not merged. It did not compile in R5: the scheduler may not set the status of a request. R5 has `IORequest::Abort()` for that, which takes the lock of the request. R5 already gave the DMA buffer back after such an error.
- `swap_data()` swaps whole values and leaves the remaining bytes alone. From RenkuOS `1ec0488e86`.
- `MessageAdapter::Unflatten()` empties the message on every error. From RenkuOS `fab766631d`.

**Tested.** On the build computer. The new BFS test "attributes written in pieces" passes, and fails with the old `Inode.cpp` in 6 of its 11 cases. `scripts/test-message-adapter.sh` passes, and fails with the old code for every length with a rest and for every damaged message. The disk fix and the index key have no test of their own: they were only read.

In QEMU, on build 117 (`main` with this and #6329), two processors, no GPU: an attribute of 300 KB, 6000 files made, half of them deleted and 1000 renamed, `checkfs -c` on the running boot volume without errors, NVMe with injected errors, and a disk that was forced off while programs waited for it. Nothing was tried on hardware.

## 2026-12-28 - FAT - a hidden folder stays hidden, and three rare leftovers

**Problem ([#6300](https://github.com/r5-operating-system/r5os/issues/6300), [#6301](https://github.com/r5-operating-system/r5os/issues/6301)).** Found by reading, after the repair for #5944. Another system can mark a folder as hidden in the entry of the parent only. R5 wrote that entry again from the node of the folder, which comes from the folder's own "." entry, so a rename made the folder visible.

**What changed.**

- A rename or move of a folder keeps the attributes and dates of its old entry (`r5_set_entry_values()`). R5 writes the dates it sets for a folder to its "." entry only, as before. A rename no longer copies them to the entry in the parent, so another system can keep showing the older ones.
- `createde()` tells whether it began to write (`R5_CREATE_BEGAN`). `dosfs_rename()` used the damage mark of the whole volume for that, and another thread can set it. The old entry could be lost, or be there twice. `dosfs_mkdir()` uses it too.
- A damaged folder can have two entries for one folder. A rename from one to the other is refused now. It was taken for a change of capitals, and the first entry stayed.
- `getblkx()` gives back the memory of a buffer from another list before it points it to the block cache. It lost about 20 KB for each mount on a usual disk.

**Tested.** In QEMU, test image b117, on a FAT disk: a hidden folder stays hidden after a rename and a move, a rename over a folder with files is refused, two entries for one folder are handled, and a new folder on a full disk gives "No space left on device". The disk mounts again without errors. An independent reviewer ran the driver on Linux with FAT12, FAT16 and FAT32: hidden folders keep their mark and dates after a rename, a move and a move over an empty folder.

**Not tested.** Nothing of this ran in R5 yet.

## 2026-12-28 - Windows - the next window is active after an app from the Deskbar menu ends (#6121)

**Problem ([#6121](https://github.com/r5-operating-system/r5os/issues/6121)).** Start an app from the Deskbar menu and quit it: no window was active, and typing went nowhere until a click.

**Cause.** `Desktop::SetFocusWindow()` gives the focus back to the window that had it before, when that is one that cannot come to the front. That is meant for the desktop, and for an alert of such a program. The Deskbar had the focus while its menu was open, so it won from the ordinary window that was next.

**What changed.** Such a window gets the focus back only from a window of its own program. The desktop always gets it back, as before. Otherwise the next ordinary window becomes active. A click on the Deskbar or the desktop does not go through this code.

**Tested.** In QEMU, test image b117: a program started from the Deskbar menu and closed with Alt+Q; what was typed next went into the document window behind it. Alerts and other workspaces were not tried apart.

## 2026-12-28 - Input - a program hears what kind of device was added or stopped (#6344)

**Problem ([#6344](https://github.com/r5-operating-system/r5os/issues/6344)).** A program that watches the input devices gets a message when one is added, removed, started or stopped. `be:device_type` in it always said "undefined". Haiku has the same fault.

**Cause.** The input server called `FindInt32("type", deviceType)`. That is the call that takes an index and returns the value, so the type was never read.

**What changed.** The type is read into the variable. The Settings pages ask for the list of devices again after this message, so they were right before too.

**Tested.** In QEMU, test image b117: a small program listened while a USB mouse and a USB keyboard were plugged in and taken out. The messages say pointing device for the mouse and keyboard for the keyboard. Not tried with a touchpad or a pen tablet.

## 2026-12-28 - Settings: the list marks Users and accounts

**Problem ([#6356](https://github.com/r5-operating-system/r5os/issues/6356)).** With the page Users and accounts open, the list marked its category Accounts. Both had the id `accounts`, and `BSidebar::SelectId()` takes the first one.

**What changed.** The row of a category has the id `category:<id>` in the list. The ids of the pages and categories themselves stay as they are, so `--page accounts` works as before.

**Tested.** In QEMU, test image b117: opened from Home, from the list and with `--page accounts`. The row Users and accounts is marked each time.

## 2026-12-28 - Deskbar: a program is not listed twice after a theme change

**Problem ([#6354](https://github.com/r5-operating-system/r5os/issues/6354)).** A program that started right after a theme change could have two items in the Deskbar. After such a change the bar builds its items again from the list of `TBarApp`. That list had the new program already, and the `B_SOME_APP_LAUNCHED` for it was still waiting, so the bar added it once more.

**What changed.** `TExpandoMenuBar` leaves out a program that has an item already, and frees what came with the message.

**Tested.** In QEMU, test image b117: the same ten changes of the mode with a start of Patience at once. The Deskbar never listed a program twice; build 115 did.

## 2026-12-28 - Media: nothing of the last page stays beside the level meters

**Problem ([#6352](https://github.com/r5-operating-system/r5os/issues/6352)).** In Media, bits of the page Audio Devices stayed on the screen beside the meters of the Mixer, between the numbers of the scale. `PeakView` has a transparent background and did not fill the part with the numbers.

**What changed.** `PeakView::Draw()` fills everything around the bars first. Its background follows the theme while the window is open.

**Tested.** In QEMU without a GPU, test image b117: from Audio Devices to the Mixer and back, in light and dark, and the page Sound of Settings. Nothing of the last page stays beside the meters.

## 2026-12-28 - Appsolutely: TowerUp 1.7

**What changed.** TowerUp 1.7 takes the place of 1.1 (owner, 28 Dec 2026; r5-apps, pull request 15). It has everything of 1.5 and 1.6, which were not released on their own. New in 1.7: builders put up a room, with a scaffold, and with a crane near the top of a building. Until they are done the room is closed and brings in nothing. Undo and Redo are in the wide bar, and Follow is a button. The store has a new picture and a new text, and What's new tells about the game (build 10124). A tower that 1.7 saved does not open in an older version.

**Tested.** In QEMU, build 115, 1920 by 1200 without a GPU: R5, R5 Modern and Classic, light and dark, English, Dutch and German; building at normal speed and at 10 times, the crane, pause, undo, redo, demolish, Follow with the keyboard, and a tower saved and opened again while something is built. The package was downloaded again after the upload and has the same sha256. **Not tested:** the sound of the building in R5, a real GPU, 125 % and 150 % in 1.7, French, high contrast and Alpha 1.

## 2026-12-28 - A recording of how Linux plays a video, for the video decoder

**Problem ([#6265](https://github.com/r5-operating-system/r5os/issues/6265)).** Before R5 can use the video engine of the graphics card, we have to see what Linux does with it on the same computer. The recordings that exist have no video in them.

**What changed.** `scripts/hw-trace/capture-laptop.sh` has a step `video` with a start of its own ("only video"). It records the registers, firmware commands and power messages from the load of the driver until the engine is off again, and around a sleep. Then it compares ten test videos picture for picture with the processor, measures speed and power, and saves the commands for the engine. It saves after each part, and a part that fails does not stop the others. `make-video-tests.sh` makes the test videos with the checksum of every picture. `make-laptop-stick.sh` puts them on the stick with FFmpeg and the drivers. The card is in `docs/design/VIDEO-LINUX-CAPTURE.md`. The live system keeps new programs in 256 MB of memory, which is too little for FFmpeg; the script now makes that 3 GB before it installs them.

The stick starts the recording by itself (`stick-start.sh`) and turns the computer off afterwards. After a start that hung, the next one leaves out the part where it hung. Package names with a ":" are changed for the stick, because FAT does not take them; the first try to make the stick stopped there.

**First runs (28 Dec 2026).** Intel is complete: all ten videos give the same pictures as the processor. On AMD the driver gave up while it loaded, because of our own setting `pg_mask=0xffff7fff`: the video engine did not leave its reset. The script went on behind a dark screen, which looked like a computer that does not wake up. It now loads the driver as Linux does, stops when the driver gives up, and tries the start by registers as its last part.

**Second AMD run (28 Dec 2026).** With the settings of Linux the recording has the load, playback, a sleep and the start after it. Nine of ten videos give the same pictures; one H.265 10-bit file did not start in Linux itself.

**What R5 will do.** The design first had R5 start the AMD video engine by registers alone. It now follows the way that worked in the recording: the driver makes a table and the PSP puts it in the engine (`docs/design/VIDEO-DECODE.md`, section 3). Nothing of it is built yet.

**Limits.** The AMD computer did not get through the sleep while a video plays, so that part and the start by registers alone are not recorded. The step cannot run after the `gpu` step in the same start, because each loads the graphics driver itself.

**Tested.** A dry run of the real script in the unpacked live system of the stick, with the hardware replaced: all seven cases reach the end and save, among them wrong pictures, no video decoder, a driver that does not load and a sleep that fails. The ten test videos were made and decoded again on one thread; the VP9 videos also with a second decoder. The finished stick image started in a virtual machine without a key press, installed its packages and went through the recording; ten cases of a second start were tried apart. Nothing of this ran on a graphics card.

## 2026-12-28 - Appsolutely: TowerUp stays at 1.1 for now

**What changed.** TowerUp 1.5 (#6330) is taken out of the store list again, before the server published it. The owner decided on 28 Dec 2026 that 1.5 and 1.6 are not released on their own. TowerUp 1.7 will have everything in them.

**Tested.** The package list, the store list and the picture are the same as before #6330.

## 2026-12-28 - Appsolutely: TowerUp 1.5

**What changed.** TowerUp 1.5 takes the place of 1.1 (owner, 28 Dec 2026). It has 56 new rooms, an island and the desert to build on, settings, statistics, and assignments (r5-apps, pull request 11). The bar at the bottom follows the round corners of the window, its figures stand in columns, and the tab on it is the theme's own when R5 has `set_window_tab_button()` (r5-apps, pull request 12; #6313). A tower that 1.5 saved does not open in an older version. The store has a new picture.

**Tested.** In QEMU, build 115: R5, R5 Modern and Classic (Haiku), light and dark, full screen, 150 %, English and Dutch, 18 points in a narrow window, and People with the keyboard. On build 114, which does not have the new call, the game starts and shows its own tab. The package was downloaded again after the upload and has the same sha256. **Not tested:** high contrast, a real GPU, and Alpha 1.

## 2026-12-28 - exFAT - damaged lengths, bad clusters and low memory no longer harm a disk

**Problem ([#6310](https://github.com/r5-operating-system/r5os/issues/6310)).** Faults in R5's own exFAT write code, found by reading it next to a review of the same code in RenkuOS. None of them was seen on a real stick.

- **A damaged length freed the wrong clusters.** The number of clusters was cut to 32 bits, and first cluster plus count could wrap around. Removing or shortening such a file could free clusters of other files, and writing in it could write over them.
- **Low memory made a disk read-only.** Every block that the cache did not give counted as an error of the disk.
- **Bad clusters were used.** Only the search for one single cluster looked at the marks in the FAT. The usual search, for a run, did not.
- **A file that could not grow kept a pointer to free clusters.** When its entry could not be written, the new clusters became free while the old last cluster still pointed to them.
- **A root folder with a damaged chain counted as shorter.** A new file at that end would cut off the files behind it.

**What changed.**

- A file or folder with a length that does not fit on the volume can be read, but not written, resized or removed (`Inode::IsDamaged()`, "Bad data"). It can still get another name. What is in such a folder cannot be written, removed or renamed either, because it can be the file of another folder. A length of 2^63 bytes or more cannot be opened at all. The rest of the disk stays writable.
- When other damage makes the volume read-only, what was changed before that goes to the disk first. An unmount used to drop it.
- `block_cache_get_etc()` and `block_cache_get_writable_etc()` give the real error. Without memory, the one operation fails and the volume can still be written, also when the entry of a file is in two blocks. Almost only a change that can be neither finished nor undone still makes it read-only. The test found one: a rename over another file, after that file was removed. A mount without memory fails, and no longer gives a read-only volume.
- `take_run()` looks in the FAT before it takes a run. A bad cluster is marked as taken in the bitmap and stays bad. A part of the FAT that cannot be read is passed over, up to 16 blocks in one search. Before, each next file failed on the same place.
- `give_back()` ends the chain at the old last cluster before a new cluster becomes free. After an error the rest stays taken. That space is lost until the disk is repaired, but no two files can get it.
- A root folder with a damaged chain is mounted read-only.
- Looking up a name with `*` or `:` gives "not found". Such a name still cannot be made.
- When the up-case table is damaged, files with letters such as `ü` can be opened. The volume is read-only then, as before.
- Finding room in a folder, and checking whether it is empty, no longer start at the front of the FAT chain for each entry.
- `fsync` flushes the drive first only when something on the volume has changed since the last sync.

The point about a stick that is pulled out needed no change: a failed sync at the unmount already makes the volume read-only, so the cache does not write to it again.

**Tested.** On the host, with the driver itself and stand-ins for the kernel. There are thirteen new tests, 64 in all, and all pass with sectors of 512 and of 4096 bytes. They let each write and each block that needs memory fail in turn, and read the disk again after a power cut. With the old code put back, one part at a time, a new test fails each time. An independent review in two rounds found eight more points, which are part of this change. The driver compiles with the kernel headers.

**Limits.** Only a length that is larger than the volume is recognised. A file with a damaged length has to be repaired or removed with another system.

**Tested in R5** (build 115, QEMU, two USB disks made for the test). On a healthy disk, programs wrote, renamed and removed files at the same time; after mounting it again the checker found no fault and no lost cluster. On a disk with a damaged file, removing, writing and adding to that file gave "Bad data", renaming it worked, and the rest of the disk stayed writable: 643 files, no fault, no lost cluster. On build 114 removing the damaged file made the whole disk read-only and lost clusters.

**Not tested.** No real USB stick. `fsck.exfat` was not available; my own checker, not made from the driver, looked at the images.

## 2026-12-28 - Windows - a program can use the tab of the theme as a button

**Problem.** The bar at the bottom of TowerUp has a yellow tab. The game drew it itself, square with a dark border, so under Default (R5 Modern) it looked like another system (owner: "dat tabje is R5 gewoon, dus gaat niet mee met thema"). A real tab was not possible: the decorator draws it gray while another window has the focus, a click on it never reaches the program, and that click brings its window to the front.

**What changed.** `set_window_tab_button(window, what)` at the end of `<WindowEffects.h>` in libr5ui (`docs/LIBR5.md`, "Window effects").

- `Window` keeps `what`. Its decorator is told that it has the focus, `Window::IsFocus()` is not. So each decorator draws its own active tab without a change, also after another decorator, look or theme.
- A click on the tab or its close box sends `what`, at the release, in the same way as the close box works (`DecoratorButtonState`). The other parts of the frame, the secondary button and the window modifier keys do nothing.
- Stack and tile leaves such a window alone, by the mouse, by its keys and by `BWindowStack`. `Stacking.cpp` and `Tiling.cpp` are copied from Haiku for this.
- Nothing but the tab shows: `Window::_KeepOnlyTab()` cuts the regions of the window to the title bar. A whole window behind the bar would have had the shadow of the bar on its tab, and its frame would have shown through the glass.
- The compositor gives it no shadow.
- `r5-effects-test tab` shows it next to an ordinary active window.

**Tested** in R5 (build 115, QEMU, no GPU) with `r5-effects-test tab` and with TowerUp 1.5. The tab has the shape, the box, the font and the colors of the active window's tab in R5, R5 Modern and Classic (Haiku), light and dark, also when the theme changes while the program runs, and at 150 %. In Classic the yellow differs a little, because that theme gives every title its own tint. One click gives one message; the box does the same; a drag, a double click and the secondary button move nothing. The tab goes along when the window is moved, minimized, shown again, or its workspace is left. Not in Deskbar's list of windows. Ordinary windows move, open and close as before, and two of them stack.

**Not tested.** With a GPU, with high contrast, and dragging another window onto the tab with the Option key: the panel with the tab goes away as soon as another program is active, so there was no way to do it. Found on the way, and older than this change: the tab of a stacked window turns black (#6327).

## 2026-12-28 - Media - a saved file is complete, and a track is read to its end (#6276, #6295, #6296)

**Problem.** A saved sound or video missed its end. A FLAC file was not read to its end on a computer with more than one processor. A track without a usable format could crash a program, or spoil the file for the other tracks.

**What changed.**

- **Saving.** `Encoder` in `EncoderPlugin.h` has a new call, `Flush()`, in the place of the first reserved function. It writes the samples that do not fill a packet and the packets that the codec still holds. `BMediaTrack::Flush()` and `BMediaFile::CloseFile()` use it, and so does a track that is released earlier. A program may go on after `Flush()`: the encoder starts again where it was.
- **Times.** MPEG-1 and MPEG-2 decode some pictures before they are shown, but the writer got one time for both. It now gets the time of decoding too. In the test with only one time, 32 of 50 chunks of MPEG-2 in Matroska were refused.
- **29.97 pictures a second** were saved as 29. The rate is now 30000/1001. Rates such as 12.5 and 0.5 work too.
- **Refused tracks.** A track is tried without the file first, so a refused one leaves nothing in it. A picture or a sound without a rate is refused; as AVI the picture crashed the program.
- **After `CloseFile()`** a late chunk or a second `CloseFile()` returns an error and leaves the file as it is.
- **Reading.** `AVCodecDecoder` asks FFmpeg for the last frames of a sound, as it did for pictures. A program that asks for the format again no longer loses the start of the track, and may ask for a larger buffer. `Decode()` returns `B_NO_INIT` when no format was found.
- The last picture of an MPEG file often has no time. It now follows the one before it, or the place of the last seek.
- **A chunk after the end.** `BMediaBufferDecoder` gives one chunk and then says that there are no more. The first version of this change then went round for ever. The decoder now starts again when another chunk comes, and a codec that holds nothing back is not told about the end, so AAC and AC-3 keep what they need for the next chunk.
- **Another track in the same decoder** no longer uses the buffer of the track before, which can be too small.
- **119.88 and 239.76 pictures a second** in MPEG-4: the codec refused 120000/1001, because it has 16 bits for that number.
- **Long recordings.** The time of a sound packet was worked out with a float. Hours into a recording two packets could get the same time, and the second was left out. It is now a double, and packets are only left out just after the encoder started again.
- **MediaConverter** says "Error converting" when the last part of a file cannot be written, for instance on a full disk. That message now stays; before, "Conversion completed" always took its place. When the file cannot be made at all, it says "Error creating" and not "created".
- An encoder add-on built with the old `EncoderPlugin.h` still loads: `_ReservedEncoder1()` is still exported and does what `Flush()` does without a codec.

**Tested.** On the host only, with FFmpeg 6.1.5 and 8.1.4, and with the address and undefined behaviour checks of the compiler. `scripts/test-media-encoder.sh` has a second test, `test-media-file.cpp`: it saves sound and pictures with the add-on's encoder and writer and reads them back with its decoder, with 1 and with 8 threads. Raw sound and FLAC come back the same to the last sample. Of 50 pictures, 50 come back in order and with the right time, in AVI, Matroska and MPEG, at 25 and 29.97 a second. The test also gives chunks one by one, each with an end after it, puts a second track in one decoder, starts a sound a day into a recording, and seeks in a file without times. With each of these repairs taken out it fails. With Haiku's decoder, without the flush, with 29 for 29.97 or with one time for two, the test fails. The add-on compiles and links with the R5 cross compiler against both versions, and the three files of the Media Kit and MediaConverter compile, with warnings as errors.

**Tested in R5** (build 115, QEMU, four processors, no GPU). A program that uses `BMediaFile` and `BMediaTrack` read a FLAC of 288000 samples three times to its last sample. FLAC to WAV, and FLAC to Matroska to WAV, gave the same file. A film of 300 pictures at 29.97 a second kept all pictures and all sound as AVI (MJPEG, AC-3), MPEG (MPEG-2) and Matroska (MPEG-4 with FLAC, MPEG-2 with PCM). H.264, H.265, VP9 and AV1 each gave 250 of 250 pictures. On a nearly full disk, writing and closing gave an error. MediaPlayer played the FLAC and the film to the end, and went on after a jump. MediaConverter on a full disk was wrong in that build (the message above); the corrected program was tried in the same guest and is right.

**Not tested.** No real computer. An encoder add-on built with the old header was not tried.

**Limits.** AAC and AC-3 fill their last packet with silence, so such a file is up to 0.04 seconds longer than the sound. `Flush()` halfway does the same at that place. A saved FLAC track does not say in its header how long it is. `CreateTrack()` still returns a track when the format is refused; `WriteFrames()` on it returns `B_NO_INIT`.

## 2026-12-28 - Restart: R5 recognises the OVMF of Linux distributions again

**Problem.** In QEMU a restart could hang on "Restarting…" (#6308). It is the OVMF fault of 22 Nov 2026: OVMF hands out a page as free memory and reads a processor count from it after a restart. R5 keeps that page free, but only when the firmware's vendor was exactly "EDK II". Ubuntu's `ovmf` 2025.11-3ubuntu7.3 says "Ubuntu distribution of EDK II", so R5 did nothing.

**What changed.** `is_edk2_firmware()` in the EFI loader finds "EDK II" anywhere in the vendor. The check on OVMF's memory layout stays, so real computers with an EDK II firmware are not affected.

**Tested.** In QEMU with that OVMF: three resets during the start and one restart from R5, all went on. With the memory filled with random data, the eleven free pages below `0x00814000` were still all zeros, and other low pages were not. The loader's line "efi: reserved ..." cannot be seen: the serial port is off at that moment, and the syslog does not have it either.

## 2026-12-28 - Updates - a package that is new comes along when another one needs it

**Problem.** The update service skipped every package that the computer did not have yet. Mesa 26 needs `llvm23_runtime`, which Alpha 1 does not have. An update from Alpha 1 would have brought the new Mesa without that library, and OpenGL and Vulkan would not have started, also not on the processor. Restore R5 and the copy to the recovery partition (`r5_update_install_offline()`) skipped such packages too. Found by reading the code (#6287); no update has been published.

**What changed.**

- `channel.json` says what every package provides and requires, and in which channel build it first appeared (`since`). `scripts/publish-release.py` and `scripts/x1-channel.py` take the first two from the packages; the release script takes `since` from the previous release and stops when a required name is not in the list.
- `plan_update()` adds the packages that the update requires and the ones that are new since the running build. A package that was there before and is gone was removed by somebody, and stays away. When a requirement cannot be met the check fails before anything is downloaded.
- `r5_update_install_offline()` does the same with the package files it is given. A requirement that cannot be met does not stop it, because the volume may be damaged.
- Both use `want_required_packages()` in `distro/update/lib/PackageRequirements.cpp`. It compares versions as pkgman's solver does. `BPackageResolvableExpression::Matches()` is stricter and would have refused R5's own packages (`noto>=2.7` with `noto = 20260201`).
- "Go back" brings back a package that was removed since when another one of that state needs it.
- The recovery partition gets the whole set of the running R5, also packages that are new and that nothing requires. Without that, Erase would have lost them.
- A failed check forgets an earlier click on "Install and restart", so a later check does not restart the computer by itself.
- `scripts/publish-release.py` checks the list with the same code before it signs it. `scripts/test-update-requirements.sh` runs that code on the build computer.
- **No update from Alpha 1** (owner, 28 Dec 2026): people install the newest version. Alpha 1 looks for updates at `https://r5-operating-system.github.io/r5os/channel.json`. From now on the channel is in `/r5os/updates/`, and `scripts/update-site.py` puts nothing at the old place, so Alpha 1 is never offered an update that its service cannot install.

**Tested.** On the build computer: the rules, and the real list of 127 packages (complete with `llvm23_runtime`, refused without it). In QEMU with OVMF and a local test channel, on an image with Mesa 25.3.6 and LLVM 21 as in Alpha 1: an update with Mesa 26 but without LLVM 23 was refused and changed nothing; the complete one brought LLVM 23 along; after the restart GLTeapot ran and `vulkaninfo` named llvmpipe with LLVM 23.1.6; the recovery partition got the four packages; after LLVM 21 was uninstalled, going back brought it back with Mesa 25.3.6. One of the two restarts hung in QEMU's firmware, a fault of its own (#6308). Not tested: `since`, which only a product channel has; the change for the "Install and restart" click; a real release.

**Limits.** An installed program that is not part of the update and needs something the update takes away is not looked at, as before.

## 2026-12-28 - Windows - a program can round each corner of its window by itself

**Problem.** The bar at the bottom of TowerUp is a window of its own, because of the glass. Under Default (R5 Modern) it stuck out square over the round lower corners of the game's window. A program could not do better: `set_window_corner_radius()` rounds all four corners alike, and the radius of the frame was known only to the decorator.

**What changed.** Two calls at the end of `<WindowEffects.h>` in libr5ui (`docs/LIBR5.md`, "Window effects"):

- `set_window_corner_radii()` takes a radius for each corner. `Window` keeps four radii where it kept one. The regions, the clicks, the glass, the shadow, the edge line and the animations already came from one outline with a radius per corner, so nothing changes there, with or without the GPU. `set_window_corner_radius()` now is this call with the same radius four times. The old message `AS_R5_SET_WINDOW_CORNER_RADIUS` stays, for menus.
- `get_window_frame_radii()` gives the corners of the frame round a window, from the decorator's own outline. The radius stays in the decorator.
- `r5-effects-test corners` shows both: a titled window with a bar on glass that follows its lower corners.

**Limits.** No message tells a program that another decorator was chosen in Appearance. It has to ask again, for example in `WindowActivated()`. A new theme does send one.

**Tested.** `ServerApp.cpp`, `Window.cpp`, `Desktop.cpp`, `WindowEffects.cpp` and `r5-effects-test.cpp` compile for AMD64 without warnings. In QEMU (software drawing) with TowerUp 1.5, whose bar uses both calls: round lower corners under R5 Modern and square ones under R5, light and dark, after a change of the theme while the program runs, after a resize and in full screen. `r5-effects-test corners` ran under R5. Not tested: a real GPU, Safe mode, and another decorator chosen in Appearance.

## 2026-12-28 - FAT - no more lost files and hangs when files are saved and renamed

**Problem.** Faults in the FAT driver that lose files on USB sticks and memory cards, or stop everything that uses the disk. All of them are in Haiku's code as well.

- **It could hang ([#5944](https://github.com/r5-operating-system/r5os/issues/5944)).** A rename took the lock of the volume and then waited for a folder. A lookup had the folder and waited for the volume, to read a file that was not in memory yet. After that everything on the disk hung, and the programs could not be stopped.
- **It could remove another file.** An entry with only a short name, such as `NOTES.TXT`, takes one slot in the folder. Renaming it to `Notes.txt`, or saving another file over it, needs a second slot for the long name. The place of the new entry came from one lookup and the number of slots from another, so the long name was written over the entry before it. In QEMU `PHOTO.JPG` was gone. As the first file in a folder, it took the `..` entry.
- **A folder lost its name.** The node of a folder has `.` as its short name. When only the case changed, that name was written into the folder above. `bar` renamed to `BAR` could not be found any more. With `foo` renamed to `Foo`, the folder above counted as empty and could be removed with everything in it.
- **Two programs could undo each other's work in one folder ([#6298](https://github.com/r5-operating-system/r5os/issues/6298)).** The driver changes a copy of a whole cluster of the folder and writes all of it back. When a file was saved while another file in that folder was made, removed or renamed, the last one to write put the old entry of the other file back. In QEMU removed files came back, and one entry pointed to a cluster that was free already.
- **A wrong error.** Renaming a file that was gone already gave "Unknown Application Error", because an answer meant for the driver itself (`EJUSTRETURN`) came out.

**What changed.**

- One rename runs at a time, with `pm_checkpath_lock` instead of the lock of the volume. It locks the folders from the top of the tree down, as everyone else does. `r5_is_folder_above()` reads the order from the `..` entries on the disk. It replaces `doscheckpath()`, which locked the folders on the way up.
- `_bwrite()` compares the copy with what was read, and `r5_copy_changes()` copies only the entries that the caller changed. A buffer is twice as large for that.
- A folder that leaves memory no longer throws its blocks out of the block cache. The entry of an open file could be in there, just written. `mkdir` holds the lock of the FAT when it gives a cluster back.
- A move of a folder into itself, and a move over a folder that contains the source, are refused before that folder is locked.
- The new entry goes to the place that the last lookup found, which has room for the long name.
- A folder gets its real short name in the folder above, and keeps `.` in its own node. `r5_read_entry()` keeps the old entry until the new one is written. If the new one does not fit, the old entry goes back in its own place and the file can still be saved.
- A rename into a folder that was just removed is refused. The file was lost before.
- `.` and `..` no longer change which folder a node believes it is in.
- `unlink`, `rmdir` and the ioctl for the long name let go of the lock before the node.

**Limits.** When the `..` entries above both folders are damaged, a move between them is refused. In a FAT12 or FAT16 root folder that is full, a file saved over one with only a short name keeps that short name, in capitals, because there is no room for the long one. A folder that is renamed can lose its "hidden" flag ([#6300](https://github.com/r5-operating-system/r5os/issues/6300)). Three rare leftovers are in [#6301](https://github.com/r5-operating-system/r5os/issues/6301).

**Tested.** In QEMU (AMD64) on a USB disk of 256 MB, with the old and the new build. Each disk was also read afterwards by a separate checker.

- Nine threads that rename files and folders up, down and into each other, while others look files up, make and remove folders, and sync. Old: all nine stood still at once and could not be stopped. New: 40 seconds on FAT16 and on FAT32, no hang, every file still there, no faults and no lost clusters.
- Three threads that save files and three that rename, make and remove others in the same folder, 25 seconds. Old: removed files came back, and one file pointed to a free cluster. New: 18,256 saves and 59,010 rounds on FAT16, 8,851 and 141,490 on FAT32, nothing lost and no faults.
- `NOTES.TXT` to `Notes.txt`, and a file saved over it: `PHOTO.JPG` and `..` stay. `foo` to `Foo` and `bar` to `BAR`: both folders are there after a new mount, with their contents, and the folder above cannot be removed.
- A full FAT16 root folder: a save over a file works, a change of case that does not fit is refused, and that file can still be saved.

Three independent reviews. Not tested: a FAT12 disk, a real USB stick, and the error paths for a damaged disk.

## 2026-12-28 - Kernel - a folder with a disk on it is not removed

**Problem ([#6299](https://github.com/r5-operating-system/r5os/issues/6299)).** When a disk is mounted on a folder of a FAT disk, `rmdir` of that folder said "busy" and removed it all the same. A rename of another folder over it did so without an error. The disk that was mounted there could not be reached or unmounted by its path any more, and the cluster of the folder was lost. `dosfs_rmdir()` removes the entry first, and `remove_vnode()` refuses only after that. The code is Haiku's. BFS did it right.

**What changed.** The VFS asks before it calls the file system. `dir_remove()` and `common_rename()` give `B_BUSY` when something is mounted on the entry that would go (`r5_is_mount_point()`). So this holds for every file system. A folder with a disk on it can still be renamed itself, also when only the case of its name changes.

**Limits.** A disk that is mounted between the question and the call can still slip through. The check in `remove_vnode()` stays for that.

**Tested.** In QEMU (AMD64), a FAT image mounted on a folder of a BFS and of a FAT disk, with the old and the new build. Old, on FAT: `rmdir` said "busy", the folder was gone, and one cluster was lost. New, on both: `rmdir` and a rename over it give "busy", and the mounted disk can still be read. A rename of the folder itself, a change of case on FAT, and removing it after unmounting work. A separate checker finds no fault on the FAT disk. Not tested: two programs that mount and remove at the same moment.

## 2026-12-28 - MediaConverter - the start of the sound is no longer missing

**Problem.** Found while testing FFmpeg 8.1 in QEMU, but older: it is Haiku's code.

- MediaConverter asks a track of sound for its format twice, and each time the decoder takes the first piece of the track to find out. Those pieces were not in the new file. At the end the converter still wanted them, got "Last buffer", called that an error, and left the file in its list although the new file was made.
- Converting a file from that list again crashed MediaConverter. The track still stood at its end, so asking for the format failed. Nobody looked at the answer, and the decoder was read all the same.
- A picture that failed halfway was reported as done when the sound after it went well.

**What changed.** `MediaConverterApp::_ConvertFile()` goes back to the start of a track before it asks for the format, and once more before it reads the sound. It stops with an error when there is no format. "Last buffer" after at least one piece is the end of the track, because the length of a track can be an estimate. A failed picture is reported.

**Limits.** A file that cannot go back to its start still loses the first pieces. `AVCodecDecoder` still crashes when another program reads a track without a format; that gets a check with the next change of the decoder.

**Tested.** In QEMU, with FFmpeg 8.1. A video with H.264 and AAC was saved as AVI with AC-3 and MJPEG: the file left the list, and the new one plays with picture and sound. A FLAC in which every sample has its own number was saved as raw WAV: before this change the first 19200 samples were missing, now the file starts at sample 0. The last 14400 samples are still missing, because the decoder does not give its last blocks ([#6296](https://github.com/r5-operating-system/r5os/issues/6296)). A WAV with the same samples comes out complete.

## 2026-12-28 - BFS - programs that append to one file no longer overwrite each other

**Problem.** Two programs that write to the end of the same file at the same moment (`O_APPEND`, for example a log file) could get the same place in it. The second one then wrote over what the first had written. `bfs_write()` took the size of the file as the place before it had a lock. Fixes [#5927](https://github.com/r5-operating-system/r5os/issues/5927); Haiku has the same code.

**What changed.** `Inode::WriteAt()` has a parameter for it, and takes the place when it has the locks that keep the size as it is (`fGapLock` and `fLock`). On a live DVD (write_overlay), `fcntl(F_SETFL, O_APPEND)` turned appending off where it had to turn it on.

**Tested.** New part of the host tests: four threads write 60 pieces each to the end of one file, with real locks. On the old code 26742 of 82170 bytes were left. Now every piece is there once and in one part. FAT, ext2 and NTFS pass the same test without a change. All other BFS host tests pass. The independent review found no fault in it. It cut the file while the four threads were writing: before, that left zeros in the file 15 times out of 15, now never. The change for write_overlay was only read and compiled.

**Limits.** Older, and in every file system: `writev()` writes its parts one by one, so parts of two programs can be mixed, and the position of the descriptor after an append can be behind what another program wrote ([#6290](https://github.com/r5-operating-system/r5os/issues/6290)).

## 2026-12-28 - USB network adapters - an adapter that stalls no longer holds up its controller

**Problem ([#6194](https://github.com/r5-operating-system/r5os/issues/6194)).** The drivers `usb_ecm`, `usb_ncm` and `usb_rndis` get notifications from the adapter, such as "the cable is in". When one ended with a stall, the driver cleared the stall with `clear_feature()` in the callback, and that waits for the answer. The callback runs on the thread that has to finish that same request. So nothing else on that controller was finished until the request timed out, five seconds later. Found by reading.

**Change.** The callback sends the request with `queue_request()` and goes on. The next notification is queued when the answer is there. When the adapter refuses, notifications stop, with a line in the log, because another try would stall again at once. `_StopNotifications()` waits for a request that is still out when the adapter is closed or removed, and cancels it after five seconds. The RNDIS driver also stops its notifications now when opening the adapter fails.

The number of the first packet after a stall (the data toggle) has to start at 0. Only `clear_feature()` took care of that. `Transfer::Finished()` does it now at the stall itself, which also helps `usb_hid`, that clears a stall in the same way.

**Tested.** On the host. New: `scripts/test-usb-net.sh` runs the real files of the three drivers against a stand-in for the USB stack: a stall, a refusal, a request that cannot be sent, and an adapter that is removed while its answer is still out or never comes. `scripts/test-usb-stack.sh` has a new test for the packet number, which fails without the change, and `scripts/test-usb-fragments.sh` passes. Not tested with a real adapter that stalls; none is known.

## 2026-12-28 - exFAT - a folder is listed to the end after a power cut, and new files show up

**Problem (#6288).** Older faults, found by three reviews. A program that had read a folder to the end, and then read on after a file was made there, got an error and did not see the file. A new file can need entries in two blocks of the folder, and after a power cut the disk can have only one of them:

- Only the second one: it stayed behind the end of the folder. A later file could bring it back. Listing the folder then stopped there, or an old file came back whose space could be of another file by now.
- Only the first one: files made later opened by name but were not listed, and the folder could not be removed. At the end of the folder, the next new file made the whole disk read-only.

`readdir()` asks for many names at a time. After a read error halfway, the names before it were lost to the program. Two threads that read one open folder could also use the same block at the same time and read outside it.

**What changed.** `DirectoryIterator` stays at the end of the folder and reads that place again. It skips a set of entries that is damaged or not complete, and lists the files behind it. After a read error it starts again at the file it could not read, and `exfat_read_dir()` first gives the names it has. A folder without a cluster, as other systems make it, is empty and not damaged. `set_extent()` in `exfat_update.cpp` finds where a set that was cut off really ends; opening a file, making one and removing a folder use it, and a new file takes the place of such a set. `find_slot()` clears what is behind the end before a new set goes there, and flushes that first, again when the flush failed the last time. An open folder has a lock of its own.

**Limits.** A damaged set in the middle of a folder is skipped, not repaired. The listing does not check the checksum of a set, so it can show a name that cannot be opened. A folder with such a set in two blocks cannot be removed: it can be a file with a new size of which only a part reached the disk. That can happen when a removed file and a new one use the same place and the power goes in between.

**Tested.** On the host with blocks of 512 and 4096 bytes: 400 files made while the folder is listed, sets without their first, middle or last entries, a set with only its first block in the middle and at the end of a folder, an old file behind the end with a power cut before each flush (only with blocks of 512 bytes), a flush that fails, a read error in the middle of a set and in the middle of a large `readdir()`, a wrong count in a first entry, a folder without a cluster, and 40 rounds of random files with a random half of the blocks on the disk. These tests fail on the old code. The lock of an open folder has no test of its own.

## 2026-12-28 - USB 3 - no callback comes after a cancel

**Problem (#6188).** On XHCI a driver could cancel its transfers, get its answer and free its data, while the callback of a transfer that had just finished was still running or had yet to start. UHCI, OHCI and EHCI wait for that. Since #6174 the USB stack waits when a device is pulled out, but not when a driver cancels by itself, for example when a program closes the device.

**What changed.** `XHCI::CancelQueuedTransfers()` waits for the callbacks of what the controller had finished on that endpoint before the cancel. It does not wait for transfers that a callback queues after that, nor when the cancel comes from a callback. A finished transfer goes on the list before the endpoint is unlocked, so that a cancel always sees it. After 5 seconds the wait ends with a line in the log.

**Limits.** A driver that cancels with a lock that its own callback needs now waits those 5 seconds, as it would wait forever on the other controllers. In the drivers of R5 there is no such place, by reading them.

**Tested.** On the host with the real functions of `xhci.cpp`: a transfer that was finished before the cancel, a cancel from a callback, another endpoint, and a finish thread that is stuck. The first one fails on the old code.

## 2026-12-28 - Host tests - the tests side by side no longer hang

**Problem.** One run on GitHub stood still for ten minutes and was stopped (#6278). One BFS test of 107 never gave an answer, and only Python was still running. Since #6282 a `multiprocessing.Pool` starts a process for each test. It does so from a thread of its own, while the main thread prints. A lock that is held at that moment stays locked in the new process. In a small program with the same calls the first new process hung.

**What changed.** `run_side_by_side()` starts the processes itself, from the only thread there is. A test leaves its result in a file. A test that stops without one is now reported as a failure with its exit code.

**Tested.** All BFS host tests pass: 359, in 6 minutes with ten at a time. 3000 small parts run without standing still, and a part that raises an error, reports one or stops is reported.

## 2026-12-28 - BFS - a search and a removed file no longer hide an error

Fixes part of [#6262](https://github.com/r5-operating-system/r5os/issues/6262).

**Problem.** Some errors of a disk block that could not be read, or of too little memory, were taken for the end of a list.

- `Inode::IsEmpty()` took a folder that could not be read for an empty one. `rmdir()` then removed it, and the files in it were lost.
- `rmdir()` and `unlink()` removed the entry of a file or folder when a block of it could not be read. A folder was lost with all files in it.
- A search stopped without an error in the middle of files with the same value, and gave a part of them.
- When the attributes of a removed file could not be read, its inode was freed, and an index could still name it. After that a search could find another file that got the same number.
- `resizefs` could change a part of an index and say that all was well.

**Change.**

- A folder is empty only when its tree was read to the end.
- `TreeIterator::Traverse()` returns the real error when a part of a list of equal values cannot be read, and then goes on with the next value. A query notes the error, gives what it can find, and returns the error at the end. It passes at most 64 damaged lists, because the leaves of a damaged index can run in a circle. `Goto()` returns the real error as well.
- `rmdir()` and `unlink()` return the real error when they cannot read the folder or the file, and it stays.
- BFS knows every error of a disk driver as a read error. Before, a USB disk that answered too late (`B_TIMED_OUT`) looked like a damaged file or folder, and the entry of it could be removed.
- `Inode::Free()` stops when an attribute cannot be read or removed. The removed file keeps its blocks and its number until `checkfs` frees them, as it did already with too little memory.
- `AttributeIterator::GetNext()` and `ResizeVisitor::_UpdateIndexReferences()` return errors instead of "no more entries". `Index::SetTo()` returns `B_BUSY` when an index is there but cannot be opened, because the volume is being unmounted by force. It said before that there was no such index, and a value could stay in it.
- `Volume::MarkDamagedIndices()` no longer allocates memory while it holds its lock.

**Limits.**

- One read error still marks an index as damaged until `checkfs` runs. That is on purpose: BFS cannot tell a passing read error from a damaged disk.
- When the inode of a folder or the start of its list of files is damaged, and not only unreadable, `rmdir()` still removes the folder. The files in it cannot be reached then, and their blocks stay in use until `checkfs` runs.
- A file on a block that can never be read again can no longer be removed, nor can the folders above it.

**Tested** on the host with the BFS code in `bfs_shell`, with blocks of 2048 bytes: files with the same value, a file that is removed while each block in turn cannot be read or gets no memory, and `rmdir` of a folder while each of its blocks cannot be read, with the error of a bad block and with that of a slow USB disk. All BFS host tests pass. In QEMU R5 starts from BFS, 300 files are made and removed again, a folder with files in it is refused by `rmdir`, and `checkfs` finds nothing. A forced unmount and an index that runs in a circle were not tested.

## 2026-12-28 - Mouse - R5 no longer forgets where a mouse that lies still is

**Problem.** When the mouse has not moved for a moment, app_server sends `B_MOUSE_IDLE`. That message has no place in it. Since #6009 `EventDispatcher::_EventLoop()` read a place from it all the same, and `FindPoint()` sets the point to (0, 0) when there is none. app_server then had the pointer in the top left corner until the next move. When a window opened or closed in that time, the program under the pointer got a mouse move to that corner. The town in TowerUp jumped away in full screen for this reason.

**What changed.** The place is only taken over when the message has one.

**Found by** the work on TowerUp 1.5.

**Tested.** In QEMU, with TowerUp in full screen and "Move at the edge" on. The pointer lies still in the middle and a panel opens. Before: the game is told that the pointer is at 0, 0, and the view moves to the sky. After: the view stays, and it still moves when the pointer is really at the edge.

## 2026-12-28 - exFAT - a new size or time cannot lose a new file

**Problem ([#6215](https://github.com/r5-operating-system/r5os/issues/6215)).** On exFAT the name, size and place of a file are a set of entries with a checksum. The checksum is in the first entry, the size and the place are in the second. When the first entry was the last one of a block, a new size or time changed two blocks. The disk writes those in any order. With the stick pulled out in between, the checksum was wrong and the file could not be found any more.

**What changed.** `find_slot()` no longer puts a set where its first two entries are in different blocks (`ends_block()`). What is behind those two only changes with the name, and a rename already gives such a set a new place (#6211). At most one entry of 32 bytes per block stays empty for this.

**Limits.** A file that another system put on such a place keeps the old risk until it gets another name. A first version moved those files at the next change. The review showed that a program that listed the folder at that moment could miss files or see one twice, so that part is out. #6215 stays open for it. Because of the entry that stays empty, a new file with a long name can now and then need one more cluster for its folder.

**Tested.** On the host. `exfat_host` changes the size of ten files in a folder of two blocks, and gives the disk each single block that was written, and all but that one. Every file is found every time; the version before this change loses one. The whole driver on a disk in memory (`vfs_test`), `driver_test` and `bounds_test` pass. `fsck.exfat` did not check the results this time. In QEMU, on a USB disk with blocks of 512 bytes and on one of 4096: 300 files with short and long names are made, all get another size and date, 50 are removed and one gets a longer name. After unmounting and mounting again every file is there with the same contents.

## 2026-12-28 - Searches - a program sees that a search failed

**Problem ([#6257](https://github.com/r5-operating-system/r5os/issues/6257)).** When a disk error stops a search halfway, BFS returns the error since #6249. `BQuery::GetNextRef()` and `GetNextEntry()` turned it into `B_ENTRY_NOT_FOUND`, which is also the normal end. A program could not know that files were missing. The POP3 part of Mail is one that asks: it keeps a message on the server when it is not sure that it knows all mail on the computer.

**What changed.** `GetNextRef()` returns the error of `GetNextDirents()` when that is below 0. `B_ENTRY_NOT_FOUND` still means the end. All file systems with searches give 0 at the end and an error otherwise; that was checked in the code of BFS, ramfs and packagefs. No program in R5 goes on asking until it gets `B_ENTRY_NOT_FOUND`, so none can stay in a loop.

**Limits.** Tracker's Find window does not say yet that the answer is not complete. #6257 stays open for that.

**Tested.** In QEMU searches by size and by name end as before, also one that finds nothing. The error itself was only read in the code: no disk error was made in QEMU.

## 2026-12-28 - Host tests - the file system tests run side by side

**Problem ([#6258](https://github.com/r5-operating-system/r5os/issues/6258)).** `scripts/quality/host-tests.py` ran the BFS and ext2 tests one after another, about 20 minutes on a computer with 12 threads.

**Change.**

- The BFS tests are a list of parts now (`bfs_parts()`). Each part runs in a process of its own, with a folder and a volume of its own, one per processor. Its output is printed in one piece. The folder of a part that failed stays in `generated/quality/bfs/parts`, and the report names it.
- The ext2 cases run in processes instead of threads, because the checksums in Python made the threads wait for each other. The table for those checksums is made once.
- `--part WORD` runs only the BFS tests with that word in their name.

**Tested** with 10 processes on 12 threads: BFS and ext2 together took 8 and a half minutes, while other work ran on the same computer. The list of passed tests has every test that the old script passed. One BFS part alone takes 22 seconds, building included.

## 2026-12-28 - Wi-Fi - the driver for MT7601U adapters cleans up after itself

**Problem ([#6236](https://github.com/r5-operating-system/r5os/issues/6236)).** `if_mtw.c`, the driver for USB Wi-Fi adapters with a MediaTek MT7601U, did not free its USB transfers when the adapter was unplugged. Reading the rest of its start and stop showed more:

- When the driver could not start the chip, it returned with its lock held and freed nothing. When it could not set up its transfers, it unlocked a lock that it did not hold.
- `mtw_parent()` could return with the lock held, and the next user of the driver then waited forever. That happened when the interface already ran, for example when a program turned promiscuous mode on. That mode was also never set, because the same condition stood there twice.
- Packets that waited to be sent were only freed when the interface was still up.

**Change.** The driver now does what `if_run.c`, its older relative, does in the same places: `usbd_transfer_unsetup()` at detach, one way out of a failed start, and an unlock on every way out of `mtw_parent()`. The file is now in `distro/kernel`.

**Tested:** it compiles. Not tested with an adapter: there is none here.
