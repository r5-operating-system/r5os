# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->

## 2026-12-02 - GPU compositor: the VirtualBox picture stays sheared after the window is dragged

- **Problem:** in VirtualBox (Lavapipe), dragging the VM window's edge left the desktop sheared for good: diagonal stripes and white squares, the old picture read with the new line length, until the VM was reset. The owner saw it in the Quill round 1 VM; Quill is not involved. It looks like the W47 shear (`docs/changelog/2026-W47.md`, "VirtualBox desktop after a resize"), but the cause is different. The W47 period clamp (`compose_period.h`) is still in place and still works (`frame follows the screen ..., period 0 us`).
- **Cause:** since #4768 (1 Dec) the compose thread waits at most 100 ms for a frame's fence. A slower frame stays pending and is put on the screen by a later pass of `_ComposeLoop()`, once the fence is done. On Lavapipe in VirtualBox, frames after a mode change take 100 to 2200 ms. When a drag's mode change arrived during such a frame, its wake was used by a pass that only polled the fence. The pass that found the fence done had woken by its time-out, and "time-out without animation" skipped the compose. The damage stayed. Because `fWakePending` was still set, no later `Damage()` woke the thread again: it waited on `compositor wake` with damage it never took. The guest `ps -as app_server` showed the thread idle on that semaphore, and the syslog has no `frame follows the screen` for the last size, while input_server got every new size.
- **What changed (`distro/app_server/Compositor.cpp`):**
  - A pass that woke by its time-out still composes when damage is waiting (`fWakePending`, read under `fDamageLock`).
  - `_DrainComposeSlots()` damages again the area of a late frame that was never presented, instead of dropping it.
  - `compose period unknown` is logged once per pixel clock, not once per app_server. A hidden desktop's screen (pixel clock 0) used up the one line, so the VirtualBox timing was not logged any more. Now both show: `pixel clock 0 kHz, total 0 x 0` and `pixel clock 60 kHz, total 1437 x 649`.
