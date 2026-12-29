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

## 2026-12-29 - Scale: lines have the same width everywhere (#6460)

**Problem ([#6460](https://github.com/r5-operating-system/r5os/issues/6460)).** At 125, 150, 175 and 250 % a line of one unit was one pixel in one place and two in another. A button, a text field or a window could have one thick side. The buttons on a window tab were enlarged bitmaps and looked soft or uneven.

**What changed.**
- A line of one unit has one width everywhere: 1 pixel at 125, 150 and 175 %, 2 at 250 %. This is done in app_server's painter, so it reaches all programs. It remembers the last lines and fills of a window, and gives the pixel that is left over next to a line to what touches it (`R5ThinLines.h`).
- The close and zoom buttons are drawn at the real size in R5, R5 Modern and Classic. The pixel left over inside a window border of one line has the panel colour.
- A window border that is drawn again in part is given to the decorator as a whole at these steps; the clipping leaves out the rest.
- At 100, 200 and 300 % nothing should change.

**Limits.** Points, very short lines, other pen widths, special drawing modes, transforms and masks are as before. The edge that the compositor draws along round window corners still rounds to the nearest pixel: 2 at 150 and 175 %. The table, the rule and all limits are in `docs/design/SCALING.md`, "Lines of one width".

**Mistakes on the way.** The first version gave the innermost line of a Classic border all spare pixels, 3 at 150 %. A limit of 256 remembered rectangles was too low: with the new tab buttons a part drawn again differed from the whole. It is 1024 now.

**Tested on the host.** `scripts/test-r5-thin-lines.cpp` at all seven steps, and with address and undefined behaviour sanitizers at the four uneven ones. It fails when the old way of drawing is put back. The changed files of app_server and the decorators were read by R5's compiler for errors. **Not tested:** a build, QEMU, a real screen, and the speed.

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
- **Tested:** in the `windows setup` workflow on GitHub's Windows (29 Dec 2026, `a669cd7f76`), with virtual disks and the firmware's variables as files. New there: an uninstall that stopped after the first partition, and one that stopped before Windows had its space back, both go on; an install that stopped after its last step is completed; a copy that runs goes at the restart and the new one stays; another system's entry with R5's number stays; every way to remove 10 elements from fs_shell's hash table; 199,955 made-up disks on which the largest size always fits; 2 GiB still to come gives 2,112 MiB less to choose; and `R5Setup.exe` works with 14 files that are no DLLs next to it. Three runs before it failed: two on `cryptbase.dll`, one on a wrong name in the build.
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

**Tested** in the `windows setup` workflow on GitHub's Windows (29 Dec 2026, `9f0440ce19`), with virtual disks. New there: a wrong `.xz` and `.iso` of your own are refused and stay, a right `.iso` is copied and has the release's checksum; a download folder open to everyone is emptied, a link in its place is not followed, and a journal's folder open to everyone is refused; an earlier journal is not written over; a start entry with a longer path and other capitals is removed, and the one of another disk's R5 stays. The install, the undo and the uninstall on the test disk still pass, with Windows' files unchanged. The screen shots show the tick boxes and "Minimum 4 GB". The first run stopped in the new test itself: it used `cmp`, which is not installed there.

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

**After the first look (QEMU, build `ac8bd8e45f`).**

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
- **Passed in R5's own kernel (QEMU, 28 Dec 2026, commit `b6b7b12f66`):** twice, with every check. On the `pc` machine with a 32-bit `edu` card: 21,146,305 rounds in 20 seconds, and the four readers found 6,578, 17,174, 17,470 and 6,850 entries, none of them wrong. On `q35` with OVMF and an AMD IOMMU that translates the test's card (`iommu_translate linux_layer_test`): 20,180,169 rounds, nothing wrong. The line `no range known` is gone. Not run: Intel's IOMMU, and a real card.
- **A buffer in a program's memory (`mmap`):** `r5_mmap.c` and `haiku/Mmap.cpp`, R5's own code. The driver puts pages there when the program touches them, while it holds the lock of the buffer, and takes them away in every program before it moves the buffer. The area is an ordinary one of the program: it can delete it, unmap a part, and share it with a child after a fork. When the driver goes, its areas go first. Four changes in the kernel go with it. `arch_vm_direct_map_set_pages()` gives loose pages a type of memory (`docs/KERNEL.md`). A page that a driver may take away at any time cannot be locked in its place any more, and its rights cannot be changed for a part of the area; no driver of today has such pages. A large read or write of a file that uses such memory goes through the file cache, where it would have failed. **Limits:** a lock between programs in such a buffer, uncached disk access to it and a debugger's look at it are refused, and a page that is not there gives `SIGSEGV`, not `SIGBUS`. Tested on a PC with `scripts/test-linux-layer.sh`: moves while three threads use the buffer, a fork, a hole in the middle, all types of memory. Ten faults were put in on purpose; the tests found eight, and the other two after the test was made stricter. The test for R5 also has files, locks and rights. **Not run yet:** the kernel's side and the changes in the kernel compile, but have not run.
- **A review of the kernel side of that part** (29 Dec 2026) found five points, all repaired before it ran anywhere. **Mistakes:** `set_area_protection()` gave write-combined and uncached pages the usual type again, so a page could have two types. The pages now go, and come back with the new rights and their own type; the calls that set one type for an area refuse such an area. Closing the last mapping gave types back without the lock that a driver's move of the buffer holds. A program could get a writable view of a read-only buffer with `clone_area()`; the kernel refuses that for these buffers now, and the layer remembers the rights. A fault asked for memory while it held locks and could not be ended; it now fails at once, lets go of the locks and tries again, and it ends when the thread is killed. The count of what still exists went down while code of the driver still ran; the kernel lowers it now, afterwards (`VMCache::SetLiveCount()`). Found with it: after `transfer_area()` a fork would have given the child an empty copy instead of the buffer. **Visible to programs:** a read or write of a file with a bad buffer and 64 KiB or more to go now makes a second pass through the file cache before it fails, and can return the part that did work. New tests: the type of every page after its rights changed, 300 mappings that end while the buffer moves, a writable clone that must be refused, and in R5 a look at the type of every page that is freed. The tests pass on a PC, where a stand-in plays the kernel; the kernel's own part compiles and has not run yet.
- **A second review** (29 Dec 2026) found two faults in those repairs. **Mistakes:** when the kernel's heap had nothing at once while a program touched a buffer, the fault said `B_NO_MEMORY`, and after a second the out-of-memory killer could close the largest program although there was memory enough. The layer now lets go of all locks, waits a moment and lets the program touch the page again. It ends when the thread is killed, and a copy by the kernel gives up after 10 seconds; only then it says `B_NO_MEMORY`. A driver that has no memory itself still says so. The table of a mapping was made before the driver had checked the size, so a program that asked for 1 TiB made the kernel try 2 GiB; it is made afterwards now. Found with it: a driver that asked for a page while few were free, as during a large file copy, got none, and in a fault that had the same result. The layer now waits up to two seconds for the page daemon, unless the driver said that it cannot wait. New tests for all three. They pass on a PC, and the kernel's side links; it has not run yet, and the end after 10 seconds has no test.
- **First run of that part in R5** (29 Dec 2026, by the lead, QEMU, commit 572ef1198f, so without the repairs of the second review): passed on pc without an IOMMU and on q35 with an AMD IOMMU that translates. Free memory was 35 and 54 MiB lower afterwards, and 15 MiB higher in the run before this part existed. **The cause is not known yet.** Reading the paths that give memory back showed no leak: the test counts its blocks, pages and mappings, and waits until every buffer is gone. To find out, the test now runs its parts in three rounds in one boot, and logs free, cached and needed memory after each part, before the start and after the program is gone. On a PC the layer keeps nothing more after the second round than after the first.
- **Three rounds of that test in R5** (29 Dec 2026, by the lead, QEMU, commit ba888419ef on the kernel of 572ef1198f): passed on pc without an IOMMU and on q35 with an AMD IOMMU that translates, with the repairs of the second review. Round 1 cost about 60 MiB, 23 MiB of it file cache; rounds 2 and 3 cost 3 to 4 MiB each. The 252 semaphores and 36 threads more, and those 23 MiB, all came in one part of round 1, and the log of both machines shows Tracker, Deskbar and the first-login script starting in that same part. So they most likely belong to the desktop and not to the layer; the next run has to confirm it. **Mistakes in the measuring:** the test waited for a Deskbar, which was there before the desktop was ready, and "needed" was always 0. The heap also keeps empty blocks and gives them back slowly, so a round could look like a leak. The test now waits until no program starts any more, and lists each program's threads and semaphores before, between and after. It then runs every part again on its own in three equal stretches, and has the heap give back what it can before each number. `scripts/linux-layer-memory.py` shows which part grows every time. On a PC no part leaves blocks or pages behind; the fence groups seemed to, until the test waited for work that they do afterwards. **Not run in R5 yet,** so whether the 3 to 4 MiB is a leak is still open.
- **A third review** (29 Dec 2026) of 572ef1198f to ba888419ef found nothing that is not given back, and three faults. **Mistakes:** the refusal of the kernel's heap still reached a driver that gives its pages their type itself, as TTM does while a program touches a buffer (`ttm_bo_vm.c`, `ttm_pool.c`), and the program would have crashed. `set_pages_array_wc()` and `set_pages_array_uc()` now try again for about two seconds, but not for who gives memory back or is being killed. `get_pid_task()` gave a task without a reference, so the caller's `put_task_struct()` could free one in use; `pid_task()` and `get_pid_task()` are two functions now. Found with it: both named the calling program whatever was asked, so a hang could get the wrong program's name; for another program they now say that it is gone. The wait for free pages went on for up to two seconds after a kill; it stops now, and a fault that failed for that reason no longer asks the kernel for memory. Written down: the kernel's table of pages with a special type does not shrink (12 MiB after 1 GiB at once), and the shell has to tell the layer when a program ends (`docs/design/GPU-LINUX-CORE.md`, section 7). New tests for the three faults. They pass on a PC and the kernel's side links; the end of the wait for pages can only be tested in R5, and that has not run yet.
- **All of it in R5 again** (29 Dec 2026, by the lead, QEMU, commit 8c090ba3b9): passed on pc without an IOMMU and on q35 with an AMD IOMMU that translates, now with Linux's own `dma-buf.c`, `dma-resv.c` and `drm_mm.c`. The kernel's heap and the stacks do not grow from round to round. Only the part with buffers in a program's memory lowers "free" each time, by about 3 MiB. **What it probably is, not measured yet:** page tables. Haiku gives every new area an address of its own, far from the last, a page table covers 2 MB of addresses, and `X86VMTranslationMap64Bit::Unmap()` does not free one; the kernel does that when the program ends. That part makes some 650 areas a run, so about 2.6 MiB. `linux_layer_buffers` is a short run that measures it: with areas of the program alone, without the layer, then with the layer in one program and in ten programs, with "free" after each has gone. The repeat of all parts takes 17 minutes and is now behind `linux_layer_repeat`.
- **R5's own `drm_device.h` and `drm_managed.c`** (29 Dec 2026): the description of a graphics card that DRM and its drivers share, and what goes away together with it. Linux's first has no free licence and its second is GPL-2.0, so nobody opened them for this; the fields come from what the MIT files use. One header serves `i915` and `amdgpu`, with and without the screen. Linux's own `drm_vma_manager.c`, which says which program may show a buffer, runs on the layer unchanged and is tested. The tests now take Linux's real headers from the checked list (`linux-core.py headers`), and refuse one that is not free. **Mistake:** until now the check of licences skipped everything in the folder of Linux's source. Limits: the other shared files and `i915` do not build yet, because ordinary kernel names are still missing. The new tests pass on a PC, and eight planted faults were all found. The driver for R5 builds and links; it has not run there yet.
- **The many small names** (29 Dec 2026): of the 1,114 kernel names that `i915` and the shared files call, 300 had no place in the layer; at most 137 are left. New are bits and maps of bits, fields of a register, text and numbers, sorting and lists that are read without the lock, variables that end by themselves, limits on messages, and the numbers of calls. All 22 shared files of Linux 7.3 (DRM and TTM) now compile on the layer; they are not linked or run yet, except for the three that are tested. `capable()` asks Haiku whether the calling program is root. What Linux has only to find faults (debugfs, reference tracking) is empty, and nothing of it is visible. Limits: `i915` itself does not build yet. What is left are mostly the options of its build, power and processor questions, and the parts of Intel's cards that are devices of their own. The tests pass on a PC and found all twelve planted faults; the driver for R5 builds and links, and has not run there yet.
- **Two results from R5** (29 Dec 2026, by the lead, QEMU, commit 1c04e750a0 on the kernel of 572ef1198f). First: R5's own `drm_device.h` and `r5_drm_managed.c`, and Linux's own `drm_vma_manager.c`, passed three rounds in R5's kernel, on pc without an IOMMU and on q35 with an AMD IOMMU that translates. Second: the 3 MiB that buffers in a program's memory cost each time are page tables, not memory of the layer. The short run on pc made 20,000 areas a step without the layer. At one address they cost 12 KiB, each 2 MiB further 80,160 KiB, which is 4 KiB an area, and at random addresses 67,028 KiB. 147,528 KiB came back when the program was gone. Ten rounds of buffers in one program gave 29,252 KiB back at its end; after each of ten programs one after the other, "free" stayed between 3,685,396 and 3,685,468 KiB. The heap went from 62,660 to 63,076 KiB over the whole run. One program can let its page tables grow this way for as long as it runs; that is in Haiku's kernel and is [#6393](https://github.com/r5-operating-system/r5os/issues/6393). **Limits:** QEMU only; no real card and no Intel IOMMU.
- **"There is no screen", and the rest of the names** (29 Dec 2026): two files answer for the screen code that is not built, one for every DRM driver and one for `i915`. Nothing in them can write a register. Linux 7.3's own DRM core now runs on the layer on a PC: a made-up card comes, programs open it, make and share buffers and fences, and the card goes while they use it. TTM builds and links, and is not tested. The layer also knows the processor, and what is not there. By hand, with a PC's compiler, 158 files of `i915`, the 25 shared files and the layer linked into one piece, with only functions of Haiku open; **nothing of `i915` has run**. The list of files missed three (`buddy.c`, `ttm_module.c`, `ttm_sys_manager.c`), because the script only knew exported names. Repaired. **A mistake:** the session that writes the layer opened 70 lines of Linux's `i915_trace.h` and two lines of its three `Kconfig` files, all GPL. Nothing was taken from them, and somebody else writes the replacement of `i915_trace.h`. **Tested:** on a PC, with checks for memory and races; 13 of 14 planted faults were found. The fourteenth leaves out a check of `pci_iomap_range()` that the next function makes too. Builds and links for R5; has not run there yet.
- **`i915` builds from this repository, and TTM is tested** (29 Dec 2026): `check-linux-layer-haiku.sh` compiles the 158 files of `i915` with Haiku's compiler and links them against Haiku's kernel; **nothing of `i915` has run**. The session that leads this work wrote the replacement of the GPL header `i915_trace.h`, from the calls in the MIT files. TTM, which decides where a card's buffers are, runs on the layer on a PC: buffers move, make room, go to files and come back, while programs use them. **Found and repaired:** the layer did not say that it is for x86. Linux's files built, but left out what only that processor needs: memory of another type was not kept for later, and caches would not have been emptied. The last bit of the number 0, which TTM asks for, had no fixed answer. Haiku's kernel and `i915` both have a `cancel_timer()`. And the test script only printed a mistake in arithmetic; now it fails. **Tested:** on a PC, with checks for memory and races, two rounds of every part, and planted faults. Builds and links for R5; these tests have not run there yet.
- **A review, and the first run of a driver on Linux's DRM in R5** (29 Dec 2026): it failed there without an IOMMU, because of the test. The part in which two programs share a buffer ran in a thread of the kernel, which has no program's memory; the stand-in for Haiku on a PC hid that. It now runs in a second program with memory and numbers of its own, and the stand-in refuses such a thread. With an IOMMU R5 did not reach its desktop (#5986), so there is no result; the script now says FAIL then and runs no tests. An independent review found six points, all repaired. The one that mattered: rounding 0 to the nearest (`DIV_ROUND_CLOSEST`) gave 1431655765 for a number without a sign, which `i915` uses for its clock speeds. The layer now asks Haiku's kernel for the processor, its clock, random numbers, `bsearch()` and clearing a program's memory, instead of doing it itself. **Tested:** on a PC, with checks for memory and races, and five faults put in on purpose were all found. Builds and links for R5; not run there yet.
- **The shell** (29 Dec 2026): `distro/graphics/gpu-shell/` answers R5's GPU calls on top of a core that is not R5's own: contexts, buffers and their addresses, jobs, waiting, sync objects, the fence page, sharing with app_server, sensors. It asks the core through `r5_core.h`, which names nothing of Linux. `scripts/test-r5-shell.cpp` gives the same random calls to R5's own core and to the shell: 40 series of 48,000 steps give the same answers. The README lists where the two differ on purpose. In a second test six programs with real threads use a card made with the layer, about half of them end in the middle of their work, and nothing of them is left. **Mistakes found by these tests or while reading for them, repaired:** a buffer kept a pointer to the program that made it after that had closed; an object of a closed file could still be signalled by another file's job; a job for a ring that had stopped still went to the core; the program was not told on its fence page that its last job was done, when that came by another file's job; a program could lose its file because the ring was full for 100 ms, although the card worked; the fence page did not show a new job that had waited for a place; and when two jobs ended while the shell looked for them, the later one could be reported first, so that the next chain of the program ran out of order and its result was wrong. That last one showed only with several copies of the test at once. **A limit found, not repaired:** jobs that wait in the queue take the places of their ring, so one program can keep ring 1 from all others for 15 seconds. R5's own core has the same rule; the test with threads keeps away from it. **Planted faults:** of 61 in the shell the first test finds 60, some only after it got special cases; the last one changes nothing that can be seen. Of 14 more, for the test with threads, one of the two tests finds 13, and the last one changes nothing either. `scripts/check-pr-policy.py` has a new check, `layer-inside`. The shell compiles with Haiku's compiler and links against the kernel. **It has not run in R5,** no real core is under it yet, and the list of buffers with a job is left out because it changes `r5_gpu.h`.
- **AMD's core on the same layer** (29 Dec 2026): `amdgpu` of Linux 7.3.11, without its screen code, compiles with Haiku's compiler and links against Haiku's kernel, 370 files with 4.7 MB of code, no GPL file among the 1,428 that the compiler read. Of these, 363 are Linux's own files of `amdgpu`. `scripts/linux-core.py` knows two drivers now, and the list is `docs/design/gpu-linux-core/amdgpu-7.3.11.tsv`. New in the layer, all R5's own: a row of bytes between threads, the slow bus on a card, tables of the firmware through Haiku's ACPI module, addresses in a row for TTM (Linux's file for that is GPL), and "there is no screen" for `amdgpu`. `docs/design/gpu-linux-core/README.md` says what is left out and what is missing: among others, nobody tells the core about wall power, and a card that is much too hot only gives a line in the log. A comparison by script with 20,496 files of Linux showed one loop in our new code that was too much like Linux's (`rb_add_cached()`); it is written again. **Tested:** on a PC, with checks for memory and races; of 47 faults put in on purpose the tests find 44, seven of them only after we made the tests stricter. **Nothing of `amdgpu` has run,** on a card or in R5, and the kernel did not change. The display choice for AMD is still open.
- **Floating point for AMD's screen code** (29 Dec 2026, `docs/design/gpu-linux-core/KERNEL-FLOAT.md`): AMD's Display Core calculates in the kernel in step L5. R5's kernel does not have to change: it keeps the registers in an interrupt and the settings per thread, and the layer already put right what a system call leaves. AMD's `dc_fpu.c` counts per processor, which goes wrong when a thread moves, so `r5_dc_fpu.c` counts per thread. **Tested on a PC:** twelve threads with different ways of rounding, that wait and begin again halfway, and AMD's own calculation for DCN 2.1 in twelve threads at once, the same to the bit each time; without the repair it comes to something else. **Passed in R5's own kernel** (29 Dec 2026, by the lead, QEMU, commit 43393aa822, first run): three rounds, with 70, 68 and 98 times that a thread was on another processor halfway. The kernel and a program come to the same bits, a program finds its own settings back and nothing of the kernel in its registers, and 13,096 bytes of the stack stay free during AMD's calculation. Nothing uses this code yet, and there is no screen code of AMD in the kernel.
- **AMD's driver with its screen code builds** (29 Dec 2026): `amdgpu` of Linux 7.3.11 with Display Core compiles with Haiku's compiler and links against Haiku's kernel: 963 files, 11.6 MB of code. **Nothing of it has run**, and nothing asks it for a picture yet. No image has it. Six more shared files of Linux are GPL and have an answer of R5's own; nobody opened them. Four files of the screen code have no licence text, in Linux or in the other places where we looked, and were not opened either. For the power module R5 has a header of its own, written from AMD's free files, and AMD's module is built as it is. For the registers of DCN 4.1 the build uses the list of umr, AMD's own MIT tool; for DCN 3.2.1 the same script gives exactly the 48,984 names and values of Linux's MIT header. The last part saves power on OLED panels of newer chips; that is not done. Protection against copying (HDCP) is not offered, and Linux's lists of computers whose panel needs something else are not there. `gpu-linux-core/AMD-START.md` says what R5 still has to write before a first start. **Tested:** the layer's tests on a PC, with checks for memory and races, among them the new small names; Linux's `i915` on a made-up card; and the builds of `i915` and `amdgpu` for R5.
- **AMD's driver behind R5's shell** (29 Dec 2026): `amdgpu` is connected to the same shell as Intel's driver, and the add-on `amd_gpu` starts it, **for every card from Vega on**. The engines and formats of a card come from `amdgpu`, not from a list of ours. **Nothing of it has run**, on any card, and no image has it. It is off unless `gpu_maker_core true` is in the settings of `radeon_hd`, and it leaves the card alone as long as `radeon_hd` is installed, because the two cannot share one. The screen would stay the picture of the computer's firmware. `radeon_hd` did not change. What the connections to Intel's and AMD's driver have in common is now one file. The layer now gives a driver only firmware that is on R5's list, with the right SHA-256. app_server copies pictures with an AMD card only on graphics 9.3; before, it went by the name of the driver. **Tested:** on a PC, with checks for memory and races: the layer with Linux's files and the check of the firmware, and Linux's `i915` with video on a made-up card. A damaged firmware file there gives no H.265, and drawing goes on; the list in that test is made up, like its files. The shell and R5's own core give equal answers. `i915` (with `intel_gpu`) and `amdgpu` (with `amd_gpu`) build and link for R5, no file refused by the licence check. No image was built with this, so app_server's change is not compiled yet. On a busy computer the test of TTM could write a buffer of the test before it to a file and fail; it now waits until that one is gone.
- **Memory is the limit for a program, not a number of buffers** (29 Dec 2026, in the shell, so for Intel's and AMD's own driver; `radeon_hd` and `intel_extreme` keep their limits): on the Intel test computer app_server crashed after 49 and 66 seconds with Intel's own driver. The log says `buffer limit 512 reached`: the shell still had the numbers of `radeon_hd`, 512 buffers for a program and 64 MB for one buffer. Now all programs together have half of the computer's memory, as in Linux, and the last 1 GB of that is only for app_server. A program that takes too much is refused, and the desktop goes on. A high stop stays, 32768 buffers with 8 GB, so that a program with a fault cannot fill the kernel. **Where the 1 GB comes from:** the most that a log shows for app_server is 679 MB, with five programs on a screen of 1920x1080 (#6383), and half as much again. That is one measurement on one screen size; the log now says each time that app_server holds 64 MB more than before. **The other line in that log,** `BO_CREATE refused, size`, came from the 64 MB: the check refuses only that or a size of 0, and Skia asked for a buffer of 102 MB in the same way on 16 December. The log does not have the size itself. Such a refusal is `B_NO_MEMORY` now, as in Linux, so Mesa can try another way. **Tested on a PC:** 9,000 buffers in one file, one program and two together that take all they can while app_server still gets its 1 GB, a program that pretends to be app_server, and everything given back; with `i915` on the made-up card a job with 5,000 buffers and a buffer of 102 MB. **Not tested:** in R5, or on a card. The limit counts per card, so two cards could lock all memory together (#6402).
- **The run in R5, and a second review** (29 Dec 2026): the tests of commit `79e845d308`, with the driver on Linux's DRM and the one on TTM, passed in R5 in QEMU, three rounds each, once without an IOMMU and once with an AMD IOMMU that translates. What the layer holds is the same after every round. An independent review found no crash, leak or fault with locks in the layer, and three weak places in its tests, all repaired. `scripts/check-linux-layer-haiku.sh` checked the licences only of what the cores read; now also of the layer, "there is no screen" and the tests. A signal that ended the second program at the wrong moment looked like a test that had passed. And the tests of TTM went on after a failure with a pointer that was not there, which in R5 stops the computer instead of writing FAIL. **Tested:** a GPL header planted in the layer, in "there is no screen" and in a test stops the build each time. On a PC 53 calls that were made to fail each gave a line FAIL and no crash. The repair for the signal compiles; it has not been tried with a signal. The new tests and the shell have not run in R5.
- **A review of the shell** (29 Dec 2026): six faults, none of them seen happening. Four are in R5's own core as well; that repair is its own change (#6396, #6397). In the shell only: a job that hung after its context was destroyed took the file, and with it the next context, or left a file that could make no context any more until it was closed. And a program could open the card again while the core was still forgetting it; a failed open, and a child that uses a file of its parent, were not counted. That mattered for no core yet. `team_gone()` in `r5_core.h` now promises that the program has nothing and cannot come back before it returns. The rule who is app_server is in one place for both cores, `r5_share.h`. The README names the calls that answer differently and was wrong about one: a lost file does not always say so in `SYNCOBJ_WAIT_LIST`. **Tested:** on a PC. The comparison of the two cores has a case for each repair and gives equal answers. It has more random rounds now, and those found one fault more, in both cores: the number on the fence page stayed behind when a job ended in the queue. Our test had allowed that difference. The earlier state of this branch also failed in 15 of 301 random rounds. The cases we looked at were faults of the test: it stopped the ring or moved the clock at a moment when the two cores may differ, as the README says. With those repaired, 1,500 of 1,500 random rounds pass. Of 30 faults planted in the new code and in the old places it touches, 29 give a failure; without the last one a page is only given back a little later. The race between closing and opening shows in the test with threads, after we repaired that test: at first it looked at the wrong program and saw nothing. The shell has not run in R5.
- **The repaired tests in R5** (29 Dec 2026): the tests of the layer, built from commit `1e804c5176`, passed in R5 in QEMU, on the image of `572ef1198f`: a pc without an IOMMU and a q35 with an AMD IOMMU that translates, three rounds each. The new parts for AMD's core ran too ("names for amdgpu"). What the layer holds was the same after every round, and no reader saw a wrong value. The kernel's heap after rounds 1, 2 and 3 was 72,384, 73,372 and 73,464 KiB on the pc, and 49,112, 52,524 and 49,704 KiB on the q35. **Not covered:** a signal that ends the second program, and the shell.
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

## 2026-12-27 - Media - the FFmpeg add-on builds with FFmpeg 8.1 (#6265)

**Problem.** Decoding video on the graphics card needs an FFmpeg with Vulkan. HaikuPorts has none, and the Media Kit add-on did not compile with FFmpeg 8.

**What changed.**

- `distro/ffmpeg` builds FFmpeg 8.1.4 for R5, LGPL-2.1-or-later, with library names and symbol versions of its own. The build takes `r5_ffmpeg` and `r5_ffmpeg_devel` by sha256.
- The six libraries go into `haiku_datatranslators`, next to the add-on, with FFmpeg's licence and notices. The update service never brings a package that a computer does not have, so a package of its own would not arrive.
- License info, About R5 and `THIRD_PARTY_NOTICES.md` name FFmpeg 8.1.4.
- **Saving sound works.** No program could save sound, with `ffmpeg6` either. FFmpeg refuses a frame of sound without a format and a channel layout, and the add-on gave neither. FLAC had no header data either, and AAC and AC-3 were refused before the start, because they want each channel by itself. The add-on now gives the format, converts the samples, and puts the header data in the file.
- **A large buffer of sound is saved whole.** FFmpeg's FIFO refuses more than 1 MiB, and the add-on did not look at its answer: a program that gave more in one `WriteFrames()` lost all of it without an error. The add-on now fills one frame of the codec at a time and returns an error when that fails. `scripts/test-media-encoder.sh` gives 3 MiB in one call to AAC, AC-3 and raw sound, and 1.5 MiB to FLAC.
- The changed files of the add-on are in `distro/media`. They no longer use `avcodec_close()` and the format lists that FFmpeg 8 drops. The same files build with FFmpeg 6.
- `BuildFeatures` takes `r5_ffmpeg_devel` when it is in the package list, and `ffmpeg6_devel` otherwise. The `ffmpeg6` lines stay in the list for the way back.
- The `haiku` package asks for `libvorbisfile` and `libharfbuzz`. `libmidi` and FreeType use them, but only `ffmpeg6` brought them to the image.
- `scripts/ffmpeg-formats.py` compares what two builds of FFmpeg can do. Nothing that the add-on can reach is gone (`docs/FFMPEG.md`).

**Tested.** On the host only. FFmpeg and the add-on compile and link with the R5 cross compiler, the add-on against both versions, with warnings as errors. The test with two FFmpegs in one process compiles, and each of its files asks for its own symbol versions. The add-on's own encoder and writer ran on the host with FFmpeg 6.1.5 and 8.1.4 and small stand-ins for the Media Kit. Before the repair every sound failed with both. After it, raw sound, FLAC, AAC and AC-3 in WAV, Matroska, AVI and Ogg play back with the right level, and MJPEG, MPEG-4, MPEG-1 and MPEG-2 do as before. With the large buffer, AAC, AC-3 and FLAC now give the same bytes as with small buffers, on both versions; before, nothing came out.

**Not tested.** No image, no QEMU, no playing or saving on R5. The test program has not run.

**Mistakes, fixed.** The first build of our FFmpeg had code under the GPL in it, although FFmpeg called it LGPL: the filters `perlin` and `codecview` use such files and `configure` does not check that. Both are out, and the recipe now reads the header of every compiled file. The same build used `libiconv` without naming it, because `configure` with `--disable-autodetect` looks for iconv in the C library only and goes on when it is not there. The recipe names the library, and a function without a library now stops the build. That build was never published. The two packages first had the vendor "R5 Operating System". `package_repo` takes only "R5OS" in the repository of the image and stopped the first build of R5 with them.

**Limits.** The end of a saved sound is missing, about a tenth of a second at most at 44.1 kHz (#6276). The update from Alpha 1 is followed in the code (`docs/FFMPEG.md`), not tried. The rules that fill the package ran with stand-ins, not in a build of R5.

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

## 2026-12-27 - GPU: RADV can see a video decoder, and r5-video-test (no driver has one yet)

**Problem ([#6265](https://github.com/r5-operating-system/r5os/issues/6265)).** RADV asks the kernel which videos the graphics card decodes. The R5 DRM library always answered "none", and R5's Mesa was built without H.264 and H.265.

**What changed.** This is the part of step A4 of `docs/design/VIDEO-DECODE.md` that needs no hardware.

- The R5 DRM library answers RADV's questions about the decoder from the table that the driver gives. It does so only while the video ring takes jobs. R5's drivers have no such ring, so the answers are the same as before.
- `distro/mesa/build-radv.sh` builds Mesa with `-Dvideo-codecs=all_free,h264dec,h265dec`. Mesa's encoders for H.264 and H.265 and its VC-1 decoder stay out. On Intel nothing changes: ANV only offers video with its own debug switch.
- New program `r5-video-test`. It prints which formats and sizes Vulkan offers. Without a video engine it says "no video engine" and stops with exit code 2.
- `scripts/hw-trace/make-video-tests.sh` makes the ten test videos with the checksum of every picture. `make-damaged-videos.sh` makes 25 damaged ones from them (cut off, wrong bytes, lost packets, no first key frame, another size halfway) for the fallback of step A5.

**Limits.** The Mesa and libdrm packages have not been rebuilt or uploaded, so an image does not have these changes in Vulkan yet. `r5-video-test` does not decode; that needs R5's own FFmpeg.

**Tested.** The library on a stand-in kernel, four times: a driver without the table, with only ring 0, with a video ring, and with a video ring that is off. `r5-video-test` on a stand-in Vulkan loader, six cases, and cross-compiled for R5. RADV, ANV, Lavapipe and EGL compile with the new option in a folder of their own. FFmpeg on Linux decodes all damaged videos without a crash or a hang. In QEMU R5 starts, GLTeapot runs, and `r5-video-test` says that there is no video engine and stops with 2. Not tested: real hardware.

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

## 2026-12-27 - Input - closing a device ends every wait, and loses no key

**Problem ([#6238](https://github.com/r5-operating-system/r5os/issues/6238), [#6237](https://github.com/r5-operating-system/r5os/issues/6237)).** A program can wait for a report from an input device in one thread, and close the device in another. With a touch screen or touchpad on I2C, and with the mouse of Hyper-V, nothing woke the thread that waited. It stayed until the next touch or movement. On I2C one thread watches the interrupt line for all programs that use the device. When that thread was interrupted, for instance because its program was stopped, the others were not told and waited for nobody.

With a Bluetooth keyboard it was the other way round. Each close put "canceled" over the last report, also when another program had just been told about that report. Its key was then lost.

**What changed.** `bluetooth_hid`, `i2c_hid` and `hyperv/hid` do what `usb_hid` does since #6230. A close first marks the handle, and wakes the readers only when a thread uses that handle. The last report stays as it is. `MaybeScheduleTransfer()` gets the value that `HIDReport::WaitForReport()` looks at, so the thread at the interrupt line of `i2c_hid` sees the close as well. When it leaves, also after a report that could not be read, it wakes the others and one of them takes over.

A report could also be lost without a close. While a key is held, the driver stops waiting at each repeat, and what came in before the next wait went to nobody. When that report said that the key was let go, the key went on repeating until the next one. The same could happen when a keyboard and a mouse share one input. Keyboards, mice, game controllers and tablets now keep the last 32 reports, as touch screens did already (`HIDReport::KeepReports()`), and at most 64 KB. When two handlers read the same report nothing is kept, because one would take it from the other. Two programs that read the same mouse directly now share its reports; `input_server` is the only one that does so in R5.

**Tested.** On the host, with sanitizers: `scripts/test-touch-hid.cpp` now also has a keyboard and a mouse on one input, with reports that come in while nobody reads. The four drivers compile. In QEMU a USB keyboard, mouse and tablet work: 73 letters typed in a second and a half all arrive in order, a key that is held repeats and stops when it is let go, and a window can be dragged. **Not tested:** I2C, Bluetooth and Hyper-V devices; QEMU has none of them.

## 2026-12-28 - Wi-Fi - the driver for MT7601U adapters cleans up after itself

**Problem ([#6236](https://github.com/r5-operating-system/r5os/issues/6236)).** `if_mtw.c`, the driver for USB Wi-Fi adapters with a MediaTek MT7601U, did not free its USB transfers when the adapter was unplugged. Reading the rest of its start and stop showed more:

- When the driver could not start the chip, it returned with its lock held and freed nothing. When it could not set up its transfers, it unlocked a lock that it did not hold.
- `mtw_parent()` could return with the lock held, and the next user of the driver then waited forever. That happened when the interface already ran, for example when a program turned promiscuous mode on. That mode was also never set, because the same condition stood there twice.
- Packets that waited to be sent were only freed when the interface was still up.

**Change.** The driver now does what `if_run.c`, its older relative, does in the same places: `usbd_transfer_unsetup()` at detach, one way out of a failed start, and an unlock on every way out of `mtw_parent()`. The file is now in `distro/kernel`.

**Tested:** it compiles. Not tested with an adapter: there is none here.

## 2026-12-27 - ramfs - a write into shared memory is no longer lost

**Problem ([#6273](https://github.com/r5-operating-system/r5os/issues/6273)).** ramfs keeps the shared memory of programs. When a program wrote to a part of a file that had no memory yet, while another thread read the same part through a mapping, the write could disappear without an error. The write filled a page of its own and put it in the cache afterwards. In the meantime the page fault of the other thread had put an empty page at that place. The second page was refused without a message, so the data was gone and the page was never given back.

**What changed.** `cache_get_pages()` puts a new page in the cache before it is filled, marked busy. A page fault then waits for the data. `cache_put_pages()` only has to take the mark off. After a write that failed halfway the new pages stay, and are zero where nothing was written, as an empty part is. The RAM disk uses the same two functions and is repaired with it.

**Tested.** In QEMU. A test writes 256 KB to a new file while a second thread reads the same pages through a mapping, 3000 times. The version before this change lost data in 2784 of them, the new version in none. A write from a mapping of the same new pages, and one with a buffer of which half does not exist, do what they should. All parts of the ramfs test of the entry below still pass. On a RAM disk: raw writes across pages, BFS with four writers at a time, `fstrim`, and a flush to its file. After that the RAM disk was made again from the file, and all files were the same.

## 2026-12-27 - DVD - attributes that are open, removed or moved stay safe

**Problem ([#6260](https://github.com/r5-operating-system/r5os/issues/6260)).** When R5 runs from a DVD, a layer in the kernel (`attribute_overlay`) keeps the attributes of files. An attribute that was open and then removed was used after its memory had been given back. The same happened to an attribute that moved to another file. There was no lock, so two programs could move the same buffer at the same time. There was no limit on the size, and a read behind the end gave an error.

Reading the rest of the layer showed more. The entries of the attribute file on the disk were trusted, so a damaged disk could make the kernel read outside the buffer. The step from one entry to the next was one byte too short, compared with what `generate_attribute_stores` writes. So only the first attribute of each file on such a disk was right. After an error the layer could go on with half a list. A program that removed attributes while it listed them missed every second one, and a move that failed could lose the attribute.

**What changed.** An attribute has a reference for the list and one for each program that has it open. One lock per volume protects the attributes; it is not held while the disk is read. `IsValid()` checks each entry before it is used. A move changes nothing until everything that can fail is done. An attribute can be 1 MB. A write past that gives `E2BIG`. An open list moves along when an entry before it goes away.

The independent review found three older faults. A program that asked for a list of attributes with a very small buffer made the kernel write past that buffer. Each time the attributes of a file were read, three nodes stayed in memory. The size of the attribute file came from the disk and had no limit; it is 16 MB now.

**Limits.** Only the layer for a DVD. Attributes that a program writes there are only in memory. They are gone after a restart, and earlier when the kernel lets go of a file that nobody uses.

**Tested.** The host test has the entries of a disk, cut off at each length, the limit and reads at and behind the end. It passes with the address sanitizer. In QEMU with an ISO made for this, mounted as `iso9660:attribute_overlay`: the three attributes of a file are right, eight threads read 200 files at once, and six damaged attribute files give no attributes and take new ones. An open attribute can still be read and written after it was removed. A list with a buffer of 1 to 59 bytes stays inside it. Six threads that write, move and remove while four others list did 37,000 rounds without a wrong byte, and the disc can be unmounted afterwards. With `write_overlay` in between, attributes on the disc itself are not seen ([#6280](https://github.com/r5-operating-system/r5os/issues/6280)); that was so before. Not started from a DVD.

## 2026-12-27 - ramfs - a search stays right while files come and go

**Problem ([#6269](https://github.com/r5-operating-system/r5os/issues/6269), [#6261](https://github.com/r5-operating-system/r5os/issues/6261), [#6259](https://github.com/r5-operating-system/r5os/issues/6259)).** A search on a ramfs volume keeps its place in an index between two results. When the file at that place was deleted, the next result was read from memory that had been given back. ramfs has `Suspend()` and `Resume()` for this, but nothing called them. Calling them would not have been enough: the iterator of the tree also remembers the node after the current one, a removal skipped or repeated a file, and the volume walked a list of listeners that changed under it.

Other faults were near it, all of them older. An attribute that was written only in part did not tell its index. An attribute that grew past 1024 bytes in a second write made the whole volume hang: `_SwitchToCacheMode()` held the lock of the cache while it called a function that takes the same lock. When memory was short, the kernel used a NULL pointer. A search for one exact value could miss files with that value, because `FindFirst()` stopped looking below a file with another value. A float attribute that is not a number could break the order of its index. When the data that a program writes was not in memory yet, for example a mapped file, ramfs put zeros in the program's memory and wrote those. And two debug calls used the address of a program without checking it, so any program could stop the kernel.

**What changed.** Each index now knows every search that is open on it, and moves it on before a file, a link or an attribute goes away or changes its place (`_MoveIterators()`, `EntryUnlinked()`). No memory is needed for that, so it cannot fail. The iterator looks up the next node again when it moves. The listeners per file and per name are no longer used, and `Suspend()` and `Resume()` of the index iterators are gone. `ramfs_read_query()` takes the write lock, as packagefs does. `Attribute::WriteAt()` tells the index after a write that failed halfway. `DataContainer` stays with the small buffer when it cannot make a cache, and a new file that gets no cache is not made. It moves its data without the lock of the cache. `_DoCacheIO()` brings the memory of the program in and keeps it there before it tries again, as the file cache of the kernel does, and a write starts again from its beginning. `FindFirst()` and `FindLast()` go on to the bottom of the tree. A value that is not a number has one fixed place, after all numbers. A node that could not be added to its folder is given back through the VFS when the VFS knows it, and a rename that fails puts the file back in its old folder instead of the new one. The two memory caches of the kernel set what their destructor uses before they can fail. The two debug calls are removed; nothing used them.

**Limits.** A file that is renamed, or changes its size, date or attribute, during a search can still be found twice or not at all, depending on where it goes in the index. The paths for too little memory were read and not run.

**Tested.** In QEMU, on a ramfs volume, with a test that deletes, renames, resizes and changes files while five kinds of searches are open, also from four threads. The version before this change stopped the whole kernel in the search test and with an attribute that is not a number, and it hung with the attribute that grows. Of the files with one exact size it missed up to 65 of 66. The new version passes every part, and the two debug calls are refused. The searches with two conditions and the index test of the entry below still pass on BFS and ramfs. The zeros from memory that is not there yet were found by reading: writing 60 mapped files is right with the new version, and was also right with the old one in this test.

## 2026-12-27 - Buttons - the blue button is also as high at 125 percent

**The problem.** At a text size of 15 points (125 percent) the blue main button was 2 pixels lower than the plain button beside it. At 12 points they were equal since [#6063](https://github.com/r5-operating-system/r5os/pull/6063). Seen in TowerUp's New tower page, measured in a screenshot: 36 pixels for the plain button, 34 for the blue one.

**What changed.** `BAccentButton::_FaceFrame()` took the frame insets of the control look and left one pixel for the edge. Those insets grow with the text (2 becomes 3 at 15 points), but the control looks draw the face one pixel inside the frame at every size. The blue face now does the same.

**Limits.** With the text size of 12 points nothing changes.

**Tested.** Measured in QEMU on TowerUp's New tower page at 15 points, in R5 and in R5 Modern: both buttons go from line 678 to line 713.

## 2026-12-27 - GPU: the interface can use more than one ring (no driver offers one yet)

**Problem ([#6265](https://github.com/r5-operating-system/r5os/issues/6265)).** The part of a graphics card that decodes video takes its work through a ring of its own. The R5 GPU interface, the common core and the R5 DRM library only knew ring 0, the graphics ring, and each file had one queue. A long video job would have held back the window that shows the video.

**What changed.** This is step A2 of `docs/design/VIDEO-DECODE.md`. `docs/GPU-ARCHITECTURE.md`, "More than one ring", has the details.

- `GET_INFO` ends with a table of the rings and the video formats. It stands after the vendor block, so nothing in front of it moves and the published libdrm package keeps working.
- Each file has a queue per ring. Each ring next to ring 0 has 16 of the 64 job places, and ring 0 has the rest. Without such a ring, ring 0 has all 64, as before.
- The fence page's `retired` stops before the oldest job of the file that still runs, on whichever ring. The present mark and the buffer fences remember the last job for each ring.
- The watchdog, the busy time and the list of clients count per ring. Before a reset after a hang, and before the GPU goes off, the driver must stop the engines of the other rings. If one does not stop, the reset is not tried, the GPU stays off, and no memory that a job may use is given back until the restart. A fatal error of the graphics engine is blamed on a job of the graphics ring.
- app_server reads a present mark again after each wait, until every job on the image is done. With jobs on two rings the later one can finish first, and the image could have been shown, or given back, while its copy still ran. The thread that gives overtaken images back now goes on to the next one after a wait that succeeded, also with ring 0 alone; before, it left that to the next refresh. Each wait has its full second, and it stops at the first one that times out.
- A driver that has another ring fills eight new entries at the end of `r5_gpu_backend.h`. The entries of ring 0 are the same, and so are the GFX9 sequences.
- The R5 DRM library sends a video job to the ring that the table names, and refuses it when there is none. `r5gpuinfo` prints the table.

**Limits.** No driver offers another ring, so nothing about videos changes yet, and every other ring number is refused as before. Intel's driver does not give the table. The reset of one engine alone comes later (step A6). The R5 DRM library in the image is a package; the new library code is used after the next build of that package.

**Tested.** On the host only: `scripts/test-r5-rings.cpp` (new) runs the real core with a driver that has a second ring; it fails for each of 22 rules that was broken on purpose, one at a time. A review of the first version found seven mistakes; each has a test now. `scripts/test-r5-sched.cpp`, `scripts/test-r5-libdrm.c` (without the table, with ring 0 only, and with a video ring), the fence page and Intel library tests, and the other host tests in `scripts/` pass. The three kernel files and `CompositorShare.cpp` pass a syntax check with the R5 compiler. Started in QEMU with the desktop drawn by the processor: the desktop, WavePebble 3D and GLTeapot side by side, and two WavePebble 3D without v-sync work as before, with no fence timeout in the syslog. QEMU has no supported GPU, so the kernel part has not run on hardware yet.

## 2026-12-27 - Searches - a search for a name and a size finds its files

**The problem.** A search with two conditions could find nothing when one of them was the size or the date of a file, although the file was there ([#6264](https://github.com/r5-operating-system/r5os/issues/6264)). `((name=="a")&&(size==0))` found nothing, and `((size==0)&&(name=="a"))` found the file. The first one happens when the search goes through the names and compares the size with each file. There the parser did not say how long the size is, so every size looked smaller than what was asked: `==`, `>` and `>=` found nothing, and `<` found every file.

A search that was closed before its end also lost a small piece of kernel memory each time, on the volumes of packages and in ramfs ([#6244](https://github.com/r5-operating-system/r5os/issues/6244)). BFS had a repair of its own for that since #6249.

**What changed.** `QueryParser.h`, which BFS, packagefs and ramfs share, is now in `distro/kernel`. `Equation::Match()` sets the length for `size` and `last_modified`, and the destructor of the query gives its place in the index back. The two workarounds in `Query.cpp` of BFS are gone: the `Rewind()` in the destructor, and the rule that a damaged index of sizes or dates counted for a search that does not go through it.

Removing an index of ramfs had two faults that go with this. Only the first of the open searches heard that the index was gone, so with the new destructor another one would have used freed memory when it closed. And the loop over the attributes in the index never went on to the next one: with one file in the index it did not end. Only the administrator can remove an index. Both are repaired, also in the two built-in indices that had the first loop. Two older faults showed once removing an index ended. An index for numbers also has attributes of another size, for example a new one that is still empty, and those were not told that the index was gone. The next write to such an attribute used freed memory. The index now knows every attribute that points to it. The memory of the tree with the entries was also never given back.

**Limits.** A search on ramfs can still read memory of a file that is deleted at the same moment ([#6269](https://github.com/r5-operating-system/r5os/issues/6269)). That is older and has nothing to do with this change.

**Tested.** On the host, in `bfs_shell`: twenty new questions, each condition first and second. With the old file eleven of them get the wrong answer, with the new one none. The other BFS host tests pass, and those that end a search early no longer report lost memory. In QEMU (AMD64), 27 Dec 2026, on BFS and on ramfs, with this change and without it: seven searches with two conditions, and an index removed while three searches use it, then writes to the attributes, then 300 times making, filling, searching and removing an index. With the change all of it passes on both. Without it, a search for a name and an old date gives a file it should not on BFS, and on ramfs the test never comes back. packagefs was only read. An independent review found the faults in the index of ramfs, and a last round found no others.

## 2026-12-27 - A plan for playing videos with the graphics card

**Problem ([#6265](https://github.com/r5-operating-system/r5os/issues/6265), [#5282](https://github.com/r5-operating-system/r5os/issues/5282)).** The processor decodes every video in R5. The video engines of the AMD and Intel graphics are not used.

**What changed.** Only documents. `docs/design/VIDEO-DECODE.md` describes the whole way of a picture, from the file to the screen: what there is, what each chip can decode, the kernel drivers, the R5 GPU interface, the Media Kit, licences, steps and risks. AMD comes first, then Intel. The owner chose on 27 Dec 2026: H.264 and H.265 are built into Mesa next to the free formats; R5 builds its own FFmpeg 8.1 with Vulkan; the firmware and the stop of AMD's video engine may be added around the fixed GFX9 sequences, without changing an existing step; Intel gets the GuC and HuC firmware from the start, for H.265.

**Limits.** Nothing is built or measured. The Linux recordings that must come before the code are described in the document and have not been made. Neither chip can decode AV1.

**Tested.** Nothing to test. The facts come from the sources of Linux, Mesa and FFmpeg that the document names, and from the headers of the firmware files.

## 2026-12-27 - Appearance Kit: a segmented control takes the size a program asks for

**Problem ([#6252](https://github.com/r5-operating-system/r5os/issues/6252)).** `BSegmentedControl` always gave its own size to the layout. `SetExplicitMinSize()`, `SetExplicitPreferredSize()` and `SetExplicitMaxSize()` did nothing, while every Haiku control looks at them. TowerUp asked for 152 pixels for its speed buttons and got 99.

**What changed.** The three size calls go through `BLayoutUtils::ComposeSize()`, as in `BAccentButton`. With `SetEqualWidths(true)` a wider size is shared among the segments. Without it, the segments keep their own width and the rest of the well stays empty; the header says so.

**Who notices.** In this repository only the tabs on the page of an app in Appsolutely ask for a size of their own. They can only get wider in a narrow window. No other control changes.

**Tested.** A small program that asks a control for its sizes ran in QEMU on the build before and on the build with this change. With a minimum of 300, a preferred width of 320 and a maximum of 340 the control said 93 before, and says 300, 320 and 340 now; without a size of its own it says 93 in both. The page of an app in Appsolutely looks the same in both at the normal window size, because the tabs already get 347 pixels there and ask for at least 300. A narrower window was not looked at, and no other screen with this control was opened.

## 2026-12-27 - BFS: after a power cut a file no longer shows old contents of the disk

**Problem ([#6124](https://github.com/r5-operating-system/r5os/issues/6124), [#6248](https://github.com/r5-operating-system/r5os/issues/6248)).** What a program writes stays in memory for a while. The size of the file could be on the disk before its contents. After a power cut in between, the file had its new size, and the new part showed whatever those blocks held before: parts of deleted files, possibly of another person.

**What changed.** The disk gets the size of a file only when the contents up to there are on the disk.

- **A file that gets longer** keeps its old size on the disk until its contents are written. That happens after about 3 seconds, and at once with `fsync()`, a sync, or an unmount. A file that is written all the time is saved again every 3 seconds. After a power cut the file is shorter, and what it has is right. This goes for large attributes and long links too.
- **A file that takes the name of another one**, the way most programs save, is written before it gets that name, and so are its large attributes. That is also done when only a part was changed after its size was saved, like the header of a zip file or a picture. After a power cut there is the whole old file or the whole new one.
- **A file that is emptied and written again** is saved as soon as it is closed. A power cut in the short time before that leaves a part of the new contents, or an empty file.
- **Reading a file while another program makes it longer** gives zeros or the new contents, and no longer what the blocks held before.
- **The size and the date of a file go to the disk together with the indices.** Before, a file could have a new size and date on the disk while the indices had the old ones. When that file was deleted after the next start, its old entry stayed in the indices for good. That also goes for a file that a program opens and empties, before anything is written to it. It happened at a normal shutdown too: the kernel writes a small file (`r5-shutdown-trail`) after the last sync, and deletes it at the next start.
- **Deleting a file that was new at a power cut** gives back all of its blocks. Such a file has the size 0 and can have blocks already.
- **A large attribute that is opened and emptied** leaves the index with its old value. That value stayed in the index for good, also without a power cut.
- **After a change that failed**, a file does not say any more that it is longer than what the disk will have.
- **A disk that takes no writes any more** does not stop a sync or an unmount: each file is tried once, and after 8 failures in a row the rest is not tried. The sync returns the error. The syslog says how many files are shorter on the disk than programs made them. A rename goes on, and the syslog names the file.

The disk format is the same: older versions of R5 and Haiku read these volumes as before.

**Limits.**

- After a restart the log can still be replayed. That is harmless: `fsync()` puts a change in the log first, and the boot volume is not unmounted at a shutdown.
- After a power cut a file that was open can have an older date.
- A search by size finds the new size of a file a few seconds later than before.
- Saving a file over an old one takes about 1 millisecond more, because the contents are written first: in QEMU 1000 times took 1.1 seconds instead of 0.2. Copying 5000 or 15,000 small files, copying 300 MB, and saving with `fsync()` take as long as before. Saving the sizes of 15,000 files while 15,000 others are made takes 9.0 seconds in the test shell. It was 18.7 seconds before the list was changed.
- A large attribute with an index can differ from that index after a power cut, as before ([#6263](https://github.com/r5-operating-system/r5os/issues/6263)).
- Changing a file in place, without giving it the name of another one, is as it was: after a power cut a part can be new and a part old.

**Tested.** With the host tests of BFS and ext2 (`host-tests.py --only bfs,ext2`): 352 passed, none failed. The new tests write on a volume that is full of one letter, stop the disk after each write, start again, and look for that letter in the files. They do this for a file that gets longer, that is cut, and that replaces another. Others have a page that cannot be written, a disk that is gone, too little memory, and a program that reads while another writes. Each of 45 parts of the change was changed or left out once. A test failed 44 times. The other one is what `checkfs` puts in the size index when it has no memory for its list, and that has no test. The test shell has no threads, so two more parts have no test: waiting for the lock of a file without holding the journal, and an attribute that another program replaces while it is emptied. The tests found two mistakes in this change before it was done. After a transaction that failed, the size index did not get the new size. And a program that watches a file did not hear at its close that it was longer. The files compile for R5. In QEMU, against the build before: QEMU was stopped three times while a program saved files on a disk full of old text. Before, the saved document had old disk contents in 2 of 3 tries. Now in none of 3, and `checkfs` found nothing. After two restarts with thousands of new, renamed and deleted files, `checkfs` found nothing either. When a USB disk was pulled out during a copy, the volume was unmounted, and the syslog had the number of files. Not tested: a real disk, or one that keeps writes in its own cache.
## 2026-12-27 - checkfs: only an administrator can start it, and change the boot block

**Problem ([#6254](https://github.com/r5-operating-system/r5os/issues/6254)).** Any program that could open a folder on a BFS volume could start `checkfs` on it, with repairs. That also locks the volume for everybody until the check ends. It could write next to the superblock as well, where the code is that starts the computer. BFS did not ask who did it. `checkfs` talks to BFS itself, not through the system call for repairs, which did ask.

**What changed.** BFS does these four calls for root only: start a check, check the next file, stop a check, and change the boot block. That includes a check that repairs nothing. `checkfs` without `sudo` now says "Only an administrator can check or repair a volume. Use "sudo checkfs"."

**Limits.** A standard account cannot run `checkfs -c` any more, also not on its own USB stick. The installer runs `makebootable` as root and is not affected. DriveSetup does not use these calls. `fstrim` is still open to everybody: it only tells the disk which blocks are free.

**Tested.** On a host, in `bfs_shell`: another user gets "not allowed" for each of the four, before and during a check of root, and nothing on the volume changes. Root can still do all four. Each of the four was left out of the change once, and the test failed each time. BFS and `checkfs` compile with the cross compiler. In QEMU: `checkfs -c /boot` as a standard user gives the text and the status 1, and as root it works. Not tested: a real disk.

## 2026-12-27 - Attributes in memory no longer show old kernel memory

**Problem ([#6253](https://github.com/r5-operating-system/r5os/issues/6253)).** Some file systems keep attributes in kernel memory. A program that wrote behind the end of such an attribute could read back what was in that memory before. This was so on ramfs (up to 1 KB; `/var/shared_memory` is one, and everybody can write there) and on the layer that holds attributes when R5 runs from a DVD. On a music CD it needed a write that fails. BFS does this right already, and so do the files on ramfs. A write to an attribute on ramfs close to the largest possible position went outside its buffer, which in the kernel is a crash. And somebody who made a file there almost as long as the largest number took all free memory from everybody, until the file was gone. Haiku has all of this too.

**What changed.** ramfs, `attribute_overlay` and `cdda` fill the whole new part of an attribute with zeros. ramfs refuses a write or a size that goes past the largest number, and a negative size. The kernel refuses to set aside more memory than the sums can hold (`vm.cpp`).

**Tested.** On a host, with the code of the three file systems and a `malloc()` that never gives empty memory: writes behind the end, two holes, longer again after a cut, and a write from a buffer that is not there. Each of the seven parts of the change was left out once, and the test failed each time. All three compile with the cross compiler. In QEMU, with a file in `/var/shared_memory`: 200 attributes with a gap showed no old memory. A file of the largest possible size is refused; before, it was given, and the desktop stopped for lack of memory. Not tested: a DVD or a music CD.

## 2026-12-27 - BFS: a damaged index no longer stops you from saving, renaming or deleting files

**Problem ([#6093](https://github.com/r5-operating-system/r5os/issues/6093), point 1).** An index is the list that searches use, for example of all names or sizes. When a block of one was damaged, every change that had to go into it failed: with a damaged `name` index no file could be made, renamed or deleted on the whole volume.

**What changed.** The owner's choice: go on working until `checkfs` makes the index again, and accept that searches can miss files until then.

- The first change that finds the damage is taken back as a whole and made again without that index. From then on the index is left alone, so there is never half a change in it. That is also written on the disk, in the header of the index, together with that change. So the next start and `checkfs` know it, also after a power cut. An older R5 or Haiku sees an index that it cannot open. The syslog says it once for each index: `The index "size" of volume "Data" is damaged (...). It is not changed any more, and queries can miss files. Run checkfs to make it again.`
- This goes for making, deleting and renaming files, folders and links, for writing and removing attributes, and for the size and date of a file.
- `checkfs` always makes such an index again, also when its blocks can be read again by then.
- **A search can miss files, but gives no wrong ones.** On an index that is left alone it looks at each file whether it still has the value from the index, also after a new start. When a search comes to damage, the program gets an error at the end of the answer, and the syslog says that files can be missing. There is no error when another part of the search already gives all files.
- **Too little memory or a full disk is not damage.** The change is taken back, the program gets the error, and the index stays in use. The same goes for too little memory while an index or an attribute is looked up: that no longer counts as "there is none". When an index cannot be opened, or the folder of the indices cannot be read, that is tried a second time. One failed read inside an index does mark it.
- An index with the name `size`, `name` or `last_modified` but with another type no longer stops the work. Files are left out of it. (An unsigned 64-bit `size` or `last_modified` index is kept up to date, as before.)
- When `checkfs` is stopped halfway, an index that it had not finished stays marked. The next `checkfs` makes it again.
- `resizefs` refuses while an index is damaged, and says to run `checkfs` first.
- Live queries hear of a change when it is made, and no longer of one that is taken back.
- When `checkfs` cannot put a file in an index, the syslog has the name and the number of that file, so that a person can replace it.
- After a repair the volume reads the folder of the indices again. It kept an older copy of it in memory.

**Also fixed, found by the new tests.** With too little memory while a deleted file was cleaned up, half of that was kept: its attributes could stay in an index while its blocks were given to another file. Now all of it is taken back, and `checkfs` cleans it up. A failed write to a large attribute kept that attribute in use, so the volume could not be unmounted. A search that stopped before its end lost a little kernel memory (for `packagefs` and `ramfs`: [#6244](https://github.com/r5-operating-system/r5os/issues/6244)), and so did unmounting a volume after a transaction that changed nothing. When the block of a file could not be read, BFS went on with what happened to be in memory at that place. When that happened just after a change was taken back, a file or attribute could be deleted that was still in its folder. When the old value of an indexed attribute cannot be read, writing it fails now, and removing it marks the index: the old value used to stay in the index without a word.

**Limits.** The mark needs one block that can be read and written. When that fails, it is tried again with a later change and at each `sync`, and the syslog says that `checkfs` has to run before the next start. If the power goes before it works, the index looks whole while it is behind. When a block of the folder of the indices cannot be read, twice in a row, the work goes on without the indices in it. There is no mark then, because BFS does not know where they are. The syslog says once to run `checkfs`. When the block can be read again later, `checkfs` finds a new file that is not in an index, but not an attribute that has another value by now. Nothing is written in an index when `checkfs` found that a file uses the same blocks, or when its blocks have the header of a folder. Programs that use `BQuery` still see the error of a search as a normal end ([#6257](https://github.com/r5-operating-system/r5os/issues/6257)). When a file with several attributes is deleted and one of their indices turns out to be damaged at that moment, a live query can hear twice that the file is gone.


**Tested.** With the host tests of BFS and ext2 (`host-tests.py --only bfs,ext2`): 329 passed, none failed. The new tests damage each index in several ways, and then make every kind of change, with each change once as the one that finds the damage. They also take away the memory at every step, and fill the disk. Each part of the change was left out once, and a test failed each time, except for four: the special files that the test shell cannot make, one that only saves an extra try, one that only gives another message, and too little memory at the moment that `checkfs` stops halfway. A test also stops the disk after each write, and compares the index with the files. The files compile for R5. In QEMU, on a USB disk: the root block of the indices `size` and `last_modified` was overwritten, and in a second run that of `name`. 300 files were made, 300 renamed, 300 deleted and 300 made longer without one error, also after a new mount. `checkfs` made the indices again, the searches were whole after it, and a second `checkfs` found nothing. Not tested: a real disk with a bad block.

## 2026-12-27 - Text on glass: no light rim around the letters (#6146)

**Problem ([#6146](https://github.com/r5-operating-system/r5os/issues/6146)).** Letters, stars and other smoothed shapes on a glass panel had a light rim when something dark was behind the glass (owner, seen in TowerUp 1.1). With `B_OP_COPY` and `B_OP_OVER` the edge of a letter was mixed with the color stored in the pixel, which on glass is the light tint, and written with alpha 255.

**What changed.** app_server knows which windows have glass views. In those windows an edge on a pixel with an alpha below 255 now keeps the color of the letter and gets its coverage as alpha, as `B_ALPHA_COMPOSITE` already did, and the compositor mixes it with what is behind. This is in the shader (`over()` in `SkiaShaders.h`) and in the drawing on the CPU (`SkiaRasterBlend.cpp`), so every program gets it without a change. Windows without glass and bitmaps are drawn as before.

**Tested.** On a host, the old and the new CPU code side by side with 60,000 random drawings: without glass, and on opaque pixels of a window with glass, no byte differs. On glass every edge pixel has the color of the letter and its coverage. In QEMU with TowerUp 1.1, in R5 and R5 Modern, light and dark, next to the build before: the rim around letters and stars is gone, and a line that changes all the time (the clock at 10x) is drawn clean. **Limits.** The shader was not run on a real GPU.

## 2026-12-27 - A file that a program makes longer no longer shows what was on the disk before

**Problem.** `BFile::SetSize()` asked the file system to make a file longer without filling the new part with zeros. On BFS, ext2/3/4 and FAT a program could then read what was in deleted files at that place on the disk, also those of another person. This was found by reading the code. `ftruncate()` did not have this problem.

**What changed.** The system call that programs use drops that request (`B_STAT_SIZE_INSECURE`), so the new part reads as zeros on BFS, ext2/3/4 and FAT too. The program gets no error. On ramfs a file is safe; an attribute can still show old kernel memory when it is made longer ([#6253](https://github.com/r5-operating-system/r5os/issues/6253)). The kernel can still ask for it, for the swap file. `libbe` and its interface are unchanged.

**Limits.** Making a file much longer with `SetSize()` takes more time, because the zeros have to be written: for 500 MB in QEMU 3.4 seconds instead of 45 ms, with the `sync` after it. On ext2/3/4 other changes on that volume wait for it. When the power goes before the zeros are on the disk, BFS can still show old contents ([#6124](https://github.com/r5-operating-system/r5os/issues/6124)).

**Tested.** The file was checked with the cross compiler. In QEMU, on a disk that was filled with files of one letter which were then deleted: a new file of 500 MB showed 389 MB of those old letters before this change, and only zeros after it. The call and the `sync` after it took 45 milliseconds before and 3.4 seconds now. The swap file was still made at start. **Not tested:** FAT and ext2 in QEMU, and a real disk.

## 2026-12-27 - checkfs: an index with a damaged first block is made again

**Problem ([#6197](https://github.com/r5-operating-system/r5os/issues/6197)).** When the first block of an index was damaged, for example the one of `size`, `checkfs` left the index alone, as it does with a damaged folder. That also stopped every other repair in that run, and in every run after it. The files could be used, but a search by size found nothing.

**What changed.** Everything in an index can be read back from the files. So `checkfs` now gives such an index a new, empty tree and fills it again, as it already did when a block further on was damaged. The same goes for a damaged root node, and for a header in which only the size of the tree, the number of levels, the size of a node or, for `name`, `size` and `last_modified`, the type is wrong. The index itself is not touched before the walk through all files has succeeded.

- **A repair that stops halfway is seen.** The files go into the index in many transactions. After Ctrl-C or a power cut in between, the index looked whole, and for an index of an attribute (`MAIL:subject`) the next `checkfs` found nothing wrong, while searches missed files. This could already happen with damage further on. Now the header has no magic number from the first write until all files are in, so the next run makes the index again. Haiku and older versions of R5 see an index that cannot be opened, as with other damage.
- **A large index on a small volume** can be repaired. It was emptied in steps of 1 MB, which is more than the log of such a volume holds.
- **One index that cannot be repaired no longer stops the others**, also when it only refuses one file.
- **A file whose value cannot be read at that moment is not left out in silence.** The index stays marked as damaged, and `checkfs` says so. In the comparison of `name` with the files, such a file was seen as a wrong entry; now it is left as it is.
- **A file with two entries in a folder** goes into a new index once, not twice.
- **Blocks that something else uses are left alone.** `checkfs` wrote over them when it made the index again, and the file lost its contents. It now looks at all blocks of the index, also those with its block runs and those it keeps for later, and says why it leaves an index.
- **With the name index damaged, blocks that nothing leads to stay in use** in that run, because only that index may have known the file. That also goes when its inode is damaged.
- An index that programs made is left alone when its inode has another type than its tree. It no longer stops the other repairs.

**Limits.** An index of which the inode itself is damaged is not repaired. It is left alone, or it is removed when the inode cannot be recognised at all; both are as before ([#6240](https://github.com/r5-operating-system/r5os/issues/6240)). A damaged name index together with a folder entry that leads to nothing is not repaired, and the blocks that were kept are freed by the next run ([#6232](https://github.com/r5-operating-system/r5os/issues/6232)).

**Tested.** New host tests (`bfs_index.py`), with blocks of 1024 and 2048 bytes, mostly on an index of an attribute: eight kinds of damage in the first two blocks, `checkfs` stopped in the middle, a power cut during the repair, two indices of which one fails, a file that uses the same blocks, another type in the inode or in the header, a value that cannot be read, a folder with a wrong number of levels, and a file with two entries. After the repair searches find all files, and the next run finds nothing. The tests from before damage the indices of `size`, `name` and `last_modified`. Not run in QEMU or on a real disk.

## 2026-12-27 - BFS: resizefs can make a volume larger

**Problem ([#6102](https://github.com/r5-operating-system/r5os/issues/6102)).** `resizefs` in `bfs_shell` could only make a volume larger as long as the block bitmap and the log kept their size. Otherwise it stopped with "MoveLog: Could not allocate space to move log area!". The files had been moved out of the way of the new log, and to keep that place free, the allocator refused every block in it. That included the log itself, for which it was meant. Haiku has this as well.

With that fixed, the test found more:

- When the bitmap grew by more than the length of the old log, the blocks between the old and the new log were left out. They were free in the bitmap, so a file could get them while the bitmap was there.
- The volume keeps an inode of its own for the folder of the indices. When that folder moved, this one still led to the old blocks. New files were left out of the indices without a word, and moved files kept their old number there.
- An indexed attribute of 256 bytes or more was looked up with one byte too many. So a file with such an attribute, when it moved, was lost from that index. The same code moves files when a volume is made smaller.
- Nothing looked at the size of the disk. The volume could become larger than its disk, and the next mount refused it.

A review of this and the tests that it asked for found the rest. These are older and also count when a volume is made smaller:

- A stop at the wrong moment, while the root folder or the folder of the indices moved, left a volume on which searches found nothing. The superblock got the new place in a later write than the folder itself.
- `resizefs`, also a dry run, gave back spare blocks of the folder of the indices. The volume did not know that and could write the folder to them later, over the contents of something else.
- A volume that was mounted read-only because its log could not be replayed was resized all the same, and that log was lost.
- An indexed attribute without contents stopped the resize.
- A large file could not be moved when the number of its blocks was a multiple of 65,536, and a file in very many pieces stopped the resize with "No space left on device".
- `bfs_shell` could work with an old copy of the folder of the indices, when indices were made after something had looked at that folder. `resizefs` and `checkfs` then stopped with an error, on a healthy volume.
- With groups of more than one bitmap block, the allocator could put something behind the new end.

**What changed.** All of that is fixed, in `ResizeVisitor.cpp`, `Inode.cpp`, `Journal.cpp`, `BlockAllocator.cpp` and the new `Volume::IndicesMoved()`. The new place of such a folder now goes into the superblock with the write that makes its log entry count. When the log cannot be moved, the blocks for the new one are given back. The format of the disk stays the same.

**Limits.** Only in `bfs_shell`. In R5 itself BFS still refuses to resize a volume (#6132). A volume cannot get so large that the bitmap and the log no longer fit in the first allocation group; that was refused before, too. With `--start-offset` and `--end-offset` on a real disk, `bfs_shell` still sees the size of the whole disk ([#6234](https://github.com/r5-operating-system/r5os/issues/6234)). After a stop halfway, run `checkfs` before the next try, and also before a computer starts from that volume: the root folder can be in the log only, which the boot loader does not read.

**Tested.** New host tests make seven volumes larger, with blocks of 1024 to 8192 bytes: one where nothing has to move, one with a second bitmap block, one with a larger log, one with many more bitmap blocks, one of 20 MB that becomes 5000 MB, and two with large blocks. After that the files have their contents, searches find them, also a new one, and `checkfs` finds nothing. On a disk that is too small nothing changes, and a dry run changes nothing. Then growing is stopped at many writes, the superblock is refused at every write, and every transaction is refused once: the files stay, searches find them, the volume can still be used after a stop, and the next try works. A read-only volume is not touched. A volume of 4 GB with large groups is made smaller, and one with only small holes. Indices are made before and after `checkfs` and `resizefs`, and none is lost. The tests fail without each part of the change, except one that only ends a failed resize a step earlier. Not run in QEMU or on a real disk.

## 2026-12-27 - BFS: a search no longer misses everything while a change is taken back

**Problem ([#6206](https://github.com/r5-operating-system/r5os/issues/6206)).** When BFS takes back a change, for example because a disk gives an error, it told every part of that change that it was over, and unlocked it at once. The inode of an index came before its B+tree. So a search that waited for the index could start while the tree in memory still had the root of the change that was taken back. If the root had just moved, the search found nothing at all.

A search that was already halfway had a second problem. It has a position in the tree, and that moves along when names come in or go away. When the change was taken back, the position stayed moved. The search then missed a name, found one twice, or ended early. A program that lists a folder reads it in the same way.

Nothing wrong was written. Found by reading; Haiku has both as well.

**What changed.** `Transaction::NotifyListeners()` first puts everything back, and unlocks after that. A search keeps the position that it had before the open transaction moved it, and `Inode::TransactionDone()` gives that back. The same loop in ext2 was looked at: nothing there depends on the lock of another part, so it stays.

**Limits.** A list of the attributes of a file has the same problem with its position, and needs another solution ([#6239](https://github.com/r5-operating-system/r5os/issues/6239)).

**Tested.** A new host test takes back the making of each of 150 files once, and reads the name index as soon as its lock is free. Without the change it finds 0 of 63 names. Before each of those, and before many names are removed and put back, searches start in both directions and stop at different places. After it they go on, and each finds every name once. When a query leaves out the other files with a key that does not match, a take-back does not bring them back. The test fails without each part of the change. Not run in QEMU or on a real disk.

## 2026-12-27 - USB: a controller that stops answering is stopped (#6123)

**Problem ([#6123](https://github.com/r5-operating-system/r5os/issues/6123)).** When a request to a USB disk takes too long, the xHCI driver tells the controller to stop, and gives the memory back. It also did that when the controller gave no answer. If the controller then went on with the old request after all, it could write over memory that something else was using by then, or put wrong data on the disk. Found by reading, never seen happening.

**What changed.** In the xHCI driver, by two decisions of the owner (27 Dec 2026):

- When the controller does not answer for 5 seconds to "stop this endpoint" or "go on here", it is stopped as a whole. It also loses its access to memory (PCI bus mastering), in case it does not halt. Only after that the requests end.
- The same happens when the controller answers, but an endpoint goes on running, and a transfer on it uses the memory of the caller (`usb_disk` does that). It gets 0.1 seconds and about ten more tries, and no more than about 2 seconds when the controller is slow with its answers. One refusal alone is never enough: there are always at least two. An endpoint that is stopped, halted, in error or disabled does not run, so the controller goes on. If it refuses the new start of such an endpoint, that endpoint stays silent until the start is accepted. The next transfer on it tries that again, briefly. It is no refusal either when the controller does not know the slot or the endpoint. With a buffer of the driver, that buffer is kept, as before. The syslog has one line with the completion code and the state of the endpoint.
- When two threads cancel at the same time, a transfer that uses the memory of the caller does not end while the other thread is still busy with the controller.
- **Every USB device on that controller is gone until the computer restarts**, also a USB disk that R5 runs from, or the only keyboard. The syslog says "the controller does not answer any more" and "controller stopped. All USB devices on it are gone until the computer restarts". For the rest of the system the devices are unplugged.
- Another command that gets no answer in 0.8 seconds is taken back, as the specification describes (xHCI 1.2, 4.6.1.2). It used to stay in front of all later commands. A controller that works can be stuck like that when a device never accepts its address, and then a stop would have waited behind it. If the controller does not take it back within 5 seconds either, it is stopped too.
- An answer without an interrupt is seen within 50 ms, also when the thread that handles the events is busy. Before, there was one extra look.
- An answer that comes too late is never taken for the answer to the next command. That includes the answers to the empty commands that fill up the ring after a command is taken back, and old ones that the event thread has not processed yet.
- When the controller does not disable the slot of a device, the driver keeps the memory of that slot and logs it. The controller may still use it. It used to free it.
- A device whose port says "empty" is always taken away, on every USB hub. If it was unplugged while its port was settling, the stack could miss that, and the device stayed for ever. The same happened when it was swapped quickly for a device that did not come up.
- The 5 seconds are counted in short waits. Time in which the whole computer stood still, such as a paused virtual machine, does not count. The stack now counts its own waits like that too: it could stop the system after such a pause. The driver does the same when it waits for a register. After a long pause it could report a time-out although the register was right, and after a sleep that would now cost all devices on the controller.
- After a sleep, a controller that does not start again is treated the same way.
- The stack waits longer before it reports an endpoint as still in use (27 seconds, was 5) or stops the system (30 seconds, was 10), because a cancel can take longer now: 20 seconds when a controller takes almost 5 seconds for every answer, and 6 more when another command has to be taken back first.

**Other systems.** Linux does not stop a controller that refuses: it tries a refused stop again for 0.1 seconds, and then ends the transfers. Linux stops the whole controller after 5 seconds without an answer to a stop, and also when a command cannot be taken back in 5 seconds (`xhci-ring.c`, `xhci_handle_command_timeout()`). FreeBSD takes the command back, and otherwise resets the controller (`xhci.c`, `xhci_do_command()`). No code was taken from either.

**Other controllers.** UHCI, OHCI and EHCI need no change. Their drivers copy the data, so the controller never has the address of the caller's memory.

**Limits.** The controller is not started again. QEMU always starts the command ring with cycle bit 1 again (reported in the review, from `hw/usb/hcd-xhci.c`), so after a command is taken back there, a working controller could be stopped. QEMU answers a command at once, so no normal way to get there is known. If the event ring fills up while the event thread waits for an endpoint, a working controller cannot answer either. No case of that is known.

**Tested.** In QEMU with UHCI, OHCI, EHCI and XHCI: disks written, read back and compared, also behind a hub; a disk pulled out while it was written and read, and put back; a disk, a keyboard and a disk again in one port within seconds; typing on a USB keyboard that was pulled out and put back four times; and the sleep test with 1 and 4 processors. No controller was stopped, which is right, because all of them answered. A controller that really hangs was only played on the host. `scripts/test-xhci-fragments.sh` has 80 new checks with the real functions and a model of the controller: silent, an answer after 4.9 seconds, one just after 5, no interrupt, one that does not halt, a stuck command, a slot that is not disabled, and the refusals: 25 cases in which the controller must go on, before those in which it must stop, and what happens after a refusal. `scripts/test-usb-stack.sh` has four more: a device that is lost without a change of its port, one that is swapped for a device that does not come up, and two with a computer that stands still. With one part of the change taken out, the check for that part fails. Not tested: QEMU, real hardware, sleep. No controller here is known to do this.

## 2026-12-27 - Buttons on glass: no light rim or corners (#6246)

**Problem ([#6246](https://github.com/r5-operating-system/r5os/issues/6246)).** A button on a glass panel had a light rim of one pixel in R5, and light square corners in R5 Modern (owner, seen in TowerUp 1.1). The control look painted the parent's color over the whole rectangle of the button before it drew the face. That is meant for a button on a card, whose color is not the button's own. On glass app_server has erased the view at alpha 0, and the fill covered the blur.

**What changed.** `R5ModernControlLook` (the R5 look is built from the same source) no longer paints that color when the parent has the same color as the button's own view: it is there already. On a card nothing changes. `_DrawFace()` draws with `B_ALPHA_COMPOSITE`, so the round corners also blend on glass.

A text field and a menu field drew the same line around themselves (`_DrawField()`); they follow the same rule now.

**Tested.** In QEMU with TowerUp 1.1, in R5 and R5 Modern, light and dark: plain, blue and gray buttons, a pop-up button and a text field with the focus on glass, and a Terminal window as a plain one. The rim and the corners are gone. A button on a card was not looked at again.

## 2026-12-27 - Appsolutely: TowerUp 1.1

**What changed.** TowerUp 1.1 takes the place of 1.0.1 (owner, 27 Dec 2026). It has undo, elevators that can be made shorter, names for rooms and icons of its own (r5-apps, pull request 6). Version 1.0.2 was not released by itself: 1.1 has its repairs, such as the one for a saved tower that 1.0.1 could not open again (r5-apps, pull request 5). A tower that 1.1 saved does not open in an older version.

**Tested.** In QEMU at 1280x800: two damaged towers of 1.0.1 open and are repaired, undo, a shorter elevator, names, four languages, R5 light, R5 Modern dark and 125 %. The package was downloaded again after the upload and has the same sha256. **Not tested:** 150 and 175 %, a real GPU.

## 2026-12-27 - USB: a keyboard keeps working when another program opens and closes it (#6233)

**Problem ([#6233](https://github.com/r5-operating-system/r5os/issues/6233)).** Each time a program closed a USB keyboard, the driver canceled the transfer that the other programs waited for, input_server among them. On UHCI that cancel could fail without a sign. It cleared the "active" bit of a descriptor that was still in the schedule. If the controller had just read that descriptor, it wrote the old status back, and the descriptor was active again. The transfer stayed in front of the new one and took the next key, for a program that was no longer there. Each cancel that went wrong this way cost one report. After many of them the keyboard was silent, or the last key went on repeating because "key up" was lost. Unplugging helped, because the old transfers then ended with an error. Haiku has the same code.

On EHCI a packet that came in right after a cancel could still go to the canceled transfer. And UHCI, EHCI and OHCI did not store the number (data toggle) of the packets that went through before a cancel, so the device and the driver could disagree about the next one, which was then dropped. QEMU does not check those numbers.

**What changed.**

- UHCI and EHCI first take a canceled transfer out of the schedule and wait until the controller is done with it: until the next frame, or for the asynchronous list of EHCI until it answers the doorbell. Until then the endpoint counts as busy, and a new transfer waits. What the controller writes into a canceled transfer no longer matters.
- UHCI, EHCI and OHCI store the number of the next packet after a cancel, and UHCI also when it recovers from a halt.
- `usb_hid` cancels its transfer only when the last program closes the device. A thread that still reads through the closed handle is woken without a cancel. A thread that is about to wait looks once more whether its handle was closed.
- `usb_hid` counts the handles until they are freed, and deletes a device that was unplugged only when none is left ([#6228](https://github.com/r5-operating-system/r5os/issues/6228)). It counted until they were closed, so a thread that was still on its way out could use memory that was freed.
- Closing a joystick wakes its update thread. `hid_shared` does that now, because the driver no longer cancels when the device is open elsewhere.
- When an EHCI controller does not answer the doorbell, the driver tries again to free the memory of old transfers, and a cancel writes one line to the syslog.

XHCI stops the endpoint and starts its ring again, and the controller keeps the number itself. I found no fault there, by reading only.

**Limits.** A cancel takes a frame (about 1 ms) longer on UHCI and EHCI. A doorbell that is not answered is given up after 0.1 seconds. A report that comes in at the moment that a closed handle with a waiting thread is woken can still be missed by another reader.

**Tested.** On the host, with the real drivers against a model of the controller. The UHCI model now writes the status back as the real one does: on the old driver 20 cancels lose the next 20 keys, on the new one none. `scripts/test-usb-fragments.sh` has checks for this, for the number after a cancel and after a halt, for a read that is queued during a cancel, and for one that waits behind a stall. `scripts/test-usb-stack.sh` opens and closes a mouse 50 times while another reader waits. It also runs the whole `usb_hid` driver: a device is unplugged, or another handle freed, while a thread still reads through a closed one; a handle is closed just before its reader waits; a joystick is opened and closed 8 times. Each of these fails without its fix. The keyboard handler is only compiled. Not run in QEMU or on hardware.

## 2026-12-27 - USB: two transfers at once on one endpoint, on UHCI and EHCI too (#6223)

**Problem ([#6223](https://github.com/r5-operating-system/r5os/issues/6223)).** USB numbers the packets of a bulk or interrupt endpoint 0, 1, 0, 1, so that the other side can tell a repeated packet from a new one. A driver may queue a second transfer while the first one still runs. Bluetooth, Ralink Wi-Fi, Xbox controllers and USB floppy drives do that in normal use. In UHCI and EHCI the second one got its numbers when it was queued, before it was known where the first one would end. With an odd number of packets in the first one they were wrong, and the other side takes a packet with the wrong number for a repeated one and drops it. Both transfers were also in the schedule at the same time, so nothing kept their packets in order. In OHCI this was fixed with #6207.

**What changed.** UHCI and EHCI give the controller one transfer at a time for each endpoint. The next one waits in the driver. When the first one ends, its last number is stored and the next one gets its numbers from that and starts, before the callback of the first one is called. This is also done after an error; UHCI did not store the number then. After a stall nothing is stored, because clearing the stall starts at 0 again; the next one starts after the callback, which can clear it.

**Limits.** Between two transfers on one endpoint there is now an interrupt and a run of the finisher thread, so a driver that queues several small ones can get a little less through. That is not measured.

**Tested.** On the host, with the real drivers against a model of the controller that checks the number of each packet: `scripts/test-usb-fragments.sh` queues three writes at once, two reads at once with short answers, a large write behind a small one, two reads after a cancel, and a write behind one that fails. UHCI and EHCI from before this change fail these. `scripts/test-uhci-transfers.sh` and `scripts/test-usb-stack.sh` pass as well. Not run in QEMU or on hardware.

## 2026-12-27 - Wi-Fi: Ralink and ZyDAS USB adapters use the endpoint that the driver asks for (#6229)

**Problem ([#6229](https://github.com/r5-operating-system/r5os/issues/6229)).** A Ralink USB adapter has a bulk endpoint for each priority, and the driver from FreeBSD says with `ep_index` which one a transfer is for. `usbd_transfer_setup()` in the FreeBSD layer did not read that field and took the first endpoint of the right type, so all priorities went to one. The ZyDAS driver uses the same field for its commands, and these went to the endpoint for frames. Haiku has the same fault. An endpoint that was not there stopped the whole system with a panic, also where the driver says that it may be missing.

**What changed.** The layer counts the endpoints of the interface as FreeBSD does (`usb_device.c`, `usbd_get_endpoint()`). It only looks at the interface that the driver asks for. An endpoint that may be missing leaves that transfer out. When another one is missing the driver gets an error, and the adapter is not used. The direction and the type also count when a driver gives a fixed address, as the Realtek 8187 driver does. The list of endpoints of a device has room for 32; one that says it has more no longer writes past the end. When the Realtek 8187 driver cannot set up its transfers it also frees its lock.

**Limits.** A Ralink adapter with fewer than four bulk endpoints for sending is now refused, as in FreeBSD. Before, everything went to its first one. The newer Ralink driver (`if_mtw.c`) asks for the first endpoint in all its transfers, so nothing changes there.

**Tested.** On the host, with the real `usb.cpp` and the transfer tables of `if_run.c` and `if_zyd.c`: `scripts/test-wlan-endpoints.sh`. The code from before this change fails it. Not tested with a Ralink, ZyDAS or Realtek adapter.

## 2026-12-27 - USB: EHCI no longer takes back memory of a keyboard or mouse transfer too early (#6204)

**Problem ([#6204](https://github.com/r5-operating-system/r5os/issues/6204)).** EHCI has two lists: the periodic one for keyboards, mice and other interrupt endpoints, and the asynchronous one for the rest. When a transfer was taken out of the periodic list, two things were only right for the other list. A controller that was reading it at that moment went on in the asynchronous list, in the middle of its periodic work. And its memory was freed after a sign that says nothing about the periodic list. Haiku has the same code. Found by reading; not seen in use.

**What changed.** A transfer that is taken out of the periodic list keeps its link to the rest of that list. Its memory is freed 1.125 ms later, when the controller has started a new frame. That is the time Linux waits (`ehci-timer.c`). The kernel debugger's own transfers do the same.

**Tested.** On the host, with the real driver against a model of the controller: `scripts/test-usb-fragments.sh` has 4 new checks for EHCI, and the driver before this change fails 2 of them. The path of the kernel debugger is only checked by reading. Not run in QEMU or on hardware. QEMU goes through the whole periodic list in one go, so it would not show the old fault.

## 2026-12-27 - USB: a short answer ends a large read on OHCI (#6207)

**Problem ([#6207](https://github.com/r5-operating-system/r5os/issues/6207)).** The OHCI driver cuts a transfer into parts of 8 KB. A device may answer a read with less than was asked for. When that happened in a part that was not the last one, the controller went on asking for the rest, and the read waited until it was canceled. Haiku has the same code. Found by reading; not seen in use.

**What changed.** Only the last part may be short without the controller stopping, as in Linux (`ohci-q.c`). When it stops at a short part, the driver ends the read with the bytes that came in and lets the endpoint go on with the next transfer. That one goes on with the number (data toggle) that the device expects; before, it had the number of when it was queued, and its first packet could be lost. This is the OHCI part of [#6223](https://github.com/r5-operating-system/r5os/issues/6223). For a request on the control pipe the last stage is still done after that, so an error there is no longer missed either. A cancel now waits until the endpoint has been put right.

**Limits.** QEMU does not tell how many bytes came in when its controller stops at a short part (`hcd-ohci.c`, `ohci_service_td()`), so there such a read ends with 0 bytes of that part. Linux does read that number from the controller in this case. This needs a device on a real OHCI controller.

**Tested.** On the host, with the real driver against a model of the controller: `scripts/test-usb-fragments.sh` has 19 new checks for OHCI, and the driver before this change fails 16 of them. Two of the new checks run for UHCI and EHCI as well, and pass there. Not run in QEMU or on hardware.

## 2026-12-27 - USB: the last faults of #5893, in UHCI, EHCI and the HID driver

**Problem ([#5893](https://github.com/r5-operating-system/r5os/issues/5893)).** Found by reading; none of it was seen in use.

- When a transfer of a keyboard, mouse or game controller could not be queued once, for example for lack of memory, the device stayed dead until it was plugged in again.
- A cancel in UHCI and EHCI needed memory. Without it the callback did not come, and whoever waited for the transfer waited for ever.
- UHCI and EHCI asked for the next part of a large read (over 384 KB) after the device had ended it with a short packet.
- In UHCI and EHCI a transfer of another thread could come between two parts of a large one.

**What changed.** The HID driver tries again every 0.1 seconds. It writes one line to the syslog and not one for each attempt; UHCI and EHCI still write their own lines each time that they have no memory. Other readers that wait for the same device are woken, so that they queue a transfer too. A lock keeps that wake-up from replacing a report that comes in at the same moment. UHCI and EHCI now do the other three as OHCI does since #6208. All three drivers now end a transfer with an error when the kernel cannot reach its buffer. Before, UHCI went on with a wrong address in that case, and so did OHCI after a read.

**Limits.** XHCI still lets another transfer in between two parts of a large one ([#6220](https://github.com/r5-operating-system/r5os/issues/6220)). A device that answers every transfer with an error is still asked again without a pause.

**Tested.** On the host, with the real drivers against models of the controllers. `scripts/test-usb-fragments.sh` takes the place of `test-ohci-transfers.sh` and runs the same 14 checks for UHCI, OHCI and EHCI, also of the number that each packet has: all pass. Before this change 7 fail on UHCI and 1 on OHCI, and on EHCI the test fails and then crashes. `scripts/test-usb-stack.sh` has a new test in which no transfer of a mouse can be queued for half a second: 6 attempts, and the mouse goes on. Before, it made 1 attempt and stayed dead. In another new test the reader that tries it gets a signal, and the other reader takes over. The two older USB tests pass. What two CPUs do at the same time is only checked by reading. Not run in QEMU or on hardware.

## 2026-12-27 - USB: nothing comes in between two parts of a large transfer on XHCI (#6220)

**Problem ([#6220](https://github.com/r5-operating-system/r5os/issues/6220)).** A transfer of more than 384 KB goes out in fragments. While the XHCI driver finished one fragment, that transfer was not on the list of its endpoint. A transfer of another thread on the same pipe was then accepted, and its data went in between two fragments. Found by reading; no program is known that ran into it.

**What changed.** The endpoint remembers the large transfer that is being finished. Others are refused until its next fragment is queued, with the same error as when that fragment is on the list. After a cancel the transfer does not come back, so the pipe is free at once. UHCI, OHCI and EHCI already work this way.

**Tested.** On the host: the new `scripts/test-xhci-fragments.sh` runs the functions of the driver that queue, finish and cancel a transfer, without the ring and the commands. All 11 checks pass, and the driver before this change fails 3 of them. What two CPUs do at the same time is only checked by reading. Not run in QEMU or on hardware.

## 2026-12-26 - Icons: all icons R5 drew are in icons/

**Problem.** `icons/` had 22 icons, those of 19 and 20 December. The icons R5 made after that could only be taken from the source of each program.

**What changed.** The folder now has 138 icons, each as HVIF and as SVG: 116 more programs, settings, disks, servers and daemons, file types, store apps, and the 37 icons for TowerUp. `scripts/export-icons.py` has them in its table, and `--apps <checkout of r5-apps>` reads the icons of the store apps. `icons/overview.png` shows all of them. `icons/LICENSE` now names every icon that has a part of a Haiku icon in it.

**Limits.** Everything with the pebble stays out, because the pebble is GPL-3.0-or-later. The System, Downloads, Videos and Shared folders stay out too, because their folder has the Open Tracker license. Nothing in R5 itself changes.

**Tested.** `scripts/export-icons.py --check` passes, with and without `--apps`. All 138 SVG files were drawn in a browser at 96 pixels and compared with the HVIF files: at most 2 % of the pixels of an icon differ clearly. Not built, because no program changes.

## 2026-12-26 - Sleep: a driver that is loaded at that moment is no reason to stay awake

**Problem ([#6166](https://github.com/r5-operating-system/r5os/issues/6166)).** When a program opened a device for the first time just as the computer went to sleep, the sleep was refused after 20 seconds: "the thread ... did not stop". The driver registers its sleep hook while it is loaded, and waited there for a lock that the sleep held from the first step to the last. So the program could not stop, and the sleep waited for the program. Seen in QEMU with `nvmm`.

**What changed.** The sleep takes the lock on the list of hooks (`sSleepLock`) only when all programs stand still, right before the first device sleeps, and lets go of it when the last device is awake. The checks run again at that moment, as before, so the new driver counts. A lock of its own (`sRunLock`) keeps a second sleep or the restart after a failed wake away for the whole time.

**Limits.** A driver that is loaded by a thread of the kernel while the devices already sleep still waits until they are awake.

**Tested.** `scripts/test-sleep-order.sh` passes; it does not have this lock. The file was checked with the cross compiler. **Not tested:** no build, not in QEMU.

## 2026-12-26 - fsync() now empties the cache of the drive on FAT, NTFS, SMB and disks (#6145, #6150, #6151, #6152)

**Problem.** `fsync()` promises that data is safe when the power goes. In four places it said so too early.

- FAT and NTFS wrote everything to the drive, but never told it to empty its own write cache.
- `fsync()` on a disk itself (`/dev/disk/.../raw`), as `dd conv=fsync` does, was empty.
- On an SMB share the file was opened for reading to do the sync. The server only takes the request for a file that is open for writing, so `smbfs` did not send it.

**What changed.**

- FAT and NTFS send `B_FLUSH_DRIVE_CACHE` at the end of `fsync()`, and return the error of the drive. A drive without the command gives no error. Nothing is sent for a disk that is mounted read-only.
- `fsync()`, `fdatasync()` and writes with `O_SYNC` or `O_DSYNC` to a device do the same. That is in the VFS: the file system of the devices does not get to know there who asks, and each open file has to hear of a lost write once. A device that is not a disk answers as before.
- The FUSE layer opens a file for writing to sync it, also for `sync()`. When that is not allowed it opens it for reading, as before.
- An NTFS disk that was pulled out is always closed at the unmount. An error of the last flush would have left it open.
- The kernel calls the same function of a file system for every file that it no longer keeps in memory. FAT and NTFS then do not tell the drive anything, as that would cost a flush for each file. They count the programs that have a file open for that.
- The first run in QEMU stopped in the kernel debugger when an NTFS disk was unmounted: the root folder was let go after the device was closed. Now it goes first, as on every other file system.

**Limits.** An SMB file that was made read-only after it was written still cannot be flushed on the server.

## 2026-12-26 - BFS: the first change on a damaged volume cannot hang it

**Problem ([#6125](https://github.com/r5-operating-system/r5os/issues/6125)).** After a mount a thread reads the block bitmap, and keeps the allocator locked for that. When the bitmap said that a part of the log was free, that thread repaired it, and waited for the journal. Everybody else locks the journal first and then the allocator, so a program that changed a file at that moment could wait for the thread, and the thread for the program, for good. The unmount had the same order the other way: it kept the allocator locked while it waited for the log flusher, which needs that lock when a write of the log fails. Found by reading. Haiku has the first one as well.

**What changed.** The mount looks at those bits itself, before the thread starts and before anybody can use the volume, and writes the repair to the disk (`BlockAllocator::_ReserveSystemBlocks()`). It waits until that is really there, because the thread reads the bitmap from the disk and not from the block cache. That costs reading one block of the bitmap on most volumes. The count of free space includes the repair now. The unmount only waits until the thread is done, and lets go of the lock.

**Tested.** The host tests of BFS now stop as soon as anybody locks the journal while they have the allocator, in every test. Without the changes that happens at the first unmount, and with only the unmount changed at the mount of a volume with a hole in the bitmap. A new test makes such a hole, and checks that no file gets those blocks and that the repair is on the disk. The hang itself needs two threads and was not reproduced. Not run in QEMU or on a real disk.

## 2026-12-27 - ext4: three small faults, and the host test mounts again

**Problem ([#5980](https://github.com/r5-operating-system/r5os/issues/5980)).** Making a file went on after a read error in the folder, so a name could end up in it twice. A new block with extents kept what the disk had behind its entries, so a bit of an old file stayed readable on the raw disk. And the number of the block with attributes was read without its high 16 bits, which gives the wrong block on a volume of more than 2^32 blocks.

The host test of ext2 also failed in all cases since [#6213](https://github.com/r5-operating-system/r5os/pull/6213), which I only noticed now. That change starts a thread at the mount, and `fs_shell` has no threads. The checks on GitHub skip this test, and I had run other tests for that pull request.

**What changed.** The error of the search is returned, new extent blocks are cleared, and `Inode::AttributesBlock()` gives the whole number for reading and for removing. A number behind the end of the volume is not read. For the test, the thread calls are stand-ins in `ext2_host.h`: the log is then written when it is full, by `sync()` and at the unmount.

**Tested.** The host tests pass: 732 cases of renaming, removing and making files, with `e2fsck` after each. None of them looks at the three faults themselves. Not in QEMU.

## 2026-12-26 - Display: "Turn off the display" works, by the timer and the lid

**Problem ([#6163](https://github.com/r5-operating-system/r5os/issues/6163)).** Two mistakes, one behind the other.

- **On AMD graphics with Display Core nothing went off.** The driver only remembered that the display was off, and said that it had worked.
- **The power service talked to the wrong desktop, on every computer.** It starts before anybody signs in, so it got the desktop of Sign in, and that one is hidden once somebody works. "Off" then had no screen to turn off (`turning the display off failed: Operation not supported`), and the time without use counted from the sign-in. A log of the X1 of 17 Dec 2026 shows both: signed in at 13:39:41, "idle, turning the display off" at 13:49:41, in the middle of the work. The time before the computer sleeps by itself (off by default) counted the same way.

The first one alone would have turned the display off while somebody works.

**What changed.**

- `radeon_hd`: `B_SET_DPMS_MODE` turns every screen off, the backlight and the power of the panel too, and on again as they were. Linux does it the same way: a commit without screens. Where Display Core does not run on such a card, the driver now says that it cannot.
- The power service asks app_server over the admin port for the time since the last input on any desktop, for the number of screens on the desktop in use, and to turn the display off or on.
- When the display does not come on, the next key or mouse movement tries it again.
- A display that was off before a sleep that was refused, or before a wake with the lid closed, goes off again.

**Limits.** All screens go off together. Sound over HDMI stops with the picture. Built on the sleep change below, which it needs.

**Tested.** On a host: Display Core on a made-up chip, off and on again with the panel and with an HDMI monitor. Afterwards the registers are what they were. What it writes on the way off is also what Linux writes when it starts a sleep; the recording of Linux with only the display off has no registers, only its log (`docs/DISPLAY-CORE.md`, "Only the screens off"). Not built, not in QEMU, not on a computer.

## 2026-12-26 - BFS: a file stays findable by size and date when the index cannot be changed

**Problem ([#6149](https://github.com/r5-operating-system/r5os/issues/6149), point 3 of [#5929](https://github.com/r5-operating-system/r5os/issues/5929)).** Closing a file, and setting its size or times, puts the new numbers in the indices of BFS. That takes the old number out first. When the new one did not get in, because the disk was full or a block could not be read, BFS wrote that half all the same. A query by size or date then missed the file. A node of the index could also be split without its parent knowing. Programs were told about the change before it was certain. Haiku has this as well.

**What changed.** `bfs_free_cookie()` and `bfs_write_stat()` take such a change back and make it again without the indices. The file gets its size and time, and the index keeps the old number. BFS tries the index again when the file is closed the next time, and at every `sync`, which also comes before an unmount. The old number is only known in memory, so BFS keeps it when the file itself leaves memory. The same happens when there is no transaction for the indices, or when it fails at its end. A damaged index can refuse every file, so a `sync` stops after eight failures in a row, and the next one goes on behind them. The syslog gets one line with the number of files that are left. An inode also remembers the numbers and dates from when its transaction began, and gets those back when the transaction is taken back. A failed write of the inode at the close is no longer ignored. The node monitor hears about a change after the transaction is done, and a live query once the indices have both numbers.

**Limits.** Until the index takes the number, a query finds the file by its old size or date. When the volume is unmounted before that, or the computer stops, the old number stays until `checkfs` repairs it. Making, removing and renaming files and changing attributes still write a half change of an index ([#6093](https://github.com/r5-operating-system/r5os/issues/6093)).

**Tested.** New host tests in `scripts/quality/host-tests.py --only bfs` (`bfs-stopped.cpp`): the index refuses the size or the time, for `ftruncate()` and for a write, and then takes it at the next close or at `sync`, also after the file left memory. The same for a close whose transaction does not start or fails, and for an index that refuses twenty files. They fail without the change. A `resizefs` that moves such a file was tried by hand, together with [#6172](https://github.com/r5-operating-system/r5os/pull/6172). A failed write that is taken back, what a live query hears, and the time of a file while the change is taken back, are only checked by reading. Not run in QEMU or on a real disk.

## 2026-12-26 - BFS: a folder without a root node is not made

**Problem ([#5909](https://github.com/r5-operating-system/r5os/issues/5909)).** When the second block of a new folder or index could not be had, by a read error or without memory, `BPlusTree::SetTo()` returned an error that nobody looked at. The folder was made all the same, with whatever that block had on the disk before. Old Haiku code.

**What changed.** The tree remembers the error, so making the folder or index fails and is taken back. The transaction forgets the tree first: it would use it after it was deleted.

**Tested.** A new host test, `bfs-no-block.cpp`, refuses every block that `mkdir` (14) and `mkindex` (9) change, one at a time, and checks the volume after each. It fails without the change, and also with only the error and not the second part. Not run in QEMU or on a real disk.

## 2026-12-26 - Host tests: a file system test no longer stops for no reason

**Problem.** One of about 5000 sessions of `bfs_shell` in a full run stopped at its first command, and the test called that a damaged volume. The log of the session says "Failed to open command output". The tests run in many threads. When another thread closed a file at the right moment, the pipe for the answers had the number 3, and `bash` replaced it before it was used.

**What changed.** The pipes get numbers from 10 up (`scripts/quality/shell_pipe.py`), for BFS and ext2.

**Tested.** With the number forced to 3, a session stops with the same message, and works with the change. Only the tests changed, nothing in R5.

## 2026-12-27 - Disks: a sync waits for blocks that are being written at that moment

**Problem.** `block_cache_sync()` and `block_cache_sync_etc()` write the changed blocks of a disk. A block that another thread was writing just then was left out, and the call said that all was well. It was not on the disk yet, and that write could still fail. All file systems that use the block cache rely on these calls, for `sync()` and to have one block on the disk before another. Haiku has this as well.

**What changed.** Both calls first wait for the blocks in their range that are being written. What changed since that write began, or could not be written, goes along with the rest, so the error reaches the caller.

**Tested** with the group `bfs` of `scripts/quality/host-tests.py`, which uses this block cache: 226 checks passed. There is no test yet that has two threads at it. Found in the review of [#6211](https://github.com/r5-operating-system/r5os/pull/6211).

## 2026-12-27 - Build: stop when a kernel file is not installed

`scripts/apply-kernel-bugs.py` copies the files of `distro/kernel` with a list. When a new file was not in that list, the build went on with Haiku's own file and said nothing. That happened to four files in three pull requests of this week (#6168, #6180 and #6182, corrected there before they were merged), and to `PackageFileHeapAccessorBase.cpp`. That last one has the cache for unpacked parts of packages of 26 November, which this changelog called done, but no image has ever had it ([#6212](https://github.com/r5-operating-system/r5os/issues/6212)).

`scripts/check-applied.py` now runs after all apply scripts and compares each file with the tree that is built. The build stops when one is missing. Three files are exceptions, with the reason next to them.

**Tested** on the shared tree while it was being built: 10 seconds, and it named exactly the two files that are left out on purpose.

## 2026-12-26 - Virtual disks: "busy" from virtio SCSI is no longer taken for success (#6108)

**Problem.** A virtio SCSI disk can refuse a request and only give a status with it, for example "busy". The driver passed that on as done. A program could be told that its data was on the disk when it was not.

**What changed.** Such a request now ends with an error and the status of the disk, so the SCSI layer tries again when the disk is busy, and reports the rest. "Queue full" counts as busy. A request that could not be sent at all, for example because there was no memory for it, was also reported as done; that is an error now. The other half of #6108, AHCI, was already fixed in #6101.

**Limits.** Only for a computer that runs in a virtual machine with such a disk. Found by reading: QEMU does not send this answer by itself.

## 2026-12-26 - USB: pulling out a device that is still being used

**Problem ([#6167](https://github.com/r5-operating-system/r5os/issues/6167)).** When a USB device goes away, the USB stack removes its endpoints and waits half a second until nobody uses them. If somebody still does, the system stops with "USB object did not become idle!". Seen once in QEMU with a USB network adapter. The endpoints were cancelled, but nothing kept a thread from queueing the next transfer right after that. Such a transfer never ended, because the device was gone. Haiku has this as well.

The same gap had other results:

- A transfer that came after the driver had cancelled was dropped without a callback. A thread that waited for it without a time limit waited for ever.
- That also happened to a transfer that was waiting while a driver chose another configuration or alternate setting.
- `clear_feature()`, `set_feature()` and `get_status()` held on to the endpoint during the whole request, up to 5 seconds.
- Nothing kept a driver from changing the endpoints while the device was being removed.
- After about 1000 USB objects, ID 0 was handed out. Zero also means "no endpoint", so another object could be deleted.
- UHCI and EHCI send a large transfer in fragments. After the first fragment a cancel could wait for ever, and on all three controllers a transfer between two fragments could be missed by a cancel.

**What changed.** Nearly all of the fix is in the stack.

- An endpoint can be closed (`Pipe::Close()`). After that it takes no transfers, and threads that were just queueing one are done. All transfers go through one function, `Pipe::SubmitTransfer()`.
- When a device is gone, all its endpoints are closed and what is queued is cancelled, with the callbacks, before any driver is told. A waiting thread goes on, and gets `B_DEV_INVALID_PIPE` when it tries again. The same happens to endpoints that a new configuration or alternate setting replaces.
- A callback that was just about to run comes before the driver is told, too: the stack waits for it, at most 2 seconds.
- A lock in `Device` covers changing the endpoints and removing them.
- Requests about an endpoint keep the device, and let go of the endpoint.
- ID 0 is not handed out.
- UHCI and EHCI wait for the fragment that is being finished before they look for transfers to cancel. XHCI refuses the next fragment of a transfer that was cancelled in between. UHCI also frees a transfer whose next fragment is refused. OHCI does not send fragments this way and is unchanged. EHCI reports an error when it cannot send the next fragment; it reported success.
- UHCI ends an isochronous transfer (sound, cameras) as soon as it is cancelled, with the callback. There was no callback, and the list was read without its lock.
- `usb_hid` wakes its readers when the device is gone. They were woken by the cancel before that, and asked for the next report while the driver did not know yet. A review found that they would then sleep for ever.
- The FreeBSD network drivers get "cancelled" for a transfer that is refused because the device is gone. After any other error they start it again, without end.

`Pipe.cpp` is a new copy of the Haiku file in `distro/`.

**Limits.** With a controller that does not answer at all, closing gives up after 5 seconds for the whole device and writes a line in the log. Not solved here: a callback after a driver's own cancel on XHCI ([#6188](https://github.com/r5-operating-system/r5os/issues/6188)), a request from a callback in the USB network drivers ([#6194](https://github.com/r5-operating-system/r5os/issues/6194)), and the lock when a device wakes up ([#6195](https://github.com/r5-operating-system/r5os/issues/6195)).

**Tested.** On the host. `scripts/test-usb-stack.sh` runs the real files of the stack with a stand-in controller and real threads, and the real `usb_hid`: 17 of 17 cases pass. Of the first 14, 10 fail with the code from before, 5 with this panic; the 3 others fail without the changes after the review. `scripts/test-uhci-transfers.sh` has fragments and isochronous transfers now, and fails before the change. **Not tested:** the EHCI and XHCI part of the fragments, the FreeBSD drivers, QEMU, real hardware.

## 2026-12-26 - USB: a device that sends less than was asked for

**Problem ([#5947](https://github.com/r5-operating-system/r5os/issues/5947)).** On an xHCI controller a control request that succeeded always returned the length that was asked for, also when the device sent less. A string descriptor of 20 bytes, asked for with 255, came back as 255 bytes, and the last 235 were old content of the driver's buffer. UHCI, OHCI and EHCI return the real length. Haiku has this as well.

**Cause.** The stages of a control transfer are separate for the controller. The event at the end is about the status stage, which has no data, so the driver could not know the length and took the one that was asked for.

**What changed.**

- The data stage of a request that reads now reports a short packet, as in Linux (`xhci-ring.c`, `xhci_queue_ctrl_tx()` and `process_ctrl_td()`). The driver keeps the length from that event, and the transfer still ends with the status stage.
- A request that fails before the data stage returns length 0. It was the length asked for, and `AllocateDevice()` looked at nothing else. It checks the error now.
- Only what the device sent is copied to the caller, for control, bulk and interrupt transfers. Before, old content of the buffer came along.
- A hub whose descriptor has 8 bytes is still accepted, as `Hub` does. The check in xHCI wanted 9, and never failed because the length was always 9.

**Limits.** A driver that checks the length can now refuse a device that sends too little, as it already did on the other controllers. Reading the drivers that check it showed none that relied on the wrong length. The kernel debugger still copies the whole buffer.

**Tested.** Read only, also against the xHCI controller of QEMU, which sends the short packet event before the one of the status stage. Not tested: QEMU, real hardware.

## 2026-12-26 - USB: a controller that does not answer no longer stops R5

**Problem ([#6122](https://github.com/r5-operating-system/r5os/issues/6122)).** When a USB device goes away, the stack waits until nobody uses it. After half a second it stopped the system with "USB object did not become idle!". One command to an xHCI controller that does not answer takes up to 0.8 seconds, and a cancel sends two. So a cancel in another thread could stop the system, although it would have ended by itself.

**What changed.** `Object::WaitForIdle()` waits up to 10 seconds. That covers a request to a device (5 seconds) with its cancel, and a few cancels after each other. After half a second there is a line in the log. The wait ends as soon as the object is free, so nothing takes longer than before.

**Limits.** The panic is still there for an object that is never let go. It only comes later. A note in the code said not to use a wait of 2 seconds, without a reason. The changelog of week 46 only says that it was not taken.

**Tested.** On the host, with the stack test of #6174 and a controller thread that holds a transfer for 7 seconds while the device is pulled out. With #6174 alone that ends in the panic, with this change it does not. Not tested: QEMU, real hardware.

## 2026-12-26 - USB 2: a keyboard no longer misses keys

**Problem ([#5894](https://github.com/r5-operating-system/r5os/issues/5894)).** In QEMU a USB keyboard on a USB 2.0 controller (EHCI) lost key presses and releases with fast typing. A lost release of Shift gave capitals after it, and a lost release of a letter repeated that letter.

**Cause.** A high speed device gives its interval as a power of 2 in micro frames of 1/8 ms. `EHCI::LinkInterruptQueueHead()` took it as a power of 2 in frames of 1 ms, so it asked 8 times too rarely. QEMU's keyboard wants to be asked every 8 ms and was asked every 64 ms, about 16 times a second. Each press and each release is a report of its own, so 15 keys a second need at least 30. QEMU keeps 16 key events and throws away what comes after that. A keyboard on UHCI and OHCI runs at full speed, where the interval is in milliseconds, and that was right.

**What changed.** The interval is converted, and the endpoint is asked once in each interval. Before, it was asked 8 times in one frame and then not for a long time. The load on the bus stays the same. An interval of less than 1 ms is asked in every micro frame, as in Linux.

**Limits.** This is for all high speed interrupt endpoints, also those of hubs and network adapters. Keyboards and mice at low or full speed are not affected: most real ones are. Found on the way and not changed: a finished interrupt transfer is freed too early ([#6204](https://github.com/r5-operating-system/r5os/issues/6204)).

**Tested.** By calculation from the sources of R5 and QEMU only. Not tested: QEMU, real hardware.

## 2026-12-27 - USB: large transfers on OHCI controllers are complete

**Problem (part of [#5893](https://github.com/r5-operating-system/r5os/issues/5893)).** Found by reading. A transfer of more than 384 KB is sent in fragments. The OHCI driver sent the first one, dropped the rest and reported success. R5's USB disk driver keeps its transfers below that size, so files on a USB disk were not hit by this. The driver also read its list of transfers without the lock that protects it, and a cancel without free memory lost the callback, so whoever waited for the transfer waited for ever.

**What changed.** The next fragment is sent when the one before it is done, and a short packet ends the transfer. A fragment that cannot be sent gives an error. No other transfer of the same pipe can come in between two fragments. The list is only read under its lock. A cancel links the transfers themselves and needs no memory. The endpoint is started again under that lock too, so that it cannot run while a cancel changes it.

**Limits.** The same cancel fault in UHCI and EHCI and the fault in the HID driver are still open in #5893. A short answer in an earlier part of a large read still hangs ([#6207](https://github.com/r5-operating-system/r5os/issues/6207)).

**Not a fault of R5.** "command status wrapper is not valid: 0x3000680", seen in QEMU with OHCI. QEMU 10.2.1 has one buffer for all packets of the controller (`hw/usb/hcd-ohci.c`). While the answer of the disk is on its way, a control request to another device is copied into that buffer first. The number is the start of such a request, "get string 0", which R5 sends to a keyboard that is plugged in. This follows from the source of QEMU; it was not traced in a run.

**Tested.** `scripts/test-ohci-transfers.sh` runs the real driver on the host against a model of the controller: all 10 checks pass, and 7 of them fail on the driver before this change. It is one thread, so the locks are only checked by reading. Not run in QEMU or on hardware.

## 2026-12-26 - BFS: a volume can be unmounted after resizefs moved files

**Problem ([#6132](https://github.com/r5-operating-system/r5os/issues/6132)).** The number of a BFS file is its place on the disk. When `resizefs` in `bfs_shell` makes a volume smaller, files behind the new end move and get another number. The rest of `bfs_shell` still knew them under the old one, so BFS could not let them go, and the volume could not be unmounted. Haiku has this as well: the call that was meant for it was never written.

**What changed.** The VFS of `bfs_shell` has that call now, `fssh_change_vnode_id()`. A file that is open during the resize keeps working under its new number. The kernel of R5 cannot do this yet, and `resizefs` never worked there. It now refuses `BFS_IOCTL_RESIZE`, which nothing in R5 uses, before anything is changed. The question whether a resize is possible is refused as well, because it limited for a moment where other programs could write.

A file that was written and is still open has its old size and time in the indices. The resize looked for the new ones, did not find them, and left entries with the old number behind. That is fixed too.

**Tested.** The host test for a smaller volume no longer accepts that the unmount fails. It also moves a folder, an attribute with its own inode, and a file that is open and gets data before and after the move. It fails without the change. In R5 itself nothing was run.

## 2026-12-26 - Block cache: one bad block no longer stops the good ones next to it

**Problem ([#5877](https://github.com/r5-operating-system/r5os/issues/5877)).** The block cache writes metadata blocks that lie next to each other in one go, up to 1024 of them. When one was on a bad part of the disk, none of them was written, and every next try did the same. The start of the log cannot pass a block that is not written, so the log filled up and the volume became read-only sooner than needed.

**What changed.** After a write of several blocks fails, `BlockWriter::Write()` writes them one by one. When eight in a row fail it stops doing that, so a disk that is gone costs a few more tries and not one for each block. The bad block itself stays in memory and in the log, as before.

**Limit.** A bad area of more than eight blocks still keeps the blocks behind it in the same write from the disk.

**Tested.** The host tests of BFS with the block cache of the kernel: 40 inodes next to each other, with one on a bad place. 39 get to the disk, and none without the change. When no block can be written there are 30 tries in three rounds, and 122 without the limit. Not run in QEMU or on a real disk.

## 2026-12-26 - Sleep: the screens go off and come back (S0ix, AMD)

**Problem ([#4669](https://github.com/r5-operating-system/r5os/issues/4669)).** In S0ix no firmware turns the graphics card off. R5 had nothing that turned the screens off for a sleep and set the display engine up again after it.

**What changed.** Right before a sleep in S0ix the power service asks app_server to turn all screens off, and to turn them on again after it, with the same modes and pictures. Display Core does the work with its own calls for it. When the screens do not turn off, they come back on, the computer stays awake, and the notification says why. With sleep off, or with S3, nothing of this runs.

- **No picture afterwards.** The driver tries it twice, and then with the main screen alone, so that a second screen that fails does not matter. app_server starts that one once more, or goes on without it. When the main screen stays dark too, the computer restarts by itself, because nobody can use it any more (owner, 26 Dec 2026). That is also so when the computer did not sleep in the end, for example because a driver refused. The kernel only does this for the power service that turned the screens off, or for the next one when that one is gone, once, and within 90 seconds. After the start sleep is off until an administrator turns it on again. The mark on the disk has the reason: the syslog prints it, and the notification "Sleep is off" says that the picture did not come back.
- **The power service starts again during a sleep:** it asks for the screens once.
- **Desktops:** app_server no longer holds the lock of the desktop list while the screens go off and on, so a program that starts does not wait for it.

**Found on the way.** "Turn off the display", by the timer or the lid, does nothing on these AMD cards: `radeon_dpms_set()` only remembers it. The design in `docs/GRAPHICS.md` took it for a path that worked. Not changed here: [#6163](https://github.com/r5-operating-system/r5os/issues/6163). On HDMI R5 sends colours in the full range where the monitor expects the limited one, also without a sleep: [#6164](https://github.com/r5-operating-system/r5os/issues/6164).

**Limits.** It needs the sleep hook of the graphics card in the kernel (`radeon_hd`, a change of its own); without it the kernel refuses to sleep. AMD with Display Core only. Not Intel. When app_server does not answer at all, the computer does not restart: the screens may be on.

**Tested.** On a host: Display Core on a made-up chip, with the values that Linux found after a real sleep. Once with the panel, once with the panel and an HDMI monitor, and once with a second screen that fails. The registers and the values that differ are explained in `docs/DISPLAY-CORE.md`, "Around a sleep". `scripts/test-sleep-order.sh` has the order of the calls, also when something fails, the rule for the restart, and the reason in the mark. **Not tested:** no build, not in QEMU, not on a computer.

## 2026-12-26 - Sleep: the graphics chip sleeps and wakes in S0ix (AMD)

**Problem ([#4669](https://github.com/r5-operating-system/r5os/issues/4669)).** `radeon_hd` had no sleep hook, so a computer with an AMD graphics chip always stayed awake.

**What changed.** Only with S0ix on, which is off by default. From S3 the graphics card still says no.

- Before the sleep the driver waits until the GPU has done all its work, and turns off SDMA, the interrupt ring, the MMHUB and the doorbells. After it the same values go back. The graphics engine, its ring and the PSP are not touched.
- After the wake one job shows whether the GPU works and whether its interrupt comes. If not, the reset that already exists runs. The driver waits up to a second until the chip answers. A chip that does not is left alone: no reset, and the GPU stays off until the next start.
- When that does not help either and the display engine does not answer, the computer restarts by itself. After that sleep is off until an administrator turns it on again. A resume hook asks for this with the new `r5_sleep_restart()`. The reason goes into the mark on the disk, so the next start prints it.
- When something is wrong on the way in, for example a job that does not end or a screen that is still on, everything goes on and the computer stays awake.

Every write was compared with a register trace of a sleep in Linux: `docs/GRAPHICS.md`, "The GPU around S0ix".

**Limits.** GC 9.3 only (Renoir, Cezanne, Barcelo). The computer stays awake as long as the screens are not turned off first. app_server does that, in a change of its own (Display Core, `docs/POWER.md`, "The screens"). GFXOFF is not sent; whether the processor gets to its deepest state without it is not known.

**How/where tested.** `scripts/test-r5-s0ix-regs.cpp`: 54 checks, also of a chip that answers late or not at all. `scripts/test-sleep-order.sh` still passes. The changed files were checked with the cross compiler. Not built, not in QEMU, not on a computer.

## 2026-12-27 - FUSE and SMB: close() reports a lost connection

**Problem ([#6107](https://github.com/r5-operating-system/r5os/issues/6107)).** When the program behind a FUSE or SMB volume was gone, `close()` still said that all was well for a file that was written. Also, two `ioctl()` paths in the kernel part read and wrote the buffer of the program directly. On a processor with SMAP that stops the kernel.

**What changed.** `Volume::Close()` returns `B_IO_ERROR` when the connection is gone. The VFS passes that on only for a file that was open for writing. `Volume::IOCtl()` works on a copy of the buffer, and refuses an address in the kernel. A symlink with a target of more than 1023 characters now gives "Name too long" on such a volume, as on others; it could lead to another file before ([#5985](https://github.com/r5-operating-system/r5os/issues/5985)). And a program with the low-level interface of FUSE can show symlinks at all. `smbfs_flush()` still returns 0: `write()` on SMB ends only when the server has the data, so nothing is waiting at `close()`.

**Limits.** Not tested with a FUSE file system that keeps data itself; that one reports its own error in `flush()`.

## 2026-12-26 - MediaPlayer and games: go on after a sleep where they were

**Problem ([#5984](https://github.com/r5-operating-system/r5os/issues/5984)).** After a sleep, a film or a song in MediaPlayer jumped ahead by the time that the programs had stood still, 2 to 3 seconds for a normal sleep. The sound of a game did the same. Programs that use `BSoundPlayer` were fixed in #5964, but MediaPlayer and the Game Kit have code of their own.

**What changed.** A buffer of sound that is more than 500 ms late now moves all that follows by that much, as in `SoundPlayNode`.

- In MediaPlayer the sound decides, and the video and the position in the window follow. So sound and picture stay together. A film without sound decides for itself, but only when one frame is suddenly that late. A computer that is too slow for a film still drops frames.
- MediaPlayer's position no longer goes back for a moment when this happens.
- In the Game Kit, `GameProducer` does the same.

It also helps when a program stood still for another reason, such as a computer that is very busy.

**Limits.** `BMediaClientNode`, an unfinished part of the Media Kit, still jumps ahead. Only the test program `media_client` uses it. When a sound card's own clock stood still, nothing is moved, as in #5964.

**Tested.** The changed files pass a syntax check with the cross compiler. Not built, and not tried with a sleep.

## 2026-12-26 - Block cache: a block is no longer taken from somebody who just started to use it (#6140, #6112)

**Problem.** On a disk without a log (FAT, exFAT), a block that nobody uses can still have changes. When memory is low, the cache wrote those and then used the block for something else. It let go of its lock during the write, and did not look again after it. Another thread could have started to use that block. When the write failed, the block was dropped all the same, with the changes in it.

**What changed.** When memory is low, the cache only drops blocks without changes. The others are written by the block writer within seconds, and can go after that. Only when memory for a new block was refused, the cache writes one old block itself, and keeps the lock for it. A block that cannot be written stays in memory.

**FAT.** Making a file larger can fail before the disk gave it any space. The driver then took off space that was never added, and wrote to the disk for it, also when that was already found to be damaged. It does not do that any more. The other half of #6112, space that stayed in use, was already fixed with #6085.

**Limits.** Found by reading the code. Neither has been seen to go wrong.

## 2026-12-26 - Deskbar: search finds a program by its English name in every language (#6110)

**Problem.** With another language, the search in the Deskbar menu only knew the translated name of a program. In Lithuanian, "StyledEdit" gave no results.

**What changed.** The search looks at both: the name that is shown and the name of the file. The result shows the translated name, as before.

## 2026-12-27 - Games, About windows and gray fields: three small layout faults

- **Memory and Doubles** ([#6020](https://github.com/r5-operating-system/r5os/issues/6020)). The board asked for a height equal to its width as the smallest height, so a zoomed window on a wide screen was higher than the screen. The board no longer ties its height to its width; the scene already keeps it square in the middle of the room it gets. (The first version named a lower smallest height instead. `BLayoutItem::AlignInFrame()` uses that as the height of the view, so the board was 240 pixels in every window; seen in QEMU.) The first size of the window is now counted by `place_new_game_window()`, for both games: a vertical layout in Haiku prefers the smallest height of its items, so `ResizeToPreferred()` opened a window that was too low.
- **About windows** ([#6024](https://github.com/r5-operating-system/r5os/issues/6024)). In `BAboutPanel` a cell with one line next to a cell with more lines was stretched, with the label far above its value. The spare height now goes below the text. The icon no longer takes half of the spare width.
- **A gray text field** ([#5921](https://github.com/r5-operating-system/r5os/issues/5921), first point). A click in a disabled `BTextControl` selected its text, black on black, and a selection stayed when the field was disabled. The text of a disabled field can no longer be selected. That also means it can no longer be copied from there, in any program.

## 2026-12-27 - Power: shorter words in Dutch, German and French

[#5997](https://github.com/r5-operating-system/r5os/issues/5997). "Put the computer to sleep after" made the Power page of a computer with a battery wider than the Settings window in the three draft translations: 798 to 868 pixels, where the page has 783. It is now "Naar slaapstand na", "Ruhezustand nach" and "Mettre en veille après", all shorter than the English line, which fits.

Calculated from the length of the texts. The drafts are still not used in R5, so nobody has seen this on a screen.

## 2026-12-27 - Tools: `unmount` works when the server of a share is gone

**Problem.** `unmount` looked at the path first. The root of an SMB share whose server is gone answers that with an error, so `unmount` said that the path is not accessible, also with `-f`, and the share stayed.

**What changed.** `unmount` leaves the path to the kernel, which finds the volume without the server. A path that is not there still gives an error, now the one of the kernel.

**Tested.** In QEMU with an SMB server that was stopped while a file on the share was open.

## 2026-12-26 - Temperature sensors: the drivers no longer write straight into a program (#6159)

**Problem.** The `ioctl()` of `pch_thermal` and `acpi_thermal` that gives the temperatures wrote its answer through the pointer of the program. On a processor with SMAP that faults in the kernel, and a wrong pointer was not caught.

**What changed.** Both fill a structure in the kernel and copy it with `user_memcpy()`, as `amd_thermal` does since #6154. A length that is given and too small is refused with `B_BAD_VALUE`. A length of 0 is still accepted: programs call these without one. The two drivers moved to `distro/`.

**Limits.** Read in the code, not tried on a computer: QEMU has neither sensor.

## 2026-12-26 - Two threads that write to one open file no longer lose data (#6156)

**Problem.** `write()` without a position read the position of the file, wrote, and moved the position after that. Two threads, or a program and its child, that used the same descriptor could take the same position. One wrote over the other. `read()` could give both the same part.

**What changed.** For a regular file, `read()`, `readv()`, `write()`, `writev()` and `lseek()` on one descriptor now come one after the other. The descriptor has a lock for its position. With `O_SYNC`, the next one does not wait for the disk. Calls with a position (`pread()`, `pwrite()`), pipes, sockets and devices are as before: one call on a pipe can wait for ever, and must not hold up the others. A thread that waits for its turn can be killed.

**Limits.** Two programs that open the same file themselves each have their own position, and still have to use `O_APPEND` or a lock.

## 2026-12-26 - Disk images: a new image with the name of a deleted one works (#6105)

**Problem.** After an image was mounted, its virtual disk stays. When the file was deleted and a new one was made with the same name, `mkfs` got the old virtual disk, because it was looked up by the path only. That disk still had the deleted file open, so the new file stayed empty and `mkfs` said "invalid superblock". `mount` then removed the old disk, so the next time it worked.

**What changed.** A virtual disk remembers which file it was made for. Another file with the same path gets a disk of its own, and the old one is removed. If a volume on the old one is still mounted, both stay: the mounted volume works on the old file.

**Limits.** That is only so when the new file is there at once. The kernel looks every second whether the file of a virtual disk is still at its path. When it is not, a volume on it is unmounted, also when it is in use. That was so before.

## 2026-12-26 - ext2, ext3 and ext4: a folder can be listed while it changes (#6130)

**Problem.** Listing a folder could stop with "bad data" when another program removed a file from it at the same moment. The driver kept its place as a position in a block. When a name goes away, the entry before it takes the space, and that position could then be in the middle of an entry.

**What changed.** Each time the listing goes on, the driver walks through the block to the first name at or after its place, as Linux does. It also sees blocks that the folder got since. When the first name of a block is removed, the second one stays where it is: it was moved to the front, and a listing that was already there skipped it.

**Limits.** In a folder with an index, a block that is full is split, and half of its names move to a new block. A listing that had passed them gives them a second time. The other half is sorted, so a name that the listing had not seen yet can end up before its place, and is left out. Both were so before, and #6130 stays open for them.

## 2026-12-27 - NTFS: a file that could not be made leaves nothing behind

**Problem ([#5978](https://github.com/r5-operating-system/r5os/issues/5978)).** When memory ran out while a file was made on an NTFS disk, three things could go wrong: the driver deleted a node that the kernel still used, a reference was never given back, and the file stayed on the disk although the program got an error.

**What changed.** `fs_create()` makes its cookie before the file, so nothing can fail after it. When `fs_generic_create()` cannot publish the new node or give it a file cache, it removes the file from the disk again and gives the node back to the kernel with `remove_vnode()` and `put_vnode()`.

**Limits.** Found and fixed by reading. These errors only happen when memory is nearly gone, and were not provoked.

## 2026-12-27 - Files: the target of a very long symlink is read right

**Problem ([#5981](https://github.com/r5-operating-system/r5os/issues/5981)).** The kernel read at most 1024 characters of the target of a symlink, but told the program the length of the whole target. A program with a larger buffer, such as `cp`, then took what happened to be in the rest of its buffer for a part of the target.

**What changed.** `_user_read_link()` reads up to 4096 characters, as much as Linux allows, and never says that it filled in more than it did.

**Limits.** R5 itself cannot follow a target of more than 1023 characters, and still gives "Name too long" for it.

## 2026-12-27 - NFS: close() reports lost data, and rights and locks are right

**Problem.** Five faults, all found by reading the code.

- `close()` said nothing when the last data could not be stored on the server ([#6107](https://github.com/r5-operating-system/r5os/issues/6107)).
- A share with `..` in its path could not be mounted ([#6111](https://github.com/r5-operating-system/r5os/issues/6111)).
- When a server still knew an old lock owner, one refused lock could block opening files on the whole volume ([#6137](https://github.com/r5-operating-system/r5os/issues/6137)).
- After a restart of the server a file was asked back as the user who opened it first, also when that user can only read it ([#6138](https://github.com/r5-operating-system/r5os/issues/6138)).
- Opening a file that somebody else had open used an answer about rights of up to a minute ago. And a kernel thread looked up a file again as user 0 ([#6139](https://github.com/r5-operating-system/r5os/issues/6139)).

**What changed.** The close hook writes back and commits, and returns the error; the free cookie hook does that again only after a success. `FileSystem::_NormalizePath()` takes `.` and `..` out of the path before it is used. Every lock owner has a number of its own in its name, and the open owner's sequence number goes back when correcting it did not help. `OpenState` keeps the user who opened with more rights, behind a lock. `Inode::Open()` asks the server for the rights. `HandleErrors()` gets the user of the request, for looking up the file again.

**Limits.** With a write delegation the data stays in the cache at `close()`, as before, so an error comes later. Opening a file that is already open costs one more request.

## 2026-12-27 - Windows: glass and the mouse wheel follow a view that moves

**Problem.** When a view with glass moved or changed size inside its window, the compositor kept the glass where the view was, until something else rebuilt the clipping ([#6055](https://github.com/r5-operating-system/r5os/issues/6055)). And after a change between light and dark, the compositor learned about it last and drew nothing again, so a part of a window could keep the old glass ([#6044](https://github.com/r5-operating-system/r5os/issues/6044)). And the mouse wheel went on scrolling a view that was hidden, until the mouse moved ([#6007](https://github.com/r5-operating-system/r5os/issues/6007)).

**What changed.** After a batch of messages that moved, resized, scrolled, showed, hid or removed a view, `ServerWindow` asks `Compositor::GlassAreaMoved()` whether the glass of the window is somewhere else. Only then all windows are locked and `ClippingChanged()` runs, once for the batch. At the same moment `Desktop::R5OtherViewUnderMouse()` looks whether another view is under the pointer; if so the window gets the fake mouse move that Haiku already sends after a window opens or moves. Not while a button is down. `Desktop::_FlushPendingColors()` sets the dark glass before the programs hear about the new colours, and the compositor draws the screen again when it changes.

**Limits.** The opaque edge of #6044 was seen once and not again, so it is not proven that this was its cause.

## 2026-12-27 - Packages: no error for a source that was not fetched yet

**Problem ([#6047](https://github.com/r5-operating-system/r5os/issues/6047)).** On a fresh system the first `pkgman install` printed "Failed to open repository file" for a source that was simply new, and then went on as it should.

**What changed.** `BRepositoryCache::SetTo()` returns `B_ENTRY_NOT_FOUND` when the file does not exist, without starting the reader that prints the error. A file that is there but broken is still reported. A misplaced bracket in the same function gave its callers 1 instead of the error; that is right now too.

## 2026-12-27 - ext4: a slow disk no longer holds up the others, and a disk that fails stops the volume

[#6109](https://github.com/r5-operating-system/r5os/issues/6109). Two things that BFS got with #6052, now in the ext2 driver (ext2, ext3 and ext4).

- **The log.** When the blocks of a transaction are in their place, the block cache tells the driver, with its lock for the caches of all volumes held. The driver emptied the cache of the drive and wrote the superblock of the log right there, so a slow drive stopped every volume, and an ext4 image on another ext4 disk could wait for itself. The callback now only marks the entry (`Journal::_TransactionWritten()`). A thread of the volume does the work (`_LogFlusher()`, `_MoveLogStart()`), and so does whoever needs the space in the log. The same goes for the notice that a transaction is idle.
- **Errors of the drive.** `Volume::FlushDriveCache()` returned nothing. When the drive could not write its cache, the log went on over blocks that may never have reached the disk. Now the volume stops (`Volume::Fail()`): it is read-only, `sync()` and `fsync()` return an error every time, the unmount says so too, and nothing more is written. A drive that does not know the command works as before; the rule is the one of BFS. A superblock of the log that could not be written stopped the whole system, and now stops the volume.

- **A full log.** When a block of an older change could not be written and the log got full, the whole system stopped. Now the volume does, and the program gets an error. What was made before that stays. Errors of the block cache while a change goes to the log or is finished also stop the volume; they were ignored, so half a change could count as written.
- **Space in the log.** The check whether a change fits did not count the extra blocks that go with it, so a change could just run over the oldest part. The start of the log also has to be on the disk itself, and not only in the cache of the drive, before the space in front of it is used again. That includes the first change after the log of another system was replayed.
- **The thread** starts at the mount of a volume that can be written to, so making the first file can no longer fail for want of it.

`fsync()` has one flush less when there is a journal.

**Tested** with `scripts/quality/host-tests.py` on Linux. In every test the callback may not touch the disk any more, and two new cases let one flush of the drive fail, and fill the log while one block cannot be written. The tests have a thread for the log now, which the shell for file systems cannot start by itself. Not in QEMU yet.

**Limits.** What R5 writes to the log is still not replayed after a power cut ([#5946](https://github.com/r5-operating-system/r5os/issues/5946)).

## 2026-12-27 - exFAT: moving or renaming a file is safer when the stick is pulled out

**Problem ([#6082](https://github.com/r5-operating-system/r5os/issues/6082)).** R5 writes the new name first and then removes the old one, but all of that happened in the block cache, which writes to the stick in any order. When the stick was pulled out halfway, or could not write the block with the new name, the old name could be gone while the new one was not there. Found by reading, never seen on a real stick.

**What changed.** Everything that leads to the new name goes to the stick before the old name is removed (`flush_before_removal()` in `exfat_update.cpp`): the name, and also a folder that is new or got longer. The same goes for a file that is replaced, and for a name that has to move because it got longer. When that write fails, the rename gives an error and the file keeps its old name. In a small folder both names are often in one block, and then nothing extra is written. When a file replaces another one, the replaced one also goes from the stick before the old name does. A change of only capital letters no longer writes over a name that is in two blocks.

**Tested** with `scripts/exfat-write-test.sh` on Linux: the order of the writes, a write that fails, and a power cut in the worst order during a move to a new folder, to a folder that got longer, and over another file. With only the block of the new name written, the file was gone in that test. Not on a real stick.

**Limits.** The driver does not empty the cache of the stick itself, which could still change the order. Moving many files to another folder is slower, as each file waits for the stick; how much has not been measured yet. Other changes of a name in two blocks, such as a new size, still go over the old one.

## 2026-12-26 - checkfs: two faults in one folder no longer keep each other in place

**Problem ([#6040](https://github.com/r5-operating-system/r5os/issues/6040), point 1).** `checkfs` keeps an entry that leads to nothing when a file says that it has that name, because the file may need it. It did that too when the file was in the same folder under another name. The run was then incomplete, so the name of the file was not repaired either, and every next run ended the same way.

**What changed.** Only a file that no entry in the folder leads to keeps the broken entry (`CheckVisitor::_HasEntryFor()`). In the other case the entry goes, and the file gets the name that the folder has.

**Tested.** Two new host tests make this damage. In the first, one run of `checkfs` repairs all of it and a second finds nothing; without the change both runs leave it. In the second the file is in no folder, and the entry has to stay. Not run in QEMU or on a real disk.

## 2026-12-26 - Host tests: three kinds of damage that checkfs cannot repair at once

Part of [#6040](https://github.com/r5-operating-system/r5os/issues/6040), point 4. Only tests changed.

- An index with 4200 wrong entries. One run removes 4096 of them and says that there are more, the second does the rest, and the third finds nothing.
- An index whose first block is damaged. `checkfs` says that it leaves it alone, and files can still be made and removed. The test also showed that no later run repairs it: [#6197](https://github.com/r5-operating-system/r5os/issues/6197).
- A disk that refuses the log during the repair. The volume becomes read-only and `checkfs` fails. The next run on a good disk repairs all.

Still without a test: the right link before a node without keys, and a check that cannot start.

## 2026-12-26 - Display: the right blacks and whites over HDMI (AMD)

**Problem ([#6164](https://github.com/r5-operating-system/r5os/issues/6164)).** R5 always sent colours from 0 to 255 over HDMI. In the formats of a television, such as 1920x1080 at 60 Hz, a monitor expects 16 to 235, unless it is told otherwise. R5 did not tell it. Dark greys could turn black, and light greys white.

**What changed.** R5 looks at the mode and at the EDID of the monitor. In a format of a television it sends 16 to 235. When the monitor says that the range can be chosen, R5 sends 0 to 255 and says so. In other modes, and on DisplayPort and the built-in screen, nothing changes. R5 now also knows the other television formats (720p, 1080p at 24, 25, 30, 50 and 120 Hz, 4K), and names them to the monitor. `docs/DISPLAY-CORE.md`, "The range of the colours on HDMI".

**Limits.** AMD with Display Core only. A monitor that says one thing in its EDID and does another shows wrong greys; there is no setting for that.

**Tested.** On a host: Display Core on a made-up chip with the EDID of the monitor from the Linux recording. It writes the same colour matrix as Linux. With a video capability block added to that EDID, it sends full range and the infoframe says so. `scripts/test-display-edid.c`: 18 modes. Not built for R5, not on a monitor.

## 2026-12-26 - BFS: without memory a command fails, and the system goes on

**Problem ([#6040](https://github.com/r5-operating-system/r5os/issues/6040), point 3).** Every change on a BFS volume is a transaction. When there is no memory to start one, most callers did not look, and the next line stopped the whole system in the kernel debugger ("Transaction is not running!"). That was so for making, removing and renaming files, folders, links, attributes and indices, for opening a file to write it anew, for a write that makes a file larger, and in `resizefs`. This comes from Haiku.

**What changed.** All of these look first, and return "no memory" with nothing changed. Two calls cannot fail, because the file is out of use by then: preallocated blocks of a folder, and the blocks of a removed file, stay in use until the next `checkfs`. An error when an attribute is made empty is no longer ignored: opening it fails, and the old value stays. Changing the size, owner or times of a file, and closing one, are in the pull request for #6149.

**Tested.** A new host test, `bfs-no-memory.cpp`, lets the transaction of twelve commands not start. Each fails, changes nothing, and the volume works on. Without the change `bfs_shell` stops at ten of them, and the two that empty an attribute leave the end of the old value behind the new one. The paths of `resizefs`, other changes of attributes, removed files and new volumes were only read. Not run in QEMU or on a real disk.

## 2026-12-26 - Files: O_SYNC and O_DSYNC work

**Problem ([#6075](https://github.com/r5-operating-system/r5os/issues/6075)).** A program can open a file with `O_SYNC` or `O_DSYNC`, so that every write is on the disk when `write()` returns. R5 took these flags and did nothing with them. A program that relied on them instead of `fsync()` could lose what it had written when the computer stopped. Haiku has this as well.

**What changed.** After a write to a regular file with one of these flags, the kernel does the same as `fsync()`, or `fdatasync()` for `O_DSYNC`, once for each call. This goes for `write()`, `pwrite()`, `writev()` and `writev_pos()`. When it fails, the write returns the error and the position in the file goes back to where it was, unless another thread moved it since. So a program that tries again writes to the same place. The data can be in the file then, but maybe not on the disk. The kernel itself waits only for the pages of the write, and for the zeros in front of it when it lies behind the end of the file. A signal does not end the wait, unless it ends the thread. The change and the test `bfs_fdatasync_test` come from air/OS (`0ec682feb9` and `e97157b617`, by jmgasper). R5 uses its own way to write the pages, which also waits for pages that the page writer has at that moment.

**Limits.** It is as good as `fsync()` is on that file system. That is not enough yet on SMB, where the server is not asked to write the data to its disk ([#6150](https://github.com/r5-operating-system/r5os/issues/6150)), and on FAT and NTFS, where the cache of the drive is not emptied ([#6151](https://github.com/r5-operating-system/r5os/issues/6151), [#6152](https://github.com/r5-operating-system/r5os/issues/6152)). The `fsync()` of the file system still goes through all pages of the file in memory and writes what is modified, so small writes to a large file are slow ([#6153](https://github.com/r5-operating-system/r5os/issues/6153)). Two threads that write to one descriptor without `O_APPEND` can still overwrite each other, as before ([#6156](https://github.com/r5-operating-system/r5os/issues/6156)). Such writes now take as long as the disk needs. The flags do nothing for attributes, and nothing for a disk that is opened directly. `fcntl()` cannot turn them on for a file that is open already, as in Linux. `O_RSYNC` is still accepted and does nothing.

**Tested.** `scripts/bfs-sync-write-guest.sh` in QEMU: all 24 rounds passed. On the build without this change 13 of the 24 failed, and files written with these flags had 0 bytes after the crash. Of the 100 records of two threads on one descriptor, 8 were lost without the change and none with it, in one run. Not tested: the position after an error, a signal during the wait, a real disk.

## 2026-12-26 - Windows: a menu field no longer makes a window ignore clicks

**Problem.** Found by reading the code for [#6104](https://github.com/r5-operating-system/r5os/issues/6104). A click on the label of a menu field makes the window skip mouse clicks, until the field gets the release of the button. The field does not always get that release. After a short click the thread of the menu can take it out of the window's queue, or it goes to the menu that has just opened. The window then skips every click until it is closed. Haiku has this as well.

**What changed.** The window only skips clicks while the menu of that field is open. When the release got lost, clicks work again as soon as the menu closes.

**Limits.** This is not what happened in the runs of #6104. Those clicked the button part of the field, and that does not make the window skip anything. The cause of #6104 is not known yet.

**Tested.** In QEMU: 56 short clicks on the label of Display language and 8 on that of Fixed font, each with a choice by keyboard and a click elsewhere right after it, and the window took every click. The build without this change passed the same 56, so the fault itself was not seen, only read.

## 2026-12-26 - Sleep: the AMD part of S0ix, and how deep the sleep was (#4669)

**Problem.** S0ix refused every computer with an AMD processor. An AMD processor only goes into its deepest state when its power controller hears that the system is ready, and R5 did not tell it. On no computer could you see whether the deepest state was reached.

**What changed.** All of it only with `s0ix true` in the settings of the sleep, which is off by default; only the changes in the temperature driver are always there. S3 is the same as before.

- First a comparison of everything Linux does with everything R5 does, on the same two computers: `docs/design/SLEEP-S0IX-DIFF.md`, more than 40 lines. The code follows from that.
- The firmware calls of AMD, next to those of Intel and Microsoft, in the order that was recorded. Some firmware forgets to count function 0 when it says what it has; R5 sees that from the answer, without a list of computers.
- The message to AMD's power controller, before the rest and after it, with the alarm of the clock. `r5_s0ix_vendor.cpp` and `r5_amd_pmc.h`. The registers and the messages are those of FreeBSD's `amdsmu` (BSD-2-Clause) and of our recording. A controller that answers too late still hears after the wake that the computer is on again.
- The counters: on Intel the two of the firmware's LPIT table. On AMD the log of that controller, as numbers.
- What kept the computer out: the PCI devices of the firmware's own list that are more awake than it wants. In the one line of the syslog after a wake.
- The temperature driver of AMD (`amd_thermal`) and S0ix read through the same two registers, so they now take one lock. Without it, S0ix could have taken a temperature for an address. An address in the computer's memory is refused as well. That driver also wrote straight into the memory of the program that asks for the temperature by `ioctl()`, which the processor does not allow the kernel (SMAP); it uses `user_memcpy()` now.
- The interrupt of AMD's GPIO controller is heard in every such sleep, also without an alarm: firmware can report a wake by USB there.
- `docs/GRAPHICS.md` has the design for the GPU and the display around such a sleep. No code.

**A mistake that was corrected before the build.** The first version took the layout of the controller's log, the names of its blocks, the times of the chipset, a pause of 2.5 seconds and one more processor from air/OS. That file is MIT, but it says itself that Linux (GPL) is where they come from. They are out: what is left has a source that R5 can use (`docs/design/SLEEP-S0IX-DIFF.md`, the last table), and the rest is in #6157 and #6158.

**Limits.** A computer with an AMD or Intel GPU still stays awake: the graphics driver cannot sleep yet, and says so. So do some smaller drivers (`docs/POWER.md`, section 6), and R5 that was started from a USB disk. The controller of one kind of AMD processor was recorded by us; the values of the others come from FreeBSD. On AMD the syslog does not say yet how long the processor was in its deepest state, only the numbers from which that can be found (#6158). For Intel, which blocks kept the chipset awake is not shown: that is only known from Linux, which is GPL. Why Linux did not wake once on the AMD computer (step 5-keyboard of the recording) is not known.

**Tested.** On a host: `scripts/test-sleep-order.sh`, with a power controller that is played (also one that answers too late or not at all), and the numbers and tables of the recordings. The kernel files were checked with the cross compiler. In QEMU: S3 with one and with four processors, and S0ix (`s0ix test`), with ten sleeps in a row while disks, network and sound work. **Not tested:** no computer. QEMU has no AMD firmware for S0ix, no counters and no power controller.

## 2026-12-26 - BFS: a search does not find files that do not match

**Problem ([#6071](https://github.com/r5-operating-system/r5os/issues/6071)).** BFS keeps the size and the time of every file in an index, and queries use those. Closing a file that was written to brings the indices up to date. BFS looked whether the file was removed before it had the lock on it. When another program removed the file just in between, the close put it back in the indices. Nobody took it out again, and a query found whatever file got its place later. Haiku has this as well.

**What changed.** `bfs_free_cookie()` looks again when it has the lock. If the file is gone by then, or was never really made, the indices are left alone. The fix and the test `bfs_index_race_test` come from air/OS (`10de4a1287`, by jmgasper). The other places in BFS that write to these indices were read as well, and check it under the lock already.

**Limits.** Wrong entries from before stay until `checkfs` is run on the volume, which finds and removes them. The race itself is only checked by reading. `scripts/bfs-index-race-guest.sh` runs the test in QEMU; it was not run yet.

## 2026-12-26 - Appsolutely: TowerUp 1.0.1

**What changed.** TowerUp 1.0.1 takes the place of 1.0 (owner, 26 Dec 2026). The names and messages are clearer, the bar has six groups, a new tower first asks for a lobby, and an empty tower is no longer saved (r5-apps, pull request 4). The store text says "condos", as the game does. PecoBeat has a new picture, because a corner of Deskbar was in the old one.

**Tested.** In QEMU: an update from 1.0 with a saved tower, the names in English, Dutch, German and French, light and dark. The package was downloaded again after the upload and has the same sha256. **Not tested:** a real GPU, larger text.

## 2026-12-26 - Sleep: devices go to their lowest power, and a USB keyboard wakes S0ix (#4669)

**Problem.** In S0ix R5 stopped the devices but left them on (D0). The firmware lists devices that have to be in D3 before the chipset or the processor goes into its deepest state. And a USB keyboard or mouse could not wake the computer.

**What changed.** The devices only go to a lower power state with `s0ix true`, which is off by default. With sleep off, two things are new: the USB driver notes that there is a keyboard or mouse that could wake the computer, without asking the firmware, and the ACPI module has a lock around its lists of wake devices. S3 does the same steps as before, but the kernel now takes the ACPI module before the devices stop, and keeps it.

- The PCI bus manager puts the devices into D3hot after their drivers have stopped them, and the firmware does its part (`_PR3`, `_PS3`, `_PR0`). Which ones stay on follows from their class and from what is behind a bridge (`r5_sleep_power.h`). No list of devices, and never D3cold.
- An NVMe disk is shut down when the firmware says that it loses its power (`StorageD3Enable`). Otherwise its cache is written after the last write, it goes into its own deepest power state and stays in D0. The recordings of Linux show one laptop of each kind.
- USB keyboards and mice wake the computer from S0ix when the Power page allows it. The wake signal is the PME bit of the controller.
- The firmware is asked whether a controller may wake the computer when S0ix is on and somebody wants to know, once for each. The Power page has no choice for a USB keyboard while sleep is off.
- A device that forgets its settings in D3hot also gets those of PCI Express back: LTR, ACS, the masks of AER, and the L1 substates of both ends of a link. The syslog says what was lost.
- A message of the firmware that a device woke counts as a wake, when the firmware has a method for that event. Without one ACPICA sends the message itself for every signal on the event, and then the PME bit of the controller decides.
- While the controller is in D3hot, its interrupt handler leaves its registers alone. They then read as all ones, which would have looked like an interrupt of its own.
- Settings: `s0ix_devices false` leaves the devices in D0. With `s0ix test`, the test in QEMU, they stay there unless `s0ix_devices true` is set.

**Limits.** A computer with an AMD or Intel GPU still stays awake: the graphics driver cannot sleep yet. So do some smaller drivers, and R5 that was started from a USB disk. Only USB keyboards and mice with the boot protocol count, on an xHCI controller; Bluetooth ones do not. In S3 USB does not wake the computer. How the wake signal of the AMD laptop arrives is not known: its firmware has a GPE and a GPIO for it, so R5 looks after every event. PCI domains other than the first stay in D0.

**Mistakes on the way, found in review.** The first version asked the firmware at every start and every time a USB keyboard was plugged in, also with sleep off, and two threads could change the same list. It wrote the cache of an NVMe disk before the last write could be in it. And on the way back it could wait for a lock that another thread held while it waited for the disk that was still asleep. The second version took every signal on an event without a method for the USB keyboard.

**Tested.** On a host: `scripts/test-sleep-order.sh`, with the new `sleep_power_test.cpp`. The kernel files were checked with the cross compiler. In QEMU, 26 Dec 2026: the new `scripts/test-sleep-devices.sh` slept six times, with the network card and the NVMe disk in D3hot each time, and stopped four times as asked, without a panic. Sleep to memory and `s0ix test` still work with it. **Not tested:** not on a computer.

## 2026-12-26 - NFS: a mapped file can be read after it is closed (#6128)

**Problem.** Three faults in the nfs4 file system.

- A program can map a file with `mmap()` and then close it. A page that was not in memory yet could not be loaded any more, and the program crashed.
- Reading for the cache went out as user 0, because a kernel thread sends these requests. A server that does not trust user 0 (`root_squash`) can refuse that for a private file. Writing went out as the right user, but without the extra groups.
- After a rename over a file whose data was still on its way, the log got about 60 lines "Stream GetInt != op!", and the error was "Invalid argument" instead of "No such file or directory".

**What changed.**

- `ReadDirect()` and `ReadFile()` go on without an open file, with the anonymous state ID, as writing does since #6117. The same happens when the file is open for writing only by now and the server refuses the READ for that reason. When another program has the file locked, the read fails at once instead of waiting for ever.
- `RPC::Credentials` holds a user, a group and up to 16 extra groups. The open file, the delegation, the cookie and the node keep one, and every request that is sent for somebody else uses it. Before, the extra groups were those of the thread that sent the request.
- Reading for the cache goes out as the user who opened the file for reading last. When the server refuses, it is tried as the user of the open file, and then as the user who opened it for writing last. For a file that is open for writing only, the user of the open file is first. Writing tries the user who opened the file for writing, when the first user is refused.
- `ReplyInterpreter` keeps the first error of a reply. The server stops at the operation that fails, so there are no answers after it. That repairs all callers that did not look at the result of `PutFH()`, not only `WriteFile()`.
- `scripts/nfs-test-server.py` has `--check-users`: it checks the user, the group and the extra groups at ACCESS, OPEN, READ and WRITE, and shows them. The command `owner` gives a file to a user and a group.

**Limits.** A server can refuse the anonymous state ID; then the read still fails. When the server dropped the open file while a program still has it open, reading fails until the file is opened again, as before. A user with more than 16 extra groups sends the first 16, as before. With three users on one file, the writer who still has the right may not be among those that are tried; the data then stays in the cache. `fsync()` can report an error although the write went through, because COMMIT is not tried again as another user. Still open: the wait for each file at an unmount without a server (#6136), a wrong sequence number after a lock (#6137), and the user after a restart of the server (#6138).

**Mistake.** The first version of this change also let some requests fail at once when the server did not answer. The review found that this could leave locks and open files behind on the server. It was taken out, see #6136.

**Tested.** In QEMU (AMD64), 26 Dec 2026, with NFS-Ganesha and with `nfs-test-server.py`: a file was mapped and closed after a new mount, and all its pages were right. With `--check-users`, a user with the extra group could read a private file, also through the cache, and a user without it could not. 15 renames over a file that was just written gave the right file on both servers, and no "Stream GetInt != op!" in the log. Copying, moving, links, small files and four copies at once passed as before. **Not tested:** a Linux server or a NAS.

## 2026-12-26 - Pulling out a FAT stick while it is written (#6127)

**Problem.** Two faults, both seen in QEMU with a FAT32 stick that was removed during a write.

1. `updatefats()` copies a FAT block to the other copies of the FAT. It said "getblk() never fails" and used the result without a check. In R5, `getblk()` reads the block, and gives nothing when the disk is gone. The system stopped in the kernel debugger.
2. `unmount -f` never ended. `fs_unmount()` kept saying that the root folder had one reference too many.

**Who kept that reference.** Another `fs_unmount()`. When a disk goes away, the disk device manager unmounts its volumes itself. That thread holds `sMountOpLock` and waits until nobody uses the volume. A program that calls `unmount` with a path takes a reference to the root folder, and kept it while it waited for `sMountOpLock`. Each waited for the other. This was found by reading the code. The two threads were not looked at in the debugger.

There was a second way to the same end. `fs_mount()` and `fs_unmount()` take `sMountOpLock` first and then the lock of the disk device. The disk device manager held the lock of the device, and that of the manager for a partition, and then called `vfs_unmount()`.

**What changed.**

- `fs_unmount()` only keeps the number of the volume while it waits. When somebody else has unmounted the volume meanwhile, a call with a path waits until that is really done, and then returns without an error: the file system of the other thread can still be writing. Before, that was a panic. A path that is not a mount point is refused before the volume is synced.
- `KDiskDeviceManager` unmounts the volumes of a disk before it removes the disk, one at a time and without holding the device: for a disk that is pulled out, for a card that is taken out of a reader, and for a disk image. When one volume of a disk cannot be unmounted, the others still are. `KDiskDeviceManager.cpp` is now in `distro/`.
- An image file that got its own disk device for a mount: the device is unlocked before it is deleted. Before, a second mounted partition of the same image could lock up.
- A partition that is mounted can no longer be deleted. Uninitializing a mounted partition was refused already, but left it busy for ever.
- FAT, `updatefats()`: a copy that cannot be read is skipped, with a line in the syslog. The other copies are written. When the link to new clusters could not be written, all of them are given back, not only the first.
- FAT, `extendfile()`: two more `getblk()` calls without a check, and a panic when the FAT could not be read. They return an error now, and the caller takes the new clusters off the file again.
- FAT, `getblkx()`: when one block of a cluster could not be read, the blocks before it stayed in use for ever, and the next user of the buffer found old pointers. `malloc()` was not checked. `bdwrite()` lost the buffer after an error. `vfs_bio.c` is now in `distro/`.
- FAT, `deget()`: when the FAT could not be read, a folder got size 0 and looked empty. A new file could then make FAT free the clusters of that folder. After a read error, opening the folder is an error now. When its chain leads out of the volume, the folder shows the part before that, and the volume is read-only, so that the files can still be copied. The memory of a node that could not be read is freed.
- FAT, `dosfs_release_vnode()`: after an error it stopped half way. The file cache stayed, and the file could not be opened again until the next mount.
- FAT, `removede()`: after a failed delete, the size of the file was not written any more. Once the entry of the file is gone, an error further on (the rest of a long name) no longer makes the whole delete fail, which left the file half deleted in memory.
- FAT, rename: the result of two lookups was not looked at. After a read error, the wrong entry could be removed. A read error also no longer counts as "the target does not exist".
- FAT: a volume that was dirty at mount stays marked as dirty, and so does one where a FAT copy was skipped, an entry could not be written, or the root folder could not be read. Before, an unmount in R5 marked it as clean, and no other system offered a check.
- FAT: a rename could keep a reference to the target, `readdir` with a small buffer kept a block, and a mount that failed on the volume label kept the block cache.
- Block cache: when a block could not be read, it stayed counted as "being read". The unmount then waited for it for ever, with every file system. This was found in QEMU with the first build of these repairs: the stack of the hanging thread showed `block_cache_delete()`. Haiku has it as well.
- Block cache, found in the review of that: a thread that waits for a block no longer looks at it when the read failed, because it is freed then. A block that is read ahead can no longer be used for something else, or freed, while the disk still writes into it.

All other calls of `getblk()` and `bread()` in FAT were read. They check the result.

**Limits.** Data that was not on the stick yet is lost, and the stick has to be checked afterwards. With a bad block in the second FAT, that copy is older than the first. A FAT32 volume whose root folder cannot be read is no longer mounted. A folder whose chain runs in a circle still looks empty. A delete that cannot be written to the disk at once reports no error; the syslog has a line. R5 cannot check a FAT volume itself, so a dirty stick stays dirty until another system or `fsck.fat` checked it. Between the moment a card leaves its reader and the end of the unmount by the system, `unmount` can say that the volume is busy.

**Tested.** In QEMU (AMD64), 26 Dec 2026. A FAT32 stick was pulled out four times while files were copied to it: no panic, and `unmount -f` was done in at most 10 seconds. The stick was mounted again each time, and the files from before could be read. After more than one pull its FAT was damaged; the volume then became read-only by itself, as it should. Two unmounts at the same moment: one works, the other can say that the volume is busy, and nothing is lost. Also 300 long names, a rename, and a disk image that is mounted, written, unmounted and compared. **Not tested:** a real stick, a card reader, and a bad block in a FAT.

## 2026-12-26 - Disks: a read, a write or a flush that failed is reported

**Problem.** Found by reading the code, in a review of #6052. Haiku has all of it.

- **SATA.** When a disk refused a command or could not carry it out, the driver passed that on without a reason, and the SCSI layer took it for a command that worked. A bad sector gave a program the wrong contents instead of an error, and a failed write or flush counted as saved.
- **SCSI.** A drive can say afterwards that an earlier write failed. It does not carry out the request that gets this answer. R5 took that answer for "fine", so two writes were lost and nobody heard of it.
- **USB.** After five failed flushes in a row, or one refused one, a USB disk counted as a disk without a cache, also when it had flushed before.

**What changed.** The SATA driver says what went wrong, with the same codes as the driver for older ATA disks. A request that the bus calls failed is never fine anymore. After "an earlier write failed" the request is sent again, and the next flush gives an error. A USB disk that did one flush keeps its errors, and the disks in one card reader no longer decide for each other.

- **No flush is no error.** A SATA disk that does not have the command is not asked, and a disk that refuses it counts as one without a cache.
- **A lost write is told to everybody.** A drive may say only once that it could not write its cache. When `sync()`, another volume or the `close()` of a program got that answer, the next flush worked, and BFS went on as if its log was on the disk. devfs now counts the failed flushes of a disk, and every open file of that disk and its partitions hears of each one once. `sync()` returns the error too.
- **A flush is tried again** after a reset or "becoming ready", and it can take a minute, as in Linux; it was 20 seconds for SATA and 10 for USB and other SCSI disks. A disk that stays silent is not asked again, because everything that uses it waits, and the shutdown too. A USB disk that never did a flush gets 20 seconds, as before. When something was written since the last flush and the drive says that it was reset, the flush works and still gives an error, because the cache of the drive can be empty.
- **An error of the SATA link** without a word of the disk no longer counts as success: the command is sent again. An error from a moment when the port had nothing to do no longer counts for the next command.
- **Another card in a reader** does not get the error of the old one. A volume that was on the old card hears that it is gone.
- **A USB disk that is "becoming ready"** stays in use. The driver took that answer for "no disk", and refused every read and write after it.

**Tests.** `scripts/test-disk-errors.cpp` is new. It compiles the SATA and SCSI sources as they are and gives them the answers of a disk. With the old code 30 of its checks failed in the first version. What the USB driver and devfs decide after a flush is in headers of their own, and the test runs those too. With one fix at a time taken out it fails every time. The drivers around it are compiled with the compiler of R5, and only checked by reading.

**Limits.** All flushes at the end of `sync()` use one open file per disk, so of two FAT volumes on it only the first one reports the error. A drive that was reset and did keep its cache stops a BFS volume without need. A slow USB disk whose very first flush takes longer than 20 seconds gives an error. A disk with bad sectors can now show errors that were hidden before. Not tried with a real disk that fails.

## 2026-12-26 - close() and sync() tell when data can be lost

**Problem.** Found while reading the code for the BFS round. When a volume stops after a disk error, `close()` of a file on it still said that all was well. The kernel threw away what the file system returned, for every file system. Haiku does the same. The kernel call behind `sync()` also returned no error. When the close hook of a file system failed, the locks that a program had on the file stayed.

**What changed.** `close()` returns the error for a regular file that was open for writing. BFS and ext2 now report a volume that has stopped; exFAT already returned its errors, but nobody saw them. FUSE errors have the right sign, and a FUSE file system that has no flush gives no error. Everything else, such as devices and sockets, answers as before, because several drivers return an error for a `close()` that went well. `sync()` in the kernel tries every volume and returns the first error. Locks are always released. See `docs/KERNEL.md`.

**Tests.** The host tests stop a BFS volume while a file is open twice: `sync` and the writer get the error, the reader does not. A test of ext2 failed now and then with "Invalid argument" (#6051). That was `fs_shell`, the program that runs the tests: a new file gets the number of a removed one, and somebody else can still be looking at the old file. The kernel waits then, but `fs_shell` did not. Now it does. With 12 of these tests at once, 23 of 60 failed on `main`; now one does, for another reason (#6130).

**Limits.** `close()` writes nothing extra, so a program that must be sure still calls `fsync()`. Only the last `close()` of a file that is open more than once through `dup()` or `fork()` gives the error, and after a forced unmount none does. A BFS volume that stops because its data is damaged says so together with #6052. The C function `sync()` cannot return an error, so the `sync` command does not show one. The change in the kernel itself, ext2 and the locks are only checked by reading. Not run in QEMU yet.

## 2026-12-26 - Appsolutely: TowerUp, ClipUp, Randomizer, PecoBeat and R5 ToDo

**What changed.** The five are in the source R5 apps (owner, 26 Dec 2026). They are built from the r5-apps repository and released here as `pkg-*`, with their lines in `distro/packages/packages.sha256`, and texts, icons and screenshots in `distro/appsolutely`. All five are MIT. The shapes of the people in TowerUp come from MakeHuman (CC0).

**Tested.** In QEMU: the five packages install together, start and work. Each package was downloaded again after the upload and has the same sha256. `appsolutely-pages.py` makes the pages for 25 apps. **Not tested:** a real GPU, larger text, TowerUp in French.

## 2026-12-26 - BFS: a deleted file does not come back with the contents of another

**Problem.** Found by reading the code (#5863), and Haiku has it as well. BFS gave the blocks of a deleted file to a new file at once, while the delete was still waiting in memory or in the log. After a crash at that moment, two things could happen:

- the deleted file was back, with the contents of the new one. A program that saves with "write a new file, rename it over the old one" could lose both.
- the log still had an old inode or a part of a folder for such a block. The next mount wrote that over the contents of the new file, also when it was saved with `fsync()`.

**What changed.** A freed block waits until the log on the disk does not need it anymore. When the disk is nearly full and only such blocks are left, BFS writes its log first and then goes on. TRIM leaves these blocks alone as well; it writes the log first, so that what was just deleted is trimmed too. Making a volume smaller with `resizefs` crashed, because it released a lock that it had never taken; that works now. If it fails while the new size or the new place of the log is written, or after that, the volume becomes read-only. A file whose preallocated blocks cannot be given back at the close keeps them all; before, a part could be gone while the file still counted on it. The disk format is the same. How it works is in `docs/KERNEL.md`, "What a crash can lose".

**Tests.** Two new cases in `scripts/quality/bfs_log.py`, both on a nearly full volume and with both block caches. With blocks free at once, 178 of 187 disks had a deleted file with the contents of another one, and 13 or 14 of 191 a damaged file after `fsync()`. With this change none has. A change that runs out of space after the log was written in its middle is taken back completely, and the free space is the same as before. A link and an attribute are made while only freed blocks are left. The volume is also made smaller, and read back, also when files have to move, when another program fills it in the meantime, and when any write of the superblock fails.

**Limits.** Space that was just freed can take a moment to be usable, and on a nearly full disk that costs a write of the log. TRIM and everything with two threads are only checked by reading: `bfs_shell` has no TRIM. A new file that was not saved with `fsync()` can still show old contents of the deleted file after a crash, because its size goes to the disk before its contents. When a computer stops while a file is being deleted, its blocks can stay in use until the next `checkfs`; it was like that before. Making a volume larger fails, as before (#6102), and a volume where `resizefs` moved files cannot be unmounted (#6132). Not built into an image yet, and not run in QEMU.

## 2026-12-26 - BFS: a crash leaves whole changes, and fsync() writes the log

**Problem.** Found by reading the code (#5862, #5864, #5983). Haiku has them as well.

- BFS writes finished changes to its log in batches. When the last change did not fit, the batch was split, but the log also got a part of that unfinished change. After a crash at that moment 50 of 500 changed files had the new permissions, or the volume could not be checked anymore. The block cache also counted new blocks more than once, so a large change after a split failed, and it lost new blocks of that change. A block that was freed around a split could be written over the file that had it by then.
- `fsync()` wrote the contents of a file, but not its size, its blocks or its name. After a crash a new file was gone.
- After a change that failed, the free space of the volume was wrong until the next mount.
- A drive writes its own cache in any order. BFS flushed that cache after the superblock, but not between the log and the superblock, and not before the superblock let go of the log. After a power cut the log could then have a hole, or blocks that were only in the log could be gone.

**What changed.** The log gets the contents that belong to the finished changes, and the block cache moves the rest to a new transaction in one piece. `fsync()` and `fdatasync()` write the log when the file or its folder has a change in it. The free space is put back when a change is taken back. Two threads could write the superblock at the same time; there is a lock now. The cache of the drive is flushed around every write of the superblock. When the drive cannot write its cache, the volume becomes read-only and `fsync()` gives the error. Once a flush worked on a volume every error counts, also a time-out; a drive that never knew the command works as before. The same happens when BFS finds that a volume is damaged: nothing is written after that, and `fsync()` gives an error. A time-out is not tried again, because a drive that was reset would say that all is well without what it lost. An unmount shows the error of its last flush, and a change of almost exactly the size of the log is refused at once; before, it was accepted and then nothing after it could be written. ext2 had the same mistake with an unfinished change in the log, and that is fixed too. The disk format is the same. How it works is in `docs/KERNEL.md`, "What a crash can lose".

**Tests.** `scripts/quality/bfs_log.py` is new. It writes down every write of `bfs_shell`, stops after each block (at most about 90 places per test), also with a part of the writes since the last flush left out, mounts what is on the disk then, runs `checkfs` and reads the files back. All of it also runs with the block cache of the kernel, which is compiled for the host. The tests fail with the code of before.

**A mistake on the way.** The first version flushed the drive in a callback of the block cache, with a lock held that is for all volumes. A slow drive would have stopped every volume, and a BFS image in a file on a BFS disk could wait for itself. The log flusher does it now, and a test fails when a flush or a write is done with that lock held.

**Limits.** After a crash a freed block that a file has by now can still get its old contents back from the log (#5863), also after an `fsync()` of that file. The next pull request is about that. An `fsync()` costs one write of the log now, and a write of the log two or three flushes instead of one. What that costs is not measured yet; `scripts/bfs-speed-guest.sh` does it in QEMU. Two threads that write the superblock at once are only checked by reading. A flush by `sync()` or another volume on the same disk can still take an error away from BFS; the pull request about disk errors (#6101) solves that for all of them. The virtio disk driver has no flush, so a virtual machine with such a disk keeps the old risk. Not built into an image yet, and not run in QEMU.

## 2026-12-26 - No needless USB errors after a wake (#6129)

**Problem.** After a sleep, some USB devices are added again as new ones, for example a sound device. The old one is removed first, and what was queued on it is cancelled. After that cancel, the driver told the controller where to go on in the ring. The controller had been reset and did not know the endpoint, so the syslog showed "Endpoint not enabled" and "could not restart the ring", eight times for one sound device. The device itself worked.

**Cause.** The contexts in memory still said "stopped", from before the sleep. Only a device that is set up again got new ones. For the others, the driver believed that the controller still had their endpoints.

**What changed.** In the xHCI driver:

- `Resume()` clears the contexts of all devices after the reset of the controller, so every endpoint counts as disabled until it is set up again.
- Stopping or resetting a disabled endpoint sends no command.
- When something is cancelled on an endpoint that sleeps, only the ring in memory is written anew. The controller starts at the beginning of the ring after the wake, or the device is added as a new one. This also holds for a cancel during the sleep itself.
- Removing an endpoint that the controller does not have sends no command.

**Limits.** Real errors are still logged.

**Tested.** In QEMU (AMD64), 26 Dec 2026: a sound device behind a hub, a USB disk, a keyboard and a tablet through a sleep (S3). None of the errors came back, and all four worked after the wake: a file copied to the disk was the same, and sound was recorded. The sound device was also unplugged and plugged in again after the wake.

## 2026-12-26 - NFS: one slow server no longer stops the others (#6103, #6113)

**Problem.** One thread did the reading and writing for all NFS volumes, and one gave back all delegations. When a server kept answering "try again later", both waited, and every other NFS volume waited too. There was no limit to that. The count of open files of a volume was always 0, so when a volume moved to another server, the new one did not start to renew the lease. Mounting the same server many times in a row sometimes failed with "Name not found".

**What changed.** In `distro/rest/src/add-ons/kernel/file_systems/nfs4`:

- Every volume has both queues, `FileSystem::IOQueue()` and `RecallQueue()`, with a thread for each. The global ones are gone.
- A volume that is mounted "soft" (the default) stops asking a server that wants more time after `(retrans + 1) * timeo`, 6 minutes for each request by default. That is as long as it waits for a server that does not answer. "hard" still waits without end.
- `fOpenCount` counts the open files. `fUsageLock` keeps that count and the count of the server the same while a volume moves. The new server also gets the client ID that the files were opened with, unless R5 has one for that server already.
- `Connection::Connect()` tries another port when `connect()` says that the address is in use. After a failure it no longer closes the same socket number twice.
- `ServerManager::Acquire()` returns the error of the connection when there is no other address.
- Removing one server from the list of servers no longer forgets the others (#6118).
- `ServerManager` connects to a server, and deletes one, without holding its lock. Before, one server that did not answer could stop every mount and unmount. When the last volume of a server is gone, its open requests end at once (`RequestManager::Close()`), so nobody waits for a lease that is being renewed.
- Unmounting first stops the queue that can move the volume to another server. A move at that moment left freed memory in the list of the new server.
- Moving a volume no longer waits for the move of another one (`fMigrateLock`).
- A volume that moves keeps the old server until it is unmounted (`fFormerServers`). Before, a request that was still waiting there could use freed memory.
- `~Server()` first stops the thread that renews the lease, and then deletes the callback and the locks that thread uses.
- A request is finished under the lock of its list, so a thread that stops waiting cannot delete it meanwhile, and an answer that comes just before the wait is no longer missed.
- `retrans` is at most 1000. A very large number made a "soft" volume give up at once.
- The debugger shows both queues of a volume.
- The mount option `timeo` counts in seconds, as described. It was used as microseconds (#6119).

**Limits.** The 6 minutes are for each request, so a file with several of them can take longer. When a "soft" volume gives up while a file is closed, the data stays in memory and a normal unmount fails. A forced unmount loses it. Unmounting the last volume of a server that is gone can still wait until a connection attempt ends. A file that has to wait still holds up the other files on the same volume. When R5 used the new server already, open files of a volume that moves there keep the old client ID, and its lease is not renewed.

**Tested.** In QEMU (AMD64), 26 Dec 2026, together with #6117: 40 mounts and unmounts in a row; one server that kept asking for more time did not hold up a second one (a copy of 3 MB in under 1 s); with `timeo=5 retrans=1` a request to a stopped server gives an error after about 10 s, and the data is stored when the server is back; an unmount with the server stopped fails, and works after it is back; delegations that the server asks back; the 21 steps of the general NFS test on two servers. A copy in Python of the new way to remove a server kept the right servers in 20,000 random runs. A move to another server was only read. An unmount without a server took 56 s with 8 small files and `timeo=3 retrans=1`, as each file waits.
## 2026-12-26 - NFS keeps what a server has not stored yet (#6115)

**Problem.** R5 sends most data with an unstable WRITE, which the server may keep in memory until a COMMIT. Both answers have a write verifier that changes when the server restarts (RFC 7530, 16.3 and 16.36). R5 read that number and threw it away. After a restart between the two, the data was gone, the cache counted it as written, and `fsync()` reported success. A COMMIT that ran at the same time as a WRITE could also clear the mark that something had to be committed.

**What changed.** In `distro/rest/src/add-ons/kernel/file_systems/nfs4`:

- `Inode` keeps a copy of every unstable WRITE, with its verifier, until a COMMIT with the same verifier. The page in the cache is no help: it counts as clean and can be gone. With another verifier, `_ResendWrites()` sends the copy again, and asks the server to store it at once.
- The list of copies takes the place of `fWriteDirty`. A WRITE is in it only after its answer, so a COMMIT covers just what came before it.
- A newer WRITE to the same place also changes the older copy, so sending again never brings old data back. Making the file shorter shortens the copies.
- One COMMIT at a time for a file. Before, `fsync()` could return while the COMMIT of another thread was still on its way.
- From 4 MB of copies in one file, R5 sends a COMMIT itself. When that is not possible, above 32 MB for all files, or when memory is low, the server has to store the data at once, and no copy is needed.
- Reading and writing with `O_NOCACHE`, and attributes, used `memcpy()` on the memory of the program. With SMAP that stops the kernel. They go through a kernel buffer and `user_memcpy()` now (#6116), outside the locks, because that memory can be a mapped file of the same volume.
- `ReadDirect()` puts the copies over what the server answers, also when the file is shorter there. Without that, a page that had left the cache came back with the old contents after a restart. A change of a few bytes in it then wrote the old data over the good copy, and `fsync()` reported success.
- A new size is set with `fWriteLock` write-locked, so no WRITE is on its way. A WRITE that has to be tried again looks at the size first. Before, a file that was made shorter while the server answered DELAY could become long again. `fsync()` now returns `B_BUSY` when it had to leave out a part, instead of success.
- Copies of a closed file are sent again too, with the anonymous state ID. If the server refuses that, they are stored when the file is opened for writing. When the node leaves memory, the copies stay (`UnstableFile`) and go back to it when it is loaded again.
- Data that was still in the cache when a file was closed can be written now. `WriteDirect()` always needed an open file, so after a refused WRITE and a `close()` it returned `B_FILE_ERROR` for ever, and a normal unmount failed until the file was opened for writing again. When the file is not open, or only for reading, `_GetWriteState()` lets it use the anonymous state ID, as the user who had it open for writing last. The same goes for a file that the server dropped, for example after a restart, once no program has it open for writing. Until then the program that writes still gets the error, because its locks are gone too.
- A delegation for reading that is in the way of such data is given back.
- The volume has a `sync` hook that stores the copies of all files. A normal unmount fails while something is left, as it does for dirty pages. With `unmount -f` and at shutdown it goes on, and the syslog names the files.
- Copies of a file that was deleted on the server are dropped, with a line in the syslog. R5 asks for the root of the volume in the same request, because a server that has just started can say that every file is gone. Saving by renaming a new file over the old one does this too.
- After an error that is not about the file itself, `sync` and unmount do not try the other files. With a dead server each one took minutes.
- Renaming an attribute on an NFS volume used a null pointer (`Inode::Rename()`).
- A failed `close()` is logged with the node and the error, as nobody gets its result.
- `EndAIOOp()` took `fAIOLock` and `fStateLock` in another order than `ReleaseOpenState()`, and gave back only one of several references. Both are repaired, because the `sync` hook uses it too.

`restart` in `scripts/nfs-test-server.py` now also loses what was not committed.

**Limits.** With a write delegation the thread that writes does not send a COMMIT itself, because the server can be waiting for that delegation. A large file is then written with stable WRITEs after the first 4 MB, which can be slower. Copies win over what another client wrote to the same place meanwhile, as dirty pages do. A server that gives a file another handle after a restart (volatile handles) does not get the copies of a file that had left memory. The volume can then only be unmounted with `-f`. When memory gets low, no new copies are made, but those of open files stay until the next `fsync()`, `sync` or `close()`. When they add up to 32 MB, every NFS volume writes stable, which is slower.

**Tested.** In QEMU (AMD64), 26 Dec 2026, together with #6120, against `scripts/nfs-test-server.py` and nfs-ganesha. The server refused every WRITE while a file was closed, and took the data after that: `sync`, a normal unmount, and the same file after a new mount, also with a reader and with a delegation. A restart between WRITE and COMMIT, inside and outside the grace period, with the file open and closed: the same file. A file replaced by a rename while it had unsaved data, attributes, `O_NOCACHE`, making a file shorter: good. The 21 steps of the general NFS test pass on both servers. The first test found the data that stayed in the cache after `close()`; that repair is in this change. While a replaced file still has data on its way, the log gets lines such as "Stream GetInt != op!". They are harmless.

**Mistake.** The first version did not look at the copies when it read, and lost them without an error when a closed file left memory. Found in an independent review, before it was built.

## 2026-12-26 - USB: an endpoint stays stopped while its transfers are cancelled (#6098)

**Problem.** To cancel transfers, the xHCI driver stops the endpoint and unlocks it while it waits. A transfer that another thread queued in that time rang the doorbell, and that starts a stopped endpoint again (xHCI 1.2, 4.6.9). The driver then cleared the ring and freed descriptors that the controller could still be using. It did not look at the result of the command that moves the controller to the new start of the ring.

**What changed.** In `distro/kernel/src/add-ons/kernel/busses/usb/xhci.cpp` and `xhci.h`:

- Whoever clears a ring holds the doorbell (`doorbell_holds`). Transfers can still be queued, and the endpoint starts when the ring is ready. It is a count, because two threads can cancel at the same time.
- The doorbell is rung with the endpoint locked. Before, a thread could check that it was allowed, and ring after another thread had stopped the endpoint.
- While the driver waits for the controller, the ring stays as it is. Transfers that are queued then get their place on it after the command has succeeded. The controller goes on at the first free place, not at the start.
- When the controller refuses that, the driver stops the endpoint, resets it if it is halted, and tries once more. If that fails too, the descriptors are not freed, and the transfers that were queued get an error. The next transfer tries the restart again first (`_RepairEndpoint()`). Without that, the default pipe of a device could refuse everything until the device was plugged in again, because nobody cancels there. A cancel that cannot stop the endpoint leaves it to the next transfer in the same way. Before, transfers could wait for ever.
- The reset of a halted isochronous endpoint had the same fault. It uses the same code now.
- Removing an endpoint frees its descriptors after the controller has let go of the endpoint. If the controller refuses, they are kept until the slot is disabled.
- A descriptor knows for which ring it was made (`ring_clears`). The recovery of a stalled endpoint no longer sends the controller to a place from before a cancel. If the recovery fails, what is queued gets an error.
- When the computer sleeps and wakes while the driver waits for the controller, the queued transfers get their place on the new ring only after the controller has its new start. They are carried out, and not ended with an error.
- The kernel debugger does not start a transfer on an endpoint that is held. It would wait for ever.

**Mistake.** The first version of this change cleared the ring before the command, and wrote new transfers on it during the command. An independent review found that such a transfer could be reported as done without being carried out. It was never built.

**Tested.** In QEMU (AMD64, xHCI), 26 Dec 2026, in a full build with #6117 and #6120: 300 MB to a USB stick and back, the same, also after S3; the stick unplugged seven times while the raw device was written and read; a tone over USB sound ten times after the wake, as much sound as without this change. After the wake eight needless errors about the old sound device are in the log (#6129). Unplugging a stick with FAT while it is written still goes wrong (#6127), also without this change.

**Limits.** Found by reading, not reproduced. Not tested on a real computer, nor with a controller that refuses the new start.

## 2026-12-26 - A small NFS server to test with

**Why.** The repairs for #6074 are about answers that a normal NFS server gives only at rare moments, such as an expired open file or a server that has just restarted.

**What changed.** `scripts/nfs-test-server.py` is a small NFSv4.0 server in Python. It keeps its files in memory. Typed commands make it refuse the next request with a chosen error, forget all clients as after a restart, or ask for a file back. It listens on this computer only, unless `--listen` says otherwise.

**Limits.** TCP only, no permissions, and no NFS 4.1. It is a test tool, not a server for files.

**Tested.** On Windows with a small client script: open, read, write, lock, close, list and remove, a refused READ, OPEN and GETFH, a sequence number that is wrong, and a restart. R5 itself has not been connected to it yet.
## 2026-12-26 - NFS checks what a server sends before it is used

**Problem.** The NFSv4 file system trusted the sizes, counts and attributes in an answer. An answer that was cut short, or that left out an attribute R5 had asked for, could crash the system or keep it busy for ever. Found while reading the code for #6074.

**What changed.** In `distro/rest/src/add-ons/kernel/file_systems/nfs4`:

- Reading a number, a text or a list stops at the end of the message (`XDR.cpp`, `ReplyInterpreter.cpp`, `RequestInterpreter.cpp`). A read never returns more than was asked for. A message has a largest size: 4 MB of data plus 64 KB, or 64 KB for a request from the server.
- Every attribute is checked with `sHasAttribute()` before its value is used.
- A directory leaves out names that R5 cannot use: empty, too long, with a slash, or "." and "..".
- The port on which a server can reach R5 accepts only computers of which a folder is mounted, and a request only for a mount of that same computer. Before, it accepted every connection.
- Plain mistakes found on the way: a read larger than the buffer in `WorkQueue.cpp` never ended, a message that was sent in parts continued at the wrong place, group names were always looked up as user names, and the two parts of `fs_locations` were read in the wrong order (RFC 7531).
- A mount that fails for lack of memory no longer takes the volume out of a list that it is not in, which could crash.

**Limits.** A server that calls back from another address than the mounted one is no longer heard. It then stops giving out delegations, and everything else keeps working.

**Tested.** Read only. Not built, not started, and no NFS server was used.

## 2026-12-26 - NFS: an error from the server no longer crashes the system (#6074)

**Problem.** `NFS4Object::HandleErrors()` and its callers trusted what the server sent.

- `NFS4ERR_BAD_SEQID` led to `(*sequence)++`. Most operations pass no sequence, so that wrote to a null pointer.
- `NFS4ERR_OPENMODE` read `state->fDelegation`, also when there was no state. With a delegation it returned "try again" every time, without a limit.
- `NFS4ERR_BAD_STATEID` and four other errors were asserted never to come. R5 builds with `KDEBUG_LEVEL` 0, where `ASSERT()` does nothing, so only a debug kernel stopped there. In a normal build the read or write failed, although `NFS4ERR_BAD_STATEID` is normal just after a delegation was recalled.
- After an error on OPEN_CONFIRM the file counted as open already. Deleting its state then used a null pointer. A restarted server at that moment made the thread wait for a lock it held itself.
- Data that the server refused stays in the cache. Written again after the file was closed, it used the open state that was gone: a null pointer.
- An expired lease, a restarted server that gave no file back, an expired file handle and a failed move to another server were tried again for ever.
- While a delegation was recalled, reading and writing released a lock that they did not hold.
- `fsync()` hid a failed write. Truncating a file changed the local size and dropped the cached data before the server had agreed. Creating an attribute set the cached size of the file itself to 0.
- Sequence numbers of lock owners went on after errors that must not count (RFC 7530, 9.1.7).

**What changed.** From RenkuOS `dddc0d8918` and `6d88a5fbb4`: `NFS4ERR_BAD_SEQID` is retried only when there is a sequence. The asserts are gone. Reading, writing and changing attributes try once more without the delegation after `NFS4ERR_OPENMODE` or `NFS4ERR_BAD_STATEID`, and then return the error.

R5's own, after an independent review:

- A file counts as open only after a confirm that succeeded. Without an open state, reading and writing return an error.
- A repair (new client ID, file handle or server) is tried at most 8 times, in about 13 seconds, with growing pauses. Waiting for a busy server or a lock still has no limit.
- A file whose lease expired, or that a restarted server does not give back, returns errors until a program opens it again. It is not reclaimed, because somebody else can have changed it.
- A delegation that is reclaimed gets its new state ID everywhere. One that the server does not give again is dropped, after what is in the cache was written, and the cache is then checked for changes. It is queued for its recall only once.
- `fsync()` writes to the server also under a write delegation. `fsync()` and opening with `O_TRUNC` return the server's error. The local size changes after the server agreed.
- Moving to another server no longer gives back a reference it did not take, and takes only one new server. Reclaiming a file no longer waits for a lock that its own thread holds.
- Giving a delegation back has a thread of its own. It finds the file again by its number instead of keeping a pointer to a delegation that can be deleted meanwhile, writes the cache first, and only then returns the delegation. Before, a server that asked for all delegations could get them while changed data of a closed file was still only in the cache, and that data was lost. When the server refuses the data, that is in the syslog. A job that cannot be queued for lack of memory can be queued again later.
- The locks of the server, the open files, the open owner and the lock owners are always taken in the same order. A move that the renewal thread notices is done by the other thread.
- While a truncate waits for the server, a program that appends uses the real size of the file.
- Killing a program ends the pauses before a new try.

**Limits.** Found by reading. Nothing was built or started yet, and no NFS server was used. `close()` reports no write error in R5, on any file system: a program that must know calls `fsync()`. When a server refuses the data of a file that is already closed, no program hears of it: there is no place that keeps such an error, and only the syslog has it. An unmount can say that the volume is busy while a delegation is being given back; a second try works. One thread does the reading and writing of all NFS volumes, so a server that keeps answering "try later" stops the others too, and changes that were not written yet can be lost (#6103). A move to another server does not carry over the count of open files, with the same risk (#6103). Data from the server that is not checked for its size is a separate change. RenkuOS reports that nfs4 can hang under heavy parallel use, with and without these changes. That is not fixed here.

## 2026-12-26 - exFAT: moving and renaming files and folders

**Problem.** Found in the review of #5703 after it was merged, and in two reviews of this change. All but the volume label are older than #5703. Nobody has reported them.

- A file moved to the folder above it could disappear, when that folder had to grow for it (#6060). `exfat_rename_vnode()` had two copies of that folder, and put the one with the old size back last. No second program was needed.
- A rename gave the lock of the volume back in the middle. When another thread changed the size of the file at that moment, and only the capitals of the name changed, the old size came back. The file then used clusters that were free again. A folder could lose files that were made in it (#6057).
- With a new name, or when the file was deleted, a `write()`, `fsync()` or change of the time in that moment failed.
- A file made in an empty folder that was being replaced was lost.
- Two renames at once could wait for each other for ever, or put two folders inside each other.
- A file or folder could be made in, or moved into, a folder that was just removed. A temporary file that was deleted, and whose folder was removed too, could not be written any more.
- An error of the disk half way could leave a file with two entries, or hide it behind the file it replaced, and the volume stayed writable.
- The same when a file was made shorter: its free clusters could go to another file while the first could still write to them. An entry in two sectors could be left half written, and then the file was gone at the next mount. This can also happen without a new name, when the size or the time changes.
- A `write()`, `fsync()` or `ftruncate()` failed when the file moved to another folder at that moment and its old folder was removed, or when it moved more than twice.
- `open()` could say that a name does not exist while another file took that name.
- A volume label with half a surrogate pair was repaired in the block cache, so the next new file could write the changed label to the disk (new in #5703). A damaged entry of a contiguous file could let a transfer run past the last cluster (#6058).


- `Volume::RenameLock()` is new: one rename at a time on a volume. The order is that lock, the locks of the two folders, `MetaLock()` of what is renamed, `AllocLock()`.
- `exfat_rename_vnode()` gets all inodes first. From reading the folders to the new entry in the inode it keeps `AllocLock()`. It does not touch the folders one level up any more.
- `exfat_rename()` removes the entry of a replaced file itself, before that of the source: whatever error the driver gets during the rename, the file is found under one of its names. When an old entry cannot be removed, the volume becomes read-only. It does not see an error that comes later, when the block cache writes a block, and the cache can write these blocks in any order: then, or when the stick is pulled out, the file can still be lost (#6082).
- A new entry in a deleted folder is refused with `B_ENTRY_NOT_FOUND`. `hold_parent()` does not need the folder of a deleted file. `unlink_name()` marks the file as deleted before it gives `AllocLock()` back.
- When something fails after a folder has grown, the inode of the folder gets its new size too.
- `replace_set()` puts the old entry back when it cannot write all of the new one. The volume becomes read-only then, and also when an entry is only half removed, when the new place of an entry is not known, and when clusters cannot all be freed after a file became shorter. Before that the block cache is written once: an unmount throws away what a read-only volume still has there, also of files that were closed earlier.
- `write_set()` gives its entries free again when it cannot write all of them. They stayed in use for ever. When the disk refuses that as well, they still do; no file or cluster is affected.
- `exfat_lookup_id()` reads the disk with `AllocLock()`. `open()` could fail with `B_BAD_DATA` while another thread changed the entry of the file.
- `hold_parent()` and `rehold_parent()` look for the folder again as long as a rename has changed it.
- `exfat_lookup()` gets the vnode before it gives back the lock of the folder.
- Making, removing and renaming ask `CheckPermissions(W_OK)` of the folder, as BFS and FAT do. Every folder on a writable exFAT volume has mode 0777, so nobody is refused who was not before.
- What cannot be loaded is not renamed or replaced any more.
- `get_volume_name()` repairs a copy. `DataStream::FindBlock()` ends a contiguous run at the last cluster, and reads the start of the file once.

**Correction.** The entry of 24 Dec about #5703 says that a stick pulled out half way never shows old data. That only holds for a file after `fsync()`. After `close()` or `sync()` it can still happen; #5922 is open for that.

**Tested.** Twenty-two new tests in `scripts/exfat-host/vfs/vfs_test.cpp`, with AddressSanitizer and UBSan. Twenty-one fail without the fix they belong to. `unlink-stat-race` passes without it too, because the simulated thread cannot come between the check and the lock. All 44 tests pass. The tests with errors let the disk fail at the first block that is changed, then at the second, and so on. The other thread runs where a lock is given back or a vnode is looked for; these are not real threads. mkfs.exfat was not at hand: the disk came from a small script, and another one checked the results (checksums, chains, shared clusters, bitmap).

**Not tested.** `scripts/exfat-guest.c` has new steps `rename-race`, `move-up` and `two-renames` with real threads, and `ro-folder` now makes its file as a person who is not root; `exfat_host pull` checks the attribute of that folder. These have only been checked for syntax. `fsck.exfat`, an image, QEMU and a real stick were not tried.

## 2026-12-26 - CD drives and raw disk commands: no kernel memory for a program

**Problem.** Found in the review of #6087, in Haiku code that R5 had unchanged. `raw_command()` (`scsi_periph/io.cpp`) copied its whole buffer back to the program, also when the command had failed or the device had sent less. The rest of that buffer was old kernel memory. `scsi_cd` did the same with the table of contents, the position and the volume. Two faults next to it are worse:

- `B_SCSI_INQUIRY` copied the answer over the kernel stack instead of into the buffer of the program.
- `B_SCSI_READ_CD` did not check the address the program gave, and the drive writes straight to it.

Disks are `0600` root in R5, so only uid 0 can open those. A built-in (SATA or IDE) CD, DVD or Blu-ray drive belongs to the account whose desktop is shown (`docs/MULTIUSER.md`, "Devices"), so that account could reach all of this on a computer with such a drive.

**What changed.** The buffers are cleared before they are used. A raw command that is refused reports that nothing was transferred, and no sense data, instead of values from an earlier command. The inquiry goes to the program's buffer. `B_SCSI_READ_CD` refuses a buffer that is not entirely the program's own; the kernel's own audio CD file system may still pass one of its own. `usb_raw` was read too: it copies back only the length that was transferred.

The independent review found more in the same path, all from Haiku. `copy_sg_data()` (`scsi/emulation.cpp`) followed a list that is not there for a command without data, and could copy up to 4 bytes past the end of a piece of the buffer. `MODE SENSE(6)` reported 4 bytes too many, because it took the size of two pointers instead of the two headers. `play_track_index()` used track numbers from the disc without a check. A USB CD drive goes through `usb_disk` and has none of these calls.

**Limits.** After a DMA transfer, the ATA driver says that all data arrived, also when the drive sent less: the IDE controllers do not report the length. The cleared buffer makes the rest zeros. Found by reading. Nothing was built or started yet, and none of it was tried in R5.
## 2026-12-26 - FAT: a damaged USB stick no longer stops the system (#6066)

**Problem.** When the FAT driver found damage on a volume, `msdosfs_integrity_error()` called `panic()`. Deleting a file on a damaged stick could be enough. After the panic it started a thread that unmounted the volume by force and mounted it read-only, without a reference to the volume.

**What changed.** The volume stays mounted and refuses new changes, as in RenkuOS `0771f9c27d`.

- Files can still be read. What was accepted before is still written, and an operation that has started is finished.
- The clusters of deleted files are not freed any more, because another file may use them.
- The volume reports itself as read-only, and stays marked as dirty after the unmount, so that other systems offer to check it. FAT12, on very small volumes, has no such mark.
- Opening a file with `O_TRUNC` on a read-only volume, or a read-only file, is refused. It was opened for reading and still cut to zero.
- An operation that was already running when the damage was found does not free clusters any more either (`freeclusterchain()`). Those clusters stay in use until a disk check.
- `dosfs_mkdir()` freed the cluster of a new folder when an error came after its entry was written. The entry then pointed to a cluster that another file could get. It keeps the cluster now.
- `dosfs_create()` refuses to empty an existing read-only file, like `dosfs_open()`. R5's kernel never asks it to do that; only the file system tools on the build computer can.
- Giving the volume to the person who signs in (R5's change of the owner of the root folder) still works on a damaged volume. It is only kept in memory.

An independent review found four more points:

- Sleep skipped a volume that says it is read-only, and an unmount went on after a failed write on one. A damaged FAT volume says so while accepted data still waits. It now also sets `R5_FS_STILL_WRITES_BACK` (`vfs.h`, only for the kernel), and is treated as a writable volume there: it is written before the sleep, and the sleep or the unmount is refused when that fails. A volume that is really read-only is skipped as before.
- When `createde()` failed after it had placed the short entry, that entry could still get to the disk. `dosfs_mkdir()` freed its cluster, and after a rename two entries could point to one file. Such an error now counts as damage, and the cluster is kept.
- A folder whose clusters run in a circle hung `fsync()`, the release of the folder and the unmount. The search for a name, for a free short name and for an empty folder, the walk up along the `..` entries and `FAT_IOCTL_GET_UTF16_LONGNAME` had the same fault. All stop now, after 65535 clusters or levels at most.
- `unlink()` on a damaged volume returns `B_READ_ONLY_DEVICE`, like `rmdir()`. When the kernel cannot take a new file or folder (`publish_vnode()`), the driver lets go of it, so that it can be opened later. For a file, `dosfs_create()` did not look at that error at all.

A second review found two more:

- Adding to a large file lost the new data while the program was told that it was saved. `extendfile()` looked for the last cluster at position 65535, and took a cluster that it found there for success without adding any. A file has more clusters than that from 256 MB on, with clusters of 4 KB. It happened when the driver did not know the end of the file yet, such as after a new mount. It now looks past the last cluster the volume can have. The fault is from FreeBSD and is also in Haiku. A file that was damaged by it keeps its wrong size. Adding to it now returns an error when that needs new clusters. A write that needs none, within the last cluster or in the part that is missing, does not go through this check. Two older faults that the review found are in #6112.
- When the kernel cannot take a new folder, its first cluster is written before the driver lets go of it. It was dropped from the cache, so the folder could show old data later.

Finding the end reads the FAT entries of the whole file, 4 bytes for each cluster on FAT32: 2 MB for a file of 2 GB with clusters of 4 KB. This happens once, at the first change that makes the file longer after it is opened, as long as the file stays in memory.

**The fault before the fix (QEMU, build 10123 without this change, 26 Dec 2026, by the lead).** FAT32, 2 GB, clusters of 4 KB: a file of 300 MB, a new mount, then 50 MB added. The command ended without an error and the size was right, but nothing was allocated. Reading the file and the unmount then gave "I/O error".

`msdosfs_vfsops.c`, `sys/mount.h` and `dosfs.h` are new in `distro/`; `scripts/apply-kernel-bugs.py` copies them.

**Limits.** Nothing on the screen says why the stick is read-only, only the syslog. Nothing was built or started yet, and no damaged stick was tried. On a large folder that runs in a circle, a search can take some seconds.
## 2026-12-26 - A program that is started twice at once no longer hangs (#6079)

**Problem.** The registrar held back its answer to `IsAppRegistered()` while another launcher was starting the same program, and did not always give it later. A program started from Terminal while Tracker was starting the same file waited under its own team ID, and nobody ever answered that: it hung in the constructor of `BApplication`. When the other launch failed, whoever waited for it got no answer either.

**What changed.** From RenkuOS `602a10be67`. A program that asks about itself gets the answer "not registered" at once: a team that a launcher made only runs after the registrar knows it, so a team it does not know was not made by that launcher. Requests that wait for a launch are answered when it succeeds, fails, is taken back, or expires after 60 seconds.

R5's checks on the user in these functions stay as they were. The branch that went away only decided who had to wait; it gave no information about another person's program.

The test `is_app_registered_test` comes with it, in `distro/desktop/src/tests/servers/registrar`.

**Limits.** Not built or started yet. The hang was not reproduced in R5, and the test did not run.
## 2026-12-26 - Unplugging a busy USB device: one way to lose a transfer is gone (#6080)

**Problem.** `XHCI::CancelQueuedTransfers()` takes the transfers of an endpoint, unlocks it for the stop command, and then takes all descriptors off it. A transfer that another thread queued in between was never finished and never deleted. Its pipe kept waiting for it, and unplugging the device could end in "USB object did not become idle!". RenkuOS saw that about once in 100 attempts in QEMU.

**What changed.** After the endpoint is locked again, the transfers that came in meanwhile are collected and cancelled like the others. The idea is RenkuOS `79c7f0dfd9`. That fix looks at the descriptors it is about to free, so it misses the case where the endpoint could not be stopped and the descriptors stay on it. R5 covers that too, since an unplugged device is just when stopping fails.

The part of that commit about recovering an endpoint is not needed: R5's `RecoverHaltedEndpoint()` collects the transfers and takes the descriptors under one lock.

**Limits.** This closes one cause, not every one. A transfer can still be added after the cancel has finished, by a thread that already had the pipe, or as the next part of a large transfer. A transfer queued during the cancel also starts the endpoint again (#6098). Not built or started yet, and the panic was not reproduced in R5.
## 2026-12-26 - Language and time settings survive an interrupted save (#6078)

**Problem.** The Locale Kit emptied "Locale settings" and "Time settings" and then wrote the new contents. With a full disk, or when the power went in between, the file was left empty or cut short. Applications then start in US English and GMT.

**What changed.** `write_settings_file()` in `LocaleRosterData.cpp` writes a new file beside the old one, syncs it and renames it over the old one. If that fails, the old settings stay as they were. From RenkuOS `8ed3ee1e94`, with two changes: the name of the new file has the team ID, so that two programs that save at the same time do not touch each other's file, and "Time settings" creates the settings folder too, as "Locale settings" did already.

`DefaultCatalog::WriteToFile()` erased a catalog before it had the new contents. It works the same way now; RenkuOS only makes the contents first. `DefaultCatalog.cpp` is new in `distro/desktop`.

**Limits.** Not built or started yet, and nobody pulled the plug during a save. Many other programs still erase their settings before they write them.
## 2026-12-26 - Packages: a failed update never deletes the last copy of a package (#6073)

**Problem.** When a change to the packages failed, `CommitTransactionHandler::Revert()` moved the old packages from the old state directory back to `packages/`. A move that failed was only logged. After that `FSTransaction::RollBack()` undid the creation of the old state directory. The issue left open what that does with a directory that is not empty. It calls `BRemoveEngine::RemoveEntry()`, and `_RemoveEntry()` empties a directory before it removes it. So the package that could not be moved back was deleted, and it was the only copy.

**What changed.** From RenkuOS `3d56d16814`: the moves are part of the `FSTransaction` and name the creation of the old state directory as the operation they modify. A move that cannot be undone keeps the directory. Undoing a move no longer overwrites a file that took the old place.

R5's own part: `FSTransaction::RemoveOperationAt()` read one element past the end of its list after removing an operation.

**Limits.** Found by reading. Nothing was built or started yet, and the loss was not reproduced in R5.
## 2026-12-26 - Kernel: files in many pieces no longer hang the disk (#6072)

**Problem.** `do_iterative_fd_io()` sent a transfer of a file in more than eight pieces in groups of eight. The next group was sent from the iteration callback, on the thread that reports finished transfers (the I/O scheduler's notifier for SATA, USB and IDE disks). Followed through in R5, that thread can wait there for a transfer it has to report itself:

- For a file in a mounted disk image, sending a part runs `bfs_io()` of the image file, which locks its inode for reading until the transfer is done. A write to the image file that waits for that lock keeps the reporting thread out.
- `get_vecs()` takes the lock of the file's map, and can read a block of the extent list from the same disk.
- `_vm_map_file()` started its read-ahead with the address space locked for writing. The reporting thread needs that address space to unlock the buffer of a read past the file cache.
- The finished hook of a file system puts the vnode. If that was the last reference to a deleted file, the reporting thread removed the file, and waited for the journal.

**What changed.** From air/OS `bd9b4e9f04`, `0a02beee8b` and `4db9671882`:

- The thread that asks for the transfer sends all parts, up to 64 at once (16 for the page writer), and waits between rounds. The iteration callback only wakes it up. Only the first eight parts of a round may wait for memory.
- `do_iterative_fd_io()` no longer returns an error when the request already has it.
- `mmap()` unlocks the address space before the read-ahead. R5 still reads ahead up to 10 MiB.
- `put_vnode()` in a finished hook leaves the removal of a file to the vnode undertaker.
- Tests: `fragmented_read_test`, `fragmented_image_test`, `fragmented_mmap_test`.

R5's own part: the condition variable the sending thread waits for is in the cookie of the request, not on that thread's stack. The cookie stays until the callback has returned, because `NotifyFinished()` does not finish a request while its iteration callback runs.

**Limits.** Found by reading. Nothing was built or started yet, the tests did not run, and the hang was not reproduced in R5.

On a disk that uses the I/O scheduler (SATA, USB, IDE, SD, virtio), `mmap()` of a file in very many pieces can now wait for almost the whole read-ahead of 10 MiB: at 4 KiB a piece that is 2560 parts in 40 rounds, and it returns after sending the last one. Before, it returned after the first eight parts. A file in at most 64 parts does not wait.
## 2026-12-26 - SATA: a read or write that does not fit its buffer is refused (#6076)

**Problem.** `AHCIPort::ScsiReadWrite()` only had an `ASSERT` that the buffer is as long as the transfer, which checks nothing in a normal build. A raw SCSI command that asked for more sectors than its buffer holds still went to the drive. A position too large for the drive's commands reached a `panic()` in every build.

**What changed.** Such a request now ends with `SCSI_REQ_INVALID` before anything is sent: a buffer that is too small, no sectors or too many for one command, or a position or an end past the last sector that the commands can address. The size of a sector is the one the drive reports, not always 512 bytes. From RenkuOS `511e7b2c8f`, which took it from air/OS `9287b70490`; the check of the end is R5's. A buffer that is larger than the transfer is still accepted, and `data_resid` tells what is left. Every request now starts with `data_resid` at its full length, so one that is refused no longer reports an old value.

**Limits.** Found by reading, not seen in R5. Nothing was built or started yet. The IDE driver does not check this up front either; without DMA it stops at the end of the buffer. It was not changed.

## 2026-12-26 - SATA: a command that was just started is not taken for finished (#6070)

**Problem.** `AHCIPort::Interrupt()` read the register with the running commands before it took the lock. If another CPU started a command in between, the handler thought it was done. The driver then resets the port and reports the command as failed.

**What changed.** The register is read with the lock held (air/OS `10e693cdd3`). R5 sends one command at a time, so this takes an interrupt that has nothing to report, and is rarer than in air/OS.

**Limits.** Found by reading, not seen in R5. Nothing was built or started yet.
## 2026-12-26 - Kernel: three rare faults while memory is written, waited for or short (#6067, #6068, #6069)


- A thread that waits with a condition variable can run again while the thread that woke it still holds the spinlock of that variable. The page writer then started its next run with the same variable, or `vm_page_write_modified_page_range()` freed it (#6067). A thread that waited for a wired area returned, and the variable was on its stack (#6068). Releasing the spinlock then wrote into memory that was in use for something else.
- `low_resource()` took its time limit as 32 bits. The memory reservation passes a time since the start, in microseconds. After 71.6 minutes the limit was in the past, and nobody waited for the caches to make room (#6069).


- New `ConditionVariable::WaitForNotifications()` waits until the notifier has released the lock (air/OS `12c3b12979`). `PageWriterRun::Finish()` calls it. RenkuOS `3bfe317f07`, named in #6067, initializes the variable once for each page writer; that does not cover R5's runs that are freed after the last write.
- The three places in `vm.cpp` that wait for a wired area call it too (air/OS `c2dd932ed2`).
- `low_resource()` takes a `bigtime_t` (air/OS `7463e507af`), and R5's own call in the out-of-memory wait lost its cast.
- Found while looking for the same mistake elsewhere: `DPCQueue::Cancel()` waited with a condition variable on its stack that was never initialized, and returned in the same way. Both are fixed. The other condition variables on a stack in the kernel are safe: the thread that waited takes the lock the notifier holds, or the notifier owns the variable.
- The Hyper-V bus driver (`VMBus.cpp`) had it with a request on the heap. It let go of the lock of its request list before it notified the request, and the thread that waited could free the request meanwhile. It could also do that before the notification began, when its 20 seconds ran out just as the response came. `WaitForNotifications()` covers only the first case, so the driver now notifies with that lock held, and the waiting thread takes the lock before the request is freed.

**Limits.** All found by reading; none was seen in R5. Nothing was built or started yet.
## 2026-12-26 - Disks: deleting the file of a mounted disk image no longer crashes the system (#6065)

**Problem.** When the file of a mounted image is deleted, the media check unmounts the volume within a second. If `mount` had registered the image itself, the unmount also removes the file's disk device, and that uninitializes the same partition. Back in the first call the disk system was `NULL`, and the kernel used it.

**What changed.** `KPartition::UninitializeContents()` returns after the unmount when the disk system is gone; there is nothing left to do then (air/OS `1d1d53625e`). The partition object stays valid, because the media check holds a reference to it.
## 2026-12-26 - Kernel: refused program arguments no longer crash the system (#6064)

**Problem.** When the kernel refused the arguments of `exec()`, it freed a pointer that was never set. An ordinary program could crash the system that way.

**What changed.** In `distro/kernel/src/system/kernel/team.cpp`:

- `_user_exec()` starts with `flatArgs` at `NULL`, so there is nothing to free when the arguments are refused (air/OS `67c9b507cb`). `_user_load_image()` returns before its `free()` and did not have this fault.
- `copy_user_process_args()` adds the number of arguments and environment variables as 64-bit numbers. As `int32` the sum could wrap around and pass the size check (air/OS `d677354d82`).
- The same function took the start of the strings as a few bytes into the array of pointers, not behind it. A string that pointed into that array was accepted, and could show kernel addresses to the new program. It is refused now. libroot always puts the strings behind the array.
- The up to seven bytes of padding behind the arguments are cleared before they go to the new program.

**Limits.** Found by reading. The crash was not reproduced, and nothing was built or started yet.

## 2026-12-26 - The website's address is www.r5os.org

**Why.** The website has its own name since today (owner). `www.r5os.org` shows the GitHub Pages site through R5's own server, `r5os.org` redirects to it, and `r5-operating-system.github.io` stays reachable.

**What changed.** Links to the website say `https://www.r5os.org/`: the home page and first tile of Aomi, the start page and two bookmarks of WebPositive, `welcome`, `userguide`, `quicktour`, PoorMan, the README on the boot volume, the page of the update site, the brand kit and the documents. A home page that a person already saved stays as it is.

**Not changed, on purpose.** The update channel (`distro/update/product-channel.json`): the update service refuses a redirect and Alpha 1 has that address built in. The identifier of the source "R5 apps", which is a fixed name and not a link. Older changelog entries. `distro/appsolutely/apps.json`, which moves to r5-apps in #6050.

**Limits.** The new address needs both R5's server and GitHub Pages.

**Tested.** The addresses used here answer 200. In QEMU (26 Dec 2026) a new account opens WebPositive on https://www.r5os.org/, the first tile of Aomi opens that address, and both bookmarks have it. The other links were not opened there.

## 2026-12-26 - The blue button is as high as the button beside it

**Problem.** The owner saw it in Randomizer and in the games: the blue button was higher than the plain button next to it (34 and 29 pixels). On 7 Dec 2026 the owner had already asked for the same height. That change measured the height with the label font of the blue button, which is one step larger, so the button stayed 5 pixels higher.

**What changed.** `BAppearanceKit::BAccentButton` (`distro/ui/AccentButton.cpp`) takes its height from a plain `BButton`. This changes every program that uses it, also those from the store, without a new package. On Sign in and on the lock screen the blue button now has the 32 pixels of the other buttons there.

**Tested (QEMU, 26 Dec 2026).** In Randomizer, Copy and New password are both 29 pixels high and start on the same row. Sign in and the lock screen look right, and the lock screen opens with Unlock. Theme R5, light, 100 percent. Not looked at: R5 Modern, larger text, the installer.

## 2026-12-26 - Seven small games in Appsolutely

**What changed.** Flood, HexVexed, Nonogram, Peggy, Rockfall, Snake and Untangle are in the source R5 apps (owner, 26 Dec 2026). They are built from https://github.com/r5-operating-system/r5-apps, commit 0ce08a8, and released here. Their texts, icons, screenshots and checksums are in `distro/appsolutely/apps.json` and `distro/packages/packages.sha256`. The source's web address in that file is now www.r5os.org.

**Tested.** Every package was downloaded again and has the same sha256. In QEMU on build 10123 plus #6053 and #6054, the same packages installed together and all seven started and were played; a Nonogram was solved to the end. Not tested: a solved puzzle in the other games, a game controller, a finger, a real GPU.

## 2026-12-26 - The store apps have a repository of their own

**Why.** The owner wants the apps that people install from Appsolutely, but that are not part of R5, in their own repository with their licences.

**What changed.** The ten apps and seven small games of `distro/ports`, and `distro/apps/redrocks`, are in https://github.com/r5-operating-system/r5-apps, with their mockups, tests, licence reports and notices. Their old folders have a README with the new address and the last commit that has the files, because `SOURCE.txt` of the published packages names those folders. The code that the apps share with R5's own programs stays here, and so does the test of Sendan's text filter, now in `distro/apps/sendan/tests`. The packages, their pins and the store's data stay here too. No package changes.

**Tested.** `check-license-info.py` and the host test of the text filter. Nothing was built: no program of the image changes.

## 2026-12-26 - Glass windows: no opaque edge any more

**Problem.** A window with glass sometimes opened with an opaque edge around its glass parts, and kept it until it was closed. Seen with Snake, Peggy and Lights Off.

**Cause.** `set_window_glass()` marks the window's top view as glass. That view is made on the window's own link, but the request goes over the application's link. When the request came first, app_server did not know the view and answered `B_BAD_VALUE`, which no program looks at.

**What changed.** `set_window_glass()` in `distro/ui/WindowEffects.cpp` waits for app_server first with `BWindow::Sync()`, as `set_view_glass()` already did.

**Tested.** On build 10123 in QEMU, with a test program that makes 300 windows: without the `Sync()` 35 requests were refused, and 245 with two busy programs beside it. With the changed library in an image none were refused in either case, and the first start of the seven small games and Lights Off had glass up to the edge.

## 2026-12-26 - Seven small games for the store

**Problem.** The owner asked for more small games in R5's look for the store, with an MIT licence.

**What changed.** `distro/ports/games` has seven games, each a package of its own: Snake, Rockfall, Peggy, HexVexed, Nonogram, Flood and Untangle. The programs are written for R5. The code of Simon Tatham's puzzle collection makes the puzzles of the last three. Peggy and HexVexed keep the name, the signature and the icon of the originals.

- One window for all seven (`GameWindow`, `GameField`): the numbers at the top, buttons under the field, Help, About, best results, a game that is still there the next time, keyboard, finger and game controller. The renderer and the rest are the code that R5's own games share.
- Snake and Rockfall wait with a "Ready?" sign, and pause when another window comes in front.
- In HexVexed, fewer numbers in the tiles make an easier puzzle. Every size and every set of numbers has its own list of best times.
- Dutch, German and French.
- Lights Off uses the same card, numbers at the top and Help window from there. Nothing in it looks or works differently, so its package stays as it is.
- `scripts/generate-store-game-icons.py` writes the icons of the five games that have none of their own.

**Mistakes on the way.** A rock that broke at the edge could give pieces outside the field; the test found it. The ship of Rockfall was not in the middle when the window had another shape; everything on the field now keeps its part of the width.

**Limits.** No sounds: the games they come from have none. Flood, Nonogram and Untangle keep no list of best results.

**Tested.** The rules of all seven pass on the build computer with AddressSanitizer and UBSan, and so do those of Lights Off. All eight packages build. The fields were drawn on the build computer by the real drawing code with stand-ins for the Haiku classes, in a normal and a small window. In QEMU on build 10123, in light and dark and in the themes R5 and R5 Modern: all seven installed together, started and were played. Checked were moving, pausing and the pause when another window comes in front (Snake), shooting, a lost game, a high score with a name (Rockfall), a turn with Check (Peggy), dragging a tile (HexVexed), full squares and crosses (Nonogram), running out of moves and trying again (Flood), dragging a point (Untangle), Help, About, and an unfinished puzzle after a new start. Not tested: a solved puzzle, larger sizes, an egg in Snake, a game controller, a finger, a real GPU.

## 2026-12-26 - The checks can also read the repository r5-apps

**Why.** The apps that people install from Appsolutely get a repository of their own, `r5-operating-system/r5-apps` (owner, 26 Dec 2026). It uses the checks of this repository instead of copies.

**What changed.** `check-pr-policy.py`, `check-format.py`, `quality/static-check.py` and `quality/host-tests.py` take `--apps`: the current folder is a checkout of r5-apps, and all its code is R5's. The checks of the pebble, License info, the GPU core and SMAP are left out there, because their files are only here. `host-tests.py --apps` reads its tests from `host-tests.json` in that repository. `appsolutely-pages.py` takes `--apps DIR` and icons written as `r5-apps:<path>`. Building haiku-format moved from the format workflow to `scripts/ci/build-haiku-format.sh`, so that r5-apps can use it too; the version and the cache stay the same. Without the new options nothing changes. No app has moved yet.

**Tested.** `scripts/test-check-pr-policy.py`, with three new tests for `--apps`. Nothing was built: no program of the image changes.

## 2026-12-26 - Red Rocks 1.1.0: written again, clean room

**Problem.** The first version of Red Rocks was not written clean room, and the owner chose a new one.

**What changed.** Version 1.0 is removed and `distro/apps/redrocks` is a new program (MIT), written from a document with facts only. How that was done is in `docs/LICENSING.md`, "Clean room: Red Rocks". The design, and the choices the author made where a fact was missing, are in `docs/design/RED-ROCKS.md`.

- The program file is unpacked by reading its data directly, without a model of a processor. Every length and index is checked.
- The story, the help and the ending come from the person's own files. Creatures sleep until they come near the picture, the view follows him near its edges as in the original, and doors sink.
- Buttons for fingers on a touch screen, next to the keyboard and a game controller.
- `scripts/quality/host-tests.py` can compile a test from more than one source file, and runs the two tests of Red Rocks.
- `distro/ports/bemines/make-catalogs.py` also makes the catalogs of Red Rocks.

**Limits.** Only version 1.34 of the first episode. The cheats, the demo and the previews of the other episodes are left out. Saved games of version 1.0 are not read. The package requires build 10123, but `BFirstStartWindow` came after that number was set, so an older image with the same number cannot start it.

**Tested.** The host tests of the engine pass with AddressSanitizer and UBSan, on files that the tests make, also with 600 rounds of random keys. The R5 side was only checked for syntax with the cross compiler. The package was not built, and the game was not played with real files.
## 2026-12-26 - Deskbar menu: Enter right after typing starts what you typed

A name typed in the search field of the Deskbar menu, with Enter right after it, could start another program. The field tells of a change with a message, and Enter was handled before that message, with the rows of the older text. Enter and the arrow keys now bring the rows up to date first (`TMenuPanelView::_Search()`).

**Tested** in QEMU: a name typed in the menu with Enter right after it starts that program, three programs in a row.

## 2026-12-26 - Controls: text that is only read takes the color of its card

On the dark theme a wrapped line of text on a card stood on a darker band (the title of an appointment in A-Book, a telephone number in Mr. Peeps). `BCard` gives its labels the color of the card, but left every `BTextView` alone, because the text of a field must keep its own. It now leaves alone only a text view to type in, or one in a scroll view.

`BFirstStartWindow`, the first window of a game that needs its own files, stayed light in the dark theme. It set its layout without the colors of the system, which `BLayoutBuilder` adds by itself for other windows.

**Tested** in QEMU, R5 and R5 Modern: the cards of A-Book and Mr. Peeps, opened in the dark theme and through a change of theme, the page of an app in Appsolutely, and the first window of Red Rocks. The administrator prompt has the same kind of text and was not looked at.

## 2026-12-25 - PhotoGrabber: the photos of your memory card, day by day

**Problem.** PhotoGrabber 2.3.4 (HaikuPorts' `photograbber-2.3.4-2`) copies photos to the fixed folder `/boot/home/Pictures/PhotoGrabber`. In R5 that folder belongs to the system, so nothing could be copied. A part of its code has a GPL licence or no clear origin.

**What changed.** `distro/ports/photograbber` builds the package `photograbber-2.3.4.r5.1-1`. The program is written again for R5, and copies from a memory card or another disk with photos in a folder `DCIM`.

The window has the layout the owner chose: the photos of each day, the new ones selected, and the ones that were copied before lighter. Photos go to `Pictures` in your own home, in a folder for each day. Dutch, German and French are included.

A photo only gets its name when all of it is on the disk. An existing file is never replaced.

**Limits.**

- A camera on USB cannot be read yet. `usb_raw` allows transfers only to root, since the audit of the installer, and nobody works as root in R5. The code for it (PTP) is in the program, and waits for a change in the system.
- Small pictures are not turned when the camera was held upright.

**Tested.** `distro/ports/photograbber/tests/run.sh`: the protocol against a camera made in the test (15 sizes around the packet limits, with and without the empty packet at the end, and nonsense), names, times and small pictures, with the address and undefined-behaviour sanitizers. The package builds without warnings. In QEMU it reads a disk with a `DCIM` folder, copies to the days and asks before it deletes. A card that was mounted while the window was open did not appear, and a film was counted as a photo; both are right now. No real camera was used. The package is not published.

## 2026-12-25 - A-Book: your month, and a reminder in time

**Problem.** A-Book 1.1 (HaikuPorts' `a_book-1.1-5`) uses the fixed files `/boot/home/config/settings/dates.a-book` and `a-book.settings`. In R5 that folder belongs to the system, so no appointment could be saved.

**What changed.** `distro/ports/abook` builds the package `a_book-1.1.r5.1-1`. The programs are written again for R5, not patched.

The window has the layout the owner chose: the month with the appointments in it, and the chosen day at the right. An appointment can take the whole day, repeat every week, month or year, and have a color and its own reminder. Reminders are notifications. The files are in your own settings folder and have the fields of A-Book 1.1, so an old file can be used. Dutch, German and French are included.

**Faults of 1.1 that are gone.**

- Appointments were only written when the program was closed. After a crash the new ones were gone.
- Reminders only came while A-Book was running, and only in the exact minute. Now a small item in the Deskbar looks at the clock, and a reminder that was missed while the computer was off comes later.
- A year that can be divided by 400 did not have 29 February, and only the years 2000 to 2100 could be shown.

**Limits.** The sound of a reminder is that of the notifications; A-Book has no choice of its own. There is no exchange with calendars on the internet.

**Tested.** `distro/ports/abook/tests/run.sh`: days, months, repeats and reminders, with the address and undefined-behaviour sanitizers. The package builds without warnings. In QEMU the month, a new appointment and a reminder work. The cards of a day had their lines beside each other; that is right now. Their title stands on a darker band in the dark theme, which is a fault of the shared card (#6042). The package is not published.

## 2026-12-25 - Mr. Peeps: a card for everyone you know

**Problem.** Mr. Peeps! 1.2 (HaikuPorts' `mrpeeps-1.2-4`) uses the fixed folder `/boot/home/people`. In R5 that folder belongs to the system, so nobody could be saved. Its settings and its Trash had fixed folders too.

**What changed.** `distro/ports/mrpeeps` builds the package `mrpeeps-1.2.r5.1-1`. The program is written again for R5, not patched.

The window has the layout the owner chose: groups at the left, people in the middle, and a card at the right with only what is filled in. Edit shows all fields. There is a search field, a picture for each person, and saving as vCard. The files are those of Haiku's People and Sendan, in `people` in your own home. Dutch, German and French are included.

**Faults of 1.2 that are gone.**

- An e-mail or web address went into a shell command as it was. An address in a file that somebody sent you could run a program. Addresses now go to the mail program or the browser as data, and only `http`, `https` and plain mail addresses do.
- It started `/boot/beos/apps/BeMail` and `NetPositive`, which do not exist.
- A mobile number of Haiku's People was not shown, because the two programs use another name for it.
- Phone numbers and dates were changed to the American way of writing.

**In Sendan and Pogger too:** the numbers in the list at the left (`BSourceListView` in libr5ui) are drawn again when the list becomes wider or narrower. The old number stayed beside the new one.

**Limits.** Reading a vCard is not there. Tracker has no columns for the fields that only Mr. Peeps knows, such as the birthday. A picture of more than 512 pixels is made smaller.

**Tested.** `distro/ports/mrpeeps/tests/run.sh`: groups, names, addresses, the card and the vCard, with the address and undefined-behaviour sanitizers. The package builds without warnings. In QEMU the lines of a card stood beside each other, the columns moved with every person, the numbers were drawn twice after a resize and the Deskbar said "MrPeeps". All four are right now. The text on a card stands on a darker band in the dark theme, which is a fault of the shared card (#6042). A picture and vCard files on a phone were not tried. The package is not published.

## 2026-12-25 - Pogger: read your feeds in one window

**Problem.** Pogger 0.0.1 (HaikuPorts' `pogger-0.0.1~git-3`) saves articles in the fixed folder `/boot/home/feeds`. In R5 that folder belongs to the system, so nothing could be saved. Reading meant Tracker plus a web browser.

**What changed.** `distro/ports/pogger` builds the package `pogger-0.0.1.r5.1-1`. The program is written again for R5, not patched. The name, the idea and the icons are Pogger's.

The window has the layout the owner chose: feeds at the left with All and Unread, articles in the middle, the text at the right. There is a search field, and the address of a website is enough to add its feed. An article is still a file with attributes, so Tracker shows it too, now in `feeds` in your own home. Old feeds, articles and settings keep working. Dutch, German and French are included.

The part that uses the network is a program of its own, `PoggerUpdater`, which only runs while it has work. The item in the Deskbar starts it when it is time. That item is a small file of its own, so Deskbar does not load the network and TLS code.

**Faults of 0.0.1 that are gone.**

- Feeds went from one thread to another as the raw memory of C++ objects.
- An article with "/" in its title could not be saved, and one with the title of another wrote over it.
- A feed without a link, a date or a title could crash the reader.
- Time zones in dates were ignored.
- New articles were found by date only. One with an old date was missed, and one without a date never came.
- A download that took too long was ended by killing its thread.
- A feed could name any kind of address to open. Now only `http` and `https` open.

**A feed made to keep the reader busy** cannot do that. Megabytes of "<a" without ">" or of "&" without ";" are read in one pass. A thousand articles with the same title do not stop a feed either: from there on a part of the article's key is in the file name.

**In Sendan too:** text after a list starts on a new line. Pogger and Sendan share the filter that makes text of HTML, and it put a paragraph right behind the last item. The same goes for a list of words with their meaning and for a block of code.

**Limits.** The text is shown without pictures and without the layout of the page. A feed that needs a password does not work. The list of feeds cannot be imported or exported (OPML); 0.0.1 could not do that either.

**Tested.** `distro/ports/pogger/tests/run.sh`: RSS, RSS 1.0, Atom, dates, addresses, file names, broken feeds and feeds of megabytes without an end, and the text of an article, with the address and undefined-behaviour sanitizers. The package builds without warnings. In QEMU the feeds, the Deskbar item and the notification work; a paragraph after a list now starts on its own line. The package is not published.

## 2026-12-25 - LibreSprite: an R5 version that finds its own data

**Problem.** LibreSprite did not find its skins, menus and palettes in R5. HaikuPorts' package copies them to `/boot/home/config/settings` with an install script. In R5 that is not a person's folder. The cause is in the program: it asks `/proc/self/exe` where it is, and Haiku has no such file.

**What changed.** `distro/ports/libresprite` builds the package `libresprite-1.1.r5.1-1`, in place of HaikuPorts' 1.1~git-7. It is LibreSprite with a patch, because it draws its own windows and works well as it is.

- The program asks the system where it is and reads the data beside it. The install script is gone. Settings and a person's own skins, palettes and scripts are in their own settings folder.
- Copy and paste use the system's clipboard, for text and for pictures with transparency. Before, it was the clipboard of X11. The package no longer needs X11.
- Opening a file, a folder or a web page no longer goes through a shell. A quote in a file name could run a command.
- It has its own icon in Tracker and the Deskbar, and is offered in "Open with" for PNG, GIF, JPEG, BMP, PCX and TGA.

**Licences.** LibreSprite's default skin, "Neutral Dark", is under the GPL version 3 and the program under version 2 only. The package leaves that skin out and starts with the classic, light one. One point is open: curl uses OpenSSL. See `docs/LICENSING.md`.

**Limits.** `.ase` files have no file type of their own yet, so a double click does not open them. Open them from the File menu. SDL2_image, pixman and tinyxml2 come from HaikuPorts. HaikuPorts drops a version when a newer one is there, and then the list in `libresprite.ref` has to follow.

**Tested.** The package builds in WSL; the script checks the libraries it links and that no fixed home folder or path of the build computer is in it. In QEMU it starts, draws, saves a PNG file and asks about unsaved changes when it quits. The first package did not start: it was linked with a static `libgcc`, and then every C++ exception ended the program. The package is not published.

## 2026-12-25 - TakeNotes: an R5 version that saves by itself and rings on time

**Problem.** TakeNotes 1.5 (HaikuPorts' `takenotes-1.0.1~git-2`) keeps its settings in the fixed file `/boot/home/config/settings/TakeNotes/config`. In R5 that folder belongs to the system, so a person's choices and links to programs were not kept. The program itself also lost text and missed alarms.

**What changed.** `distro/ports/takenotes` builds the package `takenotes-1.5.0.r5.1-1`. The program is written again for R5, not patched. The name, the idea and the icons are TakeNotes'.

A note is now a sticky note, the layout the owner chose: coloured paper without a menu bar, and a bar at the bottom with a new note, six colours, bold, the alarm, and a menu for the rest. The alarm and the tags are labels on the note. A note is saved while you type, in the folder Notes in your own Documents, under the name of its first line. "Save as" puts it anywhere else. Notes on the desktop, notes that belong to a program, tags, links, fonts and the item in the Deskbar are still there. Dutch, German and French are included.

Old notes open, and old settings are taken over. A note gets the new file format when it changes, and TakeNotes 1.5 cannot read that one.

**Faults of 1.5 that are gone.**

- Closing a window threw away text that was not saved, without a question.
- An alarm was only in memory and only rang while the note was open. An alarm at hour 0 or minute 0 was refused.
- "Insert date and time" wrote 22 bytes into a space of 2.
- "Open link" gave the selected text to a shell, so a selected command was run. Now only a web or e-mail address opens, and no shell is used.
- Saving wrote over the settings file and lost the links to programs. A path with ":" in it broke that file.
- Files named on the command line used memory that was gone.
- Dragging a note to the desktop wrote the file as a side effect.

**Shared code.** The calendar with the time of Sendan's "Send later" is now a view of its own, `distro/apps/sendan/DateTimeView`, and TakeNotes uses it. Nothing should look different in Sendan.

**The package has a post-install script**, the first one in `distro/ports`. It makes three disk indexes for the tags with `mkindex`, because Tracker cannot search for a tag without one and only root can make it. The script names the start disk (`-d /boot`): without that, `mkindex` takes the disk of the folder it is started in.

**A tag changed in Tracker while the note is open** is taken over, and so is the alarm when another program changes it. A tag that was changed in the note and is not saved yet wins. The note compares the file with what it last read or wrote, also just before it saves, so its own writes are not seen as a change.

**Limits.** Alarms need the item in the Deskbar; setting one puts it there, and removing it warns. A tag from before the package was installed is found only after the tags are set again.

**Tested.** `distro/ports/takenotes/tests/run.sh`: the names, the addresses, the old settings file and which side of a changed tag wins, with the address and undefined-behaviour sanitizers. The package builds without warnings, and Sendan's two changed files compile. In QEMU a note saves itself, an alarm opens the note in time while TakeNotes is closed, and an alarm for tomorrow opens on tomorrow. A full disk, notes of TakeNotes 1.5 and Sendan's "Send later" window were not tried. The package is not published.
## 2026-12-26 - Controls: the size a program asks for, the calendar's day, the tool tip after a press

Three faults in shared controls that the tests of the app versions for old programs showed.

- **BTextField** answered `MinSize()`, `MaxSize()` and `PreferredSize()` with its own sizes only, so an address field that asked for 340 stayed 140 wide. It now combines them with the explicit sizes, like the controls of `libbe`. Read for this: every program in `distro/` with a `BTextField`; none of the sizes they ask for makes a field smaller than it was meant to be.
- **BCalendarView** kept today as the selected day when `SetDate()` came before the window was shown. An alarm for tomorrow then opened on today, and a click on the day that looked selected chose another one. Without a window the new day is now stored at once. The same is in Haiku's file.
- **BToolButton** showed its tool tip over the menu that a press had just opened. After a press there is no tip until the pointer has left the button.

**Tested** in QEMU: the address fields of Pogger and A-Book, an alarm for tomorrow in TakeNotes (the calendar shows tomorrow when it opens again), and its menu button. `BCalendarView` is in the static `libshared.a`: a package outside the image has the fix after its next build. Sendan's "Send later" uses the same calendar and was not opened.
## 2026-12-26 - File system: BFS survives broken directories, checkfs checks indices, rename a volume (BFS NeXTgen phase 0, round A)

- **Problem:** a broken BFS directory or index could hang or crash the system (Haiku #11399, a page fault in `BPlusTree::Find`; loops in a B+tree walk had no bound). Queries could run into "inode at ... is already deleted!" (#19746): an index entry for a file that is gone, which `checkfs` neither found nor repaired, because it did not look at indices or at the attributes kept in an inode (#15609). A B+tree never gave back nearly empty leaves after many deletes. An unmounted BFS volume could not be renamed (#20390).
- **What changed:** BFS files copied to `distro/kernel` with their Haiku headers, R5 parts in SPDX snippets. B+tree: every walk down the tree (`_SeekDown()`, `Find()`, `Replace()`, the iterator's `Goto()` and `Find()`) stops after the tree's own level count plus two, and never after more nodes than the tree has, so a damaged level count cannot let a circle run on; `Replace()`, which a move of a folder uses for its `..` entry, had no limit and hung with the folder locked; one step along the leaves must land on a leaf whose keys come after the ones it left, and one call passes at most twice the tree's nodes; a duplicate chain is bounded the same way, also in `_InsertDuplicate()`/`_RemoveDuplicate()`, which now read the 64-bit count, also of the neighbour a freed duplicate node is unlinked from, and check both neighbours before anything changes: each must hold at least one value and link back (`Inode::RemoveAttribute()` ignores index errors and would commit a half-changed chain); all of these stop with `B_BAD_DATA`, without `Panic()`, and so does a key that runs past its node on the read paths (`_FindKey()`, `Traverse()`; Haiku made the volume read-only there); a search, insert or replace that meets such a key stops there, writes nothing into that node and follows none of its links; and before an insert, a delete or a merge changes a node, all its key lengths are checked against the node (no length going down, the last one not past the node's key length; a shorter last end, which BeOS or an older Haiku may have written, is still allowed for inserts and deletes, but such a leaf is never merged, because the merge copies the whole key length and would put junk in front of the next key), also the parent a merge takes a key out of, so a damaged node is never moved around in memory; float and double trees keep only the step limit, not the order check, because a NaN key has no order; duplicate arrays read from disk are checked (fragment index below `MaxFragments`, count at most 7 or 125) on the read and write paths; a free list whose first node does not carry Haiku's free mark (-2) is never used: it is dropped with a log line and the tree grows instead (a read that fails for memory or I/O keeps the list and returns the error), because such a node may be a live duplicate node, which no search by key finds (an earlier version only asked the tree's search, which misses those); `_RemoveKey()` refuses an index past the last key. After a delete, a leaf that is less than a quarter full is merged with a neighbour under the same parent when both fit in half a node (`_MergeLeaf()`): first the leaf after it, then the one before it. Every block the merge and the parent's update write is made writable before anything changes; a merge that cannot get them is skipped and the delete still succeeds. The parent's key is removed inside the merge through the block it already holds, and iterators are moved last; an iterator that lands between two keys waits for its next call to know which way it goes. Inodes: an attribute in the inode that runs past the inode ends the list (`small_data::IsLast()`), older leftovers are cleared, and the parent, attribute and `get_vnode` bounds are no longer off by one. `checkfs` compares every index with the files: an entry whose file is gone or has another value (`BFS_INDEX_STALE_ENTRIES`) and a file missing from an index it belongs in (`BFS_INDEX_ENTRY_MISSING`) are reported and repaired one entry at a time, each in its own transaction; checkfs holds the journal for the whole check (as in Haiku), so those transactions reach the disk together when the check ends or the log fills, and a crash before that leaves the index as it was; a whole index is rebuilt only when its tree is broken, as in Haiku, and never on a read-only volume (the repair flags are now cleared before the check starts there). Files are looked up in a sorted list of the index's IDs, so 20000 equal keys stay fast. Attribute indices follow Haiku's rule that only a write at position 0 is indexed: an entry is right while the file has the attribute (also a number made longer later), and a file is not reported missing from an attribute index. In the index check, a node that cannot be loaded for a passing reason (busy, memory, a read error) removes no index entry; only a place that holds no inode makes an entry stale. (What happens to a folder entry whose node cannot be opened changed after the eighth review, see below.) A folder whose tree header the block cache cannot read passes `B_IO_ERROR` on instead of looking broken; a folder whose stream is too short or whose blocks cannot be found is still damaged. An index with such a passing error gets no added entries in that run either, so no file is listed twice. Fixing a file name also updates the name index, as a rename does (no name index is no error), and the file is not added a second time afterwards. An attribute in an inode that runs past the inode is reported (`BFS_INVALID_SMALL_DATA`) and the rest is cleared; one whose name has no null byte is removed alone, like any other attribute (`BFS_FIX_SMALL_DATA`); the file name item is found by its size and is left alone. The BFS disk system renames an unmounted volume (`set_content_name`), and DriveSetup has "Rename volume..." in the Partition menu and the context menu, with its existing parameters panel (`RenameVolumePanel`). DriveSetup's check cuts a long name at a whole UTF-8 character; the kernel refuses a name that is empty, does not fit or is not UTF-8 (overlong forms, UTF-16 surrogates and code points past U+10FFFF included), and gives the partition its new name itself, as the GPT add-on does (a rescan would keep the old name). Nothing else is told: no kernel listener reads a content name, DriveSetup sees the new one because it compares names, and counting the change would also change the parent's counter and make a later job in the same commit fail. The partition stays busy for the whole rename, so a mount cannot run in between. New test: `scripts/bfs-phase0-test.py` with `bfs-phase0-guest.sh`, `bfs-phase0-rename.cpp` and `bfs-phase0-tool.cpp`: fill, attribute writes Haiku does not index, 20000 duplicates with a write during checkfs, a six-level folder with readers while it shrinks, rename edge cases, two broken copies (read-only checkfs, loops, free list), a rebuilt index, stale size and last_modified entries, a NaN float index, a rename without validation, and QEMU killed during a repair and during churn (each crash must leave every tree whole). Haiku's own bfs_shell (`HAIKU_STOCK_BFS_SHELL`) must read the disks, also disk A after its repair. Further cases: the kernel's own refusal of six bad names (empty, 32 bytes, 42 bytes of UTF-8, a cut sequence, an overlong '/', a surrogate); moving a folder whose tree leads back to its root (fails at once); a free list that starts at a live duplicate node (dropped, the node unchanged); a duplicate node next to one with the count 0x100000001 or 0 (refused, both chains unchanged); a move into a folder whose parent fields lead in a circle (fails at once); checkfs while a deleted file with an indexed attribute is still open (no false stale entry, gone after the close); a key length that runs past its node, with a new file in that folder refused while the volume stays writable, and listing it ending with an error (as in Haiku, rather than a short list that looks complete); float values in mixed order; a volume made without indices whose file name is fixed; a name fix where the name index entry was stale; a folder whose stream is cut to nothing during the index check; a rename straight to the kernel on a mounted volume and on one that was not cleanly unmounted; and deletes under a folder root whose key length is damaged: merges under it are skipped, a delete that would empty a leaf and so change that root is refused, and the root must be unchanged on disk afterwards. The repair crash is now timed on the kernel's own message that the removals start, and the check after it counts the stale entries of that boot only; any count from none to all of them is a whole result, because the removals reach the disk together.
- **What changed after the seventh review:** `checkfs` can no longer make a volume worse. It repairs the block bitmap first and only then does the work that may need new blocks: fixing a file's name, adding a missing index entry and rebuilding an index. Before, an index that had to grow during the walk could get blocks that were in use, and its new blocks were marked free at the end. This replaces "in its own transaction during the check" above for added entries and names; wrong entries are still removed during the walk, as that needs no new blocks. The allocator now reads the bitmap again after checkfs wrote it. Every file or folder that stays but could not be looked at makes the run incomplete, also one with a damaged tree or an invalid block run; after such a run the block bitmap, the names and the missing index entries stay as they are. An entry is no longer removed from its folder for a read error. `checkfs` says when a run was incomplete or a repair failed, and in repair mode it then ends with an error (`BFS_CHECK_INCOMPLETE`, `BFS_REPAIR_FAILED`). Deleting the last name in a leaf, or splitting a full one, first makes sure that the nodes above it can be changed too. The walk keeps a folder in memory until its error is handled, and reports a folder it has no memory to remember. Two copies of the `Stack` class no longer write past their array after a push that failed.
- **What changed after the eighth review:** `checkfs` keeps a folder it cannot open, says "left alone so that no file is lost" (`BFS_ENTRY_KEPT`), and counts the run as incomplete. Before, it removed the folder and freed the blocks of the files in it. An entry whose block holds no inode is only removed when the name index was read in full and no file in it belongs to that entry. Entries that lead outside the volume or to a deleted node are removed, as they would stop the repair in every run. A bad list of free nodes in a folder no longer counts as unseen files when the tree itself is whole. A repair now also ends with an error after too many wrong entries in one index (16 rounds of 256), for an index that cannot be read, for attributes in an inode that stay damaged, and when the journal was aborted. A file whose wrong entry stays in an index is not added a second time. The right link in front of a tree node without keys is checked too. A node that cannot be opened is reported under its own name, no longer that of the next one. A check that cannot start no longer leaves the volume busy.
- **Files in no folder:** a file or folder that an index leads to, but no folder, keeps its blocks. `checkfs` reports it as left alone and the run counts as incomplete, every time, as there is no way yet to put such a file back in a folder or delete it. An index entry whose file is deleted keeps nothing.
- **Damaged list of free nodes:** a repair now drops that list when the tree of the folder is whole without it. Nothing is freed: the nodes stay part of the folder and are only not used again. The next run is clean. A good list stays, also when an entry of the folder leads outside the volume: such an entry no longer makes the whole folder count as damaged, so one repair is enough.
- **Limits of this round:** a folder with a damaged tree is not repaired (#5566), so the block bitmap of such a volume is not repaired either until that folder is gone. On a full disk, a split that has to add several nodes can still stop halfway.
- **Tested, this round:** built into an AMD64 image; `scripts/bfs-phase0-test.py` passed in QEMU on 26 Dec 2026, with QEMU killed once during a repair and three times during writing. Unmodified Haiku's `bfs_shell` read and checked the disk after the first boot and after the crashes. Not tested on real hardware. The first run stopped in the set-up: every file size on the test disk was shared, and the test needs one that is not; the disk now has such a file. The script has a new boot with more disks: one where the name index must grow by more than 64 KB in a repair while blocks in use are marked free, and one where a folder's leaves end too early and the bitmap must stay the same. After the eighth review: a third disk with folders that cannot be opened and files in them, entries that lead nowhere (disk D), and cases in the host's `bfs_shell` (a free list in a circle, deletes under a damaged node of the name index, and files in no folder). The first two now fail, instead of a warning, when the disk has no node to test with. The host code that prepares the first and the third disk ran on a small made-up volume; the rest did not run.
- **Limits:** only leaves are merged; inner nodes and the tree height are not, and a merge needs a neighbour under the same parent. A directory tree whose links are broken is still not repaired by `checkfs` (as in Haiku); it now returns an error instead of hanging. The cause of #19746 is not proven; checkfs now finds and repairs its result. DriveSetup's new strings are not translated yet. No new public API (`BPartition::SetContentName()` existed).
- **Mistake:** the first version rebuilt a whole index for one wrong entry (not crash-safe), walked all duplicates of a key for every file, and could change a leaf before a later step of the merge failed; found by two reviews and fixed as above. The second review found that the first rename did not reach the system (the rescan keeps the old name), that a failed optional merge made a delete fail, and that a passing load error removed index entries; fixed as above. The third review found that, once `Panic()` was gone, a search could still follow and write into a node with a broken key, because only `Remove()` checked the error; fixed in every caller. Round 5 allowed a last key end below the node's key length (for BeOS and older Haiku folders), which is memory-safe but would have let a merge put junk in front of the next key; found by the sixth review, and such a leaf is now never merged. A Gemini review found that `Replace()` had no step limit, that the free-list check missed duplicate nodes, that one duplicate count was still read cut to 32 bits, that the UTF-8 check let overlong forms and surrogates through, that the test's raw rename never reached the kernel's checks and that the merge test never made a merge due; fixed as above. A Haiku loop was found as well: `bfs_rename()` walks up the new folder's parents to refuse a move into a folder's own child, and two folders whose parent fields name each other made it spin forever; it now finds such a circle (Brent's method, no extra reads) and refuses the move with `B_BAD_DATA`. checkfs no longer logs "no memory to compare" for every attribute index (the line now says the index was not compared in this run), and DriveSetup's rename window frees its unused type menu.
- **After that run:** the host test "checkfs removes a file" stopped with AddressSanitizer. `BlockAllocator::CheckBlocks()` read one entry past the list of allocation groups when it checked the last blocks of a disk (Haiku has the same order). It now looks at the length first. All 193 host tests pass; the QEMU run was not repeated for this.
- **Tested, earlier rounds:** the first QEMU run stopped after 5 seconds because the harness took Haiku's boot banner "Welcome to kernel debugger output!" (printed at every boot) for the kernel debugger; it now stops only on a panic, "Welcome to Kernel Debugging Land" or the `kdebug>` prompt, keeps QEMU's own messages in `qemu-<boot>.log`, notices when QEMU exits, and says why a boot did not finish. The second run showed more harness mistakes: every `xargs` step ended with 127 (the guest now sets its own PATH and logs where its tools are), four queries lacked `-v` and so searched the boot volume, the rename lines held the disk job's own output, and the host looked for the index key `t0` while a string attribute keeps its null byte (`t0\0`); a set-up step that cannot find what it expects now prints `BROKEN` with the failures before it, and the disks are kept when the test fails. The third run's fill disk showed that the merge only ever paired a leaf with the leaf after it: when files go away in key order, that one is still full, so after deleting 9 of 10 files `big` kept 40 leaves of 3 to 8 keys although all 39 neighbouring pairs fit in half a node; the leaf before it is now tried as well. The host also read a duplicate node as a key node (it holds a duplicate array, not keys); it now reads only its links, and a node whose keys do not fit is reported as BROKEN. The fourth run looked like a hang on disk B after the first report of badkey's broken key. It was not one: the kernel debugger dump of the fifth run (Alt+SysRq+D, which the harness now sends) showed no thread of the guest left. The file system refused the new file in badkey, as it should, and that refusal ended the guest script, because `/bin/sh` is a POSIX shell and a failed redirection on the special builtin `:` ends it. The guest now creates files with `true >`, says `exit` when it ends early, and the harness stops waiting at once with that reason. A `bfs_shell` built from this branch also refuses the create on a copy of that disk. The guest now names every step of the broken run before it starts, and when the guest hangs while the kernel still runs, the harness stops it in the kernel debugger (Alt+SysRq+D) and saves the thread list and the backtraces of the threads that wait for a lock, the lock holders and the running threads to `kdl-<run>.log`. The sixth run finished both guest boots and then stopped in the host script: a loop over the planted nodes reused the name of checkfs's report (`before`), so the report was compared as bytes. Worse, the step lines added for the hang sat between a command and the line that prints its `$?`, so that line printed the step line's status (always 0): b-rename-dirty and b-rename-mounted showed exit 0 next to their error, and b-badkey-create 0 and b-badkey-ls 0 of that run say nothing. Both are fixed, and the whole host part, crash rounds included, was run against that run's kept disks and logs with QEMU left out. Every checkfs run in the test now says whether the kernel reported "CheckVisitor didn't run through", and the check of disk B fails when it did: the sixth run's check stopped at the first folder whose tree it could not walk to the end, as Haiku's `CheckVisitor::TreeIterationFailed()` does, so the broken folders badkey and big were never looked at. checkfs no longer stops at the first folder whose tree cannot be read to its end (Haiku's `CheckVisitor::TreeIterationFailed()` ended the whole run there, so one broken folder hid every other error): in the bitmap pass the folder is reported as an invalid B+tree, the rest of it is skipped and the walk goes on. Such a run has not seen every file, so it writes no block bitmap (that would free the blocks of the files behind the damage) and rebuilds no index (that would drop them), and says so; the index pass itself still stops as before. On a copy of the sixth run's disk B, a `bfs_shell` built from this branch ran through, reported badkey, big and thin, and left the bitmap and the used-block count byte for byte the same after a repair run. The guest now also repairs disk B and compares its bitmap before and after. How such a folder gets repaired is #5566. `scripts/build-stock-bfs-shell.sh` builds the unmodified Haiku `bfs_shell` the test reads back with, from the shared tree's upstream base (91410713bc31) in its own folder, without root and without changing the shared tree. Round 4 was compiled (`bfs`, the disk system add-on, `bfs_shell`, DriveSetup and the test helpers); later rounds and the boot loader were checked by reading only. Not covered by the test: backward iteration (`TreeIterator::GetPreviousEntry()` has no caller in BFS, so no program can reach it). Iterator positions moved by a merge are not put back when the transaction is aborted later (Haiku's `_UpdateIterators()` has the same gap for every insert and remove).

## 2026-12-25 - BeShare: the list keeps its columns

**Problem.** From the second start on, the list of files had no columns, so a search showed empty rows. The same happened when a column was turned off and on in the Attributes menu. `BColumnListView::RemoveColumn()` hides the column before it takes it out, and `AddColumn()` leaves it hidden. BeShare takes the columns out and puts the saved ones back when it starts.

**What changed.** `ShareResultsView::AddShareColumn()` shows the column after it is added. The package is `beshare-3.04.r5.1-3`; the store gets it with this change.

**Mistake.** The check of 25 Dec looked at a second copy of BeShare on a home folder where no column list had been saved yet, and so missed this.

**Tested.** In QEMU, build 10123: with revision 2 the second and third start have no columns; with revision 3 and the same settings file they are there, and a search between two copies on a local server lists all seven files. Not tested: turning a column off and on in the menu.

## 2026-12-25 - Appsolutely: real data for R5's own apps

**Problem.** The source "R5 apps" has real packages since today, but the store showed them with the names of their packages ("bemines"), without texts, icons or screenshots. The data online were test data for eight apps with made-up versions and ratings.

**What changed.** `distro/appsolutely/apps.json` describes the apps that are really there: Godot, its export templates, BeShare, BeMines and FilWip, with their own screenshots. `scripts/appsolutely-pages.py` (from #5733, which had the test data) turns it into the files the store fetches. It takes version and size from the package, after checking its sha256, and stops when the list differs from the `app` lines of `packages.sha256`. There are no ratings, because nobody has rated them. The export templates are not listed as an app to open. Red Rocks is not in the store.

**Limits.** English only. The icons of BeShare, BeMines and FilWip come from their upstream archives, which are not in git, so the script needs a folder with them.

**Tested.** In QEMU, build 10123, with a copy of Appsolutely that reads the data from a local server: the banner, the row "Enhanced for R5 Operating System", the pages of Godot, BeShare and FilWip, and the list behind "See all". BeMines was installed with "Get" from the real package source and opened with "Open".

## 2026-12-25 - Aomi: two fingers enlarge a page (r5servo 0.9.0-6)

**What changed.** R5 now ships r5servo 0.9.0-6 (servo-haiku `7f1bf54`, PR 6 there). It has `r5_servo_pinch()`, which Aomi already asks for: two fingers apart enlarge the page around the point between them, together make it smaller again. A finger that scrolls moves the page exactly as far as the finger.

**Mistake.** The first build stopped at once, because Rust is only on the path through `EXTRA_PATH` (`distro/servo/BUILD.md`), and the pack script then packed the library of 0.9.0-5 as 0.9.0-6. That package was thrown away before anything was published. The published library has `r5_servo_pinch`.

**Tested.** In QEMU with a made-up touch screen (virtio-multitouch), build 10123 with this package installed: on the R5 website, two fingers apart, two fingers up on the enlarged page, two fingers together back to the normal size, and two fingers up again. The published package was downloaded again and has the same sha256. Not tested: a real touch screen or touchpad.

## 2026-12-25 - The source of R5's apps is called "R5 apps"

**Why.** Repositories in Settings listed "R5 Operating System" (updates of the system) and "R5" (apps) under each other. The owner chose the name "R5 apps".

**What changed.** The image's repository file is now `R5 apps`; the name of a repository is the name of its file. Appsolutely uses the same name when the source is turned off and it only lists the apps. The identifier, which programs compare, stays the same. The server's `repo.info` gets the name too, for who adds the source by hand.

**Limits.** A computer that already has the source as `R5` keeps that name. It works the same.

**Tested.** In QEMU: the image has `HaikuPorts` and `R5 apps` in `package-repositories`; `pkgman refresh` reads the source; Settings lists it with that name; Appsolutely gives "R5 apps" as the source of an app, also with the source dropped. The address in the guest was that of a test copy of the source on the build computer.

## 2026-12-25 - The four apps get the vendor of the store's source

**Problem.** The store's server could not make its source with BeShare, BeMines, FilWip and Red Rocks. Their packages said vendor `R5OS`, the source says `R5 Operating System`, and `package_repo` takes one vendor per source (`RepositoryWriterImpl.cpp`). Godot stayed installable.

**Mistake.** The packages were installed from a file before they were published, never from a source, so the test could not show this.

**What changed.** Vendor and packager are right in the four build scripts, and the revision is 2: `beshare-3.04.r5.1-2`, `bemines-1.2.1.r5.1-2`, `filwip-2.0.0.r5.1-2` and `redrocks-1.0.0-2`. `distro/packages/README.md` names the rule.

**Tested.** `package_repo create` takes the four together with Godot. The content is the same as before, except for the package information and MUSCLE's compile time in BeShare. In QEMU, from Appsolutely: BeShare, BeMines and FilWip install, and BeMines and FilWip open.

**Red Rocks waits.** It is out of `packages.sha256` for now: the owner asked for a clean-room version beside it. The release `pkg-redrocks-1.0.0-1` is still on GitHub.

## 2026-12-25 - Appsolutely: BeShare, BeMines, FilWip and Red Rocks are published

**What changed.** The four packages are GitHub Releases of this repository and have the role `app` in `distro/packages/packages.sha256`: `beshare-3.04.r5.1-1`, `bemines-1.2.1.r5.1-1`, `filwip-2.0.0.r5.1-1` and `redrocks-1.0.0-1`. The store's server reads that list from `main` and takes the packages over by itself, as it did with Godot. None of them is on the image.

**Checked.** All four were built again from `main` and compared with the packages that were tested. BeMines, FilWip and Red Rocks have the same files. BeShare differs in six bytes, the time it was compiled, which MUSCLE puts in a text. The tested packages are the ones published. After the upload each was downloaded again and its sha256 is right.

**Limits.** BeShare, BeMines and FilWip need build 10121 or later, and Red Rocks build 10123.

## 2026-12-25 - Red Rocks: play the first Commander Keen episode with your own files

**Why.** The owner asked for a game that plays the files a person already has. R5 ships none of them.

**What changed.**

- New game Red Rocks (`distro/apps/redrocks`, MIT). The owner chose the store as its place: it is a package, built by `distro/apps/redrocks/build-redrocks.sh`, and not on the image. When installed it is in Games in the Deskbar menu. The first start asks for the folder with the game files and says which ones are missing or damaged. The files are read where they are, and nothing of them is copied. The design is in `docs/design/RED-ROCKS.md`.
- The map, all sixteen levels, sound, five saved games, high scores, pause, full screen, keyboard and game controller. The picture is always a whole number of times its size, so it is sharp at every Scale.
- The readers do not trust the files: every length and index is checked, and the unpacker of the program file runs in a small machine of its own with a limit on its steps.
- `BFirstStartWindow` is new in libr5ui (`docs/LIBR5.md`): the first window of vkQuake2, now shared by vkQuake2 and Red Rocks. vkQuake2 gets it when its package is built again.
- The code is new but not clean room. `docs/LICENSING.md` says what was read before.
- The settings, controller and high scores are the shared pieces of Doubles, and About is `BAboutPanel`. Dutch, German and French are included.

- Fixed after the first build: the title of a card showed the game's picture behind it, because a transparent card is drawn over the picture and a label paints no background; the text of a card had a darker band on the dark theme; and the window opened too low, so the picture came out at its own small size.
- Fixed after the lead's test at Scale 125 %: the window opened larger than the picture, with a black border on all sides. The first size now fits a whole number of times the picture in the pixels of the screen (`GameView::SizeFor()`). At 175 % less than one pixel is left over. A remembered size stays.

**Limits.** Walking, ice, the pogo stick and all creatures use guessed speeds, so it feels close and not the same. A short press does not make a lower jump. The story, the help pages and the pictures of the ending are not there. Only the first episode works, in one version.

**Tested.** `scripts/test-redrocks.sh`: the readers and the rules on made-up files, with the address and undefined-behaviour sanitizers, including cut off and damaged files. On R5 in QEMU, with the owner's own files: the first window with a wrong and with the right folder (read from a disk that is mounted read-only), the map, level 1, points, losing a life, game over, a high score, pause, full screen, saving and opening. At Scale 125 % the first window fits the picture exactly, and a folder dropped on the window works. The package on a clean image of this branch: it installs, is in Games and in the search of the Deskbar menu, plays, and after removing it nothing is left in `/boot/system`; a game goes on after installing it again. R5 light in English, and R5 Modern dark in Dutch, About included. **Not tested:** a finished level, shooting, the pogo stick, sound and the controller on R5, German and French, and installing from Appsolutely, because the package is not published yet.



## 2026-12-25 - Lights Off: an R5 version, with the look of R5's games

**Problem.** Lights Off 1.1 keeps its settings in the fixed file `/boot/home/config/settings/LightsOff`. In R5 that folder belongs to the system, so nobody's place in a puzzle pack was kept. The owner chose R5 versions for apps like this; Lights Off is the fourth, after BeShare, BeMines and FilWip.

**What changed.** `distro/ports/lightsoff` builds the package `lightsoff-1.1.r5.1-1`, in place of HaikuPorts' 1.1-1. The program is written again for R5, not patched. The puzzles, the sounds and the names of the settings come from Lights Off 1.1, the icon from a later commit of its makers.

The window has the frame of Patience, Sudoku and Doubles, and the field is drawn by the board those games share (`GlassBoardView`): with Vulkan the lights glow, without it the same field is drawn flat. A level is chosen from small boxes. A solved puzzle shows a card on the field. The keyboard, a finger and a game controller work. A puzzle that is not finished comes back.

BeMines' sound class is now `GameSounds` in `distro/apps/doubles`, used by both.

**Faults of 1.1 that are gone.**

- After the last level of a pack it went on to one that is not there, and used memory outside the pack and the menu.
- 36 of the 100 puzzles with seven moves were in the pack twice. A calculation of all 1050 puzzles found it; all can be solved in the number of moves they promise. The second ones are new puzzles.
- The number of every message that the field did not know was cut down to eight bits and used as a light, so another message could press one.
- The whole window waited while a new puzzle was shown.
- Sounds were not found when the game was started with a double click (upstream issue 51).
- The settings were only saved at quit, and were used unchecked.

**Changed keys.** The arrow keys move the ring. In 1.1 left and right were undo and redo; those are now Backspace (or Alt+Z) and Alt+Shift+Z. Home and End still go to the start and to the last move.

**Licences.** MIT. The origin of the puzzles and of the sounds is less certain than that sounds; report: `docs/LICENSING.md`, "Lights Off".

**Tested.** `tests/run.sh` checks the rules on the build computer, with AddressSanitizer and UBSan: every puzzle of every pack for its fewest moves and for doubles, random puzzles of every side and level, undo and redo, and damaged saved games. The package builds without warnings, links only the expected libraries and has no fixed home folder in it. BeMines builds again with the shared sound class. In QEMU the game and its levels work. There the glow of the lights went past the round corners of the board and ended in a square; it now ends at the edge of the board, in light and dark. A change from light to dark with Help open once left the outer edge of the window opaque (cause unknown). The sounds and a real controller are unproven.

**Known fault.** After a change from light to dark while the game and its Help are open, the outer edge of the window is opaque until the next start. The cause has not been found; the window asks for its glass as Doubles does.

**Upstream.** Nothing was sent to HaikuArchives, HaikuPorts or the authors.

## 2026-12-25 - FilWip: an R5 version that only erases what is yours

**Problem.** FilWip 2.0.0 is a cleaning tool with fixed paths under `/boot/home`. In R5 people live in `/boot/home/users/<name>`, so it found nothing of theirs, and its list of folders that may never be cleaned was the old home. HaikuPorts' package also has an install script that copies its plugins to root's settings. The owner chose R5 versions for apps like this.

**What changed.** `distro/ports/filwip` builds the package `filwip-2.0.0.r5.1-1`, in place of HaikuPorts' 2.0.0-3. The program is written again for R5, because erasing had too many faults to patch. From FilWip come the name, the icon and the manual.

The window is a list in plain words: the Trash (also of other BFS and FAT disks), the queries in `~/queries`, the cache of the app store, WebPositive's cookies and website data, history and session, NetSurf when it is there, the Terminal history and MediaPlayer's last playlist. Every row says what it is or what happens, with the size at the right. Every place comes from `find_directory()`. System logs, older system versions and the system's temporary files are no longer on the list, by the owner's choice.

**What it leaves alone.** A folder itself, what a link points to, files of another person (a FAT stick belongs to one person as a whole), another disk inside a folder, and the files of a program that is open. On another disk every step to the Trash has to be a real folder of that disk. `distro/ports/filwip/README.md` has the whole list.

**Faults of 2.0.0 that are gone.**

- A file that could not be erased was counted as erased, and the report said that all was well.
- The protected folders were compared letter by letter and links were not followed up, so another spelling of the same folder was not protected.
- Texts from the plugin files were copied into memory that was one byte too short, and long lines were cut off.
- The table of counted files used memory after it was freed, and lost entries when one was removed.
- The type of a file was used without checking that it could be read, so a file could be erased by chance in the folder of the queries.
- Closing the window stopped the erasing thread wherever it was.
- Only the Trash of the start disk was emptied (upstream issue 36).
- `-silent` erased without a question.
- Settings were written at the very end, over the old file.

**Not in this version.** Plugins, preferences, preset files that open from Tracker, and `-silent`. Presets are kept, in the window.

**Corrected after a review, before the first build.** The first version counted another person's FAT stick, from the wrong idea that FAT has no owner. It looked for website data in `WebPositive`, while WebKit 1.10.0 keeps it in `config/settings/WebKit/LocalStorage` and `IndexedDB`, so it said that all went well while the data stayed. A folder that could not be read, and a Trash with only folders in it, were shown as empty. Enter in the question erased; now it cancels, and the files are counted again just before the question.

**Corrected after a second review.** Only what was counted before the question is erased; the first version asked for the places again, so a disk connected in between went too. The question names the disks, because the first account of every R5 computer has the same number and a friend's disk can look like your own. A Trash that is not yours is no longer shown as empty. WebPositive's cache is off the list: no source was found that makes that folder.

**Licences.** FilWip has the "Somebody Public License". It allows changed versions, but only free of charge, and not bundled with a system without the author's permission. So the package must never go into the image. Report: `docs/LICENSING.md`, "FilWip".

**Tested.** `tests/run.sh` checks the erasing part on the build computer, with AddressSanitizer and UBSan: links to files, folders and nothing, another owner, a folder that cannot be written, stopping halfway, folders and lists of names that cannot be read, a Trash with only folders, and for another disk its owner, its device and links in every step. It also gives one entry another owner, device or number, and puts new files in a folder after counting; without each of these checks in `Eraser.cpp` the test fails. The package builds without warnings, links only the expected libraries and has no fixed home folder in it. In QEMU, in R5 light at 100 % and Modern dark at 125 %: a Trash with a link to the desktop, an empty folder and folders 420 deep went, and the desktop stayed; a text file in `~/queries` stayed; a file that came into the Trash while the question was open stayed; Enter cancels; the Trash of a FAT stick is counted, named in the question and emptied; a folder that may not be read is shown as such; closing the window while 20,000 files go stops at once. The files of WebPositive are where the program looks, after a visit to a website. Fixed after that: the first window showed two rows (a group layout takes the smallest height), About was wider than a small screen, and Stop was narrower than Clean up. **Not tested:** a disk of another person, two disks with one name, and the files of NetSurf and of the Terminal history.

**Upstream.** Nothing was sent to HaikuArchives, HaikuPorts or the author.

## 2026-12-25 - pkgman search works again for a normal account

**Problem.** `pkgman search godot` stopped with "failed to add home packages repository". Every home still has an empty `config/packages` folder, but since 9 Dec no package file system is mounted there. The package manager found the folder and gave up when it could not read the packages in it.

**What changed.** `BPackageManager::Init()` skips the home packages when they cannot be read, and goes on with those of the system. `_NextSpecificInstallationLocation()` already did the same.

**Tested.** In QEMU at a Terminal of the signed-in account: the image without this change fails as above, the next image with it lists Godot. The empty folder stays in the homes; it does no harm now.

## 2026-12-25 - BeMines: an R5 version, with the look of R5's games

**Problem.** BeMines 1.2.1 keeps its settings in the fixed file `/boot/home/config/settings/BeMines`. In R5 that folder belongs to the system, so nobody's best times or level were kept. The owner chose R5 versions for apps like this; BeMines is the second after BeShare.

**What changed.** `distro/ports/bemines` builds the package `bemines-1.2.1.r5.1-1`, in place of HaikuPorts' 1.2.1-1. The program is written again for R5, not patched. The four picture sets, the sounds, the icon, the achievements, the help texts and the translations come from the BeMines archive (by sha256).

The window has the frame of Patience, Sudoku and Doubles, with the code those games share: `ScoreView`, `GameClock`, `BestTimesCard`, `GlassTiles`, `ControllerInput`, `GameSettings`. The field grows with the window. A new set of tiles is drawn in code. The first tile is never a mine, a game that is not finished comes back, and the keyboard, a finger and a game controller work. Settings are in the person's own `~/config/settings/BeMines`; old best times are taken over. A game with the sonar no longer counts for best times and achievements, because the sonar could win every game (upstream issue 49).

**Faults of 1.2.1 that are gone.**

- The sonar wrote outside the field on the bottom row, and skipped the row below on the top row. Several checks of the field's edge were one too wide.
- With as many mines as tiles, a new game never started. Moving a mine away from the first click could also go on forever.
- The first click could still hit a mine, with both buttons or with Alt.
- Opening an empty area used recursion for every tile, and went on after a mine was hit.
- The name of the best intermediate time was written under one key and read under another.
- Settings were only saved at quit, and a damaged level, size or number of mines was used unchecked.
- The sounds of Be, Classic, Gray and Gnome were links to a folder on the maker's computer, so those sets had no sound.
- A picture set with a missing picture crashed the program. Every change of set lost its sound players.
- Losing stopped the whole window while the mines were shown.
- The third figure of the counters was in the wrong place.
- The windows had fixed sizes and colours, so large text did not fit and dark mode was not followed.

**Licences.** The three sounds are CC-BY-3.0, which HaikuPorts' package does not say. The R5 package has that text and names the makers. The picture set Gnome is left out, because its origin is not known. Report: `docs/LICENSING.md`, "BeMines".

**Tested.** The rules with `tests/run.sh` on the build computer, with AddressSanitizer and UBSan. The package builds without warnings, links only the expected libraries and has no fixed home folder in it. The program was played in QEMU, in R5 light at 100 % and Modern dark at 125 %: a game won (the best time asks for a name, two achievements in a notification), a game lost, flags, a field of 12 by 8, Expert, every set of tiles, a game that comes back after quitting, the pause in another window, and Help, Achievements and About. Fixed after that: the face was not in the middle, Help and Achievements were higher than a small screen, and the title of the best times was cut off (now drawn smaller in `BHighScoreView`, for every game). Not run: listening to the sounds, a controller, a finger, and taking over old best times.

**Upstream.** Nothing was sent to HaikuArchives or HaikuPorts.

## 2026-12-25 - Appsolutely: R5's own server and package source

**Why.** Appsolutely listed R5's apps but could not install them: no computer had a package source with them. The store's data came from GitHub Pages, which cannot run the review server.

**What changed.** R5 has its own server, `apps.r5os.org`. Appsolutely reads what it shows there. `r5_late_image` adds the package source `R5` to the image, before the copy that Defaults in Settings uses, so Repositories lists it and Defaults brings it back. The source holds the packages with the role `app` in `distro/packages/packages.sha256`, now Godot and its templates. The server copies new releases from GitHub every hour and checks their SHA-256.

**Limits.** An R5 that is already installed does not get the source by itself; `sudo pkgman add-repo https://apps.r5os.org/appsolutely-packages/x86_64` adds it. The minimum image does not have it. Versions, sizes and ratings in the store's data are still made up (#5733). When the server is down the other sources keep working, and Appsolutely says that `R5` could not be refreshed. Alpha 1 has the GitHub address built in, so GitHub Pages stays. Reviews are not open yet (#5822).

**Tested.** From Windows: every file of the store is the same size on both addresses, except the list with the server's own address in it, and Godot's package has the pinned SHA-256. In QEMU, build 10121, by hand and with the server's earlier address: `pkgman add-repo` and `pkgman install godot`, and Godot starts. In QEMU with a new image: `pkgman list-repos` has the source, Appsolutely finds and installs Godot from it, and without a network the store gives a clear alert. In Settings the source is in the list; turned off, Defaults brings it back. Not run: starting Godot from this image.

**Also fixed.** With two sources, Defaults and Revert in Repositories did not work: only the first file was kept (a `BMessage` field of a fixed size refuses a second item of another size), and a source that was on was listed twice (`BUrl` compared with a temporary compares addresses in memory). Both are fixed in `RepositoriesTab.cpp`. The window of Appsolutely also moves inside a small or scaled screen when it opens.

## 2026-12-25 - Settings: a page for the touch screen

**Why.** Nothing about a touch screen could be chosen, and the Mouse page listed it as a mouse. Step 4 of `docs/design/TOUCH.md` ([#5671](https://github.com/r5-operating-system/r5os/issues/5671)).

**What the page does.** Settings > Devices > Touch screen, only on a computer with a touch screen or a pen for its display. Fingers: use the touch screen, which screen it belongs to, how long to press and hold, and the circle where you touch. Pen, only with a pen: ignore fingers while it is near, and what its button does. "Try it" names what a finger did. Everything is per person and works at once, without the lock.

**The screen of a USB touch screen.** R5 finds it by its size, as before. The page can choose another one, kept by the monitor key that Display uses. When that monitor is not connected, R5 finds a screen by itself. The touch screen of a laptop always belongs to its own screen.

**Turning it off without a mouse.** The page then asks, and the touch screen works again after 12 seconds without an answer. Closing Settings counts as no answer.

**How.** `touchscreen_settings.h` holds the values and reads and writes them. The page writes `Touchscreen_settings` and sends the values to input_server (`IS_R5_SET_TOUCHSCREEN_SETTINGS`), which reads the file when another person comes on screen and uses the defaults on Sign in. A touch screen and the pen of a display are no longer on the Mouse page. The icon is the flat screen with a hand, without the wrench (the owner's choice), from `scripts/generate-screen-icons.py`.

**Limits.** The boxes for a folded computer, turning the screen and the on-screen keyboard come with those steps. A monitor that does not say what it is cannot be chosen. A touch screen that is plugged in while Settings is open shows the page the next time Settings starts, as with a touchpad. The translations (nl, de, fr) wait for a check in Weblate.

**Tested.** On the host, with sanitizers: `scripts/test-touch-gestures.cpp` now covers the settings (values out of range, the choice of a screen, two touch screens of one size, a missing monitor). The changed files compile with the cross compiler, without warnings. In QEMU with a virtual touch screen, `scripts/touch-guest.sh` passes, with its new part for the page, at 100 and 125 %. The page was compared with the approved mockup in light R5 and dark Modern, at 1030 by 610 without a scroll bar; the two columns got the same width there. Turned off without a mouse it asks, and comes back after 12 seconds. QEMU has no pen and its screens have no monitor key, so the Pen box and the choice of a screen need real hardware.

## 2026-12-25 - Doubles, Memory and Sudoku fill their window above 100 %

**Problem.** At a scale of 125 % the boards of Doubles, Memory and Sudoku were drawn at their old size in the left top of the window (seen in QEMU, Lavapipe, build 10122). Since Mesa 26.3.2-13 the images of a Vulkan view have the pixels of the screen, and `GlassBoardView` still gave its scene the size of the view in units. The clicks went by units, so they did not match the picture either. Without Vulkan the board had the right size, but it was an enlarged picture.

**What changed.** One fix in the code the three games share.

- The scenes and their hit tests keep counting in units. `GlassBoardView` turns the finished quads into pixels (`board_scale()` and `scale_quads()` in the new `GlassQuad.h`), corners, shadows, rings and light included.
- The atlas makes text, icons and the pebble at the pixels of the screen. An upright picture at its own size goes on whole pixels.
- The scale is read from the size of the swapchain. When that size changes, the next frame is drawn at once, also when nothing moves. The board hears `B_SCREEN_CHANGED`, which also comes when the window goes to a screen with another scale.
- Without Vulkan the board is drawn into a bitmap with the pixels of the screen and shown 1:1. Patience did that already; both now use `GlassTiles::draw_frame()`.
- The thin light edge of a tile is as wide as the scale. That is a small change in the fragment shader; at 100 % the sum is the same.

**WavePebble 3D** filled its window, but it read the pointer in units against a picture in pixels, so above 100 % it grabbed a pebble beside the pointer. Its counter also became smaller. Both are fixed in the source; the image gets them with package `wavepebble3d-1.0.0-3`, which is not built yet.

**Not fixed.** vkQuake2 has the same fault, SDL reports the window size in units, and Godot probably has it too. They need new packages ([#6014](https://github.com/r5-operating-system/r5os/issues/6014)).

**Tested.** The host tests of the three games now also run at the seven steps from 100 to 300 %: the scale that is read from the images, the size of every quad, pictures on whole pixels, a click on every card, square and digit, and the icons of a whole Memory board in the atlas. At 100 % the list of quads is the same, byte for byte. The changed files pass a syntax check with the cross compiler. Seen in QEMU with Lavapipe: Doubles at 100 % is as before; Doubles, Memory, Sudoku and Patience fill their window at 125 %, and Doubles, Memory and Sudoku at 200 %, with clicks on the corner cards of Memory and on a square and a digit in Sudoku. A game that is open follows a new scale at once, and Memory follows a resize at 200 %. Not run: without Vulkan above 100 %, two screens with different scales, and a real GPU. Found and not changed: the zoom button makes Memory and Doubles higher than a wide screen, also at 100 % (#6020).

## 2026-12-25 - Games, Aomi, Sendan and Writan use their translations

**Why.** With Dutch, German or French chosen, Doubles, Memory, Patience, Aomi, Sendan and Writan stayed in English, although their translations are in the image. Seen while testing Red Rocks, which had copied the mistake.

**Cause.** `DoCatalogs` in their Jamfiles had `application/x-vnd.R5-...`. The build uses that text as the folder, so the catalogs went to `locale/catalogs/application/x-vnd.R5-...`. The Locale Kit takes `application/` off (`DefaultCatalog.cpp`) and looks in `locale/catalogs/x-vnd.R5-...`.

**What changed.** The six Jamfiles have the signature without `application/`, as every other program. `scripts/catalogs.py apply`, which every build runs, stops with a message when a Jamfile under `distro/` has it again.

**Limits.** Writan's menus and toolbar are still English: 763 of its texts are not translated yet.

**Tested.** In QEMU, build 10122, with Dutch chosen: the menus of Patience, Memory and Doubles and the first page of Aomi are in Dutch. The new check stops on a Jamfile with the old line and passes without it. German, French and Sendan were not looked at.

## 2026-12-25 - Touch screen: two fingers scroll and pinch, on the touchpad too

**Why.** Only one finger did something, and nothing in R5 or Haiku could say "make this larger" with two fingers. Step 3 of `docs/design/TOUCH.md` (#5813), and #5342 for Aomi.

**What two fingers do now.** The same way: they scroll. Apart or together: a pinch, in a view that can do something with it. Resting or tapping they click nothing. When one is lifted it is over, and the other one does nothing until it is lifted as well. The same pinch comes from the touchpad, to the view under the pointer.

**For programs.** A view asks with `SetEventMask(B_PINCH_EVENTS)` and gets `B_PINCH_CHANGED`: the scale, the point between the fingers, and began, changed or ended. `B_TOUCH_EVENTS` gives every finger with its number and phase, and then no mouse and no scrolling for them. Both are additions to `View.h` and `Input.h`; `BView` keeps its size. Views that do not ask see no difference. R5Book describes both.

**Aomi.** A pinch enlarges the page around the point between the fingers. This needs r5servo 0.9.0-6, which has the new call `r5_servo_pinch()`; with an older engine Aomi does not ask for pinches and the fingers scroll. With the new engine a page also follows a finger exactly instead of by wheel steps.

**Palms.** A contact that the touch controller calls a palm does nothing, and a finger that turns out to be one clicks nothing. Not every controller says so. While a pen is near the glass, fingers do nothing.

**Pen.** With its button held, the tip gives a secondary click. A pen does not go through the gestures: it draws, selects and drags at once.

**How.** The touch screen driver gives all fingers of a report at once (`MS_READ_CONTACTS`), up to ten. The filter in input_server decides between scrolling and a pinch once, when the fingers moved more than 3 mm. app_server says what the view under them asked for. The touchpad drivers for I2C and Elan add how far apart the fingers are.

**Faults repaired on the way.**

- A pen or a button that was held for a long time and then tapped counted as a double click: the time of the last click was set again by every report. The same fault was in the USB mouse driver. It is set when the tip or the button goes down.
- A PS/2 touchpad from Alps passed on a structure that was only partly filled in.

**Limits.** WebPositive does not pinch; two fingers scroll there. PS/2 touchpads do not pinch, their drivers do not say how far apart the fingers are. The Settings page with a choice for palms and the pen button is step 4 (#5671).

**Tested.** On the host, with sanitizers: `scripts/test-touch-hid.cpp` (the real parser and driver with made-up reports: all fingers, palms, the pen, double clicks), `scripts/test-touch-gestures.cpp` (two fingers, every finger, palms, a pen that comes near) and the new `scripts/test-touchpad-pinch.cpp` (the real touchpad code). Each fails on copies of the code with one part broken. All changed files compile with the cross compiler; the engine's new call was checked by the Rust compiler against the built Servo. In R5 in QEMU, build 10121, all parts of `scripts/touch-guest.sh` pass: two fingers scroll StyledEdit 160 of 200 pixels, a pinch gives 2.20 around the point between the fingers, two fingers in the same view scroll 77 of 100, a view that asks for every finger gets each of them, and the parts for one finger, the administrator prompt and 125 % as before. In the first run only the second finger moved: QEMU sends a place without its slot, and `scripts/qemu-multiscreen.py` now names the finger first. **Not tested:** QEMU cannot play palms or a pen on a screen, and no real touch screen, touchpad or pen was tried.

## 2026-12-25 - BeShare: an R5 version, with its files in your own folder

**Problem.** HaikuPorts' BeShare package has an install script that makes links in `/boot/home`. In R5 that folder belongs to the system, and every person lives in `/boot/home/users/<name>`. The owner chose R5 versions for apps like this, and BeShare is the first.

**What changed.** `distro/ports/beshare` builds the package `beshare-3.04.r5.1-1` from Jeremy Friesner's source (by sha256), one patch and a few files of our own. It takes the place of HaikuPorts' 3.04-3. The program already looked for its folders in the home of the person who runs it, so the install script is gone.

The window is R5's: `BChromeMenuBar` and `BChromeView` bars that are glass with a GPU, `BColumnListView` for the files, `BSummaryListView` for the people, `BSplitView` between the parts, a status line, and `BSettingsWindow` for all settings. It follows the theme; the colour window and `/color` are gone. About says "Enhanced for R5 Operating System" and names the people who made BeShare. For that `BAboutPanel` has a new call, `SetVersionNote()` (`docs/LIBR5.md`). Santa's Gift Bag, the old list library, is no longer in it. An older settings file still works. Only the places of the dividers and custom colours are not taken over.

**Bugs fixed on the way.** The last five were found in QEMU, the others by reading the source.

- A file name from the other side could be a path, so a file could land outside the downloads folder. Such a name is refused now. Sizes and offsets from the other side are checked too.
- Long server names, ban texts and translated texts could overrun fixed buffers.
- A file that could not be read stopped all uploads after it. It is skipped now.
- Removing a transfer that was already gone could crash the program.
- Settings are written beside the old file and then put in its place, so a full disk no longer leaves half a file.
- The status is remembered. Before, it was read at the start but never saved.
- `/onlogin` and `/onidle` keep the capitals of the command.
- Auto-away used 32 bits for its time and went wrong from 36 minutes on.
- The server list was asked for with HTTP lines that a strict server refuses.
- Halt and Restart in the transfers menu looked only at the last selected transfer.
- The window comes back on the screen when that has become smaller.
- Sharing a screenshot used the picture after it was freed.
- Enter in the search field, and the Search button after a change, started the search twice.
- When the connection went away during the scan of the shared folder, the chat said that the folder was not there. The report of a scan that was stopped is now ignored. That report could also end the next scan halfway.
- A new person kept a server in the Server field that the server list had just removed. The first server that is left takes its place, until the person chooses one.
- The File Size column was too narrow for "9999 bytes". File Size and Modification Time now start as wide as their longest text.
- A download that could not connect had no time limit, because only uploads were checked. After 60 seconds it now stops with "Couldn't connect", and it can be started again or cleared. Starting it again uses the session that the other person has now. A download that waits for a call back from someone behind a firewall still has no limit, because that person may have a queue.
- "There are 1 transfers in progress" is now right for one.

**Licences.** MUSCLE in BeShare is BSD-3-Clause and zlib has its own licence; HaikuPorts' package names neither. The R5 package has both texts. Report: `docs/LICENSING.md`, "BeShare".

**Tested.** Used in QEMU with a local server: two people, sharing 85 files, search, four downloads, chat, the settings pages, About, and the themes R5 light and Modern dark. That run found the last five bugs of the list. A second run on build 10121, with the package linked to that build's own libr5ui, showed the fixes: the first server that is left is filled in, the sizes fit, a connection that cannot be made ends after a minute, and no wrong message about the shared folder when the server goes away. The waiting download went on by itself after both had connected again. Private chat works and a changed setting is still there after a restart. The words "Couldn't connect" on the row were put right after that run and have not been seen. The package is not published and not in the image.

## 2026-12-25 - A driver for the motion sensor of AMD convertibles (#5818)

**Why.** To turn the picture by itself, R5 has to know how the screen is held. On convertibles with an AMD processor that sensor is behind the AMD Sensor Fusion Hub (PCI `1022:15e4`), for which R5 had no driver.

**What changed.**

- `amd_sfh` publishes the accelerometer as `/dev/sensor/accelerometer/<n>`, with the interface of air/OS (`accelerometer.h`, MIT). It is written clean room: from `docs/specs/AMD-SFH-SPEC.md`, without a look at Linux's GPL driver (`docs/LICENSING.md`).
- The sensor only runs while a program has it open. At the start of the computer the driver reads one register and waits for nothing.
- The hub writes into memory by itself. That page is never freed while the hub may still use it, and the hub is stopped at the last close, before a sleep and at a shutdown.
- `r5accel` in the Terminal shows the values and which edge of the screen is down; `r5accel --watch` keeps going.
- The driver is found when the input server looks for input devices: that search covers PCI devices of this class too.
- The person whose desktop is shown can open the accelerometer (`kR5DeviceModes` in devfs), like a joystick. Other accounts cannot.

**Limits.** Nothing uses the sensor yet: the picture does not turn. One accelerometer cannot say that the computer is folded. Whether 1 g is 9,807 or 10,000 in the numbers of the hub is not known; the driver takes 9,807, and `r5accel` shows the raw numbers. The older protocol of the hub (V1) has never been tested and is off, unless a driver setting turns it on. Chromebooks and the HP ProBook x360 435 G7 are not supported. `docs/design/TOUCH.md`, 4.4, has the details.

**Tested.** `scripts/test-amd-sfh.sh` on the host: the commands and answers, starting and stopping with a hub that is played (no answer, an old answer, a signal, a hub that is gone), the values, and all positions of the facts. The changed files compile with the cross compiler. In QEMU, which has no such sensor, build 10121 starts as before and `r5accel` says that the computer has no accelerometer that R5 knows. Not run on a computer with this sensor.

## 2026-12-25 - Scale: open windows follow the new size of the text

**Problem.** On a screen above 1920x1080, a change between 100 % and a larger scale also changes the default font size. Settings pages that were opened before the change kept their old sizes until Settings was opened again. So did an open Info window and an open progress window in Tracker. A font size chosen on Fonts did the same. [#5977](https://github.com/r5-operating-system/r5os/issues/5977).

**What changed.**

- Settings makes such a page again: at once when it is shown, else the next time it is shown. The tab, "More", the chosen row and what Revert puts back stay. While the page is in use it waits: somebody types, holds the mouse button, has a menu or another window of Settings open, or the page is busy (a search, a sign-in, a test sound, joining a network, pairing a device). A page also gets sharp pictures for a new scale this way.
- The Fonts page follows as it stands, because the font changes while its own size field is clicked.
- Tracker: the Info window places its first tab and header again and makes Permissions and Attributes again. The progress window gets the width and height the new font needs. The icon in an open Find window is sharp again after a change of the scale.
- For other pages: a second base class, `SettingsRemadePage` (`distro/settings/ModuleAPI.md`). `WiFiView::IsJoining()` and `BluetoothView::IsPairing()` are new.

**Limits.** A list that is filled later (networks, devices) or that has columns (Keyboard shortcuts, Repositories) starts without its chosen row, and folded rows are as on a page that was just opened. The Info window keeps its size, so with a larger font the lower lines may need a larger window. An item that a program put in the Deskbar tray itself keeps its size until the program adds it again: the Deskbar has only a copy of it. No program of R5 does that. A program that works out its sizes once does so again when it is started again.

**Tested.** In QEMU at 2560x1440 the scale went from 100 to 150, 125 and 175 % with Settings and a Tracker Info window open: the pages, Fonts and the Info window follow, and Revert on Theme brings back the theme from before. Two faults came out and are fixed: a gap under Scale on Display in a large window, and remains of round corners in R5 Modern after a box had grown. Not run: Connections with a half-typed address, a progress window and a Find window during a change, and a real screen.

## 2026-12-25 - Appsolutely: an app's page says what it requires, and installing asks less

**Why.** The window "Package changes" came up for most installs and for every update. The owner wants to see it as little as possible: say beforehand which packages an app requires, and install them.

**Cause of the many windows.** `PackageManager::ConfirmChanges()` left only one solver package out of the list of "other changes". With an update that was the installed one, so the new version counted as another change, and the window came for every update. Update all runs one job per app, so it came once for each.

**What changed.**

- The app's page has a card "This app requires the following packages", with names and sizes. With more than fifteen there is "Show all". The line under Install says "Requires 13 packages, 18 MB". A category's list has "+13 packages" under the size, and that column is 110 wide instead of 80.
- These packages are installed without a question, and so are newer versions of packages that are there already. An older version, or one from another source, is marked on the card.
- There is a question only when another package goes away, also when others require the app that is being uninstalled. It is a `BAlert` with the names. Update all asks once for all apps.
- `InstallPlanner` (new) works this out on a low priority thread, with the solver of the Package Kit and the repository files on the disk. `ResultWindow` is no longer in Appsolutely. The package daemon keeps it, and the window for real conflicts and the administrator prompt stay.

**Measured.** On the build computer, with the list of HaikuPorts of today and the packages of the R5 image as installed: 9814 packages, one plan 0.2 ms in the middle and 10.6 ms at most. 9687 could be solved, 4624 of them require other packages. None removed another package or went back to an older version. In R5 in QEMU, reading the packages and building the pool took about 350 ms together (21 Dec 2026).

**Limits.** Sizes come from the depot server; when one is not known, only the number is shown. "Install other version…" does not show what that version requires. The question is translated with the rest of Appsolutely later.

**Tested.** In QEMU on build 10121: Koder names 3 packages and C-Dogs SDL 16, with "Show all 16"; Chex Quest was installed with 17 packages and Koder with 3, with only the administrator prompt; uninstalling `fluidsynth2` names the three apps that need it; "Update all" ran 30 updates without a question or an error. That last run first failed on updates that an earlier one had already brought along; those are skipped now. Without a network the store opens as usual. Build 10121 also showed the first page wrong for a few seconds: a narrow page while loading, the Get button over the text, and half a hint in the search field. That is fixed. The card was seen in R5 and R5 Modern, light and dark. Not run: a real computer.

## 2026-12-25 - Tools: the Linux recording of the sleeps gets a start of its own

**Problem.** The first full recording on an AMD laptop stopped in the third sleep of the `sleep` step: the laptop did not come back. The recording also had gaps: the lists of events ended halfway, one register file was empty, and two sleeps seemed not to reach the deepest state.

**Cause.**

- The event lists: `grep` stops at the first byte that is not text, and the trace has such bytes.
- The empty file: `mask-capture.py` puts a new file in the place of each text file, and took a file that was still empty for text. `zstd` went on writing to the old one.
- The two sleeps: mmiotrace of Linux 7.3.6 puts old page table entries back when it stops. After that the PMC driver's counters came from other memory. Whether those sleeps reached the deepest state is not known.
- The laptop that did not come back: not known. The same fault of mmiotrace is a possible cause.
- The check of the firmware's list of device states was never on. The script looked for it in the module `acpi`; it is in `acpi_x86`.

**What changed** (`scripts/hw-trace/capture-laptop.sh`, `mask-capture.py`). The four mistakes are fixed. The `sleep` and `long` steps no longer run in a start in which `fold` or `gpu` used mmiotrace; the script says what to type for the second start. It saves right before each sleep, before the countdown. The keyboard test is left out where the kernel does not let the keyboard wake the computer.

**Limits.** Each laptop now needs two starts instead of one.

**Tested.** On a PC with stand-ins for the tracer, `zstd` and the sleep: a trace with bytes that are not text is saved whole, a save right after the reader's start keeps the file, each sleep is saved once before it starts, and the steps are refused after the tracer. The new version has not run on a laptop yet.

## 2026-12-25 - Tools: the Linux recording also wakes the laptop with the touchpad

**Problem.** The Power page has a choice for waking with the mouse or touchpad, which does not reach the kernel yet ([#5991](https://github.com/r5-operating-system/r5os/issues/5991)). The recording of what Linux does (`scripts/hw-trace/capture-laptop.sh`) had sleeps that end with the clock, the lid, the power button, a key and the charger, and none that ends with the touchpad.

**What changed.** After the keyboard test the script turns on waking for every I2C touchpad and touch screen, sleeps, asks the person to stroke the touchpad, and puts the old settings back. It saves the setting before and after, and which interrupt woke the computer. Without such a device it writes a note and goes on. A person is needed for about 2 minutes more (`docs/design/SLEEP-LINUX-CAPTURE.md`).

**Limits.** A mouse on USB and a touchpad on PS/2 are not tested. On a laptop whose touch screen uses I2C and whose touchpad does not, only the touch screen can end this sleep, although the script asks for the touchpad.

**Tested.** `bash -n`, and saving and restoring the settings with stand-in files. Not run on a laptop yet.

## 2026-12-25 - Apps: which HaikuPorts apps use the old folders, and how they get an R5 version (list and design)

**Problem.** People live in `/boot/home/users/<name>`, but some HaikuPorts apps still use `/boot/home`, or put a person's files in root's folder with an install script. BeShare is the case that was seen in R5.

**What changed.** Only a document: `docs/design/APPS-R5-VERSIONS.md`. It has the list of apps with what goes wrong, the licence and the smallest fix, the design for R5's own versions, the alternative of running scripts for each account, and the four apps to do first.

**Correction.** An inventory quoted in the changelog of week 50 estimated "0 to 5 packages" without searching HaikuPorts. There are far more: 101 of the 286 unpacked packages contain `/boot/home`. Part of those are harmless.

**Limits.** All recipes and patches were searched, but only 286 of 4478 packages were unpacked. What goes wrong is read from code; none of the apps was started in R5 for this. R5's online package repository, which these versions need, does not exist yet.

**Tested.** Nothing was built or run.

## 2026-12-25 - Touch screen: a finger scrolls, and press and hold opens the menu

**Why.** A finger was a mouse with the button held down. A tap was a click, but moving over a list selected or dragged, and there was no way to the menu of the secondary button. Steps 1 and 2 of `docs/design/TOUCH.md` (#5812).

**What a finger does now.** A tap clicks and two taps are a double click. Sliding scrolls, and a flick glides on until it stops or is touched. A finger held for half a second gets a larger circle, and the menu opens when it is lifted; moved after that, it drags. On a tab or an edge of a window, a scroll bar or a slider it drags at once. The mouse arrow goes away at the first touch and comes back with the mouse or the touchpad. Programs do not have to change.

**How.** A new filter in input_server, `filters/touch`, holds a press back until it is clear what the finger does. It asks app_server what is under the finger. A view that wants a drag at once has the new flag `B_TOUCH_DRAGS`; Haiku's own controls have it, and so do the R5 programs and pages where something is drawn or dragged. A page follows the finger exactly through the new fields `be:wheel_pixel_delta_x` and `_y`, which `BScrollBar` reads. The gestures are after air/OS and Renku Mobile (MIT, `THIRD_PARTY_NOTICES.md`). The distances are in millimetres when the glass says how large it is.

**The right screen.** A finger on the built-in panel lands on the built-in panel, also when another monitor is the main screen, and does nothing while the panel is off. A touch screen on USB belongs to the screen of its size, or else to the main one. It works with a different scale for each screen.

**Faults repaired on the way.**

- The touch screen driver (`TabletProtocolHandler`) gave a tap click count 0, sent the press before the move, and wrote past an array with more than five tip switches in one report. The first seven writes past it did no harm, so this probably does not explain #2576.
- app_server told a window the place of the last move for a press, not that of the press itself (fix from RenkuOS).
- A report that came in while nobody waited for it was lost. When that was "lifted", the button stayed down. Touch screens, pens and the I2C touchpad keep them now. The mouse and keyboard handlers wait in the same way and were left alone; a mouse says in each report which buttons are down.
- `virtio_input` read a touch screen as nothing at all. It is a touch screen now, so all of this can be tested in QEMU.
- A page that hands the wheel to its scroll bar scrolled twice for each step (a missing `break` in `BScrollBar`). Settings pages, the strip of cards and Game controllers did their own wheel; they use the scroll bar now. One step on the Game controllers page is 60 units, as on the other pages, and no longer 40.
- A touch screen is no longer in the list on the Mouse page.

**Limits.** One finger. The other fingers, pinch, palms and the pen button are step 3 (#5813), the Settings page is step 4 (#5671). A program that knows only whole wheel steps, such as WebPositive, scrolls in steps. Text is selected with press and hold, then moving; there are no handles yet.

**Tested.** On the host, with sanitizers: `scripts/test-touch-hid.cpp` (the real parser and driver with made-up reports: five fingers in one, eight in two, a pen in between, more reports than are kept, a palm) and `scripts/test-touch-gestures.cpp` (every gesture against a clock, the messages of a touch, the choice of the screen). The driver test fails on a copy of the driver without the bounds, without the kept reports and with a second finger taking over. All changed files compile with the cross compiler, without warnings. In QEMU `scripts/touch-guest.sh` passes: tap, double tap, slide, flick, hold and drag, moving a window by its tab, press and hold with its menu, the Deskbar menu, a mouse after a finger, and the same at 125 %. The tap on Yes in the administrator prompt failed once in that run, because the script on the host read half a line (fixed); run alone it works. The first run showed the circle in the wrong colour: its pixels were not multiplied by their alpha. Not run: a real touch screen.

## 2026-12-25 - Scale: four more pictures are sharp

**Problem.** Above 100 % a few pictures were still enlarged ([#5960](https://github.com/r5-operating-system/r5os/issues/5960)): the cards of Patience, the icons of Settings pages in the search of the Deskbar menu, the picture of a game controller, and the icons in the window that ends the programs at shutdown.

**What changed.** They are drawn with the pixels of the screen. How each one works is in `docs/design/SCALING.md`, "The last pictures". The index of Settings pages has a new number, the scale its icons were made for, so it is written again after a change of scale. The registrar links `libr5icons.so` for the shutdown window. At 100 % the pictures are made as before.

**Limits.** Web pages in WebPositive are still enlarged. They are drawn inside the WebKit package, which R5 takes ready made. The pictures of the cards are 240 pixels wide, so a very large card is still enlarged.

**Tested.** In QEMU at 2560x1440 and 150 %: the cards of Patience are sharp and a click lands on the right card, the icons in the Deskbar menu's search are sharp, and so is the icon in the shutdown window while its colour changes. **Not seen:** a change of scale with Patience open, and the example of Game controllers.

## 2026-12-25 - Power: the choices under Wake work ([#5991](https://github.com/r5-operating-system/r5os/issues/5991), off by default like sleep itself)

**Problem.** The Power page has three check boxes under Wake: the lid, the keyboard, and the mouse or touchpad. The power service saved them, and the kernel never heard of them. The lid and a PS/2 keyboard always woke the computer from S0ix, and a mouse never did.

**What changed.**

- The power service gives the three choices with every sleep, in a new parameter of the private call `_kern_r5_sleep()`. The power button, the sleep button and the clock always wake the computer.
- S0ix: the kernel ignores what a source that is off reports. A key that is pressed then is not typed after the wake either. A mouse, touchpad or pointing stick on PS/2 now reports itself.
- S3: the lid, the keyboard and the mouse are prepared for the wake only when they may do it, and are told not to otherwise. A PS/2 keyboard or mouse was never prepared before.
- The page shows a check box only when the computer has that source and R5 can turn it off. `BPowerRoster::WakeSources()` says which (`docs/LIBR5.md`). So on a computer without any, the Wake box has only the kind of sleep and the password.
- In the driver interface of ACPI, `enable_wake_devices()` has one more parameter, and `get_wake_sources()` is new at the end.

**Limits.** USB, and touchpads and touch screens on I2C, do not wake the computer yet: the first needs the wake signals of PCI, and there is no driver support for a sleep of the second. From S3, some firmware lets the keyboard wake the computer without telling the system; R5 cannot turn that off and shows no line for it.

**Tested.** The host test (`scripts/test-sleep-order.sh`) passes, with new tests for what may wake the computer, which devices the IDs stand for, and what the power service gives the kernel. The changed files of the kernel, the ACPI and PS/2 bus managers, the lid driver, the power service, the Power Kit and the Power page compile for AMD64. In QEMU with `s3 true`: the power menu has Sleep, the computer sleeps and wakes in about a second, every device wakes without an error and the screen is locked; the Wake box has the password choice and no lines for the keyboard and mouse. On a computer that cannot sleep, the menu has no Sleep. **Not run:** the keyboard and mouse choices with `s0ix test`, and a real computer.

## 2026-12-25 - Appsolutely: a back button on an app's page

**Problem.** An app's page had no visible way back; only Escape went back. From a card under "More like this", Escape skipped the app in between and went to the page before both. Found by the owner on a laptop.

**What changed.**

- The app page has the back button of the category page, at the same place. It names where it goes: Discover, Categories, the category, Search, Installed, Updates, or the app before this one. It stays in sight when the page scrolls. Escape does the same.
- The store remembers every app opened from another app's page, with its tab, its large screenshot and how far it was scrolled. An app that is gone meanwhile is skipped.
- **Fix:** the category page, Search, Installed, Updates and the Versions of an app went back to the top, without the chosen row, whenever a package changed. Opening an app from HaikuPorts was enough, because its reviews change it. Those lists now keep the chosen row and their place. A new search, filter or sort order still starts at the top.
- An app that is opened from a list starts at About. The last app shown used to open at the tab it was left at.

**Tested.** In QEMU, in R5 light and R5 Modern dark: from a category, scrolled down, to an app, from there to an app under "More like this", and back twice with Escape. Each page was where it was left, with the row still chosen in the list. Installing from the page works. **Not tested:** the arrow after a change of theme with the page open, and hardware.

## 2026-12-25 - Labels are round again in every theme

**Problem.** Under the R5 and Classic looks the labels in Appsolutely were square: "Made for R5", "Editor's pick", the tags on the cards, the count on Updates and the small dots. My mistake of 21 Dec 2026: the rule that controls are square there was used for labels too, as it was for the tabs, which were put back the same day. The owner saw it on a laptop.

**What changed.** Tags, count badges and dots are round in every theme. That is in the shared code of libr5ui (`BActionCard`, `BChoiceCard`, `BToolButton`), so it counts for every program with these cards, and in Appsolutely's own labels. Buttons, fields, cards and pictures still follow the theme. The rule is in `docs/LIBR5.md`, "Following the controls".

**Tested.** Not seen on a screen yet. Under R5 Modern the labels were already drawn this way.

## 2026-12-25 - Scale: a smaller recommended step

**Why.** Display marked 175 % as "(recommended)" on a 14 inch screen of 1920x1080. The owner tried it and found it far too large: 125 % is more than enough.

**What changed.** The recommended step is the one nearest to 123 logical pixels per inch, and no longer to 96. It is still one rule for all screens. 1920x1080 on 13.3, 14 or 15.6 inch gets 125 %, on 17.3 and 24 inch 100 %. 27 inch gets 100 % with 2560x1440 and 125 % with 3840x2160. The table is in `docs/design/SCALING.md`, "The recommended step".

It is only the mark in the menu. Everyone still starts at 100 %, and a chosen scale does not change.

**Tested.** `scripts/test-r5-scale.cpp` on the host, with fifteen monitors. In QEMU (lead, 25 Dec 2026) it was built and Display opens; the mark itself was not checked there, because the screens of QEMU have another size.

## 2026-12-25 - Scale: the desktop is behind the administrator prompt again

**Problem.** With the desktop at 150 % the administrator prompt had a black background instead of the dimmed desktop. The syslog said "Login: administrator prompt: no picture of the screen (Invalid Argument)". The lead session found it in QEMU.

**Cause.** Sign in reads the desktop in strips, in the units of its own hidden desktop, which is at 100 %. `AppServer::R5ReadShownScreen()` took them as units of the person's desktop. 1920x1200 at 150 % has only 800 rows of units, so the strips below that were on no screen and the read failed.

**What changed.** The place that is asked for goes through the pixels: from the reader's units to its pixels, and from there to the main screen that is shown. It works for any two scales, both ways.

**The same mistake without scaling.** Sign in's hidden desktop can also have another resolution than the person's, or another main screen. Then the read failed too, or gave only a part of the desktop. Now the picture is always the whole main screen. By reading the code; it was not seen.

**Searched.** `AS_READ_BITMAP` from Sign in's hidden desktop is the only way to this read, and the prompt is its only user in R5. The cover, the question, the lock screen and Sign in's background take their size from the desktop they are on. The pointer guard sends no place. The fade is app_server's own.

**Tested.** `scripts/test-r5-scale.cpp` on the host: the strips of four screen sizes, at every step from 100 to 300 %, are together exactly the shown screen, also when it is right of another one. The changed files pass a syntax check with the cross compiler. Seen in QEMU with commit 95d67848f0a (lead, 25 Dec 2026), with two screens at 150 and 125 %, the main one on the left and on the right, and at 100 %. `scripts/qemu-admin-prompt.py` has a step at 125 % now and fails when the prompt has no picture; that script did not run.

## 2026-12-25 - Scale: the wallpaper is sharp on every screen

**Problem.** With two screens at different scales, the wallpaper on the second one was a little soft. On a screen whose size the scale does not divide, such as 2560x1440 at 150 %, it was soft on every screen, the main one too.

**Cause.** Two things. Tracker has one desktop window over all screens, and it is drawn in the pixels of the main screen; the compositor resampled that picture for the other screen. And Tracker gives the place of the picture in whole units: 2560x1440 at 150 % is 1707 by 960 units, so the picture became half a pixel too wide, and with Fill one unit too high.

**What changed.**

- app_server draws the wallpaper of a screen with another scale from the original picture, in the pixels of that screen.
- On every scaled screen it works out Fill, Fit, Stretch and Span in pixels. A picture made for the screen is shown 1:1. The installer's background does the same.
- The desktop window is on the main screen's own grid. With a scaled screen left of or above the main one it could be a pixel off, with the icons.
- Icons, drag and drop and replicants work as before, and so do Center and Tile. At 100 % on every screen nothing changes.

The options that were compared are in `docs/design/SCALING.md`, "The wallpaper on the other screens".

**Mistake.** The first version only solved the resampling. It was sharp at 1920x1080 and soft at 2560x1440 at 150 % (QEMU, by the lead session). The QEMU test could not see that either: the guest may not read the test screen's picture, `hey` sends `_RRC` without its specifiers so the pattern was never set, and the run ended with exit 0. It has a root job now, sends the picture with `let ... do load`, checks each step and ends with 1 when one had no effect.

**Limits.** The rest of a window that hangs over two scales is still resampled. The wallpaper of another screen is drawn on the CPU, once for each change; how long that takes was not measured. Two screens with the same scale can need one more buffer, the size of the second screen.

**Tested.** `scripts/test-r5-scale.cpp` on the host: a picture with the pixels of the screen is placed 1:1 for 2560x1440, 1920x1200, 1366x768, 3840x2160 and 2880x1800 at every step from 100 to 300 %. The changed files pass a syntax check with the cross compiler. In QEMU with commit 5798c1be8e2 (lead, 25 Dec 2026) `scripts/scaling-wallpaper-check.py` found every pixel right on a second screen of 1920x1080 and of 2560x1440, at 100, 150 and 125 % and back. Span was compared by eye with the picture on the Wallpaper page.

## 2026-12-25 - Documents: how a program deals with a larger desktop (phase 5 of scaling)

**What changed.** The R5Book says what a program counts in units and what in pixels, and that it should not multiply its sizes by the scale. The page on Vulkan gave the size of the view as the size in pixels, which is only right at 100 %; it now says to take `currentExtent`. `docs/LOOK.md` says how a decorator and a control look count their lengths. `docs/design/SCALING.md` has the list of checks that are still open.

**Tested.** Documents only. Each line was compared with the code. The checks at every scale and with two screens were not done yet.

## 2026-12-25 - Display: the page fits in the smallest Settings window

**Problem.** In the smallest Settings window (910 by 560) the Display page was a little wider than its room. The right edge of the boxes and the end of "Every screen follows the same workspace." were cut off beside the scroll bar (QEMU, by the lead session).

**Cause.** That line in the Workspaces box could not wrap, so the box was never narrower than the whole line. Worked out from the font, the two boxes needed 676 and there was room for 659.

**What changed.** The line wraps, like the hint under Scale on the same page. In a wider window the Workspaces box is narrower than before for the same reason.

**Also seen in QEMU** (25 Dec 2026, by the lead session): in an open Tracker window the folder icon in the list was sharp after a change from 100 to 200 %. The size of the folder icon in the menu bar, which was fixed on the same day, was not looked at on its own.

**Tested.** A syntax check with the cross compiler, and the widths worked out from the font. Seen in QEMU by the lead: the page fits.

## 2026-12-25 - Settings, Display: choose a screen without the lock

**Problem.** Found by the lead session in QEMU with two screens. While the page was locked, a click on the second screen asked for an administrator, so a standard account could not reach the scale of that screen, which is a personal choice. With the lock open, Revert became active after a click on another screen, although nothing had changed.

**Cause.** The window grayed the whole picture of the screens. And `BScreenArrangement` reported every click as a move of zero units; Display then wrote the places to the radeon_hd settings again and called the page changed. main did the same.

**What changed.** A screen can be chosen while the lock is closed. A screen that is dragged then goes back, and the administrator prompt opens. A click that moves less than 3 units is no drag, in every program with a `BScreenArrangement`. When a resolution was chosen but not applied and another screen is clicked, Revert goes off again.

**Tested.** A syntax check with the cross compiler. Not built or started yet.

## 2026-12-25 - Settings: Scale can differ for each screen (phase 4 of scaling)

**Problem.** With more than one screen, Scale was the same for all of them. A small sharp screen beside a large one was then either too small or too large.

**What changed** (`docs/design/SCALING.md`, "Phase 4 as built").

- Scale on Display is the scale of the selected screen, with the steps that screen has room for. Each tile shows its own. Revert puts back every screen, Defaults forgets the choice of every screen.
- A window has the scale of the screen with most of it. While it is dragged it keeps its scale, and it changes when the button is released. It then gets `B_SCREEN_CHANGED`.
- The part of a window that hangs over a screen with another scale is resized by the compositor, with the shadow, glass and corners of that screen.
- The pointer comes in on the next screen at the height where a window would, and has its own size on each screen.
- The places of the screens stay stored in pixels. The first design had them in units, but the file belongs to the computer and the scale to the person.
- When another screen became the main one, Revert put back the mode of the wrong screen, because the screen numbers had changed. It follows the monitor now.
- The recommended scale by itself (V8) is prepared as one switch, `kR5ScaleUseRecommended`, and is off.

**Mistake found by the test.** The first version of `r5_scale_edge_offset()` lined up both the tops and the bottoms of two screens. When the higher screen in pixels is the lower one in units, the order of the two turns around: a screen moved down would have jumped up, and its place was not the same after a change to pixels. Only the tops line up then.

**Limits.** The wallpaper on a screen with another scale than the main one is resampled (solved on the same day, see "the wallpaper is sharp on every screen"). A `BDirectWindow` uses its own memory on every screen as soon as one is scaled.

**Tested.** `scripts/test-r5-scale.cpp` on the host with ASan and UBSan: the second screen at every place around the first, and the pointer over the edge and back, for all 49 pairs of steps. The changed files, and the files of app_server that include the changed headers, pass a syntax check with the cross compiler. The shaders were compiled. Seen in QEMU with two screens by the lead (24 and 25 Dec 2026): a window over the edge, menus, dragging, another main screen, Revert, Defaults, the lock screen, log out and a restart. Not tried: snap and the shadow at the edge between two scales, app_server restarting while scaled, and two real screens.

## 2026-12-25 - Power: Sleep in the Deskbar menu, a reason when it is refused, and the password after sleep (off by default)

**Problem.** Sleep by itself (round 5) had no place in the Deskbar menu. Only the syslog said why the computer stayed awake. After a wake the desktop was open to whoever was there. A copy stopped counting when its owner locked the screen. After a wake that failed, only the command `r5sleep --allow` turned sleep on again.

**What changed** (the owner's choices of 25 Dec 2026).

- The Deskbar menu has "Sleep" under Restart when the computer can sleep. Everyone may use it.
- When the computer stays awake although it should have slept, a notification says why, in the person's language. After a time without use it waits until somebody uses the computer again, so a night of refusals gives one notification.
- "Require password after sleep" on the Power page, on by default. The lock screen comes before the sleep.
- A program that keeps the computer awake now counts behind the lock and for people who are not on screen. A program that keeps the display on still counts only for the person on screen.
- After a wake that failed the Power page says so, with "Turn on again" behind the lock, and each person gets a notification after signing in.
- `BPowerRoster::WakeFailed()`, and two new changes for `StartWatching()` (`docs/LIBR5.md`).
- **Fix:** a program that watched the power service heard nothing any more after that service was started again.
- **Fix, also without sleep:** a tooltip of the Deskbar menu panel could appear after the panel had closed, and stayed until the mouse moved, also through a sleep. The mouse had rested on the button when its pop-up menu opened. The panel handles no messages while that menu is open, so the request for the tip was carried out after the choice. The panel now shows no tip while it closes, or when the pointer is no longer on that button, and a click takes away a tip that is there.
- The tooltip of the power button in the Deskbar menu panel is "Power" (before: "Shut down…"), because the button opens a menu.
- Clearer texts on the Power page, chosen by the owner: the three profiles, the check boxes for the keyboard, the mouse and the external display, the kind of sleep ("Sleep type: S3 (suspend to RAM)"), and the line for a processor whose speed R5 cannot change.
- "Stay awake when an external display is connected" (before: "Keep working with an external display") is hidden on a computer without a lid, like "When the lid is closed".

**Choosing it.** As in round 5: `automatic true` in the settings file of the sleep. Without it only the line and the notification after a failed wake can appear.

**Limits.** When a device stops the sleep at the last moment, the screen is already locked. When Login does not lock within 2 seconds, the computer sleeps without the lock and locks after the wake. `r5sleep` locks, too.

**Tested.** The host test (`scripts/test-sleep-order.sh`) passes with the address, undefined and thread sanitizers, with new tests for when the notification comes and for the kernel's reasons. The changed files of the power service, the Power Kit, the Power page and Deskbar compile for AMD64. In QEMU (lead, 25 Dec 2026, commit 86d1ab892d1): Sleep in the menu, the lock before the sleep, the notification for a refusal, one notification after a failed wake, the click to the Power page, and "Turn on again" work. That run also found some faults: "Sleep is off: the last wake failed." was cut short, the notifications had Deskbar's icon and a fixed time of 5 seconds, the tooltip above, and the external display check box without a lid. The notifications now have the battery and stay for the time chosen in Notifications. Seen working in QEMU with commit 9d4332f1aea (lead, 25 Dec 2026): the new texts, the "Power" tooltip, the battery icon, no tooltip left after Sleep, and the whole line about the failed wake. That run found one new fault: with the shorter texts the Performance box had lost its bottom line. The explanation of the profile got room for two lines of 17 pixels, while a `BTextView` makes them 18 high, so the content of the box was 2 pixels too high and covered the line. The room is now measured with the text view itself, for all three explanations in the language in use. Seen working in QEMU with commit 6d1d1d39980, in English at font size 12, with one and with two lines. Not run: the other two profiles (the processor of QEMU has no speed to change) and a real computer. What to click is in `docs/POWER.md`, "What to click in QEMU".

## 2026-12-25 - Power: sleep after a time without use, with the lid and the power button (round 5, off by default)

**Problem.** R5 could only sleep when an administrator started `r5sleep`. The Power page has settings for the time, the lid and the power button, and the power service saved them without using them for a sleep.

**What changed.**

- The power service puts the computer to sleep after the time on the Power page, when the lid closes, and with the power button or a sleep button. What it decides is in one file without system calls (`sleep_decision.h`), so the host test can play a whole day.
- Sound that plays, a copy in Tracker and the installation of software keep the computer awake, and so does every program that asks for it with `BPowerHold`. The lid and the buttons work anyway.
- Sound counts a second or two after it starts, and until a minute after it stops. (In the first version, in build b52, a sound of 8 seconds never counted and the minute did not exist: the thread that looks lived only as long as the mixer ran, and first waited 10 seconds.)
- Somebody who touches the computer in the 5 seconds before a sleep stops it, unless the sleep was asked for.
- A computer that wakes with its lid closed, for example in a bag, sleeps again after 30 seconds.
- **Fix, also without sleep:** the first time that the lid closed after a start did nothing. The ACPI lid driver said "closed" until the first message of the firmware. It now asks at the start.
- **Fix, also without sleep:** the lid was closed on an external display, that display was pulled out, and the built-in display stayed on under the closed lid. The lid now does what the Power page says at that moment. When a display is connected again, the picture comes back.
- **Fix:** the power service read its settings before it knew whether the computer can sleep, so the defaults for a computer that can were never used.

**Choosing it.** The line `automatic true` in the settings file of the sleep, next to `s3 true` or `s0ix true`, and a restart. Without it nothing changes except the two lid fixes.

**Limits.** The choices under Wake on the Power page do not reach the kernel yet. Why a sleep was refused is only in the syslog. The Deskbar has no Sleep item.

**Tested.** The host test (`scripts/test-sleep-order.sh`) passes with the address, undefined and thread sanitizers: the time, holds, the plug, the lid with and without an external display, a display that is pulled out and connected again, a lid that closes while a sleep is prepared, a wake in a bag, a refusal, and a change of mind. Every changed file compiles for AMD64. It also has the sound of the test in QEMU, with the real times of the mixer. **In QEMU** (25 Dec 2026, by the lead session, build b53 with #5989 and #5992, S3 and S0ix): all four boots of `scripts/sleep-auto-guest.sh` pass. The computer went to sleep by itself 305 and 306 seconds after the hold of an 8 second sound ended, sound and a program with a hold kept it awake, the power button put it to sleep, and without `automatic true` nothing happened. Nine runs of `scripts/sleep-root.sh` on the same build pass too. **Not tried:** a real lid, a file copy or an installation that holds a sleep back, and any real computer.

## 2026-12-25 - Power: a program that starts or ends no longer keeps the computer awake

**Problem.** One sleep of the test with build b52 (S0ix, four processors, round 10 of 10) stopped at "programs" after 20 seconds. Two threads still ran, a shell and a `cat` it had just started. Both waited for a semaphore, in a way that nothing ends. As soon as the programs ran again, both went on.

**Cause, from reading the code.** The kernel tells the registrar about every program that starts or ends, and shares a lock with it for that. The registrar had been stopped while it held that lock. The sleep knows that case and lets the registrar go on for a moment, but only looked at it when all other programs stood still. Here a program itself waited for the lock, so that moment never came. This has been there since the first round of sleep.

**Not proven.** The log has only the numbers of the semaphores. Of all the places in the kernel where a shell or `cat` can wait like this, two fit: this lock, and the end of another thread. That the shell waited for the end of a child is likely, but the log has no line about that child, and the reason is not known.

**What changed.**

- When a thread still runs after five passes (about 50 ms), the sleep looks whether the registrar has the lock, and lets it go on.
- "still runs" names the semaphore, its team and who took it last. When a thread waits for the end of another one, that one gets a line too. A last line says whether the lock of the messages is taken.

**Tested.** The changed file compiles. **Tested in QEMU** (25 Dec 2026, build b53 with #5989, #5990 and #5992, by the lead session): nine runs of the sleep test pass, four with S3 and five with S0ix, with one and four processors, on BIOS and UEFI. In none of them a thread kept running. In one S3 run the registrar had the lock and was let go, and that sleep went on; the log does not say whether it was the old case or the new one. The fault came once in about twenty runs before, so this does not prove that it is gone. **Not tested:** a computer. The host tests do not run this file.

## 2026-12-25 - HD Audio: a reset no longer leaves the sound card silent in QEMU

**Problem.** In one run of the sleep test (S3, four processors, build with #5987) the sound card did not answer after any wake: "hda: codec 0: 11 settings after the sleep: Operation timed out", seven times, until the end of the session.

**What the code shows.** The driver reset the controller without clearing the report of an answer that was not handled yet. QEMU 10.2.1 counts the answers until that report is cleared (`rirb_count` in `hw/audio/intel-hda.c`). A reset clears the report but not the count, so the controller waits for ever for something that cannot come, and reads no command any more. S3 and the next resets do not change that. This fits the log: the first command of every wake got no answer.

**Not known:** why a report was still open at the first sleep of that run. The driver did not log a command without an answer, so the log does not show it.

**What changed.**

- Before every reset the driver stops both rings and then clears their reports (`r5_hda_commands.h`), as Linux does.
- An answer that comes after its time limit is thrown away before the next command. It would have counted as the answer to that one.
- A command without an answer gives a line in the syslog with the state of both rings, at most four after each reset. It shows whether the controller stands still or its interrupt did not come.
- The line "the sound runs again after the sleep" now always comes after the wake. A buffer that was ready while the driver was stopping the sound wrote it too early, and the sleep test then missed it (twice in the runs of build b52). The streams had started again after those wakes.
- `fs_unmount()` says which volume is still in use, whether it is about its root folder, and how many references there are.
- The sleep test tries an unmount again for 10 seconds. In one run the outer archive was busy right after the inner one was unmounted. A call of `fs_stat_dev()` holds the root folder of a volume until its file system answers, and Tracker makes that call for every volume when one is unmounted. The log does not show who it was. A reference that a sleep leaves behind would stay, and still fails the test.

**Tested.** The changed files compile. `scripts/test-sleep-order.sh` has a played controller with the count of QEMU: without the change it is silent after a reset, with it it answers. **Tested in QEMU** (25 Dec 2026, build b53 with #5989, #5990 and #5992, by the lead session): nine runs of the sleep test pass, four with S3 and five with S0ix, with one and four processors, on BIOS and UEFI. No command to the sound card stayed without an answer, and no volume was busy. The fault came in one of seven S3 runs before, so this does not prove that it is gone. **Not tested:** a computer.

## 2026-12-25 - ext2, ext3 and ext4: long symlinks work, and a damaged disk no longer stops the computer

**Problem.** A review of the ext2 code found faults that are older than the changes below. All of it is Haiku code.

- A symlink with a target of 60 characters or more stopped the system in a panic, on a healthy disk. Its target needs a file cache, and that needs a node the kernel knows already.
- The same panic came when making a file, folder or symlink failed late, for example on a full disk.
- A new file could get the extended attributes and access list of a removed file. Only the first part of its place on the disk was written.
- A damaged list of blocks (extents) could cause a panic, reading behind a block, or a loop that never ended. Damaged block numbers did the same when a file was read or removed.
- A symlink of exactly 60 characters was read as if its target was in the node.

The tests for these showed more:

- A file that starts with a hole and has more than seven pieces: its first piece read as zeros.
- The first new file in an unused group could make the count of unused nodes wrap around. The count of free ones went down even when marking the node had failed. The end of a new node bitmap was not filled in.
- Removing something from a group that the disk calls unused was a panic.
- A hole of 2^32 blocks had length 0 in the file map, which then never got past it.
- When a file could not be published, its memory was lost. `create()` kept a reference to the file after a late error.

An independent review of this change found more, also from before it:

- Looking for a name did not lock the folder. Another program could find a file that was just being made. Then making it failed with "Invalid argument" on a healthy disk, or the name stayed known after a failure and could later open another file.
- With checksums for block groups (`uninit_bg`), using one file while another was removed could give "Bad data" on a healthy disk.
- A file with one bad piece could not be read just before that piece either.
- Opening a folder whose first block cannot be found gave no error, and reading it used a random block number.
- Removing a file left its block of extended attributes in use, or did not lower the count when files share one.

A second review found these:

- A thread that had looked up a file could still have its number after the file was removed. When a new file got that number, the thread could open it half made. Making the file then failed, and the thread kept a file that is not on the disk and could write over it.
- The checksums of the block groups were only checked with `uninit_bg`, and not with `metadata_csum`, which `mke2fs` turns on for ext4 today.
- Looking for a file that was just being removed could give "Device/File/Resource busy".
- Giving the volume a name while something was written could stop both for good.

A test in QEMU found one more. The driver wrote only the bytes of a file, and what the disk held before stayed behind them in the last block. After a symlink of 60 characters or more, `e2fsck` said "Symlink is invalid" and wanted to remove it. `e2fsck` does not mind it for an ordinary file, but there the old data of another file could be read on another system. The host tests missed it, because `mke2fs` had made all free blocks zero. A comment in them even said that the kernel clears that part, which was wrong.

A third review looked at the way a new file is published, and found these:

- A thread with the number of a removed file could open the new file before it had a file cache, and reading it was then a panic. When the cache could not be made, that stayed so.
- In the same way it could look for ".." in a new folder that was still empty. The entry cache then kept that there is none, and paths through that folder failed.
- When the bitmap of a damaged volume says that the number of a file is free, a new file got it and overwrote the old one. This is older than the change.
- Opening a folder with `O_NOCACHE` was a panic, on a healthy disk. This is older as well.

A review after that found three more:

- The driver could take the target of a short symlink for block numbers and damage the volume, when a program tried to cut the link itself. This is older. [#5988](https://github.com/r5-operating-system/r5os/pull/5988) refuses that for every file system; the driver now refuses it too.
- When making a file failed while somebody still had its number, the next file got the number after it. The first one then no longer counted as never used, but the disk could still have old contents there. Later the driver could refuse to make files on that healthy volume. The node is cleared on the disk now.
- A group can be marked as having no used nodes while its count of unused nodes is 0. Linux then ignores the count. The driver did not, and could refuse to make a file there.

**What changed.** `Inode`, `ExtentStream`, `BlockAllocator` and a new copy of `InodeAllocator.cpp` in `distro/rest/.../ext2/`, and `kernel_interface.cpp` in `distro/kernel/`. A new node is published first, and marked as removed when its transaction is aborted. The first write of a new node clears all of it. The header, depth and checksum of every block of extents are checked before its entries are used, and block numbers before they are read or freed. What is wrong gives "Bad data". Lookup and reading a folder lock it for reading, and only lookup fills the entry cache. The checksum of a block group is checked when it comes from the disk. A new node is published before anything of it is written. When its transaction is aborted, whoever still has it cannot change the disk with it, and its number is not used again until it is closed. The node is locked before it is published, until the transaction is over, and opening it waits for that. The target of a long symlink is written and read through the block cache, as folders are, so a symlink has no file cache any more. A target that does not fit in one block is "File name too long", as on Linux. A number whose node still has links is refused: folders in that group get no new files until `e2fsck` has repaired the volume. A new name for the volume takes the journal before the lock of the volume. `docs/KERNEL.md` describes the rules.

**Tested.** On the host with AddressSanitizer and UBSan: all 732 cases of the group `ext2` pass, and all 186 checks of the group `bfs`. Of the first 97 new cases, 94 fail with the drivers from before this change; the other three are an index that leads outside the volume, which was caught already. 24 parts of the change were taken back one at a time. For 23 of them a case fails; the other is the check of the end of a range that is freed, where a second check catches the same damage. `free-far` first tested nothing, because its volume was mounted read-only; the test now reports that.

For what the review found there are 15 more cases, and three tests with several threads (`r5lookup`, `r5names`, `r5group` in `scripts/quality/ext2-sync.cpp`). One thread makes a file, folder or symlink, which succeeds or is made to fail at a chosen call, while others look for it, list the folder and read it. The entry cache is a copy in the test, because fs_shell has none. The tests with threads fail with the change as it was before the review, and so do 12 of the 15 cases; the other three open a folder with a bad first block, where reading it gave an error before. Eight parts of the locking and the checksum were taken back one at a time, and each time a test fails.

For the second review: `r5number` and `r5label` in the same file, and the case `group-checksum`. They run on volumes with and without `metadata_csum`, and with descriptors of 32 and 64 bytes. All cases also run on two more volumes made by `mke2fs`: one with blocks of 2 KB and everything `mke2fs` turns on by itself, `orphan_file` included, and one with `metadata_csum` and descriptors of 32 bytes. Seven parts of this were taken back one at a time, and each time a test fails.

The changed files compile with the cross compiler.

For the last block: the free blocks of the test volumes hold a pattern now, and after every case the end of the last block of every file and long symlink is read from the disk. The case `last-block` writes small, longer and large files, and whole pages as the page writer does. Without the fix, the cases `symlinks` and `last-block` fail on all eight volumes, with the same words of `e2fsck` as in QEMU. The fix has two parts, for pages and for writes without the file cache. Without either of them a case fails.

For the last review: links on all eight volumes, one with a target that is the number of a block in use, are cut, written and resized, through the VFS and directly in the driver. Every call has to fail, the block has to stay in use and the links have to stay whole. `r5never` makes a file fail on a table that was never cleared while somebody has its number. A new case has a group with the mark and the count 0. The checks in `ext2_open()`, `Inode::Create()` and `Inode::Resize()`, the clearing and the mark were taken back, and each time a test fails. The check in `Resize()` only shows without the one in `ext2_open()`. `write()` already failed before this, because a symlink has no file cache.

For the third review: `r5number` also lets the other thread go on right after the vnode is published, reads the new file, and looks for ".." in a new folder. There are four new cases in the group `ext2`. Nine parts of this were taken back one at a time, and each time a test fails. Without the wait and the check for a file cache, the test program stops at the same place as the kernel would.

**Tested in QEMU** (25 Dec 2026, by the lead session), before the fix of the last block: all 75 checks of `scripts/ext2-rename-guest.sh` pass on ext4 with blocks of 4, 2 and 1 KB and on ext3, but `e2fsck` was not clean afterwards. A volume of 24 MB was filled until it refused more files, folders and symlinks: nothing was half made, and `e2fsck` was clean. After all fixes, with the symlink checks of the VFS: the same 75 checks pass and `e2fsck` is clean on all four volumes and on the full one. A link of 1023 characters is followed; 1024 and 4023 give "File name too long". **Not tested:** a real disk, and attributes that are read while the file is being made.

**Not changed.** Linux can ask for more than 32 extra bytes in a node (`s_want_extra_isize`); the driver only knows 32. The panics of the journal, when the disk refuses the log, are still there. A damaged file that points to a bitmap, a table of nodes, the descriptors or the log is not refused, because only the limits of the volume are checked. The driver writes no revoke records in the log, so after a power failure the replay can put an old block, now also that of a long symlink, over a newer file ([#5872](https://github.com/r5-operating-system/r5os/issues/5872)). It does not use `orphan_file`: an empty one is left alone, and a volume that Linux did not unmount cleanly can only be mounted read-only.

## 2026-12-25 - Nobody can change a symlink by writing to it

**Problem.** The VFS did not stop a program that tried to cut or write a symlink itself, and the permissions of a link do not protect it. All of it is Haiku code. A review of the ext2 fixes found it.

- **ext2, ext3 and ext4** keep a target of up to 59 characters in the node, where a file has its block numbers. The driver could take the text for block numbers and damage the volume. The driver itself is repaired in [#5971](https://github.com/r5-operating-system/r5os/pull/5971).
- **BFS** could lose or change the target of a long link. A short one is in the inode as well, but its text can never be a valid block run, so the link and the volume stayed whole.
- `ramfs` could make the target shorter. NTFS refused all of this already. FAT and exFAT have no symlinks in R5.

**What changed.** The VFS refuses `O_TRUNC`, `write()`, `writev()` and a new size for a symlink with "Invalid argument", for every file system. `mmap()` refuses a shared mapping of a symlink that is open for writing. `preallocate()` refused it already. The VFS of fs_shell does the same. BFS checks `O_TRUNC` itself too, in `bfs_open()` and `Inode::Create()`, and `Inode::SetFileSize()` refuses a link that has its target in the inode. The attributes of a link can still be written and cut.

**Tested.** New in the group `bfs` of `scripts/quality/host-tests.py`: links with targets of 5, 135, 136, 137, 143, 144 and 1000 characters. Each is opened with `O_TRUNC`, written and given a new size, through the VFS and directly in BFS. Every call has to fail, the target has to stay the same, and `checkfs` has to find nothing. An attribute of the link is written and cut. Without all of the checks for `O_TRUNC` five of the seven links fail: the calls succeed, and the target of the two long ones is gone. The three checks in BFS were also taken back one at a time, and each time a link fails. All 163 checks of the group `bfs` and all 410 cases of the group `ext2` pass. The checks for `write()` and a new size in the VFS are not proven by this, because BFS refuses those itself. The kernel's `vfs.cpp` and `vm.cpp` and all of BFS compile with the cross compiler. In QEMU (25 Dec 2026, by the lead session) a program in R5 tried `O_TRUNC`, `write()`, `writev()`, `ftruncate()` and a shared `mmap()` on symlinks with targets of 3 to 1000 characters, nine lengths, on BFS and on ext4. Every call was refused and every target stayed whole. On BFS the link still took an attribute. The tests for writing, cutting and attributes on NTFS, FAT, ext4 and BFS passed too, and 48 more rounds on BFS in three guests. **Not tested:** ramfs. The tests for ext2 are in #5971.

## 2026-12-25 - Power: suspend to idle (S0ix), the first part (round 3, off by default)

**Problem.** Newer laptops have no S3. They sleep while they stay on (S0ix, "Modern Standby"): everything rests, and the firmware is told so. R5 could not do that.

**What changed.**

- The generic path (`r5_s2idle.cpp`), based on air/OS's `arch_s2idle.cpp`. The programs, disks and devices stop as for S3. Then every processor rests in its deepest idle state without a timer, until something wakes it. This uses the idle loop, `x86_acpi_cstates`, `x86_cstates` and the scheduler that were there.
- The firmware calls of Intel and Microsoft (`_DSM` of the LPS0 device), in the order that Linux 7.3 used on a computer with an Intel processor.
- The power button, the sleep button, opening the lid, a key on a PS/2 keyboard and the clock wake the computer. Anything else, such as a message about the battery, lets it sleep on.
- After every wake the syslog says how long it rested, what woke it, and how often something else came by.
- **Fix for S3:** preparing the lid and the buttons for the wake turned off their events for as long as the computer runs, when the firmware has a method for them. After the first sleep a lid or button could then have been silent. Found by reading ACPICA; it does not show in QEMU.

**Choosing it.** The line `s0ix true` in the settings file of the sleep, next to `s3 true`. Without it nothing changes. The firmware has to offer S0ix, and the processor has to be from Intel.

**Limits.** The AMD part, the low power states of PCI devices and disks, and the counters that show whether the deepest state was reached are not built. A USB keyboard does not wake the computer yet. `system_time()` goes on during S0ix, unlike in S3. A computer whose graphics card or another device cannot sleep still stays awake and says why.

**Tested.** The changed files compile. `scripts/test-sleep-order.sh` tests which state is chosen, the order of the firmware calls against the Linux recording, and the line in the syslog. The made-up firmware device for QEMU was built with `iasl` and tried in `acpiexec`. In QEMU (25 Dec 2026, `STAB_SLEEP_SETTINGS="s0ix test"`): 1 processor, 4 processors, and 4 processors with UEFI, 17 sleeps each. The power button, a key and the clock woke the computer; a mouse movement and a new PCI device did not. The firmware got its calls in the right order every time, and disks, network, USB and sound worked after each wake. S3 with 1 and 4 processors and with UEFI passed too. Two faults showed up once. With S0ix and 4 processors a mounted archive could not be unmounted at the end; two more runs did not show it. In an extra S3 run the sound card did not answer after any wake; that code was in R5 before this change. The cause of both is not known yet. **Not tested:** a real computer, a lid, and whether a processor reaches its deepest state.

## 2026-12-24 - Tools: the Linux stick records what sleep needs on real computers

- **Problem:** S0ix, its AMD and Intel parts and the graphics chip need a Linux reference before they are written (`docs/HARDWARE-BRINGUP.md`). The recordings of 14 Dec have no registers of the graphics chip and the power controller, not the firmware methods that run, and for the AMD laptop no kernel log after the first "suspend entry".
- **What changed:** `scripts/hw-trace/capture-laptop.sh`, with the other tools of [#5470](https://github.com/r5-operating-system/r5os/pull/5470), which was not merged. New: a step that loads the graphics driver and the power controller's driver under mmiotrace and records start, display off and on, S0ix, S3 where there is one, and S0ix with a monitor, one file per phase; probes on every firmware method, `_DSM` call, ACPI port, SMN register, PCI write and MSR write during a sleep; sleeps woken by a key, with the charger out and in, without the deepest idle state, and of ten minutes on the battery; idle state counters, the whole PCI configuration space, GPIO, clocks and battery before and after each sleep. The list and the reason for each line: `docs/design/SLEEP-LINUX-CAPTURE.md`.
- **Folding, for `docs/design/TOUCH.md`:** the same start now records what a convertible does when it is folded: the tablet switch, the lid, the keyboard, the touchpad, the touch screen, what the firmware of HP says, and the sensors, in ten named positions; then the registers of the sensor hub from its start through one fold. The steps for a person come first, each with a line that says what to do and a countdown. About 35 minutes on the AMD laptop, 21 of them with a person; not timed yet.
- **Privacy:** the serial number in the PCI configuration space, often made from a network address, is not written. Lines about the CS35L41 amplifier are dropped before the first save (clean room). Of the keys pressed while folding only the letter A, which the step asks for, keeps its number.
- **Tested:** `bash -n`; the recording and the countdown with pipes instead of input devices; the PCI part of `laptop-tools.py` on made-up data. The function names and arguments of the probes were compared with the source of Linux 7.3.6, and the kernel options with the configuration of Arch. In QEMU (25 Dec 2026) a stick image with these scripts starts Linux 7.3.6, and `laptop.sh only inventory` runs to the end and saves its files on the stick. Every probe was set, for the AMD laptop and, with a changed `/proc/cpuinfo`, for the Intel one. No other step has run, and none on a computer.

## 2026-12-25 - Symlinks with a very long target give an error

**Problem.** A path in R5 has at most 1023 characters. Linux allows a symlink of 4095, so a healthy disk can hold one that does not fit. To follow it, the VFS reads the target into a buffer of 1024 bytes. BFS, ext2 and most others then return the length of the whole target, and the VFS did not end the string: it went on reading behind the buffer. XFS returns the length it copied, and there the path was cut off, which can be the name of another file. All of it is Haiku code. A review of the ext2 fixes found it.

`readlink()` on an open symlink, as `BSymLink::ReadLink()` does, did not limit the size to the buffer of the kernel. With a larger buffer in the program, a long target was written behind it.

An independent review of the first version found more. NTFS could say that it had read a target when it had not, so an old path was followed. NTFS and UFS2 end a target that they cut, and UFS2 does not return a length, so the VFS could still follow a part of a path. The program that loads libraries (`runtime_loader`) used the length of the whole target in a buffer of 1024 bytes, so a library that is a symlink with a longer target made it write behind that buffer. `BEntry` had the same fault, and so had `ls`, `cp` and the FUSE program of fs_shell.

**What changed.** `read_link_target()` in the VFS reads the target for both places that follow a symlink. One of 1024 characters or more is `B_NAME_TOO_LONG`, also when the file system ended the string. For that every file system has to return the length: UFS2 does now, and it also reads a target that is not in the node. The driver of NTFS returns the errors of its own functions, and no longer `errno`, which they do not always set. `runtime_loader`, `BEntry` and fs_shell refuse a target that does not fit. `_user_read_link()` limits the size with and without a path. What `readlink()` returns has not changed: the whole length, also when less was copied. That can mislead a program, see [#5981](https://github.com/r5-operating-system/r5os/issues/5981). On a FUSE file system a long target can still lead to another file ([#5985](https://github.com/r5-operating-system/r5os/issues/5985)).

**Tested.** The new case `link-long` of the group `ext2` in `scripts/quality/host-tests.py` runs the fs_shell code with targets of 1023, 1024 and 4023 characters. Without the fix AddressSanitizer reports a read behind the buffer. `ntfs_links.py` does the same on NTFS, with symlinks as Interix makes them, and also with `ls` and `cp` and with a file that only seems to be a link. The rule of the VFS, the error of NTFS, `ls` and `cp` were taken back one at a time, and each time it fails. All 410 cases of the group `ext2` and all 156 checks of the group `bfs` pass. The changed files for R5 compile with the cross compiler. In QEMU (25 Dec 2026, one image together with #5971) R5 starts and Tracker works. On an ext4 volume `cat` follows a link of 1023 characters. Links of 1024 and 4023 characters give "File name too long", also when the shell runs one. **Not tested:** NTFS in QEMU, a library that is a link with a long target, the error of `BEntry`, the changes in UFS2 and `_user_read_link()`, and the FUSE program of fs_shell, which has not been compiled either.

## 2026-12-25 - Power: sleep with a mounted network share or archive (round 2, off by default)

**Problem.** The computer stayed awake while a network share or an archive was mounted ([#5939](https://github.com/r5-operating-system/r5os/issues/5939)). Their file system is a program. When it stopped together with the others, a program that read from it could not be stopped.

**What changed.** The programs of these file systems stop last, when nobody waits for an answer from them. The newest stops first, because an archive can be on a network share. `userlandfs` registers each of them with `r5_register_sleep_file_server()`. The network share connection needed no change: `smbfs` already connects again when the server ended the session, and gives an error when it cannot.

The computer now also stays awake when the virtual memory is on a USB disk, and says so. Until now that was not checked ([#5941](https://github.com/r5-operating-system/r5os/issues/5941)): when such a disk did not come back, the programs whose memory was there stopped. Sleep with R5 itself on a USB disk is still open in that ticket.

**Limits.** Sleep is still off by default. When a server on the network does not answer within 20 seconds, the computer stays awake and names the program.

When programs do not stop within 20 seconds, the syslog now names each thread that still runs, the command line of its program, and what it waits for.

**Tested.** The changed files compile. The sleep test (`scripts/sleep-root.sh`) reads from an archive inside another archive during its ten rounds. **Lead's QEMU runs (builds b45 and b46, one and four processors, UEFI, and SeaBIOS with `acpi_nvs true`, ten rounds each):** the computer slept with both archives mounted, and they were read again after every wake. In one round of b45 with four processors the computer stayed awake, because "the thread dd (4715) did not stop" in 20 seconds. It is one of the programs that keep the disks busy. It did not come back in the 40 rounds of b46. The cause is not known; the new lines in the syslog are for that. Build b48 ran the same 40 rounds, and every program stopped in time. **Not tested:** those new lines, because nothing made them appear. A network share needs a server and was not tried.

## 2026-12-25 - Power: sleep with Wi-Fi cards (round 2, off by default)

**Problem.** Every Wi-Fi card kept the computer awake ([#5942](https://github.com/r5-operating-system/r5os/issues/5942)): after a sleep its firmware is gone and the network has to be joined again.

**What changed.**

- The sleep hook of the FreeBSD layer now does Wi-Fi cards on PCI, too. The interface goes down, and the hook waits until the stack has left the network and stopped the card. After the wake it goes up again, which loads the firmware. The network is then joined as after any lost connection.
- `mt7922wifi` has a suspend and a resume method. It uses the memory of its rings again, so the wake allocates nothing for them.
- The OpenBSD drivers (`iwm`, `iwx`, `wpi`) have no such methods and do not need them. What they did beside starting the card, turning off "PCI retry timeout", is in the layer.
- A radio that was switched off during the sleep is not counted as a failed wake.
- The interrupt handler of a network card is not called from the end of its suspend to the start of its resume, Wi-Fi or wired. Its line can be shared, and another device on it may wake while this card has no power, or its memory is still off. In `mt7922wifi` the handler is removed for the whole sleep and set up again last, as at its start, because a read before the registers belong to the driver does not return. Until now its glue code passes no interrupt on (the card is polled), so this fault could not happen yet.

**Limits.** Sleep is still off by default. USB Wi-Fi and the USB network cards of this layer still keep the computer awake. The FreeBSD stack does not say why a card did not start, so for those drivers the syslog has a line and the wake does not count as failed.

**Tested.** The changed files compile. In QEMU (build b48) the wired cards still sleep and wake, ten rounds on four computers. **Not tested:** any Wi-Fi card, with or without sleep. QEMU has none, so it needs a computer.

## 2026-12-25 - Power: sleep with the built-in sound card (HD Audio, round 2, off by default)

**Problem.** The HD Audio driver could not sleep, so nearly every computer stayed awake ([#5942](https://github.com/r5-operating-system/r5os/issues/5942)).

**What changed.**

- The driver sleeps and wakes. It keeps the last value of every setting that it sends to a codec, and sends them again after the wake, as Linux does. So the volume, the chosen outputs and the format are the same as before. Then it looks whether headphones were plugged in or out.
- The program that plays waited for a buffer that would never come. It is let go after the wake, and its next call starts the sound again.
- `driver.cpp` and `device.cpp` of the driver are now in `distro/media`.
- **The media server goes on after the wake.** A sound card gives the media server its clock: how much it has played, and when. After a sleep HD Audio counts from 0 again, and nothing was played for a few seconds. The media server computed a time that jumped back and a speed of 0 or less, and its output thread stopped in the debugger. From then on the card repeated its last two buffers, and after the next sleep there was no sound at all. `TimeComputer` now sees a count that did not go on, or one that differs more than 100 ms from the clock, and goes on from the time that the programs already had. It works for every sound driver, because the drivers for ice1712, Echo, SoundBlaster Live and AC97 cards start from 0 again, too. `TimeComputer.cpp` and `TimeComputer.h` are now in `distro/media`.
- **Sound within a moment after the wake.** It was silent for about as long as the programs had stood still: 2 seconds after a normal sleep, more than 18 after a device that was late. The mixer made every buffer of the time that was over, and the sound card takes them no faster than it plays them. Meanwhile the mixer kept its lock while it waited, so what the programs sent came even later. When it is more than 500 ms late, the mixer now goes on with the buffer whose time it is.
- A program that plays through `BSoundPlayer` goes on where it was. Before, it hurried through what it had missed, so a song jumped ahead. `SoundPlayNode.cpp` is now in `distro/media`. MediaPlayer and games have code of their own for this and still jump ahead ([#5984](https://github.com/r5-operating-system/r5os/issues/5984)).

**Mistakes found in the driver.**

- Two threads could send commands to a codec at the same time and take each other's answers: the one that watches the headphone jack and the one that sets the volume. Now one at a time does.
- After closing a card, its list still named codecs that were gone.

**Limits.** Sleep is still off by default. A computer whose speakers have an amplifier of their own that is in use (`cs35l41`) stays awake: that driver has no sleep. Wi-Fi cards still keep a computer awake.

**Tested.** The driver compiles without warnings. The list of settings is tested on a host (`scripts/test-sleep-order.sh`). **Lead's QEMU runs (build b44, one and four processors):** the card slept and woke without an error in each round, and got its 11 settings back. The test still failed in each round, on "no sound after the wake". That was a mistake in the test. It took for granted that the media server always plays, silence too. The lead read the card's registers: its stream stands still until a program plays something. The test now plays a sound, and listens to what QEMU writes to a file for the card: the sound has to go on after each wake, and one that starts after a sleep without any sound has to be heard. **Build b45, one and four processors,** ran that test. A sound that started after the wake was heard with four processors, and one that was playing went on after the first wake with one processor. Then the media server stopped as described above, in both runs in the second round. The test passed that round all the same: it took the two repeated buffers for a sound. It now fails when the sound only repeats, and when any program enters the debugger. With one processor the first sound took longer than the 10 s that the test waited; it now waits for the card to start. The clock has a host test (`scripts/sleep-host/time_computer_test.cpp`): a count that starts again, a gap, both, and 2000 random runs. The old code fails it with a speed down to -12 and a time that jumps back 14 s, the new code passes. **Build b46 (one and four processors, UEFI, and SeaBIOS with `acpi_nvs true`, ten rounds each):** the sound played after all ten wakes on all four, and no program entered the debugger. With one processor everything passed. On the other three one check failed: no sound for more than 18 seconds after the sleep that a late device stopped. That is the silence described above. A model of the mixer (`scripts/sleep-host/mixer_clock_test.cpp`) gives 22 seconds of silence after a stop of 22 seconds without the change, and less than half a second with it. **A mistake of mine:** a first change to `AudioMixer::LateNoticeReceived()` is taken back, because the sound card never sends the mixer that notice. **Build b48, the same four computers:** every sleep check passed, also the sound after the late device. The recordings with UEFI and SeaBIOS (over five minutes each) have one silence of half a second or more: 1.5 seconds, with UEFI. The other two recordings were not measured. One start in QEMU, after the power went away during sleep, stood still on the boot screen. It did not come back in 335 starts of the same disk, and the cause is not known (#5986). **Not tested:** nothing of this has run on a computer.

## 2026-12-25 - BFS: a large attribute that cannot be written no longer stops the computer

**Problem ([#5970](https://github.com/r5-operating-system/r5os/issues/5970)).** The kernel stopped with "vnode already exists" in a test that writes attributes in a loop, once, in round 48. The dump and the code show how:

- The test writes a new attribute of 1 MB of zeros, and then data from an address that does not exist. That fails, so everything is undone: the attribute never existed, and its block is free again.
- The page writer was already busy with 53 of the pages, and holds a reference to the vnode for each. So the vnode stayed. The next attribute got the same block. In BFS that is also the number of the vnode, and the kernel panics when a number is in use.

The flags of the old inode in the dump (in use, "don't free space", not deleted) are only set where BFS undoes the creation of an inode.

**A second fault, point 5 of [#5929](https://github.com/r5-operating-system/r5os/issues/5929).** The first attribute of a file locks the file and the new attribute until the transaction ends. When too much data waits for the disk, copying the attribute's data waits for the page writer, without a limit. The page writer can need one of these two locks, and then both wait forever, with the journal of the volume locked. The same goes for a rename that moves a small attribute to a file of its own, also through the file that the rename replaces. This fits an earlier test run that did not end, but there are no stacks of that run, so it is not certain.

The two have different causes. Both show up when BFS copies data in the transaction that makes the attribute.

**What changed.** The volume keeps a list of inodes that were undone and still have a vnode, and no new inode gets such a block. The block can be used again when the last reference is gone. The list of blocks of such an inode is emptied before anyone else can get them. While data is copied, a transaction lets go of the locks that writing pages needs. Found on the way: when the VFS refused a new inode, `Inode::Create()` freed it and still returned it as if all was well. It returns the error now.

**After a review**, more was fixed:

- Another program can open a new file just before its transaction fails. It could then write to it. The first write failed, but left the blocks in the inode, and the second write went to blocks that can belong to another file. Closing the file changed the disk as well. Such an inode now refuses writes, a new size and trimming, and closing it changes nothing.
- A failed look for an attribute kept a lock of the file.
- When the VFS cannot make a FIFO, it removes the vnode itself. BFS put it once more, for a folder even twice, which is a panic in a debug kernel.
- A long symbolic link without memory for its file cache used a NULL pointer ([#5979](https://github.com/r5-operating-system/r5os/issues/5979)).
- When a file could not be made, `bfs_create()` still put its name in the entry cache, with a number that was never set.

**Not fixed here:** BFS does not take its number of used blocks back when a transaction is aborted, so the free space is wrong until the next mount ([#5983](https://github.com/r5-operating-system/r5os/issues/5983)). The bitmap is right.

**Tested.** On the host with AddressSanitizer and UBSan, BFS runs in fs_shell with a stand-in for the page writer. Six new cases: the first attribute whose data or inode cannot be written, a long symbolic link that fails, a file that the VFS refuses, and the page writer at work during a first attribute and during a rename over another file. With the BFS of `main` all six fail: three with the same panic, one with a crash and two because the page writer cannot go on. Two more cases came after the review: a second user of a file whose transaction fails, and the link without memory. `checkfs` now runs after every case. All 155 checks of the group `bfs` pass now, and all 409 cases of the group `ext2`. With one part of the fix taken back at a time a case fails, with four exceptions. The tests cannot reach the check that keeps an undone inode from reading or writing its old block. The checks in `bfs_write_stat()` and when closing, and the second emptying of the inode, are a second line of defence: the refused writes already stop what they are for. The BFS files compile with the cross compiler.

**Tested in QEMU** (25 Dec 2026, one image with other changes in it): `truncate_sync_test` writes, makes attributes twice and changes times on a fresh BFS volume, over and over. 70 rounds in each of two guests with four processors, and 30 rounds with 1 GB of memory and a disk of 15 MB/s. No panic, no hang and no error in 170 rounds; the panic came in round 48 before. `scripts/truncate-sync-guest.sh` passes on NTFS, FAT, ext4 and BFS. `checkfs` finds no block that is missing or used twice. It says that 600 blocks could be freed, which is the count of #5983. **Not tested:** a real disk, a debug kernel, and whether the write quota was really reached in the slow guest.

## 2026-12-25 - Scale: Settings and Tracker's folder icon take the new size in an open window

**Problem.** Three things kept the size from before in a window that was open while the scale changed between 100 % and 150 % (2560x1600, QEMU, by the lead session). The bottom row of Settings stayed too tall, so the Display page got a scroll bar. The folder icon at the right of Tracker's menu bar hung over the edge. Back at 100 % the screen on the Display page was drawn small, with its name cut off.

**Cause.** Settings worked out the heights of the lock, Revert, Defaults and Search, and the room between them, once, when the window was made. Tracker gives the folder icon its size when it is made. The picture of the screens was placed when the new font arrived, before the view had its new size.

**What changed.**

- Settings sets those sizes again for a new font, and also the room between the cards on Home and the icons on the category pages. Its own fonts follow, so a page that is opened later has the new size too.
- Tracker makes the folder icon again.
- `BScreenArrangement` places its screens again when its size changed.

**Limits.** A Settings page other than Display that was opened before the change keeps its heights until Settings is opened again. So does the icon in an open Find window of Tracker.

**Tested in QEMU** (25 Dec 2026), from 200 to 100 % with Settings open on Display. Tracker's folder icon was not looked at again after this fix.

## 2026-12-25 - Settings: the window fits the screen at a large Scale

**Problem.** At 200 % on 1920x1200 the desktop is 960 by 600 units and Settings opened at 1030 by 610, so its right side and the row with the lock were off the screen (QEMU, by the lead session). An open window had the same after a change to 200 %.

**What changed.** The window is no larger than the room beside the Deskbar, and no smaller than 910 by 560. An open window follows a change of the scale and gets its size back afterwards. Where 1030 by 610 fits nothing changes.

**Limits.** At the smallest size the window can lie under the Deskbar, because there is no more room.

**Tested in QEMU** (25 Dec 2026) at 200 % on 1920x1200, and back at 100 %.

## 2026-12-24 - Scale: clicks in Aomi and text sizes after a change

**Problem.** Two faults in the first image of phase 3 (2560x1600, QEMU, by the lead session). At 200 % a click in a web page landed in the wrong place. After 100 % to 200 % with windows open, menu bars and menu fields kept font 18, Tracker's column titles and count line kept their size, and the tray in the Deskbar got an empty strip under it.

**Cause.** Servo takes the place from the event itself, in units of the view, not in pixels. The amounts of the wheel were wrong in the same way. On a screen above 1920x1080 the default font goes from 18 to 12 with the scale; nobody told the menus, and Tracker and the Deskbar kept sizes they had made from the font once. The Deskbar's largest tray item stayed 30 or more high, which made a second row.

**What changed.**

- Aomi gives Servo a copy of the event with the place and the wheel in pixels.
- app_server changes the default fonts wherever the scale changes, also for another first screen or the GPU mode, and sends `B_MENU_INFO_UPDATED` as well as `B_FONTS_UPDATED`.
- libbe: menu margins, menus with a system font and menus that were closed follow the fonts.
- Tracker, its file panel and the Deskbar with its tray and the Twitcher make what they keep again. This also helps after a change on Appearance, Fonts.

**Limits.** An open Info or progress window of Tracker keeps its sizes until it is opened again, and a tray item a program added keeps its size until that program adds it again. Other programs that compute sizes from the font once need a restart, as before. A mode change that stays at 100 % does not change the fonts of running programs, as before.

**Tested in QEMU** (25 Dec 2026): menus, Tracker, the Deskbar and its tray from 100 to 150 % and back on 2560x1600, and clicks, a list and typing in Aomi at 200 %.

## 2026-12-24 - Icons are sharp on a larger desktop (phase 3 of scaling)

**Problem.** With Scale above 100 %, icons and the pebble were the pictures for 100 %, enlarged.

**What changed** (`docs/design/SCALING.md`, "Phase 3 as built").

- A bitmap can have a second picture with more pixels, the sharp picture. app_server draws it in the bitmap's place while the desktop is scaled. The bitmap keeps its size, so programs do not change. This differs from the first design, which made the bitmap itself larger; the document says why.
- `BIconUtils::GetVectorIcon()` makes the sharp picture, so the icons of Haiku programs have it too. `libr5icons` and `BIcon` carry it along where they copy or change a bitmap.
- When a program writes into the bitmap, its own pixels are shown. app_server compares all pixels with the copy it took, at every drawing above 100 %. At 100 % nothing is made or compared.
- After a change of the scale Tracker, the Deskbar and its tray, Settings, Sign in, the lock screen, the administrator question, the installer and `BSettingsWindow` make their icons again. Other programs show resized icons until they make them again.
- Aomi draws web pages with the pixels of the screen. Servo gets the scale together with the font size.
- Six calls at the end of `<R5Icons.h>`: `r5_sharp_scale()`, `r5_bitmap_set_sharp()`, `r5_bitmap_sharp()`, `r5_bitmap_copy_sharp()`, `r5_bitmap_copy()` and `r5_bitmap_copy_changed()`. libbe has no new public call.

**Limits.** Still enlarged: page icons in the Deskbar menu's search, web pages in WebPositive, the cards of Patience, the picture of a game controller, and the icons in the shutdown window (#5960). An icon of 32 takes 24 KB at 200 % instead of 4.

**Tested in QEMU** (25 Dec 2026) on 2560x1600. At 100 % a desktop with Tracker, Settings and the Deskbar is the same per pixel as before, apart from dates and meters. At 200 % the icons there are sharp. **Not tested:** the installer at another scale, a restart of app_server while the desktop is scaled, and a real screen. Time and memory were not measured.

## 2026-12-25 - Sign in: the background fills the main screen when that is the right one

**Problem.** With two screens and the main screen on the right, the background of Sign in covered only the left part of the main screen (#5972). Older than the scale per screen.

**Cause.** app_server keeps every desktop window at the top left of the whole desktop, so that Tracker can put a wallpaper on each screen. Sign in's window has that type too, but it kept the size of the main screen, so it began on the left screen.

**What changed.** The window covers all screens, as Tracker's desktop and the installer's backdrop do. The background is on the main screen, the other screens keep the plain desktop colour, and it follows when screens come, go or move.

**Also checked.** The covers of the lock screen and the administrator question are not desktop windows. app_server puts them where they ask, on the main screen, and the frame in `B_SCREEN_CHANGED` is already relative to the main screen. They need no change by reading the code.

**Tested in QEMU** (25 Dec 2026): a main screen of 1920x1200 on the right and one of 2560x1440 on the left, after a restart, and the administrator question there; one screen of 2560x1600. **Not tested:** the main screen above or below the other one, Sign in after a log out, the lock screen, and real screens.

## 2026-12-24 - Mail: a message that was only moved is no longer deleted on the server

**Problem ([#5878](https://github.com/r5-operating-system/r5os/issues/5878)).** `mail_daemon` took every message whose file was gone for deleted, and moved it to the Trash on the server. A file is also gone when it was moved to another folder while `mail_daemon` did not run, or when it has a new name that `mail_daemon` was not told about yet. POP3 had the same fault, and a POP3 server removes a message for good.

**Owner's choice (24 Dec 2026).** While the mail service is off, only a message in R5's Trash counts as deleted. Every other missing one is downloaded again. This replaces the choice of 9 December for that case. What happens while the service runs stays as it was.

**What changed for IMAP**, by the cases of the issue:

- **1, moved while the service was off.** For the stored messages without a file, the add-on looks in R5's Trash. Only a file there with the same UID, UIDVALIDITY, folder and account sends the message to the server's Trash. That it was deleted is written down at once, so emptying the Trash after that does not bring it back.
- **2, the same number in another folder or account.** The folder's name was compared already. The account is now too, because two accounts can both have an Inbox with the same UIDVALIDITY. Files of an account that was removed and added again get the number of the new one.
- **3, renamed at the wrong moment.** When one file was removed, the add-on looked at all files of the folder, and took one whose rename was still to come for removed as well. Now only the file that the node monitor names is looked at, by its name and its node. A program that saves a message as a new file no longer deletes it.
- **4, put in the Trash and restored while the service was off.** The add-on keeps the UID that a message got in the server's Trash (`IMAP:trashed`). A restored message is found by it, also without a Message-ID. A move to the Trash that was not sent yet is called off when the message is restored.

**Also changed:**

- Moved to another disk while the service runs is a copy and a removal. When the message is found on another disk, the server keeps it.
- A move to the server's Trash that failed is remembered as such, also after a restart.
- A new message whose file is gone right after it came in only counts as deleted when a rule deleted it.
- **POP3** deletes a message on the server only after it was seen in R5's Trash, and is gone from there and from every disk. When a disk or a file cannot be read, nothing is deleted.

**Limits.** A message removed without the Trash, or whose Trash was emptied, while the service was off comes back. With POP3 also one that was removed without the Trash, or put in it and emptied between two checks, stays on the server; it is not downloaded again. A message moved to another folder while the service was off stays there as a file on this computer, and comes back in its old folder too. One in a folder that was put in the Trash comes back. A disk without attributes, such as FAT, does not show that a message was moved to it. When the server says no new UID and the message has no Message-ID, a restored message is sent again and its old copy stays in the server's Trash.

**Not proven:** why the old copy of case 4 stayed in the server's Trash in QEMU on 23 December. The likely cause is a message without a Message-ID, which could not be found there.

**Tested** on the host. `scripts/test-imap-deleted.cpp` runs the real `IMAPFolder.cpp` on a disk in memory, 62 checks named after the cases, and they fail when a fix is taken out. `scripts/test-pop3-deleted.cpp` has 10 checks. Both run on every pull request. The changed files pass the cross compiler's syntax check. **Tested in QEMU** (25 Dec 2026), IMAP against `scripts/imap-test-server.py` and POP3 against a small test server: the four cases, a move to another disk, a normal delete, move and restore, and an image with mail from the version before. After each step the server had the messages it should have. **Not tested:** a real mail server, and the same steps in Tracker instead of with `mv`, `trash` and `rm`.

## 2026-12-25 - Power: sleep with USB hubs, Bluetooth, sound and other USB devices (round 2, off by default)

**Problem.** A computer with a disk behind a USB hub, a Bluetooth radio, a camera, a USB sound card, a serial adapter or most USB network adapters stayed awake ([#5942](https://github.com/r5-operating-system/r5os/issues/5942)). Nearly every laptop has a camera and Bluetooth inside, on USB.

**What changed.**

- After a wake the xHCI driver sets up hubs again, and then the devices behind them, hub by hub. A disk behind a hub stays the same disk. Before this, only devices on a port of the computer itself came back.
- Devices whose driver would have to set them up again are taken away and found again after the wake: Bluetooth, cameras, sound, serial ports and network adapters with the drivers `usb_ncm`, `usb_rndis`, `usb_davicom` and others. Linux does the same for a driver without a function for this. They no longer keep the computer awake. MIDI and ECM network adapters go on without that.
- A USB device that is a disk and something else in one still keeps the computer awake when the other part has a driver that cannot sleep.

**Mistakes found in the drivers, fixed for a sound card or adapter that is plugged in again, too.**

- `usb_audio`: a second sound card of the same kind was taken for the first one. A card that came back got its streams and controls a second time, and lost its volume. A card that was pulled out while a program used it was never freed. With a gap in the list of cards, a card could not be opened.
- `usb_davicom`: another adapter was taken for the one that was there when only the maker or only the product was the same.
- Bluetooth (`h2generic`): a radio that was pulled out while nothing used it was never freed.

**Limits.** Sleep is still off by default. USB network and Wi-Fi adapters with a FreeBSD driver still keep the computer awake. A program that has a serial port open has to open it again after the wake.

**Tested.** The changed files compile without warnings, and the host test `scripts/test-sleep-order.sh` passes. The QEMU sleep test now has two hubs with a disk, a network card, a sound card and a serial port behind them. **Lead's QEMU runs (build b43, six runs of 10 sleeps):** one processor, UEFI, SeaBIOS with `acpi_nvs true`, and three times four processors. The disk behind the hub was written and read back after every wake, and the network card, the sound card and the serial port behind the hubs were back. **Not tested:** nothing of this has run on a computer. Bluetooth and cameras cannot be tested in QEMU. The sound card was there again, but nobody listened to it.

## 2026-12-24 - Kernel: sleep and wake (S3), round 2, what the firmware can lose

**Problem.** The review of round 1 compared S3 with Linux and found three steps missing ([#5940](https://github.com/r5-operating-system/r5os/issues/5940)). QEMU does not need them, some computers do. And no test had a sleep that is stopped halfway.

**What changed.** Sleep stays off by default.

- **ACPI NVS memory.** Both boot loaders note where it is. For firmware from before 2012 the kernel copies it before S3 and puts it back after it. The year is the rule of Linux. Its list of computers that are an exception is not taken over; `acpi_nvs true` or `acpi_nvs false` in the settings of the sleep is for those.
- **PCI interrupt links** are set again after the wake (`_SRS`), from what was kept at the start.
- **Power resources** of the lid and the buttons (`_PRW`) are on during the sleep. Resources that the firmware leaves off after a wake are switched on again.
- **The order around `_WAK`** is that of Linux now: events off, wake devices disarmed, `_WAK`, power resources. Round 1 disarmed them after `_WAK`, and an event could be handled before it.
- **Test.** A driver for the QEMU test only, `r5_sleep_test`, stops a sleep at four places.
- **A network card that stopped receiving** (`ipro1000`, `intel22x`). In one of 40 sleeps the e1000e card of QEMU got its address after the wake and then received nothing until the next sleep. When a multicast address is added, the driver turns its interrupts off and on. The receive task turns on the interrupt of its own queue, without the lock, and could do so in between. An interrupt that came right then was never cleared, and the card does not send the next one while it is set. The driver now clears these bits before it turns the interrupts on. This is not a fault of the sleep: it can happen whenever a program joins a multicast group while packets come in, on a computer with more than one processor. After a wake several programs do that at the moment the first packets arrive. `multicast_ping_test` does it 200 times on each card, without a sleep.

**Limits.** The AMD IOMMU driver still has no resume, and five-level page tables are still refused: the computer stays awake and says so.

**Tested.** The changed files compile without a warning, the two boot loaders too. `scripts/test-sleep-order.sh` passes, with new tests for the list of ranges, the year of the firmware and the order of the power resources. **Lead's QEMU runs (build b41, 10 sleeps each):** one processor, four processors, UEFI, and SeaBIOS with `acpi_nvs true`. The disks, USB, the clock and the firmware memory were good in all of them, and 5 PCI interrupt links were set again. They found the network fault above, and a mistake in the test: it compared the counters of `r5_sleep_test` with fixed numbers, while the driver counts from the start. **The network fix, without a sleep** (`multicast_ping_test`, four processors, two runs on the old build b41): the e1000e card did not answer after any of the first 5 multicast changes, where the test stops, and answered again after one more change. On build b43 with the fix it did 200 changes on each card, and every one was answered, in all six runs. **Build b43** (with the USB part of round 2) then did the whole sleep test: one processor, UEFI, and SeaBIOS with `acpi_nvs true` once each, four processors three times, 10 sleeps each. Everything was good except the counters of part 4 in the first four runs. That was a second mistake in the test, two uses of the name `want`; with that fixed, all parts were good in the last two runs. The firmware's memory was copied and put back only in the UEFI run. The syslog of the SeaBIOS run has no line about it, which means that SeaBIOS reported no such memory. **Not tested:** `igb` and `intel22x` have the same fix and were only compiled. `main` has the same network code as b41, but an image of `main` was not tried. Nothing of this has run on a computer.

## 2026-12-24 - Cards: the keyboard focus has its own thin ring

**Problem.** On "Choose a disk" in the installer, a card that was only reached with the Tab key looked the same as the chosen card, while Next stayed gray ([#5810](https://github.com/r5-operating-system/r5os/issues/5810)). `BChoiceCard` drew one ring for both. A chosen card did not show that it had the focus at all.

**What changed.** The owner chose a thin ring on the inside of the card. The border now only says whether the card is chosen. The ring is drawn by one routine in `libr5ui` (`r5ui_draw_card_focus()`), for the choice cards, the action cards, the card strip and the account cards, so it is the same in the installer, Recovery, Settings, Appsolutely and Sign in. It is square in R5 and Classic and round in R5 Modern. In dark mode the ring is lighter, because the default dark blue does not show on a dark card. While a card with a screenshot across its top has the focus, the screenshot is cut off inside the ring.

**Limits.** A click gives a choice card the focus, as before, so the ring also shows after a click. The empty "Save log" button of #5810 still has no proven cause.

**Tested in QEMU** (25 Dec 2026, one image with other changes in it), with Tab, the arrow keys and clicks: Settings > Theme in R5, in R5 Modern and in dark mode, Settings > Wallpaper, Settings > Home, and Appsolutely, where the screenshot stops inside the ring. **Not tested:** "Choose a disk" in the installer itself, which uses the same card as Theme, the account cards in Sign in, Recovery, and a computer.

## 2026-12-24 - ext4: files in many pieces, with holes or with reserved blocks keep their data

**Problem.** A second reader of the ext2 code found older faults that lose data. All of it is old Haiku code, and each was seen on the host first:

- A file on ext4 in more than about 336 pieces (blocks of 1 KB) lost everything added after that at the next mount. The list of its blocks was changed in memory only. Adding to the file later stopped in the panic "sparse write attempt", the one of [#1053](https://github.com/r5-operating-system/r5os/issues/1053). Above 7,056 pieces, memory in front of an array was overwritten.
- Removing a file did not free its blocks in the last block group, if they ended exactly where the group ends (blocks of 1 or 2 KB).
- On a volume of more than 2^32 blocks (8 TB with blocks of 2 KB), new files were written over blocks at the wrong place.
- Blocks that `fallocate` on Linux reserved were read with old data of other files in them. What R5 wrote there read as zeros on Linux.
- An empty file with such reserved blocks did not free them when it was removed.
- A write into a hole ended in a panic. With blocks smaller than a page, so did a write next to a hole: the file cache writes whole pages.

**What changed.** `ExtentStream.cpp`, `BlockAllocator.cpp` and `Inode.cpp` in `distro/rest/.../ext2/`, and `kernel_interface.cpp` in `distro/kernel/`. Reserved blocks read as zeros. A write into a hole or into reserved blocks, or next to one in the same page, gives "Operation not supported" and changes nothing. Making that work is [#5886](https://github.com/r5-operating-system/r5os/issues/5886). Other faults that this change first repaired itself are fixed in `main` by #5937, with its code: holes at the end of a part of the list, reserved blocks behind the end of a file, a file cut in the middle of a block, the size after a failed change, and the block count above 2 TB.

**Tested.** On the host with AddressSanitizer and UBSan, on top of #5937 and #5841: all 409 cases of the group `ext2` pass, and all 147 checks of the group `bfs`. Of the 24 cases that are new here, 18 fail without this change. With one fix taken back at a time a case fails, except for two small ones: the first block number in the list of a file that starts with a hole, and an answer about blocks that stops at the end of the file. The volume of more than 2^32 blocks was tried by hand before the merge with #5937 (8.2 TB, sparse): a file at its end reads back in Linux; with the old line its blocks are 2^32 too low. The changed files compile with the cross compiler. **Tested in QEMU** (25 Dec 2026, one image with both ext2 changes): `scripts/ext2-rename-guest.sh` on three volumes of 1 GB, ext4, ext3 and ext4 with blocks of 1 KB. All 24 steps pass on each, and `e2fsck -fn` finds nothing. `scripts/truncate-sync-guest.sh` passes on ext4, FAT and NTFS. Its BFS part stopped at the attributes, the older hang of [#5929](https://github.com/r5-operating-system/r5os/issues/5929); this change does not touch BFS. **Not tested:** a real disk, changing a hole through `mmap()`, and in QEMU a file with reserved blocks or in thousands of pieces.

## 2026-12-24 - ext2, ext3 and ext4: moving or removing a folder no longer loses files

**Problem ([#5748](https://github.com/r5-operating-system/r5os/issues/5748)).** On an ext2, ext3 or ext4 disk, a folder moved over another folder replaced it even when that one still had files. Nothing led to those files any more. All rename cases were then compared with Linux and BFS, which showed more. All of it is old Haiku code:

- `rmdir` and `unlink` did not look either: a full folder was removed, and its files were lost.
- A folder could be moved directly into itself, and was gone. Only its subfolders were checked.
- After a folder replaced an empty one, the link count of the parent was one too high.
- ext4 with checksums: moving a large (indexed) folder to another folder wrote the wrong checksum over the one of its index. Emptying a block of a large folder left an old checksum. Linux then reports a damaged folder.
- A parent with more than 65,000 folders has link count 1, which means "many". Removing one of them removed the parent.
- After a move that failed halfway, the replaced folder counted as removed until the next start.
- A named pipe, socket or device became "file" in its folder when it was moved.
- Two names of the same file: a rename from one to the other gave an error. POSIX and Linux keep both and report success.
- Parent folders in a loop on a damaged disk: the move never ended.
- At unmount the root folder was read after it had been freed, and new files used an uninitialised field when they set their times.

A review of the first version, and the tests made for it, found more in the code a move uses to add, find and remove names. Old Haiku code too:

- Linux leaves an unused entry at the start of a folder block when its file is removed. Adding a name there wrote past the space it had.
- The check for an empty folder skipped what it could not read. A damaged block now counts as damage, not as empty.
- Making a large folder grow lost the note that two blocks share a hash. A name could then not be found, or be added twice. The first split of a folder could write entries over each other, or never end.
- A folder whose index is full caused a panic. It now gives "No space left on device". Splitting the index is [#3638](https://github.com/r5-operating-system/r5os/issues/3638).
- When a file or folder on ext4 with checksums got a new extent, its generation number was overwritten, and with it all its folder checksums were wrong.
- Folder times did not change when a name was added or removed.

A second review and its tests found two more, with large files:

- On ext4, a file that grew by more than 32,768 blocks at once (128 MB with 4 KB blocks) got one part that is longer than ext4 can write down. That part of the file was lost.
- A block group without a bitmap was set up wrong. If it starts with a copy of the super block, as on some volumes, new files were written over that copy. A request for a whole empty group failed with "Invalid argument".

**What changed.** `ext2_rename()`, `ext2_remove_dir()` and `ext2_unlink()` check first: `B_DIRECTORY_NOT_EMPTY`, `B_IS_A_DIRECTORY`, `B_NOT_A_DIRECTORY`, `B_BAD_VALUE` for a folder into itself, `EMLINK` for a full parent, before anything is allocated. Moving a folder to another parent needs write permission on that folder, as on Linux. A folder that cannot be read as a whole is not removed. Link counts follow Linux's `ext4_rename()`. An error now undoes the whole move, and other programs hear about it only when it is done. The files are the R5 copies in `distro/kernel` and `distro/rest`. The first version of this change also had its own fixes for holes, block counts, reused blocks and failed transactions. Those are gone: the ones of #5937 are in `main` ("old data no longer comes back in a file that was emptied and written again", further down).

**Test.** `scripts/quality/host-tests.py` has a new group `ext2`: the file system runs inside fs_shell on Linux, 67 cases on six kinds of volume and two large ones, and `e2fsck` judges each volume. It is skipped on GitHub until the workflow checks out `haiku/src/add-ons/kernel/file_systems/ext2`.

**Tested.** On the host with AddressSanitizer and UBSan, on top of #5937: all 385 pass, and so do the 147 checks of the group `bfs`. The drivers of `main` fail 262 of the 385. For that count the fault at unmount and the uninitialised field were repaired first, because every case trips over them. The changed source files compile with the cross compiler; the only warnings are old ones in `DataStream.cpp` about a packed structure. **Tested in QEMU** together with the entry above. **Not tested:** a real disk.

**Not changed.** After a power failure during a removal the space of the removed file stays in use until `e2fsck` runs ([#5855](https://github.com/r5-operating-system/r5os/issues/5855)). Writing into a hole does not work yet ([#5886](https://github.com/r5-operating-system/r5os/issues/5886)). The journal still has no revoke records ([#5872](https://github.com/r5-operating-system/r5os/issues/5872)). Smaller finds are in [#5856](https://github.com/r5-operating-system/r5os/issues/5856). Three spots of undefined behaviour in other ext2 files ([#5839](https://github.com/r5-operating-system/r5os/issues/5839)). btrfs has no check in `rmdir` either, but R5 only mounts it read-only.

## 2026-12-24 - Writan: Save as PDF keeps the paper size of the document

**Problem.** An A4 document became a Letter PDF. The text stayed at its A4 places, so the margins at the right and the bottom were wrong and the last lines of a full page could be lost ([#5890](https://github.com/r5-operating-system/r5os/issues/5890)). The size came from the settings of the "Save as PDF" printer, and the dialog of Save as PDF has no choice for it.

**What changed.** Save as PDF takes the paper from the document (owner, 24 Dec 2026). Every page gets the size of its own section, so a document with upright and landscape pages has both in the PDF. The PDF driver takes one `paper_rect` for each page for that; other programs send one for all pages, which works as before. The print window says "As in the document" next to Paper setup. Printing on paper still follows the printer settings, also when a real printer is chosen in the window of Save as PDF.

**Tested in QEMU:** a document with upright and landscape A4 sections: four pages, each with its own size, and all text in place. Page 3 alone gives one landscape page. The print window says "As in the document". A PDF from StyledEdit still has the paper of the printer settings. **Not tested:** another printer chosen in that window, as the image has only the PDF printer.

## 2026-12-24 - Settings: Scale on Display makes the whole desktop larger (phase 2 of scaling)

**What this is.** Phase 2 of `docs/design/SCALING.md`: the setting and the calls for the scale that phase 1 can draw. Without a choice R5 stays at 100 %.

**What changed.**

- Display has a Scale row under Refresh rate: 100, 125, 150, 175, 200, 250 and 300 %, as far as the screen has room for the smallest Settings window. 1280x800 goes to 125 %, 1920x1080 to 175 %. One step is marked "(recommended)". Every tile shows the scale under its name.
- A choice is used at once, without Apply, and works while the lock is closed. It belongs to the person and the monitor of the main screen, and holds for every screen. Revert puts it back, also with the lock closed. Defaults goes back to 100 %.
- app_server keeps the choice with the person's other settings. In a mode with too little room it uses the largest step that fits and remembers the choice.
- Windows that were on the screen are moved back onto it when a larger scale leaves less room. The larger default font for screens above 1920x1080 is only used at 100 %.
- New calls in `libr5ui.so`: `r5_screen_scale()`, `r5_window_scale()`, `r5_screen_recommended_scale()`, `r5_screen_scale_steps()`, `r5_screen_chosen_scale()`, `r5_set_screen_scale()` and `BScreenArrangement::SetScreenCaption()`. `B_SCREEN_CHANGED` has the scale in `float "r5:scale"`. R5Book has a section about it.
- A Settings page can have a part that does not wait for the lock (`SettingsPersonalPart`).
- Display stores the places of the screens in pixels. They were in the units of the moment, which was wrong at another scale than 100 %.
- The test setting `gpu_scale` of phase 1 is gone.

**Limits.** Icons and other bitmaps are enlarged and not sharp yet (phase 3). The recommended step is only a mark in the menu; it comes by itself after phase 3 and a test on hardware. A scale per screen is phase 4. A window larger than the screen is moved but not made smaller.

**Tested.** `scripts/test-r5-scale.cpp` on the host, with ASan and UBSan: the steps for twelve screen sizes and the recommended step for eleven monitors, next to the checks of phase 1. The changed files of app_server, libr5ui and Settings pass a syntax check with the cross compiler.

**Tested in QEMU** (24 Dec 2026, an image of `0227e1760f` with `main` and #5952): Scale with the lock closed and open, 125 % at once with windows open, Revert, Defaults, the scale under the tile, the free strip beside the Deskbar at 125 %, 1440x900 at 125 % after a restart and signing in, and 100 % as before. That run found two mistakes, fixed after it:

- The Display page was too high for its window, so it had a scroll bar and Apply was cut off. The rows stand closer now, as in the mockup, and the arrangement is a little lower.
- With a second screen at the right, the Deskbar jumped to it when the scale went up. The main screen has fewer units then, and the Deskbar lay on what was now the second screen. A window goes back onto its own screen before it gets a new one. By reading, a smaller resolution on the main screen had the same mistake, and tabs stacked in one window on a screen that moved went too far, once for each tab.

**Tested in QEMU again** (25 Dec 2026, an image of `fd96d44dcf`): the page has no scroll bar at 100 % and 125 %, with one and with two screens. With two screens the Deskbar stays on the main screen when the scale goes up and down, and with a smaller resolution there. Keep, Undo by itself after 12 seconds and Revert work with two screens. Safe mode draws at 100 % with 125 % stored, and the page says so. That run found one more mistake: after a change to 1024x768, Revert did not put 125 % back and said "Invalid Argument", because the scale went back before the resolution. It is tried again after the resolution now, and that works.

**Not tested:** windows on another workspace with two screens, and hardware.

## 2026-12-24 - Settings: Keep on the Display page keeps the resolution

**Problem.** After Apply and Keep the new resolution was on the screen, but it was not stored. The next administrator prompt, lock or switch to another person put the old one back, and so did a restart. The Deskbar then stood partly or wholly beside the screen ([#5951](https://github.com/r5-operating-system/r5os/issues/5951)).

**Cause.** Apply sets the mode as a trial, which app_server does not store. Keep sets the same mode again, now to be stored. `Desktop::SetScreenMode()` saw that the screen had this mode already and returned before it stored anything.

**What changed.** `SetScreenMode()` stores a mode that is meant to stay, also when the screen or the workspace has it already. Revert on the Display page puts every workspace back to its own mode. It did that only for the workspace on screen, while Keep sets all of them.

**Found** while testing #5948 in QEMU, on images with and without it.

**Also fixed.** After a restart the Deskbar stood at the place for the resolution of Sign in, until something on the screen changed. A desktop starts hidden with the mode of Sign in, and with one screen no window heard that the person's own mode came with it. Now they do.

**Tested** in QEMU (24 Dec 2026, one screen): the kept mode stays after an administrator prompt and after a restart. Undo, and no answer for 12 seconds, bring the old mode back. A mode for one workspace only and Revert work. The Deskbar is at the edge right after signing in. **Not tested:** two screens with this change, and hardware.

## 2026-12-24 - Screen saver: Leaves is gone

**Problem.** The screen saver Leaves lets the leaf of Haiku's logo fall down the screen. R5 does not use Haiku's logo.

**What changed.** `scripts/apply-settings.py` takes Leaves out of the list of screen savers in the image. Its source stays in `haiku/`. For somebody who had chosen Leaves, the screen goes black instead, and Settings › Screen saver shows Blackness: that is what both already do for a saver that is not installed.

**Tested** in QEMU (24 Dec 2026): Leaves is not in the list. With Leaves still in the settings file the screen goes black, comes back with a click, and Settings shows Blackness.

## 2026-12-24 - ext2, NTFS, FAT, BFS: old data no longer comes back in a file that was emptied and written again

**Problem.** A program empties a file, or makes it shorter, and writes new data to it. The page writer can still have old pages of that file, and nobody waited for it. When it wrote them after the new data, the file had old data on the disk. Found by reading during the exFAT work (#5703); nobody has reported it.

**Cause.** `file_cache_set_size()` takes a page out of the cache while the page writer has it. exFAT got a wait for that in #5703. ext2 and NTFS write the pages of a run one after the other, so the last one can be seconds behind. FAT, BFS and nfs4 have an `io()` hook, and the question was if they still have a gap. They do: the page writer marks all pages of a run as busy, and then calls `io()` for one part after the other, and once more for each page after an error.

**What changed.** After a file got shorter, ext2, NTFS, FAT and BFS call `file_cache_wait_for_removed_pages()` before it can grow again.

- **ext2, NTFS and FAT** have a new lock per file for changes of its size. A write takes it too: for a moment in NTFS, until the write is done in ext2, and in FAT until it is done when it makes the file larger.
- **BFS** waits with the lock that already stops other writes from making the file larger. An attribute that got shorter is waited for by the next write to it, before that write starts.
- After a file got shorter, none of them waits for these pages with a transaction open, so a disk that hardly answers holds up that one file and not the whole volume. There is one exception: when a write fails on ext2, the file cache gets its old size back and waits before the transaction is taken back. The first version of this change always waited in the transaction. On BFS that could hang the volume when a program wrote the first attribute of a file; the review found it before it was built.
- **nfs4** has the gap and still does not wait: that could deadlock (`docs/KERNEL.md`, "Writes that fail"). One thing is fixed there: a page write behind the new end of the file is refused. Its length wrapped around before.

Also fixed on the way:

- **NTFS:** the check for write access in `fs_write_stat()` was reversed. This is a security fix: the check refused people who may write to a file, and would have let others change its size and times. R5 gives everyone write access to every file on an NTFS volume, so there we know of no file that it left open; `ftruncate()` did not work.
- **NTFS:** a new size sets the modification time and the change time to now. The change time came from a part of the `stat` that `truncate()` does not fill in.
- **NTFS:** only a regular file can get another size, not a symbolic link itself.
- **NTFS:** the file cache gets its new size after the lock of the volume is free. That call can wait for a program that reads a mapped file on the same volume.
- **FAT:** a write that makes the file larger keeps other writes to that file waiting until it is done, as in BFS. When it failed, it could cut off what another program had written in the meantime, or leave a part that shows what the disk held before.
- **FAT:** `sync()` could hang for good when another program changed a file at that moment, and then everything on that volume hung. `sync()` wrote all files with the FAT lock held, and `open()` with `O_TRUNC` had the lock of the file and waited for the FAT lock. Seen in QEMU, on an image without this change. `fsync()` had the same kind of hang, and so did a new size on a volume that writes everything at once (found by reading). `sync()` now leaves the files to the VFS, which has written them just before, and `fsync()` writes them before it locks the file.
- **FAT:** `dosfs_create()` returns an existing file with a reference, as the VFS expects.
- **FAT:** a larger size set with `truncate()` could put its zeros on top of what another program wrote to the new part, because the lock was let go before the zeros were there. When the file was emptied at that moment, the call never ended. The lock now stays until the zeros are written.
- **FAT:** a failed write at the end of a small file did not get its old size back, and the file then showed what the disk held before. Taking the size back used the file cache with the node locked, which could also hang on a page that was being written. The same now happens when the zeros before a write fail.
- **FAT:** when the disk refused a change of the size, the file and its file cache could end up with different sizes. The cache now always gets the size that the file has, and a file that was made longer gets its old size back.
- **FAT:** with very little memory left, making a file longer waited for its pages with the file locked, which could hang, and making a folder larger would have crashed. Both are left out now (found by reading, not tested).
- **FAT, failed writes:** a failed write was reported as complete, and a write that stopped early kept the size it asked for, so the rest showed what the disk held before ([#5926](https://github.com/r5-operating-system/r5os/issues/5926)). ext2 had the second fault too. When the disk refused the new size or time of a FAT file, nothing tried to write it again.
- **ext2, sync:** small changes made after the first `sync()` were lost, and the unmount could panic ([#5943](https://github.com/r5-operating-system/r5os/issues/5943)). `sync()` stopped the log, and small transactions wait in memory until a large one starts it again, so the next `sync()` and the unmount had nothing to do. Now both write every transaction, and so does `fsync()`, which had the same hole. The log is marked clean only when nothing is left in it.
- **ext2, contents:** a file that was cut to a size that is not a whole block, and written again, had its new data in the wrong place on the disk from that block on. The kernel's file map asks from the middle of a block then, and `ext2_get_file_map()` gave the start of the block. This also happened without a journal.
- **ext2, contents:** a block that held the extents of a file, and is used for the data of another file, could be written over with the old extents by the block cache. A new block now leaves the block cache first, as BFS does when it frees one.
- **ext2, block count:** a file got the number of blocks of its last change as its total. `e2fsck` reported that ("i_blocks is 8, should be 6160"). An error while the blocks of a file change is now returned too.
- **ext2, full disk:** a change that fails halfway, such as a write on a full disk, left the free counts in memory wrong. They went to the disk with the next change, and the next mount found a mismatch and made the volume read-only. When a transaction is aborted, the superblock and the group descriptors in memory now go back as well.
- **ext2, cut without extents:** on a volume without extents (ext2 and ext3), making a file shorter within its last block ended in a panic ("Trying to free superblock!") when the file ended exactly with its last direct block, or with the last block of an indirect one. A 48 KB file with 4 KB blocks was enough. Growing a file from the end of an indirect block wrote behind the end of a block in memory and lost a block on the disk.
- **ext2, holes:** files with holes, which Linux tools make. Cutting one in its hole gave an error, removing one could go on forever, and cutting below a hole could free blocks that still held data. Blocks that Linux reserved behind the end of a file are freed when R5 makes the file longer. Reading a hole of 4 GB never ended.
- **ext2, drive cache:** the log never asked the drive to write its own cache. It does now: before the commit block, before the blocks go to their place, before the start of the log moves, before the log is marked clean, and at the end of `sync()` and `fsync()`. As in BFS, a drive that does not know the request is no error.
- **ext2, errors:** when the log could not be written, earlier changes that had already succeeded were lost with the last one. Only the last one is taken back now. `fsync()` and `sync()` reported success on a volume that became read-only because of an error.
- **ext2, reserved blocks:** when a file with reserved blocks grew, the block that held its extents could get data of the file while its old contents still went to the log. It is freed after the new blocks are chosen now.
- **ext2, fdatasync():** `fdatasync()` did not write a new size to the disk.
- **ext2, appending:** two programs that append to one file could get the same place in it.
- **ext2, smaller:** the number of new blocks was estimated wrong for files with a triple indirect block, the upper bits of a block count could stay set, and after a failed write the file cache kept the larger size.
- **ext2, times:** the change time was never set, so it was in 1970. A new file, a write, a new size, mode, owner, group or time set it now, as in Linux. A new mode or owner no longer changes the modification time, and a write inside the file stores its times.

`create()` with `O_TRUNC` for an existing file only runs in fs_shell: the VFS always passes `O_EXCL` and opens the file itself. For an attribute it does happen.

Which lock is held during the wait, and why that is safe, is in `docs/KERNEL.md`.

**Limits.**

- nfs4, as above.
- BFS: an older hang with attributes stays. The first attribute of a file locks the file until the transaction ends, and copying the data can wait for the page writer, which may need that file ([#5929](https://github.com/r5-operating-system/r5os/issues/5929)).
- ext2: a new attribute, and removing one of several names of a file, do not set the change time of that file yet. After a power cut, what is in the log but not in its place yet does not come back ([#5946](https://github.com/r5-operating-system/r5os/issues/5946), found by reading). A file whose block count was stored wrong keeps that count until `e2fsck` repairs it. Writing into a hole still does not work ([#5886](https://github.com/r5-operating-system/r5os/issues/5886)). The log has no revoke records ([#5872](https://github.com/r5-operating-system/r5os/issues/5872)). The new flushes make `fsync()` slower on a drive with a large cache; how much was not measured.
- FAT can still hang when a file is renamed while another one in that folder is looked up ([#5944](https://github.com/r5-operating-system/r5os/issues/5944), found by reading).

**Tested.** New part of `scripts/quality/host-tests.py --only bfs`: the real BFS, FAT, ext2 and NTFS code (with libntfs) in fs_shell, with real threads and a stand-in for the page writer that writes the old pages as late as it can, in one run with pages of other files. 75 cases: `open()` and `create()` with `O_TRUNC` (3 of the cases, `create()` of a file on BFS, FAT and ext2, cannot happen outside fs_shell), a smaller size, a size set without the right to write or on a symbolic link, the times after that, a write that fails or stops early, also with another write at the same time, zeros that cannot be written, a larger size while another thread writes to the file or empties it, a disk that refuses metadata (FAT and ext2), `fsync()` and `sync()` while another thread sets the size, and BFS attributes. The new code passes all 75. The code from before this change fails 45 of the first 62, most of them with old data in the file. The test also fails when the wait holds a lock that writing a page needs, and when the file can grow before the wait is over; both were tried with code broken on purpose. All files of the five file systems compile with the cross compiler for x86_64. For ext2, 24 more cases (`ext2_sync.py`) on ext4, on ext3 without extents and on ext4 without a journal: changes after a `sync()`, `fsync()`, files cut while another thread calls `sync()`, freed extent blocks and the change time, each with an unmount or without one. `e2fsck` has to find nothing, and a new mount has to find every file. The new code passes all 24, the old code fails 23. Another 23 cases are for the faults that the review found: a full volume, sizes at the end of an indirect block, files with holes from Linux tools, `fdatasync()`, the order of writes and flushes, two threads that append, and the number of indirect blocks against a plain count for blocks of 1, 2 and 4 KB. All pass; 20 of them fail on the state from before the review. Four more are for the start of the log, reserved blocks in many pieces, and an error while the log is written. Of all 126 cases, the state before this last round (447a08e51e) fails 7. The upper bits of a block count, the read-only volume, the size in the file map and a FAT entry that the disk refuses have no test; the first needs a file of 2 TB. `scripts/truncate-sync-guest.sh` is a new test for QEMU: three threads cut and fill files on NTFS, FAT, ext4 and BFS while a fourth calls `sync()`. On an earlier state of this change NTFS and BFS passed, FAT hung and ext4 lost files. In the last run in QEMU (24 Dec 2026, one image with main, 4 disks of 1 GB) all four pass, also after a new mount, and `e2fsck -fn` finds nothing on the ext4 disk. **Not tested:** very little memory, a power cut, hardware, and the nfs4 change (it only compiles). ARM64 and RISC-V were not compiled.

## 2026-12-24 - Zoom: a window no longer goes under the Deskbar

**Problem.** `BWindow::Zoom()` had its own rule for the Deskbar, with six cases. A zoomed window went under a compact Deskbar at the top right, and under a vertical one that is always on top. On a second screen it subtracted the Deskbar of the first. This is step 1 of `docs/design/SNAP.md` ([#4878](https://github.com/r5-operating-system/r5os/issues/4878)).

**What changed.** app_server works out the work area: the screen without the whole strip along the Deskbar's edge (`WorkArea.cpp`, the only place with the rule). Deskbar tells it which edge it keeps, and the margin when it floats (`AS_R5_RESERVE_SCREEN_EDGE`). The size of the strip follows from Deskbar's window, so it is also right just after a change of the resolution or the scale. `BWindow::Zoom()` asks for that area, and no longer sends messages to Deskbar. New in libr5ui: `r5_screen_work_area()`, for other programs. The ABI of libbe is the same. A program that calls `Zoom()` with its own rectangle gets exactly that rectangle.

**Programs with a Zoom or a fit of their own.** They used the whole screen, and now use the same call: Tracker (Zoom and Resize to fit), Mail, ShowImage, MediaPlayer (the size of the video), Expander, Terminal (a second tab), Debugger's team list, SoftwareUpdater, the two windows of Media's Routing page, and a page in WebPositive or Aomi that sizes its window. The size still follows the contents; only the limit is new. A window that was behind the Deskbar moves out from under it. Aomi and the games Doubles, Memory and Patience each worked out the Deskbar's strip themselves; that code is gone.

**Chosen.** By the owner, 24 Dec 2026: the whole strip stays free, also beside a Deskbar in a corner. So the Classic Deskbar changes too, and that replaces the choice of 22 Nov. Two results are new: with auto-raise no strip is kept, and a window that is not tall enough to fill the screen no longer takes the full width below the Deskbar.

**Not changed.** Tracker's icon grid asks whether one spot is covered, which is another question. The magnetic screen edge stays at the edge of the screen, as the design says. Windows that open in the middle of the screen (HaikuDepot, DriveSetup, Settings, Appsolutely) stay as they are: `CenterOnScreen()` uses the whole screen.

**Tested.** The changed files compile without errors or warnings (syntax only, with R5's compiler), on `main` with display scaling (#5934).

**Mistake, found in the first QEMU run (24 Dec 2026).** `BWindow::Zoom()` still filled the whole screen, while `r5_screen_work_area()` gave the right area. `Zoom()` made a `BScreen` while it was writing its own message. That asks app_server for the screen over the same connection, so it ended the message before the screen's id was in it. The id is now read first. No other place in the tree does this. In the second run (24 Dec 2026) the window stays beside the Deskbar in every place that `scripts/qemu-deskbar-styles.py` measures, and with the Deskbar at the left, at 150 %, at 1440x900, on a second screen (whole), and for two people with the Deskbar in different places. With Shift and with auto-hide it fills the screen. **Not tested:** always on top and auto-raise turned on and off, a change of the scale while running, the installer's Deskbar, and a real computer.

## 2026-12-24 - Kernel: sleep and wake (S3), round 1, off by default

**Problem.** R5 cannot sleep ([#3568](https://github.com/r5-operating-system/r5os/issues/3568), Haiku #19487). This round builds the generic S3 path of `docs/POWER.md`, section 6, and the part that QEMU can prove. Nothing changes for users: it is off, and Settings, the lid and the power button do not offer Sleep.

**What changed.**

- The kernel can go to S3 and come back: programs, disks, user threads, a mark on the disk, devices, processors, firmware, and the same way back. A step that fails undoes the steps before it, and the computer goes on. Every wait has a limit, also the ones on the way back; the table is in `docs/POWER.md`.
- It is on only with `s3 true` in the driver settings file `sleep`.
- Before anything stops, every driver is checked. A device whose driver cannot sleep keeps the computer awake, and the reason names it. That is every graphics card but QEMU's, so also Radeon: the GFX9 sequences are not touched.
- These drivers sleep and wake: PCI, AHCI, NVMe, xHCI, PS/2, the wired cards on the FreeBSD layer, virtio disk and network over PCI, and the framebuffer and VESA drivers on QEMU's card.
- Programs that watch the power service get "will sleep" and "did wake". They have 5 seconds together and cannot refuse.
- New calls `BPowerRoster::Sleep()` and `AllowSleep()`, and the command `r5sleep`.
- When the computer did not come back from a sleep, sleep is off from the next start until an administrator turns it on again.
- A reset of a virtio device waits at most 1 second; it waited without an end.

The processor part, and most of the driver parts, come from air/OS (MIT, `THIRD_PARTY_NOTICES.md`). The order, virtio, AHCI and the programs' part are new.

**Mistakes made and fixed on the way.** The order in `docs/POWER.md` stopped the timers second. Every wait with a limit after that needs them, so they stop last now. The first NVMe version took a lock in the thread that puts the disk to sleep and released it in the one that wakes it, which panics; `r5_sleep_gate.h` replaced it, and the other drivers were checked for the same mistake.

**Found by the review, and fixed before the first build.**

- The kernel did not link: `r5_suspend.cpp` and `r5_suspend.S` both became `r5_suspend.o`. The second is `r5_suspend_asm.S` now.
- With the hardware clock on local time, every sleep moved the clock by twice the time zone. The clock is now set from the hardware clock minus the zone, and the hardware clock is not written.
- Writing and removing the mark had no limit, while all programs stood still.
- On the way back each driver call needed new memory, a semaphore and a thread while the disks slept. When there was none, the device was never woken. The threads now exist before the first device stops.
- The EFI loader took the memory for sleep before the memory that starts the other processors. A computer with little low memory might not have started. It comes last now.
- A processor could stop inside an interrupt with a lock held. It stops in the idle loop now. A processor that is started a second time no longer moves its time stamp counter twice, and an answer of the first try is not taken for the second.
- NVMM left the processor's extension on. S3 forgets it, and an Intel processor that has it on does not restart. It is off during the sleep now.
- The press of the power button that wakes the computer also counted as a press for the power service.
- The computer refuses to sleep where the way back cannot work: five-level page tables, no I/O APIC, and a mounted network share or archive ([#5939](https://github.com/r5-operating-system/r5os/issues/5939)).
- A check during a sleep, or a driver that is being added at that moment, could hold the sleep up.
- Writing the disks always counted as done: `sync()` never reports an error. Each volume is written on its own now, and one that fails keeps the computer awake and is named.
- A USB disk had no part in the sleep. Its driver now lets the running operation finish, empties the disk's cache and refuses when that fails. After the wake it waits until the disk is ready before any request goes to it.
- Another USB disk of the same type in the same port was taken for the old one. The serial number, the size and the first 4 KiB are compared now, and for NVMe the serial number, the model and the size.
- A SATA disk that was late after the wake was taken for an empty port, without an error. The port now remembers that there was a disk, and all disks have 15 seconds together to come back.
- When NVMe could not read its namespaces after the wake, the disk driver was left with a pointer to freed memory. That could happen after any reset of the controller.
- A disk behind a USB hub was refused only after the programs had stopped, and USB drivers such as those for Wi-Fi were not checked. Both are checked before anything stops now ([#5942](https://github.com/r5-operating-system/r5os/issues/5942)).
- After a sleep that did not go on, every PCI device got its addresses again while it was working. Only what differs is written now, and the wake signal (PME) of a device is back as it was.
- A virtio device that did not reset was used all the same. That is logged now, and its caller hears it.
- The speed that was chosen for a network card was lost.
- `r5sleep` waited for ever when the power service stopped.
- R5 does not sleep when it was started from a USB disk ([#5941](https://github.com/r5-operating-system/r5os/issues/5941)).
- The QEMU test did not fail when one of its parts was missing.

**Found by the second review of the drivers.**

- A card reader with an empty slot after the wake held everything up for 15 seconds. Then the whole reader was gone until it was plugged in again, and a built-in one until a restart. It is waited for 1 second now, and the USB stack finds the reader again, with the card that is in it. The volumes in its other slots go and come back too.
- A live session from a disc could not sleep: the overlay file systems gave an error when the file system below them had nothing to write.
- Another NVMe disk was refused at the first wake, but not at the second: it was compared with itself. It is compared with the disk of the first start now, and once refused it stays so.
- The NVMe wake needed new memory while the disks slept, and left the comparison out without a word when there was none. All of it exists before the sleep now. For USB and network drivers, which allocate for each transfer, 4 MB is kept free.
- A USB disk that could not be read was called another disk. The serial number is tried three times, and the log tells the two apart.
- A USB network adapter that was pulled out could keep the computer awake.
- The reason named the driver of a USB device, such as `h2generic`. It names the device too now.
- A USB floppy drive that does not answer was waited for without a limit. It has 10 seconds now.
- A SATA disk whose link is up but that stays silent gets one more reset after 5 seconds.
- The QEMU test could miss a line that was still being written. The same was wrong in `exfat-qemu-test.py` and `godot-g2-drive.py`.

**Found by the second review of the kernel part.**

- A hardware clock that was reset during the sleep, or whose battery is empty, would have set the time back by years. The old time stays now, and the log says so.
- A driver that went away did not wait for its own sleep hook when that had run out of its time, and freed what the hook still used.
- While the first processor waited for the others to stop, it handled no messages, and another one could wait for its answer. The sleep was then called off after 1 second. It handles them now, and asks once more before it gives up.
- A processor that was slow to come back could be reset while it held a lock, and the next try then waited for that lock for ever. It is not reset any more once it reached the kernel, and has 10 seconds from there. When it hangs even then, the computer restarts without a log line first, because that needs the same lock.
- The documents said that every wait has a limit. The firmware's own methods have none.

**Found by the first QEMU run** (Jarvis, 24 Dec 2026, on 9a41010519 with main; 1 and 4 processors).

- R5 started, but no sleep happened: "the device 1b36:0010 (0:2.0) has no driver that can sleep". libnvme turned the disk's PCI function on through the old PCI module, and the PCI bus manager took it for an old-style driver without a sleep hook. It uses the module and cookie that `nvme_disk` has now. The compile checks and the host test could not see this. The host test now looks for the old module in every driver that sleeps through the device manager.
- Found while looking for the same mistake: a method of the firmware that writes a device's command register was noted as an old-style driver, too. One that does so in a sleep would have refused the next one. ACPI writes past that note now.
- Nothing refused a sleep while the AMD IOMMU is on (`iommu true`, off by default). It forgets its tables in a sleep and nothing sets it up again. The computer stays awake and says so.
- The same run without the NVMe disk stayed awake, too: "the driver bus_managers/acpi/driver_v1 cannot sleep". Nearly every ACPI device is a node below another one, and the check took the lower one for a driver on a device. The same would have happened next with `bus_managers/pci/legacy_v1`, the note that an old-style driver uses a PCI function (the network card of the test).
- The whole device tree of the QEMU machine and of a normal computer was compared with the check. `acpi_video` and `amd_thermal` have nothing to put to sleep either and no longer refuse. The rule is in `r5_sleep_drivers.h`, and the host test walks both trees with it.
- The check stopped at the first thing that refused. It goes on now and writes a line "sleep: cannot sleep: ..." for every driver and device. The person still sees one reason.
- These fixes ran in the next QEMU test: nothing refused any more.

**Found by the first sleep that was entered** (Jarvis, 24 Dec 2026, on 4932e1d8e6; 1 and 4 processors). With one processor the computer went to sleep and woke, but no PCI device came back. With four it hung before the sleep.

- **No PCI device came back.** The memory window for the PCI configuration is itself set up by a register of the host bridge (PCIEXBAR), and a sleep clears it. SeaBIOS writes it back through that same window, so nothing arrives (`pci_config_writel()` in its `src/hw/pci.c`, called by `pci_resume()`). Every write of the restore went nowhere, every read gave 0, and all drivers said "No error". Linux does not notice: it reads the first 256 bytes of the first PCI segment through the I/O ports 0xcf8 and 0xcfc.
  - Right after the wake, before ACPI's `_WAK`, the host bridge's ID is now read through the window and compared with the one before the sleep. When it is right, nothing is written; that is the normal case on a computer whose firmware does its work.
  - When it is not, the registers that QEMU's reset cleared are written back through the ports (`r5_pci_window.h`). These are PCIEXBAR and what SeaBIOS lost the same way: the address of the ACPI registers, the interrupt routing, RCBA and the SMBus. If the window stays away, the ports are used from then on. If they do not answer either, that is an error.
  - The PCI bus manager waits for the device's own ID; 0 is no answer any more. It reads the addresses back after writing them. A device that did not take them is left switched off, is named in the syslog, and the bus manager returns an error.
- **Hang with more processors.** The scheduler moves the interrupts of a processor that goes away while it holds its big lock. For an MSI interrupt `msi.cpp` wrote a line to the syslog there. That wakes the syslog thread, which needs the same lock. It could also happen outside a sleep, when a processor is turned off or a busy one hands over an interrupt. The line is still written, by a timer a millisecond later.
- Found in the same place: an interrupt that its device cannot move alone (an MSI with several messages) kept that loop going forever, with the lock held. Each interrupt is tried once now, and one that cannot move stays. The scheduler could also choose the processor that was going away.
- **The FreeBSD layer stopped the kernel.** `bus_generic_resume()` was not written, only a panic. Every network driver on iflib (`ipro1000`, `intel22x`, `vmx`) calls it at the end of each resume, so it would have come with a card that works, too. `bus_generic_suspend()` was the same. Both now ask the devices below.
- **Hooks that did not notice.** Every resume hook was read again: what does it look at first, and is 0 or all ones an answer? AHCI compares its version register and fails at once, instead of after 15 seconds. xHCI compares two registers that are never 0, and returns an error when the controller does not start or does not carry out commands. The virtio bus manager looks whether the device shows its status bits, virtio disk compares the size, virtio network the address. PS/2 asks for an answer. The FreeBSD layer looks at the card's ID and whether it is switched on, and at the end whether the interface runs. NVMe, the USB disk and QEMU's display noticed already.
- A device that did not come back is named: a line in the syslog with the number of them, and the reason in "did wake" and in `r5sleep`. The computer slept, so the result is still "no error".
- These fixes ran in the next QEMU test (below).

**Found by the first ten sleeps** (Jarvis, 24 Dec 2026, on d049f623b5 with main and three other branches; 1 and 4 processors). With one and with four processors the computer slept and woke 11 times: nine of the ten rounds, the round with a slow program, and the last sleep that was meant to end in a reset. AHCI, NVMe and virtio disks were written and read back all the time, and both networks answered after each wake. The programs ran again about 1.3 to 1.8 seconds after the start of the sleep, once after 3.1 and once after 21.5. That includes the way into the sleep, but not the time asleep. SeaBIOS lost the configuration window at every wake, and R5 set it up again.

- **The USB disk was taken for another one at every wake**, "a disk with another serial number", and its volumes would have been gone. The compare used the length that the request returned. Over xHCI that is the length that was asked for, 255 bytes, so what was left in the buffer behind the serial number counted too. The length now comes from the string descriptor itself, and an answer that is no string is "not readable", not another disk. The name of a USB device in the reason for staying awake used the same call. The cause is from reading the code and was not measured. The wrong length itself is older and is [#5947](https://github.com/r5-operating-system/r5os/issues/5947).
- **The test said "ok" for a round in which the USB disk had failed.** A round is ok now when no device stayed away and every disk was written and read back again after the wake. The load of a disk stops at its first failure instead of writing the same line thousands of times. It writes two patterns in turn, because a write that got lost was not noticed with one.
- **The desktop stood still for 20 seconds after one wake** (four processors, once in 22 sleeps): "removing the mark did not finish in 20000 ms". In the same 20 seconds a PS/2 mouse, a network link and a USB device were not reported either, and all of it came as soon as the programs ran. The kernel hands its messages for programs to the registrar in memory that both share, with a lock that both take. The registrar can be stopped while it has that lock. Then every kernel thread that has something to report waits for a program that stands still. The cause was found by reading the code and fits all four lines of that log. A later run showed the registrar with the lock (below). Now, when all programs stand still, the kernel looks whether that lock is free. If not, the registrar gets 10 ms to go on, as often as it takes. The syslog then has "the registrar had the lock of the messages".
- **The mark is written before the programs stop, and removed after they run again.** A disk that is late no longer keeps the desktop waiting. In exchange, what programs write between the mark and their stop is not on the disk during the sleep, and a power failure in the moment between the start of the programs and the removal of the mark counts as a wake that failed.
- **In both runs one of the ten rounds did not sleep**: "the thread r5-desktop did not stop". It was starting a program, and that wait ends only when the new program is loaded. The new program had been stopped already. A program that is being loaded now goes on until it is loaded. A thread that is killed may also end, because the end of its program waits for it. That one was found by looking for the same mistake.
- **`r5sleep` said that the computer slept when it had stayed awake at a later step**, so the test called that round ok. The kernel took the result from the end of its own thread, which is always 0 for a kernel thread.
- When a step of the sleep is late, the syslog now names the kernel threads that wait for a lock or for a semaphore of a program.
- **The test of a failed wake tested nothing.** The host reset QEMU, and the guest woke normally. QEMU keeps the shutdown byte of a sleep in the CMOS over a reset, and SeaBIOS then wakes the computer. The host now kills QEMU while the guest sleeps and starts a new one with the same disks.
- These fixes are compiled, and the parts that can run on a host are tested there. They ran in the next QEMU test (below).

**The whole QEMU test passed with four processors** (Jarvis, 24 Dec 2026, on the code of 90cf309bea with main and #5945). The computer slept and woke 12 times: ten rounds, the slow program, and the sleep in which the power goes. After each wake AHCI, NVMe, virtio and the USB disk were written and read back. After the lost power sleep was off, and an administrator could turn it on again. The same run on an installed disk that starts through UEFI (OVMF), with four processors, had no failure either. With one processor all of this worked too, but the test failed on one check, below. The programs ran again 1.1 to 1.2 seconds after every wake, in all three runs, and everything was done after 1.1 to 3.0 seconds. The way into the sleep took 0.1 to 3.2 seconds, most of it for writing the disks. In the UEFI run the syslog had "the registrar had the lock of the messages, let go 1 times" once, and that sleep and its wake were normal. So the registrar can be stopped with the lock, and the fix works. No wake took 20 seconds.

- **"The clock went on 3 s", in two of the ten rounds with one processor**, for a sleep of 5 seconds. The clock was right and the sleep was too short. Until somebody has signed in, the test presses Enter every 15 seconds. QEMU wakes a sleeping computer for every key, and R5 leaves the keyboard on. All rounds under 5 seconds, in both runs, came before the sign-in and none after it. That is from the logs and QEMU's source; the key itself is not in the log. The test now presses no key while the computer sleeps. The check on the clock stays as it was.
- **One line in the syslog at each wake** has the kept time, the hardware clock, which of the two was taken, and the system time before the sleep, right after it and at that moment. A third run (24 Dec 2026, one processor, with the change of the test) passed as a whole: ten rounds of 6 or 7 seconds, no failure. The clock line was in the syslog at all 12 wakes, and the hardware clock was taken each time.

**Limits.** No S0ix, no AMD or Intel parts, no graphics driver of a real computer, no Wi-Fi, no sound. The other limits are in `docs/POWER.md`; what real computers need is [#5940](https://github.com/r5-operating-system/r5os/issues/5940).

**Tested.** Host test `scripts/test-sleep-order.sh` with the address, undefined behavior and thread sanitizers: the order with each step failing in turn, calls that hang or cannot get a thread, a mark that cannot be removed, a processor that answers or starts too late, the clock after two sleeps in five time settings and a hardware clock that was reset, a late hook that still uses its device, the gate in front of a disk with four users, a program that does not answer, what `usb_disk` decides after a wake. It also runs the real `nvme_ctrlr.c` with a controller that is played: another disk is refused at every wake, and a wake asks for no memory. The NVMe code from before the second review fails nine of those checks. The test covers `r5_sleep_order.h`, `r5_sleep_worker.h`, `r5_sleep_gate.h`, `r5_sleep_drivers.h`, `r5_rtc.h`, `r5_usb.h`, `usb_disk_wake.h`, `nvme_ctrlr.c` and the power service. It runs no other driver, and not `r5_sleep.cpp` and `r5_suspend.cpp` themselves. The compile check of the pull request builds and links the kernel, the drivers, the boot loader and `haiku.hpkg`. `scripts/check-smap.py` passes.

**Not tested:** a sleep that is refused, and a real computer.

## 2026-12-24 - Names: the system calls itself R5 in more places

**Problem.** A search of the whole tree found places where a person reads "Haiku" as the name of this system: the boot menu, Tracker, the Terminal, the USB stick on another computer, version texts in Get info, and translations.

**What changed.**

- **Programs.** The debug report has a line "R5 revision". Tracker's warning about a system folder says R5, and its automount choice is "All Be File System disks". The boot menu speaks of an R5 CD-ROM and the previous R5 session. BootManager's menu, Joysticks, Terminal, FontDemo, PoorMan, telnet, `fstrim`, `fatfixname`, `checkfs`, `keymap` and `spamdbm` say R5. Mail signs as "Mail (R5)", as Sendan does. Appsolutely's clock message names Appsolutely. Keyboard's first choice is "Alt (default)".
- **Disks.** DriveSetup proposes the name "R5" for a new Be File System disk. When a start from a CD or stick has to choose between disks, the kernel now prefers one named R5, then one named Haiku (`vfs_boot.cpp`); before, only Haiku had that place.
- **The USB stick and CD.** The volume name is `r5-2026.1-x86_64`, the EFI partition is "R5 ESP", the page on it is R5's own, and a Mac shows the stick without Haiku's leaf (`scripts/generate-volume-icon.py`). The folder KEYS with Haiku's Secure Boot keys is gone.
- **Browsers.** WebPositive starts with two bookmarks, the R5 site and the R5Book, and opens on the R5 site. Haiku's bookmarks and its welcome pages are not installed any more. Aomi's start page has no Haiku tile.
- **DriveSetup.** The start disk no longer has Haiku's leaf, in the list and in the drawing of the disk. It follows the same rule as every other disk: a whole disk shows its own icon, a partition has none, and the pictures for encrypted, read only, shared and virtual stay. The column Parameters still says "Boot". `kLeaf` is gone from `icons.h`.
- **Printer test page.** It shows the pebble in place of Haiku's leaf, drawn with `r5_pebble_bitmap()` in the dots of the printer, at most 600 per inch.
- **Get info.** About 50 of Haiku's files start their version text with "Haiku". One rule leaves that word out for all of them when their resources are compiled (`ResComp1` in R5's copy of `BeOSRules`). Copyrights are not touched. The first build of this kept the old texts in the shared tree: jam does not compile a resource file again when only the rule for it changed. `ResComp` now makes every resource depend on `BeOSRules` itself, so a change of that file compiles all resources again, once.
- **Packages.** The summaries and descriptions of the system's own packages say R5. Vendor, packager and package names stay.
- **Translations.** Haiku's own catalogs say R5 for these texts too, in all their languages (`scripts/catalogs.py`, `docs/TRANSLATIONS.md`).
- **New check.** `product-name` in `scripts/check-pr-policy.py` fails a pull request that adds "Haiku" or "BeOS" to a text a person sees under `distro/`. The exceptions are in `scripts/check-product-name-allow.tsv`, each with its reason.

**Stays Haiku** (owner). `uname`, the names of file types, package vendor and packager, user agents, the printer drivers' version texts, credits and copyrights, "Classic (Haiku)" and Haiku's controls on the Theme page, and HaikuDepot. "Welcome to the Haiku boot loader!" stays as well: the installer knows a loader by it.

**Limits.** DriveSetup proposes "R5" for a new partition only: for a whole disk without a partition table it proposes the name of the disk, and that is not new. An installed system keeps its disk name, its bookmarks and a start page a person chose. "All Be File System disks" and "Haiku's own window decorator." are translated in Dutch, German and French; other languages show them in English.

**Tested.** The changed C++ files pass R5's compiler with `-fsyntax-only`, except `fatfixname.cpp`, whose headers need the real build; the C and assembler files were not compiled. The volume name and the version text rule were run with the real `jam` and `rc`, and the bookmark files with `resattr`. The translation step ran twice on Haiku's catalogs: 78 texts the first time, 0 the second. The tests of the policy check pass. The new dependency was tried with the real `jam` and `rc` in a folder of its own: compiled with Haiku's rule, then with R5's (the texts changed), then again (nothing to do); without the dependency the old text stayed. Built and started in QEMU: the boot menu, `Terminal --help`, `pkgman info haiku`, `fstrim`, `keymap`, `checkfs`, WebPositive and Aomi show the new texts. That build had the old version texts described above. A second build (24 Dec 2026) had both fixes: `version -l` over all files in `apps`, `preferences`, `servers`, `bin`, `add-ons` and `demos` finds "Haiku" only in copyrights, DriveSetup shows no leaf, and Settings (Keyboard, Disk mount), Joysticks and PoorMan show the new texts. Not looked at: the window decorator's About, the debugger's report, a mail's header, the BootManager, the translations. `fatfixname` does not start in the image, and did not before this change either (its library is missing). No page printed, and the stick was not looked at on a Mac.

## 2026-12-24 - Graphics: the desktop can be drawn larger, phase 1 (test setting)

**What this is.** Phase 1 of `docs/design/SCALING.md`: one scale for all screens, drawn sharp by app_server. Programs, windows and `BScreen` keep counting in the same units, so nothing changes for a program. There is no setting yet. `gpu_scale 125`, `150`, `175`, `200`, `250` or `300` in the driver settings turns it on for a test; without it R5 is at 100 %.

**What changed.**

- app_server has a map from logical units to pixels (`R5Scale.h`). A window's buffer has the size of its pixels, Skia draws into it through one matrix, and the compositor puts it on the screen 1:1. Text, lines, layers and masks are made at their real size.
- Shadows, frosted glass, round corners, pointers, drag pictures and overlays grow with the scale.
- input_server moves the pointer in pixels. Filters, input methods and programs get logical units.
- A Vulkan view has its size in pixels. An OpenGL view is enlarged. A `BDirectWindow` draws into memory of its own that is enlarged. A `BWindowScreen` gets the screen at 100 %. A screen shot has the logical size.
- Safe mode, `gpu_draw false` and a desktop that falls back to Painter are always at 100 %.

**Mesa 26.3.2-13.** `mesa`, `mesa_lavapipe`, `mesa_radv` and `mesa_anv` go from `-12` to `-13`. Mesa's window code asks app_server for the size of a Vulkan view in pixels. With `-12` a program makes its images at the logical size, and they are enlarged on a scaled desktop. The packages are on GitHub Releases, with their hashes in `distro/packages/packages.sha256`.

**At 100 %.** A scale of 1 is the identity map, and the drawing, damage and input code return early on it. No bitmap is made larger or smaller and no coordinate is rounded. Two things do run: a Vulkan program asks app_server for the size of its view when it makes a surface or a swapchain, when that size changes, and at most once a second otherwise. The output of `r5-draw-compare` at 100 % is the same, byte for byte, with and without this change (see Tested).

**Found while reading.** `AlphaMaskCache::Clear()` did not reset its count of bytes; it only ran when app_server ended. It now runs when the scale changes, so the count is reset. The 100 % path does not call it.

**Fixed after the review.**

- The first pixel column or row of the screen was not drawn for a window that hangs over the left or top edge at 125, 150, 175 or 250 %: that pixel can lie in unit -1 of the window's own grid. The last pixels had the same mistake where a window is redrawn from the screen's region.
- After a switch to Painter, masks and layers were still made for the scale before.
- A strip of icons drawn cell by cell took colour from the next cell. The filter now stays inside the part that is drawn. At 100 % the old shader is used, unchanged.
- The thread for `BDirectWindow` left its clipping behind in the drawing engine, and locked all windows 60 times a second. It now does that only when there is something to draw.
- The WSI asked app_server at every present while the sizes differed, and at every question about the surface.
- The answer the WSI kept was still used after app_server had signalled another size, so a program could make a new swapchain at every present for up to a second, or stay at the old size after a change of the scale. The signal and a new swapchain now ask again, and a swapchain made with an old size says so at its first present.
- `BDirectWindow`: with only the unit outside the screen in view, a picture that was never filled was drawn.
- Windows that touch could have one pixel of what lies behind them in between, at 125, 150, 175 and 250 %. The compositor now shows the last pixel of the window there once more (owner's choice). A moved window keeps its pixels, and its border can be one pixel thicker in that place. An overlap of one pixel stays. At 100, 200 and 300 % nothing of this runs.

**Limits.** In `docs/design/SCALING.md`, "Known limits".

**Tested.** `scripts/test-r5-scale.cpp` (new, with ASan and UBSan) checks the map for all seven steps: no gap and no overlap between units, every pixel back to its own unit, the edges of a screen, and 100 % unchanged. It also has windows that hang over the edges of the screen, pairs of windows that touch and the spare pixel between them, and the unit a click reports. The changed files of app_server, input_server and Mesa's WSI pass a syntax check with the cross compiler.

**Tested in QEMU** (24 Dec 2026, Lavapipe, 1280x800, an image with #5931, this change at `ab101f3c24`, #5937 and Mesa 26.3.2-13):

- 100 %: `r5-draw-compare` prints the same as on the image without this change, 460 of 508 ok in both. With `--time`, the sum over 254 cases, three runs each: without it Skia takes 13.4 to 13.5 ms and Painter 3.9 ms; with it, over two starts, Skia 13.3 to 14.3 ms and Painter 3.8 to 4.0 ms. That is no more than the runs differ among themselves.
- 125, 150 and 200 %: Sign in, the desktop and Deskbar. Settings at 125 and 150 %, the Deskbar menu with glass at 150 and 200 %. Text and lines are sharp. Icons are enlarged bitmaps until phase 3.
- 150 %: a window dragged past the left and the top edge leaves no lines behind. VulkanTeapot draws at the pixels of the screen, and WavePebble 3D works.
- Two screens at 200 % (`qemu-multiscreen.py`): the script ran to the end, and a window over both screens is drawn on both.
- Seen at 200 % on 1280x800, which is 640x400 units: the Deskbar menu has too little height, and "All apps" lies over the name in the account strip. Noted for phase 2 in `docs/design/SCALING.md`.

**The spare pixel between windows, in QEMU** (24 Dec 2026, Lavapipe, an image with `main`, this change at `65aa6862da`, #5931, #5937, #5935 and Mesa 26.3.2-13; the control is the same branch before `70056f5594`):

- 150 %, two windows that touch in units, content 261 units wide, left at 20 and 22: the control shows one pixel of what lies behind at x = 426 and 429, the places `r5_scale_map` predicts. The new image has no gap there.
- 150 and 125 %, content 260 units wide, eight positions: no gap. At 150 % the control has none either, as the map predicts, so that part proves nothing by itself. At 125 % there was no control.
- 150 %, a third window with a glass tab dragged over the touching windows and away again: the seam stays closed in every row, and nothing is left behind.
- 125 %, a window against the right edge and one against the bottom edge of the screen: drawn up to the last pixel. There was no control.

**`r5-draw-compare --scale` counts fewer cases as ok than before:** 211 to 192 at 1.25, 259 to 178 at 1.5 and 328 to 286 at 2. At 2 both lists were compared: 51 cases went from ok to FAIL and 9 (clipping) from FAIL to ok. None of the 51 is a fault. The set compares with Painter under a transform, which leaves out Painter's own rules for 100 %, and Skia now follows those at every scale. `docs/design/SCALING.md`, "The compare set at a scale", explains each group and how it was checked. The tool now prints that it is not a pass line. The lists at 1.25 and 1.5 were not compared case by case.

**Not tested:** 175, 250 and 300 %, touching windows while one of them opens or closes, a real GPU, a real computer.

## 2026-12-24 - Design: windows snap to halves and quarters of the screen

**What.** `docs/design/SNAP.md`, with a mockup in `docs/design/snap-mockup/`. It describes dragging a window to an edge or corner, the bar with layouts at the top edge, Windows key + arrows, one rule for the screen without the Deskbar, the drawing with a GPU, without one and in Safe mode, and the box Windows in Settings ([#4878](https://github.com/r5-operating-system/r5os/issues/4878)). The owner made four choices on top of those in the issue.

**Found while reading, not changed.** `BWindow::Zoom()` puts a window under a compact Deskbar at the top right, and under a vertical Deskbar that is always on top. The keys that #3741 asks for, Ctrl+Alt+arrows, already switch workspace. Windows key + arrows is used by Stack & Tile and by text fields; the design says what each of them does afterwards.

**Limits.** A design only: no code, no build, no test. The speed of the glass preview on Lavapipe is not measured.

## 2026-12-24 - Installer and updates: R5 recognises its own boot loader again (#5930)

- **Problem:** `r5_is_haiku_loader()` (`distro/storage/SystemCheck.cpp`) looked for the text `Haiku Boot Loader`, the title of Haiku's boot menu. R5's own boot menu (`text_menu.cpp`, 7 Dec 2026) does not have that title, so R5's loader no longer held the text. By reading the code, not tried on a computer: the update service refuses a new loader ("belongs to another system") on a computer without `EFI/R5`, the Installer counts the EFI partition as one with another system, and it keeps the old R5 loader as `BOOTX64_old.EFI`.
- **What changed:** the function also accepts `Welcome to the Haiku boot loader!`, which `main.cpp` of the loader logs at the start, in Haiku's loader and in R5's. The old text stays, for loaders that are already on disks. That log line must not be renamed.
- **New check:** `scripts/check-loader-mark.py` reads the texts from that function and looks for them in the built EFI and BIOS loaders. `jam-r5-raw.sh` runs it after every image build and fails when a loader holds none of them.
- **Tested:** the function itself, compiled on Linux with a stand-in for `BFile` and AddressSanitizer: both texts at every place around the 64 KiB block border, at the start and at the end, a text that is cut off, other files, an empty and a missing file. The check on made-up loader files: passes with the text, fails without it and without a loader. Then on a real image (24 Dec 2026): the build prints `ok loader mark` for the EFI, BIOS and PXE loaders. In QEMU the Installer put R5 on the partition of an R5 that was already on the disk: it saw no other system, logged `Loader: removed the previous Haiku family loader: No error`, and left only `BOOTX64.EFI` in `EFI/BOOT`. That disk then started through UEFI, to Sign in with the new account. Not tested: the update service.
- **Limits:** only x86_64 loaders are checked, the only ones R5 builds now.

## 2026-12-24 - BFS: a write that stops early no longer cuts off the end of a file

**Problem.** A write into an existing file could cut off data that it never touched ([#5924](https://github.com/r5-operating-system/r5os/issues/5924)). Example: a file of 100 KB and a write of 200 KB at its start, which a signal stops after 10 KB. The file was then 10 KB.

**Cause.** `Inode::WriteAt()` makes the file larger first and writes then. When less was written, it took the size back to where the data stopped, also when that was before the old end. The code came with a port; Haiku's `WriteAt()` does not have it.

**What changed.** The size never goes below what it was before the write. The same block and its neighbours had more of this kind:

- An attribute kept the larger size when its write stopped, with old contents of the disk in the rest. It now gets its size back in the transaction of the caller.
- A write behind the end of which nothing was written kept the zeros in front of it. The file now stays as it was.
- `ftruncate()` to a larger size that was stopped left the file at the new size, with old contents of the disk behind the zeros. The file gets its old size back.
- When the log could not be written while `ftruncate()` made a file larger, the call never returned: the file had its old size again, and the zeros behind the end were tried forever. They are only written now when the size was set, and `FillGapWithZeros()` ends when nothing can be written.
- Opening a file with `O_TRUNC` waits for a write that is making it larger, as `ftruncate()` did already.
- A failure to take the size back is logged and reported.
- A failed write says 0 bytes, not the length that was asked for.
- When an attribute could not be moved out of the inode, the wrong attribute was removed: the one that needed the space. Moving an attribute and making a long symbolic link also fail now when only a part was written.
- Removing the right attribute showed another fault. That inode was made and removed in a transaction that was then undone, and it stayed in the list of removed inodes after its memory was freed. The next deleted file wrote into that memory. `Inode::TransactionDone()` now clears `INODE_DELETED` for an inode that never came to exist.
- `checkfs` had the same fault already: a file of a wrong type that it removed stayed in the list. `bfs_remove_vnode()` now takes it out.
- The size index is updated in a transaction of its own after the size was taken back. Without that, a volume without a size index kept the large size: `Index::UpdateSize()` returns `B_BAD_INDEX` there, and that dropped the whole undo. An index change that fails half way is not written.
- The zeros that `ftruncate()` or a write behind the end adds are only stopped by a signal that ends the program (`file_cache.cpp`). Otherwise a program with a fast timer that tries again after each signal might never get there.

**The last page.** `VMCache::Resize()` clears the rest of the last page when a file gets smaller, and a file that grows writes its zeros from the old end on. Nothing had to change there. The host test makes every file larger afterwards and finds zeros.

**Limits.**

- While a write makes a file larger, another program can read the new part before the data is there, as before.
- Not fixed, all in `main` already ([#5929](https://github.com/r5-operating-system/r5os/issues/5929)): a possible deadlock when a mapped file gets smaller, a possible panic in `block_cache_discard()`, index errors that other callers ignore, and a wrong count of free blocks after an aborted transaction, until the next mount.
- FAT has other faults at the same place: [#5926](https://github.com/r5-operating-system/r5os/issues/5926). Two programs that append to one file: [#5927](https://github.com/r5-operating-system/r5os/issues/5927). Both not fixed here.

**Tested.** Host test `scripts/quality/host-tests.py --only bfs` with the new `bfs-short-writes.cpp`: 23 writes into files and 20 into attributes that stop before, at and behind the old end, in the zeros, or with an error. It compares contents and size, also after a new mount and after the file was made larger, and runs `checkfs`. The old code fails it (10000 bytes, not 100000), and hangs in the new test for a full log. More host tests: an attribute that cannot be moved during a rename, `checkfs` removing a file, and a file that is cut to nothing and written again, with and without a size index. The first version of this change fails all three (the first two with a use of freed memory). `Inode.cpp`, `kernel_interface.cpp` and `file_cache.cpp` compile with the cross compiler for x86_64. New guest test `distro/tests/kernel/short_write_test.cpp` with `scripts/bfs-short-write-guest.sh`: in QEMU the image from before this change fails it (a file of 1 MB is 40 KB after the write, and an attribute is too large), and the new image passes, also after a new mount, with every count of `checkfs` at 0. The first version of this guest test found nothing on either image: it made the memory `PROT_NONE`, and the kernel can read such a page of a program. It now unmaps the memory. **Not tested:** no hardware. No test reaches the wait of `O_TRUNC`, a failure to take the size back, the length of a failed write, a long symbolic link of which a part was written, or an index change that fails half way. The timer in the guest test stopped 0 of 12 writes, so a signal during a write or `ftruncate()` was not really tested. ARM64 and RISC-V were not compiled.

## 2026-12-24 - exFAT: read-only files copy, Windows folders stay writable (RenkuOS/Source PR 1309, second round)

- **Problem:** RenkuOS's port of R5's exFAT write code got more commits and two more reviews after #5451 (DruSatori, automated, 17 Dec; Coldfirex 19 Dec). Each was checked against R5's driver on `main`:
  - `exfat_write()` refused every write to a file with the read-only attribute, also through the descriptor that created it. `cp` and `tar` create a read-only file with `open(O_CREAT | O_WRONLY, 0444)` and then write it, so they left empty files. Present in R5.
  - `Inode::Mode()` took the write bits away from a folder with the read-only attribute. Windows sets that bit on a folder it has customised (desktop.ini), so such a folder showed as read-only. Present in R5.
  - The gap between the valid data length and a write past it was a `size_t`. On a 32-bit target a gap of 4 GiB or more is cut short and the rest reads back old disk data. R5 builds only 64-bit targets, where it does not happen; changed anyway. A file cache write that moved nothing also ended the zeroing without an error while the whole gap was counted as valid.
  - A name that does not fit the `read_dir()` buffer was logged as an error (`906a1f445c`). Not present in R5: since #5451 `GetNext()` returns `B_BUFFER_OVERFLOW` before the log line. This branch had ported that commit anyway; the port, its snippet and its credit are out again.
  - Not present in R5: the lost valid data length after `touch`/`chmod` (RenkuOS `3ff1d4e17d`, R5 has it since 14 Dec), the quadratic block discard (`519f42e858`: R5's `exfat_transfer.cpp` caps the pass at 256 KiB before it discards), and the looping FAT chain (`5d10a2cb31`: R5's `Inode::CheckChain()` with `exfat_chain_loops()` does the same, bounded by the file's cluster count). `exfat_host.cpp` and its guest script: R5 builds the host tool in `scripts/exfat-write-test.sh` and `scripts/exfat-qemu-test.py`, and `scripts/exfat-guest.c` is in the tree.
  - The automount question (DruSatori's blocker): exFAT declares no `B_DISK_SYSTEM_SUPPORTS_WRITING`, so the mount server mounts it read/write without asking. The owner chose on 19 Dec 2026 that exFAT is mounted like FAT, without a question, so nothing changes here. FAT itself still asks until [#5363](https://github.com/r5-operating-system/r5os/pull/5363) is merged; only then are the two the same. The uid/gid mount arguments (`r5_owner_parameters()`, `Volume::SetOwnerFromArgs()`, uid 0 callers only) were checked and are right.
  - `civil_from_days()` in `exfat_update.cpp` is Howard Hinnant's public-domain date algorithm and was credited only in a one-line comment.
- **Problem, older faults in the same code** (two independent reviews of this pull request, 24 Dec). Each was shown with the new host test on the old driver first:
  - Data written through `mmap()` past the valid data length was lost: `exfat_write_pages()` wrote the pages but never moved the valid length, so the file read as zeros after a remount. A `write()` further on went over the mapped data with zeros.
  - One bad sector in one file made the whole volume read-only at the next `sync()`, and the files after it were not written. `close()` and later `sync()` calls on a volume that had become read-only said that all was well.
  - A write that failed or was short left the file at the full new size, so the next append left a part with zeros in the middle.
  - With `O_NOCACHE`, and for 64 KiB or more when memory is low, `exfat_device_transfer()` and `exfat_zero_past_valid()` used `memcpy()` and `memset()` on the memory of the program: a fault with SMAP. `O_NOCACHE` also left the cache of the file off after a close.
  - `exfat_write_stat()` checked no permission: `truncate()` emptied a read-only file for anyone, and anyone could change its mode and times.
  - A copy got the current time: `cp -p` sets the time on the open file, and the commit at close replaced it.
  - A name with half a surrogate pair, which other systems allow, ended the listing of its folder.
- **What changed:** `exfat_write()` checks the descriptor's open mode instead of the attribute; `exfat_open()` already checks the permissions, and its `O_TRUNC` path no longer checks the attribute a second time. Root (uid 0) can now write and truncate a read-only file, as on BFS; people at the desktop are refused at open as before. `Inode::Mode()` applies the attribute to files only (the Linux driver behaves the same way, its code was not used), and `exfat_write_stat()` leaves a folder's attribute alone on a chmod. The gap is no longer written through the file cache (see the next point). Hinnant's function is in an SPDX snippet with a link to the source; `THIRD_PARTY_NOTICES.md` gets an exFAT section (Hinnant, and the RenkuOS code by Akakor and Janos Szenfner that was already in the driver) and `docs/LICENSING.md` says the same. License info (`distro/about/licenses.txt`) gets a "Date algorithms" entry and the RenkuOS entry names the exFAT fixes.
- **What changed, the older faults:**
  - `exfat_write_pages()` moves the valid length, and first zeroes on the disk what lies between it and the page. The other way, zeros through the file cache when a file grows, as FAT does, writes 8 GB for an `ftruncate()` to 8 GB, and does not help files that another system left with a shorter valid length. Now a file that grows costs nothing until something is written at its end; the part before it is zeroed then (see the third review for who does that). The new valid length goes to the disk with the commit, after the data, so a stick that is pulled half way never shows old data.
  - `SyncOpenInodes()` makes one pass over all open files and returns the first error. Only a missing disk makes the volume read-only there. An error in the FAT, the bitmap or a folder still does (exFAT has no journal). While a file could not be written, `sync()` writes the rest and leaves the volume marked as not clean. `close()`, `fsync()` and `sync()` return an error when a volume became read-only with changes that are not on the disk.
  - A write that failed or was short takes the size back to the end of what was written, or to the old size.
  - A transfer with the memory of a program goes through a kernel buffer of 64 KiB and `user_memcpy()`. `O_NOCACHE` works for a new file too, and closing the file turns the cache on again, as on BFS. `scripts/check-smap.py` missed this because it followed areas, ioctl buffers and system call arguments, and not the `iovec`s of file system hooks; it does now, and finds exactly the three old places.
  - `exfat_write_stat()` uses `check_write_stat_permissions()`, as BFS and ext2 do. A chmod that changes nothing (a folder, or the same read-only state) stays allowed for everyone. On a stick that belongs to someone else, copying ordinary files with `cp -p`, `tar` and Tracker works as before. A read-only file is copied with its contents, but it does not become or stay read-only by a chmod, and its time cannot be set: `cp -p` and `tar` report that, Tracker ignores it. `ftruncate()` on a file that was created read-only is refused, as on BFS.
  - A time that was set after the last write stays.
  - Half a surrogate pair is listed as U+FFFD, and a lookup by that name finds the file, so every program can open, rename and delete it. Of two names that differ only there, the first is taken. The same for a volume name.
- **Problem, third review** (of `a64e75a98d`, 24 Dec). The first two lose data and need two threads:
  - `VMCache::_FreePageRange()` takes a page that is being written out of the cache and nobody waits for that write. After a truncate and a new `write()` at the same place, the old page could reach the disk last, over the new data. After a truncate and a grow, old data came back.
  - The commit wrote the new valid length while the page writer still had pages of the file: `file_cache_sync()` skips busy pages. The same happened with a modified page that another program was reading at that moment.
  - `sync()` on a disk that fails could take 30 s for each open file. It also went on with files that were made meanwhile.
  - A gap of many GB was zeroed in one page write. Nothing could stop it, and the page writer of that disk did nothing else.
  - An `ftruncate()` that failed could leave the file longer. Growing a file of 8 GB - 1 by one byte wrote 8 GB.
  - Data written through `mmap()` past the valid length was not committed when the file was closed before `munmap()`.
  - An unmount by force that lost file data marked the volume clean. The page write path allocated memory. A page past the new end was reported as an error.
- **What changed, third review:**
  - A shrink waits for the pages that were taken out (`file_cache_wait_for_removed_pages()`), and the commit for every busy page (`vm_page_write_back_range()`). Both are for all file systems, see `docs/KERNEL.md`. Both wait with the inode's `WriteLock()` only, which the page writer never takes for that file.
  - `write()` past the end fills the gap itself, 256 KiB at a time, and gives the lock back between. A signal ends it with `B_INTERRUPTED` and the file has its old size, unless another program has used the file meanwhile. Deleting the file ends it too, but not when the file was already deleted before the `write()`: that is how temporary files work.
  - For `mmap()` the page writer does 1 MiB for each page write and then takes other pages. When the file is deleted and nobody has it open, it stops. While a program still has the deleted file it goes on, because that program can still read the data.
  - `sync()` stops for all files after 30 s without a write, and at the highest inode number there was at its start.
  - The commit writes the part below the valid length even when the part behind it fails. `close()` does not wait for a large `mmap()` gap: the page writer goes on, and the next `sync()` commits it.
  - The bounce buffer is allocated at mount. The exception for `iov_base` in `check-smap-allow.tsv` counts for one function only.
- **Problem, last review** (of `c54b8f6ed1`, 24 Dec), all from writing a page in parts, in kernel code that every file system uses:
  - The page writer went on without a sleep after a page that it wrote in part. When `fsync()` took that page, or the file was cut or deleted between two parts, no run came that ended this, and the page writer used a whole CPU from then on.
  - Who waited for such a page got it back only when the whole gap was filled: the page writer had it again before the waiting thread had the lock. `close()`, `fsync()` and `sync()` could not be stopped, and `close()` held the lock of the file.
  - `msync(MS_SYNC)` could return without an error while the page was still not on the disk. `fsync()` and `sync()` on every file system skipped a modified page that another program was reading.
  - Found while checking the loop, and there before this pull request: while programs wait for a slow disk, the page writer of every other disk with nothing to write went round without a pause.
- **What changed, last review:** the page writer goes on at once for one round only. It pauses for 1 ms after a page in parts, and for 100 ms when only other disks are behind. A thread that waits for such a page a second time looks for a signal and at the 30 s limit of `sync()`; for ordinary pages it does not, so a commit that is right is not refused. `msync()`, `fsync()` and `sync()` use the same function as the exFAT commit. `msync()` now returns the error of the disk instead of always an I/O error, and `B_INTERRUPTED` for a gap that a signal stopped. `close()` returns without an error when a `mmap()` gap is not finished; the entry on the disk then says only what is there.
- **Origin:** the first three fixes (read-only files, customised folders, the gap) were written for R5 on 19 Dec from the review texts of PR 1309. RenkuOS published its own fixes for them the same day: `c0c6387819`, `2996f0dafe` and `c5394e0976`. Those commits were not opened for this work, and the code was written separately.
- **Tests added:** `scripts/exfat-host/vfs` runs the whole driver on the host, below a small VFS with a file cache, on a disk that can fail, and with program memory that faults on a direct access (22 tests, part of `scripts/exfat-write-test.sh`; the driver before the first round of these fixes fails 9 of the first 12, and `a64e75a98d` fails the 10 that came with the third review). A page can stay with the page writer there while the test goes on, another program can come in between, and after each step the test checks that the valid length on the disk covers no old data. `scripts/exfat-guest.c` and `exfat-guest.sh` first fill the free clusters with random data, and check after a remount: a gap, `mmap()`, `mmap()` with a write further on, `O_NOCACHE`, the rights of a person who does not own the card, the times of `cp -p` and `cp -a`, and a file that one thread cuts and writes while another one syncs it. For a page at the end of a 12 MB gap they call `fsync()`, `ftruncate()`, `unlink()`, `close()` and `msync()` while the page writer works on it, then check that the page writer threads use less than 0.2 s of CPU in a second, and print that time and the time of `close()`. `scripts/exfat-qemu-test.py` fails when a step has no "ok" line. Earlier: `scripts/exfat-guest.c` steps `ro-create` (0444 file written through its creating descriptor, mode without write bits, read back), `ro-folder` (a folder with the read-only attribute is writable and takes a new file) and `sparse` (one byte at 1 MiB + 5 into an empty file, the gap reads back as zeros). `exfat_host seed` plants the folder `Custom` with the read-only attribute.
- **Limits:** a bad sector in a gap keeps the data behind it from being written, because exFAT has one valid length and cannot leave out a part; `close()` and `fsync()` return the error. A `write()` over a large gap that signals keep stopping starts again from the beginning each time, so with a timer signal that comes faster than the gap is filled it never ends by itself. A page that a program changes again during `fsync()` or `msync()` is written a second time, alone, so on a large mapping that is written all the time these take longer than before. In a file with a bad sector the valid length is not moved at the next commit, so what was added since the last good one reads as zeros after a remount; `close()` and `fsync()` return the error. A short write is only in the host test. A gap of 4 GiB or more was not tested (the QEMU card is 32 MiB). A folder customised on a real Windows machine was not tried; the seed plants the same attribute.
- **Tested:** `scripts/exfat-write-test.sh` in WSL on this worktree: clean, with `mkfs.exfat` and `fsck.exfat` 1.3.2: driver test, bounds test, volumes with 4, 32 and 128 KiB clusters and 4 KiB sectors, the 22 tests of the whole driver (with the address and undefined behaviour sanitizers, each disk checked with fsck), and the power cut. All driver files and `exfat-guest.c` compile with the x86_64 cross compiler. The changed kernel files compile with it too, and `scripts/test-page-write-retry.cpp` passes; it runs the rule for the sleep of the page writer that the kernel uses, in a model of the loop, and fails without the last fix. No test shows that `msync()` has the page on the disk when it returns: the guest step compares after a normal unmount. The host test has one real thread and plays the others at chosen points, so it shows these cases but does not search for races; the kernel functions themselves are stand-ins there. In QEMU (KVM), with `scripts/exfat-qemu-test.py` on a built image, once with an IDE disk and once with virtio: 55 steps ok each, and `fsck.exfat` finds nothing, also not after the pulled card. A disk that fails and the 30 s limit of `sync()` are only in the host test. No hardware.

## 2026-12-24 - Install medium: Restart and Shut down in the bar of the welcome screen work

**Problem.** On the install medium, Restart and Shut down in the bar at the top right did nothing, without a window or a message ([#5915](https://github.com/r5-operating-system/r5os/issues/5915)). Seen in QEMU on the images of 20 and 24 December.

**Cause.** Deskbar first asks Sign in whether other people are signed in. To find Sign in, a program asks launch_daemon. Sign in is a job of a target that starts with Try R5, and launch_daemon kept the question until then. So Deskbar waited and never asked the registrar. For a service in that place launch_daemon already said "not there"; for a job it did not look. That was found by reading and with a host test. The waiting Deskbar itself was not looked at.

This is most likely also why the recovery bar did nothing in build w25: the entry in `docs/changelog/2026-W50.md` says that the reason in the registrar was not found. Recovery has had its own way since then.

**What changed.**

- launch_daemon keeps a question about a job as long as the job is still going to start: it is being started, its event or the event of its target is still to come, or it waits for a job that it requires. Otherwise it answers at once that the job is not there. This replaces the narrower rule of #5895 for a job that has ended.
- Who already waits gets that answer too when the job is turned off or removed, or when the job or its target is skipped because of its conditions.
- When a job started, only the first of the jobs that waited for it was started after it. The list was never shortened, as its comment says it should be. No launch file of R5 has such jobs.
- After an installation, closing the installer's window restarts the computer. Shut down closes that window too, so it would have restarted. It now shuts down.
- The installer does not open the welcome screen again when it is closed by a restart or a shut down.

**Who else waited.** media_addon_server asks for Sign in when it starts, so on the welcome screen it stood still until Try R5, and in recovery for good. Settings, the host name, the network, repositories, the screen lock and `r5-machine-file` ask in the same way, but only run for a person who is signed in, or as root by hand. An application that is itself such a job, and is started in another way, asks for its own port and waited too. They all get an answer now, without a change of their own.

**Limits.** A question about a job that waits for an event still waits for that event, as at every start for Sign in until the disks are mounted. When a job that another one requires fails to start, a question about the second one still waits; no program asks for such a job. While the installer writes, Restart and Shut down first ask whether to stop the installation, and after that the shut down window waits for the person.

**Tested.** New host test `scripts/test-launch-job.cpp` with the real `Job.cpp`, with ASan and UBSan; ten of its checks fail with the rule of #5895. The changed files compile with the cross compiler. In QEMU, on images of 24 December with this change:

- Restart and Shut down work on the welcome screen and on "Before you install".
- A finished installation restarts by itself after 10 seconds. Shut down during that countdown turns the computer off, and it stays off (twice).
- The installed R5 starts to Sign in and signs in. Restart from the Deskbar and Shut down on Sign in work there.

**Not tested:** a real computer.

## 2026-12-24 - Settings: a locked page says so, and a click on it opens the prompt

**Problem.** With the lock closed, most pages that need an administrator were gray and said nothing about it ([#5246](https://github.com/r5-operating-system/r5os/issues/5246)). An administrator starts locked too, so everyone met this. The menus on Display and Connections did not even turn gray: they opened, and the choice was then refused.

**What changed (owner's choice, options A and B).** While something on the open page or tab waits for the lock, "Click the lock to make changes." stands beside the lock. A click on a part that is gray because of the lock opens the administrator prompt. A Yes only unlocks; what was clicked is not done. A part that is gray for another reason does not react.

- `libr5ui` has new calls in `<AdminLock.h>`: `r5_admin_mark_locked()`, `r5_admin_enable_locked()` and three small ones (`docs/LIBR5.md`). The mark is a message filter of the view itself. Settings used to keep a list of pointers to the controls it had grayed; that list is gone.
- `BSettingsWindow` does the same, so Media has the line and the click as well.
- `SettingsWindow::_DisableLocked()` only knew `BControl`. A `BMenuField` and a `BSpinner` are not one; both are gray now.
- The lines of their own on Date and time, Sound, Accounts and Media are gone.
- Bluetooth no longer tells an administrator that only an administrator can turn it on or off.
- The tabs of Software update can be used while the lock is closed.
- Refresh on Discovery stays gray after a search while the lock is closed.

**Mistake, found in QEMU.** On Connections with an automatic address, a click on Address opened the prompt, and after a Yes the field was still gray. `ConnectionsView::_UpdateEnabled()` returned early while the lock was closed, so the window found the fields enabled and marked them. It now says what is usable in both states, and nothing of a card is usable when no card is selected. The same search found three more:

- Display: "Make this my main screen" and Apply were set without looking at the lock, so a mark could stay on a control that was gray for another reason.
- Discovery: a service that was shown while the lock was closed, and not when it opened, stayed gray when it was chosen again. A service chosen with the lock closed was active for up to two seconds.
- Bluetooth without a radio showed the line, although the switch has nothing to turn on. The switch is gray there now, with the lock open too.

**Tested.** QEMU, light mode, on the version before these four fixes: Display (No, Yes, a double click, locking again), Date and time, Power, Sound, Information, Printers, Bluetooth, Accounts, Refresh on Discovery, and Home and the category pages without the line. **With the four fixes (lead, 24 Dec 2026, QEMU), light and dark:** on Connections with an automatic address a click on Address does nothing and one on Renegotiate opens the prompt; Discovery, Display and Date and time are gray with the line, and work after a Yes. **Not tested:** Software update, Media, Bluetooth with a radio, and two screens.

**Limits.** The translations of the removed and the new line follow with the next catalog export. The Screen program keeps its own lock bar.

## 2026-12-24 - Graphics: the desktop keeps working after a GPU hang

**Problem.** After one GPU hang the desktop left the GPU for the rest of the session, on AMD and on Intel. After two hangs on Intel app_server crashed and the desktop stopped in the debugger ([#5907](https://github.com/r5-operating-system/r5os/issues/5907)).

**Cause of the crash.** `Painter::Bounds()` computed `width() - 1` on AGG's unsigned width. A window without a buffer has the width 0, so its bounds were 4294967295 wide, every region was inside them, and `DrawingEngine::FillRegion()` wrote through a NULL row.

**Cause of leaving the GPU.**

- AMD: libdrm gives every device of a program the same open file. After a reset the kernel makes no context for that file any more, and app_server keeps its old device, so `vkCreateDevice` failed for the restart every time.
- Both: one hang is reported by several threads. A report that came after the restart was counted against the new device and used up the next step of the ladder. A drawing run that the ladder itself had stopped was reported as the failure "draw".
- The compositor also took things along to the new device: the frame it was waiting for, "the GPU is busy", and the buffers of a compare (`gpu_debug`).
- A restart that ended on Lavapipe did not count as Skia CPU, so a failure there tried Skia CPU once more.

**What changed.**

- A Painter without a buffer has no bounds and fills nothing. A buffer that cannot be used no longer leaves the one before in place, and a clip region set in between is used. `ReadBitmap()` and `CopyRect()` had the same subtraction and now stop when the buffer has no pixels.
- Each failure names the device it happened on; one of an earlier device is logged and dropped. The rule stays: one restart, then Skia CPU, then Painter.
- libdrm 2.4.134-12: a new device does not share an open file that a reset lost.
- The log tells the causes apart: who saw the failure and on which device, why the GPU did not come back, and the result of `vkCreateDevice`.

**Tested.** On the host, with the real `Painter.cpp` (`scripts/test-painter-detached.sh`): the old file fails five of the six cases, one with a segment violation; the new file passes all six. The libdrm host test gets a file of its own after a reset; without the patch it gets the lost one. The changed app_server files compile with the cross compiler. **In QEMU (lead, 24 Dec 2026):** the five forced failures of `scripts/gpu-ladder-guest.sh` all pass: the desktop goes on, on Skia CPU or on Painter, without a crash. **Not tested:** staying on the GPU after a hang, on AMD or Intel; that needs a GPU.

**Limits.** The Intel log does not show whether the new device failed as well after the first hang. If it did, the log now says so (`device 1`).

## 2026-12-24 - Settings, Discovery: FTP, SSH and Telnet are in the list again (#5911)

**Problem.** The list "Shared from this computer" was empty. The log said for each add-on in `add-ons/Network Settings` that `BNetworkSettingsAddOn` could not be found, so none of them was loaded.

**Cause.** In Haiku these add-ons find their classes in the program that loads them, the Network program. Since 25 November the Settings pages are add-ons, and the classes went with the Discovery page. The runtime loader skips add-ons when it looks for a symbol (`find_undefined_symbol_add_on()`), so what is in a page is not there for an add-on that the page loads. A library that only the page links does not help either: `load_add_on()` makes it visible to that page alone.

**What changed.**

- `NetworkSettingsAddOn.cpp`, `ServiceView.cpp`, `ServiceListItem.cpp`, `InterfaceAddressView.cpp` and `IPAddressControl.cpp` are built once, in the new `libr5networksettings.so` (`distro/network/settings`, both images). They are no longer built into the Network program, the Discovery page or (the address field) the Connections page.
- The add-ons link that library instead of the Network program. All nine Jamfiles are changed, also those of the VPN and dial-up add-ons, which are not in the image.
- The Discovery page opens the library for every image, so an add-on built for Haiku, which expects the classes in the program, loads too.
- The texts of these views have a catalog of their own, `distro/catalogs/libs/r5networksettings`. The Dutch, German and French translations are the ones Haiku and the Discovery page had.

**Tested.** The library, the seven add-ons of the image and the two pages were compiled and linked outside the build. With `nm`, every symbol they need is in a library they link. `BNetworkSettings` is only in `libbnetapi.so`, and `BNetworkSettingsAddOn` only in the new library. `apply-networksettings.py` was run twice on a copy of the files it changes. The lead then opened the page in QEMU: the three services are in the list and the button turns them on and off.

**Also fixed: on/off in the list, and Revert.** In that QEMU run the list still said "off" and Revert stayed gray after a service was turned on. The page asked net_server at the moment the settings file changed. net_server reads the file at that same moment, so its answer was still the old one, and it told nobody when it was done. A program can now ask net_server to say so (`kMsgStartWatchingServices` and `kMsgServicesChanged` in `<NetServer.h>`). The list, the button, Revert and "Recently changed" are all worked out again when that notice comes.

A service that does not start now shows "off". Three faults in net_server hid that:

- A program that could not be started still counted as running.
- When sshd ended by itself, nothing noticed. net_server now waits for the process of such a service and sends the notice when it ends, also for a service that is started with the computer.
- A service that got only some of its ports was dropped but kept them open, so a second try failed too.

`Services.cpp`, `Services.h` and `NetServer.h` are now copies in `distro/rest`. **Tested:** the changed files compile with the cross compiler. **In QEMU (lead, 24 Dec 2026):** Telnet and SSH show "on" right after Enable, Revert turns both off and is gray again, and SSH is still on after a restart. With a mistake in `sshd_config` it shows "off" after the restart. The address fields on Connections take a manual address, keep it after Apply, and Revert goes back to automatic. **Not tested:** a service that is stopped with `kill`, and the VPN and dial-up add-ons, which are not in the image.

## 2026-12-24 - Settings: the list always scrolls visibly, and gray parts are gray (#5912)

**Problem.** Four small faults, seen in QEMU: a text on Discovery with one word per line, a list at the left that sometimes had no scroll bar, spinner buttons on Display that stayed dark while the lock was closed, and date and time fields that did not look disabled.

**Causes and changes.**

- Discovery: the text about .local names shared a row with two buttons in a box a third of the page wide. It has a line of its own now, above the buttons.
- The list at the left: `SettingsList` hid and showed its bar itself, in `UpdateScrollBar()`. That was called after a click in the list, a search and a resize, but not when a card on Home, a tag or `--page` opened a page and unfolded its category. The list is now in a `BOverlayScrollView`, as the lists on the pages, and that code is gone. The bar shows while the list scrolls and while the pointer is at its edge.
- Display: `SpinnerButton::Draw()` works out a paler colour for a disabled button, but uses it only for the arrow styles. The plus and minus were always drawn in the normal text colour. They are gray now when the button is disabled, in every program, also at the end of a spinner's range.
- Date and time: Haiku's `DateEdit` and `TimeEdit` never looked at `IsEnabled()` when they drew. `DateTimeEdit.cpp` is now a copy in `distro/rest`; a disabled field has the gray text and background of a `BTextControl`, and its arrows are gray too.

**Tested.** The four changed files compile with the cross compiler. In QEMU (the lead), light and dark: the list and its scroll bar, the text on Discovery, the gray plus and minus, the gray date fields, and typing a date.

**Added after that run, both seen in the dark mode:**

- Display: dark strips behind "Arrangement" and the line beside it. The card gives its labels its own color, but the page set them back to the document color each time it was refreshed, for example when the lock opened. Those lines are gone. The labels on the other cards do not do this.
- Tool tips, in every program: after a change from light to dark the text stayed black. `BTextToolTip` took the color once, when it was made. It now takes it each time the tip is shown, and when the colors change while it is shown. `ToolTip.cpp` is a copy in `distro/desktop` for this.

**In QEMU (lead, 24 Dec 2026):** no strips on Display in the dark mode, with the lock closed and open, and light text in the tooltip of the lock after a change from light to dark.

## 2026-12-24 - Memory given back while a file is read next to it no longer stops the computer

**Problem.** The kernel could panic with "get_memory_map() called on unmapped memory!" when a program freed memory in one thread while another read a file into memory of the same area ([#5916](https://github.com/r5-operating-system/r5os/issues/5916)). Seen once in two installations in QEMU, on 24 December.

**Cause.** When a piece is cut out of the middle of an area, `cut_area()` unmapped everything from the piece to the end of the area, and made the end an area of its own. The callers only wait until the piece itself is not wired. A buffer behind it could be in use by the disk, and had no mapping from then on. Haiku has the same fault. Cutting off the first or the last part of an area unmaps only that part and was right.

An ordinary read does not reach this: the disk writes into the file cache, and the program gets a copy. It takes a read past the cache: a file opened with `O_NOCACHE`, a computer that is low on memory, or a live system, whose write overlay has no file cache.

**What changed.**

- Only the piece is unmapped. The end stays mapped, and its page mappings move to the new area. From RenkuOS `962d652ec4` (pull request 837, merged, by Ian Dumych, MIT).
- `lock_memory_etc()`, `vm_wire_page()` and `vm_unwire_page()` look up the area again after they had to let go of the address space, because a split can move their wired range to the new area. From the same commit. The move of the wired ranges was in R5 already (8db6fe3f89).
- Only the page mappings of the end are looked for. RenkuOS walks all mapped pages of the area for every cut. The walk now stops after as many entries as the end has pages; when there are more, those pages are looked up by address.
- Cutting device memory in the middle no longer asks its cache to reserve memory. That call has no code for a device: a panic in a debug kernel, and undefined behaviour in a normal one. Haiku has the same fault.
- A debug kernel checks that no wired range crosses the cut, as RenkuOS does.
- The new area gets the cache type and the memory type of the old one. RenkuOS and Haiku leave both at zero. That did no harm while the end was unmapped. With the end mapped, deleting the second half of a cut frame buffer would look for pages that do not exist, and write-combined memory would not go back to write-back.

**Not chosen: waiting until the end is not wired either.** A thread that waits for a shared mutex keeps its page wired for as long as it waits, so `munmap()` and `free()` could wait forever, also when the thread that must unlock the mutex is the one that frees. A program that keeps reading would hold them up as well; the RenkuOS commit says that was tried and blocked `munmap()` for minutes.

**Limits.**

- The work for one cut depends on the size of the end, not on the size of the area. As before, a piece near the start of a large area is expensive, because the pages of the end move to a new cache. The 4095 cuts of the test take 20 ms in total in QEMU, and took 21 ms before.
- `unlock_memory_etc()` still looks in the cache for a wired page that is not mapped. `cut_area()` does not need it any more, but it is not shown that nothing else does.
- On a processor without PAT, the memory type of the end of a cut device area is lost when its first part is deleted.
- Pages that are being swapped in or out during a split are a fault of their own: [#5917](https://github.com/r5-operating-system/r5os/issues/5917).

**Mistakes in the first version of this fix**, found by two independent reviews before it was merged: it walked all mapped pages for every cut, which could make `free()` very slow in a large heap with many holes, and it relied on cutting device memory while the call above was still there.

**Tested.** `vm.cpp`, `VMArea.cpp` and `user_mutex.cpp` compile with the cross compiler for x86_64, with and without kernel asserts. The function that moves the mappings, taken from `vm.cpp` and run on the host with stand-ins for the page tables, put every mapping in the right list in 20000 random splits. New test `distro/tests/kernel/unmap_read_stress.cpp` with `scripts/unmap-read-guest.sh`: two threads read into the end of a 256 MB block while pieces of 2 MB are cut out of the middle and mapped back, for a private block, one after `fork()` and a shared one, with a check of all contents, and a page cut out of a clone of the frame buffer. With `holes` it cuts 4095 holes of 64 KB from the end to the start of a 512 MB block and prints the time; over 20 seconds is a failure. It compiles for R5, passes on Linux with a stand-in for `OS.h`, and reports wrong contents that were put in on purpose. **In QEMU (lead, 24 Dec 2026):** on an image from before the fix the test hits the same panic right after it starts. With the fix it runs for a minute without a panic and with the right contents: 86 rounds, 10750 cuts and 3777 reads in the private, the forked and the shared block. The 4095 holes take 20 ms in total, against 21 ms before. **Not tested:** cutting device memory, because the QEMU driver has no frame buffer that may be cloned. ARM64 and RISC-V were not compiled.

## 2026-12-23 - Several threads can use setlocale() at the same time

**Problem.** A program with several threads could stop with a double free in `ICUCollateData` ([#5620](https://github.com/r5-operating-system/r5os/issues/5620)). `setlocale()` had no lock at all, down to the ICU add-on of libroot: two threads could both delete the same collator, and a third could still be comparing strings with it. A program does not have to call `setlocale()` for this. libstdc++ switches the locale to "C" and back for every floating-point number it reads from a stream. Haiku has the same fault.

**What changed.**

- One `setlocale()` that changes something runs at a time. Asking for the name does not wait for it, because ICU asks for the name while a locale is being set.
- The names of all categories change in one step. Before, another thread could read a mix and set that again later.
- The names of locales and charsets are kept once each and never freed. What `setlocale()` and `nl_langinfo(CODESET)` return stays valid, also after the thread that asked has ended; the iconv library keeps such a pointer.
- `mbrtowc()`, `strcoll()` and their relatives take no lock. The collator of each locale is made once and kept, so setting the locale again and again no longer makes a new one every time.
- Several threads can be the first to use one "C" locale from `newlocale()`, for example with `strtod_l()`. Both made a backend for it, and one could use it half made. This was there before #5620 too.
- `fork()` and `vfork()` wait until no thread is setting the locale or using the time zone, as they already did for the heap. The time zone code of 4d0f4411dd registered a fork hook that only reset its lock, so a child could get half of a change. Those hooks are gone.
- `freelocale()` frees the converters of all threads. Haiku leaked one for every thread that had used the locale.
- When memory runs out, asking for the name still works, `duplocale()` fails with `ENOMEM`, a collation that cannot be made leaves the old one in place, and a failed `uselocale()` or `newlocale()` leaves no pointer behind that `freelocale()` frees again.

**Mistakes in the first versions of this fix**, found by two independent reviews before it was merged: the returned names died with their thread, a lock made `mbrtowc()` and `strcoll()` about 25 times slower with eight threads, the locks were reset in the child while the data could be half changed, and the leak above became 28 times larger.

The compile check failed on this change although the system package built: `scripts/ci/compile-plan.py` asked for `ctype_loc_global.o`, a target of libroot's locale Jamfile that links one object into itself and that no build makes. The plan leaves such a target out now; over all 1446 Jamfiles it is the only one.

The functions and their signatures did not change. The changed classes are private to libroot and its ICU add-on, which are always built together.

**Limits.**

- The locale still belongs to the whole program, as POSIX says. While libstdc++ reads a number, another thread can briefly see "C", and two such readings that overlap can leave "C" behind. That is in libstdc++, not in libroot.
- The results of `localeconv()`, the names of days and months, the tables behind `isalpha()` and `MB_CUR_MAX` are still rewritten in place while another thread may read them. Nothing is freed there, so this gives a wrong character and not a crash.
- A thread that is killed inside `setlocale()` leaves its lock taken. A signal handler that sets the locale or forks can wait forever when it interrupts one of the calls that take these locks: `setlocale()`, `duplocale()`, `localtime()`, `mktime()`, `tzset()`, and `strcoll()` when it is the thread's first call that needs the locale.
- `fork()` can wait forever in a program that replaces `malloc()` and takes its locks in the prepare hook of `pthread_atfork()`: the locale locks are taken after those hooks, and another thread can hold one while it waits for that `malloc()`.
- `fork()` does not wait for other threads that are inside ICU for something else, such as opening a converter, or that are loading the ICU add-on for the first time. A child from that moment can get a half loaded add-on.
- Not every failure is reported, as in Haiku: `setlocale()` of one category that fails returns the name that is still set and not NULL, and `newlocale()` returns a locale without the categories that failed.

**Tested.** `scripts/test-setlocale-race.sh` runs the real source files on the host with a stand-in for ICU, under ThreadSanitizer and AddressSanitizer: threads that set, ask, compare and copy, 300 children of `fork()` meanwhile, names used after their thread ended, 1000 locales made and freed, one "C" locale that eight threads start to use together, and 41 allocations that fail in turn. All pass. The first version fails every one of these, and Haiku's files fail with the double free. Time per call on the host, with 1 and with 8 threads; ICU's own work is not in it:

| | `mbrtowc()` | `strcoll()` | `strcoll()`, C locale |
|---|---|---|---|
| before the fix | 13 / 24 ns | 15 / 26 ns | 12 / 23 ns |
| first version | 26 / 597 ns | 29 / 927 ns | 21 / 429 ns |
| now | 13 / 22 ns | 12 / 23 ns | 11 / 21 ns |

All changed files, and the add-on's other files, compile with the cross compiler. **In QEMU (lead, 24 Dec 2026, one image with the fixes of this day), four processors:** `scripts/setlocale-race-guest.sh`, with the real ICU, `fork()` and `vfork()`: 338542 rounds, 0 failures, and no more memory after 300 freed locales. The real `mbrtowc()` takes 32 ns with one thread and 139 ns with eight, `strcoll()` 107 and 464 ns. The first image build stopped at `locks.h`: the Jamfile of the locale folder did not look in the shared headers. **Not tested:** changing the language, and the same times on an older image. The time conversion's part of `fork()` is only a stand-in in the host test.

## 2026-12-23 - Shut down: a program that is still starting is not waited for until somebody clicks

**Problem.** A restart while the welcome screen of a new disk was starting stayed at "The application "Deskbar" might be blocked on a modal panel" until somebody clicked ([#5895](https://github.com/r5-operating-system/r5os/issues/5895)). Seen in QEMU every time, with and without the change for #5887.

**Cause.** Two faults together. The log shows that Deskbar started after the restart was asked for.

- The registrar put every program that started during a shut down on the list of user applications. For those it waits for the person when they do not quit in 3 seconds and have a modal window. Deskbar always has one, the hidden window of the application switcher. A system application is asked to quit too, but is not waited for.
- Deskbar tells the welcome screen that the bar is there, and asks launch_daemon where the welcome screen is. That had already quit for the restart. For a job that has ended, launch_daemon kept the question until the job would start again, which it did not. So Deskbar never got to the request to quit. That it stood at this call was found by reading, not measured; the bar on the screen and the log fit.

Haiku has both.

**What changed.** The registrar puts a program that starts during a shut down on the list it belongs to, as it does with those that run already. launch_daemon answers at once that a job that has ended is not there. A service is still started when it is asked for, and a job that is starting is still waited for.

**Limits.** A question about a job that has never run still waits until it runs. The hidden window of the application switcher still counts as a modal window.

**Tested.** The files compile with the cross compiler, and the host test of the launch log passes. **In QEMU (lead, 24 Dec 2026, one image with the fixes of this day):** `scripts/early-shutdown-root.sh` over seven starts, no FAIL; start 6 restarts in those seconds, without a click. An ordinary restart from the Deskbar with an unsaved document still asks about it, and restarts.

## 2026-12-23 - Packages: the setup after an install is done again when it was cut off

**Problem.** At the first start after an install, package_daemon sets up all packages: settings files, users and groups, and scripts. The file that asks for this was removed before the work began, so that a package that fails could not cause a loop. When the computer went off or restarted during the work, it was never done ([#5887](https://github.com/r5-operating-system/r5os/issues/5887)). Haiku does the same.

**What changed.** The file `FirstBootProcessingNeeded` is removed when the work is done. Before each attempt the number of the attempt is written in it, and is on the disk before the work begins. After three attempts that did not end, package_daemon gives up and logs it. An attempt that ends with an error is also tried again at the next start; it was not before. The file is read and written without following links, because the folder of a person's own packages belongs to that person.

**Limits.** A script of a package can run more than once; that already happens at every update of a package. A script that ends with an error does not count as a failed attempt, as before. A settings file that was half copied when the power went is not repaired. Each attempt that was cut off leaves an empty `transaction-N` folder.

**Tested.** `scripts/test-first-boot-file.cpp` on Linux, with ASan and UBSan: the count, the installer's text, an empty file, links and a pipe. In QEMU the log said that the work was done. **In QEMU (lead, 24 Dec 2026, one image with the fixes of this day):** work that is cut off is done again, and after three attempts it gives up. The first version of the script never saw the file, because it looked before package_daemon had read the packages; it now waits for the first attempt to be counted.

## 2026-12-23 - Shut down: restarting very early in the start no longer hangs

**Problem.** A restart from a launch job, while the splash was still there, left QEMU on the splash ([#5887](https://github.com/r5-operating-system/r5os/issues/5887)). The power button takes the same way.

**Cause.** Found by reading the code. For its window, the shut down asked for a connection with app_server on the registrar's main thread, without a time limit. While app_server is starting, it waits for an answer of that same thread. launch_daemon does too, and it is asked first where app_server is. Then nothing starts any more, and nothing shuts down. Haiku has the same code.

**What changed.** The connection is made on the shut down's own thread, so the registrar goes on answering. It is only made when app_server has completed its registration. Before that the computer shuts down without the window, and the log says so.

**Limits.** Without a window there is no question either: a shut down that asks first goes ahead when app_server is not up yet. That was already so when there was no app_server. An app_server that is registered but no longer answers still holds the shut down, as before.

**Tested.** By the lead in QEMU, in a local build, with the first version of `scripts/early-shutdown-root.sh`. The build without this change hung at the first restart, for good. The build with it restarted twice in a row while app_server was not up yet, and the log said so. The third restart waited for a click on both builds: that is [#5895](https://github.com/r5-operating-system/r5os/issues/5895), in its own entry.

## 2026-12-23 - Power Kit: a late hold can always be released, and a hold does not stall a window

**Problem** ([#5596](https://github.com/r5-operating-system/r5os/issues/5596)). `r5_power_hold()` waited half a second for the power service. After that it said the hold had failed, but the request was still in the service's port. The service then took the hold, and the program had no number to release it with, so the screen stayed on until the program quit. A release could time out in the same way.

The half second was also a real stall. Every hold first asked the service's looper for the admin port, and that looper also switches displays and tells the watchers. The thread that keeps the list of holds is quick, but was only asked after that.

**What changed.**

- The library chooses the number of a hold and sends it along. The service keeps a hold by program and number.
- Once a request is in the port it will be carried out, in order. A late answer is therefore `B_OK` with a valid number, and a release always comes after its hold. After an error nothing is held.
- The library finds the admin port in the service's own list of ports, without the looper, and keeps it for the next call. A call waits at most 50 ms for the answer.

No function changed its signature, and a request without a number still works as before.

**Limits.** When the answer is late, a program does not hear that it went over the limit of holds. When the port itself is full (16 requests waiting), a call still fails after 50 ms; a release can then be sent again with the same number.

**Tested.** `scripts/test-power-holds.sh` runs the service's list on the host: 11 checks pass. The library, the service and the other users of `R5AdminWire.h` that were compiled (`R5Admin.cpp`, `EventStream.cpp`, `Input.cpp`) pass the cross compiler; `MidiRoster.cpp` was not compiled. **In QEMU (lead, 23 Dec 2026, one image with the six service fixes of this day):** `scripts/power-hold-root.sh`, which suspends the service's threads and measures each call: all 14 lines PASS. **Not tested:** on hardware.

## 2026-12-23 - USB: a keyboard could go dead when it was closed while it was read

**Problem.** In QEMU the USB keyboard went dead after the first sign-in, once in four starts. A second keyboard that was plugged in then worked at once, and the log said nothing ([#5885](https://github.com/r5-operating-system/r5os/issues/5885)).

**Cause.** A fault in the UHCI driver, which Haiku has too. A new transfer was put in the driver's list, the lock was released, and only then its queue head was linked into the schedule of the controller. When the device was closed in between, the canceled transfer was taken out of a queue it was not in yet, and freed. After that the freed memory was linked into the schedule. It worked until that memory was used again: then the controller no longer reached the transfers that were queued behind it.

**What changed.** The transfer goes into the list and into the schedule under one hold of the lock. EHCI had the same fault and has the same fix. In OHCI nothing was freed too early, but a transfer could still run after it was canceled; that is fixed as well, also for isochronous transfers. XHCI already did it right.

**Limits.** That this fault is what happened in that QEMU run is not proven: it was seen once, and its log is gone. The fault explains everything that was seen. What closed the keyboard at that moment was not found; input_server closes and opens it again when a device shows up twice at the start.

**Tested.** `scripts/test-uhci-transfers.sh` runs the real `uhci.cpp` on Linux against a small model of the controller, and closes the keyboard at that moment. With the old file the keyboard sends 0 of 50 reports, the tablet and a second keyboard all 50. With the new file all three send 50, also under ASan and UBSan. By the lead in QEMU, in a local build with UHCI and with OHCI: sign in, type, a second keyboard in and out ten times, typing on both works. With EHCI the second keyboard loses keys, also without this change ([#5894](https://github.com/r5-operating-system/r5os/issues/5894)). **24 Dec 2026 (lead, QEMU):** 24 MB written to a USB disk and read back, again and again, while a keyboard is plugged in and out. EHCI: 12 rounds, no fault. OHCI: one run of 12 rounds had faults, two later runs (12 and 40 rounds) had none. A build of 20 December, without this change, also fails some writes there and logs the same error, so it is older than this change; noted at [#5893](https://github.com/r5-operating-system/r5os/issues/5893).

## 2026-12-23 - Date and time: the clock stays right while the computer runs

**Problem.** With "Set the time automatically" on, R5 asked a time server only when the network first came up ([#5668](https://github.com/r5-operating-system/r5os/issues/5668)). A computer that stays on for days drifts.

**What changed.**

- The job `update-time` (`data/launch/r5-time`) now also runs every four hours, and when the network comes back. Its conditions are tested each time, so it does nothing while automatic time is off or there is no network.
- launch_daemon has a new event for launch files, `interval <seconds>` (at least 60), next to `network_available`. It works in a person's own launch files too. Looked at first: launch_daemon's events (none is timed), `BMessageRunner` (needs the registrar, which starts later), and the power service and Login (neither has to do with the time servers).
- `network_available` now comes at the start of the system. launch_daemon asked the kernel to report network changes before anything had opened a socket. The kernel can only do that once the network stack is loaded, which the first socket does, so the request failed, and nobody looked at the result. The job for the time sync (#5196) therefore did not run at the start in QEMU, and that was never seen, because its entry says it had not been run. The watcher now opens a socket first, and a failure is in the syslog. Haiku has the same fault.
- A condition in a block of a launch file keeps all its arguments. launch_daemon made one condition of each argument, so `setting <file> "synchronize at boot"` inside `or { }` became two conditions without a field, and neither could hold for the file that Time writes. The sync only ran while that file did not exist yet, and the first sync makes it. With an empty file the job ran although automatic time was off, because an empty name was found in every text file. Directly after `if` and `not` it was right. Haiku has the same fault; no other launch file in this repository uses `setting`. `file_exists <a> <b>` inside `or { }` now means both files, as it does everywhere else; no launch file here had that either.
- The `setting` condition frees the text file it read. It lost that memory on every test, and the conditions are now tested much more often.
- When one event of a job cannot be registered (an `interval` that is too short), the job is dropped. Its other events stayed known to the watchers and pointed to deleted memory; they are taken back now. Two faults on that path are gone too: the three watchers kept a pointer to themselves after they were deleted, and an external event was never found again.
- `Time --update --retry`, which the job uses, tries again after 5, 15 and 40 seconds. When a cable or Wi-Fi comes back, the address or the name server can be a moment later.
- `Time --update` no longer writes back the settings it read before it asked the server. A change made on the Date and time page in the meantime would have been undone.
- The NTP client only accepts an answer from the server it asked, to that question, and from a server that has the time (audit finding N15). Before, any packet on that port could set the clock.
- A sync by the system sets the clock to the microsecond, as Haiku does. It was rounded to whole seconds, so each sync could have moved the clock by up to half a second.
- The page shows the latest sync when it is opened again.

**Limits.** The four hours count from the start of the computer. A large jump of the clock is still accepted when the server says so; there is no authentication (NTS).

**Tested.** On the host: `scripts/test-ntp-client.sh`, nine answers from a server in the test, of which only the good one sets the clock. The changed files compile with the cross compiler. **First run in QEMU (lead):** the job never started, neither at the start nor after the network came back, while `Time --update` by hand worked. That is the `network_available` fault above. **Second run in QEMU (lead):** the sync at the start worked, but not the one after the network came back, and with an emptied settings file the clock was set. That is the fault with the arguments above. `scripts/test-launch-conditions.sh` now reads the launch file with launch_daemon's own parser and conditions on the host: 20 cases pass, and eight of them fail with Haiku's two files, in the same way as in QEMU. The test scripts also kept their notes in `/var/tmp`, which R5 does not have, and one check printed PASS and FAIL together because of it. **Third run in QEMU (lead, one image with the six service fixes of this day):** `scripts/clock-sync-guest.sh`, two starts, no FAIL. The sync at the start wrote its time, the clock was right again after the network came back, it was left alone while automatic time was off, and right again with it on. `interval 60` ran 3 times in about 200 seconds. **Not tested:** the four hours themselves, and Wi-Fi.

## 2026-12-23 - MediaPlayer: closing the window no longer leaves the video view in use

**Problem.** The question in [#5641](https://github.com/r5-operating-system/r5os/issues/5641) was whether `NodeManager` can use the peak listener after its window is gone. Traced: it cannot. `_SetUpAudioNodes()` is only reached through `Controller::SetTo()`, which holds the controller's lock from start to end, and the window clears the pointer under that same lock before it deletes the view.

The pointer next to it was not cleared. `Controller` kept its `VideoView` after the window had deleted it, and went on until it handled `B_QUIT_REQUESTED`. A next file, a subtitle or a change of the play state that was still in its queue then used deleted memory. Haiku has the same fault.

**What changed.** The window also clears the video view under the lock, and the controller works without one. The question whether overlay is active, which the info window asks from its own thread, now takes the lock too.

**Tested.** Both files compile with the cross compiler. **In QEMU (lead, 23 Dec 2026, one image with the six service fixes of this day):** MediaPlayer opened and closed 25 times. **Not tested:** a video with subtitles, two players, and the info window. The crash is a race and was found by reading; it was never seen, so this run does not prove that it is gone.

## 2026-12-23 - Programs started without PATH find other programs

**Problem.** `timeout 5 head -c 512 FILE` read nothing in a job that ran as root ([#5575](https://github.com/r5-operating-system/r5os/issues/5575)). `timeout` was not at fault. A job of the launch daemon has no `PATH` in its environment. The shell then uses its own default, finds `timeout`, and does not pass that default on. `timeout` starts `head` with `execvp()`, and that found nothing at all without `PATH`. Haiku has the same behaviour; Linux falls back to a standard path.

**What changed.** Without `PATH`, `execvp()`, `execvpe()`, `execlp()` and `posix_spawnp()` look in the standard folders: `/boot/system/non-packaged/bin`, `/bin`, `/boot/system/apps` and `/boot/system/preferences`. That is the list `confstr(_CS_PATH)` already gave and the runtime loader already used. An empty `PATH` stays empty.

**Limits.** `strace` and the debugger kit search `PATH` with their own code and still need it. The exit code of the first run was not kept, so that it was 127 there is a conclusion from the code.

**Tested.** `image.cpp` compiles with the cross compiler. **In QEMU (lead, 23 Dec 2026, one image with the six service fixes of this day):** `scripts/exec-default-path-guest.sh`: 7 of 7 PASS. **Not tested:** the same script on an older image, where its lines "without PATH" would show the cause.

## 2026-12-23 - Recovery, first boot and the installer get the normal environment

**Problem** ([#5538](https://github.com/r5-operating-system/r5os/issues/5538), after #5530). The launch targets `recovery`, `first_boot` and `installer` had no `env` line, so their programs started without `PATH`, `LIBRARY_PATH`, `ADDON_PATH`, the locale and the `XDG_*` folders. The script `r5-vbox-shares`, which Login starts as root, had no `PATH` either.

**What changed.** The three targets read `/system/boot/SetupEnvironment`, as the target `desktop` does. They run as root. For root that script takes root's own home (`/boot/system/var/root`) and never reads a person's `UserSetupEnvironment`, which is what is wanted here. `r5-vbox-shares` now sets a `PATH` with only the system's programs. It does not go through `r5-desktop`: mounting takes root, and `r5-desktop` gives up root.

**Limits.** The values are read once, when the first job of a target starts. After Cancel in the installer, another language on the welcome screen does not change the `LC_*` values of a second start; the language of the windows does not depend on them.

**Tested.** Both scripts pass `sh -n`; the rest was read from the code. **First run in QEMU (lead):** the welcome screen comes up, Install R5 goes to the disk page, and the normal start works. The check of the values itself, `scripts/launch-target-env-root.sh`, proved nothing. It wrote its jobs to `settings/launch`, a folder that a fresh image does not have, and which the launch_daemon of the system reads. The targets belong to the session of uid 0, which reads `settings/user_launch`. It also started a job whose target was not started; launch_daemon skips such a job and still answers that it worked. The script now uses the right folder, turns the programs of the targets off, starts the targets, and shows what launch_daemon says when a job does not run. **Second run in QEMU (lead, one image with the six service fixes of this day):** 18 PASS for the three targets, no FAIL. **Not tested:** the recovery partition itself, and the shared folder in VirtualBox.

**Found, not repaired.** A restart from a launch job very early in the first start left QEMU on the splash; the script now waits a minute. By reading the code, the registrar can wait for itself when a shut down is asked before app_server is up. That is for an issue of its own.

## 2026-12-23 - Network: reading the route table while it changes no longer crashes

**Problem.** `net_server` stopped in the debugger once at start-up on 3 December ([#4838](https://github.com/r5-operating-system/r5os/issues/4838)), without a backtrace. The start-up code was read for races. One crash could be proven. `BNetworkRoute::GetRoutes()` asks how large the route table is and then reads it. When a route went away in between, the kernel filled only the start of the buffer, and the code took the rubbish after it for routes and followed its pointers. Since #5759 `net_server` asks for the default gateway each time it writes the name servers, which happens while IPv4 and IPv6 are still being set up. Settings, Connections and the Wi-Fi Kit ask it too. Haiku has the same fault.

**This is not the crash of 3 December:** `net_server` did not read the route table then. That one is still unexplained, and the issue stays open.

**What changed.** The buffer is cleared, and an entry without an interface name ends the list. When routes were added in between, the table is asked again, at most five times, instead of reporting no gateway. The `route` command had the same fault and also stops at the end of the list. `NetworkRoute.cpp` and `route.cpp` are now R5 copies in `distro/rest`.

**Also read, nothing found:** the start and stop of the DHCP, SLAAC and DHCPv6 threads and of their looper, the services list and its listener thread, the mDNS thread and its watcher, and the interface list, whose size the kernel does report.

**Tested.** `scripts/test-route-list.sh`, a host test with the real `NetworkRoute.cpp`: the old code crashes when a route goes away, the new code passes all 7 checks. Both files compile with the cross compiler. **In QEMU (lead, 23 Dec 2026, one image with the six service fixes of this day):** the network gets its address, and the address and the route are right. **Not tested:** a route that goes away while R5 lists the routes, which only the host test does.

## 2026-12-23 - JSON: emoji and damaged text are read and written correctly

**Problem.** Found while review writing for Appsolutely was built, in Haiku's `libshared.a`:

- `BJsonTextWriter` wrote a character above U+FFFF, such as an emoji, as five or six hex digits and then sent only the first four. The reader got another character, and the terminating zero went one or two bytes past `fUnicodeAssemblyBuffer`.
- The same loop decoded UTF-8 without looking at the length: a text that ends in the middle of a character was read past its end, and a quote after a broken character was swallowed.
- `BJson::Parse()` did not join a surrogate pair: `\ud83d\ude00` became two halves of three bytes, which is not valid UTF-8.

**What changed.** Copies of Haiku's files in `distro/rest/src/kits/shared`:

- `JsonTextWriter.cpp` writes a character above U+FFFF as a UTF-16 surrogate pair. Bytes that are not UTF-8 become one `\ufffd`, together with the continuation bytes after them, and nothing past the end of the text is read. The check is `UTF8NextCharLen()` from Haiku's `utf8_functions.h`, plus overlong forms, surrogates and values above U+10FFFF.
- `Json.cpp` joins a high and a low surrogate that follow each other into one character. A surrogate without its other half becomes U+FFFD; the text is not refused.

**Who uses it.** The writer: only HaikuDepot's `WebAppInterface.cpp`, and the copy of it in Appsolutely. The parser: these two programs, the Online Accounts Kit, the update service and `BGeolocation`. The classes are in a static library, so a program gets the fix when it is linked again.

**Limit.** The parser does not check text that is in the JSON as plain UTF-8 bytes; those are passed on as they are.

**Tested.** Two new cases in `JsonTextWriterTest` and four in `JsonToMessageTest` (`distro/rest/src/tests/kits/shared`). On Linux, with AddressSanitizer, Haiku's host `libbe`, a stand-in for the CppUnit macros and the two `BUnicodeChar` calls copied: these two tests, `JsonEndToEndTest` and `JsonErrorHandlingTest` pass, 42 cases. They cover a pair, a half without the other, a pair cut in two at every place by the input or by a growing buffer, and text that is written and read back. With the old files the pair tests fail and the damaged text reads out of bounds. The files also compile with the R5 cross compiler. **In QEMU (lead, 24 Dec 2026, one image with the fixes of this day):** the image builds, starts and runs. **Not tested:** the unit tests in R5 itself, and the programs above with a server.

## 2026-12-24 - BFS: making a volume on a disk that is just too small says so

**Problem ([#5867](https://github.com/r5-operating-system/r5os/issues/5867)).** On a disk only a little larger than the BFS log there is room for a new inode, but not for its B+tree. `~InodeAllocator()` then called `remove_vnode()` for that inode. A volume that is still being made is not mounted, so the VFS got a NULL volume and read from it. Old Haiku code. Seen on the host with disks of 524 and 528 KB; the kernel has the same read, which was not tried.

**What changed.** The destructor asks `IsInitializing()` first, as `New()` and `Keep()` already do. The error is now "No space left on device". The other calls to the VFS vnode functions in BFS were read too: they are guarded, are not reached while a volume is made, or go through `get_vnode()`, which returns an error for a NULL volume. btrfs, FAT, NTFS and XFS do not use vnodes while they make a volume.

**Tested.** Two new cases in the BFS host test (`scripts/quality/host-tests.py`), with 524 and 528 KB. Without the fix both fail, with it all thirteen BFS tests pass with the sanitizers and the leak check. By hand: 177 sizes around the limit, with block sizes of 1, 2, 4 and 8 KB, without a crash or a leak. `Inode.cpp` compiles for x86_64. **In QEMU (lead, 24 Dec 2026, one image with the fixes of this day):** `mkfs -t bfs` on image files of 100, 300, 528, 600 and 1024 KB ends with an error and R5 keeps running; 2048 KB works and mounts. The old crash was not seen there.

## 2026-12-23 - BFS: a disk that refuses the log or metadata makes the volume read-only

**Problem.** BFS went on when the disk refused a write to its log. The end of the log moved to an entry that was not on the disk, so a crash after that would replay old data. A metadata block that could not be written ended in a kernel panic, "no space in log after sync", as soon as the log was full ([#5847](https://github.com/r5-operating-system/r5os/issues/5847)). Found by reading the code in a review of #5808; not seen on a real disk.

**What changed.** `docs/KERNEL.md`, "BFS on a disk that refuses writes", describes the rules.

- Both writes to the log are checked, short ones too. When one fails, the end of the log does not move and the transaction stays open, so its owner can undo it.
- When the log or the superblock cannot be written, or the log is full and cannot be emptied, the volume becomes read-only and the log says why. There is no panic. What is in the log stays valid for the next mount.
- `sync` no longer loses the error of the log when the blocks after it could be written. Making a new BFS volume fails when its log cannot be written.
- `FlushLogAndLockJournal()` and `Lock()` leave the journal in the right state after an error.
- At an unmount after a failed write, the block cache could still call the journal that was already deleted. It cannot anymore.
- When the last older entry was written at the same moment as a new one was added, the superblock could say that the log was empty. The end of the log and the list of entries now change together.
- A volume that became read-only can be unmounted without force. An unmount after a lost folder or file no longer panics ("inode still around"), nor does one after an undone change to a block that an older transaction could not write, and a file that could not be made no longer keeps the volume busy. Making a new volume that fails after its first folder does not panic there either ([#5866](https://github.com/r5-operating-system/r5os/issues/5866)): it returns the error.
- A file that could not be removed stays a normal file. Its blocks could be freed before.
- With a full log, the journal first writes all older blocks that can be written, and only then gives up.
- `fsync()` returns the error after the journal has stopped, and the boot block cannot be written anymore then.
- `fs_shell`, the tool that makes BFS images on the build computer, could lose an open transaction when it emptied a full log, and skip others (`hash_remove_current()`, from Haiku). The new test found this. The kernel has a different table.
- After an error the log flusher waits before it tries again. It used to try without a pause.

**Chosen path.** The idea is that of Linux's jbd2: stop the journal, keep what is in it, refuse changes. No code was taken. A transaction is refused when it is done and not when it starts: most callers in BFS do not check whether it started, and would use a null pointer.

**Limits.** An unmount without force is refused as long as a metadata block cannot be written and the volume is not read-only yet, and also when the journal stops during that unmount; the next one works. One bad block also fails the write of the metadata next to it ([#5877](https://github.com/r5-operating-system/r5os/issues/5877)). One failed write to the log is enough; there is no second try, also not for a USB disk that comes back. Changes that were done but not in the log yet are lost, and `sync` says so. When a bad metadata block is still bad at the next mount, the volume is read-only then too. Errors of the drive's own write cache are still ignored, and `fsync()` on BFS does not write the log ([#5864](https://github.com/r5-operating-system/r5os/issues/5864)). While a bad block keeps the start of the log in place, a replay can write an old metadata block over a newer file ([#5863](https://github.com/r5-operating-system/r5os/issues/5863)). A batch that is split can log an unfinished change ([#5862](https://github.com/r5-operating-system/r5os/issues/5862)).

The compile check of a pull request now leaves `src/tools/fs_shell` out: it tried to build a FUSE tool there that R5 does not use, and the host test already builds the rest.

**Mistake on the way.** The first version still panicked at an unmount after a failed write to the log. The test did not see it, because `fs_shell` ignored the listeners of a transaction. It calls them now. The independent review found this. A second review found another panic, new in this change: the block cache only freed what is left of old changes when it may still write, and a volume that became read-only may not. The host test cannot show that one, because `fs_shell` has its own block cache.

**Tested.** The host test of BFS (`scripts/quality/host-tests.py`) has nine new cases, with AddressSanitizer: `bfs_shell` on a disk that refuses the log, writes only half of it, or refuses the superblock, one metadata block (also with a full log), or the log of a new volume, and on one where making a folder, making a file or removing a file fails halfway. It uses the real journal code with the simple block cache of `fs_shell`, not the one of the kernel. All eleven BFS tests pass together with the cleanup of `Volume::Initialize()` below, now without an exception for leaks. By hand: with a write error on the boot block or the superblock, making a volume reports the error; with the old `Inode.cpp` the same test stops in the panic. In QEMU, on a disk that refuses a block of the log: the volume becomes read-only, new folders fail with "Read-only file system", files can still be read, and it unmounts without force once nobody uses it. After mounting it again `checkfs` finds nothing wrong. A USB disk that was removed while folders were made, three times, became read-only too, and nothing stopped. **Not tested:** real hardware.

## 2026-12-23 - Disks with 4096-byte sectors: installing, starting and FAT

**Problem.** Found by reading the code (installer audit, finding 5, and two reviews of the first fix).

- `mkdos`, as in Haiku, made FAT with the physical sector size of the disk. Many SATA disks have physical sectors of 4096 bytes and are addressed in sectors of 512. On those a FAT32 partition of 256 MiB counts as too small. The installer had deleted the old partitions by then, so the person was left with an empty disk, and trying again failed the same way.
- On a disk that is addressed in 4096-byte sectors, the boot loader looked for the partition map at byte 512, so R5 could not start from it.
- A disk with a file system directly on it, without partitions, kept that file system's block size after it was erased. The new partition map then went to the wrong place, also on an ordinary disk.

**What changed.**

- `mkdos` takes the sector size from the disk's geometry. The first version of this fix used the block size in the partition information, which is still 0 at that moment. A cluster is never more than 32 KiB, the FAT has an entry for every cluster, the data starts on a physical sector, a disk that does not tell its sector size is refused instead of taken for 512, "hidden sectors" is the partition's place instead of its size, and both allocations are checked. Removing FAT clears the boot sector; it cleared the sector after it.
- The FAT driver counted in blocks of 512 bytes and in sectors in one sum. Good volumes with 4096-byte sectors were mounted read-only, their label was not found, and `fsync()` skipped the last part of the FAT, on every FAT volume. Reading the FAT ahead at mount asked for the wrong sectors on such a volume.
- `KPartition::UninitializeContents()` gives a disk its own sector size back.
- The boot loader reads the partition map of a disk with 4096-byte sectors in those. Optical discs stay at 512, because the map on the R5 image counts in 512.
- Removing a GUID partition map no longer needs 12 KiB of kernel stack.
- The installer has one check of the sector size, from the geometry, for its disk cards and for every way to install. A disk with other sectors than 512 or 4096 bytes is grey and says "R5 can't start from this kind of disk". The worker refuses it before anything is deleted, without "Try again".
- The same goes for a disk with 4096-byte sectors when the computer started through BIOS, because only the EFI loader can start from it. `/dev/misc/efi_vars` tells how the computer started: it is now there on every start through EFI, also in Safe mode, where opening it fails with `B_NOT_SUPPORTED`. Before, it was missing in both cases.
- When an installation stops after the erase began, the text also says that what was on the disk or the partition before is gone, or probably gone when the erase itself failed.
- "Nothing on it was changed" is only shown when nothing was written: `changed` is set before each commit.
- The start partition is 300 MiB instead of 256, so after an erase R5's own partition starts at 301 MiB instead of 257, also on an ordinary disk with 512-byte sectors. On a disk with 4096-byte sectors BFS gets blocks of 4096 bytes.

**Limit.** A computer that starts through BIOS cannot start from a disk that is addressed in 4096-byte sectors, so the installer refuses it there. The check looks at this start: a computer that can do both has to start the installer through EFI. FAT32 counts sectors in 32 bits, so on a disk with 512-byte sectors, also with physical sectors of 4096, a FAT32 volume uses the first 2 TiB of a larger partition.

**Tested.** `scripts/test-mkdos.cpp`, a new host test in the quality checks, makes FAT volumes in files for 512/512, 512/4096 and 4096/4096 (addressed/physical), from 299 MiB to 129 GiB, and checks the layout, and that a disk without a known sector size is refused; `fsck.fat` checks them too in the pull request. The rest is compiled by the compile check. In QEMU, started through EFI: installed with Erase disk on a disk with 512-byte sectors on 4096-byte blocks, on an NVMe and a SCSI disk with 4096-byte sectors, and on a 3 TiB disk. Each one starts without the installation medium, and signs in. `fsck.fat`, `sgdisk -v` and `sfdisk --verify` find nothing wrong. On the first three, files written to the EFI partition read back after mounting it again, and `fsck.fat` is still clean. **Not tested:** a disk with 2048-byte sectors, and real hardware.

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

**A mistake on the way.** The first version left the group in the queue and tried its pages one by one later. The host test showed that good pages behind more than 32 bad ones then had to wait for a long time, or for ever. Now the group is written one by one at once. Two independent reviews of the second version found more: a bus reset of 1 s made the disk look so slow that `write()` waited for ever with nothing to write; `sync()` on a disk that fails by timeout could take hours; low memory could free a file while its last write was failing; and the page writer went through the whole queue for each 32 pages it tried again. A review after that found that each group of a run of the page writer counted its failures from zero: with 128 groups on a disk that fails each write after 30 s, one run could take an hour, and `fsync()`, `sync()` and unmount wait for it. A run now counts for all its groups together, and that wait ends at the first page that failed. After a forced unmount the log also said that changes were lost for files that had nothing left to write; it checks that now. The host test now has a clock and the quota, and fails for each of the old rules.

**Limits.** Errors of the disk's own write cache (`B_FLUSH_DRIVE_CACHE`) are still not reported by `sync` and `fsync()` on BFS. A forced unmount loses what could not be written. A disk that refuses metadata can still cause a kernel panic on BFS ([#5847](https://github.com/r5-operating-system/r5os/issues/5847)), and `fsync()` on BFS does not write the journal.

**Tested.** The host test `scripts/test-page-write-retry.cpp` passes; it covers the rules and a model of the page writer and of `sync()`, not the kernel code itself. In QEMU, on a disk with one bad sector: writing 900 MB with `fsync` ends with an I/O error in seconds, and a second `fsync` fails too, also with 1 GB of memory. The start disk goes on at normal speed. Unmounting is refused while the file is there and works after it is removed. A single failure is written again and gives no error. A USB disk that was removed during writes, three times, did not stop the computer. The installer stops with "R5 couldn't be installed" when the disk refuses a part of the files. **Not tested:** a disk that fails slowly, exFAT, the `page` command of the debugger, Reset in Recovery, and real hardware.

## 2026-12-23 - Writan: the watermark is in the PDF and on paper

**Problem.** A watermark showed in the window, but not in a PDF and not on paper ([#5889](https://github.com/r5-operating-system/r5os/issues/5889)).

**Cause.** `DocumentLayout::DrawPaper()` drew it together with the white page and its shadow. Only the window draws that. Printing and Tracker's preview picture draw just the text. The form of `DrawString()` was not the problem: a string at one point is what the drivers play.

**What changed.** `DocumentLayout::DrawWatermark()` is a call of its own. The window, the print view and the preview picture use it, always behind the text. A see-through color is mixed with white before drawing. PDF Writer leaves out transparency in PDF 1.3, its default, so "DRAFT" in half see-through silver would have been solid silver.

**Tested.** The changed files compile with the cross compiler. In QEMU, with an A4 Word file with a diagonal "DRAFT": the window looks as before, and the PDF has the watermark behind the text, at 45 degrees, in the same light grey and in the middle of the A4 page. It is also the first test of rotated text in PDF Writer. **Not tested:** a real printer, and Tracker's preview picture.

**Limits.** Turned text in a PDF needs the PDF Writer fix of #5882.

## 2026-12-23 - Print setup: the first Save as PDF works with OK alone

**Problem.** The first time a person used Save as PDF in Writan, Print setup showed "Undefined" for the paper and the print job. OK closed the window and nothing was saved or said. It worked after opening Print job setup once.

**Cause.** Writan sends settings that hold only the name of the PDF printer. The window took the driver's defaults only when it had no settings at all, so it left these as they were and still enabled OK. `BPrintJob::ConfigJob()` then found no page range and returned an error, which a program cannot tell from Cancel. OK also kept the incomplete settings for that printer, so the next time went the same way.

**What changed.** `ConfigWindow` (print_addon_server) checks whether the settings hold the paper and the page range, and fills what is missing from the driver's defaults: one whole page, all pages, one copy. Values that are there stay. This also repairs incomplete settings kept earlier. If a driver gives no defaults, OK stays disabled until both setups have been opened, as in Haiku.

**Tested.** `ConfigWindow.cpp` compiles with the cross compiler. In QEMU, on a new account: Print setup shows "Letter, Portrait" and "All pages", and OK alone saves the PDF. Cancel saves nothing. **Not tested:** incomplete settings that were kept from an earlier try, and changing to another printer in the window.

## 2026-12-23 - Save as PDF: Japanese text upright, and shapes where they belong

**Problem.** In a PDF from Writan, Japanese text leaned backwards by 45 degrees, and in bold it ended up in the top left corner of the page ([#5881](https://github.com/r5-operating-system/r5os/issues/5881)). The screen was right.

**Cause.** All of it was in PDF Writer, in how it plays the recorded page:

- app_server records the slant of a font in radians from upright. PDF Writer took that number as degrees, so upright (0) became the most slanted font there is. Only fonts that are drawn as outlines show it, such as Noto Sans CJK.
- It drew a shape from the corner of the page, not from the pen. Writan draws bold Japanese, Arabic and equations as shapes.
- It painted a shape after its first contour. The rest was left out or ended up in the next shape.
- app_server records the rotation of a font in degrees. PDF Writer converted it once more, so text at 45 degrees came out at 58, and 90 at 117. Writan's diagonal watermark uses this.

**What changed.** PDF Writer uses the units that app_server records. `DrawShapeAtPen()` draws every shape and glyph outline from the pen and paints all contours together. Writan is not changed.

**Tested.** `scripts/test-pdf-shapes.sh`, new, builds the real shape code on the host and compares coordinates with the screen's formula. It passes, and it fails when any one of the four faults is put back. The changed files compile with the cross compiler. In QEMU, a PDF made from a Word file with Writan: Japanese text stands upright on the line, also in 24 points, bold and red, with every part there. Arabic text and an equation with a fraction and a root are in their place, and a Latin line is as before. **Not tested:** rotated text, because Writan does not print its watermark at all (#5889).

**Limits.** Arcs of a shape (`BShape::ArcTo()`) and shapes filled with a gradient are still not drawn in a PDF. A slanted font that is embedded in the PDF is still drawn upright.

## 2026-12-23 - R5Book: a page for the Online Kit

**Problem.** The R5Book had no page for `libr5online.so`, so a developer had only the header to go by ([#5217](https://github.com/r5-operating-system/r5os/issues/5217)).

**What changed.** `docs/r5book/online-kit.html` describes `BOnlineAccount`, `BOnlineAccountRoster`, `BSignInRequest`, `r5_online_get_password()` and `r5_online_get_access_token()`: how a program finds the person's accounts and follows changes, which call gives the password or the token, and what is in the settings file and in the key store. The page is in the sidebar, the search, the class index, the start page and the README of the book. `docs/LIBR5.md` links to it.

**Limits.** Signing in through the browser is described, but it cannot be used until R5 is registered with Microsoft and Google. The page says so.

**Tested.** Read against the header and the source of the library. No code changed.

## 2026-12-23 - Mail: a message restored from the Trash stays

**Problem.** A message moved to Tracker's Trash goes to the Trash on the IMAP server too. When it was restored, nothing happened on the server. At the next start the add-on took the file for a message that the server no longer had, and removed it from the computer again ([#5192](https://github.com/r5-operating-system/r5os/issues/5192)).

**What changed.**

- A file that comes back to its folder is not one of the folder's messages until the server is known to have it, and under which UID. Until then nothing removes it, also not after a restart: its old UID is in `IMAP:detached`, and `_ReadFolderState()` no longer registers such a file.
- The message is put back on the server, while `mail_daemon` runs or at its next start. The add-on looks for it in the folder first. Then it looks in the server's Trash by its Message-ID (`UID SEARCH`), and moves it back. When it is not there anymore, it sends the file again (`APPEND`). The file gets the new UID.
- When the message is back on the server already and has a file of its own, the restored file stays as a copy that the add-on does not touch.
- A message that was moved out of the account and comes back to its folder goes the same way.

- **Found in review:** a message that was thrown away and restored twice was put in the list twice. The second time took the UID off the file, and the message went to the Trash after a restart. A file is in the list once now, and a file that the folder has already is left as it is. A message that is not completely downloaded is not sent to the server.

**Limits.** Only a message that was in the same folder before is put back on the server. Restored into another folder, it is a file on this computer only, and nothing removes it. A message without a Message-ID is not found in the server's Trash: it is sent again, and the old one stays in the Trash. When two messages have the same Message-ID, the one that came into the Trash last comes back, which may be the other one. Mail programs that sort by the time the server got a message show one that was sent again as new. A message of more than 64 MB is not sent again.

**Tested.** `scripts/test-imap-copyuid.cpp` also checks finding the Message-ID and the line ends, 48 cases in all. All changed files compile with the cross compiler. In QEMU, against the test server: a message put back from the Trash went back to the Inbox on the server, with the mail service on and off. When the server's Trash was emptied in between, it was uploaded again. Every message was in the Inbox once, also after a restart. One that was put in the Trash while the mail service was off was uploaded again as well, and its old copy stayed in the server's Trash. **Not tested:** a real mail server.

## 2026-12-23 - Mail: a message moved to another IMAP folder is not fetched again

**Problem.** After a message was moved to another folder of an IMAP account, the moved file still had its old UID. The add-on removed the file, and the next check fetched the message again: it was gone from the new folder for a moment, and was downloaded twice ([#5191](https://github.com/r5-operating-system/r5os/issues/5191)).

**What changed.**

- The `imap` add-on reads the `COPYUID` answer of `UID MOVE` and `UID COPY` (RFC 4315, RFC 6851). The moved file gets its new UID and UIDVALIDITY and belongs to the new folder at once. Without `COPYUID`, or when the file has only a header, it goes as before.
- The moved message is added to the list of messages that were stored in its new folder. So it is not fetched as a new one, and it goes to the server's Trash when it is deleted later.
- A message file stores the mailbox its UID is from, in `IMAP:mailbox`. Many servers give all folders the same UIDVALIDITY. After a restart in the middle of a move, a moved file could be taken for the message with the same number in its new folder, and be removed with it. Files from before get the name of the folder they are in.
- In `scripts/imap-test-server.py`, `MOVE`, `UIDPLUS` and the special folders can be turned off.

- **Found in review, all able to lose mail:**
  - A response only counts when it brought data, also for the text of a message. The items in it may come in any order.
  - "OK" on a move does not say that the message was there. When the server does not say what it moved, and the message was not found first, the file stays on the computer. Before, it was removed.
  - A file that is not completely downloaded is not taken over, and a second download of the text no longer comes after the part that was there already.
  - A file is only taken over or removed when it still is the message that was moved.
  - A folder that is asked for a message before the first check got to it is read then. The add-on waited for it forever.

**Limit.** A message whose text was not downloaded yet is still fetched again after a move.

**Tested.** `scripts/test-imap-copyuid.cpp` checks the UID sets on the host, 32 cases, and runs on every pull request. The test server passes its own test (`--self-test`). All changed files compile with the cross compiler. The parser of the add-on itself was run on the host against eight answers, with flags in between, items in another order and short texts. In QEMU, against the test server: a message moved to Archive and back was there once each time, also after a restart of the mail service, and the server got no new request for its text. That was with a server that sends more flags than usual, and with one that knows neither `MOVE` nor `COPYUID`; there the message is fetched as before. **Not tested:** a real mail server, and a message of which only the header is here.

## 2026-12-23 - Mail: a broken-off first download no longer moves mail to the Trash

**Problem ([#5879](https://github.com/r5-operating-system/r5os/issues/5879)).** When the first download of an IMAP folder broke off, the next check moved the messages that were not downloaded yet to the Trash on the server. In QEMU, 699 of 1200 messages went there. The `imap` add-on downloads the newest messages first and kept only the highest UID that it stored. A lower UID without a file counted as deleted by the person.

**What changed.** The highest UID is no longer used. Each folder keeps which messages were ever stored on this computer, in the attribute `IMAP:stored`. Only one of those can go to the server's Trash when its file is gone. Every other message without a file is downloaded, whatever the reason that it is missing.

- A message counts as stored after its file, UID and UIDVALIDITY are written. A full disk, or a message that the server leaves out, now means that a later check asks for it again.
- Accounts from before this update have no such list. The first check makes it from the files that are there, so messages that an earlier broken-off download missed are downloaded.
- The old version could also have such moves to the Trash waiting on disk. A waiting move is only sent for a message that is in the list.
- When the server numbers the folder again (UIDVALIDITY) in the middle of a check or a download, it stops for that folder, and the next check starts over.
- The flags of a message that nobody asked for, in the middle of a download, were taken for the message before it. They are left alone now.
- **Found in review, all able to lose mail, and older than this change:**
  - When the files of a folder could not all be read at the start, the missing ones counted as deleted by the person. Now nothing is taken for deleted then, here or on the server, until a start where all files can be read. The syslog says so.
  - On a full disk the file of a new message can keep its temporary name. The add-on now looks which name the file really has.
  - In a folder with more than 500 messages, a check goes in parts. A message that the server refused to move, or that came in, between two parts was removed from this computer at the end of the check. The same happened to a file that could not be opened at that moment.
  - A move or a flag that waited while the server numbered the folder again went to another message. It is dropped now.
  - With "Remove mail from server when deleted" off, a deletion was not remembered. Turning it on later moved all those messages to the Trash.
- A message that the add-on removes itself, because the server no longer has it, leaves the list too.
- When the text of a message does not come, the texts of the others still do.
- `scripts/imap-test-server.py` is a small IMAP server to test against, with folders in memory. It can drop the connection, leave out a message, number a folder again, refuse a move and answer a check slowly.

**Limits.** Mail that already went to the Trash this way does not come back by itself. A message that was deleted here just before the first check after the update, and did not go to the Trash on the server yet, is downloaded once more.

**Tested.** The fault was seen in QEMU on an image without this change, with 1200 messages and the connection lost after 100. On the host: `scripts/test-imap-stored-uids.cpp` checks the list, 29 cases, and runs on every pull request; the test server passes its own test (`--self-test`); the changed files compile with the cross compiler. In QEMU with this change, against the test server: the connection was lost after 100 of 1200 messages. The next check sent no `UID MOVE`, all 1200 arrived, and the Trash stayed empty. A message deleted while the mail service was off, and one while it was on, went to the Trash, and nothing else. With one unreadable file nothing was moved until that file could be read again. After the server numbered the folder again, all messages came in once under their new numbers. A move that the server refused in the middle of a check came back to the Inbox. **Not tested:** a full disk, updating with a broken-off download on the disk, and a real mail server.

## 2026-12-23 - BFS: making a volume cleans up after itself

**Problem ([#5524](https://github.com/r5-operating-system/r5os/issues/5524)).** Every time a BFS volume was made, by DriveSetup or the installer, `Volume::Initialize()` left its journal, the root folder, the index nodes and an attribute cookie in memory. By reading the code: the journal also has a kernel thread, "bfs log flusher". That thread stayed too, waiting until the next start, with a pointer to a volume that was gone. Old Haiku code; the timed flush of R5 made the thread more active.

**What changed.** `Volume::Initialize()` in `distro/kernel/.../bfs/Volume.cpp` deletes them itself, also when it fails halfway: after the transaction has ended and before the block cache goes. `CreateVolumeID()` deletes its cookie. It also returns the error when the last sync fails. Before, a disk that refused those writes was reported as formatted. Going on after that error would also let a later write use the deleted journal. `scripts/quality/lsan-initialize.supp`, which hid these leaks from the host test, is gone.

**Tested.** On the host with AddressSanitizer and LeakSanitizer: the BFS volume test passes without that file. Volumes of 2, 5 and 40 MB, with three block sizes and one without indices, are made without a leak; the old code leaks in each. A failure forced just before and just after the end of the transaction leaves nothing behind and reads no freed memory. New in the BFS test: an initialize on a disk that refuses the writes behind the log must fail; without the check it reports success. `Volume.cpp` compiles with the cross compiler. In QEMU: a spare disk was made as BFS five times in a row. There was one "bfs log flusher" thread after each time, two while the new volume was mounted, and one again after unmounting. A file on the volume reads back. **Not tested:** a disk with write errors in R5; the old code was not run there either. The compile check on GitHub now leaves out `src/tools/fs_shell`, which it cannot build without FUSE; the host tests build those sources. **Limits:** two older faults remain. A failed initialize can panic the kernel once the first folder is made ([#5866](https://github.com/r5-operating-system/r5os/issues/5866), from reading the code), and a partition just larger than the log makes it read a NULL volume ([#5867](https://github.com/r5-operating-system/r5os/issues/5867), seen on the host).

## 2026-12-23 - launch_daemon: a removed launch event is logged as removed

**Problem ([#5845](https://github.com/r5-operating-system/r5os/issues/5845)).** When a program took back a launch event, launch_daemon wrote "External event registered" in its log. The event itself stayed in memory. If two programs had an event with the same name, removing one also took the short name from the other. Old Haiku code.

**What changed.** `_HandleUnregisterLaunchEvent()` in `distro/rest/.../launch/LaunchDaemon.cpp` logs "External event unregistered", deletes the event, and takes the short name only when it belongs to that event. An event that was not registered is not logged; the reply stays the same.

**Tested.** The changed function ran on the host with small stand-ins and AddressSanitizer. `LaunchDaemon.cpp` compiles with the cross compiler. In QEMU: after the mount server was told to quit, `launch_roster log` says that `initial_volumes_mounted` was unregistered, and registered again when the server came back. **Limit:** a program that registers its event again does not reach the jobs that were waiting for it ([#5873](https://github.com/r5-operating-system/r5os/issues/5873), from reading the code).

## 2026-12-23 - Writan: text from an input method looks like the document

**Problem.** Writan showed the words that an input method composes in the system font, at about the height of the caret. When they were confirmed they took the document's font, and jumped ([#4925](https://github.com/r5-operating-system/r5os/issues/4925)). With dark colours they were also in a dark box on the white page.

**What changed.**

- The composed text is laid out and drawn by the document's own layout: font, size, bold, italic, colour, highlight, spacing, and the colour of a tracked change. It is on the baseline of its line, and goes with the zoom. The line under it stays until it is confirmed.
- In a paragraph from right to left it goes to the left of the caret.
- The places that the input method gets for its own window come from the same layout.
- `DocumentLayout::DrawText()` is split: the part that draws a run (`_DrawRun()`) and the highlight (`_DrawHighlight()`) are functions now, so there is one way to draw text.

**Limits.** The composed text is one line on top of the text after the caret, as before: that text moves aside, and a long line is broken, when the words are confirmed. A line also gets higher only then, for example with a larger font. In an equation, it has the font of the text around the equation, not the slanted letters of the formula.

**Tested.** The changed files compile with the cross compiler. In QEMU, with input method messages from `WritanGuestTool`: a Latin and a Japanese word in the default font, and both in 24 points, bold and red. Only the line under the text goes away when it is confirmed. Text that is larger than its line makes the line higher only then. Save as PDF has the Latin text as before; Japanese text is slanted there, with and without this change. **Not tested:** dark mode, zoom, tracked changes, Escape, and Arabic text.

## 2026-12-23 - btrfs and Intel Wi-Fi: three variables that could be read before they were set

**Problem.** The compiler warns about variables that may be used before they are set ([#5551](https://github.com/r5-operating-system/r5os/issues/5551)). Six of those warnings are in files under `distro/`; three were real.

- **btrfs, `BTree::RemoveEntries()`** ignored the error when an entry could not be read. When memory ran out it still removed the item, with a length nobody had set, and its caller then used a pointer that was NULL.
- **btrfs, `BTree::InsertEntries()`** ignored the same error, so new items could be written at a random place in the block. Only a damaged tree gets there.
- **Intel Wi-Fi (`iaxwifi200`):** a buffer size above 244 in the firmware file wrapped around, no buffer was tried, and the function returned whatever was in `err`.

**What changed.** btrfs returns the error; `RemoveEntries()` does so before it changes anything. The Wi-Fi driver goes on without the debug buffer, as it does for a size that is too big.

**False alarms, left as they are.** The three in malloc. In `realloc()` the variables are set and used under the same setting. In `unmap()` the cache would need fewer than four slots, and R5 always has 64, because it does not read `MALLOC_OPTIONS`.

**Tested.** Both files compile with the cross compiler; the three warnings show with the old files and not with the new ones. Built into an image: the build log has no `uninitialized` warning for these two files. **Not tested:** on a btrfs disk or on Wi-Fi hardware.

## 2026-12-23 - Tracker: an alert about one program no longer holds up the next

**Problem.** While Tracker showed "Could not open ...", the Deskbar menu started nothing else. After Cancel the programs that had been chosen came up. The menu hands each program to Tracker, and Tracker starts them all on one thread (`LaunchLooper`). That thread waited in the alert until a button was pressed. Haiku has the same design; the R5 menu is not the cause.

**What changed.** The alert gets a thread of its own, and the launches still run one after another on the launch looper. This is for every alert of a failed launch, also the ones with Find and with "Should this be fixed?". The alert for a link that leads nowhere had the same mistake in a worse place, the main thread of Tracker, and is fixed too. When the Deskbar starts a program itself, because Tracker is not running, its main thread no longer waits either.

**Tested.** `FSUtils.cpp` and `Tracker.cpp` compile with the cross compiler. In QEMU, with `scripts/launch-alert-guest.sh`: StyledEdit started one second after a broken program put up its alert, and ShowImage one second after the alert of a broken link. A text file marked as executable opens in StyledEdit after Proceed.

## 2026-12-23 - Sendan: replies and forwards keep the pictures of the message

**Problem.** The pictures inside a mail were gone from the text of a reply or a forward, and a forward had them only as attachments ([#5168](https://github.com/r5-operating-system/r5os/issues/5168)).

**What changed.** Sendan puts each picture of the original back where it was in the quoted or forwarded text, and sends it again as a picture in the text (`multipart/related`), like one from the picture button.

- When the original has pictures in its text, the quote comes from its HTML part, because only that part says where they go. Every other mail is quoted from its plain text, as before.
- `sendan_html_to_text()` can leave a mark for each `cid:` picture and list their Content-IDs. `sendan_get_attachments()` can also return the HTML part.
- Each picture gets a Content-ID of this message, never the one the sender chose.
- The pictures get no card. Delete the quote, and they are not sent. The other attachments of a forward are cards, as before, and so is a picture that R5 cannot show or that the text does not use.

**Limits.** In a mail quoted from its HTML, a link keeps only its text and a list has no bullets. That was already so for mail with only HTML. The reading pane still shows no pictures in the text.

**Tested.** On the host: the changed files compile with the cross compiler, and the new HTML code was run on 13 small texts with AddressSanitizer: odd quotes, `%40`, comments, styles, cut-off tags, and marks that the sender wrote. In QEMU: a sent reply carries the picture inside the text, a reply without the quote does not, and Forward shows the picture and keeps the other attachment as a card. **Not tested:** sending the forwarded message.

## 2026-12-23 - Sendan: a picture stays in a draft

**Problem.** A draft with a picture in the text came back as plain text: the picture was "[red.png]" and all formatting was gone. `BRichTextView` names a picture in the colour of its run, with alpha 7. `BTextView::FlattenRunArray()` always writes alpha 255, so after opening the draft no run named a picture. The text then differed from the file, and Sendan fell back to plain text.

**What changed.**

- `BRichTextView` puts the alpha back in the flattened runs. The draft (`GetContent()`) and the clipboard and drag data both go through this one step. `BTextView::FlattenRunArray()` is the same, because StyledEdit's files and the Be clipboard type use it.
- Drafts that were saved without the mark open with their picture again. A run becomes a picture only when its colour is the number of a picture saved in the draft, its font has the size of that picture, and it holds nothing but a picture's spaces.

**Limit.** A draft that was opened as plain text and then saved again has lost its picture for good.

**Tested.** `scripts/test-image-runs.cpp` checks the new code (`distro/ui/ImageRuns.h`) on the host, 16 cases, and now runs on every pull request. It uses a stand-in for `BTextView`. `RichTextView.cpp` compiles with the cross compiler. In QEMU: `rich_text_pictures_test` passes with the real view (a draft, an older draft, copy and paste), and a draft with a picture was saved, opened again and sent, with the picture in the mail. That copy and paste lost the picture too comes from reading the code.

## 2026-12-23 - Sendan: "Insert image" works in a new message

**Problem.** The picture button in the format bar was always gray in a new message. `BFormatBar` starts with that button off, and the program has to turn it on. Sendan did that only after Undo took back a message that was being sent. The entry of week 50 describes the button as working; that was wrong.

**What changed.** The compose window turns the button on when it opens.

**Tested.** `ComposeWindow.cpp` compiles with the cross compiler. In QEMU: the button works in a new message, and the picture is put at the caret. **Not tested:** after Undo.

## 2026-12-23 - Sendan: a draft opens in Sendan from Tracker

**Problem.** A draft saved in Sendan and opened in Tracker opened in Haiku's Mail, which shows a picture in the text as "[red.png]". Sendan made itself the program for mail and `mailto:` links, but not for drafts (`text/x-vnd.Be-MailDraft`).

**What changed.** Sendan takes drafts too, by the same rule: only when Haiku Mail, or no program, is chosen for them. Installs that already have Sendan get it the next time Sendan starts. They take only the new type, so mail that someone gave back to Haiku Mail stays there.

**Limit.** Sendan has to be started once. A draft made in Haiku Mail opens in Sendan too. "Open with" still offers Haiku Mail.

**Tested.** `SendanApp.cpp` compiles with the cross compiler. In QEMU: a saved draft opens in Sendan with `open`, which uses the file type as Tracker does. **Not tested:** an installation where Sendan already ran before this change.

## 2026-12-23 - Mail: the only account is the default account

**Problem.** After someone added their only mail account in Online accounts, Sendan could not send: "The message could not be sent: General system error". Only Haiku Mail ever wrote down a default account. Sendan marked no account under From, and the message had none.

**What changed.**

- `BMailSettings::DefaultOutboundAccount()` (R5's copy in `distro/mail`) gives the chosen account when it exists and can send, and else the first account that can. Sendan, Haiku Mail, `BEmailMessage` and the mail daemon all ask it. The call and its header are the same.
- An account whose mail is turned off in Online accounts does not count, because the mail daemon does not send for it. It is no longer listed under From.
- Sendan always marks one account under From, and sends with that one. It looks again on Send when accounts were added or removed while the message was open.
- Sending, the address for a read receipt and the read receipt itself choose the account in one place, `sendan_outbound_account()`.
- Online accounts writes the default down when an account is added or removed, also through Revert.
- Without an account, a read receipt now says "There is no mail account to send from yet", as Send already did.

**Limit.** When the chosen account is removed while a message is open, the message goes out from the default account without a question.

**Tested.** The changed files compile with the cross compiler. In QEMU, with one mail account and no default chosen: a new message has that account in From, and it is sent. **Not tested:** two accounts, removing the chosen one, and an account with Mail turned off.

## 2026-12-23 - Tracker: every screen has its wallpaper right after the start

**Problem.** When the desktop starts while a second screen is already on, that screen can stay without a wallpaper ([#5615](https://github.com/r5-operating-system/r5os/issues/5615)). `BDeskWindow::Init()` first ran the inherited `Init()`, which shows the wallpaper and the window, and only then made the list of screens. So the first picture went the old Haiku way: on the main screen only, and without the R5 fields. The views of the other screens were made after that and got no picture until a screen or workspace change, or a new setting. With one screen it is wrong too: a picture saved with Fit, Stretch or Span came back as Fill after a restart, and a picture meant for another screen could be used. This is in R5 since the wallpaper on every screen of 2 December.

**What changed.** Tracker shows the wallpaper again once it knows the screens. The syslog now has lines that start with `Tracker: wallpaper:`: one for each change with every screen, its place and the size and fit of its picture, and one with the reason when the setting cannot be read or a picture does not load. The person's own picture is not named.

**Mistake.** The first version of this change only had the log lines, and in QEMU no line came. That was the lead to the bug: the code for every screen was never reached at the start. The QEMU test of 2 December did see both pictures at the start. Probably a screen change came after Tracker there; that was not looked into.

**Limits.** This explains a bare second screen. If it was the main screen on that day, the cause is still open; the logs of that start are no longer there.

**Tested.** `BackgroundImage.cpp` and `DeskWindow.cpp` compile with the cross compiler. `scripts/multiscreen-wallpaper-guest.sh` has a new step that restarts Tracker while both screens are on. In QEMU with two screens: Tracker sets the picture for both after the start, after its own restart, with Span, and with a solid color on the second screen only; this was read from the new log lines. **Not tested:** on hardware.

## 2026-12-23 - Settings: no lighter box behind labels and check boxes

**Problem.** In Add a printer, by hand, the labels "Address:" and "Name:" stood on a box of another color than the panel around them. A text field and a check box set the window's color on themselves when they are made. Each page had to repaint them one by one, and some were forgotten.

**What changed.** The filled box of the Settings pages (`FilledBox`) now gives its controls the box color itself, as the shared card (`BCard`) already does for the controls on it. Buttons, and controls with a color of their own, stay as they are.

- This also fixes the two check boxes under an account on Online accounts.
- On Users and accounts, the guest check box had a darker box in dark mode. The page set a color that is not the card's color in dark mode. That line is gone, and the card does it.

**Tested.** On the host: the changed files compile with the cross compiler. In QEMU: Address and Name in Add a printer have no lighter box, and neither has the guest check box on Users and accounts, in light, in dark, and after switching to dark with the page already open. **Not tested:** the check boxes on Online accounts.

## 2026-12-23 - Interface Kit: Vision starts again, the two hidden symbols are back in libbe

**Problem.** Vision did not start: `Could not open "Vision" (Missing symbol: general_info)`. Haiku commit a0d718ce1b (5 Nov 2026) hides `general_info` and `_menu_info_ptr_` on every architecture but gcc 2 x86, and the R5 copy of `InterfaceDefs.cpp` took that over. The HaikuPorts package `vision-0.10.6-2` still imports `general_info` from libbe.

**What changed.** libbe exports and fills both on every architecture again, because R5 keeps the ABI for the same architecture.

**Others of the same kind.** None. The new `scripts/check-package-symbols.py` compares what packages import with what the built system libraries export. It reads only, takes about six seconds, and is meant for after each Haiku sync. On 23 December: 46 libraries, 154 packages, 43617 imports, and `general_info` is the only one a system library lost. It also lists 14 imports that nothing in the tree has: 12 from LZ4 in `zstd_bin`, whose package is not in `download/`, and `major` and `minor` in `gawk`, which Haiku's headers do not have either.

**Limits.** Only packages in `download/` are compared, not everything in HaikuPorts. Symbols that a program looks up by name at run time are not seen.

**Tested.** `InterfaceDefs.cpp` compiles with the cross compiler and the object file has both symbols. The script ran on the shared build tree. In QEMU: Vision starts and connects.

## 2026-12-23 - Online accounts: the three account cards are equally high

**Problem.** Under "Add an account" the card Google was lower (64 pixels) than Microsoft and Other account (80). Its second line is short, so it takes one line where the others take two, and the layout centered it in the row.

**What changed.** The cards take the full height of their row. The disk and partition cards of the installer and the disk cards of the recovery app (copying files) stand in rows of two, and get the same.

**Tested.** The three files compile with the cross compiler. In QEMU, light: the three cards on Add an account are equally high. **Not tested:** the disk cards of the installer and of Recovery.

## 2026-12-23 - Software update: says so when a channel is not published

**Problem.** When the update channel has no `channel.json` (the server answers 404), Software update showed "GET /channel.json: Interrupted system call". A request that stops at an HTTP error ends with `B_INTERRUPTED`, and the update service looked at that before it looked at the answer of the server.

**What changed.** The answer of the server comes first. The page now says "There is nothing on this update channel yet. It has not been published."

- Another HTTP error says "The update server answered with an error (HTTP 503)."
- Without a network it says "The update server cannot be found. Is there a network connection?"
- A connection that breaks off is named too, with the reason. A missing package or signature is named by its file.
- The method, the address and the code are in the syslog.

**Limit.** The update service writes these texts, and they are in English, like its other messages.

**Tested.** On the host: `Channel.cpp` compiles with the cross compiler. In QEMU: a channel without anything on it says "There is nothing on this update channel yet. It has not been published." **Not tested:** without a network.

## 2026-12-23 - Settings: gray text can be read in dark mode

**Problem.** On the File types page, "(from the group)" under the icon was dark on dark in dark mode. The color was the panel's own color made darker with `B_DISABLED_LABEL_TINT`. That tint only darkens, so it works on a light panel alone.

**What changed.** Settings has one color for quiet text and one for the label of something that is off (`r5_settings_quiet_text()` and `r5_settings_disabled_text()` in `SettingsFont`). Both lie between the panel and its text. They change along when the theme changes while a page is open.

- The same tint was in more places, and all of them are fixed: the type's name and the Extensions label on File types, the hints and the Date and Time labels on Date and time, the times in the list of time zones, and the hint and the key field on Keyboard shortcuts.
- In light mode most of these hints were plain black, because darker black is still black. They are now gray, like the hints on the other pages.
- Haiku's own FileTypes window, and the titles between the items of Tracker's menus, had the fault too.

**Tested.** On the host: all changed files compile with the cross compiler. In QEMU: File types, Date and time, and Keyboard shortcuts can be read in dark mode, and Date and time also after switching to light while it was already open. **Not tested:** titles between menu items in Tracker, and the key field while it records.

## 2026-12-23 - launch_roster log no longer stops launch_daemon

**Problem ([#5840](https://github.com/r5-operating-system/r5os/issues/5840)).** `launch_roster log`, which any signed-in person can type, stopped launch_daemon with a segment violation. The items in the log pointed at jobs, and launch_daemon removes the jobs it will not use. Old Haiku code.

**What changed.** In `distro/rest/src/servers/launch`:

- `Log.cpp` and `Log.h` are now R5 copies. Every log item keeps its own copy of the job's name and the event's text. A full log (10000 items) deletes the item it drops.
- The log is locked while `launch_roster log` reads it. Other threads add to it when they start jobs.
- `LaunchDaemon.cpp` removes a job in one place, `_RemoveJob()`. Two more things still pointed at a removed job: its event, which could fire later, and the jobs it required. The second is a crash waiting to happen: a job that requires one job that exists and one that does not was removed, and read again as soon as the first had run.

**Tested.** On the host with AddressSanitizer, the new `scripts/test-launch-log.cpp` runs the real `Log.cpp` with stand-ins for the Haiku classes. The old code reads freed memory there and leaks the dropped items; the new code passes. Both files compile with the cross compiler. In QEMU: `launch_roster log` five times in a row prints the log, a job that requires a missing one is skipped after signing out and in, without a crash report, and no launch_daemon is lost. The changes in `LaunchDaemon.cpp` have no host test.

**Left open.** [#5844](https://github.com/r5-operating-system/r5os/issues/5844) and [#5845](https://github.com/r5-operating-system/r5os/issues/5845).

## 2026-12-23 - BFS: index keys are read safely at any address

**Problem ([#5525](https://github.com/r5-operating-system/r5os/issues/5525)).** The keys in a BFS index are packed. `compareKeys()` read numbers in them, such as a size or a date, as if they were always at a multiple of 8 bytes. That works on AMD64 and ARM64, but C++ does not allow it, and on RISC-V it can be slow or stop the program. Old Haiku code.

**What changed.** `compareKeys()` in `distro/kernel/.../shared/QueryParserUtils.cpp` copies the value first, for all six number types. The order of keys does not change. The matching line in `scripts/quality/ubsan.supp` is gone.

**Tested.** On the host with UBSan: the BFS volume test (indices, queries, `checkfs`) passes without that line. The file compiles with the cross compiler. In QEMU: the system starts, and a query by file size finds the right files. **Not tested:** on RISC-V.

## 2026-12-23 - Settings, Printers: add a printer that saves to a file

**Problem.** Since the Printers program only opens the page in Settings, there was no way to add a printer whose driver writes to a file ([#5245](https://github.com/r5-operating-system/r5os/issues/5245)).

**What changed.** Add a printer, by hand, has a menu Connection: Network address or Save to a file. With Save to a file there is no address, and the driver menu offers every driver but AirPrint, which is for a printer on the network. The printer uses Haiku's transport "Print To File" and is added with the same request as the others. Each print asks where to save the file.

- The card of such a printer says "Ready · File". It said "Status unknown". Details no longer has an empty Address line.
- A printer on a serial port is left out.
- The save panel opens in Documents, where "Save as PDF" saves too. It opened in `/boot/home`, where nobody may save. Why it chose that folder is not found: without a folder of its own the panel asks for the person's home.
- A file that could not be made was treated as Cancel: the panel closed and nothing was said. Now an alert names the file and the reason, with Cancel and Choose another place. The syslog has a line too.
- When the disk fills up during a print, one alert says so and the half file is removed. The drivers said "Printer not responding".

**Tested.** On the host: all changed files compile with the cross compiler. In QEMU, with an earlier build: a printer added with Save to a file, and a test page saved in Shared. In QEMU: the save panel opens in Documents; saving in `/boot/home` shows the alert with the reason, Choose another place opens the panel again, and the file is then saved. **Not tested:** a full disk.

## 2026-12-23 - app_server: a write into an offscreen bitmap is not missed

**Problem.** A program can draw into an offscreen `BBitmap` with a view and also write its memory itself. When the GPU draws the view, app_server copies the drawing into the memory, and it skips the next upload when the memory still holds what the GPU image holds. It decided that with one hash of the whole bitmap, taken after the copy. If another thread of the program wrote outside the drawing between the check before the copy and that hash, the write counted as part of the drawing. The next drawing then started from the old GPU image ([#5587](https://github.com/r5-operating-system/r5os/issues/5587)). Found by reading the code; nobody reported seeing it.

**What changed.** app_server keeps one hash for each row of the bitmap, in the new `skia/MemoryRows.h`. For each row that a drawing changes, it reads the row once into a copy, checks that copy against the known hash, puts the drawing into the copy and into the memory, and takes the new hash from the copy. It never reads the memory back to find out what is known. A write by the program makes the row differ from its hash, whenever it comes, and the bitmap is uploaded again. A delivery also carries the number of the image it was drawn in, so one that comes late cannot count for a newer image.

**Cost.** Nothing for windows. The two hashes of the whole bitmap at every read point are gone; the rows of the drawing are copied and hashed twice instead. Measured on the build PC for a bitmap of 1920 by 1080: a drawing of 200 by 100 pixels takes 0.15 ms where the two old hashes took 1.2 ms, and a drawing over the whole bitmap takes 2.3 ms, about 1 ms more than before. A bitmap in another colour space than 32 bits is now always uploaded after a read point, because its conversion writes the memory itself.

**Tested.** `scripts/test-memory-rows.cpp`, a host test of the same header, with writes before, during and after a delivery and 3000 random rounds, under the address and undefined behaviour sanitizers. The changed files compile with the cross compiler. In QEMU, with software drawing: Tracker's thumbnails, scrolling in Writan and a WebPositive page look right. **Not tested:** a real GPU, where the `offscreen uploads skipped` counter should still go up.

**Limits.** Only bitmaps drawn on the GPU use this. A program that writes the same pixels as its own drawing at the same moment still gets one or the other, as before.

## 2026-12-23 - Sendan: a picture dropped on the text appears in the text

**Problem.** A picture file dropped on the text of a new message only became an attachment ([#5167](https://github.com/r5-operating-system/r5os/issues/5167)).

**What changed.** The picture goes into the text where it was dropped, and gets a card, like one from the picture button. Several pictures in one drop go in after each other. Other files, a picture that no translator can read, and a picture dropped next to the text are attachments, as before.

**Limits.** While a file is dragged over the text there is no caret that shows where it will land.

**Tested.** On the host: `ComposeWindow.cpp` compiles with the cross compiler. In QEMU: a PNG dropped in the middle of a line is put there and gets one attachment card; a text file dropped on the text, and a PNG dropped on Subject, give only a card. **Known problem, already there before this:** a picture in the text is gone when a saved draft is opened again; its fix comes separately. **Not tested:** several files at once, a scrolled message, and the mail as it is sent.

## 2026-12-23 - Sendan: copy and paste keep highlights and links

**Problem.** Copy, paste and drag in Sendan's text lost the highlight behind the text and the address of a link. The pasted link still looked like one ([#5169](https://github.com/r5-operating-system/r5os/issues/5169)).

**What changed.** `BRichTextView` puts them in R5's own rich text on the clipboard and in a drag (`application/x-vnd.R5-rich-text`), next to the pictures. A drag inside the message, which moves the text, keeps them too. Other programs get plain text with the link's text, as before.

- Pasted text keeps its own highlights and links. In the middle of a highlight or a link it does not take over that one.
- Drafts and the clipboard now share one piece of code that writes and reads highlights and links.

**Limits.** Undo and Redo are still `BTextView`'s: text that Undo or Redo puts back has no highlight and no link address.

**Tested.** On the host: `RichTextView.cpp` compiles with the cross compiler. In QEMU: copy and paste keeps the highlight and the link, half words pasted into a second message keep both, and StyledEdit gets the plain text. **Not tested:** a link pasted inside a highlight, dragging text, and a picture copied to a second message.

## 2026-12-23 - app_server: a closing window no longer waits for the program switcher, and the other way around

**Problem.** Found while looking for the desktop that stopped after a program was killed ([#4828](https://github.com/r5-operating-system/r5os/issues/4828)). `Desktop::WriteApplicationOrder()`, which the Deskbar's switcher calls, took the list of programs' lock and then waited for the window lock. A window with the focus that closes, or whose program is killed, holds the window lock and then wants the list's lock (`RemoveWindow()`, `SetFocusWindow()`). When both happen at once they wait for each other for ever, and no window can draw. Haiku has the same code.

The same function made room for as many teams as there are programs on the list. A program that quits is taken off that list while its windows are still there, and a program with two windows on top was counted twice, so it could write past the end of that memory.

**What changed.**

- `WriteApplicationOrder()` takes only the window lock, grows its list as needed, and names each program once.
- `SetFocusWindow()` keeps the window lock until the programs know who is active. Every caller already held it. The order is now always the window lock first.
- `BroadcastToAllApps()` sends without the list's lock, as `BroadcastToAllWindows()` already did, so a program with a full port cannot hold up the others.
- The test `app_quit_stress` has a team that asks for the application order all the time, and fails when an answer does not come or names a team twice.

**Limits.** This is not proven to be the cause of #4828. There the Team Monitor still opened, which it could not have done in this deadlock, and a program killed from Terminal usually does not have the focus. The issue stays open.

**Tested.** The changed files and the test compile with the cross compiler. In QEMU: `app_quit_stress` passes with a blocked program (150 of 150 teams in 65 s) and without one (200 of 200 in 16 s), the application order stays right, nothing hangs and app_server keeps running; `window_stress` passes with 4717 windows in 60 s. **Not tested:** the deadlock was found in the code and was not reproduced on an image without this change.

## 2026-12-23 - app_server: arcs with a gradient, direct windows and shared images

**Problem.** The other five findings of the outside review of the GPU code ([#5633](https://github.com/r5-operating-system/r5os/issues/5633)); the numbers are the review's.

**What changed.**

- 35: the outline of an arc drawn with a gradient reaches half a pen outside its rectangle, and that edge was not put on the screen. Haiku's own `DrawingEngine::DrawArc()` has the same mistake, so `DrawingEngine.cpp` is now in `distro/app_server/drawing/` with that one function changed. In the Skia engine, `FillRegion()` with a colour limited its damage to the clipping an earlier view had left behind.
- 28: a program could present a shared image again while it still waited in the queue or had not been given back. app_server now refuses that present. Presenting the image that is on the screen again works as before.
- 27: with `gpu_page_flip`, a program with a direct window wrote the first buffer while the screen showed the second. The first one is shown again before the program starts, and the page flip begins again after it.
- 25: with `gpu_draw_two_runs`, a wait for all drawing returned while the run before was still on the GPU. A wait also counts itself now before it takes its number; a run in between could mark it done with a window held back.
- 26: the barrier at the start of a frame covered reading what the frame before wrote, but not writing over it. The missing barriers inside a frame, the other half of this finding, came with #5567.

**Tested.** Every changed file compiles with the cross compiler. In QEMU: scrolling in Terminal, Tracker, Writan and WebPositive leaves no old pixels, the desktop picture is right, GLTeapot and VulkanTeapot turn in their windows, and the three `5633 PASS` lines of `compositor-modes-test` are there. **Not tested:** a thick `StrokeArc()` with a gradient, and a GPU.

**Limits.** 25 and 27 need switches that are off by default, and 26 matters only with two frames in flight, on a real GPU.

## 2026-12-23 - Build: the build tools no longer depend on a worktree that can go

**Problem.** After a worktree was removed, `package create` failed with "unable to find system data path" ([#5437](https://github.com/r5-operating-system/r5os/issues/5437)), and the build tools could not find their libraries. `haiku/` in a worktree is a link to the shared tree. jam ran through that link, and puts the path it runs in into the tools: the license folder in `libpackage_build.so`, and the library folder in every tool.

**What changed.** `jam-r5-raw.sh` and `build-image.sh` go to the tree's own path before they start jam (`scripts/haiku-build-dir.sh`). Tools that an earlier build left with another path are removed, so jam links them again.

**The first build after this** makes the build tools again (35 files have a worktree's path now), and with them what jam makes with those tools. After that build the link `R5OS-lead-jx/haiku` can go. A build from a branch without this change still links with its worktree's path; the next build with it repairs that.

**Tested.** In a separate Haiku tree in WSL, `package` and `package_repo` built through a link that was then removed: `package create` fails with both errors. After a build with the change through a second link, also removed: 6 files made again, every path is the tree's own, `package create` works without `LD_LIBRARY_PATH`. A third build through another link makes nothing again. A full image build with `build-locked.sh` passes.

## 2026-12-23 - Build: the package scripts find their libraries without an export

**Problem.** `scripts/pin-mesa-packages.sh` stopped the build with "cannot open shared object file: libroot_build.so" ([#5523](https://github.com/r5-operating-system/r5os/issues/5523), [#5544](https://github.com/r5-operating-system/r5os/issues/5544)). `package_repo` looks for its libraries in the worktree that linked it, and that worktree was gone. Both ways through the script had this, not only the one without the HaikuPorts cache.

**What changed.** `pin-mesa-packages.sh` sets `LD_LIBRARY_PATH` to the tree it works on. So does `install-mesa-packages.sh`, which every build runs last, with `bfs_shell` and `package`. `scripts/ci/fetch-packages.sh` already did.

**Tested.** In a separate Haiku tree in WSL, with the tools linked through a worktree path that was then removed: the old `pin-mesa-packages.sh` stops with this error with and without the cache file, the new one writes both repositories. As the cache file I used a copy of `r5-haikuports.repo`. A full image build with `build-locked.sh` runs both scripts and passes.

## 2026-12-23 - Installer: no lighter box behind "Set the time automatically"

**Problem.** On the glass window of the installer the check box on "Location and keyboard" had a lighter box behind its text ([#5810](https://github.com/r5-operating-system/r5os/issues/5810)). `install_glass_tree()` makes the views on the panel transparent and left every control alone, so the check box was filled with the opaque panel colour.

**What changed.** A check box that lies straight on the glass panel is a glass view too (`set_view_glass()`), as the check box in the Wi-Fi window. Check boxes on a card, and the installer without glass, are drawn as before.

**Limits.** #5810 stays open. The empty "Save log" button has no proven cause yet, and how a card shows the keyboard focus is a design choice for the owner.

**Tested.** In QEMU, GPU mode without a GPU (Lavapipe), Try R5: no lighter box behind the text, and the letters stay the same after clicks, Tab and Space. **Not tested:** on a GPU, and with the GPU mode off.

## 2026-12-23 - Archives: names with accents and tar.zst are kept whole

**Problem.** `archive_writer_test` failed for every format but zip ([#5809](https://github.com/r5-operating-system/r5os/issues/5809)). tar, tar.gz, tar.bz2, tar.xz and tar.zst refused a file or folder with a letter outside ASCII in its name. 7z took it, but the name was gone when the archive was opened. A tar.zst lost its end: the last file could not be read, and files after it were missing. Compress in Tracker writes through the same class.

**Causes, both shown on Linux** with a small program that makes the same calls on libarchive 3.8.11, built without iconv as in `distro/libarchive`:

- **Names:** libarchive takes the character set of names from the locale. A program that sets none has the "C" locale, and there libarchive cannot convert these letters.
- **tar.zst:** libarchive fills its last block with zeros when it writes through callbacks. gzip, bzip2 and xz were not affected. The reader for zstd takes them for a broken frame and drops the last 128 KB in front of them.

**What changed** (`distro/archive/add-ons/libarchive/LibArchiveAddOn.cpp`):

- The calls that convert names run in a UTF-8 locale of that thread only, with `uselocale()`. The locale of the program does not change.
- A tar is read in the "C" locale, because libarchive then hands over the names as they are. In a UTF-8 locale it would join an "e" and a separate accent into one letter.
- Nothing is added behind the end of an archive any more, as when libarchive opens the file itself. This holds for every format.
- 7z refuses a name that is not valid UTF-8. It used to store another name without saying so.
- `archive_writer_test` also checks a name with a separate accent, an emoji, a link to such a name, and that the program's locale stays the same.

**Limits.** libarchive joins separate accents when it reads a 7z, rar or cab, so such a name comes back with one letter instead of two. A tar.zst that an older R5 made still has the zeros and still misses its end in R5; other programs were not tried on it.

**Tested.** The program on Linux: with the old calls the errors of the issue, with the new ones every name and every byte in tar, tar.gz, tar.zst and 7z. tar.bz2 and tar.xz were not in that program. In QEMU: `archive_writer_test` passes for all seven formats, with the special names. Compress in Tracker as zip and as 7z, on a folder with an accent in a file name: the opened archive has the same files. **Not tested:** Compress in Tracker for the tar formats, and opening rar and cab files.

## 2026-12-23 - Settings: lists show their scroll bar only when it is needed

**Problem.** Every list on a Settings page had a gray scroll bar, also when all its rows fit ([#5661](https://github.com/r5-operating-system/r5os/issues/5661)).

**What changed.** New in libr5ui: `BAppearanceKit::BOverlayScrollView`, a `BScrollView` with the thin floating bar of Aomi (`BOverlayScrollBar`), as the owner chose on 17 Dec. The bar shows while the list scrolls and while the pointer is at its edge. A list that fits has no bar and uses the full width. It takes a `BListView`, a group of rows, and a `BColumnListView`; the lists themselves needed no code. All lists on the Settings pages use it: Accounts, File types (four), Colors, Connections, Data translations, the time zones, Discovery (two), Language and region, Notifications, Printers (jobs, and the printers found), Repositories, Screen saver, Keyboard shortcuts, Software update (two) and Sound (two). `BOverlayScrollBar` got `SetArea()`.

- `ColumnListView.cpp` is now a copy in `distro/desktop`: a hidden scroll bar takes no room there, and the page keys use the bar the rows have.
- Printers no longer makes its scroll view again when the number of jobs changes. The device table of Media had its own code to hide the bar; it uses the shared view now.
- With every row in view the mouse wheel over a list scrolls the page.
- Not changed: the list of pages at the left of Settings (its layout is fixed, and its bar already hides) and the texts under About R5, which have no list.

**Tested.** On the host: every changed file compiles with the cross compiler. In QEMU, light and dark: Language and region, File types, the time zones, Keyboard shortcuts, Sound effects, Screen saver, Software update and Repositories have no bar at rest. In File types the wheel, Page Down, dragging the bar and a click beside it scroll the list; the bar fades and leaves nothing behind, and a row can be chosen after a drag. **Not tested:** Printers with jobs, Colors, Discovery with devices, and the device table of Media.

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
