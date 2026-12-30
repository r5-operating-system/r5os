<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Audit of `docs/`

30 December 2026. Checked against `origin/main` at `aa195a49979b` (#6497), R5 2026.1-alpha1, build 10132. Nothing in `docs/` was changed.

## In short

| Group | 1 Right, keep | 2 Update | 3 Finished plan or old design | Total |
|---|---:|---:|---:|---:|
| `docs/*.md` | 23 | 35 | 6 | 64 |
| `docs/design/*.md` | 22 | 27 | 9 | 58 |
| Other `.md` in small folders | 11 | 1 | 4 | 16 |
| `docs/r5book/*.html` | 38 | 0 | 0 | 38 |
| **Total with a verdict** | **94** | **63** | **19** | **176** |

Not in this table: 36 reviews (history, below), 7 changelog archives (never edited), and the mockups with their README files (by group, below). Verdict 4, double: no two whole documents are the same. The doubles are parts: the section "The screens" twice in `POWER.md`, and three documents that name one path twice.

**How much was checked.** A: the status lines, file names, paths, settings and defaults that I found by search, against the code. B: the status line and the names. C: only that the files and names exist, or that something uses the document. No document was read word for word, so "Right" means that no wrong claim was found in what was checked. Test results on real computers were not repeated.

## The ten most harmful mistakes

1. `docs/ROADMAP.md` l.9 says "There is no public release yet" and build 10096. Alpha 1 came out on 11 December (`r5-2026.1-alpha1-build10102`). L.166-167 call Appsolutely and the updates "Not built".
2. `docs/KERNEL.md` l.525 explains how to turn on the IOMMU with one path that works and one that "does nothing", and both are the same path. A replacement on many files did this. `docs/GPU-OPENGL.md` l.56 and `docs/AUDIO-AMP.md` l.57 have the same fault.
3. `docs/LOOK.md` says "Plan only", "There is no compositor" and "Do not add a second decorator". All three are the opposite of the code. AGENTS.md and the `r5-native-ui` skill send people here.
4. `docs/AOMI.md` ends with the old Dutch plan in which WebKit stays the engine. The engine is Servo.
5. `docs/WIFI.md` l.5, 29, 53 and 59 say that Wi-Fi has no 802.11n/ac/ax, no WPA3 and no transmit rate. All are built.
6. `docs/APP-SERVER-GPU-DRAWING.md` l.3 and `docs/APP-SERVER-COMPOSITOR.md` l.3 say "nothing here is built". Together 58 code files point to them.
7. `docs/GPU-ARCHITECTURE.md`, a contract, says that zero-copy is not built (l.227) and that no driver has a second ring (l.194).
8. `docs/VPN-KIT.md` l.26, `docs/design/INSTALLER.md` l.230 and `docs/design/X1-TEST-UPDATER.md` l.59 say that passwords are kept as plain text. The key store is encrypted since 24 November.
9. `docs/MULTIUSER.md` mixes the state of October and November with that of today: autologin, the audit of 29 October, a version table with `2026.1-dev`, and preference programs that are launchers now.
10. `docs/design/README.md` and about 15 designs still say "Nothing is built" of things that are in the image, such as Writan, Sendan, fast user switching, Appsolutely and the installer.

## `docs/`

| Document | Verdict | Checked | What is wrong, or what was found | Proof | Proposal |
|---|---|---|---|---|---|
| `64BIT.md` | 2 Update | A | l.5 says every step but 3 is "still paper"; 2 MB pages and AHCI high DMA are built | `distro/kernel/src/system/kernel/arch/x86/arch_vm.cpp:1148`; `ahci.c:314` (`dmaHighAddress`) | update status per step |
| `AIRDROP.md` | 1 Right | B | study, nothing built | no AirDrop code in `distro/` | keep |
| `AMD64-LARGE-PAGES.md` | 2 Update | A | describes Haiku before the change; l.212 "Before turning on by default" contradicts l.171 (on since 19 Nov) | `arch_vm.cpp:1148` | short "as built" on top, drop the pre-boot list |
| `AMD64-PROMPTS.md` | 3 Finished | A | finished prompts (Dutch); the work shipped | `docs/changelog/2026-W47.md:1612,1625`; `distro/apps/cpuinfo` | archive or remove; no decision lives only here as far as read |
| `APP-SERVER-COMPOSITOR.md` | 2 Update | A | l.3 "paper only: nothing here is built yet", l.152; l.331 names `kMaxBo`/`kMaxClientBo`, gone | `distro/app_server/Compositor.cpp`; no hit for the names in `distro/` | fix status; keep (27 code files point here) |
| `APP-SERVER-GPU.md` | 2 Update | A | says the GPU copy is off unless `gpu_app_server true`, and "no compositing" | `distro/app_server/GPUCopy.cpp:180-196` | update, or merge into APP-SERVER-COMPOSITOR |
| `APP-SERVER-GPU-DRAWING.md` | 2 Update | A | l.3 "Nothing here is built. Nothing of Skia is in the repository"; l.546 names LookModule.cpp, gone | `distro/app_server/skia/`; `docs/M13-PLAN.md:21` (default since 19 Nov) | fix status; keep: only place of the tolerances (31 code files point here) |
| `APPEARANCE-KIT.md` | 1 Right | B | - | class names found in `distro/ui` | keep |
| `AUDIO-AMP.md` | 2 Update | A | says HDA has no suspend/resume; l.57 names the same folder twice | `hda_multi_audio.cpp:1252,1268`; `hda_controller.cpp:2089` | update two places |
| `AOMI.md` | 2 Update | A | from the line "Plan, herzien 19 november" on it is the Dutch WebKit plan ("WebKit blijft de engine"); the top says Servo only | own l.8; `distro/servo/` | cut the old plan to `docs/archive/` |
| `BLUETOOTH.md` | 2 Update | A | l.5 "Nothing in this document is built yet"; `LegacyPages.cpp` gone; `distro/input/` never made | `distro/bluetooth/`; `docs/changelog/2026-W47.md:1625` | rewrite as "as built"; keep (72 code files point here) |
| `BLUETOOTH-2.md` | 1 Right | C | plan; the radio part is built. Remaining steps not checked one by one | `distro/bluetooth/server/LEManager.cpp` | keep; check per step later |
| `BOOT-TRY.md` | 2 Update | A | l.3 "Test: Not run yet"; QEMU ran on 11 Dec | `docs/changelog/2026-W50.md:1185-1197` | one line |
| `BRAND-GUIDE.md` | 2 Update | B | the build line of About R5 is not as described | `distro/settings/AboutModule.cpp:105,151` | one line |
| `BUGFIX-RELEASE.md` | 1 Right | C | queue file exists; phases after 1 not checked | `tracker/bugfix-queue.tsv` | keep |
| `DEVELOPING.md` | 2 Update | A | library list misses media, graphics, online, update, networksettings | the Jamfiles in `distro/` build them | add rows |
| `DEVICE-MANAGER.md` | 1 Right | B | - | names found in `distro/` | keep |
| `DISPLAY-CORE.md` | 2 Update | A | l.208 and l.454 call extended desktop and mirror open; l.211 says built | own l.211; #4731, #4734 | two lines |
| `EFI.md` | 1 Right | B | - | names found | keep |
| `EFI-RUNTIME.md` | 1 Right | B | - | names found | keep |
| `FFMPEG.md` | 1 Right | B | see open PR 6509 | `distro/ffmpeg/` | keep |
| `FFMPEG-LICENSE-REPORT.md` | 1 Right | B | proposal that was carried out; still the licence record | named in `THIRD_PARTY_NOTICES.md` and `distro/ffmpeg/notices.py` | keep |
| `GAME-CONTROLLERS.md` | 2 Update | B | says no real controller was tried | `docs/changelog/2026-W47.md:1625` | one line |
| `GPIO.md` | 1 Right | B | see open PR 6498 | #4549 is open | keep |
| `GPU-ARCHITECTURE.md` | 2 Update | A | **Contract.** l.227 zero-copy "Not built yet"; l.194 "No driver offers one yet" and l.407 (video ring); the makers' drivers are missing from the picture | `r5_gpu.h:54-55`; `linux-layer/i915/r5_i915.c:493`; `linux-layer/amdgpu/r5_amdgpu.c:353`; `r5_gpu_maker.h` | update those parts; never remove |
| `GPU-M6.md` | 3 Finished | A | finished notes of M6 | reset and shutdown stop are in `docs/GRAPHICS.md` | archive |
| `GPU-OPENGL.md` | 2 Update | A | Mesa version old; l.56 names the same file twice as first and second | `distro/mesa/`; `git log` of the home layout change | update |
| `GRAPHICS.md` | 2 Update | A | **Contract.** the fixed GFX9 sections stay. Outdated status: l.19-31, 80, 194, 265-300, 393; l.243 shutdown stop still "(draft)" | AGENTS.md calls it a fixed contract; M10 in `docs/GPU-ARCHITECTURE.md` | update status text only |
| `HARDWARE-BRINGUP.md` | 1 Right | B | names files in `generated/`, not in git | - | keep |
| `HDMI-AUDIO.md` | 1 Right | B | - | #4665 open | keep |
| `ICONS.md` | 2 Update | A | **Contract.** the enum 1 to 14 is right; l.454 points to `docs/RED-ROCKS.md`, which does not exist; l.264 has a short path | `distro/icons/R5Icons.h:76-82` | two paths |
| `KERNEL.md` | 2 Update | B | l.525: "only by a line in X … a line in X does nothing", X twice the same file. A reader cannot tell what works | the loader reads `system/settings/kernel/drivers` on the boot volume, `load_driver_settings.cpp:128` | fix the sentence |
| `LIBR5.md` | 2 Update | B | **Contract.** `libr5display` is not named. Calls compared by script only, not one by one | `distro/` Jamfiles | one line |
| `LICENSING.md` | 2 Update | A | l.348 "Apache-2.0 text is not in LICENSES/ yet"; l.308 names only some of the files | `LICENSES/Apache-2.0.txt` | update |
| `LOOK.md` | 2 Update | A | top half: "Plan only", "There is no compositor", "Do not add a second decorator", "Do not start Vulkan" | `distro/app_server/Compositor.cpp`; `add-ons/decorators/R5ModernDecorator` | rewrite the top half |
| `M13-PLAN.md` | 3 Finished | A | M13 closed on 20 Nov; the short open list (userland fence page, blur shader) is only here | #4501 open | move the open list to an issue, then archive |
| `MIDI2.md` | 1 Right | B | - | names found | keep |
| `MIXXX.md` | 2 Update | B | open plan (Dutch); step 6 (UAC2) is outdated | #55 to #62 open; `docs/USB-AUDIO.md` | one step |
| `MULTIUSER.md` | 2 Update | A | status lines, the audit of 29 Oct (l.150 on), autologin (l.158, l.449), the version table and preference programs are from before December | programs are launchers since 10 Dec (`docs/design/SETTINGS-LAUNCHERS.md`); `distro/VERSION` | update; keep (44 code files point here) |
| `NEVERBALL.md` | 2 Update | B | open plan, still right; but SDL is there now | `distro/sdl2`, `distro/sdl3` | one line |
| `PDFIUM-LICENSE-REPORT.md` | 1 Right | B | - | used by `THIRD_PARTY_NOTICES.md` | keep |
| `POWER.md` | 2 Update | A | l.7 "Nothing in this document is built yet unless it says so"; "The screens (26 Dec 2026)" stands twice (l.384, l.402) and differs in one line | `distro/power/`; `distro/kernel/src/system/kernel/r5_sleep.cpp` | fix l.7, remove one copy. "Off by default" is right (`r5_sleep.cpp:500-541`) |
| `PRINTERS.md` | 1 Right | B | names `generated/PRINTERS-DESIGN.md`, not in git | - | keep |
| `R5-VS-HAIKU.md` | 3 Finished | A | snapshot of 7 Dec; sleep (l.112) and scaling (l.211) "design only" | `r5_sleep.cpp`; `docs/design/SCALING.md:152-442` | archive with its date, or refresh |
| `REVIEW-PROMPTS.md` | 3 Finished | A | finished prompts | only AMD64-PROMPTS points here | archive or remove together |
| `REVIEW-RULES.md` | 1 Right | A | all 21 checks exist | `scripts/check-pr-policy.py` | keep |
| `ROADMAP.md` | 2 Update | A | l.9 "build 10096", "There is no public release yet"; l.166-167 Appsolutely and SafeUpdate "Not built"; Intel, HiDPI unticked; l.46 "one graphical session"; dead files l.37, 137, 277 | release `r5-2026.1-alpha1-build10102` (11 Dec); `distro/apps/appsolutely`; `distro/update`; `distro/BUILD` 10132 | update first: it is what people read |
| `RTSX.md` | 2 Update | A | l.41 "5625U boots still to do" | `docs/changelog/2026-W47.md:299` (stick 76) | one line |
| `SCREENSHOTS.md` | 1 Right | B | - | `scripts/qemu-screenshots.py` | keep |
| `SETTINGS.md` | 2 Update | A | **Contract.** l.37 the app server "does not use the GPU yet"; l.167 "Catalogs are not wired"; l.23 names a mockup that is not there | `InformationModule.cpp:358-362`; 27 `settings_*` catalogs | three lines |
| `STICK-BOOT-TOOLS.md` | 2 Update | A | misses `amd-next`, `film-test`, `gpu-check`, `play-test`; names `distro/mesa/pack-radv.py`, gone | `distro/graphics/boot/` | update; open PR 6493 adds only `intel-next` |
| `STYLE.md` | 2 Update | B | text of the lock differs from the code and AGENTS.md | `distro/settings/AccountsModule.cpp:952-965` | one part |
| `TRANSLATIONS.md` | 2 Update | A | "(19)" settings pages is 27; the table misses aomi, writan, media, notification | `distro/catalogs/` | update table |
| `USB-AUDIO.md` | 1 Right | B | - | names found | keep |
| `VBOX-GUEST.md` | 1 Right | B | - | names found | keep |
| `VIRTUAL-SURROUND.md` | 1 Right | B | - | names found | keep |
| `VPN-KIT.md` | 2 Update | A | unbuilt design, right; l.26 "the key store is not encrypted" is wrong since 24 Nov | `distro/keystore/KeyStoreCrypto.cpp`; `docs/changelog/2026-W48.md:957` | one part |
| `VULKAN-WSI.md` | 2 Update | A | l.5 "app_server still paints on the CPU"; l.89; l.123 extension number "placeholder" | Skia default since 19 Nov; Vulkan-Docs#2851 closed 11 Nov | update |
| `WEBSITE-IDEAS.md` | 3 Finished | A | brainstorm of 8 Nov; the site is its own repository | `docs/website/README.md` | remove |
| `WIFI.md` | 2 Update | A | l.5 "Nothing … is built yet"; l.29, 53, 59: no HT/VHT/HE, no WPA3, no transmit rate | `if_mtk.c:401-411,1650`; `ieee80211_ioctl.c:1338` | rewrite the status parts |
| `WIFI-DRIVERS.md` | 2 Update | B | l.52 "legacy rates today" | same | one line |
| `WRITAN.md` | 1 Right | B | - | `distro/apps/writan` | keep |
| `ipv6.md` | 1 Right | B | - | names found | keep |
| `vbox.md` | 1 Right | B | image size and Rufus notes not checked | - | keep |

## `docs/design/`

| Document | Verdict | Checked | What is wrong, or what was found | Proof | Proposal |
|---|---|---|---|---|---|
| `design/AIROS-FEATURES.md` | 2 Update | B | "Nothing here is ported"; five fix PRs, G6 and parts of the groups are merged | #5467, #5469, #5471, #5474, #5476, #5478, #5481, #5497 | add a status per group |
| `design/AIROS-G6-KEYS.md` | 1 Right | C | built | #5497 merged | keep |
| `design/AIROS-HW-CAPTURE.md` | 1 Right | C | method | scripts in `scripts/hw-trace/` exist | keep |
| `design/ANV-DRAW-COMPARE-5628.md` | 1 Right | B | desk research, dated | header says so | keep |
| `design/AOMI-UI.md` | 2 Update | B | "Nothing is built" | `distro/apps/aomi/AomiWindow.cpp` | status line |
| `design/APP-SERVER-LINK.md` | 1 Right | B | design with measurements; first part merged | #4943 | keep; rest of the steps not checked |
| `design/APPS-R5-VERSIONS.md` | 1 Right | B | status of 26 Dec | its own status line | keep |
| `design/APPSOLUTELY.md` | 2 Update | A | "Nothing is built"; the "Facts and open points" are from before the build | `distro/apps/appsolutely/` | update |
| `design/BFS-NEXTGEN.md` | 1 Right | B | design, nothing built | #5499 open | keep |
| `design/CI-COMPILE.md` | 1 Right | B | step 1 built | `.github/workflows/compile-check.yml` | keep |
| `design/COMPATIBILITY.md` | 1 Right | B | design, nothing built | #5600 open | keep |
| `design/DESKBAR-MENU.md` | 2 Update | B | "Nothing is built" | #5697; `DeskbarMenuPanel.cpp:269` | status line |
| `design/DESKBAR-STYLES.md` | 3 Finished | B | build brief; built | `distro/desktop/src/apps/deskbar/DeskbarStyle.h` | keep as history (14 code files point here), say "built" |
| `design/DOUBLES.md` | 2 Update | B | "Nothing is built" | #5603 | status line |
| `design/FAST-USER-SWITCHING.md` | 2 Update | B | "design only. Nothing here is built" | build 10074, #4613, #4663 | status line |
| `design/GODOT.md` | 2 Update | B | "Design only", no port attempt | `distro/godot/`; #5511 | status line |
| `design/GODOT-EDITOR.md` | 2 Update | B | "No code, no build" | `distro/godot/Godot.rdef`; `docs/changelog/2026-W51.md:1240` | status line |
| `design/GPU-DRIVER-CHOICE.md` | 3 Finished | A | "the choice has not been made" | AGENTS.md, GPU, 29 Dec; `GPU-LINUX-CORE.md` sections 6 and 16 | say what was chosen, keep as the reasons |
| `design/GPU-DRIVER-KIT.md` | 2 Update | A | l.40 "choice open", l.281 "owner has not chosen" | same | update; #4597 open |
| `design/GPU-GFX8.md` | 1 Right | B | paper, nothing built | its own header | keep |
| `design/GPU-LINUX-CORE.md` | 2 Update | B | current, but l.449-453 "has not run yet" stands next to l.459 "on by default on 9b41" | own l.459-461; `r5_gpu_maker.h` | two lines |
| `design/GPU-NVIDIA.md` | 1 Right | B | paper, nothing built | no such code in `distro/` | keep |
| `design/GPU-PERF-ROUND-1.md` | 3 Finished | B | finished round | #5564 and others | keep as history (4 code files point here) |
| `design/GPU-ROUND1-STICK1.md` | 3 Finished | B | card of one stick | date in the text | archive; first change the 3 pointers (`boot-next`, `check-pre-stick.py`, `plant-m10-stick.sh`) |
| `design/GPU-SENSORS.md` | 2 Update | A | "not booted yet" | `docs/changelog/2026-W50.md:103` | one line |
| `design/GPU-SUBMIT-QUEUE.md` | 1 Right | B | built, says so | #5565, #5585 | keep |
| `design/GRAPHICS-KIT.md` | 1 Right | B | see open PR 6509 | `distro/graphics/lib` | keep |
| `design/ICON-PERSPECTIVE.md` | 2 Update | B | "No icon is changed in this round"; many were since | #5714, #5715, #5807 | status line; keep (28 code files point here) |
| `design/INSTALL-UPDATE.md` | 1 Right | B | decisions; names two `docs/airos/` files that do not exist | l.77, l.80 | two dead paths |
| `design/INSTALLER.md` | 2 Update | A | "Design only … Nothing here is built"; section 16 recovery the same; l.230 Wi-Fi password in "plain text" | `distro/installcore`; `distro/rest/src/apps/recovery`; `KeyStoreCrypto.cpp` | update; keep (74 code files point here) |
| `design/INTEL-GPU-PLAN.md` | 3 Finished | A | its driver left R5; l.7 "Nothing in it is built yet" | own header; `docs/GRAPHICS.md:379` | keep as history (16 code files point here), fix l.7 |
| `design/IOMMU-RESEARCH.md` | 2 Update | B | "Nothing here is built" | `distro/kernel/src/add-ons/kernel/iommu/amd_vi/`; #5001 | status line |
| `design/KEEP-SCREEN-ON.md` | 2 Update | C | "Not yet tested in QEMU"; merged. I found no test line, so the test itself is not checked | #5537 | status line, after a look |
| `design/LADYBIRD-PORT.md` | 3 Finished | B | exploration; Servo was chosen | `docs/AOMI.md:8` | archive |
| `design/MAIL.md` | 2 Update | B | "Nothing here is built" | `distro/apps/sendan`, `distro/online` | status line; keep (39 code files point here) |
| `design/MIME-OWN-CHANGES.md` | 2 Update | A | "Not built and not run in QEMU yet" | CHANGELOG 23 Dec: 89 rules passed in QEMU; #5806 | status line |
| `design/PAIRS.md` | 1 Right | B | name in the image is Memory | #5612 | keep |
| `design/PATIENCE.md` | 2 Update | B | status "design" | #5605 | status line |
| `design/PEBBLE-3D.md` | 2 Update | A | top says no R5 C++ yet; its own "As built (13 Dec)" says otherwise; "Open questions" are decided | `distro/apps/pebble3d` | top and end |
| `design/R5-MODERN-DECORATOR.md` | 3 Finished | A | brief; "built on the branch, for the owner's review" | `docs/changelog/2026-W48.md:1260` | say "on main", keep as history |
| `design/README.md` | 2 Update | A | "Not built yet" at FAST-USER-SWITCHING, WRITAN, MAIL, WavePebble 3D, the Tracker window and Postan | see those rows | update |
| `design/RENKU-VIRT-1706.md` | 3 Finished | B | "No code is ported" | #5720; `docs/changelog/2026-W51.md:51` | status line, keep: licence trail |
| `design/REVIEW-SKILLS-1687.md` | 3 Finished | B | choice B was carried out | `docs/REVIEW-RULES.md`; `.claude/skills/r5-native-ui` | keep as history |
| `design/SCALING.md` | 2 Update | A | l.8 "Phases 4 and 5 are design only" | own l.442 "Phase 4 as built"; #5993 | one line |
| `design/SETTINGS-LAUNCHERS.md` | 1 Right | A | table matches the launchers in `distro/desktop/src/preferences` | five programs checked | keep |
| `design/SLEEP-LINUX-CAPTURE.md` | 1 Right | C | method | scripts exist | keep |
| `design/SLEEP-S0IX-CARD.md` | 2 Update | B | says a computer whose graphics driver cannot sleep stays awake; AMD can now | #6160, #6161 | one line |
| `design/SLEEP-S0IX-DIFF.md` | 2 Update | B | l.8 group G "not built" | #6160, #6161 | one line |
| `design/SNAP.md` | 1 Right | B | design; step 1 has code | #4878 open | keep |
| `design/SUDOKU.md` | 1 Right | B | - | `distro/desktop/src/apps/sudoku` | keep |
| `design/THEMING.md` | 1 Right | B | plan plus as built | #4564 | keep |
| `design/TOUCH.md` | 2 Update | A | l.21 "A finger cannot scroll"; l.53 Touch screen page "open" | `TouchscreenModule.cpp`; #5671 closed 25 Dec; #6009, #6012, #6016 | update |
| `design/TRACKER-2027.md` | 1 Right | B | names `QUILL.md`, gone (l.58) | #4902 open | one dead path |
| `design/VIDEO-DECODE.md` | 1 Right | B | current; see open PR 6509 | #6265 open | keep |
| `design/VIDEO-LINUX-CAPTURE.md` | 1 Right | C | method | - | keep |
| `design/WINDOWS-SETUP.md` | 2 Update | B | "built in #5501"; that PR was closed, the program came in #6436 | GitHub; `windows/setup` | one line |
| `design/WRITAN.md` | 2 Update | B | "Nothing is built" | `distro/apps/writan` | status line; `docs/WRITAN.md` says how it works |
| `design/X1-TEST-UPDATER.md` | 2 Update | B | l.59 key store "still plain text" | `KeyStoreCrypto.cpp` | one line |

## `docs/r5book/`

A script took every call, constant and header from the code examples and signatures of the 38 pages and compared them with `distro/` and `haiku/headers`. It also followed every link and anchor. What it did not find are names made up for an example, such as `MyWindow`. No link is broken. Arguments and the running text were not compared one by one. `power-kit.html` l.143 and l.359 say that sleep is off and `CanSleep()` returns false; that is right with the settings as they come (`r5_sleep.cpp:500-541`, `cpu.cpp:571`).

## Small folders

| Document | Verdict | Checked | What was found | Proof | Proposal |
|---|---|---|---|---|---|
| `design/gpu-linux-core/README.md` | 1 Right | B | the counts of files change with open PR 6493 | names exist | keep |
| `design/gpu-linux-core/AMD-START.md` | 1 Right | B | two open PRs edit the same lines | 6470, 6493 | keep |
| `design/gpu-linux-core/AMD-FAMILIES.md` | 1 Right | C | read on 30 Dec; Linux facts not checked again | - | keep |
| `design/gpu-linux-core/KERNEL-FLOAT.md` | 1 Right | C | design and what was built | `distro/graphics/linux-layer/src/r5_dc_fpu.c` | keep |
| `design/icon-perspective/measurements.md` | 1 Right | C | output of a script | `scripts/export-icons.py` uses the folder | keep |
| `design/login-mockup/LIBR5UI-ELEMENTS.md` | 3 Finished | B | specification of three classes that now exist | `docs/LIBR5.md`, `distro/ui` | keep with the mockup, or archive |
| `briefs/INSTALL-UPDATE.md` | 3 Finished | B | build brief; names a file that does not exist (l.9) | `distro/update`, `distro/installcore` | archive; 12 files name it or its twin in `design/` |
| `briefs/drivers/rtsx.md` | 3 Finished | B | brief for a prototype; the driver is in R5, nothing points here | `distro/kernel/src/add-ons/kernel/busses/mmc/rtsx` | archive or remove |
| `archive/WORKFILE-LOGO-AND-ABOUT.md` | 3 Finished | B | already in the archive, nothing points here | - | keep there, or remove |
| `specs/AMD-SFH-SPEC.md` | 1 Right | C | clean-room record of the driver | named in `AmdSfhHub.h:7` | keep. The Linux sources were not opened |
| `specs/CS35L41-SPEC.md` | 1 Right | C | clean-room record | 7 files name it | keep |
| `specs/CS35L41-SPEC-2.md` | 1 Right | C | clean-room record | 6 files name it | keep |
| `specs/RTS5228-SPEC.md` | 1 Right | C | clean-room record | named in `rtsx_5228.cpp:7` | keep |
| `theme-kit/README.md (and Evening)` | 1 Right | B | - | `making-themes.html` uses it | keep |
| `website/README.md` | 1 Right | B | says the folder keeps the brand material, which is so | 32 files besides the kit | keep |
| `r5book/README.md` | 2 Update | A | page table misses `document-kit.html` and `spelling-kit.html` | script compared both lists | two rows |

## `docs/reviews/`

36 files. They are history. Proposal: keep. What I looked for is whether open points were repaired or have an issue. No GitHub issue has the name of a review in its title; the text of issues was not searched.

| Review | Result |
|---|---|
| `AUDIT-ACCOUNTS-PRIVILEGE-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `AUDIT-INSTALLER-RECOVERY-2026-12-09.md` | repairs are recorded in the changelog; not compared per finding |
| `AUDIT-KERNEL-USER-BOUNDARY-2026-12.md` | K1 to K10 repaired (W50:2163, 2351). K11 to K15 were left out (W50:2178) and I found no issue. K12 is still in the code: a terminal gets the first group of its user (`pty/driver.cpp:447`). K11 now needs `gpu_debug` (`radeon_hd/r5_gpu.cpp:1701`). K15 is repaired (`r5_gpu_core.cpp:4371`). K13 and K14 not checked |
| `AUDIT-NETWORK-RADIO-INPUT-2026-12.md` | N1 to N9 repaired (W50:2123). N11 repaired (`IppTls.cpp`, the certificate is remembered). N15 repaired (CHANGELOG, 23 Dec). **N12 still open** in the code: port 631 without a limit or a lock (`Ipp.cpp:74`). N10 in part open: `airplay_server` is still a system service (`scripts/apply-airplay.py:152`), and the owner chose on 9 Dec to change that. N13, N14, N16 to N18 not checked. No issue found |
| `AUDIT-ROOT-SERVICES-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `AUDIT-SPDX-HAIKU-COPIES-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `AUDIT-TEMPLATE.md` | a form, not a review; in use |
| `GCC16-FEASIBILITY-REVIEW.md` | advice "not now"; the subject lives on in #5574 |
| `INSTALLER-5000-2026-12.md` | repairs in W50:2942-2983; not compared per finding |
| `INSTALLER-5000-REVIEW.md` | repairs in W50:2942-2983; not compared per finding |
| `IOMMU-5001-REVIEW.md` | F1 to F10 answered in W50:2604 |
| `KERNEL-AMD64-REVIEW.md` | has status notes up to build 10060; later points not checked |
| `LAPTOP-DRIVERS-CPU-REVIEW.md` | repairs in W46:715; remaining points not checked |
| `M8-GPU-COPY-REVIEW.md` | follow-up not checked per finding |
| `M8-STICK43-REVIEW.md` | follow-up not checked per finding |
| `M8-STICK45-REVIEW.md` | follow-up not checked per finding |
| `MEDIA-SERVER-REVIEW.md` | repairs are recorded in the changelog; not compared per finding |
| `PERF-REVIEW-2026-11.md` | repairs are recorded in the changelog; not compared per finding |
| `PR-REVIEW-2026-12-11-13.md` | repairs are recorded in the changelog; not compared per finding |
| `READAHEAD-4891-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `REUSE-AUDIT-2026-W49.md` | repairs are recorded in the changelog; not compared per finding |
| `REUSE-AUDIT-DISTRO-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `REUSE-AUDIT-WRITAN.md` | follow-up not checked per finding |
| `REUSE-PATTERNS-2026-12.md` | follow-up not checked per finding |
| `SECURITY-AUDIT-INSTALLER-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `SENDAN-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `SKIA-COMPOSITOR-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `SKIA-COMPOSITOR-2026-12-CLAUDE.md` | repairs are recorded in the changelog; not compared per finding |
| `SKIA-CPU-CHECK-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `SPEED2-2026-12.md` | measurement, stopped halfway by the owner; nothing to repair |
| `TRACKER-4934-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `TRACKER-4934-SECOND-CHECK-2026-12.md` | says itself 29 repaired, 1 partly, 2 with a new fault; those 3 not followed |
| `TRACKER-FILEOPS-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `USB-AUDIO-MIDI2-REVIEW.md` | repairs are recorded in the changelog; not compared per finding |
| `WRITAN-2026-12.md` | repairs are recorded in the changelog; not compared per finding |
| `WRITAN-ROUND8-CHECK-2026-12.md` | repairs are recorded in the changelog; not compared per finding |

"W50:2163" is line 2163 of `docs/changelog/2026-W50.md`.

## Mockups and pictures

"Not named" means that no text in the repository has the file name. Most of those folders are named as a whole, or an HTML page shows them, so "not named" is a hint and not proof that a picture can go.

| Group | Files | Size | Built? | Not named | Proposal |
|---|---:|---:|---|---:|---|
| `design/icon-perspective` | 158 | 10.0 MB | yes, many icons | 6 | keep: `export-icons.py` and `generate-volume-icon.py` load `measure_icons.py` from it |
| `design/screens/theme` | 128 | 7.6 MB | yes | 118 | proof pictures of November; can go except the 10 named ones (R5Book uses the folder) |
| `design/screens/r5-modern` | 41 | 2.0 MB | yes | 39 | proof pictures; can go; two changelog archives name one of the `screens` folders |
| `design/screens/deskbar` | 50 | 2.3 MB | yes | 50 | proof pictures; can go, no document names the folder |
| `design/installer-mockup` | 63 | 5.8 MB | yes | 49 | keep: the specification; code names `installer.html` and `n7-glass.png` |
| `design/mastodon-mockup` | 63 | 3.7 MB | yes, as Postan | 55 | keep, README says "nothing is built": update |
| `design/gamecontrollers-mockup` | 16 | 3.0 MB | yes | 0 | keep |
| `design/tracker-window-mockup` | 24 | 2.7 MB | yes, 29 Dec | 21 | keep, README says "Nothing here is built": update |
| `design/pebble3d-mockup` | 10 | 2.4 MB | yes | 0 | the copies of three.js and cannon-es are most of it; the app does not use them |
| `design/tracker` | 26 | 1.8 MB | yes | 7 | keep |
| `design/writan-mockup` | 20 | 1.3 MB | yes | 0 | keep |
| `design/snap-mockup` | 25 | 0.9 MB | **no**, step 1 only | 0 | keep: agreed design |
| `design/deskbar-menu` | 14 | 0.6 MB | yes | 5 | keep |
| design/menu-mockup, theme-mockup | 13 | 0.1 MB | yes | 2 | exports of a design tool; `support.js` is missing, so they do not open as they are. Two scripts render them |
| `design/touch-mockup` | 5 | small | in part | 0 | keep: agreed design |
| design/ other mockup folders (aomi, activitymonitor, appsolutely, doubles, fus, login, mail, pairs, patience, power, scaling, settings, sudoku, tracker-settings, windows-setup) | 96 | about 3 MB | yes | about 9 | keep; much of the code names them |
| `design/mockup-*.html` | 9 | small | yes | 0 | keep: seven are named in `distro/settings` |
| `images` | 9 | 0.5 MB | yes | 5 | five `m11-effects-*` pictures can go |
| `screenshots` | 4 | 0.7 MB | - | 1 | README.md shows two; `settings-game-controllers.png` can go |
| `website (with brand-kit)` | 48 | 1.4 MB | - | 0 | keep as brand material; the site has its own repository |

## Right today, wrong once an open pull request is merged

| Pull request | Documents | Does it update them itself? |
|---|---|---|
| 6509 (Graphics Kit, video) | FFMPEG, LIBR5, design/GRAPHICS-KIT, design/VIDEO-DECODE, r5book/graphics-kit.html | yes, all five |
| 6508 (device table) | GPU-ARCHITECTURE | yes, the name of the file with the table |
| 6498 (Intel Wi-Fi) | GPIO, LICENSING, WIFI, WIFI-DRIVERS, new design/WIFI6-COMPARE | yes for its own subject; the old lines 5, 29, 53 and 59 of WIFI stay wrong |
| 6493 (Intel screen code) | APP-SERVER-COMPOSITOR, GPU-ARCHITECTURE, STICK-BOOT-TOOLS, design/GPU-LINUX-CORE and its folder | yes; "paper only" in APP-SERVER-COMPOSITOR stays |
| 6470 (AMD screen code) | GPU-ARCHITECTURE, design/gpu-linux-core/AMD-START | yes; the same lines as 6493, so the second one to merge gets a conflict |
| 6096 (BFS log) | KERNEL | yes; l.525 stays wrong |
| 5822 (reviews in Appsolutely) | design/APPSOLUTELY | yes, adds a section |
| 5732 (sources in Appsolutely) | design/APPSOLUTELY and mockups | yes. It also brings `sources-mockup.html`, which `StoreViews.h:25` names and which is missing today |
| 5470 (laptop captures) | HARDWARE-BRINGUP, new design/AIROS-G5-G7-X1 | adds; it also adds AIROS-G6-KEYS and AIROS-HW-CAPTURE, which are on `main` already, so expect a conflict |

Only these nine open pull requests touch `docs/` (besides one changelog-only and one trace that is not to be merged). Whether the code of another open pull request makes a document wrong that it does not touch was not checked.

## Links and names that go nowhere

Relative links in Markdown and HTML: none is broken, except `support.js` and some `/_blob/` pictures in `design/menu-mockup` and `design/theme-mockup`.

Paths named in text (archives of the changelog left out):

| Named path | Where |
|---|---|
| `docs/HAIKU-RPI4-CHANGES.md` | `docs/ROADMAP.md:277` (the file is in another project, haiku-pi, not here) |
| `docs/design/AI-KIT.md` | `docs/ROADMAP.md:137` |
| `AFTER-M13.md` | `docs/ROADMAP.md:37` |
| `docs/RED-ROCKS.md` | `docs/ICONS.md:454` |
| `docs/design/RED-ROCKS.md` | `CHANGELOG.md:3105`, `3348` |
| `docs/design/QUILL.md` | `docs/design/TRACKER-2027.md:58` (now `WRITAN.md`) |
| `docs/airos/INSTALLER.md, docs/airos/SYSTEM-UPDATER.md` | `docs/design/INSTALL-UPDATE.md:77,80`, `docs/briefs/INSTALL-UPDATE.md:9` |
| `docs/design/settings-repositories-mockup.html` | `docs/SETTINGS.md:23` |
| `docs/design/appsolutely/sources-mockup.html` | `distro/apps/appsolutely/StoreViews.h:25`, `CHANGELOG.md:6277` (comes with 5732) |
| `docs/DISPLAY-DCN.md` | `radeon_hd.cpp:994` (comment) |
| `docs/BUILDING.md, docs/R5-BUILD.md` | `distro/servo/BUILD.md:27` (may mean the servo-haiku repository; not checked) |

## What breaks when a document moves

- **Read by a script or a check:** `design/icon-perspective/measure_icons.py` (`scripts/export-icons.py:257`, `scripts/generate-volume-icon.py:41`), `design/gpu-linux-core/*-7.3.11.tsv` (`scripts/linux-layer-files.sh:11`, `scripts/apply-gpu-maker.py`, `compile-check.yml`), `docs/changelog/` (`scripts/changelog-archive.py`), `docs/r5book/` (the website reads it every day).
- **Named by AGENTS.md:** APPEARANCE-KIT, GPU-ARCHITECTURE, GRAPHICS, HARDWARE-BRINGUP, ICONS, LIBR5, LICENSING, LOOK, MULTIUSER, ROADMAP, SETTINGS, STYLE, VBOX-GUEST, vbox, design/GPU-LINUX-CORE, design/MAIL, design/THEMING.
- **Named most in code comments:** LIBR5 (106 files), design/INSTALLER (74), BLUETOOTH (72), POWER (70), DISPLAY-CORE (47), ICONS and TRANSLATIONS (46), KERNEL (45), MULTIUSER (44), design/MAIL and design/SCALING (39), GAME-CONTROLLERS (36).
- **README.md:** DEVELOPING, LICENSING, `screenshots/desktop-dark.png`, `screenshots/desktop-light.png`. **CONTRIBUTING.md:** GPU-ARCHITECTURE, HARDWARE-BRINGUP, LICENSING, TRANSLATIONS, REVIEW-RULES, design/CI-COMPILE.
- **Website repository:** `content.toml` has no link into `docs/`. Its other files were not searched.
- **Safe to move** (no code, script or AGENTS.md names them): AMD64-PROMPTS, REVIEW-PROMPTS, GPU-M6, WEBSITE-IDEAS, R5-VS-HAIKU, design/LADYBIRD-PORT, briefs/drivers/rtsx.md.

## Where AGENTS.md itself differs from the code

- It describes a Settings page **Appearance** with four tabs. That page does not exist: `docs/SETTINGS.md:87`, and there is no such module in `distro/settings`. The pages are Fonts and Theme.
- It says that the separate programs Appearance, Notifications, Virtual memory and Deskbar "stay installed". They do, but each only opens its Settings page (`AppearanceLauncher.cpp`, `NotificationsLauncher.cpp`, `DeskbarLauncher.cpp`; `docs/design/SETTINGS-LAUNCHERS.md`). Screen is still a real program.
- The list of LibR5 libraries has six. The Jamfiles build thirteen more: archive, display, display_amd, doc, game, graphics, media, networksettings, online, power, security, spell, update (display and display_amd are parts of one).
- It treats the GFX9 stop at shutdown as a fixed contract. `docs/GRAPHICS.md:243` still has "(draft)" in that title.
- It says that `docs/website/` keeps only the brand kit. There are 32 more files next to `brand-kit/`: logos, the brand guide and a wallpaper page. `docs/website/README.md` describes them.
- It says that `docs/MULTIUSER.md` has the inventory of old overlays. That list has 18 scripts and was made in the autumn.

The five fixed page descriptions, the window sizes and the names of the test sticks in AGENTS.md do match the code.

## Also seen

- `docs/changelog/2026-W50.md` and `2026-W49.md` have the same entries up to three times (the network entry of 9 Dec stands at W50 lines 2121, 5501 and 8881). AGENTS.md says archives are never edited, so this is only a report.
- Documents still say that a GPU "draws"; the owner chose "renders" on 30 Dec. Not counted as a mistake.

## Not checked

- Whether results of tests on real computers are right. I only looked for their record in the changelog.
- The arguments of every call in `docs/LIBR5.md` and in the R5Book against the headers.
- The later phases of `BUGFIX-RELEASE.md`, the open steps of `BLUETOOTH-2.md` and of `design/APP-SERVER-LINK.md`.
- Every finding of the reviews one by one.
- Facts about Linux, Mesa and hardware registers in the GPU, sleep and specification documents. The Linux sources behind `AMD-SFH-SPEC.md` were not opened.
- What each picture shows. They were counted and searched by name.

## Proposed next steps

1. **Update:** the ten mistakes first, then the other documents with verdict 2. Most need one status line.
2. **Archive** in `docs/archive/`: GPU-M6, M13-PLAN (after its open list is in an issue), R5-VS-HAIKU, design/LADYBIRD-PORT, design/GPU-ROUND1-STICK1 (after three pointers), briefs/INSTALL-UPDATE, and the old plan inside AOMI.
3. **Remove:** AMD64-PROMPTS, REVIEW-PROMPTS, WEBSITE-IDEAS, briefs/drivers/rtsx, and 213 proof pictures whose file name stands in no text, also not in the changelog archives, in `design/screens/`, `images/` and `screenshots/`. Git keeps them.
4. **Separately:** correct AGENTS.md, and make issues for N10, N12 and K12.