- **Tested (2 Dec 2026, VirtualBox 7.2, own VM `R5OS-shear`, VBoxVGA 16 MB, 2 CPUs, a fresh VDI of each own image copy, compositor on Lavapipe, Try R5, the administrator signed in; a test-only UserBootscript logged `ps -as app_server` every 2 s; logs and screenshots are in the worktree's `generated/vbox-shear/`, not committed):**
  - Before (main 3b85d8de9f): single hints 1437x649, 1920x923 and 1280x720 were clean. A drag (hints 1280x720 to 1400x765, every 60 ms) stayed sheared at 1 s, 5 s and 35 s. The compositor thread was idle on `compositor wake`, and there was no `frame follows` for the last sizes. The owner's VM syslog shows the same pattern.
  - After (this change): the same three hints, then five drags (grow and shrink, 3 to 12 px steps every 20 to 80 ms, up to 1700x900). In the syslog, every final size has its `frame follows the screen` line in the same second as input_server's new bounds. All five drags were free of stripes at 5 s. At 1 s, four of five still showed stripes: the VirtualBox window keeps sending its own one-pixel hints after a drag, and a Lavapipe frame there takes 0.1 to 2.2 s (`compose late` up to 2197 ms). After the 1700x900 drag, Tracker's desktop window had not yet grown at 5 s (white area, no stripes). The end state was clean.
- **Not tested:** RADV and the 5625U. The changed lines run there too, but frames there stay under 100 ms, so they do not change what happens. A standard (non-administrator) account (display follows the window only for the administrator, #4055). QEMU. ARM64 and RISC-V 64 were not built.
- **Found on the way:** `scripts/tree-owner.sh` does not put back Haiku files that another worktree's apply deleted. The Quill round 1 apply deletes `src/add-ons/translators/rtf/convert.{cpp,h}`, so a build of `main` in the shared tree then fails in the RTF translator. This round restored both files under the build lock before its own apply. `VBoxManage controlvm poweroff` hung about 2 minutes in "stopping" before the VM went to "aborted". Neither is fixed here.

## 2026-12-02 - Quill round 1: a word processor on the Document Kit (#4802)

- **Problem:** R5 had no word processor. StyledEdit edits plain and styled text, and nothing on R5 reads or writes OpenDocument.
- **What changed:**
  - Quill (`distro/apps/quill`, regular image): one window per document with menu bar, toolbar, ruler, status line and a side panel (Text and Page; Styles and Table/Image are gray). Pages on white paper, zoom 25 to 400 %, caret, selection, clipboard, unlimited undo. Text layout on HarfBuzz and ICU (Latin, Arabic, Hebrew, CJK; right-to-left paragraphs). Character and paragraph formatting, tab stops and indents on the ruler, page size and margins.
  - Files go through `BTranslatorRoster` only; ODT is the default, Save as picks the format by extension. New ODT translator (pugixml, miniz); the plain text and RTF translators now read and write the Document Kit's base format.
  - Print and Save as PDF through `BPrintJob`. PDF Writer draws underline and strikeout.
  - BFS attributes (title, author, pages, words, language, status) with the MIME types' attribute list, Recent documents, node monitoring of the open file, autosave 3 s after the last change, a recovery copy for untitled documents. `.rtf` opens in Quill; `.txt` stays with StyledEdit.
  - Settings window on `BSettingsWindow` (General, Files) with Haiku icons and no wrench; About on `BAboutPanel`.
  - Document Kit `libr5doc.so` (both images), and in libr5ui `BSegmentedControl`, `BSettingsWindow` and `BAboutPanel`.
  - Icons: Quill's own program icon (two sheets, blue cover with a Q), and new document icons for text, RTF and ODT files (Haiku's page with a grey TXT, purple RTF or green ODT label), made by `scripts/generate-quill-icons.py`. The Settings pages use Haiku's `File_Text` and `Document_Save` as HVIF.
  - Noto Sans Arabic and Hebrew installed, so those scripts no longer show as boxes.
  - `scripts/apply-quill.py` copies everything into the tree (no string patch). Licences: `THIRD_PARTY_NOTICES.md`, `docs/LICENSING.md`. Contract: `docs/QUILL.md`; developer side: `docs/LIBR5.md`, R5Book `document-kit.html`.
- **Mistakes on the way:** HarfBuzz's `harfbuzz.cc` got no C++ headers from jam (only `.cpp` does), so a small `harfbuzz-r5.cpp` includes it; `hb.h` needed a system include path; the shared `DocumentText.cpp` in the multi-arch plain text and RTF Jamfiles needs its `SEARCH` after the `Translator` call; Quill needs `libtracker.so` for `BFilePanel`; the first program and Settings icons were Icon-O-Matic sources, not HVIF, so they would not have drawn.
- **Tested:** `scripts/build-locked.sh` (AMD64, regular image) passes with Quill, `libr5doc.so`, the ODT translator and HarfBuzz; `jam -q QuillLayoutTest` builds the layout test for R5. The layout test ran on the build host and passed its 49 checks (Latin, Arabic, Hebrew, CJK); it was not run on R5. The icons were checked by decoding the HVIF back to SVG on the host and looking at them at 128, 64, 32 and 16 pixels, on light and dark; not seen in Tracker.
- **Not tested:** Quill was not started; nothing ran in QEMU or VirtualBox (the lead runs the VirtualBox check). Not checked on a running system: the glass look of the toolbar and panel, Print, Save as PDF (the PDF Writer test page with underline and strikeout was not made), ODT files from other programs, autosave and recovery, node monitoring.
- **Limits:** no input methods; ODT lists and tables come in as plain paragraphs; `.txt` keeps text only; the printed paper size comes from the printer settings;.

## 2026-12-02 - Stick 59: the administrator prompt after a screen change, a forgotten password in Safe mode, SDL with Vulkan on RADV, and vkQuake2 (#4792, #4786, #4778, #4753, #4768)

- **What ran:** the anyboot image from `main` 1dd070848d (build 10086) on the Ryzen 5 5625U with the HDMI screen left of the panel, planted with `plant-display-core-stick.sh --default --gpu-debug`. SDL's own `testvulkan` for SDL3 and for SDL2 (through sdl2-compat) were copied into `/boot/home/config/non-packaged/bin` as `sdl3-testvulkan` and `sdl2-testvulkan` for this stick only; they are not part of the image. Three starts: normal, Safe mode, normal.
- **Passed (owner, on the screen):**
  - #4778: Users & Accounts showed "Only one administrator" with Add administrator; in Safe mode Sign in offered "Forgot password…", the reset window opened centred over Sign in, the new password worked for Sign in and for `sudo`, and after a normal start the option was gone.
  - #4792: after the HDMI screen was moved in Display, three prompts in a row showed the dimmed, blurred desktop, not black.
  - #4786: after Yes, Virtual memory could be changed and Printers was unlocked; `sudo` accepted the right password.
  - #4753: `sdl3-testvulkan` and `sdl2-testvulkan` drew with Vulkan on RADV, kept drawing after a resize and quit cleanly.
  - #4768: vkQuake2 played about three minutes with a map change and did not freeze.
- **Logs** (`generated/boot-5625u-59`): the syslog holds the first start and the Safe mode start; it has no crash and no `sync list timeout`, and it records "Login: Safe mode password reset completed for administrator user". The third (normal) start is not in the copied syslog; that step rests on the owner's report.
- **Not tested on hardware:** the pointer guard and the forged-input checks on the key store window (QEMU only, #4798).
- **Issues:** #4792, #4753 and #4768 closed with the stick result; #4786 and #4778 were already closed by the merge of #4798 and got the stick result as a comment.

## 2026-12-02 - Administrator prompt follow-ups (#4786) and forgotten administrator password recovery (#4778)

- **Problem:** After PR #4784 five administrator-prompt follow-ups remained (#4786: pointer movement via `IS_SET_MOUSE_POSITION` while the prompt is open, forged-input protection on `keystore_server`'s access window, machine settings folders opened to all of a person's programs during a grant, duplicated password verification in Login and `sudo_server`, and untranslated `libpackage` reason text). After #68 (`root` locked), if the only administrator forgot their password there was no recovery path (#4778).
- **What changed:**
  - **Shared password check & forged-input filter (`distro/admin/R5Admin.h`, `R5Admin.cpp`, `Jamfile`):** Added `r5_admin_verify_password()` (Argon2id via Security Kit or legacy `crypt()` with constant-time compare, empty password only on the live medium, locked `'!'`/`'*'` refused, 1-second delay on failure, never logs passwords) and `r5_admin_new_input_filter()` (refuses scripting messages, accepts `B_MOUSE_DOWN` only while a real mouse button is held down on the deepest hit view, and Enter/Space `B_KEY_DOWN` only while that key is held down on the focused view). Both `AccountAdmin.cpp` and `sudo_server` now call `r5_admin_verify_password()`; `ElevationWindow` and `keystore_server`'s `AppAccessRequestWindow` (which also marks its button messages with `r5_admin_mark_local()` and checks `r5_admin_is_local()`) share `r5_admin_new_input_filter()`.
  - **Pointer guard (`distro/rest/headers/private/input/InputServerTypes.h`, `distro/rest/src/servers/input/InputServer.{h,cpp}`, `Jamfile`, `distro/login/LoginApp.cpp`):** Added `IS_R5_SET_POINTER_GUARD` on a new `input_server` admin port (uid 0 only). While Login's `ElevationWindow` is open, `input_server` refuses `IS_SET_MOUSE_POSITION` and skips screen-bounds pointer warps; real hardware mouse/tablet events are unaffected.
  - **Narrowed machine settings writes (`distro/users/AccountAdmin.{h,cpp}`, `distro/login/LoginApp.cpp`, `distro/rest/src/kits/network/libnetapi/{NetworkSettings.cpp,Jamfile}`, `distro/rest/src/preferences/virtualmemory/Settings.cpp`, `distro/rest/src/preferences/repositories/{RepositoriesSettings.cpp,Jamfile}`, `distro/rest/src/kits/package/{ActivateRepositoryConfigJob.cpp,RemoveRepositoryJob.cpp}`):** `refresh_machine_settings_access()` keeps `/boot/system/settings/{network,printers,kernel/drivers/virtual_memory,Repositories_settings,package-repositories}` root-owned (`0755`/`0644`) even while a grant is open. Elevated non-root teams write through Login's admin port (`kMsgAdminWriteMachineFile` with an explicit allowlist, or `r5_admin_set_driver_setting()`), `print_server`, or `package_daemon`, which check the kernel-named sender team.
  - **Translated reason (`distro/rest/src/kits/package/{DaemonClient.cpp,Jamfile}`):** Wrapped `"Install or update software"` in `B_TRANSLATE` and added `DaemonClient.cpp` to `DoCatalogs libpackage.so`; exported updated catalogs (`distro/catalogs/`).
  - **Second-administrator suggestion (`distro/settings/{AccountsModule.cpp,AccountDialogs.h,AccountDialogs.cpp}`):** When managing accounts and only one enabled administrator exists, Users & Accounts shows a plain line ("Only one administrator. Add another in case you forget your password.") with an "Add administrator…" button that opens Add account with Administrator pre-selected; hidden once two administrators exist.
  - **Safe mode "Forgot password…" (`distro/users/AccountAdmin.{h,cpp}`, `distro/login/{LoginApp.h,LoginApp.cpp,LoginView.h,LoginView.cpp}`):** When booted with `B_SAFEMODE_SAFE_MODE`, Sign in shows "Forgot password…" which opens a modal reset window centred over Sign in (`CenterIn(parent->Frame())`) to pick an enabled administrator and set a new Argon2id password, preserving the old key store as `.old` via `R5KeyStoreCrypto::ResetAccountKeyStore()`. Outside Safe mode the option is absent; `root` stays locked.
- **Tested:** `scripts/build-locked.sh` (`jam_exit=0`, `mesa_exit=0`). QEMU AMD64 (KVM, std VGA, USB tablet) on a private copy of `r5-os.image`, verified via QMP `screendump` pixels and guest outputs:
  - With the administrator prompt open, `set_mouse_position(50, 50)` and direct `IS_SET_MOUSE_POSITION` left the screen pixel-identical (`PIXEL_DIFF_BBOX: None`) and logged `input_server: refused set mouse position while pointer is guarded`; real QEMU tablet `input-send-event` moved the pointer to Yes and unlocked Settings.
  - Forged `hey` scripting and direct `'btao'`/`'btaa'`/`'btda'` port messages to `keystore_server`'s `AppAccessRequestWindow` did nothing (window stayed open); a real hardware click on Allow once succeeded (`ks.AddKey -> No error`).
  - While Settings held a live grant (`team 620`), all machine settings directories remained `root:admin` `0755`/`0644`, direct writes and `BNetworkSettings::AddInterface` / `kMsgAdminWriteMachineFile` from another program of `user` failed with `Permission denied`, while Settings itself created `admin2`.
  - Follow-up QEMU run on a fresh image after Yes in the administrator prompt as `user` (`uid 1001`):
    - **Settings → Network → Connections:** switched IPv4 on `/dev/net/ipro1000/0` from DHCP to Manual (`10.0.2.15`, `255.255.255.0`, `10.0.2.2`), clicked Apply, verified `/boot/system/settings/network/interfaces` (`root:admin 0644`) was written, and verified Manual survived switching away and reopening the page (and signing in as another user).
    - **Settings → Devices → Printers:** added `TestPrinter` (`ipp://10.0.2.2`, AirPrint); appeared on screen and created `/boot/system/settings/printers/TestPrinter` (`root:admin 0755`).
    - **Settings → System → Virtual memory:** unchecked Automatic swap management and moved the size slider to `295.00 MiB`; `/boot/system/settings/kernel/drivers/virtual_memory` (`root:admin 0644`) updated to `swap_auto no` and `swap_size 309329920`.
    - **Repositories (standalone):** unlocked via the administrator prompt, added a local test repository (`R5TestRepo` at `http://10.0.2.2:18088/repo`, activated config), then disabled and removed it again.
    - **Standard account (`stduser`, `uid 1000`) without the prompt:** Network, Printers, Virtual memory, and `Repositories` stayed locked/gray on screen; direct writes to `/boot/system/settings/{network/interfaces,printers,kernel/drivers/virtual_memory,package-repositories}` and `pkgman add-repo` all failed with `Permission denied`.
  - Users & Accounts showed the second-administrator suggestion line with 1 administrator (`user`) and hid it once `admin2` was added.
  - Normal Sign in had no "Forgot password…"; Safe mode Sign in showed "Forgot password…", opened "Reset administrator password" centred over Sign in, reset `user`'s password, moved the existing encrypted key store in `~/config/settings/system/keystore/` to `keystore_database.old` and `keystore_protectors.old` with a fresh empty key store, and normal Sign in then refused a wrong password and signed in with the new password. `sudo` refused a wrong password and accepted the new password; `root` stayed locked (`!`) in `/etc/shadow`; `syslog` and the session log contained none of the test passwords.
- **Limits:** QEMU AMD64 only (no 5625U / X1 Carbon hardware, no ARM64, no RISC-V, no standalone `VirtualMemory` / `Network` preflet UI click-through, no `HaikuDepot` localized catalog UI run). Safe mode password reset assumes an unencrypted disk; once disk encryption (#4794) lands, recovery must require a recovery key instead.

## 2026-12-02 - SDL3 (3.4.22) and sdl2-compat (2.32.74) with Vulkan in an R5 window (#4753)

- **Problem:** SDL on R5 had no Vulkan surface support (`SDL_VULKAN` was disabled for Haiku in CMake and `src/video/haiku/` had no Vulkan driver hooks), so SDL games and tools could not create a Vulkan surface on R5.
- **What changed:**
  - `distro/sdl3/`: Cross-build recipe `build-sdl3.sh` for SDL3 3.4.22 (`libsdl3-3.4.22-1` and `libsdl3_devel-3.4.22-1`, `vendor "R5OS"`), applying HaikuPorts' `SDL_bmodes.cc` bogus-free fix (`patches/haiku-bmodes-free.patch`) and R5's `VK_RFIVE_view_surface` Vulkan backend (`patches/r5-view-surface-vulkan.patch` + new MIT files `src/video/haiku/SDL_bvulkan.{h,cc}` implementing `HAIKU_Vulkan_LoadLibrary`, `UnloadLibrary`, `GetInstanceExtensions`, `CreateSurface` on `SDL_BWin::CreateView()`, and `DestroySurface`, loading `libvulkan.so.1` dynamically).
  - `distro/sdl2/`: Cross-build recipe `build-sdl2.sh` for `sdl2-compat` 2.32.74 (`libsdl2-2.32.74-1` and `libsdl2_devel-2.32.74-1`, `vendor "R5OS"`, replacing HaikuPorts `libsdl2-2.32.10-3` cleanly via `2.32.74 > 2.32.10` and `lib:libSDL2_2.0 = 0.3200.74 compat >= 0`) with `patches/haiku-support.patch` (`__HAIKU__` in `SDL_config.h`, `SDL_PLATFORM_HAIKU` dynamic loading of `libSDL3.so.0`, `OS_GetExeName` via `get_next_image_info`, `SDL_SYSWM_HAIKU` in `SDL_GetWindowWMInfo`, and skipping `dlclose(libSDL3.so.0)` in the library destructor).
  - Image & update protection: pinned all four packages in `distro/packages/packages.sha256`, `scripts/pin-mesa-packages.sh` (filtering HaikuPorts `libsdl2*`/`libsdl3*` from `r5-haikuports.repo`), and `distro/UserBuildConfig` (alongside `mesa_devel`). `vendor "R5OS"` keeps HaikuPorts updates (such as a future HaikuPorts `libsdl3` without Vulkan) from replacing R5's packages under libsolv's default vendor-stickiness (`LibsolvSolver.cpp`).
  - Docs: added SDL3 and `sdl2-compat` to `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`, and added an "SDL and Vulkan" section to `docs/r5book/vulkan.html`.
- **Mistakes, found and fixed:**
  - `SDL_vulkan_internal.h` C helper prototypes needed `extern "C"` for C++ `SDL_bvulkan.cc`.
  - `x86_64-unknown-haiku-gcc` does not define `__unix__`, so `sdl2-compat`'s `SDL_config.h` fell back to `SDL_config_minimal.h` (breaking `SIZEOF_VOIDP`) and `sdl2_compat.c` missed `SDL_PLATFORM_UNIX`; both fixed in `haiku-support.patch`.
  - First QEMU run caught `sdl2-compat`'s destructor calling `dlclose(libSDL3.so.0)` during exit, triggering libglvnd's `__glDispatchFini: clientRefcount > 0` assertion in `debug_server`; fixed by leaving `libSDL3.so.0` for runtime_loader process teardown on Haiku.
- **Tested:** `scripts/build-locked.sh` (`jam_exit=0`, `mesa_exit=0`; all four `libsdl*` packages verified in `r5-os.image`). Booted a private copy of `r5-os.image` in QEMU (KVM, std VGA, Lavapipe), verified by QMP screendump pixels and visual inspection:
  - SDL3 `testvulkan --resizable`: opened window, rendered Vulkan frames on Lavapipe (~74 FPS), resized to 641×481 and kept drawing (verified magenta window interior), exited cleanly (`0`).
  - SDL2 `testvulkan --resizable` (through `sdl2-compat`): opened window, drew changing colours on Lavapipe (blue-violet → green → resized 601×441 hot pink, ~74 FPS), exited cleanly (`0`).
  - SDL2 `testsprite2` (non-Vulkan, through `sdl2-compat`): drew bouncing yellow sprites on grey background with green diagonals, exited cleanly (`0`).
  - `syslog`: zero crashes and zero `debug_server` entries for the test programs or `app_server`.
- **Limits:** Tested in QEMU on Lavapipe only; RADV on real hardware (5625U) is not proven yet and comes with a later stick.

## 2026-12-02 - Administrator prompt: the desktop behind it after a change of screen layout (stick 58)

- **Problem:** on stick 58 (RADV compositor, HDMI screen left of the panel) the first prompts showed the dimmed, blurred desktop; from the prompt of 13:57:35 on, every prompt had a plain black background. The syslog shows the change at the first prompt after the user desktop was shown again with the new layout (main screen at 1920,0, client origin 1920,0, desktop 3840x1112, from 13:51:55), and every later switch of that desktop deactivating in 0 ms instead of 5 to 12 ms.
- **Cause, as far as the code shows:** the read took its area from Sign in's own `BScreen` frame, the frame of Sign in's hidden desktop, not of the shown main screen; after a layout change those differ. Read from the shared back buffer (`AccelerantHWInterface`, the whole desktop in memory) only. A back buffer that does not hold the shown picture (the compositor state after the switch) is not ruled out: the logs cannot tell a failed read from a black one.
- **What changed:** `AppServer::R5ReadShownScreen()` always reads the shown desktop's main screen (`VirtualScreen::R5MainFrame()`) into the top left of the picture, whatever frame Sign in asked for. When that reads black and the main screen is the first screen, it reads the screen's own front buffer instead, with one syslog line ("the desktop in memory is black, the screen itself was read / is black too / could not be read"). Login uses only the part of the picture its screen covers, and logs one line when there is no picture or it is black.
- **Limits:** a main screen that is not the first screen has no front-buffer fallback. Not built, not run: compile check is the stick build; the cause needs a stick with the same layout (HDMI left, Display page, several prompts) to confirm.
- **Tested:** nothing yet (lead's instruction: no build or QEMU until asked).

## 2026-12-02 - Stick 58: administrator at uid 1001, the administrator prompt, sudo and Save as PDF on real hardware (#68, #4755, #4784, #4759)

- **Stick:** main `8fc0eea2c1` (PR #4784 merged), `@r5-anyboot`, `jam_exit=0`, `plant-display-core-stick.sh --default --gpu-debug`. `check-pre-stick.py` matched every binary, every boot tool (from source since #4783) and every package; the only difference was the planted `gpu_debug true` line in the radeon_hd settings, so the stick was written with `--no-source-check`. Read back with `read-stick-logs.py --boot 58` (`generated/boot-5625u-58/` of the stick worktree).
- **Machine:** On Selected Hardware, the internal panel as main screen and an HDMI screen left of it (`multi_screen_place ... -1672 32`), RADV GPU compositor on.
- **Passed (owner, one boot):**
  - The pointer starts in the middle of the main screen at Sign in (#4760, second hardware run after stick 57).
  - Both screens show a wallpaper after Sign in; Span runs one picture across both screens (#4747).
  - `id` as `user`: uid 1001, group `admin` (#68). `sudo id` with the right password gives uid 0; a wrong password is refused; the standard account `test` gets "only an administrator can do this" (#4755).
  - The administrator prompt (#4784): Yes/No for `user`, "Settings" with "Verified publisher", No keeps the Display page gray, Yes opens it; `test` picks `user`, types that password, and the page opens. The syslog has one `administrator prompt: yes` or `no` line per answer and no password.
  - Deskbar Log out returns to Sign in; Deskbar Lock shows the lock screen and unlocks (#4639, closed).
  - Deskbar About R5 and `open application/x-vnd.Haiku-About` open Settings on About R5; What's new and License info show their text (#4729, closed).
  - Save as PDF from StyledEdit as `user` and as `test`: the owner opened both PDFs, the Chinese text is there, fonts embedded as subsets, no Helvetica (#4759, closed).
  - The sharper Restart and Shut down glyphs look right. Shut down switched the laptop off.
- **Bug:** the first two prompts had the dimmed, blurred desktop behind them. From the prompt of 13:57 on (Settings closed and opened again on Display) the background was plain black, and it stayed black for every later prompt in that boot. QEMU did not show this. The cause is not known yet; the administrator prompt session is looking at the read of the shown desktop under the GPU compositor.
- **Mistake (mine):** the stick card asked for `check`. This stick does not start the GPU self-test (no `gpu_selftest true`), so `check` waited 900 s for it. Not an R5 fault; the step did not belong on this card.
- **Not tested:** vkQuake2 (#4768 stays open; the syslog has no `sync list timeout`), Safe mode, SSH, the Installer, HaikuDepot and SoftwareUpdater, a second administrator.
- **Script:** `read-stick-logs.py` also copies `~/Documents` (and each account's), so a file saved during the test (here the PDFs) comes back with the logs.

## 2026-12-02 - R5Book: Security architecture page

- **Problem:** The security model (administrator at uid 1001, locked root, `sudo_server`, admin-only packages, shared uid 0 UI services, desktops per account) was spread over `docs/MULTIUSER.md`, `docs/LIBR5.md`, `admin-kit.html` and `accounts.html`, with no one picture for developers.
- **What changed:** New `docs/r5book/security.html` (Guides, linked from `index.html` and `r5book.js` nav and search). Seven layers in one inline SVG (kernel, accounts, uid 0 services, Admin Kit, asking for permission, desktops and sessions, your program), a sequence diagram of an admin request through the kernel-named sender, one of `sudo` to `sudo_server` (check, password, one-time token, `r5-sudo.sock`, fork/setuid), one of which desktop a window lands on, a developer table and a Limits section. The administrator prompt (#4784, merged the same day) is described as shipped, with two QEMU screenshots from that PR's test (`img/elevation-admin.png`, `img/elevation-unknown.png`); services that change the machine are shown with `r5_admin_sender_elevated()`, and the Limits now list that PR's open points (a Yes opens the machine settings folders to all of that person's programs, scripts show their interpreter, the standard-account prompt untested). Diagram styles (light and dark through the page variables) added to `r5book.css`.
- **Checked against main 42fb8d5472:** `R5Admin.cpp` (`r5_admin_sender_allowed()`), `SudoServer.cpp`/`Sudo.cpp`/`SudoProtocol.h`, `package/Root.cpp` (`sender_may_modify_location()`), `Desktop.cpp` (`r5_is_shared_ui_service()`, `AS_CREATE_APP`), `AppServer.cpp` (`AS_GET_DESKTOP`, handoff), `DebugServer.cpp`, `AccountAdmin.cpp` (grants, relock, `refresh_machine_settings_access()`), `LoginApp.cpp` (`clear_admin_grants()`), `KeyStoreServer.cpp`.
- **Limits:** Documentation only, nothing built. Isolation of desktops and key stores is described as implemented, not verified, as in `docs/MULTIUSER.md`.
- **Tested:** Rendered with headless Edge in light and dark (`generated/security-doc/`, not in git). No build, no QEMU.
## 2026-12-02 - Administrator prompt: Sign in asks Yes or No before a program changes the computer (BAdminKit::BAdminRequest, #68)

- **Problem:** The Settings lock asked for the password in the asking program's own window (`UnlockWindow` in libr5ui), so a program could draw a fake prompt or answer it. An administrator was always unlocked and was never asked. Graphical package installs by an administrator went through without a question. `input_server` loaded add-ons from the home folders, which since #68 belong to uid 1001, so a home add-on could click Yes.
- **What changed:**
  - `distro/admin` (libr5admin, added at the end): `r5_admin_sender_elevated()` (uid 0, or a team with a Yes in `/boot/system/settings/r5-machine-unlock`, a file owned by uid 0) and the class `BAdminKit::BAdminRequest` with `Go()` and `Go(BInvoker*)`, like `BAlert`. It sends `'r5ev'` to Login's admin port and asks for the answer with `'r5es'`. uid 0 gets `B_OK` at once. `r5_admin_sender_allowed()` is unchanged.
  - `distro/login` (`ElevationWindow.cpp/.h`, `LoginApp.cpp/.h`): Login queues the questions, switches to its own desktop over a dimmed picture of the screen (with the GPU also soft; made on the CPU), and shows the program, the publisher (the vendor of the package, only for a file in `/boot/system` on packagefs, read through `SYS:PACKAGE_FILE`) and details. An administrator answers Yes or No. A standard account picks an administrator and types that password; the password is checked by `admin_check_password()` and never logged. An unknown publisher gets an orange band and No as the default button. No answer in two minutes is No. Lock, switching people and Log out cancel the open questions and the grants. Only real mouse and key presses count: a click only when `GetMouse()` shows the button down over the deepest view under the pointer, Enter or Space only when `get_key_info()` shows the key down and the message goes to the focus view (review of #4784: a program could see the key and name the Yes button as target); scripting messages to the windows are refused.
  - A Yes lasts until that program ends (grant per team; Login removes grants of ended teams every second). `distro/users/AccountAdmin.cpp`: machine settings folders are only group-writable during a grant; the package-repositories cache stays group-writable.
  - Callers: the Settings lock (`distro/ui/AdminLock.cpp`, `UnlockWindow` removed), the Installer, and `BDaemonClient` in libpackage for system packages when the program has a `be_app` (HaikuDepot, SoftwareUpdater). `pkgman` in Terminal is refused with a line that says to use `sudo`; `sudo` keeps the text password.
  - An administrator now starts locked in Settings (owner's choice, AGENTS.md updated) and in the Bluetooth app; the Deskbar Bluetooth switch needs a Yes from Settings first.
  - Services that used `r5_admin_sender_allowed()` for machine changes now use `r5_admin_sender_elevated()`: power_daemon, print_server, sudo_server finish-install, package_daemon (system location), bluetooth_server. The shutdown check and the app_server screen-mode rule are unchanged.
  - app_server (`distro/rest/src/servers/app/ServerApp.cpp`, `distro/app_server/AppServer.cpp`, `distro/desktop/src/servers/app/AppServer.h`): `AS_READ_BITMAP` from a program on the hidden uid 0 desktop (Sign in) reads the desktop that is on screen, under the app_server desktop lock (`AppServer::R5ReadShownScreen()`). The read itself moved unchanged into `r5_read_desktop_screen()`. Owner's choice, 2 Dec 2026.
  - `distro/rest/src/servers/input/AddOnManager.cpp` (copy of the Haiku file): input_server loads add-ons only from the system folders; in Safe mode only from `/boot/system/add-ons`.
- **Mistakes, found and fixed:** the first build failed in `AddOnManager.cpp` (`B_SAFEMODE_SAFE_MODE` is in `driver_settings.h`). In QEMU: the prompt had a black background (Sign in read its own hidden desktop; fixed in app_server above); the publisher was the package name (`SYS:PACKAGE` is name and version, `SYS:PACKAGE_FILE` the file); the picture lost its red channel when app_server stretched it with `B_FILTER_BITMAP_BILINEAR` (now dimmed and blurred on the CPU); the three-line question for an unknown publisher cut off the buttons (`B_AUTO_UPDATE_SIZE_LIMITS` capped the height; `ElevationWindow::_FitToContent()` sizes the window). My first test script pressed the lock with `hey` and never reached the window; the test clicks with QEMU's tablet now.
- **Tested:** `scripts/build-locked.sh` (`jam_exit=0`, `mesa_exit=0`). QEMU AMD64 (KVM, std VGA, Lavapipe) on a private copy of the image, `scripts/qemu-admin-prompt.py` with `scripts/admin-prompt-guest.sh`, screendumps checked by eye:
  - as the administrator (`uid=1001`, group `admin`): Settings, Display is gray before the lock; a click on the lock shows the prompt on Sign in's screen over the blurred, dimmed desktop, "Verified publisher: Haiku Project", Yes is the default; Enter answers Yes, Settings opens, the grant file has `team N`; after Settings quits the grant is gone and a new Settings is gray; no answer for 125 s gives "no answer" and stays gray.
  - `hey` to Login (`'elys'` to its window, `'elan'` to the application) while the prompt is open: no answer, the prompt stays.
  - a copy of Settings in `/boot/home`: "Publisher: Unknown", "File origin: Hard drive on this computer", orange band, No is the default; Enter keeps Settings locked.
  - `pkgman install` without `sudo`: refused with the `sudo` hint (exit 1); `sudo -S pkgman install` and `uninstall` of a local package: exit 0.
- **Not tested:** the standard-account flow (administrator cards or list, password), Safe mode, the Installer, HaikuDepot and SoftwareUpdater, a real GPU, more than one screen, input_server add-on folders, the Bluetooth app and Deskbar switch.
- **Limits:** a program started by a system interpreter (bash, python, hey) shows as that verified interpreter; showing the arguments is a follow-up. The libpackage reason text is English only. The password rule still has copies (sudo_server, Login). The keystore access window has no forged-input check; `IS_SET_MOUSE_POSITION` is not guarded. Any team of the person with a Yes can write the machine settings folders while the grant is open. app_server's bilinear stretch of a `B_RGB32` bitmap drops the red channel (seen here; not fixed in app_server).

## 2026-12-02 - Stick boot tools come from source, not from the Mesa package

- **Problem:** the stick boot tools in `distro/graphics/boot/` reached the image only inside the prebuilt, pinned `mesa_radv-25.3.6-14` package (`distro/mesa/pack-radv.py`). After a change on `main` (as `check` in #4771) the stick kept the old copy until Mesa was packed again, so `scripts/check-pre-stick.py` refused the stick with `MIX: check in the image is not <head>`.
- **What changed:** `scripts/apply-overlay.sh` copies the tools (all of `distro/graphics/boot/` except the `radeon_hd` settings) to `data/r5_boot_tools/` in the Haiku tree, LF and mode 0755. `distro/UserBuildConfig` installs them with Haiku's `AddFilesToHaikuImage system non-packaged bin`. Haiku's `PATH` puts `/boot/system/non-packaged/bin` before `/bin`, so the image copy wins over the old one still in the Mesa package. `scripts/check-pre-stick.py` reads the tools from `/boot/system/non-packaged/bin` of the image and still fails on a sha256 mismatch, and now also on a missing executable bit; it no longer extracts `mesa_radv`. `distro/mesa/pack-radv.py` no longer packs the tools, so the next Mesa package drops the old copies. Documented in `docs/STICK-BOOT-TOOLS.md`.
- **Limits:** the old copies stay in `/boot/system/bin` until `mesa_radv` is packed again; a tool called by its full `/boot/system/bin/...` path would still run the old one (nothing in the repository does that). Not booted.
- **Tested:** one `scripts/build-locked.sh @r5-anyboot` in this worktree (jam exit 0), `scripts/plant-m10-stick.sh`, then `py scripts/check-pre-stick.py` on that anyboot image under the same build lock: all 13 tools match HEAD and are executable in `/boot/system/non-packaged/bin`, `pre-stick ok`, no `MIX` line. No QEMU, no stick, not booted on hardware.

## 2026-12-02 - Administrator at uid 1001 from the image, R5 sudo, admin-only packages/Installer, and #4774 follow-ups (#68, #4755)

- **Problem:** New images still shipped `user` at uid 0 (relying on runtime migration at first Sign in), `root` was not locked until after first Sign in, there was no `sudo` in Terminal/Safe mode/SSH, `package_daemon` accepted system package commits from any uid while non-root administrators hit `EACCES` creating transactions in the client process, `Installer` could not call `SetOwner()` or read `0600` `/etc/shadow` from a live desktop and overwrote existing `passwd`/`group`/`shadow` on reinstall, and PR #4774 left three follow-ups (`r5_is_shared_ui_service()` signature-only match, `registrar` allowlist check, and `debug_server` crash dialogs for hidden users).
- **Image identity & autologin (#68):**
  - `distro/UserBuildConfig`, `distro/rest/build/jam/images/definitions/common-tail`, `distro/image/r5_late_image`: new images ship `root` at uid 0 (home `/boot/system/var/root` mode `0700`, locked `!` in `/etc/shadow` mode `0600`) and `user` at uid 1001, gid 100 (`users`), home `/boot/home`, member of group `admin` (`gid 103`). `sshd` keeps uid 1000.
  - `/boot/home` is intentionally left owned by `0:0` in the image so Login's existing `first_home_walk_needed()` / `own_first_home()` runs on first Sign in and hands over both `/boot/home` and FirstBootPrompt's `Locale settings` and `Key_map`. Existing disks with `user` at uid 0 keep `migrate_admin_off_root()` unchanged.
  - `distro/rest/src/bin/autologin.cpp`: starts `"root"` explicitly (falling back to `getpwuid(0)` only on unmigrated disks where `root` does not exist yet).
  - `distro/desktop/src/servers/registrar/AuthenticationManager.cpp`: `fchmod(..., 0600)` when writing `/etc/shadow`.
  - `distro/users/AccountAdmin.cpp`: `refresh_machine_settings_access()` also grants group `admin` write access to `/boot/system/cache/package-repositories` and keeps `/etc/shadow` mode `0600`.
- **R5 `sudo` and `sudo_server` (#4755):**
  - `distro/sudo/` (`SudoProtocol.h`, `Sudo.cpp`, `SudoServer.cpp`, `Jamfile`) and `scripts/apply-sudo.py` (hooked into `scripts/apply-overlay.sh`): unprivileged `/boot/system/bin/sudo` (never setuid; Haiku's `runtime_loader` reads `LIBRARY_PATH`) sends requests via `r5_admin_send()` to the headless uid 0 `/boot/system/servers/sudo_server` (`data/launch/system`, without `no_safemode`, so it works in Safe mode and over SSH).
  - Authorization checks explicit membership in group `admin` (not standard users, not guest, and not a Settings unlock grant) and the caller's own password (`BPasswordHash::Verify()` / `crypt()`). I/O descriptors are passed over `/boot/system/var/run/r5-sudo.sock` via `SCM_RIGHTS` with a single-use 128-bit token. Passwords are wiped immediately and never logged.
- **Package management & Installer (#68):**
  - `distro/rest/src/servers/package/` (`PackageDaemon.*`, `Root.*`, `Volume.*`, `Jamfile`) and `distro/package/src/servers/package/CommitTransactionHandler.cpp`: `package_daemon` exposes a `libr5admin` admin port, refuses `B_MESSAGE_COMMIT_TRANSACTION` on its normal port, creates `transaction-N` owned by the verified caller (`0700`), normalizes system `.hpkg` files to `0:0` `0644`, and removes the empty transaction directory after commit.
  - `distro/rest/src/kits/package/` (`DaemonClient.cpp`, `manager/PackageManager.cpp`, `Jamfile`): `BDaemonClient::CreateTransaction()` and `CommitTransaction()` go through `r5_admin_send()`; non-administrators get `"Only an administrator can install or update system packages."` in `pkgman`, `HaikuDepot`, and `SoftwareUpdater`.
  - `distro/rest/src/apps/installer/` (`WorkerThread.cpp`, `Jamfile`): preserves existing `passwd`, `group`, and `shadow` on reinstall; refuses non-administrators via `r5_admin_query()`; delegates `SetOwner()` mirroring and `0600` `shadow` copy to `sudo_server` (`kMsgSudoFinishInstall`) when run from a live desktop.
- **PR #4774 follow-ups:**
  - `distro/desktop/src/servers/app/Desktop.cpp`: `r5_is_shared_ui_service()` now requires both the exact `/boot/system/servers/<service>` `B_APP_IMAGE` and parent = system `launch_daemon` (`uid 0`, `parent == B_SYSTEM_TEAM`), so a `sudo`-launched program claiming one of those signatures never moves across desktops. `registrar` stays on the allowlist because `ShutdownProcess::Do()` (`ShutdownProcess.cpp:748`) calls `InitGUIContext()` for `ShutdownWindow`.
  - `distro/rest/src/servers/debug/DebugServer.cpp`: `r5_wait_for_owner_desktop()` waits until `/boot/system/settings/r5-desktop-session` names the crashing team's uid before opening `DebugWindow` (returning `kActionKillTeam` if the team exits while waiting).
- **Mistakes caught in QEMU and fixed:**
  - `fs_shell` `chmod` requires 3-digit octal (`700`/`600`), not 4-digit (`0700`/`0600`); fixed in `distro/image/r5_late_image`.
  - `own_first_home()` (`distro/users/AccountAdmin.cpp`) stopped at `/boot/home/config` because it is a `packagefs` mountpoint (`st_dev != homeStat.st_dev`), leaving `Locale settings` and `Key_map` owned by `root:root`; fixed by also walking `/boot/home/config/settings` and `/boot/home/config/cache`.
- **Tested:** `scripts/build-locked.sh` (`jam_exit=0`, `mesa_exit=0`). QEMU AMD64 on a private copy of the fresh image (with screendumps checked visually):
  - `id` -> `uid=1001(user) gid=100(users) groups=100(users),101(party),103(admin)`, `$HOME=/boot/home`, `Key_map` and `Locale settings` owned by `user:users`, `r5-home-owner=1001`, `/etc/shadow` mode `0600`, `sshd` created at `uid=1000`, `alice` at `uid=1002`.
  - Desktop (`Tracker`, `Deskbar` at uid 1001) and Settings -> Users and Accounts (lock open, verified in screendump).
  - `sudo`: Try R5 empty password accepted / wrong password refused; after setting password, wrong password refused, right password -> `uid=0(root)`, `sudo -i` -> `uid=0(root)` with `HOME=/boot/system/var/root`; standard account `alice` -> `sudo: Only an administrator can do this.` (exit 1).
  - `pkgman`: local `.hpkg` install + run + uninstall succeeded as `user` (uid 1001, no `sudo`); as `alice` refused with `Only an administrator can install or update system packages.: Operation not allowed` (exit 1).
  - SSH: `user` `sudo -S id` -> `uid=0(root)` (exit 0); `root` SSH -> `Permission denied` (exit 255); `alice` `sudo id` -> `sudo: Only an administrator can do this.` (exit 1).
  - Safe mode: Sign in screendump verified, `sudo_server` running at uid 0, `sudo -S id` -> `uid=0(root)` (exit 0), wrong password refused (exit 1).
  - Logs: `0` occurrences of test passwords in `/boot/system/var/log/syslog` and `/boot/system/var/log/r5-session.log`.
  - `app_server` syslog confirmed `bluetooth_server`, `print_server`, and `debug_server` handed over cleanly to desktop 1001 under the hardened `r5_is_shared_ui_service()`.
- **Not tested / limits:** QEMU only (VirtualBox and real hardware are run later by the lead); live-desktop `Installer` reinstall onto a second disk, GUI `HaikuDepot`/`SoftwareUpdater`, hidden-user `debug_server` crash-dialog hold under fast user switching, and an unmigrated uid-0 disk boot were verified by code review only, not booted in QEMU. No kernel code was changed (no SMAP impact). `pkgman` still prints a benign `Failed to remove transaction directory: Permission denied` warning after `package_daemon` cleans up `transaction-N` because `rmdir` checks parent `0755` `administrative/` write permission before `ENOENT`.

## 2026-12-02 - Icons: sharper line glyphs (Restart, Shut down, eye, tray)

- **Problem:** the line glyphs of `libr5icons` (`r5_glyph_draw()`, `r5_glyph_bitmap()`, `r5_button_set_glyph()`; Restart and Shut down on Sign in and the lock screen) looked blurry and uneven at button size (12 to 16 px). Cause, from app_server's `Painter::_Align()`: the glyph view had no `B_SUBPIXEL_PRECISE`, so every point of a stroke, including each of the 64 points of an arc, was cut to a whole pixel and moved half a pixel; the pen (2.2 x side / 24, about 1.3 px) then fell between pixels, and the Restart arrow head was two loose lines.
- **What changed** (`distro/icons/R5Icons.cpp`, owner's choice B of three line weights, picture in `generated/sharp-glyphs/`): the glyph is painted at 4x into a subpixel-precise bitmap view and box-filtered down (`glyph_render()`, up to 128 px; larger glyphs are painted at 1x); the pen keeps today's weight (at least 1 px); the glyph is moved so grid 12 lies on a pixel center for an odd pen, and straight horizontal and vertical strokes and polygon edges are put on the final pixel grid (`glyph_space::Snap()`, `glyph_line()`, new `glyph_polygon()`); the Restart arrow head is a filled triangle. A glyph drawn straight into a view (only when the bitmap cannot be made) is not snapped. Level glyphs (`r5_level_glyph_draw()`) are unchanged. No API, number or shape change; `docs/ICONS.md` describes the drawing.
- **Tested:** before/after rendered on the host with `generated/sharp-glyphs/render.py` (a model of Painter's alignment, not app_server itself); `scripts/build-locked.sh`, exit 0 (`R5Icons.o` compiled, `libr5icons.so` linked).
- **Not tested:** the glyphs in R5 itself (no QEMU, no stick, by the owner's choice); the Deskbar tray at its own sizes.

## 2026-12-02 - Wallpaper: a wallpaper on every screen, with Span, a picture per screen and Solid color (#4747)

- **Problem:** with more than one screen only the main screen showed a wallpaper; the others showed the plain desktop colour. Tracker's desktop window covered the main screen only (app_server kept it there since the extended desktop of 30 Nov).
- **Owner's design (1 Dec 2026, `generated/wallpaper-multiscreen/INVENTORY.md`, 26 decisions):** behave like Windows 11 (Personalization > Background; Microsoft, "Change the desktop background in Windows"): the same picture on every screen by default, a picture per screen remembered by monitor key, one fit for all screens with Span among the fits, "Set for all screens" / "Set for screen N" on a right click, Solid color as the first card with colour dots and "Custom color…", no box titles, screens in one row numbered as on Display.
- **Tracker** (`distro/desktop/src/kits/tracker`, Haiku files copied in with R5 snippets: `BackgroundImage.cpp/.h`, `DeskWindow.h`):
  - the desktop window covers the rectangle around all screens (`BDeskWindow::_R5Layout()`); the pose view keeps the main screen's frame and coordinates, so icon places (saved per main-screen frame) do not move and icons stay on the main screen;
  - every other screen gets a plain view, a direct child of the top view, with its picture as a view bitmap (`BackgroundImage::R5SetScreens()`, `_R5ShowScreens()`); a record names its screen by monitor key, a screen without one shows the record for every screen; Span fills the rectangle around all screens and each screen shows its part;
  - a new folder made with the keyboard while the pointer is on another screen is placed on the main screen (`PoseView.cpp`).
- **app_server:** a desktop window stays at the top left of the desktop instead of the main screen (`Desktop.cpp` show and move snippets, `Window.cpp` at creation); `RedrawBackground()` gives the workspace colour to every desktop-background view of that window, not only the first.
- **Shared header** `<R5Wallpaper.h>` (private, `distro/desktop/headers/private/interface`): the R5 record fields `r5:bgndimginfofit` and `r5:bgndimginfoscreen`, the fits (Haiku's four plus Fit, Stretch, Span), `r5_wallpaper_destination()` and the screen list, used by Tracker and Settings so both place a picture the same way.
- **libr5ui** (`docs/LIBR5.md`, `docs/APPEARANCE-KIT.md`, R5Book Controls and Cards): `BScreenArrangement::SetScreenBitmap()` and `ScreenContentFrame()`, `BCardStrip::IndexAt()`, the new `BColorDots` (the Theme page's accent control, moved; the Theme page now uses it) and the new `BColorPicker` (written for R5; Icon-O-Matic's picker was not used, its licence is not MIT).
- **Settings, Wallpaper page:** rewritten as designed: the screen picture with each screen's wallpaper, the cards, Fit (the old "Scale to fit" cropped and is now called Fill), Browse…, a colour box beside Fit for Fit and Center, dragging for Manual instead of X and Y fields, "Same picture on every screen", Revert writes back the records from when the page was opened, Defaults (new) puts back the R5 picture with Fill on every screen and workspace. Catalog keys updated (`settings_wallpaper`, `r5ui`); nl, de and fr are not translated yet.
- **Mistakes, found in QEMU and fixed:**
  - the page's pictures were drawn in an offscreen view; scaled bitmaps lost their red channel there (cyan instead of light blue). The previews are now computed on the pixels;
  - the test script sent `'r5wp'` with quotes, which hey does not take; it takes `r5wp`;
  - after "Set for screen 2" the screen picture was one change behind, because the host saves after the page draws; the page now draws its own values;
  - 24 colour dots and "Custom color…" were wider than the page; there are 20 now.
- **Tested:** `scripts/build-locked.sh`, `jam_exit=0`. QEMU with `scripts/qemu-multiscreen.py` and the new `scripts/multiscreen-wallpaper-guest.sh` (drives the page with hey), test screen 1280x720 right of and left of (`multi_screen_place R5-0000-1 -1280 0`) the 1280x800 main screen. Checked in the pixels of a screendump of each screen (`generated/wallpaper-multiscreen/`): both screens show the picture as the image starts (same mean colour); with Span the column on each side of the seam differs by 0.0 (right and left); Solid color for screen 2 makes that screen exactly the desktop colour (51,102,152) while the main screen keeps its picture. The desktop window was `BRect(0,0,2559,799)` and, with the screen on the left, `BRect(-1280,0,1279,799)`; the icons stayed on the main screen. After the last two fixes one more run with the screen on the right (seam difference 0.03; the screen picture shows screen 2 solid at once) and one run with one screen (`plain`): the picture and the icons as before. The merge of `main` with #4774 (2 Dec) was not rebuilt (owner: no build); What's new moved to build 10085.
- **Not tested:** real hardware (the panel and HDMI come with the next stick); a screen plugged in or unplugged during a session; another main screen; dragging a Manual picture; "Custom color…" and the dots under the colour box (built, not opened in QEMU); Revert and Defaults by click; the old Backgrounds program saving over the R5 fields; dark mode; a font size other than 12.
- **Limits:** a click or a drop on another screen's desktop goes to a plain view that does nothing (there is no Tracker menu there). One desktop colour for all screens (per workspace, as before). The old Backgrounds program writes one picture for every screen when it saves. The page does not follow a screen change while it is open; open the page again.

## 2026-12-01 - Print setup visible after Sign in and complete PDF text layer (#4759)

- Problem:
  1. After Sign in, Print setup did not appear on the framebuffer and Enter did not reach OK.
  2. `Font page.pdf` only had the short labels (`Greek:`, `Cyrillic`, `Arabic:`, `Japan`) in the text layer; the Latin, Greek, Cyrillic, Arabic and Japanese sentences were missing.
- Cause (verified before changing):
  1. `print_server` starts at boot (`distro/print/launch/print_server`), so `AS_GET_DESKTOP` attaches it to Desktop 0 (`uid 0`). On Sign in, `AppServer::_ActivateDesktop()` hid Desktop 0 without handing uid 0 system services over to Desktop 1001 (`Desktop::_AdoptApp()` was only called in `_DestroyDesktop()`). A diagnostic log in `ServerApp::_CreateWindow()` confirmed `create window "Page setup" team 82 uid 0 desktop 0 shown 0` while `print_addon_server` (`"PDF Writer"`, started after Sign in) landed on `desktop 1001 shown 1`.
  2. `PDFWriter::ToUnicode()` (`distro/print/pdfwriter/PDFText.cpp`) appended 2-byte big-endian UCS-2 pairs with `BString::Append(pair, 2)`, which calls `strlen_clamp(pair, 2)` and drops every NUL byte — dropping all code points `< 0x100` so `unicode.Length()` only counted non-ASCII characters and truncated `DrawString()`. In addition, `NotoSansCJKjp-VF.otf` (CFF2, no `glyf`) is drawn as outlines with `BFont::GetGlyphShapes()`, which had no PDF text layer.
- Change:
  - `distro/desktop/src/servers/app/Desktop.h`, `Desktop.cpp`, `distro/app_server/AppServer.cpp`: on `AppServer::_ActivateDesktop()` to a user desktop (`uid >= 1000`), hand off only the four shared uid 0 UI system services (`r5_is_shared_ui_service()`: `application/x-vnd.Be-PSRV`, `application/x-vnd.Haiku-debug_server`, `application/x-vnd.Haiku-bluetooth_server`, `application/x-vnd.Be-ROST`) from hidden desktops to the shown desktop via `Desktop::HandoffSystemApps()` and the existing `Desktop::_AdoptApp()` (`kMsgAdoptApp`) path. `Login`, `input_server`, the uid 0 `notification_server`, headless daemons, and any user-launched root programs stay bound to their desktop and never move to another person's screen. Updated `docs/MULTIUSER.md` to match.
  - `distro/print/pdfwriter/PDFText.cpp`: `ToUnicode()` writes directly via `LockBuffer()` / `UnlockBuffer(outLen)` so NUL bytes in UCS-2 are preserved.
  - `distro/print/pdfwriter/PDFlibHaru.h`, `PDFlibHaru.cpp`, `PDFText.cpp`: wrap outline-drawn glyphs in `/Span << /ActualText <FEFF...> >> BDC ... EMC` with an invisible text anchor (`3 Tr`) so CFF/CFF2 faces such as `Noto Sans CJK JP` are included in the PDF text layer.
  - `scripts/pdf-font-page.cpp`, `scripts/pdf-fonts-guest.sh`, `scripts/qemu-pdf-fonts.py`: fix `Insert(split, kSecond, ...)` so `kSecond` is appended after `kFirst` instead of splitting `語` at offset 0; confirm Print setup with Enter (no `'cwok'` workaround) and with a mouse click on OK from StyledEdit; fix PDF filename extraction from `bfs_shell` output.
  - Merged `origin/main` (including `#4772` and `#4773`) into `r5/pdf-real-fonts`.
- Tested (QEMU KVM, AMD64 image built with `scripts/build-locked.sh`, 1 Dec 2026):
  - **Save as PDF & Print setup (administrator `user`, uid 1001):** screendumps `page.png` vs `pagesetup.png` show Print setup on screen (`36753/36783` pixels = 99.9% changed in `(160,80)-(343,281)`). Enter confirmed OK in `pdf-font-page` and wrote `Documents/Font page.pdf` (56,564 bytes, embedding `Manrope-Regular` and `NotoSerif-Regular`, no Helvetica); mouse click at `(300, 261)` confirmed OK in StyledEdit and wrote `Documents/Scripts.txt.pdf` (18,988 bytes, with "Saved as PDF" notification). Decompressing the PDF streams and decoding `/ToUnicode` CMaps and `/ActualText` spans in Python extracted all 12 lines of `Font page.pdf` verbatim (Manrope and Noto Serif: Latin, Greek `αβγδε Ω`, Cyrillic `Я журавль`, Arabic `العربية`, Japanese `あ日本語`).
  - **Multi-user hand-off & root-app isolation (`user` uid 1001 + standard account `alice` uid 1002):** one QEMU run covering Sign in, Lock & Unlock, Switch to `alice` and back, and Log out & Sign in again. Print setup appeared with 100.0% pixel diff in `(160,80)-(343,281)` on every transition (`u1_print`, `u1_unlocked_print`, `u2_print`, `u1_back_print`, `u1_relogin_print`). A uid 0 test window (`Root test app`, solid red) started on `user`'s desktop stayed isolated on Desktop 1001 (`100.0%` red on `u1_base`/`u1_unlocked`/`u1_back`, `0.0%` red on `locked` and `u2_base` / `u2_print`). Syslog confirms only `bluetooth_server`, `print_server`, and `debug_server` moved on user switches.
  - **Multiscreen left test screen (`scripts/qemu-multiscreen.py`, `R5_MS_EXTRA="multi_screen_place R5-0000-1 -1280 0"`, `R5_MS_POINTER=usb-mouse`):** `input_server` stayed untouched on Desktop 0; syslog logged `input_server: screen bounds -1280,0 2560x800, main 0,0 1280x800, 2 screen(s), pointer 640,400 -> 640,400 (not moved since start, middle of the main screen)` and `app_server: shown, pointer at 1920,400 (client 640,400)`; `base.png` shows the pointer in the middle of the main screen.
- Limits / not tested:
  - No real printer was tested (only Save as PDF in QEMU).
  - `pdftotext` is not installed on the build host, so text extraction was verified by parsing the PDF content streams, `/ToUnicode` CMaps, and `/ActualText` spans in Python rather than running the `pdftotext` binary directly.
  - Not tested on the 5625U or with a rendered pixel comparison of the PDF against the screen.

## 2026-12-01 - Save as PDF embeds the font on the page (#4759)

- Problem: Save as PDF wrote the page in Helvetica. Latin looked right. Greek, Cyrillic, Arabic and Japanese became "?".
- Cause, from the code and the fonts in the image, before the fix:
  - `Fonts::ttf_get_fontname()` (`distro/print/pdfwriter/Fonts.cpp`) reads a TrueType table directory entry as 12 bytes. An entry is 16 bytes (tag, checksum, offset, length). The length was never read, so the walk left the name table and `p->fontFiles` stayed empty.
  - Checked on `distro/fonts/manrope/manrope-regular.ttf` (the system font, glyf, name "Manrope" / "Regular", fsType 0): the broken walk does not see the `name` table. The same walk misses `NotoSans-Regular.ttf` and `NotoSerif-Regular.ttf` from `noto-20260201-1`.
  - With an empty list, the fallback names ("Noto Sans-Regular", "DejaVu Sans-Book", "Manrope-Regular") were never found, so `PDF_findfont()` used Helvetica and WinAnsi, which stores anything outside Latin-1 as "?".
  - libharu was not the first failure. It can embed these TrueType files (glyf, Windows English name ids 6 and 2). It cannot embed OpenType CFF. The CJK font in the image is `NotoSansCJKjp-VF.otf` (CFF2, no glyf, 30,766,960 bytes), from `noto_sans_cjk_jp-2.004-2`.
- Change:
  - The table walk reads the length. A `.ttc` is scanned face by face. Only a face with a `glyf` table is registered, under the family and style FreeType gives `BFont` (Windows English, typographic name when the file has one).
  - That face is embedded with UTF-8. A character the face does not have follows the screen's fallback list (Noto Sans, Noto Sans Thai, Noto Sans CJK JP, the symbol fonts, Noto Color Emoji).
  - A face libharu cannot embed is drawn with `BFont::GetGlyphShapes()` (the outlines). Helvetica is used only when no font file was found, and that choice is logged.
- Tested, QEMU, administrator (login `user`, uid 1001), AMD64 image, 1 Dec 2026. Not a 5625U boot.
  - Print setup is created at 160,80 and OK is enabled from the driver's defaults (one page, all pages, one copy). The off-screen application-modal alert that used to keep the printing program in front is gone. The window reports itself shown. A pixel diff of the framebuffer before and after it opens changes 36 pixels (the clock). The dialog is not on the screen, and Enter does not reach OK. Sending the window's OK message does confirm the job.
  - `Documents/Font page.pdf` is 44,531 bytes. It embeds `Manrope-Regular` and `NotoSerif-Regular` (`/FontFile2` twice, no Helvetica). The text layer has the labels Greek, Cyrillic, Arabic and Japan for both faces, and not the sentences or the non-Latin letters. Before that, a crash in `convert_from_utf8` (`utf8_mbtowc`) aborted the same page; `ToUnicode` now decodes UTF-8 itself. An earlier StyledEdit PDF from the same day (`Scripts.txt.pdf`, 18,895 bytes) embedded Manrope and did put more of the document in the text layer.
  - Syslog: `PDF Writer fonts: 104 font files, 104 named, 102 TrueType outlines, 0 rejected`, then the two embeds. The CJK face is logged as not TrueType (no glyf). The image has no Arabic font.
- Not tested: a boot on the 5625U, a standard account, and a rendered pixel comparison of the PDF against the screen.

## 2026-12-01 - Stick 57: the pointer stays on the main screen on real hardware; no compositor freeze in vkQuake2 (#4760, #4768)

- **Stick:** anyboot from `main` d46ec363d4 (#4771, #4772, #4773), `scripts/plant-display-core-stick.sh --default --gpu-debug`, written with `scripts/write-stick.py --no-source-check` (owner's yes). The pre-stick check refused only the boot script `check`: the image has the copy from the pinned `mesa_radv` package of 26 Nov, without the `fence-stall.txt` collection of #4771. Everything else matched `main`. Logs: `generated/boot-5625u-57`.
- **Pointer (#4760, closed):** the reference laptop, internal panel as main screen, HDMI placed to the left in the owner's settings (`multi_screen_place ... -1480 43`).
  - At start: `input_server: ... pointer 960,540 -> 960,540 (not moved since start, middle of the main screen)`.
  - The login screen uses the default layout (HDMI to the right, `1 at 1920,0`). The saved layout is applied after Sign in: `client origin 0,0 -> 1920,0`, `placed 3840x1123, main 0, 0 at 1920,0, 1 at 0,43`, and the pointer stays on the main screen (`pointer 799,443 -> 799,443 (same place on its screen)`, `set mouse position 799,443 (client) at 2719,443`).
- **Compositor (#4768, still open):** `gpu compositor on radv`; vkQuake2 was played with map changes (owner) and the screen did not freeze. With `gpu_debug true` the syslog has no `sync list timeout`, no late fence and no fallback to the CPU mode. One boot, so this does not prove the stall is gone.
- **Touch screen:** does not work at all (owner). The controller `04f3:2f96` is found and published as `input/mouse/i2c/0`, `input/tablet/i2c/0` and `/1` and `input/keyboard/i2c/0`, but no touch reaches the desktop. New issue #4775.
- **Mistakes:**
  - I first wrote on #4760 that touch landed where it was touched. That was wrong: touch never worked. The comment is corrected and points to #4775.
  - The first write looked like a success: `write-stick.py` printed the old `.write.log` of 14:21, because the pre-stick check failed in the elevated window, where its output is not shown. Only `exit=0` with a fresh start time counts.
  - `check-pre-stick.py` run from WSL cannot read a Windows worktree's git (`MIX: cannot read the branch head`); run it from Windows Python.
- **Not tested:** a screen plugged in during a session, changing the main screen in Settings, a mode change, Log out, a screen above the main screen.

## 2026-12-01 - Display: the pointer starts in the middle of the main screen, and a tablet or touch screen lands on it (#4760)

- **Problem:** with a second screen left of (or above) the main screen, the pointer started on that other screen after Sign in, and a tablet tap landed on it too (QEMU, `generated/ms-origin-qemu-1dec/ms-origin-run-5`).
- **Path of the pointer, from the measured syslog of that run:**
  - app_server lays out both screens at start (`multi_screen: placed 2560x800, main 0, 0 at 1280,0, 1 at 0,0, client origin 1280,0`).
  - input_server starts and puts the pointer in the middle of its `BScreen` (`InputServer::_InitKeyboardMouseStates()`: `screen 0,0 1280x800, pointer starts at 640,400`): right, the login desktop is shown.
  - Sign in shows desktop 1001; app_server starts its cursor in the middle of the main screen (`Desktop::Init()`; `shown, pointer at 1920,400 (client 640,400)`): right.
  - `Desktop::Activate()` sends the bounds (`IS_SCREEN_BOUNDS_UPDATED`); input_server took the main screen from its own `BScreen` (`input_server: screen bounds -1280,0 2560x800, main -1280,0 1280x800, pointer 640,400 -> -640,400`) and sent the pointer there (`set mouse position -640,400 (client) at 640,400`). **This is the wrong step.**
- **Cause:** input_server is a uid 0 program, so its `BScreen` asks the uid 0 (login) desktop. After Sign in that desktop is hidden: `VirtualScreen::SetOffscreen()` empties its screen list and gives it one frame at (0, 0), while its client origin stays at the last layout's (1280, 0) (`R5Origin()` is kept while hidden). `Desktop::GetScreenFrame()` then answers (0, 0, 1279, 799), and `AS_GET_SCREEN_FRAME` moves that by the kept origin to (-1280, 0, -1, 799): the left screen. input_server used that as the main screen for the pointer's start and for absolute devices (`sMainFrame`).
- **Change:** the shown desktop tells input_server where the screens are; input_server no longer asks its own `BScreen` at a layout change.
  - app_server: `IS_SCREEN_BOUNDS_UPDATED` also carries `be:main_bounds` and, per screen, `be:screen_frame` and `be:screen_id`, in client coordinates (`Desktop::_R5AddScreens()`), from `Activate()` and `_ScreenChanged()`. New `EventStream::R5UpdateScreens()` and `InputManager::R5UpdateScreens()` (Haiku's `EventStream.h`, `InputManager.h/.cpp` copied to `distro/desktop`); the old `UpdateScreenBounds()` stays.
  - app_server: when input_server registers (`AS_REGISTER_INPUT_SERVER`), the shown desktop sends its screens at once (`Desktop::R5SendScreensToInput()`). Before, input_server only knew the main screen until the first layout change, so on the login screen the pointer could not reach the left screen.
  - input_server (`IS_SCREEN_BOUNDS_UPDATED`): not moved since start, the middle of the main screen; on a screen that is still there, the same place on that screen (scaled when its mode changed, as Haiku scales over one screen), so a screen plugged in later or another main screen chosen in Settings does not move the pointer to another screen; its screen gone, the middle of the main screen; otherwise it keeps its place. A sender without the new fields (Haiku's) counts as one screen.
- **Which system does it the same way:** GNOME mutter puts the pointer on the primary monitor at start (`init_pointer_position()` in `src/backends/meta-backend.c`, current `main`, read 1 Dec 2026; it puts it at 90 % of the primary monitor, out of the way of the login screen, R5 keeps the middle as the owner asked). Earlier mutter centered it on the primary monitor (GNOME bug 746896, already in `docs/DISPLAY-CORE.md`).
- **Tested:** build `scripts/build-locked.sh`, `jam_exit=0` (the first build failed on two mistakes of mine: a name clash in `Desktop.cpp` and a broken `\n` in two syslog strings; fixed). One QEMU run, test screen 1280x720 LEFT of the main screen (`R5_MS_EXTRA="multi_screen_place R5-0000-1 -1280 0"`, `scripts/multiscreen-origin-guest.sh`), evidence in `generated/pointer-4760-qemu/` of the main checkout:
  - syslog at input_server start: `screen bounds -1280,0 2560x800, main 0,0 1280x800, 2 screen(s), pointer 640,400 -> 640,400`; after Sign in the same line, and `app_server: set mouse position 640,400 (client) at 1920,400`;
  - `base.png` (pixels): the pointer is in the middle of the main screen; the left screen's picture `r5-screen-1-base.png` has no pointer;
  - `context-main.png`: a tablet tap at 1040,560 of the main screen and a right click open Tracker's context menu exactly there;
  - `r5-screen-1-context-left.png`: after relative steps to the left and a right click, a context menu opens on the left screen, kept inside its 720 rows.
- **Not proven:**
  - On the left screen the menu was Tracker's desktop menu, not the menu of the Tracker window under it, and `context-left-main.png` then shows the pointer at 5,400 of the main screen. Likely the test, not this change: QEMU sends the button to the USB tablet, whose report carries its last absolute place (the tap at 5,400). Not checked; a next run should click with the relative mouse (`input-send-event` with its `device`).
  - No hardware boot; no Log out, no screen plugged in later, no main screen changed in Settings, no mode change: those follow from the rule above, not from a run.
- **Limits:** if input_server restarts while someone is signed in, its desktop is hidden and it knows the right screens only after the next layout change or switch. Other uid 0 programs that ask `BScreen` while the login desktop is hidden get the same wrong frame (not part of this fix).

## 2026-12-01 - Display: the main screen is at (0, 0) for applications; windows open on it; menus follow their screen (pointer start #4760 still open)

- **Problem** (owner, stick 56, HDMI left of the panel; `generated/boot-5625u-56`):
  - StyledEdit opened in the top left corner of the LEFT screen;
  - every window menu and context menu (StyledEdit's File menu, Tracker's context menu) opened on the main screen instead of beside its window;
  - the pointer started on the other screen (#4760).
- **Cause:**
  - The desktop's (0, 0) was the top left of the leftmost screen (`layout desktop 3840x1112, main 0, 0 at 1920,32, 1 at 0,0`), so a program that opens at a fixed place landed on the left screen.
  - `BMenu::_CalcFrame()` kept a menu inside `BScreen(Window())`, the screen of the menu's own hidden window. app_server gave a hidden window no screen, so that was always the main screen.
  - app_server started the cursor in the middle of the whole desktop, and the signed-in desktop kept the cursor of the hidden one.
- **The owner's decisions (1 Dec):** the main screen is always at (0, 0), as on Windows and macOS, and a screen left of or above it is negative; a new window opens where the program asks, one on no screen goes to the main screen; menus stay on the screen of their window or of the click; the pointer starts in the middle of the main screen.
- **Chosen path:** applications see the main screen at (0, 0); inside app_server the desktop still starts at (0, 0). app_server draws the whole desktop into one buffer, and Painter/AGG, the compositor and `R5OutputHWInterface` index it from (0, 0); negative coordinates there would mean changing all drawing. Instead every point and frame that crosses between app_server and a client is moved by the main screen's place (`VirtualScreen::R5Origin()`), in one place per message.
- **Every place that assumed coordinates are not negative, and what changed:**
  - app_server (`VirtualScreen`, `Desktop`, the compositor, `R5OutputHWInterface`): the buffer side stays non-negative, unchanged. New: `R5Origin()`, `R5ToClient()`, `R5FromClient()`; the origin is kept while a desktop is hidden.
  - `ServerApp`: window creation frame, `AS_GET_CURSOR_POSITION`, `AS_GET_SCREEN_FRAME`, `AS_READ_BITMAP` area; `AS_GET_SCREEN_ID_FROM_WINDOW` now answers the screen with most of the window where it is now, also while hidden.
  - `ServerWindow`: `AS_WINDOW_MOVE`, the creation and size-limit replies, `AS_GET_MOUSE`, `B_SCREEN_CHANGED`, the decorator settings' tab frame. `Window`: `B_WINDOW_MOVED` and the update origin.
  - `EventDispatcher`: the pointer from input_server and from the cursor thread, `screen_where`, `_drop_point_`. `Desktop`: `get_window_info()`, the bounds sent to input_server.
  - input_server and app_server: the shared cursor word held x and y as unsigned 16-bit values, so a place left of the main screen could not pass; now signed.
  - When the origin moves, a shown window that did not move hears `B_WINDOW_MOVED`, a hidden one moves with the origin. On show the windows move by as much as the origin moved (before: by the main screen's place, also again after a hide).
  - Tracker (`DeskWindow.cpp`), the Deskbar and the Display page (`BScreenArrangement`, `multi_screen_place`): no change needed. They use `BScreen` frames, the Display page stores places relative to the main screen; a stale comment on the Display page that said a place left of the main screen is not taken is corrected.
  - libbe: `BMenu::_CalcFrame()` and the tool tip (`ToolTipManager.cpp`, now in `distro/desktop`) take the screen under where they open (`R5ScreenAt.h`, private); a submenu takes its menu's screen. No API or ABI change.
- **New windows:** a normal or modal window on no screen moves to the main screen when it is shown (`Desktop::_R5PlaceOnMainScreen()`); windows that center themselves are not touched.
- **Pointer (#4760), still open:** app_server now starts the cursor in the middle of the main screen. In QEMU input_server then moves it to the left screen, so the pointer still starts there; the owner chose not to fix that in this change. Measurement lines stay in (one syslog line per rare event): `input_server: screen … pointer starts at`, `input_server: screen bounds …, main …, pointer A -> B`, `input_server: set mouse position`, `app_server: set mouse position X,Y (client) at X,Y`, `app_server: shown, pointer at`. What they show:
  - `app_server: shown, pointer at 1920,400 (client 640,400)`: right, the middle of the main screen;
  - `input_server: screen bounds -1280,0 2560x800, main -1280,0 1280x800, pointer 640,400 -> -640,400`: input_server reads the main screen as the LEFT one and puts the pointer in its middle;
  - likely cause, not proven: input_server asks the login desktop, which is hidden after sign-in; a hidden desktop answers `BScreen::Frame()` from the screen configuration that `VirtualScreen::AddScreen()` recorded before the left screen moved the main one.
  - `input_server: set mouse position without a "where"` once at start, from an unknown sender.
- **Test script:** `scripts/qemu-multiscreen.py` takes another guest script (`R5_MS_GUEST`), a time limit, and "key" and "click" requests from the guest; `scripts/multiscreen-origin-guest.sh` checks the four decisions with the test screen left of the main screen.
- **Where the rules come from** (owner: copy proven behavior): a table in `docs/DISPLAY-CORE.md` names, per rule, which system does it that way (Windows, macOS, GNOME, GTK, Qt) and where it is documented. Every link was checked by search on 1 Dec, except `QMenu::popup` and the submenu row, marked "(not checked)". The Apple `NSWindow` reference page was not found; the table cites Apple's archived window guide instead. No Linux code was copied.
- **Desk review** of the whole diff against the list above: every message that carries a screen point or frame between app_server and a client is moved once, in one direction; pointer events injected inside app_server (fake moves, idle) carry no position; offscreen windows are left alone.
- **Tested:**
  - Build: `scripts/build-locked.sh`, exit 0, six times, including once after merging `main` (the second after the VirtualBox modules were relinked; the third with the measurement lines). The first build after the VirtualBox rebuild panicked in QEMU at `vboxvideo` (modules linked with RELRO); not this change, fixed by relinking them.
  - QEMU, test screen 1280x720 LEFT of the main screen (1280x800), `generated/ms-origin-run-3` (also `generated/ms-origin-qemu-1dec/` in the main checkout), no panic:
    - layout `main 0, 0 at 1280,0, 1 at 0,0, client origin 1280,0`;
    - the Deskbar at client `1023,0 – 1279,165`, the top right of the main screen; Tracker's desktop window at `0,0 – 1279,799`;
    - StyledEdit opens at `7,26`, a Tracker window at `84,48`: on the main screen;
    - windows set to `-1000,150` and `-1200,100` show on the left screen at the right place (pixels of the test screen);
    - a window moved to `-5000,-3000` while hidden is at `0,0` of the main screen when shown (`window "Untitled 1" … moved to the main screen`).
  - **Mistake, found by comparing with `main` (owner's check), and fixed:** app_server sent each view's update rect (`View::AddTokensForViewsInRegion()`) in its own screen coordinates; the client turns it into view coordinates with its client frame (`BView::_Draw()`). With a screen left of the main screen, every view that only draws inside its update rect drew nothing: the menu bars, scroll bars, Tracker's icons and rows, the desktop icons, the Deskbar's R5 button and app list; newly exposed parts stayed black. The same image on `main` (`ms-base-main`) and this branch with the test screen on the right (client origin (0, 0), `ms-origin-right`) drew everything, which pinned it to the coordinate shift. The update rect is now in client coordinates. This message was missing from the list of places above.
  - After that fix (`ms-origin-run-5`, screen left, build after merging `main`): everything draws; StyledEdit's File menu, opened with Command+Escape, opens under its window on the main screen and, with the window on the left screen, on the left screen; the other checks as above.
  - Not shown in QEMU: Tracker's context menu on either screen. The test's tablet tap landed on the left screen: input_server maps absolute devices onto the main screen it reads, which is the left one (#4760, below). So a touch screen or tablet would land on the wrong screen too when a screen is placed left of the main screen at start.
  - The test script first moved the pointer with `hey input_server 'Ismp'`, which never reached input_server; it now uses Command+Escape, the USB tablet and a second, relative USB mouse.
- **Limits:** `BDirectWindow` still gets its clipping in buffer pixels. A program that keeps its own copy of a screen frame from before a layout change sees the old numbers until `B_SCREEN_CHANGED`.

## 2026-12-01 - Graphics: non-freezing compositor fence recovery, retire-thread race fix, and stall logging (#4768)

- Problem: on stick 56 (5625U, RADV, Display Core on), `app_server`'s compositor fence stopped signaling while vkQuake2 ran. The compose thread blocked synchronously for 15 s + 5 s (`kFenceLimit` + `kFenceGraceNs`), freezing the whole desktop and starving vkQuake2 of swapchain releases until it timed out after 4.29 s. The GFX9 ring itself was not hung (Skia kept freeing GPU buffers during the stall and vkQuake2 ran again on RADV at 386–406 s with no reset), so the 10 s hang watchdog never fired, and `gpu_sync_wait_list()` logged nothing on timeout.
- Changes:
  - Kernel (`r5_gpu_core.cpp`, `r5_gpu_backend.h`, `radeon_hd/r5_gpu.cpp`): fixed the missed-interrupt race in `gpu_retire_has_work()` so any live unretired job keeps the 1 s fallback timer armed until `r5_gpu_eop()` retires it (matching Linux `amdgpu_fence_schedule_fallback`). Added rate-limited (1/s) `radeon_hd: sync list timeout ...` logging in `gpu_sync_wait_list()` (handle, `submitted`, `point`, `flags`, `seen`, `sHighestSequence`, `wakes`, `msi`, `eop`, and matching live job/age) plus a one-shot `gpu_hw_dump("sync list timeout")` after 2 s, and an additive `irq_counts` op at the end of `r5_gpu_backend_ops`. The fixed GFX9 ring, fence, reset, and shutdown contracts in `docs/GRAPHICS.md` are unchanged.
  - SMAP review: `gpu_log_sync_list_timeout()` touches no user pointers; `gpu_sync_wait_list()` copies user buffers via `gpu_copy_in()` / `gpu_copy_user()` (each checked with `is_user_address_range()` and `user_memcpy()`) before calling it.
  - Compositor (`Compositor.cpp`, `Compositor.h`, `CompositorPrivate.h`, `docs/APP-SERVER-COMPOSITOR.md`): replaced the synchronous 15 s + 5 s wait on the compose thread with a bounded 100 ms per-frame wait (`kFenceSlice`) and non-blocking frame skipping in `_PollPendingFence()` (following Mutter's `ClutterFrameClock` pattern) while keeping window buffers/images/signals alive in the slot, keeping `share->current` held until the fence signals (guarded in `_DrainComposeSlots()` / pause too), and continuing to retire overtaken client shares via `_ShareRetireDone()`. Kept the 15 s `kFenceLimit` + 5 s `kFenceGraceNs` threshold so Decision 14 (10 s kernel watchdog resets first and the compositor restarts once) remains intact, along with `compose fence still busy: window memory kept` and `compositor device kept: the gpu is still busy`. Added site/slot/signals/shares/skipped fields to `compose late` and a `gpu_compositor_timeout true` test switch.
  - Stick tools (`distro/graphics/boot/check`, `scripts/plant-display-core-stick.sh`): `check` now accepts `gpu_debug true` in boot 1 settings and extracts any `compose late` / `compose fence still busy` / `gpu compositor off:` / `sync list timeout` lines into `fence-stall.txt`. `plant-display-core-stick.sh` gains `--gpu-debug` to plant `gpu_debug true` next to the Display Core defaults.
- Tested:
  - Host: `scripts/test-r5-hang.cpp` (`ok hang policy 10 cases`), `bash -n scripts/plant-display-core-stick.sh`, `sh -n distro/graphics/boot/check`, and `boot/check` extraction test (`fence-stall.txt`, 4 lines).
  - Build: `scripts/build-locked.sh` in WSL (`jam_exit=0`, `mesa_exit=0`).
  - QEMU (KVM, Lavapipe, own copy of `r5-os.image` deleted afterwards) with `gpu_compositor_timeout true` and `gpu_debug true`: booted cleanly, drew the splash and Sign in screen (pixels verified via QMP `screendump`), skipped frames across the full 15 s + 5 s threshold without freezing, logged the new `compose late ... site sync frameSlot ... signals ... shares ... skipped ...` lines, kept window memory (`compose fence still busy: window memory kept`), fell back to Painter (`gpu compositor off: fence timeout`, `compositor device kept: the gpu is still busy`), and shut down cleanly.
- Limits: the RADV hardware stall and kernel `sync list timeout` path require the next 5625U stick (not reproducible on Lavapipe in QEMU).

## 2026-12-01 - vkQuake2: an error message instead of a crash, FPS counter, new first-start texts (1.5.10-3)

- Problem (stick 56, 5625U): vkQuake2 crashed into the debugger in `Sys_Error` (`strchrnul`, called from `SCR_UpdateScreen`), the desktop stalled, sound was gone after a restart, and the first-start window had a gray band and a cut-off Cancel button.
- Cause of the crash: the fork's `r5/sys_r5.c` `Sys_Error` ran `CL_Shutdown()` before formatting its message. The executable exports `Sys_Error`, so `ref_vk.so` calls it directly; the shutdown unloaded `ref_vk.so`, which held the format string.
- The error behind it: `QVk_BeginFrame()` (`ref_vk/vk_common.c`) waits at most `UINT32_MAX` ns (4.29 s) in `vkAcquireNextImageKHR` and treated `VK_TIMEOUT` as fatal. In the syslog, `app_server: compose late` starts at 181.2 s and the crash comes at 185.6 s: the compositor stalled first, and the game gave up after those 4.3 s.
- Desktop stall, not changed in this round: the compositor's own compose fence (`Compositor.cpp`, `_WaitComposeSlot` and the wait after submit) did not signal for 18 s, from before the game crashed, and app_server switched to the CPU mode (`gpu compositor off: fence timeout`, `the gpu is still busy`). The kernel logged no `gpu hang` line, so its watchdog (`r5_gpu_core.cpp`, 10 s) did not see a stuck ring job. The wait is in app_server and the kernel path, not on the crashed program's surface (the compose never waits on a program's fence, `_ShareReady` uses timeout 0). Open.
- Change in the fork (`r5-operating-system/vkQuake2`, branch `r5`, commits `d4b00eb` and `8bf52e1`; local, not yet pushed):
  - `Sys_Error` formats first, writes `vkQuake2: error: …` to the syslog, shows the message in a `BAlert` (the game is started from the Deskbar, stderr is never seen), and only then shuts down. A second error during that shutdown exits. `Sys_Warn` writes the syslog too.
  - `VK_TIMEOUT` and `VK_NOT_READY` from the acquire skip the frame; `VK_ERROR_DEVICE_LOST` from acquire or present restarts Vulkan (the existing `vk_restart` path). `Draw_TileClear` gets the `vk_frameStarted` guard the other `Draw_*` functions have.
  - The `BSoundPlayer` start is written to the syslog (`vkQuake2: sound 11025 Hz 2 ch: No error`).
  - `cl_drawfps 1` (archived, default 0) shows the frames per second in the top right corner, averaged over half a second, drawn with `DrawString` in `client/cl_scrn.c`, so it works with every renderer. The README notes that `cl_maxfps` (default 90) caps the rate.
- Change in R5OS (`distro/vkquake2/r5_first_start.cpp`): texts from the owner (title "vkQuake II", "Download demo game data", "I already own a full copy of the game", tags Demo, Steam, GOG; "Vulkan Demo" removed). The progress bar has no label of its own (`BStatusBar::Draw()` fills its label area with the low colour, an opaque band on the glass); the label and the status line are glass string views, as in `WiFiConnectWindow`. The window takes the height of its layout whenever the status lines show or hide, so Cancel stays inside. `vkquake2.ref` points at `8bf52e1`; package `vkquake2-1.5.10-3` in `build-vkquake2.sh`, `pin-mesa-packages.sh` and `packages.sha256` (`3d6b1c55…`).
- Mistake on the way: a first version made the status bar transparent by giving it a low colour of alpha 0; the bar's track is drawn from that colour too and would have vanished. Found in self-review before the run and replaced as above.
- Tested: `build-vkquake2.sh` exit 0; `build-locked.sh @r5-raw` jam_exit 0 (image 15:38); one QEMU run (Lavapipe, KVM) on a copy of that image, deleted afterwards. First-start window with the new texts and Cancel inside (screenshot); the demo downloaded and started on Vulkan; played 3.5 minutes (frames change, 50 and 37 fps on screen); `cl_drawfps 1` shows the number; `+error` shows the dialog "vkQuake2 has to stop because of this error", the syslog line is written, and after OK the program is gone. Sound started on every launch, also after `kill -9` and a new start. One vkQuake2 team in `ps` and `roster`, one Deskbar entry. Screenshots: `generated/vkquake2-qemu-1dec/`.
- Not proven: after typing `cl_drawfps 0` in the console the game window and its Deskbar entry were no longer on screen while the team still ran (no error in the syslog); `cl_drawfps 0` hiding the number is therefore not shown on a screenshot. The recovery from `VK_TIMEOUT` and the device-lost restart did not happen in QEMU and are not tested. No sound was heard (QEMU). The two Deskbar entries and the silence after a restart from stick 56 did not happen in QEMU; on the stick the sound syslog line now shows whether `BSoundPlayer` starts. Nothing on the 5625U yet.

## 2026-12-01 - Build: VirtualBox kernel modules linked like Haiku drivers again (fix of my rebuild)

- Mistake: my rebuild of the VirtualBox Guest Additions (entry below) linked the four kernel modules (`vboxguest`, `vboxdev`, `vboxsf`, `vboxvideo`) without Haiku's kernel add-on flags. The cross linker then split them into a read-only segment plus a GNU_RELRO header. Haiku's kernel ELF loader cannot load that: images built from about 15:11 panicked about 6 s into the boot in QEMU, when app_server's `legacy_driver_probe` loaded `vboxvideo` (`weird program header flags 0x4`, `unhandled pheader type 0x6474e552`, `vm_page_fault` in kernel space). Found by the multi-monitor session's QEMU run. The published `vbox_additions-7.2.22-1` archive has these broken modules; no stick was written with them.
- Fix:
  - R5's VirtualBox patch now links `TEMPLATE_VBoxR0Drv` with `-z noseparate-code -z norelro --no-rosegment -z max-page-size=0x1000`, the flags Haiku's own `ArchitectureRules` gives kernel add-ons. The four modules now have one R E and one RW LOAD segment, like `radeon_hd`.
  - The pin moves to `vbox_additions-7.2.22-2-x86_64.tar.xz` (Release `pkg-vbox_additions-7.2.22-2`).
  - `apply-vbox-guest.py` now refuses a kernel module with a GNU_RELRO header or a read-only LOAD segment, so a badly linked module stops the build instead of producing an image that panics. Checked: the new modules pass, and the `-1` `vboxvideo` is refused.
- Tested: the multi-monitor session's QEMU boot with the relinked modules (build 15:33) got past app_server with no panic. A VirtualBox boot, where the additions actually run, was not done.

## 2026-12-01 - Build: VirtualBox Guest Additions pinned, so a cleanup cannot stop the build

- Problem: a cleanup in WSL removed `~/r5os/third_party`, which held the VirtualBox 7.2.22 source, the built Guest Additions and a `host-tools` folder. Every image build then stopped in `apply-vbox-guest.py` ("VirtualBox additions build is missing"), which blocked two sessions.
- Rebuilding from the recipe in git showed three things that existed only in the lost folder:
  - IPRT does not declare `mempcpy` for Haiku, although R5's patch adds `mempcpy.asm` for it. The patch now adds `RT_OS_HAIKU` to the declaration in `include/iprt/string.h`. The whole patch (31 files) applies cleanly to a fresh tarball.
  - `Config.kmk` only sets `VBOX_HAIKU_RCTOOL` when the build host is Haiku. `build-vbox-additions.sh` now passes Haiku's own host `rc` to kmk.
  - The audio test kit (`vkatadd`, `sys/soundcard.h`) does not build for Haiku. The build now leaves it out (`VBOX_WITH_ADDITIONS_SHIPPING_AUDIO_TEST=`); R5 never shipped it.

  Host tools installed in WSL: `xsltproc`, `yasm`, `acpica-tools`, `libxml2-utils`.
- Change:
  - `apply-vbox-guest.py` uses the local build when it exists. Otherwise it takes two pinned files (`packages.sha256`, role `vbox`): `vbox_additions-7.2.22-1-x86_64.tar.xz` (the built additions, Release `pkg-vbox_additions-7.2.22-1`) and `VirtualBox-7.2.22.tar.bz2` from `download.virtualbox.org`.
  - `r5-packages.sh path` accepts an optional URL.
  - `publish-package.sh` accepts a `.tar.xz` and the role `vbox`.
  - `/distro/packages/x86_64/` is ignored as a whole.
- Tested in WSL:
  - the additions build exits 0, and all 8 shipped files are within `ELF_LIMITS`;
  - with the local tree and the local archive hidden, `vbox_tree()` and `tarball_path()` downloaded both pinned files, the sha256 matched, and the sizes passed.

  A full image build with the pinned path, and a boot in VirtualBox, were not run.
- License: the additions stay GPL-3.0-only. The image still ships the source tarball, the patch and the GPL-3 text, and the Release asset holds only binaries built from that source.

## 2026-12-01 - Wi-Fi: Wi-Fi 4, 5 and 6 on by default on the MT7921 (#4668)

- Problem: Wi-Fi 4, 5 and 6 (HT, VHT, HE) were built into `mt7922wifi` but off unless the settings file said `ht_vht true` and `he true`, so a user got 802.11a/b/g only.
- Change: `if_mtk.c` turns `ht_vht` and `he` on when the `mt7922wifi` settings file or the key is absent. `ht_vht false` or `he false` turns one off. The stick tool `wifi-next 1` now writes both as `false` (the "everything off" boot), and `wifi-check` expects that file on boot 1.
- Why now (owner, 1 Dec 2026): stick 56 (`generated/boot-5625u-56`) planted `ht_vht true` and `he true`. The driver logged `he on, 2 streams`, joined the owner's router on 5 GHz channel 40 (WPA2), the Wi-Fi menu showed "Wi-Fi 6", the 37 MB vkQuake2 demo downloaded over it, and there was no panic.
- Not yet done, and against the pass rule in `docs/WIFI.md` (the owner's choice to go ahead):
  - the download speed with the switches off and on (#4523);
  - one hour without a panic;
  - "HE MCS" in the link details;
  - the `max_bw` and PHY tag byte 11 assumptions checked against a log.

  `wifi-check` was not run on stick 56.
- Tested: the driver change was not built separately (the next stick build is the compile check). `wifi-next` and `wifi-check` pass `sh -n`.

## 2026-12-01 - vkQuake2: icons in the first-start cards, no empty gray band (1.5.10-2)

- Problem: in vkQuake2's first-start window, the two choice cards had an empty space on the left, and an empty gray band sat above Cancel.
- Cause:
  - `BActionCard` keeps room for an icon, and the window set none.
  - The empty status line (`BStringView`) was always in the layout, and drew a band on the glass.
- Change (`distro/vkquake2/r5_first_start.cpp`):
  - "Download the demo" shows Haiku's package icon (`application/x-vnd.haiku-package`) and "Use my own Quake II" shows the folder icon (`application/x-vnd.Be-directory`), through `r5_mime_icon_bitmap()` at the card's own size (`be_plain_font` size / 13 × 44).
  - The status line is hidden until it has text (`_SetStatus()`).
- Package `vkquake2-1.5.10-2` is published as Release asset `pkg-vkquake2-1.5.10-2` (sha256 `3d6cb4c0…` checked after download). `pin-mesa-packages.sh` replaces any older 1.5.10 revision.
- Tested: `build-vkquake2.sh` exit 0, with no warning or error in the changed file. Not run in QEMU (the owner's choice): the next stick shows the window.
- Not explained yet: vkQuake2 appeared twice in the Deskbar on the earlier screenshot. The code makes the game window only after the data is ready, so this needs a look on the stick.

## 2026-12-01 - vkQuake2 Vulkan demo for R5 (#4754)

- **Change:** Added `vkQuake2` 1.5.10 as a playable Vulkan demo installed in Applications (`data/deskbar/menu/Applications/vkQuake2`), built from the R5 fork `https://github.com/r5-operating-system/vkQuake2` (branch `r5`, commit `dfdba02b19bc8748951e1e76b945603d63835736`, pinned in `distro/vkquake2/vkquake2.ref`) and packaged via `distro/vkquake2/build-vkquake2.sh` as `vkquake2-1.5.10-1-x86_64.hpkg` (pinned in `distro/packages/packages.sha256`, `scripts/pin-mesa-packages.sh`, and `distro/UserBuildConfig`). No vkQuake2 engine source lives in the R5OS repository.
  - **In the fork (`r5-operating-system/vkQuake2`, branch `r5`):** R5 platform layer in `r5/` (MIT: `BApplication` + 8 MB engine `pthread` stack, `BWindow`/`BView` with `VK_RFIVE_view_surface` and 8-bit `BBitmap` blitting for `ref_soft.so`, Haiku keyboard/mouse input with capture/warp, `BSoundPlayer` audio, `system_time()`, `find_directory()`, `ref_vk.so` default with clean `ref_soft.so` fallback and `RW_IN_Shutdown()` command cleanup, `r5/Makefile`, and `README.md` R5 build instructions) plus engine fixes (`QVk_CreateDevice()` return check, `VK_NULL_HANDLE` guard in `R_Shutdown()`, `vk_mode=4` 800×600 windowed default right after `default.cfg`).
  - **In R5OS (`distro/vkquake2/`, MIT):** `vkquake2.ref`, `build-vkquake2.sh`, the R5-only First-Start window (`r5_first_start.cpp`, `r5_first_start.h` built with `libr5ui.so` `BPageHeader`/`BActionCard`/`set_window_glass`, `libr5icons.so`, and `BFilePanel`/`BStatusBar` for "Download the demo" with SHA-256 verification or "Use my own Quake II"), and `vkQuake2.rdef`. No game data in either repository or the image.
  - **Icon & licensing:** copied the unchanged HaikuPorts `yamagi_quake2.rdef.in` `vector_icon` (Sergei Reznikov, 2018, MIT, commit `eae0ce36232fda2ed8c8656bec6930a21006e89e`; depicts the Quake II logo silhouette — trademark of id Software / ZeniMax Media, flagged for owner decision) into `distro/vkquake2/vkQuake2.rdef`. Added `LICENSES/GPL-2.0-or-later.txt` and updated `THIRD_PARTY_NOTICES.md` and `distro/about/licenses.txt` with GPL-2.0-or-later source-offer details pointing to the fork and HaikuPorts icon attribution.
- **Tested:** Built `vkquake2-1.5.10-1-x86_64.hpkg` from fork commit `dfdba02b19bc8748951e1e76b945603d63835736` (SHA-256 `367fff1b07146d0735c88ba702b462c2ccd2a4a0a7f7cb1252bfcaf9d04070c3`), built the AMD64 image with `scripts/build-locked.sh @r5-raw` (`jam_exit=0`, `mesa_exit=0`), and ran a scripted QEMU test on a private image copy (deleted after the run) with pixel verification:
  - Deskbar `Applications/vkQuake2` menu entry present; fresh start displays the First-Start window and HaikuPorts icon in both the header and Deskbar (`01-first-start.png`).
  - "Download the demo" downloaded `q2-314-demo-x86.exe`, verified SHA-256, extracted `pak0.pak` (49,951,322 bytes), and launched on Vulkan (Lavapipe) in an 800×600 window (`VK_KHR_surface` + `VK_RFIVE_view_surface`).
  - Demo playback verified across two frames (`02-vulkan-frame1.png` vs `03-vulkan-frame2.png`: 470,229/1,024,000 px / 45.92% changed), `BSoundPlayer` initialized (`11025 Hz, 16-bit, 2 ch`), and keyboard `Escape` + mouse input opened the Quake II menu and released the cursor (`04-vulkan-input.png`, 46.85% changed).
  - Forced Vulkan failure (`VK_ICD_FILENAMES=/nonexistent`) fell back cleanly to `ref_soft.so` (`KolorSoft 1.1`) in a 320×240 window rendering `demo2` with no crash (`05-software-fallback.png`).
  - "Use my own Quake II" opened `BFilePanel` (`06-own-filepanel.png`) and launched Vulkan from the custom `datadir.txt` / `cddir_link/baseq2` path (`07-own-running.png`).
- **Limits:** Not tested on 5625U RADV hardware (only Lavapipe in QEMU). Audio output was verified via `BSoundPlayer` initialization and ring-buffer callbacks, not heard on physical speakers. `vkquake2-1.5.10-1-x86_64.hpkg` is not in git; it is the GitHub Release asset `pkg-vkquake2-1.5.10-1` (published 1 Dec 2026 with `scripts/publish-package.sh`, sha256 checked after download).

## 2026-12-01 - Display: multi-monitor works on the 5625U; on by default

- **Stick of 1 Dec, without seamless** (`generated/boot-5625u-55`). The owner: "everything really perfect now", except where the pointer started.
  - **Placement:** HDMI was dropped at `-1651 -32`, over the panel. The layout snapped it left of the panel: `layout desktop 3840x1112, main 0, 0 at 1920,32, 1 at 0,0`.
  - **Hot plug:**
    - Unplugged at 10:05:30: `connector 1: unplugged`, `screen HDMI-A-1: off`, layout 1920x1080.
    - Plugged in at 10:05:36: `plugged in`, the same layout as before, the same VRAM buffer `0xf4011c0000`.
  - **Also worked:** the main screen choice, Screenshot, Revert, and windows across.
- **Pointer at start:** it started on HDMI, not on the main screen.
  - Cause: input_server scaled its position over the grown desktop.
  - Fix (`InputServer.cpp`):
    - a pointer not moved since start goes to the middle of the main screen;
    - when a screen comes in, the pointer moves with the main screen;
    - one screen with another mode keeps Haiku's rule;
    - otherwise the pointer keeps its place.
- **On by default** (owner):
  - `multi_screen`: on unless `multi_screen false`.
  - `display_core`: on by default on a release-supported GPU. The kernel now publishes the device table's `r5_level` in the shared info (`r5_level`, appended), so no device ID is in the accelerant. `display_core false` and `gpu false` turn it off, and the crash marker still skips it once after a failed start. Every other GPU stays opt-in.
  - `plant-display-core-stick.sh --default` plants the one-shot file as "off", so a stick shows the defaults.
- **Start with a screen on the left** (found in QEMU before the merge, not seen on the stick: there HDMI was dragged left during the session).
  - With `multi_screen_place` already left of the main screen at start, the Deskbar and Tracker's desktop landed on the other screen.
  - Cause, measured with `hey` and a new syslog line per layout:
    - the signed-in desktop starts hidden as one screen at (0, 0), and Tracker and the Deskbar place their windows on it;
    - showing it did not move them;
    - Tracker's `CheckScreenIntersect()` and a `MoveTo()` Tracker computed while hidden, but which arrived after the show, put the desktop window back.
  - Fixes:
    - on show, every window moves by the main screen's place and gets `B_SCREEN_CHANGED` (`Desktop::_R5PlaceWindowsOnShow()`);
    - app_server keeps a desktop-feel window over the main screen whatever move it is sent (`Desktop::MoveWindowBy()`, `ShowWindow()`);
    - a window that starts off-screen goes to the chosen main screen (`VirtualScreen::ScreenFor()`);
    - Tracker's desktop window takes the main screen's place (`DeskWindow.cpp`).
  - Mistake: three tries (`Window.cpp`, Tracker's `Init()` twice) before the race was measured; each cost a build and a QEMU run.
  - QEMU, test screen left of the main screen: the Deskbar at `2303..2559` and the desktop icons and wallpaper on the main screen.
- **What's new:** Build 10083, "Multi-monitor", the owner's text.
- **Not tested yet:**
  - the pointer fix on hardware. In QEMU, with a screen placed left of the main screen at start, the pointer still starts on that screen: the signed-in desktop is shown with the same bounds, so input_server gets no update and app_server keeps the cursor of the hidden desktop. Follow-up #4760;
  - a start with only the defaults (no one-shot file, no settings lines) on the 5625U.

## 2026-12-01 - Display: seamless boot froze the 5625U; removed

- **Stick of 1 Dec**, with `display_core_seamless true` and `multi_screen true` (report in `generated/boot-5625u-54`):
  - The hook ran ("link 0: VSC SDP colorimetry hidden for seamless boot") and the boot commit returned ("commit of 2 screens: done").
  - Then the panel showed yellow pixels and the machine froze. The report stops after "output 1" during the start, and the marker stayed at 1.
  - The syslog was lost (forced power-off; BFS loses files created since mount).
  - Windows then hung at its next start and went into its recovery environment for a while. When it asked to continue, it started normally.
- **Mistake:** a hardware change went on a stick with only the box behind it. The box checks register writes, not what the panel scans out. AGENTS.md asks for a reference first (here: Linux on this machine), and Linux itself does not boot this panel seamlessly.
- **Removed:**
  - the DM hook, `keepBootPicture` in `libr5display`, the `display_core_seamless` setting, `BOX_SEAMLESS`, and `--seamless` in the stick script;
  - Display Core is back to "no seamless boot", as amdgpu does on DCN 2.1.
- **Not tested on that stick:** the placement fix and hot plug (the machine froze before).
- **Kept:** the placement fix (`r5_nearest_fit()`), QEMU-tested.
- **Safety held:** the marker made the next R5 start skip Display Core.

## 2026-12-01 - Display: screens snap into place; panel without the black flash (opt-in)

- **Stick of 1 Dec (5625U):**
  - Worked:
    - the main screen choice;
    - Screenshot (all screens, or one);
    - windows across the screens.
  - Placing HDMI left of the panel did not take effect. The page stored `multi_screen_place LEN-66ca-U562HTTD -1768 -21`, which overlaps the panel by 152 pixels; app_server refused it and fell back to the right.
  - Hot plug was tried after a restart, when Display Core no longer ran (one-shot switch), so it is untested.
- **Fix:** app_server moves an overlapping or loose place to the nearest place sharing an edge (`r5_nearest_fit()`).
  - QEMU: a drop half over the main screen lands just above it.
- **Seamless boot, opt-in** (`display_core_seamless true`; research in issue #4732):
  - R5's DM asks Display Core for seamless boot and hides the panel's VSC SDP colorimetry capability, the one check this panel fails. R5 drives MSA like the VBIOS.
  - Display Core stays unchanged.
  - Box with `BOX_SEAMLESS=1`: the panel is marked for seamless boot, with no backlight off, no power off and no training; the extended desktop still works.
  - Not on hardware yet.
- `plant-display-core-stick.sh` takes `--seamless` next to `--multi-screen`.

## 2026-11-30 - Display: drag screens, any side, choose the main screen

- **Stick (5625U, `display_core` once, `multi_screen true`)**, the logs in `generated/boot-5625u-51/`:
  - The extended desktop worked: `desktop 3840x1080`, and HDMI on its own buffer `0xf4011c0000` in one commit with the panel (`commit of 2 screens: done`).
  - The owner moved windows across and saw both screens on the Display page.
  - No screen could be picked up on the Display page.
- **Cause:** a click on a tile sends the selection message. The page handled it by rebuilding the tiles (`_UpdatePicture()` → `BScreenArrangement::SetScreens()`), which ends the drag. #4712 never ran the page with two real screens.
- **Fix:** after a click the tiles stay (`DisplayView::fKeepTiles`), and a click on the selected screen changes nothing.
- **Owner's requests, same round** (their desk: HDMI left, laptop right):
  - **Any side.** `multi_screen_place` is relative to the main screen and may be negative.
    - `VirtualScreen::_R5Layout()` places the main screen at (0, 0) and the others, then moves the whole so the desktop starts at (0, 0).
    - The first screen copies its part from its place (`HWInterface::R5SetMainOrigin()`).
    - Desktop moves windows with their screen and sends `B_SCREEN_CHANGED` with each screen's frame.
  - **Main screen.** "Make this my main screen" on the Display page writes `multi_screen_main <key>`.
    - ServerApp swaps the ids of the first screen and the chosen one at the client boundary (`R5ClientScreenID()`), so `B_MAIN_SCREEN_ID` is the chosen screen.
    - The Deskbar and Tracker's desktop window move to it.
    - Revert puts places and main screen back in one write.
  - With Display Core, the main screen's EDID comes from Display Core, so the panel has its own monitor key.
  - A syslog line per layout: `app_server: multi_screen: layout ...`.
- **Screenshot** (owner's request):
  - The whole desktop by default, every screen as one picture; a "Screen" menu (All screens, Screen 1 – name, ...) picks one.
  - app_server's `AS_READ_BITMAP` reads from the whole-desktop back buffer when there is more than one screen. Before, it read the first screen's front buffer, so any other screen came out wrong.
  - `Screenshot.cpp` and `ScreenshotWindow.h` copied into `distro/` for this.
  - QEMU: with PrtScn the preview shows both screens (the test screen's 80 lower lines black); "Screen 1 – QEMU Monitor" gives that screen alone.
- **Mistake on the way:** the checkbox had no target (`SetTarget(this)` missing), so the first QEMU try did nothing. Fixed before the run below.
- **Tested, QEMU/KVM** (private image, the in-memory test screen as the second screen, mouse through QMP):
  - Dragging screen 2 to the left of screen 1 works, and Revert becomes active.
  - Ticking "Make this my main screen" on screen 2: after the swap the page lists it as screen 1 ("The Deskbar is on screen 1"). The Deskbar and the desktop icons left the QEMU screen; the Settings window stayed.
  - Still the same 65 s later.
- **Not proven:**
  - On the 5625U: no stick yet. The owner writes it with me.
  - The test screen's own picture after the change: QEMU was stopped without a disk flush, so neither the picture nor the syslog lines after the drag reached the image.
  - Revert.
- **Limits:**
  - With HDMI as the main screen, a touch on the panel lands on HDMI.
  - Only the main screen has the Tracker desktop (icons, wallpaper).
  - A program that opens a window at a fixed position opens it on the top-left screen.

## 2026-11-30 - Display: extended desktop over the panel and HDMI on Display Core (opt-in)

- Problem: with Display Core (stick 73) both screens showed the same boot frame buffer. app_server knew one screen.
- Change:
  - The layers above the accelerant of #4712 are taken unchanged:
    - app_server: `HWInterface`, `AccelerantHWInterface`, `R5OutputHWInterface`, `ScreenManager`, `VirtualScreen`, `Desktop`, `ServerApp`, `CompositorVulkan`;
    - input_server: the pointer moves over the whole desktop;
    - the Settings Display page;
    - `r5_display_outputs.h` and `r5_monitor_key.h`.
  - #4712's hand-written DCN code is not taken.
  - The accelerant side of `r5_display_outputs.h` is new, on `libr5display` (`r5_display_core.cpp`):
    - every connector except the main screen's (the panel) is an output;
    - it gets its own linear VRAM buffer and its modes from the EDID;
    - one commit shows every shown screen;
    - off is a commit without that output;
    - a hot-plug poll reads the HPD pin every 500 ms and detects again only on a change.
  - `libr5display` gets two calls at the end: `r5_display_edid_modes()` and `r5_display_hpd()`. The AMD engine's `hpd` is `dc_link_get_hpd_state()`.
  - Opt-in: `display_core true` and `multi_screen true`. `plant-display-core-stick.sh --multi-screen` adds the second one.
- Tested, PC box (`BOX_EXTENDED=1`, `BOX_NO_DMUB=1 BOX_EDP_AUX_EDID=1`, also after the #4731 review round):
  - The boot commit, then HDMI on its own buffer: 881 writes, no link training and no stream change. Display Core only changes the HDMI plane, so the panel does not flash.
  - Then HDMI off: only link 1 goes off.
  - The HDMI EDID gives 5 modes. The HPD pins read 1, 1, 0, 0.
- Tested, QEMU/KVM, private image copy:
  - Without settings: the desktop is drawn on one screen.
  - With `multi_screen true` and `multi_screen_test_output 1280x720`:
    - app_server logged `desktop 2560x800, back buffer 2560x800: No error`;
    - the test screen's picture shows the pointer cut at the seam;
    - `hey` moved a StyledEdit window to 700..1400 and 1200..1700.
- Mistake: one QEMU run used an image another session had just built in the shared tree, without this code. It is not counted. Test images are now copied while the build lock is still held.
- Not proven:
  - the 5625U (no stick yet);
  - the Display page with two screens in QEMU (the run that would show it used the wrong image);
  - DP over USB-C (no screen or adapter).
- Limits:
  - The panel keeps its native mode.
  - VRAM for output buffers is not given back until the next start.
  - Comments that say "step 4" or "round 10/11" refer to #4712.
## 2026-11-30 - Printers: "Save as PDF" is there by default, on open libraries (#4725, part 2 of 3)

- Problem: R5 had no way to save a PDF from the print dialog. Haiku's PDF Writer (MIT) needs PDFlib Lite, whose license is not open source; Skia in R5 is a static library inside app_server without its PDF backend (`distro/skia/build-skia.sh:50`).
- Change: PDF Writer is in `distro/print/pdfwriter`, on libharu 2.4.6 (Zlib, `distro/print/libharu`, source kept in R5 by the owner's choice; the CJK font tables are left out). `PDFlibHaru.cpp` gives PDF Writer the PDFlib calls it uses. Text is UTF-8 with the TrueType font embedded. A printer without a transport saves into the Documents folder of the account that printed, named after the document, owned by that account; because the driver runs as uid 0 the home and Documents are checked, once open, to belong to that account, and the file is always a new one (`BDirectory::CreateFile(..., true)`, `BStatable::SetOwner()`, `BNodeInfo::SetType()`); then "Saved as PDF" (a click opens it). Temporary pictures go to a new folder of its own, mode 0700, in the system's temporary folder (`find_directory()`, `BDirectory::CreateDirectory()`) instead of a shared `/tmp/PDFWriter`. The libharu shim keeps its lists in `BList`, `BObjectList`, `BMessage` and `BString` (owner, 30 Nov: the Haiku way). The image ships the driver and the "Save as PDF" printer (`scripts/apply-print-pdf.py`, `home-config-settings-printers-save-as-pdf.rdef`). Notices in `THIRD_PARTY_NOTICES.md`.
- Owner's choices: libharu over Skia and over PDFlib Lite; version 2.4.6 for its security fixes; the PDF goes into Documents by itself instead of a save panel, because a panel of a uid 0 service would show a standard account the administrator's folders.
- Tested: `build-locked.sh`, jam exit 0; the add-on exports `take_job`, `config_page`, `config_job`, `add_printer`, `default_settings` and needs only libraries the image has (libz, libpng16, libtextencoding).
- Tested: QEMU (1 Dec 2026, own image copy of the three branches built together with `build-locked.sh`, jam exit 0; a pretend IPP printer on the host; a standard account `tester`, uid 1002, made with `useradd`): a job of `tester` to Save as PDF made `/boot/home/users/tester/Documents/Std PDF.pdf`, owned by tester, type `application/pdf`, starting `%PDF-1.3`, one page (`/Count 1`), ending `%%EOF`; its content stream has the drawn text and rectangle.
- Found: the text used the Helvetica fallback, not an embedded TrueType font (1280 bytes, `/BaseFont /Helvetica`): Latin text is right, other scripts would become `?`. Open.
- Not tested: the notification on screen, patterns, underline and strikeout (not drawn), Type 1 and OpenType CFF fonts.

## 2026-11-30 - Printers: the print queue as on Windows and the printer's web page (#4725)

- Problem: compared with Windows, R5 could only cancel a job; it could not pause a printer, restart a failed job or cancel all, and had no link to the printer's own web page.
- Change: print_server requests `R5_PSRV_PAUSE_PRINTER` (administrator; `r5:paused` on the printer folder, `Printer::HandleSpooledJob()` sends nothing while it is set), `R5_PSRV_RESTART_JOB` and `R5_PSRV_CANCEL_ALL` (the job's owner or an administrator), and `printer-more-info` asked over IPP. The Printers page: Pause printing / Resume printing (gray while locked), Cancel all above the jobs, Restart in a failed job's row (Haiku's `JobListView::RestartJob()` now through print_server), "Paused" on the card, "Printer web page" next to Details… (the printer's own page, else its address over http, as Windows). A printer in Deskbar while printing was written and taken out again before it was built (owner): #4746. The rest of the comparison with Windows is in #4739 to #4746.
- Tested: QEMU (1 Dec 2026, own image copy of the three branches built together with `build-locked.sh`, jam exit 0; a pretend IPP printer on the host; a standard account `tester`, uid 1002, made with `useradd`): the requests above as in part 1 (pause, cancel all: 2, restart, the lock). The page (screenshots, light and dark, font 12): Office "Paused" on its card with an orange dot, Resume printing, Cancel all, Printer web page next to Details…, the jobs of `tester` with Cancel in each row and the account in the status line, no page scrollbar. Two faults seen there and fixed in the same round: a third job was hidden (the list now shows two rows and scrolls past them), and the ink row slid to the right after a change of printer (the old glue stayed).
- Not tested: clicking the buttons with the mouse (the requests behind them were sent by the test tool), the Restart label on screen (the failed job was the third row, below the fold), opening the web page.

## 2026-11-30 - Printers: the page rebuilt from the shared libraries and Haiku's own parts (#4725)

- Problem: the first Printers page drew its own cards, ink bars, lock line, spinner and fold triangle, had its own job list, test page and rename window, and print_server kept every account's default in `/boot/system/settings/print_server_people` and used raw POSIX sockets, `rename()` and a thread of its own. The owner: build it the Haiku/R5 way, from what exists.
- Change (`generated/PRINTERS-INVENTORY.md`, one row per mockup piece): libr5ui's `BCardStrip` got a status dot, level bars and a lasting dashed end card (`docs/LIBR5.md`, R5Book appearance-cards), and libr5icons `r5_icon_apply_overlay()`, now also used by the Settings wrench: the default printer gets HaikuDepot's blue star as an overlay on its picture (owner's choice; a text line "★ Default" on the card was tried first and dropped). The page uses them, `FilledBox`, `BStatusBar`, Haiku's `JobListView` (R5 snippets: an account in the status line, a Cancel button per row, cancelling through print_server) and `TestPageView` (R5 snippet: without a `PrinterItem`), `ActivePrinterName()`, and the Rename window now shared with Information. No lock line: gray buttons, as Display. Add a printer, as the mockup: a row per printer (`BIconView`, `BStringView`, a plain `BButton` Add, the `BMenuField` driver question in the row), "Searching for available printers…" (Windows' words) over a thin moving `BarberPole`, Tracker's `PaneSwitch` as the disclosure triangle (as Find and Installer), right-aligned form labels, the search in a `BLooper` asked by a `BMessageRunner`. Drivers through `BPathFinder`. The default per account is written in the account's own settings by the page and by its own `BPrintJob` ("last used"); print_server only reads it, and `R5_PSRV_SET_MY_DEFAULT`/`GET_MY_DEFAULT` and `R5People` are gone. The page fits 1030×610 at font 12 without a page scrollbar; lists get a scrollbar only past their rows (`set_list_scroll_bar()`); the default row stands on one baseline. print_server's part is in part 1.
- Limits: a renamed or removed printer is not followed into the homes (that account gets the default for everyone until it chooses again). "Set as default" from another program no longer changes anything.
- Mistakes on the way: a first `BListView` item and one accent Add left the mockup; a hidden `BScrollBar` still kept its room; without glue the default row stretched. Fixed as above.
- Tested: `build-locked.sh`, jam exit 0. QEMU (own image copy, font 12, light and dark): the page with Save as PDF (blue star overlay on its picture) and a pretend IPP printer (ink, out of paper) and two pretend jobs with Cancel per row, no page scrollbar, the default row on one baseline; Add a printer opens with "Searching for available printers…", "No printer found yet." and the disclosure triangle. Not tested: a found printer's row (QEMU finds none), printing, cancelling a real job, a standard account, the smaller star beside the name (changed after the last run; the stick build is its compile check).

## 2026-11-30 - Printers: every account can print, has its own default, sees the printer's status; printing without a driver (#4725, part 1 of 3)

- Problem: a standard account could not print at all: `BPrintJob` wrote the job straight into the printer folder, which is root:admin since build 10012. print_server accepted adding and removing printers from anyone; there was one default printer for every account; R5 never read a printer's status; the AirPrint driver sent uncompressed raster with fixed paper; Haiku's IPP code read integers as `sizeof(long)`, eight bytes on x86_64, so no IPP answer could be read back.
- Change (`docs/PRINTERS.md`): the job goes to `~/config/cache/print-spool` and print_server moves it into the printer folder after checking it (`R5AdoptSpoolFile`). Changes go through print_server's admin port (`<R5PrintServer.h>`): adding, removing, renaming, the driver and the default for everyone need an administrator; the old unauthenticated paths are refused, and Haiku's Printers program uses the new requests. Each account has its own default, fixed or last used, in its own settings (`~/config/settings/r5-settings/printers`, written by the Printers page and by the account's own `BPrintJob`; print_server only reads it; R5Book guidelines); the per-application printer is no longer read. Built the Haiku way (owner, 30 Nov): `BSocket` with a time-out for the reachability check, `BEntry`/`BPath`/`BNode` instead of `lstat`, `realpath`, `rename`, `access` and `stat`, the status poll a `BLooper` asked by a `BMessageRunner`, AirPrint with `B_HOST_TO_BENDIAN_INT32` and `BString`. Network printers: `Get-Printer-Attributes` every 30 s while a job waits or the Printers page watches, written as `r5:state`, `r5:reasons`, `r5:ipp`. Notifications: Printed, Could not print, Out of paper, Paper jam, Printer offline, Ink is low, Printer found (USB, IEEE 1284 ID). AirPrint driver: capabilities from the printer, PWG raster with the standard's compression, grey, two-sided, Apple raster; `ipps://` over TLS (`IppTls.cpp`). IPP integers, ranges and resolutions follow RFC 8010. print_server starts with the system (`distro/print/launch/print_server`, `launch_roster start`).
- Mistake on the way: the first launch file defined the service a second time; launch_daemon then counts its init target twice and refuses it ("Init x-vnd.be-psrv failed"). `hey`, tried next, is not in the image.
- Review round (1 Dec 2026, lead session): print_server chose a person's default printer from `BMessage::ReturnAddress()`, which AGENTS.md forbids. Now BPrintJob, in the person's own program, reads the person's choice and names the printer in every request (field "printer"); print_server takes it, else the default for everyone, and no longer reads a home. Found by the test: Haiku's libprint had no `default_settings`, so `PSRV_GET_DEFAULT_SETTINGS` failed for every libprint driver (AirPrint, PCL, PS): no test page, no settings before a dialog. `PrinterDriver::DefaultSettings()` and `default_settings` added (`distro/rest/src/libs/print/libprint`).
- Tested: QEMU (1 Dec 2026, own image copy of the three branches built together with `build-locked.sh`, jam exit 0; a pretend IPP printer on the host; a standard account `tester`, uid 1002, made with `useradd`): a job of `tester` handed to print_server as BPrintJob does (`PSRV_PRINT_SPOOLED_JOB` from tester's own spool folder) lands in the printer folder with `r5:owner` 1002; while the printer is paused it waits, after resume print_server sends it: one `Print-Job` of 302846 bytes, PWG raster A4 at 300 dpi, 24-bit sRGB. `R5_PSRV_CANCEL_ALL` by tester: cancelled=2. `R5_PSRV_RESTART_JOB` by tester: Failed to Waiting. The lock: tester's add, remove, pause and resume are refused (B_PERMISSION_DENIED, logged). print_server reads `r5:state`, `r5:reasons` and `printer-more-info`. The drawing of the page ran as root, because app_server serves only the signed-in session; the handing over, the owner check and every request ran as tester.
- Not tested: printing on a real printer, a real printer's status, USB, TLS, Apple raster, notifications on screen, a standard account that is signed in and prints from a program.

## 2026-12-01 - Settings: Virtual memory saves through Login's admin route and opens cleanly on an empty file (#4757)

- Problem: changing a value on Settings → Virtual memory failed with `"Could not apply Virtual memory. Permission denied"` even for the administrator `user`, because `VirtualMemoryModule` wrote `/boot/system/settings/kernel/drivers/virtual_memory` directly from the signed-in account's process (uid ≥ 1000) into a `root:admin` `0755` directory. In addition, `AccountAdmin.cpp:2602–2606` creates an empty 0-byte `virtual_memory` placeholder on boot, causing Virtual memory to always open with `"The settings file could not be read. The defaults are shown; a change writes them."`
- Kernel path check: `src/system/kernel/vm/VMAnonymousCache.cpp:1620` calls `load_driver_settings("virtual_memory")`; `src/system/kernel/lib/Jamfile:23` compiles `src/system/libroot/os/driver_settings.cpp` (from `distro/rest/src/system/libroot/os/driver_settings.cpp:792–796`), which opens `/boot/system/settings/kernel/drivers/virtual_memory` first (falling back to `/boot/home/config/settings/kernel/drivers/virtual_memory` only when that file is missing). `AGENTS.md` already names the right path.
- Change:
  - `distro/ui/DriverSettings.cpp`: mapped `"virtual_memory"` in `r5_driver_settings_read()` / `r5_driver_settings_write()` to `/boot/system/settings/kernel/drivers/virtual_memory` (other driver settings keep `/boot/home/config/settings/kernel/drivers/`).
  - `distro/login/DriverSettingsAdmin.cpp`: allowed the 7 `virtual_memory` keys (`vm`, `swap_auto`, `swap_size`, `swap_volume_name`, `swap_volume_device`, `swap_volume_filesystem`, `swap_volume_capacity`) with strict value validation and whole-file replacement, checked through `admin_sender_may_change()` on Login's admin port.
  - `distro/settings/VirtualMemoryModule.cpp`: replaced `write_text_atomically()` with `r5_driver_settings_write()` (when writable) / `r5_admin_set_driver_setting()` (via Login's admin port); treated a 0-byte `virtual_memory` file as default automatic swap without warning (matching the kernel's behavior and avoiding a machine-specific static file on the image).
  - `docs/LIBR5.md`: documented the `virtual_memory` path and allowed keys under `r5_driver_settings_write()` and `r5_admin_set_driver_setting()`.
- Tested: built `r5/virtual-memory-save` with `scripts/build-locked.sh` (exit 0) and ran a three-boot scripted QEMU run on a private copy of the image (deleted afterward):
  - Fresh image (`01-fresh.png`): Virtual memory opens cleanly with no `"could not be read"` banner despite the 0-byte `virtual_memory` file.
  - Administrator `user`: turning off `Automatic swap management` (`02-auto-off.png`) succeeds with no error and writes all 7 keys (`swap_auto no`, `swap_size 2146304000`, etc.) to `/boot/system/settings/kernel/drivers/virtual_memory`. `Revert` (`03-reverted.png`) and `Defaults` (`04-defaults.png`) both restore `swap_auto yes` and write the file.
  - After restart (`06-after-restart.png`): `Automatic swap management` stays unchecked and the file persists; kernel `syslog` confirms the kernel read the setting at boot (`swap_init_post_modules: Failed to resize /var/swap to 2146304000 bytes: No space left on device`, matching our exact `swap_size` on the 2 GiB QEMU image).
  - Standard account `alex` (`07-standard-locked.png`): page opens locked and grayed out; clicking `Automatic swap management` leaves `/boot/system/settings/kernel/drivers/virtual_memory` unchanged (`standard-unchanged`).
- Limits: standard-account unlock + save through the unlock dialog was not separately exercised in QEMU (only locked standard account and administrator account were run); not tested on hardware.

## 2026-12-01 - Review of the Users and Accounts reuse: build fix, QEMU verification, and 0-pixel comparison with main

- Change: `BTextField` and `BPasswordControl` draw the halo, the fill and the stroke through one internal function, `draw_field_frame()` in `distro/ui/FieldFrame.cpp` (not public API). `BPasswordControl` still chooses its own border (including the red invalid border) and draws the eye itself. `BNote::SetSignInMetrics()` matches the Sign in plate (tab colour mixed by 60, the old guest line gap); the account note keeps mix 70 and the old note label's line gap. Fixed `distro/login/LoginView.cpp` where `fGuestNote` and `fLiveNote` are declared as `BView*` in `LoginView.h` so `SetSignInMetrics()` is called on local `BAppearanceKit::BNote*` pointers before assigning. Removed the leftover Users catalog `distro/catalogs/preferences/users/` (`x-vnd.R5OS-Users`); `scripts/catalogs.py` walks folders and had no separate list; `scripts/weblate-discovery.py` can delete the leftover Weblate component. Account admin texts stay in Login's catalog and page texts stay in `settings_accounts`. Added `scripts/compare-reuse-fix-a.py` and updated `scripts/qemu-reuse-fix-a.py` and `scripts/reuse-fix-a-guest.sh`.
- Deliberate: the signed-in account cannot disable itself on the Users and Accounts page. That stays as it is.
- Known (already on `origin/main`, not caused by this PR): on both `origin/main` (`00025d25d4`) and `r5/reuse-fix-a`, `/boot/system/settings/kernel/drivers/virtual_memory` is a 0-byte file (`-rw-rw-r-- 1 root admin 0`) at boot, so Virtual memory shows `"The settings file could not be read. The defaults are shown; a change writes them."` (`virtualmemory-before.png`). On both `origin/main` and `r5/reuse-fix-a`, unchecking `Automatic swap management` as `user` (uid 1000) also shows `"Could not apply Virtual memory. Permission denied"` because `/boot/system/settings/kernel/drivers` is `drwxr-xr-x 1 root admin` and `VirtualMemoryModule` writes `virtual_memory.tmp` directly without an admin helper. Not changed in this PR.
- Tested: built both `origin/main` (`00025d25d4`) and `r5/reuse-fix-a` with `scripts/build-locked.sh` (both exited 0), then ran two-boot scripted QEMU tests (`scripts/qemu-reuse-fix-a.py`) on private copies of both images at 1280x800, font size 12, default R5 theme, account `user`.
  - Pixel comparison (`scripts/compare-reuse-fix-a.py`, table and crops in `generated/reuse-fix-a/compare/`): all 15 control comparisons (`BTextField` vs `AccountTextField` in Users & Accounts and Add account, empty and focused; `BNote` vs `NoteView` in Change password and `GuestNoteView` on Sign in for Guest and Try R5; `BPasswordControl` in Add account, Change password self/other, and Sign in) report **0 differing pixels** (`(0, 0, 0)` max channel difference, excluding only the 1px vertical blinking text caret on 3 focused fields; on `change-password-other-repeat`, the top 36px visible on `origin/main` match with 0 diffs because `origin/main`'s dialog clipped the bottom 2px and button row, which `BNote` fixes).
  - Screenshots in `generated/reuse-fix-a/`: Sign in with Guest note (`signin-guest.png`) and password field (`signin-password.png`), Users and Accounts (`accounts.png`, `accounts-email-focused.png`), Add account (`add-account.png`, created `Alex`), Change password for another account with `BNote` (`change-password-other.png`) and self (`change-password-self.png`), Notifications (`notifications.png` and `notifications-after-restart.png`: unchecking `Enable notifications` wrote `~/config/settings/system/notifications` via `r5_replace_file()` and persisted across reboot), and confirmed `/boot/system/preferences/Users` and all Deskbar/Tracker links matching `*user*` are gone (`users-gone`, whereas `origin/main` had `/boot/system/preferences/Users` and `/boot/system/data/deskbar/menu/Preferences/Users`).
- Limits: Virtual memory persistence across restart could not be shown because of the pre-existing `Permission denied` on `/boot/system/settings/kernel/drivers` (`drwxr-xr-x root:admin`) on both `origin/main` and this branch. The Weblate component (`preferences/users`) was not deleted on `hosted.weblate.org` (needs the owner's key and `py scripts/weblate-discovery.py --apply`). Not tested on hardware.

## 2026-11-30 - Users and Accounts is only the Settings page; shared text field, note, and atomic file replace

- Problem: the old Users program (`distro/users/Users.cpp`, `application/x-vnd.R5OS-Users`) was still installed beside the Settings page that replaced it. Add account and Change password drew their own text field and note, and Sign in drew a second note. Virtual memory, Notifications, Settings storage and the driver settings each wrote a file with `open`, `write`, `fsync` and `rename`.
- Change: the Users program and its catalog are gone. `AccountAdmin` and `HomeLock` stay in `distro/users` and are still built into Login. The Accounts icon is Sign in's people picture (`application/x-vnd.Haiku-Login`), the same picture. `apply-users.py` no longer copies the program or adds it to the image; Joysticks keeps the image line Settings is inserted after. `BAppearanceKit::BTextField` (`<TextField.h>`) is the plain field with the password field's frame, a placeholder and a right-edge hint. `BAppearanceKit::BNote` (`<Note.h>`) is the rounded tinted note. `r5_replace_file()` writes through `BFile`, `BNode::Sync()` and `BEntry::Rename()`. The 1:1 icon draws in `BActionCard`, `BPageHeader` and `BSidebarItem` were already `r5_draw_bitmap_1to1()` on main (30 Nov, #4720) and are unchanged.
- Tested: `scripts/build-locked.sh` from this worktree exited 0 (30 Nov 2026, 22:30 Europe/Amsterdam). The captured jam log was cut off before the `jam_exit` line; the script exits with that status, and a Mesa failure exits 1, so the image build and the Mesa install both finished. `scripts/qemu-reuse-fix-a.py` then booted a private copy (`/tmp/reuse-fix-a/reuse.image`, not the shared image). The QMP socket does not come up when the output directory is on the Windows drive, so the run used `/tmp` and the pictures were copied to `generated/reuse-fix-a/`. The guest reported `users-gone`. Home, Display and Users and Accounts came up. The name field shows the account name and the email field shows the placeholder. Display is unchanged. Settings wrote `~/config/settings/r5-settings/settings-window` (111 bytes, mode 0644) through `r5_replace_file()`. Two boots finished (`second boot: done`).
- Limits: the signed-in account still cannot disable itself on the page (the old program allowed that when it was not the original administrator). The "signin" picture is the boot splash; the Sign in window, the guest note and the note on someone else's password were not on screen. Add account and Change password were not visible: those two pictures differ from the accounts page only in the clock. The notifications picture is the Virtual memory page, because the guest had already moved on when the shot was taken. Virtual memory still showed the defaults and "The settings file could not be read"; `virtual_memory` on the image is the empty file from boot, and there is no `notifications` settings file, so those two writes were not exercised. `hey` printed nothing. Not tested on hardware.

## 2026-11-30 - Display Core: review round on #4731 (Grok review)

- **Problem:** Grok's review of #4731 listed ten findings. Each was checked against the code and against Linux 7.2.11.
- **Changed:**
  - DPCD reads and writes over Display Core's AUX engine retry a DEFER reply (500 us, up to 7 times), like the I2C-over-AUX path. Before, one DEFER failed the whole transfer.
  - `dm_helpers_init_panel_settings` now matches Linux: panel power-sequence extras from the panel patch, DSC allowed on eDP. PSR and Replay stay off only while the DMUB service is not running, because the DMUB firmware runs them.
  - EDID audio without a speaker block gets `DEFAULT_SPEAKER_LOCATION`, as in Linux.
  - The display-core report writes DMCUB code windows 0 and 1 (base, top, offset) at start. The next stick shows where the PSP put the DMCUB code.
  - `docs/DISPLAY-CORE.md`: the DMCUB is loaded by the PSP (the old text said it was not); the GART window is not passed yet; the next-steps list is updated.
- **Not taken:**
  - Grok called finding 1 proven: DMUB starts against an empty code window. It was found by reading code, not measured. In Linux the PSP programs CW0 and CW1 itself and the driver does not copy the code, which R5 does too. Whether R5's CW0 holds the code was never read on the 5625U, so this stays open both ways. That is the reason for the new report lines.
  - `qs_bit` stays 0: Linux does not set it from the EDID either.
  - Passing the GART window needs a kernel field. It is listed as a next step; nothing uses the GART today.
- **Tested:**
  - The PC box (`BOX_EDP_AUX_EDID=1`, with and without `BOX_NO_DMUB=1`): commit of both screens, the same register writes as before.
  - Jam with `build-locked.sh`.
  - Not on the 5625U; the DMUB stays off by default.

## 2026-11-30 - Licences and GFX9 contract for Display Core (#4731)

- `THIRD_PARTY_NOTICES.md` gets "AMD Display Core (libr5display_amd.so)". All 192 built files are MIT, copyright Advanced Micro Devices, Inc. 2012–2026; 187 carry the permission text, 5 the SPDX tag. The compile-time headers (drm_dp.h, drm_dsc.h, drm_hdcp.h, hdmi.h, atom-types.h) are listed with their own notices. No GPL file is built.
- `LICENSES/AMD-Display-Core-MIT.txt` is the unmodified AMD text. `docs/LICENSING.md` gets the inventory row for `distro/display/`.
- `docs/GRAPHICS.md`: the GFX9 ring contract (step 2) now records the DMCUB as tested on sticks 72 and 73, and the reset section notes that the restart repeats the same PSP load, DMCUB included.

## 2026-11-30 - Display: first picture on HDMI from R5 (stick 73, AMD Display Core)

- Stick 73 on the 5625U, with Display Core on through the one-shot switch, without DMUB. The owner saw the picture on both screens: the laptop panel and the Lenovo L22i-30 on HDMI. This is the first time R5 lit HDMI itself; 14 rounds of hand-written DCN code had not.
- The fsynced report (`generated/boot-5625u-54/`):
  - The panel EDID was read over AUX (256 bytes), mode 1920x1080 at 138.77 MHz.
  - HDMI: 1920x1080 at 148.5 MHz.
  - `commit 2 streams: 1`, then both planes "shown" (pitch 7680, the boot frame buffer at `0xf400000000`), and `commit of 2 screens: done`.
  - The marker went back to 0; the one-shot switch reads "off".
- What made the difference since stick 72: the panel EDID over AUX, and the pitch from the kernel's `bytes_per_row`.
- Limits:
  - Both screens show the same boot frame buffer (a mirror). app_server does not know the second screen yet.
  - DMUB is not used (`display_core_dmub` false), because stick 72 had a DMCUB error during the commit with it on.
  - The SMU clock table is Display Core's default, not the SMU's.
  - Off by default. The setting `display_core true` turns it on; the stick used the one-shot file.

## 2026-11-30 - Display: stick 72 read out, two causes found and fixed

- Stick 72 (Display Core with DMCUB): both screens black. This time the report survived, and it names the causes. The one-shot switch read "off" and the marker "0".
  - **Panel:** "link 0: no EDID". The engine read EDID only over DDC; an eDP panel gives it over AUX. Fixed: EDID over I2C-over-AUX, with the E-DDC segment pointer for blocks 2 and up. The DDC path now uses that segment pointer too. Tested in the PC test (`BOX_EDP_AUX_EDID=1`): the panel's 256-byte EDID (one extension; Windows pads it to 384) is read over AUX. The same stick showed that the panel's AUX itself works: its DPCD was read.
  - **HDMI:** Display Core refused the plane ("Pitch support failed validation", 1921 pixels). The driver took the firmware's pitch register plus 1. It now uses the kernel's `bytes_per_row`.
  - **DMCUB:** a "DMCUB error" during the commit. The DMUB start matches Linux's register for register (49 writes, same order; only the window addresses differ). The report now also keeps the DMUB command lines and Display Core's DMCUB state dump.
- GFX9 contract: stick 72 loaded the DMCUB through the PSP (status 0) and then wrote `GFX9 scratch 0xdeadbeef` (`fence landed`). That is the boot `docs/GRAPHICS.md` asked for.

## 2026-11-30 - Display: one full round after stick 71 (DMCUB, full comparison, logs that survive)

- Stick 71 (first Display Core boot, no DMCUB): the HDMI monitor woke up, both screens stayed black, and nothing of the start reached the stick (no syslog, report or marker; the one-shot file still there).
- **BFS:** tested in QEMU by killing it right after the writes. A synced write into an existing file survives. A new file is lost, and a removal is undone. The report, the marker and the one-shot switch are now planted on the stick and only written in place.
- **DMCUB:** the PSP now loads it with the GFX firmware. This is a GFX9 contract change approved by the owner; `docs/GRAPHICS.md` is updated, and the 5625U boot with the fence is still owed.
  - The kernel publishes the result and 1 MiB of VRAM for the DMUB windows in the shared info.
  - The radeon_hd Display Core start uses them, so the VBIOS steps run in the firmware, as on Linux. When the PSP did not load it, the start falls back to the interpreter.
  - Stick 70 (HDMI branch, same PSP step) had the DMCUB at status 0 and the fence landed.
- **Full comparison in the PC test** (R5 model without IOMMU, DMUB on) against Linux without IOMMU:
  - Two faults of mine fixed earlier today: the scanout memory layout and the panel colour depth.
  - The box itself was fixed: it answered from the IOMMU trace, and the DCN segment table is `DMU_BASE`.
  - Result: 665 equal, 120 different. About 110 are status bits and fields that hardware or firmware set.
  - What really remains is the SMU clock table, Linux's SPD/HDR packets, and VSC SDP colorimetry on the panel. None of these explains a black picture. Details in `docs/DISPLAY-CORE.md`.
- Not tested: anything on the 5625U.

## 2026-11-30 - Display: the PSP loads the DMCUB firmware with the GFX firmware

- Problem: Display Core can only use DMUB (the display microcontroller) when its firmware is loaded, and on Renoir Linux has the PSP load it. R5's PSP start did not.
- Change: the owner approved (30 Nov) adding the DMCUB to the PSP firmware pass, as in Linux. Ported from the HDMI branch (`R5-DMUB-FIRST-PASS` in `gfx9_start.cpp`), only the PSP load, not the HDMI code.
  - `radeon_psp_load_engines()` sends `<stem>_dmcub.bin` (GFX_FW_TYPE_DMUB 51, the whole inst_const as Linux sends it) with `LOAD_IP_FW` after the last GFX item. Linux `psp_load_non_psp_fw()` also loads DMCUB after every GFX ucode. A failure is logged and does not stop the ring start.
  - The radeon_hd setting `dcn_psp_dmub_first` (default on for `0x15e7`, off elsewhere); `false` runs the original PSP sequence. The kernel checks the blob's sha256 first.
  - `green_sardine_dmcub.bin` (version `0x0101002B`) is added to the image, `r5_gfx9_firmware.h`, `apply-amdgpu-fw.py`, `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`.
  - New shared-info fields for the display engine: `dmub_psp_loaded`, `dmub_fw_version`, `dmub_psp_status`, and a 1 MiB VRAM window for the DMUB regions (`dmub_window_offset`, `_bytes`, `_mc`) that the kernel takes from its pool after the GPU start. The accelerant gets `radeon_vram_address()` and `radeon_read_amdgpu_firmware()`.
- Limits: the staged DMCUB copy (about 120 KiB) is taken from the VRAM pool inside the PSP pass, so the later allocations of the GPU start move up by that much. A restart after a hang loads the DMCUB again but keeps the same window.
- Not tested: not built, not booted. The GFX9 contract needs a 5625U boot that still writes scratch `0xDEADBEEF`, and `docs/GRAPHICS.md` is not updated yet.

## 2026-11-30 - Display: Display Core in the radeon_hd driver (opt-in, off by default)

- Change: the radeon_hd accelerant starts the AMD engine of `libr5display` when the radeon_hd settings say `display_core true` (`r5_display_core.cpp`, one call at the end of the accelerant's start). It is off by default; `gpu false` turns it off too.
  - It shows the boot frame buffer (pipe 0's surface) on every connected screen, in each screen's preferred EDID mode.
  - Without DMCUB, because R5's PSP start does not load it (GFX9 contract): Display Core then runs the VBIOS tables 76, 12 and 4 in the accelerant's AtomBIOS interpreter. The PC test checked this path with `BOX_NO_DMUB=1`.
  - No GART for scanout (`gpu_vm_support` off): the frame buffer is in VRAM, as the firmware scans it.
  - Safety: a marker file skips Display Core once after a start that did not finish. A report file in `~/config/settings/kernel/drivers` is fsynced per line, and `read-stick-logs.py` copies it.
- Build: `scripts/apply-display.py` copies `distro/display` to `src/libs/r5display`, writes `dc-sources.jam` from the fetched Display Core (`fetch-dc.sh`), and adds `libr5display.so` and `libr5display_amd.so` to both images.
  - The engine registers itself through `r5_display_register_engine()`; the earlier weak symbol is gone.
  - Mistakes on the way: jam's line limit (lists now one name per line), a file name that exists twice in Display Core (deeper directories are now searched first), Haiku's own `strlcpy`, and `<float.h>`'s `DBL_EPSILON`.
- Tested: `build-locked.sh` gave `jam_exit=0` and `mesa_exit=0`; both libraries and the accelerant are in `haiku.hpkg`. QEMU (KVM, private image copy) boots to the first-start window, no panic. QEMU has no AMD display, so the new code did not run there.
- Not tested: the 5625U. The first stick boot with `display_core true` is the test.

## 2026-11-30 - Display: AMD Display Core runs on R5's own display layer (PC test, not yet on the laptop)

- Problem: fourteen rounds of copying Linux's register values did not light HDMI on the 5625U. An independent review (`generated/hdmi-research/FRESH-LOOK.md`) found that the copied values belong to a different situation: IOMMU on, two screens, other clocks, and firmware state that a CPU trace does not show. The owner chose to use AMD's own Display Core instead.
- Change: new `distro/display/`, all R5 code MIT.
  - `libr5display` (`lib/R5Display.h`): a vendor-neutral display interface.
  - `libr5display_amd` (`amd/dm/`): R5's replacement for Linux's amdgpu_dm glue, plus small user-space stand-ins for the Linux headers Display Core includes (`amd/compat/`).
  - AMD Display Core itself is not copied into the repository. `amd/fetch-dc.sh` fetches Linux 7.2.11 (commit a2de78ee6e) sparsely; `amd/sources-dcn21.txt` lists the 192 MIT files built for DCN 2.1.
  - `amd/host/`: "Display Core in a box", the engine against a fake 5625U on the PC.
    - It answers reads from Linux's register values of the same laptop and writes the accesses in mmiotrace format.
    - The panel's DPCD comes from Linux's AUX traffic (`aux-from-trace.py`).
    - `compare-state.py` compares its end state with Linux's.
- Result in the box (PC, WSL, gcc 15):
  - Display Core finds the same four connectors as Linux and commits eDP and HDMI 1920x1080 without an error.
  - It sends Linux's SMU messages: DISPCLK 151 and DPPCLK 100 MHz. R5's hand-written start used 720.
  - It sends the same first panel AUX writes.
  - It runs the VBIOS steps as DMUB commands.
  - End state against Linux's: 646 registers equal, 141 different. The bandwidth values differ because R5 has no SMU clock table yet: Display Core used its Renoir defaults. The GART base differs because Display Core reads it from MMHUB, which the box does not model.
- Not tested: anything on the 5625U, a Haiku build, QEMU. `docs/GPU-ARCHITECTURE.md` and `docs/DISPLAY-CORE.md` record the decision and the next steps (SMU clock table, the engine in the accelerant behind an opt-in setting, then one stick).

## 2026-11-30 - About R5: the separate program is now a stub that opens the Settings page (#4728)

- Problem: since #4720 About R5 is a page in Settings, but the old About program (`AboutSystem`, `application/x-vnd.Haiku-About`, about 2300 lines) was still installed. Haiku's `run_be_about()` in `libbe`, a launch by that signature and Tracker's `kShowSplash` still opened its own window. Removing the program outright would make those calls do nothing without an error, and the Settings pages read the What's new and license texts from the program's file. The Information page also takes its icon from that signature.
- Change: `AboutSystem.cpp` is removed. `AboutStub.cpp` (new, MIT) is the program `AboutSystem` with the same signature and the same `AboutSystem.rdef` (texts, icon). It has no window: in `ReadyToRun()` it calls `r5_settings_open_page("about")` and quits. It links `be` and `libr5ui.so`. `libbe` is not changed. `AboutContent.cpp`, `HyperTextView.cpp` and `Utilities.cpp` stay in that directory for the Settings pages. The Jamfile builds only the stub; the catalog for the old window is gone. `scripts/apply-branding.py` no longer rewrites `AboutSystem.cpp`. AGENTS.md ("Settings window") now says About R5 is the Settings page `about`, that every entry point opens it, and that `AboutSystem` is only this stub. `docs/SETTINGS.md` says the same. AGENTS.md ("Versioning") no longer asks the old About window to keep version and build visible while What's new is selected: About R5's header card shows them, and What's new starts with the current build's heading. `scripts/apply-airplay.py` still has an optional patch on `AboutSystem.cpp` in the Haiku tree. That file is no longer compiled, so the patch does nothing; the AirPlay credit is in `AboutContent.cpp`.
- Tested: `scripts/build-locked.sh` (`jam_exit=0`; `AboutStub.o` compiled, `AboutSystem` linked with its resources and packaged). Not booted: how to check `run_be_about()`, `open application/x-vnd.Haiku-About`, Tracker, Deskbar, an `about:` link and the Information icon is in the test issue.
- Limits: not run in QEMU or on hardware.

## 2026-11-30 - Settings: the About R5 documents scroll inside one fixed card, with the text on the card's colour (#4720, Build 10082)

- Problem: after the entry below, the owner reviewed it in QEMU. (1) On What's new, Credits and License info the card's top or bottom edge scrolled out of sight with the page, and the page scrollbar sat outside the card; the owner wants one box with the scrollbar inside it. (2) In dark mode the text area was darker than the card: `BCard` gives its children the dark face (panel mixed with white by 14, `#373d48`) but skips text views on purpose, and the text view set itself back to `B_DOCUMENT_BACKGROUND_COLOR` (`#222732`) when attached and on every `B_COLORS_UPDATED`.
- Change: `AboutTextPage.h`: the card fills the area under the subtitle and stays in place (the page view reports a small minimum and preferred height and no height for width, so the page scrollbar stays hidden). Inside the card, with insets of 1 px so its border stays visible, a Haiku `BScrollView` with `B_NO_BORDER` holds the text and its vertical scrollbar; the text view has the big spacing as its own insets. The text view copies the face of the `BCard` around it when attached and after the card has handled `B_COLORS_UPDATED`. This replaces the height-for-width card of the entry below for these three pages (owner, 30 Nov). The page-scrollbar wheel fix stays for the other pages. `docs/SETTINGS.md` describes the box.
- Tested: `scripts/build-locked.sh` (`jam_exit=0`). QEMU/KVM, own image copy, visible window, font 12: light and dark at 1030×610 and 910×560 (`generated/about-settings-finish/licht2-*`, `donker2-*`, not committed); text and card face measure the same (`#373d48`) in dark. The owner scrolled the three pages with the wheel in light and dark and approved: the card stays, the scrollbar is inside it. My scripted scroll to the end (`hey … _MWC` to the text view) did not move the text, so the end shots show the top; the owner's check covers it.
- Limits: font 18 not checked. Not tested on hardware.

## 2026-11-30 - Settings: About R5 pages fill the page, the document card fits its text, and About R5 opens in Settings (#4720, Build 10082)

- Problem: the owner was not happy with the About R5 layout in PR #4723. (1) On the overview the 2×2 cards ended halfway down the page at font 12: `AboutModule.cpp` added the grid with weight 0 and a glue under it, so the free height went to the glue. (2) On What's new, Credits and License info the document card did not end under the text and the scrollbar behaved strangely: `AboutTextPage.h` guessed the height with a fixed inset (`DefaultItemSpacing() * 2`) instead of the `BCard` insets, measured `MinSize` at the current `Bounds()` width (600 before layout), set a text rect 100000 high with `SetTextRect()` (which also turns that into overridden insets in `BTextView`), and posted itself a `'r5ly'` relayout. (3) The mouse wheel did nothing over a Settings page: `PageScroller` (`SettingsWindow.cpp`) never handled `B_MOUSE_WHEEL_CHANGED`, and the page bar has no target, so `BView` passed the wheel up unused. (4) "About R5" in the Deskbar menu (`run_be_about()` in `BarApp.cpp`) and an `about:` link whose program is missing (`urlwrapper`) still opened the separate About R5 program. (5) The R5 Modern Deskbar button drew a white disc under the wave pebble (THEMING.md A2), so the wave was not see-through.
- Change: (1) the grid gets weight 1 and no glue, as Home's rows do; the rows share the free height, and the page scrollbar takes over when the window is too small. (2) `AboutTextPage.h` no longer measures anything itself: the read-only `BTextView` reports its height for the width (`BTextView::GetHeightForWidth()`), the card's group layout adds its own insets, and `PageScroller` asks for the width it will use. No `SetTextRect()`, no `MinSize`/`PreferredSize` override, no posted relayout; the card has weight 0 with a glue under it, so a short text keeps a short card. The trailing empty lines of the content builders are removed, so the card ends one inset under the last line. (3) `PageScroller::MessageReceived()` moves the page bar with `ScrollWithMouseWheelDelta()`; a list or text field with its own scrollbar still keeps the wheel. (4) Deskbar's `kShowSplash` and `urlwrapper`'s `about:` fallback call `r5_settings_open_page("about")`. `urlwrapper.cpp` is now native source in `distro/kernel/src/bin` (listed in `scripts/apply-kernel-bugs.py`) and links `libr5ui.so` in its own `StdBinCommands` block of that Jamfile. Tracker's `kShowSplash` case was left alone: nothing sends that message to Tracker. The separate About R5 program stays installed. (5) The disc is gone; the wave is a transparent cut-out as in the Settings list (owner, 30 Nov; THEMING.md A2 has the note). `docs/SETTINGS.md` describes the fill, the card height, the entry points and the wheel.
- Tested: `scripts/build-locked.sh` from this worktree, three times (`jam_exit=0`; the second and third are incremental after the wheel and blank-line fixes). QEMU/KVM on an own copy of `r5-os.image`, 1280×800, font 12 (shots in `generated/about-settings-finish/`, not committed): light and dark at 1030×610 and 910×560; the overview cards reach the bottom of the page; each sub-page at the top and scrolled to the end, where the card ends about 20 px under the last line; the end shots taken 3 and 7 s apart are pixel-identical (no jump). The scroll to the end went through the new wheel path (`hey … _MWC` to the page). Revert and Defaults are disabled on all four pages, no wrench on the About icons, only About R5 is unfolded. The Deskbar About R5 message (`Spls`) opened Settings on the About R5 page. The owner checked Search by hand ("about", "credits"): it works.
- Limits: font 18 not checked (the helper that changes the font could not run in the guest, and setting it by hand did not take). The click on the Deskbar menu item itself and an `about:` link were not tried; only the message they send. The Deskbar pebble change was not looked at in R5 Modern in QEMU. Not tested on hardware.

## 2026-11-30 - Settings: About R5 pages (What's new, Credits, License info) and sharp 1:1 icons everywhere (#4720, Build 10082)

- Problem: (1) About R5 lived only in the separate `AboutSystem` program; the owner's 30 Nov design moves it into Settings (overview + What's new, Credits, License info) while keeping `AboutSystem` installed. (2) Icons across Settings and About R5 were soft and showed nearest-neighbour staircase edges because bitmaps were created at truncated fractional sizes (`icon_pixels()` truncates `(int32)side`) and drawn into fractional, off-by-one destination `BRect`s (`BRect(x, y, x + side, y + side)` spans `side + 1` pixels); Home also drew a white disc behind the pebble causing a halo, `AboutSystem` stretched a 256 px PNG with 2×2 bilinear filtering, and `kR5Pebble` was missing the upper-left highlight arc of `distro/artwork/r5-symbol.svg`.
- Change:
  - **Sharp 1:1 icons:** added `r5_draw_bitmap_1to1(BView*, const BBitmap*, BRect)` at the end of `distro/ui/R5UI.h` (`libr5ui.so`, MIT) to draw bitmaps at exact 1:1 pixel size on `floorf` whole-pixel origins. Updated `BSidebarItem` (also removed Home's white disc so the wave hole shows the row colour in light and dark, and floored/reloaded `fLock` on font change), `BPageHeader`, `BActionCard`, `BCardStrip` (1:1 path when not shrinking), `SettingsWindow` (rounded `roundf(u * N)` sizes + `B_FONTS_UPDATED` icon reload), `InformationModule` (`InfoTile`, `DeviceCard`), and `AboutSystem` (`R5MarkView` now renders the HVIF at `roundf(font * 4)` and draws 1:1 instead of stretching `logo.png`). Updated `distro/settings/r5_pebble.inc` (GPL-3.0-or-later) to include the SVG's upper-left highlight arc (`M22,29 C30,17 44,12 58,14`), keeping `distro/artwork/` untouched.
  - **About R5 in Settings:** extracted shared What's new, Credits, and License info builders into `distro/rest/src/apps/aboutsystem/AboutContent.h/.cpp` (added to the native `distro/rest/src/apps/aboutsystem/Jamfile` along with `SubDirHdrs $(HAIKU_TOP) src preferences settings ;` so `AboutSystem.cpp` includes `r5_pebble.inc` directly without extra copy steps in `apply-about.py`). Added four Settings add-ons (`settings_about`, `settings_whatsnew`, `settings_credits`, `settings_licenses`, packaged in `distro/desktop/build/jam/packages/Haiku`) and `distro/settings/about_icons.inc` (unmodified Haiku HVIF exports of `Server_NewsFeed`, `Folder_people`, `Misc_Scroll`, MIT). In `SettingsWindow`, added a separator after the categories followed by About R5 (clicking opens the overview directly) and its three sub-pages; updated `BSidebar::_Install()` so Search matches top-level items too; exempted About R5 pages and its sidebar row from the preferences wrench overlay. Overview card draws the vector R5 symbol with `BShape` (`B_EVEN_ODD`) + `BGradientLinear` (0.7 s fade-in/scale, one 6 s eased 360° gradient turn, then still; instant still when Window effects animations are off), version/arch/build + kernel line (moved from Information's footer; Information's "What's new in this build" now calls `r5_settings_open_page("whatsnew")`), and 2×2 action cards (What's new, Credits, License info, GitHub ↗).
  - **Docs & release notes:** bumped `distro/BUILD` to `10082`, added plain-language `distro/WHATSNEW` entry, updated `AGENTS.md` (Settings window list & wrench exception per 30 Nov owner decisions), `docs/SETTINGS.md`, `docs/LIBR5.md`, `docs/ICONS.md`, and R5Book `docs/r5book/appearance-effects.html`.
- Tested: `scripts/build-locked.sh` (`jam_exit=0`, `mesa_exit=0`, zero warnings in changed files) on merged `origin/main` (`d5c27ccdb2`). QEMU/KVM before/after captures in `generated/about-settings-shots/` at font 12 and 18 in light and dark, 1030×610 and 910×560 (overview fits without scrollbar), plus 400 % crops (`home-icon-400pct-before-after.png`, `hvif-vs-master-400pct.png` from real Haiku `BIconUtils::GetVectorIcon()` vs `rsvg-convert` master SVG across 16–64 px).
- Limits: tested in QEMU only (CPU Painter); not tested on physical hardware (5625U / X1 Carbon) or GPU compositor mode. Separate `AboutSystem` program and Deskbar menu item stay installed as decided.

## 2026-11-30 - Build: the About Jamfile is native source, so "r5_os_version.h not found" cannot come back

- Problem: AboutSystem stopped compiling in the shared WSL tree with `r5_os_version.h: No such file`. This happened at least twice. `AboutSystem.cpp` includes `<r5_os_version.h>` (`headers/private/system`). The tree's Jamfile only had `system` in `UsePrivateHeaders` as an old hand edit: no apply script writes it, and the tree's Haiku git HEAD does not have it. When a second worktree's apply touched that Jamfile, `scripts/tree-owner.sh` put it back to HEAD at the next change of owner and the edit was lost. On 30 Nov that happened between the About in Settings work (#4720) and the HDMI round 13 build.
- Change: `distro/rest/src/apps/aboutsystem/Jamfile` is now the native copy (Haiku's file, with the R5 lines in SPDX snippets). It adds `system` and has the `libr5ui.so` link and the `r5_whatsnew.txt` / `r5_licenses.txt` depends, which `apply-about.py` already wrote. `apply-rest-native.py` copies it before `apply-about.py` runs (line 79 against line 99 of `apply-overlay.sh`), so every apply restores it, and `apply-about.py` finds everything in place ("already").
- Also: `scripts/changelog-archive.py` moved week 48 into `docs/changelog/2026-W48.md` (a new week started on 30 Nov). The older week files are unchanged.
- Tested: `apply-about.py`'s `patch_jam()` run on a copy of the new Jamfile changes nothing ("already Jamfile (about text)", "already Jamfile (libr5ui)"). Not tested: a jam of AboutSystem with this file, because the shared tree was busy with two other builds. The next `build-locked.sh` of any worktree on this main is the compile check.
- Note for #4720: its `apply-about.py` adds `AboutContent.cpp` to this Jamfile after the copy, which still works. Better: put that line in this native Jamfile too, and drop the patch.
