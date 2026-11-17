# R5OS changelog (lokaal)

## 2026-11-17 - Wi-Fi step 3: SAE frames and protected management, supplicant unchanged

Problem: a WPA3 join needs SAE (authentication algorithm 3) and protected management frames (BIP-CMAC-128, the IGTK). The supplicant package that is built does not compile those in.

What changed:
- The recipe sub-task stops. HaikuPorts `wpa_supplicant-2.11.haiku.1.recipe` (revision 1 `7bb9e50ac5` and revision 2 `a3ac62e9d5`) builds git `bdf3144ad606b226aca6f8fae103e671e4655138` and uses the committed `wpa_supplicant/.config`, not `defconfig`. PMF is off: `.config` line 297 is `#CONFIG_IEEE80211W=y`. SAE is off: `.config` has no `CONFIG_SAE` line, and `Makefile` lines 265-274 set `CONFIG_SAE=y` only inside `ifdef CONFIG_MESH`, while `.config` line 576 is `#CONFIG_MESH=y`. OWE is off: `.config` line 590 is `#CONFIG_OWE=y`. `defconfig` does contain `CONFIG_SAE=y`; that file is not what this package builds. `driver_bsd.c` has no SAE authenticate path. WPA3 needs an own wpa_supplicant recipe (choice 3b). No recipe was written.
- The kernel accepts SAE frames. Algorithm 3 is stored for the supplicant and does not move the station to associate. A received frame with status 0 and sequence 2 logs `sae: authenticated` and nothing of the frame body. Sending is `IEEE80211_IOC_HAIKU_SAE_AUTH` (0x6004): the ioctl copies the body in, checks algorithm 3 and a length of 6 to 400, and transmits it. The same request reads the last body back out. While the mode is SAE, entering authentication does not send an open authentication frame. A later join from that state asks for association. The mode value is 6, added beside the existing authentication modes. The body is not logged.
- An RSN element that lists SAE (suite 8, or FT over SAE, suite 9) is reported as SAE, including when PSK is listed as well. An unknown suite still falls through to PSK.
- BIP-CMAC-128 is an R5 cipher module (`ieee80211_crypto_bip.c`, MIT). It uses the AES already in the tree. The MIC is the first 8 bytes of AES-CMAC over the masked frame control, the three addresses, the body, and the MMIE with a zero MIC. The com advertises `IEEE80211_C_MFP` (bit `0x00400000`, previously unused).
- An IGTK uses key index 4 or 5, which does not fit the four group-key slots. The existing set-key request (`IEEE80211_IOC_WPAKEY`) for BIP-CMAC-128 at those indexes copies the key in the kernel and hands that copy to the driver. It is not stored in the group-key array. The driver sends `STA_REC_KEY_V2`: the remembered pairwise CCMP key in the first slot when it has one, and BIP-CMAC-128 (cipher id 10) in the other. The key bytes are not logged. After the firmware accepts the update the driver logs `pmf: on`. mt76 has no separate PMF bit in the station record (`mt76_connac_mcu.c` and `mt7921/mcu.c`, SPDX BSD-3-Clause-Clear, searched for a PMF field; the key path is the signal). The host cipher is registered. Index 4 is not installed in a slot, so the host does not yet build the MMIE for that index. The cipher id and the 36-byte key layout are taken from mt76 and are assumed until a stick boot.
- The Network Kit gains `B_NETWORK_AUTHENTICATION_WPA3` (5), `B_KEY_MODE_SAE` (`0x0400`) and `B_KEY_MODE_OWE` (`0x0800`). `wireless_network` is unchanged. The Wi-Fi page does not say "WPA3" in this step.
- User pointers stay in the ioctl. The driver only sees kernel copies. 0x6005 is the driver's command for that kernel copy. A user request with that number is rejected and is not passed to the driver. The next free kit request is 0x6006.

Tested: `scripts/build-locked.sh` jam_exit=0 (x86_64). The translator errors (avif, jpeg, png, tiff, webp, icns, jasper) are the same pre-existing ones. Host, WSL, gcc with AddressSanitizer and UBSan: `wifi_fuzz rsn: 60s 0 crashes` (54,100,992 rounds). The other fuzz targets were not re-run; this step changes the RSN parser.

QEMU (KVM, SMAP and SMEP, 2 CPUs, 2 GB, headless, 150 s) on an own copy of `r5-os.image`. The serial log has `enable SMAP` and `enable SMEP`. No panic and no `vm_page_fault`. The `kernel debugger` lines are the debugger extensions loading. Settings stayed running (`/boot/system/preferences/Settings --page wifi`, pid 94, still in `ps` after 8 seconds). User space wrote `wifi-step3-booted`. QEMU has no Wi-Fi adapter, so the syslog has no mt7922 line, no `sae: authenticated` and no `pmf: on`. The words on the page were not read.

Not tested: a WPA3-only join, a WPA2 join on the same boot, and the two syslog lines on hardware (stick W2). The pairwise-key slot and the BIP cipher id in the firmware message are assumed. ARM64 and RISC-V 64 not built.

## 2026-11-17 - Wi-Fi step 2: Wi-Fi 4 and 5 stay off until the settings ask

Problem: the MT7921 could only offer 802.11a/b/g. The card reports HT and VHT in its capability event, and the firmware does not reorder A-MPDU by itself. The Wi-Fi page already asks the driver for the last transmit rate (`IEEE80211_IOC_HAIKU_TX_RATE`, 0x6003) and the driver dropped those status records.

What changed:
- The driver reads the PHY tag it already fetched (ht, vht, max bandwidth, streams, LDPC, STBC). `max_bw` is taken as 0, 1, 2, 3 for 20, 40, 80 and 160 MHz. That mapping is assumed from the byte order in the event; a stick boot can correct it.
- With `ht_vht` true in `/boot/system/settings/kernel/drivers/mt7922wifi` (absent means false, same rule as the other keys in that file), and only when the card said it has HT, the channel list gains 11n and, on 5 GHz when the card said VHT, 11ac. 40 MHz and 80 MHz follow the reported bandwidth. The capability bits are translated from that event. This tree has no `IEEE80211_C_TX_AMPDU`; HT operation and transmit A-MPDU are `IEEE80211_HTC_HT` and `IEEE80211_HTC_AMPDU`.
- The station record gains HT and VHT only when the setting is on and the station is that kind of station. Rate control stays in the firmware.
- A-MPDU reorder stays net80211's. mt76 does not leave it to the firmware: `mt7921_ampdu_action` on receive start calls both `mt76_rx_aggr_start` and `mt7921_mcu_uni_rx_ba` (`mt7921/main.c` lines 966 and 968, SPDX BSD-3-Clause-Clear). After the stack has installed its own reorder, the driver tells the firmware about the session (`STA_REC_BA`).
- Transmit status (packet type 0), which the driver used to drop, is parsed. The last acknowledged rate is what the kit's existing 0x6003 request shows. The driver fills a kernel struct; the ioctl copies it out. No new copy of a user pointer in the driver. Until a status record arrives the rate stays 0 and the kit ignores it.
- Default tonight is off. No settings file is shipped.

Tested: `scripts/build-locked.sh` jam_exit=0 (x86_64), twice; the second run is the image that was booted, after another session had used the shared tree. Host, WSL, gcc with AddressSanitizer and UBSan, the step 1 targets again:
- `wifi_fuzz ies: 60s 0 crashes` (34,231,296 rounds)
- `wifi_fuzz rsn: 60s 0 crashes` (95,547,392 rounds)
- `wifi_fuzz action: 60s 0 crashes` (185,840,640 rounds)
- `wifi_fuzz mtkrx: 60s 0 crashes` (69,677,056 rounds)

QEMU (KVM, SMAP and SMEP, 2 CPUs, 2 GB, headless, 150 s) on an own copy of `r5-os.image`. The serial log has `enable SMAP` and `enable SMEP`. No panic and no `vm_page_fault`. The `kernel debugger` lines are the debugger extensions loading. Settings stayed running (`/boot/system/preferences/Settings --page wifi`, still in `ps` after 8 seconds). QEMU has no Wi-Fi adapter, so the syslog has no mt7922 line and the page has nothing to join. The words on the page were not read.

Not tested: a WPA2 join, an hour without a panic, and a download with HT/VHT off and on (stick W1). ARM64 and RISC-V 64 not built. `mtk_tx.c` still names no copyright holder. The first boot looked for Settings under `apps`; it lives under `preferences`.

## 2026-11-17 - Wi-Fi step 1: a frame that does not fit is dropped, and a join that hangs gives up

Problem: a short information element in a beacon was read past its end (FH, DS, channel switch, HT, VHT). `ieee80211_ies_init` turned a negative length into a huge allocation. `IEEE80211_VERIFY_LENGTH` compared a pointer difference with a `size_t`, so a frame shorter than its header looked long enough and was then read past its end. A join that never reached RUN had no limit. The scan sweep already stops after 15 seconds. The firmware reply wait stays 2 seconds.

What changed:
- Distro copies of the net80211 beacon, HT, VHT and element-init parsers, and the length check they share (`ieee80211_input.h`). A short element is dropped and counted by the existing discard stats. A length below 0 or above 4096, or a null buffer with a positive length, is refused. A beacon shorter than the fixed fields clears the scan record before returning, so a reused record does not keep a pointer into the previous frame. A channel-switch element shorter than 3 bytes is ignored.
- The MT7921 driver gives a join 15 seconds (`MTK_JOIN_TIMEOUT`). It then logs `join gave up after 15 s; not connected` and goes back to scan. The new lines touch the driver softc only. No new copy of user memory.
- Host fuzzer `scripts/fuzz-wifi.sh`. It compiles the real functions (a `distro/` copy wins over the Haiku tree) with AddressSanitizer and UBSan. Targets: ies, rsn, action, mtkrx.

Tested: `scripts/build-locked.sh` jam_exit=0 (x86_64). Host, WSL, gcc with AddressSanitizer and UBSan:
- `wifi_fuzz ies: 60s 0 crashes` (28,874,752 rounds)
- `wifi_fuzz rsn: 60s 0 crashes` (62,419,968 rounds)
- `wifi_fuzz action: 60s 0 crashes` (126,505,984 rounds)
- `wifi_fuzz mtkrx: 60s 0 crashes` (66,747,392 rounds)

QEMU (KVM, SMAP and SMEP, 2 CPUs, 2 GB, headless, 100 s) on an own copy of `r5-os.image` (`generated/wifi-qemu.sh`, not `scripts/run-qemu-r5.sh`): user space wrote `wifi-step1-booted`; the serial log has `enable SMAP` and `enable SMEP`; no panic and no `vm_page_fault`. The `kernel debugger` lines are the debugger extensions loading at boot. QEMU has no Wi-Fi device, so the syslog has no mt7922 line.

Not tested: a WPA2 join and an hour without a panic (stick W1, later). ARM64 and RISC-V 64 not built. `mtk_tx.c` at air/OS `e3c4cc898` (`src/add-ons/kernel/drivers/network/wlan/mt7922wifi/dev/mtk/mtk_tx.c`) names no copyright holder; the file says only "Distributed under the terms of the MIT License." That line was left as it is.

## 2026-11-17 - Graphics (M13 step 1): five small app_server fixes for Skia drawing

Problem: `docs/M13-PLAN.md` Priority 2: hot paths of the Skia drawing that cost CPU or uploads on every draw.

What changed (one commit each): bitmap textures are checked by a fast 64-bit hash of all bytes instead of a full copy and `memcmp` (`FindTexture`; no flag, because a program writes its `BBitmap` at any time); a drawn, unrotated string without a view transform is laid out once (the pen position is the width of the drawing's own pass); an opaque solid fill uses `SkPaint::setColor()` instead of a runtime shader; gradients reuse their uploaded colours (32 per target, compared byte for byte); no wake of the draw thread per draw call inside `BeginUpdate()..EndUpdate()` (drawing outside an update, and an update held over 100 ms, still wake at once).

Tested (QEMU, KVM, 8 virtual CPUs, Lavapipe, `gpu_draw true`, `scripts/qemu-m13-measure.py` on own image copies, base and this branch alternated: base, step 1, base, step 1). Host load: load average about 2 (only these runs, no other QEMU or jam). `scripts/build-locked.sh` jam_exit=0.
- Base (`claude/m13-step2-fix`): drag 161.4 / 166.8 ms (121 / 122 frames), scroll 182.8 / 142.4 ms (111 / 135 frames), draw while dragging 97.8 / 101.4 ms.
- Step 1: drag 163.4 / 160.7 ms (126 / 190 frames), scroll 143.4 / 147.6 ms (140 / 136 frames), draw while dragging 92.4 / 107.5 ms.
- No `compositor off`, no `gpu draw off`. The difference is within the spread of the base runs: on Lavapipe the frame is bound by the GPU work (compose passes: copy about 55 ms, blur 55 ms, shadow 21 ms, glass 18 ms per frame), which these CPU-side fixes do not change. An earlier measurement per commit (17 Nov, 00:00-01:00) ran beside another session's jam (load 3-9) and is not used.

Not tested: RADV and the 5625U, where the CPU side weighs more (first M13 stick). The 36 MB wallpaper case of the hash is not in the QEMU scenario.

## 2026-11-17 - Graphics (M13 step 2 fix): no compositor off on Lavapipe, a copy instead of texelFetch, Mesa's cache, compose time per pass

Problem: after #4330 the compositor turned itself off with `fence timeout` on Lavapipe (QEMU, `gpu_draw true`). Two causes were in step 2's own code: the damage of a Skia run went out right after the submit, so a compose was queued behind runs of 11-15 s after Sign in and hit its 15 s limit; and a pass without a compose waited up to 15 s on the CPU for the runs' semaphores. The old build (main with step 0) also turned it off, in 2 of 5 runs, so the limit itself did not fit Lavapipe. And with the images, the plain copy of a Skia window (`texelFetch` in `compose.comp`) cost 150-163 ms per frame while dragging on Lavapipe.

What changed:
- The draw thread waits for its run's fence before it reports the damage; the compose still waits only on the GPU (the semaphores), nothing is read back. A pass without a compose no longer waits on the CPU; its semaphores go back after the next compose's fence.
- No fence limit on Lavapipe (owner, 16 Nov 2026): Lavapipe is the CPU, not a GPU that can hang, so a late frame waits on (logged every 10 s after 15 s). RADV keeps the 15 s limit and the reset ladder.
- The plain part of a Skia window is copied from its image into the frame with `vkCmdCopyImageToBuffer` (the image goes to `TRANSFER_SRC_OPTIMAL` and back), the same bytes as the copy shader. This is step 3's copy fast path, for Skia windows only; Painter windows keep the copy shader. The host buffers and the scanout back buffer are also transfer targets now (the compare copies of step 2 wrote into a buffer without `TRANSFER_DST`, which Lavapipe let pass).
- `MESA_SHADER_CACHE_DIR` for app_server (uid 0) is `/boot/system/cache/app_server/mesa`, set before the driver loads, unless the environment has one (owner, 16 Nov 2026). It was `/boot/home/config/cache/mesa_shader_cache`, root-owned inside the administrator's home. The Mesa recipe is unchanged.
- With `gpu_debug`: GPU timestamps between the compose's passes, one line per 10 s, `compose passes us per frame copy <n> blur <n> shadow <n> glass <n> animation <n> frames <n>`.

Tested (QEMU, KVM, 8 virtual CPUs, Lavapipe, 1280x800, `scripts/qemu-m13-measure.py` on own image copies, before and after one right after the other). Host load: load average about 2 during both runs (another session's 2-CPU QEMU ran part of the time); a jam of another session ran during the second boot.
- Before (main with step 0): warm-up 10.5 s; drag frame 175.1 ms (p95 270.0, 110 frames), input 338.5 ms, draw 248.4 ms; scroll 169.8 ms (p95 327.4, 121 frames), draw 303.9 ms; resize 2 frames, draw 5.7 s.
- After: warm-up 11.6 s; drag frame 171.1 ms (p95 199.5, 120 frames), input 339.3 ms, draw 98.0 ms; scroll 167.3 ms (p95 307.5, 172 frames), draw 157.3 ms; resize 1 frame, draw 13.1 s. Compose passes while dragging: copy about 50 ms, blur 18-25 ms, shadow 10-14 ms, glass 8-12 ms per frame (before the copy path: copy 150-163, blur 63-66, shadow 25, glass 19-20 ms). Glass does not dominate a drag; the copy and the blur do.
- No `compositor off` and no `gpu draw off` in the before or after runs of this pair (an earlier pair of this evening, before the fence fix, had the old build off 2 times and the new one 2 times).
- Warm-up on the second boot of the same image (Mesa's cache in the system cache directory now): 4.9 s in the earlier pair, 10.3 s in this pair (with another session's jam beside it), against 11.6 s on the first boot. Skia's pipeline cache holds only the Vulkan header on Lavapipe (312 bytes, `stored 0 KB`): the gain is Mesa's own shader cache.
- `compose compare ok` 6 times with effects off and a window drawing every 16 ms, no MISMATCH; `r5-draw-compare` 459/490, the same FAILs.

Not tested: RADV and the 5625U (the stick of step 3). The resize numbers have 1-2 frames per run, too few to compare.
## 2026-11-17 - Bluetooth step 7c joined with HFP: the microphone opens the headset's voice link

Problem: 7c (#4334) brought the voice path (h2generic, the decoder, the "Bluetooth headset microphone" input) but nothing opened a voice link, because the HFP side (#4333) was not on `main` yet. A voice link the headset opened itself went into the ACL code and marked the device as connecting.

What changed (all only with `bt_voice true`; without it nothing changes):
- bluetooth_server reads `bt_voice` once at start. The HFP agent then offers codec negotiation (`+BRSF` bit 9), keeps `AT+BAC`, takes `AT+BCS` and `AT+BCC`.
- The microphone node tells bluetooth_server when a program connects to it and when it lets go (`BT_MSG_R5_AUDIO_VOICE`, admin port, uid 0). The HFP session then sends `+BCS` (mSBC when both sides have it), waits for `AT+BCS`, and asks for the voice link with the HFP 1.8 settings in turn (T2, T1 for mSBC; S4, S3, S1, D1 for CVSD). It closes the link when the microphone is let go or the session ends.
- `LocalDeviceVoice.cpp`: Setup Synchronous Connection, the next setting after a refused or failed one, Accept Synchronous Connection Request for a link the headset opens while R5 wants one, Reject Synchronous Connection Request otherwise (also without `bt_voice`: a voice request no longer reaches the ACL code), and the end of the link.

Limits: nothing tried on a radio. If the XM4 refuses mSBC with these settings, the link stays down (R5 does not fall back to CVSD after an mSBC codec choice). The headset hears silence (no speaker path).

Tested: `scripts/build-locked.sh` exit 0 (x86_64; the first build failed on a duplicate `case` from a line-numbered edit that also replaced a comment, fixed). QEMU (KVM, SMAP and SMEP, Login) on an own image copy: `bt_rfcomm_test` 0 failed, with `HFPGateway` over ports: the headset sends `AT+BAC=1,2`, R5 sends `+BCS: 2`, the headset confirms, an mSBC link is asked, and closed when the microphone is let go; `bt_voice_test` and `gamecontroller_test` ok; no SMAP fault or panic. Host: the agent parts 0 failed; `fuzz-bt.sh hfp` 60 s: 27.5 million lines, 0 crashes, with and without codec negotiation. Not tested: the HCI commands on a radio. ARM64 and RISC-V 64 not built or tested.

## 2026-11-17 - Game controllers (Bluetooth step 8, option B): a Settings page to see and test controllers, and named buttons for games

Problem: Haiku has no place to see or test a game controller (the old Joysticks preferences do not show HID controllers), and it does not tell a program a controller's vendor and product ID, so every pad is a plain joystick with numbered buttons and no "A, B, X, Y". Plan and license check: `docs/GAME-CONTROLLERS.md`; owner decisions of 16 Nov 2026 (library name `libr5game.so`, branch from `main`, the mockup).

What changed:
- RenkuOS joystick fixes by atomozero (MIT, Haiku files): `244bf43292` (`BJoystick::Open()` frees the data of an earlier open; a controller that is turned off and on no longer adds up) and `823649eb6e` (hid_shared waits for the joystick update thread before freeing its data, and a joystick starts at zero, not with random values). Read from the RenkuOS repository; they match their descriptions.
- `R5_JOYSTICK_GET_INFO` in `<joystick_driver.h>` (an R5 snippet, `B_JOYSTICK_DRIVER_BASE + 82`, additive; the Be opcodes and structures are unchanged): bus, vendor and product ID, version, battery (HID Battery Strength when the report has it), the HID usage of each axis and the product name. usb_hid reads them from the device descriptor and the product string; bluetooth_hid gets them from bluetooth_server (new `R5_BTHID_SET_INFO`), which reads the SDP Device ID record (only a USB-IF vendor ID) and sends the device's name; i2c_hid from its HID descriptor; hyperv/hid answers with nothing known (it shares hid_shared and had to compile).
- `libr5game.so` (new, MIT, both images, `docs/LIBR5.md` "Game Kit", R5Book `game-kit.html`): `BGameController` with the SDL standard layout (`B_CONTROLLER_BUTTON_A` ... `_TOUCHPAD`, `B_CONTROLLER_AXIS_LEFT_X` ... `_RIGHT_TRIGGER`), raw values, `Name()`, `VendorID()`, `ProductID()`, `Connection()`, `Family()`, `BatteryLevel()`, the label choice per model, and `StartWatching()` with `B_GAME_CONTROLLER_ADDED` and `_REMOVED`; `BGameControllerView`, the controller picture drawn in code (four family shapes and one built from what an unknown controller reports; pressed parts fill with the accent color).
- The mapping database: SDL_GameControllerDB `gamecontrollerdb.txt` at commit `22de0d7ef9fe1e6f852a50a9403a7a48f9be30ad`, unmodified, with its `LICENSE` (zlib), in `/boot/system/non-packaged/data/game_controllers` of the regular image; credited in `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`. R5 reads its Windows (DirectInput) entries and sorts the driver's axes by HID usage, which gives DirectInput's numbering.
- `libr5icons.so`: `R5_GLYPH_CROSS` (8), `R5_GLYPH_CIRCLE` (9), `R5_GLYPH_SQUARE` (10), `R5_GLYPH_TRIANGLE` (11) (`docs/ICONS.md`).
- Settings → Devices → Game controllers (`settings_gamecontrollers`, regular image), after the owner-approved mockup (`docs/design/gamecontrollers-mockup/`): a card per controller, the live test with the button-label choice (Xbox or PlayStation labels), the vendor and product ID, and the shapes R5 draws. The page follows plug and unplug messages. Revert and Defaults work on the label choice. The Bluetooth page's "Test buttons…" opens this page; its own test window is gone.
- `gamecontroller_test` (regular image) and `GAMEPAD=1` in `distro/bluetooth/tests/run-qemu-smoke.sh`: a virtual controller with the DualSense's IDs and report order on bluetooth_hid, since QEMU has no game controller.

Mistakes on the way: the first QEMU run with `GAMEPAD=1` started the virtual controller before the Bluetooth tests, and `bt_hid_driver_test` then opened that controller instead of its own and failed; the controller now starts after the tests. The watcher only watched `/dev/joystick`, which does not exist before the first controller after boot, so a page opened before that never saw one come; it watches `/dev` too. The first `hey` moved Login's desktop window instead of the Sign in window.

Tested (QEMU, KVM, SMAP and SMEP on, own image copies, `scripts/build-locked.sh` jam_exit=0 four times):
- `gamecontroller_test`: parser ok; 872 of 872 Windows vendor and product entries of the installed database parse; the DualSense (`054c:0ce6`, "PS5 Controller") and the 8BitDo M30 (`2dc8:5101`, Sega shape) are found; a virtual controller with the DualSense's IDs and report order on bluetooth_hid reads back through `BGameController` as "DualSense test controller", `054c:0ce6`, Bluetooth, PlayStation, with a mapping, 6 axes, 14 buttons, 1 hat; Cross is A, the hat is d-pad down, R2 32703, L2 64, right stick X 32639; the label choice round trip; `B_GAME_CONTROLLER_ADDED` and `_REMOVED`; the four glyphs and the five shapes draw (1440 to 1703 line pixels each).
- The other Bluetooth tests of the smoke script still pass (`bt_server_smoke_test`, `bt_l2cap_abi_test`, `bt_hid_driver_test`, `l2cap_coc_test`, `bt_smp_crypto_test`, `bt_audio_smoke_test`, `bt_rfcomm_test` 0 failed). No panic and no SMAP line in the serial log.
- Settings `--page gamecontrollers` with `GAMEPAD=1`: the screendumps at 140 and 160 s show the page as in the mockup: the card "DualSense Wireless Controller, Bluetooth · PlayStation layout, No battery reported" (it appeared while the page was open), the Test box with "PlayStation (✕○□△)" chosen and "Vendor 054C · Product 0CE6", the PlayStation picture with Cross lit, L2 at 60 % and the left stick's dot lit, and the five shapes. Light mode, font size 12 only.

Not tested: a real controller (QEMU has no game controller and no USB passthrough here; VirtualBox not tried), the 8BitDo M30 and the DualSense, the battery of a real controller, USB vendor and product ID and product string from a real device, the SDP Device ID record of a real Bluetooth controller, the Sega shape's C and Z with the M30, dark mode on screen, ARM64 and RISC-V 64 (not built). The battery in the Bluetooth Deskbar item is not done: a follow-up after #4333 (HFP) is merged.
## 2026-11-17 - Bluetooth step 7c: a headset's microphone as a sound input (off until tested)

Problem: a headset's microphone works only over a SCO or eSCO voice link, and `h2generic` never ran the isochronous USB transfers that carry it (`BT_SCO_NOT_WORKING`; on the MT7922 a standing isochronous transfer once starved the HCI events). There was no SBC decoder for mSBC and no audio input for a headset.

What changed (docs/BLUETOOTH.md, step 7c, "As built"):
- Owner decision (16 Nov 2026): off by default. Only `bt_voice true` in `/boot/home/config/settings/kernel/drivers/h2generic` turns it on; the image ships no such file. With it off, the driver does what it did: no voice node, no extra thread, the event path only tests a flag, the attach still selects interface 1, alternate setting 5, and no isochronous transfer is queued.
- `h2generic` (`h2voice.cpp`, `h2voice.h`, `h2sco.h`, snippets in `h2generic.cpp` and `h2transactions.cpp`): with `bt_voice`, interface 1 rests at alternate setting 0; Synchronous Connection Complete (SCO or eSCO, status 0) starts isochronous transfers on the smallest alternate setting that holds the link (9 bytes per frame for transparent mSBC, 17 for 16-bit CVSD PCM), Disconnection Complete of that handle or closing the radio stops them. The isochronous packets become whole HCI SCO packets, every length checked; `/dev/bluetooth/voice/<n>` (uid 0, one opener, `<R5BluetoothVoice.h>`) reads and writes them. The old Haiku `sco_rx_complete()` stays unused: its buffer pool gives every transfer the same buffer.
- `bluetooth_audio`: an SBC decoder (`sbc_decoder.cpp`, MIT, from A2DP appendix B; SBC and mSBC), `Encoder::InitMSBC()`, the H2 framing of HFP 1.8 appendix A (`msbc.h`), and the input "Bluetooth headset microphone" (16 kHz mono float; CVSD's 8 kHz PCM is doubled). It sends silence back on the link and silence to the program while there is no link. Media's `DefaultManager` does not make it the default input by itself.
- `bluetooth_server/VoiceLink.h` (header only): codec choice after AT+BAC, the HFP 1.8 settings T2, T1, S4, S3, S1, D1, and the bytes of Setup and Accept Synchronous Connection. Not called yet: 7b (#4333) is not on `main`. What joins there is in docs/BLUETOOTH.md.
- Tests: `bt_voice_test` in the regular image and in `run-qemu-smoke.sh`, `scripts/test-voice.sh` (host), `scripts/fuzz-bt.sh sco` (new target, `scripts/bt-sco-fuzz.cpp`).

Limits: nothing ran on a radio. No voice link is opened until the HFP side joins. The isochronous path never ran, so whether the MT7922 keeps its events with a voice link up is still open. One voice link per radio, no packet loss concealment, no speaker path (the headset hears silence). The mSBC CRC is computed over the two reserved header bytes as sent; to be confirmed with a headset. ARM64 and RISC-V 64 were not built or tested.

Tested (17 Nov 2026):
- `scripts/build-locked.sh` (AMD64): jam_exit=0.
- QEMU (KVM, SMAP and SMEP, `run-qemu-smoke.sh` on an own image copy, `LOGIN=1`): every test exit 0, `bt_voice_test: ok` (mSBC round trip 43.8 dB, gain 0.995; SBC 44.1 kHz joint stereo 65.5 dB; the microphone listed as an input and running in media_addon_server with one 16 kHz mono float output; no voice node), `bt_audio_smoke_test: ok`; no SMAP fault, no panic. A second boot of a copy with `bt_voice true` planted: `h2generic: voice enabled (bt_voice)`, the same tests pass, no fault. QEMU has no radio, so neither boot ran a voice link or an isochronous transfer.
- Host (WSL, ASan and UBSan): `scripts/test-voice.sh` ok, `scripts/test-sbc.sh` ok (the encoder change keeps the A2DP results), `scripts/fuzz-bt.sh sco 60` (375600 rounds), `audio 60` and `hci 60`: 0 crashes.

Not tested: anything with a radio (no VirtualBox, no 5625U stick, no headset); ARM64 and RISC-V 64 not built.
## 2026-11-16 - Bluetooth step 7b: the headset's battery over HFP, its buttons and volume in the log

Problem: a Classic headset like the Sony WH-1000XM4 sends its battery level only over HFP, so My devices showed no battery for it. Its call buttons and volume reached nothing.

What changed:
- `bluetooth_server` is the HFP Audio Gateway (`HFPAgent.cpp`, `HFPGateway.cpp`, R5's own MIT code from HFP 1.8 and Apple's accessory guidelines). For a paired, encrypted device whose SDP record has a Hands-Free service, it opens that RFCOMM channel 5 s after the link (after A2DP and HID) and answers the service level connection: BRSF, CIND, CMER, CHLD, BIND/BIEV (battery as HF indicator 2) and the Apple battery (XAPL, IPHONEACCEV). Buttons (answer, hang up, redial, voice, dial, headset) and volume (VGS, VGM) go to the syslog; there is no call, so the call buttons get ERROR.
- `BT_MSG_R5_GET_PAIRED` "battery" carries the HFP battery of a connected headset, so My devices shows it. The Deskbar menu has a line per connected device with a battery, with the `R5_LEVEL_BATTERY` glyph (LE devices with the Battery Service too).
- Tests: the AT commands in `bt_rfcomm_test` (alone, and as a headset script over two RFCOMM links); fuzz target `scripts/fuzz-bt.sh hfp`.
- Fix from 7a: the RFCOMM files were also in the server's `DoCatalogs` list (a sed that matched twice); removed.
- After two independent reviews of this step:
  - Quitting no longer hangs on a headset that does not answer (it could take over a minute). `RFCOMMLink` takes a cancel flag, HFP stops before the radios go, and a `DeviceReady()` after `Stop()` adds nothing.
  - One failed attempt no longer means no battery until the next reconnect: a session without an SLC tries again twice, 10 s apart, while the device still has its link, and a reconnect during an attempt asks for one more.
  - Deskbar no longer shows an old battery when bluetooth_server is gone.
  - The AG no longer advertises extended error codes it never sends (features `0x0400`). A bare `AT` gets `OK`. An Apple battery report with more than 3 pairs is taken.
  - `bt_rfcomm_test` now drives `HFPGateway` itself (it copied its loop before).
  - R5Book (`bluetooth-kit.html`) and `docs/LIBR5.md` say where the battery value comes from.

Limits: no audio and no microphone (7c). No Audio Gateway SDP record and no RFCOMM server: R5 always starts HFP; a headset that wants to start it itself, or that checks the AG record first, may not talk. Volume is logged, not tied to the Media volume. Not tried with a headset.

Tested: `scripts/build-locked.sh` exit 0 (x86_64). QEMU (KVM, SMAP and SMEP, Login, `DESKBAR=1`) on an own image copy: `bt_rfcomm_test` 0 failed, with the headset script over two links (SLC, battery 80, a button answered ERROR, 9 commands seen by the gateway loop); all other Bluetooth tests exit 0; the Deskbar item attaches with the new paired-device poll; no SMAP fault, panic or crash. After the review fixes, again (build exit 0, QEMU with SMAP, Login and Deskbar): `HFPGateway` itself over ports: SLC and battery 80, one session per device, a retry after a failed connect, no connect without a link, giving up after the retries, `Stop()` during the 30 s open wait took 0 ms; `bt_rfcomm_test` 0 failed; `fuzz-bt.sh hfp` 60 s: 24.0 million lines, 0 crashes. The battery menu line is not drawn in QEMU (no device). Host: the HFP and RFCOMM parts of `bt_rfcomm_test` with ASan and UBSan, 0 failures. `fuzz-bt.sh hfp` 60 s: 27.3 million lines, 0 crashes; `fuzz-bt.sh rfcomm` 60 s: 2.17 million rounds, 0 crashes. ARM64 and RISC-V 64 not built or tested.

## 2026-11-16 - Graphics (M13 step 2): the compositor reads Skia's window images on the GPU, and the pipeline cache on disk

Problem: with `gpu_draw true`, every Skia run stopped the CPU until the GPU was done (`SyncToCpu::kYes`), read the window image back into memory (`asyncRescaleAndReadPixels()`) and copied it with `memcpy` into a second canvas (`WindowTarget::Deliver()`, the `WindowBuffer`), which the compositor then read as a raw buffer. Step 2 of `docs/M13-PLAN.md`, done before step 1 (owner, 16 Nov 2026), together with step 1's disk pipeline cache.

What changed:
- The compositor has two inputs. A window that Skia draws is sampled from its image: `compose.comp` (`texelFetch`, so the bytes are the same as from a buffer) and `effects.comp` (glass with `texelFetch`, the window animation through a `VkSampler` with `VK_FILTER_LINEAR`). Painter windows (Safe mode, `gpu_draw` off) keep the buffer path.
- The image (`VK_FORMAT_B8G8R8A8_UNORM`) is made and freed by app_server (`SkiaGpu::NewImage()`, `SkiaImage`); Graphite draws into it through `SkSurfaces::WrapBackendTexture()`. Skia windows get a `WindowBuffer` without memory: it keeps the size, the budget count and the eviction; an evicted window lets go of its image. After a resize the new buffer shows the old image until the new one is drawn.
- `SkiaGpu::RunWork()` submits with `SyncToCpu::kNo`; under the one queue lock an empty batch right after Graphite's submit signals a `VkSemaphore` (and a fence). The compose waits for the semaphores on the GPU and ends with a barrier so Skia's next run waits for the frame's reads. Every run leaves its images in `SHADER_READ_ONLY_OPTIMAL` (`Context::setMutableState()`). One run is on the GPU at a time: a run waits for the fence of the run before it, before its snap.
- Read-back stays for `compose compare` (a copy of each image in the frame's command buffer), offscreen bitmaps and `r5-draw-compare`. Screenshots read the composed screen, as before.
- Pipeline cache (separate commit): `ContextOptions::fPersistentPipelineStorage` in `/boot/system/cache/app_server/skia-pipelines` (app_server is uid 0, so not `~/config/cache`). The header has a key of the Skia version, device, `driverVersion` and `pipelineCacheUUID` (new with every Mesa build), the size and a checksum; a broken or foreign file is ignored. Written at most every 10 s and when the context goes, through a renamed new file.
- Unchanged: the M11 eviction and window memory limits, the direct-window pause and resume, the switch to the CPU mode after a failure, shadow, glass and animations, the GFX9 ring contract, the R5 GPU interface, `gpu_draw` opt-in.

Mistake on the way: the first build had no wait at all between runs. On Lavapipe the draw thread then sent 143-177 runs per 10 s instead of about 60, the composes waited behind them on the GPU, and the drag frame was 205 ms. The fence of the run before (commit "one Skia run on the GPU at a time") brought the runs back to 53-61 per 10 s.

Tested (QEMU, KVM, 8 virtual CPUs, 2 GB, Lavapipe, 1280x800, `gpu_draw`, `gpu_debug`, `gpu_compositor_lavapipe` true, `scripts/qemu-m13-measure.py` on own image copies, one after the other on the same host): `scripts/build-locked.sh` jam_exit=0.
- Before (`origin/main` with step 0, run `before2`): warm-up 10.8 s; drag frame 210.9 ms (p95 317.9, 94 frames), input 431.8 ms, draw 308.1 ms; scroll frame 210.8 ms (p95 349.9, 82 frames), draw 436.6 ms; resize no frames, input 440.3 ms, draw 13340.9 ms. (A first before run turned the compositor off with `fence timeout` during the warm-up; step 0's own run on another day gave drag 138.4, scroll 114.9, resize 112.8 ms, with another QEMU beside it, so the host differs between days.)
- After (this change, run `cold`): warm-up 10.9 s; drag frame 184.5 ms (p95 269.9, 164 frames), input 365.4 ms, draw 51.1 ms; scroll frame 192.8 ms (p95 258.8, 107 frames), draw 157.1 ms; resize frame 232.6 ms (14 frames), input 708.4 ms (p95 6881), draw 197.5 ms. The `compose` column now includes the GPU time of the Skia run the frame waits for, so it is not comparable with before; the frame and draw columns are.
- `compose compare ok` 8 times, no MISMATCH, also with shadow, glass and animations off (`r5-effects-test`) while a window drew every 16 ms, so the compare frames read the image copies. `r5-draw-compare` (classic look): `459/490 ok`, the same FAILs as the last recorded run, including the three `gpu failed`. No `gpu draw off`, no `compositor off`.
- Pipeline cache: the first boot wrote the file (`pipeline cache none`, then `stored`), a second boot of the same image loaded it (`pipeline cache loaded`). On Lavapipe the file holds only the Vulkan header (312 bytes): Lavapipe stores no pipeline data. The shorter warm-up of that second boot (7.7 s against 10.9 s) is not from this cache; Mesa's own shader cache in `/boot/home/config/cache/mesa_shader_cache` was also kept. The second boot's scenario did not start (`m13-measure did not start`, not looked into), so it has no frame numbers.

Not tested: RADV and the 5625U (QEMU has no RADV). The proof on RADV, the warm-up with a real pipeline cache, and #4324 go on the first M13 stick (step 3). ARM64 and RISC-V 64 not built.
## 2026-11-16 - Bluetooth step 7a: RFCOMM, the serial link headsets use for HFP

Problem: a headset like the Sony WH-1000XM4 sends its battery level only over HFP, and HFP runs over RFCOMM, a serial multiplexer on L2CAP PSM 3. Haiku's stack never had RFCOMM.

What changed:
- `bluetooth_server`: RFCOMM 1.2 in user space, R5's own MIT code from RFCOMM 1.2 and ETSI TS 07.10 (`RFCOMMMux.cpp`, `RFCOMMLink.cpp`). R5 connects as initiator: SABM on DLCI 0, PN asking for credit-based flow control (N1 127, 7 credits), SABM on the DLC, MSC both ways. The control channel answers PN, MSC, Test, FCon/FCoff, RPN, RLS, and NSC for unknown commands. Every wait has a timeout (20 s). Credits are only given for room in the 2048-byte receive buffer.
- `RFCOMMLink` is the internal API step 7b uses: connect to a channel, send, read lines, close.
- The Hands-Free channel comes from the device's SDP record (`R5FindRFCOMMChannel()`); SDP logs `hands-free service on RFCOMM channel <n>`, without the address.
- New test `bt_rfcomm_test` in the regular image and in `run-qemu-smoke.sh`; new fuzz target `scripts/fuzz-bt.sh rfcomm`.

Mistake on the way: the first host run of the test showed that a DM during PN (the other side has no such channel) was not seen as a refusal; the link would have waited for the timeout. Fixed before the first build. The first QEMU run had one failure: after a clean close, the link's reader saw its own transport shut down and reported "remote closed" instead of no error. The reader now stops without that when `Close()` ended the transport.

Limits: no profile uses RFCOMM yet (that is 7b), so a person sees nothing new. Not tried with a headset; the L2CAP connect follows the kernel's own timeout. No RFCOMM server and no SDP record of R5's own. One session per device.

Tested: `scripts/build-locked.sh` exit 0 (x86_64). QEMU (KVM, SMAP and SMEP, Login) on an own image copy with `run-qemu-smoke.sh`: `bt_rfcomm_test` 0 failed (frames, PN/MSC, SDP channel, two muxes back to back, two links over ports with 4000 bytes through 7-credit windows and a clean close, `Connect()` without a radio fails at once with "Network is unreachable"); all other Bluetooth tests exit 0; no SMAP fault or panic in the serial log. `scripts/fuzz-bt.sh rfcomm` 60 s: 1.79 million rounds (1.39 million with an open DLC), 0 crashes. Host: the framing, mux and SDP parts of `bt_rfcomm_test` with ASan and UBSan, 0 failures.

Not tested: a real headset (QEMU has no radio; 7b comes with a stick boot on the 5625U with the WH-1000XM4). ARM64 and RISC-V 64 not built or tested.

## 2026-11-16 - Bluetooth: the review's open points, battery, Use for sound, Test buttons

Problem: the stack review (#4322) left points open, and the device panel of the Bluetooth page had no battery, no way to send sound to a headset, and no way to try a controller.

What changed:
- Kernel: `R5ConnectionByType()` added at the end of the btCoreData module (the header is now in `distro`): LE `connect()` and fixed-channel `sendto()` take the LE link of a dual-mode device, not whichever link comes first. A connection leaves the list before its L2CAP endpoints are told, and LE `connect()` checks after binding that its connection is still listed, so a link that drops during `connect()` no longer leaves a freed pointer behind. `_SendFixed()` uses only the handle read under the list lock.
- bluetooth_server: the resolving list is rewritten with the scan paused (the controller refuses it while scanning), and a refused list command keeps the list marked for the next connect. Removed records are freed, and a device that is not paired keeps no record after its link (every unknown device that connected stayed in the list and the saved file). A full HID session table reuses an idle session (its old report descriptor freed) instead of refusing new devices. SDP runs on its own thread after authentication, on a record of its own; when it ends it stores the records under the devices lock and tells the profiles, or Encryption Change does when SDP was first.
- Battery: GATT discovery also finds the Battery Service and reads Battery Level once, then follows its notifications. `BT_MSG_R5_GET_PAIRED` adds int32 "battery".
- The page: a Battery line for a connected device that reports it; "Use for sound" for a headset (writes bluetooth_audio's choice for this person and sets "Bluetooth audio" as the Media output; off clears it and sets the first other output); "Test buttons…" for a game controller: a window with its buttons, sticks and D-pad, live through BJoystick.

Not done: resolving private addresses in the host. The MT7922 has LL Privacy (bit 9 in the LE event mask 0x1a5f of stick 5), so the controller does it; a radio without it still cannot reconnect a device with a changing address. Classic devices report no battery (that needs HFP or the Sony's own commands).

Tested: built for x86_64 (exit 0). QEMU with SMAP and Login: all Bluetooth tests ok (admin port, standard user refused, L2CAP, HID, CoC, SMP, audio), no panic; the Bluetooth page draws without a page scroll bar. QEMU has no radio: battery, Use for sound, Test buttons, the dual-mode and race fixes and SDP on its own thread are not tried with a device. Not on a stick.

## 2026-11-16 - Graphics (M13 step 0): one script for frame time, input latency and warm-up

Problem: M13 is the speed milestone, and step 0 of `docs/M13-PLAN.md` asks for one measurement before any tuning: frame time while dragging, scrolling and resizing, input latency, and warm-up, read from the syslog. The syslog had the compose and draw medians and the warm-up, but no frame interval and no input latency.

What changed:
- app_server (compositor, `gpu_debug true`) logs two more lines every 10 s, only when something moved: `frame interval median <us> p95 <us> frames <n>` (time between two frames on the screen, counted when they are less than 400 ms apart) and `input latency median <us> p95 <us> moves <n>` (from a mouse move, noted in `AccelerantHWInterface::MoveCursorTo`, to the frame that shows the damage that followed it within 400 ms). Logging only; nothing is drawn differently.
- `distro/graphics/boot/m13-measure`: waits for the drawing warm-up, places a Tracker and a Terminal window, then three motions of 30 s (drag, scroll, resize), by hand or driven from QEMU. It prints per motion the worst 10 s window of frame interval, input latency, compose median and draw median, plus warm-up and refresh period, and checks the targets (frame at most 16.7 ms; on Lavapipe compose at most 8 ms). `m13-measure numbers <dir>` does only the reading, also on Linux for stick logs; checked on M12 stick 2 boot 3 (compose 6.2 ms and warm-up 10.2 s, as in that boot's report).
- `scripts/qemu-m13-measure.py`: the QEMU run on an own image copy (never the shared one): plants the settings, the script and a UserBootscript with bfs_shell, signs in, drives the mouse over QMP following the steps on the serial port, and copies the results out.
- `docs/M13-PLAN.md` follows the owner's decisions of 16 Nov 2026: Skia is not on by default yet; that is the last step of M13 (step 5); step 6b (`BDirectWindow`, preferably also on RADV) moved into M13 or later; the first M13 stick proves #4324; the boot 1 `insert failed` was the page-table pool, not window memory.

Mistakes on the way: a bfs_shell `cat` in the session that planted the files kept the volume busy, the unmount failed and nothing was written (now read back in a session of its own, and the run stops when a file is missing). The first measured run used another session's app_server, because that session jammed the shared tree between my jam and my copy; the image is now copied while the build lock is still held (`--image`). With a 100 ms frame gap no frame was counted at all on this slow QEMU; the gap is 400 ms now. One run was lost when WSL restarted.

Tested: `scripts/build-locked.sh` jam_exit=0. One QEMU run (KVM, 6 virtual CPUs, 2 GB, Lavapipe, 1280x800, `gpu_draw`, `gpu_debug`, `gpu_compositor_lavapipe` true), with another session's QEMU running beside it: warm-up 10.5 s; drag frame 138 ms (p95 219), input 273 ms (p95 411), compose 138 ms, draw 161 ms; scroll frame 115 ms (p95 235), compose 105 ms, draw 214 ms; resize frame 113 ms (p95 319), input 223 ms (p95 302), compose 75 ms, draw 3.9 s. No target met. These numbers are far slower than earlier QEMU runs (draw median 9-10 ms on 12 cores), so they show that the script works, not a baseline; step 1 needs a run with the host otherwise idle.

Not tested: RADV and the 5625U (no stick). `m13-measure` is not in the `mesa_radv` package yet (with the next repack, for the first M13 stick). Scroll has no input latency, because the wheel moves no cursor. ARM64 and RISC-V 64 not built.

## 2026-11-16 - Admin requests: the sender is the one the kernel names (libr5admin.so)

Problem: Login (accounts, unlock grant, clock, time zone, driver blocking and driver settings) and bluetooth_server (the radio switch, bluetooth_audio's requests) decided by `BMessage::ReturnAddress().Team()`. That is the reply messenger the sender chose: any program, also a standard account's, could name Login's own team or another uid 0 team there and act as an administrator. Login's `sender_is_admin()` even took a message whose reply address was Login itself as local. Found by the stack review of #4322 (bluetooth_server) and then in Login's AccountAdmin.cpp; seen in the code, not exploited on R5.

What changed:
- New `libr5admin.so` (`distro/admin`, `<R5Admin.h>`, MIT, both images). A service reads admin requests from its own port; the kernel gives the uid, group and team of each port message (`get_port_message_info_etc()`). `r5_admin_send()` asks the service for that port, checks the port belongs to the service's team, sends, and waits with a timeout.
- Login: an admin port; account changes, unlock, relock, clock, time zone and driver requests only there. The normal messenger answers only the query. Grants are for the team the kernel names.
- Clients: libr5ui's administrator lock (Settings and every page in it, Time, Device Manager, Media and the other preferences), Users, libr5bt (Bluetooth switch), the Bluetooth Deskbar item, bluetooth_audio.
- bluetooth_server: `BT_MSG_R5_SET_RADIO` and `BT_MSG_R5_AUDIO_*` only on its admin port (administrator or grant; uid 0 for audio).
- Docs: `docs/LIBR5.md` ("Admin requests"), AGENTS.md (libr5admin beside libr5ui, libr5icons, libr5bt and libr5wifi: look there first), R5Book `admin-kit.html`.
- Smoke test: sets the switch through the admin port and checks the normal messenger refuses it; checks Login refuses a change on its normal messenger and answers on its admin port (`LOGIN=1` skips the first-boot prompt so Login runs). The job syncs every 5 s and writes `ps -a`, so a hang leaves a trace.

Mistakes on the way: the first QEMU runs hung in the new Login check. Not the admin calls: on a fresh image FirstBootPrompt runs instead of Login, and a BMessenger for the pre-registered Login waits until Login starts. The test now only talks to Login when its team runs.

Limits: Deskbar's Lock and Log out messages to Login are not admin requests and stay on the normal messenger. The sign-in itself (kAttemptLogin) is unchanged.

Tested: built for x86_64 (exit 0). QEMU with SMAP, first boot: all Bluetooth tests ok, Login check skipped. QEMU with SMAP and Login running (sign-in window shown): `admin port ok`, all Bluetooth tests ok, no panic. Not tested: unlocking in Settings by hand with a standard account, Users & Accounts changes, the 5625U.

## 2026-11-16 - Graphics (M12): VRAM kept for page tables, so Skia drawing stays on with a full VRAM

Problem: on the 5625U, M12 stick 2 (`generated/boot-5625u-51`), boot 1 (Skia on RADV) turned the GPU drawing off after about 3.5 minutes (`app_server: gpu draw off: insert failed`, while WebPositive opened). Boot 3 (Lavapipe) passed. The kernel log shows the cause: `refuse BO_CREATE vram full` at 188 s, then at 213 s `page table pool full` and three refused `VA_MAP`s (`pte status 0x80000000`, `B_NO_MEMORY`) for GTT buffers of 21 MB, 4 MB and 2 MB. Stick 1 of the same day (`m12-stick-measure-2`, boot 1) has the same lines. The VRAM to GTT fallback of `libdrm-2.4.124-3` covers buffers, not page-table pages: those are taken from the same VRAM pool (`vm_page_alloc()` in `gfx9_k12.cpp`), so with the pool used up by buffers no new table page could be made. Earlier this day I read stick 1's boot 1 as a VRAM fallback problem only; that was incomplete.

What changed:
- `R5_VM_RESERVED_VRAM` (8 MiB, Linux `AMDGPU_VM_RESERVED_VRAM`, v6.18 `amdgpu_vm.h:149`, "How much VRAM be reserved for page tables") in `r5_vm.h`, with `r5_vram_keeps_tables()`. `r5_gfx9_alloc_user_vram()` refuses a new buffer from the unused end of the pool when it would leave less than that; the R5 DRM library then places it in GTT, as for a full VRAM. Buffers that reuse freed VRAM are not affected.
- A file's address space holds up to 1024 table pages instead of 256 (the shared tree's size, `sVm`). Over all clients the stick asked for about 254 table pages (248 leaf tables plus 6 directory pages, counted from the `va map` lines), close to 256, so both limits are raised together. Only pages in use take VRAM.
- `page table pool full` now prints `used <n> of <capacity>`, so the next stick shows which limit is hit, if any.
- Host check in `scripts/test-r5-gpu.cpp` for `r5_vram_keeps_tables()`.

Limits: the code runs only on a GC 9.3 GPU, so QEMU does not run it. Not tested on the 5625U yet. GET_INFO still reports the full VRAM size (Linux subtracts the 8 MiB in `AMDGPU_INFO_VRAM_GTT`); RADV may plan for 8 MiB more VRAM than it gets, and that is the case the GTT fallback handles.

Tested: host check (`page table reserve`) passes; jam AMD64 (see the PR). `test-r5-gpu` still stops at its older `info lock` check, as before this change.

## 2026-11-16 - Graphics (M12): the Deskbar leaf, Skia's destination read removed, one queue lock

Problem: with Skia drawing on Lavapipe (`gpu_draw true`) the Deskbar's R5 leaf was missing or showed other pixels (QEMU 1 boot in 8; the 5625U stick boot 3 also lost labels and icons). The first brief tied it to window buffers that start transparent; one boot per condition was not enough for that, and it is not the cause.

Cause, measured in QEMU (12 cores, Lavapipe; details and screenshots in `generated/m12-leaf/README.md`): step 5c drew most icons, labels and fills with a direct R5 blender (`kR5BlenderSkSL`, `_BlenderPaint()`, `_SpecialPaint()`), which lets Graphite read the destination itself. On Vulkan Graphite reads it as an input attachment (`VulkanCaps::getDstReadStrategy()` = `kReadFromInput`). On Lavapipe that read did not always see the drawing before it when a run held many draws. With a 300 ms delay in every Skia run (test build) the leaf was lost in 3 of 3 boots; the leaf texture read back correct on the GPU each time, the copies on a Deskbar resize were right, and readbacks of different windows never shared memory. With the same leaf drawn through the copy of the destination (`_Composite`), the leaf was there in every frame, also with the delay. Mistake on the way: making a resize wait for the run in flight did not help and was taken out.

What changed:
- Option B (owner's choice: one path on Lavapipe and RADV): the direct blender is removed (`_BlenderPaint()`, `_SpecialPaint()`, `blender_effect()`, `coverage_effect()`, `kR5BlenderSkSL`, `kCoverageSkSL`). Its 8 call sites (bitmaps, text, fills, `blend_line32`, the linear-edge coverage) use the copy of the destination and the R5 shader (`kR5BlendSkSL`) again. `_FillSolid()`, `_DirectColor()` and the `kSrc` paths (vertical gradient fill, unscaled `B_OP_COPY` bitmap) stay. The draw profile line has no `blender` count any more.
- Text in the scratch image is drawn in its own colour and the R5 shader reads the coverage from the alpha, so Skia keeps picking the text contrast curve of that colour, as the direct text blender did (white scratch text would have picked the curve for light text). Shapes are drawn white, so for them alpha and red are the same.
- One lock for the `VkQueue`: Skia's runs moved to their own draw thread on this branch (`9d58e7bca4`), so Graphite and the compose thread both used the queue without a shared lock. Graphite's `vkQueueSubmit`, `vkQueueWaitIdle`, `vkDeviceWaitIdle` and `vkQueueBindSparse` are wrapped where `SkiaGpu`'s `get_proc` hands them out; the compositor's submit and its `vkDeviceWaitIdle` take the same lock (`SkiaGpu::LockQueue()`).
- The temporary `skia trace` lines of the buffer investigation are removed. `mesa_radv-25.3.6-9` repacked with this branch's `check` (`pack-radv.py --tools-only`; the packed `check` is byte-identical).

Tested (QEMU, KVM, 12 cores, Lavapipe, `gpu_draw`, `gpu_debug`, `gpu_selftest`, `gpu_compositor_lavapipe` true, a screenshot every 10 s after Sign in):
- Leaf present in every frame in 3 boots of this change (n1, n2, final); a fourth (n3) stayed at Sign in because the key came early while a build ran beside it, not a drawing fault.
- `r5-draw-compare` (classic look): `459/490 ok`; the last recorded run was `458/490`. The FAILs are the known groups (aliased text, 72-point subpixel text on clear, rotated, scaled and sheared bitmaps, pattern edges, two 3-pixel strokes, clip-region inner diff 1), plus three `gpu failed` (`gradient-linear-roundrect`, `transform-rotate30-bitmap/opaque`, `clip-picture`): `Finish()` did not complete in time while the desktop session ran beside the compare. Not looked into further.
- Cost on Lavapipe: the desktop's draw median after Sign in was 8.9-10.0 ms against 7.6-9.4 ms before (3 boots each, few samples). In `r5-draw-compare --time` (cut off at the end of the boot) fills and strokes take about 0.25-2.5 ms on the GPU path, the `B_OP_ERASE`, `B_OP_INVERT`, `B_OP_ADD`, `B_OP_SUBTRACT` and `B_OP_BLEND` cases 7-30 ms; there is no run of the old build for the same table.

Not tested: RADV and the 5625U (no stick); whether RADV had the same input-attachment fault is not known. The new text colour in the scratch image is checked by the compare set only in the classic look; the new look was not looked at on a sheet. ARM64 and RISC-V 64 not built.

## 2026-11-16 - Bluetooth: review of the whole stack (kernel, server, library, audio)

Problem: four independent read-only reviews of the Bluetooth stack after #4321 (kernel L2CAP/HCI/drivers, bluetooth_server, libr5bt and the page, bluetooth_audio). The stick 5 headset (Sony WH-1000XM4) paired, but its LED kept blinking and no sound came.

Why the headset failed (from the stick 5 syslog and the code): `rd->handle` was never cleared when a link ended, and the controller gives the next link the same number. After the 8BitDo the headset got the 8BitDo's record for Authentication Complete, SDP and Encryption Change: SDP went to the 8BitDo's address ("service records not read"), the 8BitDo's cached HID record was replayed ("report descriptor, 86 bytes"), and the headset never showed as encrypted, so bluetooth_audio refused it. Nothing opened AVDTP either without a `bt_audio use` choice, so the headset dropped the link and stayed in pairing mode.

What changed:
- bluetooth_server: a record's handle starts and ends at "none" (0xffff) and only a connected record matches a handle; an incoming connection no longer adds a known device a second time; SDP replies are checked against what arrived (a remote continuation length up to 255 overflowed a 17-byte stack buffer in a uid 0 process; the attribute length read past the heap buffer); a new SDP answer replaces the device's old records; testing commands (OGF 0x06, including Simple Pairing Debug Mode) are refused from clients; with the switch off LE does not scan, connect or advertise through raw commands; a refused raw command no longer unregisters the radio; a Debug Combination Key is not stored; an LE pairing connect ends after 30 s, and Pair on a second device gives the first its result; a new LE pairing replaces an older bond of the same identity address.
- Kernel: an L2CAP channel whose link is lost (and every other path that closes it) leaves the channel table, so a remote Disconnection or Configuration Request can no longer reach a closed channel and answer on a NULL connection (kernel panic); an LE bind (fixed channel, LE PSM) is released on close; an ACL frame the driver refuses is freed; Disconnection Complete is checked for size and status; a failed header prepend no longer dereferences NULL; LE PSMs 0x01 to 0x7F need uid 0; a Disconnection Response needs both CIDs to match.
- bluetooth_audio: without a `bt_audio` choice it connects to a paired Audio/Video device (connected one first); one log line when it listens; a failed Discover ends the session; the media header and the clock count the frames really sent.
- libr5bt: `BluetoothView` is 32 bytes at its tail again (`_reserved[2]`; #4321 made it 8 bytes bigger); "Pairing…" always ends (early returns, a refused request, a stopped server); a refused radio change sets the check box back; the failure note clears.
- gamepad: axes start where they rest, hats (the D-pad) are shown, it stops when the controller goes away.

Open (not fixed here): the sender checks of BT_MSG_R5_SET_RADIO and the audio messages trust the reply address a program chooses (needs the sender's identity from the kernel or Login, an owner decision); raw HCI commands from any local program (Haiku's design) are only narrowed; no host-side RPA resolution without LL Privacy; the resolving list is written while scanning; unpaired remote records and Classic HID sessions are never freed; SDP still runs on the event thread; LE lookups ignore the link type for dual-mode devices; the connection pointer in LE connect() has no reference; bluetooth_audio needs "Bluetooth audio" as the Media output to run at all.

Tested: built for x86_64 (exit 0); QEMU with SMAP: server smoke, L2CAP ABI, HID driver, CoC, SMP crypto and audio smoke ok, the audio node listens on PSM 0x19 and 0x17, no panic. Not on a stick: the headset fix is unproven until a boot on the 5625U.

## 2026-11-16 - Bluetooth: My devices with a device panel, the switch on the last line

Problem: the Bluetooth page only showed what a scan found. A paired mouse or controller was not listed unless it was found again, there was no way to see whether it was connected, and Forget sat beside Pair in the scan list. The radio card and the switch box stood above the devices, though they are rarely used.

What changed (owner's mockup, `generated/mockups/bluetooth-page.html`):
- `bluetooth_server`: `BT_MSG_R5_GET_PAIRED` lists the paired devices of every radio (Classic with a link key, and LE bonds) with name, class, LE, HID and connected; no keys. `BT_MSG_R5_DISCONNECT` ends a link and keeps the keys.
- libr5bt (additive): `BluetoothPairedDevice`, `BluetoothState::UnarchivePaired()`, `kMsgBluetoothDisconnect`. The controller reads the paired list on every 3-second update, and at once after Pair and Forget. `BluetoothState` keeps its size; the controller and view use reserved room.
- The page: My devices (a list with Connected or Not connected, and a `BCard` panel with kind, status, Classic or Low Energy, address, Disconnect and Forget); Devices nearby without the paired devices, down to the last line; that line without a box: "Bluetooth on", the radio or a note. While Bluetooth is off both lists are faint. The summary card with the radio count is gone.

Limits: no battery level (not read yet), no "Use for sound" or "Test buttons" in the panel yet. A disconnected LE mouse comes back when it is moved, by design (the accept list).

Tested: built for x86_64; QEMU with SMAP, all Bluetooth tests ok, no panic; the page draws My devices, Devices nearby and the "Bluetooth on" line (no radio in QEMU, so the lists stay empty). Not on a stick.

## 2026-11-16 - Bluetooth: Forget a paired device, see a controller's buttons, Pair on a paired device ends well

Problem: stick 5 on the 5625U: the 8BitDo M30 and the Designer Mouse paired and published their devices (`joystick/bluetooth/0`, `input/mouse/bluetooth/0`), and no panic came. Three things were left. Haiku's Joysticks preferences said "The file '0' used by 'bluetooth/0' cannot be found" and Probe found nothing: they look for a gameport description file and never show a HID controller (USB or Bluetooth), so they cannot tell whether the M30 works. Pair on a device that already had a key said "did not work", because only Simple Pairing Complete ended a pairing well and a stored key does not send one. And there was no way to unpair.

What changed:
- `gamepad` (in `/bin`, regular image): a monitor like a MIDI monitor. It lists the controllers, opens the first through `BJoystick` as a game does, and prints each button and axis change until Ctrl+C (or for the seconds given).
- `bluetooth_server`: Authentication Complete with a stored key ends a pairing started on the page as "Paired with …".
- Forget, beside Pair on the Bluetooth page: `kMsgBluetoothForget` (libr5bt, additive) and `BT_MSG_R5_FORGET` in `bluetooth_server` remove the device's Classic link key or LE keys (le_paired_devices, accept list) and end its link; the status line says "… is forgotten. Pair it again to use it." or "… was not paired.". Like Pair, it needs no administrator lock. It works on a device in the scan list; a list of paired devices is not on the page yet.

Tested: built for x86_64; QEMU with SMAP, all Bluetooth tests ok, no panic. Not on a stick (owner: no sticks for now). Open: the Sony headset paired on stick 5 but gave no audio, to be looked at separately.

## 2026-11-16 - Bluetooth: no kernel panic when a BLE mouse is used after pairing

Problem: stick 4 on the 5625U: the 8BitDo M30 and the Designer Mouse paired ("Paired with Designer Mouse" on the page), the mouse moved, and a few seconds later the kernel panicked: `PANIC: expected to be contiguous` in h2generic `nb_get_whole_buffer()` from `submit_tx_acl()`, `PostACL()` and the L2CAP send thread. The small LE signalling answers (here the Connection Parameter Update Response a mouse asks for after it connected) were built with 2 to 10 bytes of header room, so the L2CAP and ACL headers went into separate pieces, and the USB transport panics on a buffer in pieces. The syslog of that boot was lost with the panic; the backtrace came from a photo of the debugger.

What changed: the LE signalling answers get 128 bytes of header room, as the Classic commands; `PostACL()` copies any frame in pieces into one buffer before it goes to the transport, so no path can panic there again.

Tested: built for x86_64; QEMU with SMAP, all Bluetooth tests ok (also `bt_audio_smoke_test`), no panic. Not on a stick yet. Open from the same boot: the M30 paired but gave no input in Joysticks; its log was lost with the panic.

## 2026-11-16 - Bluetooth audio: review of #4317 (reconnect, SDP, encrypted links, SBC endpoint, 44.1 kHz only)

Problem: an outside read-only review of #4317 found these; each was checked against the code here first:
- **Reconnect never worked.** The L2CAP socket only uses a link that is already up (`btCoreData` has no Create Connection), so reaching the chosen headset always failed with `ENETUNREACH`.
- **SDP never answered.** `SDPServer` read requests and never replied, so a headset that looks first hung until its timeout.
- **Address alone was trusted.** An incoming AVDTP channel was accepted on its address, without checking that the link was encrypted.
- **AVRCP thread could hang.** It read without a timeout, and `shutdown()` does not wake an L2CAP `recv()`. `_EndSession()` also let go of its lock while the session still looked open.
- **LE scans kept running** while audio streamed.
- **Node values were not thread-safe**: volume and latency were written from A2DPSource's threads without atomics.
- **`Start()` did not clean up** after a failure.
- **Only the first sink endpoint was asked** for SBC. Headsets often list AAC, aptX or LDAC there.
- **A smaller MTU ended the stream** (`EMSGSIZE`).
- **AVRCP GetCapabilities with Events was refused.**
- **A headset could choose 48 kHz**, because R5 offered every rate. The 44.1 kHz audio then played 9 % too fast, with gaps.
- **Clock drift** made the ring jump ahead by up to 80 ms, which is audible.
- **Control sends could block** the node's thread on a full AVCTP queue.

What changed:
- `bluetooth_server` (SPDX snippets):
  - `BT_MSG_R5_AUDIO_CONNECT` (uid 0): Create Connection for a paired headset, Classic only, with no pairing window. The stored key authenticates it and encryption follows as for every link.
  - `BT_MSG_R5_AUDIO_PAIRED` also answers connected and encrypted.
  - `SDPRecords.h` (MIT, new): fixed records for A2DP Audio Source (AVDTP 1.3, PSM `0x19`), AVRCP Controller (category 2) and AVRCP Target. ServiceSearch, ServiceAttribute and ServiceSearchAttribute are answered, with continuation; anything else gets an empty list or an error. `SDPServer` answers every request.
  - `LEManager::AudioChanged()` pauses and resumes the LE scan with the stream.
- `bluetooth_audio`, all MIT:
  - The link is brought up through the server and R5 waits up to 15 s for encryption.
  - A connection is accepted only from a paired device on an encrypted link, waiting up to 5 s for encryption.
  - Every free sink endpoint is asked in turn.
  - Only 44.1 kHz is offered; a Set Configuration at another rate gets `0xC4`.
  - The AVRCP thread reads with a 200 ms timeout and is joined by the thread that started it.
  - `Start()` cleans up after a failure; without AVDTP it fails, without AVCTP it only logs.
  - On `EMSGSIZE` the next packets carry fewer frames.
  - Drift costs one sample per packet; a jump happens only after a stall over six times the target.
  - AVRCP Events gets an empty list, and an unknown capability gets "invalid parameter".
  - Control sends use `MSG_DONTWAIT`, and the node's volume and latency are atomic.
- New fuzz target `sdp` in `scripts/fuzz-bt.sh`.

Not changed: the encoder's speed (finding 3.2). It does about 2 million operations per second, less than 0.1 % of one core, so the checked encoder stays as it is.

Limits: still no headset tried. The reconnect, the SDP records with a real headset, and encryption on the 5625U are not shown on hardware. Play and pause do not reach the playing program. A Classic inquiry that already runs when the stream starts is not stopped. ARM64 and RISC-V 64 were not built or tested.

Tested: `scripts/build-locked.sh` jam_exit=0; `scripts/test-sbc.sh` ok; `fuzz-bt.sh sdp 10` (283 678 rounds) and `audio 10` 0 crashes, including the check that an SDP answer pieced together over its continuation states equals the answer in one piece and is well formed. Not run for this change: the QEMU smoke test (the owner tests it on the stick instead) and the 60 s fuzz runs.

## 2026-11-16 - Bluetooth: LE packets with the right boundary flag, a reset at start, the link's features before pairing

Problem: a third read-only review of the three stick boots on the 5625U (MT7922) found more below the pairing: every LE packet from the host started with Packet_Boundary 10, which is for BR/EDR only; the LE buffer length was never used (the radio id, 124, was taken as a table index of 8); R5 never sent HCI Reset, so a warm boot from Windows kept the radio's settings; SMP went out the moment an LE link came up, before the link layer's own feature exchange that BlueZ waits for; and two Classic ends (a refused Create Connection, a disconnection during pairing) still told nobody.

What changed: PB 00 for LE starts in `PostACL()`; the LE buffer slot is the id minus `HCI_DEVICE_INDEX_OFFSET`; `bluetooth_server` resets a radio when it is added and then runs the setup; an LE link runs LE Read Remote Features first and pairs or encrypts when it completes (or is refused); the IO Capability Response is handled without a petition; the two Classic ends give the pairing result.

Tested: built for x86_64; QEMU with SMAP, all Bluetooth tests ok, no panic. Not on a stick yet. ARM64 and RISC-V 64 not built or tested.
## 2026-11-16 - Bluetooth: headphones and speakers (A2DP with R5's own SBC, AVRCP), step 5

Problem: R5 had no Bluetooth audio. Step 5 of `docs/BLUETOOTH.md`: an A2DP source with a royalty-free SBC encoder written by R5 (no third-party codec, owner's choice), AVRCP play, pause and volume, an audio output choice per person, a real-time audio thread and no scans while it streams.

What changed:
- `distro/media/bluetooth_audio/` (MIT, new): `bluetooth_audio.media_addon` with one output, "Bluetooth audio" (buffer consumer, physical output, Volume parameter), float stereo at 44.1 kHz from the mixer. `sbc_encoder.cpp` from the A2DP 1.3.2 appendix B only, float analysis. `a2dp_proto.h`: AVDTP 1.3, the SBC element, the RTP media header, AVCTP and AVRCP, parse and build, plain C++ so the host fuzzer builds it. `A2DPSource.cpp`: signalling as initiator and acceptor on PSM `0x19`, media channel, AVRCP on `0x17`, the `B_REAL_TIME_PRIORITY` send thread. Choice of setting: joint stereo, 16 blocks, 8 subbands, Loudness, the highest bitpool the headset allows within A2DP's 512 kb/s and one 672-byte packet (86 if allowed, else the headset's maximum, usually 53); one retry at 53 if the headset refuses. Delay reporting goes into the node's latency (video sync). After 5 s of silence the stream is suspended.
- Each person's headset in `~/config/settings/Media/bluetooth_audio`. The add-on (uid 0 in media_addon_server) reads the file of the account in `r5-desktop-session` and never writes it; the new command `bt_audio` writes it with `find_directory()`. With no choice, only a device bluetooth_server calls paired may connect.
- `bluetooth_server` (SPDX snippets): `BT_MSG_R5_AUDIO_STREAMING` (Inquiry and Periodic Inquiry refused while the sending team lives) and `BT_MSG_R5_AUDIO_PAIRED`, both uid 0 only.
- Mistake in the step brief, corrected: `bluetooth_server` did not listen on PSM `0x19`; the add-on listens itself, and `bt_l2cap_abi_test` accepts `0x19` held by bluetooth_audio.
- Tests: `scripts/test-sbc.sh` (host, ASan and UBSan), fuzz target `audio` in `scripts/fuzz-bt.sh`, `bt_audio_smoke_test` in `run-qemu-smoke.sh`.

Limits: no headset tried; Classic pairing on the 5625U (MT7922) was reworked in #4314 and is not yet confirmed with a headset, so the Sony WH-1000XM3 and XM4 lines of the pass rule stay open. No SDP record for A2DP Source or AVRCP (R5's `SDPServer` answers nothing yet), so absolute volume may not be offered by a headset that checks it. Play and pause on the headset start and suspend the stream; the playing program is not paused. No headset choice on the Bluetooth page yet (`bt_audio` only). The link's encryption is not checked before audio. Packets stay within the default L2CAP MTU of 672 bytes because the socket does not report the headset's. A scan already running when the stream starts is not stopped. ARM64 and RISC-V 64 were not built or tested.

- `DefaultManager` (SPDX snippet): media_addon_server starts every physical output, so the Bluetooth node is live from boot; it is never taken as the default output only because it was found first, only when it was chosen in Media.

Tested: `scripts/test-sbc.sh` passes. Table 4.7 lengths and bit rates, the header and CRC against a table CRC, a tone lands in its subband, and a decoder written from the same appendix reads every frame back: 59 dB SNR at bitpool 53 and 66 dB at bitpool 86, with the known SBC delay of 73 samples (8 subbands) and 37 (4 subbands). `scripts/fuzz-bt.sh audio 60`: 60 s, 12.5 million rounds, 0 crashes. `scripts/build-locked.sh`: jam_exit=0. QEMU with SMAP (`run-qemu-smoke.sh`, own copy, no radio): the add-on is listed as an audio output, `bt_l2cap_abi_test` sees PSM `0x19` held by bluetooth_audio, bluetooth_server answers both audio messages, and `bt_audio use`, show and `off` work; no SMAP or panic line. Mistake: `bt_audio_smoke_test` failed twice: it did not find the live node and could not start a second one. The node had not added `B_PHYSICAL_OUTPUT` to its own kinds, so the live node was not seen as an output (in Media either). After the fix the third run passed: media_addon_server runs one node, it listens on PSM `0x19` and `0x17`, and the Volume parameter reads back 42 %. The check "not the default output unless chosen" did not run: QEMU reported no audio output to compare with. No kernel code changed. After merging main (Low Energy, #4314): `build-locked.sh` jam_exit=0, the QEMU smoke run with SMAP passed every test (also `l2cap_coc_test` and `bt_smp_crypto_test`), `fuzz-bt.sh le 60` and `audio 60` 0 crashes.

## 2026-11-16 - Bluetooth: the page says when pairing runs, works or fails; LE connects with the report's address type

Problem: pressing Pair showed nothing: no progress, no result; an LE connect refused by the controller sent no notice either. A second read-only review of the three stick boots also found that the LE address type from the scan (0 to 3) was collapsed to public or random, and that the legacy fallback after extended commands is refused by specification (0x0C).

What changed:
- The Bluetooth page (`libr5bt.so`): after Pair the status line says "Pairing with …" and Pair is disabled; then "Paired with …" or "Pairing with … did not work." until the next scan. New notification for the target: `kMsgBluetoothPairResult` (additive; the view takes its two fields from its reserved room, so its size stays the same).
- `bluetooth_server`: one result for every end of a pairing started on the page, Classic and LE (`BT_MSG_R5_PAIR_RESULT` to the page, plus the notification, with "notice sent/not sent" in the syslog), including a Classic connection that never came up and an LE connect the controller refused.
- LE: Extended Create Connection gets the report's address type unchanged; one try, no legacy fallback; the pairing log line has the raw address type, the Flags AD and the primary PHY. Classic: the IO capability reply logs its three bytes.

Tested: built for x86_64; QEMU with SMAP (Settings Bluetooth page open, all Bluetooth tests ok, no panic); `fuzz-bt.sh le`: 0 crashes. The status line, the results and the LE connect need the stick; not tested there.

## 2026-11-16 - Bluetooth: Classic pairing answered with an IO capability BR/EDR has (third stick boot)

Problem: on the third stick boot the radio refused our IO Capability Request Reply with 0x12 (Invalid HCI Command Parameters), and every Classic pairing ended in 0x37. We sent KeyboardDisplay (0x04), an LE-only value; BR/EDR takes 0x00 to 0x03 (Core 6.0, Vol 4, Part E, 7.1.29). This was in step 4 since it was written.

What changed: `bluetooth_server` answers DisplayYesNo for BR/EDR, as BlueZ: a keyboard still gets Passkey Entry with the number shown here, a phone Numeric Comparison, a gamepad Just Works. The same boot: the outside diagnosis's changes (MediaTek low power setting, SSP and Secure Connections host bits) are in and logged clean; LE still ends in 0x3E (open, a second read-only review is asked); the legacy connect after extended commands is refused with 0x0C, as allowed.

Tested: built for x86_64. Not on a stick yet.

## 2026-11-16 - Bluetooth: first two stick boots of Low Energy, pairing windows and notifications

Problem: the first two stick boots of PR #4314 on the 5625U (MT7922) showed the LE setup and scan working (`le event mask 0x1a5f`, extended scan; the Designer Mouse, the 8BitDo M30 and phones in the list), but no pairing: every LE link to the Designer Mouse dropped in the same second with `0x3E`, and the Classic M30 ended in `0x37` (Simple Pairing Not Supported by Host). Haiku's "Incoming Connection" window showed at every connection, also our own Pair, with a broken name.

What changed:
- Between boot 1 and 2: Classic reads Read Remote Extended Features page 1 before Authentication Requested (BlueZ's order); LE uses BlueZ's connection parameters (30 to 50 ms, 420 ms timeout, full scan window), no PHY preference, two retries after `0x3E`, Pair pressed again while one runs is ignored; more steps in the syslog. Boot 2: Classic now gets to the IO Capability Request and fails with `0x37` right after our reply; LE unchanged. The cause is being investigated in a separate read-only session (both failures open).
- After boot 2: the "Incoming Connection" window is gone; the end of a pairing started here is a notification (`PairingNotice.cpp`, BNotification: "Paired with ..." or "Pairing with ... did not work"), Classic and LE. Numeric Comparison shows the six digits with Yes and No (Classic when the device has DisplayYesNo or KeyboardDisplay, LE Secure Connections); before, it was confirmed without showing them. LE Passkey Entry where the device shows the number has a window to type it (was refused). SMP and ATT procedures without an answer end after 30 s and close the link, checked every 5 s.

Tested: built for x86_64 (`build-locked.sh`); QEMU smoke with SMAP (no radio). The windows, notifications and timeouts need a real device; not tested. ARM64 and RISC-V 64 not built or tested.

## 2026-11-16 - Bluetooth steps 1c and 6: Low Energy links, LE Secure Connections pairing, BLE HID over GATT

Problem: R5 had no Bluetooth Low Energy. The owner's Microsoft Modern mouse is BLE, so it could not be used; the owner chose BLE before audio (docs/BLUETOOTH.md, step 4, "Order after this step").

What changed (on top of the step 4 fixes, PR #4311):
- Kernel, step 1c: `btCoreData` (now in `distro/`) registers LE links from the LE Meta connection events and keeps the LE buffer length; `PostACL()` splits LE packets by it. `l2cap` serves the LE signalling channel (Connection Parameter Update, LE and enhanced credit-based connections, credits, reconfigure), fixed-channel sockets for ATT and SMP (uid 0, `<R5BluetoothLE.h>`), and credit-based channels with K-frame segmentation and reassembly (EATT's mode on PSM 0x27 included).
- `bluetooth_server`, step 6 (`LEManager`): LE Meta in the Event Mask and the LE setup after every reset with only the supported bits; LE scan (extended or legacy) in the existing scan list; Pair makes an LE link and pairs over SMP (Secure Connections with ECDH P-256 through OpenSSL `libcrypto`, Just Works, Numeric Comparison, passkey shown here; legacy pairing for older devices); keys in `/boot/system/settings/bluetooth/le_paired_devices` (0600, never logged); paired devices come back through the controller's accept list; a GATT client finds the HID service and feeds the `bluetooth_hid` driver of step 4, so a BLE mouse or keyboard goes to input_server.
- Fixed on the way, found in review (two passes: own and an independent one): a deadlock between the HCI receive thread (holds the device list lock while it delivers up) and any thread that sent while holding an L2CAP endpoint lock; this also hit Classic. L2CAP now sends through one send thread (`l2cap_tx.cpp`) that calls `PostACL()` without L2CAP locks. `AddConnection()` added a known connection to the list a second time; a packet was matched to the first link of its address instead of its own link, and a device on one link could close, reconfigure or feed a channel of another link (now refused); closing a socket bound but never used asked an identifier of a NULL connection; a full receive queue leaked a buffer; `_SendQueued()` wrote into a buffer `PostACL()` already owned; `htole32` was the 16-bit swap; a forged answer to a command we never send could take the identifier of a waiting connect(); SMP keys that arrive before the Encryption Change event were dropped; a dual-mode device found by the Classic inquiry now pairs Classic; the resolving list is written again after a new pairing; LE Command Complete answers that the kit also waits for (Read BD_ADDR) go to both.
- Mistake during the work: the LE sockets were bound with a zero address, but Haiku's `BDADDR_ANY` is ff:ff:ff:ff:ff:ff, so the first QEMU run showed `le channels missing`; fixed.

Limits: nothing ran with a real radio or LE device; the pass rule (`smp sc pairing ok`, a BLE mouse moving) is open. Numeric Comparison is confirmed without showing the number (as Classic, step 4), and the stored key does not record that; Passkey Entry where this computer must type the device's number is refused; no SMP timer (a stuck pairing may restart after 30 s); no ACL flow control by Number of Completed Packets (an existing gap, now more visible with credits); the HID report layout is read again on each connection; subrating not asked; bluetooth_server does not open EATT channels itself; the ISO endpoints of `h2generic` are not in this step; a device with both a BR/EDR and an LE link at once is sent to by address (`sendto`, `connect()`), which finds the first link.

Tested: built for x86_64 with `scripts/build-locked.sh`; QEMU with SMAP (`run-qemu-smoke.sh`, own `BT_WORK`), no radio: `bt_smp_crypto_test: ok` (every SMP function against the sample data of Core 6.0, Vol 3, Part H, Appendix D; ECDH with the debug keys, a point off the curve refused), `l2cap_coc_test`, `bt_server_smoke_test`, `bt_l2cap_abi_test`, `bt_hid_driver_test`; `scripts/fuzz-bt.sh l2cap 60`, `le 60` and `hci 60`: 0 crashes. Manual SMAP review: no new user pointer in the kernel. ARM64 and RISC-V 64 not built or tested.
## 2026-11-16 - Documentation: R5Book on disk, linked from the welcome page

Problem: the R5Book (developer guide, `docs/r5book`) was only in the repository. The welcome page in WebPositive linked the Be Book and the Haiku Book, not the R5Book.

What changed:
- `scripts/apply-welcome.py` (called by `apply-overlay.sh`) copies `docs/r5book` to `data/r5/r5book` in the Haiku tree on every apply; the haiku package installs it in `/boot/system/documentation/r5book/`. So an R5Book change is in the next build without a second copy. The image copy has no Google Fonts link (the CSS falls back to the system font offline), the `LIBR5.md` and `ICONS.md` links go to GitHub, and the two pictures from outside `docs/r5book` (`r5-symbol.svg`, `people.svg`) are copied into its `img/`.
- `distro/welcome/welcome_en.html` is Haiku's page from `haiku_welcome-2026_08_11-1`, unchanged except one list item "The R5Book" under "Getting to know the API" (SPDX snippet) and a note in the header. It is in the haiku package, a system package, so packagefs gives it precedence over the same file in `haiku_welcome` (`PackageNode::HasPrecedenceOver`). The rest of Haiku's welcome guide, its style, the other languages, the Quick Tour and the bug-report page stay as Haiku ships them.

Limits: only the English page links the R5Book; the other languages are Haiku's. The page still names Haiku as the product and sends bug reports to Haiku's tracker: an R5 welcome guide was tried on `claude/r5-welcome` (not merged) and set aside to be done separately. The minimum image gets the R5Book too (same haiku package, about 0.5 MB). Not checked in WebPositive yet whether the R5Book's CSS (variables, grid) shows well.

Tested: `scripts/build-locked.sh` (exit 0). `package list` of the built `haiku.hpkg` shows `documentation/r5book/` (the pages, `r5book.css`, `r5book.js`, `img/` with `r5-symbol.svg` and `people.svg`) and `documentation/welcome/welcome_en.html` with the R5Book link; no Google Fonts link is left in the extracted pages. Not booted: no QEMU or hardware test, so WebPositive showing the link and the R5Book is not proven.

## 2026-11-16 - Build: after another worktree built in the shared tree, the next one's files are built again

Problem: a build of `claude/vram-fallback` failed to link `libr5wifi.so`, `libr5bt.so` and `r5_level_glyph_test` (`undefined reference to r5_level_glyph_draw`), although the source in the tree had that function. The applies copy with `shutil.copy2`, which keeps the source file's modification time. A bluetooth worktree had built `R5Icons.o` in the shared tree at 10:53; the next apply put back the other worktree's `R5Icons.cpp` with its checkout time of 10:40. The object looked newer than the source, so jam kept it, and `libr5icons.so` came out without the function. Any file can be hit this way, also without a link error (an old object that still links).

What changed: `scripts/tree-owner.sh end` gives every path this apply wrote the time of now when the previous apply came from another worktree. With the same owner nothing is touched, so a build stays incremental. New host test `scripts/test-tree-owner.sh`: two worktrees in a small git tree, the second one "builds" in between, then the first applies its older file again.

Limits: after a change of owner every file of that worktree's apply is compiled again once (the price of not keeping an object of other sources). An object built before this change can still be stale in the tree until its worktree applies again after another owner; a clean rebuild of a target removes it.

Tested: `scripts/test-tree-owner.sh` prints `ok tree owner` with the new script and fails with the old one (`B's object is newer than A's source`). The case that led to it: after `touch` of `distro/icons` the same build linked (`jam_exit=0`, comment on #4307). Not tested: a full build through `apply-overlay.sh` with this script.

## 2026-11-16 - Graphics: second review of the VRAM fallback (system-wide GTT limit, exports counted, span take, atomic log bits)

Problem: two outside read-only reviews of #4307 (round 2 of the VRAM fallback) found these, each checked against the code here:
- The per-file GTT limit left out a file's exports whose buffer was already freed (an export keeps the locked area until it is imported or runs out; up to 32 per file), buffers that are parked (freed while a job runs, owner NULL, up to 10 s on a hang), and several open files could together still lock all RAM.
- `r5_span_take()` returned at the first free block too large to use when no row was left for its rest, and so missed an exact fit further on; the request then fell back to GTT without need.
- `r5_log_allow()` updated the once bits and the error count without an atomic operation, and `gpu_rb()` calls it outside the GPU lock while `BO_CREATE` calls it inside.
- `distro/gpu/COMPAT` still said `gtt_bytes` is the VRAM number; `docs/GPU-ARCHITECTURE.md` still said every `DISCARDABLE` request is refused. The last entry's "image build of this branch" was written while that build failed on a stale `R5Icons.o` in the shared tree; the build passed afterwards (comment on #4307).

What changed:
- Kernel, `BO_CREATE` for GTT: the file's own buffers plus its export-only GTT (`gpu_export_only()`, the VRAM count of M11 made per domain) stay under a quarter of system memory, and all GTT backings of all files together (parked and exported ones included) under half of it, as Linux keeps TTM (v6.18 `ttm_device.c`, `ttm_global_init()`, lines 90-91: `num_pages /= 2`). Over it: `refuse BO_CREATE gtt total`.
- `r5_span_take()` (`r5_span.h`): with no row for the rest of a split it goes on to the next block, and writes the offset only on success.
- `r5_log.h`: the error count and the once bits use `__atomic_fetch_add` and `__atomic_fetch_or`.
- `COMPAT`, `GPU-ARCHITECTURE.md`: the GTT limits and the `DISCARDABLE` rule as they are now.

Kept as it is, with the reason: an import counts in the importing file (app_server for the windows of other programs), as the VRAM count has since M11; the system-wide limit is what bounds the RAM, and a file limit is per file by the design (`GPU-ARCHITECTURE.md`, "Memory limits per address space"). RADV adds the reported VRAM window to the GTT size for its heaps; the last part of that does not fit once the pool is full, and the kernel refuses it rather than locking more.

Tested: `scripts/test-r5-gpu.cpp` (its new checks run first): `ok gtt limit and span room`, now also the export-only and system-wide counts in `gpu_bo_fill()`, the exact fit after a split without a row, 32 error lines out of 40, and the once bits. The span checks of that program (behind older checks that no longer match the code) were copied into a separate program: they pass with the new `r5_span.h`; the new exact-fit case fails with the old one. `scripts/test-ac-drm.sh`: `ok vram full falls back to gtt`, `ok libdrm ioctl`. Not booted on the 5625U.

## 2026-11-15 - M12 steps 2 to 5, work in progress: the GPU draws the windows (gpu_draw true)

Problem: in the GPU mode Painter still drew every window on the CPU into the M11 window buffers. M12 (`generated/gpu-m12/BRIEF.md`, `docs/APP-SERVER-GPU-DRAWING.md`) moves all drawing to Skia (Graphite on Vulkan), behind the test switch `gpu_draw true` (radeon_hd settings, off by default).

What changed:
- **Step 2, the compare set:** `r5-draw-compare` (MIT, `/system/bin`) records each operation of groups 1-11 of part 7 into a `BPicture` and sends it with `AS_R5_DRAW_COMPARE` (only with `gpu_debug true` and `gpu_draw true`); app_server plays it into Painter and into Skia from the same background (opaque and clear) and compares with the class of part 5. One line per operation, `draw-compare <n>/<n> ok` at the end; `--time`, `--scale <f>`, `--only <text>`, `--dump`.
- **Step 3, `SkiaDrawingEngine`:** a `DrawingEngine` subclass; bound to its window buffer it draws only with Skia, bound to the screen (CPU mode, direct-window pause) it is the base class, Painter. Each call computes its bounds as Haiku's `DrawingEngine.cpp`; `SkiaPainter` follows `Painter.cpp`'s geometry and lets Skia compute coverage only. Haiku's integer formulas of every drawing mode, the pattern, and the alpha functions run in one R5 runtime shader (`SkiaShaders.h`). Each window records with its own `Recorder`; only the compose thread inserts and submits (`SkiaGpu::RunWork`), then copies the drawn rectangles into the window buffer and only then reports the damage. Skia is static in app_server with `--exclude-libs` (no Skia symbol exported, checked with `nm -D`).
- **Step 4:** polygons, Bézier curves, `BShape`, the five gradients (AGG's gradient functions on Painter's 256 colours), transforms, alpha masks (drawn by Skia in `AlphaMask.cpp`, applied as Painter's masked scanline does), and text: glyphs and positions from `GlyphLayoutEngine` (ServerFont's layout), rasterised by Skia from the same font files, grey, aliased or Skia's own subpixel text (Q5). Q13: `BAppearanceKit::gpu_draws_text()` at the end of `libr5ui` (`AS_R5_GPU_DRAWS_TEXT`), and the Antialiasing tab hides the average weight slider when it returns true.
- **Step 5:** offscreen `BBitmap` views draw on the GPU into their own image; read points at `Sync()` (`AS_SYNC`), `DrawBitmap()` of that bitmap, `ReadBitmap()` and the view's end; the bitmap's memory is uploaded again at the first drawing after a read point. `r5-offscreen-test` (MIT). The fallback of decision 8: a failed insert or submit, a lost device, a window image that could not be made, or `gpu_draw_fail true` turns the whole desktop to the CPU mode with one line `app_server: gpu draw off: <reason>`. With `gpu_debug true`: `app_server: draw median <n> us cpu <n> ms per 10 s`, and without `gpu_draw` `app_server: draw cpu median ...` (Painter's sessions).
- Choices against the design text, written down: the R5 "blender" is the destination-reading part of the R5 shader (the destination comes in as a copy, because a Skia blender gets one source colour and Haiku's formulas need colour, alpha and coverage); the copy from the window image into the window buffer is Graphite's read-back plus `memcpy` of the damaged rectangles (Graphite owns the images); every target is snapped once per compose, not per message batch.
- Fixed after a review in the same branch: a work item that a read-back callback could still use after a failed submit, a wait in `Finish()` that could hold up a mode change (the compose thread now says when it waits for the windows, and `AS_SYNC` lets the window lock go), counts left on the done semaphore, the track lock held while waiting, one window falling back to Painter (now the whole desktop switches), an offscreen view that ended with drawing pending, and a coverage image that shifted under a complex clipping region. Not changed, because Painter does the same: the gradient `DrawArc` aligning as filled, and `StrokeRect(rect, color)` on a one-pixel rectangle.

Tested in QEMU (KVM, Lavapipe, `gpu_draw true`, `gpu_debug true`), not finished:
- `app_server: gpu draw on llvmpipe (LLVM 21.1.8, 256 bits) skia m158`, `compose compare ok`, no panic; FirstBootPrompt drawn completely by Skia (decorator, gradients, icons, controls).
- The compare set: `draw-compare 193/491 ok` at first; after the fixes (transparent background: Skia premultiplied solid fills; the magic transparent colour in memory order; Painter's own nearest and bilinear scaling; linear text coverage) `draw-compare 262/490 ok`, no `gpu failed`. The twelve `B_ALPHA_COMPOSITE_*` functions are now in the shader (AGG's formulas); the last run gave the same 262, because every `alpha-pixel-*` operation fails the same way (see below). Still failing: `B_OP_ALPHA` fills (42 lines), strokes with caps and joins (edges, A2), transformed shapes (edges, A1), radial gradients on a clear background, text on a clear background, small ellipses.
- Why most `B_OP_ALPHA` fills fail: in a dump of `alpha-pixel-overlay-rect` the colour bytes are equal, but Painter's alpha byte is 0 or 30 where it drew: `blend_line32()` never sets the alpha byte of its temporary row, so Painter writes stack memory into alpha. The GPU writes the destination's alpha. A question for the owner: compare those operations without the alpha channel, or keep them as FAIL.
- `r5-offscreen-test`: `offscreen sync ok`, `offscreen cpu write ok`, `offscreen drawbitmap FAIL`, `offscreen nosync fresh`.
- Found while testing: on a transparent background every edge pixel that one engine touches and the other does not differs by 255 in alpha (Haiku writes alpha 255 at every touched pixel), so classes A1 and A2 cannot pass there. A question for the owner; the limits are not changed.

- The forced fallback (`gpu_draw true`, `gpu_draw_fail true`): `app_server: gpu draw off: forced failure` exactly once, then the scenario ran on in the CPU mode (runs 1 and 2 logged); screenshot after it: the same windows, drawn by Painter.
- The measurement, QEMU (KVM, 4 virtual CPUs, Lavapipe), after the desktop was up, three runs of 60 s each (a window sliding over the others 20 s, a window redrawing every 16 ms 20 s, Terminal printing 200000 lines), with WebPositive and About open. Lines every 10 s during the runs:
  - `gpu_draw true`: `app_server: draw median` 8435 to 72340 us, mostly 8 to 12 ms while windows redraw and 44 to 72 ms while one slides; `cpu` 11482 to 15424 ms per 10 s at the busiest.
  - without `gpu_draw` (Painter, M11 compositor): `app_server: draw cpu median` 529 to 968 us; `cpu` 9206 to 14741 ms per 10 s at the busiest.
  - Slower on the GPU (input for M13): every drawing session, by 10 to 100 times on Lavapipe. Each drawing call copies its destination and runs one shader pass, and every compose waits for Graphite's read-back. One run each, no RADV, no VirtualBox.
- Screenshot in the GPU mode: WebPositive with its menus, tab, address bar and status line, a test window, the R5 decorator, all drawn by Skia; side by side with the CPU mode the same layout, colours and letters (looked at by me, not measured).

- After the Painter fix, the premultiplied compare on clear backgrounds and Skia's own blending for `B_OP_COPY` and `B_OP_OVER` with one colour on an opaque image (no copy of the destination; owner, 15 Nov 2026): `draw-compare 310/490 ok`. The remaining failures are almost all edges: strokes with caps and joins, transformed shapes, radial gradients and text on a clear background, small ellipses; `offscreen drawbitmap FAIL`.
- The measurement again, three runs of 60 s with `gpu_draw true`: `app_server: draw median` 7002 to 42959 us (was 8435 to 72340), 7 to 8 ms at rest: that is the wait for the fence and Graphite's read-back in every compose (the copy into the window buffer stays M13).
- Screenshots in the GPU mode, one app at a time: Tracker, Terminal, Settings (home), Appearance (Fonts tab), About R5 (with glass), WebPositive with a text page: all drawn, layout and letters as expected, no `gpu draw off`. Built with `scripts/build-locked.sh` (`tree-owner: 506 paths recorded for …/m12-gpu-draw`).

- **Night of 16 Nov 2026 (owner asleep; decisions written down):**
  - Profile first (QEMU, Lavapipe, `gpu_debug true`): per compose the submit and wait dominates (about 3 ms at rest, up to 25 ms while windows draw); snap and insert stay below 1 ms; the read-back copy is near 0. Per operation (`--time`, batched now: one wait for 100 plays) the ops that copied the destination cost 300 to 2300 µs, ops with Skia's own blending 36 to 60 µs, Painter 3 to 30 µs. Every bitmap drawing made a new texture (3000 to 8600 uploads per 10 s), and the first window paid about 15 s of pipeline compiles.
  - Fixes for the biggest causes: the R5 blender (no copy of the destination) for solid and gradient shapes, whole-pixel rects, `blend_line32`, unscaled bitmaps and the generic bitmap fill; the vertical gradient as a plain copy; textures kept per window while the bitmap's bytes are the same (compared with a copy, 64 textures or 16 MB per window); a warm-up thread at start (`app_server: gpu draw warm up 10078 ms` on Lavapipe). Per op, classic look: alpha 402 → 40 µs, mode 344 → 64 µs, invert 690 → 30 µs; bitmap, pattern, clip and transform still take the copy path (321 to 2959 µs). Scenario median with `gpu_draw true`: 1.9 to 3.8 ms while drawing, about 6 ms per compose at rest (was 7 to 43 ms); Painter in the same scenario: 450 to 650 µs. On Lavapipe Skia is still slower than Painter in every class; the gate is on the 5625U (RADV), which did not run.
  - Painter's bilinear scaling is now followed exactly: `BilinearDefault` with its own rounding, and `BilinearLowFilterRatio` for scale 1.5, 2, 2.5 and 3 in `B_OP_COPY` (x86_64 has no SIMD version, so it takes that one, which also copies the alpha byte on exact hits). `bitmap-cmap8-x2-bilinear` passes.
  - The compare's edge rule, version 2 (`docs/APP-SERVER-GPU-DRAWING.md`, part 5): `draw-compare 455/490` to `458/490 ok` in the classic look. Still FAIL: aliased text, 72-point subpixel text on a clear background, rotated and sheared bitmaps, pattern edges, two thick strokes, the clip-region inner check (diff 1).
  - Step 5b, on by default with Skia: light hinting and clean grayscale text (Skia text gamma 1.2, contrast 0.4), and translucency mixed in linear light (sRGB curve) in R5's own shaders, as the compositor does its own arithmetic; window buffers and compositor unchanged. Linear-light edges exist but are off by default (`gpu_draw_linear_edges true`): thin dark lines came out lighter and uneven on the sheet, and on Lavapipe fills and strokes cost about 30 times more. `gpu_draw_classic true` keeps the classic look; the compare set runs in the classic look. Glyph metrics: the `metrics` lines stay ok, apart from the two text FAILs on a clear background. Side-by-side sheet: `scripts/m12-sheet.py`, from `r5-draw-compare --dump` and `--dump --new-look`.
  - `r5-offscreen-test`: `offscreen drawbitmap FAIL` also without `gpu_draw` (Painter, compositor on), so it is the test or `BScreen::GetBitmap()` under the compositor, not the GPU drawing; not solved.
  - Mistake: the dump numbers of two runs overlapped (100 apart for about 1000 dumps); now 10000 apart.
  - `gpu_draw` stays off by default: the compositor is on by default since 15 Nov, so turning `gpu_draw` on would move every machine to Skia before the 5625U gate has run.
Not done: the other Appearance tabs and the hidden slider (Q13) are not checked on screen (no clicks in QEMU yet); Tracker, Terminal, Settings and About were first not checked on screenshots (the test script used wrong paths for Settings and Tracker; Terminal and About were behind WebPositive), the Appearance tabs and the hidden slider (Q13) are not checked on screen, `compose compare` with effects off not read in these runs, group 12 (decorator) and 13 (offscreen in the set), layers (`BView::BeginLayer` still draws with Painter through `BitmapDrawingEngine`: a gap), offscreen bitmaps in other colour spaces than 32 bits (Painter: a gap). RADV on the 5625U: not run. The commits are grouped by files per step; a single commit alone may not build.

## 2026-11-16 - Bluetooth step 4: game controllers, mice and keyboards over Classic Bluetooth, passkey pairing

Problem: pairing events never arrived (the Event Mask after a reset leaves out the Secure Simple Pairing events, and the server never turned Simple Pairing Mode on). Passkey Entry, which keyboards use, was not handled. There was no way for a Bluetooth HID device to reach `input_server` or `BJoystick` (`docs/BLUETOOTH.md`, step 4).

What changed:
- **Event Mask and Simple Pairing Mode** (`R5Pairing.h`, `LocalDeviceImpl::SetupController()`): when a radio is added and after every successful HCI Reset: Read Local Features, then Write Simple Pairing Mode when the controller has the SSP feature, then Set Event Mask (the default plus bits 48 to 53, 58 and 59 only with SSP), one command after the other. Logged as `bluetooth_server: hci<N> event mask <mask> (...)`.
- **Passkey Entry** (`PasskeyWindow`): IO capability KeyboardDisplay (as BlueZ). User Passkey Notification shows the number to type on the keyboard and counts the digits (Keypress Notification); User Passkey Request asks for the number the device shows. `bluetooth_server: ssp passkey ok` or `failed`. The passkey is never logged. SSP events are also handled without a waiting petition, and their sizes are checked.
- **Mistake found and fixed:** every User Confirmation Request was answered yes without asking, so any nearby device could pair silently and, with HID, type as a keyboard. Only a pairing asked for on this computer (Create Connection from the Bluetooth page) is confirmed now; others get the negative reply and `bluetooth_server: pairing refused, not started on this computer`. Numeric Comparison still does not show the number (open).
- **`bluetooth_hid` driver** (`distro/kernel/.../drivers/input/bluetooth_hid`, MIT, regular image, `dev/bluetooth/hid`): a transport for Haiku's `hid_shared` (the parser and the keyboard, mouse and joystick handlers of `usb_hid` and `i2c_hid`), fed by `bluetooth_server` through `/dev/bluetooth/hid/control` (uid 0, `<R5BluetoothHID.h>`). It publishes `input/keyboard/bluetooth/N`, `input/mouse/bluetooth/N` and `joystick/bluetooth/N` with the same protocol as USB, so input_server's add-ons and unchanged `BJoystick` programs use them. Every ioctl pointer goes through `IS_USER_ADDRESS` and `user_memcpy`. A driver instead of an input_server add-on in `distro/input/` (the plan): only a driver can publish `/dev/joystick`, and it reuses the existing parser instead of writing a second one.
- **Pair button** on the Bluetooth page and in the Bluetooth program (`libr5bt.so`, additive `kMsgBluetoothPair`): choose a device from the scan and press Pair; it stops the scan and sends Create Connection, which pairs. Step 3b had removed the old pairing window, so there was no way to pair from the panel. No progress or result is shown on the page yet.
- **HID host** (`HIDHost` in `bluetooth_server`): listens on PSM `0x11` and `0x13`; after encryption it takes the report descriptor from SDP (attribute `0x0206`, bounds-checked), opens the channels if the device did not, creates the device in the driver and passes each input report. `bluetooth_hid: br-edr hid ready (<n> input devices)`.
- `bt_hid_driver_test` (new, regular image, in `run-qemu-smoke.sh`): feeds the driver a gamepad and a mouse as the server does and checks the nodes, `BJoystick::CountDevices()`, a button and an axis, and the removal; refuses an oversized, empty or kernel-address descriptor. `bt_l2cap_abi_test` accepts that `bluetooth_server` now holds PSM `0x11` and `0x13`.
- Order (owner): after step 4 comes BLE (step 1c, then 6), then step 5; game controllers (`docs/GAME-CONTROLLERS.md`) after step 4 is merged.

Tested: built with `scripts/build-locked.sh` (`jam_exit=0`, no warnings in the new or changed files). QEMU with SMAP and SMEP, own image copy: no panic; `KERN: loaded driver .../dev/bluetooth/hid/bluetooth_hid`; `bt_hid_driver_test: ok` with `joystick/bluetooth/0` listed by `BJoystick` as `bluetooth/0` (2 axes, 8 buttons, button 1 down, X 32639) and `input/mouse/bluetooth/0`; `bt_server_smoke_test: ok (0 crashes)`; `bt_l2cap_abi_test: ok` (PSM 0x11 and 0x13 held by `bluetooth_server`). After the jam, the image check of the Mesa packages reported `missing libdrm-2.4.124-2-x86_64.hpkg` (`mesa_exit=1`); because this branch still pinned -2 while the VRAM work (now on main) moved the shared tree to -3; not caused by this change. Manual SMAP review of the driver: no user pointer is dereferenced. The fuzzers were not run: the `hci` and `l2cap` parsers are unchanged; the new SDP descriptor parser in the server has no fuzzer yet.

On the 5625U (USB stick, 16 Nov 2026, four boots): `h2generic: controller ready` (MT7961 firmware in 120 ms) and `event mask 0xc3f1fffffffffff (secure simple pairing on)`; `deskbar_bt_replicant: attached via messenger` in a real session after Sign in. Found and fixed on the way: the radio refuses Read Stored Link Key (`0x0C0D`) with Command Status and the page hung on Starting Bluetooth; Settings crashed drawing the scan list (two `DeviceItem` classes); the Deskbar item never started (Login starts it now); and in the last boot the MediaTek setup failed on a late WMT answer (0x1 while 0x6 was asked), now dropped instead of failing. Those last two fixes and pairing, the controllers and the switch as a standard person have not run on hardware yet. 

Not tested: everything with a radio (QEMU has none): the event mask line, pairing, the passkey, `bluetooth_hid: br-edr hid ready`, the 8BitDo M30 and DualSense, keyboard and mouse events in `input_server`. Planned on one USB stick on the 5625U. Whether the MT7922 has an interface of class `0xE0/0x01/0x01` (the only way `h2generic` finds it) is checked on paper only (the USB stack matches interfaces too). ARM64 and RISC-V 64 were not built or tested.
## 2026-11-16 - Graphics: a GPU buffer that no longer fits in VRAM goes to system memory, within a GTT limit (libdrm-2.4.124-3)

Problem: on the 5625U (M12 measurement stick, boot 1, `generated/boot-5625u-1` and `-2` of the m12-gpu-draw worktree) app_server's Skia drawing turned off after a minute with `gpu draw off: insert failed`, after `radeon_hd: refuse BO_CREATE vram status 0x80000000` for buffers of 17 to 45 MB (Skia's 4x MSAA targets of a whole window). The R5 DRM library made every buffer that asks for VRAM in VRAM and nothing else. Linux does not: `amdgpu_gem_create_ioctl()` (v6.18 `amdgpu_gem.c`, lines 486-497) retries a VRAM-only request with `AMDGPU_GEM_DOMAIN_GTT` added, and `amdgpu_bo_create()` (`amdgpu_object.c`) lets a user buffer that allows only VRAM live in GTT too, unless it is `DISCARDABLE`. RADV counts on that: it names GTT with every VRAM request (`radv_amdgpu_bo.c`), and on an APU `radv_physical_device_init_mem_types()` reports 2/3 of visible VRAM plus GTT as its VRAM heap, more than the kernel's VRAM pool (248 MB).

What changed:
- R5 DRM library, `r5_gem_create()` (`distro/graphics/libdrm-r5/r5_translate.c`): a VRAM request refused with `ENOMEM` (`B_NO_MEMORY`) is made in GTT, as that Linux call does. A `DISCARDABLE` request falls back only when it names GTT itself (Linux `allowed_domains`). Other refusals (a bad size, a bad domain) stay errors. A request for GDS, GWS or OA is refused with `EINVAL`; it used to become GTT silently (GFX9 RADV does not ask for them). With `gpu_debug` the library prints `kernel bo vram full, <n> bytes in gtt`.
- Kernel, `BO_CREATE` for GTT: the limit of `docs/GPU-ARCHITECTURE.md` ("GTT at most a quarter of system memory" per address space) is now in the kernel (`r5_gtt_fits()` in `r5_vm.h`, `gpu_gtt_limit()` from `get_system_info()`); a request over it is refused (`refuse BO_CREATE gtt limit`). GTT is locked RAM (`create_area`, `B_FULL_LOCK`), and before this nothing bounded it but RAM and the slot count (up to 512 x 64 MiB per file), which the fallback would have reached sooner.
- Kernel, `GET_INFO`: `gtt_bytes` reported the VRAM size again (`frame_buffer_size`, the PCI frame buffer window, no GTT measure). It now reports that GTT limit. RADV sizes its heaps from it, and app_server sets its window memory to half of it (`Compositor.cpp`, `fBudget = gttBytes / 2`, so 128 MB on the 5625U until now).
- Kernel, VRAM full: the refusal is printed once per boot (`refuse BO_CREATE vram full ... later ones are not printed`, `R5_ONCE_VRAM_FULL`) instead of using one of the 32 error lines each time; with the fallback it is normal operation, and a day of it would have hidden every later GPU error.
- Kernel, `r5_gfx9_alloc_user_vram()` (`gfx9_k12.cpp`): with all 64 span rows in use it took a new block and lost it when `r5_span_add()` failed. With the fallback that would repeat on every request until the pool was gone. It now asks for a free row first (`r5_span_has_room()`).
- `libdrm-2.4.124-3`: `libdrm.so.2.124.0` rebuilt (the translation is in `libdrm.so`); `libdrm_amdgpu.so.1.124.0` and `amdgpu.ids` are byte-identical to `-2`. Pin, install, EGL vendor check and the download-folder clean-up name `-3`.

Read and found right (two outside reviews and my own): the second `BO_CREATE` sees the original fields (the kernel writes the struct back only on success); `VA_MAP` gives a GTT buffer a snooped system PTE; `BO_MAP` maps it cached (`R5_GPU_BO_WC` is cleared for GTT while `gfx9_wc_gtt` is off); export and import report the real domain; scanout is `SCANOUT_BO`, a borrowed VRAM buffer, not `GEM_CREATE`. Linux also drops `CPU_ACCESS_REQUIRED` and retries; here the whole BAR is CPU-visible, so there is no smaller visible pool to miss.

Limits, known and left as they are:
- A refusal because a file has no free buffer slot is also `B_NO_MEMORY`; the library then tries GTT once more, which fails the same way. It costs one more call and one more error line, only at the slot limit.
- The host test's fake kernel keeps `R5_GPU_BO_WC` on GTT (the real kernel clears it unless `gfx9_wc_gtt`), and the test is not built with `R5_HOST_NEGATIVE_ERRNO`: on the Linux host that flag makes `errno` -12, which is not `ENOMEM` there, so the fallback could not be tested with it. On Haiku `ENOMEM` is `B_NO_MEMORY` itself.
- Mistake during this work: the build of this branch writes `libdrm-2.4.124-3` into the shared WSL tree's HaikuPorts pin, and a branch without this change then failed its jam (`missing libdrm-2.4.124-2`; the M12 profile build, 16 Nov 10:56, likely the bluetooth-step4 build too). The pin was set back to `-2` after each build of this branch. It ends when this change is in `main`.
- `scripts/test-r5-gpu.cpp` has two checks that no longer match the code (`info lock` looks for `sBo[i].live`, which `gpu_get_info()` counts as `sBacking[i].live` since M11 step 3b; `order` looks for `fsync(fileno(out))`, which the self-test dropped in M10). They stop that program; the new checks run first. Left for a cleanup of its own.

Tested: host test `scripts/test-ac-drm.sh` against the fake kernel, case `vram_full_falls_back` (VRAM full: VRAM and VRAM plus GTT end in GTT and map; `DISCARDABLE` with GTT falls back, without GTT it fails; GDS is refused; an oversize buffer still fails). With the old `r5_translate.c` 12 checks fail; with the new one `ok vram full falls back to gtt` and `ok libdrm ioctl`. `scripts/test-r5-gpu.cpp`: `ok gtt limit and span room`. `scripts/check-libdrm-symbols.py`: `ok libdrm symbols`. Cross build of libdrm into `r5-sysroot/lib` (old files in `r5-sysroot-backup-1116`); image build of this branch. Not booted: RADV on the 5625U with this has not run; QEMU has no AMD render node, so it cannot show this path.

## 2026-11-16 - Bluetooth step 3b: the Bluetooth program and the Bluetooth item in Deskbar

Problem: the Bluetooth panel was only a Settings page; Haiku's old Bluetooth preferences were still the program, and the only Deskbar item was the one `bluetooth_server` added by putting its own binary into Deskbar (`docs/BLUETOOTH.md`, step 3b).

What changed:
- **The Bluetooth program** (`distro/bluetooth/app`): `BluetoothView` in a window, sized to the panel, with the lock button for a person who is not an administrator (`r5_admin_query()`, `r5_admin_prompt_unlock()`, refreshed every 15 s). It replaces Haiku's Bluetooth preferences in the regular image (owner's choice) and keeps their signature and icon. Their list of paired devices and their pairing window are gone until step 4.
- **The Deskbar item** `bluetooth_deskbar` (`distro/bluetooth/deskbar`, `/system/servers`, regular image only), the AirPlay pattern: a user launch job after Deskbar adds the program's own small binary and quits. The item asks `bluetooth_server` every 5 s with an asynchronous `BT_MSG_R5_GET_RADIO` (Deskbar never waits), logs `deskbar_bt_replicant: attached via messenger` on the first answer, and its menu shows the state, turns Bluetooth on or off (only with `r5_admin_change_allowed()`; the server checks again) and opens the program.
- **Glass-ready** (owner's question): the item paints no background of its own (`B_TRANSPARENT_BACKGROUND`) and draws the glyph as an alpha bitmap with `B_OP_ALPHA` and `B_ALPHA_COMPOSITE`, the rule of the R5Book's "Window effects", so a later glass Deskbar shows through. Deskbar itself has no glass yet.
- **`bluetooth_server`** no longer adds itself to Deskbar (Deskbar loaded the whole server, which `docs/BLUETOOTH.md` forbids); `bluetooth_deskbar` removes that old item (`BluetoothServerReplicant`) from a session that still has it.
- `run-qemu-smoke.sh`: `DESKBAR=1` starts Deskbar and the item before Sign in, `PROGRAM=1` opens the program.

Tested: built with `scripts/build-locked.sh` (`jam_exit=0`, no warnings in the new files). QEMU (KVM), own image copy, Deskbar and the item started by the test job (uid 0, before Sign in): `deskbar_bt_replicant: attached via messenger`; the item shows the faint Bluetooth glyph beside AirPlay; the program opens with the panel ("0 radios"); `bt_server_smoke_test: ok (0 crashes)`, `bt_l2cap_abi_test: ok`. Logs: `generated/bluetooth/qemu-step3b/`.

Not tested: the user launch job in a real session after Sign in, the administrator and a standard person (the step's pass rule; VirtualBox), the menu and the lock button by hand, the item on glass (Deskbar has no glass yet), a real radio. ARM64 and RISC-V 64 were not built or tested.

## 2026-11-16 - Bluetooth: bluetooth_server is a system service from boot (uid 0)

Problem: `bluetooth_server` had no launch job. The first program that needed it started it with `BRoster::Launch()`, so it ran as whoever that was; there was no Bluetooth before Sign in (a keyboard could not work there, step 4), and the switch and the pairing keys depended on that person's rights. Owner's choice after step 3a: run it as uid 0 (`docs/BLUETOOTH.md`, as built).

What changed:
- A launch job, `distro/bluetooth/launch/bluetooth` (`service x-vnd.Haiku-bluetooth_server`, `no_safemode`, `legacy`), installed in `system/non-packaged/data/launch` of the regular image only by `apply-bluetooth.py`. launch_daemon starts it at boot and again after it stops.
- `/boot/system/settings/bluetooth` is root's alone, mode 0700 (`r5_bluetooth_settings_path()`; it also resets a folder an earlier build left 0775). `r5_radio` is 0600. The pairing keys moved there too (`paired_devices`, 0600), one set for the whole computer instead of the settings of whoever started the server. Keys in the old place are not moved: pairing does not work before step 4.
- Login's group rights for that folder (added in step 3a) are removed again.
- `BluetoothController` asks launch_daemon (`BLaunchRoster::Start()`) when the server is not running; `BRoster::Launch()` would start a second server as the person signed in.
- The sender check of the switch stays. A Stop in Haiku's old Bluetooth program now only restarts the service.
- `run-qemu-smoke.sh` logs whether `bluetooth_server` runs before the test starts anything, and the folder's rights.

Tested: built with `scripts/build-locked.sh` (`jam_exit=0`, `build_s=227`, no warnings in the changed files). QEMU (KVM), own image copy: `bluetooth_server` runs before the test job starts anything (team 59, started at boot), `bluetooth_server: started, 0 radios`; the page shows it; `bt_server_smoke_test: radio switch ok`, `ok (0 crashes)`, `bt_l2cap_abi_test: ok`; `/boot/system/settings/bluetooth` is `drwx------` and `r5_radio` `-rw-------`, owner uid 0 (named `user` before the first Sign in). Logs: `generated/bluetooth/qemu-service/`.

Not tested: a signed-in administrator or a standard account using the switch (the test job runs as uid 0; VirtualBox), a real radio, a keyboard at Sign in (step 4), and the minimum image. ARM64 and RISC-V 64 were not built or tested.

## 2026-11-16 - USB 2.0 (EHCI): no unaligned pointer into a packed descriptor

Problem: GCC warned `-Waddress-of-packed-member` in `EHCI::CreateDescriptor()` (`ehci.cpp`): `fStack->AllocateChunk(&result->buffer_log, ...)` passes the address of a member of the packed struct `ehci_qtd` as `void**`. The member is at offset 56 (8-aligned), so it is harmless on x86_64 today, but it would become an unaligned pointer on ARM64 if the struct layout ever moved. Seen in a Bluetooth build log; no Haiku ticket.

What changed: `distro/kernel/src/add-ons/kernel/busses/usb/ehci.cpp` (already a copy, installed by `scripts/apply-kernel-bugs.py`) allocates into a local `void* bufferLog` and then assigns `result->buffer_log`. Marked as an R5 MIT snippet. No other place in the file takes the address of a packed member. No functional change.

Tested (16 Nov 2026): built with `scripts/build-locked.sh` (`jam_exit=0`, `mesa_exit=0`); `ehci.o` was recompiled and the build log has no `address-of-packed-member` warning. QEMU (KVM) on an own copy of `r5-os.image`, with an EHCI controller carrying a USB keyboard, a USB tablet and a USB stick (480 Mb/s): `usb ehci: successfully started the controller`, the stick answered inquiry and capacity (`usb_disk` published `disk/usb/0/0/raw`), the first-boot window appeared, and two Down keys from the USB keyboard moved the language list from English to Esperanto.

Not tested: real EHCI hardware, ARM64 (not built), large transfers to the stick (it had no file system).

## 2026-11-16 - Bluetooth step 3a: libr5bt.so and the Bluetooth page in Settings

Problem: Settings had only a launcher row for Haiku's old Bluetooth program, and there was no shared R5 Bluetooth code for a page, a program or a Deskbar item (`docs/BLUETOOTH.md`, step 3a).

What changed:
- **`libr5bt.so`** (`distro/bluetooth/lib`, MIT, header `<R5Bluetooth.h>` in `headers/os/interface/`): `BluetoothView` (a `BCard` summary with `R5_GLYPH_BLUETOOTH` and the radio count, a box whose title is the Bluetooth switch, the devices nearby with Scan and `r5_level_glyph_draw(R5_LEVEL_SIGNAL)` bars), `BluetoothController` (a `BLooper`; every server request has a 2-second timeout; it starts `bluetooth_server` once and does not restart it after it stops), `BluetoothState`, `BluetoothRadioInfo`, `BluetoothDeviceInfo`. The scan follows Haiku's InquiryPanel (`DiscoveryAgent::StartInquiry()`, a `DiscoveryListener`). Regular image only, because it needs `libbluetooth.so`.
- **Settings:** Devices → Bluetooth ("Find Bluetooth devices nearby"), first under Devices by name, replacing the launcher row in `LegacyPages.cpp`. Only the switch waits for the lock: the page keeps `RequiresAdmin()` false and enables the switch on `kMsgRefreshPage` through `AdminChangeAllowed()`. Written down as an exception in `docs/SETTINGS.md`. The old Bluetooth program stays installed.
- **The switch (`bluetooth_server`)**, choice made for the owner: HCI has no power off. Off writes Write Scan Enable `0x00` to every radio (also a radio added later), refuses inquiry, periodic inquiry, Create Connection, Remote Name Request, a non-zero Write Scan Enable and `BT_REQ_CREATE_CONN` (`B_NOT_ALLOWED`), and rejects incoming connection requests (reason `0x0D`). It is kept in `B_SYSTEM_SETTINGS_DIRECTORY/bluetooth/r5_radio`, written by the server through a temporary file and a rename. New messages `BT_MSG_R5_GET_RADIO` and `BT_MSG_R5_SET_RADIO`.
- **libbluetooth:** additive `int8 RemoteDevice::GetRSSI()` (Haiku ticket [#1916](https://dev.haiku-os.org/ticket/1916) asks for this; left open until it is seen on a real radio). Bug, also in Haiku: both `RemoteDevice` constructors left `fRSSI` and `fFriendlyNameIsComplete` unset, so `GetFriendlyName()` could skip asking the device.
- **Tests:** `bt_server_smoke_test` now turns the switch off, reads it back, checks that a connection is refused, and turns it on again. `run-qemu-smoke.sh` takes `SETTINGS_PAGE=<id>` (opens that page and logs whether Settings and `bluetooth_server` still run 30 s later) and `SHOTS="<s> ..."` (screendumps over its own monitor socket).
- **Docs:** `docs/LIBR5.md` ("Bluetooth Kit"), `docs/SETTINGS.md` ("Bluetooth"), R5Book `docs/r5book/bluetooth-kit.html` with a QEMU screenshot, `docs/BLUETOOTH.md` (as built).

Review: read twice. The first read moved the scan-off write after the radio is brought up (`Launch()`), restored the switch when a click arrives while it is locked, stopped re-sending an unchanged state every 3 seconds, and found that Settings would turn the page's bold titles plain (the page now gives them `r5_settings_bold_font()`). Checked and harmless: `bluetooth_server` hands out each radio to any number of callers (`Available()` is always true). The second read found the uninitialized `RemoteDevice` fields.

Tested:
- Built with `scripts/build-locked.sh` three times, last `jam_exit=0`, `build_s=194`, no warnings in the changed files.
- QEMU (KVM), own copy of that image, page opened by a launch job: Bluetooth is the first item under Devices, the page shows "0 radios" (screenshot `docs/r5book/img/bluetooth-page-qemu.png`); 30 s later `Settings` and `bluetooth_server` both still run; syslog `bluetooth_server: started, 0 radios`, `radio switch off`, `radio switch on`; `bt_server_smoke_test: radio switch ok`, `ok (0 crashes)`; `bt_l2cap_abi_test: ok`. Logs: `generated/bluetooth/qemu-step3a/`.

Not tested: a real radio (no scan list, no device found, no signal bars, no rejected incoming connection, radio name and address); the VirtualBox scan list waits for hardware. The gray switch under a closed lock (needs a standard account). Clicking the switch by hand. ARM64 and RISC-V 64 were not built or tested.

Owner's review (16 Nov 2026), fixed in this PR:
- **Mistake: the switch could not be saved after Sign in.** `bluetooth_server` has no launch job; `BRoster::Launch` runs it as the person signed in (uid ≥ 1000), and `/boot/system/settings` is root's, so `create_directory()` failed and the switch went back. The QEMU test hid this: its launch job ran as uid 0. Login's `refresh_machine_settings_access()` now treats `/boot/system/settings/bluetooth` like `network` (root, group `admin`, writable for the group, for everyone during a grant), and the server writes `r5_radio` as 0664. Not uid 0 mode 0700 as `docs/BLUETOOTH.md` section 4 says; that needs the server to run as uid 0, which is the owner's choice.
- **The server did not check who sent `BT_MSG_R5_SET_RADIO`.** It now carries it out only for uid 0, a member of group `admin`, or a team with a grant in `/boot/system/settings/r5-machine-unlock` (the rule of Login's `sender_may_change()`), else `B_NOT_ALLOWED`.
- **The Settings window could wait on libbluetooth.** The view stopped the controller with `Lock()` and `Quit()` on the window thread; `Lock()` waited while the controller was in a libbluetooth call without a timeout, and the destructor cancelled a scan with one. The view now sends `B_QUIT_REQUESTED`.
- **The minimum image.** Settings linked `libr5bt.so`, which only the regular image has. The page is now the add-on `settings_bluetooth` (regular image only); Settings itself does not link it.
- **Radios by `hci_id`.** The plain acquire hands radios out in turn: a known radio handed out again leaked a `LocalDevice`, and a radio replaced within one poll (same count) was missed. `BT_MSG_R5_GET_RADIO` now lists the `hci_id`s and the controller acquires only new ones.
- **Signal bars.** `DiscoveryListener` reports only the first answer of an address; a repeat with a stronger signal kept one bar. A filter on the listener now reports every answer.

Tested after the review: built with `scripts/build-locked.sh` (`jam_exit=0`, `build_s=247`, `settings_bluetooth` linked, no warnings in the changed files). QEMU (KVM), own image copy, page opened by a launch job: the add-on page is still first under Devices and shows "0 radios", Settings and `bluetooth_server` still run 30 s later, `bt_server_smoke_test: radio switch ok`, `ok (0 crashes)`. That launch job runs as uid 0, so it does not show the fix for a signed-in administrator, the refusal of a non-administrator sender, or Login's new directory rights: not tested. Neither are the minimum image, a radio replaced within one poll, or the window no longer waiting (no radio in QEMU).

Limits: device names are only what a device sent in the inquiry. Found, not fixed (older than this change, needs the owner's choice): the minimum image has Settings but not `libr5wifi.so`, which Settings links, so the runtime loader cannot start Settings there (read from the image definition, not booted).

## 2026-11-16 - Bluetooth: review fixes for steps 0 to 2 (#4286, #4288, #4291, #4292)

Problem: two owner reviews of the merged Bluetooth steps found crashes, kernel use-after-free, leaks, hangs and secrets in the log.

What changed:
- **L2CAP signalling (`l2cap_signal.cpp`, `l2cap_internal.h`).** A command identifier holds a socket reference; who takes the identifier out of the table now owns it (`l2cap_take_command_ident()`, `l2cap_claim_command_ident()`), so the receive thread and a waiting thread never both release it. An answer takes its identifier before it is checked, so a too-short or truncated answer now wakes the waiting `connect()` or `shutdown()` (`_HandleBadResponse()`) instead of leaving it blocked with the identifier and reference leaked. A pending Connection Response and a configuration continuation keep the identifier for the next answer (before, the second answer was dropped and `connect()` hung). A Configuration Response with unknown or malformed options closes the channel and frees the identifier. A Configuration Request with an unknown option leaked its reject buffer. Command Reject read its data from the next command in the packet.
- **The dispatcher loop.** The review said a zero-length command spins it. Read against `net_buffer.cpp`: every round removes the 4 header bytes first, so that input does not hang it, and it was not reproduced. The loop now stops anyway when a round consumes nothing.
- **`L2capEndpoint`.** A failed or interrupted wait in `Connect()` and `Shutdown()` gives back its identifier and reference (unless an answer took them) and closes. A refused connection went on into configuration (a missing `return`). A Command Reject during configuration or disconnection left the waiter blocked. `L2capEndpointManager::Disconnected()` set the state without the endpoint lock and woke nobody; it now locks each endpoint outside the channel lock (`Connect()` takes them the other way round) and wakes it.
- **`l2cap.cpp`, high.** `interface_address` points at a plain struct inside `HciConnection`; freeing a buffer with it set called `ReleaseReference()` on it. Every early free (fixed channels, unknown CID, wrong length) did that. It is now taken off first.
- **HCI module (`bluetooth.cpp`, `hci_assemble.h`).** `PostCommand()`, `PostACL()` and `PostSCO()` keep the device list lock through the driver hook, so an unplug cannot delete the device in between. `PostACL()` now always owns the buffer (it freed part of it on some errors and its caller freed it again). `HciPacketHandler()` returns `B_OK` after dropping a bad packet: any other value ended the kernel receive thread for the rest of the boot. A failed header read no longer passes a header-only packet up.
- **`h2generic` command timeouts (`h2command.h`, `h2generic.cpp`, `h2transactions.cpp`).** The answer check assumed one whole event per USB transfer. An event whose length is a multiple of the packet size has no short packet after it, so events share transfers and one can end in the next; then an answered command timed out anyway, or a late answer went up. The event stream is now followed across transfers (`h2_event_stream_filter()`), each event judged from its first bytes, a late answer removed whole. A failed send frees exactly its own slot (it freed the oldest slot of that opcode). A full tracker reports the command it gives up on at once.
- **`bluetooth_server`.** Events are checked against what the port delivered, and the counted events (Inquiry Result, with RSSI, Extended, Return Link Keys, Number of Completed Packets) against their counts; a count of 255 read past the 260-byte buffer. `Disconnect()` and `CancelConnection()` crashed on a missing, short or unknown address; `ConnectionComplete()`, `DisconnectionComplete()` and `AuthComplete()` on an unknown device. Link keys and the pairing passkey are no longer logged. The paired-devices file (all link keys) was created 0644; it is now 0600, written through a rename, and saved on every new key instead of only when the radio goes away.
- **Docs (#4292).** `docs/r5book/icons-kit.html` lists `R5_GLYPH_BLUETOOTH` and documents `r5_level_glyph_draw()`; `docs/LIBR5.md` has a "Level glyphs" section and says `DrawWiFiSignalBars()` needs `libr5icons.so`.

Not done, needs the owner: the review asks to move the pairing keys to `/boot/system/settings/bluetooth/` (uid 0, mode 0700). `bluetooth_server` has no launch job, so `BRoster::Launch` runs it as the person signed in (read from the code, not tested), who cannot write there; the keys stay in that person's settings, now 0600. Two radios still share one key file.

Manual SMAP review: no new user-memory access in the kernel. The new kernel code reads net_buffers, a kernel array and the HCI connection table; `user_memcpy` in the h2generic ioctl is unchanged.

Tested:
- `scripts/fuzz-bt.sh hci 60`: `hci_fuzz: 60s 0 crashes (106821 rounds)`; the target now also runs the event stream filter (random events cut and run together; every kept event out unchanged, each judged once) and the tracker's new slot calls. `scripts/fuzz-bt.sh l2cap 60`: `l2cap_fuzz: 60s 0 crashes (5203847 rounds)`.
- Built with `scripts/build-locked.sh`: `jam_exit=0`, `build_s=208`, no warnings in the changed files.
- QEMU, KVM, `-cpu host,+smap,+smep`, own image copy, one boot: `enable SMEP`, `enable SMAP`, no panic; `bluetooth_server: started, 0 radios`, `bt_server_smoke_test: ok (0 crashes)`, `bt_l2cap_abi_test: ok`.

Not tested: everything that needs a radio or a remote device (L2CAP answers, connect timeouts, unplug during a send, split events from a real controller, pairing and the key file). ARM64 and RISC-V 64 were not built or tested.

## 2026-11-16 - GPU compositor: VirtualBox desktop after a resize

Problem: in VirtualBox the M11 compositor (on Lavapipe) left a broken desktop after a display change: the wallpaper sheared with horizontal seams, white squares where the pointer and icons are, no Deskbar. With `gpu_compositor false` the same image was normal. It also happened on a fresh start, because the Guest Additions (`VBoxTray`) set the display to the window size after sign-in.

Cause (shown with logs, `generated/m11-vbox/README.md` in commit `15e9ff01d3`; the logs, screenshots and patch named in this entry are only in that commit, they were taken off `main` afterwards to keep the tree small): the compositor waits one refresh period between frames, from `pixel_clock`, `h_total` and `v_total` of the current mode. After `VBoxTray` sets a mode the vboxvideo mode has pixel clock 60 and totals equal to the visible size, which the formula reads as one frame per 15.5 s at 1437x649 and 29.5 s at 1920x922 (syslog `compose period unknown: pixel clock 60 kHz, total 1023 x 767`). The compose thread slept that period while it held the compose slot, and `SetMode` takes that slot first. Timed logs: `SetMode guard after 23423 ms`, then 15500, 15474, 29177 ms for the next requests; in the VirtualBox log the host followed a size hint after 5 to 30 s instead of about 20 ms. Meanwhile the screen kept the old mode's pixels, read by VirtualBox with the new line length (the shear). A frame dump showed app_server's own pitches were right at every step (back, front and frame width x 4), and the guest front buffer was right once a frame was presented. The second suspect (how the frame buffer of vboxvideo is mapped, stride or format) is ruled out by those dumps; the first (the compositor does not handle a mode change) was only true through this wait.

What changed:
- `distro/app_server/compositor/compose_period.h` (new, MIT): the period from the timing, and 0 (no period: compose as soon as damage arrives) when it is outside 1 ms to 50 ms (1000 Hz to 20 Hz). `Compositor::_UpdatePeriod()` uses it and logs the rejected timing once.
- `Compositor::_ComposeLoop()`: the wait for the next period is now before the compose slot is taken, so a mode change never waits for it.
- `Compositor`: one line per frame size change, `frame follows the screen <w>x<h>, period <us> us`.
- `scripts/apply-app-server.py` copies the new header.
- Tests: `scripts/test-compose-period.cpp` (host; real 60 and 144 Hz modes give their period, the VirtualBox timing and a missing timing give none, the 20 Hz bound). Stick check `m11_mode` in boot 3 (Lavapipe): changes the mode with `screenmode` and back, each change must return within 3 s, and the frame must follow twice.

Mistake on the way: the first fix (repeat the whole picture 0.25, 1 and 3 s after a mode change) was built on the guess that VirtualBox missed the first full copy. It made the series worse, and the timed logs then showed the 15 s wait. It was removed before this commit; the patch is kept in `generated/m11-vbox/`.

Tested (16 Nov 2026, Europe/Amsterdam):
- `g++ -std=c++17 scripts/test-compose-period.cpp`: `ok compose period`.
- Built with `scripts/build-locked.sh` (`mesa_exit=0`), image copied under the build lock.
- VirtualBox 7.2, VM `R5OS-comp`, fresh VDI, default settings (compositor on Lavapipe, `no render node`): first-boot prompt, sign-in, then size hints 1437x649, 1920x923, 1280x720, 1601x899 and the window's own follow-up hints (it shrinks by one pixel per step). All eight screenshots normal (`generated/m11-vbox/fix-run/`); the host followed every hint within 10 to 55 ms. Before the fix the same series was broken (`series-grid.png`, `on-run4/`); with `gpu_compositor false` it was normal (`off-run-grid.png`).
- QEMU (KVM, std VGA, Lavapipe), own image copy: a planted job changed the mode to 1280x800, 800x600 and 1024x768; each `screenmode` returned in 0 s, the periods were 13334 and 16666 us, and the screendumps are normal (`qemu-grid.png`).

Tested later on 16 Nov by the owner: dragging the VirtualBox window by hand in `R5OS-comp` (the fix-run disk); the desktop stayed right during and after the drag.

Not tested: the stick check `m11_mode` has not run (it needs the 5625U boot 3); its `check` change only passed `sh -n`. RADV and the 5625U are unchanged by this in behaviour except that the period wait moved out of the compose slot. Every first compose after a mode change in VirtualBox still logs `compose late 100 ms` (Lavapipe on two virtual CPUs); not looked into. ARM64 and RISC-V 64 not built.
## 2026-11-16 - Icons: one place for signal and battery symbols (Bluetooth step 2)

Problem: Bluetooth needs the same signal symbol as Wi-Fi, and a battery symbol, but the Wi-Fi bars were an inline function in `R5WiFiGlyphs.h` that only Wi-Fi could use (`docs/BLUETOOTH.md`, step 2). Done overnight while the owner slept.

What changed:
- `libr5icons.so`: `r5_level_glyph_draw(view, which, frame, level, foreground, background, style)` with `R5_LEVEL_SIGNAL` (four rising bars) and `R5_LEVEL_BATTERY` (body, cap, four segments; the outline stays in the full color so an empty battery still shows), styles normal, disabled and outline. The signal geometry and colors are those of the old `DrawWiFiSignalBars()`.
- New line glyph `R5_GLYPH_BLUETOOTH` (7), the rune, for the Bluetooth page of step 3a.
- `DrawWiFiSignalBars()` calls `r5_level_glyph_draw()`. `libr5wifi.so` and NetworkStatus link `libr5icons.so`.
- Bug: `r5_glyph_bitmap()` refused every glyph after `R5_GLYPH_LOG_OUT`, so a new glyph would have given NULL; the bound is now the last glyph.
- `docs/ICONS.md` ("Level glyphs", the new glyph row) and `docs/LIBR5.md`.
- `r5_level_glyph_test` (`/system/bin`, added by `apply-icons.py`): the old function, copied unchanged, and the new call drawn into bitmaps for 6,552 signal cases (13 widths from 4 to 40, 8 heights from 4 to 39, levels −1 to 5, three styles, three color pairs), compared byte for byte; the battery and the Bluetooth glyph must draw something.

Deviation from the plan: the pass check is this test, not before-and-after screenshots. QEMU has no Wi-Fi adapter, so the list and Deskbar show no bars, and the desktop sits behind Sign in.

Review: read twice. The second read found that two blank bitmaps compare equal, so a failed draw would have passed the test; it now fails when the old code drew nothing for a lit level. It also fixed an `int32`/`size_t` comparison in the test.

Tested: built with `scripts/build-locked.sh` (`jam_exit=0`, `build_s=182`, no warnings in these files). QEMU (KVM), own copy of that image, one boot: `r5_level_glyph_test: ok (6576 cases)`, `exit 0` (`generated/bluetooth/qemu-step2/`).

Not tested: the Wi-Fi list and the Deskbar replicant on a real adapter (5625U or X1); the battery and Bluetooth glyphs by eye. ARM64 and RISC-V 64 were not built or tested.
## 2026-11-16 - Bluetooth step 1b: L2CAP in distro/, a safe signalling parser, connection details

Problem: a remote Bluetooth device could hang or crash the L2CAP layer, and the kit and server had memory bugs. Step 1b of `docs/BLUETOOTH.md` copies `l2cap` into `distro/`, adds fixed channels, incoming accept and one additive `libbluetooth` method. Done overnight while the owner slept; choices are written down below and in the plan.

What changed:
- **L2CAP signalling** (`l2cap_signal.cpp`): the dispatcher checked a command's length before removing its 4 header bytes, so a command up to 4 bytes too long passed, `remove_header()` failed, the size stayed the same and the loop never ended (a remote could stall the kernel thread). `l2cap_parse.h` (no kernel dependencies) now decides per command: handle, reject as too short for its code (Command Reject, not understood), or stop the packet. A Connection or Disconnection Response with an unknown identifier dereferenced a NULL endpoint. Configuration options are copied out and walked within the command; a short value left the rest uninitialized, a failed `create()` was not checked, and a response with unknown options leaked its reject buffer. Command Reject read its data with the wrong length. The early returns leaked the buffer.
- **L2CAP receive** (`l2cap.cpp`): the module owns the buffer (`acl.cpp` does not free it) but leaked it on every error, panicked on a signalling packet without a connection, and used the connectionless header unchecked.
- **Fixed channels** (owner's plan said "add"; built differently, open to change): ATT `0x0004`, LE signalling `0x0005`, SMP `0x0006` and `0x0007` are received and dropped with a trace instead of `ECONNRESET` and a leak. No LE link exists before step 6 asks for LE events, and their socket interface is best designed with its user (GATT and SMP in `bluetooth_server`), so step 6 adds it. `docs/BLUETOOTH.md` says so.
- **Incoming accept** already worked (bind, listen, accept). Bind now checks the whole PSM rule (odd, bit 8 clear; Core 6.0, Vol 3, Part A, 4.2). A child socket that got no channel stayed pending forever; it is aborted now, as TCP does.
- **libbluetooth:** additive `status_t RemoteDevice::GetConnectionDetails(bt_connection_details*)` (state, transport, HCI link type, encryption, handle, radio; a `size` field so the struct can grow), answered by `BT_REQ_CONN_DETAILS` in `bluetooth_server`. `GetConnectionState()` sent no `hci_id`, so every answer was DISCONNECTED; it does now. `Connect()` let `GetProperty()` write 32 bits into a `uint16` and a `uint8` on the stack. `Connect()`, `CancelConnection()`, `Disconnect()` and `GetConnectionState()` dereferenced a NULL messenger or owning radio. `RemoteDevice.cpp`, `RemoteDevice.h` and `bluetoothserver_p.h` are now in `distro/bluetooth/`.
- **Server** (found from compiler warnings of this build): `LoadRemoteDevices()` let `FindData()` write a pointer into the link key instead of copying it, so a paired device lost its key whenever the server restarted. `HandleAcquireLocalDevice()` wrote an 8-byte pointer into a 6-byte `bdaddr_t` on the stack. `CreateConnection()` used an unchecked address, added a known device to the list twice, read `record` uninitialized, and wrote a packed member through a pointer.
- **Plan** (`docs/BLUETOOTH.md`): which HCI events each step needs. After a reset the Event Mask is bits 0 to 44 (Core 6.0, Vol 4, Part E, 7.3.1). Steps 1a to 3b and 5 need nothing more; step 4 needs the Secure Simple Pairing events (bits 48 to 53, 58, 59), so `bluetooth_server` sets the Event Mask in step 4; step 6 adds LE Meta (bit 61) and the LE Event Mask, as the owner chose.
- **Tests:** `scripts/fuzz-bt.sh l2cap` walks random and well-formed signalling packets the way the dispatcher does. `bt_l2cap_abi_test` (`/system/bin`) binds and listens on PSM `0x11`, `0x13`, `0x19`, checks `EADDRINUSE` and `EINVAL`, and checks `GetConnectionState()` and `GetConnectionDetails()`. `run-qemu-smoke.sh` runs it and takes `SRC_IMAGE`.

Manual SMAP review: no new user-memory access in the kernel; the L2CAP changes read only net_buffers (`read()`, header readers) and a kernel `malloc()` copy of the options. The kit and server changes are userland.

Review: every change was read twice (owner, 16 Nov). The second read found that `bt_connection_details` sat inside `namespace Bluetooth` while the header imports only `RemoteDevice`, so the ABI test did not compile; the jam confirmed it, and the struct now sits outside the namespace like `bdaddr_t`.

Tested:
- `scripts/fuzz-bt.sh l2cap 60` in WSL: `l2cap_fuzz: 60s 0 crashes (6242198 rounds)`. With the option bound check removed in a copy, it stopped at once (`check failed: option value inside`).
- Built with `scripts/build-locked.sh`, `jam jobs=12`: `jam_exit=0`, `build_s=179`, no warnings left in the Bluetooth sources.
- QEMU, KVM, `-cpu host,+smap,+smep`, own copy of that image, one boot: `enable SMEP`, `enable SMAP`, no panic; `bluetooth_server: started, 0 radios`, `bt_server_smoke_test: ok (0 crashes)`, `bt_l2cap_abi_test: ok`. Logs: `generated/bluetooth/qemu-step1b/`, `generated/bluetooth/fuzz-l2cap.log`.

Not tested: no radio, so no real L2CAP connection, no incoming connection from a device, no link key reload after pairing. ARM64 and RISC-V 64 were not built or tested.

## 2026-11-15 - Bluetooth step 1a: HCI command timeouts, safe reassembly, HCI fuzzer

Problem: a radio could stop the kernel, and a silent radio left programs waiting forever. `hci/bluetooth.cpp` `Assemble()` panicked on an event header split over two transfers and on every event that arrived in pieces, looped forever on an SCO packet (it consumed 0 bytes), and did not check the ACL buffer allocation. No HCI command had a timeout. Reading the code turned up more bugs in the same files (owner, 15 Nov: fix what you find).

What changed:
- **Reassembly:** `distro/kernel/.../bluetooth/hci/hci_assemble.h` (MIT, no kernel dependencies). Every byte is consumed: a split header is collected first, a split packet is appended, a piece with several packets is split; a packet that cannot be stored is dropped. `Assemble()` drives it with net_buffers.
- **Command timeout:** `h2generic/h2command.h` and `h2generic.cpp`. Every command from `ISSUE_BT_COMMAND` is noted before it is sent. Without a Command Complete or Command Status for that opcode within 2 s (Linux `HCI_CMD_TIMEOUT`), a kernel thread logs `command 0x.... got no answer in 2000 ms; reporting status 0x1f` and posts a Command Status with 0x1F (Unspecified Error) for it; a real answer that comes later is dropped and logged (owner's choice, 15 Nov). The thread posts by HCI id and never touches a `bt_usb_dev`; open and close clear the radio's commands. Commands that the kernel sends itself (`submit_nbuffer`) are not tracked.
- **Not in this step (owner, 15 Nov):** the Event Mask and LE Event Mask. An HCI Reset from the kit (`LocalDevice::Reset()`) clears what a driver sets, so step 6 sets them in `bluetooth_server`. `docs/BLUETOOTH.md` is updated.
- **Bugs fixed in `hci/bluetooth.cpp`:** the device list is a recursive lock, held by the RX thread while a packet is posted and by `UnregisterDriver()` (a use-after-free window), which now also frees half-assembled packets; `PostACL()` leaked a frame when the header did not fit and wrote the ACL header in host order; `PostCommand()`/`PostACL()` no longer panic on NULL; the module put `NET_STACK_MODULE_NAME`, which it never got (init failure and uninit); the `bt: bluetooth_std_ops: Connection Thread error` logged on every boot is gone (that thread was never started).
- **Bugs fixed in `h2generic`:** `ISSUE_BT_COMMAND` passed the caller's size to `alloca()`, returned with `bdev->lock` held when the copy failed, and did not check `snb_fetch()`; commands are now 3 to 258 bytes, copied into a fixed buffer. A failed submit leaked its buffer. `submit_nbuffer()` panicked on an unknown packet type. A received event counted as `successfulTX`.
- `BT_UP` logs `h2generic: controller ready (<device>)`, the VirtualBox pass line of step 1a.
- **Fuzzer:** `scripts/fuzz-bt.sh hci [seconds]` builds `scripts/bt-fuzz.cpp` with ASan and UBSan against both headers (`scripts/bt-host` has the host types). Well-formed events, ACL and SCO cut at random places must come out once and unchanged; random bytes, unknown types and failing storage must not fault or hang; the tracker must pass, time out and drop as specified.
- `distro/bluetooth/tests/run-qemu-smoke.sh`: `SMAP=1` adds SMAP and SMEP to the guest CPU and prints the SMAP and panic lines of the serial log.

Manual SMAP review: the only user memory is in `device_control`. `ISSUE_BT_COMMAND` copies with `user_memcpy` into a 258-byte kernel buffer (with `IS_USER_ADDRESS` checked before, as it was); `GET_STATS` and `GET_HCI_ID` are unchanged `user_memcpy` out. The reassembly, the event check and the watchdog only read kernel buffers. Lock order checked: the RX path takes the device list, then at most `dev_table_sem` (`fetch_device`); nothing takes them the other way round.

Tested:
- `scripts/fuzz-bt.sh hci 60` in WSL: `hci_fuzz: 60s 0 crashes (193528 rounds)`. With an overread planted in a copy of `hci_assemble.h`, ASan stopped it at once (`heap-buffer-overflow`), so the harness sees that class of bug.
- Built with `scripts/build-locked.sh` (`jam_exit=0`, `mesa_exit=0`, no warnings in these files).
- QEMU, KVM, `-cpu host,+smap,+smep`, own copy of that image, one boot: serial `enable SMEP`, `enable SMAP`, no panic; syslog `loaded driver .../h2generic`, `bluetooth_server: started, 0 radios`, `bt_server_smoke_test: ok (0 crashes)`, and no "Connection Thread error".

Mistakes on the way: the script that moved `Assemble()` turned three `\n` escapes into line breaks; the first jam stopped on them (fixed in its own commit).

Not tested: no radio. The timeout, the late-answer drop, split events and ACL from a real controller, and `h2generic: controller ready` need the passed-through MT7922 in VirtualBox, which takes Bluetooth from Windows and waits for the owner's yes. ARM64 and RISC-V 64 were not built or tested.

## 2026-11-15 - Build: jam uses every core

Problem: `scripts/jam-r5-raw.sh` ran `jam -q @r5-raw` without `-j`, so jam ran one job at a time while WSL has 12 cores.

What changed: jam now runs with `-j$(nproc)`; `R5_JAM_JOBS` overrides it (for example `R5_JAM_JOBS=1` to read one error without the output of other jobs mixed in). The log shows `jam jobs=<n>`.

Limits: not timed yet; the first build with it shows the gain. A worktree gets it only after it merges origin/main. With `-q` jam still stops at the first failure, but lines of parallel jobs can interleave in the log.


## 2026-11-15 - Desktop: no Quick Tour and User Guide links

Problem: a new desktop showed Haiku's Quick Tour and User Guide links. They introduce Haiku, not R5, and are not needed to start.

What changed: `distro/rest/build/jam/OptionalPackages`, a copy of Haiku's file with one SPDX-Snippet: the two `AddSymlinkToHaikuImage home Desktop` lines are gone, so the administrator's image home no longer gets them. `distro/users/AccountAdmin.cpp` `ensure_desktop_links()` no longer creates them for new accounts (Home stays). `apply-rest-native.py` copies the file; no script change.

Limits: the programs and the documentation stay installed (`quicktour`, `userguide` in Terminal; Help links in apps still work). Existing installs keep the links until the user removes them. Removing the packages is a later step, after checking which apps link to the guide. No What's new section yet; it goes into the next build's section.


## 2026-11-15 - Painter: semi-transparent fills no longer write random alpha (a bug also in Haiku)

Problem: Painter's `blend_line32()` (`drawing_support.h`), used for `B_OP_ALPHA` fills of whole rows (`_BlendRect32()`, the alpha overlay modes on runs of 4 pixels or more), built the row in a temporary buffer and never set its alpha byte, so the copy back wrote stack memory into the destination's alpha. On screen it does not show, but a `B_RGBA32` offscreen bitmap is read by programs, alpha included. Found by the M12 compare set (`draw-compare alpha-pixel-overlay-rect`: equal colour, Painter's alpha 0 or 30).

What changed: `distro/app_server/drawing/drawing_support.h`, a copy of Haiku's header with one SPDX-Snippet: the row keeps the destination's alpha. `apply-app-server.py` copies it.

Tested: built with `scripts/build-locked.sh` from this branch, `jam_exit=0`; the fix itself was seen in M12's compare set in QEMU (`alpha-pixel-*` operations equal after it).

## 2026-11-15 - Bluetooth step 0: bluetooth_server in distro/, six fixes, a smoke test

Problem: `bluetooth_server` came only from `haiku/`, and a review found six bugs (`docs/BLUETOOTH.md`, step 0). A connection-state request for an unknown radio or address got no reply or dereferenced NULL; a missing or short `bdaddr` was read anyway; the port listener thread used the local device list while the application thread changed it; stop-watching never matched; `DeviceManager` leaked per device, its looper never ran (so a radio plugged in later was never seen), and a removed radio was ignored; the SDP server leaked every client descriptor.

What changed:
- `distro/bluetooth/server/` is `haiku/src/servers/bluetooth/` with the fixes as MIT snippets (first commit the copy as it is, then the fixes). `scripts/apply-bluetooth.py` only copies it and the test into the tree and adds the Jam and `SYSTEM_BIN` lines; `apply-overlay.sh` runs it.
- One `BLocker` (`fDevicesLock`) over `MessageReceived()` and over the HCI event dispatch (`DispatchToDevice`), for the local devices, their remote devices and the watchers. Not the looper lock: `QuitRequested()` waits for the listener thread with that lock held.
- `BT_MSG_GET_REMOTE_DEVICES` and `BT_REQ_CONN_STATE` always reply; an unknown radio or address answers `DISCONNECTED` with an error status. `ServerRemoteDevice::conn_state` starts `DISCONNECTED`. `libbluetooth` is unchanged.
- `bdaddr` is checked for presence and size (`_FindAddress`), also when paired devices are loaded. A radio with an invalid hci id is deleted, not launched.
- Stop-watching matches the messenger by value and deletes it; `NotifyWatchers()` deletes invalid watchers and sends with timeout 0.
- `DeviceManager::LoadState()` runs the looper; `AddDevice()` uses stack objects; `B_ENTRY_REMOVED` sends `BT_MSG_REMOVE_DEVICE` with the device path, and the server finds the radio by the path it was opened from.
- `SDPServer` closes each client and checks descriptors with `>= 0`.
- The server logs `bluetooth_server: started, N radios` after the radios present at start are added.
- `bt_server_smoke_test` (`/system/bin`, MIT) starts the server and sends a connection state for an unknown radio, a short and a missing `bdaddr`, remote devices of an unknown radio, a removal and a stop-watching that match nothing; every request with a reply must get one. `distro/bluetooth/tests/run-qemu-smoke.sh` runs it in QEMU on an own copy of `r5-os.image`.

Tested: built with `scripts/build-locked.sh` in WSL (`jam_exit=0`, `mesa_exit=0`; `bluetooth_server` and `bt_server_smoke_test` linked, no warnings in those files). QEMU, KVM, headless, an own copy of that image with a launch job, one boot: the syslog has `bluetooth_server: started, 0 radios` and `bt_server_smoke_test: ok (0 crashes)`, the test log `exit 0`. Not run: a second boot through the fixed read-back of `run-qemu-smoke.sh` (another session was jamming; the same files were read back by hand with `bfs_shell cp`). QEMU has no Bluetooth hardware: no radio, pairing, hot-plug or removal was tested. ARM64 and RISC-V 64 were not built or tested.

Mistakes on the way: the first jam failed on app_server, because of files another worktree had left in the shared tree (fixed on main by `tree-owner.sh`); I stopped my second build halfway, and the apply after it stopped on an apply order that #4285 fixed.

Limits: `BT_REQ_REMOVE_DEVICE` still only removes the remote device from the list, without deleting it. The boot log line `bt: bluetooth_std_ops: Connection Thread error` comes from the kernel stack and is not touched here.

## 2026-11-15 - Build scripts: the apply works on a clean Haiku tree

Problem: after `tree-owner.sh` put the image definitions back to the Haiku `HEAD`, the Bluetooth session's apply stopped with `gfxinfo anchor missing in regular image`. `apply-radeon.py` anchors `SYSTEM_BIN += gfxinfo ;` on lines that `apply-media.py` adds, and `apply-overlay.sh` runs `apply-media.py` later. It only ever worked because the shared tree kept the lines of earlier applies, so an apply on a clean tree had never been tested. Mistake: #4283 was not tested with a full apply on a clean tree.

What changed: `apply-radeon.py` falls back to `SYSTEM_BIN += userguide quicktour welcome ;`, which is in the Haiku tree itself. `apply-settings.py` no longer inserts the Appearance add-on line in `regular` again once it has been split into the fonts and look lines; each apply left one more empty line there.

Tested in WSL on a fresh clone of the WSL Haiku tree (same `HEAD`, own lock and record): the full `apply-overlay.sh` exits 0, and a second and third apply change nothing (same diff, same new files). The doubled lines in `regular` are one per firmware file and an app in two lists, as before. Not run: jam on a clean tree; the next jam in the shared tree is the first.

## 2026-11-15 - Build scripts: an apply puts back what another worktree left in the shared tree

Problem: the build lock (below) keeps builds apart in time, but not in content. The Bluetooth session's jam stopped linking `app_server`: `AlphaMask.cpp` in the WSL tree was the M12 session's version (it calls `skia_offscreen_engine()`), copied there by M12's earlier apply, while the Skia files it needs are not on `main`. That was the limit "files that a previous branch copied into the tree stay there".

What changed: `scripts/tree-owner.sh`, called by `apply-overlay.sh` under the lock. After an apply (also a failed one) it records which paths of the tree that apply wrote: changed or new in the tree's git, with a change time after the apply began. It keeps that list and the worktree in `/home/nickr/r5os/.r5-tree-owner/`. Before an apply from another worktree it puts those paths back: a tracked file to the Haiku `HEAD` of the tree, a new file removed (and its folder if empty). Nothing else in the tree is touched; no `git clean`, no reset of the whole tree. The same worktree twice in a row puts nothing back and keeps adding to its list.

Tested in WSL on a throwaway git tree: a changed file came back as `HEAD`, a new file and its new folder were removed (also a name with a space), a local change no apply wrote stayed, and a second apply from the same worktree kept the list. Not run: an apply and jam on the real tree (the M12 build held the lock).

Limits: it works only once every worktree that builds has this change; a build with the older scripts records nothing, so its files stay for the next one. The first record for the M12 apply that was running was written by hand from the change times since that apply began.

## 2026-11-15 - Build scripts: one build at a time in the shared WSL Haiku tree

Problem: every session copies its `distro/` into the one WSL Haiku tree and jams into the one `generated.x86_64`. On 15 Nov two sessions did that at the same time: an image with a kernel and a package from two different builds stopped in the kernel (`search_module called during kernel startup`, `generic/dpc/v1`), and `r5-os.image` disappeared.

What changed: `scripts/build-lock.sh` takes an exclusive `flock` on `/home/nickr/r5os/.r5-build.lock`, shared by every worktree, and writes who holds it. `apply-overlay.sh`, `jam-r5-raw.sh` and `build-image.sh` take it; a second session waits (at most `R5_BUILD_LOCK_WAIT` s, default 2 hours) and says who is building. `scripts/build-locked.sh` runs apply and jam under one lock, so nobody can copy in between; use it instead of the two scripts one after the other.

Tested in WSL with a test lock file: a second script waited until the first ended, `R5_BUILD_LOCK_WAIT=0` gave up at once with exit 1, and a nested script with the lock held did not wait for itself. `bash -n` on all five scripts. Not run: a real jam under the lock.

Limits: the `apply-*.py` scripts run on their own (for example `apply-settings.py`) and copying `r5-os.image` for QEMU do not take the lock. Files that a previous branch copied into the tree and the current one does not have stay there (fixed by `tree-owner.sh`, above).

## 2026-11-15 - Review of the merged M11 stack (#4264): seven fixes, the rest left with a reason

Problem: a read-only review of the merged M11 diff found a weak compare-and-swap in the direct screen count, a resize rule in the VM that was broader than needed, a missing kernel mapping read as "no copies", a hung frame that quit had to wait out, a test switch read only with gpu_debug, a self-test date fallback that took an old file, and a settings rewrite that could leave no file.

What changed:
- Compositor: `DirectScreenChanged` counts down with `atomic_add`. Haiku's inline `atomic_test_and_set` is a weak CAS that returns the expected value also when it failed, which on ARM64 could resume the compositor while a `BWindowScreen` still holds the screen. The 5 s fence grace waits in 100 ms steps and stops at `fQuit`. A buffer kept because the GPU may still use it stays in the window memory count. The zero-copy test switch is read every 10 s also without `gpu_debug` (`_ReadZeroCopySwitch`). The mode guard is published and cleared with release and acquire, and cleared with the compose slot held. `Locker.h` sits in alphabetical order; the `GuardUnlock` destructor has braces.
- Kernel: `vm_resize_area` refuses a team only the shrink of a cache that a kernel area also maps; growing stays allowed. `amd_drop_copies` returns an error, so the VRAM is kept, when the kernel mapping cannot be found. Two blank lines before `gpu_cp_stopped_after_loss`.
- Stick: `check wait` counts a self-test file without a readable date only after 60 s. The copy-path run writes a new settings file and moves it over the old one, also in its trap.

Not changed, with the reason: the GPU lock stays held while `drop_copies` deletes fork copies, and the radeon_hd driver still walks the VM itself (a kernel helper is a larger change; review 4 lists it). An empty dirty region in `RebuildAndRedrawAfterWindowChange` returns before `ClippingChanged`, as Haiku returns before it rebuilds its own clipping. `ShareViewsChanged` per scroll, `ClippingChanged` per look change and the debug write test are cost only. C casts follow the surrounding GPU code.

Tested: not built and not booted; the owner asked for no jam for now. `bash -n` on `check`. The packed `check` in `mesa_radv-25.3.6-9` is the old one until the next repack (the pre-stick check catches that).

## 2026-11-15 - M12 step 1: the Skia recipe, and one typical frame on Lavapipe

Problem: M12 draws the windows with Skia (approved 15 Nov 2026, `docs/APP-SERVER-GPU-DRAWING.md`, Q1). Step 1 builds Skia from R5's own recipe and measures one frame on Lavapipe before any app_server code is written.

What changed:
- **Pin check:** Chrome's release data on 15 Nov 2026: Stable 158.0.8127.37 on Windows and Mac (early stable, 12 Nov), 157.0.8103.78 on Linux, Beta 159.0.8154.6; m158's stable date is 17 Nov. The user kept m158.
- **Recipe `distro/skia`** (MIT): `pins.sh` (Skia `chrome/m158` `707e33875fb45f2997a4d781128bec122fb777b4`, VMA 3.4.0 `eb744ea7a2`, gn `b2afae122e`), `fetch-skia.sh` (those three by hash, gn built from source with the host `g++`, none of the other `DEPS`), `build-skia.sh` (the part 1 `gn` arguments, all of them present in m158, plus the cross-build ones with their reason), `pack-skia.sh` (the build-only package `skia_devel-158.0-1`, 5282796 bytes, in `distro/packages/x86_64`; no image list names it). Build directory `/home/nickr/r5os/skia-build`, outside the Haiku tree. Compiler `x86_64-unknown-haiku-gcc` 13.3.0.
- **On top of part 1:** `target_os="linux"` (Skia knows no Haiku; only the POSIX ports), `skia_system_freetype2_include_path` (R5's `freetype-2.14.3`), `skia_use_freetype_svg=false`, `skia_use_freetype_zlib=false`, `werror=false`, and `-DSK_BUILD_FOR_UNIX`: `SkFeatures.h` falls back to `SK_BUILD_FOR_MAC` without it. Every user of the headers needs that define and `-I include/third_party/vulkan` (`skia-defines.txt` in the package).
- **One R5 patch** (approved by the user): `patches/gcc13-to-array.patch` removes two `const`s in a constant table of `SkFontHost_FreeType.cpp`, because GCC 13.3's `std::to_array` cannot build a struct with const members. Every error and fix: `distro/skia/COMPAT.md`.
- **Host test `distro/skia/test`** (MIT): `skia-frame` draws the part 7 frame (800×600, a tab, 30 lines of text in Noto Sans 12, 10 rectangles, a gradient, two 64×64 bitmaps, one scaled with filtering, six round buttons) with Graphite on Vulkan offscreen, reads it back and checks four pixels; the time is the median of 50 frames after 3 warm-up frames, each drawn, snapped, inserted and submitted with a wait. `run-qemu.sh` plants it in a copy of `r5-os.image` with a system launch job and reads the log back; no jam.
- **Documentation:** the Skia row, the recipe and "Updating Skia, step by step" in `docs/GPU-ARCHITECTURE.md`, its Licensing sentence, a row in `docs/LICENSING.md`, the Skia block in `THIRD_PARTY_NOTICES.md` and in `distro/about/licenses.txt`, and the unmodified texts `LICENSES/Skia-BSD-3-Clause.txt`, `LICENSES/skcms-BSD-3-Clause.txt`, `LICENSES/VulkanMemoryAllocator-MIT.txt`.

Tested: in WSL, `[703/703] link libskia.a`, then the host test linked. QEMU (KVM, headless, Lavapipe), a copy of the `r5-os.image` that another session jammed at 17:34 (not this branch; the test needs only the Vulkan loader, Lavapipe and the fonts), one run:
- `skia-vk: llvmpipe (LLVM 21.1.8, 256 bits) type lavapipe api 1.4.328 dualSrcBlend 1 external_memory_host yes`
- `skia: device llvmpipe (LLVM 21.1.8, 256 bits), first frame 1023542 us, min 3800 us, max 11005 us`
- `skia: m158-707e33875f ok lavapipe frame 5177 us`
The test ran at boot while the desktop was starting, on 2 virtual CPUs; the first frame includes compiling the pipelines.

Measured:
- `libskia.a` 18979230 bytes; code in it (text) 6791261 bytes.
- The host test, stripped, has 6076802 bytes of code, nearly all Skia. app_server has 1717830 bytes of code today. So app_server will grow by about 6.1 to 6.8 MB (to about 7.8 to 8.5 MB of code), once, because there is one app_server.

Two checks for later, written down only:
- Lavapipe (Mesa 25.3.6) offers `VK_EXT_external_memory_host` (measured above): step 6b is not blocked.
- Vulkan version and `dualSrcBlend`: Lavapipe 1.4.328 and 1 (measured). RADV, from the Mesa 25.3.6 source, not measured: API 1.4 for GFX8 and newer (Renoir is GFX9), `dualSrcBlend = true`; it lists `VK_EXT_external_memory_host` when `has_userptr`, which is set for every non-virtio device; whether R5's DRM library carries userptr was not checked.

Not done: arm64 and riscv64 are not built. Nothing of Skia is in app_server or in the image (steps 2 to 5). No VirtualBox run, no RADV run, no second QEMU run for the spread. The 5625U has not run this.

## 2026-11-15 - The desktop on the graphics chip on by default: tested in QEMU with and without the setting and in safe mode

Tested by the owner on 15 Nov 2026, in QEMU, with the build of #4271: no `gpu_compositor` line in the radeon_hd settings, and the desktop started composed in software (reported as llvmpipe; the compositor itself uses Lavapipe). My first QEMU boot of that build stopped in the kernel (`search_module called during kernel startup`, `generic/dpc/v1`) while another session was building in the same WSL tree. A clean rebuild of `main` in a quiet tree booted without a panic, so it was a mixed build.

Tested after the rebuild (QEMU, KVM, three copies of the image, about 110 s each, read back with `bfs_shell`), with no panic in any boot:
- no setting: `app_server: gpu compositor on lavapipe: no render node`;
- `gpu_compositor false`: `app_server: gpu compositor off: setting`;
- `safemode true` in the kernel settings: `app_server: gpu compositor off: safe mode`.

Not tested: Safe mode chosen in the boot menu itself (the kernel settings file sets the same option), and the 5625U with RADV by default.

The README gets a screenshot of the desktop with About R5 (`docs/screenshots/about-r5.png`).
## 2026-11-15 - About R5: frosted glass behind the window and the system information

Problem: no program used frosted glass yet besides `r5-effects-test`; the window effects showed only on the tab and the frame line.

What changed: About R5 asks for glass on its background view (`set_view_glass`), and the system information panel draws its face half transparent (alpha 110, `B_ALPHA_COMPOSITE`) over the blur. Its labels draw with alpha (`r5_glass_children`), as the panel already did as a desktop replicant, so no label erases a gray box onto the glass. The header and the What's new, Credits and Licenses tabs stay opaque. In the CPU mode the view colour is erased first, so About looks as before. Mistake: the first try left a gray box behind every label (seen in QEMU), fixed before the PR.

Tested: jam in WSL from the `claude/about-glass` worktree (apply, jam, anyboot, plant exit 0). QEMU with the anyboot image (compositor on Lavapipe): About shows the blurred desktop through the window background and the information panel, the labels have no boxes; checked by the owner. Not booted on the 5625U; the build tested was based on main before #4271, the branch is rebased on it without a conflict.

## 2026-11-15 - GPU kernel: the self-test no longer drops app_server's GPU job (stick 50 boot 4)

Problem: on stick 50 boot 4 the screen froze for 14 s 8 s after sign-in and the compositor went to the CPU mode (`fence timeout`), while every self-test step passed. The stage self-test cleared its slot in `sJobs` after its unlocked wait by index; the EOP retire had already freed that slot and app_server's compose job had taken it, so that job's sync points were never signaled. This is also a likely cause of AFTER-M8 item 4.

What changed: `gpu_stage_pace_wait` clears the slot only when it still holds this job's sequence (6829434c46, merged in #4264).

Tested: jam and QEMU (Lavapipe: compose compare ok, 0 bad lines, VulkanTeapot 70.4 fps). Not booted on the 5625U; QEMU has no radeon_hd. (This entry was missing from #4264, which was merged before it was pushed.)

## 2026-11-15 - M11 done: the desktop composed on the GPU, tested on the 5625U (stick 50); it stays opt-in

Problem: close M11 with the results of the stick, and say what is proven and what is not.

Stick 50 (PR #4264, logs in `generated/boot-5625u-50/m11/`), four boots on the 5625U:
- **Boot 1** (`gpu_compositor true`, `gpu_debug true`): `gpu compositor on radv`, `compose compare ok`, never `MISMATCH`, no `gpu compositor off`. VulkanTeapot and `vkcube` zero-copy on, no `zero-copy off` on RADV. Window memory type flags `0xe` with the cached bit, the kernel `bo` line with `snooped 1`. Painter write test: window buffer 41/128 against `malloc` 40/128. Shadow and frosted glass off and on, `animation open` and `close`, the Chart pause (`compositor paused: direct window`, `resumed`), every `r5-share-check` case pass, the exporter's buffers 20 before and after. 41 PASS, three FAIL: `animations off`, `animations on` (the compositor prints no such line; the check expected one that does not exist) and `animation workspace` (no workspace switch in the log).
- **Boot 1, second run** of the scenario: `window 2 zero-copy off: import` on RADV, and the scenario lines (effects, animations, pause) not found after `check wait`. Not explained yet.
- **Measurement, boot 1** (VulkanTeapot, the same boot): zero-copy 59.4 fps, app_server CPU 326–728 ms per 10 s; copy path 59.5 fps, 688–903 ms per 10 s. Compose median 0.9–1.4 ms in both. Both are held at the refresh rate, so zero-copy shows in the CPU time, not in the frame rate.
- **Boot 2** (`gpu_compositor_fail true`): exactly one `gpu compositor off: forced failure`, the desktop kept going in the CPU mode. Pass.
- **Boot 3** (`gpu_compositor_lavapipe true`): `gpu compositor on lavapipe: forced`, `compose compare ok`, `zero-copy off: lavapipe`, VulkanTeapot 59.5 fps, compose median about 2.0–2.1 ms, app_server CPU 3.5–3.7 s per 10 s. Pass.
- **Boot 4** (`gpu_hang_test 1`): failed. The GPU self-test dropped app_server's GPU job, the screen froze for 14 s and the desktop switched to the CPU mode; no hang, no reset, no restart of the compositor. Fixed in `6829434c46` (the self-test no longer drops another client's job); **not booted again**.

What changed in this close: the M11 row in `docs/GPU-ARCHITECTURE.md`, the status in `generated/gpu-m11/BRIEF.md`, What's new (build 10063), and `generated/AFTER-M11.md` with the open items.

Decided: the GPU mode stays **opt-in** (`gpu_compositor true`). The default of decision 1 waits for a boot 4 that passes (the restart after a reset while composed, decision 14) and for the second-run zero-copy failure to be understood.

Not tested: boot 4 with the fix, VirtualBox with the M11 image, the 5625U with a second screen.

## 2026-11-15 - Fourth M11 stack review and an external review: 23 findings fixed, eight left with a reason

Problem: five read-only reviews of the whole M11 stack (on bb4658aea2) found 19 items, and an external read-only review of 5b0b19bb03 (`generated/gpu-m11/PROMPT-REVIEW-EXTERNAL.md`) found five more. One list with the status of each is `generated/gpu-m11/REVIEW-STACK-4.md`. Review 3 items 2 and 16 were incomplete. The owner asked to fix everything.

What changed:
- Compositor: a mode change unmaps and frees the GPU back buffer before it maps a new one at the same address, and every call is a new generation (before, a second `SetMode` leaked it, turned GPU copy off and kept the old scanout imports). The last frame's closing windows go during a pause. A newer swapchain of a view wakes the compose thread, and a wake without damage still retires what ended, also when the pause began after the first check. An overtaken image of a share that did not end goes back to its program. A shared view follows its view after hide, show, move, resize, scroll and delete (`ShareViewsChanged`), not only on a clipping rebuild. `~ServerWindow` ends the window's shares with the view tokens, before the app can go (`ShareWindowGone`). An unlock of the direct screen gives its count back after the GPU mode ended.
- Kernel: `vm_resize_area` refuses a team a cache that a kernel area also maps (R5 snippet in `vm.cpp`), so a program cannot shrink a GTT buffer under the GPU now that its mapping is not `B_KERNEL_AREA`. `BO_MAP` clones again when the program deleted its mapping (RADV does at `vkUnmapMemory`). `drop_copies` runs up to 4096 rounds, skips ended teams and logs one line per call. `BO_CREATE` frees the buffer when the handle cannot be written back.
- Desktop and Settings: the resize margin of a stack goes to its front window; Defaults and Revert of the window effects use the values in effect; one R5 line in `DefaultWindowBehaviour.cpp` got its SPDX snippet.
- Stick: `check wait` removes a `gpu_compositor_zero_copy` line left by a boot 1 that froze in check's copy-path run, and writes the scenario start in boot 1 only. `check` and `check-user` read on in `syslog.1` when the syslog was rotated during a live run. A stopped check syncs what its trap restored; the card says what to do after it. The FAIL line for zero-copy off quotes the real line.

Not changed (reasons in the list): the eviction near the budget can end the GPU mode early (CPU mode follows); the fence-timeout grace frees the compose slot; Painter keeps an evicted buffer's raw bits (every draw is cut to the buffer); the present mark assumes RADV submits in the calling thread; the GPU lock is held while a fork copy waits for a wired range; GTT pages of a fork copy stay until it goes; extra redraws on a title change; the WSI makes a semaphore after a failed export (Mesa build).

Tested: jam in WSL from a worktree of claude/m11-stick at 3d3b8ebe3e (apply_exit=0, jamraw_exit=0, anyboot_exit=0, plant_exit=0); check-pre-stick.py pre-stick ok 3d3b8ebe3e. QEMU (Lavapipe, KVM): gpu compositor on lavapipe, compose compare ok, 0 bad syslog lines, VulkanTeapot 69.7 fps with device lost no; the frosted glass window was drawn (its exit code was not read). The syslog rotation path of check was run as a shell piece in Git Bash. Mistakes: the BO_CREATE fix first did not build (gpu_bo_detach is defined later; a declaration was added in 3d3b8ebe3e, after it was pushed); one build ran on another session's branch in the shared checkout and failed, so the image was built again from a separate worktree.

Limits: the kernel, compositor and share changes are compiled and read, not run: QEMU has no radeon_hd, Lavapipe shares nothing, and no mode change on the 5625U, fork, `resize_area` or `vkUnmapMemory` of a GPU program was tried. The new `check` was not run on Haiku. Not booted on the 5625U.

## 2026-11-15 - Third M11 stack review: 15 findings fixed, one left with a reason

Problem: a third round of four read-only reviews of the whole M11 stack found 16 items; one list with the status of each is `generated/gpu-m11/REVIEW-STACK-3.md`. Two fixes of review 2 were incomplete (items 9 and 16 there). The owner asked to fix everything.

What changed:
- Desktop: the composed dirty region of a changed title or border is cut to the window's buffer after `ClippingChanged`, so a grown tab is drawn. Two R5 lines of the direct screen lock got their SPDX snippet.
- Settings: the window effects box reads the strength again too, not only the effects.
- Compositor: a pause that begins during the restart after a reset keeps the windows on the screen; `_ShareShape` reads `App()` once; a window whose buffer was taken to make room gives back its shadow mask and glass at the next frame; during a pause an ended share frees its imports (`_ShareRetire`).
- Kernel: before the VRAM of a buffer is freed, every other area on the cache of its mapping is deleted (`drop_copies`, a new backend call at the end of `r5_gpu_backend_ops`, in `radeon_hd`). That covers a copy made by `fork()`, which `B_KERNEL_AREA` did not stop, and a clone or a transfer; if one stays, the page is kept out of the allocator. The mapping is no longer `B_KERNEL_AREA`: RADV munmaps it when a buffer goes, which then failed and logged one line per buffer.
- Stick: `check wait` accepts only this boot's self-test file (written after this boot's first dated syslog line, or any finished file after 60 s); the boot 1 marker stores which copy of its line it is and is used once; a stopped copy-path run restores the settings, and its saved copy never holds the zero-copy switch; the card says `check wait` and the scenario again after a boot 1 restart. `read-stick-logs.py` copies `syslog.1`. `pin-mesa-packages.sh` names -9 in its error.
- Mistakes: the first build of the kernel fix failed twice: the VM headers need the kernel's `lock.h`, and radeon_hd has its own (`kernel/lock.h` by path now); then the image step lacked `PATH` in my build script.

Not changed: RADV turns on `VK_EXT_map_memory_placed` and ignores the address on R5 (before this branch too); no R5 program uses it and the fix is a Mesa rebuild. `HWInterface` listener list without a lock: unchanged Haiku code.

Tested: jam in WSL (`apply_exit=0`, `jamraw_exit=0`, `anyboot_exit=0`, `plant_exit=0`), `mesa_radv-25.3.6-9` repacked with the new `check`, `check-pre-stick.py` `pre-stick ok c9284f9989`. The `check wait` date test, the marker count and the awk cut were run as shell pieces in WSL. QEMU on Lavapipe (KVM), this image: the desktop came up composed; `gpu compositor on lavapipe`, `window memory type 0 flags 0xf`, `compose compare ok`; no `compositor off`, `MISMATCH`, `still busy`, `not saved` or `device kept` (count 0); `VulkanTeapot --window --seconds 5` 70.6 fps, `device lost no`; `r5-effects-test glass` ran (its exit code was not read: the QEMU key sender has no `$`).

Limits: `drop_copies`, the restart pause, the eviction of masks and the paused retire are compiled and read, not run: QEMU has no radeon_hd, Lavapipe shares nothing, and no fork of a GPU program was tried. The new `check` was not run on Haiku. Not booted on the 5625U.

## 2026-11-15 - Second M11 stack review: 16 findings fixed, two left with a reason

Problem: a second round of five read-only reviews of the whole M11 stack, after the 20 fixes of 14 Nov, found 18 items; one list with the status of each is `generated/gpu-m11/REVIEW-STACK-2.md`. The reviewers found the fixes of the first round correct, except three that were incomplete (13, 2 and 16 of `REVIEW-STACK.md`). The owner asked to fix everything.

What changed:
- Kernel (`r5_gpu_core.cpp`): a successful restart after a reset clears "the CP is stopped", so a later loss without a reset (a failed self-test, a STAGE_P error) keeps the parked buffers (completes the item 13 fix; the hang policy itself is unchanged). The program's `BO_MAP` mapping is a kernel area (`B_KERNEL_AREA`): the program reads and writes it, but cannot clone, move or reprotect it, so no copy keeps VRAM after it is freed and given to another buffer.
- Compositor: a share that app_server ended is also given back on the switch to the CPU mode, before a restart and during a pause, and ending a share wakes the compose thread (completes item 2). `_ShareShape` checks for a cleared `App()` of a closing window (could crash app_server). Making room ends the fade of the window it takes from (completes item 3); a failed entry frees its interface. A window resized while off screen draws all of itself when it shows again. The 5 s wait after a fence timeout runs after the compose slot is released. A screen mode change takes the compose slot first (`AccelerantHWInterface::SetModeGuard`), so a frame never uses a freed back buffer.
- app_server: a closing window ends its engine and its compositor entry under the entry lock, so a rebind never uses the deleted engine. A changed title or border is drawn in full in the GPU mode, its covered part too. The direct screen lock nests per team: the last unlock, or the program's end, gives the screen and the pause back.
- R5 decorator: the left line under a side tab (`kLeftTitledWindowLook`) resizes (completes item 16). Settings: the window effects box reads the effects again before a click, so a change made in the Appearance program is not undone.
- Stick: `check wait` saves the last syslog line; boot 1 counts the scenario's zero-copy, effects, animation and pause lines only after it, because the self-test's own Vulkan, GL and DirectWindow windows passed them before. The boot 4 card: keep dragging until the picture froze once, because the self-test (and so the hang) can take up to 15 minutes.
- Mistake: the first build failed on `-Werror=reorder` (the new `fModeGuard` initializer was out of member order); fixed in its own commit.

Not changed: a single window larger than the whole budget still ends the GPU mode for the session (the documented fallback; a clipped buffer is a design change). A frame in flight still holds an evicted buffer until its fence. GET_INFO was reported as unlocked, but it takes the lock.

Tested: jam in WSL (`apply_exit=0`, `jamraw_exit=0`, `mesa_exit=0`, `anyboot_exit=0`), `mesa_radv-25.3.6-9` repacked with the new `check`, planted, `check-pre-stick.py` `pre-stick ok 1d2252f461`. QEMU on Lavapipe (KVM), on the image before the repack (same binaries): the desktop came up composed with the R5 frame and shadow; `gpu compositor on lavapipe`, `window memory type 0 flags 0xf`, `compose compare ok`; no `compositor off`, `MISMATCH`, `still busy`, `not saved` or `device kept` (count 0); `VulkanTeapot --window --seconds 5` 71.1 fps, `device lost no`; `r5-effects-test glass` showed its glass window (its exit code was not read: the QEMU key sender has no `$`).

Limits: the kernel fixes, the shares, the direct screen nesting, the mode guard, the off-screen resize, the eviction and the boot 1 marker are compiled and read, not run: QEMU has no radeon_hd, Lavapipe shares nothing, and no mode change, BWindowScreen or near-full budget was tried. Not booted on the 5625U.

## 2026-11-14 - M11 stack review: 19 findings fixed before the stick, and a tab that left its old end on screen

Problem: five read-only reviews of the whole M11 stack (steps 0-5 on main, step 6 on this branch) found 19 open findings, listed with their status in `generated/gpu-m11/REVIEW-STACK.md`. The owner asked to fix all of them before the stick.

What changed:
- Kernel (`r5_gpu_core.cpp`): a buffer keeps the flags that were used, so `BO_MAP` no longer maps a cached, snooped page write-combining and `BO_IMPORT` no longer reports WC (item 1); a refused VRAM create no longer frees VRAM offset 0 (8); memory held only by a pending export counts toward the VRAM limit and the app_server reserve (7); only `r5-gpu-selftest` (argv[0]) arms `gpu_hang_test` (9; a guard against an accidental start, not security); after a hang, parked buffers are freed only once a mode-2 reset stopped the CP, so before the reset, after a second hang and after a failed reset they stay (13, the owner asked; the hang policy itself is unchanged).
- Compositor: a share that app_server ends (window gone, newer swapchain, broken import, present mark 0) gives its current, pending and overtaken images back, so vkcube's acquire without a timeout does not wait for good (2, 19); a window without an entry still ends its shares, no freed `Window*` is kept (5); making room for a window buffer really frees one (3); a window made during a switch to the CPU mode or during a resume draws where the mode says, and a failed entry no longer leaves the engine on a deleted interface (4, 12); after a fence timeout the compose waits 5 s more, unlocked, and a job that still runs keeps its memory and the device (14).
- app_server: a closed window's view tokens are removed before its views go (6); the direct screen pause counts the teams that hold or wait for the screen, the owner is cleared before the unlock, and a workspace switch that times out keeps the owner so its unlock still matches (10, 11); applied window effects are not reported as failed when the save fails (17).
- R5 decorator: each side of the frame has its own highlight, and the 1-pixel top line under the tab resizes (15, 16). `r5-effects-test glass` and `full` exit 1 on a refused call (18).
- Found in QEMU while testing these fixes, not by the reviews: when a window's title got shorter, the end of its old, wider tab stayed on screen (Terminal after `VulkanTeapot`). `Desktop::RebuildAndRedrawAfterWindowChange` (title, look, flags, tab place) rebuilt the clipping without telling the compositor; it now calls `Compositor::ClippingChanged()` as `_RebuildClippingForAllWindows` does. This was in M11 since step 1.
- A second, fresh review of the fix commits found one gap (the overtaken images of an ended share were cleared before `_ShareGiveBack` saw them) and that the grace wait ran with the screen locked; both fixed.

Tested: jam in WSL (`apply_exit=0`, `jam_exit=0`, `mesa_exit=0`, `anyboot_exit=0`), planted, `check-pre-stick.py` `pre-stick ok 0f70eca6d8`. QEMU on Lavapipe (KVM): the desktop came up composed with the R5 frame and shadow; `decorator: r5 loaded`, `gpu compositor on lavapipe`, `window memory type 0 flags 0xf`, `compose compare ok`, no `compositor off`, `MISMATCH`, `not saved` or `still busy`; `VulkanTeapot --window --seconds 5` 70.9 fps, `device lost no`; `r5-effects-test glass` exit 0; Terminal's tab shrank back cleanly after the titles `VulkanTeapot` and `r5-effects-test` (before the Desktop fix the old end stayed).

Limits: every kernel change (items 1, 7, 8, 9, 13), the shares (2, 5, 19) and the direct screen (10, 11) are compiled and read, not run: QEMU has no radeon_hd and Lavapipe shares nothing. Item 1 changes how RADV's WC buffers are mapped for programs (now write-back, as the kernel maps them): the stick's FPS numbers are after this change. The resize highlight (15), the top line (16), eviction near the budget (3), a fence timeout (14) and out of memory (12) were not reproduced. Not booted on the 5625U.

## 2026-11-14 - M11 step 6: the stick is prepared (tools, test switch, image); not written, not booted on the 5625U

Problem: the M10 stick tools did not know M11, there was no line for a Vulkan window that shares without a copy, no way to measure zero-copy against the copy path in one boot, no Painter write test, and `check-pre-stick.py` did not know M11.

What changed:
- app_server: `app_server: window <id> zero-copy on` once per window (the counterpart of `zero-copy off`); `gpu_compositor_zero_copy false` in the radeon_hd settings, a test switch (default off) that refuses new shared swapchains with `zero-copy off: setting`, read at start and at every 10 s report (`gpu_debug`), logged as `zero-copy setting off` / `on`; `team cpu <n> ms per 10 s` for the whole app_server (a standard account cannot read the usage of a uid 0 team); with `gpu_debug`, once, the Painter write test `window buffer write fill <n> us blend <n> us, malloc fill <n> us blend <n> us, <n> KB` in a separate buffer of the window memory type.
- VulkanTeapot: `--window --seconds <n>` stops after n seconds and prints `window fps <x> frames <n> over <s> s` (`vulkanteapot-1.0.0-5`).
- Stick tools (`mesa_radv-25.3.6-9`, the library byte-identical to `-8`): a settings file with `gpu_compositor true` is an M11 boot (gpu_hang_test 1 = 4, `gpu_compositor_lavapipe true` = 3, `gpu_compositor_fail true` = 2, else 1), files in `~/m11`. `check` prints PASS/FAIL for every line of boots 1-4 of the brief, runs `r5-share-check` and, in boot 1, VulkanTeapot twice (zero-copy, then the copy path with the switch for that run only) with FPS, app_server's CPU time and `bo_count` before, during and after. `check wait` waits for the self-test only. `boot-next` goes 1, 2, 3, 4, then no settings file. `check-user` has an optional M11 part. New short commands for the card: `m11-vulkan` (VulkanTeapot and vkcube) and `m11-scroll`.
- Boot 1 settings: `gpu_compositor true`, `gpu_debug true` and `gpu_selftest true`. The brief names only the first two; without `gpu_selftest` Login starts no self-test, `gpu_hang_test` (boot 4) never starts and the kernel `bo ... snooped` line is not printed.
- `check-pre-stick.py`: every M11 line of `check` has a source file at the commit (35), `boot-next` and `check` from the commit write and recognise the settings of each boot (WSL sandbox), and the image has r5-share-check, r5-effects-test, Chart, the R5 decorator, VulkanTeapot, vkcube and the new strings. `--paper` runs the first two without an image.
- Review after the image: boot 4 of `check` failed `no gpu lost` on every hang, because the kernel's `gpu_lost` prints `radeon_hd: gpu lost watchdog ...` also before a good mode-2 reset. Boot 4 now fails only on another `gpu lost` line (host test with a made-up syslog: the watchdog lines pass, an extra `gpu lost` line fails). The plant script reads the `kernel` settings file back as well, not only `radeon_hd`. `read-stick-logs.py` copied only `~/m10`; it now also copies `~/m11` of every account, so the four M11 boots come back from the stick. The image was rebuilt with these tools (`mesa_radv-25.3.6-9` repacked under the same name; `check-pre-stick.py` compares every script in the image with the commit).
- Mistakes found: `plant-m10-stick.sh` used `put` and `check-pre-stick.py` used `get`, which this `bfs_shell` does not have; the plant printed an error and still said `planted`, and the image part of the pre-stick check could not run. Both now use `cp` with a `:` host path, and the plant reads the file back. In QEMU `check` passed `buffers -1` (no render node) as a count; fixed.

Tested: host sandbox of `boot-next` and `check` (M11 1 → 2 → 3 → 4 → no file; the M10 path unchanged). Jam from `claude/m11-stick` in WSL: `apply-overlay.sh` exit 0, `jam-r5-raw.sh` `jam_exit=0` `mesa_exit=0` `mesa_packages_ok`, `@r5-anyboot` exit 0. QEMU (KVM, Lavapipe, a copy of the planted anyboot), boot 1 with a shortened scenario typed through the QEMU monitor (`m11-scroll`, `m11-vulkan`, a drag, effects and animations through `r5-effects-test`, a workspace switch, Chart): `check wait` waited for the self-test; `check` gave PASS for `decorator: r5 loaded`, `compose compare ok` (7), no `MISMATCH`, median x3 with and without effects, `window memory`, memory type flags `0xf` (cached), the write test (window buffer fill 155 us blend 660 us, malloc 137 / 500 us, 4000 KB), shadow/frosted/animations off and on, animation open/close/workspace, `compositor paused: direct window` and `resumed`, `zero-copy setting off` and `on again`, the FPS lines (Lavapipe: 72.4 and 72.5 fps, app_server about 6800 ms CPU per 10 s), no `gpu compositor off`. FAIL in QEMU as expected (no Radeon): `gpu available`, `gpu compositor on radv`, `zero-copy on`, `zero-copy off: setting` (Lavapipe refuses first), the kernel `snooped 1` line, the `r5-share-check` cases. `boot-next` + `y` wrote boot 2 and restarted; boot 2: `one gpu compositor off`, `gpu compositor off: forced failure`, R5 frame without shadow. Boots 3 and 4 not booted in QEMU (their settings only in the sandbox).

Limits: nothing on the 5625U yet; RADV, zero-copy, the share checks, the snooped line, the hang and the FPS comparison on RADV are unproven. The scanout through Vulkan (`gpu_compositor_scanout true`) is not part of these four boots. No What's new, `distro/BUILD` unchanged.

## 2026-11-14 - M11 step 5: the compositor pauses for programs that write straight to the screen, and the forced failure ends in the CPU mode

Problem: a `BDirectWindow` with direct access and a `BWindowScreen` write the front buffer, which the compositor also writes. Decision 9 asks for a pause, the CPU-mode way, and a resume when the last direct access ends; decision 11 for a forced failure that ends in the CPU mode.

What changed:
- Compositor: `IsActive()` is false while paused, `IsEnabled()` stays true for the session; everything in Desktop, Window and ServerWindow that asks `IsActive()` takes the CPU-mode path by itself. A compose slot is held for one frame; the compose thread never takes the window lock while holding it (a failed compose is handled at the top of the loop, outside the slot). Lock order: `fWindowLock` (write) → compose slot → `HWInterface`.
- Pause: `ServerWindow::HandleDirectConnection()` with `B_DIRECT_START`, before `SetState()`, and `Desktop::LockDirectScreen()`: waits for the compose in flight, rebinds every engine to the screen, drops the layers and animations, `app_server: compositor paused: direct window`; the compose thread then redraws the desktop the CPU-mode way once the caller's write lock is released.
- Resume: when no window has direct access and no team holds the direct screen, the compose thread (under `LockAllWindows()`) rebinds the engines to their buffers, rebuilds the clipping, lets every window draw once, `app_server: compositor resumed`. Moving a direct window (stop and start under one write lock) neither resumes nor pauses.
- Windows made during a pause still get a window buffer, and draw to the screen until the resume. Shares (3b) can still be offered during a pause.
- The switch to the CPU mode and a device that goes away give every shared image app_server holds back to its program, so none waits in its acquire.
- A `BWindowScreen` program that ended (killed) with the screen held kept the direct screen lock, and the compositor paused, for good; its `ServerApp` thread now gives the lock back when its loop ends. (In Haiku the lock stayed taken too.)
- `Desktop::LockDirectScreen()` pauses first (window lock) and takes the direct screen lock after: `_SetCurrentWorkspaceConfiguration()` takes the two the other way round, with a 1 s timeout after which it stops the program. A lock that times out while another team holds the screen keeps the pause.

Mistakes and fixes during this step: two members out of initialisation order (`-Werror=reorder`); my first boot-A script had the wrong VulkanTeapot path (`/system/bin/VulkanTeapot`) and planted the two test programs without execute rights for the session user. A killed ParticlesII left the compositor paused (above), found in the first boot and fixed.

Tested (QEMU, KVM, Lavapipe, 14 Nov 2026), copies of the image with `gpu_compositor true` and `gpu_debug true`, effects off so the compare runs:
- Chart (Haiku demo, `BDirectWindow`), Display "DirectWindow", Slow rotation at 60 frames/s, dragged twice by its tab (QMP), closed: one `compositor paused: direct window` when it opened, one `compositor resumed` when it closed, nothing for the drags; `compose compare ok` 6 times after. A second boot with VulkanTeapot open: the same pair; VulkanTeapot kept rotating during and after the pause.
- `BWindowScreen`: Haiku's own tests ParticlesII and PageFlipper (`src/tests/kits/game`, planted in the test copy only, not in the image). ParticlesII killed while holding the screen: paused, then `resumed` at the kill (after the fix). PageFlipper: paused and resumed in the same second (it gives the screen back at once in QEMU). The same again after the lock-order change: `compose compare ok` 12 times, no crash.
- Without settings: no line containing `compositor` in the whole syslog, no crash.
- `compose compare ok` 11 times in the BWindowScreen boot, never `MISMATCH`.

The forced failure first crashed (stopped after two tries in the night run): with `gpu_compositor_fail true` app_server crashed a few seconds into the boot. A new app_server thread (`a:186:x-vnd.Haiku-notification_`) got a segment violation in the runtime loader's TLS copy (`TLSBlockTemplates::Materialize`). Keeping app_server's own `dlopen` handles did not help (tried, undone). The cause, found in a read-only review (Gemini) and checked in the source: the switch to the CPU mode destroys the Vulkan instance, the Vulkan loader unloads Lavapipe (Mesa uses thread-local storage), and R5's static TLS code in the runtime loader (`elf_tls.cpp`, an R5 snippet) kept the unloaded library's template in `TLSBlockTemplates::Unregister()`. Every thread started after that copied from unmapped memory. It was not a race, and not only app_server: any program that unloads a library with thread-local storage and then starts a thread crashed the same way. Fix: `Unregister()` clears the template, so `Materialize()` skips it. This turn-off path is from step 2 and had never run; it is the same path a real failed submit or a lost device without restart takes.

Tested after the fix (QEMU, KVM, Lavapipe, 14 Nov 2026), jam rc 0. Copy with `gpu_compositor true`, `gpu_debug true` and `gpu_compositor_fail true`: `gpu compositor on lavapipe: no render node`, then exactly one `app_server: gpu compositor off: forced failure` in the same second, no crash anywhere in the syslog; Sign in, Deskbar, Tracker and Terminal worked; VulkanTeapot presented 65159 frames, all `vkQueueWaitIdle 0`, over the 90 s of the session (its window was under Terminal, so the picture itself was not checked); clean shutdown. Copy without the forced failure: Chart opened → `compositor paused: direct window`, closed → `compositor resumed` (same seconds as the test marks), `compose compare ok` twice, no `MISMATCH`, no crash.

Seen: in the BWindowScreen boot one `draw outside buffer: Deskbar` line, because `BWindowScreen` sets its screen mode before it takes the screen lock (the safety check caught it; not drawn). VulkanTeapot's copy path shows half-drawn frames (white bands) now and then, in the CPU mode as well as composed; not from this step.

Not tested: RADV on the 5625U (shared images during a pause, the scanout copy with the pause), VirtualBox, a `BDirectWindow` that never asks for direct access (in Haiku every `BDirectWindow` gets direct access when shown).

## 2026-11-14 - M11 step 4b: windows fade in and out, and the workspace switch slides, behind gpu_compositor

Problem: windows appeared and disappeared at once, and the workspace switch jumped. `generated/gpu-m11/ANIMATIONS.md` and decision 8 ask for open and close (fade, 95 % to 100 %) and the workspace slide, in the compositor only, with an "Animations" checkbox.

What changed:
- Compositor: two modes in `effects.comp` (a window scaled about its centre and faded; the slide), no new pipeline and no change to `compose.comp`. A window's first show opens (150 ms); a window that is hidden (not minimised) or removed closes from its last buffer (120 ms, a "ghost" that holds the buffer and is drawn over the others); a close during an open starts from where the open is. A workspace switch keeps the picture shown, composes the new workspace in full each frame, and slides the two (200 ms); a switch during a slide starts from the picture shown. Ease-out. While an animation runs the compose thread composes every refresh period; each ends with `app_server: animation <open|close|workspace> <n> ms frames <n>`.
- Not animated: windows without a decorator (menus, tool tips, the desktop, Deskbar), windows with direct access, minimise to Deskbar and back, a window moved to another workspace, windows shown by a workspace switch, the CPU mode. An opening window is drawn without its shadow and glass until it ends. The compare runs only on a still frame (no effect, no animation).
- The lengths and the scale are starting values in `WindowEffectLevels.h`. The flag `B_WINDOW_ANIMATIONS` of `set_window_effects()` (no new call) is kept as `window animations` in the `appearance` file (missing: on). The "Animations" checkbox is the third in the "Window effects" box; Defaults turns all three on, Revert restores all three; `app_server: animations on|off`.
- `r5-effects-test workspace <index>` (`activate_workspace()`).

Mistakes and fixes during this step: the first image left a faded strip under the Appearance window, which grows (its layout) while it opens; the last frame of an open only redrew the area of the first show. The area now grows with the window while it opens. Seen in QEMU, fixed, and checked in a second boot (below).

Tested (QEMU, KVM, Lavapipe, 1280 × 800, 14 Nov 2026), a scripted session: Terminal opened and closed ten times: `animation open` 151–170 ms with 9–12 frames, `animation close` 123–133 ms with 8–9 frames; the workspace switched ten times: `animation workspace` 200–211 ms with 10–13 frames; the checkbox off and on twice: `animations off`, `animations on`. Compose median during the Terminal stage 5.3–5.8 ms, during the slides 12.5 ms (Lavapipe, shadow and glass on, Balanced). Typing into Terminal from the moment of the click (QMP): every key after the first arrived; the first was lost the same way with animations off (the program had no window yet), so the animation holds no input. A series of screendumps 27 ms apart shows the Terminal fade in and grow: `docs/images/m11-animation-open.png`. Check of the fix (a second image, the same session start): Appearance opened and grew while opening; 4, 8 and 12 s later its whole window was drawn, no faded strip. In that boot with all three effects off: `compose compare ok` 4 times, no `MISMATCH`.

Not tested: RADV; VirtualBox; a `BDirectWindow` program (step 5); the Settings page's checkbox by mouse (the same box as the Appearance program's); a close animation of a window that is still on screen when its program crashes.

## 2026-11-14 - M11 step 4: window shadows and frosted glass in three strengths (A3, A4), behind gpu_compositor

Problem: the composed desktop (steps 2 and 3b) showed exactly the CPU picture. Decision 2 and 8 ask for a small shadow and frosted glass in the GPU mode, two settings and three strengths; decision 13 for the calls a program uses; decision 16 for how the compose draws them.

What changed:
- Compositor: a second compute pipeline, `effects.comp` (shadow, Dual Kawase down and up, glass blend; unpacks to `vec4` and filters bilinearly itself), on the GFX queue in the same submit and fence. `compose.comp` and its SPIR-V are unchanged (byte-identical); a frame with no effect on screen records exactly step 2's commands. The shadow is a one-byte mask per window (footprint blurred 3 + 3 times with a box), made by the compose thread only when the footprint, the focus or the step changes, drawn outside the footprint inside `GetShadowExtent()`; inactive windows and menus get half the softness and offset. The glass keeps one blur per window and redoes it only where something below changed (damage now says which window caused it), or all of it after a move, a resize, a change of the windows below, or of the step; the input is grown by the blur's reach and composed fresh in the same frame.
- Alpha: only inside the glass region. The tab and frame line of the R5 decorator use the step's see-through value; a window with a glass view uses its pixels' alpha in its content area. Painter needed no change: its `B_ALPHA_COMPOSITE` macros (`BLEND_COMPOSITE`, `_SUBPIX`) already write correct alpha over a transparent target, every other mode writes 255, and `View::Draw` fills a glass view's background with its colour and alpha 0 (GPU mode with frosted glass on only).
- Calls (`<WindowEffects.h>`, `libr5ui`, namespace `BAppearanceKit`): `window_effects()`, `set_window_effects()` with `B_WINDOW_SHADOW`, `B_WINDOW_FROSTED_GLASS`, `B_WINDOW_ANIMATIONS`; `set_window_glass()`, `set_view_glass()`; `window_effect_strength()`, `set_window_effect_strength()`. Six codes at the end of the R5 `ServerProtocol.h`, over the program's `AppServerLink`. Nothing in `libbe`; `B_TRANSPARENT_COLOR` unchanged. app_server keeps `window shadow`, `window frosted glass` and `window effect strength` in its `appearance` file (copied `DesktopSettings` into `distro/desktop`, SPDX snippets); missing keys mean both on and Balanced. One table of the step values: `WindowEffectLevels.h`, also read by the R5 decorator for its shadow extent.
- The "Window effects" box (`distro/settings/WindowEffectsBox`, one source) on Look and Feel in Settings and on the Look and feel tab of the Appearance program (Haiku's `LookAndFeelSettingsView` copied into `distro/desktop`): Shadow, Frosted glass, Strength Quiet / Balanced / Glassy, "Less effect uses less CPU". Log lines `app_server: shadow on|off`, `frosted on|off`, `effect strength <step>`, in both modes.
- `r5-effects-test` in `/system/bin`: sets the effects from a shell and opens a glass, plain, tick, slide or full-screen glass window.
- With `gpu_debug`: `compose effects shadow <on|off> frosted <on|off> strength <step>` after each `compose median`. The CPU compare runs only on frames without effects.

Mistakes and fixes during this step: a field initialised out of order in `View` (`-Werror=reorder`); `BRegion::IntersectWith` takes no `clipping_rect`; the enum `window_effect_strength` and the function of the same name (both named so in decision 8) need `enum window_effect_strength` where the type is meant, like `struct stat`; Jam's object rule overrides `SEARCH on` (now `SEARCH_SOURCE +=`); escapes in my shell edits turned `\n` into line breaks twice (found and fixed before the jam). My first test windows were wrong twice: the glass window lay exactly over the plain one, and its content view had its own colour, which stays opaque by design; the program now marks that view with `set_view_glass()`.

Tested (QEMU, KVM, 2 CPUs, 2 GB, usernet, 1280 × 800, Lavapipe, 14 Nov 2026), a copy of the image with `gpu_compositor true` and `gpu_debug true`, a scripted session (`UserBootscript`): `app_server: gpu compositor on lavapipe: no render node`; `compose compare ok` 8 times (only with the effects off), never `MISMATCH`, no `draw outside buffer`, no `gpu compositor off`, no crash, a clean shutdown. A window without a glass call (Plain) is pixel-identical in its content with frosted glass off and on; only its tab changes. In the Appearance program (by mouse over QMP): Shadow off → `shadow off`, Revert → `shadow on`, Glassy → `effect strength glassy`, Frosted glass off → `frosted off`, Defaults → `frosted on`, `effect strength balanced`, both buttons grey again. A window that moves itself over the glass window every 16 ms (`slide`, the path of a drag) for 25 s. Screenshots: `docs/images/m11-effects-off.png`, `-quiet`, `-balanced`, `-glassy`, `-full-glass`, `-appearance-box`.

Measured (compose median per 10 s, wall time from submit to fence, Lavapipe on the host CPU; the scene: a window redrawing a moving bar every 16 ms, a plain window over it, and from "both" on a glass window over both; two reports per stage):

| | off | shadow only | glass only (tab and frame) | shadow + glass with a glass window | full-screen glass window |
|---|---|---|---|---|---|
| Quiet | 3.1–3.2 ms | 3.6–3.7 ms | 7.1 ms | 15.0–15.3 ms | 28.9–29.0 ms |
| Balanced | | 3.6–3.7 ms | 7.5 ms | 16.9 ms | 32.4–32.7 ms |
| Glassy | | 3.7 ms | 9.0 ms | 21.3–21.4 ms | 43.1–43.2 ms |

The moving window over glass (Balanced, both on): 26.2–26.3 ms. Glass over the whole screen is slower than 16 ms at every step on Lavapipe in QEMU; recorded, not changed (prompt). The compose thread's own CPU time was 120–210 ms per 10 s; Lavapipe's threads are not in that number.

Not tested: RADV (5625U, the stick of step 6); VirtualBox; the Settings page's box by mouse (it is the same source as the Appearance program's and was built, not clicked); a standard account; menus' small shadow and an inactive window's half shadow were seen in screenshots only; the memory budget with masks and kept blurs; another decorator than R5 (none is installed).

## 2026-11-13 - Three old check failures fixed: the WSI ioctl, guilty after a reset, the share check name

Symbol check: `scripts/check-libdrm-symbols.py` rejected `__ioctl` request 30479 in `libvulkan_radeon.so` and `libvulkan_lvp.so` since M10. That is `R5_GPU_GET_INFO` in `r5_gpu_available` of the R5 WSI (`distro/mesa/wsi/wsi_common_haiku.cpp`), which reads `R5_GPU_CAP_AVAILABLE` before RADV may present. R5 code may read the R5 GPU interface directly, and it is not a Linux DRM request that `drmIoctl` would translate, so the use is correct. The check now allows that request only in that one function (`ALLOWED_IOCTL_IN`, by symbol name); `SYNC_IOC_MERGE` stays allowed everywhere as before, and everything else still fails. Tested on the build host against the Mesa build already in `~/r5os` (no rebuild): `ok libdrm symbols`. Two scratch libraries, built in a temp folder and added to the check's list only for that run: an undefined `drmUnknownR5Probe` printed `missing` and rc 1; request 30479 from another function printed `__ioctl [(30479, 'other_caller')]` and rc 1.

Guilty after a reset: the library test (`scripts/test-r5-libdrm.c`) expected `AMDGPU_CTX_QUERY2_FLAGS_GUILTY` from `AMDGPU_CTX_OP_QUERY_STATE2` when the fake kernel set only `R5_GPU_CAP_LOST`. The test was wrong, not the library: the hang policy (`docs/GRAPHICS.md`, GFX9 reset on GC 9.3) marks every file with a context lost and only the file whose job hung guilty, and since the commit that marks only the hung file guilty `r5_translate.c` reports GUILTY only when `R5_GPU_CAP_GUILTY` is set too (`r5_gpu_query_guilty`). The fake kernel now also has a guilty bit, and the test checks three cases: lost only is RESET with `AMDGPU_CTX_INNOCENT_RESET`, lost and guilty is RESET and GUILTY with `AMDGPU_CTX_GUILTY_RESET`, guilty without lost is no reset. The library, the kernel and the contract are unchanged. A second failure on `main`, `share_libdrm` (`result.alloc_size == 3 * 4096`), came from stale host objects: `scripts/test-ac-drm.sh` ran `ninja` on the host libdrm build only when it had never been built, so the objects in `~/r5os` were from 5 Nov, before the fifth libdrm patch. The script now always runs `ninja` (incremental). Tested on the build host with a copy of `test-ac-drm.sh` that builds the host libdrm objects and the test into a temp folder (the shared tree was not written): before the fix only the guilty check failed; after it `ok ac drm family RV cu 7 firmware map share` and `ok libdrm ioctl`, rc 0. The changed `test-ac-drm.sh` itself was not run, because it writes into the shared tree.

Share check name: the M11 brief (`generated/gpu-m11/BRIEF.md`, steps 3b and 6) still named `r5-share-test`; the program is `r5-share-check`. Only the name changed. The stick tools stay for M11 step 6.

## 2026-11-13 - M11 step 3b: Vulkan windows without a copy (A2) and the scanout through Vulkan, behind gpu_compositor

Problem: a Vulkan window was copied by the CPU into a `BBitmap` every frame, and the composed screen went through a CPU copy into the back buffer and the M8 `DMA_DATA` copy. Step 3b builds the 3a design (`docs/APP-SERVER-COMPOSITOR.md`, #4251, #4252) and decision 15b.

What changed:
- Kernel (`r5gpu`): `R5_GPU_BO_EXPORT` (`+ 17`) and `R5_GPU_BO_IMPORT` (`+ 18`) work, `R5_GPU_BO_PRESENT_MARK` (`+ 32`) is new (`r5_gpu.h`). A buffer's memory is a backing with a reference count, apart from each file's handle. An export number is a counter times an odd constant plus two `secure_random_value()` words, in an opaque 128-bit field. An import succeeds only for app_server, for the team pinned at export, once, within 5 s; at most 32 pending exports per file, removed with their file and by the watchdog. Slots: 1024, 512 per file, the last 64 only for app_server; `radeon_hd: buffer limit <n> reached, team <id>` once per file. `GET_INFO` `vram_usage`/`gtt_usage` count backings. The logic is `r5_share.h` (pure, host-tested); `apply-radeon.py` copies it.
- R5 DRM library: `PRIME_HANDLE_TO_FD`/`PRIME_FD_TO_HANDLE` through export numbers and local `/dev/null` fds; `GEM_OP` (size, domain and flags from `BO_IMPORT`) and `GEM_METADATA` (neutral). New calls, MIT: `r5_drm_fd_to_token` (with an export id), `r5_drm_token_to_fd` (with an import id), `r5_drm_import_bytes`, `r5_drm_mark_get`, `r5_drm_mark_set`, `r5_drm_import_size`. An import is kept by its id, not by the fd number; `GEM_CLOSE` ends it. Fifth libdrm patch `haiku-import-size.patch`: `amdgpu_bo_import` takes the size from the library instead of `lseek`.
- WSI (`wsi_common_haiku.cpp`): on RADV a view swapchain first tries a `WSI_IMAGE_TYPE_DRM` swapchain with three linear, exported buffers (prime path, `same_gpu = false`), one free semaphore per image, the present mark before each present, and its own `AppServerLink` (no change in libbe). New link codes `AS_R5_SHARE_IMAGES`, `_PRESENT`, `_END` at the end of an R5 copy of `ServerProtocol.h` (`distro/rest`). A refusal keeps the `BBitmap` copy path; Lavapipe says it does not share. An acquire timeout is `VK_TIMEOUT`.
- app_server: `ServerApp` finds the view by its token in that application's token space; the team for `BO_IMPORT` is the connection's. The compositor imports each image (RADV only), refuses a semaphore of another team (`zero-copy off: sem`) and a size the kernel does not back (`zero-copy off: size`, through `r5_drm_import_size`, 64-bit), and draws the current image over its window. A presented image is shown once `FENCE_WAIT` with timeout 0 says the ring passed its mark; until then the previous one stays and the view is composed again next period. The image it replaces goes back with `release_sem_etc`.
- Scanout (decision 4, own commit, `gpu_compositor_scanout true`, off by default): the frame is `GPUCopy`'s GTT back buffer; `GPUCopy` exports it and the scanout to app_server itself, the compositor imports both, and one `vkCmdCopyBuffer` of the damaged rows (each buffer's own pitch) runs in the compose submit. After the fence `InvalidateRegion` only draws the cursor (`GPUCopy::FrontCurrent`, per thread). A mode change imports again before the next compose. `gpu_debug` logs `present median <us> (vulkan|cpu)`.
- `r5-share-check` (in the image next to `r5-wsi-test`): an import by a program that is not app_server, the same number offered twice, and `hold`/`count` for the stick script with `kill`.

Decided during this step (user, 13 Nov 2026; "Decided in step 3b" in the design): the present mark through library ids on both sides; `r5_drm_import_size` for app_server's size check; the frame is the back buffer (option A); an acquire timeout is `VK_TIMEOUT`; the refusal rules are host-test cases and the machine runs a short check, the stuck job is `gpu_hang_test`.

Mistakes and fixes during this step:
- **Security, a fault since M8:** `gpu_caller_is_app_server()` trusted only the path in `team_info.args`, and that is argv[0], which any program sets with `execv`. A fake app_server could call `R5_GPU_SCANOUT_BO` (since M8), and now `BO_IMPORT` with another program's `client_team`. The calling team must now also run with effective uid 0 (`geteuid()`); the path stays the second check (`r5_share_compositor_caller`, host-tested; `r5-share-check` runs a copy of itself with argv[0] set to app_server's path as a user and expects `B_NOT_ALLOWED`). Not yet checked on a boot that app_server itself runs with effective uid 0.
- `r5_share.h` was missing from the copy list of `apply-radeon.py`; the jam would have failed. Added.
- My first WSI block tried sharing before the format check, and its destroy could call `delete_sem(0)` for a copy swapchain; fixed before it was applied.
- `ShareImages` took `fEntryLock` while holding `fShareLock` (the reverse order of `RemoveWindow`); fixed. A removed window could match a share by `NULL == NULL`; fixed.
- The scanout's fallback copied the step 2 frame, which that frame does not write; it now takes the back buffer as it is.
- Review: the image count is checked before the images are read; the mark is read once per frame.
- A safety filter stopped two attempts at a larger test program; the test was set up again as above, at the user's request.

Tested (host, WSL, 13 Nov 2026): `ok gpu share 65 cases` (`scripts/test-r5-share.cpp`); `scripts/test-ac-drm.sh` with libdrm's `amdgpu_bo.c` rebuilt from patch 5 in a temporary copy: every new check passes and `ok ac drm family RV cu 7 firmware map share` (RADV's `ac_drm_bo_import` and `ac_drm_bo_query_info`); without patch 5 exactly the size check fails. `-fsyntax-only -Wall` with the Haiku cross compiler: `r5_gpu_core.cpp`, `r5_gpu.cpp`, `Compositor.cpp`, `ServerApp.cpp`, `GPUCopy.cpp`, `AccelerantHWInterface.cpp`, `r5-share-check.cpp`; `wsi_common_haiku.cpp` with its command from `build-radv`. Manual SMAP review of the kernel diff: user memory only through `gpu_copy_in`/`gpu_copy_out`.

Built and booted (13 Nov 2026): libdrm rebuilt with the five patches (the six sharing calls exported) and installed in `r5-sysroot`; Mesa built with `build-radv.sh` (rc 0); symbol check 43 libdrm symbols used by RADV and Lavapipe, 0 missing (its ioctl rule still flags the WSI's `R5_GPU_GET_INFO` call, as since M10); packages `libdrm-2.4.124-2`, `mesa_radv-25.3.6-8`, `mesa_lavapipe-25.3.6-5`, pinned; `apply-overlay.sh` and the jam rc 0 (the 16 catalog-extraction messages of the translators are in older image jams too). QEMU (KVM, `-cpu host` with SMAP and SMEP, usernet, Lavapipe), a copy of the image with `gpu_compositor true` and `gpu_debug true` planted with `bfs_shell` as in step 2; the user ran `r5-wsi-test` in Terminal: `KERN: enable SMAP`, `app_server: gpu compositor on lavapipe: no render node`, `app_server: window 2 zero-copy off: lavapipe`, `compose compare ok` 5 times, no `MISMATCH`, no `draw outside buffer`, no `gpu compositor off`, no crash; the three new packages were installed at first boot. The first boot of the day, before the Grok fixes, gave the same lines and `present median <n> us (cpu)`.

Not tested: on the 5625U nothing yet (step 6, the M11 stick): the real export and import, `r5-share-check`, the stuck job with `gpu_hang_test`, the scanout import and both present times, the slot limits (1024, 512 and 64 are starting values), and that app_server runs with effective uid 0. In QEMU `radeon_hd` does not start, so the new kernel code only loaded, it did not run. The library test still has one failure that is on `origin/main` too (the guilty flag after a reset).

## 2026-11-13 - Stick scripts: the new SanDisk test stick

Problem: the new test stick, a SanDisk Ultra USB 3, was not accepted. `scripts/write-stick.py` and `scripts/read-stick-logs.py` only took a USB disk whose Windows FriendlyName is `General UDisk`.

What changed:
- Both scripts have one list, `STICK_NAMES`: `USB SanDisk 3.2Gen1` (the name Get-Disk reports for the SanDisk, 61504880640 bytes) and `General UDisk`. The old stick keeps working.
- The safety rules are the same: BusType USB, exactly one matching disk, disk 0 refused. With both sticks plugged in, the scripts stop. `write-stick.py --name` still picks one name by hand.
- AGENTS.md: the stick line names the list instead of the General UDisk.
- `tools/r5-befs` needs no change: it lists every removable or USB disk except disk 0, and Win32_DiskDrive reports the SanDisk as `Removable Media`.

Tested: both scripts parse. The name match against Get-Disk on the Windows machine found exactly disk 2, the SanDisk. Not tested: a write, a read-back, or reading logs from the SanDisk (no image written yet), and whether R5 runs the stick at USB 3 speed (R5 has no UAS driver).

## 2026-11-13 - M11 step 2: the compositor core (A1), behind gpu_compositor

Problem: M11 composes the desktop on the GPU. Step 2 is the core: one buffer per window, a compose with Vulkan, the fallback, and the compare and measurement of decision 7 and 14.

What changed:
- New in `distro/app_server` (MIT): `Compositor` (Vulkan loaded at run time; RADV when `R5_GPU_CAP_AVAILABLE` is set, otherwise Lavapipe, otherwise the CPU mode), `WindowBuffer`, `WindowHWInterface`, the shader `compositor/compose.comp` and its generated `compositor_shaders.h` (`scripts/gen-compositor-shaders.sh`, glslang 16.6.0 on the build host). Off unless `gpu_compositor true` in the radeon_hd settings, read the way the M8 copy reads `gpu_app_server`.
- Every window draws into its own Vulkan buffer (host-visible, coherent, host-cached first; decision 5), through its own `WindowHWInterface`. Painter is unchanged: it gets a view of the buffer whose address is screen pixel (0, 0) (user's choice, "Decided in step 2").
- **Covered parts are drawn ("Decided after step 0", point 1):** in the GPU mode a window draws all of itself, also what other windows cover, and also outside an update (`Window::DrawableRegion()`). When a window above goes away, what is below is already right. Programs that draw outside an update draw a little more.
- Moving a window: no blit, no redraw of the windows below; the compose puts the window at its new place. A resize gets a new buffer with the old pixels copied by screen position.
- The compose: only on damage, at most once per refresh period of the display mode; one compute dispatch per damaged rectangle, back to front; then the damage goes through the screen's back buffer and `CopyBackToFront` (CPU row copy on Lavapipe, the M8 `DMA_DATA` copy on RADV when `gpu_app_server` is on).
- Decision 14: a late fence is not a failure (`compose late <n> ms`); a failed submit or a lost device ends the GPU mode (`gpu compositor off: <reason>`), with one restart on RADV after a successful reset. `gpu_compositor_fail true` makes the first submit fail.
- `gpu_debug true`: every 100th frame (and the first) is composed again on the CPU from the same buffers and compared (`compose compare ok` / `MISMATCH at x,y`); every 10 s `compose median <n> us cpu <n> ms per 10 s` and `window memory <n> MB`. At start: `vulkan queue family <i> flags <hex>` per family (a family with the graphics bit is used, decision 16) and, at the first window buffer, `window memory type <i> flags <hex>`.
- Memory budget (half the GTT on RADV, a quarter of RAM on Lavapipe): buffers of windows not on screen are freed first, the one shown longest ago first; a window on screen that cannot get a buffer ends the GPU mode (`window memory`).
- glslang 16.6.0 is in `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md` as a build tool (its generated parser is GPL-3.0-or-later WITH Bison-exception-2.2; nothing of it ships).

Mistakes and fixes during this step:
- app_server crashed in `Painter::StraightLine` while Deskbar (created at -1000,-1000) and the notification window (at x -4) drew their border. First the Painter view became invalid for a window fully off the left or top, and Painter kept its old buffer; fixed by keeping the view valid. Then the real cause, found with temporary serial diagnostics: Painter multiplies a row by an unsigned stride, so it cannot draw at a negative coordinate. `Window::_ClipToBuffer` now limits every drawable region to the window's buffer and to x >= 0, y >= 0, and logs `draw outside buffer` once per window if a region ever reaches past the buffer. A part off the left or top is drawn when it comes on screen.
- The first interactive test ran without the compositor: the settings file was written to a WSL `/tmp` that was emptied between two calls. The test was repeated with the setting checked in the image.
- Two inserted log strings got a real newline instead of the `\n` escape; fixed before building.

Tested (QEMU, KVM, usernet, Lavapipe, 13 Nov 2026), copy A with `gpu_compositor true` and `gpu_debug true`: `app_server: vulkan queue family 0 flags 0x7`, `app_server: gpu compositor on lavapipe: no render node`, `app_server: window memory type 0 flags 0xf`, `compose late 100 ms` twice (the first frames), `compose compare ok` 21 times, never `MISMATCH`, never `draw outside buffer`, no crash. Measured: `compose median` 4647 to 5302 us, cpu 572 to 613 ms per 10 s, window memory 8 MB. The user ran the test card: Pulse, ActivityMonitor and Clock half covered and then uncovered (correct at once), dragging past the left edge, resizing from the edges, switching workspace; all worked. Copy B without the setting: a full boot log with no line containing `compositor`.

Not tested: RADV and the M8 copy after the compose (needs the 5625U), decision 14 on RADV (late fence under load, reset and restart), `gpu_compositor_fail`, the memory budget when it is exceeded (512 MB in QEMU was not reached), outline resize with `B_OUTLINE_RESIZE` specifically, VirtualBox.

## 2026-11-13 - Base package list: four duplicate patches retired

Problem: since M11 step 1, `build/jam/packages/Haiku` is a native copy in `distro/desktop`, copied by `apply-desktop-native.py`. Four apply scripts still patched the same file; the lines were already in the copy, so they only printed "already Haiku (...)".

What changed: the `packages/Haiku` patches are removed from `apply-branding.py` (wallpaper `logoArtwork`), `apply-kernel-bugs.py` (`i2c_hid`, `x86_acpi_cstates`), `apply-qemu-drivers.py` (`virtio_block`) and `apply-settings.py` (Settings add-ons, settings fonts, ui fonts). Everything else in those scripts stays, including the `virtio_block` patch of `packages/HaikuBootstrap`. No other script patches `packages/Haiku`. No change to the image.

Tested: `scripts/apply-overlay.sh` into the WSL tree, exit 0, no "pattern not found"; no "already Haiku (...)" line is printed for `packages/Haiku` any more. `build/jam/packages/Haiku` in the tree is byte for byte the copy in `distro/desktop` (diff against Haiku HEAD: 33 lines, the same as that copy).

Not tested: no jam, no boot (the package list itself did not change).

## 2026-11-13 - The R5 window frame is the default

Problem: after M11 step 1 the R5 decorator could be selected, but a new installation still started with Haiku's built-in decorator, and Defaults in Appearance went back to it.

What changed:
- `DecorManager` (app_server): when no decorator was chosen, or the chosen add-on cannot be loaded, app_server loads `/system/add-ons/decorators/R5Decorator`. Without it, Haiku's built-in decorator stays, with one line `app_server: decorator r5 not loaded: <error>`. A saved choice, Haiku's "Default" included, is kept.
- `DecorInfoUtility::DefaultDecorator()` (libbe, `distro/desktop/src/kits/interface/DecorInfo.cpp`, no new call, no ABI change) returns the R5 decorator when it is installed, so Defaults in Settings and in the Appearance program picks R5. `FindDecorator("Default")` still returns Haiku's built-in decorator, so a saved "Default" is shown correctly.
- R5Book, Decorator hooks: "The default decorator".

Tested: `jam-r5-raw.sh` `jam_exit=0`, `mesa_exit=0`. QEMU (KVM, a fresh copy of the image, window): Sign in shows the R5 frame without any choice made; syslog `decorator: r5 loaded` at start, no app_server crash.

Not tested: the Defaults button in Settings and in Appearance, a saved "Default" after an update, an image without the R5 add-on. Not on the 5625U, not in VirtualBox.

## 2026-11-13 - M11 step 1: the R5 window frame, decorator hooks, and resizing by the edge

Problem: M11 needs one R5 window frame (decision 2: Haiku's tab, a 1-pixel frame, resize by the edge) and decorator hooks for the shadow and the glass of later steps. `DecorManager` loaded any add-on on `instantiate_decor_addon` alone, so an add-on built against another `Decorator` layout could crash app_server.

What changed:
- `Decorator` (copied into `distro/desktop`): `GetShadowExtent`, `GetGlassRegion` and `GetInputMargin` after every other virtual function, with defaults (a small shadow from the border width, no glass, no margin), plus the helper `InputMarginContains()`. ABI version 1: `R5_DECORATOR_ABI_EXPORT` exports `r5_decorator_abi_version`.
- `DecorManager::_LoadDecor()` refuses an add-on without that version with `app_server: decorator <name> refused: abi <n>, need <m>` and keeps the default decorator.
- New add-on `R5Decorator` (MIT): Haiku's tab, buttons and yellow (without the tint per title of R5's `DefaultDecorator`), a 1-pixel line, no knob, an input margin outside the line as wide as Haiku's border (5 or 3 times the font scale, minus the line), not in the footprint. Corners `fBorderResizeLength` long on all four. Logs `decorator: r5 loaded`. In the base package: `build/jam/packages/Haiku` is now a native copy in `distro/desktop` (as the four apply scripts leave it, plus this add-on).
- `Desktop::WindowAt()` also returns a window for a point in its input margin, when no window in front shows there. The mouse filter resets the resize cursor when the mouse leaves a window.
- `DefaultWindowBehaviour`, for every decorator (user, 13 Nov 2026): dragging a border or corner with the primary button resizes on that side (it moved the window before; only the bottom-right corner resized); a side that cannot be resized still moves the window. The resize cursor shows while hovering an edge (before: only while dragging).
- Be, Flat, Mac and Win export the version and are built, not installed (the image had none of them before either).
- `R5DecoratorAbiTest`: an add-on without the version, only in an image built with `R5_DECORATOR_ABI_TEST=1`.
- `scripts/apply-desktop-native.py` creates the directory of a new component.

Mistake and fix: a heredoc turned `
` and `` in two inserted strings into a real newline and a bell character; `DecorManager.cpp` failed to compile. Fixed before the full jam. The Windows checkout had CRLF in `distro` and `scripts`, so `jam-r5-raw.sh` stopped at `sh -n m8-run`; checked out again with LF.

Tested: `jam -q app_server R5Decorator R5DecoratorAbiTest BeDecorator FlatDecorator MacDecorator WinDecorator` exit 0; `jam-r5-raw.sh` with `R5_DECORATOR_ABI_TEST=1` `jam_exit=0`, `mesa_exit=0`. `haiku.hpkg` lists `add-ons/decorators/R5Decorator`; the image has `R5DecoratorAbiTest` in `system/non-packaged/add-ons/decorators` only. QEMU (KVM, a copy of the image, window): boots to the Welcome window with the default decorator. The user then ran the test card (select R5, resize from the edges and corners, the scroll bar, move by the tab, select the test add-on) and reported that it worked. Syslog of that boot: `decorator: r5 loaded`, then `app_server: decorator R5DecoratorAbiTest refused: abi 0, need 1`, then `decorator: r5 loaded` again; no app_server crash.

Not tested: stacking and tiling with the R5 frame, outline resize (`B_OUTLINE_RESIZE`), the left-titled look, a larger font scale. No screenshot in this record. Not on the 5625U, not in VirtualBox.

## 2026-11-13 - Network settings in Settings: Connections and Discovery, and .local after the network is up (build 10062)

Problem: Settings only had a Network row that opened the separate Network program. `r5-mdns` (in `net_server`) joined `224.0.0.251` once at start with `INADDR_ANY`, before Wi-Fi and DHCP were up; the result was not checked and the join was never tried again, so `.local` names could not work after a normal start. The host name was read once, so a rename was not announced.

What changed:
- `distro/zeroconf/MdnsService.cpp`: the groups are joined per interface (`imr_interface` = its address, `ff02::fb` on its index) as soon as it has an address, and left when it goes; a join announces at once. The interfaces are watched with `start_watching_network()`, the files `hostname`, `discovery` and `services` with the node monitor. A failed join or announce is logged once. A rename is announced at once. `network/discovery` (`discoverable true|false`, Settings) turns announcing and answering off; R5's own `.local` lookups do not depend on it. SSH and FTP are announced (`_ssh._tcp`, `_ftp._tcp`) while they are enabled.
- Settings, Network: Connections replaces the Network row of `LegacyPages.cpp`; Discovery sits under it; Wi-Fi stays. Both follow the approved mockup `docs/design/settings-mockup/network.html` and need the lock. Like Display, a change is applied at once after `AdminChangeAllowed()`, through the calls the Network program uses (`BNetworkSettings`, `BNetworkInterface`, `resolv.conf`). The Network program's own parts are used unchanged: `IPAddressControl`, `media_type_to_string()` (ifconfig), and its service add-ons with `NetworkSettingsAddOn`, `ServiceListItem` and `ServiceView`. Details in `docs/SETTINGS.md`.
- `distro/artwork/r5-os-logo.jpg` and `r5-os-logo-on-black.png` removed (old, unused by the build; the input of the distill scripts, which stay).

Mistake and fix: during this work the shared WSL tree was forced to a new Haiku checkout, which threw away the 69 files in which R5's `haiku/` differs from Haiku `4aae8640c9` (among them `src/apps/aboutsystem/Jamfile` with `system` in `UsePrivateHeaders`). AboutSystem then failed on `r5_os_version.h`, and `apply-radeon.py` on a missing anchor. The 69 files were copied back from `origin/main:haiku/`; apply and the image build work again without changes to the scripts.

Tested: `jam -q net_server` and `jam -q Settings` exit 0; `jam-r5-raw.sh` `jam_exit=0`. QEMU (KVM, usernet, `-snapshot`): syslog `mdns: joined 224.0.0.251 on /dev/net/virtio/0 (10.0.2.15)` and `mdns: joined ff02::fb on /dev/net/virtio/0`; one line `mdns: IPv6 announce on /dev/net/virtio/0: Network is unreachable` (the IPv6 send path is the same as before; probably not new, not proven). Both pages open under Network with the lock icon and the Network icon; the layout was reviewed screen by screen; Discovery lists FTP (off), SSH (on), Telnet (off); Find devices shows Nothing found (usernet has no multicast).

Not tested: Apply of a manual IPv4 or IPv6 address and back to automatic; Revert and Defaults; DNS Edit…; turning SSH or FTP on or off from the page; a rename and its announcement; the lock graying the pages as a standard account; `.local` from another device (VirtualBox bridged or a real LAN); the 5625U and Wi-Fi. MediaTek multicast: only the code was read (the receive filter is set to keep everything), not tested.

## 2026-11-13 - Combined stick after M10: everything open from M10 passes

Image `d0856ac3bf` (main with the Deskbar hang fix #4235 and the Mesa release build #4234, plus AMD microcode #4231). Boot 1 (`gpu_selftest true` only): `check` PASS (24 lines). As standard account `test`, `check-user` PASS: r5-gl-test (Zink on RADV) and VulkanTeapot (RADV) `pixels ok max 2`, exits after 1 and 5 s (round 5: time-outs after 180 s); the isolation test hung the ring as before, and the reset brought it back: `[125.799] gpu hang ring gfx seq 1662 after 10004 ms`, `[125.824] reset psp ring stop ok 80030000`, `[125.825] gpu reset mode2 ok`, `[125.944] gpu selftest after reset ok`. Deskbar: Terminal opened and closed from Deskbar, no hang. Boot 4 (`gpu false`): `check` PASS (round 5 hung). Shutdown of boot 1: 9 s from `boot-next` to the last heartbeat. Syslog time stamps work (`KERN: [0.173] …`).

Speed: much better than rounds 3-5 (no periodic sync), but some self-test stages are still slower than round 1: vulkaninfo 5.5 s (1.6), gl 11.4 s (0.7), window tests 11-18 s (8-9). Not explained yet (a cold shader cache on a fresh stick is a candidate).

## 2026-11-13 - AMD processors load their microcode update again

Problem: on the Ryzen 5 5625U every thread logged `find_microcode_amd incorrect alignment` and `no fw update found for this cpu`, so the CPU kept the BIOS microcode (`0xa50000f`). The matching patch in `microcode_amd_fam19h.bin` (equiv `a500`, 5568 bytes) starts at an offset that is 4 mod 16, and the loader skipped any patch that was not 16-byte aligned.

What changed (`distro/kernel/src/system/kernel/arch/x86/arch_cpu.cpp`):
- A patch that is not aligned is copied into one 16-byte aligned buffer that lives as long as the kernel, the way Linux copies a patch out of the container before loading it (`arch/x86/kernel/cpu/microcode/amd.c`). It is read only through that pointer, also by the other threads.
- A thread that already reports the new level (the second thread of a core shares its microcode) logs `already at revision` instead of `update failed`.

Tested on the 5625U (combined stick, 13 Nov, image `d0856ac3bf` = main + this PR): `CPU 0: updated from revision 0xa50000f to 0xa500012`, the other first threads the same, the second threads `already at revision 0xa500012`; boots 1 and 4 PASS. QEMU cannot test it (no microcode under a hypervisor). Not tested: other AMD families.
## 2026-11-13 - Deskbar no longer hangs after an app it started quits (kernel, upstream Haiku fix)

Problem: in QEMU, after closing Terminal or AboutSystem started from Deskbar, Deskbar stopped drawing. Three of its threads (`w>Twitcher`, `w>Deskbar`, `_BMediaRoster_`) used about 52 s CPU each; `strace` showed an endless `block_thread(0x0, 0x0) = B_INTERRUPTED (0 us)`.

Cause: `_user_block_thread()` wrote `B_INTERRUPTED` (or a timeout) into `user_thread->wait_status` when a signal interrupted the wait. libroot's `rw_lock_wait()` (used by `BLooperList` since Haiku b6441edfac) retries on `B_INTERRUPTED` without resetting `wait_status`, so every retry returned at once, and the real wake-up from `_kern_unblock_thread()` was ignored because `wait_status` was no longer positive. One signal (here most likely SIGCHLD when the child app quit) left the waiting threads spinning forever. Upstream Haiku ticket #20020.

What changed: `distro/kernel/src/system/kernel/thread.cpp` takes Haiku `cf3a20899c` (10 Nov 2026, Haiku MIT; an upstream import, not an R5 change): the interrupt or timeout is no longer stored in `wait_status`, and `user_unblock_thread()` refuses a positive status and wakes with `B_OK`.

Tested (QEMU/KVM, not on hardware): a small test (`blocktest`, private syscalls, not in the image) waits like `rw_lock_wait()`, gets SIGUSR1, then is woken. Old image (main at 3958ead4a6): `loops=4692233 result=0x1 FAIL` (wake-up lost, busy loop). Image with the fix: `loops=2 result=0x0 PASS`. The Deskbar hang itself did not reproduce on demand in four tries on the old image (timing-dependent), so the Deskbar result rests on the matching signature (`strace`) and the test above. The test image was jammed without `pin-mesa-packages.sh`, because the shared WSL tree pin holds newer Mesa packages from another branch.

## 2026-11-13 - Mesa as a release build (faster shader compiles)

Problem: Mesa (RADV, Zink, llvmpipe, Lavapipe) was built `debugoptimized`: asserts and NIR/ACO validation stayed on, so shader compiles and program starts were slower than in a distribution build (slowness report for the 5625U, item 4).

What changed: `distro/mesa/build-radv.sh` configures `-Dbuildtype=release -Db_ndebug=true` (meson reports `buildtype release`, `optimization 3`, `b_ndebug true`). New packages `mesa-25.3.6-5`, `mesa_radv-25.3.6-7`, `mesa_lavapipe-25.3.6-4`; the pin, the install check, `check-egl-vendor.py`, `check-pre-stick.py` and `distro/gpu/COMPAT` move along. No source change.

Tested: see the PR (QEMU, the software paths). Not tested: RADV on the 5625U (next combined stick).

## 2026-11-13 - M9 and M10 done: the graphics chip is the default on the 5625U (build 10061)

The M10 stick, five rounds on 13 Nov, image `cursor/m9-m10-stick` (= PR #4226). Round 5 (`32fd154126`): boot 1 (only `gpu_selftest true`) every `check` line PASS: `radeon_hd: gpu available`, RADV device 0, Zink on RADV, GLTeapot window on Zink, about 2200 FPS. Boot 2 (`gpu_hang_test 1`): one hang, `reset psp ring stop ok 80030000`, `gpu reset mode2 ok`, `gpu selftest after reset ok`, Zink and RADV again. Boot 3 (`gpu_hang_test 2`): `gpu off until reboot: second hang`, then llvmpipe and Lavapipe. Boot 4 (`gpu false`): the self-test and `window driver llvmpipe: gpu off`; GLTeapot about 1000 FPS. `docs/GRAPHICS.md` `GFX9 reset on GC 9.3` is now fixed; `AGENTS.md` and the M9/M10 rows say so. What's new and build 10061.

The way there: round 1 had no PSP ring stop, so the restart failed (`PSP ring init 0x80020115`); Deskbar crashed on a cut-short settings file (fixed in libbe, #4232). Rounds 3-5 added a periodic sync to keep logs after the power button; it held the block cache lock and stalled every program 10-25 s (slowness report, side session). The self-test ran again at the next Sign in and froze the machine in round 4; Login now starts it once per boot, after Tracker and Deskbar.

Open (not claimed as done): as standard account `test`, r5-gl-test and VulkanTeapot timed out (180 s, no output) in round 5; `check` hung in boot 4; the speed without the periodic sync is not yet measured on the 5625U; the shutdown time and the long press at power-off are not measured (the heartbeat now syncs and the syslog has time stamps for the next stick); `0x1636`/`0x1638` stay opt-in until one is tested. Separate PRs: AMD microcode (#4231), a Mesa release build. The CPU already boosts (APERF/MPERF about 3.0 GHz average); CPPC is an idea for later.

## 2026-11-13 - M10 stick, first run: boot 1 passed, the reset did not come back; Deskbar crash

Stick (13 Nov), image `cursor/m9-m10-stick` at `7ea2f881f2`. Boot 1 (only `gpu_selftest true`): every `check` line PASS: `radeon_hd: gpu available`, RADV device 0, `egl: opengl zink: zink Vulkan 1.4(AMD Radeon Graphics (RADV RENOIR))`, VulkanTeapot and `gl` `pixels ok max 2`, every GLTeapot window action ok; GLTeapot from Demos at about 2200 FPS (user). As the standard account `test`, `check-user`: r5-gl-test and VulkanTeapot on RADV, isolation owner unchanged and fault seen; only `isolation: exit 0` failed.

Found:
- The isolation client's write faults (`vm fault vmid 4 addr 0000000080000000`), and the faulting job stalls the ring. Before M10 the watchdog declared the device lost (ECANCELED); now it is a hang and a reset, and the client's own 10 s wait returned `B_TIMED_OUT` first. `r5-gpu-isolation` accepts both; the guarantee (owner unchanged) is checked by the parent as before. A fault that stalls the ring still costs a reset: open.
- The reset did not come back, in boot 1 (after the isolation hang) and in boot 2 (`gpu_hang_test 1`): `gpu reset mode2 ok`, then `PSP ring init 0x80020115`, `k0 fail fence`, `gpu off until reboot: reset failed`. Linux v6.12 stops the PSP ring before a reset (`psp_suspend()` -> `psp_v12_0_ring_stop()`: `GFX_CTRL_CMD_ID_DESTROY_RINGS` to `C2PMSG_64`, 20 ms, bit 31). `r5_gfx9_kernel_reset()` now does the same first (`r5_gfx9_psp_ring_stop()`, `radeon_hd: reset psp ring stop ok|timeout <hex>`). The boot path is unchanged. Recorded in the `GFX9 reset on GC 9.3` draft.
- Deskbar crashed twice in boot 2 in `TReplicantTray::LoadAddOn` -> `BMessage::AddString`. Its add-on list `~/config/settings/deskbar/replicants` was 254 bytes with a header that says 321 (cut short by the restart after a save); `Unflatten()` failed and left `fAddOnSettings` half built. Deskbar now reads the file into a message of its own and keeps only paths that load. `read-stick-logs.py` copies that file.
- The card was too short: it did not say plainly to open Terminal and type `check`. Boots 3 and 4 did not run.

## 2026-11-13 - The graphics chip is used by default on the 5625U (M10 step 7, draft, not booted)

Problem: the GPU path (RADV, Zink, the render node) stayed opt-in per machine, through about ten radeon_hd switches. M10 makes it the default on the one GC 9.3 machine that passed M4-M8, and keeps software as the fallback.

What changed:
- The four checks at boot (`r5_gpu_checks.h`, pure functions): the device-table row is `release-supported` (`r5Level`; only `0x15e7`), the five GFX blobs match their sha256 (`r5_gfx9_firmware.h`, hashed in the kernel with `r5_sha256.h`; before, only the build checked them), the fixed GFX9 start passes (K0 fence with readback, K1, K2; no new GPU work), and no `gpu false`. One line per boot: `radeon_hd: gpu available` or `radeon_hd: gpu not available: <opt-out|not release-supported|switched off|firmware|selftest>`.
- `R5_GPU_CAP_AVAILABLE` (8), additive in `GET_INFO`, cleared when the GPU is turned off after a hang. A failed check on a release-supported GPU refuses contexts and submits for the boot.
- On a release-supported GPU these default to on: `gfx9_ring`, `gfx9_kernel`, `gfx9_irq`, `gfx9_gart`, `gfx9_vmids`, `gfx9_vmid_per_file`, `gfx9_pasid_map`, `gpu_render`. `false` turns one off; `gpu false` turns all off, the accelerant's own GFX9 path too. `gfx9_workload`, `gfx9_compute`, `gpu_selftest` and app_server's copy stay opt-in. `0x1636` and `0x1638` keep the opt-in until one is tested.
- EGL (`haiku-zink-available.patch`, `mesa-25.3.6-4`): with `gpu_opengl` not set, Zink when the bit is set; new reason `egl: opengl llvmpipe: gpu not available`. The WSI (`mesa_radv-25.3.6-6`) presents through RADV when the bit is set (`gpu_present false` turns it off). `r5-gl-test` (`vulkanteapot-1.0.0-4`) follows the bit. The standard-account limit of M9 is gone for the default case.
- Mistakes found: the M10 stick scripts from the stick-tooling PR (`check`, `boot-next`, `check-user`) were never packed, so the image still had the M8 ones; `mesa_radv-25.3.6-6` packs them. And `boot-next 1` removed the settings file, so Login would not start the self-test and `gpu_hang_test` (boots 2 and 3) would never start; boots 1-3 now write `gpu_selftest true` and nothing else besides the test switch.
- A new Windows worktree checks out CRLF; `apply-overlay.sh` copied CRLF Jamfiles into the Haiku tree and the jam failed in usb_webcam. Checked out `distro` and `scripts` with LF and jammed again.

Host test: `scripts/test-r5-gpu-checks.cpp`, `ok gpu checks 49 cases` (including the real blobs). QEMU (KVM, no AMD GPU, radeon_hd does not attach), branch `claude/m10-gpu-default`: with no settings file the desktop comes up, no `egl:` and no `radeon_hd: gpu` line, `pixels ok llvmpipe only` (r5-gl-test) and `pixels ok lavapipe only` (VulkanTeapot); with `gpu false` the line `egl: opengl llvmpipe: gpu off` and the same pass lines; `boot-next`, `check` and `check-user` are in `/boot/system/bin`. Screendump `docs/images/gpu-m10-qemu-default.png`. Not tested: the 5625U (every check, the defaults, Zink and RADV by default, `gpu false`), a standard account.
## 2026-11-13 - Programs no longer crash on a settings file that was cut short

Problem: on the 5625U, Deskbar crashed at start and media_server at shutdown, both in `BMessage::_AddField`. Their settings files had been cut short by the power button: the file had its new size but old blocks (Deskbar's `replicants`: a header for 22 fields in 254 bytes). `BMessage::Unflatten()` read the header, then a short field table, and returned an error without resetting the message: `field_count` stayed 22 over a half-read table, and the next `Add*()` walked garbage.

What changed: `distro/desktop/src/kits/app/Message.cpp` (Haiku `src/kits/app/Message.cpp`, MIT, copied unchanged, then one R5 snippet): a short read of the field table frees it and resets the header, as the data read right below already did. A program that unflattens a damaged file now gets an empty message and an error, and can go on.

Tested: see the PR (QEMU, a small program that unflattens the real 254-byte file from the stick and then adds a field). Not tested on the 5625U.

## 2026-11-13 - Printers, Mail tray menu and the Tracker version column (not built, not booted)

Three small bugs from Haiku Trac, picked from `generated/issues-2/BRIEF.md`. Each cause was read in the source; nothing was built or run. Copies of Haiku files are in `distro/rest/` (applied by `apply-rest-native.py`); the Tracker file was already an R5 copy in `distro/desktop/`. R5 lines are in SPDX-Snippet blocks (MIT).

- Printers: "No pending jobs" no longer repeats itself ("No pending jobsNo…") after Make default. Cause: `BStringFormat::Format()` appends to its output, and `PrinterItem::UpdatePendingJobs()` did not clear `fPendingJobs` first. `PrinterListView.cpp`. [#2266](https://github.com/r5-operating-system/r5os/issues/2266), Trac 16103.
- Mail tray menu: "Open Inbox Folder", "Open Mail Folder" and "Open Draft" can be translated. Cause: these items are file names in `~/config/settings/Mail/Menu Links` and were shown as they are on disk. The three standard names now go through `B_TRANSLATE`; other links keep their file name. Limit: the Dutch lines are not in a catalog yet (R5 has no own catalogs in `distro/`; that belongs with #4044). `src/servers/mail/DeskbarView.cpp`. [#2227](https://github.com/r5-operating-system/r5os/issues/2227), Trac 16002.
- Tracker: the Version column (in Open with… and in Tracker windows) shows the version number (`major.middle.minor`) instead of the version's free-text `short_info`, which often held a description. `distro/desktop/src/kits/tracker/WidgetAttributeText.cpp`. [#3405](https://github.com/r5-operating-system/r5os/issues/3405), Trac 19128.

Dropped from the brief, with the reason:
- Input "Accept first click" (#2489): app_server saves and loads the value; the cause is not visible without a test, and the fix would be in app_server.
- Input device names (#2253): the name is also the key for the settings and the list; translating it needs a separate display name.
- Input duplicate keyboard (#2174) and Mail menus cut off (#2924): need a reproduction.
- Mail reply account (#3526): there is a setting for this ("account from mail"); the default is the default account. Changing the default is a product choice.
- Sounds names (#2042), Locale Defaults (#2285), Shortcuts wording (#3175), ProcessController (#3719, #2073), Dutch catalogs (#4044): larger, a design choice, or need a screen test.

Not tested: no jam, no QEMU boot. On the user's decision (13 Nov 2026) the three issues are closed and the tracker says `fixed` with "not built and not tested"; they go into the next test build, and a needed follow-up is commented on the issue.

## 2026-11-13 - Small fixes in Terminal, CharacterMap, ShowImage, MediaPlayer, Expander and open (not built, not booted)

Six small application bugs from Haiku Trac, picked from `generated/issues-1/BRIEF.md`. Each cause was read in the source; nothing was built or run. The changed Haiku files are copied into `distro/rest/` (applied by `apply-rest-native.py`), with the R5 lines in SPDX-Snippet blocks (MIT).

- Terminal links a path with `+` (`mkdir c++`, Alt+Ctrl over it). Cause: the link check for file names used the selection word characters (`:@-./_~`). A separate `kPathAdditionalWordCharacters` with `+` is used for links only; double-click selection is unchanged. `TermConst.cpp/.h`, `TermViewStates.cpp/.h`. [#1602](https://github.com/r5-operating-system/r5os/issues/1602), Trac 13596.
- CharacterMap: Alt+C copies the selected character. Cause: the filter field keeps the focus, so the default copy shortcut went to its empty selection. The window now takes Alt+C: text selected in the filter field is copied as before, otherwise the character. `CharacterWindow.cpp`. [#3944](https://github.com/r5-operating-system/r5os/issues/3944), Trac 20306.
- ShowImage: the window zoom button fits the window to the image instead of going full screen. Full screen stays on the View menu, the toolbar and Enter; in full screen the zoom button leaves it. `ShowImageWindow.cpp`. [#3310](https://github.com/r5-operating-system/r5os/issues/3310), Trac 18869.
- MediaPlayer: a clip shorter than one video frame (25 fps) no longer crashes with a divide error. Cause, from the Trac debug report: `Controller::_TimePosition()` divides by `_FrameDuration()`, which is 0 for such a clip. Guarded there, in `TimePositionFor()` and in the resume question. `Controller.cpp`. [#2455](https://github.com/r5-operating-system/r5os/issues/2455), Trac 16600.
- Expander shows the error when the unpack command is missing, instead of a blank window. Cause: when the command fails at once, its output closes before its error is read, and the error was dropped. The rest of the error output is passed to the window before the end. Limit: while only listing the contents, the window still ignores errors (unchanged). `ExpanderThread.cpp`. [#2271](https://github.com/r5-operating-system/r5os/issues/2271), Trac 16114.
- `open` accepts a URL with spaces. Cause: `BUrl(url, true)` does not encode (`SetUrlString` drops the result of `UrlEncode`), and a space makes the URL invalid. `open` now passes spaces as `%20`. `libbe` is not changed: fixing the flag there would double-encode URLs that other programs already pass encoded. `src/bin/open.cpp`. [#2384](https://github.com/r5-operating-system/r5os/issues/2384), Trac 16405.

Dropped from the brief: StyledEdit font menu (#1965, the ticket is only a screenshot) and `pkgman search` width (#3232, the table truncates on purpose; wrapping is a larger change).

Not tested: no jam, no QEMU boot, no hardware. On the user's decision (13 Nov 2026) the six issues are closed and the tracker says `fixed` with "not built and not tested"; they go into the next test build, and a needed follow-up is commented on the issue.

## 2026-11-12 - OpenGL through Zink: the driver choice and the window path (M9 steps 1-4, QEMU only)

Problem: Zink was built into `libEGL_mesa` but could not show a frame. `haiku_swap_buffers()` presents with `flush_frontbuffer()`, and `zink_flush_frontbuffer()` returns at once without a kopper swapchain. Recorded in QEMU before the change: `GALLIUM_DRIVER=zink LIBGL_ALWAYS_SOFTWARE=1 GLTeapot` opened a white window, printed nothing, and kept running.

What changed:
- `distro/mesa/patches/haiku-zink-present.patch` (applied by `build-radv.sh` with a grep guard), package `mesa-25.3.6-3`; pin, reject list (`-2`) and `check-egl-vendor.py` moved in the same commit.
  - The driver choice of M9 decision 3, once per process: `gpu_opengl true` in the radeon_hd settings selects Zink when an entry exists under `/dev/gpu/<driver>/`. Syslog lines `egl: opengl zink: <renderer>` or `egl: opengl llvmpipe: gpu off|forced failure|no render node|zink failed`. Without `gpu_opengl true`, or with `LIBGL_ALWAYS_SOFTWARE`/`GALLIUM_DRIVER`, no line and llvmpipe as before.
  - The present hook: a Zink back buffer is mapped for reading and copied into a `BBitmap` for `BitmapHook::SetBitmap()`, with two bitmaps kept for reuse.
  - Mistake found on the way: a pbuffer crashed in `eglMakeCurrent` on every driver, because `update_size()` asked a window that a pbuffer does not have. Fixed in the same patch.
- `vulkan_loader-1.4.367-4`: the stick-41 self-test listed Lavapipe as Vulkan device 0 and RADV as device 1 on the 5625U. Zink takes device 0 and refuses a CPU device, so it would have fallen back. The Khronos loader's own device sort (GPU before CPU, Linux only until now) is turned on for Haiku (`distro/vulkan/patches/haiku-device-sort.patch`).
- `r5-gl-test` (MIT, `distro/graphics/src/bin/r5-gl-test`, shipped in `vulkanteapot-1.0.0-3`): a fixed OpenGL frame in a 256 × 256 pbuffer, compared between two runs with `r5_pixels_compare()`. It creates a `BApplication`: llvmpipe's display target is a `BBitmap`, which crashed without one (second mistake found in QEMU).
- Self-test stages `gl` and `gl zink-cpu`; window cases `GLTeapot` and `GLTeapot-zink-cpu`.
- References read, not copied: air/OS `airos-works/mesa` `75bfea6` (bitmap reuse) and `5217dc488` (present hook, from Summit's patch). No code from them.

Tested in QEMU (KVM) only, branch `claude/m9-opengl-zink-fc7eb3`, results in `docs/GPU-OPENGL.md`: `pixels ok llvmpipe only` (gl), `pixels ok max 2 share 0.6% limit 1%` (gl zink-cpu), `window driver zink: …` with every action `ok`, no `egl:` line without the setting, `no render node` and `forced failure` with it. GLTeapot turned at 551 FPS through Zink on Lavapipe. Not tested: the 5625U, RADV under Zink, the device order after the loader change, and `zink failed` / `gpu off`. In QEMU the self-test also showed `main`'s `window vkcube` stage hanging for 30 minutes under TCG; with KVM it passed.

## 2026-11-12 - The graphics chip is reset after a hang (M10 steps 5-6, draft, not booted)

**Self-test against a second client (AFTER-M8 item 4).** Cause: the kernel stage wait (`gpu_stage_pace_wait` in `r5_gpu.cpp`) waited for the fence to be *equal* to its own sequence. There is one ring and one fence for every client. On stick 46 boot 1 app_server's copies kept submitting, so by the time the marker looked, the fence was already past its sequence (`kern 314624 fence 314624`) and never equal to it. After 5 s it printed `mark selftest timeout 5000 ms`, though its job had landed. Without app_server's copies (boot 2) nothing passed it, so it saw equality after 1 ms. `skipped, gpu lost` was printed for every stopped series, also when the device was not lost; that is why the GPU looked lost while app_server's submits kept landing: it was not lost. The IB in the dump (`0x210000000`) was app_server's because `sLastIbVa` is shared by every submit; that dump is a log only. The fence slot is not the cause. Fix (also in `generated/gpu-m9/SELFTEST-FINDINGS.md`): the wait is now "at or past" (`r5_fence_reached`); the sequence is 64 bits and only grows, so it does not wrap in practice (at a million jobs a second, after more than 500 000 years), and no wrap handling was added. `skipped, gpu lost` is printed only when the device is lost; otherwise `radeon_hd: p skipped: <step> <timeout|priv|room|build>`. A hang dump of a self-test step names its own indirect buffer (`<step> own ib <va>`), not `sLastIbVa` of another client. The watchdog uses the same test, so a job that a later job already passed is never a hang. Host test: the fence jumps from `sequence - 1` to `sequence + 1` between two polls; the wait ends on the second poll, and the old test never matches.

Shared VMID 1, checked in the code, not on a boot: the self-test pages are at the top of the low range (`R5_GPU_VA_MAX - 0x50000` up to `R5_GPU_VA_MAX - 0x6000`) in the shared VMID 1 tree. `r5_vm_va_fits` does not reserve that range, so a client on VMID 1 could map a buffer there, and the self-test would overwrite and then clear that PTE. libdrm's VA manager hands out the low range from the bottom, and app_server's IB was at `0x210000000`, so this did not happen on stick 46. With `gfx9_vmid_per_file` every file has its own tree and the clash cannot happen. Not changed: reserving the range would change the VA range that `GET_INFO` reports.

**Hang policy.** `r5_hang.h` (MIT) holds one pure function, `r5_hang_step()`: the state and one event (hang, reset ok/failed, self-test ok/failed) give the new state and the actions. The kernel core runs them. First hang: the hang line, every file with a context is lost, mode-2 reset, the fixed GFX9 sequences again in contract order, the kernel self-test (the stage P marker), then new contexts work. Second hang, failed reset or failed self-test: the GPU is off until the next boot; the node refuses contexts and submits, and `GET_INFO` reports `R5_GPU_CAP_LOST` without `R5_GPU_CAP_RENDER`. A lost file gets `ECANCELED` on submits and waits and `CAP_LOST` until it destroys its context; the existing libdrm path turns that into `VK_ERROR_DEVICE_LOST`. Lines: `radeon_hd: gpu hang ring gfx seq <n> after <ms> ms`, `radeon_hd: gpu reset mode2 ok|failed`, `radeon_hd: gpu selftest after reset ok|failed`, `radeon_hd: gpu off until reboot: <second hang|reset failed|selftest failed>`. Host test `scripts/test-r5-hang.cpp`: one hang, two hangs, a reset fail, a self-test fail, stray events, a hang while a second client works, and the hang IB.

**Mode-2 reset in the kernel.** `radeon_hd/r5_smu12.cpp` is ported from the MIT Linux v6.12 files `smu_v12_0.c:208-211`, `smu_cmn.c` (`__smu_cmn_poll_stat`, `__smu_cmn_send_msg`, `smu_cmn_send_smc_msg_with_param`), `renoir_ppt.c` (the mailbox registers) and `smu_v12_0_ppsmc.h` (`0x1E`), with AMD's copyright and permission notice. The accelerant's copy in `gfx9_start.cpp` is not called; it stays the reset-on-init step inside the ring start, so the restart sends mode 2 a second time as part of that unchanged start. `r5_gfx9_kernel_restart()` runs `r5_gfx9_prepare` and `r5_gfx9_start` unchanged, then K1 and K2 as at boot. K1 keeps the handler and MSI vector from boot; K2 deletes its old system area before the new one. `r5_gfx9_after_restart()` sets the new user fence to the last sequence handed out. No register, PTE flag, invalidate word, ring content or firmware of a fixed section changed.

**Fault line (AFTER-M8 item 11).** `radeon_hd: vm fault vmid <n> addr <hex> status <hex>`, at most once per second, with `VM_L2_PROTECTION_FAULT_STATUS` of the GFX hub read after one dummy read and bit 0 of `VM_L2_PROTECTION_FAULT_CNTL` set, as in Linux `gmc_v9_0.c:656-665` and `675-676` (Linux leaves that bit set too). The M5 pasid lines stay one per fault (check-user reads them per VMID).

**Review fixes (PR 4222 review).** Mistakes found in the first version and fixed: (1) the restart could touch the chip before it was back: the reset now keeps the PCI header, clears bus mastering, sends the SMU message, writes the header back and waits for `RCC_CONFIG_MEMSIZE` to read other than `0xffffffff`, the frame of Linux v6.12 `amdgpu_device.c:5188-5242`; (2) the stale end-of-pipe drain had changed the boot K1, now only the restart does it; (3) the reset and restart ran up to about 4 s with the GPU lock held in the retire thread, so `GET_INFO`, close and app_server blocked: the lock is dropped and every other path that can reach the chip waits on `sResetting` (`gpu_wait_reset`, also after each wait inside a call and in close), and the SMU poll sleeps after the first millisecond; (4) the file VMID manager was set back to empty at REOPEN while lost files still held trees: owners now stay and every slot flushes on its next use (`r5_vmid_after_reset`, host case); (5) the one-second gate also hid the M5 pasid fault lines; (6) the self-test printed a second `mark selftest ok` without ms; (7) parked buffers were freed at the hang while the hung CP could still read them; now they are freed after a restart that worked (the hub must be programmed for the page-table writes), or at OFF when that hang's reset worked; after a second hang or a failed reset they stay allocated until reboot; (8) the fault register write is now cited and in the draft contract; (9) the `gpu_hang_test` pages were not freed at OFF, now they are (the hang word set to 1 first). Own review after these fixes: a restart whose K1 failed counted as ok, now it fails; a wrong self-test read-back now logs `mark selftest readback <hex>`. Review by the stick-tooling session: a failed restart was reported as `selftest failed`, now `reset failed` with no self-test line (policy case); the two interrupt-off writes before the reset are now in the draft contract; the fault status is read and cleared only for a printed line (the second fault printed 0, and a storm did three MMIO accesses per fault); a file that was guilty in a first hang stayed guilty after it destroyed its context, now lost and guilty clear together and the global guilty file is cleared at REOPEN.

**`gpu_hang_test <n>`** (test switch, off): armed by the self-test's last call (`R5_GPU_IH_COUNTS`), then the retire thread submits n jobs one after another, each a `WAIT_REG_MEM` on a GTT dword that stays 0 (`r5_hang_ib.h`, in `scripts/check-pm4.py`).

**`scripts/test-r5-gpu` (AFTER-M8 item 12).** The invalidation-range text now matches (three tabs, as in the file). What stopped the program in a fresh checkout or worktree is the inputs under `generated/`, which is not in git; such an input now prints `skip <path>: not in this checkout` and the program goes on.

Host, 12 Nov 2026 (WSL, g++ -std=c++17 -Wall -Wextra -Werror): `ok hang policy 10 cases`; `python3 scripts/check-pm4.py`: `ok pm4 58 streams, 89 opcodes`; `scripts/test-r5-gpu.cpp` in a worktree without `generated/linux-ref`: `skip generated/linux-ref/...` and `ok gpu api 1.0 walk`.

Limits: not booted on the 5625U; the reset, the restart, the second `0xdeadbeef` and the self-test after the reset are untested on hardware (stick boots 2 and 3). Each restart takes new ring, fence, IH and GART pages from the boot pool (at most one per boot). Off reports `CAP_LOST` without `CAP_RENDER`; the availability bit is PR C. QEMU has no AMD GPU, so it shows only that the desktop is unchanged. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-12 - Test tools for the M10 stick: boot-next, check, check-user (PR D)

The M9 + M10 stick has five boots (the default, `gpu_hang_test 1`, `gpu_hang_test 2`, `gpu false`, and 1b if the default fails). Hand-written settings files and copied logs were the M7 and M8 mistakes (a root-owned file cannot be overwritten, a second `check` overwrote the first boot). `distro/graphics/boot` now has `boot-next`, `check` and `check-user`, all MIT. `boot-next` removes and rewrites the `radeon_hd` settings file, refuses until `check` has run for the boot that just ran, notes the next boot in `/boot/home/m10/next`, and restarts on `y`. `check` finds its boot from the settings file, compares it with `m10/next`, prints PASS or FAIL per line from the brief, waits for `selftest done` and for the late hang lines, runs `r5-gl-test --selftest` and `VulkanTeapot --selftest` on boots 2 to 4, and copies its files to `/boot/home/m10/boot<k>/`. A directory with a `check.txt` is never reused: the next run goes to `boot<k>-2`. `check-user` runs the three programs of the standard-account test. `scripts/read-stick-logs.py` also copies `/boot/home/m10/` and `/boot/home/users/*/m10/`. `pack-radv.py` also puts the three scripts in `/bin`.

Tested on the host only, with a Git Bash `sh`, stub programs and a made-up syslog (stick 46 is not in this checkout; stick 41 was run as boot 1 and mostly FAILs: no boot marker, no contract lines, llvmpipe first, no `gl` stage). Not run on Haiku, not run on the 5625U, the stick reader was not run against an image, and the lines of PRs A, B and C are matched to the brief, not to their code. Two optional boots follow boot 4. Boot 5 (`boot-next 5`): the M6 contract settings plus `gpu_app_server true`; `check` passes on `mark selftest ok <n> ms` with n under 5000 (AFTER-M8 item 4: stick 46 timed out at 5 s while the copy ran), fails on `mark selftest timeout`, and wants `gpu copy on scanout` and no `gpu copy off`. Boot 6 (`boot-next 6`): the same plus `gpu_app_server_fail true`; `check` wants exactly one `app_server: gpu copy off: forced failure`. Boot 1 prints `look: pointer stays visible while a window moves` and lists the `win-*.txt` files. Shutdown time: `boot-next` writes the time to `~/m10/shutdown-start`, then a background loop writes the time to `~/m10/alive` every second until the machine goes down; the next boot's `check` prints `INFO shutdown of boot <k>: <s> s` (start to the last heartbeat that reached the disk, so it is a lower bound on the time to power-off, and boot 4 needs a `boot-next` after it to be measured). Review: the hang counts match `gpu hang ring`, boot 3 looks for the llvmpipe line only after `gpu off until reboot`, and the stick reader skips a file over 64 MB.

## 2026-11-12 - VirtualBox waits until a build is done

`scripts/run-vbox-r5.ps1` stops with "A jam or QEMU run is busy in WSL; try again when it is done." while `/home/nickr/r5os/.jam.lock` is held or `jam` / `qemu-system-x86` runs in WSL, so it no longer copies a half-written `r5-os.image`. The check runs once, just before the image is converted (a current VDI is still booted while a jam runs), not during the copy. Only exit 1 of `flock` / `pgrep` counts as the answer; any other code stops with "Cannot ask WSL ...". Tested: busy (a real jam held the lock; also a 20 s test lock); free only with a scratch lock and non-matching process names, because a jam was running.

## 2026-11-12 - Wi-Fi works on the 5625U; the Deskbar list shows each network once

Stick 51 (`7df60ccc53`, the code of `main` after PR #4215, sha256 `f5d21996…`): the owner joined a WPA2 network with the MT7921 and reports that Wi-Fi works. No kernel panic. No syslog was collected for this boot, so DHCP and the transfer speed are not on record. Bluetooth and a long idle were not reported.

The network list in the Deskbar showed most networks several times. A scan returns one entry per access point, and NetworkStatus made a menu row for each, so a mesh or a router on 2.4 and 5 GHz appeared once per access point. It now groups by name with `GroupWirelessNetworks()` from `<R5WiFiNetworkList.h>`, the same rule the Wi-Fi page in Settings uses: one row per network, its strongest access point, and hidden networks without a name left out. The network in use stays marked. "<no wireless networks found>" now also shows when only hidden networks are around. `distro/rest/src/apps/networkstatus/NetworkStatusView.cpp`, MIT snippet. Tested: `jam -q NetworkStatus` builds with no warnings in that file. No image built and nothing booted.

## 2026-11-12 - Kernel panic when joining a WPA network: the link domain has no address module (build 10060)

Stick 50 (`d6b2471ed4`, sha256 `177cbd31…`): the NetworkStatus menu no longer crashes, the network list shows, and joining "Skynet" with a password got through association. Then the kernel stopped in KDL (photo): `PANIC: vm_page_fault: unhandled page fault in kernel space at 0xb0`, thread `wpa_supplicant thread`, in `get_interface_address()` ← `datalink_is_local_address()` ← `datalink_send_routed_data()` ← `socket_send()` ← `sendto` from `wpa_supplicant` `l2_packet_send()` ← `wpa_supplicant_send_2_of_4()`: message 2 of the WPA 4-way handshake. The syslog on disk ends before the join; the KDL screen is the evidence.

Cause: an R5 change in `datalink_send_routed_data()` (from the IPv6 work, in `distro/rest/.../network/stack/datalink.cpp`) also asks `datalink_is_local_address(address->domain, buffer->destination)` for every routed send. wpa_supplicant sends its EAPOL frames through the link domain (`AF_LINK`), which is registered without an address module (`register_domain(AF_LINK, "link", NULL, NULL, …)`), and the address table hashes through that module. Nothing on R5 had sent link-level frames before this round. Fix (MIT snippet): the check runs only for a domain that has an address module; IP and IPv6 keep it. The `stack` module builds; not booted yet.

Review of all R5 changes in the network stack (`datalink.cpp`, `interfaces.cpp`, `routes.cpp` against Haiku), after this panic: the same NULL module could be reached by any caller of `get_interface_address()` with an `AF_LINK` address, including Haiku's own ioctl paths, because the address table's `HashKey()` checked for an unknown family but not for a domain without an address module. It now hashes such a key like an unknown family (MIT snippet in `interfaces.cpp`); `Compare()` already rejects a different family, so the lookup finds nothing. The other R5 changes were checked and are fine: the IPv6 source-address choice takes and drops references correctly (`Interface::AddressAt()` acquires one), `get_buffer_route()` is only reached for IP domains (Haiku's own code there already uses the address module), the route match checks `mask_address()`'s result, and the default-route fallback only runs with a route that has an interface address. The `stack` module builds; not booted yet.

## 2026-11-12 - Stick 49: deep idle and Wi-Fi come up; NetworkStatus crashed on the Wi-Fi menu (build 10060)

Stick 49 (`f7797d180f`, sha256 `192f0f33…`), one boot on the 5625U, syslog in `generated/boot-5625u-49/syslog`.

- Boot: no kernel panic. The idle-module fix works: `found power/cpuidle module: …x86_cstates…`, then `acpi cpu 0 maps to cpu 0` … `acpi cpu 11 maps to cpu 11` (the MADT fix), `_CST` with C1 (FFH, 1 µs), C2 (I/O, 18 µs) and C3 (I/O, 350 µs), and `using cpuidle module power/cpuidle/x86_acpi_cstates/v1`. `failed to eval _OSC and _PDC` is expected on this firmware. Whether the laptop stays responsive after a long idle was not reported yet.
- CPPC: one `R5 CPPC:` line per CPU, each request's max equal to its own CAP1. The cores differ: highest 186 (cores 4/5/8/9), 181 (2/3), 176 (0/1), 171 (10/11), 166 (6/7) — AMD preferred cores. The race fix holds.
- PCID: `R5 CPU topology: … ecx 0x76d8320b stored ecx 0x76d8320b …`. Bit 17 is clear in the raw word too, so the CPU or firmware does not report PCID on this laptop, and the kernel does not lose the bit. PCID work stops here for the 5625U.
- Wi-Fi: `mt7922wifi` attached: `firmware WIFI_MT7961_patch_mcu_1_2_hdr.bin, WIFI_RAM_CODE_MT7961_1.bin`, `MT7961, revision 0x10`, `firmware running; radio …, 2 streams`, `attached to the wireless stack`, `start_wlan: wlan started`, link down. No network was joined: the menu crashed first.
- NetworkStatus crashed when its Deskbar icon was clicked: `General protection fault` in `BString::BString(const BString&)` from `WirelessNetworkMenuItem::CompareSignalStrength` from `BMenu::SortItems` in `NetworkStatusView::MouseDown`. The Wi-Fi part of the menu (R5's, since before this round) puts "Wi-Fi…" and the current network first and then sorted the whole menu with a comparator that reads every item as a `WirelessNetworkMenuItem`. That path had never run: no earlier stick had a Wi-Fi adapter. Fix (`distro/rest/src/apps/networkstatus/NetworkStatusView.cpp`, MIT snippet): only the network items are sorted, in a vector, and then added. NetworkStatus builds; not booted yet.
- Bluetooth: `h2generic` did not load in this log (nothing opened `/dev/bluetooth` before the crash). Not tested.

## 2026-11-12 - The About icon stays GPL, so the overlay runs again

After the MIT change (#4216), `scripts/apply-overlay.sh` stopped at its first step: `artwork does not match the generator: distro/rest/src/apps/aboutsystem/AboutSystem.rdef`. #4216 made the `vector_icon` snippet MIT, but `scripts/generate-r5-artwork.py` writes it as GPL-3.0-or-later, because it is R5 artwork. By the owner's decision the icon stays GPL like `distro/artwork`: the snippet says GPL-3.0-or-later again, the file's notice names that exception, and `docs/LICENSING.md` lists it. `generate-r5-artwork.py --check` passes. This also affects `main` until this is merged.

## 2026-11-12 - Boot panic on the 5625U: the idle module was swapped under running CPUs (build 10060)

Stick 48 (build 10060, `873776597e`) stopped at boot in the kernel debugger: `PANIC: SMEP violation user-mapped address 0xffffffff8255cc90 touched from kernel`, thread `main2`, CPU 7. The stack: `cpu_init_post_modules` → `load_cpuidle_module` → `put_module` → `unload_kernel_add_on` → `vm_delete_area` → `X86VMTranslationMap::Flush` → `x86_cstates_text + 0xc90`. The other CPUs already run when the cpuidle modules are loaded. `load_cpuidle_module()` installed the first module it found (`x86_cstates`, rank 0.8) at once, then found `x86_acpi_cstates` (0.9), put the first one and unloaded its code while CPUs were idling in it; the TLB shootdown waited in `cpu_wait()` through the old module. The fault on the freed text is reported as SMEP.

Why now: on stick 47 `x86_acpi_cstates` refused (wrong ACPI processor ids), so only one module was ever installed. The MADT fix (`30da1eeda2`, PR #4212, on `main`) made the ACPI module valid, and that exposed this. air/OS fixed exactly this in `3683cfbe47` ("kernel: choose the cpuidle and cpufreq modules before using one"), merged together with the MADT and ACPI-idle commits as one set (`b5ea454b46`, "idle module selection, MADT processor IDs, x86_acpi_cstates"). R5 took two of the three. Mistake: the dependency check for this round looked at the network and Bluetooth layers and not again at the kernel set from #4212.

Change: `distro/kernel/src/system/kernel/cpu.cpp` with `3683cfbe47` (jmgasper, MIT): the best cpuidle and cpufreq module is chosen first, the others are put before anyone uses them, and only then is the chosen one published (`using cpuidle module <name>`). `scripts/apply-kernel-bugs.py` copies it.

`main` is affected too since #4212: a machine whose firmware gives `x86_acpi_cstates` valid processors panics at boot. QEMU never takes this path (no `_CST`), which is why the QEMU boots passed. Tested: kernel builds; not booted on the 5625U yet.

## 2026-11-12 - Wi-Fi in Settings, MediaTek Wi-Fi and Bluetooth, three kernel items (build 10060)

From `docs/reviews/LAPTOP-DRIVERS-CPU-REVIEW.md` (PR #4213) and the open items of `docs/reviews/KERNEL-AMD64-REVIEW.md`. The SD card reader (PR #4118) is left out on purpose: there is no usable source for the RTS5228 setup.

Wi-Fi driver: air/OS `mt7922wifi` (state of `e3c4cc898c`) in `distro/network/wlan/mt7922wifi`, in the regular image for x86_64 only. air/OS loaded MT7922 firmware for every part, also for the MT7921 (`14c3:7961`) in the 5625U. The part table now names the files per PCI id (MT7921: `WIFI_MT7961_patch_mcu_1_2_hdr.bin`, `WIFI_RAM_CODE_MT7961_1.bin`; MT7922 unchanged), and attach logs `firmware <patch>, <ram>`. The firmware is in `distro/firmware/mediatek`, unmodified from linux-firmware, installed in `system/non-packaged/data/firmware/mt7922wifi`.

Dependencies taken with it, after reading what air/OS changed beside the driver: the FreeBSD network and wireless layers had fixes made during the same bring-up that the driver relies on at run time. Without `db88e0c67c` wpa_supplicant's station-mode request before every scan fails with ENXIO; without `01d5a4d53a` the receive queue grows without limit; `bdc484fbe6` stops a log line per ioctl; the 3 Nov set (`2307520ffb`, `db80c70462`, `5b2e7b33b0`, `69fac4c61d`, `d341df45ce`, `e6027d523b`, `a9899f43ad`, `745966932b`, `88320aa966`, `4797f2fb9c`, `efd6649427`) fixes scans, association and the taskqueue; `291ad13a8a` skips a USB device without a configuration. The HE (802.11ax) media types and the transmit-rate ioctl header come from `295ea77d36`; `IFM_MMASK` grows from 0x7 to 0xf, which also fixes VHT2G (0x8), already outside the old mask. Not taken: suspend, ARM64, Raspberry Pi and OpenBSD-layer changes.

Bluetooth: air/OS's MediaTek loader in h2generic (`70bebdce2e`, `d970346c43`, the h2generic part of `295ea77d36`, `63151e84e1`; `44e20014ac` taken and reverted as air/OS did). It loads `BT_RAM_CODE_MT7961_1_2_hdr.bin` from `system/non-packaged/data/firmware/h2generic`. Bluetooth preferences stay Haiku's.

Wi-Fi Kit: `libr5wifi.so` (MIT, `distro/wifi/lib`, `docs/LIBR5.md`, R5Book `wifi-kit.html`): air/OS's WiFi preferences (state of `206f54fad9`) split into a shared library. Its window became `WiFiView`, used by the WiFi program (`distro/wifi/app`, installed) and by a new Settings page, Wi-Fi, under Network ("Connect to wireless networks", icon from the WiFi program with the wrench, no lock, Revert and Defaults disabled because joining has no values to put back). `BNetworkRoster::AddPersistentNetwork(network, password)` is added beside the one-argument call (air/OS), and `GetNextPersistentNetwork()` now advances its cookie. Settings accepts `--page <id>`.

Deskbar: one network icon, as before. NetworkStatus (`distro/rest/src/apps/networkstatus`) draws the Wi-Fi arcs when a Wi-Fi adapter exists, whatever else is connected, and the wired icon otherwise; its "Wi-Fi…" item became "Wi-Fi settings…" and opens the Settings page. The arcs come from the header-only `<R5WiFiGlyphs.h>`, so no Wi-Fi code is loaded into Deskbar. Its sources now come from `distro/rest`; `scripts/apply-wifi.py` no longer string-patches `NetworkStatusView.cpp` or its Jamfile. air/OS's separate WiFiStatus applet and wifiautojoin are not taken; net_server already rejoins saved networks.

Kernel: the `R5 CPU topology:` line also prints leaf 1 ECX raw and as stored (bit 17 is PCID). `amd_pstates` keeps the CPPC values per CPU instead of in shared globals that every CPU wrote at once, and logs `R5 CPPC: cpu <n> cap1 … request …` for each CPU. air/OS `6178b691d2`: `memcpy` keeps its SSE loop when source and destination are less than 16 bytes apart modulo 4 KB, where `rep movsb` was about 14 times slower (Threadripper 1950X), plus `memcpy_test`. Measured on the 5625U itself (WSL on the same laptop, the R5 `memcpy.cpp` built for Linux with the function renamed): 16 KiB at a distance of 16 to 31 bytes also ran at 3.6–3.8 GB/s with `rep movsb`, so R5 widens the window to 32 (an MIT snippet; libroot is linked by every program). After: 16–31 at 52–65 GB/s, 0 and 32+ unchanged (116–122 GB/s), `memcpy_test` `PASS`.

Boot floppy: `@r5-anyboot` failed: `haiku-floppyboot.tgz is too big (2556369) to fit in the boot floppy (2555904)`, 465 bytes over. That archive is only read when the anyboot starts as a CD in BIOS mode (El Torito floppy emulation); a stick starts from its BFS partition or EFI. R5's copy of `FloppyBootImage` (`distro/kernel/build/jam/images`) sets `USB_BOOT = 0`, so the archive leaves out the USB bus manager and USB disk. Dropped: starting the CD from a USB CD drive in BIOS mode.

Tested: `jam -q` of the kernel, `amd_pstates`, libroot, `mt7922wifi`, `h2generic`, the Bluetooth stack, `libbnetapi.so`, `libr5wifi.so`, WiFi, Settings and NetworkStatus, no errors; the remaining warnings are old ones in FreeBSD's net80211. From an LF clone in WSL (`873776597e`): overlay exit 0, `jam-r5-raw.sh` `jam_exit=0` `mesa_exit=0`, `@r5-anyboot` exit 0 (16:24). `memcpy_test` `PASS` and the timing above, on the 5625U under WSL. QEMU TCG (`EPYC-Rome`, 2×2 threads, image as a snapshot): no panic; `R5 CPU topology: leaf1 ebx 0x00040800 ecx 0xf6d8320b stored ecx 0xf6d8320b …` (raw and stored ECX agree there); signed in as `user`; Preferences lists WiFi with its arcs icon; Settings Home shows Network with Network and Wi-Fi; the Wi-Fi page opens with title, subtitle "Connect to wireless networks", the arcs icon with the wrench, "No Wi-Fi adapter found", both lists, and Revert and Defaults disabled (screendump `docs/r5book/img/wifi-page-qemu.png`). QEMU has no Wi-Fi adapter, no MediaTek Bluetooth and no CPPC, so the driver, the firmware load, joining, the arcs in the Deskbar and the `R5 CPPC:` lines are not tested.

Mistakes and limits: `launch_speedup` was planned and dropped: it no longer compiles (old hash table API), which is why Haiku does not ship it. Two log strings in this change first had a real line break instead of `
`; fixed before the build. The Settings page is a native page; moving Network itself into Settings is the next round. Not tested: Wi-Fi on any real network, Bluetooth with a phone, the Settings page with a real adapter, ARM64.

## 2026-11-12 - R5's own code is MIT

Problem: R5's own code was GPL-3.0-or-later, with MIT only for libraries and public headers. The other Haiku-based systems (air/OS, RenkuOS, haiku-pi) are MIT, and RenkuOS takes MIT only, so they could not use R5's fixes, while R5 takes theirs. R5's GPL snippets also sat inside `libbe` sources (`Alert.cpp`, `Button.cpp`, `Box.cpp` and others).

What changed: by the rights holder's decision, MIT is now the default for all new R5 code, and R5's existing code is relicensed to MIT. 421 files under `distro/`, `docs/`, `scripts/` and `tools/` had their SPDX identifier, their snippet identifiers or their "R5OS modifications" notice changed; no code line changed. The apply scripts that recognise an already copied file by that notice now match both the old and the new text. `AGENTS.md`, `docs/LICENSING.md` (new section "The change of 12 Nov 2026"), `THIRD_PARTY_NOTICES.md`, `README.md`, the website and the About Licenses text (`distro/about/licenses.txt`) say MIT.

Rights: every commit in those directories is from the R5 accounts, with Cursor and Claude as co-authors. The haiku-pi blocks (Witold Bołt) and air/OS blocks (jmgasper) were changes to Haiku's MIT files with no other license stated, so they are marked MIT again with their authors' copyright. The Linux `amdgpu` files the GPU code follows were checked in Linux v6.12: all carry the MIT permission text.

Not changed: the VirtualBox Guest Additions (GPL-3.0-only) and the R5 artwork and brand files (`distro/artwork/`, `r5_disk_badge.h`, `scripts/generate-r5-artwork.py`), which stay GPL-3.0-or-later until the rights holder decides. Builds published before this change keep their GPL-3.0-or-later offer. This history file is not rewritten.

Tested: `ast.parse` of every script in `scripts/`. A diff check shows only license lines, the notices and the apply-script match changed. Not jammed, not booted. A check that the apply scripts still find their files is the next `scripts/apply-overlay.sh` run.

## 2026-11-12 - CPU topology, scheduler and deep idle from air/OS (build 10059)

Stick 47 (the 14:58 anyboot of `110b185145`, sha256 `54829e08…`), one boot on the 5625U, logs in `generated/boot-5625u-47/syslog`:

- SMT topology works on hardware. `R5 CPU topology: leaf1 ebx 0x000c0800 80000008 ecx 0x0000400b 8000001e ebx 0x00000100 smt mask 0x1 core mask 0xe`. CPUs 0–11 are cores 0–5 with `smt` 0 and 1, and each pair has the same L1/L2 id (0, 2, 4, 6, 8, 10). `scheduler_init: found 12 logical cpus and 3 cache levels`. Before (stick 33) every CPU was its own core.
- Deep idle did not switch on. `x86_acpi_cstates` was tried and refused: `can't find matching cpu_ent for acpi cpu 0` … `14`, `acpi cpu 15 maps to cpu 0`, `can't use x86 ACPI idle: missing 11 processor objects`. Then `using x86 C-States: C0, C1` as before. Cause: the MADT lists absent processors with APIC id 0, so the boot CPU took ACPI id 15, and the other CPUs reset their ACPI id when they set up their local APIC, after the MADT was read. air/OS fixed exactly this in `30da1eeda2b5e7d5d49d28b7ebcd95305b54e5df` (jmgasper, MIT: only enabled MADT entries, x2APIC entries too, the reset moved before the MADT read), which belongs with their ACPI idle commits and was missed in the first import. It is now taken: `apic.cpp` and `ioapic.cpp` in `distro/kernel`, copied by `scripts/apply-kernel-bugs.py`. `jam -q kernel_x86_64` builds with no warnings in those files. Not on a stick yet; deep idle stays unproven until the next 5625U boot.
- The owner saw no problems in the desktop, media, USB audio/MIDI and Device Manager tests, but could not check everything. Tracker takes 10–20 s to respond after the desktop appears, on every stick so far, so it is not from this change. The syslog has no timestamps; around Tracker's start the first-login Deskbar script and the MIDI and serial driver scans run. (The USB device that leaves and returns on hub port 1 at that time is the tester changing devices, not a fault.) Not diagnosed.
- `scripts/read-stick-logs.py` did not work elevated: it passed `> log 2>&1` to ShellExecute, which has no shell, so argparse got them as arguments (exit 2); and it read the raw disk at offsets that are not whole sectors (`read failed`). Now the elevated run writes its own log (`--log`, hidden), and raw reads cover whole 512-byte sectors. It numbered the folder 24 because only 23 is checked out here; renamed to 47.

Findings 1 and 6 of `docs/reviews/KERNEL-AMD64-REVIEW.md`, and `docs/KERNEL.md` findings 5 and 6, taken from air/OS instead of written again (`docs/ROADMAP.md`, "Other Haiku forks as sources"). Generic: every AMD Zen generation, Zen 5c, Intel hybrid cores, any x86 machine whose ACPI firmware has `_CST`. Not specific to the 5625U.

Problem: on AMD Zen, `detect_amd_cpu_topology()` read CPUID `0x80000008` ECX[15:12] as the core width, and the CmpLegacy bit then made every logical CPU a core. Stick 33 shows `smt 0` on all twelve CPUs of the 5625U while the L1/L2 ids come in six pairs, so the scheduler had twelve one-thread cores and could put two busy threads on one physical core while another core idled. Idle: `x86_cstates` builds its states from CPUID leaf 5, which on AMD lists C1 only (stick 33: `using x86 C-States: C0, C1`). AMD's deep core state is in ACPI `_CST`. `x86_acpi_cstates` was built but not in the image, and only handled Intel firmware.

What changed (all air/OS, jmgasper, MIT, cherry-picked onto the R5 files in that order; full hashes in `THIRD_PARTY_NOTICES.md`):

- `1376a518e2` the scheduler uses idle cores; `7abf76e985` `cpu_ent::capacity` (larger is faster, 0 unknown) and the scheduler prefers the faster cores, set on x86 for Intel hybrid cores (P 1024, E 600); `71eadca3af`, `a4ddc48124`, `f100985748`, `3fbd41c840`, `1aa18e8aa5`, `10c5b544a8`, `f1d9347032`, `417666ae77`, `c3de7f3ac6`: placement on SMT and faster cores in low-latency and power-saving mode, and the fixes those changes needed.
- `49eda6ac00` Zen and later (family `0x17`+, leaf `0x8000001E` present): threads per core from `0x8000001E` EBX[15:8], the topology id from its EAX, the core width as logical width divided by threads per core. The `0x8000001D` cache sharing is no longer multiplied by the SMT threads (it already counts them). Zen 5 parts with Zen 5c cores (CPUID `0x80000026`) give those cores capacity 768. Older AMD keeps the old path.
- `2c48d1ae0c`, `32a4200329`, `e24004dc25` `x86_acpi_cstates`: ACPI0007 processor devices, `_OSC`/`_PDC` optional, AMD FFH and no ARB_DIS/BM_RLD on Zen, idle with interrupts disabled instead of a callback and `longjmp()`, the state chosen by a per-CPU running average of the idle time, deep states also in low-latency mode once idle periods last ten times the exit latency. On AMD with a state deeper than C1 it ranks above `x86_cstates`; elsewhere `x86_cstates` stays the module that is used.
- `scripts/apply-kernel-bugs.py` copies the new files from `distro/kernel` and adds `x86_acpi_cstates` before `x86_cstates` in the image (an idempotent hook, as for `i2c_hid`).
- R5's own: one syslog line on CPU 0, `R5 CPU topology: leaf1 ebx … 80000008 ecx … 8000001e ebx … smt mask … core mask …`, so a boot log shows what the masks were built from (SPDX-Snippet, GPL-3.0-or-later).

Not taken, and why: the arm64 and device-tree parts of `7abf76e985` (air/OS has its own arm64 base and the hunks do not apply; arm64 CPUs keep capacity 0, which the scheduler treats as all alike; ARM64 is parked). The clamp to `kMaxLoad` in `CoreEntry::GetLoad()` from `71eadca3af` comes from an earlier air/OS commit that R5 does not have; the zero-CPU check is taken, the clamp not. RenkuOS `cpu_block_deep_idle()` (a driver holding the CPUs out of deep idle) is a later step: it changes the same `acpi_cpuidle.cpp` and needs a merge by hand. air/OS `9f9dec61a` (profiler timer) touches `scheduler.cpp` but is unrelated and not taken.

Limits: the air/OS measurements are from a Threadripper 1950X, a Ryzen 7640U and a Ryzen AI 5 340, not from R5. What the 5625U firmware puts in `_CST` is not known yet. Intel hybrid and Zen 5c are not tested on R5 (no such machine). ARM64 not built.

Tested: `jam -q kernel_x86_64 x86_acpi_cstates x86_cstates` in WSL, no warnings in the changed files. From an LF clone of this branch in WSL (`110b185145`): `scripts/apply-overlay.sh` exit 0, `x86_acpi_cstates` once in the package list; `scripts/jam-r5-raw.sh` `jam_exit=0`, `mesa_exit=0`, `mesa_packages_ok`; `jam -q @r5-anyboot` exit 0 (2156724224 bytes, 14:58). QEMU TCG, image as a snapshot, 1 socket × 2 cores × 2 threads, two boots, no panic, the second reached the R5 welcome screen (screendump):

- `-cpu qemu64`: `R5 CPU topology: leaf1 ebx 0x00040800 80000008 ecx 0x00002003 8000001e ebx 0x00000000 smt mask 0x0 core mask 0x3`; not Zen, so the old AMD path, four CPUs with `smt 0`, as before.
- `-cpu EPYC-Rome,+topoext`: leaf `0x8000001E` EBX is `0x100` (two threads per core), but TCG does not offer `topoext` in leaf `0x80000001` (QEMU warns), so the Zen path correctly stands back and the masks are the old ones. The Zen path itself was not exercised: this WSL has no KVM.
- `no valid cpuidle module found` on both: QEMU's firmware has no `_CST` and its CPU model no MWAIT C-states, so neither module loads. Not a test of deep idle.

Not tested: the Zen path, deep idle, Zen 5c and Intel hybrid on hardware. That is the 5625U stick (SMT ids inside the six L1 pairs, which cpuidle module is found, the `_CST` states, a responsive desktop after idle).

Stick check: `scripts/check-pre-stick.py`, run from the LF clone, matched all 56 radeon sources, the 20 Login sources and the four binaries to `110b185145`, then stopped on "Login in the image is the unmerged Sign in screen". That marker (`Sign in to start your session`) is now in `distro/login/LoginView.cpp` on main, so the check was out of date, not the image. The check is removed from the script; the Login sources and the Login binary are still compared to the commit. Run from the Windows checkout the same script fails earlier on CR LF (`accelerant.cpp` differs only by line endings). The first two image builds from the Windows checkout failed for the same reason: the overlay copied CR LF files and `USBWebcamHeaderGen1` broke on the webcam Jamfile. Building from an LF clone avoids both.

## 2026-11-12 - media_server and Media fixes from the review

All points of `docs/reviews/MEDIA-SERVER-REVIEW.md` (#4207). No What's new section; `distro/BUILD` stays the same.

media_server (`DefaultManager`): when the output node is gone, the mixer is disconnected through the roster (that also tells the producer when the consumer is dead, so the mixer frees its one output) and `fTimeSource` is cleared, so the next card gets a live time source. `_ConnectMixerToOutput()` checks `GetTimeSource()` before `SetTimeSourceFor()`. `Set(AUDIO_OUTPUT)` clears the fallback flag before its early return, so choosing the device that stands in is saved. `SaveState()` makes what it writes the saved default in memory (`fMsgList`); `NodeManager` calls it after every `Set()`, so a device chosen in this session is the one the rescan restores. `fMsgList` and the fallback flags are behind a lock, and `_FindPhysical()` works on a copy. Video defaults also go back to the saved device. A "None" node that stands in no longer replaces the saved device. Two devices with the same name are logged when the name match picks one.

media_addon_server: the flavor rescan runs on the application looper (posted from the control thread), because it changes `fInfoMap` and `active_flavors`, which the looper also changes. Nodes that are gone are dropped from `active_flavors` before adding one and before the add-on is put, and a node is not added twice. A live instance only counts as present when its name matches the flavor; after an unplug the next card can take the flavor id that an old node still has. (Correction to review point 8: a stale entry does not cost the 50 ms wait at quit; `StopNode()` fails first and the loop skips it.)

Media kit: `NotificationManager` returns when a request has no valid node, instead of copying from an uninitialized pointer.

Media preferences: every node reference that Media takes is released (`_GetNode()` says when; a node Media instantiates itself is kept, as `SetAudioOutput(dormant_node_info)` does); the four default `Get*()` calls in the window were never released either. Choosing the marked device sends the choice again. A burst of `B_MEDIA_FLAVORS_CHANGED` gives one refresh after 300 ms, and the default menus are shown again 1.5 s later, after media_server's rescan; `ML_UPDATE_DEFAULTS` only updates the default menus. The latency, layout and surround files are read and written by one helper: the whole file is read (up to 1 MB; a larger file is left alone), and written to a temporary file that is renamed. Reading creates nothing. They go to `/boot/home/config/settings/kernel/drivers`, the directory the kernel reads (`kUserSettingsDirectory`) and media_addon_server reads; before, a standard account wrote its own home and nothing read it. Those three menus are gray for an account that cannot write there, and the USB layout menu is gray without a USB sound card (`/dev/audio/hmulti/usb`). A failed save marks the saved value again, and a failed `usb_audio` latency write puts `hda.settings` back. The "Restart media services" hint appears after a change, not from the start. The duplicate `AllAttached()` is gone. R5 parts carry SPDX-Snippet GPL-3.0-or-later tags (also the older latency, layout and surround code).

Administrator lock for those three menus: a standard account sees a lock button next to the hint (the same `r5_button_set_lock()` as Settings). Unlocking asks for an administrator password (`r5_admin_prompt_unlock()`); then Login writes the file (`kMsgAdminSetDriverSetting`, `'r5ds'`, `distro/login/DriverSettingsAdmin.cpp`). Login checks the grant and accepts only `hda.settings`, `usb_audio` and `virtual_surround` with the Latency, USB layout and Virtual surround keys and values; any other file, key or value is refused, so it cannot write an arbitrary file as uid 0. The file code moved from Media to `libr5ui.so` (`DriverSettings.cpp`, MIT, `r5_driver_settings_read/write/writable()` and `r5_admin_set_driver_setting()`, added at the end of `AdminLock.h`, `docs/LIBR5.md`), so Media and Login share it. Media now links `libr5ui.so` and `libr5icons.so` (`distro/media/src/preferences/media/Jamfile`, Haiku's plus those two). The lock follows the 5-minute grant (checked every 15 s and after a failed save). An administrator gets no lock button and writes directly. Not `BAdminLockBar`: that disables every view in the window, and the rest of Media is personal.

Limits: a USB card plugged in while Media is open does not enable the USB layout menu until Media is opened again. Two identical cards still match the first by name. The flavor-name check cannot tell two cards with the same name apart. A file Login wrote is owned by uid 0; the administrator can still replace it, because Media writes a temporary file and renames it in a directory the administrator owns.

Tested: `jam -q libr5ui.so Login media_server media_addon_server Media` in WSL, with these files copied into the build tree; no warnings or errors. The lock was not tried: that needs a standard account in VirtualBox. No image was built and nothing was booted: the WSL tree is shared with the USB audio round, and QEMU has no USB sound card to unplug. The four tests at the end of the review (unplug while playing, choose the fallback, choose another card and replug it, two USB cards) were not run.

Stick 47 (build 10059, 12 Nov 2026, 5625U, includes these fixes): the owner played sound, unplugged and replugged, and changed the output in Media, and saw no problem; not every case could be checked by eye. media_server and Media do not log to the syslog, so `generated/boot-5625u-47/syslog` holds no evidence for or against. Not confirmed one by one: the two-card case and the Login lock for a standard account.

## 2026-11-12 - The open points of the USB audio and MIDI review (build 10058)

The smaller points left open in build 10057 (`docs/reviews/USB-AUDIO-MIDI2-REVIEW.md`, status section).

Unplug (`usb_midi`): a port that is open when the device is unplugged, and the device while any of its ports is open, are no longer freed under the program. `usb_midi_removed` cancels the transfers, takes the ports off the list, wakes a blocked reader, and frees only what is not open. `usb_midi_free` frees the rest with the last cookie (`open_count`, `removed`). `usb_midi_open` refuses a removed device. Remaining window: Haiku's `search_port_info` returns a port without holding the list lock, so an open that races the unplug itself is not covered (that is `devlist.cpp`, not changed here).

Bus speed: the USB bus manager answers `usb_ioctl(B_USB_IOCTL_GET_DEVICE_SPEED)` with the device's speed (new MIT header `<usb/R5USBSpeed.h>`, values checked against `usb_speed` at compile time; `usb.cpp` copied into `distro/kernel` and added to `apply-kernel-bugs.py`). The module structure is unchanged; an older stack returns `B_DEV_INVALID_IOCTL` and `usb_audio` falls back to the guess. Before, every UAC 2.0 device was taken for high speed.

`usb_audio`: the silence put in for a missed record packet is counted in `fPadded` and logged once per second of it. `_QueryClockRates` gives the clock's rates only to alternates whose terminal runs from that clock.

Not changed, after a look: the recording carry. It can hold almost a whole buffer, but that is audio, not drift: after a short capture is held back, the next transfer brings two buffers. A cap of 4 ms dropped most of a buffer on a slow device clock; `test-usb-audio-packets` failed (`44100 Hz drift -1: buffer 2 frame 176 is 880, want 617`) and the cap was taken out again. The latency is at most one buffer; a smaller buffer in Media lowers it. The review point was wrong on that.

MIDI 1.0 devices stay MIDI 1.0 bytes through `midi_server`: handing them over as UMP would change what an existing program's `Data()` receives. Documented in `docs/MIDI2.md` (Limits), with the `UMP1` marker.

Manufacturer ID: R5 itself never presents itself to a MIDI device; only `midi2test` and the fuzzer use the kit's catalogs. The identity is the program's: new `<Midi2Identity.h>` (`midi2_identity`, `B_MIDI2_NONCOMMERCIAL_ID`), `midi2_pe_catalog_set_identity` (writes DeviceInfo, refuses 8-bit bytes and names that would need JSON escaping) and `midi2_endpoint_set_identity`, added at the end of `libmidi2.so`; the existing calls are unchanged and still default to `0x7D`. So R5 does not buy a SysEx ID now; `docs/ROADMAP.md` keeps the item for the case that R5 ships its own MIDI 2.0 device. `midi2test` checks the new calls (built, not run); the same checks passed in a host build with ASan/UBSan, and `fuzz-midi2` property and stream ran 60 s `ok`.

Licensing: the R5 UMP code in `usb_midi.cpp` and `usb_midi.h` is inside SPDX snippet tags (20 in the source file, no code changed by the tagging; the 3 Nov entry said they were there).

Tested: `jam -q usb usb_audio usb_midi` in WSL, no warnings (`-Werror`). Host: `test-usb-audio-packets` and `test-usb-midi-sysex` `ok`, `fuzz-midi2 kernel` 60 s `ok` with ASan/UBSan. No image, no boot, no USB sound card or MIDI device; unplug and the speed request are not run.

Stick 47 (build 10059, 12 Nov 2026, 5625U): unplug while open now runs on hardware. A Pioneer DDJ-1000 (AlphaTheta `2b73:0020`) was plugged in, opened by `midi_server` (`usb_midi_open … open (1)`), and pulled out three times. Each time: `usb_midi_removed`, `usb_midi_read: loop terminated -- Device no longer active`, `usb_midi_close`, `usb_midi_free`, `remove_port … done`, `remove_device`, and no panic; plugging it in again published `midi/usb/0/0` anew. The DDJ-1000's audio interface is vendor-specific (class 255), not USB Audio Class, so `usb_audio` correctly leaves it (`Ignore interface of unsupported subclass 0x3` is its MIDI streaming interface). The owner saw no problem with USB sound; the full-speed rate and the bus-speed request do not show in the syslog and are not confirmed.

## 2026-11-12 - USB audio and MIDI fixes from the review (build 10057)

Points 2 to 16 of `docs/reviews/USB-AUDIO-MIDI2-REVIEW.md`, and three of its smaller points. Point 1 was #4203.

MIDI over USB (`usb_midi`): a MIDI 2.0 device is switched to the alternate whose MS header says `bcdMSC 0x0200` (`set_alt_interface`); before, alternate 0 (MIDI 1.0) always stayed active and the UMP code never ran on a real device. The Group Terminal Blocks are read with `GET_DESCRIPTOR` (`0x26`, alternate, interface), header first, as Linux does; one port per group, group 1 only when they cannot be read. The protocol is taken from the Stream Configuration Notification (`0x006`), not the Request (`0x005`). An interrupt OUT endpoint is queued as interrupt. `CINcode`: `0xF1` (MTC) is CIN 0x2 and `0xF6` CIN 0x5 (both wrong in Haiku as well). The UMP walk steps over reserved message types instead of dropping the rest of the transfer. `Midi2Usb.h`: a Group Terminal Block is subtype `0x02`; `0x01` is the header (`B_MIDI2_USB_GROUP_TERMINAL_HEADER_SUBTYPE`). Development builds up to 10056 used `0x01`.

MIDI 2.0 kit: `BMidiLocalConsumer` passes UMP type 0x1 (clock, start, stop, continue, time code, song position, song select) to MIDI 1.0 hooks. MIDI-CI catalogs get a random 28-bit MUID instead of 1; the family and endpoint name are `R5`. `midi2_pe_header_number` refuses a value above 2^31 − 1 instead of overflowing. The manufacturer ID stays `0x7D` (educational use) until R5 has its own.

USB audio (`usb_audio`): buffer exchange waits at most one second, so a stream that was stopped from another thread (format or latency change) no longer leaves the media add-on waiting forever. (The review said the error stop after 32 transfers caused that hang; it does not, because the callback releases the semaphore once before it stops.) `Start()` resets the buffer cycle, the processed count and both carries. `B_MULTI_SET_ENABLED_CHANNELS` writes back only the card's bytes. `B_MULTI_GET_DESCRIPTION` returns zeroed spare entries. `B_MULTI_GET_BUFFERS` returns a stream's error and puts each stream at its own channel offset (also Haiku code). A rate change on a UAC 2.0 clock that another running stream uses returns `B_BUSY` and changes nothing; before, it set up buffers for the new rate and reported success. Feedback: a value is used only within 1/8 of nominal, a full-speed 16.16 value is recognised, an error no longer stops the feedback, a failed queue paces at nominal, and the extra frame is limited by `wMaxPacketSize` instead of being clamped off. The product name is UTF-8. A successful rate change is logged as information.

Not done: the unplug use-after-free in `usb_midi` (Haiku design), `B_MIDI_READ_UMP` on a MIDI 1.0 device, the bus-speed guess, the recording carry size, the SPDX snippet tags on the older UMP code in `usb_midi.cpp`.

Tested: `jam -q usb_midi usb_audio libmidi2.so midi2test midi_server` in WSL, no warnings (`-Werror`). Host: `fuzz-midi2` targets kernel, payload, property, profile, stream and usb, 60 s each with AddressSanitizer and UBSan, all `ok`; `test-usb-midi-sysex` and `test-usb-audio-packets` `ok`. No image was built and nothing was booted; no USB sound card and no MIDI device was attached. `midi2test` was built but not run.

## 2026-11-12 - The WSL build passes its own checks

Two checks in `scripts/apply-overlay.sh` failed in WSL on main, so the Device Manager test build had to skip them.

`generate-r5-artwork.py --check` asked for `Manrope-Bold.ttf` and `Manrope-Regular.ttf`. The files are `manrope-bold.ttf` and `manrope-regular.ttf`; Windows finds them either way, Linux does not. It also compared files byte for byte, so a Windows checkout with `core.autocrlf` failed on CRLF. It now uses the real names and hashes `.svg`, `.h`, `.rdef` and `.txt` with LF line ends.

`apply-radeon.py` expected the CRLF hashes of `clearstate_defs.h` and `clearstate_gfx9.h` (`59b4b9ad...`, `c0813551...`), not the LF hashes recorded in `docs/LICENSING.md` and `THIRD_PARTY_NOTICES.md` (`70eb9f9a...`, `e885c7f6...`). It now checks those and hashes with LF line ends. The headers, the GFX9 ring and its contract are unchanged.

Tested in WSL: both checks pass from the Windows checkout (`/mnt/c`, CRLF) and from a Linux clone (LF). `apply-radeon.py` ran against an empty folder for that test, not the build tree. No jam and no boot after this change; it touches only the checks. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-12 - Device Manager, and the administrator lock in libr5ui

Haiku's Devices app lists the kernel device tree but is hard to use. Device Manager (`distro/apps/devicemanager`, Build 10056) works like Windows 11 Device Manager: devices by type or by connection, a status badge, Properties with General, Driver, Details and Events, turning a driver off and on, Action > Turned-off drivers, and File > Export as full details or as a tree. Devices stays installed. The whole app is MIT. It builds Haiku's Devices code unchanged from `src/apps/devices`. Details: `docs/DEVICE-MANAGER.md`.

Which driver serves a device: the kernel's driver path, then a legacy `reserve_device()` node (HDA, FreeBSD network drivers), then a `/dev/graphics/<driver>_BBDDFF` name, then the bus driver below a controller (`busses/ata`, `busses/usb`, `busses/virtio`) and the function driver below that. The nodes in between are hidden unless Show hidden devices, in their device's group.

The administrator lock (`AdminLock.*`) was GPL-3.0-or-later and compiled into Settings, Users, Time, Screen, Network, Printers, Repositories and VirtualMemory. The rights holder relicensed it to MIT and it is now part of `libr5ui.so` (`<AdminLock.h>`, `BAppearanceKit::BAdminLockBar`, typedef `AdminLockBar`). Those eight programs link `libr5ui.so`; the six preference Jamfiles are native in `distro/rest`, and `apply-users.py` / `apply-settings.py` remove the old copies. New call `r5_admin_set_driver_blocked()`. Login handles it as `kMsgAdminSetDriverBlocked` (`'r5dv'`) in `distro/login/DriverAdmin.cpp` (GPL): grant check, path under `/boot/system/add-ons/kernel/`, Devices' critical-driver list, write with Haiku's `DriverUtils`. `docs/LIBR5.md`, `docs/LICENSING.md`, `THIRD_PARTY_NOTICES.md` and the R5Book (BAdminLockBar; kit pages now alphabetical) are updated.

Mistakes found in QEMU and fixed before this entry: controllers served by a `busses/` driver showed "No driver" and their helper nodes filled Other devices; watching `/dev` did not report a USB keyboard, so the window now compares the node ids every 2 seconds; a long device name pushed the Properties buttons out of a fixed-size window, so the window is resizable and long values truncate.

Tested in QEMU (TCG, 12 Nov 2026, image from this branch before the merge with main): Device Manager opens from Deskbar > Applications; groups by type with no false warnings; Properties General, Driver and Details tabs (the HDA controller shows `hda`, its file, size, date, package `haiku`, version and license); the IDE controller's driver is refused as needed to start the system; Turn off driver on HDA as the administrator wrote the blocklist through Login; after a restart HDA had no driver and the warning; Turned-off drivers turned it on; after a restart HDA worked again; a USB keyboard added and removed with QMP appeared and disappeared without Scan; both exports were written and the device tree file read back; About; Time opened with the lock from `libr5ui.so`.

Stick 47 (build 10059, 12 Nov 2026, 5625U): Device Manager used on the reference laptop; the owner saw no problem. Turning a driver off and on was not confirmed on hardware.

Not tested: the Events tab, the unlock prompt for a standard account (the test used the administrator, who is unlocked), the other seven lock programs beyond building, Show hidden devices and Devices by connection on screen, a real machine (5625U, X1), and the image after the merge with main. Limits: per driver, not per device; Scan only reads the tree again (no kernel rescan call); no Resources tab, because user space cannot read a device's IRQ, I/O or memory ranges; USB device drivers are not tied to a node, so a USB device says its driver is not reported. The USB ID list states no license in the file; that is an open point. `generate-r5-artwork.py --check` (font file name case on Linux) and the `clearstate_defs.h` hash in `apply-radeon.py` (CRLF hash, LF files) fail on main in WSL; both were skipped for this test build and not changed.

## 2026-11-12 - MIDI input works again; MIDI Monitor (build 10055)

Problem: no MIDI input reached any program. A Pioneer DDJ-1000 gave no input in R5 while it works on Windows. `MidiPortProducer::GetData()` in `midi_server` compared the return value of `ioctl(fd, B_MIDI_READ_UMP, ...)` with `B_UNSUPPORTED`, `B_DEV_INVALID_IOCTL` and `B_TIMED_OUT`. Haiku's `ioctl()` returns -1 and sets `errno`, so none of those matched, and the reader thread stopped on its first call: at once for a USB MIDI 1.0 device or any other MIDI driver, and after one quiet second for a UMP device. The MIDI 2.0 entry below (3 Nov) said "A driver that does not implement the ioctl is still read as MIDI 1.0 bytes"; that was not true. Found in `docs/reviews/USB-AUDIO-MIDI2-REVIEW.md`, point 1.

Changed: the reader takes the status from `errno`. `MidiPortConsumer::Data()` no longer drops a MIDI 2.0 message to a driver without `B_MIDI_WRITE_UMP`: it writes the same message as MIDI 1.0 bytes, one event per `write()` (type 0x4 through `midi2_channel_voice_to_midi1`, types 0x1 and 0x2 as their bytes; type 0x3 SysEx is not sent that way).

New: MIDI Monitor (`distro/apps/midimonitor`, `scripts/apply-midimonitor.py`, GPL-3.0-or-later). It connects its own consumer to every MIDI producer, also ones that appear later, and shows one line per message: time, source, channel, meaning (note name, controller, pitch bend, system messages, MIDI 2.0 packets) and the bytes. A menu shows one source, Pause stops the list, clock and active sensing are hidden by default, the list keeps the last 2000 lines. In the regular image and the Deskbar Applications menu. The icon is the Haiku MIDI server icon, unchanged.

Limits: the other review points (MIDI 2.0 over USB, `usb_midi` table errors, unplug while reading) are not in this change. Whether the DDJ-1000 is bound by `usb_midi` at all is not known: that needs its USB descriptors or a syslog from a boot with it attached.

Tested: see the pull request. No MIDI device was attached during this work.

## 2026-11-12 - Quiet the USB lines from the 5625U boot

The vanilla stick boot logged four USB lines that are not faults.

CodyCam's `GetNextInput` returns an error when the media roster asks past its one input. That return stays. It is no longer logged.

An isochronous transfer event can arrive after its transfer was already finished: the event-data completion, or the stop when CodyCam quits. xHCI no longer logs that retired TRB as an error. `cancel queued transfers` is not logged when the endpoint has nothing queued.

A default USB alternate with `wMaxPacketSize` 0 is not a configured endpoint. xHCI still refuses it, and does not log it.

The General UDisk rejects SYNCHRONIZE CACHE (`0x35`) with illegal request, invalid field in CDB. That rejection is remembered after one try, and it is not logged. A different failure of that command is still logged.

Not booted after this change. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-12 - A camera stream that stays queued

An isochronous camera was read one short transfer at a time, so packets between calls were lost and CodyCam showed no picture. `usb_raw` now keeps four transfers queued (air/OS `0af4c0889e`, jmgasper, MIT) and the UVC add-on reads that stream. CodyCam's errors, the video source it finds, and a successful connect go to the syslog and to `/boot/home/codycam.log`. The webcam add-on writes the same kind of line to the syslog and to `/boot/home/uvc.log`.

Booted on the 5625U from the vanilla stick. CodyCam found the HP True Vision 5MP Camera (`04f2:b767`), connected at 320x240, and the add-on wrote `stream started, 3060 bytes per packet` to the syslog and to `/boot/home/uvc.log`. CodyCam wrote the same connect line to `/boot/home/codycam.log`. Quitting CodyCam is `stopping nodes!`. On that quit, xHCI logged `TRB 0x101f810 was not found in the endpoint` and `cancel queued transfers (0)`. No frame was logged, so a picture is not confirmed. `VideoConsumer::GetNextInput - BAD INDEX` is CodyCam walking past the last input, before the connect and again at release. Earlier in the same boot, hub 2 port 2 failed `ConfigureEndpoint() invalid max_burst_payload` twice; that is a zero burst payload, before CodyCam, and separate from this stream. The `usb_disk` synchronize-cache failures (operation `0x35`) are the General UDisk, which rejects that command. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-12 - One touchpad

Stick 48 published the 5625U trackpad as two mice and three tablets. A click arrived only when one of the tablets happened to see it. The mode read that was meant to switch the pad timed out (`trackpad mode report was not read`, 4 bytes, TX abort). That read is gone. A precision touchpad (digitizer, touch pad) is now one `input/touchpad` device, from air/OS `a063548811` (`TouchpadProtocolHandler`, jmgasper, MIT). The mouse and tablet collections of that same device are not published. Opening it writes input mode 3 (contacts) and the surface switch, without reading the feature first. The input preferences page for a device whose name contains "Touchpad" is the one Haiku already ships; it applies once the device is a touchpad. The touchscreen stays a tablet.

The mouse add-on keeps the current tap handling and adds the three air/OS gesture fixes on top. A change in the finger count does not jump the pointer (`94736a44f1`). The finger left after a two-finger gesture is not a tap (`1d69faffef`). Scrolling also sends `be:wheel_precise_delta_x/y` and `be:wheel_phase` (`bf91f88318`). `be:wheel_delta_x/y` stay whole steps.

The 5625U boot of the combined stick published `input/touchpad/i2c/0`: 5 contacts, 1 button, 1452x912. The other I2C HID node still published `input/mouse/i2c/0`, `input/tablet/i2c/0`, `input/tablet/i2c/1` and `input/keyboard/i2c/0`. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-12 - R5Book: Vulkan, additions to Haiku kits, interface guidelines

Four pages are added to `docs/r5book/`. **Accounts and sessions** tells a program who it runs as, where its settings go (`find_directory`, never `/boot/home`), how to ask Login to lock (`'lokc'`) or log out (`'lout'`), and to quit without a dialog at log out; Sign in and the lock screen are the worked example, with the first QEMU screenshots in the book. **Vulkan in a window** describes `VK_RFIVE_view_surface` for application developers: the create info, what `vkQueuePresentKHR` returns on R5, FIFO as the only present mode, the Lavapipe fallback while `gpu_present` is off, and porting. **Additions to Haiku kits** lists the public calls R5 added to existing classes: `BLocaleRoster::ApplySettings()` and `BFormattingConventions::CoerceFormatForClock()`. **Interface guidelines** gathers the rules from `docs/STYLE.md`, `docs/SETTINGS.md` and `AGENTS.md`: forms on the panel, cards, one accent button, icons, settings pages, accounts and words.

`docs/LOOK.md` (rounded window chrome) is a plan and is not in the guidelines. The GPU driver interface is left for a later Driver Kit page. Checked in headless Edge at desktop width.

## 2026-11-12 - The R5Book, a developer guide to LibR5

`docs/r5book/` is a static HTML guide in the layout of the Be Book and the look of the R5 website: an introduction, the Icons Kit (`libr5icons.so`), the Appearance Kit (`libr5ui.so`, every `BAppearanceKit` class and the `R5UI.h` functions) and the MIDI 2 Kit (the MIDI 2.0 additions to `libmidi2.so`). Each entry has the facts box (declared in, derived from, first user), what it is for and not for, its members, an example, and a picture.

The pictures are HTML mockups in the R5 system colors, labelled as such; the HVIF icons are stand-ins. The glyphs use the geometry of `glyph_paint()`. Screenshots from R5 replace the mockups later. Checked in headless Edge at 1300 pixels wide; the signatures were compared with the headers.

## 2026-11-11 - The webcam add-on booted in QEMU

The AMD64 image was built (`jam_exit=0`, `mesa_exit=0` at 20:41, Europe/Amsterdam). `usb_webcam.media_addon` links libjpeg (`HAVE_LIBJPEG`, package `libjpeg_turbo-3.1.4.1-1`). QEMU has no camera. The boot was TCG, without KVM. After Try R5 and Sign in, Tracker and Deskbar started, the session log says sign-in done, and the syslog has no panic. `camtest` printed `no camera` and exited 0, so the media roster answered. The syslog does not name `media_server` or `media_addon_server`. No high-bandwidth camera was attached, so the xHCI burst path was not exercised, and no frame was saved. A real camera, the built-in 04f2:b767 on the 5625U, and the microphone beside it, stay for the next stick. There is no What's new section and `distro/BUILD` stays the same.

`scripts/jam-r5-raw.sh` still stops before jam: `sh -n` of `distro/graphics/boot/m8-run` fails on a CR LF. This jam ran the same steps as that script after that check.

## 2026-11-11 - A dead consumer frees the camera

A program that dies while it is showing the camera never disconnects, so the camera stayed on until the media services restarted. The producer now sees that the consumer's control port is gone and releases the camera. From air/OS `d0df427f16` (jmgasper, MIT), `Producer.cpp` and `Producer.h` only. QEMU has no camera, so this release was not exercised. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - USB Video Class cameras

Haiku's `usb_webcam` add-on was copied into `distro/media` and the USB Video Class path was replaced with air/OS `a314c835a9` (jmgasper, MIT). YUY2, UYVY, NV12, I420 and Motion-JPEG become `B_RGB32`. Frames go out as the camera sends them, at the size asked for, and the controls are parameters. One node per camera. The old `UVCDeframer` and `USB_video.h` are gone. The add-on uses the active USB configuration and does not set it again, so a camera microphone stays with `usb_audio`. air/OS reads an isochronous camera through a USB-kit stream (`0af4c0889e`) that is not in this tree and was not imported. R5 calls `IsochronousTransfer` for one group of packets at a time, so packets the camera sends between those calls can be missed and that frame is dropped. Motion-JPEG is built when the jpeg feature is on; the AMD64 package list has `libjpeg_turbo_devel`, and without that feature only the uncompressed formats work. The regular image already installed the add-on. The minimum image now does too. `camtest` lists video inputs, takes frames for five seconds, prints the count and the size, and saves the last frame. The QEMU result is in the section above. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - xHCI asks a high-bandwidth camera for every packet

Bits 11 and 12 of a high-speed `wMaxPacketSize` are extra transactions per microframe. They were left in the packet size, and an isochronous transfer was refused when one packet was larger than a single transaction, so a camera on xHCI delivered one packet per microframe. The packet size written to the endpoint is now only bits 0-10, and each isochronous TD tells the controller how many bursts it contains. SuperSpeed Mult is still not applied. The existing stall recovery in this file is unchanged. From air/OS `6d877da057` (jmgasper, MIT). The image booted in QEMU. No high-bandwidth camera was attached, so this path was not exercised. There is no What's new section and `distro/BUILD` stays the same.
## 2026-11-11 - USB isochronous transfers on EHCI, UHCI and OHCI

RenkuOS group B, the whole list, on our copies. `uhci.cpp`, `uhci.h`, `ehci.h`, `ehci_hardware.h` and `ohci.h` are now copies too. The Haiku headers stay. The added blocks stay MIT.

EHCI, David Beckman unless noted:

- `698d1c3159e09ea0245c6756e5c987f12baa6390` gives EHCI and UHCI each their own interrupt lock. Our copies already initialized that lock; the comment from the commit is kept.
- `eae629d59a211e6161eeefd6c4f6bace3e3f4f06` runs the isochronous callback after releasing the lock. Our earlier unlock around the callback (Haiku #19472) is this same fix; the callback is now collected and run once, after the unlock.
- `c43a4a2f562fc274c7c50949e57117dac95e56f8` transmits an isochronous OUT payload. `0c200ef849a202bac121c5777aaae29cb01aba10` maps the caller's buffers before that copy.
- `6bdbffb6a85400294f7b8bae64aca459c420d86f` keeps the chaining anchor per pipe. `d57fdde9ded70c0e6599e0d9b28805fdfb92f99a` places packets per service interval. `f69ee0331005449c26d361aecebb3777469cf8fb` starts the next transfer in the next free frame. `0473f845745184b09b126f065bb8ae3e57a5c0c0` reports what an isochronous OUT actually did. `4512333a5d9ef34bd38c5316f5d9f1474c380bb0` uses the caller's length per packet. `c15045f9749b91b736b82fc94c8a2d8e2f0a7d22` reclaims an isochronous transfer on cancel.
- `676e5cffa0e27e20aad2aba5e9e4e2d22848bfcf` detaches a descriptor that is still linked before freeing it.
- `e28b91f5e8663bbf56ae6c35759ee8e46b777fca` (atomozero) keeps the data toggle of a transfer that failed, except a stall.
- `925977a925a7378abb0acf65f434db5f7772f85a` (atomozero) refuses a transfer with no data instead of queueing a NULL descriptor.

UHCI:

- `03c6ae617edf54bd5b6d8662755042138144fa5d` and `9c3906bb98ea605152f2cd0ac37f9756162ab670` (rainygirl) recover from a host-controller halt, and do not finish a transfer that was already cancelled.
- `599f04372363519958501400c5649624f1df15bc` (David Beckman) survives the halt instead of panicking. `bb6e0a2b4d807d031835e876c80384f65a00f82b` reschedules isochronous transfers for audio. `bba308447a8da5fedb587d2df3d03d3fff5434dd` restarts the finisher at the stream's first frame after idle.

OHCI, David Beckman. The frame fallback from group A stays.

- `d38c595a49ecfd4a6b0482ee8e9c40d9ee4eee32` uses the length per packet and reports the start frame. `6011739554cbf747d50f0a9aa9db5a2740d97f00` frees an isochronous descriptor at the size it was allocated. `5ed8a3e4c59b9060ef4ad416dbc22849156f7189` unlinks an isochronous transfer before walking its descriptors.

Neither test laptop has EHCI, UHCI or OHCI. Tested in QEMU (TCG, window) at 21:47 on 11 Nov 2026. `pci-ohci`, `usb-ehci` and `ich9-usb-uhci1` each started, and a USB keyboard or mouse on each (`0627:0001`) was probed. The serial log has no panic. Tracker and Deskbar started. No USB audio device was attached, so an isochronous payload was not played. Not tested on the 5625U or the X1 Carbon.

## 2026-11-11 - USB isochronous transfers on xHCI

RenkuOS group A, applied onto our copies. Group B is the section above.

Taken:

- `3f4ee2d0facb1d8cd0a04a3938f4185358408d26` (David Beckman). An isochronous transfer used one buffer per packet, each the size of the largest packet, while each TRB only sent that packet's own length. A short packet left a gap, and the next packet read the wrong bytes. 44.1 kHz alternates packet sizes. The packets now share one buffer, and each TRB starts where the previous one ended. Bulk and interrupt transfers are unchanged.
- `942e51e6d6295bf24c28ec0c36806a5256509ebf` and `dc8872b9823656b7b323821cffc4d998970735d2` (Bryan Irvine), as one change. A VIA VL805 reads past the last TRB. We already left 4 empty TRBs on every controller (haiku-pi `c65ac5a2e6`). That is now 32 empty TRBs, and only when the controller is a VL805 (PCI 1106:3483). Other controllers, including both test laptops, get no pad. The kernel debugger still hands out 128-byte chunks: the pad is off on these machines, so a TD still fits. The ACPI `_CCA` test in `dc8872b982` was not added. This driver is the PCI driver, and the VL805 id is in the PCI header. A VL805 on AMD64 would not fit a padded TD in the kernel debugger.
- `8d6303031ecf2800fdcef718646644ec1b674b67` (David Beckman). When a queued isochronous transfer names a frame that has already passed, xHCI and OHCI used that frame anyway, and the next transfer chained from it, so the stream stayed late. If the frame is not safely ahead, the driver now starts from the controller's frame plus a margin and writes that frame back. OHCI uses the 16-bit frame and a margin of 5. xHCI uses the isochronous scheduling threshold and a margin of at least 5. The message is logged at most once every 10 seconds. `ohci.cpp` is now one of our copies. UHCI already had this guard.

Already in R5, so not applied again:

- `5b6210a165` (reset a stalled endpoint). `FinishTransfers` already resets a control pipe on any error and a bulk or interrupt pipe on a stall, through air/OS `bdad03ac62`.
- `4214bdbe4b` and `300b6c30de` (descriptor length). `Device.cpp` already rejects a descriptor shorter than 2 bytes or past the buffer, and shortens `total_length` when the configuration is shorter than that field. `300b6c30de` is Haiku `d1111656df`.
- `0a6da2e43c` (SuperSpeed companion before an endpoint). `Device.cpp` already drops that companion.
- `80c55f2ef4` (allocator waiter count and a slot check). Our allocator has no waiter count, and it checks the slot while holding its lock.
- `7637e637e4` and `ca923659b4` (bandwidth arithmetic). `Transfer.cpp` in the tree already uses a 32-bit count and adds the high-speed term. The file was not copied.
- `b6060b0ddb` (half a second, and a last success must not panic). `Object::WaitForIdle` already waits half a second and checks the reference count after the loop. The two-second wait was not taken.

Tested in QEMU (TCG, no KVM, window) at 21:24 on 11 Nov 2026. The controller is qemu-xhci. A USB keyboard (0627:0001), a USB mouse (0627:0001) and a USB storage stick (46f4:0001, 8 MiB, empty) enumerated. QEMU listed them at 480 Mb/s, 480 Mb/s and 5000 Mb/s. They were removed and added again. The serial log probed them a second time, including the stick, and it has no panic. Tracker and Deskbar started. `usb_audiotest` was not run: QEMU has no USB audio interface and no camera. Not tested on the 5625U or the X1 Carbon. No extra stick.
## 2026-11-11 - Review of the audio branch: overflow and build fixes

The audio branch had not been built. A review found: `Stream::GetEnabledChannels()` set bits past the 16-byte kernel bitmap once all streams of a device had more than 128 channels (64 per stream is allowed), so a large device overwrote the kernel stack. The streams now stop at `kMaxEnabledChannels` (128). The driver copied all 16 bytes of the bitmap to and from the caller; a Haiku caller sizes it for its own channels, so it now copies `(channels + 7) / 8` bytes. The playback feedback error had no limit and could wrap its `int32` after about an hour with a fast device clock; it is capped at four frames. With the 8-frame carry full, holding one more frame back dropped one; that step now waits. The starting frame of the feedback transfer is a member instead of a stack variable.

Build fixes: `Device.cpp` compared a `uint8` with 256 and `NULL` with a `usb_device` id; `memcpy` into Media Kit classes needs a `void*` cast under GCC 13. The R5 UAC 2.0 clock code moved into `ProgramClock()` without its SPDX snippet; the snippet is back. The ported RenkuOS changes keep their MIT credit lines and are not marked as R5 snippets.

Tested: every changed `.cpp` compiles with the command line `jam -n` prints, `-Werror` included, from a copy outside the shared tree (Cursor was building there). Not jammed into an image, not booted, no USB audio or MIDI device.

## 2026-11-11 - Playback follows an explicit USB feedback endpoint

A playback interface that has a feedback endpoint now reads it and moves one frame per buffer into or out of a small carry, so the packets follow the device clock. The client's buffer is still one exact buffer; the extra frame comes from the carry, or one frame is held back. A device without that endpoint is queued as before, at the nominal packet size. Implicit feedback, using the capture stream as the clock, is not done. High speed is read as 16.16 frames per microframe, full speed as 10.14 frames per frame. Not tested with a USB device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - A short USB recording waits for a full buffer

Each capture transfer used to become exactly one record buffer. What the device sent beyond that was dropped, and a short transfer was filled by repeating the last frame, so recording followed the host clock while playback followed the device. The extra frames now start the next buffer, and a short transfer is not published until the buffer is full. An empty packet, a service interval the host missed, is nominal silence, so the audio after it stays in time. The host test `scripts/test-usb-audio-packets.cpp` passed on this machine. Ported from RenkuOS `b3dc1212e4` (rations, MIT) onto the existing carry. Not tested with a USB device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - USB audio arms every stream before one starts

A UAC 2.0 device with playback and capture used to program each stream on its own. The second interface was then switched while the first was already running on the same clock, and a UMC204HD stays silent for as long as capture runs. On a fresh run the driver now parks every streaming interface, programs each clock once, selects the active alternates, and only then queues a transfer. A clock is not rewritten while another stream of that device is running. UAC 1.0 is unchanged. Ported from RenkuOS `a842555ed6` (rations, MIT) onto this driver's clock write. Not tested with a USB device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Buffer length stays on the Latency page

RenkuOS `6ed1b63f79` adds a Buffer size menu on the sound card and asks the driver for that many frames. That menu is not added. Media already writes `play_buffer_frames` and `record_buffer_frames`, and the USB driver reads them. HD Audio already reads the same file. A live control that sends a short buffer to HD Audio stops its interrupts, which is why that commit left HD Audio out. The request fields in `multi_audio` stay 0, so a driver keeps its own default unless it reads the Latency file itself. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - A plugged-in sound card replaces the fallback

While a fallback stands in for a saved input or output, a rescan looks for that saved device again. When it has a node, the media server uses it and reconnects the mixer to the new output. The saved name is not overwritten. Ported from RenkuOS `e95a210256` (rations, MIT). Not tested with a USB device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Opening Media does not save the fallback device

Showing the current input or output also told the media server to set it. The server treats that as a choice, so a fallback for a missing USB card became the saved device, and choosing an output could put the input back on the built-in card. The menus now only mark the current default. A choice in the menu sets it, and creates the node first when the card appeared after the media services started. A failure is reported and the menus show the default in use. The latency menu and the USB layout menu are unchanged. Ported from RenkuOS `2aee4b6c3c` (rations, MIT). Not tested with a USB device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Media refreshes its device lists when a card appears

The Media preferences built the device lists when the window opened and when the media server started. A sound card plugged in while the window was open stayed invisible until Media was opened again. The window now watches flavor changes and rebuilds the lists. A restarted media server drops that watch, so it is renewed each time the server starts. A device that the driver still lists after it is unplugged stays in the list. Ported from RenkuOS `917e0e9e30` (rations, MIT). Not tested with a USB device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Media messages are copied before they are used

The node, source, destination and format in a media message are not aligned. The notification server and the parameter controls used them in place, which faults on ARM. They are copied out first. Ported from RenkuOS `cf12459a32` (atomozero, MIT). Not booted on ARM64. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - A missing sound card does not erase the saved default

The media server matched a saved input or output on flavor id, name and add-on path together. The flavor id is only the device's place in the list, so one USB card that is absent at boot renumbers the others and the saved card was missed. A miss then left no output, and the next save stored the fallback in place of the preference. The server now matches the name from the same add-on when the id moved, and otherwise uses the first real device for this session while keeping the saved entry. An explicit choice in the Media preferences replaces that fallback. Plugging the card in later does not switch the mixer back yet. Ported from RenkuOS `d1028141c2` (rations, MIT). Not tested with a USB device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - A node created on request is released at quit

The Media preferences can ask the add-on server to create a sound-card node. That node was not on the list the server releases when it quits, so restarting the media services unloaded the add-on under the node's thread. The control thread now tells the application looper, and the looper records the node with the others. A node that was already released is skipped, because stopping it fails. A node created while the quit is already running is still not recorded. Ported from RenkuOS `bc165f5613` (rations, MIT). Creating nodes for a card that appears later was already in this file. Not tested with a USB device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Media flavor data is copied before it is used

Flattened flavor info is packed, so the numbers after the strings are not aligned. On ARM the media server died at start with SIGBUS. The numbers are copied with `memcpy`, and the request buffers in the media server, the add-on server and `BMediaNode` are aligned to 8 bytes. Ported from RenkuOS `4b157fb134` (atomozero, MIT). Not booted on ARM64. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - A short USB audio configuration does not panic

Replug indexed the remembered interface and alternate without checking that the new configuration has them. A missing alternate is a small non-NULL pointer, so the old NULL check never fired. The indexes are checked first. An alternate with no endpoint is skipped, the same way an alternate with no format already was. Adapted from RenkuOS `428e08cd07` (David Beckman, MIT). Not reproduced with a truncated descriptor. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Notices for the RenkuOS audio ports

`THIRD_PARTY_NOTICES.md` names the RenkuOS commits ported onto `usb_midi`, `multi_audio`, and `usb_audio`, and their authors. The files stay MIT. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - A USB audio device uses its product name

Media listed every USB interface as "USB Audio". The description now uses the USB product string, and "USB Audio" when the device has none. Two units of the same model still share that name. Taken from the naming idea in the Media-OS driver, on our `Device`. No device was attached. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - A USB audio stream may carry 64 channels

The parser, the alternate choice and the channel list stopped at 16. A stream may now carry 64. Channels past the eight named positions are stereo pairs. The description ioctl copies up to 128 channel entries from the heap, and the enable bitmap is 16 bytes so a channel past 31 is not written off a `uint32`. Set-enabled reads the caller's bits before it uses them. Adapted from RenkuOS `8d3c445d68` (rations, MIT). The description bound from `6dfd2fbc30` is included so the higher count does not overflow. Not opened on an 18-input interface. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - multi_audio holds 128 channels

The add-on stored 32 channels and built the enable mask with a shift of the channel count, which is undefined from 32. It now holds 128, refuses a device that does not fit, and uses one bit per channel in a byte map. A buffer list with more rows than the tables is refused. Adapted from RenkuOS `8db4b0d1b4` (rations, MIT). The driver still describes at most 16 channels until the next change. Not opened on a wide interface. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - An unplugged sound card keeps its place in the list

`multi_audio` already watches `/dev/audio/hmulti`. Removing a card used to leave it listed as if it were still there, and deleting the slot would renumber the others. A card that disappears stays in the list with its presence cleared, and plugging it in again takes a new slot. The flavor index does not move. Adapted from RenkuOS `cf885a005b` (David Beckman, MIT). Not checked by unplugging a device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - A sound card is only the directions it has

`multi_audio` listed every card as both an input and an output. A card with no capture channels is no longer an input, and a card with no playback channels is no longer an output. Ported from RenkuOS `bd571637d2` (David Beckman, MIT). Not checked in Media. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The sound card ignores a burst of clock samples

At the start of a stream the driver reports several buffers a few microseconds apart. The time estimate jumped, and the mixer could wait until nothing played. Pairs closer than half a buffer period are ignored. The period comes from the playback buffer when nothing is recording. Ported from RenkuOS `303b85eae5` (David Beckman, MIT). Not played through a device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - multi_audio queues four input buffers

Each playback input held one buffer. A buffer that arrived while that slot was full was dropped, and the next beat was silence. The slot is now a queue of four. A full queue still waits 100 µs once and then drops the new buffer. Stopping the thread recycles what is still queued. Ported from RenkuOS `7405980fad` (David Beckman, MIT). Not played through a device. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Roland and Edirol Advanced mode is a table

Those interfaces have no USB-MIDI descriptors, so the driver matches vendor 0x0582 and a per-model table of interface number and cable masks. A composite unit is found by its non-isochronous IN and OUT pair. An interrupt IN endpoint is queued as an interrupt transfer. The driver scans every endpoint for the first IN and the first OUT. A missing port in the middle of the cable list is skipped instead of ending the scan. Standard mode still uses the class descriptors. Ported from RenkuOS `cb61494f02` (David Beckman, MIT). No Roland device was attached. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Yamaha USB-MIDI uses a vendor-specific interface

A Yamaha interface such as the UX-256 carries a normal MIDI header inside a vendor-specific interface, so `usb_midi` never matched it. Vendor 0x0499 is now accepted, and a non-audio interface with a MIDIStreaming header is used. When the endpoint descriptors do not name the cables, the jack descriptors are counted, at most 16 each. A class-compliant device still matches first. An audio-only Yamaha device is still rejected. Ported from RenkuOS `fe2de4aa60` (David Beckman, MIT) onto the R5 driver. No Yamaha device was attached. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The lock screen has the Sign in look

The lock screen (`LockWindow.cpp`) still had the old Haiku form: a plain password field, a gray Unlock button, buttons without symbols, and the plain desktop color behind it. It now has the Sign in look: the R5 waves behind it (`SignInBackground`), the pebble with "Locked" and "Your apps stay open.", the signed-in account with the People picture and "@login · role", the password field with the eye and "Enter password", the blue Unlock button, and the clock, Log out, Restart and Shut down on the bottom row. The helpers both windows use (mockup pixels, fonts, the account picture) are in `distro/login/SignInLook.h`.

Also fixed:

- `R5_GLYPH_LOG_OUT` (6) is new in `libr5icons.so`, for Log out.
- The stem of the power symbol was not in the middle of its ring: `StrokeArc()` places an arc half a pixel off from a line. Every ring in the glyphs is now one open polygon in the same coordinates as the lines.
- Showing the password with the eye kept the dots: Haiku's `BTextView::HideTyping(false)` does not redraw the text, and `HideTyping(true)` deletes it. `BPasswordControl::SetPasswordRevealed()` puts the text and the selection back after the switch.

Tested in QEMU (KVM, headless, the image as a snapshot), image built with `jam -q @r5-raw` at 19:30 on 11 Nov 2026: signing in as `user` with an empty password reaches the desktop; Deskbar, Lock screen opens the new lock screen; typing "abc" and clicking the eye shows "abc" and the crossed-out eye; the power stem is centered. The owner then tested by hand in QEMU (window, TCG, the 20:23 image as a snapshot): Unlock, a wrong password, and Log out from the lock screen work. Not tested: dark mode, VirtualBox, the 5625U.

## 2026-11-11 - Sign in looks like the mockup

The sign-in window after Cursor's round still differed from `docs/design/login-mockup/sign-in.html`: a plain blue desktop behind it, a gray Sign in button, Restart and Shut down without symbols, and a jagged R5 pebble. The pebble was jagged because `LogoView` rendered it at `44 * unit` pixels and then drew it into a view one pixel larger, which stretches it without smoothing. The avatars were stretched the same way.

What changed:

- `libr5icons.so`: line glyphs (`R5_GLYPH_POWER`, `RESTART`, `CLOCK`, `EYE`, `EYE_OFF`), `r5_glyph_draw()`, `r5_glyph_bitmap()` and `r5_button_set_glyph()`. Haiku's icon set has none of these symbols. They are drawn in code in the text color. `docs/ICONS.md`.
- `libr5ui.so`: `BIconView` (an icon at its own pixel size, never scaled), `BAccentButton` (the blue main button), `r5_avatar_draw()` and `r5_avatar_icon_side()`, and `BPasswordControl::SetPlaceholder()`. `docs/LIBR5.md`, `docs/APPEARANCE-KIT.md`.
- `BPasswordControl`: the open eye now means "show the password", as in the mockup; it was the other way round. Manrope 14, the blue focus ring, the "Enter password" placeholder.
- `BUserCard` and `BUserListItem`: mockup sizes; the administrator role is bold and blue, and a standard account's picture is gray. In the list only the role is blue; "@login ·" stays gray.
- Login: the R5 waves of the mockup behind the window (`SignInBackground.cpp`, which replaces the plain desktop color in `DesktopWindow`). The colors, the curves and an optional picture file are at the top of that file. The window is 440 mockup pixels wide; all sizes are mockup pixels at the 12 point system font. The People icon is the account picture. One account shows the picture, name and role; two or more show "Signing in as: Name @login".

Limits: Manrope ships Regular and Bold only, so the mockup's 800 and 600 weights are Bold. The window body stays the system panel gray (`#D8D8D8`), darker than the mockup's `#EDEDED`. The window frame and tab are the decorator's; the mockup's rounded bottom corners and shadow are not part of this change.

Mistakes found in the first QEMU boot and fixed: the text in the white cards had gray boxes behind it, because `BCard` set its view color to `B_TRANSPARENT_COLOR` and `BStringView` adopts its parent's colors. `BCard` now uses its card face as view color (document or panel, darkened); the `B_TRANSPARENT_BACKGROUND` flag still keeps the rounded corners. This also applies to About and Settings. The eye was only its pupil: a stroked `BShape` was not drawn, so the eye is two arcs. The selected row, the `@user` pill and the administrator plate were full blue, because `mix_color()` was used the wrong way round (the amount moves toward the second color). `IconView.h` is `R5IconView.h`, because Haiku's private `IconView.h` is found first.

Tested: `libr5icons.so`, `libr5ui.so` and Login build with `-Werror`. `scripts/jam-r5-raw.sh` finished at 19:27 on 11 Nov 2026, `jam_exit=0`, `mesa_exit=0`; after the fixes `jam -q @r5-raw` rebuilt `r5-os.image` at 19:51 (2147483648 bytes), without test accounts. QEMU (KVM, VESA 1280 x 800, headless, the image as a snapshot): screendumps of Sign in with 1, 2 and 6 accounts match the mockup in layout, fonts, colors, the waves, the blue button, the glyphs and the smooth pebble. The 2 and 6 account images were built with test accounts added only to the tree's `build/jam/UserBuildConfig`, and those lines were removed again. Not tested: the crossed-out eye (the monitor click did not reach the eye), signing in, dark mode, VirtualBox, the 5625U.

The sources were copied with `scripts/apply-overlay.sh` without its artwork check (CR LF in this Windows checkout, the same as below). `scripts/jam-r5-raw.sh` also stops on CR LF: its `sh -n` check of `distro/graphics/boot/m8-run` fails. For this jam those four files were converted to LF in the working copy only; they are not part of this change.

## 2026-11-11 - Sign in clears the password and refuses an empty one

The sign-in window is the new screen: one account goes straight to the password field, two to four accounts are cards, and five or more are a two-line list. The password field has a show/hide control. Haiku's icon set has no eye to pass to `r5_vector_icon_bitmap()`, so the control still draws the eye.

`BPasswordControl::Archive()` does not store the password, and a deep archive does not store the child text either. Sign in clears the field after the attempt, whether it succeeded or not. `account_password_matches()` refuses an empty field when the account has a password, and still accepts an empty field when the account has none. The refusal says "Please enter your password." and the cursor returns to the field. The password is not written to the session log or to a program argument.

`scripts/apply-overlay.sh` from `cursor/login-mockup` copied this branch into the shared tree. The artwork check in that script did not run: this Windows checkout stores the symbol files with CR LF, so the hash does not match the generator. The copy itself ran. `jam -q @r5-raw` then finished at 18:30 Europe/Amsterdam on 11 Nov 2026, `jam_exit=0`, `mesa_exit=0`, `mesa_packages_ok`. `r5-os.image` is 2147483648 bytes at 18:30. The Login binary in that image contains "Please enter your password." and `libr5ui.so` does not contain `r5:text`. Not booted in VirtualBox. There is no What's new section and `distro/BUILD` stays the same.
## 2026-11-11 - Touchpads and TrackPoint from RenkuOS

The image built `i2c_hid` and did not install it. These commits are RenkuOS, MIT, signed off by their authors. The Haiku file headers stay. No name was added to `elan_iic_devs`. Goodix (`4f32e08ca6`) was not needed for the later commits and was not taken. No What's new section, and `distro/BUILD` stays where it is, until a stick confirms the hardware.

- `5153bac807`, duncanmcqueen: `i2c_hid` reads an input report only while the device's input-ready line is asserted. Without a line it can read, the driver still polls. The first controller is Intel Sunrise Point-LP (`INT344B`).
- `b37a078925`, duncanmcqueen: `i2c_hid` is installed next to `i2c_elan`. A compatible-ID match (`PNP0C50`) returns 0.5, so a driver that matches the hardware ID comes first.
- `dd62b72f0f`, idumych: the same line is read on AMD GPIO `AMD0030` and `AMDI0030`, the controller in the 5625U. One 32-bit register per pin, level in bit 16. A pin whose output driver is on is not used.
- `29e452e51d`, Felipe De Bene: a TrackPoint behind a Synaptics pass-through port gets its replies from the interrupt handler, instead of from the short window after the last command.
- `e126f76b75`, Felipe De Bene: those buttons stay down for a drag, and when the stick is published they are reported through the stick. The finger-count bitmask in that commit was already in this Haiku tree, so that part was not applied again. This tree still cleared the buttons when a packet had no change flag; that clear is removed.
- `04fdaf98e4`, Felipe De Bene: while the middle button of a trackpoint is held, stick motion scrolls. A press and release with no motion is still a middle click.
- `a9f23126d3`, idumych: `i2c_elan` speaks the native Elan I2C protocol and uses the same input-ready line. The 5625U touchpad (ELAN2513) stays on `i2c_hid`.
- `cb22fd5cfe`, idumych: an Elan clickpad reports a right click for two fingers or the bottom-right corner, and a middle click for three fingers.
- `17bb2a0c3e`, idumych: the driver follows the fingers that stay down, so a second finger does not end a drag and a lift does not throw the pointer.

Tested: jam `jam_exit=0` on 11 Nov 2026 (the translator headers `avif.h`, `jpeglib.h`, `png.h` and the rest are the same missing build packages as before; they are not from this change). One QEMU boot (TCG, GTK, guest `screendump`) the same evening, Europe/Amsterdam. The serial log published `input/mouse/ps2/intelli_0` and `input/keyboard/at/0`, then Tracker and Deskbar. The picture is the desktop with the pointer on it. No kernel panic and no `input_server` crash in that log. The virtio input add-on is still missing (`No such file or directory`); that was already the case. QEMU has no I2C touchpad and no TrackPoint, so `i2c_hid` does not run there. Not yet tested on hardware. The hardware check rides on the next stick: on the 5625U the touchpad moves and syslog shows `i2c_hid` using the input-ready line; on the X1 Carbon the TrackPoint buttons and middle-button scrolling.

## 2026-11-11 - Stick 46 copied the desktop through the GPU

Stick 46 is the 17:43 anyboot, sha256 `6965416a…`. Logs: `C:\Users\nickr\Desktop\Logs\m8-46`. The branch is `cursor/m8-stick` `ee8da208`.

Boot 1 (`gpu_app_server true`, `gpu_copy_debug true`) passed `gpu copy on scanout`, `copy compare ok`, no `copy compare MISMATCH`, no `gpu copy off`, and eleven `copy gpu median` lines. The closing line was PASS. `FAIL speed rule needs the cpu boot` was printed because boot 2 had not run, and that line did not change the closing result.

Boot 2 passed its copy lines, including eleven `copy cpu median` lines. The speed rule was `gpu 112 us / 217 ms against cpu 0 us / 8 ms`. The CPU time spent copying did not drop by half, and the median was slower, so there is no gain. Decision 7 of the M8 brief says the path still passes when it works and the numbers are recorded, and `gpu_app_server` stays opt-in. The check printed FAIL for that comparison and then a closing FAIL. That closing FAIL was the speed rule alone.

In boot 1 the marker self-test stopped after 5 s (`mark selftest timeout 5000 ms`, `mark selftest bad`, `skipped, gpu lost`) while the copies kept landing. In boot 2 it passed in 1 ms (`mark selftest ok 1 ms`). The boot with `gpu_app_server_fail true` did not run.

Boot 2 of `check.sh` now prints `RESULT gpu faster` or `RESULT stays opt-in` and no longer lets that comparison change the closing line. That change is not on stick 46. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The desktop copy has its own debug key

Stick 45 kept `gpu_debug true`. That prints one kernel line per submit. The syslog rotated, so the boot marker, the scratch line, the fence, `k2 ok gart` and `gpu copy on scanout` were gone, and one ten-second window recorded 860 ms inside the timed copy. `gpu_copy_debug true` is read by app_server only. It turns on the compare and the measurement. The kernel submit line stays on `gpu_debug`. The M8 boot files use `gpu_copy_debug` and no longer set `gpu_debug`. `m8-boot2` checks for the new key. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The GPU copy redraws the pointer

A GPU copy writes full-width bands. Haiku takes the pointer out of the dirty region and draws it back only over that region, so a pointer on the same rows but outside the region disappeared until the mouse moved. After a successful copy, `_DrawCursor` runs for the bounding rectangle of the bands. Callers that do not ask for the bounds behave as before. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The screen compare stays inside the copied rectangles

Stick 45 boot 1, logs `C:\Users\nickr\Desktop\Logs\m8-44`. `b5 ok` wrote `deadbeef` with control word `0x80000000`. The first compare matched. A later one logged `at 92 byte 412 back 33 33 33 33 33 33 33 33 front 70 70 70 e6 70 70 70 e6`, and the GPU copy turned off. The desktop looked right after the CPU repaint. The compare walked every byte of the full-width bands. Drawing only takes the shared lock, so another window can change those rows outside the copied rectangles during the fence wait. The compare now reads the rectangles of the region. The mismatch line adds `in rect l,t-r,b`. No cache flush was added. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Stick 43 boot 1 wrote nothing to the screen

Stick 43 is the 15:39 anyboot, boot 1. The stick sha256 is `a1836a23…`. Logs: `C:\Users\nickr\Desktop\Logs\m8 43`. Boot 2 did not run. There is no speed-rule result.

The scanout and the pitch are right: `scanout bar+0x0 1920 x 1080 pitch 7680` and `gpu copy on scanout 1920x1080 pitch 7680`. One hundred submits of 7 dwords each came back. The compare then read `at 1078 byte 0 back 98 66 33 ff front ff ff ff 00`: the screen was still the white boot picture. The same boot's `b5` uses that packet and logged `b5 miss` with `word 00000000`. `b1` and `b3` wrote into the carve-out, and the K2 fill (`k2 dma pattern 262144 cafe 0 other 0`) uses destination select 0. Destination select 2 writes nothing. The control word was `0x60200000`.

The fallback copied only the dirty region of the call that failed. The earlier frames were never copied, so the boot picture stayed and the mouse left a trail of desktop blue. The photo is that trail.

The copy, stage `b5`, and stage P now use `0x80000000`: CP_SYNC, source select 0, destination select 0, engine 0. The checker rejects destination select 2 everywhere. The call that turns the GPU copy off copies the whole back buffer once, and that copy is not a median sample. With `gpu_debug`, frame 1 is compared, then every 100th. `check.sh` prints `PASS b5 ok` only when the syslog has `b5 ok`. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The screen compare read the old bytes

Stick 42 boot 1 copied through the GPU, then stopped. The kept log says `gpu copy off: compare`. The one-shot `copy compare MISMATCH` and `gpu copy on scanout` lines were already rotated out. The check still passed `no copy compare MISMATCH`, because that exact text was gone and `gpu copy off: compare` did not count. Moving the mouse painted the sign-in screen through the firmware picture in small boxes: only the dirty rows are copied, so the rest of the boot picture stays until something redraws it. After the compare failed, the CPU copy ran and the self-test looked normal. Vulkan still reported `wsi clear ok AMD Radeon Graphics (RADV RENOIR)`, and both window files say `device lost no`.

The front buffer is write-combining. The panel sees a GPU write while a CPU read can still return the old line. The compare now flushes those lines before it reads them. A mismatch records the row, the first different byte, and eight bytes from each side, and the median line repeats that text. `check.sh` treats `gpu copy off: compare` as a mismatch. `gpu_debug` no longer logs every user submit. That line is `gpu_submit_log`, which this stick does not set, so the boot banner stays in the log. Not jammed and not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The scanout fix is on a stick

`scripts/apply-overlay.sh` stopped before copying anything: the artwork generator does not match `r5-symbol.svg` and the disk-badge header. The graphics sources and app_server were copied with `apply-radeon.py` and `apply-app-server.py`. No other jam was running. `jam -q @r5-raw` then `jam -q @r5-anyboot` finished with `jam_exit=0`, `mesa_exit=0`, `mesa_packages_ok`, `anyboot_exit=0`. The anyboot is 2156724224 bytes at 15:00 Europe/Amsterdam. Boot 1 is planted after that: `gpu_app_server true`, `gpu_debug true`, and the same other lines as stick 41, plus `m8-run`, `m8-boot2`, `m8-show` and `check.sh` in `/boot/home`. The RADV package in the image carries those same scripts. `write-stick.py` wrote disk 1, the General UDisk, and left disk 0 alone. The read-back matched at 15:06. sha256 `e8204a97944f9f1762c35405353ca3a05d4e14a38d510f17d52a76530c1d932a`. The 5625U has not booted this image. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The GPU back buffer uses the scanout pitch

The GPU back buffer reported `width * 4` bytes per row. On DCE 2 and later the framebuffer pitch is the width rounded up to a multiple of 64 pixels. A 1366-wide screen is 1408 pixels of stride, 5632 bytes against 5464. `GPUCopy::Copy` then latched `gpu copy off: pitch` for the session. The 5625U boots at 1920x1080, and 1920 is already a multiple of 64, so stick 41 did not take this path. The back buffer now takes the front buffer's bytes per row. The read-back compares the visible pixels and leaves the padding out. Not jammed and not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The screen offset was the BAR, not the carveout

Stick 41 kept the desktop copy on the CPU. `R5_GPU_SCANOUT_BO` treated `frame_buffer_phys` as an address inside the carveout: it subtracted `MC_VM_FB_OFFSET << 24` and rejected the result when it fell outside the visible window. On the 5625U those are different bases. Earlier boots recorded the PCI BAR at `0xfce0000000` and `MC_VM_FB_OFFSET` `0x810`, so the carveout is `0x810000000`. The picture sits at the start of the BAR (`window +0x0`). The difference of the two bases is far past the 256 MiB window, so the call returned `B_ERROR` once. app_server logged `gpu copy off: scanout refused` and then stayed on the CPU. That one line was already rotated out of `syslog` and `syslog.1` by the `user job fence` lines `gpu_debug` prints for every submit. VirtualBox never opens `/dev/gpu/radeon_hd/0`, so this refusal cannot show up there.

The offset is now `frame_buffer_phys - vram_bar_phys`. The page tables still add the carveout base. A refusal logs the physical address, the BAR, and the mode. A success logs `scanout bar+<offset>`. While the copy stays off, each `copy cpu median` line repeats `gpu copy off: <reason>`. `check.sh` reads `syslog.1` and `syslog.old` as well as `syslog`. It keeps the text after the last boot welcome, and when that welcome is already gone it keeps the remaining log instead of an empty file. An empty excerpt no longer passes the negative lines. `gpu_debug` still logs every user submit, so a long session can still rotate the boot banner away. Not jammed and not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Stick 41 boot 1 checked an empty log

The 5625U booted the 13:56 anyboot. `m8-run` opened Tracker and Terminal and moved them. `check.sh` then printed FAIL. `~/boot1/syslog.txt` is empty, and `~/boot1/gpu.txt` is empty. The script keeps only the text after `Welcome to the Haiku boot loader!`. That line is in neither `syslog` nor `syslog.1`; the boot start was rotated away before the check. The negative lines passed because the excerpt had nothing to find.

The kept `syslog` has thirteen `app_server: copy cpu median` lines and no `gpu copy on`, no `gpu copy off`, and no `copy gpu median`. The windows did copy, on the CPU. The M7 captures passed: `wsi clear ok AMD Radeon Graphics (RADV RENOIR)`, both window files `window driver AMD Radeon Graphics (RADV RENOIR)` with the actions ok and `device lost no`. The self-test ends `fence ok`, `gpu read deadbeef`, `selftest done`. Logs are `generated/boot-5625u-41`. Boot 2 was not run. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The stick measures the desktop copy

Boot 1 keeps the M7 settings (`gpu_present true`, no `gpu_isolation_test`) and adds `gpu_app_server true` and `gpu_debug true`. Boot 2 is the same file with `gpu_debug true` and without `gpu_app_server`. `m8-run` opens Tracker and Terminal and moves them for 45 seconds, then `check.sh` prints PASS or FAIL per line and keeps that boot's files in `~/boot1` or `~/boot2`. The speed line passes only when the GPU copy's CPU time is at most half the CPU copy's and its median is not slower. On boot 1 that line fails with `needs the cpu boot`; any other FAIL is a stop. `m8-boot2` rewrites the file, shows it, and restarts on `y`. `m8-show` prints the check and the copy lines after the last boot marker. The scripts are in `/boot/home` and on the path. `mesa_radv` is `25.3.6-5` so the image cannot keep the previous package. No other jam was running. `scripts/apply-overlay.sh` from `cursor/m8-stick` copied this branch. The jam log shows `sh -n check.sh`, `sh -n m8-run`, `sh -n m8-boot2` and `sh -n m8-show`. `jam -q @r5-raw` then `jam -q @r5-anyboot` finished at 13:56 Europe/Amsterdam on 11 Nov 2026, `jam_exit=0`, `mesa_exit=0`, `mesa_packages_ok`, `anyboot_exit=0`. The anyboot is 2156724224 bytes. Boot 1 settings are planted after that. No VirtualBox. The 5625U has not run this image. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The CPU copy time is recorded without the GPU copy

VirtualBox round 2 had only `gpu_debug true`. Dragging a window for more than 10 seconds produced no `app_server: copy cpu median` line. app_server does read `gpu_debug`. VirtualBox loads vboxvideo and keeps a software back buffer, so `_CopyBackToFront` runs. `GPUCopy::NoteCpu` dropped every sample unless `gpu_app_server` was also on. It now keeps the sample when `gpu_debug` is on.

`r5-gpu-selftest` started at every sign-in, including a VirtualBox boot with no settings file, and opened the M7 windows. Login starts it only when the radeon_hd settings contain `gpu_selftest true`.

No other jam was running. `scripts/apply-overlay.sh` from `cursor/m8-app-server` copied this branch, then `jam -q @r5-raw` finished at 13:25 Europe/Amsterdam on 11 Nov 2026, `jam_exit=0`, `mesa_exit=0`, `mesa_packages_ok`. `r5-os.image` is 2147483648 bytes at 13:25. app_server and Login in the image match that build. VirtualBox, 11 Nov 2026: with only `gpu_debug true`, after the last boot the syslog showed `app_server: copy cpu median 2 us cpu 24 ms per 10 s` and four more of that line, and no `r5 window tests`. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Only app_server may map the screen buffer

`R5_GPU_SCANOUT_BO` no longer allows whichever team opened `/dev/graphics/radeon_hd` first. The kernel reads the calling team's info and allows the call only when that team's executable is `/system/servers/app_server`, or `/boot/system/servers/app_server` after `/system` is resolved. The caller does not pass the path. Anyone else gets `B_NOT_ALLOWED`.

Host checks: `ok band builder 7 cases`. `ok pm4 57 streams, 89 opcodes, text check (R5_GPU_VA_EXEC is a text search, not a page-table check)`.

No other jam was running. `scripts/apply-overlay.sh` from `cursor/m8-app-server` copied this branch into the shared tree, then `jam -q @r5-raw` finished at 11:22 Europe/Amsterdam on 11 Nov 2026, `jam_exit=0`, `mesa_exit=0`, `mesa_packages_ok`. `r5-os.image` is 2147483648 bytes at 11:22. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The desktop image was built, and not booted

The second jam wrote `r5-os.image` at 02:06 CET, 2147483648 bytes, from `cursor/m8-app-server`. The packaged app_server has the copy, median, and compare lines, and the driver has the scanout call. `home/config/settings/kernel/drivers/radeon_hd` is not in the image, so the copy stays on the CPU and nothing is logged. The shared package directory supplied `mesa_radv-25.3.6-3`; this branch's package check still looks for `-1` and reported it missing. That check does not change the image. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The scanout call compiles

The first image build stopped in `r5_gpu_core.cpp`: `team_get_current_team_id` is declared in the kernel team header, and the core file did not include that declaration. The declaration is now next to the other kernel calls. The image from that build was not written. `distro/BUILD` stays the same.

## 2026-11-11 - The screen mapping is kept

Asking for the screen buffer on every copy filled the 16 address slots, then the 256 buffer slots, and the GPU copy would stop. The mapping is kept until the width, height, or pitch changes. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The desktop copy can be timed and compared

`gpu_debug true` makes app_server keep the copy times. Every 10 seconds it logs `app_server: copy cpu median <n> us cpu <n> ms per 10 s` and, when the GPU copy ran, the same line with `gpu`. Every 100th GPU copy it compares the copied rows. A match is `app_server: copy compare ok` on that 10 second line. A mismatch is `app_server: copy compare MISMATCH` and the CPU copy for the rest of the session. With `gpu_debug` absent, nothing is logged. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The desktop can copy through the GPU, and falls back

`gpu_app_server true` in the `radeon_hd` settings makes app_server allocate the back buffer as a cached GTT buffer and copy dirty rows with `DMA_DATA`. The setting is absent on the image, so the copy stays the CPU one and nothing is logged. The first failure logs `app_server: gpu copy off: <reason>` and the CPU copy is used for the rest of the session. The wait is 100 ms. `gpu_app_server_fail true` fails the first submit on purpose. A region of more than 256 rectangles, or more than 64 bands, uses the CPU for that call and does not turn the GPU off. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The screen buffer can be mapped for the display team

`R5_GPU_SCANOUT_BO` is `R5_GPU_OP_BASE + 31`. It returns the width, height, bytes per row and color space from the driver's framebuffer, plus a handle and a GPU address in the caller's address space. The pages are the framebuffer that is already on screen. Freeing the handle unmaps them and does not free the framebuffer. Only app_server may call it. The kernel reads the calling team's info and allows `/system/servers/app_server` or `/boot/system/servers/app_server`. The caller does not pass the path. Anyone else gets `B_NOT_ALLOWED`.

A dirty region becomes bands of whole rows. `DMA_DATA` holds at most 2097151 bytes, so a longer band is several packets. The control word is `0x60200000`, the word the DMA stage already ran. `scripts/check-copy-bands.cpp` prints `ok band builder 7 cases`. `scripts/check-pm4.py` checks those streams. Not booted. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The CPU copy is measured with debug alone

The plan now says `gpu_debug true` records the CPU copy even when `gpu_app_server` is off. VirtualBox is double buffered, so moving a window runs that copy. This branch is still the design only. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Only app_server may ask for the screen buffer

The plan no longer gives the scanout call to whichever team opened `/dev/graphics/radeon_hd` first. The kernel checks the calling team's info and allows the call only when that team's executable is `/system/servers/app_server`, or `/boot/system/servers/app_server` after `/system` is resolved. The caller does not pass the path. Anyone else gets `B_NOT_ALLOWED`. This branch is still the design only. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The desktop copy is designed, and not built yet

`docs/APP-SERVER-GPU.md` records the copy app_server uses today and the GPU copy that would replace it. The hook is `AccelerantHWInterface::_CopyBackToFront`. The back buffer would be a cached GTT buffer. `R5_GPU_SCANOUT_BO` would be `R5_GPU_OP_BASE + 31` and only app_server may call it. The kernel checks that the calling team's executable is `/system/servers/app_server` or `/boot/system/servers/app_server`. A dirty band is the full bytes per row of those rows. A band longer than 2097151 bytes is several `DMA_DATA` packets because the packet's byte count is 21 bits. The copy runs only when both buffers are 32-bit and have the same bytes per row. The setting stays off. This branch has no code for that copy. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - Stick 40 presents Vulkan in a window

Stick 40 is the 10:23 anyboot. The stick sha256 is `87df047a…`. Logs: `generated/boot-5625u-40`.

Boot 1 kept the GPU. `r5-gpu-selftest.old.txt` is that run: `stage wsi`, `stage window VulkanTeapot` and `stage window vkcube` each `exit 0`, then the ring contract, `fence ok`, `gpu read deadbeef`, and `eop 2586`. The syslog has `r5 window tests` and no `gpu lost`. The offscreen cube's cpu span is 26 ms. The user saw `check.sh` print every line PASS. That transcript was not captured. Boot 2 later overwrote `~/wsi.txt`, `~/win-teapot.txt` and `~/win-vkcube.txt`, so those three files in the log folder are boot 2.

Boot 2 is the software path. The same three files say `wsi clear ok llvmpipe (LLVM 21.1.8, 256 bits)` and `window driver llvmpipe`, with resize, workspace, minimise, restore and close `ok`, and `device lost no`. The syslog has `RADV view surface: no, window through Lavapipe` three times, once per program. Boot 2's selftest ends `eop 956`. `r5-gpu-selftest.txt` is that run.

`check.sh` now copies those files and its own transcript into `~/boot1` or `~/boot2`. `boot2.sh` copies boot 1's files into `~/boot1` only when that copy is not already there. The copies on stick 40 are still the previous scripts, which share one set of home files. The next image picks up the split.

What's new build 10054 stands. M7 is done on this stick.

## 2026-11-11 - Stick 39 ran the old selftest

The 09:42 jam used the shared Haiku tree as the M8 overlay left it at 01:57 Europe/Amsterdam. `src/bin/r5-gpu-selftest/r5-gpu-selftest.cpp` there is 25630 bytes, sha256 `2e48afb7168de992067c32163366b0e3bd9a73061b719f1c045ac16ad0322a60`, the same file as `cursor/m8-app-server`. This branch's file is `5db57b3155cb49ace29904bef6a49180357debef082671acc2ebdb5ce1f82bd0`. `jam-r5-raw.sh` does not copy the overlay. `apply-overlay.sh` stops on the artwork check (`r5-symbol.svg` twice and `r5_disk_badge.h`) before any copy.

Stick 39 is that image, boot 1 (`generated/boot-5625u-39`). The desktop came up. Off screen, the teapot, the cube and the SAM teapot printed `pixels ok` on AMD Radeon Graphics (RADV RENOIR). The cube did 100 frames in 26 ms on the CPU (`radeon ms per frame 0.100`). The program then ran isolation although the settings have no `gpu_isolation_test`. The syslog has `vm fault pasid 32770 vmid 7 addr 0000000080000000`, `fence timeout` with fault `00700c10`, and `gpu lost`. The selftest file ends at `selftest done` with `stage selftest` and `stage ib` skipped. There is no `r5 window tests` line. Scratch `0xdeadbeef` and `k2 ok gart` are from boot, before that fault.

The M7 sources were copied after that boot. Two files the M7 overlay does not replace were still the M8 copies and stopped the jam: the app-server local `Jamfile` (it built `GPUCopy.cpp`) and `radeon_hd/device.cpp` (`r5_gpu_note_display_team`). Those were restored from the Haiku tree, and the `GPUCopy` files were removed. `jam_exit=0`, `mesa_exit=0`, `anyboot_exit=0` at 10:23 Europe/Amsterdam on 11 Nov 2026. The anyboot is 2156724224 bytes. Boot 1 settings were planted afterwards, so the ISO is 10:23:31. `check-pre-stick.py` then matched this branch: the selftest contains `gpu_isolation_test` and `window vkcube`; `radeon_hd` is `dd15e3c0093cb5b12697a0a5c60977525dd9bcc782283331e19dd160438acfaa`; `check.sh` is `05d1347bb4d78f650ec3d416740c0bd8e9f004871bc064b853e8a499464fb1c5`; `boot2.sh` is `337524682b3ff191ec9d917ab3d61e9e647c4db2133cb14c7f9854ce6bbd2ac2`; the five packages match the files in `distro/packages`. `write-stick.py` runs that check and stops on a mix. Stick 40 booted this image. The result is the section above.

## 2026-11-11 - The window blit buffer matches RADV's size, and the structure type is the Khronos value

Stick 38's only window failure was `window close`. After a resize the swapchain is created again and the draw thread asserts `reqs.size <= info->linear_size` in `wsi_create_cpu_buffer_image_mem` (`wsi_common.c:2017`), reached from `r5_create_swapchain`. The blit buffer was `width * 4 * height`. RADV rounds a buffer requirement up to 16 bytes (`radv_get_buffer_memory_requirements` in `radv_buffer.c`), so an extent whose byte size is not a multiple of 16 fails. `device lost yes` in that log is the test script after the debugger killed the team. The GPU was still answering.

The R5 swapchain now configures that blit the way Mesa's X11 prime path does (`wsi_common_drm.c`, stride 256, size 4096). 4096 is a multiple of 16, so `linear_size` is at least the RADV requirement for every extent. `scripts/check-wsi-blit-size.py` on the host, one line each: `1x1 stride 256 linear 4096 radv 4096 ok`; `63x17 stride 256 linear 8192 radv 8192 ok`; `64x64 stride 256 linear 16384 radv 16384 ok`; `333x211 stride 1536 linear 327680 radv 327680 ok`; `241x181 stride 1024 linear 188416 radv 188416 ok`; `461x371 stride 2048 linear 761856 radv 761856 ok`; `321x281 stride 1536 linear 434176 radv 434176 ok`; `384x384 stride 1536 linear 589824 radv 589824 ok`; `500x500 stride 2048 linear 1024000 radv 1024000 ok`. The last five are the test-script rectangles and the two opening frames.

VulkanTeapot `--window` does not build another swapchain when the view is quitting or `currentExtent` is 0. A zero extent continues the draw loop, which is what minimise needs. The R5 path in `vkcube` returns from `demo_resize` in those two cases and does not create a swapchain either.

Khronos merged KhronosGroup/Vulkan-Docs#2851 (author ID `RFIVE`, extension 732). `VK_STRUCTURE_TYPE_VIEW_SURFACE_CREATE_INFO_RFIVE` is `((VkStructureType)1000731000)`. The placeholder comment is gone. `grep` of `distro`, `docs`, `scripts`, `CHANGELOG.md` and `distro/packages` finds no `1000999000`. `VK_ICD_WSI_PLATFORM_VIEW_RFIVE` stays R5's own value; `docs/VULKAN-WSI.md` says Khronos did not assign that platform enumerant.

The rebuilt packages are `mesa_radv-25.3.6-4` (4119101 bytes, sha256 `c1b09e35bc8e97856d794e9ed632d4caaa7cb76c8154aa630fd7fe8bda13a096`), `mesa_lavapipe-25.3.6-3` (2688155, `9311542fb4bda760f78cfc6f4296be925c0c6811cb78d2399a276c1672d76c9d`), `vulkan_loader-1.4.367-3` (1695614, `fbc77d818f8388d5c4a79ba9bfde39a3cb65ff356cda1e2304eaccf2a39d38c7`), `vulkan_tools-1.4.367-2` (507864, `2aabb298cd75b4fd2276575e5e7bbde0d90a38f5aea0744a61c8036c342a6094`) and `vulkanteapot-1.0.0-2` (37852, `07a4a2359f5346b1525ced72752fe6f0840254428c1f53f7f2d36d9599b6c47e`). `libvulkan_radeon.so` build-id `1ac60d0bcae865cb442370be4984f954d44b185c` matches the unstripped build and the copy inside the package. The loader package's `vulkan_r5.h` has `1000731000`.

No other jam was running. `jam -q @r5-raw` then `jam -q @r5-anyboot` from `cursor/m7-stick-35` finished at 09:42 Europe/Amsterdam on 11 Nov 2026, `jam_exit=0`, `mesa_exit=0`, `anyboot_exit=0`. The anyboot is 2156724224 bytes. Its BeFS volume `R5` contains those five packages and not the previous revisions. Each package extracted from the anyboot has the same sha256 as the file in `distro/packages`. The home `radeon_hd` file was planted afterwards (boot 1: `gpu_present true`, `gfx9_ring true`, `gpu_selftest true`, `gfx9_wc_gtt false`, no `gpu_present_fail`, no `gpu_isolation_test`), so the ISO is 09:43:37. No boot. The 5625U has not run this image. What's new is build 10054, in user language, and `distro/BUILD` is 10054. Stick 40 is the proof, in the section above.

## 2026-11-11 - Stick 38 opens a RADV window, then the blit buffer asserts

Stick 38 is the 01:40 anyboot, boot 1 (`generated/boot-5625u-38`). The GPU stayed up. `check.sh` (the transcript is `920.txt`; `~/check.sh` was not there, `check.sh` on the path was) passed the clear, both driver lines, the cpu span, `eop 1163`, the ring contract, scratch `0xdeadbeef`, the fence, k2, and `gpu lost before window tests`. It failed the two window lines, so the run is `FAIL`.

`wsi.txt` is `wsi clear ok AMD Radeon Graphics (RADV RENOIR) 64x64 frames 100`. Off screen, RADV compared with Lavapipe and printed `pixels ok` (`radeon ms per frame 0.105`). Both window files say `window driver AMD Radeon Graphics (RADV RENOIR)`, then resize, workspace, minimise and restore `ok`, then `window close FAIL` and `device lost yes`.

That last pair is the test script. The draw thread hit the debugger, `debug_server` killed team 760 (VulkanTeapot) and team 819 (vkcube), and the script prints `device lost yes` when the program does not exit 0. The GPU was still answering afterwards: `fence ok`, `gpu read deadbeef`, `eop 1163`. This is not a device-lost reset.

The debugger text is `reqs.size <= info->linear_size`. The library is the stick 38 `libvulkan_radeon.so`, build-id `4929c886c8861fb44524ed92ce4fd43ffe4963d7`. The five offsets from `vk_icdGetInstanceProcAddr` resolve on that library to `wsi_common.c:2017` (the assert), `wsi_create_cpu_buffer_image_mem` (`wsi_common.c:2476`), `wsi_create_image` (`:797`), `r5_create_swapchain` (`wsi_common_haiku.cpp:776`) and `wsi_CreateSwapchainKHR` (`wsi_common.c:1073`). The stack is a swapchain create, which the window does again when present comes back out of date after a resize.

The buffer is created at `info->linear_size`. RADV then reports that buffer's memory size rounded up to 16 bytes (`radv_buffer.c`, alignment 16). `wsi_configure_cpu_image` passes size alignment 1, and RADV's row-pitch alignment is 1, so the size is `width * 4 * height`. When that is not a multiple of 16, the requirement is larger than the size and the assert fires. The stick 37 SDMA assert is gone. `DRM_IOCTL_PRIME` is still logged once during the clear and the clear still passes. The old hardware lines and the lines in `generated/AFTER-M7.md` are unchanged. Not fixed in this commit. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-11 - The Vulkan window blit stays on the graphics queue

Stick 37, boot 1 (`generated/boot-5625u-37`), kept the GPU. Off screen, RADV compared with Lavapipe and printed `pixels ok`. `r5-wsi-test` and VulkanTeapot then died in the debugger: `util_is_power_of_two_nonzero(ib_alignment)` at `radv_amdgpu_cs.c:299`, and the self-test printed `exit 149`. `wsi.txt` is empty because that process died before it flushed. `win-teapot.txt` has `window driver AMD Radeon Graphics (RADV RENOIR)` and then `window resize FAIL` / `window workspace FAIL`, because the debugger killed team 765 before the later lines. The crash report `VulkanTeapot-765-debug-11-11-2026-00-38-36.report` is the same assert under `terminator_CreateSwapchainKHR`.

The stick 37 `libvulkan_radeon.so` is the packaged `mesa_radv-25.3.6-2` (4117961 bytes). Its build-id is `9ee151da01a2748f4e79520f92f286af38379276`, the same as the unstripped library from that build. The nine report offsets resolve on that library to: `radv_amdgpu_cs_get_initial_size` (`radv_amdgpu_cs.c:299`), `radv_amdgpu_cs_create` (`:309`), `radv_create_cmd_stream` (`radv_cs.c:588`), `radv_create_cmd_buffer` (`radv_cmd_buffer.c:1214`), `vk_common_AllocateCommandBuffers` (`vk_command_pool.c:218`), `wsi_finish_create_blit_context` (`wsi_common.c:2328`), `wsi_create_image` (`wsi_common.c:808`), `r5_create_swapchain` (`wsi_common_haiku.cpp:776`), `wsi_CreateSwapchainKHR` (`wsi_common.c:1073`). The alignment that is 0 belongs to `AMD_IP_SDMA`. R5's `GET_INFO` fills GFX (version 9.3, one ring, indirect-buffer alignment 256) and does not report an SDMA ring, so Mesa leaves that engine's alignment at 0. The private blit queue is `RADV_QUEUE_TRANSFER`, which is that SDMA engine. The public transfer queue stays off.

`radv_init_wsi` no longer sets `get_blit_queue` when the platform is the R5 view. The buffer blit then runs on the application's graphics queue, whose alignment is 256. The other swapchain fields this path reads are filled: queue count, the 9.3 version, one instance, and the pad mask Mesa itself sets. `wsi_configure_buffer_image` uses stride and size alignments of 1. `DRM_IOCTL_PRIME` still returns ENOSYS; stick 37 logged it and continued to the assert, and the blit uses a host pointer, so that call is not changed here.

The package is `mesa_radv-25.3.6-3` (4118488 bytes, sha256 `41cf6abcb2351b47dee6cb55b100110495868e684a448a8c59ce05fce0c09fae`). The new library's build-id is `4929c886c8861fb44524ed92ce4fd43ffe4963d7`, the same in the unstripped build and in the package. `radv_wsi_get_prime_blit_queue` is not in that library. The patch applies to a fresh Mesa 25.3.6 tree. Lavapipe was packed again from the same build; the name stays `mesa_lavapipe-25.3.6-2` and the file is 2689152 bytes. The image check rejects `mesa_radv-25.3.6-1` and `-2`.

`jam -q @r5-anyboot` from `cursor/m7-stick-35` finished at 01:37 Europe/Amsterdam on 11 Nov 2026, `anyboot_exit=0`. The anyboot is 2156724224 bytes. Its BeFS partition is the volume `R5` and contains that `-3` package and not `-1` or `-2`. The package extracted from the anyboot has the same sha256 as the file in `distro/packages`. The home `radeon_hd` file was planted afterwards (boot 1: `gpu_present true`, no `gpu_present_fail`, no `gpu_isolation_test`), so the ISO is 01:40:47. `r5-os.image` is the earlier raw image from the same tree, 01:25, with the same settings file planted at 01:35. No boot. The 5625U has not run this image. There is no What's new section and `distro/BUILD` stays the same.

Sticks 35 and 36 choosing Lavapipe was the missing `VK_KHR_surface` on RADV, already in `a395d31299`. Stick 37 selected RADV, which is that fix, and then hit this assert. The isolation VM fault with no reset stays M10. Other lines from these sticks that are outside the Vulkan window are in `generated/AFTER-M7.md`.

## 2026-11-11 - RADV offers the surface extension

Stick 36 boot 1 (`generated/boot-5625u-36`) kept the GPU. The self-test wrote the window files before any fault. `check.sh` passed `gpu lost before window tests`, `eop 955`, the contract lines and the cpu span. The window files still say `window driver llvmpipe`. Off screen, the same boot compared `AMD Radeon Graphics (RADV RENOIR)` with Lavapipe and printed `pixels ok`. `vulkaninfo` lists RADV as an integrated GPU, and the syslog has `USER: r5 window tests` and no `gpu lost`.

`RADV_USE_WSI_PLATFORM` was only set for Wayland, XCB, Xlib and Display. Without it RADV does not list `VK_KHR_surface`, so the view surface never reaches RADV. The define now also matches `VK_USE_PLATFORM_VIEW_RFIVE`, the same way Lavapipe already does. `radv_instance.c`, `radv_physical_device.c` and `radv_image.c` compiled with that define. The rebuilt `libvulkan_radeon.so` still exports only `vk_icdGetInstanceProcAddr`, `vk_icdGetPhysicalDeviceProcAddr` and `vk_icdNegotiateLoaderICDInterfaceVersion`. `strings` shows `VK_KHR_surface`, `VK_KHR_surface_protected_capabilities` and `VK_KHR_surface_maintenance1`.

`jam -q @r5-raw` from `cursor/m7-stick-36` `a395d31299` finished at 00:28 Europe/Amsterdam on 11 Nov 2026, `jam_exit=0`, `mesa_exit=0`. `jam -q @r5-anyboot` from that same tree finished at 00:30, `anyboot_exit=0`. `r5-os.image` is 00:28:40. The anyboot contains `mesa_radv-25.3.6-2-x86_64.hpkg` (4117961 bytes) and does not contain `mesa_radv-25.3.6-1`. The home `radeon_hd` file was planted afterwards, so the written ISO is 00:30:44. No VirtualBox boot. The stick was written at 00:35 and the read-back hash matched `64ee82a1021c6cd8c5fe948f2b68bc9f8c7bfaed0b1ed18e1b5ae425b051adfd`. The 5625U has not booted it. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - The window test runs before the isolation fault

Stick 35, boot 1 (`generated/boot-5625u-35`), printed `wsi clear ok llvmpipe (LLVM 21.1.8, 256 bits) 64x64 frames 100` and `window driver llvmpipe (LLVM 21.1.8, 256 bits)` for VulkanTeapot and vkcube. `check.sh` failed those RADV lines and passed the window actions, `eop 940`, and the four contract lines. The syslog has no `RADV view surface` line. After the RADV buffer allocations it has `vm fault pasid 32770 vmid 7 addr 0000000080000000`, `fence timeout` with `fault 00700c10` and `pte 0000000000000000`, then `gpu lost watchdog` with `seen 939`. That fault is the isolation stage. The window tests were typed after it, so they only found Lavapipe. `gpu_selftest false` does not stop this: login still starts `r5-gpu-selftest`, and that program still runs isolation.

`r5-gpu-selftest` now runs `r5-wsi-test`, `r5-wsi-window-test.sh VulkanTeapot` and `r5-wsi-window-test.sh vkcube` after the VulkanTeapot stages and before a stage that can fault. It writes `/boot/home/wsi.txt`, `win-teapot.txt` and `win-vkcube.txt`, and one syslog line, `r5 window tests`, before those three commands. The isolation and kill stages run only when `gpu_isolation_test true` is set, and then they run last. The line is absent on this stick, so they stay off. `boot2.sh` strips the line if it was present. `check.sh` fails `gpu lost before window tests` when a `gpu lost` line is above that marker. Its `cpu span ms` rule reads only the line that follows `radeon ms per frame` and a number.

An unknown `vkcube` option used `snprintf` with a null buffer to measure the usage text. On stick 34 that was a segment violation (`debug_server: Thread 836 entered the debugger: Segment violation`, team `/bin/vkcube --cc 300`). The usage text now goes into a fixed buffer, and the program prints it and exits 1.

`jam -q @r5-raw` from `cursor/m7-stick-36` `3a683299cc` finished at 23:57 Europe/Amsterdam on 10 Nov 2026, `jam_exit=0`, `mesa_exit=0`. `jam -q @r5-anyboot` from that same tree finished at 23:59, `anyboot_exit=0`. `r5-os.image` is 23:57:12. The anyboot contains `mesa_radv-25.3.6-2-x86_64.hpkg` (4120336 bytes) and does not contain `mesa_radv-25.3.6-1`. The home `radeon_hd` file was planted afterwards, so the written ISO is 00:00:45 on 11 Nov. The user confirmed the VirtualBox boot was in order. No guest file from that boot was read. The stick was written at 00:11 and the read-back hash matched `2cc4202061217895885096394118b28d07a4db9f03223da2cd13c7a03771df93`. The 5625U has not booted it. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - The image installs the RADV that offers a Vulkan window

Stick 34, boot 1 (`generated/boot-5625u-34`), ran `wsi clear ok` on llvmpipe. With `VK_LOADER_DRIVERS_SELECT='*radeon*'`, `r5-wsi-test` printed `wsi clear FAIL instance`. `vkcube` listed RADV and still drew with llvmpipe. The syslog has no `RADV view surface` line. The RADV package was still named `mesa_radv-25.3.6-1`, so the image could install the 9 Nov copy, which does not export `VK_RFIVE_view_surface`. The package is now `mesa_radv-25.3.6-2`, the same revision step Lavapipe took. `pack-radv.py` extracts the old package, replaces `libvulkan_radeon.so`, and writes the new name. The pin and the image check require that name and reject `mesa_radv-25.3.6-1`.

`r5-wsi-test` and `VulkanTeapot --window` pick a device that supports the surface in vkcube's order: discrete, integrated, virtual, then CPU. `r5-wsi-window-test.sh` prints `window driver <name>` before the window lines. Boot 1 of `check.sh` requires that line to contain RADV for VulkanTeapot and for vkcube.

The stick settings file is `distro/graphics/boot/radeon_hd`. It keeps the M6 lines `gfx9_vmids true`, `gfx9_vmid_per_file true` and `gfx9_pasid_map true`. Stick 34 omitted them. The isolation stage then refused `VA_MAP` and `vkCreateDevice` returned -2. `boot2.sh` writes those three lines again, then `gpu_present true` and `gpu_present_fail true`.

`jam -q @r5-raw` from `cursor/m7-stick-35` finished at 22:18 Europe/Amsterdam on 10 Nov 2026, `jam_exit=0`, 1193 targets, `mesa_exit=0`. The image's `system/packages` contains `mesa_radv-25.3.6-2-x86_64.hpkg` and does not contain `mesa_radv-25.3.6-1`. `libvulkan_radeon.so` from that package contains `VK_RFIVE_view_surface`, and the package version is `25.3.6-2`. VirtualBox, one fresh boot of that image, printed for VulkanTeapot and for vkcube: `window driver llvmpipe (LLVM 21.1.8, 256 bits)`, three `window resize ok`, two `window workspace ok`, `window minimise ok`, `window restore ok`, `window close ok`, `device lost no`. VirtualBox has no Radeon, so those lines do not prove the RADV window. The stick is not written. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - Vulkan windows can use the GPU

RADV presents a view surface by drawing into a device image and copying into a host-visible buffer. That is Mesa's buffer image (`wsi_configure_buffer_image`), which the existing CPU image parameters select because RADV does not set `wants_linear`. The M6 write-combining boot never passed, so the buffer is ordinary host-coherent memory. It is not a write-combined mapping, and there is no second mapping. The present waits for RADV's blit queue before it reads that buffer. Lavapipe still uses a CPU image.

`gpu_present true` in `~/config/settings/kernel/drivers/radeon_hd` lets RADV answer yes to a graphics queue. `gpu_present_fail true` forces no, for the fallback test. Both are off when the line is absent. The first time a process is told no, syslog gets one line: `RADV view surface: no, window through Lavapipe`. A swapchain opened on RADV anyway returns `VK_ERROR_INITIALIZATION_FAILED` and writes that same line once. Lavapipe's answer is unchanged.

`boot2.sh` and `check.sh` are installed with `mesa_radv` as `/boot/system/bin/boot2.sh` and `check.sh`. `boot2.sh` removes the settings file, writes it again with the previous lines plus `gpu_present true` and `gpu_present_fail true`, shows it, and reboots only when the answer is `y`. `check.sh` waits for the self-test and three captures, then prints PASS or FAIL. Boot 1 wants `wsi clear ok` with the RADV name. Boot 2 wants `llvmpipe` and the syslog line. Both want every window line ok, `device lost no`, `cpu span ms` under 2000, an end-of-pipe count of at least 100, and the contract lines `GFX9 ring contract verified`, `GFX9 scratch 0xdeadbeef`, `fence landed` and `k2 ok gart`.

Not booted. VirtualBox has no Radeon, so it cannot show this present path. The stick is not written. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - vkcube draws in an R5 window

`vkcube` from Vulkan-Tools 1.4.367 opens a `BWindow` and a `BView` and creates the surface with `vkCreateViewSurfaceRFIVE`, in the same place `cube.c` creates a Metal surface. The program still chooses the device itself. It is `bin/vkcube` in `vulkan_tools-1.4.367-1`. The signature is `application/x-vnd.R5OS-vkcube`. `r5-wsi-window-test.sh` takes the program as its argument. With no argument it still drives `VulkanTeapot --window`. The script in the `vulkanteapot` package is that file, with LF line endings.

`vulkan_r5.h` hides `vkCreateViewSurfaceRFIVE` when `VK_NO_PROTOTYPES` is set, so `cube.c` can load the command the way it loads the Metal command. The cross build is `scripts/build-vkcube.sh`. The stripped `vkcube` has no `/home/nickr`.

Not booted. The VirtualBox check is Lavapipe, on the image that also has the GPU window, and it has not been run. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - BeFS Windows GUI and standalone reader

`tools/r5-befs/r5_befs_gui.py` is a tkinter graphical interface for browsing and extracting files from BeFS disk images and removable USB drives on Windows. It displays a folder tree, file list with sizes, modification dates and BeOS MIME types (`BEOS:TYPE`), text file preview (first 64 KB), real-time name search filter, and recursive extraction with a progress bar and Windows illegal character sanitization (`:*?"<>|`, trailing dot/space).

`tools/r5-befs/r5_befs.py` remains the BeFS engine and CLI. It adds the `drives` command (listing removable drives only, strictly excluding disk 0 and the Windows system disk), recursive directory export (`export -r` / `export --recursive`), and explicit permission checks refusing access to `PhysicalDrive0`. Existing CLI commands (`ls`, `cat`, single-file `export`) produce identical output.

`tools/r5-befs/build-exe.ps1` builds a single standalone Windows executable `tools/r5-befs/r5-befs.exe` via PyInstaller (GPL-2.0-or-later with bootloader exception, documented in `docs/LICENSING.md`). Without arguments it launches the GUI; with arguments it executes CLI commands.

Tested on `r5-os-anyboot.iso`: `ls /`, `cat home/config/settings/first_login`, and single-file `export` verified identical before and after. `r5-befs.exe` tested for `ls`, `cat`, `drives`, and disk 0 rejection. Host tests verified recursive extraction of `home/` (66 files, 56 directories, 27,062 bytes, 1 renamed file, 0 failures), text preview of `system/settings/bashrc` (130 B, MIME `text/plain`), and directory listing of `system/var/log`. `\\.\PhysicalDrive0` access is forbidden and raises `PermissionError`. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - Interrupt counts reject a kernel address

`R5_GPU_IH_COUNTS` and `R5_GPU_RING_FILL` copied the caller buffer with `user_memcpy` and did not check `is_user_address_range`. A program could pass a kernel address. Both calls now use `gpu_copy_in` and `gpu_copy_out`, the same path as the other GPU calls. The structs are unchanged.

An empty visit of `ih_handler` still writes `IH_RB_RPTR`. When both reads find nothing and `sMsi` is false, the handler returns `B_UNHANDLED_INTERRUPT` so a shared legacy line can reach another device. An MSI empty visit stays handled.

Not yet proven. VirtualBox has no Radeon. `jam -q @r5-raw` from `cursor/gpu-frame-wait` finished at 20:16 Europe/Amsterdam on 10 Nov 2026, `jam_exit=0`, 1193 targets, `mesa_exit=0`. That image was not booted. The proof is still step 5, boot 1, on the Ryzen 5 5625U: `cpu span ms` for 100 frames under 2000, the end-of-pipe count at least 100, and the K2 lines. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - The interrupt handler rearms when the ring looks empty

An empty visit of `ih_handler` used to return before it wrote `IH_RB_RPTR`. With `RPTR_REARM` the interrupt unit then sends no further interrupt, and the retire thread wakes from its one-second poll. The handler now writes that register even when the first read shows nothing, then reads the write pointer once more. If the writeback word still matches the read pointer, it reads `IH_RB_WPTR` over MMIO. The user fence and the interrupt writeback are read through the carve-out (`r5_gfx9_vram_cpu`). Until `map_carveout` has run, those reads use the previous mapping. No second mapping of that page is added. The fence packet, the ring words, and the GPU addresses are unchanged. The one-second semaphore is unchanged.

The self-test prints `ih msi N early N eop N wake N` once, after the ring line and before `selftest done`. Those four numbers are interrupts delivered, empty visits, end-of-pipe entries, and retire wakes.

Not yet proven. VirtualBox has no Radeon, so this image only compiles the driver. The proof is step 5, boot 1, on the Ryzen 5 5625U: VulkanTeapot's `cpu span ms` for 100 frames under 2000, the end-of-pipe count at least 100, and the K2 lines. The later `fence timeout` and fault `00700c10` are a separate hang. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - VulkanTeapot can draw in a resizable window

`VulkanTeapot --window` opens an ordinary window and presents through `VK_RFIVE_view_surface`. The device is the one that reports surface support. A present that returns `VK_SUBOPTIMAL_KHR` or `VK_ERROR_OUT_OF_DATE_KHR` builds a new swapchain. `VK_ERROR_SURFACE_LOST_KHR` exits without a crash dialog. `--selftest` is still the offscreen compare and is unchanged. `r5-wsi-window-test.sh` is installed with the `vulkanteapot` package. It drives the window with `hey`: three resizes, workspace 2 and back, minimise and restore, then close. Each action prints `window <action> ok` or `window <action> FAIL`, and the last line is `device lost no` or `device lost yes`.

The view-surface code no longer keeps one process-wide device or one process-wide visible swapchain. The queue mask is stored per device. The view bitmap is read and written under the surface lock.

The first VirtualBox boot of the combined image reached `VulkanTeapot --window` and stopped in the debugger: `base == NULL || base->type == obj_type`, stack `run_window + 0xa9c` inside `vkCreateGraphicsPipelines`. `swap_create` read the render pass before the `Swap` was cleared, so the first pipeline was given stack garbage. The struct is cleared before that first call. The installed `r5-wsi-window-test.sh` also had CR line endings and bash rejected it (`$'\r': command not found`). The script in the package is LF. The VDI from `throwaway/m7-s3-and-ih` (`c025da16`) still has the broken package. The retest used the rebuilt `VulkanTeapot` and `r5-wsi-window-test.sh` copied from the host share onto `/boot/home`. VirtualBox, same disk, second boot. `TEAPOT=/boot/home/VulkanTeapot /boot/home/r5-wsi-window-test.sh` printed `window resize ok` three times, `window workspace ok` twice, `window minimise ok`, `window restore ok`, `window close ok`, and `device lost no`. RADV in a window, the Ryzen 5 5625U, and `vkcube` stay later steps. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - Lavapipe draws a Vulkan window

Lavapipe now exports `VK_RFIVE_view_surface` and presents a swapchain into an ordinary window. The surface, the swapchain and the present live in `distro/mesa/wsi/wsi_common_haiku.cpp` (MIT, copyright 2026 R5OS Contributors). Mesa is built against R5's `vk_icd.h`. The platform is on for Lavapipe only. Each swapchain image is a CPU image and one `BBitmap`. Present copies the rows, waits for the next refresh with the window unlocked, then locks the window, calls `SetViewBitmap` and `Invalidate`, and waits with `BWindow::Sync` before it unlocks. The image can be acquired again after that reply. FIFO is the only present mode. RADV is not linked to this file. The buffer-image path waits for step 5. Nothing was copied from haiku-amdgpu, haiku-rpi or summit. The test program is `r5-wsi-test` (GPL-3.0-or-later). The package is `mesa_lavapipe-25.3.6-2`. The RADV package stays `mesa_radv-25.3.6-1`.

The first present unlocked the window and then called `BView::Sync`. That stops in the debugger: `BView::Sync` requires the looper lock. `BWindow::Sync` takes the lock itself. The first image of this branch stopped there, in `r5-wsi-test`, before it could print a line. The image that was tested calls `BWindow::Sync` while the present thread still holds the lock, then unlocks.

`jam -q @r5-raw` from `cursor/m7-lavapipe-window` finished at 18:52 Europe/Amsterdam on 10 Nov 2026, `jam_exit=0`, 1160 targets, `mesa_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. No jam was running while the image was copied. VirtualBox, one fresh boot of that image. `vulkaninfo --summary | grep RFIVE` printed `VK_RFIVE_view_surface                  : extension revision 1` on the earlier boot of this branch, which already had the same extension. `r5-wsi-test` printed `wsi clear ok llvmpipe (LLVM 21.1.8, 256 bits) 64x64 frames 100`.

Support is true only when `wsi->sw` is set, which Lavapipe sets and RADV does not. RADV stays false until step 5 reads `gpu_present`. Acquire returns the image after the last one presented, and it skips the bitmap that is the view bitmap. Present asserts that its bitmap is not that view bitmap before it copies. The 18:52 image still acquired the lowest free image, so each present rewrote bitmap 0 while that bitmap was still on screen.

`jam -q @r5-raw` from the same branch finished at 19:09 Europe/Amsterdam on 10 Nov 2026, `jam_exit=0`, 1160 targets, `mesa_exit=0`, with `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. No jam was running while the image was copied. VirtualBox, one fresh boot. `r5-wsi-test` printed `wsi clear ok llvmpipe (LLVM 21.1.8, 256 bits) 64x64 frames 100`.

Not yet: RADV presenting into a window, the Ryzen 5 5625U, resize and workspace changes, and `vkcube`. The structure-type number was still a placeholder. Nothing is released with it. The Khronos request is posted as KhronosGroup/Vulkan-Docs#2851 (author ID `RFIVE`, extension 732) and is not merged. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - Vulkan lists the view surface extension

The image used HaikuPorts' Vulkan loader. That package has no place for a view surface, and a patch on it would disappear the next time the package is bumped. R5 now builds loader 1.4.367 itself (`distro/vulkan/build-loader.sh`), still pinned to that tag. The HaikuPorts portability fixes stay, so the loader can find an ICD on Haiku. The new patch follows Metal in that tag: a platform value, an ICD surface, a trampoline, a terminator, and the generated dispatch entries. `copy_surface_create_info` is not edited. The public header is `vulkan_r5.h` (MIT). R5's copy of `vk_icd.h` appends `VK_ICD_WSI_PLATFORM_VIEW_RFIVE` and `VkIcdSurfaceViewRFIVE`. Both numbers were placeholders (one of them the structure type). Nothing is released with them. The loader does not add `VK_RFIVE_view_surface` to the instance extensions it reports. It passes on what a driver reports. The package is `vulkan_loader-1.4.367-2`, vendor R5OS. The HaikuPorts 1.4.367-1 package is no longer in the image repository.

The design's generated-file table cited line 1694 as the ICD fill. In v1.4.367 that line fills `VkLayerInstanceDispatchTable`. The driver's function is filled at line 268. `docs/VULKAN-WSI.md` says so. The same section now says the GPU's interrupt unit (IH) sends the next interrupt.

`vulkaninfo` without `--summary` logs `VK_KHR_swapchain` not supported while it asks for device-group present capabilities. Lavapipe is built with `-Dplatforms=haiku`, which does not define a WSI platform, so `LVP_USE_WSI_PLATFORM` is off and the driver does not list that extension. The HaikuPorts loader 1.4.367 uses the same check and returns `VK_ERROR_EXTENSION_NOT_PRESENT`. That log is not new. `vulkaninfo --summary` does not take that path.

VirtualBox, one fresh boot, image built from branch `cursor/m7-view-surface`. No jam was running while the image was copied. `vulkaninfo --summary` ran to the end. The device line is `deviceName         = llvmpipe (LLVM 21.1.8, 256 bits)`. The last line is `driverUUID         = 6c6c766d-7069-7065-5555-494400000000`. The instance extensions do not include `VK_RFIVE_view_surface`.

Not yet: the Mesa surface, a window, and a Khronos number. `vulkaninfo` prints `VK_RFIVE_view_surface : extension revision 1` when Mesa reports the name, which is step 2. The request text is drafted and not posted. The placeholder must not ship in a release.

## 2026-11-10 - The repository moved to r5-operating-system/r5os

The GitHub account was renamed from `r5-operating-system` to `r5-operating-system`, so the project no longer carries a personal name. GitHub forwards the old links. Links in AGENTS.md, README.md, the roadmap and docs, the website pages, `generate-prs-page.py` and `sync-github-issues.py` now use the new name. Older CHANGELOG entries keep the old links as history. New commits use the account's no-reply address.

## 2026-11-10 - M6: the 5625U draws the same picture on Radeon as on Lavapipe

GPU milestone M6 passed on stick 33 (`r5-os-anyboot-m6.iso`, from `main` after #4164), boot 1, settings with `gfx9_wc_gtt false`. Logs: `generated/boot-5625u-33`.

- **Pictures:** VulkanTeapot, the cube, the SAM teapot, and teapots A and B started 143 microseconds apart each printed `compared driverID 3 AMD Radeon Graphics (RADV RENOIR) and driverID 13 llvmpipe (LLVM 21.1.8, 256 bits)` and `pixels ok max 2 share 0.0% limit 1%`.
- **Time:** RADV 0.18–0.31 ms per frame on the GPU, Lavapipe 0.81–1.27 ms.
- **Ring:** `ring waits 0 max 256 of 1024`. The 1024-dword ring never waited, so the larger ring is not needed for this workload.
- **Contract and passport:** the syslog has `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`, `k2 ok gart`, and `passport counter_freq 100000` without `passport mismatch`. `counters back` after the isolation stage.

Not yet, and not part of M6:
- **A RADV frame takes about 1 s of wall time.** For 100 frames the GPU span is about 98 s and the CPU span about 99 s, while the GPU works 0.3 ms per frame. Something waits about a second per submit. This must be found before M7 shows RADV in a window.
- **The GPU was lost afterwards,** in the older R1c, selftest and ib stages (`gpu lost watchdog ... fault 00700c10`), the same gap as M5: no reset yet.
- **Boot 2** (`gfx9_wc_gtt true`) did not run. Write-combining stays off by default.
- **Shutdown** still needs a long press (compared with Linux on paper only).
## 2026-11-10 - First 5625U boot of the M6 stick

The stick written at 14:47 Europe/Amsterdam was read back at 15:12. One self-test file, no `r5-gpu-selftest.old.txt`. The settings file is still boot 1, last line `gfx9_wc_gtt false`. Haiku rotated the log: `system/var/log/syslog.1` is 524432 bytes and has the one boot banner, and `syslog` is the last 8966 bytes. `check.sh` reads only `syslog`, so it printed FAIL for lines that are in `syslog.1`. Logs are `generated/boot-5625u-33/`.

`syslog.1` has `GFX9 ring contract verified`, `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`, `k0 ok fence`, `k1 ok msi irq 61`, `k2 ok gart`, `k2 dma pattern 262144 cafe 0 other 0`, and `k2_ib wb deadbeef seq 3 seen 3`. There is no `passport mismatch`. The lines are `passport discovery missing`, `passport atom missing`, and `passport counter_freq 100000 atom 0`.

The self-test file did finish. Nine blocks, each `compared driverID 3 AMD Radeon Graphics (RADV RENOIR) and driverID 13 llvmpipe`, `pixels ok max 2 share 0.0% limit 1%`, and a GPU span below the CPU span. The first teapot: `radeon ms per frame 0.305`, `gpu span ms 97977.856 cpu span ms 99202.012`, `lavapipe ms per frame 0.929`. Teapots A and B started at `t 840961965` and `t 840962108`. `counters back` is present. The file ends `ring waits 0 max 256 of 1024` and `selftest done`.

After that, the syslog has `fence timeout` on `va 0000000080001000`, fault `00700c10` at `addr 0000000000080000`, then `gpu lost watchdog` with the same fault. `p1 r1c-gtt timeout 624 ms`. The self-test then says `stage selftest` and `stage ib` were `skipped, gpu lost`. The kernel line `ring waits 0 max 256 of 1024` matches the file. `bo domain 2 requested 00000004 used 00000000 snooped 1` is boot 1 dropping write combining, which is what `gfx9_wc_gtt false` is for. The log ends by freeing the interrupt vectors. Boot 2 was not run.

## 2026-11-10 - The graphics check keeps the previous start

Login still starts `r5-gpu-selftest` after Sign in. After the first teapot it runs `VulkanTeapot --cube --selftest`. Before isolation it starts two `VulkanTeapot --selftest` processes together, and writes each as its own block (`VulkanTeapot A`, then `VulkanTeapot B`). Without a render node the same three runs still happen, so Lavapipe is covered. Before the new file is opened, an existing `~/config/cache/r5-gpu-selftest.txt` is renamed to `r5-gpu-selftest.old.txt`. `scripts/read-stick-logs.py` copies `home/config/cache/r5-gpu-selftest.txt` and the `.old` file. A submit that has to wait for ring room is counted, and the highest used dword count is kept. The self-test prints `ring waits N max M of 1024` once, and the kernel prints the same line once. The ring stays 1024 dwords. Its words and its wrap are unchanged. `passport discovery missing` is not required. `passport discovery se … sh … cu …` is also acceptable. Pass remains no `passport mismatch`, and `passport counter_freq 100000 atom …`. The last line of the self-test file is `selftest done`.

`python3 scripts/check-pm4.py` on `8c05a39c42` printed `ok pm4 57 streams, 89 opcodes, text check (R5_GPU_VA_EXEC is a text search, not a page-table check)`. The host program printed `ok gpu api 1.0 walk`. `jam -q @r5-anyboot` finished at 14:01 Europe/Amsterdam on 10 Nov 2026, `jam_exit=0`, 8465 targets, `mesa_exit=0`. The image is `r5-os-anyboot.iso`, 2156724224 bytes.

VirtualBox booted that whole image. The first start's file ended with `lavapipe ms per frame 5.222`, `gpu span ms 719.450 cpu span ms 720.797`, `radeon ms per frame none`, `pixels ok lavapipe only`, `pixels ok max 2 share 0.0% limit 1%`, `ring waits 0 max 0 of 1024` and `selftest done`. After a restart of the same disk, that file was `r5-gpu-selftest.old.txt` and the new file ended with `lavapipe ms per frame 5.490`, `gpu span ms 1167.175 cpu span ms 1179.757`, and the same pixel, ring and done lines. A later start, only to list the stage names, ran the check again, so the disk now keeps that later file and the 5.490 file as `.old`. The 5.222 file is the screenshot from before that extra start. Both files that were read back contain `scene cube`, `stage VulkanTeapot A`, `stage VulkanTeapot B`, four `pixels ok lavapipe only` lines, `compared driverID 13 llvmpipe` and a GPU span below the CPU span. On the later file, A starts at `t 26118150` and B at `t 26118188`. `scripts/read-stick-logs.py --image` on the booted disk copied both cache files and the syslog into `generated/boot-5625u-98`. The fresh anyboot, before any start, does not contain those files. The 5625U was not used. There is no What's new section and `distro/BUILD` stays the same.

The stick is not written. The replacement plan is a comment on pull request #4163. The image is `main` after this change, built with `jam -q @r5-anyboot`. Before `scripts/write-stick.py r5-os-anyboot.iso`, the boot 1 settings file has to be at `home/config/settings/kernel/drivers/radeon_hd` in that image, the same way stick 32 carried it, with `gfx9_wc_gtt false` added. Boot 2 changes that one line to `gfx9_wc_gtt true` in Terminal, then reboots. The ring stays 1024. `gfx9_workload` and `gfx9_compute` stay off. If boot 2 fails, M6 still passes on boot 1 and `gfx9_wc_gtt` stays off. The physical-map flush has not run with SMAP on. A blinking Caps Lock at shutdown is the usual stop, because shutdown does not call the driver. Logs come back with `scripts/read-stick-logs.py --boot 33`.

## 2026-11-10 - VirtualBox ran both frame checks on Lavapipe

`jam -q @r5-raw` from `cursor/gpu-m6-workload` `bdad93130f` finished at 13:07 Europe/Amsterdam on 10 Nov 2026, `jam_exit=0`, 6254 targets, `mesa_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. Two earlier jams of this tree stopped: the first because `r5_vram_pool.h` was not in the apply list, the second because `r5_gpu_core.cpp` did not include `r5_wait.h`. A third jam stopped because `r5_selftest_ib.h` was not copied. The header copy is now on `cursor/gpu-m6-tools` and the wait include on `cursor/gpu-m6-core`, so each pull request builds on its own in merge order.

VirtualBox booted that image once, bridged, and reached the desktop. `VulkanTeapot --selftest` printed `scene teapot`, `compared driverID 13 llvmpipe` twice, `frames 100`, `lavapipe ms per frame 3.504`, `gpu span ms 550.942 cpu span ms 555.129`, `radeon ms per frame none`, `pixel delta max 0`, `pixels ok lavapipe only` and `pixels ok max 2 share 0.0% limit 1%`. `VulkanTeapot --cube --selftest` printed `scene cube`, the same driver pair, `frames 100`, `lavapipe ms per frame 3.420`, `gpu span ms 55.034 cpu span ms 456.030`, `radeon ms per frame none`, `pixel delta max 0`, `pixels ok lavapipe only` and `pixels ok max 2 share 0.0% limit 1%`. The guest was shut down afterwards. This is Lavapipe against Lavapipe. The 5625U was not used, and there is no RADV number. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-10 - The frame compare states its tolerance and its time

A pixel may differ by 2 in a channel. At most 1% of the pixels may be over that. The line is `pixels ok max 2 share 0.3% limit 1%`. Lavapipe compared with itself also prints `pixels ok lavapipe only`. `radeon ms per frame` and `lavapipe ms per frame` are each printed once. `gpu span ms` is the first top-of-pipe timestamp to the last bottom-of-pipe timestamp over the 100 frames, beside the CPU time of that same loop. A GPU span larger than the CPU span means the timestamp frequency is wrong. The timestamps are masked with the queue's `timestampValidBits`. The pool is reset with `vkCmdResetQueryPool` in the first command buffer. `docs/GPU-M6.md` records that Haiku `system_shutdown()` does not call the driver, so `r5_gfx9_kernel_stop()` does not run on shutdown or reboot. No stop code was added. The package `vulkanteapot-1.0.0-1-x86_64.hpkg` was rebuilt from `distro/apps/vulkanteapot/VulkanTeapot.cpp` and `r5_pixels.c` with the Haiku cross compiler and stripped. It contains no `/home/nickr`.

Host, 10 Nov 2026, Europe/Amsterdam: `g++ -std=c++17 scripts/test-r5-pixels.cpp` printed `ok pixels`. `python3 scripts/check-pm4.py` printed `ok pm4 57 streams, 89 opcodes, text check (R5_GPU_VA_EXEC is a text search, not a page-table check)`.

## 2026-11-10 - The page-type flush uses the physical map

`vm_set_area_page_memory_type()` looks up each page and runs `clflush` on that page in the kernel physical map. It does not flush the area's own address, so a user clone is not a user pointer under SMAP. The line size is CPUID leaf 1, EBX bits 15:8, times 8. Linux tag v6.12 was read for the two passport facts: `soc15.c` `soc15_get_xclk()` lines 326-330 return 10000 for MP1 12.0.0 and 12.0.1, and `amdgpu_kms.c` line 863 stores that times 10. `amdgpu_discovery_set_ip_blocks()` (line 2425) has no `CHIP_RENOIR` case. `generated/gpu-m4/HARDCODE.md` row 5 names the same clock lines. Not booted. QEMU with SMAP was not run.

## 2026-11-10 - Write-combined graphics memory stays a page type

With PAT, only a write-combined RAM range is left out of the MTRRs. Other types keep the previous overlap rule. `vm_set_area_page_memory_type()` takes the address-space write lock, changes the page tables, then runs `clflush` on that area. It does not run `wbinvd`, and `vm_set_area_memory_type()` no longer flushes on the way in. Without PAT the page-type call returns `B_NOT_SUPPORTED`. The program's clone of a write-combined buffer gets that type after `vm_clone_area()`, which only copies the type for device areas. The physical map stays write-back. That alias is the known limit of `gfx9_wc_gtt` in `docs/KERNEL.md`. The library no longer reads the settings file. It asks for write-combining when the caller did, and the kernel reply is the flags that were used.

Renoir's `gpu_counter_freq` is 100000 kHz, from Linux `soc15_get_xclk()` (MP1 12.0 returns 10000) times 10. The ATOM reference clock is printed once as `passport counter_freq … atom …`. The row is the device table's `RADEON_RENOIR` entry, which already includes `164c`. `passport discovery missing` is the expected Renoir line, because Linux does not read a discovery binary for that chip. The mismatch and missing lines are printed once per boot. The eight contexts, the 32 KiB constant engine, and the memory-type map name the Linux functions they come from. `generated/gpu-m4/HARDCODE.md` is not in this tree, so its row 5 was not edited. Not booted.

## 2026-11-10 - The core includes the wait header

`r5_gpu_core.cpp` includes `r5_wait.h`. The wait moved into the core on this branch, and the include was left behind, so a jam of this branch stopped because `r5_wait_step` was not declared. The include was first added on `cursor/gpu-m6-workload` and moved here so that each pull request builds on its own, in merge order.

## 2026-11-10 - The VRAM header is copied into the build

`scripts/apply-radeon.py` copies `headers/private/r5gpu/r5_vram_pool.h`. The first jam of this stack stopped because that header was not in the Haiku tree.

## 2026-11-10 - The PSP page is the allocation, not a size

The visible-VRAM bump no longer treats every 4 MiB request as the trusted-memory claim. `SETUP_TMR` sets a flag on that call. The hole is the range that call returns, and only that call may land in it. The constant `0xc00000` stays the offset stick 32 recorded. It is not installed before the call. A host replay of that boot's allocation order (ring `0x7e9000`, fence `0x7ea000`, the default page `0x7eb000`, PSP ring `0x868000`, command page `0x869000`, `SETUP_TMR` `0xc00000`) matches `generated/boot-5625u-32/syslog`. The host program printed `ok gpu api 1.0 walk` on 10 Nov 2026, Europe/Amsterdam, from a checkout that includes `generated/`. Three comments that the split had dropped are back on the functions they describe.

## 2026-11-10 - The indirect-buffer headers are copied into the build

`scripts/apply-radeon.py` copies `r5_selftest_ib.h` and `r5_isolation_ib.h`. This branch adds those headers, so the copy belongs here: without it a jam of this branch stops because the self-test cannot include its header. The copy was first made on `cursor/gpu-m6-workload` and moved here so that each pull request builds on its own, in merge order.

## 2026-11-10 - The command-list check follows the function, not the line

A packet site is now the file, the function, and the order of packet lines in that function. Adding a comment above a packet no longer makes the checker say the packet was not emitted. The three words that already ran are back as they were: the stage `DMA_DATA` control is `0x60200000`, and the two chained indirect buffers in stage P are `6` and `0x68` without bit 23. Linux `soc15d.h` does not name destination select 2. The checker allows that one word and rejects any other select 2. Whether select 2 should be 3 waits for its own boot. Bit 23 stays allowed on an indirect buffer and is no longer required when the VMID field is 0, because the chained buffers ran without it and no cited line requires it there. The ring contents are unchanged.

Host test, 10 Nov 2026, Europe/Amsterdam: `python3 scripts/check-pm4.py` printed `ok pm4 57 streams, 89 opcodes, text check (R5_GPU_VA_EXEC is a text search, not a page-table check)`.

## 2026-11-10 - The VRAM pool stays out of the reserved ranges

The visible-VRAM bump skips three holes. The PSP trusted-memory region stays the 4 MiB page at window offset `0xc00000`. A request of exactly that size and alignment may take it, which is the existing `SETUP_TMR` claim, so that command still names the same page. Every other request, including one that would have started inside it, continues at `0x1000000`. Discovery is the top 74 KiB of real VRAM (Linux `DISCOVERY_TMR_OFFSET` 64 KiB plus `DISCOVERY_TMR_SIZE` 10 KiB). On Raven `CONFIG_MEMSIZE` is unused, so that hole is recorded only when the register was read and it is larger than the BAR. The 5625U window is the 256 MiB BAR and does not contain the discovery region at the top of the larger carveout. `vram_usagebyfirmware` is the AtomBIOS master-data index 11 (format 2): `start_address_in_kb` and `used_by_firmware_in_kb`. The ring order, the registers and the PSP command bytes are unchanged.

Host, 10 Nov 2026: the same check, compiled with `g++ -std=c++17 -Wall -Wextra -Werror`, printed `ok vram holes`. It walks 2000 pages from `0x7e9000` on a 256 MiB pool, refuses a 4 MiB allocation that would cover the PSP page, accepts the 4 MiB claim at `0xc00000`, skips a firmware range parsed from a built AtomBIOS image, and refuses a page in the discovery hole of a 32 MiB card. `scripts/test-r5-gpu.cpp` carries that check. The rest of that program still stops because `generated/gpu-m4/HARDCODE.md` is not in this tree. Not booted.

## 2026-11-10 - The GPU bookkeeping lives in the core

`gpu_free`, the end-of-pipe retire, the wait, the fault retire, buffer mapping, and the empty read and write hooks moved from `r5_gpu.cpp` into `r5_gpu_core.cpp`. The backend table no longer has `bo_map`. `fault_take` and `map_vram` were added at the end. The comments that the split had dropped are back on the functions they describe, including the lock rule above `gpu_ibs_mapped` and the render-node paragraph. `docs/LICENSING.md` lists the three MIT files in `r5gpu/`. The ring contract is unchanged.

## 2026-11-10 - The command-list check names every builder

`scripts/check-pm4.py` now fails a stream that uses a type-2 dword, a `DMA_DATA` destination select of 2, or an opcode it does not know. `LOAD_*` packets are checked as an address plus a count, because stage P does load context registers, and they are not register-set packets. `SET_SH_REG_INDEX` is checked. An indirect buffer whose VMID field is 0 must set the valid bit. The executable-flag check says in its output that it is a text search, not a page-table walk.

The isolation command list and the self-test indirect buffer are headers that the program and the checker both include. The kernel ring stays a copy. The checker compares its constants with `gfx9_start.cpp`. The diagnostic `DMA_DATA` control word is `0x60300000` (destination select 3, L2). Linux `soc15d.h` does not define select 2. The same word in the stage P copy was updated, and the two stage P indirect buffers with VMID 0 now set the valid bit. The ring contents are unchanged.

`scripts/read-stick-logs.py` reads the General UDisk and copies the self-test, syslog, session log and radeon_hd settings into `generated/boot-5625u-<n>/`. It does not write the stick. The reader was checked against the raw image on 10 Nov 2026: the volume root lists `home` and `system`, and `system/settings/bashrc` reads back. No stick was plugged in, so it did not copy a boot log.

Host test, 10 Nov 2026, Europe/Amsterdam: `python3 scripts/check-pm4.py` printed `ok pm4 57 streams, 89 opcodes, text check (R5_GPU_VA_EXEC is a text search, not a page-table check)`.

## 2026-11-10 - The picture compare uses two chosen devices

`--selftest` no longer compares the first frame with the last frame of one device. It renders the same frame once on the device whose Vulkan driver id is `VK_DRIVER_ID_MESA_RADV` (3) and once on `VK_DRIVER_ID_MESA_LLVMPIPE` (13), then compares those two pictures. When only one of those ids is present, that device is selected for both renders. The line is `compared driverID <n> <name> and driverID <n> <name>`. A machine with neither id fails instead of picking some other device. The 100-frame median is still printed, as `gpu ms per frame` for RADV and `lavapipe ms per frame` for Lavapipe. `distro/BUILD` is unchanged.

`jam -q @r5-raw` finished with `jam_exit=0` and `mesa_exit=0`, 8393 targets, at 11:10 Europe/Amsterdam on 10 Nov 2026. The artwork check in `apply-overlay.sh` still fails on this Windows checkout because of CRLF; that one line was skipped for the apply and the script in the tree was not changed.

VirtualBox, new VDI, bridged. Terminal ran both self-tests. No panic was on screen. The guest was then shut down.

Teapot: `compared driverID 13 llvmpipe (LLVM 21.1.8, 256 bits) and driverID 13 llvmpipe (LLVM 21.1.8, 256 bits)`, 100 frames, `lavapipe ms per frame 2.302`, `gpu ms per frame none`, `pixel delta max 0`, `pixels ok`. Samples `(24,24)` and `(192,80)` `262e38ff`, `(192,192)` `853b16ff`, `(192,134)` `a64a1cff`, `(90,192)` `873c17ff`, `(280,192)` `692e11ff`.

Cube: the same compared line, 100 frames, `lavapipe ms per frame 2.187`, `gpu ms per frame none`, `pixel delta max 0`, `pixels ok`. Samples `(24,24)`, `(192,80)`, `(90,192)` and `(280,192)` `262e38ff`, `(192,192)` and `(192,134)` `5a280fff`.

The 5625U was not used. RADV was not in the guest, so both sides of the compare are Lavapipe. The RADV side of the same selection has not run.

## 2026-11-10 - A cube is drawn and compared

`vkcube` from Vulkan-Tools 1.4.367 draws into a window system this image does not have. It has no offscreen path. The cube is VulkanTeapot `--cube`: a unit cube through the same shader and the same view as the teapot. `--selftest` draws 100 frames, prints the median time as `gpu ms per frame`, and compares the first frame with the last. A pixel fails when any channel differs by more than 2. The line is `pixels ok` or `pixels MISMATCH n%`. When the device is a CPU device the same number is also printed as `lavapipe ms per frame`. If timestamps are missing the line is `gpu ms per frame none`. On a machine with only Lavapipe the two frames are both Lavapipe. When a GPU device is also present, the program still picks that device and compares two frames of it. It does not draw the second device. The stored six-pixel reference is no longer the pass test. The six sample pixels are still printed.

The host check `g++ -std=c++17 scripts/test-r5-pixels.cpp` printed `ok pixels` on 10 Nov 2026. Equal frames pass. A channel delta of 2 passes. One pixel of four that differs by 3 fails at 25 percent. The package `vulkanteapot-1.0.0-1-x86_64.hpkg` was rebuilt with the Haiku cross compiler and stripped. It contains no `/home/nickr`. `distro/BUILD` is unchanged. The GFX9 ring stays 1024 dwords. The stop order is unchanged.

Shutdown against Linux v6.18 is written in `docs/GPU-M6.md` and is not code. `amdgpu_device_fini_hw` disables every interrupt, then each block's `hw_fini`. For GC 9.3 that halts the command processor and the MEC, stops the RLC, and the GMC and PSP blocks disable all 16 VM contexts and release the TMR and the PSP ring. `r5_gfx9_kernel_stop` already halts ME, PFP, CE and the MEC, clears the interrupt registers, and unmaps the carveout. It does not stop the RLC, it does not zero every VM context, and it does not send the PSP a destroy-TMR command. Those steps stay out until a 5625U boot.

`jam -q @r5-raw` finished with `jam_exit=0` and `mesa_exit=0`, 8393 targets, at about 10:36 Europe/Amsterdam on 10 Nov 2026. The artwork check in `apply-overlay.sh` still fails on this Windows checkout because of CRLF; that one line was skipped for the apply and the script in the tree was not changed.

VirtualBox, new VDI, bridged. Try R5, then Sign in as `user` with an empty password, reached the desktop. Terminal ran both self-tests. The Deskbar listed Tracker and Terminal. The guest clock read 9:54 AM, about an hour behind this machine. No panic was on screen. The guest was then shut down (`poweroff`).

Teapot, device `llvmpipe (LLVM 21.1.8, 256 bits)`, device type 4, 100 frames: `gpu ms per frame 2.307`, `lavapipe ms per frame 2.307`, `pixel delta max 0`, `pixels ok`. Samples `(24,24)` and `(192,80)` `262e38ff`, `(192,192)` `853b16ff`, `(192,134)` `a64a1cff`, `(90,192)` `873c17ff`, `(280,192)` `692e11ff`.

Cube, same device, 100 frames: `gpu ms per frame 2.213`, `lavapipe ms per frame 2.213`, `pixel delta max 0`, `pixels ok`. Samples `(24,24)`, `(192,80)`, `(90,192)` and `(280,192)` `262e38ff`, `(192,192)` and `(192,134)` `5a280fff`.

The 5625U was not used. RADV was not started. That boot compared the first frame with the last frame of Lavapipe. The next section is the two-device compare.

## 2026-11-10 - The graphics card reports its own clocks

The AMD device block no longer writes the Mesa record for device `15e7`. `r5_passport.cpp` keeps one GC 9.3 row for PCI `15e7`, `1636`, `1638`, and `164c`. That row is the cross-check. When the carveout is mapped, 10 KiB at the end of that window minus 64 KiB is the discovery binary (Linux v6.12 `DISCOVERY_TMR_SIZE` and `DISCOVERY_TMR_OFFSET`, signature `0x28211407`). A checksum failure, or no carveout, logs `passport discovery missing` and keeps the row. A field that disagrees logs `passport mismatch` and the discovery value is the one reported. An unknown PCI id logs `passport no row` and does not invent one.

Engine and memory clocks come from ATOM `firmwareinfo` (boot value times 10, min equal to max). `gpu_counter_freq` is `smu_info` `core_refclk_10khz` times 10. The memory type and width come from `integratedsysteminfo`. A missing table leaves the field 0. Firmware versions were already the ucode header values and still are. The GFX9 ring, the stop order, the page-table base, the PTE flags, the invalidate word, and the ring-index formula are unchanged. `distro/BUILD` is unchanged.

`vm_set_area_page_memory_type()` changes the page-table memory type and does not program an MTRR. `vm_set_area_memory_type()` writes the caches back with `wbinvd` before that page-table update when PAT is on. A range inside the boot RAM MTRR is not a second MTRR while PAT is on. Device memory outside that RAM still gets an MTRR. Other architectures keep an empty flush.

A GTT buffer is write-combined only when the radeon_hd setting `gfx9_wc_gtt` is true and the buffer asked for it. The setting is off, so the page stays cached and snooped, as before. The library does not pass the flag unless that setting is on. The kernel drops the flag when the setting is off.

`jam -q radeon_hd` linked the driver and the kernel, `driver_exit=0`. `jam -q @r5-raw` then finished with `jam_exit=0` and `mesa_exit=0`, 8431 targets, at about 10:01 Europe/Amsterdam on 10 Nov 2026. The artwork check in `apply-overlay.sh` still fails on this Windows checkout because of CRLF; that one line was skipped for the apply and the script in the tree was not changed. `scripts/check-pm4.py` was not part of this round. The host GPU test still stops on the pre-existing `gfx9_inv_range` mark and was not re-run.

VirtualBox, same image, new VDI, bridged. The first start stayed on a blue screen with a small window at the top (`VideoMode` 1024x768). After a reboot the desktop was up. Tracker showed `/boot/system`, Terminal was open, and Settings was open on its home page. The Deskbar listed Tracker, Terminal, and Settings. The guest clock read 9:06 AM, about an hour behind this machine. No panic was on screen. The guest was then shut down. Not a GPU test. Lavapipe was not started. The 5625U was not used. The syslog line `using PAT for memory type configuration` was not captured.

## 2026-11-10 - The GPU core is split from the AMD backend

The bookkeeping in the radeon_hd GPU driver (clients, buffers, sync objects, jobs, the per-file page table, copies, and the watchdog) moved into `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/`: `r5_gpu_core.cpp`, `r5_gpu_backend.h`, and `r5_gpu_internal.h`. Those three files are MIT, the exception in `docs/GPU-ARCHITECTURE.md`. `r5_gpu.cpp` stays the AMD backend. It fills `r5_gpu_backend_ops` and still calls `r5_gfx9_*`. A null operation returns `B_NOT_SUPPORTED`; the radeon_hd table fills every operation the core uses. Ioctls, log strings, refusal reasons, and limits are unchanged. The GFX9 ring contract is unchanged. `distro/BUILD` is unchanged.

`r5-gpu-isolation` `print_fault()` prints `vm fault addr` only when a syslog line contains both `vm fault` and the address. When none was found it prints `vm fault not in syslog` and the same `%016llx` address. The isolation program was not run. The interrupt status read and the GPU reset did not land.

The move needed four compile fixes that do not change the calls. The AMD file includes `r5_wait.h` again. The last indirect-buffer list is shared with the core, because stage P still records it. The core includes `Drivers.h` for the device hooks, and `gpu_prt_release_tree()` is declared before it is used.

Host, 10 Nov 2026: `wsl python3 scripts/check-pm4.py` printed `ok pm4 48 streams, 89 opcodes`. `g++ -std=c++17` of `scripts/test-r5-gpu.cpp` was run on LF copies of this tree. It stops on `get_driver_boolean_parameter(settings, "gfx9_inv_range",` in `gfx9_k12.cpp`. That file is not part of this change. The file continues with one tab and `true, true);`. The test looks for three tabs. The same text is on current main.

`jam -q @r5-raw` finished with `jam_exit=0` and `mesa_exit=0`, 8179 targets updated. The image was packaged at 01:49 Europe/Amsterdam on 10 Nov 2026. The artwork check in `apply-overlay.sh` still fails on this Windows checkout because of CRLF; that one line was skipped for the apply and the script was put back. `radeon_hd` and `r5-gpu-isolation` both linked.

VirtualBox, same image, new VDI, bridged. The welcome window came up, Try R5 reached Sign in, and Sign in as `user` with an empty password reached the desktop: Tracker, Deskbar, and the home icons. No panic was on screen. Not a GPU test. Lavapipe was not started. The isolation program was not run. The 5625U was not used.

## 2026-11-10 - Command lists are checked before a test boot

`scripts/check-pm4.py` reads Mesa 25.3.6 `src/amd/common/sid.h` and checks the hand-written command lists: the kernel clear-state ring (914 dwords), the isolation copy, the self-test indirect buffer, stage P, the user frame, the VM switch, and the compute indirect buffer. A `COPY_DATA` that says "register" and then carries a GPU address is rejected. That is the failure from stick 31. The isolation command list must still be mapped executable. That is the failure from stick 30. Three opcodes that this Mesa header no longer names (`PREAMBLE_CNTL`, `SWITCH_BUFFER`, `FRAME_CONTROL`) are accepted from Mesa 22.3 and from Linux `gfx_v9_0.c`, and the script says so.

The leftovers from stick 32 are written in `docs/GPU-M6.md` and are not code yet. The fault status `00900c10` was the register dump (`fault %08lx`), not a `vm fault` line. Linux v6.12 `gmc_v9_0_process_interrupt` (line 545) reads `VM_L2_PROTECTION_FAULT_STATUS` and clears bit 0 of the fault control (lines 661–676). R5's handler does neither, and it queues a fault only for client `0x12` or `0x1b` with source 0. `print_fault()` then prints `vm fault addr` even when that line is absent. A guilty job still marks the GPU lost and does not reset it. A mode-2 reset through the PSP, then the same ring start, is described there and is not part of M6. The ring contract is unchanged.

Host test, 10 Nov 2026: `python3 scripts/check-pm4.py` printed `ok pm4 48 streams, 89 opcodes`.

`jam -q @r5-raw` finished at 00:35 Europe/Amsterdam on 10 Nov 2026, `jam_exit=0`, 8417 targets, `mesa_exit=0`. The artwork check in `apply-overlay.sh` still fails on this Windows checkout because three artwork files are CRLF; the rest of the apply was run and the script was put back.

VirtualBox, same image, new VDI, bridged. The welcome window came up, Try R5 reached Sign in, and Sign in reached the desktop: Tracker, Deskbar, and the home icons. No panic was on screen. Not a GPU test. Lavapipe was not started. The 5625U was not used.

## 2026-11-10 - app_server names a program it refuses

On the first boot of a fresh VirtualBox disk, the desktop hung after Sign in. The syslog showed `Application for user 0 does not support the current server protocol (0)` twenty times right after the VirtualBox share was mounted, and once to three times on later boots that worked. The line did not say which program it was; the start order points at VBoxTray, not proven. The line now adds the sender's team id and command line. No other change.

Tested: `jam -q app_server` built. Not booted; the next VirtualBox first boot shows the name.

## 2026-11-09 - The boot disk no longer shows the ladybug under the R5 mark

The boot volume still asked for `R_BootVolumeIcon`, the nightly drive with the ladybug, and the R5 mark only covered part of it; the ladybug showed around the mark. The well-known boot disk in `IconCache.cpp` now uses `kR5DriveIcon`, the same drive without the ladybug that other disks already use, and falls back to the resource only when the vector fails. The mark in `Pose.cpp` is a square from (4, 36) to (26, 58) in the 64-unit icon, on the front of the drive, in place of the stretched 14×16 rectangle at (10, 40). The Get Info header has the drive without a mark, as before only the pose draws it. `distro/BUILD` stays 10052.

Tested: jam `jam_exit=0` on 10 Nov 2026, from an LF export of this branch. One QEMU boot (TCG, GTK); the user looked at the desktop after Sign in and confirmed the boot disk shows the drive without the ladybug and the larger mark. No screenshot was taken in this session. Not tested: VirtualBox, hardware, Get Info.

Found while applying, not fixed here: on a Windows checkout with CRLF, `generate-r5-artwork.py --check` fails on `r5-symbol.svg` and `r5_disk_badge.h`; the script asks for `Manrope-Bold.ttf` while the repository has `manrope-bold.ttf`, which Linux does not find; `apply-radeon.py` expects the CRLF hash of the clear-state headers while git gives LF.

## 2026-11-09 - Display page review: layout, Revert, and the 12-second return

Review of the Display page against `generated/settings-display/BRIEF.md` and the mockup.

- The Arrangement card was built with `BLayoutBuilder::Group<>(view)`, which replaced its vertical layout with a horizontal one. The title and hint sat in the middle at the left and the screens at the right. The card is now a `BCard` in `B_CARD_DOCUMENT` style, filled through the layout that BCard makes. The explicit minimum and maximum heights, which contradicted each other, are gone. The title and hint sit on the white card, not on grey.
- `BScreenArrangement` now matches the interface in the brief: `BView` plus `BInvoker` instead of `BControl`, `status_t SetScreens()`, `bool ScreenAt(index, tile*)`, `ModificationMessage()` and `GetPreferredSize()`. A dragged screen follows the mouse. The modification message goes to the invoker target instead of always to the window. A screen with `enabled` false is drawn dimmed. `docs/LIBR5.md` lists the struct and the calls.
- `display_screen_recommended()` takes the screen id, as in the brief. `BScreen` has no native mode, so it is still the largest mode.
- The workspace grid is one dark plate with the cells on it. The other workspaces are `B_DESKTOP_COLOR` tinted `B_LIGHTEN_2_TINT`. The grid and the fields are u·12 apart, and the fields u·6. Columns and Rows are label and field items in one grid, so the two fields have the same width. Before, each spinner sized its field from what its label left over.
- The two boxes were 0 px apart: the spacing went to the outer layout instead of the row. They are u·10 apart now. A box is filled only inside its border, from the top border line. Before, the fill was the box's view colour, which made a light strip above the line beside the title and a grey band under it. The box title is drawn with window grey above the line and the fill below.
- Settings window: the list column had u·10 above Search, the page column u·12 above the bottom row. The list ended 2 px below the page. Both are u·12 now, as in the mockup. Nothing moved in order or size otherwise.
- The Information tiles and the Display boxes share `r5_settings_tile_fill()`. The user chose to keep the measured value (231 on the 216 window grey).
- Fixed, also on main before this page: after Undo or the 12-second return the screen came back, but the menus kept showing the trial mode, because Apply stored the trial as the active choice. Apply now keeps the choice from before.
- Fixed, also on main before this page: Revert never became active on Display. The page never called `NotifyChanged()`, so the window never asked `IsModified()`. It now calls it after a change, after Keep or the return, and after Revert.
- Width numbers that were not in the brief (u·72 for Apply, u·140 for the menus) are gone.

Tested: jam `jam_exit=0` several times. QEMU boots (TCG, guest `screendump` through the monitor) on 9 Nov 2026. The final side-by-side picture of Display next to the mockup shows one centered screen, the boxes u·10 apart, and the list and the boxes ending on the same line (y 649). Workspaces: Columns 2 to 3 changed the grid and the line to 6 at once. A click on the lower right cell switched to that workspace. Apply with 1280×1024 showed "Do you wish to keep these settings?". Without a choice the previous 1280×800 returned after 12 seconds, and with the fix the menus showed 1280×800 / 75 Hz again. Apply 1024×768, Keep, then Revert returned 1280×800 and the 2 by 2 grid, and Revert went grey again. The Information tiles measured 231, the same as the boxes. Not tested: the lock closed (the administrator `user` cannot close the lock, so a standard account is needed), dark mode with font size 18, dragging (needs a second screen), and real hardware.

## 2026-11-09 - Display shows the screen and the workspaces

The Display page is an arrangement of the screen, then a screen box and a workspaces box. One screen is centered and is not dragged. Scale, Rotation, Main screen, Identify, and Mirror or Extend are left out until a second screen exists. The name is the monitor vendor and model from `GetMonitorInfo()`, or Screen when that is empty. QEMU reports Screen. The boxes use the same light fill as the Information tiles. `BScreenArrangement` in `libr5ui` draws each screen with `r5_screen_draw()`. The mode list, the match, and `SetMode` moved into `DisplayScreens` unchanged. Apply still tries the mode and asks to keep it. After 12 seconds without a choice the previous picture returns. Columns and rows still change immediately. A cell calls `activate_workspace()`. What's new is build 10053.

Tested: jam `jam_exit=0`. One QEMU boot (TCG, GTK, guest `screendump`) on 9 Nov 2026, Europe/Amsterdam. Display was open at about 1030 by 610, with no scrollbar. The guest picture next to `generated/settings-display/display.png` shows one centered screen, the name from the monitor (`RHT QEMU Monitor`), the two boxes, and a 2 by 2 workspace grid. Scale, Rotation, Main screen, Identify, and Mirror or Extend are not on the page. Colors is shown because this QEMU screen offers more than one depth. The user changed the resolution and the refresh rate, and the keep question came up. Columns went from 2 to 3 and rows from 2 to 3 at once (the line said 6, then 9), and both were put back to 2. Not in this boot: waiting the full 12 seconds without a choice, Revert, the lock closed, a click on a workspace cell, and a dark theme at font size 18. Not a hardware test. The booted picture still has the shorter arrangement hint; the page now uses "Drag the screens to match your desk. Click one to change it."

## 2026-11-09 - Information shows the computer on one page

The Information page is a device card, six tiles, and a footer, in place of the two boxes. Copy details copies every line. Rename writes the hostname with `sethostname()`, the same file Network already uses (`B_SYSTEM_SETTINGS_DIRECTORY/network/hostname`). The link stays grey while the lock is closed. The model line is omitted: a program cannot read the SMBIOS vendor and product yet, and the kernel is unchanged. Graphics says the desktop is drawn by the processor. Memory in use and the running time refresh every two seconds while the page is shown. What's new is build 10052.

Tested: jam `jam_exit=0`. One QEMU boot (TCG, GTK, guest `screendump`) on 9 Nov 2026, Europe/Amsterdam. Information was open at the window's opened size. The guest picture next to `generated/settings-info/information.png` shows the device card, six tiles in two rows, the usage bars, and the footer, with no scrollbar. The name is the hostname (`r5os`). There is no model line. Graphics says the desktop is drawn by the processor. The values are what this QEMU reports (2 GB memory, a 2 GB boot volume, VESA, 1280 × 800). Not yet: Copy details pasted into StyledEdit, Rename with the lock open and closed, the bars moving, and a dark theme at font size 18. Not a hardware test.

Review after that boot:
- **The tiles were too dark.** `BCard`'s panel fill darkens the panel grey with `B_DARKEN_1_TINT`, which on Haiku's grey came out near `#b8b8b8` instead of the mockup's `#e4e4e4`. The tile now draws its own fill, a mix of the panel and the document background (amount 100), with the same border and radius as `BCard`. `BCard` itself is unchanged, because About R5 uses it too. The usage track is the tile fill with a little document text mixed in, so it stays visible in dark mode.
- **Copy details did nothing.** The button had no target, so its message went to the window, which does not know it. The page now targets the button at itself. The clipboard text no longer carries a trailing NUL.
- **Rename… and What's new in this build** are underlined, as in the mockup.

Tested: the Settings target compiles (`jam -q Settings`), and the image was rebuilt with the Mesa packages. One QEMU boot (TCG, GTK) on 9 Nov 2026: the user's screenshot shows the lighter tiles, the underlined links, and a renamed computer (Envilicious). Not shown in that boot: Copy details pasted into StyledEdit, and dark mode.

## 2026-11-09 - Settings: the wave shows in the pebble, and rows and cards light up under the pointer

- **The pebble showed as a plain disc** in the Settings heading, the Home row and the Deskbar. Its wave is a second ring in the same shape. Haiku fills a shape with the non-zero rule, so the wave is only open when that ring turns the other way. The SVG's wave already turned the other way, and `generate-r5-artwork.py` reversed it once more. That mistake came with the gradient fix earlier the same day. The generator now reverses the wave only when both rings turn the same way. The two `r5-symbol.hvif` files, the About R5 icon, `Settings.rdef` and `r5_pebble.inc` were rewritten from it, the last two with `join-settings-icon.py`.
- **A stale strip at the right of the list** after opening. The list scroll bar hides at start, the list gets wider, and only the new strip was redrawn. `BSidebar` now redraws in full when its width changes.
- **Hover:** a list row under the pointer gets a light tint of the selection blue. A card under the pointer turns light blue with a blue border, as in the mockup. Before, it turned light grey.
- **Recently changed** now starts at the top of its cell, level with the card title next to it.
- **Search** shows a magnifier and the word Search inside the field. The magnifier was drawn under the text view before, so it never showed. The hint and typed text sit on one baseline that centres the capitals in the field: Manrope has much room above its capitals, so centring on ascent plus descent put the word about 4 px low. A click on the hint or the magnifier puts the cursor in the field.
- **Revert and Defaults** take the width of their label instead of stretching.

Tested: jam `jam_exit=0` (the 16 translator header errors are not from this change). One QEMU boot (TCG), Home opened: the wave shows in the heading, the Home row and the Deskbar; no strip at the right of the list; Search, Recently changed and the buttons as described. The user checked the hover on rows and cards, and in a second boot the Search text centred in the field. Not tested on hardware.

## 2026-11-09 - Settings uses a folding list and cards

The Settings window keeps every page, the lock, Revert, Defaults, and search. The list now starts with Home, then the five categories. Only the category of the open page is unfolded. Home and a category are cards. A page is still that page's own view. Recently changed keeps the last three pages that saved, newest first, in `~/config/settings/r5-settings/settings-window`. The application icon is the R5 wave pebble plus the preferences wrench, built by `scripts/join-settings-icon.py`. What's new is build 10051.

Tested: jam of this tree finished with `jam_exit=0`. One QEMU boot (TCG, GTK window, guest `screendump`) on 9 Nov 2026, Europe/Amsterdam. Home at the opened size, about 1030 wide, shows the five category cards and Recently changed in three rows, no scrollbar, a white circle behind the Home pebble, and the tip while every category is folded. System, opened from the list, hides the tip, lists Information first, and shows that category's cards. The heading icon on Home is still a smooth disc: the white wave is not visible. Search has no magnifier. No line shows under Home. The side-by-side picture is `side-by-side.png` next to `docs/design/settings-mockup/home.png`. Not a LAN test.

## 2026-11-09 - the About R5 icon shows the blue of the wave pebble again

The vector icon of About R5 (and the `r5-symbol.hvif` files) showed the wave pebble almost entirely in gold, with no blue. `generate-r5-artwork.py` wrote the gradient matrix the wrong way round. It mapped the icon onto the gradient, while HVIF stores the gradient-to-icon matrix and `IconRenderer` inverts it when it draws. Most of the gradient therefore fell outside the icon. The matrix now maps the gradient's -64..64 axis onto the SVG diagonal, from (12%, 12%) to (88%, 88%). Only the six matrix values in the HVIF changed. The shapes and stops are the same. Tested: the new HVIF from `AboutSystem.rdef` was converted to SVG and rendered on the desk, and it shows blue at the top left through to gold at the bottom right, like `r5-symbol.svg`. Not tested: Not jammed, and not seen in Deskbar or Tracker. `--check` of the generator already differs on main for the PNGs (font and Pillow output), so only the HVIF and the About resource were regenerated, not the other artwork.
### A Windows share mounts by address

Tested on 9 Nov 2026 in VirtualBox with a bridged adapter. A Windows share was mounted by IP address, with a user name and a password. A Windows name does not work yet; only an IP address does. Without a user name, Windows 11 refuses the anonymous login and R5 reports "Invalid Argument". That case comes later. There is no What's new section and `distro/BUILD` stays the same.

## 2026-11-09 - the USB image reached the desktop in VirtualBox

The image was built (`jam_exit=0`, `mesa_exit=0`) and the VirtualBox machine started with the xHCI controller and the bridged Wi-Fi adapter, at 17:04 Europe/Amsterdam. The desktop, with the Deskbar and the Tracker icon, was on the screen at 17:07. The machine was left running. A USB stick was not passed through, so the earlier "third try" transaction errors were not measured again. The descriptor-length checks that were already in the tree do not explain a SuperSpeed endpoint whose packet size is 0.

## 2026-11-09 - the firmware reset of a built-in USB device stays on the first PCI segment

That reset looks the device up by its bus number in the firmware tables. A controller on another segment has a different bus number than the firmware uses, so the lookup could hit the wrong device. The reset now runs only for a controller on segment 0, and a firmware root bridge that says it is on another segment is skipped.

## 2026-11-09 - a USB controller that starts after the boot volume is mounted no longer hangs the boot

A controller that starts after the boot volume is mounted was explored while the device manager lock was held. Taking a port back from a companion can unpublish a disk that is already there, and that unpublish waits for a lock the disk thread holds while it waits for the device manager. The boot stops. After the volume is mounted, that first look is left to the explore thread. Before the mount, it still happens immediately, so a boot device on USB is still found. From RenkuOS cdd493103a956a90295deb22ace647ab9df1f019 by David Beckman.

## 2026-11-09 - a slow USB device handed to a companion is seen at once

When a high-speed controller finds a low-speed or full-speed device, it gives the port to the companion controller. That companion had often already been looked at in the same pass, so the device waited a full second. Some devices disconnect again inside that second. The companion is looked at again straight away. From RenkuOS 42ea6ba8c967dd79c4c3196fbf02f7304d9aba2d by David Beckman.

## 2026-11-09 - a USB port that keeps failing setup is left alone on 64-bit too

The retry cap, the power cycle and the cooldown were compiled in only on 32-bit x86. This image is 64-bit, so a device that stayed connected and failed to set up was still reset on every pass. The same cap now applies here. From RenkuOS 9abfa5e06e0c9f381f1c1e532e6d82003c3a1858 by David Beckman.

## 2026-11-09 - unplugging a given-up USB port lets the next device in

A port that had been ignored for the rest of the boot was skipped before its status was read, so unplugging it and plugging in another device did nothing until a restart. The status is read anyway. With nothing connected, the ignore and the counters are cleared. A port that is still occupied stays ignored. The address-0 descriptor read from the previous change is gone: it was an extra control transfer on every device, and nothing here needed it. From RenkuOS 14576fdf3c5bc1e59739126b7e5539ab5bba8a45 by rainygirl.

## 2026-11-09 - a USB port that keeps failing setup is left alone

A port that failed to set up was reset on every look, for the whole boot. After two failed setups it is powered off and on, at most twice, and only when that hub switches power per port. After that it is ignored until a new connection arrives, and after three of those it stays ignored for the rest of the boot. Unplugging it starts the count over. On 32-bit x86 the device is also asked for its descriptor before it is given an address; that answer is only written to the log. From RenkuOS 64d38d0286e6ae25d125bc6124bde04ba6e71e3f by rainygirl. The hub descriptor is not stored; the power-switching bits are kept beside the port count. This image is 64-bit, so the new behaviour is not compiled in yet.

## 2026-11-09 - the USB image started in VirtualBox

The image was built (`jam_exit=0`, `mesa_exit=0`) and the VirtualBox machine started with the xHCI controller and the bridged Wi-Fi adapter, at 16:30 Europe/Amsterdam. The guest was not watched through to the desktop. A USB stick was not plugged in, so whether the mouse and keyboard keep working after that was not seen.

## 2026-11-09 - a built-in USB device that will not take an address is reset

After a warm restart a built-in device can stop answering. If a device on the root hub fails to set up, the controller now asks the firmware to reset that port, at most three times. On x86 that reset is the ACPI reset line of the port. From air/OS fa1ebc8a74050bba0c373d95f6307b8b46784e67.

## 2026-11-09 - unplugging a USB audio device no longer floods the log

Every failed packet was written to the log. Unplugging a device that sends many packets stalled the machine on the serial port. The same error is now written at most once every tenth of a second, with a count of the lines that were skipped. The message itself is unchanged. From air/OS c707b89ff80be4fdfa780637da5cf1d38167a46f by David Beckman.

## 2026-11-09 - unplugging a USB audio device no longer panics on a wait that finished

The wait for a USB object to go idle gave up after two milliseconds, and it also panicked when the object became idle on the last try, because the counter was not decremented on that try. It now waits half a second, and it panics only when the object is still busy. From air/OS df92a69cdb633ebf70dcdd08d68ca8bed9f6a37c by David Beckman. The two-second budget in the original note was not taken.

## 2026-11-09 - unplugging a USB network adapter no longer stops the system

Removing a device waited for each pipe to go idle, but a driver could still be inside a control request that lasts several seconds. The default pipe is now closed and its requests cancelled first. A USB Ethernet adapter only clears a halt after a stall, and not after the adapter has already been removed. From air/OS e04ebcb285d3c54d8d7db73a34423c8bcb7173bd.

## 2026-11-09 - a bad USB event no longer walks off the device list

A transfer event with a slot number past the end of the list was logged and then used as an index. The driver now returns after that log. From air/OS 11775b1e9079ac101886941651d4ef1cb458efc4, taken from RenkuOS a9bba0ca79 by Mas Ahmad Muhammad. The Bay Trail part of that RenkuOS commit was not taken.

## 2026-11-09 - a device behind a full-speed hub is found

The path stored for a device behind a full-speed hub used the port of the transaction translator, which is the hub's own upstream port. The controller then rejected the address, and nothing behind that hub appeared. The path now uses the port the hub is setting up, and each hub's port on the hub above it. From air/OS 39515d87e198923306f404d02b7f05a2586aeb64. The guest test in that commit was not taken.

## 2026-11-09 - a warm reset actually resets the SuperSpeed port

The warm-reset bit was the wrong one, so the reset never happened. It is now bit 31 of the port register. After the reset the device has lost its address, and the hub enumerates it again. A warm-reset change that the controller will not clear is reported once, not on every pass. From air/OS 2ae6e2c26b60f6840fb7f9bbf5368f8cdccc1f8a.

## 2026-11-09 - a stuck SuperSpeed port is reset

A SuperSpeed link that has gone inactive, or into compliance mode, does not come back by itself. The hub now requests a warm reset, up to three times and two seconds apart, until the link has left that state. From air/OS 01e2036af28ef692585487434a6b247d9d332922.

## 2026-11-09 - a stalled keyboard or mouse keeps working

A stall halts the pipe in the controller. The driver of a keyboard, mouse, or network adapter clears the halt in the device and sends the next transfer, but the controller still had the pipe halted, so that transfer never ran. The driver now resets a stalled bulk or interrupt pipe before it reports the error. An unplug, which fails many transfers at once, is left to the transfer's own timeout so the controller is not flooded with commands. Isochronous audio still uses its own reset. From air/OS bdad03ac62bdf47da071448828b463fc887ebff8. The idea is from RenkuOS 5b6210a165 by David Beckman.

## 2026-11-09 - a stalled control request no longer blocks the next one

A device that refuses a request stalls its control pipe, and the controller leaves that pipe halted. The next request then waited until it timed out. The driver now resets that pipe before it reports the failure, and continues with anything already queued. From air/OS 846abe02798c06eac1cba01c7a43b5eb293d9400.

## 2026-11-09 - xHCI clears a finished transfer on the VIA VL805

A VIA VL805 reads a few slots past the transfer it was told to run. A finished transfer left its old entry in the ring, and the controller could run it again. Each endpoint ring now has four empty slots after it, a transfer buffer has the same empty slots, and the driver clears the ring entry when the transfer finishes. The firmware version is written to the log. From haiku-pi c65ac5a2e6a6383be3e6630ded05b1a29d506166.
### Files on a shared folder get a type from the name

A missing attribute came back as out of memory, so the file type was lost. This is air/OS `6b3fed7c57ba230d356ada64e394ca02e3d4310b`. The smbfs add-on already answers the type from the name. There is no What's new section and `distro/BUILD` stays the same.

### A shared file that was deleted while open is let go

Closing it failed once it had no name, so the server kept the deleted file. This is air/OS `5b3aae72a780e69adb4ae4e010a986e696711fb7`. The smbfs add-on already uses the open handle for that. There is no What's new section and `distro/BUILD` stays the same.

### Saving into a shared folder no longer leaves it locked

A folder lock that had to be waited for was kept, so the share stopped answering. This is air/OS `08a75db478698cd9c1e35649b30bf57f08e6d4d8`. There is no What's new section and `distro/BUILD` stays the same.

### A second shared folder of the same kind can be mounted

A FUSE file system had one server, so the next share of that kind could not be mounted. The name can now carry the share, as in "smbfs:music", and a mount that gives up early reports the reason. This is air/OS `00e1291e8095e94362e211d2b8dfaed38127a2cd`. The smbfs add-on already asked for that name. There is no What's new section and `distro/BUILD` stays the same.

### Network shares are on the VirtualBox image

smbfs.hpkg and userland_fs.hpkg were both in the first-boot package list. Tracker and Deskbar started on that image and again after a restart. There is no panic. The empty IDE ports log the usual missing-device lines. A Windows share was not mounted. The guest syslog is generated/vbox-x86-64-b/.

### Deleting a folder does not stall a disk sync

BFS kept a reference to a file until its I/O finished, then dropped that reference on the I/O notifier thread. If the file had been removed, that drop deleted the inode there and could wait for the journal while the thread that held the journal waited for the notifier. The last reference is now handed to the vnode undertaker, which deletes the inode on its own thread. The shell build of BFS still uses its own put. This is haiku-pi star row 57, commit 44cc183c0c. The combined VirtualBox image of 9 Nov 2026, with these changes and the network-share packages, reached the desktop. Tracker and Deskbar started. There is no panic. The empty IDE ports log the usual missing-device lines. A Windows share was not mounted. The guest syslog is generated/vbox-x86-64-b/. There is no What's new section and `distro/BUILD` stays the same.

### Unplugging a USB disk does not stall its transfer

Tearing a USB disk down deleted each LUN's I/O scheduler while holding the device lock. The scheduler thread runs the disk transfer, which takes that same lock, so the two threads could wait for each other. The schedulers are now deleted after the device is marked removed and before the lock is taken. A transfer that is still queued for a removed disk finishes at once with "device not ready" instead of waiting out each command. This is haiku-pi star row 54, commit d3cc8e3fd1. The combined VirtualBox image of 9 Nov 2026, with these changes and the network-share packages, reached the desktop. Tracker and Deskbar started. There is no panic. The empty IDE ports log the usual missing-device lines. A Windows share was not mounted. The guest syslog is generated/vbox-x86-64-b/. There is no What's new section and `distro/BUILD` stays the same.

### A volume that cannot be mounted does not stop the system

When a BFS mount failed after the journal had been created, the journal was left in place. If the block allocator had opened a transaction to repair the bitmap, deleting the block cache then panicked. A failed mount now waits for the block allocator, then deletes the root node and the journal, and returns the error. This is haiku-pi star row 50, commit 9799738757. The combined VirtualBox image of 9 Nov 2026, with these changes and the network-share packages, reached the desktop. Tracker and Deskbar started. There is no panic. The empty IDE ports log the usual missing-device lines. A Windows share was not mounted. The guest syslog is generated/vbox-x86-64-b/. There is no What's new section and `distro/BUILD` stays the same.

### A profiler timer is stopped when the program stops

Profiling left a timer armed on a CPU after the profiled thread was gone. The next use of that timer could hang the CPU, or the timer could fire for an idle thread and crash. A thread is now passed through the debugger code on the way out while it still has a profiling timer, the timer is cancelled before it is armed again, and it is cancelled when a profiled thread exits. A timer that is not the running thread's is ignored. This is haiku-pi star row 23, commit 5180e96119. The combined VirtualBox image of 9 Nov 2026, with these changes and the network-share packages, reached the desktop. Tracker and Deskbar started. There is no panic. The empty IDE ports log the usual missing-device lines. A Windows share was not mounted. The guest syslog is generated/vbox-x86-64-b/. There is no What's new section and `distro/BUILD` stays the same.

### A shared file stays shared after its protection changes

Changing the protection of a mapped file inserted a copy-on-write cache whenever that cache had consumers, including a file cache. A shared mapping then stopped sharing with the file, and with mappings made later. A file cache is no longer made copy-on-write on that path. The creation flags already kept by `vm_set_area_protection` are unchanged. This is haiku-pi star row 21, commit 894c4abe7f. The combined VirtualBox image of 9 Nov 2026, with these changes and the network-share packages, reached the desktop. Tracker and Deskbar started. There is no panic. The empty IDE ports log the usual missing-device lines. A Windows share was not mounted. The guest syslog is generated/vbox-x86-64-b/. There is no What's new section and `distro/BUILD` stays the same.

### A large fragmented file no longer overflows the kernel stack

An I/O request walked the rest of a fragmented file by calling its iteration callback again from the completion of the previous piece. Synchronous I/O finishes before that callback returns, so each round of file vectors added another kernel stack frame. A large fragmented file could run off the end of the stack. A completion that arrives while the callback is still running is now only recorded. The caller's loop continues with the next round. Asynchronous completions are unchanged. This is haiku-pi star row 19, commit 90fa3bc401. The combined VirtualBox image of 9 Nov 2026, with these changes and the network-share packages, reached the desktop. Tracker and Deskbar started. There is no panic. The empty IDE ports log the usual missing-device lines. A Windows share was not mounted. The guest syslog is generated/vbox-x86-64-b/. There is no What's new section and `distro/BUILD` stays the same.

### The page writer saves the last modified pages when its wait ends

The per-device page writer waited up to three seconds for a full batch. A timeout went straight back to waiting, so the last modified pages of a device, fewer than 256 pages, stayed in memory until a sync. A power cut lost them. The wait still happens, and the under-quota condition is unchanged. After the wait, including a timeout, the writer continues and writes whatever modified pages there are. An empty queue is still skipped just below that. This is haiku-pi star row 18, commit 1539d29eee. The combined VirtualBox image of 9 Nov 2026, with these changes and the network-share packages, reached the desktop. Tracker and Deskbar started. There is no panic. The empty IDE ports log the usual missing-device lines. A Windows share was not mounted. The guest syslog is generated/vbox-x86-64-b/. There is no What's new section and `distro/BUILD` stays the same.

### PCI devices on another firmware segment can be seen

The PCI bus manager on x86_64 treated every bus number as segment 0 and skipped every other segment in the firmware's memory-mapped configuration table. Segment 0 is unchanged: its bus numbers and its configuration window stay as they were. Each other segment is a further host controller. It does not claim the legacy configuration port, and it does not fall back to that port. A bus number segment 0 already uses stays on segment 0. The part A VirtualBox image reached the desktop on 9 Nov 2026. The guest syslog of that image was not kept. Another firmware segment was not exercised. There is no What's new section and `distro/BUILD` stays the same.

### A per-thread value in a startup library can be loaded

The runtime loader rejected the x86_64 initial-exec TLS relocations, so a library built that way did not load. Those relocations are now accepted. The value stored is not the symbol's offset in the ELF TLS block by itself: the thread pointer is the start of the slot array, and the ELF block is not there. The startup images' TLS template bytes are placed at one fixed offset from the thread pointer on every thread, and the relocation stores that offset plus the symbol offset and the addend. A 32-bit relocation is written as 32 bits. The host check is `scripts/test-tpoff-offset.cpp`. The part A VirtualBox image reached the desktop on 9 Nov 2026. The guest syslog of that image was not kept. The library load was not run in the guest. There is no What's new section and `distro/BUILD` stays the same.

### Each program has its own GPU memory

`gfx9_vmid_per_file` stays off. M5 stops here. The three sticks are the record. There is no What's new section and `distro/BUILD` stays the same.

Stick 30 reached the desktop. Six teapot self-tests were fine. Isolation failed. Fault status `0x00800880` is VMID 8 and an execute permission fault at `0x80002000`, the owner's own command list, which was not executable. Contexts 1–15 had been rewritten to `0x00555407`, so none of them raised a fault interrupt.

Stick 31 reached the desktop. The command lists are executable, and the log has `vmid fault irq cntl 007ffe07`. There is no fault at `0x80002000`. The owner then stayed inside the copy. The control word was register to register. The counters did not return: the reading was taken before isolation, and only once, while the kill loop still held its buffers. The GPU was then lost.

Stick 32 reached the desktop. The copy is memory to memory. The owner's page stayed unchanged. Fault status `00900c10` is VMID 9 at byte address `0x80000000`, the other program's page. The read/write bit in that word is 0. After the kill, the log says `counters back`. Still open: the driver does not write a `vm fault` line. The test program always prints `vm fault addr`, and that line is not the driver's. The GPU is lost after the guilty job. A reset was not run. The hang policy leaves the GPU off until the next boot. Not run on this stick: two teapots at the same time, and a standard account with the render switch off.

### The kill's buffers are counted after they are released

`gfx9_vmid_per_file` stays off. Stick 31 read the counters before the isolation stage, and once more the moment the kill stage returned. The kill loop still held its buffers then, so the difference included that stage. The reading is now taken just before the kill. For two seconds after the kill returns, the same reading is repeated every 100 ms until the counts match. `counters back` is that match. `counters difference` is the last reading when they still differ. The host test checks that order in the source. Stick 32 printed `counters back`. There is no What's new section and `distro/BUILD` stays the same.

### The isolation copy reads and writes memory

`gfx9_vmid_per_file` stays off. Stick 31 reached the desktop. The permission fault at `0x80002000` was gone, and the log has `vmid fault irq cntl 007ffe07`. The owner's submit then stayed inside `COPY_DATA` (`me hdr c0044000`). The control word was `(1 << 16) | (1 << 20)`: `SRC_SEL` 0 and `DST_SEL` 0, register to register. It is now memory to memory, Mesa 25.3.6 `src/amd/common/sid.h` lines 129-144: `COPY_DATA_SRC_SEL(1) | COPY_DATA_DST_SEL(5) | COPY_DATA_COUNT_SEL | COPY_DATA_WR_CONFIRM`. `WRITE_DATA` is unchanged. The host test checks that control word in the source. Stick 32 ran this copy. The owner's page stayed unchanged, and the client's access faulted at `0x80000000`. There is no What's new section and `distro/BUILD` stays the same.

### Every graphics context can report a bad memory access

`gfx9_vmid_per_file` stays off. Programming contexts 1–15 wrote only the default fault bits, `0x00555407`, including over VMID 1, which setup had given `0x007ffe07`. No context raised a fault after that. When `gfx9_irq` is on, the interrupt bits are ORed afterwards, the same step as Linux v6.12 `gmc_v9_0_vm_fault_interrupt_state()` (lines 473–479 and 513–529). All fifteen contexts are then `0x007ffe07`. Context 0 is unchanged. The host test checks that list of fifteen. Sticks 31 and 32 logged `vmid fault irq cntl 007ffe07`. There is no What's new section and `distro/BUILD` stays the same.

### The isolation command list can be executed

`gfx9_vmid_per_file` stays off. Stick 30 stopped in the owner's own command list at `0x80002000`. Fault status `0x00800880` is VMID 8 and a permission fault; the address register `0x80002` is that page. The list was mapped readable and writable, and the command processor fetches it. Both command lists (`0x80002000` and `0x80001000`) are now readable, writable and executable. The data page stays readable and writable. The host test checks the two maps in the source. Stick 31 no longer faulted at `0x80002000`. There is no What's new section and `distro/BUILD` stays the same.

### GET_INFO reads the live counters under the GPU lock

`gfx9_vmid_per_file` stays off. The lost bit, the guilty file and the buffer bytes are sampled while the lock is held. The copy back to the caller stays outside the lock. The host test checks that order. It was not booted. There is no What's new section and `distro/BUILD` stays the same.

### A lost GPU releases parked buffers and their file trees

`gfx9_vmid_per_file` stays off. After `gpu lost`, the retire treats every fence as passed. Parked buffers are released, and the last reference drops the file tree, its pages and its VMID. The host test holds a tree for a parked buffer, drops it as lost, and the counters are back at zero. It was not booted. There is no What's new section and `distro/BUILD` stays the same.

### Page-table pages count against the file's VRAM

`gfx9_vmid_per_file` stays off. A file with its own tree refuses a VRAM buffer with `B_NO_MEMORY` when that file's buffers plus its page-table pages do not fit in the framebuffer. A map that cannot take a table page logs `page table pool full` and returns `B_NO_MEMORY`. The host test fills one file's budget and leaves the other file inside its budget. It was not booted. There is no What's new section and `distro/BUILD` stays the same.

### A VA replace maps the request it already copied

`gfx9_vmid_per_file` stays off. `gpu_va_replace` copies the user request once. The follow-up map reads that kernel copy, so a second user read cannot change the range while `sReplacing` skips the PRT check. The host test checks that the replace function calls `gpu_va_map_copied` and does not call `gpu_va_map` with the user buffer. It was not booted. There is no What's new section and `distro/BUILD` stays the same.

### A submit checks the indirect buffer again after the lock returns

`gfx9_vmid_per_file` stays off. The sync wait and the ring-room wait drop the GPU lock. `gpu_submit` checks `gpu_ibs_mapped` again after each of those waits, before the cache flush. An unmap in that window refuses the submit. The host test maps a page, unmaps it, and the check returns false. It was not booted. There is no What's new section and `distro/BUILD` stays the same.

### The VM flush stays 26 dwords when the PASID settings are off

`gfx9_vmid_per_file` stays off. `r5_cs_vm_switch` is the 26-dword flush again, with no PASID argument. `IH_VMID_n_LUT` is `r5_cs_pasid_map` after `PFP_SYNC_ME`, and only when `gfx9_pasid_map` or `gfx9_vmid_per_file` is on. With both off, a user job writes no LUT packet. The host test checks the 26 dwords and that the map follows them. It was not booted. There is no What's new section and `distro/BUILD` stays the same.

### The isolation test reads and writes a foreign address

`gfx9_vmid_per_file` stays off. `r5-gpu-isolation` maps one page in the first process, fills it with `0x5a`, and sends only the GPU address to a second process. That process submits COPY_DATA and then WRITE_DATA to the address. The owner's page is unchanged, and the program prints `vm fault` with that address. The self-test runs this before the kill stage. The host test checks those steps in the source. It was not run on hardware. There is no What's new section and `distro/BUILD` stays the same.

### Buffers, page tables and VMIDs are counted

`gfx9_vmid_per_file` stays off. `R5_GPU_GET_COUNTERS` is a new call at the end of the opcode list. It reports buffer objects, page-table pages and VMIDs for the open file and for the whole device, and the file trees and the pages those trees hold. The kill stage prints `counters back` when the counts match the reading from before the kill, and the difference when they do not. The host test checks that match, including a tree-page change. There is no What's new section and `distro/BUILD` stays the same.

### Only the hung file is guilty

`gfx9_vmid_per_file` stays off. After the watchdog, every open file sees the lost device. `R5_GPU_CAP_GUILTY` is set only on the file whose job was the oldest still in the ring, or whose PASID faulted. QUERY_STATE2 reports an innocent reset to the other files. The host test checks that lost without guilty is not a guilty query, and that both bits together are. There is no What's new section and `distro/BUILD` stays the same.

### A page fault is queued for the file's PASID

`gfx9_vmid_per_file` stays off. A VM flush with a non-zero PASID writes `IH_VMID_n_LUT` before the page-table base, so that packet is 31 dwords. A zero PASID stays the 26-dword flush. The interrupt handler, for a VMC or UTCL2 fault, only queues the PASID, the VMID and the address. The retire thread, which already holds the lock, marks that file and logs an unknown PASID without marking another file. The host test checks the 31-dword packet and that order. The ring order and the K2 fence are unchanged. There is no What's new section and `distro/BUILD` stays the same.

### User VRAM is cleared before the next owner sees it

`gfx9_vmid_per_file` stays off. A fresh VRAM bump is zeroed before it is published. A span that a previous owner freed is zeroed through the kernel address stored with it, whether or not the caller set `R5_GPU_BO_VRAM_CLEARED` (bit 3, the Linux `AMDGPU_GEM_CREATE_VRAM_CLEARED` flag). The host test frees a span, takes it again, and reads zeros for the taken bytes. There is no What's new section and `distro/BUILD` stays the same.

### An indirect buffer cannot wrap the address space

`gfx9_vmid_per_file` stays off. `gpu_ib_mapped` refuses a dword count of 0 or above `0xfffff`, an unaligned address, and a range whose byte sum does not fit in 64 bits. The pages have to fit the virtual-address layout. The walk stops on the last page, so the page counter does not wrap. The host test rejects an address near the top of 64 bits and a count of `0x100000`, and accepts eight dwords on the last page of that span. There is no What's new section and `distro/BUILD` stays the same.

### The file tree is published under the GPU lock

`gfx9_vmid_per_file` stays off. `gpu_open` builds the file tree, when the setting is on, while the lock is held, and returns the cookie after the lock is dropped. A failed tree takes the client back off the list. `gpu_control` still calls the same function under the lock. The host test checks that order in both functions. There is no What's new section and `distro/BUILD` stays the same.

### Virtual-address checks stay inside one file tree

`gfx9_vmid_per_file` stays off. Overlap, a partial range and a dropped range compare the caller's page table with the range that was stored. A PRT entry records that table and is dropped when the table is freed. Clearing one table leaves the same virtual address mapped in the other. The host test maps `0xffff800000001000` in two trees, clears the first, and the second page-table entry stays. There is no What's new section and `distro/BUILD` stays the same.

### A parked buffer unmaps in a tree that is still live

`gfx9_vmid_per_file` stays off. The file page table, its pages and its VMID owner are one object with a reference count. The open file holds one. A buffer parked because its job is still in the ring holds one more. The object is freed when the last reference goes, so the retire unmap does not use the freed client. `gpu_free` reads the fence once and stores that value on the tree. The host test closes with a job in flight, unmaps in the still-live tree, and checks the counters are back at zero. There is no What's new section and `distro/BUILD` stays the same.

### A blocked fault signal ends the team

`send_fault_signal()` unblocks a fault signal that is blocked or ignored and resets it to the default before sending it. The page fault uses that call. The ARM64 exception handler is not in this change. This sits on the wired-range copy of `vm.cpp`. It is haiku-pi `6e517bb52c`, copyright 2026 Witold Bołt, as GPL-3.0-or-later snippets. `scripts/apply-kernel-bugs.py` copies the files. The host test checks the handler and the page-fault call. `docs/HAIKU-RPI4-CHANGES.md` is not in this tree, so the QEMU proof named there did not run. It was not jammed and not booted. There is no What's new section and `distro/BUILD` stays the same.

### An exited thread's stack stays while its team goes down

A signal that ends a team is handled by one thread, which exits at once. The user stack stays until the address space goes, so the other threads can still use an object on it. A team that is not shutting down still deletes the stack. This is haiku-pi `e09cfa1d9e`, copyright 2026 Witold Bołt, as a GPL-3.0-or-later snippet. `scripts/apply-kernel-bugs.py` copies the file. The host test checks the `goingDown` guard. `docs/HAIKU-RPI4-CHANGES.md` is not in this tree, so the QEMU proof named there did not run. It was not jammed and not booted. There is no What's new section and `distro/BUILD` stays the same.

### A wired range shrinks to the pages that were wired

`lock_memory_etc()` left the range at its full size when a later page could not be wired. The revert looked for the shorter size and panicked. The range now shrinks to `nextAddress - areaStart` before the revert. Upstream's protection-mask fix in the same file stays. This is haiku-pi `6f810ed2d7`, copyright 2026 Witold Bołt, as a GPL-3.0-or-later snippet on the MIT and NewOS file. `scripts/apply-kernel-bugs.py` copies it. The host test checks the assignment. `docs/HAIKU-RPI4-CHANGES.md` is not in this tree, so the QEMU proof named there did not run. It was not jammed and not booted. There is no What's new section and `distro/BUILD` stays the same.

### A new thread's TLS vector starts at the current generation

A new vector no longer starts at generation 0, so unloading a library with thread-local storage does not zero the blocks the thread just created. The file is Haiku's `elf_tls.cpp` (copyright 2014 Paweł Dziepak, MIT). The added lines are haiku-pi `5db923abc6`, copyright 2026 Witold Bołt, marked as a GPL-3.0-or-later snippet. `scripts/apply-rest-native.py` copies the file. The host test checks that the counter is set before the vector size. It was not jammed and not booted. There is no What's new section and `distro/BUILD` stays the same.
### An unknown PCI id does not load Green Sardine firmware

`radeon_gfx9_fw_stem()` follows the four ids in the radeon_hd device table. 1636 and 164c stay `renoir`. 15e7 and 1638 stay `green_sardine`. Any other id returns NULL. The PSP load and the direct engine load stop, and the stem logs one line. The firmware blobs and the ring are unchanged. The host test checks the four ids and an unknown id. It was not booted. There is no What's new section and `distro/BUILD` stays the same.

### USB audio and USB MIDI: kernel safety, packet timing, UAC 2.0 rates

Review points A1–A7 and M1 of the usb_audio and usb_midi review (8 Nov 2026). Branch `claude/usb-audio-midi-fixes`.

- **Kernel safety (A1–A3).** `B_MULTI_GET_MIX` / `B_MULTI_SET_MIX` sized an `alloca` from the caller's `item_count` and copied from an unchecked pointer. `B_MULTI_GET_BUFFERS` sized two kernel stack arrays from the caller, and each stream wrote two entries even for a smaller request. `B_MULTI_GET_DESCRIPTION` wrote back to an unchecked pointer, a negative channel count became a huge copy, and the mix-control trace loop read past its allocation. Counts are capped (1024 mix items, 32 buffer descriptors), user pointers are checked, and the mix values use `malloc`.
- **USB MIDI SysEx (M1).** A SysEx write of one or two bytes subtracted three from the counters, wrapped them, and filled packets past `out_buffer`. A three-byte SysEx went out as CIN 4 instead of CIN 7. Each packet's CIN and length now come from the bytes left in the message (`usb_midi_sysex_packet()`).
- **No sleep in the USB callback (A6).** The stream callback slept 1 ms after every failed transfer, in the USB stack's finisher thread, forever. It now stops the stream after 32 failures in a row. The next buffer exchange starts it again.
- **Packet timing (A4, A5).** A packet is one service interval (1 ms full speed, 125 µs high speed, times 2^(bInterval-1)), not always 1 ms. A high-speed 48 kHz device got 56000 frames a second, and 44.1 kHz was sent as 44 kHz (0.23 % slow, a click every few seconds). Buffers are now a whole number of packets with an exact frame count, with 44/45-frame packets at 44.1 kHz. Recording packets ask for a full `wMaxPacketSize`, and what arrives is joined into exactly one buffer of frames; a short buffer repeats its last frame. An alternate that needs more than bits 0–10 of `wMaxPacketSize` is refused, because Haiku's XHCI driver refuses those packets.
- **UAC 2.0 rates (A7).** The rate list was a fixed 44.1–96 kHz. The driver now follows the terminal's clock entity through selectors and multipliers to the clock source, asks it for RANGE, and offers those rates. `SET_CUR` goes to that clock source. With no clock source it refuses instead of sending clock 0.

Limits: the bus speed is guessed (UAC 2.0 counts as high speed; a UAC 1.0 alternate is high speed when 1 ms of audio does not fit its packet). Haiku's EHCI driver spreads a transfer evenly over its packets, so 44.1 kHz on a high-speed device behind EHCI is still not exact. Recording drift is handled by repeating or dropping frames, not by resampling. Not done: A8 (buffer exchange can hang on unplug), A9 (second stream in one direction), M2 (empty serial number).

Tested: three host tests (`scripts/test-usb-audio-packets.cpp`, `scripts/test-usb-audio-range.cpp`, `scripts/test-usb-midi-sysex.cpp`) pass with AddressSanitizer and UBSan, and two deliberate faults in the packet helper made the first one fail. The changed usb_audio and usb_midi sources compile with the x86_64 Haiku cross compiler. Not tested: no jam image, no boot, no USB audio or MIDI device.

### Boot icons are in the boot header

The boot loader reads `kSplashIcons24BitCompressedImage` from `images-sans-tm.h`. That header is checked in, and jam does not rebuild it. Copying `splash_icons.png` into `data/artwork/boot_splash/` never reached the screen. The seven Haiku stage icons now live as SVG in `distro/artwork/boot_splash/icons-src/`, rendered once to 160 px PNGs. The generator builds the 308×80 white strip and `splash_icons.bgr` from those PNGs. Apply compresses that BGR into the header, next to the logo. Width and height stay 308 and 80. The 8-bit image is unchanged. `haiku-splash-icons.png` is gone. `distro/BUILD` stays 10049.

### About R5 opens at the mockup width

The window opens 45 times the plain font size wide (540 at 12 pt) and can grow and shrink on both axes. That width is the window. The content minimum is the same width minus the two big insets, so the insets are not added a second time. The heading stays together; the glue takes the extra width. `distro/BUILD` stays 10049.

### Volumes use the drive, not the cabinet

`R_HardDiskIcon` is the beige cabinet. The boot volume uses the drive icon again, and the R5 mark still covers the ladybug. Any other disk, including VBox Share, uses that drive with the ladybug removed, including the black body that was left after the first cut. A CD keeps its own icon. `distro/BUILD` stays 10049.

### About R5 uses two cards

The header is a document card: the mark at four times the font size, then “R5” and “Operating System” at twice the font size, and the version line below in `B_DARKEN_2_TINT`. The system information is a panel card in a 2×2 grid: processors and kernel on the left, memory and time on the right. Labels are bold. Values use the same tint. `Build N` stays small and in `B_LIGHTEN_1_TINT` under that grid. The gap between the cards and the window edge is `B_USE_BIG_SPACING`. AboutSystem links `libr5ui.so`. The time line is drawn on the card fill. The replicant is still `SysInfoView` and is not rebuilt from a deep archive. VirtualBox on 8 Nov 2026 showed the window; the time line wraps in the right column. Dark mode, an 18-point font, and the replicant were not tried. `distro/BUILD` stays 10049.

### BCard is a rounded group in libr5ui

`BAppearanceKit::BCard` is a view with a group layout, a one-pixel border, and a corner that follows the font size. Document and panel are the two fills. Colors come from `ui_color()`. `<Card.h>` sits next to `<R5UI.h>`. About R5 is the first caller. `distro/BUILD` stays 10049.

### libr5ui and libr5icons are MIT

The C++ in `distro/ui` and `distro/icons` is MIT, copyright 2026 R5OS Contributors. Any application can link the libraries. The Tracker and Haiku icon bytes keep their own notices. No call changed. `distro/BUILD` stays 10049.

### About R5 uses the Wave Pebble as its icon

`AboutSystem.rdef` no longer carries the Haiku leaf. The vector icon is an HVIF of `r5-symbol.svg`: the pebble and the wave, with the same four-stop diagonal. `scripts/generate-r5-artwork.py` writes `r5-symbol.hvif` and the resource. `--check` compares both. This has not been booted. `distro/BUILD` stays 10049.

### About splits the version and the build

The header reads `Version <R5_OS_VERSION> • <arch>`. `Build <R5_OS_BUILD>` is smaller text in `B_LIGHTEN_1_TINT` at the bottom of the system information. Both come from `r5_os_version.h`. The header stays above the tabs. The build line stays in `SysInfoView`, including when that view is a replicant, and the replicant shows the same version line. This has not been booted. `distro/BUILD` stays 10049.

### The boot disk uses the ordinary hard-disk icon

The well-known boot volume asks for `R_HardDiskIcon` instead of the nightly disk. Tracker still draws the R5 mark on that volume. The mark sits where the ladybug sat, from (10, 40) to (24, 56) in the 64-unit icon. This has not been booted. `distro/BUILD` stays 10049.

### The boot splash is white

The splash is 372×96 on `#FFFFFF`, with the dark wordmark and no border. The bootloader clears a 24-bit framebuffer to `#FFFFFF` (`fillByte` `0xff`, `fillWord` `0x00ffffff`). An 8-bit screen stays black. `distro/boot/platform/generic/video_splash.cpp` is the Haiku file with that fill in an SPDX snippet. `scripts/apply-branding.py` copies it. The progress strip stays Haiku's 308×80 layout. `haiku-splash-icons.png` is the unmodified MIT original. The generator lifts the rim off black onto white and draws the R5 mark on icon 4, where the leaf was. `apply-overlay.sh` installs `splash_icons.png`. `--check` covers the splash and the strip. This has not been booted. `distro/BUILD` stays 10049.

### A file does not get VMID 1

`gfx9_vmid_per_file` stays off. The file pool is VMID 2-15. VMID 1 stays the shared table. If the setting is on and `gfx9_vmids` is off, startup logs `gfx9_vmid_per_file needs gfx9_vmids` and leaves every job on VMID 1. The host test reserves fourteen file ids and none of them is 1. There is no What's new section and `distro/BUILD` stays the same.

### A file table maps the CSA

`gfx9_vmid_per_file` stays off. When `gfx9_ce_meta` is on, each new file tree maps the same 128 KiB CSA at the same virtual address as the shared tree. The setting off leaves the tables alone. The host test maps that address in a new tree and reads the page back. There is no What's new section and `distro/BUILD` stays the same.

### An unmap stays in the tree that was mapped

`gfx9_vmid_per_file` stays off. A mapped range stores its `r5_vm`. Map, unmap and lookup take that tree. There is no current tree, so closing one file does not clear the same virtual address in another file. The empty PTE stays `0x10` (not valid). The host test maps `0xffff800000001000` in two trees, clears the first, and the second page is unchanged. The ring order is unchanged. There is no What's new section and `distro/BUILD` stays the same.

### Network shares install userland_fs from the local build

`smbfs` requires `userland_fs`. The image had the add-on only as a loose file under `system/non-packaged/add-ons/userlandfs`, and the package name `userland_fs` was not in `system/packages`. Putting only `smbfs.hpkg` there made the image solver download `userland_fs` from the public repository, which returned 404. `AddHaikuImageSystemPackages` only installs names from a remote catalog, so both packages are copied with `AddPackageFilesToHaikuImage` from the local `userland_fs.hpkg` and `smbfs.hpkg`. The loose add-on copy is gone.

`jam -q @r5-raw` finished with `jam_exit=0` and `mesa_exit=0`. The image `/home/nickr/r5os/haiku/generated.x86_64/r5-os.image` was written at 19:27 Europe/Amsterdam on 8 Nov 2026 and is 2147483648 bytes. `system/packages` contains `userland_fs.hpkg` (325301 bytes, sha256 `134bf374065083b6d1ab205005da479f321fa79cdb868962adb61e41bf3f9584`) and `smbfs.hpkg` (114955 bytes, sha256 `bad0294cd78e80d92fdf05cf13a1b28cb4a1aeabcdc2784ddbc6d185d2dcfe69`). Those bytes are the packages this tree built, version `r1~beta6_r5_2026.1_dev-1`. The solver did not download `userland_fs`. `system/non-packaged/add-ons/userlandfs` is not on the image. A Windows share was not mounted. VirtualBox bridged was not run. There is no new What's new section, and `distro/BUILD` stays 10050.

### Network shares mount from Tracker

Imported from air/OS (`github.com/airos-works/haiku`) into `distro/smb` and the Tracker files under `distro/desktop`. libsmb2 6.2 is LGPL-2.1-or-later (Ronnie Sahlberg; portions Primary Data Inc.). smbfs is the MIT userlandfs add-on and links `libsmb2.a`. The mount server stores the password with `BKeyStore` as `smb://server/share`, retries while the network is down, and posts a notification when the error is not that kind. Tracker preferences has the Network shares page, and the Mount menu lists shares that are not mounted.

The mount parameter string does not contain `password=`. `userlandfs_server` is started with three arguments: the server path, the file system name, and the port. The add-on's `main()` receives the mount parameters. `password=` is refused there and the value is not written to the log. smbfs reads the same keystore entry. The syslog lines name the share, the server, and the error.

`distro/BUILD` is 10050. `jam -q @r5-raw` finished with `jam_exit=0` and `mesa_exit=0` at 16:30 Europe/Amsterdam on 8 Nov 2026. The image is `/home/nickr/r5os/haiku/generated.x86_64/r5-os.image`, 2147483648 bytes. `smbfs.o`, `Tracker.o`, and `NetworkShares.o` were produced, and the add-on is copied to `system/non-packaged/add-ons/userlandfs`. Putting `smbfs.hpkg` in `system/packages` made the image solver try to download `userland_fs` from the public repository, which returned 404, so the add-on is installed beside the package instead. A Windows share was not mounted. VirtualBox bridged was not run. QEMU usernet cannot see a Windows share.

### Each open GPU file can have its own page table

`gfx9_vmid_per_file` stays off. When the radeon_hd setting is on, the first call for an open render node builds a root with the same allocator as VMID 1, and a submit grabs a VMID from `r5_vmid_reserve` (the portable form of Linux v6.18 `amdgpu_vmid_grab`). The VM flush that already exists writes that root, then writes the shared root back. Off, the submit stays on VMID 1 and the shared tree. The debug switch still refuses the bit. The unmodified `amdgpu_ids.c` and `amdgpu_vm.c` from Linux v6.18 are stored under `distro/graphics/third_party/linux-v6.18/` and are not compiled: they include Linux kernel headers. The host test `scripts/test-r5-gpu.cpp` maps `0xffff800000001000` in two trees and reads two different pages and two roots. Page-table pages stay allocated until the next boot. A VMID above 1 still needs `gfx9_vmids` for its context bounds. The ring order, the K2 invalidate word, and VMID 0 are unchanged. The GPU-core split and the kernel copies on `cursor/gpu-m5` are not in this step: they remove the page-table files main now uses. `jam -q @r5-raw` finished with `jam_exit=0` and `mesa_exit=0`. The image is `/home/nickr/r5os/haiku/generated.x86_64/r5-os.image`, 2147483648 bytes, at 18:52 Europe/Amsterdam on 8 Nov 2026. VirtualBox `R5OS` was started from that image at 18:53 and was running. The desktop was not read. `gfx9_vmid_per_file` was not turned on, so this boot does not use the new page tables. There is no What's new section and `distro/BUILD` stays the same.
### The boot splash is black, and the Deskbar mark is centered

`scripts/generate-r5-artwork.py` draws the Wave Pebble from `distro/artwork/r5-symbol.svg`. The splash and its BGR are `#000000`, with no gray card and no version. The 16 and 22 pixel marks use the thicker wave in that SVG. The Deskbar button uses the 16 pixel mark, and the picture is centered in the button instead of sitting on the lower edge. Example cards read `distro/VERSION` and `distro/BUILD` and say example. `--check` compares the product files. `apply-overlay.sh` runs that check and copies the Deskbar mark, the logo, the splash, and the About symbol. It does not copy the brand-kit previews. About R5 is one column with that symbol, and Tracker draws the mark on the boot volume. `distro/BUILD` is 10049. The black splash and the centered small mark have not been booted. A 5625U boot was not part of this change.

### Upstream Haiku is merged again, and a zero HPET period falls back to the PIT

The Haiku tree is a subtree merge of `upstream/master` `4aae8640c9` (one commit past `313814a7e7`). `arch_timer.cpp` in that tree is the upstream file. The image still builds the `distro/` copy. That copy keeps the TSC zero checks (CPUID, MSR, hypervisor leaf `0x40000010`, the PIT sample, and the panic when the factor stays 0) and adds the HPET path from `476c9662b6`. Before any division, a zero HPET period, a zero frequency, or a zero `expired` sample turns the HPET path off, arms PIT channel 2 when that is the channel, and calibrates with the PIT. The six other copies (`Menu.cpp`, `Window.cpp`, `Desktop.cpp`, `ServerApp.cpp`, `LaunchDaemon.cpp`, `MenuField.cpp`) are a three-way against base `7aa66482ec`. `MenuField` still removes the mouse-down filter only when it is on the looper. The terminal copy follows the upstream wheel report: the old mouse-mode flags are gone, and a program that asked for mouse events still receives the wheel as a mouse event. Nothing from this merge was reverted. QEMU TCG reached the desktop: Tracker, Deskbar, and the desktop icons. The serial line is `CPU: TSC frequency calibrated via HPET: 1870815`, then `R5 kernel: arch_timer TSC guards active`. There is no kernel panic. The zero-period fallback to the PIT did not run, and this boot is not the 5625U. The serial log also contains a VulkanTeapot stack. The other kernel commits in this range are not proven by that boot. There is no What's new section and `distro/BUILD` stays the same.

### M4: the second program failed because the invalidation range covered nothing

From stick 19 through stick 28 the second GPU program drew the wrong picture or hung. K2 on stick 29 read `inv range eng 0/17 lo 0 hi 0`, so every invalidate covered no addresses. With the setting off, R1a and R1b wrote `22222222` onto the old GTT page and left the new VRAM page at `00000000`. `gfx9_inv_range` now defaults on. `r5_gfx9_vmid1_setup` writes `0xffffffff` and `0x1f` to all 18 engines after the VMID setup, the two stores in Linux v6.12 `gfxhub_v1_0_program_invalidation`. `gfx9_inv_range false` still turns that write off. On stick 29, with the range on, the old page stayed `11111111`, the new page received `22222222`, R1c's destination was `44444444`, and the teapot runs including SAM exited 0 with `pixels ok`. The limit is that stick 29 wrote the range at run time, after stage P. The boot position, before the first user job, has not been booted. The next GPU stick confirms it. That stick also tries a USB 3 stick on an HP machine, plugged in and out, to see whether the mouse and keyboard keep working. Built and still off: `gfx9_hub_linux`, `gfx9_vmids`, `gfx9_flush_fence`, `gfx9_cond_exec`, `gfx9_pasid_map`, `gfx9_gds_switch`, `gfx9_ce_meta`, `gfx9_deferred_free`. There is no What's new section. The GPU stays opt-in, so an ordinary user sees nothing new, and `distro/BUILD` stays the same. There is no M4 or VulkanTeapot row in the tracker.

### Stick 29 boot 1: the ordinary teapot and SAM both draw, and R1c does not hang

The logs were read from the General UDisk at 11:57 Europe/Amsterdam on 8 Nov 2026. The volume stamps the files 12:51–12:52. There is one boot loader banner. Sign-in is uid 1001 at `system_time` 16578943. The fence landed (`scratch 0xdeadbeef`, `rptr 0x392`) and K2 finished (`k2 ok gart`, `k2_ib wb deadbeef seq 3 seen 3`). Stage P `p1` through `p33` were ok. `vulkaninfo` exited 0 and named RADV RENOIR next to llvmpipe. With every setting off, R1a and R1b at `0xffff800000100000` read back GTT `22222222` and VRAM `00000000`. With `gfx9_inv_range` on, the same steps at `0xffff800000300000` read back GTT `11111111` and VRAM `22222222`. The teapots then all exited 0 with `pixels ok` and `pixel-vram 853b16ff`: normal, SAM, normal, and the same three again. `gfx9_flush_fence` stayed off. R1c at `0xffff800000500000` returned, and the destination word was `44444444`. Stage U then landed `deadbeef` on B1 through C1, and the later IB read `deadbeef`. There is no panic, no `gpu lost` and no `vm fault`. `usb_disk` opcode `0x35` failed three times, each with sense `0x05/0x24`. The syslog ends on the running desktop. Logs are `generated/boot-5625u-29/`.

### Stick 29 is written

`jam -q @r5-raw` finished at 11:44 Europe/Amsterdam on 8 Nov 2026, `jam_exit=0`, and updated 8341 targets. The same run printed `mesa_packages_ok`, `ok package paths`, `ok egl vendor` and `mesa_exit=0`. The tree is `cursor/gpu-hdp` `89f31258bc`. That is `43e044c5c3` plus the two compile lines the jam needs: `kread` and `gc_byte` are declared before the K2 store, and `r5_gpu.cpp` includes `stdio.h`. `43e044c5c3` itself does not compile. The raw image is `/home/nickr/r5os/r5-stick29-vm.image`, 2147483648 bytes, sha256 `ff521d06a67fa0d00da337263d57baa39a46c6634d84bd64ecb3614edf3036ca`. The stick file keeps the anyboot boot code from stick 27 (the first 6291456 bytes match that file) and uses this image as the BeFS partition. The settings file `home/config/settings/kernel/drivers/radeon_hd` is exactly `gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true`, `gpu_selftest true` and `gpu_debug true`. No other setting is in that file. The stick file is 2156724224 bytes, sha256 `07fe820faead9ea54f9a02566e0d2edeceee2808ab9b229389f60f7b1494297f`. Python wrote it to the General UDisk (disk 1, USB bus 7, 8053063680 bytes) from 11:45 to 11:48 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The device hash matched that stick sha256 at 11:49. Disk 0 was not opened. Not booted.

### GFX9 settings from the Linux v6.12 hub and the ring

Host tested, not booted. The register names come from the Linux v6.12 headers (`2a619add46`). `gfx9_inv_range`, `gfx9_hub_linux`, `gfx9_vmids`, `gfx9_flush_fence`, `gfx9_cond_exec`, `gfx9_gds_switch`, `gfx9_deferred_free` and `gfx9_pasid_map` default off. The context counter stays on, and a PASID is still allocated for the fault line. The LUT write waits for `gfx9_pasid_map`, and only inside a VM flush or a GDS switch. A PASID change alone writes nothing, matching v6.18 `amdgpu_vm_flush`. `COND_EXEC` reads the dword at byte 2080, which ring start sets to 1. With `gfx9_cond_exec` on, the ring has the two v6.18 packets: one in front of the VM flush, patched before the double `SWITCH_BUFFER`, and one before `CONTEXT_CONTROL`, patched after the job fence. The packet itself matches v6.12. v6.18 adds the cleaner shader to the flush early-return, and the last `SWITCH_BUFFER` follows a job rather than a vm. `gfx9_ce_meta` is off. On, every job writes the v6.18 CE meta (engine 2, destination 8, ten zeros) at `amdgpu_csa_vaddr` for a 48-bit VM, and that 128 KiB buffer is mapped in the VM. v6.12 `emit_ce_meta` used a MES address when `ring->is_mes_queue`; v6.18 always uses the CSA. The GFX ring is not a MES queue. Resume stays false because R5 does not set the preempt flag. The debug switch waits for the ring to go idle, programs or restores those registers, then flushes VMID 1. The log line prints every setting. `gfx9_hub_linux` writes the v6.18 AGP default (BOT `0xffffff`, TOP 0) and the aperture during hardware prepare, before the ring. The high address adds 1 only for the devices `amdgpu_device.c:2139` marks RENOIR (`0x1636`, `0x164c`) or GREEN_SARDINE (the other CHIP_RENOIR ids). That flag is `aperturePlus` on the device table, copied onto the device and into the shared info, and that is the value `r5_gfx9_agp_aperture` adds. The K0 widen still always adds 1. The framebuffer byte range is `r5_gfx9_fb_range`, using `MC_VM_FB_LOCATION_BASE__FB_BASE_MASK` from the register header. Hardware prepare and the runtime switch both call it. The CSA virtual address is `max_pfn` from `r5_gfx9_vm_size` shifted by 12, minus the 2 MiB `AMDGPU_VA_RESERVED_CSA_SIZE`, then sign-extended. The buffer is the 128 KiB `AMDGPU_CSA_SIZE`. v6.12 uses those same two sizes. A VA map in the bottom 64 KiB, the hole, or `AMDGPU_VA_RESERVED_TOP` is refused, after the v6.18 hole-bit mask. v6.12 compared the raw address and did not check the add for overflow. v6.18 `amdgpu_vm.h:175` is `AMDGPU_VA_RESERVED_TRAP_SIZE (2ULL << 12)`, the same define as v6.12.60, so `high_va_max` stays `0xffffffffffbfe000`. v6.18.60 changes that trap to `(1ULL << 16)`, commit `31b8de5e55666f26ea7ece5f412b83eab3f56dbb` (stable `4487571ef17a30d274600b3bd6965f497a881299`). The reserved-top check uses the v6.18 sizes: trap 8 KiB, seq64 2 MiB, CSA 2 MiB. `gfx9_ce_meta` stays a boot setting: the debug switch refuses that bit and logs it, because the CSA is mapped only while VMID 1 is set up. `R5_GPU_STAGE_R1` takes `which`: `R5_GPU_R1_AB` runs the writes and the fence, `R5_GPU_R1_C` runs the indirect-buffer fetch. The self-test order is stage P, the register print, R1ab with every setting off, R1ab again with `gfx9_inv_range` on, vulkaninfo, then the teapots, then R1c, then stage U. Each of those three calls uses its own X and the next page as Y, 2 MiB apart, and the log prints both. Every R1 line also prints the time and the live settings. The K2 store reads registers through the helpers declared above it, and the R1 word line includes `stdio.h`, so the driver builds. If those teapots fail it turns on `gfx9_flush_fence` and runs them again. `gfx9_vmid_per_file` is not part of this round. `R5_GPU_LOG_REGS` copies the register line into the caller's buffer. The self-test writes that line into its own log and flushes the log, including once immediately before R1c. The kernel driver does not open a file for it. A round that passes is run once more before stage U. Stage U is last. R1 is its own call, `R5_GPU_STAGE_R1`. R1 has not been booted, so it has not measured a stale translation. v6.18 puts those AGP writes inside the SR-IOV guard that v6.12 left them outside, and it picks the sysvm path with `amdgpu_gmc_is_pdb0_enabled` where v6.12 used `xgmi.connected_to_cpu`. Renoir takes neither. Off leaves the K0 widen. With the settings off, the VM flush stays 26 dwords and the user frame still opens on `SWITCH_BUFFER`. `gfx9_vmid_per_file` is not read: each open file still needs its own root page table. The DE meta is not emitted: the IB preempt flag is still rejected, and the CSA is not mapped. R1a, R1b and R1c are not submitted. The only R5 wait of about 10 seconds on this path is the GFX watchdog, the same value as `amdgpu.lockup_timeout`. The table is in `docs/GRAPHICS.md`. QEMU is the boot check and has no Renoir.

### Stick 28 boot 1 draws the ordinary teapot, then loses the GPU on SAM

The logs were read from the General UDisk at 00:50 Europe/Amsterdam on 8 Nov 2026. The volume stamps the files 01:33–01:34. There is one boot loader banner. Sign-in is uid 1001 at `system_time` 42458385. K0 landed the fence, K1 reported MSI 61, and K2 finished. `mark` was 0 ms and stage P `p1` through `p33` were ok. `vulkaninfo` named RADV Renoir. The ordinary teapot reached `vkQueueWaitIdle 0`, `pixels ok`, and `pixel-vram` `853b16ff`. SAM then returned `vkQueueWaitIdle -13`. The later teapot, stage selftest, and stage ib were skipped. There is no panic and no page fault. `usb_disk` opcode `0x35` failed three times, each with sense `0x05/0x24`. The syslog ends on the running desktop. Logs are `generated/boot-5625u-28/`.

The first kernel job, file 0 context 0, used `cntx 81018003`. The later stage P jobs of that same pair used `cntx 80000000`. The ordinary teapot was file `ffffffff8322c000` context 1, sequence 35, `cntx 81018003`, flush on, at `system_time` 66949285. SAM's job was the same file and context, sequence 36, `cntx 80000000`, flush on, at 67050970. Both indirect buffers had flags 0. The watchdog then read `seen 35`, ring `rptr 000002c0`, `wptr 0000000000002700`. The ME and PFP headers start with `INDIRECT_BUFFER` (`c0023f00`). The dump found the stored lengths: the 24-dword buffer `got 24`, the nested 104-dword buffer `got 104`, and the 1024-dword buffer `got 1024`. The self-test stage lines carry `system_time`.

### Stick 28 is built, and the write did not finish

`jam -q @r5-raw` started at 23:16 and finished at 23:22 Europe/Amsterdam on 7 Nov 2026, `jam_exit=0`, and updated 8341 targets. The same run printed `mesa_packages_ok`, `ok package paths`, `ok egl vendor` and `mesa_exit=0`. The raw image is `/home/nickr/r5os/r5-stick28-vm.image`, 2147483648 bytes, sha256 `1beb52106ddd2a3da3a543cb5eec9ff3e3f13904d72c1b3975a4d30a9b8776df`. The kernel driver contains `user job file`. The self-test contains `stage %s t`. The stick file keeps the anyboot boot code from stick 27 and uses that image as the BeFS partition. The settings are `gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true`, `gpu_selftest true` and `gpu_debug true`. It is 2156724224 bytes, sha256 `e8687c5b92ec506b65436bbd6da8feb23ff6a1f5f0aba1b1b5fee903af82777c`. The write to the General UDisk (disk 1, USB) did not finish. The first open of `\\.\PhysicalDrive1` was permission denied. A second write returned error 5 while D: and E: were still mounted. The administrator prompt that would dismount those two letters was cancelled. There is no read-back and no device hash. Disk 0 was not opened. Not booted.

### The GFX9 end-of-pipe write is named, not applied

Stick 27 run 2 read 0 from the page its own `RELEASE_MEM` was supposed to write. Linux v6.12 `gfx_v9_0_ring_emit_fence` is that write: the command processor, end of pipe, through the texture cache and GL2, using the GFXHUB TLB of the packet's VMID. `amdgpu_vm_flush` can also emit a PASID mapping, an SPM VMID update, a GDS switch and two `SWITCH_BUFFER` packets that R5 does not. `amdgpu_device_flush_hdp` returns before its packet on an x86-64 APU, which Renoir is, so that flush is not a difference on this machine. The names and the line numbers are in `docs/GRAPHICS.md`. None of it is in the ring. Not booted.

### A user job can be logged

With `gpu_debug`, each user job logs `system_time()`, whether the VM flush prefix was written, the `cntx` dword, the file and context id, and the first eight dwords on the ring. `CP_IB1_BASE_HI` and `CP_IB2_BASE_HI` are sign-extended from bit 47 before the dump looks up the stored length, so `0x800100001000` is read as `0xffff800100001000`. The self-test stage lines carry `system_time()` too. The existing `gpu_debug` lines do as well. Host test checks the sign extension. Not booted.

### A later context loads its state

Stick 27 boot 1 drew the ordinary teapot, then the SAM teapot hung in its own end-of-pipe wait. One `sUserCtx` gave `CONTEXT_CONTROL` `0x81018003` only to the first user job after boot. Linux v6.12 `amdgpu_ib_schedule` sets `AMDGPU_HAVE_CTX_SWITCH` whenever `ring->current_ctx` differs from the job, and `gfx_v9_ring_emit_cntxcntl` then sets the load bits. R5 now keeps the last open file and `AMDGPU_CTX` id. A different pair gets `0x81018003`. The same pair again stays at `0x80000000`. Kernel jobs are file 0 and id 0. A preamble sets `load_ce_ram` (`0x10000000`) on a switch, or on the first presentation without one. The ioctl still rejects every IB flag, so that bit is not set for RADV. The host test submits two contexts and one repeat. Not booted.

### Stick 27 boot 1 draws the ordinary teapot, then loses the GPU on SAM

Stick 27 is `7b2ac8e283` with the six GPU settings and `gpu_debug`. The K fence landed and VMID 1 was set up. `mark` and stage P each finished in 1 ms. `vulkaninfo` exited 0 and named RADV Renoir. The ordinary teapot reached `vkQueueWaitIdle 0`, `pixels ok`, and `pixel-vram` `853b16ff`. The SAM teapot then waited until the watchdog. The ioctl returned `ECANCELED` (`0x8000702f`) and `vkQueueWaitIdle` was `-13`. There is no page fault. The seen sequence is 35, the ring read pointer is `0x2c0`, the write pointer is `0x2700`, and the ME and PFP headers start with `WAIT_REG_MEM`. The later teapot, stage selftest, and stage ib were skipped. There is no kernel panic. The volume was not unmounted cleanly. Boot 2 was not run. Logs are `generated/boot-5625u-27/`. The syslog has no per-line clock. `usb_disk` opcode `0x35` failed five times, the same count as stick 26, each with sense `0x05/0x24`.

### The page-table writes use the GFX ring engine

`r5_cs_vm_switch` wrote the page-table base with `WRITE_DATA` control `0x00100000`. That is `WR_CONFIRM` on the ME. Linux `gfx_v9_0_ring_emit_wreg` for the GFX ring uses `WRITE_DATA_ENGINE_SEL(1) | WR_CONFIRM`, which is `0x40100000`, so the PFP writes the register. `gfx_v9_0_check_fw_write_wait` leaves `me_fw_write_wait` true in the default case, which is GC 9.3. The invalidate stays one `WAIT_REG_MEM` with control `0x143`, `reg0` `0x28a3`, `reg1` `0x28b5`, reference `0x007c0002`, mask `0x2` and interval `0x20`, as `gfx_v9_0_ring_emit_reg_write_reg_wait`. The packet stays 26 dwords. Host test only. Not booted.

### The invalidate request and its ack are one write-wait-write

The ring flush wrote the invalidate request with `WRITE_DATA` and then waited for the ack. Linux `gfx_v9_0_ring_emit_reg_write_reg_wait`, when `me_fw_write_wait` is set, uses one `WAIT_REG_MEM` instead. Control `0x143` is function 3 (equal), operation 1 (write-wait-write) and engine 1 (PFP). `reg0` is `0x28a3`, `reg1` is `0x28b5`, the reference is the invalidate request, the mask is the ack bit, and the poll interval is `0x20`. For VMID 1 the request is `0x007c0002` and the mask is `0x2`. The packet is 26 dwords. The page-table writes stay `WRITE_DATA`. GC 9.3 takes this path with no ME or PFP version gate. This machine's ME is `0xa7` feature 54 and its PFP is `0xc5` feature 54. Host test only. Not booted.

### The ring flush writes dword register offsets

Stick 26 boot 1 landed the K fence and set up VMID 1. The first user job, `mark`, then hung for 5000 ms and the GPU was lost. Stage P, the three teapots and stage U did not run. The ME had finished the three `WRITE_DATA` packets. The PFP was in the second `WAIT_REG_MEM`, waiting for the invalidate ack. The indirect buffer was never fetched. Logs are `generated/boot-5625u-26/`.

`r5_cs_vm_switch` built every register address as `(0x2000 + index) * 4`. That is the MMIO byte offset. A CP packet takes the dword offset `0x2000 + index`, which is what `gmc_v9_0_emit_flush_gpu_tlb` writes and what `gfx9_compute_ib.h` already uses. The page-table base and the request therefore landed at `0xa3ac`, `0xa3ad` and `0xa28c`, and the wait watched `0xa2d4`. For VMID 1, engine 0, the dword offsets are PTB low `0x28ed`, high `0x28ee`, request `0x28a3` and ack `0x28b5`. The high register is the next dword, not four bytes later. The host test compares those four numbers. `gc_byte()` for MMIO is unchanged.

The packet stays 31 dwords. Linux v6.12 `gfx_v9_0_check_fw_write_wait` sets `me_fw_write_wait` in the default case, which is GC 9.3, with no ME or PFP version gate. This machine's ME is `0xa7` feature 54 and its PFP is `0xc5` feature 54. That Linux path uses one `WAIT_REG_MEM` with control `0x143` (write-wait-write, `gfx_v9_0_ring_emit_reg_write_reg_wait`) instead of a separate request write and ack wait, which is five dwords shorter. That form is not in this packet. The pipeline sync now polls every 4 dwords, as that Linux wait does. The ack wait stays at interval `0x20`, which is `gfx_v9_0_ring_emit_reg_wait`. Not booted.

### The VM sequence is in the shared GFX9 start

`r5_gfx9_vmid1_flush_due` was in the kernel driver. The accelerant also links `gfx9_start.cpp` and the image jam stopped on those symbols. The sequence and the recorded page-table base now live in that shared file. The kernel stores the VMID 1 root there when the tables are built. The accelerant never raises the sequence, so its jobs do not prefix a flush.

### Stick 26 runs the ordinary teapot, then SAM, then the ordinary teapot

The selftest ran SAM first. Stick 26 runs the ordinary teapot, then SAM, then the ordinary teapot again, so a stale VMID 1 translation has to survive the ring flush. Stage U stays in the stick 25 order, with the HDP probe first and C1 last. Not booted.

### The ring flushes VMID 1 when the page table changes

Stick 25's HDP probe wrote eight words through the BAR and read them back through the carveout, at once and after `sfence`. The carveout saw every write. B1, B2 and B5 still missed, A2 still hung, and the normal teapot still read zeros from GTT while `pixel-vram` was the right colour. That refutes the HDP explanation. The carveout window stays, because that is how Linux maps an APU.

The misses are a stale VMID 1 translation. One VMID is shared, and stage U runs after both teapots. Every failing address is one RADV had just mapped. The CPU walk shows the new page-table entry. The GPU still uses the old one. A write into a freed page misses. An indirect buffer fetched from a freed page hangs. SAM runs first, with nothing stale, and its pixels match. The normal run remaps the same virtual addresses. GTT gets new physical pages, so the GPU writes into SAM's freed pages and the CPU reads zeros. VRAM comes back from the same allocator, so a stale translation still hits the right page.

A user job now starts with the switch from M5 when `tlb_seq` has moved: pipeline sync, the page-table base, invalidate plus wait, and `PFP_SYNC_ME`. That is 31 dwords and does not write a PASID. Every successful `r5_gfx9_vmid1_map` raises the sequence, and a cleared PTE is an unmap. There is no per-client VMID allocator. The K sequence is unchanged. Host test only. Not booted.

### VMID 1's MMIO flush uses engine 17

`r5_gfx9_vmid1_flush` wrote `VM_INVALIDATE_ENG0_REQ`. Linux `gmc_v9_0_flush_gpu_tlb` uses engine 17 for that MMIO path, and engine 0 belongs to the GFX ring. The K sequence already invalidates on engine 17 and is unchanged: the same stop order, page-table base, PTE flags, invalidate word and ring-index formula. Host test only. Not booted.

### VMID 1 reads and writes VRAM through the carveout

Linux 6.12 `gmc_v9_0_mc_init` sets `aper_base` to the PCI BAR, then on an x86_64 APU replaces it with `get_mc_fb_offset()`. `amdgpu_ttm_init` maps that with `ioremap_wc`. `amdgpu_device_flush_hdp` returns at once on such an APU, which is why Linux never flushes the HDP there. `amdgpu_vm_cpu_commit` still calls it after a page-table update. `nbio_v7_0` remaps `HDP_MEM_COHERENCY_FLUSH_CNTL`; the APU path does not reach that write.

R5's fixed K sequence still uses the PCI BAR window. Every VMID 1 path now uses a second window at `MC_VM_FB_OFFSET << 24`, write combining: page-table pages, user VRAM buffers, stage pages and the VRAM readback. On the 5625U the register is `0x810`, so the base is `0x810000000`. The UEFI map reserves `0x80e300000`–`0x830000000`. That base sits inside the reservation. The window length is the visible BAR (`0x10000000` on stick 24), which is the part the pool allocates from. The real reservation from the base to `0x830000000` is 512 MiB. `CONFIG_MEMSIZE` stays ignored.

Stick 25's stage U starts with an HDP probe: eight words written through the BAR, read back through the carveout at once and again after `sfence`. Then B1, B2, B3, B5, A2, A1, A3, A8, A7, A4, A5, A6, and C1 last. Not booted.

### Geen WC-MTRR als PAT aan staat

Met PAT zet de kernel geen WC-MTRR meer, alleen de PAT-bits, zoals Linux. Dit geldt voor alle gebruikers, ook met de GPU uit. Getest op sticks 19–24 en in QEMU. De wijziging is `distro/kernel/src/system/kernel/arch/x86/arch_vm.cpp` (`82cd27fbc8`) en blijft.

`update_mtrrs()` slaat een write-combining bereik over, bij het verzamelen en bij het vullen van de registers. `set_mtrrs()` draait daarna nog wel en herschrijft de bestaande MTRRs op elke CPU. Weg is het WC-register, niet die aanroep.

De Y1-tekst bij stick 22 beschreef die skip als Haiku. Het is R5’s eigen patch. Haiku programmeert voor zo’n bereik wel een variabel MTRR.

### The render node stays unpublished until the GPU steps are on

`/dev/gpu/radeon_hd/0` is published only when `gfx9_kernel`, `gfx9_irq` and `gfx9_gart` are all true. Without that file, or with any of the three off, the node does not exist. RADV then finds no device and the Vulkan loader prints no error, as on Linux without amdgpu. Stick 24 boot 2 still had the node, so every Vulkan start printed `failed to initialize device` and a loader `ERROR` before llvmpipe. Host test only. Not booted.

### M4, experimenteel en standaard uit

The GPU path stays off unless the radeon_hd settings name it. With no `radeon_hd` settings file, stick 24's second boot on the 5625U reached the desktop: Tracker and Deskbar started, and Sign in finished with no error. The ring line is `GFX9 ring off`. Boot 2's own syslog, after the second `Welcome to the Haiku boot loader!`, has no `refuse`, `gpu lost` or `vm fault`. The same file still holds boot 1's `gpu lost` lines above that banner. `vulkaninfo` lists one device, llvmpipe. RADV does not initialise (`AMDGPU_INFO_ACCEL_WORKING = 0`) and is not in that list. Both teapots then draw through Lavapipe and print `pixels ok`.

What works on the GPU: the SAM path draws pixel-exact on the 5625U, sticks 22, 23 and 24. The known problem is the normal path. On stick 24 boot 1 it drew the teapot into VRAM (`pixel-vram 192 192 853b16ff`) and the GTT readback was all zeros. The suspected cause is that the CPU writes VRAM through the PCI BAR and never flushes the HDP. The fix is a separate change. No What's new, and the build number stays.

### Stick 24 boot 1 on the 5625U

Logs are `generated/boot-5625u-24/`. The settings file on that boot is the six lines plus `gpu_debug true`. U2b-n was ok. B1 missed, B2 missed, B3 wrote `deadbeef`, B4 copied the GTT page, and B5 missed. A2, a VRAM indirect buffer at `0xffff800100000000`, hung at 5000 ms with CP `84008600` and the fence still on 44. A1 through C1 did not run.

VulkanTeapot (sam) printed `pixels ok`, and `pixel-vram 192 192 853b16ff`. VulkanTeapot printed `pixels MISMATCH`, every GTT sample `00000000`, and `pixel-vram 192 192 853b16ff`. Not a second boot.

### Stick 24: stage U walks the known-good steps first

Stick 23 hung on `u4b-pair` before the later addresses ran. The page-table walk of `0xffff800000001000` was right at every level, so that step is no longer first. Stage U still starts with U-self, U2a-n, U2a-f and U2b-n. Group B then writes or copies with the indirect buffer at a fresh low address: B1 VRAM `0xffff800000041040`, B2 GTT at that address, B3 VRAM `0xffff800000001040`, B4 a `DMA_DATA` read of the GTT page at `0xffff800000041000`, B5 the same read of the VRAM page. Group A fetches a VRAM indirect buffer from A2 `0xffff800100000000`, A1 `0xffffffffffbfc000`, A3 `0xffff808000000000`, A8 `0x01000000`, A7 `0x00100000`, A4 `0xffff8000c0000000`, A5 `0xffff800040000000`, then A6 `0xffff800000200000`. C1, the stick 23 pair at `0xffff800000001000`, is last. A miss continues. A busy command processor at 5 seconds stops the rest.

VulkanTeapot `--selftest` still copies the colour image into the host-visible readback. When the device offers a `DEVICE_LOCAL | HOST_VISIBLE` type it also copies into that memory and prints `pixel-vram 192 192` next to the GTT samples. B2 and B4 do not exercise the shader cache read of the 16 KiB upload buffer. If those two pass and the ordinary teapot stays black, that path is still open.

The PSP trusted-memory region is VRAM offset `0xc00000`, 4 MiB. `SETUP_TMR` uses MC `0xf400c00000`, which is `FB_LOCATION` `0xf400` shifted 24 plus that offset. The pool on this branch is still the BAR minus the boot picture. The boot that printed `pool 0x7e9000+0xf817000` therefore includes `[0xc00000, 0x1000000)`. This branch does not skip that hole. The discovery region is 10 KiB ending 64 KiB below the end of VRAM, so it sits outside a 256 MiB BAR when the card has more VRAM. `fw_vram_usage` is not read from ATOM. Stage U takes fresh pages from that same pool.

RADV's 32-bit range is the first 4 GiB of the high range (`address32_hi` `0xffff8000`). libdrm starts the 64-bit high allocator at `0xffff800100000000`. The command processor is not given a separate limit in this tree: `CP_IB1_BASE_HI` keeps the upper 16 bits of a user indirect buffer, and the page tables cover the full 48-bit range. Whether a fetch from `0xffff8000…` is refused by the hardware, or only avoided by RADV, is what A4 against A2 is for. A4 hangs with A2 ok would match a command-processor rule. A6 hanging with A4 and A5 ok would be the first 2 MiB only. B3 failing as well would be any access to that page, not only the fetch. B2 failing while B1 is ok would be GTT data in that region.

The AGP aperture is unchanged. The boots print `k2 agp bot 00000000 top 00000000`, and that pair is the window `0`–`0x1000000` because `MC_VM_AGP_TOP` is inclusive and the unit is 16 MiB. Linux writes the aperture off when nothing uses it. This register stays in the fixed K sequence. A7 sits inside that window and A8 sits just above it. If A7 hangs and A8 is ok, the aperture is the suspect.

`jam -q @r5-raw` finished at 15:52 Europe/Amsterdam on 7 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths`, `ok egl vendor` and `mesa_exit=0`. The raw image is `/home/nickr/r5os/r5-stick24-m4.image`, 2147483648 bytes, sha256 `0091fcb7050e6226b166b1c21c744ece693bdd609675dfb998c83e1f47542a5d`. The stick file is the anyboot from 6 Nov 2026, 21:11 Europe/Amsterdam, with that image as the BeFS partition. The settings are the six lines plus `gpu_debug true`. It is 2156724224 bytes, sha256 `48d53127d18b4df2dd37c073b7c7e5a063122f02f91ae8feb5926d89807b3c72`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 15:53 to 15:56 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The device hash matched at 15:57. Disk 0 was not opened. Not booted. The K sequence, the empty-leaf fill, and the cache flush at submit are unchanged.

### Tracker opens folders in the same window

Haiku Tracker opens each folder in a new window by default. In R5, "Single window navigation" and "Show navigator" are now on by default: a double-clicked folder replaces the view in the same window, and the Back, Forward, Up and location bar are shown. `distro/desktop/src/kits/tracker/TrackerDefaults.h` is a copy of Haiku `src/kits/tracker/TrackerDefaults.h` (MIT header kept). Only `kDefaultSingleWindowBrowse` and `kDefaultShowNavigator` change, marked as an SPDX snippet. This is the factory setting: it applies to every account that has no saved Tracker setting, and to Defaults in Tracker preferences. An account that already saved `TrackerSettings` keeps its own choice. The separate Tracker preferences can still turn both off. The copy on main started with a stray line `90510b4af9`, which the compiler rejected, so that line is removed. Jammed in the stick 24 image. Not booted.

### GPU log settings are read once, and a dump does not eat the error budget

`gpu_debug` and `gpu_selftest` were read from the settings file on every call, including every submit. `r5_gpu_init` now reads both once. A later call uses those values.

An error still counts as one of 32 events in a boot. A PM4 dump is one event and then at most 64 lines. The next fault line still prints. The ring-buffer once-line uses `R5_ONCE_RB`. A second once-line takes the next id.

`kernel bo domain` in `libdrm-r5` is printed only when `gpu_debug` is on. The cache flush at submit is unchanged. The K sequence is unchanged. Host test only. Not booted.

### Stick 23: the paired high page hung, and the empty leaf reads 0x10

Logs are `generated/boot-5625u-23/`. The settings file is the six lines plus `gpu_debug true`. Stage P, through `p33 IB24 ok 1 ms`, ran before the teapots. No fix in this commit.

U-self stored `51550000` through `51550007` and read the same eight words through the page and through a second mapping. The cached GTT page is physical `000000002301e000`. The VRAM page is physical `0000000811096000`.

| Step | Result | Page-table words |
|---|---|---|
| U-self GTT | equal, both mappings | not printed |
| U-self VRAM | equal, both mappings | not printed |
| U2a-n | ok, 1 ms, seq 37 seen 37, word `deadbeef`, CP 0, dest `000000002301e000`, PAT 0 | L3 `000000081109e001`, L2 `000000081109f001`, L1 `00000008110a0001`, L0 VRAM `0600000811096071`, L0 GTT `000000002301e077` |
| U2a-f | ok, 1 ms, seq 38 seen 38, word `deadbeef`, CP 0, dest `000000002301e000`, PAT 0 | same four levels and the same two L0 words |
| U2b-n | ok, 1 ms, seq 39 seen 39, word `deadbeef`, CP 0, dest `0000000811096000`, PAT 4 | same L3–L1, L0 GTT `000000002301e077`, L0 VRAM `0600000811096071` |
| u4b-pair | hang, 5000 ms, seq 40 seen 39, word 0, CP `84008600`, dest `00000008110a1000`, PAT 4 | L3 `000000081109b001`, L2 `000000081109c001`, L1 `000000081109d001`, L0 IB `0600000811096071`, L0 next page `06000008110a1071` |
| u-top `0xffffffffffbfc000` | not run | |
| u-radv `0xffff800100000000` | not run | |
| u-257 `0xffff808000000000` | not run | |
| u-pdb1 `0xffff800040000000` | not run | |
| u-pdb0 `0xffff800000200000` | not run | |
| u-low0 `0x100000` | not run | |
| u4b `0xffff800000001000` | not run | |

Both pages of `u4b-pair` are valid VRAM entries. The indirect-buffer words on the CPU are `c0033700 00100500 00002040 ffff8000 deadbeef ffff1000 ffff1000 ffff1000`. `CP_IB1` shows `0000800000001000`. Size and offset are 0. `fault` is 0. The series stopped. The variable MTRRs are the same before and after, and none of the types is 1.

The stage walk never printed an empty directory entry, so bit 54 was not observed. The leaf of an address the command processor did report was `0000000000000010`. After the hang, `fence timeout` and `gpu lost` both show `ib 0000800000001000` and `pte 0000000000000010`. That is the empty-leaf value from Z0. The PTE of the full address `ffff800000001000`, printed on the `u4b-pair` line, stays `0600000811096071`. Mapping the next page did not make this step pass.

Both teapots reached `vkQueueWaitIdle 0` on RADV Renoir before stage U. The readback line is type 2, flags `00000006`, heap 0, 589824 bytes, on both runs. SAM pixels are `pixels ok`: `(24,24)` and `(192,80)` are `262e38ff`, `(192,192)` is `853b16ff`, `(192,134)` is `a64a1cff`, `(90,192)` is `873c17ff`, `(280,192)` is `692e11ff`, exit 0. The normal run is `pixels MISMATCH`. All six samples are `00000000`, exit 2.

`gpu_debug` printed one `va map` line per map. Domain 1 is VRAM and domain 2 is GTT. The two runs use the same addresses. The domains differ on six of them:

| VA | Bytes | SAM domain | Normal domain |
|---|---|---|---|
| `ffff800100000000` | 4096 | 2 | 2 |
| `ffff800100001000` | 81920 | 1, then 1 again | 2, then 2 again |
| `ffff800100015000` | 4096 | 1 | 2 |
| `ffff800100020000` | 589824 | 1 | 1 |
| `ffff8001000b0000` | 1052672 | 1 | 1 |
| `ffff800000000000` | 262144 | 1 | 1 |
| `ffff8001001c0000` | 49152 | 2 | 2 |
| `ffff8001001d0000` | 40960 | 2 | 2 |
| `ffff8001001e0000` | 589824 | 2 | 2 |
| `ffff800000040000` | 16384 | 1 | 2 |
| `ffff800100270000` | 81920 | 1 | 2 |
| `ffff800100284000` | 81920 | 1 | 2 |
| `ffff800100298000` | 81920 | 1 | 2 |

The 589824-byte readback is domain 2 at `ffff8001001e0000` on both runs. The first 2 MiB of the high range holds the 262144-byte buffer at `ffff800000000000` as domain 1 on both runs. The normal run also puts a 16384-byte GTT buffer at `ffff800000040000`. The SAM run puts that buffer in domain 1. Each run then submitted `ffff800100284000` (24 dwords) and `ffff800100001000` (752 dwords).

After the hang the userspace indirect-buffer stage still ran. `R5_GPU_SELFTEST` returned 0. The errno beside it is `-2147483637`.

### Stick 23 fills empty page-table entries the way Linux does

Z0. Linux 6.12 `amdgpu_vm_pt_clear` (`amdgpu_vm_pt.c`) fills a new leaf table with `AMDGPU_PTE_EXECUTABLE` (bit 4, `0x10`) and an empty directory entry with `AMDGPU_PDE_PTE` (bit 54). `amdgpu_vm_pte_update_flags` writes that same `0x10` when a PTE is not valid and not PRT. `gmc_v9_0_get_vm_pde` adds nothing else while `translate_further` is off. R5 was storing `0`. A new VMID 1 leaf is now `0x10`, a new directory page is bit 54, and an unmap writes `0x10`. A PRT entry is left as it is. A directory entry counts as a table only when `VALID` is set and bit 54 is clear. A lookup counts as mapped only when the leaf has `VALID`. VMID 0 and the K2 table are unchanged. The host test printed `ok gpu api 1.0 walk`, including a fresh directory entry of bit 54, an unmap that reads back `0x10`, a second map of the same page, and a PRT entry that a clear does not overwrite.

Z1, from the sources, before this image.

1. The stage reads the four entries of each bisect address, and of the next page, through a fresh `map_physical_memory` of that table page. The log line is `L3` through `L0`, the VRAM offset of the table page, and the raw word. The kernel window is write-combined, so that read is not the pointer kept in `sVm`.
2. `vm_page_alloc` is the same bump as the ring, the IH ring, the K2 table, the dummy page and the CSIB page (`kvram` in `gfx9_k12.cpp`). The cursor only moves forward, so those pages do not overlap each other. The CSIB log address `0xf401000000` is `radeon_gfx9_mc_addr` of that one page, not a second copy. Linux `amdgpu_ttm_reserve_tmr` and `fw_vram_usage` reserve the discovery and PSP ranges at the top of VRAM. This pool does not subtract those ranges (REVIEW-26 P1b). The page tables are the next 4 KiB pages after the earlier bump, at the low end of the pool, not at that top. No K register changes for this.
3. `gpu_bo_release` unmaps every range of the buffer and flushes VMID 1. A parked buffer keeps its entries until its last sequence has retired. After a teapot that reached `vkQueueWaitIdle`, the first 2 MiB is the cleared value, not the RADV mapping. The stick log shows the four words after those teapots and before the submit.
4. `amdgpu_vm_pt_create` and `amdgpu_vm_pde_update` do not special-case the first PDB0 or PDB1 of the high range. The clear is the same for every entry. Nothing else in `gmc_v9_0_get_vm_pde` runs for GC 9.3 with `translate_further` off.

Z2. Stage U keeps U-self, U2a-n, U2a-f and U2b-n, then `u4b-pair` (VRAM at `0xffff800000001000` with the next page mapped), then VRAM at `0xffffffffffbfc000`, `0xffff800100000000`, `0xffff808000000000`, `0xffff800040000000`, `0xffff800000200000`, low `0x100000`, and U4b alone. `gpu_debug` prints `va map` with the address, the size and the domain. The `clflush` at submit stays.

`jam -q @r5-raw` finished at 13:28 Europe/Amsterdam on 7 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths`, `ok egl vendor` and `mesa_exit=0`. The raw image is `/home/nickr/r5os/r5-stick23-m4.image`, 2147483648 bytes, sha256 `b5c7feeea0595f9d233db568448ba2160a6654d55663a61b8f897a74b89b054b`. The stick file is the anyboot from 6 Nov 2026, 21:11 Europe/Amsterdam, with that image as the BeFS partition. The settings are the six lines plus `gpu_debug true`. It is 2156724224 bytes, sha256 `2636976ed935187dd7c9e649a8fdb8d0e033c3f6d1826877309cea265c3aaf8d`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 13:29 to 13:33 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The device hash matched at 13:33. Disk 0 was not opened. Not booted.

### Stick 22: the cached read landed, and the high VRAM step hung

Logs are `generated/boot-5625u-22/`. The settings file is the same six lines. Stage P, through `p33 IB24 ok 1 ms`, ran before the teapots. No fix in this commit.

U-self stored `51550000` through `51550007` and read the same eight words through the page and through a second mapping. The cached GTT page is physical `00000000226eb000`. The VRAM page is physical `0000000811096000`.

| Step | Result |
|---|---|
| U-self GTT | equal, both mappings, PAT not printed on this line |
| U-self VRAM | equal, both mappings |
| U2a-n | ok, 1 ms, seq 37 seen 37, word `deadbeef`, CP 0, dest `00000000226eb000`, PAT 0 |
| U2a-f | ok, 1 ms, seq 38 seen 38, word `deadbeef`, CP 0, dest `00000000226eb000`, PAT 0 |
| U2b-n | ok, 1 ms, seq 39 seen 39, word `deadbeef`, CP 0, dest `0000000811096000`, PAT 4 |
| U4b | hang, 5000 ms, seq 40 seen 39, word 0, CP `84008600`, dest `0000000811096000`, PAT 4 |
| U2e, U2f, U2d, U2g | not run |
| U2l, U2b, U2b-f, U1, U4, U3, U2, U5 | not run |

U2a-n is a VRAM indirect buffer and a fresh cached GTT destination, read without `clflush`. U2a-f is that read with `clflush`. U2b-n wrote a cached GTT indirect buffer without `clflush`, and the GPU wrote `deadbeef` into VRAM. The eight indirect-buffer words of U4b were present on the CPU (`c0033700 … deadbeef`). `CP_IB1` shows `0000800000001000` for the buffer at `ffff800000001000`. Size and offset are 0. The page-table entry of the full address is `0600000811096071`. `fault` is 0. The series stopped. The watchdog then printed `gpu lost`. The userspace indirect-buffer stage still ran and printed `fence timeout` and `gpu read 00000000`. `R5_GPU_SELFTEST` returned 0. The errno beside it is `-2147483637`.

The variable MTRRs are the same before and after stage U. Cap `0000000000000508`, count 8. Register 0 is base `00000000ff000005`, mask `0000ffffff000800`. Register 1 is base `0000000000000006`, mask `0000ffff80000800`. Register 2 is base `0000000080000006`, mask `0000ffffc0000800`. Register 3 is base `00000000c0000006`, mask `0000fffff0000800`. Register 4 is base `00000000cf000000`, mask `0000ffffff000800`. Registers 5, 6 and 7 are zero. None of the types is 1.

Both teapots reached `vkQueueWaitIdle 0` on RADV Renoir. The Vulkan readback line is still type 2, flags `00000006`, heap 0. The buffer is 589824 bytes. The kernel used domain 2 for that size with requested flags `00000004` and used flags `00000000`, snooped 1. libdrm printed `kernel bo domain 2 flags 00000000 bytes 589824`. A VRAM buffer of the same size stayed domain 1, flags 0, snooped 0.

SAM pixels are `pixels ok`: `(24,24)` and `(192,80)` are `262e38ff`, `(192,192)` is `853b16ff`, `(192,134)` is `a64a1cff`, `(90,192)` is `873c17ff`, `(280,192)` is `692e11ff`. The normal run is `pixels MISMATCH`. All six samples are `00000000`.

### Stick 22 drops write-combined RAM

Y1 read the sources this image builds and described the PAT skip as Haiku. That skip is R5's own patch in `distro/kernel/src/system/kernel/arch/x86/arch_vm.cpp` (`82cd27fbc8`). Haiku programs a variable MTRR for a write-combining RAM range. The rest of this path is Haiku. `vm_set_area_memory_type()` (`src/system/kernel/vm/vm.cpp`) sets the area type and calls `ProtectArea`, which rewrites every page-table entry, then `arch_vm_set_memory_type()`. On x86 that records a range of the area's physical base and size and rebuilds the variable MTRRs. For `B_WRITE_COMBINING_MEMORY`, `MemoryTypeToPageTableEntryFlags` sets only `X86_64_PTE_PAT` when `x86_use_pat()` is true, which is PAT index 4. The same function returns 0 for write-back. The R5 patch in `update_mtrrs()` skips a write-combining range when PAT is on, both while collecting ranges and while emitting registers, so that range is not a variable MTRR. `set_mtrrs()` still runs and calls `disable_caches()` then `enable_caches()` on every CPU: CR0 cache-disable, `wbinvd`, a global TLB flush, the register write, `wbinvd` again, caches back on. `wbinvd` writes dirty lines back. It does not drop them. `delete_area()` calls `arch_vm_unset_memory_type()`, which removes the recorded range and rebuilds the MTRRs the same way.

Stick 21's page `0x2d037000` was a 4096-byte GTT area. With PAT on, the recorded range is base `0x2d037000`, size `0x1000`, and no variable MTRR covers it. The boot write-back MTRR is the one that still covers that RAM. A power-of-two WC MTRR of that page would be base `0x2d037000` size `0x1000` only if PAT were off and `add_mtrrs_for_range` ran. This image does not do that. Linux `set_memory_wc()` / `set_pages_array_wc()` (`arch/x86/mm/pat/set_memory.c`) changes the PAT bits of the pages and flushes those lines. It does not add a variable MTRR for RAM. TTM uses that for `ttm_write_combined`. R5 already has the PAT-only skip for a write-combining RAM range. The stick 21 read was still wrong through the same pointer, before the GPU ran, so the write-combined CPU mapping of RAM stays off until that is understood. The variable-MTRR list is printed before and after stage U so a boot can show whether it moved.

`R5_GPU_BO_WC` is still accepted. No RAM area is given a write-combined memory type. Every GTT page is cached and `SNOOPED`. That is Linux `amdgpu_bo_support_uswc()` false (`amdgpu_object.c`). The `clflush` before a GTT indirect buffer is submitted stays. Stage U on this stick is U-self, U2a-n, U2a-f, U2b-n, then the high addresses with cached GTT, then U2l and the older steps. There is no write-combined step and no `-lx` step. `BO_CREATE` prints the domain, the requested flags and the flags that were used. libdrm prints `kernel bo domain` with those used flags, which is the teapot readback's buffer as well as the others.

`jam -q @r5-raw` finished at 12:38 Europe/Amsterdam on 7 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths`, `ok egl vendor` and `mesa_exit=0`. The raw image is `/home/nickr/r5os/r5-stick22-m4.image`, 2147483648 bytes, sha256 `3b1b3aa53dc755fcc6d9507f5e47c8a33c7e98367f414b39296c4fa3e007ae4f`. The stick file is the anyboot from 6 Nov 2026, 21:11 Europe/Amsterdam, with that image as the BeFS partition and the same six settings as stick 21. It is 2156724224 bytes, sha256 `b981ebd13e80072b143b62b8e61f2317aa7f8f32f8b26224fac671cef3ec6b19`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 12:40 to 12:43 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The device hash matched at 12:44. Disk 0 was not opened. Not booted.

### Stick 21: U2c hung, so the cached-read steps did not run

Logs are `generated/boot-5625u-21/`. The settings file is the same six lines as stick 20. Stage P, all 33 steps, printed `ok 1 ms` before the teapots. Both teapots reached `vkQueueWaitIdle 0` on RADV Renoir. The readback buffer is type 2, flags `00000006`, heap 0, on the SAM run and on the normal run. `00000006` is host-visible and host-coherent. The device-local bit is not set.

SAM pixels are `pixels MISMATCH`. Five of the six samples are the background `262e38ff`. `(192,192)` is `773514ff`. The normal run is also `pixels MISMATCH`. `(192,192)` is `00000000`. The other five are non-zero, with alpha `97` to `9b`.

Stage U then stopped on its first step. `u2c hang 5000 ms seq 37 seen 36 word 00000000 cp 84008600 phys 00000008110a1000 pat 4`. The fence did not land and `CP_STAT` stayed busy. The indirect buffer is `00007ffffffb3000`, physical `000000002d037000`, PTE `000000002d037073`. The eight dwords read back as zero. `CP_IB1` size and offset are 0. `fault` is 0. The watchdog then printed `gpu lost`. `seen` was still 36. No fix in this commit.

| Step | Result |
|---|---|
| U2c | hang, 5000 ms, CP `84008600`, seen 36 of sequence 37, word 0, PAT 4 |
| U4b | not run |
| U2e | not run |
| U2f | not run |
| U2d | not run |
| U2g | not run |
| U2a | not run |
| U2a-f | not run |
| U2a-n | not run |
| u2a-sh-lx | not run |
| u2a-f-sh-lx | not run |
| u2a-ctx-lx | not run |
| u2a-f-ctx-lx | not run |
| U2l | not run |
| U2b | not run |
| U2b-f | not run |

Boot still has `SH_MEM_CONFIG` `00001018` and `VM_CONTEXT1_CNTL` `007ffe07`. The `-lx` writes did not happen. After the hang the userspace indirect-buffer stage still ran and printed `fence timeout`. `R5_GPU_SELFTEST` returned 0. The errno beside it is `-2147483637`.

### Stick 21 measures the cached read, on its own page

Stick 20's U2a was a miss, not a hang. The log says `u2a timeout 5000 ms` with `cp 00000000`, the kernel fence equal to the ring pointer, and `seen 38`. The CPU still read 0. The series stopped there, so the high-address steps never ran. The destination was the same virtual address and the same physical page (`0x22ff4000`) as the U2c indirect buffer that had just been deleted. That buffer was write-combined. U2a mapped it cached and snooped.

X1, against Linux 6.12 (`gfxhub_v1_0_init_tlb_regs`, `gc_9_0_sh_mask.h`, `vega10_enum.h`) and the 6 Nov 2026 watch file `watch-2-after-preamble.txt`. From the logged prior value `0x2501`, Linux's read-modify-write of `MC_VM_MX_L1_TLB_CNTL` is `0x3d59`. `ATC_EN` is 1, `MTYPE` is UC (3), and `ECO_BITS` is left at `0xA`. That register matches. `VM_L2_CNTL` `0x80603`, `VM_L2_CNTL2` (the invalidate bits read back 0), `VM_L2_CNTL3` `0x80130009` and `VM_L2_CNTL4` `0x1` match the watch. `VM_L2_CNTL4` is a saved read-modify-write in R5 and a default of `0xc1` with bits 6 and 7 cleared in Linux; the value on this machine is the same. The fence word `0x00238514` matches `gfx_v9_0_ring_emit_fence` without `EOP_TC_NC_ACTION_EN`.

Two registers differ, both already the shipped choice. `SH_MEM_CONFIG` is `0x1018` for VMID 1 (unaligned, retry disabled). Linux `gfx_v9_0_constants_init` writes `0x18` when `gmc.noretry` is 0, which this watch shows for VMID 0. `VM_CONTEXT1_CNTL` is `0x007ffe07`. The watch reads `0x007ffe87`, retry on. Stage U writes the Linux value for those two, flushes, runs U2a and U2a-f, and writes R5's value back. The boot path and the K sequence stay as they are. `VM_CONTEXT0_CNTL` `0x007ffe01` is not the stage VMID.

`vm_set_area_memory_type` sets the area type and `ProtectArea` rewrites every page's PTE from it, so a write-combined GTT object gets the PAT type on each page. The MTRR entry is one span from the first physical page, and the existing path skips that span when it covers the write-back boot range. `delete_area` drops the range when the type is not 0. A new area of that page starts as write-back. Linux `amdgpu_bo_support_uswc()` false is an option that ignores `CPU_GTT_USWC`. It stays an option until a boot shows the snoop.

The stage line prints the sequence, the seen fence, the word, `CP_STAT`, the destination physical page, and the CPU PAT index of that line. Write-back is 0. Haiku's write-combining PTE, with PAT, is index 4. Each step uses a virtual address no earlier step used. U2d keeps `0xffff800000000000`. U4b is the next page. U2g has its own high buffer, one page after U4b, and the high VRAM page. U2a-n is allocated before any write-combining stage page and held until its turn. U2l is the five-dword `WRITE_DATA` of `gfx_v9_0_ring_test_ib`, poisoned with `0xCAFEDEAD`, read without `clflush`. A miss continues. A busy CP at 5 seconds, or the device already lost, stops the series. VulkanTeapot prints the readback type, its flags, and the heap for a self-test run.

`jam -q @r5-raw` finished at 11:50 Europe/Amsterdam on 7 Nov 2026, `jam_exit=0`, and updated 1142 targets. The same run printed `mesa_packages_ok`, `ok package paths`, `ok egl vendor` and `mesa_exit=0`. The raw image is `/home/nickr/r5os/r5-stick21-m4.image`, 2147483648 bytes, sha256 `36da2dc8ac95e2efa0590d2a329c02aea83816add927fe856a91068a043f69ff`. `vulkanteapot-1.0.0-1` was rebuilt so the self-test prints that readback line, and the package has no `/home/nickr`. The stick file is the anyboot with that image as the BeFS partition and the same six settings as stick 20. It is 2156724224 bytes, sha256 `ec227c826917b5acfaca7d28d319c89ba522a66ac56062cf9ee655a3a9da267e`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 11:55 to 11:58 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The device hash matched at 11:59. Disk 0 was not opened. Not booted.

The 6 Nov 2026 capture grep does not show whether AMD-Vi was present. The host walk shows the software slots. It does not show what the hardware did.

### Stick 20: U2a is the first miss

The image is the 09:26 raw image, sha256 `695011c00b26791a8ee5e1e7f1056fbf7925079c1aabd0342548c86fdb75b551`, with the same six settings as stick 19. The stick file sha256 is `1056e1a2d8bcd575837af3edcf8cab6e0116209eae8c1bd92dc52e7bab06c450`. Logs are `generated/boot-5625u-20/`.

U2c wrote `u2c ok 1 ms`. U2a wrote `u2a timeout 5000 ms`, with no fault, dest PTE `0000000022ff4077` (system, snooped, MTYPE_NC) and the CPU still reading 0. U2b, U4b, U2e, U2f, U2d, U1, U4, U3, U2 and U2g did not run. That is the cached low GTT write, not the high range. The PTE matches `gmc_v9_0_get_coherence_flags` as already coded. The log does not print U2a's sequence next to `seen 38`, so it does not say whether the fence retired. No image was built for stick 21. The next boot has to print that sequence, then `clflush` the destination and read it again.

SAM: `pixels MISMATCH`. `(192,192)` `853b16ff` and `(192,134)` `a64a1cff` match stick 19. `(90,192)` is `6b2f12ff` and `(280,192)` is `262e38ff`. The normal run is also `pixels MISMATCH`, and every sampled pixel is non-zero (`(192,80)` `e0769bc5`). The later userspace IB at `0x800000000000` timed out and the watchdog printed `gpu lost`.

### U2d changes only the indirect-buffer address

U2d kept two differences from U2c: the indirect buffer at `0xffff800000000000`, and a write to the high VRAM page. The destination is now the low VRAM page, the same one U2c writes. U2g is a new last step: that same high buffer, writing the high VRAM page. The run still stops at the first hang. The fixed K sequence is unchanged.

`jam -q @r5-raw` finished at 09:26 Europe/Amsterdam on 7 Nov 2026, `jam_exit=0`, and updated 8351 targets. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The raw image is 2147483648 bytes, sha256 `695011c00b26791a8ee5e1e7f1056fbf7925079c1aabd0342548c86fdb75b551`. The packages match `distro/packages/x86_64`: `libdrm` `ed2ea0158a19d8d408768567799e037d5880663e384956b2aea598bdadb61783`, `mesa` `295e7d641927876bc63d82ae620867cf2f6b95d4c950b26ed97e00b4f51e10ec`, `mesa_radv` `06e3de76ec49cf7e84cdc302dac3de6930bd7d772fbce23a988c2937647b157e`, `vulkanteapot` `cf78f6d7244203690652e5af0648707ce4eba11c51bd156953e92852822fba7a`. None of those four contains `/home/nickr`. `radeon_hd` contains `vmid1 fail ring`, `vmid1 ptb`, `u2e`, `u4b`, `u2f`, `u2d` and `u2g`. Not booted. No stick.

### Image with the next stick's stages

`jam -q @r5-raw` finished at 23:56 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`, and updated 8351 targets. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The raw image is 2147483648 bytes, sha256 `3d4960834a9adae35372d798544899b100c8a1a4b7dfe3677bf235212bf4fd18`. The packages in that image match `distro/packages/x86_64`: `libdrm` `ed2ea0158a19d8d408768567799e037d5880663e384956b2aea598bdadb61783`, `mesa` `295e7d641927876bc63d82ae620867cf2f6b95d4c950b26ed97e00b4f51e10ec`, `mesa_radv` `06e3de76ec49cf7e84cdc302dac3de6930bd7d772fbce23a988c2937647b157e`, `vulkanteapot` `cf78f6d7244203690652e5af0648707ce4eba11c51bd156953e92852822fba7a`. None of those four packages contains `/home/nickr`. `radeon_hd` contains `vmid1 fail ring`, `vmid1 ptb`, `u2e`, `u4b`, `u2f` and `u2d`. `libvulkan_radeon.so` has no undefined `ioctl`. Login contains `r5-gpu-selftest`, and the image contains that program. Not booted. No stick.

### Log lines behind the settings file

Errors stay on, and stop after 32 in a boot: a refusal, the syncobj limit, `gpu lost` with its dump, and a non-EOP interrupt. `gpu_debug true` (default off) prints `submit ib va`, the per-call lines, and a successful translator ioctl. `gpu_selftest true` still prints the stage lines. `rb num` is once per boot. The fixed K sequence is unchanged. The host test printed `ok gpu api 1.0 walk`. The first image build of the high-address check failed: `r5_gpu.cpp` called `r5_vm_va_fits` without including `r5_vm.h`. That include is in. The image that contains it is the section above.

### High virtual address, checked on paper

The nineteenth stick hung on write-combined GTT at `0xffff800000000000` and ran the same kind of buffer at a low address. The page-table walk for that address, for `0xffff800000200000`, for `0xffff800100000000`, and for the last high page is the same for GTT and VRAM apart from the page address and the SYSTEM, SNOOP, and MTYPE bits. A canonical address and the same address masked to 48 bits select the same slots. Adding the filled byte count does not wrap those pages, and an address inside the 48-bit hole is rejected. Linux 6.12 `amdgpu_gmc.h` starts the high range at `AMDGPU_GMC_HOLE_END` (`0xffff800000000000`) and does not reserve that first page. `gmc_v9_0_get_vm_pde` adds no flags when translate-further is off, which it is on this GPU. The 6 Nov 2026 capture grep does not show whether AMD-Vi was present. The host walk shows the software slots, not what the hardware did. The next stick runs U2c, U2a, U2b, U4b, U2e, U2f, then U2d, and stops at the first hang. Not booted.

### Write-combined GTT for the command buffers

Stick 18 drew the SAM teapot and left the teapot without SAM black. RADV puts those command buffers in GTT with `CPU_GTT_USWC`. Every GTT buffer was mapped cached and snooped, and the `clflush` at submit does not cover a chained buffer.

`GEM_CREATE` now copies `CPU_GTT_USWC` onto `R5_GPU_BO_WC`. A GTT buffer with that flag is `B_WRITE_COMBINING_MEMORY` on the kernel area and on the user clone. With PAT the page type is the PTE: the range overlaps the write-back MTRR and is not programmed as another MTRR. The page-table entry is `MTYPE_NC` without `SNOOPED`. A cached GTT page stays `MTYPE_NC` and `SNOOPED`. Linux v6.12 `gmc_v9_0_get_coherence_flags` (the branch that is not GC 9.4) uses `MTYPE_NC` for both, and also for user VRAM. User VRAM stays `MTYPE_UC` until a boot compares it. The row is `kR5Gfx93Mtype`, `vram_live` 0. The K2 page and the kernel GART are unchanged. The `clflush` at `CS_SUBMIT` stays.

After the teapots, stage U runs U2c, U2d, U2a and U2b, each with a 5 second wait, and stops at the first miss. U2c is a write-combined GTT indirect buffer. U2d is the same at `0xffff800000000000`. U2a writes from a VRAM buffer into cached GTT and the CPU reads without `clflush`. U2b writes a cached GTT buffer without `clflush` and the result is in VRAM. The userspace IB stage runs after that.

The host tests printed `ok gpu api 1.0 walk` and `ok libdrm ioctl`.

`jam -q @r5-raw` finished at 22:58 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The raw image is 2147483648 bytes, sha256 `bddc2caced201434e8dfc904c548783d1cea4cf9a3681ddc5b0f37007c5f50a0`. The packages in that image match `distro/packages/x86_64`: `libdrm` `ed2ea0158a19d8d408768567799e037d5880663e384956b2aea598bdadb61783`, `mesa` `295e7d641927876bc63d82ae620867cf2f6b95d4c950b26ed97e00b4f51e10ec`, `mesa_radv` `06e3de76ec49cf7e84cdc302dac3de6930bd7d772fbce23a988c2937647b157e`, `vulkanteapot` `cf78f6d7244203690652e5af0648707ce4eba11c51bd156953e92852822fba7a`. `radeon_hd` contains `vmid1 fail ring`, `vmid1 ptb`, `gtt wc` and `u2c`. `libvulkan_radeon.so` has no undefined `ioctl`. Login contains `r5-gpu-selftest`.

The nineteenth stick uses the same settings file. The stick file is 2156724224 bytes, sha256 `b93b79f1e4a7b7294455be4e2041c764f80048dc7c4ab89531e8e0794bc74737`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 23:01 to 23:04 Europe/Amsterdam on 6 Nov 2026. Read-back matched at 0, at 6291456 and at 2153775104. The device hash matched at 23:05. Disk 0 was not opened.

Booted on the 5625U (self-test 00:09 on 7 Nov on the R5 clock; the partition was read back at 23:14 Europe/Amsterdam on 6 Nov). The cache file is owned by uid 1001. K2 landed `0xDEADBEEF`. `rb num 2 mask 3`. There is no source 184. `gtt wc area` and `gtt wc clone` printed `status 0x0`, and so did `stage wc area`. `vulkaninfo --summary` exited 0 with llvmpipe and RADV Renoir. The SAM teapot submitted `ffff800100284000` (24 dwords) and `ffff800100001000` (752), `vkQueueWaitIdle` returned 0, and the six sample pixels matched (`pixels ok`, exit 0). The teapot without SAM used the same two buffers, `vkQueueWaitIdle` returned 0, and the samples were `00000000`, `b87214f0`, `00000000`, `00000000`, `00000000`, `00000000` (`pixels MISMATCH`, exit 2). U2c printed `ok 1 ms`. Its indirect buffer at `00007fffffffe000` starts `c0033700 00100500 ffffd040 00007fff deadbeef`. U2d then printed `timeout 5000 ms`. The eight dwords at `ffff800000000000` are `c0033700 00100500 ffbfc040 ffffffff deadbeef ffff1000 ffff1000 ffff1000`, and the page-table entry is `000000002442f073` (the write-combined page, no `SNOOPED`). `fault` stayed 0. `CP_IB1` base is `0000800000000000`, size 0, offset 0. `seen` stayed 37, the read pointer `0xa0`, the write pointer `0x2900`, and the ring words at the read pointer are `ffff1000`. U2a and U2b did not run. The userspace IB stage then printed `fence timeout` and `gpu read 00000000` for an 8-dword buffer at the same high address, with page-table entry `000000002cbd1077`. The watchdog printed `gpu lost watchdog` with `seen` still 37. After the U2d dump the kernel printed `assuming memory type 20000000` sixty-six times for physical page `0x2442f000`, the U2d page, because a later area overlapped that recorded write-combining range.

The first link of `radeon_hd` failed because `vm_set_area_memory_type` was declared with C++ linkage and the kernel exports the C name. The next image was rejected because the new libdrm still contained `/home/nickr` in its debug info. The libraries were stripped, and the soname links `libdrm.so.2` and `libdrm_amdgpu.so.1` were put back, before the image that was written.

### The device block names the render backends

Stick 17 reached `vulkaninfo` and then source 184 inside the 744-dword buffer. The ME header dump started `c0047600 c0037600 c0017600 c0027600`, and `0000020c` was read as a packet header. That dword is the low address of the next `SET_SH_REG`. Mesa 25.3.6 sets `max_render_backends` from `num_rb_pipes`. R5 left that field 0, so the GFX9 end-of-pipe clear was a `WRITE_DATA` with a count of 2 and no data dword. The command processor then consumed the next packet.

`GET_INFO` now fills the vendor block the way Linux 6.12 `AMDGPU_INFO_DEV_INFO` does for the fields Mesa reads. `num_rb_pipes` is 2. `enabled_rb_pipes_mask` comes from `CC_RB_BACKEND_DISABLE` and `GC_USER_RB_BACKEND_DISABLE`, the same bits as `gfx_v9_0_setup_rb`. One shader engine means `GRBM_GFX_INDEX` is not written. The self-test prints `rb num … mask …`. The table is `generated/gpu-m4/DEV-INFO.md`. Clocks and the memory type are the Mesa record for device `15e7` (`1800000` kHz, `1333000` kHz, LPDDR4, 128 bits). The SMU and the UMC table are not read. `gb_addr_config` stays the `READ_MMR_REG` of `0x063e`.

A user job now starts with two `SWITCH_BUFFER` packets, as `amdgpu_vm_flush` does before `COND_EXEC`. The first submit for context 1 uses `CONTEXT_CONTROL` `0x81018003`. A later submit for the same context uses `0x80000000`. `COND_EXEC` and the pipeline-sync `WAIT_REG_MEM` are not written. One VMID does not need them. That stays on the M5 list.

Linux 6.12 `gfx_v9_0_init_golden_registers` returns before `golden_settings_gc_9_x_common` for IP 9.3.0. The comment is that Renoir does not need it. After the K golden list and the `CP_DEBUG`/`SPI` step, R5 reads `CP_SD_CNTL`, `GRBM_CAM_INDEX` and `GRBM_CAM_DATA` and does not write them. The twelve-slot list is unchanged.

`AMDGPU_CTX_OP_QUERY_STATE2` returns 0 while the device is usable. After the watchdog it returns `RESET` and `GUILTY`, which Mesa turns into `VK_ERROR_DEVICE_LOST` (`-4`). The watchdog is 10 seconds, the GFX value of `amdgpu.lockup_timeout`. The GFX ring stays 1024 dwords. A larger ring is an M6 item.

`jam -q @r5-raw` finished at 21:54 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok` and `ok egl vendor`. The raw image is 2147483648 bytes, sha256 `2f39eb41981bc0d91c34944c202c62dcdfcb880e2889f455bc89481f9aad2e77`. The packages in that image match `distro/packages/x86_64`: `libdrm` `23de8c87948e7335c145e6d6becd477b43c70778c2b99a84501dc4863f777b04`, `mesa` `295e7d641927876bc63d82ae620867cf2f6b95d4c950b26ed97e00b4f51e10ec`, `mesa_radv` `06e3de76ec49cf7e84cdc302dac3de6930bd7d772fbce23a988c2937647b157e`, `vulkanteapot` `cf78f6d7244203690652e5af0648707ce4eba11c51bd156953e92852822fba7a`. The `radeon_hd` driver in the image contains `vmid1 fail ring`, `vmid1 ptb` and `rb num`. `libvulkan_radeon.so` has no undefined `ioctl`. Login contains `r5-gpu-selftest`.

The eighteenth stick uses the same settings file. The stick file is 2156724224 bytes, sha256 `25403c18576ed17f64e35b65f2913bb99f8e614f620a62a137005896f6ee694b`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 22:01 to 22:04 Europe/Amsterdam on 6 Nov 2026. Read-back matched at 0, at 6291456 and at 2153775104. The device hash matched at 22:05. Disk 0 was not opened.

Booted on the 5625U (self-test 23:10 on the R5 clock; the partition was read back at 22:15, Europe/Amsterdam). Sign-in was uid 1001. K2 landed `0xDEADBEEF`. `CP_DEBUG`, `SPI_CONFIG_CNTL` and `SPI_CONFIG_CNTL_1` already read `00400000`, `0062c688` and `01000104`. The common-golden step logged `gc 9.3 skips golden_settings_gc_9_x_common` with `CP_SD_CNTL 0000001f`, `GRBM_CAM_INDEX ffffffff` and `GRBM_CAM_DATA ffffffff`, and did not write them. `rb num 2 mask 3`. `p1` through `p33` printed `ok 1 ms`. There is no source 184. `vulkaninfo --summary` exited 0 with llvmpipe and RADV Renoir. The SAM teapot submitted `ffff800100284000` (24 dwords) and `ffff800100001000` (752), `vkQueueWaitIdle` returned 0, and the six sample pixels matched (`pixels ok`, exit 0). The teapot without SAM used the same two buffers, `vkQueueWaitIdle` returned 0, and every sample pixel was `00000000` (`pixels MISMATCH`, exit 2). The IB stage then printed `fence timeout` and `gpu read 00000000`. The kernel dump for that job is an 8-dword buffer at `ffff800000000000` whose first words are `c0033700 00100500 00000040 ffff8000 deadbeef`. The word at `ffff800000000040` stayed 0. `fault` stayed 0. Five seconds later `u1` printed `timeout` with `seen 36`, read pointer `0x3a0`, write pointer `0x2800`. The watchdog then printed `gpu lost watchdog` and later submits were refused. `pixels ok` was not printed for the teapot without SAM.

### U4 waits behind the teapot

Stick 16 ran `p1` through `p33` and then `u4` still inside stage P. The one-second wait printed timeout while the fence was still sequence 34. The dump immediately afterwards had sequence 35, an idle CP, and `deadbeef` at the high VA. `gpu_lost` had already run, so vulkaninfo and both teapots were skipped.

U4 and U2 are no longer part of stage P. They run in stage U, after vulkaninfo and both teapots. A P or U step that has no fence at 1 second keeps waiting until 5 seconds. A fence in that window is `late` with the duration in milliseconds, and the next step runs. At 5 seconds the step prints `timeout`, dumps the ring, and leaves the job for the watchdog. The watchdog is what marks the device lost. Every P and U step logs its duration.

The seventeenth stick uses the same settings file. The stick file is 2156724224 bytes, sha256 `395850c2d45b988fb85313081219abe596e4f5a4420ff7536558093cdd6c9c20`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 21:13 to 21:18 Europe/Amsterdam on 6 Nov 2026. Read-back matched at 0, at 6291456 and at 2153775104. The device hash of those bytes matched at 21:18. Disk 0 was not opened.

Booted on the 5625U (self-test 22:22 on the R5 clock; the partition was read back at 21:27, Europe/Amsterdam). Sign-in was uid 1001. `p1` through `p33` printed `ok 1 ms`. There was no `late` line. `vulkaninfo --summary` exited 0 with llvmpipe and RADV Renoir. The SAM teapot submitted `ffff800100284000` (24 dwords) and `ffff800100001000` (744). Source 184 fired at once on VMID 1. `CP_IB1` stayed on the 744-dword buffer, size `0x40`, offset 0, IB2 size 0. The ME header dump still starts `c0047600 c0037600 c0017600 c0027600`, the same words as stick 14. The fence stayed at 34. Five seconds later the watchdog printed `gpu lost watchdog` with `seen 34`, read pointer `0x1a0`, write pointer `0x2600`. `vkQueueWaitIdle` returned -13 and the teapot exited 1. The second teapot, the IB stage and stage U are `skipped, gpu lost`. `pixels ok` was not printed.

### The NOP pad was one dword too long

Stick 15 booted on the 5625U (self-test 21:20 on the R5 clock; the partition was read back at 20:27, Europe/Amsterdam). Sign-in was uid 1001. K2 landed `0xDEADBEEF` at write pointer `0x3b6`. `CP_DEBUG`, `SPI_CONFIG_CNTL` and `SPI_CONFIG_CNTL_1` already read `00400000`, `0062c688` and `01000104`, so nothing was rewritten. `VM_CONTEXT1_CNTL` stayed `007ffe07`. The marker self-test landed sequence 1. `p1 WRITE_DATA` then timed out with `seen 1`: that is the marker fence, not p1. `CP_ME_CNTL` was `94008200`, the read pointer was `0x98` against write pointer `0x500`, and the PFP header dump ended on `c02c1000`.

`gfx_v9_ring_insert_nop` writes one dword as `0xFFFF1000`. A longer pad is `PACKET3(NOP, min(count - 2, 0x3FFE))` and then `count - 1` times `0xFFFF1000`. The fifteenth image used `count - 1` in the header, so the packet claimed one dword past the pad and the next job never retired. The host test now builds the two-IB job from `r5_cs_user_body` and `r5_cs_pad`, which is what `r5_gfx9_user_submit` writes, and compares it with `ring-after-2-amdgpu_ring_gfx.bin` from `CONTEXT_CONTROL` through the last NOP. At ring index `0x73e` both pads are 161 dwords and the header is `c09f1000`. The only differing dword is the 32-bit fence sequence (`00000006` on Linux, `00000003` here). Addresses, sizes and the 64-bit sequence match that capture. The waiter still reads the 64-bit user fence. The EOP interrupt only wakes retire, and retire reads that same word.

The sixteenth stick uses the same settings file. The stick file is 2156724224 bytes, sha256 `94a6206791f7ed3e8c4727f24ee9d17eb89a8884ee3cae7c195e505827db9715`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 20:46 to 20:50 Europe/Amsterdam on 6 Nov 2026. Read-back matched at 0, at 6291456 and at 2153775104. The device hash of those bytes matched at 20:50. Disk 0 was not opened.

Booted on the 5625U (self-test 21:52 on the R5 clock; the partition was read back at 20:57, Europe/Amsterdam). Sign-in was uid 1001. K2 landed `0xDEADBEEF`. `p1` through `p33` printed `ok`. The PFP header dump ends on `c0e11000`, the corrected pad. `u4` then printed `timeout wb 00000000 seq 35 seen 34`. The dump straight after that has `seen 35`, the read pointer on the write pointer `0x2600`, `CP_ME_CNTL` 0, no fault, and the high-VA word `0xffffffffffbfc040` is `deadbeef`. The one-second wait gave up, `gpu_lost` ran, and vulkaninfo and both teapots printed `skipped, gpu lost`. There is no source 184. `pixels ok` was not printed.

### User submit follows the Linux frame

`r5_gfx9_user_submit` now writes, per job, `CONTEXT_CONTROL` `80000000 00000000`, `FRAME_CONTROL` start, the indirect buffers with the full upper address half, `FRAME_CONTROL` end, a 64-bit `RELEASE_MEM` without an interrupt, a 32-bit `RELEASE_MEM` with `INT_SEL` 2, `SWITCH_BUFFER`, and the Linux NOP pad so the write pointer is a multiple of 256 dwords. The K ring bytes are unchanged. At GFX start the driver reads `CP_DEBUG` and `SPI_CONFIG_CNTL` / `_1`, logs them, and writes `00400000`, `0062c688` and `01000104` when they differ, citing `golden_settings_gc_9_1_rn`. `VM_CONTEXT1_CNTL` bit 7 stays off. `GET_INFO` reports the high VA range again. U4 and U2 run at the end of stage P, before the teapot, and again in stage U. This image has not been booted.

The fifteenth stick uses the same settings file as the fourteenth. The stick file is 2156724224 bytes, sha256 `8348ff24a05019a66a8b132d1aeb711e7b6c48a51a80f973cebb79c1425e74c9`. The first open of `\\.\PhysicalDrive1` returned error 5. The same writer, started with administrator rights, wrote it to the General UDisk (disk 1, USB bus 7) from 20:14 to 20:18 Europe/Amsterdam on 6 Nov 2026. Read-back matched at 0, at 6291456 and at 2153775104. The device hash of those bytes matched at 20:18. Disk 0 was not opened.

### Linux ring around one RADV submit

The second Alpine stick booted on the 5625U and powered off by itself. `r5ref.log` starts at 19:41 Europe/Amsterdam. Capture `capture-20261106-194121` is on the FAT. `apk add` ended `rc=0`. `modprobe amdgpu` ended `rc=0` and `renderD128` was already there. `vkcube` exited 0 three times on RADV Renoir. Firmware matches the fourteenth stick (ME `0xa7`, PFP `0xc5`, MEC `0x1e3`, feature 54). The comparison is `generated/linux-ref/DIFF.md`.

The two `INDIRECT_BUFFER` packets of one submit are adjacent. `regs-idle` and `regs-after` are `0xffffffff` because the GPU was in GFXOFF; `DIFF.md` uses the watch dumps only. The next change to `r5_gfx9_user_submit` is the non-MCBP frame around those buffers (`CONTEXT_CONTROL` `80000000 00000000`, `FRAME_CONTROL`, the buffers, `RELEASE_MEM`, `SWITCH_BUFFER`, pad to 256). The same stick should print `CP_DEBUG` and `SPI_CONFIG_CNTL` while GFX is on. K0, K1 and K2 stay as they are. No driver change in this step.

### The Linux reference stick reached a login and did not capture

The first Alpine stick booted to `(none) login`. There was no `capture-*` directory and no `run.log` on the FAT. The screen showed `modprobe: can't change directory to '/lib/modules'` and apk looking for `/media/R5REF/r5pkgs/x86_64/APKINDEX.tar.gz` and `/media/R5REF/apks/x86_64/x86_64/APKINDEX.tar.gz`. `boot/modloop-lts` was already on the stick (334491648 bytes).

The ISO's own GRUB line is `modules=loop,squashfs,sd-mod,usb-storage quiet`. It does not contain `modloop=`. The OpenRC modloop service mounts `/boot/modloop-lts` when that option is set, and the initramfs only enables the service when the apkovl contains the empty marker `etc/.default_boot_services`. That marker was missing, so the service never ran. apk appends `x86_64` itself, so the repository file must name the roots `/media/R5REF/apks` and `/media/R5REF/r5pkgs`, with the extra packages and `APKINDEX.tar.gz` in `r5pkgs/x86_64/`. nlplug mounts the partition read-only on `/media/usb`. BusyBox `blkid` has no `-L`, and a second mount of `sda1` is refused, so the start script exited before it could write a log. modloop also links `/lib/firmware` into the squashfs; the amdgpu firmware package then fails with a read-only filesystem unless that link is replaced by a directory.

The kernel line is now the ISO line plus `modloop=/boot/modloop-lts` and `modprobe.blacklist=amdgpu`. The apkovl is root-owned and adds the marker, `sysinit/modloop`, and `r5ref.start`, which logs each phase to the console and to `/media/R5REF/r5ref.log`. It remounts the existing FAT writable and bind-mounts it on `/media/R5REF`.

QEMU with OVMF, on this machine, booted that image as a USB disk. KVM was not usable (`/dev/kvm` is root:kvm). The guest clock was UTC. modloop was `/dev/loop0` on `/.modloop`, `/lib/modules` contained `6.18.60-0-lts`, and `apk add` ended `rc=0` (`OK: 332.3 MiB in 70 packages`). The capture script started, reached `done`, and the machine powered itself off. QEMU exited 0 at 19:34 Europe/Amsterdam. There is no AMD GPU in that VM, so `vulkaninfo` and `vkcube` exited 1 and there is no ring dump. That is not a 5625U boot.

The image is 2139621376 bytes, sha256 `7cf29f6db38ec4192847d5e8aa50c9f86575988846850731bda49c9b3739a702`. Python wrote it to the General UDisk (disk 1, USB bus 7, 8053063680 bytes) from 19:35 to 19:39 Europe/Amsterdam on 6 Nov 2026. Read-back matched at 0, at 1048576 and at 2139555840. The device hash of those bytes matched at 19:39. Disk 0 was not opened.

### Linux reference stick for the Renoir preamble

Stage P on the fourteenth stick returned `ok` for every isolated packet, including the preamble and the 24-dword IB, and the teapot still stopped on source 184. The next step is a Linux capture of the kernel ring around one RADV submit, and of the registers at the moment the preamble's IB2 size returns to 0. This stick has not been booted. `DIFF.md` is not written.

The image is Alpine extended 3.24.4 (`linux-lts` 6.18.60-r0) plus the eighteen packages the user approved, from `v3.24/main` for x86_64. `umr` is not in that release or in edge. VulkanTeapot stays off: its self-test path uses `BBitmap` and `BApplication`. The capture runs `vkcube` (`--wsi headless` when that option exists, otherwise `--wsi display`). `RADV_DEBUG=hang` stays off. The pixels will not match the R5 teapot.

`apk.static` 3.0.9 still accepts `--initdb` and then refuses to open `lib/apk/db`, so the host did not simulate the install. The capture adds from both `/media/R5REF/r5pkgs` and `/media/R5REF/apks/x86_64`. The ISO repository holds the sonames the extra index warned about (`musl`, `libgcc`, `libstdc++`, `libexpat`, `libffi`, `xz-libs`, `zlib`, `zstd-libs`, `eudev-libs`, `libelf`, `hwdata-pci`).

The kernel line, in GRUB and in syslinux, is `modules=loop,squashfs,sd-mod,usb-storage modprobe.blacklist=amdgpu quiet`. It does not set `apkovl=`. `nlplug-findfs` finds `r5ref.apkovl.tar.gz` in the FAT root. The overlay is root-owned: `etc/local.d/r5ref.start` mode 0755, `etc/runlevels/default/local` linked to `/etc/init.d/local`, `etc/modprobe.d/r5-amdgpu.conf` containing `blacklist amdgpu`, and `etc/apk/repositories` naming both stick repositories. `efi/boot/bootx64.efi` is on the image. One FAT32 partition, type `0x0c`, active, label `R5REF`, starts at LBA 2048 and is 4176900 sectors.

The image is 2139621376 bytes, sha256 `1be325727a734d046f36eb2afa3313080dddad26ce122cf4463cfb6bd9dc5df0`. Python wrote it to the General UDisk (disk 1, USB bus 7, 8053063680 bytes) from 18:58 to 19:02 Europe/Amsterdam on 6 Nov 2026. Read-back matched at 0, at 1048576 and at 2139555840. The device hash of those 2139621376 bytes matched at 19:02. Disk 0 was not opened. The per-file hashes of the files added on top of the ISO are in `generated/linux-ref/added-sha256.txt`.

### Stage P walks the packets before the first marker

The thirteenth stick ran `p1` through `p18` as `ok`, and the teapot still stopped on source 184. `mark 0x50000` stayed 0, so `RELEASE_MEM` of the value 1 in the 744-dword buffer did not run. The fault is earlier: the 24-dword IB, the preamble IB2, or the first `0x25` dwords of the main IB.

At the start of stage P a `WRITE_DATA` stores `0xA5A5A5A5` on the test page. The same marker reader reads that word back and prints `mark selftest ok` or `mark selftest bad`. Every marker line now also prints the page-table entry and the physical address (`pte`, `pa`). The reader still uses the VMID 1 kernel mapping.

The privilege dump reads segment 0, from `gc_9_0_offset.h`: `CP_STALLED_STAT3` `0x019c`, `STAT1` `0x019d`, `STAT2` `0x019e`, `CP_PFP_INSTR_PNTR` `0x01a5`, `CP_ME_INSTR_PNTR` `0x01a6`, and eight reads each of `CP_ME_HEADER_DUMP` `0x01a1` and `CP_PFP_HEADER_DUMP` `0x01a2`. The lines are `stall3`, `me_ip`, `pfp_ip`, `me hdr` and `pfp hdr`. MMIO only. K0, K1 and K2 still write the same packets. The K path still ends at `0x3b6`.

`p1` through `p18` stay first. Then each new step is its own VMID 1 indirect buffer on kernel VRAM, with its own one-second fence. The first `priv`, timeout or room marks the device lost and the rest print `skipped, gpu lost`.

- `p19 IB2` calls a second buffer that `WRITE_DATA`s the marker value. The control word is the size 6, VMID 0, no chain bit.
- `p20 CONTEXT_CONTROL` is `80000000 80000000`. `p21` is `CLEAR_STATE`.
- `p22` is `EVENT_WRITE` `0x19`. `p23` is `0x1a`.
- `p24` through `p27` are `SET_UCONFIG_REG` of `0x30a00` (count 2, zeros), `0x30920` (count 3, `ffffffff 0 0`), `0x30968` (count 1) and `0x30e00` (count 2, zeros).
- `p28 CONTEXT4` is the first four `SET_CONTEXT_REG` packets of the preamble.
- `p29 SH_PREFIX` is every `SET_SH_REG` that starts in the first `0x20` dwords of the main IB. `WRITE_DATA`, `EVENT_WRITE` and `RELEASE_MEM` are left out.
- `p30 PREAMBLE_LO` is the first `0x34` dwords of the preamble, `p31 PREAMBLE_HI` the second `0x34`, and `p32 PREAMBLE` all `0x68`.
- `p33 IB24` is the 24-dword IB. The thirteenth-stick syslog recorded `submit ib va 0000000100284000 dw 24` and did not dump those dwords. This copy is an IB2 of the preamble (control `0x68`), `PFP_SYNC_ME`, `ACQUIRE_MEM` with bases 0 and coherency `0x28c40000` (`SH_ICACHE|SH_KCACHE|TC|TCL1|TC_WB` from Linux v6.12 `gc_9_0_sh_mask.h`), `EVENT_WRITE` `0x19`, and a NOP that makes the length 24. There is no scratch address. That VA was not in the log.

The review counted the three preamble pieces as one step and the 24-dword IB as the next. They are separate steps here so a privilege fault names the half. The constant arrays live in `r5_stage_p.h`. The host test reads `generated/boot-5625u-13/syslog` and compares them. It also checks that the 24-dword buffer was not hex-dumped.

The AMD64 jam on 6 Nov 2026 finished at 18:22 (Europe/Amsterdam) with `jam_exit=0`, `mesa_packages_ok` and `ok egl vendor`. The raw image is 2147483648 bytes, sha256 `d6a8b5f8165856363b286bab76f240af5d24bfc38674397449bb3c1be4fb6f3a`. The same four packages match `distro/packages/x86_64`. The driver contains `mark selftest`, `me hdr`, `pfp hdr`, `PREAMBLE_LO` and `IB24`.

Booted on the 5625U (self-test and syslog 19:33 on the R5 clock; the partition was read back at 18:38, Europe/Amsterdam). Sign-in was uid 1001. K2 landed `0xDEADBEEF` and the ring write pointer is still `0x3b6`. `vmid1 sh_mem` reads `config 00001018 bases 20001000`. `mark selftest ok`: the test page at `0x7fffffff9000` read back `a5a5a5a5`, PTE `060000081109f071`, physical `060000081109f000`. `p1` through `p33` printed `ok`, including both preamble halves, the whole preamble, and `IB24`. `vulkaninfo --summary` exited 0 with llvmpipe and RADV Renoir. The SAM teapot printed `vkQueueWaitIdle -13` and exited 1. Source 184 then fired on the same pair as the thirteenth stick: the 24-dword buffer at `0x100284000` and the 744-dword buffer at `0x100001000`. `CP_IB1` size is `0x40`, offset 0, IB2 size 0. `mark 0x50000` is still 0 and `mark 0x50008` is still `c0017600`, with a real PTE (`0600000811288071`, physical `0600000811288000`), so the marker reader is not the miss. The interrupt dump reads `stall3 00000000 stall1 20000c00 stall2 00030000 me_ip 00000879 pfp_ip 00000ada`. The eight ME header reads start `c0047600 c0037600 c0017600 c0027600 0000020c`. The eight PFP header reads start `c0053c00 c0064900 c0024600 c0004600`. No single stage P step trapped, so the fault is a dependency between the buffers, not one of those packets on its own. `pixels ok` was not printed. The later stages are `skipped, gpu lost`.

The fourteenth stick uses the same settings file. The stick file is 2156724224 bytes, sha256 `bf3f48622c0be650141e1739930ee34d63911f916f6c9c9f59a01b8c23f97b5d`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 18:25 to 18:29 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 18:29. Disk 0 was not opened.

### The ring read pointer is an offset

The twelfth stick's `p8 EVENT_410 timeout` was a full-ring answer from `r5_gfx9_ring_space`. The write pointer was `0x40a` and `CP_RB_RPTR` was `0x0a`, the same count modulo 1024. The CP reports that pointer as a position in the ring. The space function treated it as a continuing count, so every submit after the first wrap failed. K2 ends at `0x3b6`, still inside the first 1024 dwords, so this did not show up before stage P.

`r5_gfx9_rptr_count` turns that offset back into the continuing count: `wptr - ((wptr - offset) & (dwords - 1))`. One slot stays free, so a distance of 0 is empty. `r5_ring_has_room` is the only decision that uses it. That is the room check for user submits and for `radeon_gfx9_submit`. K0, K1 and K2 still write the same packets in the same order: their write pointer never wraps, and below 1024 the converted read pointer equals the register. The watchdog still follows the user fence. The dumps still print the raw register. The opt-in workload check `rptr != wptr` is unchanged.

A stage P step that finds no room prints `p<n> <name> room wptr … rptr …` and status `R5_GPU_P_ROOM`. It does not call that a timeout. The host test submits 300 times, 12 dwords and 16 dwords, with a read pointer that wraps, including past 1024 and 2048, and one full ring that waits and then continues. The twelfth-stick pair `0x40a` / `0x0a` has room for 12.

The AMD64 jam on 6 Nov 2026 finished at 17:00 (Europe/Amsterdam) with `jam_exit=0`, `mesa_packages_ok` and `ok egl vendor`. The raw image is 2147483648 bytes, sha256 `54a44321e6a2d0255c900d84d3ddaf5c1c45ea054cff032960a81ad53a7019fc`. The same four packages match `distro/packages/x86_64`. The driver contains `room wptr`. The self-test contains `room`. The stick file, same settings, is 2156724224 bytes, sha256 `6ea884cb5ddfcac8be2a37372f75ed0c483dd1874819b0d77fb0d82784b398e3`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 17:39 to 17:44 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 17:44. Disk 0 was not opened.

Booted on the 5625U (self-test and syslog 18:48, Europe/Amsterdam). Sign-in was uid 1001. K2 landed `0xDEADBEEF`. `vmid1 sh_mem` reads `config 00001018 bases 20001000`. `p1` through `p18` printed `ok`, including `EVENT_410`, `SH_RSRC3_VS` and `DISPATCH`. The ring wrap no longer stops stage P. `vulkaninfo --summary` exited 0 with llvmpipe and RADV Renoir. The SAM teapot printed `vkQueueWaitIdle -13` and exited 1. Source 184 fired on the 744-dword buffer at `0x100001000`. `CP_IB1` size is `0x40`, offset 0, and IB2 size is 0. `mark 0x50000` stayed `00000000`, so the `RELEASE_MEM` that stores 1 (ib `+0x26`) did not run. The two `WRITE_DATA`s before it did: `0x50000` is 0 and `0x50008` is `c0017600`. The packets in between are `SET_SH_REG` of `0xb830`, `0xb848`, `0xb854`, `0xb81c` and `0xb908`, then `EVENT_WRITE` `0x2c` and ZPASS. Stage P already passed those opcodes with other values. `0xb854` and `0xb908` were not in stage P. `pixels ok` was not printed. The later stages are `skipped, gpu lost`.

### Stage P names the packet, and the decoder prints the index

The eleventh stick's `0xc000b118` line is `SPI_SHADER_PGM_RSRC3_VS` (`0xB118`) with index 3 in bits 28–31. Mesa 25.3.6 emits that from `radeon_set_sh_reg_idx` on every GFX9 vertex shader. `uses_kernel_cu_mask` is hardcoded false, so the preamble's `ac_pm4_set_reg_idx3` writes `RSRC3_PS` without an index, and that IB2 finished. Linux programs `COMPUTE_STATIC_THREAD_MGMT_SE*` only for the EDC init, not before a graphics IB. No CU mask is written. `generated/gpu-m4/RADV-REGS.md` records that. The decoder now prints `reg 0xb118 idx 3`.

`R5_GPU_STAGE_P` runs eighteen one-packet indirect buffers in VMID 1, on kernel VRAM mappings, before vulkaninfo. The dwords are the eleventh-stick packets with the addresses moved onto the test page. Each line is `p<n> <name> ok`, `timeout` or `priv`. The first failure marks the device lost. A `PRIV_REG` reads every `RELEASE_MEM` and memory `WRITE_DATA` target (`mark 0x50000 = …`) and `CP_ROQ_IB1_STAT` (`mmCP_ROQ_IB1_STAT`, segment 0, `0x01e1`). The self-test also prints the ME firmware feature word.

The AMD64 jam on 6 Nov 2026 finished at 16:23 (Europe/Amsterdam) with `jam_exit=0`, `mesa_packages_ok` and `ok egl vendor`. The raw image is 2147483648 bytes, sha256 `9a6c91c055b0d9930137d271f6a23ba5a2a78c047482ec50d967988a1b3724c3`. The same four packages match `distro/packages/x86_64`. The driver in that image contains `SH_RSRC3_VS` and `roq ib1`. The self-test contains `stage P`. This stick is not booted. Which step faults, and whether the teapot then prints `pixels ok`, is unproven.

The twelfth stick uses the same settings file. The stick file is 2156724224 bytes, sha256 `92b42db1ceef604b2c78e2304d4de270dfbc954946a3338c59dd53b5e679ac81`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 16:26 to 16:30 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 16:30. Disk 0 was not opened.

Booted on the 5625U the same afternoon (self-test file 17:38, syslog 17:42, Europe/Amsterdam). Sign-in was uid 1001. K2 landed `0xDEADBEEF`. `vmid1 sh_mem` reads `config 00001018 bases 20001000`. The ME firmware feature word is 54. `p1` through `p7` printed `ok`. `p8 EVENT_410` printed `timeout` because `r5_gfx9_user_submit` returned before the packet was written: the ring is 1024 dwords, the monotonic write pointer was `0x40a` and `CP_RB_RPTR` was `0x0a` (the same count with the wrap bit dropped), so `r5_gfx9_ring_space` reported no room. The seven fences had landed (`seen 7`). There is no `ih client` line, `CP_ME_CNTL` is 0, and the VM fault status is 0. `CP_IB1` size is 0. The self-test then skipped vulkaninfo and both teapots. One later `CS_SUBMIT` was refused `lost` / `ECANCELED` (`0x8000702f`). That is the VulkanTeapot alert. `SH_RSRC3_VS` did not run. `pixels ok` was not printed.

### A lost GPU wakes its waiters, and the indirect buffer is decoded

The tenth stick's first low indirect buffers ran in VMID 1 until source 184, `PRIV_REG`. `generated/gpu-m4/RADV-REGS.md` walks Mesa 25.3.6. The 24-dword buffer is RADV's IB2 (`PKT3_INDIRECT_BUFFER` with the size and no VMID); Linux emits that same word and the CP keeps the parent VMID. The ME firmware reported to Mesa is 167, so the indexed uconfig packet is the one RADV uses. No one register is isolated, so none is changed. The fault is late in the 744-dword buffer.

At a non-EOP CP interrupt the handler reads `CP_IB1` and `CP_IB2` (`gc_9_0_offset.h` `0x20cc`–`0x20d1`, offsets `0x2092` and `0x2093`) and logs them. The retire thread then copies up to 1024 dwords through the VMID 1 table, eight per line, and prints `pm4 +offset` for `SET_CONFIG_REG`, `SET_CONTEXT_REG`, `SET_SH_REG`, `SET_UCONFIG_REG`, `SET_UCONFIG_REG_INDEX`, a register `WRITE_DATA`, a register or perf `COPY_DATA`, and a register `WAIT_REG_MEM`. A nested `INDIRECT_BUFFER` is dumped once. The copy uses the kernel VRAM window or `map_physical_memory`. It does not take a user pointer.

The watchdog marks every pending job finished with an error and wakes the waiters. `FENCE_WAIT`, `SYNCOBJ_WAIT`, `SYNCOBJ_WAIT_LIST`, a submit waiting on a sync, the ring-room wait and a transfer of a point that has not landed return `ECANCELED`. A later `CS_SUBMIT` does too. Closing the render node releases that client's buffers and VMID 1 mappings when the device is lost, instead of parking them on a fence that will not land. `GET_INFO` sets `R5_GPU_CAP_LOST`. `R5_GPU_SELFTEST` then prints `skipped, gpu lost` and does not submit. The self-test kills the stage's process group (`kill(-pid)`) and the shell team (`kill_team`), and skips the later GPU stages after that capability bit is set. Mesa's syncobj wait maps `ECANCELED` to `VK_ERROR_UNKNOWN`. The command-submission path maps it to `VK_ERROR_DEVICE_LOST`.

The AMD64 jam on 6 Nov 2026 at 15:37 (Europe/Amsterdam) finished with `jam_exit=0`, `mesa_packages_ok` and `ok egl vendor`. The eleventh stick is the General UDisk. Booted on the 5625U the same afternoon (self-test file 16:48, syslog 16:49, Europe/Amsterdam). K2 landed `0xDEADBEEF`. `vulkaninfo --summary` exited 0 with llvmpipe and RADV Renoir. The SAM teapot printed `vkQueueWaitIdle -13` and exited 1. The desktop error is that alert (`VK_ERROR_UNKNOWN`). The later stages printed `skipped, gpu lost`. Source 184 fired with `CP_IB1` still `0x100001000`, size `0x40`, offset 0, and IB2 size 0. The 744-dword dump contains Mesa's `SET_SH_REG` of `SPI_SHADER_PGM_RSRC3_VS` (`0xB118`) with index 3 in bits 28–31 (`0x30000046`, value `0x003ffffe`). The preamble IB2 had already returned; it wrote `CP_COHER_START_DELAY` (`0x301ec`) and `TA_CS_BC_BASE_ADDR` (`0x30e00`). A later `CS_SUBMIT` was refused `lost` / `ECANCELED` (`0x8000702f`). The log has no `mapped` refusal and no abort. `CP_IB1_OFFSET` stayed 0, so the dword that trapped is not named.

### A job is done only when its fence lands, and the high range stays off

The ninth stick reached the desktop. Both teapots selected RADV Renoir and `vkQueueWaitIdle` returned success while the user fence stayed 0. Each run then got `B_BUSY` from `SYNCOBJ_DESTROY` because the job was still live. The queue sync object is created signaled (point and submitted are 1). RADV signals it with timeline point 0, which did not move `submitted`, so a transfer treated that sync as already done and the wait returned at once. U1 then timed out on a command processor that was already halted: the first indirect buffers were in the high range, and bit 47 halts the ME without a VM fault.

A job is finished only when its own sequence is on the user fence page (offset 2048). The ring read pointer does not finish it, and neither does the submit. A timeline signal of point 0 is that job's sequence, the same as a binary signal. `submitted` rises when the job is queued. `point` rises when the fence shows the sequence. A transfer or a wait on a sync that a live job still lists waits for that job. `SYNCOBJ_DESTROY` detaches the sync and succeeds. The retire thread reads the user fence on its one-second timeout as well as on an interrupt, then the watchdog looks at the oldest unfinished job. "Lost" is still that watchdog, after 5 seconds.

`GET_INFO` reports `high_va_offset` and `high_va_max` as 0, in the common block and in the AMD vendor block. libdrm 2.4.124 then drops `AMDGPU_VA_RANGE_HIGH` and uses the low managers, so `address32_hi` is 0. A map above `va_max` is refused with `high va disabled`. U4 and U2 print `skipped, high va disabled` and do not run. The first 16 submits log `submit ib va … dw …`. The Linux Renoir layout (three levels, `translate_further`, 128 TB plus 512 GB) is on the M5 list. The high range is reported again only after that exists.

`VulkanTeapot --selftest` compares the six Lavapipe pixels (`262e38ff`, `262e38ff`, `853b16ff`, `a64a1cff`, `873c17ff`, `692e11ff`) with ±2 per channel. It prints `pixels ok` or `pixels MISMATCH` and exits 2 on a mismatch. It also prints `vkQueueWaitIdle` and `vkDeviceWaitIdle` with the Vulkan result.

`CP_INT_CNTL_RING0` (`0x106a`) now enables the EOP bit (shift `0x1a`) and, from `gc_9_0_sh_mask.h`, `PRIV_INSTR` (`0x16`), `PRIV_REG` (`0x17`) and `OPCODE_ERROR` (`0x18`). A non-EOP interrupt entry is logged, at most 32 lines per boot: client, source, ring, VMID and the eight raw dwords. Source ids 184 and 185 are the privilege faults. On a timeout or the watchdog the last indirect buffer is read through the VMID 1 table (a kernel mapping of that page, never a user pointer) and printed as 16 dwords, with `CP_IB1_BASE`, `CP_IB1_BUFSZ` and `CP_IB1_OFFSET`.

The host replay covers a signaled sync whose fence never lands: `WAIT_FOR_SUBMIT|WAIT_ALL` returns `ETIME`, `WAIT_CS` is not expired, the empty-submit transfer waits, destroy succeeds, and the aged job then returns lost. `ok gpu api 1.0 walk`, `ok libdrm symbols`, `ok ac drm family RV cu 7 firmware map` and `ok libdrm ioctl`. `/usr/local/share/libdrm/amdgpu.ids` is still missing on the host. That is the old name warning.

`jam -q @r5-raw` finished at 14:43 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`, 1169 targets. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The image is 2147483648 bytes, sha256 `3f59f6de66a36a2bfea6df14c367b7dfdff140ebf3998c2ec9c31bb0ee512f28`. From that image, `libdrm-2.4.124-1` (`23de8c87948e7335c145e6d6becd477b43c70778c2b99a84501dc4863f777b04`), `mesa-25.3.6-2` (`295e7d641927876bc63d82ae620867cf2f6b95d4c950b26ed97e00b4f51e10ec`), `mesa_radv-25.3.6-1` (`06e3de76ec49cf7e84cdc302dac3de6930bd7d772fbce23a988c2937647b157e`) and `vulkanteapot-1.0.0-1` (`cf78f6d7244203690652e5af0648707ce4eba11c51bd156953e92852822fba7a`) match `distro/packages/x86_64`. The driver contains `vmid1 fail ring`, `vmid1 ptb`, `vmid1 fail default`, `k2 baseline` and `vmid1 sh_mem`. `libvulkan_radeon.so` has no undefined `ioctl`. Login contains `r5-gpu-selftest`.

That raw image, with the same settings file, is the BeFS partition of the tenth stick. The stick file is 2156724224 bytes, sha256 `1def771b36ad166aa538686e44441c784b9cd7956865d9bd016baa958ed25361`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 14:45 to 14:48 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 14:49. Disk 0 was not opened.

That stick reached the desktop on the Ryzen 5 5625U. Sign-in was uid 1001. K0, K1 and K2 completed. `vmid1 sh_mem` reads `config 00001018 bases 20001000`. The self-test's own high map at `0xffff800000000000` is refused with `high va disabled` (`B_BAD_VALUE`). Its `vulkaninfo --summary` still exited 0 and listed llvmpipe and RADV Renoir. The first real submit is two low indirect buffers, `0x100284000` (24 dwords) and `0x100001000` (744 dwords). The 24-dword buffer starts with `PKT3_INDIRECT_BUFFER` (`c0023f00`) chaining to `0x100015000` with control `0x68` (104 dwords, VMID field 0). The interrupt handler then logs one non-EOP line: client 20, source 184 (`CP_PRIV_REG_FAULT`), ring 0, VMID 1. The user fence stays 0. Five seconds later the watchdog marks the GPU lost. `CP_ME_CNTL` is 0, the VM fault status is 0, and `CP_IB1` is `0x100001000` size `0x40` offset 0. The page-table entry `060000081129b031` is that VRAM page. After that, a new `VA_MAP` of `0x100000000` is refused with `mapped`. `/bin/vulkaninfo` and a later `/bin/vulkaninfo --summary` throw in `AppGpu` and `abort()`. The self-test file stops at `stage VulkanTeapot (sam)`. U1 through U5 did not run. `usb_disk` `Invalid field in CDB` is the stick.

### VMID 1 shader bases, GTT type, and a self-test that does not run on open

The eighth stick reached the desktop on the Ryzen 5 5625U. U1 wrote `deadbeef` at `0x7fffffffd000` (`seq 1 seen 1`). U2 timed out with `CP_IB1_BASE` still U1's address, size 0, fault status 0 and `CP_ME_CNTL` `0x15000000`. The watchdog then marked the GPU lost. `vulkaninfo` exited 0 (llvmpipe and RADV Renoir). VulkanTeapot got `VK_ERROR_DEVICE_LOST`. U3, U4 and U5 did not run. `CP_IB1_BASE_HI` is a 16-bit field in the hardware mask as well, so that mask was left as it is. The high address and GTT were still the same step.

`r5_gfx9_vmid1_setup` now writes `SH_MEM_CONFIG` `0x1018` and `SH_MEM_BASES` `0x20001000` for VMID 1 through 15, with `GRBM_GFX_CNTL` selecting that VMID, then restores `GRBM_GFX_CNTL` to 0. VMID 0 stays the ring contract. The line is `vmid1 sh_mem`. The registers are MMIO. Callers already hold `gpu_lock`.

`R5_GPU_SELFTEST` is `R5_GPU_OP_BASE + 23`. It runs only when `gpu_selftest` is true, and returns `B_NOT_ALLOWED` otherwise. The first open of the render node no longer runs the steps. The order is U1 low VRAM, U2a (VRAM indirect buffer, write into a low GTT page, CPU read), U4 high VRAM, U3 low GTT, U2 high GTT, then U5. The first miss stops the series. The eight dwords and the physical address are printed from the kernel mapping before the submit. Those pages are kernel areas. No user pointer is dereferenced.

User GTT entries are `MTYPE_NC` and `SNOOPED`. The K2 page stays `MTYPE_UC`. A GTT indirect buffer is `clflush`ed, then `mfence`, at submit. That flush is temporary. The 48-bit form of a high address walks the same indexes as the sign-extended form, and `PAGE_TABLE_END` already covers it.

`r5-gpu-selftest` now runs, in order: the buffer stage without an indirect buffer, `vulkaninfo`, VulkanTeapot with `RADV_PERFTEST=sam`, VulkanTeapot, the self-test indirect buffer, then `R5_GPU_SELFTEST`. This has not been booted.

`jam -q @r5-raw` finished at 13:54 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The image is 2147483648 bytes, sha256 `29ede4b51132e326e014eaad021b723e4868e92e14eac7fa32616a77414900c3`. From that image, `libdrm-2.4.124-1` (`23de8c87948e7335c145e6d6becd477b43c70778c2b99a84501dc4863f777b04`), `mesa-25.3.6-2` (`295e7d641927876bc63d82ae620867cf2f6b95d4c950b26ed97e00b4f51e10ec`), `mesa_radv-25.3.6-1` (`06e3de76ec49cf7e84cdc302dac3de6930bd7d772fbce23a988c2937647b157e`) and `vulkanteapot-1.0.0-1` (`99553754e2a4633752119b047a349e56550d0fd0e43d2d45ad23290409ee322d`) match `distro/packages/x86_64`. The driver contains `vmid1 fail ring`, `vmid1 ptb`, `vmid1 fail default`, `k2 baseline` and `vmid1 sh_mem`. `libvulkan_radeon.so` has no undefined `ioctl`. Login contains `r5-gpu-selftest`.

That raw image, with the same settings file, is the BeFS partition of the ninth stick. The stick file is 2156724224 bytes, sha256 `493f28dfe0af262692c04e07a56b2048fc893771c0430c3d6fae8547db227b92`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 13:57 to 13:59 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 14:01. Disk 0 was not opened.

That stick reached the desktop on the Ryzen 5 5625U. Sign-in was uid 1001. K0, K1 and K2 completed. `vmid1 sh_mem` reads `config 00001018 bases 20001000`. Stage `bo` without an indirect buffer read back `5a5a5a5a`. `vulkaninfo` exited 0 and listed llvmpipe and RADV Renoir. Both VulkanTeapot runs (with `RADV_PERFTEST=sam`, then without) selected RADV Renoir, submitted, and waited without a Vulkan error. All six sample pixels are `00000000`. Each run destroyed a sync object while a job was still live (`DRM_IOCTL_SYNCOBJ_DESTROY`, `B_BUSY`). The self-test indirect buffer then returned from submit and the fence timed out, CPU read `00000000`. `R5_GPU_SELFTEST` ran U1 only. The eight dwords are the `WRITE_DATA` of `deadbeef` at `0x7fffffffd040`, and the page-table entry `0600000811498071` is that VRAM page. U1 timed out: `wb 00000000`, `seq 4`, `seen 0`, `CP_ME_CNTL 0x15000000`, fault status 0, `CP_IB1` still the K2 GART base `0xf3f0000000` with size 0. The ring read pointer caught the write pointer at `0x3ee` (56 dwords after K2's `0x3b6`). The watchdog then marked the GPU lost. U2a, U4, U3, U2 and U5 did not run. `usb_disk` `Invalid field in CDB` is the stick.

### Fault redirect, the four VMID 1 pages, and the SQTT mutex

U1 on the seventh stick fetched the VMID 1 indirect buffer and then wrote the kernel fence page. That page is not mapped in VMID 1, so the command processor halted (`CP_ME_CNTL` `0x15000000`). `VM_CONTEXT1_CNTL` already had the per-context default bits. `VM_L2_PROTECTION_FAULT_DEFAULT_ADDR` (`0x084e`/`0x084f`) is now the K2 dummy page, written again when VMID 1 is built, and `VM_L2_PROTECTION_FAULT_CNTL` (`0x0847`) gets the Linux default: the `ENABLE_DEFAULT` fields on, `CRASH_ON_NO_RETRY_FAULT` and `CRASH_ON_RETRY_FAULT` off. The baseline line prints that address and that control register. A faulting write no longer has physical address 0 as its target.

Stage U no longer writes a VMID 0 address. Each indirect buffer writes `0xDEADBEEF` at its own VA plus 64. The kernel reads that word through the kernel mapping, then unmaps the VA and frees the page. The VAs sit just below `va_max` and `high_va_max`. U1 is low VRAM, U2 is high GTT, U3 is low GTT, U4 is high VRAM. U5 runs only after those four and writes an unmapped VA. The expected result is a VMID 1 fault, a fence that lands, and a command processor that is not halted. The pages are kernel mappings. This has not been booted.

`vulkaninfo` died in `radv_unregister_queue` (`radv_sqtt.c`) while destroying the device. The SQTT queue mutex is only initialised when RGP is on, and the teardown locks it anyway. A zeroed `pthread_mutex_t` is a valid initialiser on glibc and is not on Haiku. `radv_device_init_rgp` now initialises those mutexes on every device. `AMDGPU_INFO` `0x21` returns a zero codec table for decode and encode. That is not the mutex. This has not been booted.

`jam -q @r5-raw` finished at 13:10 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The image is 2147483648 bytes, sha256 `86589c574660ae6979664047270453fde1673974b5b27d61dfe08074786ddcc0`. From that image, `libdrm-2.4.124-1` (`23de8c87948e7335c145e6d6becd477b43c70778c2b99a84501dc4863f777b04`), `mesa-25.3.6-2` (`295e7d641927876bc63d82ae620867cf2f6b95d4c950b26ed97e00b4f51e10ec`), `mesa_radv-25.3.6-1` (`06e3de76ec49cf7e84cdc302dac3de6930bd7d772fbce23a988c2937647b157e`) and `vulkanteapot-1.0.0-1` (`99553754e2a4633752119b047a349e56550d0fd0e43d2d45ad23290409ee322d`) match `distro/packages/x86_64`. The driver contains `vmid1 fail ring`, `vmid1 ptb`, `vmid1 fail default` and `k2 baseline`. `libvulkan_radeon.so` has no undefined `ioctl`. Login contains `r5-gpu-selftest`.

That raw image, with the same settings file, is the BeFS partition of the eighth stick. The stick file is 2156724224 bytes, sha256 `26414bff05381d5bc4100dbd33dbd24cc3e814f002da0ce573fc32655ca29051`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 13:14 to 13:17 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 13:18. Disk 0 was not opened. This stick has not been booted.

### Stage U, CPU map, and the IB count

The sixth stick reached the desktop on the Ryzen 5 5625U. K0, K1 and K2 completed. Stage `bo` read back `5a5a5a5a`. The indirect buffer was the K2 `WRITE_DATA` padded with `0xFFFF1000`. The CP did not retire it: `fence timeout`, `gpu read 00000000`, then `gpu lost watchdog` with `cp 80008200`, `grbm a0003028`, `seen 0`, fault status 0, and `CP_IB1` still the kernel GART base `0xf3f0000000` with size 0. The page-table entry of the buffer was a valid GTT mapping. There was no `refuse VA_MAP`. `vulkaninfo` and VulkanTeapot both issued `DRM_AMDGPU_GEM_MMAP` (`0x41`), which is ENOSYS, and then died in `libvulkan_radeon.so` (mutex owner, then a segment violation).

The first open of the render node, with `gpu_selftest`, now runs stage U after VMID 1 is built. U0 submits the K2 `WRITE_DATA` from the VMID 0 GART page through `r5_gfx9_user_submit` with VMID 0. U1 uses a VRAM page mapped at the low address in VMID 1. U2 uses a kernel GTT page mapped at the high address in VMID 1. Each wait is one second and does not mark the GPU lost. The first miss stops the series. A timeout and the watchdog print `CP_RB0_RPTR`, both write pointers, the doorbell, the kernel write pointer, eight ring dwords at the read pointer, `CP_IB1` including the offset, `CP_ME_CNTL`, `CP_STAT`, the three stall registers, both GRBM status registers, and the VM fault. The same line is written once after K2 as `k2 baseline`. K0 and K2 do not pad a commit to 256 dwords: K0's write pointer was `0x392`. Linux `amdgpu_ring_commit` does, with `PACKET3(NOP, 0x3FFF)`. Linux also writes the full upper address half, and a non-zero VMID job emits a VM flush, pipeline sync and `SWITCH_BUFFER` before the indirect buffer. Those packets are not added here. The stage writes only through kernel mappings.

`ac_drm_bo_cpu_map` and RADV's buffer map call `r5_bo_cpu_map` on Haiku. `0x10`, `0x11` and `0x17` return the live buffer bytes. `0x22` returns 8 for GFX and 0 for the other IPs. `0x21` stays ENOSYS. This has not been booted.

`jam -q @r5-raw` wrote the image at 12:21 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The image is 2147483648 bytes, sha256 `4b3237254d03606d19da55fb7e69c83d479f97efdb16d659937f71d3ef2c106d`. From that image, `libdrm-2.4.124-1` (`dae2a8eb2d21af20448942caa3bb18a48f02f8fbb2628c034efbe697df6a2e98`), `mesa-25.3.6-2` (`03b4602384c068f8ae16357de10759cf71249431c66636dadbe3d05458805b5a`), `mesa_radv-25.3.6-1` (`a2640e3601c62ac4e0c6a6ca8548bed5adaa91cbf0de28621665367ccc629792`) and `vulkanteapot-1.0.0-1` (`99553754e2a4633752119b047a349e56550d0fd0e43d2d45ad23290409ee322d`) match `distro/packages/x86_64`. The driver contains `vmid1 fail ring`, `vmid1 ptb`, the stage U skip text and `k2 baseline`. `libvulkan_radeon.so` has no undefined `ioctl`. Login contains `r5-gpu-selftest`.

That raw image, with the same settings file (`gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true`, `gpu_selftest true`, and neither `gfx9_workload` nor `gfx9_compute`), is the BeFS partition of the seventh stick. The first 6 MiB is the anyboot boot code already on disk. The stick file is 2156724224 bytes, sha256 `1423a3f1b063d66e9de9d446534799d828affc0c0d89c3dd37794f6e090e3ffa`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 12:24 to 12:27 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 12:28. Disk 0 was not opened.

That stick reached the desktop on the Ryzen 5 5625U. Sign-in was uid 1001. K0, K1 and K2 completed, and `k2 baseline` shows `CP_STAT` 0, `CP_ME_CNTL` 0 and read pointer `0x3b6`. U0 wrote `deadbeef` (`seq 1 seen 1`). U1 timed out: `wb 00000000`, `seq 2 seen 1`. `CP_IB1_BASE` is `0x10000` with size 0. The fault status `0x00140d58` is a CPG write (client 6, RW 1, permission `0x5`, mapping error 1, walker error 4) at page `0xf4007ea000`, the kernel fence page. `CP_ME_CNTL` is `0x15000000`. The self-test read back `5a5a5a5a` through `r5_bo_cpu_map`. Its low `GEM_VA` at `0x10000` is `B_BAD_VALUE` because U1 left that page mapped. The high map succeeded, the indirect buffer did not retire, and the watchdog marked the device lost on the same fault. `vulkaninfo` then stopped in `AppGpu` on `mutex->owner == -1` while destroying the device. VulkanTeapot reached `vkQueueSubmit` and got `VK_ERROR_DEVICE_LOST`. `AMDGPU_INFO` `0x21` is the only ENOSYS line. U2 did not run.

### Indirect buffer, watchdog, and PRT

The fifth stick (sha256 `b97e9be5d9cca87ed9dfcb5c7ebff8add96852a7c0b759c9ba930b3a15704aeb`) reached the desktop on the Ryzen 5 5625U. K0, K1 and K2 completed. Stage `bo` created both buffers, mapped both, and read back `5a5a5a5a`. The indirect buffer was one type-2 dword, `0x80000000`. The CP did not retire it (`seen 0`). The one-second fence wait called `gpu_lost`, so the device stayed lost for the rest of the boot. `vulkaninfo` passed `vkCreateDevice` and stopped on a PRT reserve: `refuse VA_MAP bo` handle 0, `B_BAD_VALUE`, VA `0xffff800100001000`. It remained in the debugger. VulkanTeapot then hit `refuse VA_MAP mapped` on the same VMID 1 address.

The self-test buffer is now the K2 `WRITE_DATA` of `0xDEADBEEF` at `highVa + 64`, padded to 8 dwords with the GFX9 type-3 NOP `0xFFFF1000` (`PACKET3(PACKET3_NOP, 0x3FFF)`). Mesa's `ib_pad_dw_mask` for GFX is `0x7`. The ring `align_mask` `0xff` is the ring pointer; padding the indirect buffer to 256 dwords would cover the write at offset 64. The file prints `fence ok` or `fence timeout`, then the CPU value at offset 64. `vulkaninfo` has to exit before VulkanTeapot. If it is still running after 120 seconds, the self-test kills it and writes that in the file.

A client wait returns `B_TIMED_OUT` and does not mark the device lost. The retire thread does, when the oldest job has been in the ring for 5 seconds. The lost line adds `VM_L2_PROTECTION_FAULT_STATUS`, the fault address, `CP_IB1_BASE_LO`, `CP_IB1_BASE_HI`, `CP_IB1_BUFSZ`, and the VMID 1 page-table entry of the indirect buffer. Those register indexes are from `gc_9_0_offset.h`. Closing a buffer no longer waits: the buffer stays reserved until its job retires, or until the watchdog. There is no reset.

`VA_MAP` with handle 0 is valid only with the PRT flag. The page-table entry is Linux `AMDGPU_PTE_PRT`, bit 51, with `VALID` clear. `gmc_v9_0_get_vm_pte` does that and programs no further GMC 9 register for the mapping. That path writes the entry only. It does not read or write a user address. `VA_REPLACE` and `VA_CLEAR` are new calls after `SYNCOBJ_TRANSFER`. `REPLACE` clears the range and then maps the buffer, or writes PRT again when the handle is 0. `CLEAR` writes empty entries. DRM stays 3.42.0, so sparse binding stays advertised.

The host replay's stand-in records the page-table value. A PRT map, a replace, a clear and an unmap were checked there. A short wait on a job that has not retired leaves the device usable; a job aged past 5 seconds makes the next submit fail. That stand-in is not the kernel retire thread. `jam -q @r5-raw` finished at 11:38 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The image is 2147483648 bytes, sha256 `90b0cf645fbc8d9be4a5b6ce877ca3cfc9a8cdc06f38737b9469081a9289cc4b`. From that image, `libdrm-2.4.124-1`, `mesa-25.3.6-2`, `mesa_radv-25.3.6-1` and `vulkanteapot-1.0.0-1` match `distro/packages/x86_64`. The driver contains `gpu lost fault`. `r5-gpu-selftest` contains `fence ok` and `killed, it did not exit`. `libvulkan_radeon.so` has no undefined `ioctl`.

That raw image, with `gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true` and `gpu_selftest true`, is the BeFS partition of the sixth stick. The settings do not set `gfx9_workload` or `gfx9_compute`. The first 6 MiB is the anyboot boot code already on disk. The stick file is 2156724224 bytes, sha256 `9c42b8a485fb4de56778ae018c9dafe90dfbbed4f804b9333e57b7b7c2ae60c1`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 11:45 to 11:48 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 11:49. Disk 0 was not opened. This stick has not been booted.

### Fifth M4 stick

The image jammed at 10:54 Europe/Amsterdam on 6 Nov 2026 is the BeFS partition of this stick. The settings are `gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true` and `gpu_selftest true`. They do not set `gfx9_workload` or `gfx9_compute`. The stick file is 2156724224 bytes, sha256 `b97e9be5d9cca87ed9dfcb5c7ebff8add96852a7c0b759c9ba930b3a15704aeb`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 10:59 to 11:02 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 11:03. Disk 0 was not opened. The boot is in the section above.

### GTT map and the user clone

The fourth stick (sha256 `8f819d94c04358f78c998e2b14b52ed5d9a392884a85dc263508da698a5a4538`) reached the desktop on the Ryzen 5 5625U. K0, K1 and K2 completed. `vmid1 ptb` is present and there is no `vmid1 fail`. Stage `bo` created both buffers. `GEM_VA` of the VRAM buffer at the low address returned 0. `GEM_VA` of the GTT buffer at `0xffff800000000000` was `refuse VA_MAP short status 0x80000010` (`B_BAD_DATA`) with `map 0`. RADV's first buffer was the same refusal at `0xffff800100000000`. `vulkaninfo` aborted in `vkCreateDevice` with `VK_ERROR_OUT_OF_DEVICE_MEMORY`. `GEM_MMAP` returned `-2147483648` (`B_NO_MEMORY`) and the syslog has no `BO_MAP` refusal.

`get_memory_map` returns `B_OK` and ends the table with a size-0 entry, so the old count was always 0. GTT `VA_MAP` now calls `get_memory_map_etc` on the kernel area and continues when the table needs more than 256 entries. `clone_area` in the kernel clones into the kernel address space and adds the kernel protection bits. `BO_MAP` now clones into the calling team with `B_READ_AREA | B_WRITE_AREA` only. The kernel does not write through that clone. A second map from that team returns the same area. Another team gets `B_NOT_ALLOWED` until M5. The clone is deleted when the buffer is released, and left alone when the team has already ended. The source area is no longer `B_CLONEABLE_AREA`. libdrm does not delete the clone on unmap.

A failed `AMDGPU_INFO` line now includes `query 0x..`. The queries RADV 25.3.6 treats as optional stay ENOSYS. The host replay's `get_memory_map` stand-in returns 0 and a size-0 end entry, and a clone belongs to a team. A GTT map at the high address and a CPU map both pass on that stand-in. The self-test prints the CPU write and the value read back.

`jam -q @r5-raw` finished at 10:54 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. The image is 2147483648 bytes, sha256 `f41c5822d307e48f755b0e128eb64a46cb1fb40b046f183330618860ffe9d217`. From that image, `libdrm-2.4.124-1`, `mesa-25.3.6-2`, `mesa_radv-25.3.6-1` and `vulkanteapot-1.0.0-1` match `distro/packages/x86_64`. The driver contains `vm_clone_area` and `get_memory_map_etc`. `r5-gpu-selftest` contains `cpu write`. `libvulkan_radeon.so` has no undefined `ioctl`. Not booted.

### Fourth M4 stick

The image jammed at 10:13:47 Europe/Amsterdam on 6 Nov 2026 is `r5-os.image`, 2147483648 bytes. From that image, `libdrm-2.4.124-1`, `mesa-25.3.6-2`, `mesa_radv-25.3.6-1` and `vulkanteapot-1.0.0-1` match `distro/packages/x86_64`. The `radeon_hd` driver contains `radeon_hd: refuse`, `BO_CREATE`, `vmid1 fail ring` and `vmid1 ptb`. `r5-gpu-selftest` contains `stage bo`. `libvulkan_radeon.so` has no undefined `ioctl`. Login contains `r5-gpu-selftest`. The same jam printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`.

That raw image, with `gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true` and `gpu_selftest true`, is the BeFS partition of the stick. The settings do not set `gfx9_workload` or `gfx9_compute`. The first 6 MiB is the anyboot boot code already on disk. The stick file is 2156724224 bytes, sha256 `8f819d94c04358f78c998e2b14b52ed5d9a392884a85dc263508da698a5a4538`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 10:26 to 10:28 Europe/Amsterdam. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 10:30. Disk 0 was not opened. The boot is in the section above.

### Device creation is logged, and not reproduced on the host

`BO_CREATE`, `BO_MAP`, `VA_MAP`, `VA_UNMAP` and `CS_SUBMIT` each print one `radeon_hd: refuse` line for a status other than `B_OK`. The line has the reason and the handle, domain, size, VA, offset, map size and flags. The first 32 lines of a boot are kept. A `VA_MAP` that fails after writing page-table entries clears those entries and flushes. Linux `AMDGPU_GMC_HOLE_MASK` is `0x0000ffffffffffff`; the walk uses bits 12–47, so the canonical high address and the masked address select the same slots. The host VM test maps the first and last page of the high range.

The translator prints one stderr line for an ioctl error: the name, the Linux number, and errno. `GEM_CREATE` adds domains, flags, size and alignment. `GEM_VA` adds the operation. `REPLACE` and `CLEAR` also go through `r5_unknown`, with the operation in that text.

The self-test runs stage `bo` before `vulkaninfo`: 4 KiB VRAM and GTT, a low and a high `GEM_VA`, a CPU map, a NOP indirect buffer and a fence, then unmap and map of the same VA. That stage has not run on the 5625U.

A Linux `libvulkan_radeon.so` was not built. This machine has no `llvm-config` and no `pkg-config`, and the existing Mesa build is the Haiku cross build. The host replay of the first RADV buffer path (`amdgpu_va_range_alloc` with `AMDGPU_VA_RANGE_HIGH`, a 4 KiB VRAM `GEM_CREATE`, and `GEM_VA` `MAP`) returned success. A direct `GEM_VA` `REPLACE` returns `ENOSYS`. An allocation above 64 MiB is refused. Neither of those is the call inside `vkCreateDevice` on the stick. `vkCreateDevice` and an empty `vkQueueSubmit` were not run. No fourth stick.

### Third M4 stick boot: VMID 1 is up, vkCreateDevice is not

The stick sha256 `205969430991f2dd842ded1eacee228a20dc25ed261c3cf9aa0e69743b96019b` reached the desktop on the Ryzen 5 5625U. Sign-in was uid 1001. The syslog has `enable SMEP` and `enable SMAP`. K0, K1 and K2 completed (`scratch deadbeef`, `rptr 0x392`, `k2 inv 007c0001`, `k2 dma pattern 262144 cafe 0 other 0`). There is no panic. The self-test file is `stage render node: api 1.0 device 15e7 cu 7` and firmware me 167, pfp 197, mec 483.

`CTX_CREATE` built VMID 1. The syslog has `vmid1 ptb 0000000811096001 cntl 007ffe07 pages 1` and `vmid1 identity low ffffffff 0000000f high 00000000 00000000`. There is no `vmid1 fail`. The next kernel line is `abort() called` in `vulkaninfo` (`AppGpu` constructor). `vulkaninfo --summary` and VulkanTeapot both stop in `vkCreateDevice` with `VK_ERROR_OUT_OF_DEVICE_MEMORY` (-2). The captured stderr has no `Failed to allocate a buffer` and no `Failed to reserve a PRT VA region`. The syslog has no `bo limit`, no `syncobj limit` and no GPU page fault. RADV returns that Vulkan code without the buffer line when the high-VA reservation fails, or when the map after a successful allocation fails. `~/config/cache/mesa_shader_cache` has cache buckets, so shader compilation started. There is no `driverID 3` and there are no teapot pixels. Lavapipe threads were running in the debugger when `vulkaninfo` aborted; the summary never prints because that abort ends the process. No fourth stick.

### Third M4 stick

The MIDI work stays in its own work tree. This tree stayed on `cursor/gpu-m4-teapot` at `6e6e0f875e` for the jam and the image steps. `jam -q @r5-raw` finished at 09:06 Europe/Amsterdam on 6 Nov 2026, `jam_exit=0`. The same run printed `mesa_packages_ok`, `ok package paths` and `ok egl vendor`. `pin-mesa-packages.sh` could not open the HaikuPorts repository file and stopped before writing `r5-opengl.repo`. Jam continued and warned that `mesa_swpipe` and `mawk` are not available. The image still has the pinned packages.

`jam -q @r5-anyboot` started at 09:13 and finished at 09:15, `jam_exit=0`, 1168 targets. The anyboot is 2156724224 bytes. The BeFS partition at 6291456 is 2147483648 bytes and is not byte-identical to `r5-os.image`. From that partition, `libdrm-2.4.124-1`, `mesa-25.3.6-2`, `mesa_radv-25.3.6-1` and `vulkanteapot-1.0.0-1` match `distro/packages/x86_64`. The `radeon_hd` driver contains `vmid1 fail ring` and `vmid1 ptb`. `libvulkan_radeon.so` has no undefined `ioctl`. The Login binary contains `r5-gpu-selftest`.

A copy gained `/boot/home/config/settings/kernel/drivers/radeon_hd` with `gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true` and `gpu_selftest true`. It does not set `gfx9_workload` or `gfx9_compute`. That stick image is sha256 `205969430991f2dd842ded1eacee228a20dc25ed261c3cf9aa0e69743b96019b`. Python wrote it to the General UDisk (disk 1, USB bus 7) from 09:19 to 09:23 Europe/Amsterdam on 6 Nov 2026. Read-back matched at 0, at 6291456 and at 2153775104. The whole device hash matched at 09:23. Disk 0 was not opened. This stick has not been booted.

### VMID 1 turns off when the flush fails

A failed `r5_gfx9_vmid1_flush` had already written `VM_CONTEXT1_CNTL` (`0x0881`) with the enable bit. The next attempt then programmed a new root while that context was still on. The failure path now writes `0x0881` back to 0. The pages are kept and the next attempt rewrites the base from that same root. They are not freed: `vm_page_alloc` has no free, and the page stays valid. A wait without `FOR_SUBMIT` checks every handle once, before the wait. A signalled handle no longer hides a later unsubmitted one. A reset during the wait is a timeout. The host replay covers `[signalled, fresh]` without `WAIT_ALL`. Not booted.

### M4 drafts after the second stick

`docs/GRAPHICS.md` records the render node, the VMID 1 layout, the submission format and the user fence as drafts. Each section says it is not proven on the stick. The 6 Nov 2026 boot answered `GET_INFO` and stopped in `CTX_CREATE`. `docs/GPU-ARCHITECTURE.md` marks M4 not done, with that result. The design is unchanged. `AGENTS.md` and What's new are unchanged. `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md` name libdrm 2.4.124 and the Mesa RADV, Lavapipe and Zink files that were read. The packages were not audited file by file.

### Syncobj wait, VRAM sizes, and the package root

A wait without `FOR_SUBMIT` on an unsubmitted syncobj returns `B_BAD_VALUE`. On Haiku that is `EINVAL`, which is what Linux `drm_syncobj_array_wait` returns. A timeout stays for a point that was submitted and has not retired. The host replay `ok libdrm ioctl` covers a fresh syncobj, a reset syncobj, and a list that mixes a fresh syncobj with a signalled one. `FOR_SUBMIT` still waits, and that wait times out.

`GET_INFO` sets `vram_bytes` from `shared_info->frame_buffer_size` (KiB) times 1024, and copies that into `gtt_bytes`. On the 5625U, `CONFIG_MEMSIZE` reads as `0x3fffff` and is ignored, so the size is the PCI framebuffer BAR. The UMA carveout is 512 MiB. Windows shows 495 MB. The driver does not read the carveout. This is written in `distro/gpu/COMPAT`.

`/boot/home/config` is the packagefs root. The second stick's session log has `settings chown /boot/home/config: Read-only file system` once per program. `r5-desktop` no longer calls `chown` or `chmod` on `config`. The first caller in a boot writes one line, `config … is the package root and is left alone`. `config/settings`, `settings/system`, `settings/kernel`, `settings/kernel/drivers` and `config/cache` are still given to the session user. The image install of those directories is unchanged.

### Second M4 stick: context create stops on the VMID 1 ack

The stick written at 00:21 Europe/Amsterdam on 6 Nov 2026 was booted on the Ryzen 5 5625U. The self-test file records the render node (`api 1.0 device 15e7 cu 7`, firmware me 167, pfp 197, mec 483) and then:

```
radv/amdgpu: radv_amdgpu_cs_ctx_create2 failed. (2147483635)
vkCreateDevice failed with ERROR_OUT_OF_HOST_MEMORY
```

2147483635 is `-B_NO_INIT`. libdrm's `drm_ioctl` returns `-errno`, and Haiku's `B_NO_INIT` is already negative. RADV treats any context-create result other than `-EACCES` as `VK_ERROR_OUT_OF_HOST_MEMORY`. vulkaninfo throws that and `abort()`s. The syslog has no panic. It has `radeon_hd: vmid1 fail tlb` immediately before that debugger stop. K0, K1 and K2 completed on the same boot (`k2 inv 007c0001`). There are no teapot pixels, no `driverID 3`, and no `r5 libdrm: ioctl nr … is not translated`. IB flags, `QUERY_STATE2`, `GEM_CREATE`, the BO and syncobj limits, and a high `VA_MAP` were not reached: context create returns before any of those.

`r5_gfx9_vmid1_flush` wrote `r5_gfx9_tlb_req(1, 0)` and polled ack bit 0. That bit is VMID 0. Linux `gmc_v9_0_flush_gpu_tlb` waits on `ack & (1 << vmid)`. The VMID 1 poll now waits on bit 1 (`r5_gfx9_tlb_ack_mask`). The VMID 0 poll in the K2 sequence and in the stop path still waits on bit 0. The K2 invalidate word is unchanged. A failed setup clears `sVm` and names the path (`ring`, `retry`, `page`, `align`, `info`, `tlb`), so a later open does not stay stuck on `sVm.used`. `gpu_counter_freq` for PCI 15e7 is 100000 kHz, the value in Mesa's captured amdgpu query for that device. The host check `ok pte gart ih` covers the ack mask. This is not booted. No third stick was written.

### Lavapipe teapot reference

VirtualBox of the image jammed at 23:46 Europe/Amsterdam on 5 Nov 2026 wrote `~/config/cache/r5-gpu-selftest.txt`. The render node and vulkaninfo lines both say `not available, no supported GPU`. `vulkaninfo --summary` lists only llvmpipe and has no `failed` line. GLTeapot runs. VulkanTeapot shows a turning teapot. `VulkanTeapot --selftest` on Lavapipe printed:

```
device llvmpipe (LLVM 21.1.8, 256 bits), deviceType 4, driverID 13
pixel 24 24 262e38ff
pixel 192 80 262e38ff
pixel 192 192 853b16ff
pixel 192 134 a64a1cff
pixel 90 192 873c17ff
pixel 280 192 692e11ff
```

`jam -q @r5-anyboot` from `446d138551` started at 23:59 Europe/Amsterdam on 5 Nov 2026 and finished at 00:02 on 6 Nov 2026, `jam_exit=0`, 1199 targets. The anyboot is 2156724224 bytes. A copy gained `/boot/home/config/settings/kernel/drivers/radeon_hd` with `gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true` and `gpu_selftest true`. It does not set `gfx9_workload` or `gfx9_compute`. That stick image is sha256 `58fe0fc5e88b4cdda150b659294b4afbf3961cbf466f40b27873bd51b260d14b`. Python wrote it to the General UDisk at 00:21 Europe/Amsterdam on 6 Nov 2026. The device hash matched at 00:22. Read-back matched at 0, at 6291456 and at 2153775104. Disk 0, the NVMe, was not opened. The boot of this stick is the section above.

### RADV ioctl path, package paths, and the self-test launch

RADV's `ac_drm_query_gpu_info` failed on the 5625U because Mesa's `drm_ioctl()` in `src/util/os_drm.h` calls `ioctl()` and never reaches `r5_drm_ioctl()`. The missing `amdgpu.ids` line is only libdrm's ASIC-name warning. `patches/haiku-os-drm-ioctl.patch` makes `drm_ioctl()` call libdrm's `drmIoctl` on Haiku, and also when `R5_HOST_TEST` is set so the host replay uses the same branch. `drm_ioctl_write` and `drm_ioctl_write_read` go through that helper. A search of `src/amd` and `src/vulkan` found no other `ioctl()` on the DRM fd. The virtio path already uses `drmIoctl`.

`scripts/check-libdrm-symbols.py` fails if `libvulkan_radeon.so` or `libvulkan_lvp.so` has an undefined `ioctl` or `__ioctl`. The one allow-list entry is `__ioctl` for `SYNC_IOC_MERGE` (`0xc0303e03`) on a sync-file descriptor, in `radv_amdgpu_winsys_cs_submit`, `wsi_create_sync_for_image_syncobj`, and `vk_drm_syncobj_copy_payloads`. That fd is not the render node. The check reads the request immediate and rejects any other value. It printed `ok libdrm symbols`.

The host replay compiles the real `ac_linux_drm.c` against the patched header and the fake kernel. It printed `ok ac drm family RV cu 7 firmware` and `ok libdrm ioctl`. Family RV, 7 CUs, ME `0x11`, PFP `0xc5`, MEC `0x1e3`. The shared libdrm link still fails under `--no-undefined` because `r5_host_ioctl` is supplied by the test; the replay links the objects instead.

libdrm is built with prefix `/boot/system` and datadir `/boot/system/data`. `libdrm_amdgpu.so` now contains `/boot/system/data/libdrm/amdgpu.ids`. The unmodified `amdgpu.ids` from libdrm 2.4.124 is shipped at `data/libdrm/amdgpu.ids` in the libdrm package. Shipped binaries are stripped, and a build-machine RPATH is rewritten to `/boot/system/lib`. `scripts/install-mesa-packages.sh` extracts libdrm, mesa, mesa_radv, mesa_lavapipe, and vulkanteapot and fails if any file still contains `/home/nickr`. The package tool path in that script pointed at `bfs_shell/package`. It is `tools/package/package`.

Login starts `/system/bin/r5-gpu-selftest` after `dstcheck`. The launch job `x-vnd.R5OS-gpu-selftest` is removed, so it cannot start twice. The program writes `~/config/cache/r5-gpu-selftest.txt` even when `/dev/gpu/radeon_hd/0` is absent. That file is the VirtualBox check. This image has not been booted.

Jam of `@r5-raw` started at 23:44 CET on 5 Nov 2026 and finished at 23:46 CET, `jam_exit=0`, 1184 targets. The image is `generated.x86_64/r5-os.image`. The package check then printed `mesa_packages_ok`, `ok package paths`, and `ok egl vendor`. No VirtualBox boot and no second stick.

### Why chown of /boot/home/config returns EROFS

`r5-session.log` from the 5625U stick repeats `settings chown /boot/home/config: Read-only file system` and the same for `chmod`. `package_daemon` registers a volume at `/boot/home/config`. That directory is the packagefs root. packagefs does not implement `write_stat`, so `chown` and `chmod` of the mount return `B_READ_ONLY_DEVICE`. `r5-desktop` runs that call before every session program, which is why the line repeats. `config/settings` and `config/cache` are the writable directories packagefs stitches in. On the stick those two are uid 1001 mode 0700, and Mesa created `mesa_shader_cache` there as uid 1001. `config` itself stayed uid 0 mode 0755. A session user can write settings and cache. Creating a file directly in `config` fails. The same packagefs mount is how every boot, including VirtualBox, exposes `~/config`. A VirtualBox session log was not read. No code change.

### One protocol per UMP endpoint

`libmidi2.so` and the public MIDI headers are MIT. That is the same kind of exception as the GPU header and the R5 DRM library: every MIDI program loads them. The USB MIDI driver and the R5 parts of the MIDI server stay GPL-3.0-or-later. `Midi2Library.cpp` carries the MIT header. The R5 functions in `MidiLocalConsumer.cpp` and `MidiLocalProducer.cpp` are marked with MIT snippet tags. The R5 parts of `usb_midi.cpp` and `PortDrivers.cpp` are marked GPL-3.0-or-later. The Haiku functions around them keep the MIT header.

Until a Stream Configuration message arrives, an endpoint uses MIDI 1.0 protocol. `midi2_endpoint_init` stores protocol 1. `midi2_stream_configure` stores 1 or 2 and rejects any other protocol byte. A USB device starts at protocol 1 and updates that byte when a stream configuration of status `0x005` arrives.

With protocol 1, a MIDI 1.0 channel write stays type 0x2, including a note-on of velocity 0. System bytes stay type 0x1. With protocol 2, every channel voice message becomes type 0x4 (M2-104-UM D.3). A note-on of velocity 0 becomes a note-off at `0x8000`. Poly pressure and channel pressure use the 7-to-32 scale. Pitch bend uses the 14-to-32 scale, so center `8192` is `0x80000000`. Control changes 0 and 32 are held as the bank. A program change then sends the bank-valid bit with those bytes. Controllers 101 and 100, or 99 and 98, select an RPN or NRPN. The first data byte is held. Controller 38, or a later controller 6, sends status `0x2` or `0x3`. Address `0x7F`/`0x7F` is not sent. One group does not mix type 0x2 and type 0x4 channel voice.

`midi2test` checks both protocols, the scaled controller, the bank, and the RPN. That program was not run. The driver copy of the little-endian load was unused; the parser header already has `usb_midi_load_le32`, so the copy is gone. The image build treats that unused function as an error. The translator compares pointers with `0`, because a kernel file that includes the header does not have `NULL` yet. A host compile of the translator printed `ok midi protocol`. The host fuzzer, linked with `Midi2Library.cpp`, ran kernel, payload, Property Exchange, profiles, stream, and USB for 60 seconds each under AddressSanitizer and printed `ok`. No USB MIDI device was attached. `midi2test` was not run in VirtualBox.

### MIDI parsers live in libmidi2.so

Property Exchange, profiles, stream messages, and the USB descriptor parser were inline in the public headers. Those functions are now defined in `Midi2Library.cpp` and linked into `libmidi2.so`. The headers keep the names and the arguments. `midi2_pe_put14`, `midi2_pe_get14`, `midi2_stream_pack`, `midi2_stream_status`, and `midi2_profile_same` stay inline. `scripts/apply-media.py` copies the library source, `Midi2Translate.h`, and the two driver parser headers. A Haiku cross compile of `Midi2Library.cpp` succeeded. The host fuzzer, linked with that file, ran each target for one second under AddressSanitizer and printed `ok`. `midi2test` was not run. No device was attached. The library was not jammed into an image.

### MIDI parsers have a host fuzz run

`interpret_ump_buffer`, `expand_ump_to_midi1`, and `sysex7_bytes` call `usb_midi_parse.h`. The host harness includes that file, so it runs the driver code. `scripts/fuzz-midi2.sh` builds it with AddressSanitizer and UndefinedBehaviorSanitizer (`g++` 15.2.0 on WSL). The kernel target ran first for 600 seconds, then payload, Property Exchange, profiles, stream messages, and the USB descriptor parser, 600 seconds each. Each log printed `ok`. There was no sanitizer report. `midi2test` was not run. No device was attached.

### MIDI 2.0 channel voice reaches MIDI 1.0 hooks

Type 0x4 was translated only for note-off, note-on, and control change. Appendix D, Translation (D.2), also covers poly pressure, channel pressure (D.2.2), pitch bend with the least significant byte first (D.2.5), program change with the bank bit (D.2.4), and registered and assignable controllers as four control changes (D.2.3). `BMidiLocalConsumer`, `read()`, and a send to a MIDI 1.0 device use `midi2_channel_voice_to_midi1`. The pending `read()` buffer is 16 bytes, which holds the 12-byte controller sequence. Appendix D, Messages That Cannot Be Translated to MIDI 1.0 (D.2.8), stays UMP: relative controllers, per-note controllers, per-note management, and per-note pitch bend. `midi2test` checks those bytes. That program was not run. A host compile of the helper with `static_assert` passed. No device was attached.

### A MIDI 2.0 note-on of velocity 0 stays a note-on

`midi2_note_on_midi1_velocity(0)` returned 0, and MIDI 1.0 treats a note-on of velocity 0 as a note-off. Appendix D, MIDI 2.0 Note On Velocity (D.2.1), replaces a translated 0 with 1. The helper now returns at least 1 for every note-on, including 0. The same formula is `usb_midi_note_on_midi1_velocity` in the driver, because the driver does not include `Midi2Defs.h`. `midi2test` compares the two.

The other way, Appendix D, Note On/Off (D.3.1): a MIDI 1.0 note-on of velocity 0 written to a UMP endpoint becomes a type 0x4 note-off with velocity `0x8000`. Velocity 1 becomes `0x0200`. Attribute type and attribute value stay 0. Other channel bytes on that write stay type 0x2, so one group can still carry both types. `midi2test` checks both velocities and that the driver copy matches. That program was not run. A host compile of the same checks with `static_assert` passed. No device was attached.

### The wide spray overloads were not in a release

`SprayNoteOn(uchar, uchar, uint16)` and `SprayControlChange(uchar, uchar, uint32)` were exported from `libmidi2.so` in development builds from `f0c74f2520`. Renaming them to `SprayNoteOn2` and `SprayControlChange2` drops those symbols. No file in `distro/` except `midi2test` called the wide forms, and that program now uses the new names. `PortDrivers.cpp` calls the MIDI 1.0 forms. There is no HaikuPorts recipe in this tree and no package that references the symbols. `distro/VERSION` is `2026.1-dev`. The symbols are removed, not kept as aliases.

### SysEx7 is assembled per group

`BMidiLocalConsumer` kept one SysEx buffer per consumer. Two groups that start a message at the same time overwrote that buffer. The buffer is now keyed by the consumer and the group in bits 27..24 of the first word. Closing the consumer frees every group. `midi2test` does not send two groups. This is not run on a device.

### A quiet MIDI 2.0 note-on stays a note-on

`value >> 9` turned a MIDI 2.0 velocity below 512 into MIDI 1.0 velocity 0, which is a note-off. `midi2_note_on_midi1_velocity` returns at least 1 when the 16-bit velocity is not 0. Velocity 0 stays 0. Note-off is unchanged. The same rule is in `expand_ump_to_midi1`, `send_ump_as_midi1`, and the `NoteOn` hook. `midi2test` checks 1, 511 and 512. That program was not run. A cross compile of the helper with `static_assert` is the host check.

### MIDI 2.0 spray calls have their own names

`SprayNoteOn(uchar, uchar, uchar)` and `SprayControlChange(uchar, uchar, uchar)` are again the only candidates for a bare integer. `SprayNoteOn(0, 60, 100)` compiles and is a MIDI 1.0 note. The 16-bit velocity call is `SprayNoteOn2`. The 32-bit controller call is `SprayControlChange2`. The methods stay non-virtual. A cross compile of those four calls with the Haiku g++ succeeded (`n1_compile_ok`). `midi2test` was not run: it needs the MIDI server.

### Teapot patches follow freeglut

The mesh no longer turns the raw data around Y. Each control point is converted first, the way freeglut 3.4 `fghTeaset` does for `glutSolidTeapot`: GL `(x, z - 1.575, -y)` times `size / 2`, with `size` 1. Patches 0–5 are copied four times by a turn around that GL Y axis: `(x, y, z)`, `(z, y, -x)`, `(-x, y, -z)`, `(-z, y, x)`. Patches 6–9 are copied twice. The copy negates GL Z, which is the data Y, and reverses the row order. Normals take the same turn or mirror. The first row of patch 3 is forced to `(0, 1, 0)` and the first row of patch 5 to `(0, -1, 0)`. A solid patch is 8 by 8 points (`GLUT_SOLID_N_SUBDIV`). The camera looks at the origin from `(0, 0.15, 7.2)`.

A host projection of that mesh, not a guest frame, puts the lid top at pixel `(192, 134)` and the bottom center at `(192, 249)`. The side view at row 192 runs `x` 83–95, then the body 123–260, then 273–291. `--selftest` samples `(24, 24)`, `(192, 80)`, `(192, 192)`, `(192, 134)`, `(90, 192)` and `(280, 192)`. Those are background, background, body, lid edge, and the two side pieces. No Lavapipe colors exist for this mesh yet. [#4104](https://github.com/r5-operating-system/r5os/issues/4104) stays open until a picture shows the teapot.

### M4 stick boot on the 5625U

The stick sha256 `58bb5273e8271eb144b191879ea69e92f20af751b7f53d4bb02aa8fcf640cbbc` reached the desktop. The photo of `vulkaninfo` shows RADV failing and the loader continuing. The lines are:

```
/home/nickr/r5os/r5-sysroot/share/libdrm/amdgpu.ids: No such file or directory
amdgpu: ac_drm_query_gpu_info failed.
WARNING: [../src/amd/vulkan/radv_physical_device.c:2269] Code 0 : failed to initialize winsys (VK_ERROR_INITIALIZATION_FAILED)
ERROR: [Loader Message] Code 0 : setup_loader_term_phys_devs: Failed to initialize winsys (VK_ERROR_INITIALIZATION_FAILED)
vulkan_radeon.so failed with error code -3
Vulkan Instance Version: 1.4.367
```

`/boot/home/config/cache/r5-gpu-selftest.txt` is not on the stick. The cache directory has `Notifications` and `mesa_shader_cache` only. `r5-session.log` launches Tracker, Deskbar, the tray, AirPlay, the clipboard helper and two shells, then `sign-in done: No error`. It does not launch `r5-gpu-selftest`. The syslog has no panic and no shutdown line. It ends while the desktop is up.

The kernel side of this boot:

```
KERN: radeon_hd: radeon_hd_init: card(0): Radeon Renoir 1002:15E7
KERN: radeon_hd: radeon_gfx9_cp_start: R5 radeon_hd: GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed
KERN: radeon_hd: k0 ok fence
KERN: radeon_hd: k1 ok msi irq 61 eop 1 client 20 src 181 ring 0
KERN: radeon_hd: k1_wait_us 1159
KERN: radeon_hd: k2 ok gart 000000f3f0000000-000000f400000000 pte0 060000001ad44077
KERN: radeon_hd: k2 dma pattern 262144 cafe 0 other 0
KERN: radeon_hd: k2_ib wb deadbeef seq 3 seen 3
KERN: radeon_hd: gfx9 cu cc ff080000 user 00000000 active 7 bitmap 000000f7
```

The PSP load in the same boot reports CE `0x50`, PFP `0xc5`, ME `0xa7` and MEC `0x1e3`, each with status `0x0`. The settings file on the stick is still the six `true` lines, with no `gfx9_workload` and no `gfx9_compute`.

### VulkanTeapot frame, and the M4 stick

The mesh is still the wrong shape: separate quarters, squashed. The first six patches are turned a quarter turn around Y, and the later patches are mirrored on Z. freeglut 3.8.0 `fg_teapot.c` mirrors those quarters in X and Y, then rotates 270 degrees around X, scales by 0.5 and translates Z by -1.5, so the height axis stands up. That is [#4104](https://github.com/r5-operating-system/r5os/issues/4104). It is not fixed in this image. The same shape on the Ryzen 5 5625U is expected.

The window renders at 384 and shows that bitmap 1:1. The grid is 10. Positions are scaled by 0.5. The light uses the absolute value of the dot product, so both sides of a patch are lit. VirtualBox on Lavapipe, 5 Nov 2026: the window turns that shape. The title was `llvmpipe (LLVM 21.1.8, 256 bits) 13` and an fps count. `VulkanTeapot --selftest` printed:

```
device llvmpipe (LLVM 21.1.8, 256 bits)
deviceType 4
driverID 13
frames 1
fps 0
pixel 24 24 262e38ff
pixel 192 24 262e38ff
pixel 192 192 431e0bff
pixel 192 300 262e38ff
pixel 48 192 262e38ff
pixel 336 192 262e38ff
pixels recorded
```

Those pixels are the Lavapipe reference for this mesh. `r5gpuinfo` still only prints `GET_INFO`. It does not submit `0xDEADBEEF`. `r5-gpu-selftest` prints the render node, then `vulkaninfo --summary`, then `VulkanTeapot --selftest`. It does not run that submit.

`jam -q @r5-anyboot` for AMD64 started at 22:30 and finished at 22:32 Europe/Amsterdam on 5 Nov 2026, exit 0, 1227 targets. The anyboot is 2156724224 bytes, sha256 `48f2e88911dc066dbdba47821610243e9eff1b85ed1d30ccb600e6c53b3630a5`. `install-mesa-packages.sh` printed `mesa_packages_ok` and `ok egl vendor`. The image packages include `libdrm-2.4.124-1`, `mesa-25.3.6-2`, `mesa_radv-25.3.6-1`, `mesa_lavapipe-25.3.6-1`, `vulkan_loader-1.4.367-1`, `vulkan_tools-1.4.367-1` and `vulkanteapot-1.0.0-1`. That teapot package is the rebuilt binary, 73833 bytes, and its Deskbar link is `data/deskbar/menu/Demos/VulkanTeapot` to `../../../../bin/VulkanTeapot`. The launch job `x-vnd.R5OS-gpu-selftest` is in the user launch file that this jam packaged. Build stays 10048.

A copy of that anyboot gained `/boot/home/config/settings/kernel/drivers/radeon_hd` with `gfx9_ring true`, `gfx9_kernel true`, `gfx9_irq true`, `gfx9_gart true`, `gpu_render true` and `gpu_selftest true`. It does not set `gfx9_workload` or `gfx9_compute`. That stick image is 2156724224 bytes, sha256 `58bb5273e8271eb144b191879ea69e92f20af751b7f53d4bb02aa8fcf640cbbc`. It was written to the General UDisk at 22:51 Europe/Amsterdam on 5 Nov 2026. Read-back matched the stick image at 0, at 6291456 and at 2153775104, and the whole device hash matched. Disk 0, the NVMe, was not opened. This image has not been booted.

### VulkanTeapot keeps drawing

A double-click showed an empty window. `show_window()` drew the bitmap once, straight after `Show()`, and the first update cleared it. The program also rendered a single frame, and the title repeated the device name.

`TeapotView::Draw()` paints the latest bitmap. A thread renders the next frame with a turning angle, copies the pixels and calls `Invalidate()`. The title is the device name, the driverID and the fps. Closing the window stops that thread and destroys the Vulkan objects. A missing device or a failed `vkCreate` opens a `BAlert`. `--selftest` still uses the original matrix and prints the same lines.

The self-test also prints `firmware me`, `pfp` and `mec` from `GET_INFO` (indexes `0x04`, `0x05` and `0x08`). It still does not submit `0xDEADBEEF`.

`jam -q @r5-anyboot` on 5 Nov 2026 at 21:55 Europe/Amsterdam exited 0 and updated 1200 targets. The anyboot is 2156724224 bytes. VirtualBox of that whole image, VDI written at 22:00 Europe/Amsterdam: the desktop came up. VulkanTeapot showed a turning teapot. The title was `llvmpipe (LLVM 21.1.0, 256 bits) 13 416 fps`, and two seconds later `204 fps` with the teapot in another pose. A first VDI that held only the inner partition stopped in `bios_ia32 stage1`. The stick has not been written. Build stays 10048.

### M4 review 6: a binary syncobj follows the latest submit

A binary syncobj stayed signalled after the first retire, because the wait treated any `point > 0` as done. RADV's queue syncobj is signalled again by the next job. `vkQueueWaitIdle` then transferred that syncobj and woke the waiter while the new job was still running. Signalled now means `submitted > 0` and `point >= submitted`. A job stores its own sequence. `submitted` rises at submit and `point` rises at retire. `CREATE_SIGNALED` sets both to 1. Reset sets both to 0. A host signal sets both to the greater of the current values and the highest sequence, or 1 when nothing has been submitted. Transfer uses that rule. A binary destination on a live job is attached with `job->sequence`.

The host replay printed `ok libdrm ioctl` with Linux errno and again with negative errno. After a retired signal, a second live signal made the transfer wait return `ETIME` until retire. A second command submission that waited on the reused semaphore timed out while that job was live. A reset followed by a wait without `FOR_SUBMIT` returned `ETIME`.

VulkanTeapot asked for Vulkan 1.0, so `VkPhysicalDeviceDriverProperties` stayed zero and `--selftest` printed `driverID 0`. It now asks for 1.2 when `vkEnumerateInstanceVersion` reports that, and prints `driverID` only when the device is 1.2 or offers `VK_KHR_driver_properties`. Otherwise it prints `driverID unknown`.

VirtualBox, image of 20:50 (VDI of 20:58), software path: GLTeapot works. `vulkaninfo` shows one device, llvmpipe, CPU, Mesa llvmpipe. RADV finds no node. `VulkanTeapot --selftest` prints `device llvmpipe`, `deviceType 4`, `driverID 0`, and six pixels (background `262e38ff`, teapot `251006ff`). That `driverID` is the 1.0 query above. `jam -q @r5-raw` on 5 Nov 2026 at 21:29 Europe/Amsterdam exited 0 and updated 1169 targets. `install-mesa-packages.sh` printed `mesa_packages_ok` and `ok egl vendor`. The image package `vulkanteapot-1.0.0-1` is the rebuilt binary. VirtualBox of that image (VDI written at 21:34 Europe/Amsterdam): GLTeapot works. `vulkaninfo` is correct for a machine without a render node: llvmpipe only. `VulkanTeapot` prints `driverID 13`, which is Mesa llvmpipe. Build stays 10048.

### M4 review 5: syncobj transfer, and one Mesa sign test

`vkQueueWaitIdle` submits no command buffer. RADV then calls `DRM_IOCTL_SYNCOBJ_TRANSFER` because `DRM_CAP_SYNCOBJ_TIMELINE` is 1. That ioctl was ENOSYS, so the wait became `VK_ERROR_DEVICE_LOST` on a GPU and was invisible on Lavapipe. `R5_GPU_SYNCOBJ_TRANSFER` is appended after `WAIT_LIST`. A source that has already reached its point signals the destination immediately, with the same rule as `gpu_sync_signal` (`dst_point` 0 means binary). A live job that will reach the source gains the destination, and `submitted` is raised at once. Linux 6.12 `drm_syncobj_find_fence` returns `-EINVAL` when there is no fence, and `drm_syncobj_find` returns `-ENOENT` for a missing handle. Those are the two errors here. A full job list returns `ENOMEM`. Sync-file export and import stay ENOSYS. `flags` and `pad` must be 0.

`return -errno` in `xf86drm.c` and `amdgpu_*.c` is unchanged. Mesa compares those results with `== -ETIME` and the other `-E` codes, which are positive on Haiku. `r5_neg()` stays on `drmGetDevice2` and the CPU map, where Mesa tests `< 1` or any non-zero value. `ac_drm_query_info` returns `-errno` through `os_drm.h`. `radv_amdgpu_winsys.c` now tests that result with `!= 0`. The syncobj helpers return `drmIoctl`'s `-1`, so their `< 0` tests stay.

The host replay printed `ok libdrm ioctl` with Linux errno and again with negative errno. `submit_zero` waited on a transfer from a signalled queue syncobj and the wait returned signalled. A transfer with no fence returned `EINVAL`. A transfer while the queue job was still running returned `ETIME`, then signalled after retire. `check-libdrm-symbols.py` printed `ok libdrm symbols`. `jam -q @r5-raw` on 5 Nov 2026 at 21:09 Europe/Amsterdam exited 0 and updated 1169 targets. `install-mesa-packages.sh` printed `mesa_packages_ok` and `ok egl vendor`. VirtualBox was not started for this image. The VDI from 20:58 is the 20:50 image. Build stays 10048.

### M4 review 4: negative errno and the EGL vendor path

Haiku errno values are already negative. `r5_drm_get_devices2` returned `-errno` for a missing `/dev/gpu/radeon_hd`, which is a large positive count. `vk_instance.c:420` then walked `devices[]` slots that were never filled, and `vulkaninfo` and VulkanTeapot faulted on a NULL `drmDevice`. A missing directory now returns 0 devices. `r5_neg()` keeps the other R5 error returns negative. The host replay passed with Linux errno and again with negative `ENOENT`, `EINVAL`, `ENODEV`, `ENOMEM` and `ETIME`.

GLTeapot prints `No EGL renderer available!` from libglvnd `libGL.so` when the EGL vendor does not load. `mesa-25.3.6-1` names the library `./libEGL_mesa.so.0`. `mesa-25.3.6-2` named it `libEGL_mesa.so.0`, a soname with no slash, so the loader looks in the system library path and not next to the json. The path is `./libEGL_mesa.so.0` again. The new library also needs `libdrm.so.2` and `libexpat.so.1`. Both packages are on the image, and every non-weak undefined symbol resolves against those NEEDED libraries. The package now requires `lib:libexpat` and `lib:libstdc++`. The solver rejects `lib:libbe.so` and `lib:libroot.so`; `haiku >=` already pulls those two. `check-egl-vendor.py` runs from the image check.

`libposix_error_mapper` writes a positive errno back into the thread's real errno cell. That cell is shared with VulkanTeapot and libbe, so building libdrm and RADV with the mapper is not allowed. The remaining choice is to wrap the other `return -errno` sites. That is not in this image.

The first image build failed because the solver has no `lib:libbe.so`. After those two requires were dropped, `jam -q @r5-raw` on 5 Nov 2026 at 20:50 Europe/Amsterdam exited 0 and updated 1142 targets. `install-mesa-packages.sh` printed `mesa_packages_ok` and `check-egl-vendor.py` printed `ok egl vendor`. `vulkaninfo`, VulkanTeapot and GLTeapot were not started in Haiku for this image. The previous boot is the one in the review: both Vulkan programs crashed, and GLTeapot printed that it had no EGL renderer. VirtualBox was not started. Build stays 10048.

### M4 review 3: fence timeout, device choice, one syncobj wait

`vk_drm_syncobj.c` treats only `errno == ETIME` as `VK_TIMEOUT`. Haiku turns the kernel's `B_TIMED_OUT` into `ETIMEDOUT`, which is a different code. `SYNCOBJ_WAIT` and `SYNCOBJ_TIMELINE_WAIT` now return `ETIME`. The wait is one `R5_GPU_SYNCOBJ_WAIT_LIST` call, so one timeout covers every handle. Without `DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL` the first signalled handle is enough and `first_signaled` is its index. `WAIT_AVAILABLE` waits for the submitted point. That point is stored when the job is queued or when the host signals, before the GPU finishes. VulkanTeapot uses the first device that is not `VK_PHYSICAL_DEVICE_TYPE_CPU`, and Lavapipe only when that is the only kind. `--selftest` prints `device`, `deviceType` and `driverID`. Firmware versions are copied once from the PSP load into `radeon_info`, using the same `renoir` / `green_sardine` stem as that load. They stay 0 until that load runs. The submit wait can be interrupted. `drmGetDevices2` reports the vendor from `R5_GPU_GET_INFO` and prints the errno when that call fails.

The host replay printed `ok libdrm ioctl`, including a zero-timeout poll (`ETIME`) and a `WAIT_ANY` case (`first_signaled` 1). `check-libdrm-symbols.py` printed `ok libdrm symbols`. The Haiku libdrm package and `vulkanteapot-1.0.0-1` were rebuilt. `jam -q @r5-raw` on 5 Nov 2026 at 20:09 Europe/Amsterdam exited 0 and updated 1169 targets. The kernel `radeon_hd` and the accelerant linked. `install-mesa-packages.sh` printed `mesa_packages_ok`. `mesa_zink-25.3.6-1` is not in the commit. Build stays 10048. VirtualBox was not started. This has not been booted. H4, H5 and H6 were not in this pass.

### M4 review 2: devices, syncobjs, retire thread, mesa package

RADV found no device because `drmGetDevices2` does not scan `/dev/gpu/radeon_hd` on Haiku. The translator now fills one PCI `drmDevice` from `R5_GPU_GET_INFO`, including bus, device, function and subsystem. `drmGetDevice2` matches an open fd by `st_dev` and `st_ino`. The DRM version is 3.42.0, the oldest minor `ac_gpu_info.c` accepts. Later minor gates stay off. `AMDGPU_INFO_MEMORY` fills the three heaps and caps `max_allocation` at 64 MiB. Syncobj create, destroy, wait, timeline wait, reset, signal, timeline signal and query are translated. `HANDLE_TO_FD`, `FD_TO_HANDLE`, `TRANSFER`, `PRIME` and `GEM_MMAP` return ENOSYS and are named once. An unknown ioctl does the same and is not passed to the node. A binary syncobj chunk is 4 bytes. A timeline chunk is 16 bytes. A binary syncobj is a timeline whose signal stores the job sequence and whose wait waits for a point greater than 0. `CREATE_SIGNALED` sets the point to 1. `drmGetVersion` copies `min(buffer, strlen)` and always reports the real length.

Compute `available_rings` is 0. A submission that is not GFX, or that sets an IB flag, returns EINVAL. Dependency chunks wait on that sequence for five seconds before submit. `WAIT_CS` uses `FENCE_WAIT` with the call's timeout. `CS` passes `ctx_id`. `drm_amdgpu_gem_va` in libdrm 2.4.124 has no context field, so VA uses context 1. The shared VMID stays 1. The CPU-map area id is stored on `struct amdgpu_bo`. The global area table is gone. Kernel limits are 256 buffers, 256 per client, 128 syncobjs and 64 jobs. Hitting a limit prints `bo limit` or `syncobj limit`.

The end-of-pipe interrupt only wakes the `r5 gpu retire` thread. That thread retires jobs while holding the lock. Closing a client retires finished jobs and clears that client's sync pointers on jobs that are still live. A submit wait uses a five-second timeout. Firmware versions for PFP, ME, CE, RLC and MEC are read from the ucode header of `green_sardine` or `renoir`, chosen the same way as `radeon_gfx9_fw_stem`. A missing file leaves that slot 0 and does not fail `GET_INFO`.

The host replay printed `ok libdrm ioctl` and `replay peaks bo 1 sync 2`. AddressSanitizer reported no overflow. The replay is the ioctl list from `ac_linux_drm.c` and the amdgpu winsys, not a RADV process. `scripts/check-libdrm-symbols.py` printed `ok libdrm symbols` after the libdrm rebuild.

The EGL package is `mesa-25.3.6-2`. It provides `mesa`, `mesa_zink` and `mesa_eglvnd`. `BuildFeatures` fetches `file: base mesa`. The sed in `jam-r5-raw.sh` is gone. `mesa-25.3.6-1` stays out of the pin and the download directory. The selftest lines are English: `not available, no supported GPU`. VulkanTeapot `--selftest` still prints six pixels and does not compare them. There is no GPU image to record.

`jam -q @r5-raw` on 5 Nov 2026 at 19:46 Europe/Amsterdam exited 0 and updated 1269 targets. `scripts/install-mesa-packages.sh` printed `mesa_packages_ok`. The image contains `mesa-25.3.6-2` and does not contain `mesa_zink` or `mesa-25.3.6-1`. VirtualBox was not started. This has not been booted. GC 9.3 is not the default. `distro/BUILD` stays 10048.

### M4 userspace: libdrm translation, RADV, Zink, VulkanTeapot

The AMDGPU ioctls libdrm issues are translated in `distro/graphics/libdrm-r5/r5_translate.c`. `drmIoctl` on Haiku calls the four-argument ioctl. `AMDGPU_INFO` reads one `R5_GPU_GET_INFO` and copies `drm_amdgpu_info_device`, the firmware slot and the HW_IP slot straight through. Register `0x263e` is sent as `R5_GPU_READ_REG` offset `0x063e`. `amdgpu_cs_submit_raw2` chunks become the `CS_SUBMIT` lists. `GEM_VA` passes `offset_in_bo` and `map_size`. `amdgpu_bo_cpu_map` uses `BO_MAP` and `get_area_info`. `cpu_unmap` deletes that clone. The host test against a fake kernel printed `ok libdrm ioctl` (`amdgpu_device_initialize`, `amdgpu_query_info`, `amdgpu_bo_alloc` plus `cpu_map`, a low VA and a 32-bit high VA, and one `amdgpu_cs_submit_raw2`). The Haiku libdrm rebuild installed into `/home/nickr/r5os/r5-sysroot`. `scripts/check-libdrm-symbols.py` printed `ok libdrm symbols`. No symbol was missing.

Mesa 25.3.6 was already linked. Zink was only `libzink.a`. `distro/mesa/patches/haiku-zink-link.patch` links it into the Haiku EGL library, with `idep_xmlconfig` because `driParseConfigFiles` was otherwise undefined. `GALLIUM_DRIVER=zink` selects it. llvmpipe stays the default. The relink of `libEGL_mesa.so.0.0.0` exited 0. The error list is `distro/mesa/COMPAT.md`.

Packages, vendor R5OS: `libdrm-2.4.124-1`, `mesa_radv-25.3.6-1` (ICD at `add-ons/vulkan/icd.d/radeon_icd.json`), `mesa_zink-25.3.6-1` (provides `mesa`, so the image installs it instead of the llvmpipe-only `mesa` package), and `vulkanteapot-1.0.0-1`. `distro/BUILD` is 10048. What's new is "Vulkan teapot". The selftest text when the render node is absent is `niet beschikbaar, geen ondersteunde GPU`. `amd->device.cu_active_number` replaces the removed `active_cu` field.

`jam -q @r5-raw` on 5 Nov 2026 at 19:01 Europe/Amsterdam exited 0 and updated 1242 targets. `scripts/install-mesa-packages.sh` printed `mesa_packages_ok`. The image has libdrm 2.4.124, mesa_zink, mesa_devel, mesa_lavapipe, mesa_radv, the LLVM 21 runtime, the Vulkan loader, vulkan_tools and vulkanteapot. It does not have `mesa-25.3.6-1`: that package owns the same EGL file as mesa_zink. `haiku/build/jam/BuildFeatures` fetches a package named `mesa`, so `scripts/jam-r5-raw.sh` points that fetch at `mesa_zink`. `mesa_devel` and `mesa_lavapipe` require `mesa_zink == 25.3.6`.

VirtualBox was not started. There is no guest channel to sign in and run a command: the image has no VirtualBox Guest Additions. The teapot reference pixels are not recorded. `--selftest` prints six pixels and does not compare them. This has not been booted. GC 9.3 is not the default.

### M4 review: the interface is still 1.0 and has not shipped

API 1.0 has not been booted, so `r5_gpu.h` can still change. This pass is the review of the render node. It has not been booted.

Every ioctl copies with `user_memcpy` after `is_user_address_range`. The kernel does not dereference a user pointer. The fourth ioctl argument is checked against the struct `size` field. `GET_INFO` still accepts a short buffer. The AMD block that follows the common info is `drm_amdgpu_info_device` from libdrm 2.4.124, then 32 firmware slots and 10 `HW_IP` slots. `family` is `AMDGPU_FAMILY_RV` (142). `external_rev` comes from NBIO `RCC_DEV0_EPF0_STRAP0` (`nbio` segment 2, index `0x000f`, mask `0x0F000000`), the same register as `nbio_v7_0_get_rev_id`. Barcelo and Cezanne (`0x15e7`, `0x1638`) add `0xa1`. Renoir (`0x1636`) adds `0x91`. The PCI revision is stored separately and is not that input. Firmware versions are 0: this driver does not read a PSP version yet. GFX and compute `HW_IP` are 9.3, with IB start alignment 32 and size alignment 4.

`CS_SUBMIT` takes user lists of IBs, wait syncobjs and signal syncobjs. The whole IB must already be mapped. `IB_BASE_HI` is `upper_32_bits & 0xffff`. The `RELEASE_MEM` address is the kernel MC address of the fence page plus 2048. That page is not mapped in VMID 1. The end-of-pipe interrupt signals the job's syncobjs and wakes one condition variable. `FENCE_WAIT`, the ring-full wait and syncobj waits loop on that variable and compare the sequence or the point. A timeout of 0 does not mark the device lost. A fence timeout still does, and does not reset the GPU.

`VA_MAP` and `VA_UNMAP` take a BO offset and a size. Each BO records its ranges and rejects an overlap. A GTT BO is a kernel area (`B_FULL_LOCK`, kernel read/write, cloneable) and `BO_MAP` clones it into the caller, the same way as VRAM. User VRAM comes from a free list. Kernel page tables stay on the bump allocator. `BO_FREE` and the last close wait for that client's last sequence, clear the PTEs, flush the TLB, and only then free the pages. The lock is created in `init_driver`. Syncobjs belong to the client and are dropped on close. VMID 1 is still built once and reused.

The host test printed `ok gpu api 1.0 walk`, including the IB high mask `0x8000`, the strap revision, the free list and the overlap check. `jam -q radeon_hd` exited 0. The libdrm Haiku edits are `distro/graphics/libdrm-r5/patches/haiku-xf86drm.patch`. The Mesa `unistd.h` include is a unified diff in `distro/mesa/patches/haiku-os-drm-ioctl.patch`. Mesa 25.3.6 `ninja` exited 0 after `patches/haiku-libdrm-dep.patch`: `libvulkan_radeon.so` and `libvulkan_lvp.so` linked. `scripts/check-libdrm-symbols.py` printed `ok libdrm symbols`. Zink is the static archive `libzink.a` in that build; there is no Gallium DRI shared object. AMDGPU ioctl translation is not done, and neither library is packaged into the image. VulkanTeapot is not built. VirtualBox was not started. This has not been booted.

### M4 programs VMID 1 and does not ship RADV yet

`origin/main` contains M3 (`71d5144efd`, pull request #4098) and `claude/m4-plan` (`d6b1bc09c6`, pull request #4099).

The user address space for GC 9.3 is the Linux v6.12 layout: low range `0x10000`–`0x800000000000`, high range `0xffff800000000000`–`0xffffffffffbfe000`. The walk is four levels with 9-bit indexes. That section in `docs/GRAPHICS.md` is not fixed. No boot has programmed VMID 1.

The render node name is `gpu/radeon_hd/0`. `GET_INFO` reads the shader-array registers, masks the inactive CUs to 8, and logs the bitmap. It does not hardcode 7. Without `gpu_render true` every other call returns `B_NOT_ALLOWED`. With that key, creating a context builds the VMID 1 tables: root in `VM_CONTEXT1_PAGE_TABLE_BASE_ADDR`, depth 3, block size 0, end page `2^36-1`, and an empty identity aperture. `SYSTEM_ACCESS_MODE` is not written. The TLB flush uses engine 0. `CS_SUBMIT` appends an indirect buffer with VMID 1 in bits 24–27 and a 64-bit `RELEASE_MEM` with `INT_SEL` 2. `FENCE_WAIT` sleeps on the end-of-pipe semaphore. A timeout marks the device lost and does not reset the GPU. `BO_EXPORT` and `BO_IMPORT` return `B_UNSUPPORTED`.

The teapot control points are freeglut 3.8.0 `src/fg_teapot_data.h`. The file's permission text is the X11/MIT grant. Copyright 1999-2000 Pawel W. Olszta. The header is `distro/apps/vulkanteapot/fg_teapot_data.h`. Haiku `glut_teapot.c` is not used. VulkanTeapot itself is not built.

libdrm 2.4.124, sha256 `ac36293f61ca4aafaf4b16a2a7afff312aa4f5c37c9fbd797de9e3c0863ca379`, is installed in `/home/nickr/r5os/r5-sysroot`. The Haiku edit defines `makedev` and opens `/dev/gpu/radeon_hd/<n>`. AMDGPU ioctls are not translated. Mesa 25.3.6 configured with Vulkan `amd,swrast` and Gallium `llvmpipe,zink`, and found libdrm 2.4.124. The compile stops in two Haiku gaps. `radv_physical_device.c:2143` calls `major` and `minor`, which Haiku does not declare. `libsync.h:57` uses `_IOWR`, which the Haiku headers do not define, while compiling `radv_amdgpu_cs.c`. RADV is not in this image. VulkanTeapot is not built.

The host test printed `ok gpu api 1.0 walk`. The kernel driver, `r5gpuinfo` and `r5-gpu-selftest` linked. `jam -q @r5-anyboot` exited 0. The anyboot image is 2156724224 bytes, sha256 `06ed2b06583fe314a71f0eef7d3dc453c8ee22a079b512b3a6231fb69d69c216`. The stick copy, with `gfx9_ring`, `gfx9_kernel`, `gfx9_irq`, `gfx9_gart`, `gpu_render` and `gpu_selftest` set, is sha256 `19b5d9d9b9194ad186b5bb4b4ee949b95a04a3c60a01c9702124aaaea29c6d3c`. It was written at 17:24 Europe/Amsterdam on 5 Nov 2026. Read-back matched at 0, 6291456 and 2153775104. Disk 0 was not opened. This image has not been booted. VirtualBox was not started. VulkanTeapot is not in the image.

### M3 is the fixed kernel sequence

The user shut down the 15:29 session from the desktop and reported no panic. The syslog exported while that desktop was up still ends before `radeon_hd_uninit`, so the stop registers are not in that file. Milestone M3 in `docs/GPU-ARCHITECTURE.md` is done. The sequence is `GFX9 kernel on GC 9.3 (fixed)` in `docs/GRAPHICS.md`, and `AGENTS.md` locks it the same way as the ring, the workload and compute. `gfx9_kernel`, `gfx9_irq` and `gfx9_gart` stay off until the settings file says so. GC 9.3 is not the default. The next milestone is M4.

### The GART DMA and the GART indirect buffer landed

The stick written at 15:29 Europe/Amsterdam on 5 Nov 2026, sha256 `7f137a27d566fa2493648b1852e92620baf1c404cad43f8f71da98a1e4e85d47`, booted on the 5625U. The desktop came up. The syslog has no panic. Tracker logged `R5 tracker: Tracker from distro` and Deskbar logged `R5 deskbar: BarApp from distro`. The accelerant logged `GFX9 owned by the kernel`. The log ends on the running desktop. There is no `radeon_hd_uninit`, no `GFX9 kernel start already done this boot`, and no shutdown. MSI vector 61 is not freed. The stop order and a second open in the same boot were not exercised.

K0 and K1 landed again. The syslog lines are `scratch deadbeef`, `rptr 00000392`, `dwords 914`, `fence landed`, `ib_seq 1 seen 1`, `ib_rptr 0000039e wptr 0000039e`, `compute_c0 ok seq 2 seen 2`, `compute_c1 ok bad 0`, `compute_c2 ok bad 0 ticks 16656`, `compute_c3 ok bad 0 ticks 63750`, `compute_ratio 3.8`, `dma_1m_bad 0 ticks_1m 8464`, `dma_8m_bad 0 ticks_8m 54854`, `dma_ratio 6.4`, `k0 ok fence`, `k1 ok msi irq 61 eop 1 client 20 src 181 ring 0`, and `k1_wait_us 1132`.

K2 programmed the table, the DMA matched `kK2Pattern`, and the indirect buffer in the GART area completed. The syslog lines are:

```
k2 agp bot 00000000 top 00000000 0000000000000000-0000000001000000
k2 map count 8 pages 256
k2 pte last 060000001b6cc077 got 060000001b6cc077 tail 0600000812c98077
k2 ptb 0000000812c18001 got 12c18001 00000008
k2 inv 007c0001
k2 ok gart 000000f3f0000000-000000f400000000 pte0 060000001b78d077
k2 dma a5a5a5a5 a5a5a5a5 a5a5a5a5 a5a5a5a5
k2 dma pattern 262144 cafe 0 other 0
k2_ib wb deadbeef seq 10 seen 10
```

`k2 ok` is logged only when the DMA submission returned and every one of the 262144 dwords is `0xA5A5A5A5`, and the GART indirect buffer submission returned. `wb deadbeef` is the word that buffer writes. Sequence 10 is that buffer's fence, and `seen 10` is the same value read back. There is no `k2 fault` line and no `GFX9 workload failed` line. The command processor was not halted. The contract update is the section above.

### The GFX ring wraps and the kernel stops the GPU before it unmaps

K2 still uses one constant, `kK2Pattern` (`0xA5A5A5A5`), for the DMA packet and the readback. The log is the first four dwords, then `k2 dma pattern`, `cafe` and `other`. The first dword that is neither the pattern nor `0xCAFEDEAD` is logged with its index. The GART indirect buffer runs only when the submission landed and every dword matches.

Later submissions no longer refuse when the write pointer plus the packet would pass 1024. `r5_gfx9_ring_space` is `ringDwords - (wptr - rptr) - 1`. The read pointer comes from the 64-bit writeback at the fence plus 256 when that word is non-zero, otherwise from `CP_RB0_RPTR`. Each dword is stored at `(wptr + i) & (dwords - 1)`. The doorbell and the poll slot receive the write pointer that keeps counting. The first fill of 914 dwords is the same packet. The host test checks the twelve indexes from 1022: 1022, 1023, then 0 through 9. It printed `ok dwords 73 submit 12` and `ok pte gart ih`.

`radeon_hd_uninit` calls `r5_gfx9_kernel_stop` before any `delete_area`. Stop halts the command processor (ME, PFP and CE) and the MEC, writes the saved `VM_CONTEXT0_CNTL` when K2 stored one, issues the same TLB invalidate as K2, clears `IH_RB_CNTL` and `CP_INT_CNTL_RING0`, removes the interrupt handler, turns MSI off, and then deletes the system area and the pool mapping. A second open in the same boot logs `GFX9 kernel start already done this boot` and does not start the GPU again. K0 and K1 packets are unchanged.

`jam -q @r5-anyboot` exited 0 (1189 targets). The kernel driver contains `k2 dma pattern`, `k2 dma other` and `GFX9 kernel start already done this boot`. The image was written to the General UDisk at 15:29 Europe/Amsterdam on 5 Nov 2026, sha256 `7f137a27d566fa2493648b1852e92620baf1c404cad43f8f71da98a1e4e85d47`. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. The settings are `gfx9_ring`, `gfx9_workload`, `gfx9_compute`, `gfx9_kernel`, `gfx9_irq` and `gfx9_gart`. The boot is the section above. The syslog from that boot has no shutdown.

### K2 checks the same pattern the DMA packet writes

The K2 readback compared with `0x5A5A5A5A` while `radeon_gfx9_dma_ib` writes `0xA5A5A5A5`. Both the K2 packet and the K2 check now use `kK2Pattern`, which is `0xA5A5A5A5`. The K0 calls keep the previous packet bytes. After the DMA, the log is the first four dwords, then the count equal to the pattern, the count still `0xCAFEDEAD`, and the count of anything else. A value that is neither logs its first index and the dword. The GART indirect buffer runs when the submission landed and every dword matches the pattern. K0 and K1 are unchanged.

`jam -q @r5-anyboot` exited 0. The kernel driver contains `k2 dma pattern`. The image was written to the General UDisk at 15:14 Europe/Amsterdam on 5 Nov 2026, sha256 `fc3ae076f41407362fbbd555de7867521b9c4c5dc056fe1b877b9dc143ef4575`. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. The settings are `gfx9_ring`, `gfx9_workload`, `gfx9_compute`, `gfx9_kernel`, `gfx9_irq` and `gfx9_gart`. This image has not been booted.

### The GART DMA fence landed and the dword check missed

The stick written at 14:56 Europe/Amsterdam on 5 Nov 2026, sha256 `313e46d73a6dccdd85734a9ca01f2a662c8d7d6d7dcb2f88dc8664cd79ada770`, booted on the 5625U. The desktop came up. There was no panic. Tracker logged `R5 tracker: Tracker from distro` and Deskbar logged `R5 deskbar: BarApp from distro`. The accelerant logged `GFX9 owned by the kernel`.

K0 and K1 landed again. The syslog lines are `scratch deadbeef`, `rptr 00000392`, `dwords 914`, `ib_seq 1 seen 1`, `ib_rptr 0000039e wptr 0000039e`, `compute_c0 ok seq 2 seen 2`, `compute_c1 ok bad 0`, `compute_c2 ok bad 0 ticks 16682`, `compute_c3 ok bad 0 ticks 58876`, `compute_ratio 3.5`, `dma_1m_bad 0 ticks_1m 8468`, `dma_8m_bad 0 ticks_8m 48908`, `dma_ratio 5.7`, `k0 ok fence`, `k1 ok msi irq 61 eop 1 client 20 src 181 ring 0`, and `k1_wait_us 1130`.

K2 programmed the table and the DMA submission completed. The syslog lines are:

```
k2 agp bot 00000000 top 00000000 0000000000000000-0000000001000000
k2 map count 8 pages 256
k2 pte last 060000001b74f077 got 060000001b74f077 tail 0600000812c98077
k2 ptb 0000000812c18001 got 12c18001 00000008
k2 inv 007c0001
k2 fail gart 000000f3f0000000-000000f400000000 pte0 060000001b810077
k2_dma_bad 262144
k2_ib wb deadbeef seq 0 seen 9
k2 fault 00000000 MORE_FAULTS 0 WALKER_ERROR 0 PERMISSION_FAULTS 0 MAPPING_ERROR 0 CID 0 RW 0 addr 0000000000000000 cntl 007ffe01 cp 00000000 grbm 00003028
```

The page-table base read back as written: physical `0x812c18000` with the valid bit. The last PTE read back as written, including `MTYPE_UC` and the executable bit. The invalidate request was `0x007c0001`. There is no `GFX9 workload failed` line for this DMA. `seen 9` is the fence sequence, so the release completed. The fault status is zero. `k2_dma_bad 262144` is every dword of the 1 MiB buffer. The DMA packet writes `0xA5A5A5A5`, which is the value the K0 check accepts. The K2 check compares with `0x5A5A5A5A`. The log does not record the dword the CPU read, so a buffer that stayed `0xCAFEDEAD` is still possible. The GART indirect buffer was not submitted. The failure path then halted the command processor. `docs/GRAPHICS.md`, `AGENTS.md` and the M3 row stay as they are.

### The page table base is the framebuffer offset

The 14:19 boot faulted a write on the first GART page with `WALKER_ERROR` and `MAPPING_ERROR`. `VM_L2_PROTECTION_FAULT_ADDR` holds a page number, so the byte address is that register shifted left by 12. For `0x0f3f0000` that is the GART start `0xf3f0000000`. The walker did not read the table. K2 now writes `VM_CONTEXT0_PAGE_TABLE_BASE_ADDR` as `(MC_VM_FB_OFFSET << 24) + tableOffset`, then `AMDGPU_PTE_VALID`, the same value as `amdgpu_gmc_pd_addr` plus `gmc_v9_0_get_vm_pde`. The physical address is rejected when it fails the Linux `BUG_ON` mask `0xFFFF00000000003F`. The written value and the read-back are logged as `k2 ptb`.

`gmc_v9_0_gart_init` sets `gart_pte_flags` to `AMDGPU_PTE_MTYPE_VG10(0, MTYPE_UC) | AMDGPU_PTE_EXECUTABLE`. `MTYPE_UC` is 3 in `vega10_enum.h` and the field sits at bit 57 in `amdgpu_vm.h`. A system page is now `0x0600000123450077` for physical `0x123450000`. After the table is filled, K2 issues the same `sfence` as `radeon_visible_barrier` and reads the last mapped PTE and the tail PTE back before `VM_CONTEXT0_CNTL` and before the TLB flush.

`VM_INVALIDATE_ENG0_REQ` in `gc_9_0_sh_mask.h` has `FLUSH_TYPE` as two bits at 16, then `INVALIDATE_L2_PTES`, `INVALIDATE_L2_PDE0`, `INVALIDATE_L2_PDE1`, `INVALIDATE_L2_PDE2` and `INVALIDATE_L1_PTES`. `gmc_v9_0_get_invalidate_req` for VMID 0 and flush type 0 is `0x007c0001`. K2 logs that value as `k2 inv`. A fault log now names `MORE_FAULTS`, `WALKER_ERROR`, `PERMISSION_FAULTS`, `MAPPING_ERROR`, `CID` and `RW`, and prints the byte address. The host test covers the PTE, the alignment, the invalidate word and the previous fault status `0x00040d5b`. K0 and K1 are unchanged.

The host test printed `ok dwords 73 submit 12` and `ok pte gart ih`. Jam `@r5-anyboot` exited 0. The driver inside `haiku-r1~beta6_r5_2026.1_dev-1-x86_64.hpkg` contains `k2 fail ptb readback`. The image was written to the General UDisk at 14:56 Europe/Amsterdam on 5 Nov 2026, sha256 `313e46d73a6dccdd85734a9ca01f2a662c8d7d6d7dcb2f88dc8664cd79ada770`. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. The settings are `gfx9_ring`, `gfx9_workload`, `gfx9_compute`, `gfx9_kernel`, `gfx9_irq` and `gfx9_gart`. The boot is the section above.

### The GART DMA faulted at the start of the window

The stick written at 14:19 Europe/Amsterdam on 5 Nov 2026, sha256 `d022bbed0832034b0c39698b4bed89ec5e0648b12d74c90f278e2a4f34896ca5`, booted on the 5625U. The desktop came up. There was no panic. Tracker logged `R5 tracker: Tracker from distro` and Deskbar logged `R5 deskbar: BarApp from distro`. The accelerant logged `GFX9 owned by the kernel`.

K0 and K1 match the previous boot. The syslog lines are `scratch deadbeef`, `rptr 00000392`, `dwords 914`, `fence landed`, `ib_seq 1 seen 1`, `ib_rptr 0000039e wptr 0000039e`, `compute_c0 ok seq 2 seen 2`, `compute_c1 ok bad 0`, `compute_c2 ok bad 0 ticks 16680`, `compute_c3 ok bad 0 ticks 60033`, `compute_ratio 3.5`, `dma_ratio 7.9`, `k0 ok fence`, `k1 ok msi irq 61 eop 1 client 20 src 181 ring 0`, and `k1_wait_us 1129`.

K2 programmed the page table and then the DMA fence did not land. The syslog lines are:

```
k2 agp bot 00000000 top 00000000 0000000000000000-0000000001000000
k2 map count 8 pages 256
GFX9 workload failed: fence CP_STAT 0x80018200 GRBM_STATUS 0xa0003028 rptr 0x3fe fence 0x0 wb 0x0
GFX9 stall grbm 0xa0003028 grbm2 0x50000008 cp 0x80018200 cpc 0x0 int 0x0 vm 0x40d5b vmlo 0xf3f0000 vmhi 0x0
k2 fail gart 000000f3f0000000-000000f400000000 pte0 000000001b755067
k2_dma_bad 4294967295
k2_ib wb deadbeef seq 0 seen 0
k2 fault 00040d5b addr 0f3f0000 00000000 cntl 007ffe01 cp 80018200 grbm a0003028
```

`0xf3f0000` is the GART start `0xf3f0000000` shifted by 16. The first page-table entry is physical `0x1b755000` with valid, system, snooped, readable and writable. The command processor had consumed the packet (`rptr 0x3fe`) and the fence writeback stayed 0. The failure path halted the command processor. The indirect buffer in the GART area was not submitted. `k2_dma_bad 4294967295` is that sentinel, not a dword count. `docs/GRAPHICS.md`, `AGENTS.md` and the M3 row stay as they are.

### The kernel asks for the GART translation count

K2 on the 5625U stopped at `k2 fail memory map` because `get_memory_map` returns `B_OK` (0) on success. The next image calls `get_memory_map_etc(B_CURRENT_TEAM, …, &count)` and walks exactly `count` entries. It logs `k2 map count` and `pages`. `MC_VM_AGP_BOT` and `MC_VM_AGP_TOP` are 16 MiB units and `TOP` is inclusive, so bot 0 and top 0 are `0`-`0x1000000`. The log prints that window, or `off` when bot is above top. The registers are not written. `r5_gfx9_gart_range` refuses a GART block that overlaps that window. The host test printed `ok dwords 73 submit 12` and `ok pte gart ih`, including the 16 MiB window and an overlap refusal. K0 and K1 are the same packets.

`jam -q @r5-anyboot` for AMD64 finished at 14:13 Europe/Amsterdam on 5 Nov 2026 with exit 0 (1189 targets updated). The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `deecfb928e6f74d806cf2d45dd58f6a866e1caf6915558d11e5dea9282796984`. The stick copy is the same size, sha256 `d022bbed0832034b0c39698b4bed89ec5e0648b12d74c90f278e2a4f34896ca5`. The kernel driver contains `k2 map count`, `k2 agp bot`, `k0` and `k1_wait_us`. It was written raw to the General UDisk at 14:19 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. The boot is the section above.

### The kernel GFX9 start reached the desktop

The stick written at 13:46 Europe/Amsterdam on 5 Nov 2026, sha256 `1e98f708cb8036b84410e041a764c6cb70a46193b1474fe1a20e7e31a963712b`, booted on the 5625U. There was no panic. Tracker logged `R5 tracker: Tracker from distro` and Deskbar logged `R5 deskbar: BarApp from distro`. The accelerant logged `GFX9 owned by the kernel` and did not start the command processor again.

The pool mapping is `gfx9 pool 0xfce07e9000+0xf817000`. K0 matches the earlier fence, workload and compute. The syslog lines are `scratch deadbeef`, `rptr 00000392`, `dwords 914`, `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`, `ib_seq 1 seen 1`, `ib_rptr 0000039e wptr 0000039e`, `compute_c0 ok seq 2 seen 2`, `compute_c1 ok bad 0`, `compute_c2 ok bad 0 ticks 16652`, `compute_c3 ok bad 0 ticks 59194`, `compute_ratio 3.5`, `dma_1m_bad 0 ticks_1m 8468`, `dma_8m_bad 0 ticks_8m 67216`, `dma_ratio 7.9`, and `k0 ok fence`.

K1 arrived on MSI. The syslog lines are `allocate_io_interrupt_vectors: allocated 1 vectors starting from 61`, `msi enabled: 0x0085`, `k1 ok msi irq 61 eop 1 client 20 src 181 ring 0`, and `k1_wait_us 1130`. Client 20 is `0x14` and source 181 is the CP end-of-pipe on ring 0. The wait was 1130 µs.

K2 stopped before a page table or a DMA. The syslog lines are `k2 agp bot 00000000 top 00000000 on` and `k2 fail memory map`. `get_memory_map` returns `B_OK`, which is 0, and ends the list with a zero entry. The check treats 0 as failure, so the translation was dropped. AGP bot and top are both 0. `MC_VM_AGP_TOP` is inclusive and the unit is 16 MiB, so that register pair is the window `0`-`0x1000000`, not a zero-length aperture. The boot logged `on` because the check was only `bot > top`, and the range check did not look at AGP. The command processor was not halted. `docs/GRAPHICS.md`, `AGENTS.md` and the M3 row in `docs/GPU-ARCHITECTURE.md` stay as they are until K2 lands.

### The kernel writes the GFX9 ring through a kernel mapping

The stick from 13:11 Europe/Amsterdam on 5 Nov 2026 reached the desktop loader and then stopped in the kernel debugger. The panic is `SMAP violation: user-mapped address`, in `r5_gfx9_prepare`, called from `r5_gfx9_kernel_start` and `radeon_hd_init` while `app_server` opened the device. The visible VRAM window is mapped with `B_READ_AREA | B_WRITE_AREA`, so the page has the user bit set. The accelerant writes that pointer from user mode. The kernel store of the ring fill hits SMAP. No K0, K1 or K2 line was reached. The syslog was not read; the machine was still in the debugger and the stick was not on this host.

`radeon_hd_init` does not map a second window. After `gfx9_ring` and `gfx9_kernel` are both on, and the PCI id is `15e7`, `1636` or `1638`, `r5_gfx9_kernel_start` maps only the pool, from `vram_window_phys + vram_pool_offset` for `vram_pool_bytes`, with `B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA` and write combining. The kernel allocator returns `kernel_window + (aligned - vram_pool_offset)`. `r5_gfx9_kernel_stop` deletes that area. With `gfx9_kernel` off, the driver maps nothing extra. A refused or failed map leaves `gfx9_owner` unset and does not start the command processor. The cloneable window is unchanged.

`jam -q @r5-anyboot` for AMD64 finished at 13:42 Europe/Amsterdam on 5 Nov 2026 with exit 0 (7041 targets updated). The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `34ef7d6e47c6baa6349b5f7e46cfc3af7168b0907af535d4fb3b199b9dbb5929`. The stick copy is the same size, sha256 `1e98f708cb8036b84410e041a764c6cb70a46193b1474fe1a20e7e31a963712b`. It was written raw to the General UDisk at 13:46 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. The kernel driver contains `gfx9 pool`, `k0`, `k1_wait_us`, `k2_dma_bad` and `k2_ib`. The boot of this stick is the section above.

### The kernel starts the GFX9 command processor

This is milestone M3 for R5. The stick below was booted and panicked in `r5_gfx9_prepare` before the command processor started. See the section above.

The fixed sequences now live in one file, `gfx9_start.cpp`, and both the accelerant and the kernel driver link it. The packet bytes are the ones that landed the fence, the indirect buffer, the DMA fill and the compute dispatches. The user chose GPL-3.0-or-later for that file on 5 Nov 2026. `docs/LICENSING.md` says the kernel add-on contains that code, the combined add-on follows GPL-3.0-or-later, and the Haiku parts stay MIT. The `r5_pstate` kernel line is unchanged.

The doorbell clone, the visible-pool allocator, the firmware read and the MMIO size check stay in each host. `radeon_gpu_ring_boot` stays in the accelerant: it reads the settings and calls the shared start. No function that mixes Haiku and R5 code was moved. The kernel does not write a file. It stores the same lines in `radeon_shared_info`, and the accelerant writes `radeon-gfx.txt` from that text. When `gfx9_owner` is the kernel, the accelerant logs `GFX9 owned by the kernel` and does not start the GPU again.

Both hosts read one settings file, `/boot/home/config/settings/kernel/drivers/radeon_hd`. `gfx9_kernel`, `gfx9_irq` and `gfx9_gart` default to false. This stick sets `gfx9_ring`, `gfx9_workload`, `gfx9_compute`, `gfx9_kernel`, `gfx9_irq` and `gfx9_gart` to true.

The host test printed `ok dwords 73 submit 12` and `ok pte gart ih`. The page-table check expects `0x12345000` with valid, system, snooped, readable and writable, and with the Vega MTYPE clear. Linux v6.12 `amdgpu_vm.h` puts that MTYPE at bits 58:57. `gmc_v9_0.c` uses `MTYPE_NC` (0) for GC 9.3 system memory, so those bits stay clear. The range under framebuffer `0xf400000000` is `0xf3f0000000`-`0xf400000000`. It does not overlap the system aperture `0xf400000000`-`0xf420000000` (`0x3d0000`-`0x3d0800` in 256 KiB units). The interrupt entry matches `amdgpu_ih_decode_iv_helper`: client in bits 7:0, source in 15:8, ring in 23:16. CP end-of-pipe is client `0x14` (`SOC15_IH_CLIENTID_GRBM_CP`) and source 181 (`GFX_9_0__SRCID__CP_EOP_INTERRUPT`).

`soc15d.h` defines `DATA_SEL(x)` as `x << 29` and `INT_SEL(x)` as `x << 24`. The K1 release writes `INT_SEL(2)` into that same dword. The K0 packets are unchanged. The interrupt ring is the Vega10 ring 0: 64 KiB, writeback on, rings 1 and 2 left off. OSSSYS base `0x10A0`, GC base `0x2000`, NBIO segment 2 `0xD20`. MSI uses `pci_module_info` through `B_PCI_MODULE_NAME`, the same `get_msi_count`, `configure_msi` and `enable_msi` the HDA driver uses. This tree has no `pci_x86` type with that signature. A miss turns the ring and `CP_INT_CNTL_RING0` off and removes the handler. The GART test still runs from the K0 fence, whether or not the interrupt landed.

The ring holds 1024 dwords. K0 with the workload and the compute path writes 998. The interrupt submission and the GART DMA submission fit (1022). The following indirect buffer, the one that lives in the GART area, does not. That submit is refused before it touches the command processor. That is the existing ring limit.

Both hosts built with `-Wall -Werror`. The only warning is the existing unused `igpLaneInfo` in `connector.cpp`. `jam -q @r5-anyboot` for AMD64 finished at 13:06 Europe/Amsterdam on 5 Nov 2026 with exit 0 (8392 targets). The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `e51c404cef57f5bd4fcb8e53e9539e717876eff0a16e39fdfc7d4913a6dfb8c8`. The stick copy is the same size, sha256 `df6b5cbf887cb4d36162e11c14b2137d530bd2d0d3f0ace7fe1eeaeab7c991a6`. It was written raw to the General UDisk at 13:11 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. The kernel driver contains `k0`, `k1`, `k1_wait_us`, `k2`, `k2_dma_bad` and `k2_ib`. The accelerant contains `GFX9 owned by the kernel` and `fence landed`.

What's new and `distro/BUILD` are unchanged. `docs/GRAPHICS.md`, `AGENTS.md` and `docs/GPU-ARCHITECTURE.md` stay as they are until a boot confirms the result.

### The GFX9 command processor dispatches compute

This is milestone M2 for R5. The fence and the indirect-buffer check stay, and the check still runs first. After that fence, and only when the same `radeon_hd` settings file says `gfx9_compute true`, the command processor runs four compute dispatches. The image does not ship the file. With the ring on and this key absent, the log line is `GFX9 compute off`. This stick sets `gfx9_ring true` and `gfx9_compute true`. It does not set `gfx9_workload`, so the DMA fill does not run. If both keys are set, the fill runs only after the four dispatches and uses sequences 6 and 7. The workload-only path still uses sequences 2 and 3, and its packets are unchanged.

Stage P writes `0xDEADBEEF` and waits for sequence 1. C0 dispatches one group of `r5_empty` (`s_endpgm`) as sequence 2. C1 dispatches one group of `r5_fill`, 64 threads, into a 4 KiB buffer the CPU filled with `0xCAFEDEAD`, sequence 3. C2 dispatches 16384 groups (1,048,576 threads, 4 MiB) as sequence 4. C3 dispatches 65536 groups (4,194,304 threads, 16 MiB) as sequence 5. A thread `i` stores `i * 3 + 7`. The rest of the 4 KiB buffer must stay `0xCAFEDEAD`. A miss logs the stage, the sequence, and the value seen, plus `CP_STAT`, `GRBM_STATUS`, `GRBM_STATUS2`, `GRBM_STATUS_SE0`, `CP_STALLED_STAT1`, `CP_STALLED_STAT2`, `CP_CPF_STATUS`, `CP_RB0_RPTR`, `CP_ROQ_RB_STAT`, `GRBM_READ_ERROR`, `GRBM_READ_ERROR2`, and the VM fault status and address. It also logs the `COMPUTE_*` readback. Then it writes `CP_ME_CNTL` with the halt mask and does not run a later stage. It does not restore the stage-1 registers. `GRBM_GFX_INDEX` is not read over MMIO. The command processor writes it, broadcast `0xe0000000`, with `SET_UCONFIG_REG` offset `0x200`.

`GRBM_STATUS` `SPI_BUSY` is bit 22 (`0x00400000`). `GRBM_STATUS_SE0` `SPI_BUSY` is bit 27 (`0x08000000`).

The shader source is `gfx9_compute.s`. The `r5_fill` instructions are unchanged. Ubuntu LLVM 18.1.8 assembled it with `llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx90c -mattr=-xnack -filetype=obj gfx9_compute.s -o gfx9_compute.o`. The disassembly matches the source instruction for instruction. `r5_empty` is the 4 bytes `0xbf810000`. `r5_fill` is 36 bytes. Kernel-descriptor byte 48 is `COMPUTE_PGM_RSRC1` `0x000c0000` and byte 52 is `COMPUTE_PGM_RSRC2` `0x00000084`, for both kernels. That RSRC2 is `USER_SGPR` 2, `TGID_X_EN` 1 and `TIDIG_COMP_CNT` 0. `gfx9_compute_shader.h` is generated from that object. The object file is not committed.

The indirect buffer is 73 dwords and fits in the 4 KiB buffer. The host test compared one group and 16384 groups dword for dword, checked every `SET_SH_REG` offset against `index - 0x0c00` and against `(0x2000 + index) - 0x2c00`, and checked that the shader address is 256-byte aligned and that `COMPUTE_PGM_LO` is that address shifted right by 8. It printed `ok dwords 73 submit 12`. The submission is the same 12 dwords as the workload, including `INDIRECT_BUFFER_VALID`. Linux `gfx_v9_0_ring_emit_ib_gfx` still does not set that bit. The named constants match Linux v6.12 `soc15d.h`, `gfx_v9_0.c`, `gc_9_0_offset.h`, `gc_9_0_sh_mask.h` and `vega10_enum.h`: `PACKET3_DISPATCH_DIRECT` `0x15`, `PACKET3_EVENT_WRITE` `0x46`, `CS_PARTIAL_FLUSH` 7 with `EVENT_INDEX` 4, `PACKET3_ACQUIRE_MEM` `0x58` with coherency `0x28c40000`, and `PACKET3_SET_SH_REG` `0x76`. No header value differed from the brief.

The ring holds 1024 dwords. This path writes 914 + 12 + four times 12 = 974. With the DMA fill as well, that is 998. The existing check still refuses a wrap.

What's new and `distro/BUILD` are unchanged.

`jam -q @r5-anyboot` for AMD64 finished at 11:58 Europe/Amsterdam on 5 Nov 2026 with exit 0 (8389 targets). The linked accelerant contains `GFX9 compute off`, `GFX9 compute failed:`, `compute_c0`, `compute_c1`, `compute_c2`, `compute_c3`, `compute_ratio`, `compute_regs`, `GFX9 workload off`, `fence landed` and `GFX9 ring contract verified`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `7e2ca7807c8a952a940a4d955f9d3f1053853f463c8f074e025469dd01229891`. A copy gained `home/config/settings/kernel/drivers/radeon_hd` with `gfx9_ring true` and `gfx9_compute true`. That file does not contain `gfx9_workload`. That stick image is 2156724224 bytes, sha256 `e978a0c67f23d3d3104c1ad641e55e906373f5d6a53cdf87a334fe0a4f5de410`. It was written to the General UDisk at 12:03 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. The settings text read back from the stick at file offset 1515616256. Disk 0 was not opened.

That stick reached the desktop on the Ryzen 5 5625U. One `Welcome to the Haiku boot loader!`. `GFX9 ring contract verified`. `CP_MEC_CNTL` went from `0x50000000` to `0x0`. The log says `GFX9 workload off`. The lines are `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`, `GFX9 workload ib wb 0xdeadbeef seq 1 seen 1 rptr 0x39e wptr 0x39e`, `GFX9 compute_c0 ok seq 2 seen 2`, `GFX9 compute_regs pgm f4010030 00000000 rsrc 000c0000 00000084 threads 64 user 01004000 000000f4 se0 ffffffff`, `GFX9 compute_c1 ok bad 0 first 0 got 00000000 want 00000000`, `GFX9 compute_c2 ok bad 0 ticks 16664`, `GFX9 compute_c3 ok bad 0 ticks 65426` and `GFX9 compute_ratio 3.9`. `radeon-gfx.txt` has the same `ib_*` and `compute_*` lines. Every checked dword was correct. The 16 MiB dispatch took 3.9 times the 4 MiB dispatch, inside the expected range of about 3 to 4. Between those two lines the USB stick logged `operation 0x35 failed` with sense `Invalid field in CDB`. The next compute stage still completed. Tracker started. There is no panic. The scanout was not changed. That sequence is now `GFX9 compute on GC 9.3 (fixed)` in `docs/GRAPHICS.md`. A boot with `gfx9_compute` absent was not run. Other AMD GPUs were not tested. VirtualBox was not tested. ARM64 and RISC-V were not tested. QEMU does not have this GPU. The plan's milestone table still says M2 is "brief ready". That file was not edited.

### The GFX9 command processor fills memory

The indirect-buffer check stays, and it still runs first. After that fence, the command processor fills memory with `DMA_DATA`. The CPU writes zeros into an 8 MiB buffer. The first submission fills 1 MiB with `0xA5A5A5A5` and takes a GPU counter before and after. The second submission fills all 8 MiB the same way, as eight 1 MiB packets. Linux v6.12 `soc15d.h` says `DATA_SEL(3)` sends the 64-bit GPU counter. `PACKET3_DMA_DATA` is `0x50`. `SRC_SEL(2)` is the constant. `DST_SEL(0)` is the destination address. The byte count is bits 20:0, and `0x100000` fits. The header calls the high destination address bits 7:0. On this machine that half is `0xf4`, so the stored dword is inside those bits. The packet does not set `CMD_DAS`.

What's new and `distro/BUILD` are unchanged.

`jam -q @r5-anyboot` for AMD64 finished at 10:54 Europe/Amsterdam on 5 Nov 2026 with exit 0 (8390 targets). The linked accelerant contains `GFX9 workload dma`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `31cd94cbd1719a28e3fff8e3631704d60fb4c3cd0607e84cbb0287abedcb790d`. A copy gained `home/config/settings/kernel/drivers/radeon_hd` with `gfx9_ring true` and `gfx9_workload true`. That stick image is 2156724224 bytes, sha256 `221a4837006941b4f23981db9ef35bb831bb05404a1b70ebb247fba1f252e9a4`. It was written to the General UDisk at 10:59 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0 was not opened.

That stick reached the desktop on the Ryzen 5 5625U. One `Welcome to the Haiku boot loader!`. `GFX9 ring contract verified`. `CP_MEC_CNTL` went from `0x50000000` to `0x0`. The lines are `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`, `GFX9 workload ib wb 0xdeadbeef seq 1 seen 1 rptr 0x39e wptr 0x39e` and `GFX9 workload dma 1m bad 0 ticks 8470 8m bad 0 ticks 67209 ratio 7.9`. `radeon-gfx.txt` says `ib_wb deadbeef`, `ib_seq 1 seen 1`, `ib_rptr 0000039e wptr 0000039e`, `dma_1m_bad 0 ticks_1m 8470`, `dma_8m_bad 0 ticks_8m 67209` and `dma_ratio 7.9`. Both fills are clean. The 8 MiB fill took 7.9 times the 1 MiB fill, so the time grew with the work. Tracker started. There is no panic. The scanout stayed the firmware picture. That sequence is now `GFX9 workload on GC 9.3 (fixed)` in `docs/GRAPHICS.md`. A boot with the ring on and `gfx9_workload` absent was not repeated after this fill. `gfx9_paint` is not implemented. Other AMD GPUs were not tested. VirtualBox was not tested. ARM64 and RISC-V were not tested. QEMU does not have this GPU.

### A GPU write after the GFX9 fence

The fence that landed is a scratch word the command processor stores. This step asks the GPU to write ordinary memory. It runs only after that fence is `0xdeadbeef`, and only when the same `radeon_hd` settings file also says `gfx9_workload true`. The image does not ship the file. With the ring on and this key absent, the log line is `GFX9 workload off` and the first ring is unchanged.

The submission is 12 dwords at the write pointer 914: `INDIRECT_BUFFER` of a 5-dword `WRITE_DATA`, then `RELEASE_MEM`. The indirect buffer writes `0xdeadbeef` at fence+1024. The release writes the sequence at fence+1088. The CPU stores `0xcafedead` and 0 in those slots first. The sequence starts at 1. The new write pointer is 926 (`0x39e`). A miss writes `CP_ME_CNTL` with the halt mask and does not restore the stage-1 registers. The scanout stays the firmware picture.

The packet names match Linux v6.12 `soc15d.h` and `vega10_enum.h`. `CACHE_FLUSH_AND_INV_TS_EVENT` is `0x14`. `PACKET3_WRITE_DATA` is `0x37`, `PACKET3_INDIRECT_BUFFER` is `0x3f`, and `PACKET3_RELEASE_MEM` is `0x49`. Linux `gfx_v9_0_ring_emit_ib_gfx` does not set `INDIRECT_BUFFER_VALID`. This packet does, because that is the bit the test sequence asks for. The high half of the indirect-buffer address is kept in 16 bits, the same mask as the existing writeback. On this machine that half is `0xf4`, so the stored value is the full address.

What's new and `distro/BUILD` are unchanged.

`jam -q @r5-anyboot` for AMD64 finished at 09:57 Europe/Amsterdam on 5 Nov 2026 with exit 0 (8390 targets). The linked accelerant contains `GFX9 workload off`, `GFX9 workload failed:` and `GFX9 workload ib`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `a15c2db4d8df82e6e837b138a504d72ae81248302b13779f305f3df7468d407a`. A copy gained `home/config/settings/kernel/drivers/radeon_hd` with `gfx9_ring true` and `gfx9_workload true`. That stick image is 2156724224 bytes, sha256 `2a5cb8dbc5cfcd52af5d74a6e1149b0f563ba313876ce3ff6a2909786ff6295a`. It was written to the General UDisk at 10:05 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0 was not opened. The settings file read back as those two lines.

That stick reached the desktop on the Ryzen 5 5625U. One `Welcome to the Haiku boot loader!`. `GFX9 ring contract verified`. `CP_MEC_CNTL` went from `0x50000000` to `0x0`. The lines are `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed` and `GFX9 workload ib wb 0xdeadbeef seq 1 seen 1 rptr 0x39e wptr 0x39e`. `radeon-gfx.txt` says `ib_wb deadbeef`, `ib_seq 1 seen 1` and `ib_rptr 0000039e wptr 0000039e`. Tracker started. There is no panic. The scanout stayed the firmware picture. Other AMD GPUs were not tested. VirtualBox was not tested. ARM64 and RISC-V were not tested. QEMU does not have this GPU.

### The first GFX9 packet lands on the 5625U

The GFX ring fetched 152 dwords and stopped, scratch stayed `0xcafedead`, and `CP_MEC_CNTL` was `0x50000000`. Linux starts the MEC in `gfx_v9_0_kiq_resume` before the GFX ring. Writing `CP_MEC_CNTL` to 0 and waiting 50 µs, only after both MEC PSP items return status 0, makes the PFP idle before the doorbell. The 914-dword clear-state stream then runs, and scratch becomes `0xdeadbeef`.

The same 08:11 image was booted a second time with no code change and reproduced that result. The phase snapshot that read `GRBM_GFX_INDEX` through segment `0xA000` is gone, so that `0xc200` read error is gone with it. The short test rings are gone. The clear-state stream, the scratch packet, the MEC start, and the stall note on a miss stay. `MC_VM_MX_L1_TLB_CNTL` still keeps `ECO_BITS`. The type-2 NOP padding is unchanged and is not executed. The aperture high check now refuses a value that would overflow after adding 1.

The ring is off unless `~/config/settings/kernel/drivers/radeon_hd` says `gfx9_ring true`. Userland looks up `B_USER_SETTINGS_DIRECTORY` and then `/kernel/drivers/radeon_hd`. The image does not ship that file. Tonga through Vega 20 are not claimed. The IP-discovery row is not compiled in. A DCN chip with no boot framebuffer is not claimed, and `app_server` moves on to VESA or the framebuffer once it asks past the published devices. Before the ME is unhalted the driver reads the ring setup back and logs `GFX9 ring contract verified`, or logs every mismatch and restores the ring. The apply scripts refuse a firmware blob or a clear-state header whose sha256 is not the one in `THIRD_PARTY_NOTICES.md`.

What's new and `distro/BUILD` are unchanged. Nothing here is on by default, and the panel is still the firmware picture.

The 08:11 stick, sha256 `73a9a97a5cc06a789baec24befa83cf8523be2a43c8d3209914a426fe22cc1c2`, reached the desktop on the Ryzen 5 5625U twice. Tracker started. There is no panic. Scratch was `0xdeadbeef` and the read pointer was `0x392` both times.

`jam -q @r5-anyboot` for AMD64 finished at 08:54 Europe/Amsterdam on 5 Nov 2026 with exit 0 (8389 targets). The apply printed the eleven firmware sha256 lines and the two clear-state header lines, and each matched `THIRD_PARTY_NOTICES.md`. A copy of `renoir_pfp.bin` with the first byte flipped, kept under `/tmp`, made `apply-amdgpu-fw.py` exit before copying. The linked accelerant contains `GFX9 ring off`, `fence landed`, `GFX9 ring contract verified` and `GFX9 ring contract:`. It does not contain `GFX9 phase` or `try writedata`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `1a1e8379d10461d0d2fb98aa1eef47f3f2033d1f704382ff284060287ea0776d`. Boot 1 used that image plus `home/config/settings/kernel/drivers/radeon_hd` containing `gfx9_ring true`. That stick, sha256 `406a47c457d912c490999094c0ac7f4715690e7eecf033aa43cfac4529620fdd`, was written at 09:12 Europe/Amsterdam on 5 Nov 2026 and booted once on the 5625U. One `Welcome to the Haiku boot loader!`. `GFX9 ring contract verified`. `CP_MEC_CNTL` went from `0x50000000` to `0x0`. The line is `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`. `radeon-gfx.txt` says `scratch deadbeef` and `packet yes`. Tracker started. There is no panic. The scanout stayed the firmware picture. No `GFX9 ring contract:` mismatch. Boot 2 used the image without that settings file, sha256 `1a1e8379d10461d0d2fb98aa1eef47f3f2033d1f704382ff284060287ea0776d`, written at 09:21 Europe/Amsterdam on 5 Nov 2026. One boot-loader welcome. The line is `GFX9 ring off, set gfx9_ring in the radeon_hd driver settings`. There is no mode 2, no PSP load, and no `radeon-gfx.txt`. Tracker started. There is no panic. The scanout stayed the firmware picture. Other AMD GPUs were not tested. Polaris and Vega are now not claimed. A hybrid laptop was not tested. VirtualBox was not tested. ARM64 and RISC-V were not tested. QEMU does not have this GPU. `scripts/run-qemu-r5.sh` boots `r5-os.image`, which is still the file from 3 Nov 2026, 19:24 Europe/Amsterdam. That process was started and then stopped. The new anyboot ISO was not booted in QEMU.

### The MEC is started before the GFX ring

Linux v6.12 `gfx_v9_0_cp_compute_enable(true)` writes `CP_MEC_CNTL` to 0 and waits 50 µs. `mmCP_MEC_CNTL` is `0x008d`, base index 0. `MEC_ME1_HALT` is bit 30 and `MEC_ME2_HALT` is bit 28. The accelerant does that write after the `rlc` snapshot and before the ring registers, and only when both MEC PSP items (type 4 and type 5) returned status 0. There is no KIQ queue and no MQD. A failure path writes that saved value back before `radeon_gfx9_restore_saved`. Two such calls sit after the new code. The log line is `GFX9 CP_MEC_CNTL`.

The phase snapshot also reads `GRBM_READ_ERROR` (`0x0016`), `GRBM_READ_ERROR2` (`0x0017`), `GRBM_GFX_INDEX` (`0x2200`, base index 1), `CP_MEC_CNTL`, `CP_CPC_STATUS` (`0x0084`) and `RLC_GPM_STAT` (`0x4c40`, base index 1). A seventh point, `mec`, follows the write. The file line adds `rerr`, `rerr2`, `gfxidx`, `mec`, `cpc` and `rlcstat`.

`GRBM_READ_ERROR` in `gc_9_0_sh_mask.h`: `READ_ERROR` is bit 31, `READ_MEID` is bits 23:22, `READ_PIPEID` is bits 21:20, and `READ_ADDRESS` is bits 17:2 (mask `0x0003fffc`, shift 2). The dword offset is that field shifted right by 2. `RLC_GPM_STAT` has `GFX_POWER_STATUS` at bit 1 and `GFX_CLOCK_STATUS` at bit 2. `GRBM_GFX_INDEX` broadcast is `SE_BROADCAST_WRITES`, `INSTANCE_BROADCAST_WRITES` and `SH_BROADCAST_WRITES`, together `0xe0000000`.

From the previous boot, now named from that header: `CP_STALLED_STAT2` `0x20` is `PFP_RCIU_READ_PENDING` (bit 5). `CP_STALLED_STAT1` `0xc00` is `ME_HAS_ACTIVE_CE_BUFFER_FLAG` (bit 10) and `ME_HAS_ACTIVE_DE_BUFFER_FLAG` (bit 11). `CP_CPF_STATUS` `0x10000000` is `GRBM_CPF_STAT_BUSY` (bit 28). `GRBM_STATUS` bit 5 is `RSMU_RQ_PENDING`. It is already set in the `boot` value `0x3028`, with the command processor halted, so it does not explain the stall. `CP_PFP_HEADER_DUMP` is not a header readout. The earlier conclusion that `0xdef0def0` showed the absence of a PM4 header does not hold. The PFP is already busy at `unhalt`, before a packet is fetched.

`jam -q @r5-anyboot` for AMD64 finished at 08:06 Europe/Amsterdam on 5 Nov 2026 with exit 0 (8389 targets). The linked accelerant contains `GFX9 CP_MEC_CNTL` and `rerr`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `73a9a97a5cc06a789baec24befa83cf8523be2a43c8d3209914a426fe22cc1c2`. The build package is 41073319 bytes, sha256 `9074df93b7730b3e155c348832e03a6cfdda0deae314d6fd543ef67f46d13017`. It was written raw to the General UDisk at 08:11 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop on the Ryzen 5 5625U. There is no panic. Tracker started. The scanout stayed the firmware picture. `CP_MEC_CNTL` went from `0x50000000` to `0x0`. At `unhalt`, before the doorbell, `CP_STAT` is `0x0`, `CP_RB0_RPTR` is `0` and `CP_ROQ_RB_STAT` is `0`. The PFP is idle there. After the doorbell the read pointer and the writeback both reach `0x392`, the same value as the 914-dword write pointer. The syslog line is `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`. `radeon-gfx.txt` says `scratch deadbeef` and `packet yes`. `writedata` and `full2` were not submitted.

`GRBM_READ_ERROR` is `0` at `boot` and `0x80030800` from `mode2` through `bell`. Bit 31 is `READ_ERROR`. `READ_MEID` and `READ_PIPEID` are 0. `READ_ADDRESS` bits 17:2 give dword offset `0xc200`. `GRBM_READ_ERROR2` is `0x20000`, which is `READ_REQUESTER_RSMU`. `RLC_GPM_STAT` is `0xf40016` at `boot` and `mode2`, then `0xb40016`. Bits 1, 2 and 4 stay set: `GFX_POWER_STATUS`, `GFX_CLOCK_STATUS` and `GFX_PIPELINE_POWER_STATUS`. Bit 22, `RLC_EXEC_ROM_CODE`, is set only in the first two samples.

The same 08:11 image was booted again on the 5625U, with no code change. The second syslog starts at a second `Welcome to the Haiku boot loader!`. It reproduced on a second boot. The lines are again `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`, `GRBM_READ_ERROR` `0` at `boot`, and `0x80030800` at `mode2`. Tracker started. There is no panic.

`0x80030800` is not a register the PFP was waiting on. Linux v6.12 `gc_9_0_offset.h` defines `mmGRBM_GFX_INDEX` as `0x2200` with base index 1. The phase snapshot read that index through `kGfx9Seg1` (`0xA000`). `radeon_gfx9_byte` adds the segment and the index, which is `0xc200`, and that is the address in the error. The read runs at `boot`, before `mode2`, on the CPU path. The value `0` stored for `gfxidx` is not the register. It has nothing to do with the stall.

### The Renoir golden list writes GCEA_PROBE_MAP

Linux v6.12 `gfx_v9_0.c` defines `mmGCEA_PROBE_MAP` as `0x070c` with base index 0. `golden_settings_gc_9_1_rn` programs that register with mask `0xffffffff` and value `0x0000cccc`. The accelerant now saves, writes and restores that row with the other golden registers. The log line is `GFX9 golden GCEA_PROBE_MAP`.

The same start also reads `CP_STAT`, `GRBM_STATUS`, `GRBM_STATUS2`, `CP_STALLED_STAT1`, `CP_STALLED_STAT2`, `CP_CPF_STATUS`, `CP_PFP_HEADER_DUMP`, `CP_ROQ_RB_STAT`, `CP_RB0_RPTR`, `CP_ME_CNTL` and `RLC_CNTL` at six points: `boot`, `mode2`, `psp`, `rlc`, `unhalt` and `bell`. `gc_9_0_offset.h` defines `mmCP_PFP_HEADER_DUMP` as `0x01a2` and does not say that a read consumes a header. The stall line already read it once. These six reads use that same offset. The syslog line is `GFX9 phase`. `radeon-gfx.txt` stores one `phase` line per point.

The load order from the previous stick is unchanged. The ring is unchanged. `jam -q @r5-anyboot` for AMD64 finished at 00:40 Europe/Amsterdam on 5 Nov 2026 with exit 0 (8389 targets). The linked accelerant contains `GFX9 phase` and `GFX9 golden GCEA_PROBE_MAP`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `6bbb653c3bcce41ea2f1cb07f0a1ed427cf71bebda9927f9e167a5d0e5bbb639`. The build package is 41077907 bytes, sha256 `06453be2e0a07926d674dbfb54e223ff2f82993c12ed4fed351cd1931986103d`. It was written raw to the General UDisk at 07:39 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop on the Ryzen 5 5625U. There is no panic. Tracker started. The scanout stayed the firmware picture. `GCEA_PROBE_MAP` read `0` and read back `0xcccc`. Scratch stayed `0xcafedead`. `CP_RB0_RPTR` stopped at `0x98`. The `bell` line matches the 00:15 stall: `CP_STAT` `0x84808200`, `CP_ROQ_RB_STAT` `0x180019`, `CP_CPF_STATUS` `0x94000023`. The stall read one step later is `CP_STAT` `0x84008200`. `RLC_GPM_GENERAL_6` is again `0x59` after `green_sardine_rlc.bin` and `0` after the F32 enable.

`CP_STAT` is `0` at `boot`, `mode2`, `psp` and `rlc`. `CP_ME_CNTL` is `0x15000000` at those four points, so the halt bits are still set and the firmware did not leave the command processor running. At `unhalt`, before the doorbell, `CP_STAT` is `0x80008000` (bit 31 and bit 15, the PFP), `CP_RB0_RPTR` is still `0` and `CP_ROQ_RB_STAT` is still `0`. `GRBM_STATUS` is `0xa0003028`, `CP_STALLED_STAT1` is `0xc00` and `CP_STALLED_STAT2` is `0x20`. The fetch of the ring starts only at the doorbell.

`CP_PFP_HEADER_DUMP` is `0xdef0def0` at `boot` and `mode2`. After the PSP load each later read is the next value: `0xdef1def1`, `0xdef2def2`, `0xdef3def3`, `0xdef4def4`, then `0xdef5def5` on the stall line. The offset header does not document a side effect. This sequence is what a read that advances a counter looks like, and it is not a PM4 header. The step from the `rlc` line to the `unhalt` line is that same step, so it does not by itself show that the PFP took a packet. `writedata` and `full2` again logged a rptr of `0x98` and were not submitted.

### The PSP loads the CP firmware before it loads the RLC

On the 23:22 stick the PSP accepted RLC before PFP, CE, ME and MEC. Linux `psp_load_non_psp_fw` sends CE, PFP, ME, MEC and the MEC jump table first, then the three RLC lists, and RLC_G last. Its comment says the RLC autoload starts after the PSP has the rest of the GFX firmware. This stick uses that order. The ring, the GFXHUB setup and the clear-state stream are unchanged.

After `SETUP_TMR`, and after every PSP command, the log reads `RLC_CNTL` and `RLC_GPM_GENERAL_6`. Before F32 is enabled, `RLC_GPM_GENERAL_6` is cleared. The log then records the value before the clear, the value read back, the value 50 µs after the enable, and the value 10 ms later. `radeon-gfx.txt` stores those four as `rlc_gen6`. The file's ucode version is `0x3c`. The dword `0x59` is not in the file.

`jam -q @r5-anyboot` for AMD64 finished at 00:07 Europe/Amsterdam on 5 Nov 2026 with exit 0 (8389 targets). `gpu.o` was rebuilt at 00:04. The linked accelerant contains `PSP after` and `RLC GENERAL_6`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `a5dd01984580d3f9934283a3d1500260723483ab196e0aadcfff6c5480017a6f`. The build package is 41073241 bytes, sha256 `647a6061ae074d7557ea4c802eaf7e6d95c0d8b97da965dfbe3849433d22b4fd`. It was written raw to the General UDisk at 00:15 Europe/Amsterdam on 5 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop on the Ryzen 5 5625U. There is no panic. Tracker started. The scanout stayed the firmware picture. Every PSP command returned status `0x0`, in this order: CE, PFP, ME, MEC body, MEC jump table, `rlc-cntl`, `rlc-gpm`, `rlc-srm`, RLC_G. `RLC_CNTL` and `RLC_GPM_GENERAL_6` stayed `0` through the jump table and the three lists. The line after `green_sardine_rlc.bin` is `RLC_CNTL 0x1 GENERAL_6 0x59`. The clear read back `0`. Fifty microseconds and 10 ms after the F32 enable, `GENERAL_6` was still `0`. Scratch stayed `0xcafedead`. `CP_RB0_RPTR` stopped at `0x98`. `CP_STAT` is `0x84808200`. `CP_PFP_HEADER_DUMP` is `0xdef0def0`. `CP_ROQ_RB_STAT` is `0x180019`. `CP_STALLED_STAT2` is `0` on this boot; it was `0x20` on the 23:22 stick. The other stall registers match that stick.

### The GFXHUB TLB and L2 cache are turned on before the ring

The 22:46 stick reached the desktop. `SETUP_TMR` and the MEC body returned status `0x0`. `CP_STAT` changed from `0x80808200` to `0x80008200`: bit 23, `RCIU_BUSY`, is clear. `PFP_BUSY` and `ROQ_RING_BUSY` stayed set, and the read pointer still stopped at `0x98`.

`gfxhub_v1_0_init_tlb_regs` and `gfxhub_v1_0_init_cache_regs` now run after the system aperture. `MC_VM_MX_L1_TLB_CNTL` enables the L1 TLB, sets `SYSTEM_ACCESS_MODE` to 3, sets `MTYPE` to uncached and sets `ATC_EN`. `SYSTEM_APERTURE_UNMAPPED_ACCESS` stays clear. `VM_L2_CNTL` enables the L2 cache and fragment processing, sets context-1 identity mode to 1, and clears the PDE0 tag mode, the PDE fault class and the identity fragment size. `VM_L2_CNTL2` invalidates the L1 TLBs and the L2 cache. `VM_L2_CNTL3` is `mmVM_L2_CNTL3_DEFAULT` (`0x80100007`) with `BANK_SELECT` 9 and `L2_CACHE_BIGK_FRAGMENT_SIZE` 6, which is `0x80130009`. The four registers are restored with the rest of the snapshot. The log records the old and new L1 and `VM_L2_CNTL` values.

The stall line now also reads `CP_CPF_STATUS`, `CP_CPF_BUSY_STAT`, `CP_CPF_STALLED_STAT1`, `CP_STALLED_STAT1`, `CP_STALLED_STAT2`, `CP_BUSY_STAT`, `CP_PFP_HEADER_DUMP` and `CP_ROQ_RB_STAT`. The first submitted ring is the 914-dword clear-state stream. The write-data ring and a second clear-state ring (`full2`) run only if that read pointer can be forced back to 0. The uconfig ring stays compiled and is not submitted.

`jam -q @r5-anyboot` for AMD64 finished at 23:08 Europe/Amsterdam on 4 Nov 2026 with exit 0 (8389 targets). `gpu.o` was rebuilt at 23:05. The linked accelerant contains `GFX9 L1_TLB` and `GFX9 stall cpf`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `70ad36ea6d46f78085ce108a2fe955a2155663282d03c2f6a63d57799d3d91df`. The system package inside it is the build package, 41073644 bytes, sha256 `ad63f232bcd8939f75b1b18f5b9a7d076d87e5957e7293e5cc12616c6c7a9b55`, at offset 1684320256. A first raw write stopped at the EFI partition, offset 2153775104, because Windows had mounted that partition. The partition table was cleared, the rest of the image was written, and the boot sector was restored. The finished stick was written at 23:22 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop on the Ryzen 5 5625U. There is no panic. Tracker started, and the first-login script ran. The scanout stayed the firmware picture. `L1_TLB` went from `0x2501` to `0x3d59` and `L2_CNTL` from `0x80602` to `0x80603`. `SETUP_TMR`, the RLC lists, RLC, PFP, CE, ME, the MEC body and the MEC jump table all returned status `0x0`. Scratch stayed `0xcafedead`. `CP_RB0_RPTR` went from `0` to `0x80` at the doorbell and then `0x98`, with the write pointer at 914. `CP_STAT` is `0x84808200`: the previous `0x80008200` plus bit 23, `RCIU_BUSY`, and bit 26. `CP_CPF_STALLED_STAT1` is `0x1`, `RING_FETCHING_DATA`. The UTCL2 and GFXHUB translation-wait bits in that register are clear. `writedata` and `full2` did not start, because the read pointer stayed `0x98`. The registers were restored.

### The GFX9 ring uses the firmware MC window, not the UMA offset

On the 5625U the 22:03 stick logged `MC_VM_FB_OFFSET 0x810` and `aperture low 0x3d0000 -> 0x20400`. `0x3d0000 << 18` is `0xF400000000`. That is `MC_VM_FB_LOCATION_BASE << 24`, the firmware MC window. `0x810 << 24` is `0x810000000`, `MC_VM_FB_OFFSET`, the physical UMA carveout. Linux `gmc_v9_0_vram_gtt_location` keeps those apart. `amdgpu_gmc_vram_mc2pa` is `mc_addr - vram_start + vram_base_offset`.

The accelerant was using the offset as `vram_start`. It wrote `MC_VM_FB_LOCATION_BASE` to `0x810` and left `MC_VM_FB_LOCATION_TOP` at the firmware top, and it moved the system aperture onto the physical pages. The ring, the clear-state buffer and the PSP buffers were programmed at `0x810000000 + offset`.

`FB_LOCATION` is no longer written. The system aperture is widened only when it does not already cover the MC window. The ring, writeback, poll, clear-state buffer and PSP command buffers use `FB_LOCATION_BASE << 24` plus the byte offset. `MC_VM_SYSTEM_APERTURE_DEFAULT_ADDR` uses the physical carveout. `SETUP_TMR` is sent again: command 5, `virt_phy_addr` set, `buf_phy_addr` the MC address, `system_phy_addr` the carveout. The region is 4 MiB, naturally aligned. A missing page or a finished non-zero status is logged and the GFX loads still run. A PSP fence timeout still stops the start.

`RLC_CNTL` was `0x1` during that PSP load, and `RLC_GPM_GENERAL_6` stayed `0x59` after a file whose header version is `0x3c`. F32 is now halted, and the serdes is polled, before `LOAD_IP_FW`. If the load or the ring test fails, `RLC_CNTL` and `RLC_CGCG_CGLS_CTRL` are written back to their values from before the halt.

`radeon-gfx.txt` records `fb_location`, `fb_top`, `fb_offset`, `ring_mc` and `ring_pa`.

`jam -q @r5-anyboot` for AMD64 finished at 22:41 Europe/Amsterdam on 4 Nov 2026 with exit 0 (8401 targets). `gpu.o` was rebuilt at 22:38. The linked accelerant contains `FB_LOCATION`, `RLC halted before PSP`, and `SETUP_TMR mc`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `3bfb8941aa5874e8b28f066dcc19b461dc4c9db0e204363aa310e268b18d4484`. The system package inside it is the build package, 41067950 bytes, sha256 `7bead33cab3ea49d1f544458ebf6a301c01177b5d0b430b49d8c7ad0a58c92b9`. It was written raw to the General UDisk at 22:46 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed up. `FB_LOCATION` is `0xf400-0xf41f` and `FB_OFFSET` is `0x810`. The ring MC address is `0xf4007e9000` and the physical address is `0x8107e9000`. The system aperture stayed `0x3d0000` to `0x3d0800`. The default page is physical `0x8107eb000`. `SETUP_TMR` finished with status `0x0`, MC `0xf400c00000`, physical `0x810c00000`, fence `0x1`. The MEC body, type 4, finished with status `0x0`. On the previous stick that body was `0x80000203`. RLC, PFP, CE and ME were also `0x0`. `RLC_CNTL` was already `0` before the PSP load. After the restart `RLC_GPM_GENERAL_6` still read `0x59`. Scratch stayed `0xcafedead`. `CP_RB0_RPTR` went from `0` to `0x98`. `CP_STAT` is `0x80008200`. The previous stall was `0x80808200`, so bit 23, `RCIU_BUSY`, is clear. `GRBM_STATUS` is still `0xa0003028` and `GRBM_STATUS2` is still `0x50000008`. The later rings did not start, because the read pointer stayed `0x98`. The registers were restored.

### The SMU mailbox is MP1 base 0x16000 plus C2PMSG_90

`MP1_BASE.instance[0].segment[0]` in `vega10_ip_offset.h` is `0x00016000`. `mmMP1_SMN_C2PMSG_90` is already `0x029a`, so the dword is `0x1629a` and the byte offset is `0x58a68`. The previous code added `0x029a` to `0x00016200` and read dword `0x1649a`. That read was 0, so mode 2 was not sent and the RLC lists never ran. The 21:27 stick did that. The accelerant now logs `SMU mailbox byte`.

The stick written at 22:03 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. `SMU mailbox byte` is `0x58a68`. Mode 2 answered `1` both before and after the message. The PSP accepted `rlc-cntl` type 22, `rlc-gpm` type 20, `rlc-srm` type 21 and `RLC_G` type 8, status `0x0`, fences `0x1` through `0x4`. PFP, CE and ME were also `0x0`. The MEC body was again `0x80000203`. `RLC_CNTL` stayed `0x1`. The clear-state buffer was programmed with `srm 0x3`. Scratch stayed `0xcafedead`. `CP_RB0_RPTR` went from `0x0` to `0x98`. The stall line is `grbm a0003028 grbm2 50000008 cp 80808200 cpc 0 int 0 vm 0`. The later writedata and full rings did not start, because the read pointer stayed `0x98`. The registers were restored.

`jam -q @r5-anyboot` for AMD64 finished at 21:59 Europe/Amsterdam on 4 Nov 2026 with exit 0 (8401 targets). The linked accelerant contains `SMU mailbox byte`, `SMU mailbox initial 0`, and `rlc-cntl`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `12032b0cecd85982f957d46c0da92ae2621b4b0cc58f519be82ef8dc70fa3ba8`. The system package inside it is the build package, 41067049 bytes, at offset 1684320256. It was written raw to the General UDisk at 22:03 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### The first SMU message is sent when the mailbox is still 0

`smu_cmn_send_smc_msg_with_param` polls `C2PMSG_90` only after the SMU has left `SMU_FW_INIT`. The comment there is "Ignore initial smu response register value". Power-on leaves that register at 0. A later 0 means the previous command is still running. The 21:27 stick hit the power-on case: `mode2_before` was 0, the message was not written, and the ring was not programmed. The first mode-2 message is now sent when the register is still 0. A later call still waits. The ring is programmed only when the answer is `1`. This has not been booted.

### The 21:27 stick reached the desktop, and the ring was not started

The stick written at 21:27 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. `radeon-gfx.txt` says `device 15e7`, `psp no`, `rlc no`, `scratch 00000000`, `packet no`, `mode2 no`, `mode2_before 00000000`, `mode2_after ffffffff`. The syslog line is `SMU mailbox stayed 0, mode 2 not sent`. The response register was still 0 after 100 ms, so the reset message was not written and the command processor was left alone. Scratch was not tested.

The same boot does not change the agreed bookkeeping. `sRlcRestoreLists` is cleared at the start of every ring start. The poll slot is flushed after the write pointer is stored. A later ring try that stores `0xdeadbeef` is the result that decides whether the ring stays. CSIB and SRM are written back while RLC F32 is stopped, and the enable bit is restored after that. The register snapshot is taken before the mode-2 message. The framebuffer map size is a 64-bit byte count, so a 4 GiB BAR does not wrap to 0. `gfxinfo` prints the record, up to 16 KiB. This correction has not been built.

### RLC 2.1 save/restore lists go to the PSP before RLC_G

`green_sardine_rlc.bin` and `renoir_rlc.bin` are the same 39928-byte header 2.1. The ucode is 16896 bytes at offset 256. `rlc_firmware_header_v2_1` then holds three lists: CNTL 592 bytes at 26832, GPM 2560 bytes at 27424, SRM 9944 bytes at 29984. Linux `amdgpu_gfx_rlc_init_microcode_v2_1` registers those as PSP types 22, 20 and 21. The ucode id order places them before `RLC_G` (type 8). This driver sent only type 8 and then set `RLC_SRM_CNTL` `SRM_ENABLE`. `gfx_v9_0_init_pg` sets that bit for every RLC 2.1, and on GC 9.3 it does not write the lists through MMIO. The PSP load is how Renoir gets them.

The three lists are now staged from those header offsets and sent before type 8. A non-zero status on a list stops the ring. `SRM_ENABLE` is set only after the three lists were accepted. `RLC_PG_CNTL` bit 15, `CP_PG_DISABLE`, is set with the other power-gating enables cleared. `RLC_JUMP_TABLE_RESTORE` stays unset: Linux writes it only when GFXOFF power-gating flags are on, and this path does not send GFXOFF.

`jam -q @r5-anyboot` for AMD64 finished at 21:22 Europe/Amsterdam on 4 Nov 2026 with exit 0 (8401 targets). The linked accelerant contains `rlc-cntl`, `rlc-gpm` and `rlc-srm`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `75eb2cd83576234c7b73013f23f7280a8f40debec372e1b27391aa50593e7cfd`. The system package inside it is the build package, 41066214 bytes, at offset 1684320256. It was written raw to the General UDisk at 21:27 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. The boot of that stick is the section above.

### Renoir gets the Linux mode-2 reset before the ring

`soc15_need_reset_on_init` in Linux 6.12 is true for `CHIP_RENOIR` and false for Raven and Picasso. `soc15_asic_reset` returns before a reset on those Raven chips. PCI `15e7`, `1636`, `1638` and `164c` are `CHIP_RENOIR`. MP1 12.0.1 selects mode 2. `smu_v12_0_mode2_reset` is `PPSMC_MSG_GfxDeviceDriverReset` (`0x1E`) with argument `2` on the MP1 mailbox: message `C2PMSG_66` at dword index `0x16000+0x282`, argument `C2PMSG_82` at `0x16000+0x292`, response `C2PMSG_90` at `0x16000+0x29a`. `PPSMC_Result_OK` is `1`. The same function is the decision for this series. Raven and Picasso do not take the message. Lucienne `164c` is in the set and does not get the message, because its firmware stays unloaded and DCN is not programmed again afterwards.

The ring start sends it before any command-processor or aperture write. The mailbox must already hold a non-zero response. That wait is 100 ms. The reset wait is 2 seconds, `usec_timeout * 20` at the Linux default. A timeout does not send the message again. A response other than `1` does not program the ring. `radeon-gfx.txt` records `mode2`, `mode2_before` and `mode2_after`. This is not a mode-1 reset and it is not `GRBM_SOFT_RESET`. The firmware scanout is not rewritten. Whether the panel stays up, and whether scratch then becomes `0xdeadbeef`, has not been booted.

The stall line from the previous stick was misread. `GRBM_STATUS2` `0x50000008` is the ME0 pipe 1 fifo at 8, `CPF_BUSY` and `CPG_BUSY`. `RLC_BUSY` is bit 24 (`0x01000000`). `ME1PIPE2_RQ_PENDING` is bit 8 (`0x100`). Both were clear. The pending RSMU request is the graphics register write. The refused MEC body is not that client.

### VMID 0 shader memory is set before the ring

The ring of `SET_UCONFIG` plus NOPs stopped at read pointer `0x98` with scratch still `cafedead`, and the read pointer could not be cleared afterwards. That is the same stop as the clear-state stream, so the dword in that stream is not the cause. The micro-engine did not retire the first packet. `gfx_v9_0_constants_init` writes VMID 0 shader memory before any PM4, and this path did not. `GRBM_GFX_CNTL` is now forced to 0, which is ME 0, pipe 0, queue 0 and VMID 0. `SH_MEM_CONFIG` is set to `0x1018`: alignment unaligned is 3 on GFX9, shifted by 3, and `RETRY_DISABLE` is set because GC 9.3 noretry is 1. `SH_MEM_BASES` is 0. Both are restored if scratch stays `cafedead`.

After the wait, and before a later ring is attempted, the log records `GRBM_STATUS`, `GRBM_STATUS2`, `CP_STAT`, `CP_CPC_STATUS`, `CP_INT_STATUS`, `VM_L2_PROTECTION_FAULT_STATUS` and its address, `RLC_SAFE_MODE`, `GRBM_GFX_CNTL` and `SH_MEM_CONFIG`. In `CP_STAT`, bit 14 is the VM walker, bit 15 the PFP and bit 17 the ME. In `CP_INT_STATUS`, bit 24 is an opcode error and bit 23 a privileged register. A non-zero VM fault status is a translation fault. `GCEA_PROBE_MAP` from the Renoir golden list is still not programmed. Its offset is not in the GC 9.0 header. `jam -q @r5-anyboot` for AMD64 finished at 19:20 Europe/Amsterdam on 4 Nov 2026 with exit 0. The linked accelerant contains `GFX9 stall`. The image is `r5-os-anyboot.iso`, 2156724224 bytes, sha256 `67b8ecbf5bc5481ad894ba98108edfb630f9261a8d203030635fea880821b4df`, the same file as the build. The package inside it contains `GFX9 stall`. It was written raw to the General UDisk at 20:22 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop. There is no panic. Tracker started. `GRBM_GFX_CNTL` was already `0x0`. `SH_MEM_CONFIG` read back `0x1018`. Scratch stayed `cafedead` and the read pointer stopped at `0x98`. The stall line is `grbm a0003028 grbm2 50000008 cp 80808200 cpc 0 int 0 vm 0`. `CP_STAT` is `CP_BUSY`, `RCIU_BUSY`, `PFP_BUSY` and `ROQ_RING_BUSY`. The ME bit is clear. `CP_INT_STATUS` is `0`, so there is no opcode error and no privileged-register interrupt. The VM fault status and address are `0`. `RLC_SAFE_MODE` is `0`. `GRBM_STATUS` is `GUI_ACTIVE`, `CP_BUSY`, clean color and depth, command-fifo level 8, and `RSMU_RQ_PENDING`. `GRBM_STATUS2` is `CPG_BUSY`, `RLC_BUSY` and `ME1PIPE2_RQ_PENDING`. The shader blocks are idle. The PFP is waiting on a register write that the RSMU has not completed. MEC body type 4 is still status `0x80000203`. The registers were restored.

### Three rings in one boot

A ring of three or eight dwords reaches its write pointer while `SCRATCH_REG0` stays `0xcafedead`. The read pointer on those rings is the fetcher. One fetch block is 128 dwords, so a short ring cannot show whether the micro-engine retired the packet. This image runs three rings in one boot. Each ring has its own buffer. The calls stay inside `REMOVE-GFX9-SCRATCH-TEST`.

The first ring is `SET_UCONFIG` of `SCRATCH_REG0` to `0xDEADBEEF`, then type-2 NOPs. The doorbell publishes write pointer 256. The second is `PACKET3` `WRITE_DATA` (opcode `0x37`, count 3) with engine 0, destination a register, `WR_CONFIRM`, register `0xC040`, and the same value, then NOPs, write pointer 256. The third is the 914-dword clear-state stream. Between rings the command processor is halted, the write pointer is cleared, and `CP_RB0_RPTR` is forced to 0 through `RB_RPTR_WR_ENA`. A doorbell of 0 is written only when that readback is 0. If the reset readback is not 0, that ring is logged and the next ring is still attempted. `radeon-gfx.txt` gains one `try` line per ring: name, write pointer, the reset read pointer, the read pointer just after the doorbell, the read pointer after the wait, scratch, and `CP_ME_CNTL`. The first line is `uconfig` and its reset field is 0 because that ring is the one programmed at start. The syslog line is `GFX9 ring tests`.

Linux runs `gfx_v9_0_ring_test_ring` only after `gfx_v9_0_cp_gfx_start` has finished the clear-state. That clear-state is the stream that stops here. This boot does not copy the rest of `gfx_v9_0_hw_init`. `SH_MEM`, the tiling table, and the RLC CP jump table are still not programmed. The Renoir golden `GB_ADDR_CONFIG` value `0x24000042` is already written.

`jam -q @r5-anyboot` for AMD64 finished at 18:18 Europe/Amsterdam on 4 Nov 2026 with exit 0. The linked accelerant contains `GFX9 ring tests`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. The boot that followed the 18:23 write still logged `GFX9 preamble scratch test`, write pointer 8, and packet `0xc0004a00`. That is the previous accelerant. The ISO that is on disk was checked after that: `haiku-r1~beta6_r5_2026.1_dev-1-x86_64.hpkg` inside it is 41071194 bytes, sha256 `42c442f21ff9000878740a564b22a78e45ac68114ff0906dc4ca727e6923fa91`, the same file as the build package, and the accelerant extracted from that package contains `GFX9 ring tests`. That ISO was written again to the General UDisk at 18:46 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop. There is no panic. Tracker started. The log line is `GFX9 ring tests`. The first packet dword is `0xc0017900`, `SET_UCONFIG`. The `uconfig` line is write pointer 256, read pointer `0x80` immediately after the doorbell and `0x98` after the wait, scratch `cafedead`, `CP_ME_CNTL` `0x0`. Forcing the read pointer back to 0 left it at `0x98`, so `writedata` and `full` were not submitted. After that halt `CP_ME_CNTL` was `0x15000000`. The registers were restored. The stop at dword 152 is the same on a ring of `SET_UCONFIG` plus NOPs as on the clear-state stream. The micro-engine did not retire the first packet, and the command processor then would not take a new read pointer.

### The scratch packet follows the preamble

The three-dword scratch packet was fetched and `SCRATCH_REG0` stayed `0xcafedead`. Linux submits that packet from `gfx_v9_0_ring_test_ring` only after `gfx_v9_0_cp_gfx_start` has sent the preamble and context control. This ring is those five dwords and then the same three-dword `SET_UCONFIG`. The 212 context registers are not in the buffer. One doorbell publishes write pointer 8 and is not written again. The calls stay inside `REMOVE-GFX9-SCRATCH-TEST`.

`jam -q @r5-anyboot` for AMD64 finished at 17:55 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 17:53. The linked accelerant contains `GFX9 preamble scratch test`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 17:59 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop. There is no panic. Tracker started. The log line is `GFX9 preamble scratch test`. The first packet dword is `0xc0004a00`, the preamble. The doorbell control was `0x40000458` and the poll slot read back `0x8`. Immediately after the doorbell `CP_RB0_RPTR` was `0x8`, and it was still `0x8` after the wait. `CP_ME_CNTL` was `0x0` before the doorbell. Scratch stayed `0xcafedead`. The writeback stayed `0x0`. The aperture went from `0x0` to `0x1` and the four doorbell ranges still read `0x0`. The registers were restored. All eight dwords were fetched. The preamble and context control did not make `SET_UCONFIG` change `SCRATCH_REG0`.

### The ring carries only the scratch packet

The previous probes wrote a doorbell of 0 while the read pointer was already 3, and the 1024-dword ring wrapped. Those probes are gone. This boot submits the three dwords from `gfx_v9_0_ring_test_ring`: `SET_UCONFIG` of `SCRATCH_REG0` to `0xDEADBEEF`. The 914-dword clear-state stream is not written into the ring buffer. One doorbell publishes write pointer 3 and is not written again. The temporary calls are marked `REMOVE-GFX9-SCRATCH-TEST` and go away when this test has answered. `radeon_gfx9_fill_start` stays in the file for that removal.

The first jam failed because `radeon_gfx9_fill_start` was unused under `-Werror`. A count-only call keeps it compiled and does not store those dwords. `jam -q @r5-anyboot` for AMD64 then finished at 17:33 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 17:31. The linked accelerant contains `GFX9 scratch test only`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 17:37 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop. There is no panic. Tracker started. The log line is `GFX9 scratch test only`. The first packet dword is `0xc0017900`, which is `SET_UCONFIG` with count 1. The doorbell control was `0x40000458` and the poll slot read back `0x3`. Immediately after the doorbell `CP_RB0_RPTR` was `0x3`, and it was still `0x3` after the wait. `CP_ME_CNTL` was `0x0` before the doorbell. Scratch stayed `0xcafedead`. The writeback stayed `0x0`. The aperture went from `0x0` to `0x1` and the four doorbell ranges still read `0x0`. The registers were restored. The three dwords were fetched and `SCRATCH_REG0` did not change. Linux runs this same packet in `gfx_v9_0_ring_test_ring` only after `gfx_v9_0_cp_gfx_start` has already submitted the clear-state stream.

### Short rings measure the stalled dword

The 914-dword clear-state stream stops inside the first `SET_CONTEXT`. This image does not guess which dword that is. Before the registers are restored it submits separate rings. Each one halts the command processor, forces `CP_RB0_RPTR` to 0, writes a doorbell of 0, and then rings the real write pointer.

The first ring is only the scratch packet. The second is the preamble and context control, then that scratch packet. The third adds one `SET_CONTEXT` value, `DB_RENDER_CONTROL`. When that scratch read is `0xDEADBEEF` and the read pointer has passed the packet, the same preamble is repeated with more values from the first extent, bisecting between 1 and 212. The last ring is the original 914-dword stream. `radeon-gfx.txt` gains one `probe` line per ring: name, register count, write pointer, the MMIO read pointer just after the doorbell, the read pointer after the wait, scratch, and both writeback samples. The syslog lines start with `GFX9 probe`.

`jam -q @r5-anyboot` for AMD64 finished at 17:02 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 17:00. The linked accelerant contains `GFX9 probe`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 17:07 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick reached the desktop. There is no panic. The scanout stayed up and Tracker started. The aperture went from `0x0` to `0x1` and the four doorbell ranges still read `0x0`. The scratch probe published write pointer 3. Both read-pointer samples are `0x3`. Scratch stayed `0xcafedead`. The preamble probe published write pointer 8 and the read pointer is `0x98`. The one-register probe published 11 and the read pointer is still `0x98`. The 914-dword probe is also `0x98`, and scratch is still `0xcafedead`. A read pointer past its own write pointer is not the progress of that short ring. Between probes the code writes a doorbell of 0 while the read pointer is already 3, and the ring is 1024 dwords, so that write pointer wraps. After the preamble sample the forced read-pointer clear does not move `CP_RB0_RPTR` again. The short rings were not isolated, and the stalled context register is still not identified. The registers were restored.

### The doorbell fetch stops at the same dword

The stick written at 16:22 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. Tracker started. `RCC_DOORBELL_APER_EN` read `0x0` and then `0x1`. `BIF_SDMA0_DOORBELL_RANGE`, `BIF_SDMA1_DOORBELL_RANGE`, `BIF_IH_DOORBELL_RANGE` and `BIF_MMSCH0_DOORBELL_RANGE` all read `0x0`, so none of those ranges covered the GFX doorbell. The doorbell control was `0x40000458` and the poll slot read back `0x392`. Immediately after the doorbell the MMIO read pointer was `0x80`. After 100 ms it was `0x98`. The writeback at the fence plus 256 stayed `0x0` both times. Scratch stayed `0xcafedead`. The registers were restored.

The 15:56 stick, with the aperture clear, left the read pointer at `0x0`. The 15:19 stick, writing `CP_RB0_WPTR` with the doorbell disabled, also stopped at `0x98`. The aperture lets the doorbell start the fetch. The command processor still stops 152 dwords in, inside the first `SET_CONTEXT`. The scratch packet at dword 911 is not reached.

### The NBIO doorbell aperture is enabled before the ring

Linux 6.12 `soc15_common_hw_init` enables the doorbell aperture before the CP ring test. GC 9.3.0, which is Renoir, Barcelo and Cezanne, uses `soc15_asic_funcs`. An APU binds `nbio_v7_0`. `nbio_v7_0_enable_doorbell_aperture` sets `RCC_DOORBELL_APER_EN` bit 0. In `vega10_ip_offset.h` NBIO segment 2 is `0xD20`, and `mmRCC_DOORBELL_APER_EN` is `0xC0` in that segment, so the byte offset is `0x3780`. `nbio_v7_0_init_registers` is empty. `nbio_v7_0_enable_doorbell_selfring_aperture` is empty. The same init then programs the SDMA doorbell ranges and says a write inside the SDMA, IH or multimedia range is not routed to the CP. Those ranges are not written here. They are read and logged: `BIF_SDMA0_DOORBELL_RANGE` at byte `0x3BC0`, SDMA1 at `0x3BC4`, IH at `0x3BC8`, and `BIF_MMSCH0_DOORBELL_RANGE` at `0x3BCC`. A read of `0xffffffff` means the register did not decode, and the aperture bit is left alone. After the doorbell store the log records the MMIO read pointer and the writeback at once, and again after the 100 ms wait. A missed scratch test restores the aperture register.

The stick written at 15:56 Europe/Amsterdam on 4 Nov 2026 had the doorbell control at `0x40000458` and the poll slot at `0x392`, and both pointers stayed `0x0`. This image has not been booted.

`jam -q @r5-anyboot` for AMD64 finished at 16:18 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 16:16. The linked accelerant contains `NBIO aperture`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 16:22 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

### The doorbell was programmed and the ring did not fetch

The stick written at 15:56 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. Tracker started. PCI BAR 2 is `0xfcf0000000`, `0x200000` bytes, and the accelerant cloned it. `CP_RB_DOORBELL_CONTROL` read back `0x40000458`: enable set, offset `0x458`. The poll slot read back `0x392`. `CP_ME_CNTL` was `0x0`. Both the writeback and `CP_RB0_RPTR` stayed `0x0`. Scratch stayed `0xcafedead`. The registers were restored. `packet` is `no`.

The 15:19 stick, with the doorbell enable clear, fetched 152 dwords after `CP_RB0_WPTR`. This stick did not write that register at the commit, matching `gfx_v9_0_ring_set_wptr_gfx`. The command processor did not move. The doorbell write did not start a fetch. `nbio_v7_0_enable_doorbell_aperture` sets `RCC_DOORBELL_APER_EN` before any doorbell store. This driver does not. PSP, the Green Sardine loads, the MEC body status `0x80000203`, the quiet serdes, and the clear-state buffer are unchanged.

### The GFX ring publishes its write pointer through the doorbell

The stick written at 15:19 Europe/Amsterdam on 4 Nov 2026 reached the desktop and stopped at the same dword with both command-processor images. `CP_RB0_RPTR` went from `0x0` to `0x98`. Scratch stayed `0xcafedead`. Linux `gfx_v9_0` sets `use_doorbell` on every GFX9 graphics ring, including Renoir. `gfx_v9_0_ring_set_wptr_gfx` stores the 64-bit count in the poll slot and then calls `WDOORBELL64`. It does not write `CP_RB0_WPTR` when the doorbell is enabled. `gfx_v9_0_ring_get_rptr_gfx` reads the writeback, not `mmCP_RB0_RPTR`. Renoir uses `vega10_doorbell_index_init`. `AMDGPU_DOORBELL64_GFX_RING0` is qword `0x8b`. The dword index stored on the ring is `0x116`. The byte offset in PCI BAR 2 is `0x458`. `CP_RB_DOORBELL_RANGE_LOWER` uses that same index. The previous image cleared the enable bit, left the poll slot at 0, and judged progress only from the MMIO read pointer.

The kernel driver now maps PCI BAR 2 when the part is not DCE, MMIO is BAR 5, and the BAR is between `0x460` bytes and 16 MiB. The accelerant clones that area. The start writes the 64-bit count into the poll slot, issues an `sfence`, and rings doorbell `0x458`. The enable bit is set only when that mapping exists. The range lower register is the GFX index either way. A missing BAR still writes the poll slot and falls back to `CP_RB0_WPTR`. The log records the doorbell control, the poll read-back, the writeback at the fence plus 256, and the MMIO read pointer. `SETUP_TMR` stays skipped. `15e7` and `1638` still load `green_sardine`. The scanout is untouched.

`jam -q @r5-anyboot` for AMD64 finished at 15:52 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 15:49 and `radeon_hd.o` at 15:48. The linked accelerant contains `GFX9 doorbell`. The kernel driver contains `doorbell BAR2`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 15:56 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### Green Sardine still stops the ring at dword 152

The stick written at 15:19 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. Tracker started. PSP accepted `green_sardine_rlc.bin` (`0x3c`, 16896 bytes), `green_sardine_pfp.bin` (`0xc5`, 85504 bytes), `green_sardine_ce.bin` (`0x50`, 36352 bytes), and `green_sardine_me.bin` (`0xa7`, 69120 bytes), status `0x0`, fences `0x1` through `0x4`. The MEC body was again `0x80000203` and the jump table was again status `0x0`. The serdes was quiet. `CP_RB0_RPTR` was `0x0` before the write pointer and `0x98` after 100 ms. Scratch stayed `0xcafedead`. The read pointer stopped at the same dword as with the Renoir PFP, ME, and CE. Those files were not the cause. The registers were restored.

### Barcelo loads the Green Sardine command processor

The stick written at 14:53 Europe/Amsterdam on 4 Nov 2026 fetched 152 dwords and stopped inside the first `SET_CONTEXT`. Scratch stayed `0xcafedead`. The files were `renoir_pfp.bin` version `0xc3` (21376 bytes), `renoir_me.bin` version `0xa7` (17280 bytes), and `renoir_ce.bin` version `0x50` (9088 bytes). `CP_RB0_RPTR` moved from `0x0` to `0x98` with the doorbell enable clear, so the write-pointer register is enough to start the fetch. This image does not switch the ring to the doorbell.

Linux `amdgpu_device_init_apu_flags` marks `1636` and `164c` as `AMD_APU_IS_RENOIR` and `15e7` and `1638` as `AMD_APU_IS_GREEN_SARDINE`. Barcelo now loads `green_sardine_pfp.bin` (`0xc5`, 85504 bytes), `green_sardine_me.bin` (69120 bytes), and `green_sardine_ce.bin` (36352 bytes). RLC and MEC are the same bytes in both sets. `1636` is named Renoir. Lucienne `164c` still does not start the command processor. `SETUP_TMR` stays skipped, and a finished MEC refusal still does not stop the GFX ring.

`jam -q @r5-anyboot` for AMD64 finished at 15:16 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 15:13. The linked accelerant contains `green_sardine`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 15:19 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### The GFX ring fetched 152 dwords and then stopped

The stick written at 14:53 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. Tracker started. `SETUP_TMR` was skipped. PSP accepted RLC, PFP, CE, and ME with status `0x0` and fences `0x1` through `0x4`. The loaded files were still `renoir_rlc.bin` (`0x3c`), `renoir_pfp.bin` (`0xc3`, 21376 bytes), `renoir_ce.bin` (`0x50`, 9088 bytes), and `renoir_me.bin` (`0xa7`, 17280 bytes). The MEC body, type 4, finished with fence `0x5` and status `0x80000203`, and the start continued. The MEC jump table, type 5, finished with fence `0x6` and status `0x0`. The RLC serdes read CU `0x0` and non-CU `0x0` on the first poll. The clear-state buffer was programmed at GPU `0x810845000`, 904 dwords. `RLC_CNTL` stayed `0x1`. `RLC_GPM_GENERAL_6` read `0x59`.

`CP_RB0_RPTR` was `0x0` before the write pointer moved, including after the force to 0. The write pointer was 914. After 100 ms the read pointer was `0x98` and scratch was still `0xcafedead`. The command processor fetched 152 dwords and stopped inside the first `SET_CONTEXT` packet. The scratch packet is dword 911. The registers were restored. `packet` is `no`. The doorbell enable stayed clear, so this fetch used `CP_RB0_WPTR`.

### The GFX ring no longer waits on SETUP_TMR

The stick written at 14:31 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. The aperture low page was again `0x3d0000` against a framebuffer page of `0x20400`. The high page `0x3d0800` already covers `0x20800`. The GPCOM ring came ready as `0x80020000`. The original `SETUP_TMR` at GPU `0x81fc00000`, 4 MiB, finished with fence `0x1` and status `0xffff0006`. The retry with `virt_phy_addr` and CPU physical address `0xfcefc00000` finished with fence `0x2` and the same status. That is `TEE_ERROR_BAD_PARAMETERS` for both forms. No IP firmware was sent. The ring was not submitted. Scratch was not tested. The last ring submit is still the 10:57 stick.

The flag and the choice between the MC address and the BAR physical address are not the cause. Linux can place that 4 MiB region in stolen memory above the visible BAR. This pool cannot, and another `SETUP_TMR` would only stop the start again. The command is no longer sent. The top 4 MiB of the BAR is left in the pool. RLC, PFP, CE, and ME stay required. The MEC body, type 4, and its jump table, type 5, are still sent. A finished non-zero MEC status is logged and the GFX ring still starts. A PSP fence timeout still restores the registers and does not program the ring. After F32 is halted, the start waits up to 100 ms for `RLC_SERDES_CU_MASTER_BUSY` to read 0 and for the non-CU busy bits of SE, GC, TC0, and TC1 to clear, then programs the clear-state buffer. A serdes that stays busy is logged and does not abort. The current GRBM index is not rewritten.

`jam -q @r5-anyboot` for AMD64 finished at 14:50 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 14:47. The linked accelerant contains `PSP SETUP_TMR skipped`, `MEC left unloaded`, and `RLC serdes`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 14:53 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### The Renoir TMR command was a bad parameter

The stick written at 14:09 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. `SETUP_TMR` finished with fence `0x1` and status `0xffff0006`. That is `TEE_ERROR_BAD_PARAMETERS`. The command had set `virt_phy_addr` and had passed the MC address as the system address. The region was `0x810c00000`, 4 MiB. No IP firmware was sent after that. The ring was not submitted.

The original `SETUP_TMR` is the GPU address and the size. The 4 MiB region is now the top of the visible BAR, naturally aligned, and the visible pool stops before it. If that command is refused, one retry sets `virt_phy_addr` and uses the CPU physical address of the same page, the framebuffer BAR plus the offset. A timeout is not retried. `CP_RB_DOORBELL_RANGE_LOWER` and `CP_RB_DOORBELL_RANGE_UPPER` are written the way `gfx_v9_0_cp_gfx_resume` does, and restored when the ring test fails. The MEC split is unchanged.

`jam -q @r5-anyboot` for AMD64 finished at 14:27 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 14:25. The linked accelerant contains `PSP TMR legacy`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 14:31 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### Renoir reserves a PSP trusted memory region before MEC

The stick written at 13:48 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. The split was loaded: `renoir_mec.bin` body 267072 bytes, jump table 896 bytes. PSP accepted RLC, PFP, CE, and ME with status `0x0` and fences `0x1` through `0x4`. The MEC body, type 4, finished with fence `0x5` and status `0x80000203` again. The jump table was not the refusal. The ring was not submitted.

That status is the same `LOAD_IP_FW` failure Linux logs when `SETUP_TMR` has not reserved a region. PSP v12 for Renoir (`MP0` 11.0.3 and 12.0.1) sets `boot_time_tmr` and `autoload_supported` to false, so `psp_hw_start` calls `psp_tmr_load` before any IP firmware. The accelerant now does that. The region is `PSP_TMR_SIZE`, 4 MiB, naturally aligned, in the visible pool past the scanout. `virt_phy_addr` is set. `amdgpu_gmc_vram_mc2pa` is the identity on this APU, so the system address is the same MC address. A non-zero TMR status restores the registers and does not program the ring. The MEC split is unchanged.

`jam -q @r5-anyboot` for AMD64 finished at 14:05 Europe/Amsterdam on 4 Nov 2026 with exit 0. `gpu.o` was rebuilt at 14:03. The linked accelerant contains `PSP TMR`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 14:09 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### Renoir MEC is a body and a jump table

The 13:23 stick reached the desktop. PSP accepted RLC, PFP, CE, and ME, and refused the MEC command, type 4, with status `0x80000203`. `renoir_mec.bin` is header 1.0. Its ucode is 267968 bytes. `jt_offset` is 66768 dwords and `jt_size` is 224 dwords, a suffix of 896 bytes. Linux `amdgpu_ucode_init_single_fw` on a PSP load sends `CP_MEC` as `ucode_size_bytes` minus that table, then `CP_MEC_ME1` as the table at `jt_offset`. That is 267072 bytes as type 4 and 896 bytes as type 5. PFP, ME, and CE also store jump-table fields. Those tables are not suffixes, and those files stay one image. `gfx_v9_0_load_mec2_fw_bin_support` is false for GC 9.3.0, so Renoir, Barcelo, and Cezanne do not send `CP_MEC_ME2`. A MEC table that is not that suffix is refused. A non-zero PSP status still restores the registers and does not program the ring.

`jam -q @r5-anyboot` for AMD64 finished at 13:45 Europe/Amsterdam on 4 Nov 2026 with exit 0 (8401 targets). `gpu.o` was rebuilt at 13:42. The linked accelerant contains `PSP MEC2 not loaded on GC 9.3` and `body %u jt %u`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 13:48 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### PSP refused the Renoir MEC image

The stick written at 13:23 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. The aperture low page was again `0x3d0000` against a framebuffer page of `0x20400`. The reader loaded `renoir_mec.bin`: header 1.0, version `0x1e3`, 267968 ucode bytes. PSP accepted RLC, PFP, CE, and ME with status `0x0` and fences `0x1` through `0x4`. The MEC command, type 4, finished with fence `0x5` and status `0x80000203`. There is no `renoir_mec2.bin`; the fallback open of `renoir_mec.bin` is expected. The start restored the registers and did not submit the ring. Scratch was not tested.

The MEC header carries a jump table at dword `0x104d0`, 224 dwords, 896 bytes at the end of that ucode. Linux `amdgpu_ucode_init_single_fw` sends the PSP the MEC body without that table as `GFX_FW_TYPE_CP_MEC`, then the table itself as `GFX_FW_TYPE_CP_MEC_ME1` and, for the second engine, `GFX_FW_TYPE_CP_MEC_ME2`. This driver sent the body and the table as one type-4 command. ME, PFP, CE, and RLC have no jump table and were accepted.

### The GFX9 firmware reader accepts the MEC blob

`renoir_mec.bin` is 268224 bytes. The reader allocated 262144 bytes and, once that buffer was full, reported the file missing. The ring was never submitted. The reader now takes the file size from `fstat` and accepts a file up to 1 MiB. A missing file, a bad size, and a short read are logged separately.

`jam -q @r5-anyboot` for AMD64 finished at 13:19 Europe/Amsterdam on 4 Nov 2026 with exit 0. The linked accelerant contains `GFX9 firmware %s refused, size`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 13:23 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### Renoir aperture boot stopped before the ring

The stick written at 13:02 Europe/Amsterdam on 4 Nov 2026 reached the desktop on the Ryzen 5 5625U. There is no panic. The scanout stayed 1920x1080. `MC_VM_FB_OFFSET` was `0x810` and the ring GPU address was `0x8107e9000`. The firmware system aperture was low page `0x3d0000` and high page `0x3d0800`. The framebuffer page is `0x20400`, so that low page sits above the visible BAR. The high page `0x3d0800` already covers the needed `0x20800`, so only the low page is moved. PSP then accepted `renoir_rlc.bin`, `renoir_pfp.bin`, `renoir_ce.bin`, and `renoir_me.bin`. `renoir_mec.bin` is on the image at `/system/non-packaged/data/firmware/amdgpu` and is 268224 bytes. The reader stops at 262144 bytes and reports the file missing. The start restored the registers and did not submit the ring. Scratch was not tested. `packet` is `no`.

### Renoir uses the GFX9 framebuffer aperture

The page table at virtual address 0 was the Linux path for an APU whose memory hub is `connected_to_cpu` (XGMI 6.1.0). Renoir, Barcelo and Cezanne are not that part. `gfxhub_v1_0_init_system_aperture_regs` keeps the framebuffer aperture and, for `AMD_APU_IS_RENOIR` and `AMD_APU_IS_GREEN_SARDINE`, sets the system-aperture high page to one past the end of VRAM. A VRAM address above that register faults and hangs. The accelerant now only widens `MC_VM_FB_LOCATION` and `MC_VM_SYSTEM_APERTURE` so the visible BAR is inside them. The CP ring base stays `(MC_VM_FB_OFFSET << 24) + offset`. `VM_L2_CNTL4` does not force physical page-table requests.

`RLC_CSIB_ADDR` and `RLC_CSIB_LENGTH` now point at the clear-state buffer from `gfx_v9_0_get_csb_buffer` (the preamble through `CLEAR_STATE`, 904 dwords for this table). F32 is stopped before that write, including on the direct loader. That loader then writes `renoir_rlc.bin` or `green_sardine_rlc.bin` at `RLCG_UCODE_LOADING_START_ADDRESS` (`0x2000`) and only then sets `RLC_ENABLE_F32`. The CE partition base, `VGT_INDEX_TYPE` and the scratch packet stay on the ring. The save/restore machine is enabled. `GRBM_CNTL` read timeout is `0xff`. The MGCG override bits are set and the RLC, CP and GFX power-gating enables are cleared, which is the Linux path for gating off. `RLC_CGCG_CGLS_CTRL_3D` clears only `CGCG_EN` and `CGLS_EN`. There is no SMU `DisableGfxOff` message. `GCEA_PROBE_MAP` from the Renoir golden list is not a `gc_9_0` register here and is not written. The other GC 9.3 golden values are. A miss restores those registers with the ring.

`MC_VM_SYSTEM_APERTURE_DEFAULT_ADDR` is a zeroed framebuffer page. On Renoir `amdgpu_gmc_vram_mc2pa` leaves that MC address unchanged, which is the value Linux takes from `mem_scratch`. The fence page is not that redirect. `VM_L2_PROTECTION_FAULT_DEFAULT_ADDR` stays as the firmware left it: Linux fills it from a system DMA page, and this driver does not invent one. `CP_MEC_CNTL` keeps ME1 and ME2 halted. No compute ring is submitted.

Cezanne `1002:1636` and `1002:1638` load `green_sardine_*.bin`, including MEC and MEC2. Barcelo `1002:15e7` keeps the `renoir` blobs and now also loads `renoir_mec.bin` as MEC and, because Linux ships no separate Renoir MEC2 file, as MEC_ME2. The direct register loader no longer treats a read of `0xffffffff` as success. The device names for `1636` and `1638` are Cezanne.

`jam -q radeon_hd.accelerant` for AMD64 finished at 12:04 Europe/Amsterdam on 4 Nov 2026 with exit 0. `jam -q @r5-anyboot` finished at 12:55 Europe/Amsterdam on 4 Nov 2026 with exit 0 (8401 targets). The image is `r5-os-anyboot.iso`, 2156724224 bytes. The linked accelerant contains `GFX9 aperture`. The image contains `renoir_mec.bin` and `green_sardine_mec2.bin`. It was written raw to the General UDisk at 13:02 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. It has not been booted.

### Renoir maps the GFX ring in the APU system VM

The 11:03 boot submitted 914 dwords at physical `0x8107e9000` and left scratch at `0xcafedead`. `CP_RB0_RPTR` read `0x98`. Linux `gmc_v9_0` for an APU (`connected_to_cpu`, Renoir is GC 9.3) puts the GFXHUB system VM at virtual address 0. `amdgpu_gmc_init_pdb0` points that translation at `MC_VM_FB_OFFSET << 24`. The CP ring base is the virtual address. The PSP DMA keeps the physical address. This driver was giving the CP the physical address, which is outside that VM.

Before the ring is enabled, the accelerant now writes one GFXHUB page directory and one page table. Virtual page 0 of the directory covers the ring page and the fence page. The page-table base is the physical address of the directory, with the valid bit set, matching `amdgpu_gmc_pd_addr`. `VM_CONTEXT0_CNTL` enables context 0 at depth 1 and block size 0. `VM_L2_CNTL4` sets `VMC_TAP_PDE_REQUEST_PHYSICAL` and `VMC_TAP_PTE_REQUEST_PHYSICAL`. Engine 0 invalidates VMID 0. `CP_RB0_BASE` is the framebuffer offset shifted by 8. `CP_RB_RPTR_WR` is set to 0 while `RB_RPTR_WR_ENA` is set, so a leftover read pointer cannot skip the preamble. `CP_ME_CNTL` now changes only the CE, PFP, and ME halt bits. The pipe-reset and icache-invalidate bits stay as they were. A miss halts the command processor and restores the ring registers and the VM context. The scanout is not moved.

`gfxinfo` prints `rptr_before` as well as `rptr`. `jam -q @r5-anyboot` for AMD64 finished at 11:26 Europe/Amsterdam on 4 Nov 2026 with exit 0. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It has not been booted.

### Renoir submits the GFX9 clear-state preamble

The 10:23 boot left `RLC_CNTL` at `0x1` and scratch at `0xcafedead`. Linux `gfx_v9_0_cp_gfx_start` runs after the ring is programmed: preamble begin, context control `0x80000000`/`0x80000000`, each `SECT_CONTEXT` extent from `gfx9_cs_data` as `PACKET3_SET_CONTEXT_REG`, preamble end, `PACKET3_CLEAR_STATE`, `PACKET3_SET_BASE` for the CE partition (`3`, `0x8000`, `0x8000`), and `PACKET3_SET_UCONFIG_REG` of `VGT_INDEX_TYPE` with the index-type flag. The scratch packet from `gfx_v9_0_ring_test_ring` follows that stream. The table is the unmodified AMD MIT header from Linux v6.12. A walk that is not exactly 914 dwords, an extent outside `0xA000`–`0xA400`, or a ring that cannot hold the stream does not program `CP_RB0_*`. The ring is the next power of two from 4 KiB, and at most 64 KiB. `CP_RB0_CNTL` uses `order_base_2(bytes/8)` and block size two less. The write pointer is that dword count. An `sfence` runs before the write pointer moves. Scratch is still polled for 100 ms. A miss reads `CP_RB0_RPTR`, halts the command processor, and restores the ring registers, including the delay, VMID, and pointer addresses, plus `RLC_CNTL` and the clock-gating register when this boot changed them. `GRBM_SOFT_RESET` stays unreachable. MEC and golden registers are not written. The scanout is not moved.

`gfxinfo` also prints `dwords`, `rptr`, and `wptr` when the ring was programmed. `jam -q @r5-anyboot` for AMD64 finished at 10:53 Europe/Amsterdam on 4 Nov 2026 with exit 0. The image is `r5-os-anyboot.iso`, 2156724224 bytes. The accelerant contains the clear-state log lines, including `fence landed` and `ring restored` with `rptr`. It was written raw to the General UDisk at 10:57. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. That stick reached the desktop on the Ryzen 5 5625U. The PSP accepted all four files again. `RLC_CNTL` stayed `0x1`. Scratch stayed `0xcafedead`. `CP_RB0_RPTR` was `0x98` after 914 dwords were submitted, and the log says `ring restored`. `keep the boot scanout` is 1920x1080. There is no panic. The command processor did not finish the packet.

### Renoir starts the RLC after the PSP load

The 09:56 boot accepted RLC, PFP, CE, and ME through the PSP and left scratch at `0xcafedead`. `gfx_v9_0_rlc_resume` is the step Linux takes before `gfx_v9_0_cp_gfx_resume` when the firmware load type is PSP. For an APU it does not enable the GUI idle interrupt. This driver now writes `RLC_CGCG_CGLS_CTRL` to 0, clears `RLC_CNTL` bit 0, then sets that bit. `RLC_GPM_GENERAL_6` is logged. If the enable bit does not read back, or the scratch word is not `0xDEADBEEF` after 100 ms, `RLC_CNTL`, the clock-gating register, `CP_ME_CNTL`, and the ring registers are restored. The clear-state preamble from `gfx_v9_0_cp_gfx_start` is still not submitted. `GRBM_SOFT_RESET` stays unreachable.

The same boot writes `/boot/system/cache/radeon-gfx.txt`. `gfxinfo` prints that file and says whether the packet ran. `jam -q @r5-anyboot` for AMD64 finished at 10:19 Europe/Amsterdam on 4 Nov 2026 with exit 0. The image is `r5-os-anyboot.iso`, 2156724224 bytes. The accelerant contains the `RLC_CNTL` log line and the image contains `gfxinfo`. It was written raw to the General UDisk at 10:23. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. That stick booted on the Ryzen 5 5625U and reached the desktop. The PSP accepted all four files again, status `0x0`, fences `0x1` through `0x4`. `RLC_CNTL` was already `0x1` and stayed `0x1`. `RLC_GPM_GENERAL_6` read `0x59`. Scratch stayed `0xcafedead` and the log says `ring restored`. `keep the boot scanout` is 1920x1080. Tracker started. There is no panic. The command processor did not run the packet. The RLC was already enabled, so that start was not the missing step.

### Renoir GFX firmware goes through the PSP when the secure OS is up

The 09:19 stick wrote PFP, CE, and ME through the command-processor registers. Those address registers read `0xffffffff`, scratch stayed `0xcafedead`, and the ring was restored. Linux `amdgpu_ucode_get_load_type` uses the PSP for Renoir. PSP v12 is `psp_v12_0`. On an APU that already shows a picture, `MP0` `C2PMSG_81` is the secure-OS sign of life, and Linux does not load the bootloader again.

When that register is neither 0 nor `0xffffffff`, and `C2PMSG_35` is only logged, the accelerant creates the GPCOM ring: the ring GPU address goes to `C2PMSG_69` and `C2PMSG_70`, the size to `C2PMSG_71`, and `0x00020000` to `C2PMSG_64`. It does not reroute IH and it does not send mode-1 reset. Each firmware file is then `GFX_CMD_ID_LOAD_IP_FW` on that ring. The order is RLC type 8, PFP type 2, CE type 3, ME type 1. The bytes are the ucode payload from the common header, placed in the visible pool. The command buffer follows `psp_gfx_if.h`, with `buf_size` 1024 and version 1. The ring frame leaves `cmd_buf_size` at 0, as `psp_ring_cmd_submit` does. A fence in the pool must match before the next file. A timeout or a non-zero response status restores `CP_ME_CNTL` and does not program `CP_RB0_*`.

`renoir_rlc.bin` is the unmodified linux-firmware blob from 11 Oct 2025. Header 2.1, IP 9.3, ucode `0x3c`, 16896 bytes, sha256 `66f4397c2e9d19af245f9da290c8678eb1a51cc815fa7864a9383c2cd0db319d`. PFP, ME, and CE are unchanged. A sign of life that is missing still uses the direct register writes. `RLC_CNTL` is not written. `jam -q @r5-anyboot` for AMD64 finished at 09:51 Europe/Amsterdam on 4 Nov 2026 with exit 0. The accelerant links the PSP log lines, including `PSP GPCOM ring ready`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 09:56 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. That stick booted on the Ryzen 5 5625U and reached the desktop. `C2PMSG_81` was `0x1aadc7`. The GPCOM ring came ready as `0x80020000`. RLC, PFP, CE, and ME each returned status `0x0`, with fences `0x1` through `0x4`. Scratch stayed `0xcafedead` and the log says `ring restored`. `keep the boot scanout` is 1920x1080. Tracker started. There is no panic. The command processor did not run the packet. `RLC_CNTL` was not written.

### A write-only CP address register does not reject the firmware

On the 09:00 stick, `renoir_pfp.bin` was written and `CP_PFP_UCODE_ADDR` read back `0xffffffff`. Linux `gfx_v9_0_cp_gfx_load_microcode` writes the version and does not read that register. The load is now accepted when the read is the version or `0xffffffff`. Any other value is still rejected. CE and ME use the same rule. The scratch write of `0xCAFEDEAD` is still required before `CP_RB0_BASE` is programmed. A scratch value other than `0xDEADBEEF` after 100 ms still halts the command processor and restores the ring registers.

`jam -q @r5-anyboot` for AMD64 finished at 09:15 Europe/Amsterdam on 4 Nov 2026 with exit 0. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 09:19. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick booted on the Ryzen 5 5625U and reached the desktop. The syslog accepts all three files with address `0xffffffff`: PFP version `0xc3`, 21376 bytes; CE version `0x50`, 9088 bytes; ME version `0xa7`, 17280 bytes. `CP_ME_CNTL` was `0x15000000` before the load. `MC_VM_FB_OFFSET` was `0x810`, so the ring GPU address was `0x8107e9000`. Scratch stayed `0xcafedead`. The log says `ring restored`. `keep the boot scanout` is 1920x1080. Tracker started. There is no panic. The command processor did not run the packet. The address registers still do not read back.

### Renoir PFP, ME, and CE load through the CP registers

Linux `amdgpu_ucode_get_load_type` returns PSP for Renoir unless `fw_load_type` is direct. `gfx_v9_0_cp_gfx_load_microcode` is that direct path: halt `CP_ME_CNTL`, write PFP, CE, and ME, then store the header version in the address register. The files are the unmodified linux-firmware blobs `renoir_pfp.bin`, `renoir_me.bin`, and `renoir_ce.bin` from 11 Oct 2025. Each header is version 1.0 and IP 9.3. PFP is ucode `0xc3`, 21376 bytes, sha256 `0c815572cc466d6c1e608e1d36ab16f35660179e19f0feeabc448b85e8158af4`. ME is ucode `0xa7`, 17280 bytes, sha256 `38574ad3c583f3965cf1c4be84f9d0c3818511781c03733b28f07683061b1189`. CE is ucode `0x50`, 9088 bytes, sha256 `b4ea0bf5d589d82ccef52e54536221f094b66b648514b14f03cf4ad50f9a4f72`. `LICENSE.amdgpu` ships beside them. They are installed at `system/non-packaged/data/firmware/amdgpu/`.

This runs for PCI `1002:15e7`, `1636`, and `1638`. Lucienne `164c` is the green-sardine firmware and is not loaded. Raven still only allocates the ring. Navi is not programmed with GFX9 registers. RLC is not loaded. There is no PSP ring.

When the three address registers read back the header version, and scratch 0 accepts `0xCAFEDEAD`, the driver follows `gfx_v9_0_cp_gfx_resume`: `CP_RB_WPTR_DELAY`, `CP_RB_VMID`, `CP_RB0_CNTL` (size order 9, block 7), write pointer 0, read-pointer and poll addresses in the fence page, `CP_RB0_BASE` from `MC_VM_FB_OFFSET << 24` plus the ring offset, doorbell disabled, `CP_MAX_CONTEXT` 7, `CP_DEVICE_ID` 1, then the halt bits clear and the write pointer moves to 3. The clear-state preamble is not submitted. Scratch is polled for 100 ms. `0xDEADBEEF` means the packet ran. Any other value halts the command processor and restores the ring registers and `CP_ME_CNTL`. `GRBM_SOFT_RESET` stays unreachable. The scanout is not moved.

`jam -q @r5-anyboot` for AMD64 finished at 08:52 Europe/Amsterdam on 4 Nov 2026 with exit 0. The image is `r5-os-anyboot.iso`, 2156724224 bytes. The image rules copy `system/non-packaged/data/firmware/amdgpu`. It was written raw to the General UDisk at 09:00 Europe/Amsterdam on 4 Nov 2026. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick booted on the Ryzen 5 5625U and reached the desktop. The syslog says `GFX9 ring 0x7e9000+0x1000 packet 0xc0017900 fence 0x7ea000 read 0xcafedead`, then `CP_ME_CNTL 0x15000000 before load`. That value is the CE, PFP, and ME halt bits. `renoir_pfp.bin` was found: IP 9.3, version `0xc3`, 21376 bytes. The address register read back `0xffffffff`, so the load was rejected. CE and ME were not written. The log then says `firmware not running, ring left`. `keep the boot scanout` is 1920x1080. Tracker started. There is no panic. Linux does not read that address register back; `0xffffffff` can mean the register is write-only. The ring was not programmed. Scratch was not polled.

### Raven and Renoir keep a GFX9 ring in the visible pool

Linux `gfx_v9_0_cp_gfx_resume` points `CP_RB0_BASE` at a ring only after the ME, PFP, and CE microcode is loaded. `gfx_v9_0_ring_test_ring` then writes scratch register 0 from `0xCAFEDEAD` to `0xDEADBEEF` with `PACKET3_SET_UCONFIG_REG`. The register numbers come from `gc_9_0_offset.h` plus the Vega10 GC bases that `soc15_reg_base_init` uses for Raven and Renoir: segment 0 is `0x2000`, segment 1 is `0xA000`, and scratch 0 is segment 1. Navi is GFX10 and is not programmed with those registers.

On Raven and Renoir, `radeon_gpu_ring_boot` now takes 4 KiB from the visible pool for that ring and another 4 KiB for a fence word. The ring is filled with type-2 NOPs (`0x80000000`). The first three dwords are the scratch packet, index `0x40`, value `0xDEADBEEF`. The fence word is `0xCAFEDEAD`. The CPU reads both back. No `CP_RB0_*` or `CP_ME_CNTL` register is read or written, and `GRBM_SOFT_RESET` stays unreachable. Hainan, Topaz, and Navi log `GFX9 ring stays off`. DCE still returns at the old TODO before the R600 reset. The scanout is not moved. Memory beyond the BAR and GART are not programmed.

`jam -q @r5-anyboot` for AMD64 finished at 00:23 Europe/Amsterdam on 4 Nov 2026 with exit 0. The linked accelerant contains `GFX9 CP not touched, fence not submitted`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It does not contain `refind.conf`.

That stick was booted on the Ryzen 5 5625U and reached the desktop. The syslog, read afterwards on 4 Nov 2026, says `GFX9 ring 0x7e9000+0x1000 packet 0xc0017900 fence 0x7ea000 read 0xcafedead` and `GFX9 CP not touched, fence not submitted`. The pool is still `0x7e9000+0xf817000`. `keep the boot scanout` is 1920x1080. Tracker started. There is no panic. The packet header is the `SET_UCONFIG_REG` encoding. The fence word is the value the CPU stored. The command processor did not write it.

### The visible VRAM window keeps the firmware picture

Linux `gmc_v9_0_mc_init` takes the framebuffer BAR as the CPU-visible aperture. `amdgpu_gmc_get_vbios_allocations` then keeps the firmware picture out of the heap. Raven and Renoir also keep 9 MiB at the start. The Haiku driver maps that same BAR with one write-combining area, for every chip, not for one PCI ID. The boot picture is reserved when it sits inside the BAR, aligned to 4 KiB. The pool is the larger side that does not overlap it. `radeon_vram_alloc` bumps the pool and does not free it. Memory beyond the BAR is not part of the pool. GART is not programmed. DCN still does not write memory-controller registers. DCE still programs its controller and still uses the start of the BAR for the scanout.

`jam -q @r5-anyboot` for AMD64 finished at 23:46 Europe/Amsterdam on 3 Nov 2026 with exit 0. The linked `radeon_hd` contains `visible VRAM bar`. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It was written raw to the General UDisk at 23:51. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick booted on the Ryzen 5 5625U and reached the desktop. The syslog says `visible VRAM bar 0xfce0000000 size 0x10000000`, window the same size, `boot framebuffer 1920x1080 pitch 7680 at window +0x0`, `reserved 0x0+0x7e9000`, and `pool 0x7e9000+0xf817000`. The accelerant repeats the pool and `gpu base 0x0`. The kernel noted the 256 MiB area overlaps the firmware area of `0x7e9000` and kept the existing memory type. `keep the boot scanout` is 1920x1080. The command ring stays off. There is no panic. Tracker started. The pool was not allocated.

### The radeon_hd device table names the display engine

The block Haiku had inside `#if 0` for R1/beta5 is compiled again. Each row now carries the display class and version from Linux `amdgpu_drv.c` (v6.12) and from `vi.c` plus `dc_resource.c` `resource_parse_asic_id` (v6.12, with the v5.15 IP blocks where the parser is less specific). DCE rows keep that version in `dceMajor` and `dceMinor`. DCN rows and Topaz store the version beside that, and leave `dceMajor` at 0, so the DCE register paths do not see DCN as DCE 12 or 13. `1002:15e7` is Renoir, DCN 2.1, the same class Linux gives `1636`, `1638` and `164c`. Vega M is DCE 11.2, not DCE 12. Vega 20 is DCE 12.1. Stoney uses the DCE 11.0 block. `0x73cf` is not in those Linux tables and is gone. `0x163f` is not in the v6.12 table. Hainan and Topaz do not run the DCE setup.

The same table now has every explicit PCI ID from that Linux v6.12 list. That adds the missing Tahiti, Oland, Verde, Hainan, Polaris 10, Arcturus, Navi 12, Sienna Cichlid, Yellow Carp, Navy Flounder, Dimgrey Cavefish, Aldebaran, Cyan Skillfish, and Beige Goby IDs. Arcturus and Aldebaran have no display. Their chipset id is Navi so the DCE path stays off. Linux v6.12 has no per-card list after Beige Goby. A later AMD VGA, display-other, or processing-accelerator device takes one fallback row, the Linux `CHIP_IP_DISCOVERY` match. The real PCI ID is stored. The display version stays 0, and the log says it is unknown. The GPU IP-discovery table is not read. A match still only claims the device.

`jam -q @r5-anyboot` for AMD64 finished at 22:26 Europe/Amsterdam on 3 Nov 2026 with exit 0. The linked `radeon_hd` contains `Radeon Renoir (Barcelo)`, `Radeon IP discovery`, `Radeon Yellow Carp`, and `Radeon Beige Goby`. The image is `r5-os-anyboot.iso`, 2185232384 bytes. It was written raw to the General UDisk at 22:43. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened. That stick was booted on the Ryzen 5 5625U and stopped in the kernel debugger. `/system/var/log/syslog` was never created, so the panic text is not on the volume. The image also started from the rEFInd menu, because the build branch included those commits. Those commits are not on this branch, and `main` never had them.

`jam -q @r5-anyboot` for AMD64 finished at 23:14 Europe/Amsterdam on 3 Nov 2026 with exit 0. The Haiku EFI video and HPET sources in the build tree were put back, and the rEFInd image rules and installer copy were taken out. The image is `r5-os-anyboot.iso`, 2156724224 bytes. It does not contain `refind.conf`, `refind_x64`, or “Boot R5 from HAIKU ESP”. Mesa 25.3.6 is on the image. It was written raw to the General UDisk at 23:18. Read-back matched at the start, at 6291456, and at 2153775104. Disk 0, the NVMe, was not opened.

That stick booted on the Ryzen 5 5625U and reached the desktop. The syslog names `GPU(0) Radeon Renoir (Barcelo)`, revision `c2`, `Radeon Renoir 1002:15E7`, and `DCN, boot framebuffer 1920x1080 pitch 7680`. The accelerant logs `leave the firmware display setup`, `skip AUX`, `command ring stays off`, `keep the boot scanout` for `1920x1080`, and `skip encoder DPMS`. eDP is attached. The old `radeon` driver found no supported device. There is no panic. Tracker started. This is the firmware scanout with the new table. It is not a DCN modeset. No other card in the table was booted.

### The remaining Haiku sources are copied from the R5 tree

`scripts/apply-rest-native.py` copies 55 files from `distro/rest` before branding runs. That covers the network stack and net server, package `Volume.cpp`, input, DriveSetup, accounts and the locked preferences, LaunchDaemon, Installer, the boot prompt, About, Deskbar `icons.rdef`, the home desktop resource, `ServerApp.cpp`, the public interface and locale headers that the desktop copy left behind, and `runtime_loader.cpp`. Each file keeps its original copyright and license. Haiku files stay MIT, with NewOS where that notice was already there. `getaddrinfo.c` and `ping6.c` stay under the WIDE and Berkeley BSD terms. The R5OS edits are GPL-3.0-or-later `SPDX-Snippet` blocks. A program that ships both follows GPL-3.0-or-later, and the original notices stay.

`runtime_loader` drops a trailing CR from a script's interpreter path. The net server logs `R5 net_server: NetServer from distro`. The older apply scripts still run after the copy. When a file already contains the R5OS license sentence they leave that file alone, so a second pass does not insert the same lines again. Jamfile lines, package lists, and launch jobs stay in those scripts. The AirPlay tray, NetworkStatus, and VirtualBox clipboard jobs are recognized by name, because the login script removes `on initial_volumes_mounted` from the desktop target and the old anchor text is then gone. Branding still rewrites the Deskbar Jamfile link line. QEMU's `virtio_block` package line, the settings font hooks, the VirtualBox guest hooks, and the `libr5icons` / `libr5ui` SubIncludes stay as they are.

`jam -q` for AMD64, from `generated.x86_64`, finished with exit 0 on 3 Nov 2026. It linked `libroot.so`, `runtime_loader`, `libnetwork.so`, `libbnetapi.so`, `libbe.so`, `net_server`, `package_daemon`, `input_server`, `launch_daemon`, `app_server`, DriveSetup, AboutSystem, Installer, NetworkStatus, FirstBootPrompt, Time, Screen, Network, Printers, Repositories, VirtualMemory, `ping`, `ipv6`, `icmp6`, `udp`, `stack`, and IPP. Compiler warnings in `getaddrinfo.c`, Installer, `ping6.c`, and the IPv6 multicast header were already in those files. No new anyboot image was built. QEMU was not run. The stick was not written.

### Interface, Tracker, and Deskbar sources are copied from the R5 tree

The string patches in `apply-ui-bugs.py`, `apply-tracker-desktop.py`, `apply-deskbar-bugs.py`, `apply-darkmode.py`, `apply-ui-shell.py`, and `apply-desktop-enh.py` are retired. `scripts/apply-desktop-native.py` copies those files from `distro/desktop` before branding runs. `distro/ui` stays the `libr5ui` sources. Each file keeps its Haiku copyright and MIT notice. The R5OS edits are GPL-3.0-or-later `SPDX-Snippet` blocks. Deskbar logs `R5 deskbar: BarApp from distro`. Tracker logs `R5 tracker: Tracker from distro`. The control look logs `R5 interface: HaikuControlLook from distro`. Branding, login, and About still adjust the product name and the session menu on top of that copy, and those hooks stay idempotent. `MenuField.cpp` stays with the media copy. The Deskbar Jamfile link line stays in the branding script. `icons.rdef` and `ServerApp.cpp` were copied later from `distro/rest`. `scripts/tracker-deskbar-more.diff` is no longer applied.

### Kernel TSC guards and the microcode match are copied from the R5 tree

`arch_timer.cpp` and `arch_cpu.cpp` now live under `distro/kernel`. `scripts/apply-kernel-bugs.py` copies them. It no longer string-patches those files. The Haiku MIT header and the NewOS notice stay. The TSC zero checks, the `r5_pstate` hook, and the `installed_cpu` comparison are GPL-3.0-or-later snippets. Boot logs `R5 kernel: arch_timer TSC guards active` and `R5 kernel: arch_cpu from distro, microcode match uses installed_cpu`. Jamfile lines and the CPU-log launch job are still idempotent inserts. Graphics, media, USB audio, and MIDI were already copies. Interface, Tracker, and Deskbar were copied in the same change. The later `distro/rest` copy covers IPv6, About, branding text, accounts, and the other remaining Haiku sources.

### Barcelo keeps the picture, and family 19h microcode is on the boot volume

`CONFIG_MEMSIZE` on this APU is not a size. The `0MB` line is gone. The log now says the register is unused and the PCI aperture stays the upper bound. The mapped picture is still the boot framebuffer. DPMS on DCN returns before `encoder_dpms_set`, so the DIG table and link training do not run. The command ring returns before the R600 reset and stays off.

The bootloader already looks for `system/non-packaged/data/firmware/amd-ucode/microcode_amd_fam19h.bin`. That file is the unmodified linux-firmware container, sha256 `c614d6db8056c5c67a9189b225124127d56990a190305bcb3927d50e132de7dd`, with AMD's license beside it. Family `0x19` model `0x50` stepping `0` is CPUID `0x00a50f00`, equivalence id `0xa500`, patch `0x0a500012`. The BIOS on this machine is patch `0x0a50000f`, which is older. The equivalence match used to compare the CPUID with the 16-bit equivalence id, which never hits. It now compares `installed_cpu`. P-state MSRs are not written.

`jam -q @r5-anyboot` for AMD64 finished at 18:07 Europe/Amsterdam on 3 Nov 2026 with exit 0 (1415 targets). The accelerant contains `skip encoder DPMS` and `command ring stays off`. The kernel driver contains `CONFIG_MEMSIZE unused`. The anyboot image contains `microcode_amd_fam19h.bin` and `LICENSE.amd-ucode`. The image was written raw to the General UDisk at 18:11. Read-back matched at the start, the BeFS start, and the EFI start. Disk 0, the NVMe, was not opened.

That stick booted on the Ryzen 5 5625U and reached the desktop. The BeFS syslog contains `CONFIG_MEMSIZE unused, PCI aperture 262144 KiB`, `leave the firmware display setup`, `command ring stays off`, `keep the boot scanout`, and `skip encoder DPMS`. There is no `found 0MB`, no `encoder_dpms_set`, and no `dp_link_train`. First login ran. The bootloader logged `microcode file read in memory`. The kernel logged `found equiv cpu: a500`, then `incorrect alignment` on the Barcelo section, then `no fw update found for this cpu`. `patch_level` stayed `0xa50000f` on every CPU. The patch `0x0a500012` was not applied. No P-state MSR was written. The logs are on `/boot/home` (`no FAT mount`, pass 2).

### DCN init leaves the firmware picture in place

The image that left `1002:15e7` unclaimed reached the desktop. Claiming Barcelo and then running the DCE encoder init and `SetDCEClock` stops that picture. `radeon_hd` claims the id again. On `RADEON_RAVEN` and later the accelerant does not run encoder init, the display-clock command, DisplayPort link setup, AUX, DPMS, or a modeset. The kernel maps the bootloader framebuffer and keeps its pitch. The parser and the other DCN skips stay. This is not a DCN modeset. The panel is the firmware scanout with `radeon_hd` drawing into that buffer.

`jam -q @r5-anyboot` for AMD64 finished at 17:34 Europe/Amsterdam on 3 Nov 2026 with exit 0 (1185 targets). The linked driver contains `Radeon Vega Barcelo` and `boot framebuffer`. The accelerant contains `leave the firmware display setup`, `keep the boot scanout`, `leave the display clock alone`, and `skip AUX`. The image was written raw to the General UDisk at 17:38. Read-back matched at the start, the BeFS start, and the EFI start. Disk 0, the NVMe, was not opened.

That stick booted on the Ryzen 5 5625U and reached the desktop. The BeFS syslog names `Radeon Vega Barcelo` revision `c2`, ignores `CONFIG_MEMSIZE` `4294967295`, and maps the boot framebuffer at `1920x1080`, pitch `7680`, physical `0xfce0000000`. The display-object table is 1.4 with 6 paths. eDP is attached from the boot EDID. The log contains `leave the firmware display setup`, `skip AUX`, `keep the boot scanout` for `1920x1080`, and `bytes_per_row` `7680`. First login ran. There is no panic. After the DPMS skip, `encoder_dpms_set` still called the DIG transmitter; the picture stayed. No MSR was written. The logs are on `/boot/home` (`no FAT mount`, pass 2). This is the firmware scanout. It is not a DCN modeset and not acceleration.

### Barcelo stays off the claimed display list

The boots at 16:14 and 16:47 Europe/Amsterdam stayed on the rocket. The flushed log ends at first-boot package 131. The next lines on a QEMU serial log of the same image are the graphics probes, then `ps2: keyboard found`, and then silence. QEMU has no `1002:15e7`. `ati-vga` is a Rage 128 or an RV100, so that device id cannot be substituted.

`1002:15e7` is compiled out of the live `radeon_hd` table. The parser and the DCN skip stay in the tree and do not run. `framebuffer` keeps the boot picture. Each post-install script logs its package name before `system()` and the result after. The file is `distro/package/.../CommitTransactionHandler.cpp`: Haiku keeps the MIT header, and those two lines are GPL-3.0-or-later snippets.

`jam -q @r5-anyboot` for AMD64 finished at 17:14 Europe/Amsterdam on 3 Nov 2026 with exit 0 (1170 targets). The linked `radeon_hd` does not contain `Radeon Vega Barcelo`. `package_daemon` contains `script starting` and `script finished`. The image was written raw to the General UDisk at 17:18. Read-back matched at the start, the BeFS start, and the EFI start. Disk 0, the NVMe, was not opened. This image has not been booted.

### Boot logs stay on the BeFS volume

The stick written at 15:59 Europe/Amsterdam reached the kernel and then stayed on the rocket. The first start listed all 132 first-boot packages and never wrote `activated-packages`. The second start, at 16:23, skipped that round and the flushed syslog ends when both package volumes are called consistent, about 23 seconds in. There is no panic, no `app_server`, and no `radeon_hd`. The logger had mounted the stick's own EFI partition, on the same USB disk as the boot volume, and did not write again.

The boot logs are now only `/boot/home/r5-cpu.txt`, `/boot/home/r5-hardware.txt`, and `/boot/home/r5-syslog.txt`. Nothing is mounted from `/dev/disk`. `tools/r5-befs/r5_befs.py` reads them from the BeFS partition. No MSR is written.

`jam -q @r5-anyboot` for AMD64 finished at 16:38 Europe/Amsterdam on 3 Nov 2026 with exit 0 (1168 targets). The linked `r5_pstate_log` contains `no FAT mount`. This image has not been booted.

### Radeon sources live in the R5 tree

`connector.cpp`, `display.cpp`, `gpu.cpp`, `pll.cpp`, `driver.cpp` and `radeon_hd.cpp` are copied from `distro/graphics` by `scripts/apply-radeon.py`. They replace the same paths in the Haiku tree. The string patches that used to edit those files are gone. Each file keeps the Haiku copyright and the MIT license on the original work. R5OS changes sit in `SPDX-Snippet` blocks and are GPL-3.0-or-later. A build that ships both follows GPL-3.0-or-later, and the MIT notices stay. `r5_pstate_log.cpp` was already an R5OS file under GPL-3.0-or-later in `distro/cpu`.

Content revision 4 is the 16-byte path: the encoder-record offset is at byte 8. Content revision 5 reserves bytes 6 through 11, so that offset stays 0. The device tag is at byte 12 in both. The syslog line is `R5 radeon_hd display object table` plus `encoder record`.

DCN, from `RADEON_RAVEN` onward, does not program the DCE 5 CRTC registers. `display_crtc_fb_set` and `display_dce45_crtc_load_lut` return after `R5 radeon_hd: DCN, skip DCE 5 CRTC registers`. The memory-controller skip logs `R5 radeon_hd: DCN, leave the boot memory aperture alone`. The stick written at 15:35 Europe/Amsterdam does not have this CRTC skip.

`jam -q @r5-anyboot` for AMD64 finished at 15:59 Europe/Amsterdam on 3 Nov 2026 with exit 0 (1176 targets). The linked accelerant contains `R5 radeon_hd`, `display object table`, `SetDCEClock 2.2`, `skip DCE 5 CRTC`, `boot memory aperture`, and `boot VESA EDID`. The kernel driver contains `R5 radeon_hd: CONFIG_MEMSIZE` and `Radeon Vega Barcelo`. That image has not been written to the stick and has not been booted. AtomBIOS `SetCRTC_Timing` is still called; a bad modeset can still black the panel.

### Barcelo reads the display-object table

The 14:48 boot opened `radeon_hd` and then closed it. That AtomBIOS is master format 2. The driver read the GPIO pin table at the old index 11, which on this format is `vram_usagebyfirmware`, and it looked for `GPIO_I2C_Info` at index 10, which is empty. `connector_probe` treated the flat display-object list as the old object header, counted 235 paths, and stopped on `usSize`. `SetDCEClock` reported table 2.2 and returned before running. `CONFIG_MEMSIZE` read `0x3fffff` and was printed as 4194303 MB. The mapped window was still the 256 MB PCI BAR. `detect_displays` then logged 0 monitors. `framebuffer` kept the picture.

The object table at revision 1.4 or newer is now a flat path list: connector object, encoder object, record offsets, and the device tag. On master format 2 the GPIO pin LUT is index 12, and a missing `GPIO_I2C_Info` table is not fatal because I2C is on the path records. `SetDCEClock` 2.2 uses the 2.1 argument block and runs. A memory-size register of 0 or above 65536 MB is ignored, and both the map and the reported size follow the PCI BAR. An eDP connector whose AUX EDID fails uses the VESA EDID the boot loader already stored. Raven does not program the Evergreen memory-controller registers; those writes halt a controller this driver does not own. This is still not a claim that the panel is driven. A bad modeset can leave the picture black until the next boot. `framebuffer` is the fallback when the accelerant closes.

The logger that skips `/dev/disk/nvme` is in this image. `jam -q @r5-anyboot` for AMD64 finished at 15:35 Europe/Amsterdam on 3 Nov 2026 with exit 0 (1191 targets, `r5-os-anyboot.iso`, 2156724224 bytes, BeFS type `0xeb` plus EFI type `0xef`). The linked accelerant contains `display object table`, `boot VESA EDID`, and `leaving the boot memory`. The kernel driver still contains `Radeon Vega Barcelo`. `r5_pstate_log` contains `/nvme/`. The image was written raw to the General UDisk. The first pass stopped at the EFI partition because that volume was still mounted; the body matched the image, and a second pass locked that volume and wrote the tail. A read-back of the first EFI sector matched. Disk 0, the NVMe, was not opened. The four-byte Windows disk signature in the MBR is not the image's. This image has not been booted.

### The 14:48 stick booted, and the log landed on the Windows EFI partition

That image reached the desktop and then shut down. `radeon_hd` claimed `1002:15e7` as `Radeon Vega Barcelo`, mapped 256 MB after reading the video memory size as 4194303 MB, probed 235 connector paths, rejected path 0 for `usSize`, and logged `0 attached monitors`. It closed. `framebuffer` then kept the firmware buffer. The desktop the user saw was that framebuffer. `package_daemon` ran first-boot processing for 132 packages; the last of those lines is at about 8.9 seconds into the boot. The syslog ends in the first-login script, then shutdown. No panic. No MSR write. The idle sample was P-state 1 (1800 MHz) and the busy sample was P-state 0 (2300 MHz).

`r5_pstate_log` wrote `r5-cpu.txt`, `r5-hardware.txt`, and `r5-syslog.txt` on `/dev/disk/nvme/0/0`. That is the Windows EFI partition, because the chooser preferred FAT32 over the FAT12 USB partition. `E:` stayed empty. The three files were removed from that EFI root afterwards. The chooser now skips `/dev/disk/nvme` and keeps the smallest other FAT volume. The stick still has the old chooser.

### Barcelo in radeon_hd, and the FAT log looks again

`1002:15e7` from the 5625U boot is now in the compiled `radeon_hd` table: DCE 12.0, `RADEON_RAVEN`, `CHIP_APU`. Picasso `1002:15d8` is the same Raven path, but that entry (and the rest of Vega and Navi) sits inside `#if 0 /* disabled for R1/beta5 */`, so a line next to it is not compiled. `15e7` is placed after that `#endif`. It has not been modeset on the machine. If `init_driver` claims the device and the registers do not match, the panel can go black; `framebuffer` remains the fallback when the id is absent.

`r5_pstate_log` stopped after about ten seconds when `/dev/disk` had no FAT boot sector, and the later copies then did nothing. The anyboot EFI partition is FAT12, which the check already accepted. The scan now waits longer, runs again after 15 seconds, 45 seconds and two minutes, counts the nodes it opened, and also accepts a BIOS parameter block whose type string is blank. Still no MSR write.

`tools/r5-befs/r5_befs.py` reads a BeFS image or an anyboot MBR from Windows. On the partition copied from this stick it listed `home` and exported `system/var/log/syslog` (155889 bytes, including `device 15e7`). There is no separate toolchain repository; the reader lives in this tree. No C++ or C# compiler is installed here, so the tool is Python 3. Attributes and a Dokan or WinFsp drive letter are not implemented.

`jam -q @r5-anyboot` for AMD64 finished at 14:44 Europe/Amsterdam on 3 Nov 2026 with exit 0 (`r5-os-anyboot.iso`, 2156724224 bytes, BeFS type `0xeb` plus EFI type `0xef`). The linked `radeon_hd` contains the string `Radeon Vega Barcelo`. `r5_pstate_log` contains the node/opened/signature note. That image was written raw to the General UDisk. Disk 0, the NVMe, was not opened. This image has not been booted.

### USB boot of the Ryzen 5 5625U

The image written at 13:53 Europe/Amsterdam booted. The kernel enumerated 12 CPUs (0–11), family `0x19` model `0x50`, `AMD Ryzen 5 5625U with Radeon Graphics`. The VGA PCI id is `1002:15e7` (Barcelo, revision `c2`, subsystem `103c:8a31`). `radeon_hd` does not list that id. The old `radeon` driver found no supported device. `framebuffer` loaded and kept the firmware buffer, 1920×1080 at 32-bit. HDMI audio is `1002:1637`. The CPU log shows P-states at 2300, 1800 and 1600 MHz and `no msr write`. `r5_pstate_log` did not see a FAT boot sector, so `r5-cpu.txt` and the syslog are on the BeFS volume (`home/r5-cpu.txt`, `system/var/log/syslog`, 155889 bytes). The EFI partition stayed without those files. The syslog ends in the first-login script, then the machine shut down. No panic in this boot.

### CPU log read panics on hardware

Reading `/dev/misc/r5_pstate` copied the report into the caller’s buffer with `memcpy`. That buffer is a user address. On the Ryzen 5 5625U SMAP is on, so the kernel panicked: `SMAP violation user-mapped address … touched from kernel`, thread `r5_pstate_log`, in `r5_pstate_read` (the debugger named the callee `memcmp`). The same read on QEMU did not fault. The copy now goes through `user_memcpy`. No MSR is written. The photo of that panic is from the USB boot on 3 Nov 2026. `jam -q @r5-anyboot` afterwards exited 0, and that image was written raw to the same General UDisk at 13:53 Europe/Amsterdam. That image is the one that booted, described above.

### USB boot log on the EFI partition

The anyboot image has a small FAT partition named HAIKU ESP. Windows can open that partition from the stick. `r5_pstate_log` writes three files there: `r5-cpu.txt`, `r5-hardware.txt` (`listdev`, the kernel's loaded images, and syslog lines that mention PCI, VGA, radeon, VESA, framebuffer, or a panic), and `r5-syslog.txt` (the newest 1.2 MB of `/var/log/syslog`). The first copy runs when the boot volume is mounted. Later copies replace those files after 15 seconds, then 45 seconds, then two minutes, so a hang during display setup still leaves the previous copy. The rest of the log stays on the BeFS system partition. The EFI partition is about 2.8 MB, which is why the full syslog is not copied. No MSR is written. `jam -q @r5-anyboot` for AMD64 finished on 3 Nov 2026 with exit 0 (`r5-os-anyboot.iso`, 2.01 GiB, BeFS plus a 2.8 MB EFI partition). That image was written raw to the General UDisk at 13:33 Europe/Amsterdam. Disk 0, the NVMe, was not opened. Booting that image on the Ryzen 5 5625U reached the kernel and then panicked in `r5_pstate_log`, as the section above describes.

### Address bar while a background tab loads

Middle-clicking a link opens a tab without selecting it. `LoadNegotiating` still wrote that URL into the address bar, then a later update put the current page back (Haiku #20319). The bar looked as if the open page was being replaced. A background tab now keeps its URL on that tab and leaves the address bar alone. The selected tab still shows the URL it is requesting.

`jam -q WebPositive` for AMD64 finished at 12:51 Europe/Amsterdam on 3 Nov 2026 with exit 0 (`BrowserWindow.o` compiled, `WebPositive` linked). Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. A background tab was not opened.

### TextSearch long grep line

`Grepper` read a grep line into a buffer twice as long as the file-name array, then copied the name with an unbounded scanset. A long line, or the rest of a line that `fgets` had split, wrote past that array and TextSearch crashed (Haiku #14485). The scanset is now limited to the array, leaving room for the terminating NUL. A line that does not fit is skipped. A normal `file:line:text` result is unchanged.

`jam -q TextSearch` for AMD64 finished at 12:52 Europe/Amsterdam on 3 Nov 2026 with exit 0 (`Grepper.o` compiled, `TextSearch` linked). Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. No search was run.

### Terminal wheel while the mouse is reported

On the alternate screen the wheel always became arrow or page keys. A program that had turned mouse reporting on, such as a full-screen editor, then saw keys instead of a scroll (Haiku #20409). When any mouse-report mode is set, the wheel is written as X10 button 64 or 65, or as the same button in the extended `CSI <` form. One event is sent per wheel step. Arrow and page keys stay in use on the alternate screen when mouse reporting is off. The ordinary scrollback, outside the alternate screen, is unchanged.

`jam -q Terminal` for AMD64 finished at 12:44 Europe/Amsterdam on 3 Nov 2026 with exit 0 (`TermView.o` compiled, `Terminal` linked). Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. The wheel was not turned in a running Terminal.

### POP3 flush on a closed connection

`POP3Protocol::SendCommand` drained leftover bytes before the next command. A closed socket stays readable, and `Read` then returns 0. The loop printed `Had to flush 0 bytes` and never left, so `mail_daemon` used a core (Haiku #14441). A zero-length read now ends the flush. A real leftover is still discarded, and a read error is still returned. The command is sent after that, and a closed connection fails on the write.

`jam -q POP3` for AMD64 finished at 12:40 Europe/Amsterdam on 3 Nov 2026 with exit 0 (4 targets updated, `POP3` linked). Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. No POP3 server was contacted.

### Mail dates marked UT

A date ending in `UT` (Universal Time, from RFC 822) was left for `parsedate()`, which accepts `GMT` and `UTC` and rejects `UT`. The parse failed and the mail's When time became the moment it was fetched (Haiku #20440). A trailing `UT` is rewritten to `GMT` before that parse. Numeric zones and `UTC` are unchanged.

### HTTP request timeout

`SetTimeout()` on a `BHttpRequest` did nothing when it was called before the socket existed. The value is kept and applied when the socket is created, before connect (Haiku #20436). A timeout set after the socket exists still reaches that socket. Gopher already had a socket at construction, so that path is unchanged.

### Mixer with no sound device

A late-buffer notice and the buffer-group request both read the mixer output without checking it. With no sound device that pointer is empty, and `media_addon_server` crashes (Haiku #20425). Both calls return when there is no output. A connected mixer is unchanged.

### Virtual surround

Multi-channel sound folded into headphones with one gain per ear. The MIT KEMAR recordings are research-only, so they are not shipped. The mixer uses a synthetic delay instead: Woodworth's formula, head radius 8.75 cm, 12 dB quieter at the far ear when the speaker is at 90 degrees. Center and the low-frequency channel stay in both ears. The added wait is the far-ear delay, under a millisecond at 48 kHz. The history is 128 samples, which holds that delay at 96 kHz.

Audio settings has Virtual surround: Off or On. It is written as `virtual_surround` in the user settings file `kernel/drivers/virtual_surround`. Restart media services to apply it. The mix runs only for a stereo output. A 5.1 or 7.1 device still gets its own channels. USB and HDA playback are unchanged. With the switch off, the mixer sums channels the way it did before. `virtual_surround_test` is a host program and is not in the image. On this machine it printed `virtual_surround_test: all checks passed`. `jam -q mixer.media_addon Media` for AMD64 finished at 12:09 Europe/Amsterdam on 3 Nov 2026 and linked `mixer.media_addon` and Media. A following `jam -q` of those targets exited 0 (13707 targets). Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. The image was not rebuilt. The menu was not opened, and no headphone mix was heard.

### HDMI output name

Enabling an HDMI converter cleared the analog format mask, and a pin with no device type was shown as `HDMI <NULL>` (Haiku #20171). The missing name is now `HDMI`. Analog converters keep their format. An HDMI converter is added only when it supports that format. The digital converter is enabled with DigEn. A GPU modesetting driver still has to carry the samples onto the link. The VirtualBox codec has no HDMI pin, so this was not heard.

`jam -q hda` for AMD64 finished at 11:57 Europe/Amsterdam on 3 Nov 2026 with exit 0 (9333 targets). Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. The image was not rebuilt.

### USB audio host stability

Playing USB audio on EHCI took the isochronous lock in the finish thread and again in the callback that queues the next packet. That is the double-lock KDL on startup (Haiku #19472). The same wait is the hang that looks like the system is looping (Haiku #18842). The callback now runs without that lock. An error completion waits 1 ms before the next packet is queued, so a stream that fails immediately does not spin.

A babble, stall, or transaction error that halts an xHCI endpoint left the endpoint halted. Later transfers on that controller then stopped (Haiku #20149). The finish thread resets a halted endpoint, clears its ring, and cancels the packets that were still queued before the audio callback queues another one. A soft error does not clear the ring.

`SetAltInterface` indexed the alternate array with `bAlternateSetting` and the interface array with `bInterfaceNumber`. A webcam audio interface walks off that array (Haiku #20323). The call now uses the alternate pointer it was given, after checking that the pointer belongs to the current configuration.

Haiku #18994 is the KDL once that callback or that alternate switch runs. The unlock and the pointer check are the changes for it. The earlier unplug stop flag is unchanged.

Jam `usb`, `usb_audio`, `<usb>ehci`, and `<usb>xhci` for AMD64 finished at 11:39 Europe/Amsterdam on 3 Nov 2026 with exit 0. `ehci.cpp` still prints the existing packed-member warning in `CreateDescriptor`. Jam `@r5-raw` started at 11:42 the same morning and finished with exit 0 (1828 targets). The header date is "3 Nov 2026, 11:42". The Mesa 25 check passed. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox was started from that image. The USB audio test on that guest was reported good at 11:49 Europe/Amsterdam. PR #4072 was merged at 11:48 Europe/Amsterdam (`5440628b7e`).

### USB audio channels, UAC2, and layout

USB audio stayed on class 1.0 and ignored an alternate with more than two channels. A class 2.0 device was not recognised. 24-bit in three bytes already worked. 24-bit in four bytes was the ordinary 32-bit store, which is left-justified if the device reads the top 24 bits.

The control header version `0x0200` is accepted. The streaming descriptor is read with the class 2.0 layout: channel count from the general descriptor, subslot size and bit depth from the format descriptor, and 44.1, 48, 88.2, and 96 kHz on the clock source. Class 1.0 still sets the rate with the three-byte endpoint request. A continuous class 1.0 range now includes the usual rates inside that range, not only the two ends. One to sixteen channels are allowed. The UAC1 input-terminal channel bitmap is a 16-bit field, so side channels are not dropped.

Media, Audio settings, has USB layout: Automatic, Stereo (2.0), 4 channels, 5.1, or 7.1. It is written as `channel_layout` in the user `usb_audio` settings, next to the latency keys. Restart media services to apply it. Automatic keeps the widest alternate. Another choice picks that count, or the nearest one the device has. `multi_audio` sizes each bus from its own channel count, so a stereo pair and a centre channel do not share one buffer size. The system mixer stays stereo.

Unplug sets a stop flag, cancels isochronous transfers, and waits until the callback has left. An isochronous packet is not larger than the endpoint's maximum. The EHCI locks in Haiku #18842, #18994, #18995, and #19472 are unchanged. `usb_audiotest` checks the descriptor bytes and both 24-bit layouts. No USB audio device was attached.

The first jam of `usb_audio` failed: the channel-count comparison mixed `size_t` and `int32`, and `layout_channels` was called before it was defined. Both are fixed. A host compile of `usb_audiotest` printed `all checks passed`. Jam `usb_audio` and `usb_audiotest` for AMD64 finished at 11:15 Europe/Amsterdam on 3 Nov 2026 with exit 0. Jam `@r5-raw` started at 11:17 the same morning and finished with exit 0 (1802 targets). The header date is "3 Nov 2026, 11:17". The Mesa 25 check passed. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. `haiku.hpkg` contains `usb_audiotest` and `usb_audio`. VirtualBox was started from this image. On that guest, `usb_audiotest` printed `ok` for every check and `usb_audiotest: all checks passed` (reported at 11:26 Europe/Amsterdam). Media, Audio settings, showed USB layout: Automatic, Stereo (2.0), 4 channels, 5.1, and 7.1, with Automatic selected. The output device on that screen was HD Audio, the VirtualBox codec. No USB audio device was attached.

### MIDI 2.0 per-note controllers, profiles, and discovery

Property Exchange could ask for a resource. A per-note controller, a profile, and endpoint discovery still had no calls.

`midi2_encode_per_note` writes one type 0x4 packet. Status 0 is registered and status 1 is assignable. The value stays in `Data`. `NoteOn` and `ControlChange` are not called. Profile inquiry, Set On, Set Off, the enabled and disabled reports, and Profile Specific Data are MIDI-CI System Exclusive on the existing SysEx7 path. One catalog profile starts disabled and can be enabled. UMP Stream messages answer Endpoint Discovery and Function Block Discovery for one local endpoint. The USB MIDI 2.0 interface descriptor (including the alternate setting), the class-specific header, and a Group Terminal Block can be written and parsed without a device. `usb_midi` treats protocol `0x11` in that block as a MIDI 2.0 endpoint. MIDI 1.0 and the earlier MIDI 2.0 calls are unchanged.

`midi2test` covers each of those paths, including a sprayed per-note controller, a sprayed discovery packet, and a sprayed Profile Enabled report. No USB MIDI device was attached. Jam `usb_midi` for AMD64 finished at 10:43 Europe/Amsterdam on 3 Nov 2026 with exit 0. Jam `midi2test` (and `libmidi2.so`) finished at 10:46 the same morning with exit 0. Jam `@r5-raw` started at 10:49 and finished at 10:53 with exit 0 (1792 targets). The Mesa 25 check passed. On the VirtualBox guest from that image, `midi2test` printed `all checks passed` (reported at 10:55 Europe/Amsterdam). That run includes the new helper lines, the sprayed per-note controller, the sprayed discovery packet, the sprayed Profile Enabled report, and the earlier MIDI 1.0, UMP, SysEx, and Property Exchange checks. There is no `midi2info` command. That run does not exercise a USB MIDI device.

### MIDI-CI Property Exchange

An application could send notes and SysEx, and could not ask a device for DeviceInfo or subscribe to a resource.

Property Exchange is MIDI-CI System Exclusive in `libmidi2`, not a second kit. `midi2_pe_encode` and `midi2_pe_decode` read the request, reply, subscription, notify, and capabilities layouts. A body that does not fit one SysEx is split into chunks and joined again with `midi2_pe_assembly_add`. The bytes between `F0` and `F7` are the existing SysEx7 packets. `midi2_pe_catalog` answers `ResourceList`, `DeviceInfo`, `ChannelList`, `ProgramList`, and `CtrlMapList` (also accepted as `ControllerMap`). `ChannelList` and `CtrlMapList` can be subscribed and then reported with a `full` command. Notify status 144 has no reply. MIDI 1.0 and the earlier UMP calls are unchanged.

`midi2test` covers encode, decode, two chunks, the catalog replies, subscribe, unsubscribe, and one sprayed Get inquiry. No USB MIDI device was attached. Jam `@r5-raw` for AMD64 started at 10:19 Europe/Amsterdam on 3 Nov 2026 and finished with exit 0 (1178 targets). The Mesa 25 check passed. On the VirtualBox guest from that image, `midi2test` printed `all checks passed` (reported at 10:26 Europe/Amsterdam), including the Property Exchange lines and the earlier MIDI 1.0 and UMP checks. That run does not exercise a USB MIDI device.

### MIDI 2.0 receive and SysEx

Incoming UMP was reduced to 7-bit MIDI 1.0 before an application could read it, and `usb_midi` returned `B_UNSUPPORTED` for SysEx on a version 2.0 endpoint.

`Data` still receives the Universal MIDI Packet. `midi2_note_velocity` and `midi2_control_value` read the 16-bit velocity and the 32-bit controller from that packet. The existing `NoteOn`, `NoteOff`, and `ControlChange` hooks still get the top 7 bits. A type 0x3 packet is SysEx7: `midi2_encode_sysex` builds it, and the consumer calls `SystemExclusive` once the message is complete. `SpraySystemExclusive` is unchanged.

`midi_server` reads `B_MIDI_READ_UMP` and sprays that packet, so a USB producer delivers the same `Data` buffer. A driver that does not implement the ioctl is still read as MIDI 1.0 bytes. `read()` on `usb_midi` expands the same queue to those bytes. A SysEx `write()` on a version 2.0 endpoint becomes type 0x3. On a version 1.0 endpoint a type 0x3 packet becomes CIN SysEx.

`midi2test` checks the helpers, the values left in `Data`, MIDI 1.0 SysEx, and an eight-byte SysEx7. No USB MIDI device was attached. Jam `@r5-raw` for AMD64 started at 09:54 Europe/Amsterdam on 3 Nov 2026 and finished with exit 0 (8287 targets). The Mesa 25 check passed. On the VirtualBox guest from that image, `midi2test` printed `all checks passed` (reported at 10:03 Europe/Amsterdam). That run does not exercise a USB MIDI device.

### Latency choice was still permission denied

Build 10043 showed `Could not save the latency choice` and `Permission denied`, with no path on the alert. The image already contains `/boot/home/config/settings/kernel/drivers` (the `kernel` driver settings file). That directory is root, mode 0755. `r5-desktop` gave the session user `config`, `settings`, and `settings/system`, and left `kernel/drivers` owned by root. Creating `hda.settings` there returns `EACCES`. `chmod` from Media cannot change a directory this user does not own.

`r5-desktop` now gives `config/settings/kernel` and `config/settings/kernel/drivers` to the session user, mode 0700, before it drops uid. That is the same moment as `settings/system`. The kernel still reads `hda.settings` from that user directory. A root-owned file in a directory the user can write is removed and created again.

Build 10044. What's new is "Latency save".

`jam -q r5-desktop Media` exited 0 before the image. `jam -q @r5-raw` on 3 Nov 2026 at 09:22 Europe/Amsterdam exited 0 and updated 1794 targets. The header date is "3 Nov 2026, 09:19". Jam also printed `package mesa_swpipe not available`, `package mawk not available`, and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox started from this image at 09:23 Europe/Amsterdam. The guest syslog sent at 09:28 Europe/Amsterdam shows the save is used. The first HDA open prints `buffer length 2048`. After media services restart the same line is `256`, then `128`, then `2048` again. Those are Low latency, Pro audio, and Normal. This is the VirtualBox ICH6 HDA (codec 8384:7680, 16-bit, 16/22/44 kHz), not the Ryzen machine. The log shows the programmed buffer, not a measured delay.

### What's new for finer MIDI

Build 10043. What's new is "Finer MIDI". MIDI notes can use a finer velocity, and controllers a finer value. Programs that already send MIDI keep working. The Terminal command `midi2test` checks the new notes.

`jam -q @r5-raw` on 3 Nov 2026 at 09:09 Europe/Amsterdam exited 0 and updated 1140 targets. The header date is "3 Nov 2026, 09:07". Jam also printed `package mesa_swpipe not available`, `package mawk not available`, and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox started from this image on 3 Nov 2026 at 09:10 Europe/Amsterdam. The guest was on its first boot. About was not opened from here. The earlier guest run of `midi2test` was build 10042.

### MIDI 2.0 test and developer notes

`midi2test` checks the UMP helpers and sprays a local producer into a local consumer. A `uchar` note stays three MIDI 1.0 bytes. A `uint16` note and a `uint32` controller arrive as a type 0x4 packet, and the old hooks see the top 7 bits. The command is `/system/bin/midi2test` on the regular image. `docs/MIDI2.md` is the developer contract: the casts, the roster payload, what `Data` does, and what `usb_midi` sends. The program does not open a USB device. A bare integer is ambiguous between the MIDI 1.0 and MIDI 2.0 overloads; the header now says to cast it.

`jam -q midi2test` exited 0 on 3 Nov 2026 at 08:49 Europe/Amsterdam. `jam -q @r5-raw` on 3 Nov 2026 at 08:54 Europe/Amsterdam exited 0 and updated 1795 targets. `haiku.hpkg` contains `midi2test`. The raw image stores that package; `package_daemon` publishes `/system/bin/midi2test` at boot. Jam also printed `package mesa_swpipe not available`, `package mawk not available`, and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox started from this image on 3 Nov 2026 at 08:57 Europe/Amsterdam. In the guest Terminal, `midi2test` printed `ok` for every check and `midi2test: all checks passed` on 3 Nov 2026 at 08:59 Europe/Amsterdam. That covers the helpers and a local producer sprayed into a local consumer through `midi_server`. No USB MIDI device was attached.

### MIDI 2.0 UMP and 16-bit velocity

`kits/midi2` can build and parse a Universal MIDI Packet without a new kit. `SprayNoteOn(channel, note, uchar)` and `SprayControlChange(channel, controller, uchar)` still send a MIDI 1.0 byte message. The new overloads take `uint16` velocity and `uint32` controller value and send one MIDI 2.0 channel-voice packet (message type 0x4, two 32-bit words). `SprayUMP` sends one packet of 1, 2, or 4 words when the count matches the message type. The methods are not virtual: the existing spray calls are not virtual, and a new virtual would move the vtable of a subclass that was compiled earlier.

The bytes after the roster header are `B_MIDI2_UMP_MAGIC`, the word count, and the words. `BMidiLocalConsumer::Data` turns a MIDI 2.0 note or controller into the existing 7-bit `NoteOn` / `ControlChange` (top 7 bits). An application that wants the full value overrides `Data`, calls `midi2_ump_from_payload`, and does not call the base for that buffer. `midi_server` sends that payload with `B_MIDI_WRITE_UMP` instead of `write()`.

`usb_midi` reads the class-specific MIDI header. Below version 2.0 the endpoint stays on USB MIDI 1.0 CIN packets. A type 0x4 packet is then the 7-bit note or controller in one CIN packet, so a current interface still plays. Version 2.0 or newer carries UMP words on the bulk endpoint. A MIDI 1.0 `write()` on that endpoint becomes one type 0x1 or type 0x2 word. SysEx on a version 2.0 endpoint returns `B_UNSUPPORTED`. The group nibble is the cable of the open port. Incoming UMP is parsed back into MIDI 1.0 bytes for the existing reader, so the 16-bit value is not kept on the way in.

No USB MIDI device was attached. Property Exchange and Profiles are not implemented.

`jam -q libmidi2.so libmidi.so usb_midi midi_server` exited 0 on 3 Nov 2026 at 01:13 Europe/Amsterdam. `libmidi.so` still compiled against the new overloads. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. The running VirtualBox image was not rebuilt.

### Latency file and mixer gain

Build 10041 created `~/config/settings/kernel/drivers` and still did not create `hda.settings`. The prefs built that path with `BPath` / `create_directory`, which walk a `BEntry`. The directory was left behind and the file was not. The save now uses `find_directory` into a string, `mkdir`, `chmod 0755`, and `open`. A failure alert includes that path and `strerror`. The same text is written to `usb_audio`.

The mixer scaled a stereo gain by the average of the two channels. With both channels at 0 that divides by zero and stores NaN. A slider that starts from silence now sets both channels to the new level. This is the code path behind the mixer-volume crash (Haiku #18981, GitHub #3347). It is not proven to be the whole crash.

`multi_audio` called `BufferExchange` in a loop and ignored an error. A driver that returns at once then uses a whole CPU (Haiku #16057, GitHub #2250). An error now waits 20 ms before the next try. A successful exchange is unchanged.

Hardware-specific "no sound on this laptop" tickets were not changed. Guest syslog was not read.

`jam -q Media mixer.media_addon hmulti_audio.media_addon` exited 0 before the image. `MediaViews.o`, `AudioMixer.o`, `MultiAudioNode.o`, and `libbe.so` linked. `jam -q @r5-raw` on 3 Nov 2026 at 00:48 Europe/Amsterdam exited 0 and updated 1743 targets. `distro/BUILD` is 10042. What's new is "Latency file". The header date is "3 Nov 2026, 00:45". Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox started from this image on 3 Nov 2026 at 00:50 Europe/Amsterdam. The Latency menu was not opened from here.

### Media preferences quit double-free

Closing Media after changing a popup (audio output, or the HD Audio sample rate) stopped the program. The debugger showed `bogus pointer (double free)` in `BLooper::SetCommonFilterList`, called from `MediaWindow::~MediaWindow`. `BMenuField::MouseDown` puts a filter on the window. `MouseUp` removes it. Quitting while that menu is still tracking skips `MouseUp`. `~BMenuField` deleted the filter, then `~BLooper` deleted it again. The filter is now removed in `DetachedFromWindow` before the field is deleted.

The destructor also called `StartWatching` for `B_MEDIA_SERVER_QUIT` where it should stop. Both watches are now stopped, and a missing roster is ignored.

The guest syslog is inside the virtual machine. This host cannot read it: there are no Guest Additions, and COM1 is the clipboard pipe. `hda.settings` was not created. A failed save only printed to stderr, which Deskbar does not show. The directory is now created as `kernel` then `drivers`, the file is written with `open`, and a failed save opens an alert. After a save the line under the menu says to restart media services. `buffer length` is printed only when HD Audio sets the stream up again, which is that restart, or the next time sound starts.

`jam -q Media` exited 0 on 3 Nov 2026 at 00:21 Europe/Amsterdam. `distro/BUILD` is 10041. What's new is "Media closes". `jam -q @r5-raw` on 3 Nov 2026 at 00:24 Europe/Amsterdam exited 0 and updated 1731 targets. `libbe.so` and Media were linked at 00:21 and went into that image. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox started from this image on 3 Nov 2026 at 00:26 Europe/Amsterdam. The guest syslog was not read. The Latency menu was not opened from here.

### Audio latency choice

Media preferences, Audio settings, has a Latency menu. Normal leaves the sound-card buffer alone. Low latency writes 256 frames. Pro audio writes 128 frames. The choice is stored in the user driver settings `kernel/drivers/hda.settings` and `kernel/drivers/usb_audio` (`play_buffer_frames` and `record_buffer_frames`). Restart media services closes the device so the next open picks it up.

HDA already read those keys on open and used them instead of `default_buffer_length_for_rate` (2048 frames at 48 kHz, about 42.7 ms). 256 frames is about 5.3 ms. 128 frames is about 2.7 ms. The buffer count stays 2. syslog prints `hda: sample size … buffer length …` when the stream is set up.

USB audio ignored that file. It now reads the same keys when it lays out isochronous buffers. A 1 ms USB packet does not divide 256 or 128 at 48 kHz, so the driver rounds up to a whole packet (288 or 144 frames). The normal path is unchanged: 2048 samples times two buffers, then rounded to a page. syslog prints `usb_audio: play buffer N frames (setting M)`. No USB device was attached here.

Packed 24-bit was already in the previous build. `usb_audio` accepts a 3-byte subframe, and `hmulti_audio` writes three bytes when the channel stride is not a multiple of 4. That path was not changed.

`jam -q Media usb_audio` exited 0 on 2 Nov 2026 at 23:55 Europe/Amsterdam. `distro/BUILD` is 10040. What's new is "Shorter sound buffers". `jam -q @r5-raw` on 2 Nov 2026 at 23:58 Europe/Amsterdam exited 0 and updated 1237 targets. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox started a new VDI from this image on 2 Nov 2026 at 23:59 Europe/Amsterdam. The Latency menu was not opened from here. No loopback was measured.

### Mixer resampling uses cubic Hermite

The mixer’s high-quality resampler joined two samples with a straight line. That rolls the highs off well below the Nyquist frequency (Haiku #9438). It now uses four neighbours (Catmull-Rom). The same-rate path is still a copy. Drop/repeat samples is unchanged. The preference line says cubic interpolation.

The first image crashed on that copy. After the samples were written, the tail was read from the pointer that had already walked off the end of the buffer. A 48 kHz MP3 into the 48 kHz mixer takes this path, so MediaPlayer hit a segment violation in `AudioMixer control` (`kernel<float, float, …>`, `movss (%rsi,%r8,1)`). The tail is now indexed from the start of the buffer.

`jam -q mixer.media_addon` exited 0 on 2 Nov 2026 at 23:22 Europe/Amsterdam. `distro/BUILD` is 10039. What's new is "Clearer audio". `jam -q @r5-raw` on 2 Nov 2026 at 23:31 Europe/Amsterdam exited 0 and updated 1234 targets. AboutSystem was relinked. The mixer add-on was already linked at 23:22 and went into the rebuilt `haiku.hpkg`. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox started a new VDI from this image on 2 Nov 2026 at 23:33 Europe/Amsterdam. Playing a 48 kHz MP3 opened the debugger, as described above.

`jam -q @r5-raw` on 2 Nov 2026 at 23:40 Europe/Amsterdam exited 0 and updated 1232 targets, including `Interpolate.o`. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox started a new VDI from this image on 2 Nov 2026 at 23:41 Europe/Amsterdam. The MP3 was not played again from here.

### Audio tickets: time source, hot-plug, packed 24-bit, mixer latency

`BTimeSource` no longer enters the debugger when a performance or real time span is too wide for a float. The scale uses double (Haiku #20307). A finished notification sound deletes its player, which disconnects and releases the mixer (Haiku #16739). Changing a sound-card rate no longer divides by zero in `hmulti_audio` (Haiku #19978). Packed 24-bit samples are written and read as 3 bytes when the channel stride is not a multiple of 4, and `usb_audio` accepts that subframe size again (Haiku #20267).

`multi_audio` watches `/dev/audio/hmulti` and publishes a new device. The add-on server instantiates that physical node and asks the media server to rescan. A dead default output is dropped, and a failed disconnect does not block the next connection (Haiku #12776, #12777).

The system mixer no longer adds every late buffer on top of the last one, up to 150 ms. Its published latency is one buffer plus the current lateness, and a smaller notice gives half of the extra back. The wildcard format is 48 kHz instead of 96 kHz (Haiku #10142, #9438). That image still used the linear resampler. Cubic Hermite is the section above.

Not changed: USB audio KDL and EHCI isochronous locks (#18320, #18842, #18994, #18995, #19472), UAC2 headers, and more than two USB channels. No loopback was measured.

`jam -q` of `libmedia.so`, `media_addon_server`, `usb_audio`, `hmulti_audio.media_addon`, `mixer.media_addon`, and `media_server` exited 0 on 2 Nov 2026 at 23:05 Europe/Amsterdam. `jam -q @r5-raw` on 2 Nov 2026 at 23:09 Europe/Amsterdam exited 0 and updated 1212 targets. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. No loopback was measured. VirtualBox is started from this image afterwards.

### Fonts and Look and Feel taken from the Appearance preference

The first Settings pages for fonts and look drew only the lower box. The font rows, the decorator, the control look, and the scroll-bar arrows were not on the page. Those modules, and `AppearanceModule.cpp`, are removed. The two pages are built again from the Appearance preference (`FontView`, `FontSelectionView`, `AntialiasingSettingsView`, `LookAndFeelSettingsView`, `FakeScrollBar`, `ColorsView`). Those files keep the Haiku MIT copyright. Antialiasing is a box on Fonts. Colors is a box on Look and Feel. A change still posts the preference's update message to the page, which applies it at once.

Sign in says Welcome to R5. The first-start screen says Welcome to R5 Operating System, Try R5, Install R5, and Quit R5. What's new headings start with `R5`, not `R5OS`. The Wi-Fi hint says R5 remembers the network. The AirPlay credit line is R5 AirPlay.

`distro/BUILD` stays 10038. `jam -q settings_fonts settings_look` exited 0. About, Login, and FirstBootPrompt linked. `jam -q @r5-raw` on 2 Nov 2026 at 22:40 Europe/Amsterdam exited 0 and updated 1155 targets. Jam also printed `package mesa_swpipe not available` and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox is started from this image afterwards. The pages were not opened from here.

### About R5, disk name, and separate font and look pages

The Deskbar leaf item and the About window title are About R5. The logo page shows R5 Operating System, then Version plus the version and build, then the ABI line. Credits uses that same name as its heading. The sentence under it says R5 is based on Haiku. The boot volume label is R5.

Settings no longer has an Appearance page or tabs. Personalization has Fonts and Look and Feel. Fonts is the four font rows from the separate Appearance program, with Antialiasing in a box under them. Look and Feel is the decorator, control look, and arrow style, with Colors in a box under them. A change is applied at once. Revert and Defaults stay the window buttons. The separate Appearance program stays installed.

`distro/BUILD` stays 10038. `jam -q settings_fonts settings_look` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 22:18 Europe/Amsterdam exited 0 and updated 1137 targets. Jam also printed `package mesa_swpipe not available`, `package mawk not available`, and the usual `bios_ia32` and `pxe_ia32` lines. VirtualBox is started from this image afterwards. The new pages and About were not opened from here.

### Desktop picture

The artwork folder shipped two Haiku logo pictures, and the Desktop folder had no picture of its own. The desktop now uses `r5-wallpaper.jpg`, an original picture contributed to R5OS under GPL-3.0-or-later. The placement is scale to fit (mode 2): the picture fills the screen and keeps its proportions. Those two Haiku logo files are no longer installed. The picture files stay in the Haiku tree. They are just not copied into this image.

The attribute is on the administrator Desktop folder in the image. A home created later does not get it until that folder is given the same attribute.

`distro/BUILD` stays 10038. `jam -q @r5-raw` on 2 Nov 2026 at 21:43 Europe/Amsterdam exited 0 and updated 1109 targets. The staged artwork directory contains only `r5-wallpaper.jpg`. VirtualBox is started from this image afterwards. The desktop was not seen from here.

### Appearance body and workspace fields

The previous layout pass still left Appearance as four tabs over an empty page. `BTabView` kept its page body at the height it had before the scroller gave the page a real size. The tab view now sets that body to the area under the tabs after its own layout. The font size field keeps a single-line maximum, and the preview takes its colors from the page, the same way the separate Appearance program does.

Workspace columns and rows grew into two large boxes. The row under Workspaces was taking the spare height of that box, and a full-height alignment then stretched each field. The fields stay on one line. Spare height sits under them.

A box title lost its bold face when the plain-font walk compared `Face()`. That flag does not survive `SetFont`. The walk now matches family, style, and size, and it leaves a view named `box title` alone.

`distro/BUILD` stays 10038. `jam -q Settings` exited 0 and updated 18 targets. `jam -q settings_appearance` exited 0 and updated 2 targets. `jam -q @r5-raw` on 2 Nov 2026 exited 0 and updated 1127 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mesa_swpipe not available`, plus the usual `bios_ia32` and `pxe_ia32` lines. `scripts/jam-r5-raw.sh` was not used: from this shell it stops on carriage returns, so the About stamp was not rewritten and is still the 20:22 stamp. The image file is `generated.x86_64/r5-os.image`. VirtualBox was not started. The tabs, the workspace fields, and a box title were not opened.

### Settings audit after the empty Appearance tabs

Opening Appearance showed the four tabs and an empty page. The page scroller sizes its page by hand. A resize during that layout does not lay the page out again, so a tab body stayed at zero height. The scroller now lays the page out after it places it. A hidden tab lays itself out when it is shown.

Manrope was applied to every child, including a box title that had already been set bold. Enable notifications and Enable virtual memory lost that face the same way. The walk now leaves the bold face and the title face as they were set.

Display Apply called `BScreen::SetMode` on the window thread and again from a second thread after 12 seconds, and the first call stored the mode as the boot mode. Choosing 1024x768 froze the desktop, Settings stopped in the kernel debugger (`bogus pointer` while freeing the window), and a later start could come up in that mode. The trial mode is no longer the boot mode. Keep writes it. Undo and the 12 second timeout put the previous picture back on the window thread. There is no second thread.

`distro/BUILD` stays 10038. `jam -q Settings` exited 0 and updated 18 targets. `jam -q settings_appearance` exited 0 and updated 2 targets. `jam -q @r5-raw` on 2 Nov 2026 at 20:22 Europe/Amsterdam exited 0 and updated 1139 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available` and `package mesa_swpipe not available`, plus the usual `bios_ia32` and `pxe_ia32` lines. The package script failed on a `bash\r` shebang. Running it after stripping the carriage return printed `mesa_packages_ok`. About shows build 10038. The image stamp is `2 Nov 2026, 20:22`. This image replaces the 20:01 image. VirtualBox is started from this image afterwards. The desktop was not seen from here. The tabs and a resolution change were not tried from here.

### Appearance page

The Appearance item opened a small sample checkbox and a button for the separate program. Colors and fonts was a second list item that launched that same program. Appearance is now the page. The subtitle is "Personalize how the system looks". The tabs are Fonts, Colors, Look and feel, and Antialiasing. A change is applied at once, through the existing font, color, decorator, control look, scrollbar, and antialiasing calls. Revert and Defaults are the window buttons. The page does not write its own settings file. The separate Appearance program stays installed. Colors and fonts is no longer a list item, because this page was asked for in its place. Information stays first under System, the other pages stay alphabetical, and the five existing descriptions are unchanged.

A chosen font was written, then the menu was filled again from `be_plain_font` before that copy had changed, so Plain snapped back and the other rows kept a menu mark that did not match the preview. The row now keeps the choice it applied. The preview uses the panel color and the width of the old preview, so it is no longer a white field. Size keeps its number. The font menu stays a menu. Look and feel selects a decorator by its list index. The earlier call looked the decorator up by a name that search does not use, so the choice did not stick.

`distro/BUILD` stays 10038. `jam -q settings_appearance` for this fix exited 0 and updated 2 targets. `jam -q @r5-raw` on 2 Nov 2026 at 20:01 Europe/Amsterdam exited 0 and updated 1155 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available` and `package mesa_swpipe not available`, plus the usual `bios_ia32` and `pxe_ia32` lines. The package script in the image script failed again on a `bash\r` shebang. Running it after stripping the carriage return printed `mesa_packages_ok`. About shows build 10038. The image stamp is `2 Nov 2026, 20:01`. This image replaces the 19:29 image. VirtualBox is started from this image afterwards. The desktop was not seen from here. The four tabs were not opened from here.

The first image for this page was `2 Nov 2026, 19:29`. `jam -q Settings` then exited 0 and updated 18 targets. The first `settings_appearance` compile failed: the font call wanted a writable family and style, `get_font_style` could not choose a flags pointer, and `AppearanceModule` was used before it was named. Those were fixed before that image. That image is the one where the font rows, the white preview, the missing size number, and Look and feel were seen.

### Information stays first

The Settings list followed registration order, so Information sat at the bottom of System. Information is now first under System. Every other page, in every category, is alphabetical by name. The same order is used for the cards on a category page. The card line and the subtitle are the page description.

Those descriptions are shorter. Information is "View system details". Virtual memory is "Extra memory stored on disk". Wallpaper is "Set the background of your desktop". Desktop and Deskbar is "Adjust desktop and Deskbar settings". Notifications is "Manage alerts and notifications".

This was written earlier on `cursor/settings-list` and never merged. Display had already taken build 10036, so this lands as 10037 on top of that page. The Display page, the bold box titles, and `libr5ui.so` stay. The order and those five lines stay as they are until the user explicitly asks to change them. Another Settings task does not include reordering the list or rewriting the lines.

`distro/BUILD` is 10037. `jam -q Settings` exited 0 and updated 22 targets. `jam -q @r5-raw` on 2 Nov 2026 at 18:52 Europe/Amsterdam exited 0 and updated 1141 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available` and `package mesa_swpipe not available`, plus the usual `bios_ia32` and `pxe_ia32` lines. About shows build 10037. The image stamp is `2 Nov 2026, 18:52`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The list was not opened from here.

### Display page and libr5ui.so

The sidebar item Display opened the separate Screen program. Display is now a page under System. It reads the mode list from `BScreen` and sets a mode with `BScreen::SetMode`, the same call Screen uses. The separate Screen program stays installed. The page requires an administrator. Resolution, colors, and refresh stay on the menus until Apply. Apply asks to keep the picture. A thread restores the previous mode after 12 seconds if neither button was used. Workspace columns and rows call `BPrivate::set_workspaces_layout` immediately. Revert puts back the mode and the workspace layout from when the page was opened. Brightness, combined displays, and the VESA boot file are not on this page.

The screen frame that Notifications and Desktop and Deskbar each drew is now `r5_screen_draw()` and `r5_screen_caption()` in `libr5ui.so`. Those two pages call it. Display uses it for the picture and the dpi line. `libbe` is unchanged. A program that does not link `libr5ui.so` is unchanged. The contract is `docs/LIBR5.md`.

The closed Resolution and Colors menus kept the names `resolution` and `colors`. The marked item is copied onto the menu label after the menu field is attached, and again when the choice changes. If the current mode is missing from the list, the label is still the size or the bits per pixel. Refresh uses the same `%g` text as Screen, then ` Hz`. The number still comes from the mode timing (`pixel_clock` over the totals). On this VirtualBox mode that timing is 0.1 Hz in Screen as well. Workspace columns and rows sit in a group layout, and the text field does not grow, so the plus and minus buttons stay the spinner's own size.

Box titles in ordinary text are bold: the screen size (or Display), Workspaces, Applications, Menu, Window, Preview, Device, and R5 Operating System. Enable notifications and Enable virtual memory are bold because they are the box title. A menu on the box border stays plain.

`distro/BUILD` stays 10036. `jam -q Settings` for these fixes exited 0 and updated 18 targets. `jam -q @r5-raw` on 2 Nov 2026 at 18:45 Europe/Amsterdam exited 0 and updated 1141 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available` and `package mesa_swpipe not available`, plus the usual `bios_ia32` and `pxe_ia32` lines. About shows build 10036. The image stamp is `2 Nov 2026, 18:45`. This image replaces the 18:13 image. VirtualBox is started from this image afterwards. The desktop was not seen from here. The pages were not opened from here. The first Settings compile failed because `BStringView` was only a name in the files that pass it to `BBox::SetLabel`. Including `StringView.h` fixed that, and the next compile exited 0. The earlier Display compile failed because `register_display_page` used `SettingsManager` without including its header. A second apply duplicated the `r5icons` and `r5ui` Jam includes. The scripts now look for their own `SubInclude` line, and the extra lines were removed.

### Settings opens narrower

The list and Search were 248 wide, and a home card was at least 300. On a 1024-wide screen the window opened at 1100, so Defaults sat past the right edge. The list and Search are now 200. A home card is at least 280. The page area's minimum is 740. The window opens at 1030 by 610, and the shortest size is 910 by 560. On a 1024-wide screen the frame is still 6 pixels wider than the display. A first cut used 198 and 290. Those widths were changed to 200 and 280 before this image was looked at.

VirtualBox guest resize for a standard account is [#4055](https://github.com/r5-operating-system/r5os/issues/4055). It is not changed here.

`distro/BUILD` is 10035. `jam -q Settings` for the 200 and 280 widths exited 0 and updated 17 targets. `jam -q @r5-raw` on 2 Nov 2026 at 17:30 Europe/Amsterdam exited 0 and updated 1138 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available` and `package mesa_swpipe not available`, plus the usual `bios_ia32` and `pxe_ia32` lines. About shows build 10035. The image stamp is `2 Nov 2026, 17:30`. An earlier image at 17:22 used 198 and 290. This image replaces it. VirtualBox is started from this image afterwards. The desktop was not seen from here. The window width was not measured from here.

### Settings lock and Virtual memory

`libr5icons.so` gains `R5_ICON_UNLOCKED` (5) and `R5_ICON_LOCKED` (6), plus `r5_button_set_lock()`. The pictures are unmodified HVIF of Haiku `Action_Login` and `Action_Logout`. The bytes stay MIT in `distro/icons/lock_icons.inc`. The call is additive. Old programs that already link the library keep working.

Settings puts that button between Home and Revert. Closed means a `RequiresAdmin()` page is gray and `SaveSettings()` is not called. Open asks Login for an administrator name and password, the same grant the old preferences use, and one open lock covers every such page. An administrator account starts open. Clicking the open lock closes the grant again. The password is not logged. Lists still scroll. Back, Home, Search, and the sidebar stay usable.

Virtual memory is a System page. It reads and writes `/boot/system/settings/kernel/drivers/virtual_memory` in the kernel's existing text (`vm`, `swap_auto`, `swap_size`, and the four volume fields). A missing file uses swap on, automatic size from the installed memory, and the boot volume. Turning swap off asks first. The separate VirtualMemory program stays installed. A written change takes effect on the next start.

`distro/BUILD` is 10034. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 16:51 Europe/Amsterdam exited 0 and updated 1141 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10034. The image stamp is `2 Nov 2026, 16:51`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. The page was not clicked from here.

### The Notifications boxes match in height

Enable notifications was taller than Applications, because the boxes stayed top-aligned and only as tall as their contents. Both now use the full height of that row. The sliders, the screen picture, the list, and Mute stay at the top of their box. The extra space is below them, so the two frames end on the same line.

`distro/BUILD` is 10033. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 16:12 Europe/Amsterdam exited 0 and updated 1141 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10033. The image stamp is `2 Nov 2026, 16:12`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. The page was not clicked from here.

### Notifications and Wallpaper sit side by side

Enable notifications and Applications were stacked, so Notifications was taller than the area under the subtitle. They now share one row, top aligned, the same way Desktop and Deskbar puts Applications and Menu next to each other. The screen picture stays 200 by 148. The application list keeps a minimum width of 220. Both fit in the 1100-wide window, so that page no longer needs a scrollbar.

Wallpaper already used one row. The preview column was on the left. It is now on the right, and the workspace menu, picture, placement, outline, and color are on the left. The strut that lines the two box borders up still follows the workspace-menu label.

`distro/BUILD` is 10032. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 15:45 Europe/Amsterdam exited 0 and updated 1141 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10032. The image stamp is `2 Nov 2026, 15:45`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. The page was not clicked from here.

### Notifications default to the lower right, and Deskbar fits

A missing notification position, and Defaults, use the lower right (`B_FOLLOW_BOTTOM | B_FOLLOW_RIGHT`). Follow Deskbar stays a choice on the screen picture. The server constant `kDefaultNotificationPosition` matches that, so a new file and the old preferences program use the same place.

Desktop and Deskbar lays Applications and Menu in one row. Window is under that row. The page was taller than the area under the subtitle, so the scrollbar was showing.

`distro/BUILD` is 10031. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 15:34 Europe/Amsterdam exited 0 and updated 1742 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10031. The image stamp is `2 Nov 2026, 15:34`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. The page was not clicked from here.

### The notification example can be saved

Build 10029 still reported `Permission denied` and showed no example. The image creates `/boot/home/config/settings` as root, mode 0755, the same way it creates `config/cache`. The signed-in user cannot create `settings/system` there. The example is sent only after the write succeeds, so the alert was the only result.

`r5-desktop` now gives `config`, `config/settings`, and `config/settings/system` to the session user and mode 0700 before it drops uid. That is the same moment it already fixes `config/cache`. The notification server re-reads the file when a notification arrives, so the example uses the place just written.

`distro/BUILD` is 10030. `jam -q @r5-raw` on 2 Nov 2026 at 15:26 Europe/Amsterdam exited 0 and updated 1165 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10030. The image stamp is `2 Nov 2026, 15:26`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. The page was not clicked from here.

### Notification position is a screen, and the save is writable

Changing position in Settings reported `Permission denied`. The notification server is `launch_daemon` service `x-vnd.Haiku-notification_server`, so it runs as uid 0. `get_user_home_path` for uid 0 is `/boot/home`. The server created `settings/system` and the notifications file there. The signed-in account is uid ≥ 1000 and could not replace that file. The old preferences program then showed its save error and still posted the sample, because the sample was sent after a failed write.

The server now only reads the file. It watches the settings directory until the file exists, then watches the file. It does not create either. Settings and the old program create the directory as the signed-in user. The old program posts the sample only after the write succeeds.

Position is no longer a menu. The page draws a screen, the same kind of picture as Desktop and Deskbar. The four corners place the message there. The bar on the screen is the running Deskbar, and choosing it stores Follow Deskbar. Width, timeout, and that picture still send one sample after a successful write.

`distro/BUILD` is 10029. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 15:14 Europe/Amsterdam exited 0 and updated 1150 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10029. The image stamp is `2 Nov 2026, 15:14`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. The page was not clicked from here.

### Notifications is a Settings page

Settings adds Notifications under System. The home card for System now says display, sound, notifications, and this computer. The card on the System category is the page description. The icon signature is `application/x-vnd.Haiku-Notifications`.

The page writes `~/config/settings/system/notifications` as soon as a value changes. That flattened `BMessage` is the file the notification server already watches. There is no second copy under `r5-settings`. `settings/system` is created first. `B_CREATE_FILE` does not create that parent, and the old program reported the failure as "It's possible you are running out of disk space." The alert now includes `strerror`. An applications list that is missing from the file is a valid empty list. Build 10028 also had the notification server create that directory. That was wrong: the server is uid 0, so the signed-in user could not write the file. Build 10029 removes that create.

Width, timeout, and position send one sample (`NotificationsSample`) after a successful write. Enable and mute do not. Defaults restores notifications on, a timeout of 10 seconds, a width of 300, and Follow Deskbar. It does not clear the application list, and it keeps a stored icon size. Revert restores the snapshot from when the page was opened, including that list. The separate Notifications program stays installed. The field names match the server: `auto-start`, `timeout`, `width`, `icon size`, `notification position`, and `app_usage` blobs of type `'ipau'`.

`distro/BUILD` is 10028. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 14:47 Europe/Amsterdam exited 0 and updated 1152 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10028. The image stamp is `2 Nov 2026, 14:47`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. The page was not clicked from here.

### Settings applies a change immediately

The bottom row is Back, Home, Revert, and Defaults. Save is gone. `NotifyChanged()` makes the window call `SaveSettings()`. Revert restores the snapshot from when the page was opened and writes that again. Defaults calls `ApplyDefaults()`. Only Desktop and Deskbar reports `CanApplyDefaults()`. The Settings module API is version 2 because those two methods were added at the end of `SettingsModule`. An add-on built for version 1 is not loaded.

A page taller than the area under the subtitle sits in a scroller. The scrollbar is shown only when the page is taller than that area. The list, the title, and the bottom row stay put.

Desktop and Deskbar no longer has its own Defaults button. The icon-size slider and the application checkboxes message Deskbar while you edit them, as do the other controls on that page. "Expand new applications" is indented 20 pixels. The old indent used `B_USE_DEFAULT_SPACING * 2`, and that constant is -1002, so the strut pushed the checkbox across the box. Where the bar sits is a screen picture: edges for top and bottom, corners for the four sides, and the middle of a top side for the expanded list. Information's Copy buttons target the page. They had been targeted at the window, so the view never saw the click. The clipboard text includes the trailing NUL.

`distro/BUILD` is 10027. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 14:15 Europe/Amsterdam exited 0 and updated 1141 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10027. The image stamp is `2 Nov 2026, 14:15`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### Desktop and Deskbar is a Settings page

Settings replaces the legacy Deskbar row with a page under Personalization. The name stays Desktop and Deskbar. Save messages the running Deskbar (`application/x-vnd.Be-TSKB`). The page does not write `~/config/settings/deskbar/settings`. Deskbar still writes that file when it quits. Auto-hide is written immediately, which is the behavior Deskbar already had. The clock is not on this page. The separate Deskbar preferences program stays installed.

Sort, Tracker first, expanders, expand new, and hide names are toggles. Save sends one of those messages only when the choice differs from the settings file read when the page loaded. There is no public getter. If the old preferences window changed Deskbar's memory in this session and Deskbar has not quit, that toggle can land on the wrong side. Icon size is absolute (`be:value` times 8, from 16 to 96). Recent counts are absolute. A count of 0 is stored by Deskbar as off. Place and the three window flags come from `BDeskbar` when it is running. Top and bottom stay expanded. Left bottom and right bottom stay collapsed. Show applications is only enabled for left top and right top. Always on top is sent before auto-raise, and auto-raise is not sent while always on top is on. Defaults fills Deskbar's own defaults and waits for Save. Edit in Tracker sends `B_REFS_RECEIVED` for `B_USER_DESKBAR_DIRECTORY`. The count fields use private `BSpinner`, with `UsePrivateHeaders interface` on the Settings Jamfile.

`distro/BUILD` is 10026. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 12:11 Europe/Amsterdam exited 0 and updated 1141 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About shows build 10026. The image stamp is `2 Nov 2026, 12:11`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. The page was not clicked from here.

### libr5icons.so is a system library

The icon helpers are no longer a static archive inside Settings. They are `libr5icons.so`, soname `libr5icons.so`, linked against `libbe.so`. Settings lists that library as `NEEDED`. The regular image and the minimum image both name it in `HaikuImageGetSystemLibs`, so it is installed under `/system/lib` with `libbe.so`. The devel package links it from `develop/lib` when that package is built. The header for programs is `<R5Icons.h>`. `docs/ICONS.md` tells a developer how to include it, how to link it, and which changes break the soname.

The C++ is GPL-3.0-or-later. The four built-in pictures stay Open Tracker HVIF. They are not relicensed, and the calls are not added to `libbe`.

`jam -q Settings` exited 0 and linked `libr5icons.so`. `readelf` shows soname `libr5icons.so` and shows Settings needs `libr5icons.so`. `jam -q @r5-raw` on 2 Nov 2026 at 10:16 Europe/Amsterdam exited 0 and updated 1141 targets. The package copy script for `haiku.hpkg` includes `libr5icons.so`. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About stays build 10025. The image stamp is now `2 Nov 2026, 10:16`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. A minimum image was not built.

### The minimum image includes Settings

`build/jam/images/definitions/minimum` lists `Settings` with the other preferences, and it installs `settings_appearance` with it. The regular image already did. The name of the icon library stays `libr5icons`. This definition was not built into an image from here. The running regular image is unchanged.

### Settings asks a public function for the Back and Home icons

Back and Home no longer read resource ids out of `libtracker.so`. Those ids are private. The pictures are now unmodified Tracker HVIF inside `libr5icons.a`, and Settings calls `r5_button_set_icon()` with `R5_ICON_BACK` and `R5_ICON_HOME`. The buttons stay the same height as Revert and Save, in that order, and they still do not get the wrench.

The same library can draw any other icon. `r5_icon_bitmap()` takes a predefined name: back, forward, up, or home. The numbers 1 to 4 stay fixed. `r5_vector_icon_bitmap()` takes HVIF bytes, `r5_file_icon_bitmap()` takes a path, and `r5_mime_icon_bitmap()` takes a MIME type. Each has a `r5_button_set_*()` call that sizes the button. `docs/ICONS.md` is the contract. `AGENTS.md` says not to open Tracker’s private resources for this.

`jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 09:54 Europe/Amsterdam exited 0 and updated 1140 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About stays build 10025. The image stamp is now `2 Nov 2026, 09:54`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### Back and Home are Tracker icons, and the wrench stays on Settings

The preferences wrench is only for this Settings application and the modules inside it: the page icon and the home cards. About R5 is not a settings module and does not get the wrench.

Back and Home on the bottom row are now buttons that draw Tracker's back arrow (`R_ResBackNav`) and home-directory icon (`R_HomeDirIcon`) from `libtracker`. They are the same height as Revert and Save. The order is Back, Home, Revert, Save. Those two icons do not get the wrench. `AGENTS.md` says so.

`jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 09:40 Europe/Amsterdam exited 0 and updated 1140 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About stays build 10025. The image stamp is now `2 Nov 2026, 09:40`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### Settings icons wear the preferences wrench

Every icon in Settings, on the page and on the home cards, gets the Haiku preferences wrench drawn on top. The wrench is the unmodified Haiku file `data/artwork/icons/Overlay_prefs`, MIT, copied to `distro/settings/overlay-prefs.hvif` and stored in the Settings resources as `prefs-overlay`. `AGENTS.md` requires that overlay. A page icon is not drawn without it.

`jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 09:29 Europe/Amsterdam exited 0 and updated 1140 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About stays build 10025. The image stamp is now `2 Nov 2026, 09:29`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### The Settings frame stays put, and each page has an icon

The list, the title block, the icon at the right of that block, and the bottom row (Search, Home, Back, Revert, Save) are fixed. `AGENTS.md` says not to move them. A page only changes the area under the subtitle. Each page loads the icon of its program. Home uses the Preferences folder icon. Information uses the About icon. A page without a signature in `module_icon()` shows an empty slot of the same size.

Information labels are left-aligned. Copy sits under the rows of its box.

`jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 08:36 Europe/Amsterdam exited 0 and updated 1140 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About stays build 10025. The image stamp is now `2 Nov 2026, 08:36`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### Information is a Settings page, and the list stays beside the title

The list now starts at the top of the window, under the tab, and runs down to Search. The title and the subtitle sit beside the list. The page is under the subtitle. The window opens at 1100 by 610. That layout is the one to keep.

Information is under System. Device shows the host name, the processor brand from `cpuid` plus the current frequency when the kernel reports it, installed memory, the boot volume (`used of capacity`), the graphics device from `BScreen::GetDeviceInfo`, and the system type (AMD64 on this image). There is no device id in the public system info, so that row is not shown. R5 Operating System shows `2026.1, Development`, build 10025, the image time `2 Nov 2026, 08:24` (Europe/Amsterdam, written into `r5_os_version.h` by the jam script), and the kernel name with the kernel's own build date. Copy puts that box on the clipboard as plain text. The page does not save anything.

`distro/BUILD` is 10025. `jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 08:24 Europe/Amsterdam exited 0 and updated 1140 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About stays in step with this build. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### Settings opens shorter, and the home cards respond to the pointer

The window opened at 680 pixels tall, so Home had a large empty band under the cards and the same empty area in the list. It now opens at 1100 by 510, which is 170 pixels shorter. The shortest height is 480, so a margin stays above the buttons.

The list scrollbar was always drawn. It is hidden, and that column is given back to the list, when every item fits. It comes back when the items are taller than the list.

A category card uses the button look. It lights up under the pointer and looks pressed while the mouse button is down. Releasing the button inside the card opens that page. The card does not stay marked.

`jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 08:13 Europe/Amsterdam exited 0 and updated 1138 targets. The package check printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. About stays build 10024. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### Choosing Image after Workspace still locked Settings

The refresh posted from a menu click runs inside the menu's own loop, while the popup is still tracking. Refresh rebuilt the image menu and freed the item that had just been chosen. The window then ignored clicks, and quitting it was a double free. A menu click now updates the page directly and does not touch the menu that is open. Image items are not removed. A new picture is inserted.

`jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 07:53 Europe/Amsterdam exited 0 and updated 1138 targets. The package check printed `mesa_packages_ok`. About stays build 10024. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### Wallpaper menus overlapped, and choosing one froze Settings

The workspace menu was the label of the right box, and that box also had its own layout, so the Image menu was drawn underneath it. Choosing Current workspace rebuilt the menus while that menu was still open. The window then ignored clicks. Quitting it stopped in the debugger with `double free` in `SettingsWindow::~SettingsWindow`. The menu update is posted after the menu closes. The box keeps a single child below the label, so the label is no longer laid out as content.

The preview grows with the box and keeps the screen's shape. The page title sits above the list and the page. The list and the page share one row, and Search sits with the buttons.

`jam -q Settings` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 07:42 Europe/Amsterdam exited 0 and updated 1138 targets. The package check printed `mesa_packages_ok`. About stays build 10024. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`.

### About names this computer AMD64, and Wallpaper is the Backgrounds page

About still reads the short ABI name from `libbe.so` (Walter on this disk) and puts the target in parentheses. `x86_64` is shown as AMD64. The package ABI is still `x86_64`. The source maps `aarch64` to ARM64 and `riscv64` to RISC-V 64. This image is the AMD64 build, so those two names are not in the About binary.

`distro/BUILD` is 10024. What's new is the section that was missing for Settings, Manrope, and this Wallpaper page. The disk the user had open was still build 10023.

Wallpaper in Settings is that page rewritten to the Backgrounds layout: a preview, the workspace menu (current, all, the default folder, another folder, and recent folders), the image menu, Manual / Center / Scale to fit / Tile, the icon-label outline, and the color cells. Save writes `be:bgndimginfo`. On the desktop it also sets the desktop color. Tracker is told to restore the picture. The current workspace keeps the other workspace records. All workspaces replaces that list with one record. Center and Scale to fit apply to the desktop. The Backgrounds program is still installed and is not a button on this page. Revert and Apply are the Settings buttons. Dragging the preview in Manual updates X and Y.

On the 23:41 image the user again saw no desktop icons, and only on the first boot. This session did not see that desktop. A first boot can sit in `package_daemon`, and the icons can stay missing until a guest restart.

`jam -q Settings` exited 0. `jam -q AboutSystem` exited 0. `jam -q @r5-raw` on 2 Nov 2026 at 00:23 Europe/Amsterdam exited 0 and updated 1137 targets. `install-mesa-packages.sh` did not start from that jam script because its shebang is CRLF; the same check run afterwards printed `mesa_packages_ok`. Jam also printed `package mawk not available`, plus the usual `mesa_swpipe`, `bios_ia32`, and `pxe_ia32` lines. `haiku.hpkg` contains this `Settings` and the existing `Backgrounds`. The About binary contains `AMD64` and `Build 10024`. VirtualBox is started from this image afterwards. The desktop was not seen from here.

### About licenses use one block per component

The Licenses tab text is `distro/about/licenses.txt`. Each component is a heading (`# Name`), one sentence, a `License:` line, and a `Source:` URL. About draws the heading in the bold face and makes the URL after `Source: ` a link. The window title stays About R5OS. Not rebuilt into an image in this change, and not checked on a booted screen.

### Manrope is the UI font, and Wallpaper is a Settings page

The plain and bold system fonts are Manrope Regular and Bold when no font settings have been saved. The fixed font stays Noto Sans Mono, so Terminal is unchanged. Noto Sans is the fallback if Manrope is missing. The files are the unmodified static fonts, also installed in `data/fonts/ttfonts`. `distro/app_server/ServerConfig.h` is copied over the Haiku header. It keeps the Haiku MIT notice.

Wallpaper is a page in Settings instead of a button that only opens Backgrounds. Save writes `be:bgndimginfo` on the Desktop folder, the same attribute Backgrounds writes, and sends `B_RESTORE_BACKGROUND_IMAGE` to Tracker. That one picture is used on every workspace. A saved per-workspace list is replaced. Desktop color, a different picture per workspace, and folder backgrounds stay in the existing Backgrounds program, opened from "More wallpaper options".

`jam -q Settings` exited 0. `jam -q @r5-raw` on 1 Nov 2026 at 23:41 Europe/Amsterdam exited 0 and updated 1170 targets. The package check printed `mesa_packages_ok`. `app_server` contains the string Manrope. `haiku.hpkg` has `data/fonts/ttfonts/manrope-regular.ttf` and `manrope-bold.ttf`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. About stays build 10023. A home folder that already saved a font still uses that saved font.

### Settings categories are cards, and Settings uses Manrope

A category page repeated its summary under the title and stacked a button for each page. The summary stays in the title. Personalization, System, Devices, Network, and Accounts use the same cards as Home, with the existing preference icon on the left. Home is the first button on the bottom row, before Back, Revert, and Save. Search stays under the list.

The page title is Manrope Bold, eight points above the bold system size. Every other label in Settings uses Manrope Regular or Bold. The files are the unmodified static fonts, loaded with `BFont::LoadFont` from `/boot/system/data/settings/fonts`. If a file does not load, that face stays the system font. The desktop font is not changed. The license is OFL-1.1. Copyright 2018 The Manrope Project Authors. Designed by Mikhail Sharanda. No Reserved Font Name is declared, and the files are not modified.

`jam -q Settings settings_appearance` exited 0. `jam -q @r5-raw` on 1 Nov 2026 at 23:24 Europe/Amsterdam exited 0 and updated 1134 targets. The package check printed `mesa_packages_ok`. `haiku.hpkg` contains `Settings`, `settings_appearance`, and `data/settings/fonts` (`manrope-regular.ttf`, `manrope-bold.ttf`, `OFL.txt`, `FONTLOG.txt`). VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. About stays build 10023.

### Back in Settings freed the previous page twice

Clicking Back stopped Settings in the debugger: `double free` in `BWindow::_task_looper`. The previous page was taken off the stack with `LastItem()`, freed by `RemoveItem()`, and then freed again. It is freed once now. The home page from the 22:53 image is the one the user called good. `jam -q @r5-raw` on 1 Nov 2026 at 22:59 Europe/Amsterdam exited 0 and updated 1145 targets. The package check printed `mesa_packages_ok`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. About stays build 10023.

### Settings window layout from the first boot

The first Settings window was too narrow, and the sidebar grew when a page had a short label, so the list changed width between Home and a page. The list now sits directly under the title tab, at a fixed width, with search underneath. The loose “Settings” label and the breadcrumb are gone. Back sits with Revert and Save. Home cards draw the category’s existing preference icon on the left. The window opens at 1100×680.

Appearance’s checkbox invoked the window, so the mark changed and Save stayed disabled. The checkbox and the legacy Open button now invoke their own page. Save enables after the sample-size mark changes.

`jam -q Settings settings_appearance` then `jam -q @r5-raw` on 1 Nov 2026 at 22:53 Europe/Amsterdam exited 0. The image update was 1133 targets. The package check printed `mesa_packages_ok`. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot can sit in `package_daemon`. About stays build 10023.

### Settings host and one Appearance module

Settings is a new preference window: a sidebar, a search field, home cards, and one content area. Pages come from modules. The first native module is Appearance. It stores `large_sample` in `~/config/settings/r5-settings/appearance` and does not rewrite the Haiku Appearance file. Colors and fonts, Deskbar, wallpaper, display, sound, keyboard, mouse, Bluetooth, printers, network, and Users & Accounts stay their existing programs; Settings only launches them.

The module API is version 1 (`distro/settings/SettingsModule.h`, `distro/settings/ModuleAPI.md`). Add-ons export `settings_api_version` and `instantiate_settings_module`. A different version is not loaded. An administrator page uses `r5_admin_change_allowed` and cannot be saved while that is false. `jam -q Settings settings_appearance` on 1 Nov 2026 at 22:32 Europe/Amsterdam exited 0 and linked both targets. `jam -q @r5-raw` at 22:36 Europe/Amsterdam exited 0 and updated 1145 targets. The package check printed `mesa_packages_ok`. `haiku.hpkg` contains `Settings` and `settings_appearance`. About stays build 10023. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot of this disk can sit in `package_daemon`, and the desktop icons can stay missing until a guest restart.
### Shader-cache error is gone on the 21:48 disk

On the image packed at 21:48 Europe/Amsterdam the user reported that the Mesa shader-cache permission line no longer appears. That disk is the one where `r5-desktop` creates `/boot/home/config/cache` for the session uid before it drops privileges. This session did not run `vulkaninfo` again and did not see the desktop. The device is still llvmpipe on the CPU. About stays build 10023.

### Session user can create the Mesa shader cache

`vulkaninfo` printed `Failed to create /boot/home/config/cache/mesa_shader_cache for shader cache (Permission denied)`. The image creates `/boot/home/config/cache` as root, mode 0755. `r5-desktop` then drops to the session uid, which is not 0, so Mesa cannot create a directory there. Before that drop, `r5-desktop` now creates the cache directory from the account’s home, gives it to that uid and gid, and sets mode 0700. `jam -q r5-desktop` on 1 Nov 2026 at 21:46 Europe/Amsterdam exited 0 and linked `r5-desktop`. `jam -q @r5-raw` at 21:48 Europe/Amsterdam exited 0 and updated 1130 targets. The package check printed `mesa_packages_ok`. `haiku.hpkg` contains that `r5-desktop` (21:46). About stays build 10023. VirtualBox is started from this image afterwards. The desktop was not seen from here. `vulkaninfo` has not been run again. The first boot of this disk can sit in `package_daemon`, and the desktop icons can stay missing until a guest restart.

### vulkaninfo named llvmpipe

On the 21:36 Europe/Amsterdam image the user ran `vulkaninfo --summary` in Terminal. Vulkan instance version 1.4.367. GPU0 was `PHYSICAL_DEVICE_TYPE_CPU`, device name `llvmpipe (LLVM 21.1.8, 256 bits)`, driver `llvmpipe`, driver info `Mesa 25.3.6 (LLVM 21.1.8)`, driver ID `DRIVER_ID_MESA_LLVMPIPE`, apiVersion 1.4.328, driverVersion 25.3.6. That is Lavapipe reporting the software renderer. The word Lavapipe is not the device name. Mesa also printed `Failed to create /boot/home/config/cache/mesa_shader_cache for shader cache (Permission denied)--disabling.` The desktop icons were missing on the first boot of this disk. A guest restart made them visible. This session did not see that desktop. This is not the 5625U GPU.

vkcube and the Vulkan-Tools mock ICD are not part of this result. vkcube draws into a window system this image does not have. The mock ICD is a fake driver for loader tests. The loader already opened Lavapipe.

### Image with vulkaninfo

`jam -q @r5-raw` on 1 Nov 2026 at 21:36 Europe/Amsterdam exited 0 and updated 1130 targets. The package check printed `mesa_packages_ok`, including `vulkan_tools` and the Lavapipe package whose manifest is under `add-ons`. The first jam of this package exited 0 but did not install `vulkan_tools`: the name was missing from the HaikuPorts pin, so jam said the package was not available. About stays build 10023. VirtualBox is started from this image afterwards. The desktop was not seen from here. `vulkaninfo` has not been run. The first boot of this disk can sit in `package_daemon`.

### Lavapipe manifest moved to add-ons

The Haiku Vulkan loader searches `vulkan/icd.d` under the add-ons directories (`find_paths` with `B_FIND_PATH_ADD_ONS_DIRECTORY`). `libvulkan.so.1.4.367` contains the relative path `vulkan/icd.d`. The Lavapipe manifest was in `data/vulkan/icd.d`, which that search does not read. `mesa_lavapipe` now ships `add-ons/vulkan/icd.d/lvp_icd.json`. The library path inside the file is still `/boot/system/lib/libvulkan_lvp.so`. Not on a disk yet. `vulkaninfo` has still not been run.

### vulkaninfo is packed, not run

The next Mesa step is software Vulkan, not the 5625U GPU. Lavapipe is already on the image. `vulkaninfo` from Vulkan-Tools 1.4.367 (Apache-2.0; Khronos, Valve, LunarG, RasterGrid) was cross-compiled with the Haiku g++ on 1 Nov 2026 at 21:19 Europe/Amsterdam and packed as `vulkan_tools`. It links `libstdc++.so.6` and `libroot.so` and loads `libvulkan` at run time. `scripts/build-vulkaninfo.sh` writes `distro/packages/x86_64/vulkan_tools-1.4.367-1-x86_64.hpkg`. The image package list names `vulkan_tools`. That package is not on a disk yet. VirtualBox was left on the locale image. `vulkaninfo` has not printed Lavapipe. This is not GPU acceleration.

### User confirmed the Deskbar clock and Prullenbak

On the 20:58 Europe/Amsterdam image the user selected Dutch (Netherlands) and 24-hour. The Locale preview read 20:01 and the Deskbar clock read 20:01. VBox Share sat beside Trash, not on it. With Nederlands above English, the Trash icon read Prullenbak. Home stayed “home”. QuickTour and VBox Share stayed those names. The Locale window that was already open kept the title “Locale”.

That is the path that worked. Keep it. The preview and the Deskbar clock both call `BTimeFormat` on the formatting country. The country change is broadcast even when `Locale settings` is not written, and `ApplySettings()` puts that message on top of `Refresh()`. The clock pulse does not reload the file. A language change calls `ForceUnloadCatalog()` and rebuilds menus and icon titles. A mounted volume does not restore a saved icon position.

Two earlier disks did not do this. The 19:05 image coerced the pattern generator and the clock stayed “6:07 PM”. The 19:34 image reloaded `Locale settings` on each pulse and the clock stayed “6:54 PM”, because a missing file makes `Refresh()` put en_US back. Do not draw the clock from `BDateTimeFormat` again, and do not `Refresh()` from the pulse.

After Nederlands was moved above English the same boot showed “8:01 PM”, and a minute later “8:02 PM”. The language message does not carry the formatting country. `Refresh()` runs first and can replace the live Dutch conventions with a file that does not have them yet. That flip is not changed on this disk. VirtualBox was left running. It is [#4045](https://github.com/r5-operating-system/r5os/issues/4045).

The same menu was only partly Dutch. Strings in `nl.catkeys` no longer match the Deskbar source (`Show replicants handle`, `About R5OS`, `Shut down…`, `%appname% preferences…`, Lock screen, Log out, Show desktop). Mount is still “Betrek”. That catalog update is [#4044](https://github.com/r5-operating-system/r5os/issues/4044). Neither is on this disk.

### Locale broadcast on the build 10023 image

`jam -q @r5-raw` on 1 Nov 2026 at 20:58 Europe/Amsterdam exited 0 and updated 7865 targets. `haiku.hpkg` was created at 20:57 and the raw image at 20:58. Deskbar (20:42), `libtracker.so` (20:42), and `libbe.so` (20:38) are the binaries from the locale compile and are older than that package, so this image contains them. The package check printed `mesa_packages_ok`: libglvnd 1.7.0, Mesa 25.3.6, `mesa_devel`, Lavapipe, the LLVM 21.1.8 runtime, and the Vulkan loader. No Mesa 22 package. About stays build 10023. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot of this disk can sit in `package_daemon`.

### Locale changes still did not reach Deskbar

The image packed at 19:34 Europe/Amsterdam contained the country-locale pattern and the settings-file pulse. The user booted that disk and, with Dutch (Netherlands) and the 24-hour choice selected, the Deskbar clock still read “6:54 PM” while the Locale preview read 18:51. Moving Nederlands above English did not change menus. Restarting Tracker for translated folder names did not change icon titles, and VBox Share landed on Trash again.

The preview formats from the preflet’s own roster. Deskbar and Tracker only notice a `B_LOCALE_CHANGED` message, and that message was sent only after the settings file was saved. A failed save left the preview updated and every other program on en_US. `Refresh()` then reads the file and, when the file is missing or old, puts en_US back. The clock pulse did that too.

A locale change is now broadcast even when the save fails, and `~/config/settings` is created when the file is written. `BLocaleRoster::ApplySettings()` applies the message after `Refresh()`, so the message wins over a stale file. The Deskbar clock uses `BTimeFormat`, the same call as the preview, instead of the date-time pattern generator. It no longer reloads the settings file on each pulse. Deskbar and Tracker call `ForceUnloadCatalog()` on the locale message. A language change rebuilds Tracker menus and the Deskbar menu, and icon titles are read again. Trash can become Prullenbak from the Dutch catalog. The Dutch catalog still translates the home folder as “home”. QuickTour and VBox Share have no catalog names. The open Locale window keeps the labels it was opened with. A saved icon position on a mounted volume is ignored, so VBox Share is placed in a free cell instead of on Trash.

`jam -q libbe.so` then `jam -q libtracker.so Deskbar` on 1 Nov 2026 exited 0. `libbe.so`, `libtracker.so`, and Deskbar were relinked. The image section above packs those binaries. About stays build 10023.

### Deskbar still showed AM/PM

The image from 19:05 Europe/Amsterdam still drew “6:07 PM” while the Locale preview showed 18:07. The user had Dutch formatting, the 24-hour choice, and Nederlands as the preferred language. The preview is redrawn from the formatting country. The Deskbar pattern generator used the preferred language’s locale, and it can put AM/PM back into an English pattern. `k` was also rewritten to `K`, which is a 0–11 hour, so 18:00 can draw as 6. The clock rebuilt that pattern only when the locale message reached the view.

The generator now uses the formatting country, unless month and day names are taken from the preferred language. A 24-hour choice rewrites `h`, `K`, and `k` to `H` and drops the day-period marker. Each clock pulse reloads `Locale settings` when that file’s time changes, then rebuilds the pattern. `jam -q libbe.so Deskbar` exited 0 and updated 11 targets, including `FormattingConventions.o`, `DateTimeFormat.o`, `libbe.so`, `TimeView.o`, and Deskbar. `jam -q @r5-raw` on 1 Nov 2026 at 19:34 Europe/Amsterdam exited 0 and updated 1720 targets. The package check printed `mesa_packages_ok`: libglvnd 1.7.0, Mesa 25.3.6, `mesa_devel`, Lavapipe, the LLVM 21.1.8 runtime, and the Vulkan loader. No Mesa 22 package. About stays build 10023. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot of this disk can sit in `package_daemon`.

Menus and folder names still come from the catalog loaded at program start. The Locale checkbox for folder names says Deskbar and Tracker need a restart.

### Build 10023 image with the 24-hour clock

`jam -q @r5-raw` on 1 Nov 2026 at 19:05 Europe/Amsterdam exited 0 and updated 2294 targets. `libbe.so` was linked again and packed into the system package. The package check printed `mesa_packages_ok`: libglvnd 1.7.0, Mesa 25.3.6, `mesa_devel`, Lavapipe, the LLVM 21.1.8 runtime, and the Vulkan loader. No Mesa 22 package. About stays build 10023. VirtualBox is started from this image afterwards. The desktop was not seen from here. The first boot of this disk can sit in `package_daemon`.

### Deskbar clock kept AM/PM

The Locale examples followed the 24-hour choice. Deskbar did not. Those examples call `GetTimeFormat()`, which runs `CoerceFormatForClock()`. Deskbar stores the ICU pattern from `BDateTimeFormat::SetDateTimeFormat()` as an explicit format, and an explicit format is not coerced later. For an English locale the pattern generator can keep AM/PM after the skeleton asked for 24-hour (`k`). The clock therefore stayed “5:27 PM” while the preflet preview showed 17:27.

`Use24HourClock()` also returned the unset explicit flag once the cache was already filled, so a remembered 24-hour choice could read as off. It now returns that cached or explicit choice. `CoerceFormatForClock()` is public, and `SetDateTimeFormat()` coerces the generated pattern before storing it. Applied by `scripts/apply-ui-bugs.py`.

`jam -q libbe.so` on 1 Nov 2026 at 18:48 Europe/Amsterdam updated 32 targets, including `FormattingConventions.o`, `DateTimeFormat.o`, and the `libbe.so` link, and exited 0. That library was not on the build 10023 disk that was running then. VirtualBox was not restarted for that compile. The image section above packs this library.

Menus, the Locale window’s own labels, and folders already open stay in the language that program loaded at start. The translation catalog is loaded once. A program started after the language change loads the new catalog. Folder names also stay English while “Translate application and folder names” is off. Tracker does not rebuild those names on the locale message.

### Build 10023 daily

What's new for the four Interface Kit controls, and for the well-known folder names and icon labels, is build 10023. `jam -q @r5-raw` on 1 Nov 2026 at 18:14 Europe/Amsterdam exited 0 and updated 1727 targets. `libbe.so` and `libtracker.so` were relinked. About was relinked and contains Build 10023. The package check printed `mesa_packages_ok`: libglvnd 1.7.0, Mesa 25.3.6, `mesa_devel`, Lavapipe, the LLVM 21.1.8 runtime, and the Vulkan loader. No Mesa 22 package. Not booted from here during the jam. The first VirtualBox start reused the build 10022 disk: the guest had been writing that disk, so its timestamp was newer than the image. `scripts/run-vbox-r5.ps1` now stores the raw image time in `generated/r5-os.built` and does not trust the timestamp of a disk that was running. A second start converted this image and powered the VM on at 18:18 Europe/Amsterdam. The user showed About on that desktop at 18:23 Europe/Amsterdam: Build 10023, session up 5 minutes 43 seconds. The user confirmed the text box, the slider, the scrollbar arrows, the option menu, the translated folder names, and the full icon labels on that session.

### Text control, slider, scrollbar, and option popup

Four Interface Kit bugs, applied by `scripts/apply-ui-bugs.py`. They are on the build 10023 image. The object compile below was not a boot. VirtualBox was still on build 10022 then.

`BTextControl::SetText()` always went through the private text view, and that view sent the modification message for every insert and delete. Programmatic `SetText()` now suppresses that message. Typing still sends it (#11735).

`BSlider` sent its message only when the thumb moved. A click on the bar or the thumb now sends the message even when the value stays the same. A click in the padding still does nothing. The modification message is still only sent when the value changes (#13680).

Scrollbar arrows stayed enabled when the thumb already covered the whole range. They stay off when the minimum is below the maximum and the proportion is at least 0 and below 1. Proportion 0 is still the non-proportional mode, so those arrows keep working (#6873).

`BOptionPopUp::SetValue()` stored a value that was not one of the options, so the control value and the marked item disagreed. An unknown value is now ignored. A menu that is not created yet still stores the value (#18648).

`jam -q '<libbe!x86_64>interface_kit.o'` on 1 Nov 2026 at 18:06 Europe/Amsterdam updated `OptionPopUp.o`, `ListView.o`, and `interface_kit.o` and exited 0. The text-input objects were linked into `interface_kit.o` in an earlier run the same evening, after a duplicated declaration in the header was removed. That run updated `TextControl.o`, `TextInput.o`, `ListView.o`, and `interface_kit.o` and exited 0. `ScrollBar.o` and `Slider.o` were already compiled. `libbe.so` was not relinked. Not booted.

### Well-known folder names and icon labels

Two Tracker bugs, applied by `scripts/apply-tracker-desktop.py`. They are on the build 10023 image. The `libtracker.so` compile below was not a boot.

`system`, `home`, `apps`, `preferences`, `develop`, and `config` have catalog strings, but Tracker only showed them when the folder carried a `SYS:NAME` attribute. If that attribute is missing, the name now comes from the same catalog context (#15527). Other folders are unchanged (#10200 stays open).

A name fitted to the list column stayed truncated after switching to icon view. Icon view refits when the stored width is still the column width (#15444).

`jam -q libtracker.so` on 1 Nov 2026 at 17:37 Europe/Amsterdam updated 3 targets (`Model.o`, `WidgetAttributeText.o`, and the library link) and exited 0. Not booted. VirtualBox was left on build 10022.

### Leaf menu scroll arrows

The leaf menu on build 10021 drew an up arrow and a down arrow while the items still fit, with empty desktop below the menu. `BMenu::_CalcFrame` insets the screen by 4px so a menu border stays on screen (#13431). That same rectangle decided scrolling. The leaf menu starts at the top of the screen, which is above the inset, so scrolling turned on and `AttachScrollers()` added the arrows.

Scrolling now uses the real screen. The 4px margin is still used when placing a menu that would hang off an edge. `jam -q '<libbe!x86_64>interface_kit.o'` on 1 Nov 2026 at 17:22 Europe/Amsterdam updated 2 targets (`Menu.o` and `interface_kit.o`) and exited 0. `jam -q @r5-raw` at 17:25 Europe/Amsterdam exited 0 and updated 1725 targets. `libbe.so` was relinked. About is build 10022. The package check printed `mesa_packages_ok` and no Mesa 22. The 10021 session was still running when this image was built. The first restart compared the disk time after power-off, so VirtualBox booted that old disk again. `scripts/run-vbox-r5.ps1` now keeps the time from before power-off. A forced convert wrote the 10022 image and the VM started at 17:27 Europe/Amsterdam. The desktop was not seen from here. The first boot of this disk can sit in `package_daemon`. Do not Reset.

### Build 10021 daily

What's new for the list, Find, and clock fixes is build 10021. `jam -q @r5-raw` on 1 Nov 2026 at 17:11 Europe/Amsterdam exited 0 and updated 1256 targets. About was relinked after What's new was copied. The package check printed `mesa_packages_ok`: libglvnd 1.7.0, Mesa 25.3.6, `mesa_devel`, Lavapipe, the LLVM 21.1.8 runtime, and the Vulkan loader. No Mesa 22 package. The pin script did not run for this jam because the launch copy was not executable. The image still used the Mesa 25 repository files already on disk. Not booted in this record. VirtualBox is started from this image afterwards.

### Tracker keys, Find title, and Deskbar replicant label

Three more desktop fixes, applied by `scripts/apply-tracker-desktop.py`. Not on the daily image. Not booted.

Ctrl+Up and Ctrl+Down in a Tracker window follow Home and End. In list view that selects the first or last item. In icon view it scrolls to the top or bottom. Command+Up is still Open parent (#9974).

Find used to keep the first query file name, so a second search left the result window on the old title. The file is renamed from the current name, formula, or attribute line before the result opens again (#4154). A name typed by the user is left as it is. `UserSpecifiedName()` still returns nothing, so that path is unused.

The Deskbar menu item is “Show replicants handle” (#7644).

`jam -q libtracker.so` on 1 Nov 2026 at 15:58 Europe/Amsterdam updated 3 targets (`FindPanel.o`, `PoseView.o`, and the library link). `jam -q Deskbar` updated 2 targets (`DeskbarMenu.o` and the Deskbar link). Both printed `updated` and the jam process exited 0. Not booted.

### Tracker sort, location field, and Deskbar clock

Three more Tracker and Deskbar bugs, still applied by `scripts/apply-tracker-desktop.py` (`replace_once` on the existing tree). No new overlay script. Not on the daily image. Not booted.

Shift-click on a list column header now cycles the secondary sort: ascending, descending, then off. A plain click clears the secondary sort. The header triangle for that column follows its own direction. The reversed secondary order is kept for the open window and is not written into the folder view-state attribute, which has only one reverse flag (#14900).

Command+A in the single-window location field selects the path. A window filter runs before the Window menu shortcut, and only when that text view has focus, so Select all in the menu still selects the files (#16968).

A vertical Deskbar clock that is wider than the bar no longer slides the string off the left edge. Draw shortens it with an ellipsis: the weekday stays when it is shown, otherwise the clock digits stay (#14846). The earlier preferred-width margin did not stop a cut first letter.

Open With drops Tracker add-ons and no longer compares the running Tracker against an uninitialized `app_info` (#12859). That was already in `libtracker.so` from the earlier compile. This jam rebuilt that library, so the same binary has #12859 as well.

`jam -q libtracker.so` on 1 Nov 2026 at 15:22 Europe/Amsterdam updated 36 targets and exited 0. `jam -q Deskbar` updated 2 targets (`TimeView.o` and the Deskbar link) and exited 0. Not booted. The VirtualBox session that is already running was not restarted.

### Desktop icon no longer freezes Tracker

VBox Share is a directory on the Desktop with another filesystem mounted on it. Placement gave up by putting a late icon on the first grid cell, which was already taken, so the share sat on top of another icon. Dragging it then saved the icon position with `WriteAttr` on that mount. That call blocks, the Desktop window thread stops, and folders no longer open.

`scripts/apply-tracker-desktop.py` now keeps scanning for a free cell instead of dropping the icon on the first one, and stops after 400 cells. Saving positions skips a mount point (`stat` device differs from the parent) and clears the save flag, so Tracker does not open that filesystem to write the attribute. The icon still moves until the next boot. `jam -q libtracker.so` updated 35 targets and exited 0. `jam -q @r5-raw` on 1 Nov 2026 at 15:14 Europe/Amsterdam exited 0 and updated 1256 targets. The package check printed `mesa_packages_ok` and no Mesa 22. Not booted. The VirtualBox session that is already running is still the previous disk.

### Tracker and Deskbar batch

Thirty open Tracker and Deskbar bugs, applied by `scripts/tracker-deskbar-more.diff` from `scripts/apply-tracker-desktop.py`. No new overlay script. The patch is against the r5 Haiku tree after the existing overlays. It does not replace those overlays.

Tracker: the copy status buffer terminated a long name with the character `0` (#5338) and the window width ignored the font (#16185). A non-finite finish estimate became 13 Dec 1901 (#11176). Escape clears the selection when it is not clearing a cut or type-ahead (#9216). List rows use the font's ascent, descent, and leading (#16853). A stat change with no field mask still re-sorts (#20261). Scrolling a just-shown file updates the scroll range first (#16643). Single-window Open parent selects the folder you left (#11029). Find starts in the open folder (#19546). The Add-ons menu is rebuilt when the menu bar opens (#11495). The item count no longer uses the scrollbar's minimum width (#16726). Find's most-used type still fills the attribute row (#11402). Open With no longer writes into the MIME type string (#8551) and restores its frame after layout, in 12-point units (#19520, #8772). A narrow rating column and a date `parsedate` cannot read no longer crash or store year 1901 (#19661, #19663). The replace question uses `BDateTimeFormat` (#12335). The volume space bar invalidates the whole pose (#19573). Get Info refreshes the icon after identify (#8544), keeps the path tip on the current workspace (#8543), can be resized (#19433), and says when a name cannot be changed (#9383).

Deskbar: the leaf menu says Shut down and Restart, matching the question (#18667). An empty Recent menu gets a disabled item instead of a huge frame (#7328). Auto-raise is applied again when the workspace changes (#16359). A vertical Deskbar's minimum height includes one icon row (#15975). The lower scroll arrow is moved back to the visible edge (#15910). Menus stay 4px inside the screen (#13431). Escape always quits menu tracking (#16144).

`jam -q libtracker.so` and `jam -q '<libbe!x86_64>interface_kit.o'` compiled the Tracker objects and `Menu.o`, then linked `libbe.so` (the unknown target name `deskbar` made that command exit 1 after those links). `jam -q Deskbar` then updated 18 targets and exited 0. `jam -q @r5-raw` on 1 Nov 2026 at 12:02 Europe/Amsterdam exited 0 and updated 1724 targets. The image is `generated.x86_64/r5-os.image`, 2 GiB. About was relinked after `r5_whatsnew.txt` was copied, and `r5_os_version.h` says build 10019. The package check printed `mesa_packages_ok` (libglvnd 1.7.0, Mesa 25.3.6, `mesa_devel`, Lavapipe, LLVM 21 runtime, Vulkan loader) and no Mesa 22 package. Not booted. Not tested on a LAN. The VirtualBox session started earlier is still the previous disk.

### Deskbar closes the other menu bar before opening one

No commit on `upstream/master` (fetched 1 Nov 2026) names #20099. The leaf menu and the running-apps list are two `BMenuBar`s in one window. Each one installed the window’s menu semaphore and left the other menu tracking.

`scripts/apply-deskbar-bugs.py` now stops the other menu bar before `StartMenuBar` tracks, and waits outside the window lock so that tracking thread can exit. When a menu finishes, it clears the window semaphore only if that semaphore is still its own. A popup does the same, so an older popup thread does not wipe a menu bar that started later.

`jam -q '<libbe!x86_64>interface_kit.o'` compiled `MenuBar.o`, `PopUpMenu.o`, and `Window.o` (47 targets updated, exit 0). Not booted. The other open Deskbar tickets (crashes, layout, enhancements) are not in this change.
### Large fonts no longer clip box and separator labels

No commit on `upstream/master` (fetched 1 Nov 2026) names #11625, #18518, or #18813. `scripts/apply-ui-bugs.py` changes the label metrics.

A `BBox` label used to shift its baseline up by one sixth of the line height, which drew the top of the glyphs above y=0. The label box is now the full line, including leading, and the baseline sits on the ascent (#11625, #18518). A `BSeparatorView` section title uses that same line height and is centered in the label band when the view is taller (#18813).

The same script used to insert another `#include <Region.h>` into `ListView.cpp` on every apply, because the new text still contained the old `#include <Window.h>` line. A second apply now leaves a single include.

`jam -q '<libbe!x86_64>interface_kit.o'` compiled `Box.o`, `SeparatorView.o`, and `ListView.o` (47 targets updated, exit 0). Not booted.
### Control colors for flat buttons, scrollbar arrows, and plain text

Haiku’s June 2025 control-color rework (`91bed92`, “use B_CONTROL_BACKGROUND_COLOR”) is already in this tree. Nothing newer on `upstream/master` (fetched 1 Nov 2026) names #19629, #19630, #20418, or #20372. Gerrit 11871 for #20372 was abandoned. The leftovers are applied from `scripts/apply-darkmode.py`.

Scrollbar arrow buttons use `B_CONTROL_BACKGROUND_COLOR` and `B_CONTROL_TEXT_COLOR`. The trough stays the panel color (#19630). A flat `BButton` takes its parent’s low color, so hover does not jump to the control gray (#19629). `SetViewColor()` still clears the UI color; that face is now the button color, with black or white text when the control text would have no contrast (#20418). High and low color changes inside an overridden `Draw` stay ignored, which is what LibLayout in Wonderbrush relies on. A non-stylable `BTextView` updates its single run when the document text color changes (#20372). Styled runs are unchanged: a run does not record which UI color it came from.

`jam -q '<libbe!x86_64>interface_kit.o'` from `generated.x86_64` updated 47 targets and exited 0, including `Button.o`, `ScrollBar.o`, and `TextView.o`. Not booted. R5OS sign-in, lock, and Users buttons do not call `SetViewColor()` on the button, so they keep the system control color.

### GLTeapot draws on the VirtualBox daily

2026-11-01 about 9:21 Europe/Amsterdam. The guest clock read 8:21 because the VM uses UTC. The user opened GLTeapot on the daily VirtualBox session. The window showed a red teapot and 387 FPS. That disk is the Mesa 25 / libglvnd image. No renderer string was captured on that boot. The 5625U was not the machine.

The same session reached ACPI S5 (`ACPI: Entering S5 power state` in `VBox.log`, about 88 seconds after power on) and VirtualBox stayed in `POWERING_OFF` with no `POWERED_OFF`. The window froze on “Shutting down...”. The NIC is bridged to the MediaTek MT7921. The process was ended from the host. That hang is not fixed here.

`docs/GRAPHICS.md` is the GPU plan for this image. `docs/LOOK.md` is the window-chrome plan. `docs/KERNEL.md` is the CPU audit. Those files had only existed on the local `cursor/graphics-plan` checkout, whose `distro/BUILD` was still 10013. The source edits in that checkout already match `main`.

### OpenGL apps compile against libglvnd, not Mesa 22

`scripts/pin-mesa-packages.sh` runs before jam. It replaces the HaikuPorts pin `mesa-22.0.5-3`, `mesa_devel-22.0.5-3`, and `mesa_swpipe-22.0.5-3` with libglvnd 1.7.0, Mesa 25.3.6, `mesa_devel` 25.3.6, Lavapipe, the LLVM 21 runtime, and the Vulkan loader. `mesa_devel` carries the Mesa 25 headers and libglvnd's `libGL.so` (the real file, not a symlink into a Mesa 22 base package). Haiku's `GLView.h` and `GLRenderer.h` from the old devel package are copied unchanged.

The image solver no longer sees Mesa 22. `scripts/pin-mesa-packages.sh` builds `download/r5-haikuports.repo` from the HaikuPorts catalog with those four Mesa 22 packages removed, and `download/r5-opengl.repo` for the R5OS packages (a different vendor, so they cannot share one catalog). `distro/UserBuildConfig` points the image at those files and installs the packages. A solver check with `glu` and `haiku.hpkg` asked for `libglvnd-1.7.0-1`, not Mesa 22. `jam -q @r5-raw` then exited 0 and updated 1230 targets. It extracted `mesa-25.3.6-1` and relinked GLTeapot. `develop/lib/libGL.so.1.0.0` in that tree is 954288 bytes, the libglvnd file. The image check printed `mesa_packages_ok`: libglvnd, Mesa 25, `mesa_devel`, Lavapipe, the LLVM 21 runtime, and the Vulkan loader, and no Mesa 22 package. That jam itself was not booted. The VirtualBox sitting is the section above. No new build number.

### About on the Mesa image still showed Build 10017

The version line in About was already Build 10018. What's new was still the Build 10017 license text. `scripts/jam-r5-raw.sh` wrote `r5_os_version.h` and did not copy `distro/WHATSNEW`. The What's new resource is rebuilt when `AboutSystem.rdef` is newer than the last resource compile, not when only the text file changes. The script now copies What's new and touches that rdef before jam. No new build number: this is the Build 10018 section that was already in `distro/WHATSNEW`.

The daily `haiku.hpkg` was rebuilt (`jam -q haiku.hpkg`, exit 0) and replaced on `r5-os.image`. The AboutSystem inside it contains `R5OS 2026.1-dev Build 10018 - OpenGL`. Mesa 25 and libglvnd stayed on that image. VirtualBox was pointed at the updated disk. The About window was not opened from here.

### Read AMD P-states and Intel HWP without writing them

2026-10-31 about 16:00 Europe/Amsterdam. The kernel prints a read-only CPU snapshot and publishes it at `/dev/misc/r5_pstate`. Nothing in this change writes an MSR. On AMD and Hygon, if the hardware P-state bit is set, it reads the current P-state and P-state table. Family 17h and 19h use the same 200 MHz × fid / did formula and the same divisor checks as the existing TSC path. If the CPPC bit is set, it also reads the CPPC capability, enable, request, and status registers. On Intel, if HWP is enumerated, it reads the capabilities and the enable register, and the request register only when HWP is already enabled. If the hypervisor bit is set, it prints that line and does not read those MSRs, so a missing register cannot panic QEMU.

`/system/bin/r5_pstate_log` starts when the boot volume is mounted. It reads the device, burns the CPU for one second, reads again, and writes `/boot/home/r5-cpu.txt`. It also looks for a FAT partition under `/dev/disk`, mounts it, writes `r5-cpu.txt` there, and unmounts. A raw image has no FAT partition. An anyboot image does, on the EFI system partition, which Windows can open from the USB stick.

The first image build left `r5_pstate_log` out of the package: the bin list in `build/jam/images/definitions/minimum` is explicit. A second apply also duplicated the Jamfile and launch hooks, because the inserted text still contained the search text. The script now stops when a marker is already present. The boot below used the image after both fixes.

QEMU was TCG with `-cpu qemu64`. This shell could not open `/dev/kvm` (permission denied). Serial showed `publish misc/r5_pstate status 0`, vendor amd, family `0xf`, model `0x6b`, name `QEMU Virtual CPU version 2.5+`, TSC about 2297152544 Hz, and `hypervisor bit set, hardware MSRs not read`. There was no panic. After shutdown, `bfs_shell` read `/boot/home/r5-cpu.txt` with both samples and `FAT: no FAT partition found under /dev/disk`. The Ryzen 5 5625U was not booted. No P-state was written.

`jam -q @r5-anyboot` then exited 0 and wrote `generated.x86_64/r5-os-anyboot.iso` (2.1G, 16:03 Europe/Amsterdam). `fdisk` shows a 2G BeFS partition and a 2.8M EFI partition (type `ef`). That ISO was not booted.

### Mesa 25 replaces Mesa 22 on the daily image

Build 10018. The jam pin still downloads Mesa 22.0.5 so OpenGL apps can compile. `scripts/install-mesa-packages.sh`, run at the end of `scripts/jam-r5-raw.sh`, then removes `mesa-22.0.5-3`, `mesa_devel-22.0.5-3`, and `mesa_swpipe-22.0.5-3` from `r5-os.image` and adds the hpkgs in `distro/packages/x86_64`: libglvnd 1.7.0 (`libGL.so.1`), Mesa 25.3.6 (`libEGL_mesa.so.0` plus `50_mesa.json` with `./libEGL_mesa.so.0`), Lavapipe, a private LLVM 21.1.8 runtime that provides only `lib:libllvm_21` (so it does not clash with `llvm12_libs` on `liblto` / `libremarks`), and the HaikuPorts Vulkan loader 1.4.367.

QEMU test image before this jam, TCG, one CPU, GTK, no KVM (this user is not in group `kvm`). `/boot/home/mesa-test.txt`: `renderer=llvmpipe (LLVM 21.1.8, 128 bits)`, `vendor=Mesa`, `version=4.5 (Compatibility Profile) Mesa 25.3.6`. The probe locked, swapped, unlocked, and exited. An earlier boot of that same image showed GLTeapot with a drawn teapot, and Get Info on `libGL.so.1` showed package 1.7.0-1. The regular image was still Mesa 22 at that point. Lavapipe was not the library that probe loaded. The 5625U was not used.

### Licenses tab uses What's new headings and Haiku's component list

Build 10017. Section titles on the Licenses tab are green and bold, like What's new. Lines that are only a web address are links. After that summary, the tab lists the same components Credits already lists (libprint and the rest), with the same license-file and site links. Credits itself is unchanged. The first compile failed because this Haiku `BString` has no `Contains`; the heading test uses `FindFirst(".")`. AMD64 jam then finished with exit 0 (1105 targets). The tab was not opened from here.

### About has a Licenses tab

Build 10016. About's Credits tab no longer carries the VirtualBox GPL paragraph. That text, plus the R5OS, Haiku, and AirPlay license notes, is a Licenses tab. Credits still names people and projects, including a short VirtualBox line. The tab words are `distro/about/licenses.txt`. AMD64 jam of the SPDX headers (pull request 92) finished with `jam_exit=0` and updated 1310 targets. The Licenses tab itself has not been opened on a booted screen.

### SPDX headers on R5OS-owned source

Files that R5OS wrote as a whole now carry `SPDX-FileCopyrightText: 2026 R5OS Contributors` and `SPDX-License-Identifier: GPL-3.0-or-later`. That covers the new Login pieces (lock screen, session helper, tray), Users & Accounts, the IPv6 and Wi-Fi code, AirPrint, the COM1 clipboard, mDNS, and the AirPlay Deskbar program. Four IPv6 headers had said MIT under a 2026 R5OS copyright. That grant is now GPL-3.0-or-later.

Haiku files copied under `distro/` keep their original copyright and license. Edits inside those files were not retagged. The AirPlay RAOP server stays MIT because the flow follows Shairport. ALAC stays MIT (David Hammerton). tiny-AES-c is tagged Unlicense, and the text is `LICENSES/Unlicense.txt`. `scripts/` still has no SPDX headers. No image was rebuilt for this.

### The Desktop share is named VBox Share

2026-10-31 about 14:25 Europe/Amsterdam. Build **10015**, GUI VM, UART `generated/vbox-daily.log`. VirtualBox rejects a space in a share name, so the host mapping stays `r5share`. Sign-in mounts it at `/boot/home/Desktop/VBox Share`. Serial shows `mounted r5share /boot/home/Desktop/VBox Share`, `vboxsf: mount(r5share)`, and `publish_vnode(): 0`. The guest opened the existing `from-host.txt`. There is no `VbglR0SfCreate: -104` and no panic line. The Desktop icon was not watched from here.

`-104` is `VERR_INVALID_NAME`. The driver was sending `.` and `..` to the host. Those names now stay in the driver: `.` is the directory itself, and `..` is its parent. At the share root the VFS walks out to the Desktop.

A relink of `vboxsf` first produced a read-only `PT_LOAD` and a GNU hash. The kernel did not load that file (`General system error`, and `Bad data` when the segment base was `0x400000`). The module that loads uses `-z noseparate-code -z norelro --hash-style=sysv`: SysV hash, `.rodata` in the executable segment, same shape as the module from the 13:14 boot. `generated/r5-os.vdi` was not replaced. QEMU was not used. Unicode names, a large new file, unmount, and a host disconnect were not tried.

### Daily image follows the VirtualBox window and mounts host shares

2026-10-31 13:14 Europe/Amsterdam. Build **10015**. `HAIKU_IMAGE_SIZE` is 2048. `jam -q @r5-raw` exited 0 and wrote `generated.x86_64/r5-os.image` at 2147483648 bytes. `bfs_shell` reports 1.2G free of 2.0G (622564 blocks of 2048), volume name R5OS. `generated/r5-os.vdi` was not replaced.

Sign in starts `VBoxService`, `/system/non-packaged/bin/r5-vbox-shares`, and `VBoxTray` only when `/dev/misc/vboxguest` exists. The script asks `VBoxControl` for every host share and runs `mount -t vboxsf -p <name>` on `<home>/Desktop/<name>`. QEMU and real hardware do not have that device, so the same sign-in returns without mounting. This image was not booted in QEMU. The user launch file no longer starts a second `VBoxService` or `VBoxTray`.

The GUI VM was powered off and its disk swapped again (`generated/r5-os-vboxid.vdi`, UUID `3eab20a2-9599-4ac2-8353-0f1a436ce727`). The previous 2 GB disk is `generated/r5-os-vboxid-before-pkgfs.vdi`. Host log `VBox.log` opened 2026-10-31T12:10:18Z (13:10 Europe/Amsterdam). At about four minutes it reports graphics capability `0x4` and `Display::i_handleDisplayResize` from 1024×768 to 1160×775. Serial `generated/vbox-daily.log` prints `r5-vbox-shares: mounted r5share /boot/home/Desktop/r5share`, `vboxsf: mount(r5share)`, and `publish_vnode(): 0`. The guest then opened `from-host.txt` and `from-guest.txt` (the files already in `generated/vbox-share`). Lookup of `..` inside the share returns -104. No panic line. The picture was not watched from here, and pointer clicks after the mode change were not tried. Unicode names, a new large file, unmount, and a host disconnect were not tried. Files inside a share stay uid 0; the mount point is the signed-in Desktop, which is mode 0700 before the mount. Another account was not used.

Two earlier 2 GB boots missed the share. The first script was saved with CR LF, so Haiku `sh` did not run it. The second script was installed with `AddFilesToHaikuImage system bin`. packagefs covers `/boot/system`, so `/system/bin/r5-vbox-shares` was not there. The session log says `r5-vbox-shares: No Error (127)` about 14 ms after launch. `VBoxTray` still started on that boot, which is why the window size followed while the share stayed unmounted. The script is now `system non-packaged bin`, same place as `VBoxTray`. Writes to `/dev/dprintf` from the script did not appear on the serial log. The `vboxsf` lines did.

### Daily image installs the VirtualBox guest additions

2026-10-31 11:49 Europe/Amsterdam. The daily raw image `generated.x86_64/r5-os.image` was jammed again (`jam -q @r5-raw`, exit 0) after build **10014**. `bfs_shell` on that image lists the guest files and the source. Free space afterwards is 368.0 MB of 1.2 GB. `generated/r5-os.vdi` was not replaced.

At 12:00 the throwaway VM was powered off and its disk was swapped for a fixed VDI of that image (`generated/r5-os-vboxid.vdi`, same UUID as before). The previous throwaway disk is `generated/r5-os-vboxid-before-daily.vdi`. Around 12:04 the user said this boot works. The window resize did not follow. The host share `r5share` was still defined on that VM and was not mounted; this image has no automount job. No panic line was in `generated/vbox-daily.log` through the USB driver. First-boot processing of 129 packages is in that log. Tracker on a share was not tried.

Installed under `/boot/system/non-packaged`:

- `add-ons/kernel/generic/vboxguest` (274024 bytes) and `add-ons/kernel/drivers/dev/misc/vboxguest` (20976 bytes, the device stub built as `vboxdev`)
- `add-ons/kernel/file_systems/vboxsf` (55256), `add-ons/kernel/drivers/dev/graphics/vboxvideo` (34424), `add-ons/accelerants/vboxvideo.accelerant` (43632)
- `bin/VBoxService`, `bin/VBoxTray`, `bin/VBoxControl`

`data/licenses/virtualbox/` has the unmodified GNU GPL version 3 (`COPYING`, 35147 bytes), `VirtualBox-7.2.22.tar.bz2` (257289481 bytes, sha256 `440a2b3eeb46e7e992961b70ef24f43e95b3c99fa2ab30aac20b963ef9e91ad7`), `virtualbox-7.2.22-r5os.patch`, the build scripts, and `SOURCE.txt`. The same GPL text is also the packaged `GNU GPL v3` file. About R5OS states that this build includes GNU GPL version 3 code and names that directory. The What's new text for build 10014 is in the About binary. The user launch file in `haiku.hpkg` starts `VBoxService` and `VBoxTray`. It does not mount a share.

The mouse filter is not installed. VirtualBox clipboard mode and drag-and-drop stay off in the product script. The clipboard R5OS starts is still the serial one. The binaries and the tarball are not in git. `scripts/apply-vbox-guest.py` stops if the local build or the tarball is missing.

A first jam in this same run deleted the previous `r5-os.image`. Jam was started without `PWD`, so the image script names stayed relative and dash could not source them. The second jam was a login shell, `PWD` was set, and it wrote the image above. The one shell copy remains the throwaway result from earlier today. Tracker was not opened on a share. QEMU was not used for this image.

### Throwaway shared folder reads and writes one small file

2026-10-31 10:54 Europe/Amsterdam, headless, throwaway `generated/r5-os-vboxid.vdi`, UART `generated/vbox-sf6.log`. The machine mapping `r5share` is `generated/vbox-share`. A launch job ran `mount -t vboxsf -p r5share /boot/home/vbox-share` after boot. Haiku's `mount` passes the share name with `-p`; a bare extra argument is the device, and this file system rejects a device. Serial shows `vboxsf: connected`, `vboxsf: inited successfully`, and `publish_vnode(): 0`, then an open of `/from-host.txt`. Guest property `R5Sf` is `host=R5OS-SF-HOST` at 09:54:23Z. That matches the 12-byte host file `from-host.txt`. The host directory then also had `from-guest.txt`, 11 bytes: `from-guest` plus the newline from `echo`. No panic line in that log. Tracker was not opened on the share. Unicode names, a large file, unmount, and a host disconnect were not tried. Not the daily image. The binaries are not in git.

Two earlier headless boots never reached `mount`. The kernel loads every file system module while it is still scanning drivers. `init_module` called the host then, before `drivers/dev/misc/vboxguest` existed, and `generated/vbox-sf3.log` stops at `file_systems/vboxsf: B_MODULE_INIT`. The connect now waits for the first mount. That mount then stopped after `vboxsf: guest module loaded` (`generated/vbox-sf5.log`). `VbglR0SfInit` takes `RTSemMutexRequest`, and Haiku `RTSemMutexCreate` created the semaphore with count 0, so the first acquire waited forever. The count now starts at 1. A release compared `OwnerId` with `-1` and did not clear it; it now assigns `-1`. A recursive acquire incremented the thread id; it now increments the recursion count. The mutex code is linked into the `vboxguest` module. `vboxsf` calls it through that module. Drag and drop was not started. It is GitHub issue 89. The build fixes against the Oracle 7.2.22 tarball are `distro/vbox-guest/virtualbox-7.2.22-r5os.patch`. The tarball and the binaries are not in git. Build steps: `distro/vbox-guest/README.md`.

### Throwaway guest mode follows a host size hint

2026-10-31 10:01 Europe/Amsterdam, GUI, throwaway `generated/r5-os-vboxid.vdi`, UART `generated/vbox-resize.log`. This boot stopped at Sign in. Enter with an empty password opened the desktop. Deskbar listed Tracker only. `VBoxTray` was not in that list. The app resource `BEOS:APP_FLAGS` is now in the `VBoxTray` binary (`B_BACKGROUND_APP`); the earlier binary had the resource file but it was not attached.

`VBoxDisplayService` runs in that same process, next to the clipboard. It is not a Deskbar replicant. After the desktop was up, `setvideomodehint 1280 800 32` changed the guest framebuffer from 1024×768 to 1280×800. The picture stayed the normal desktop (icons, Deskbar, the Haiku logo). No panic line in the serial log. At 10:06 Europe/Amsterdam the user showed the VirtualBox window itself: the desktop filled that window, Deskbar still listed only Tracker, and the guest clock read 9:06 AM. They said the resize works. Pointer clicks after the change were not tried. Not the daily image. The binary is not in git.

### Throwaway Screen prefs names the VirtualBox display

2026-10-30 22:59 Europe/Amsterdam, GUI, throwaway `generated/r5-os-vboxid.vdi`, UART `generated/vbox-video3.log`. Screen says `Virtual display (VirtualBox Graphics Adapter)`, 1024×768, 24 bits/pixel. The desktop is the normal Tracker picture, not a black screen. Serial shows `VBoxVideo: found device graphics/vd_80EE_BEEF_000200` and `loaded driver .../drivers/dev/graphics/vboxvideo`. The packaged `vesa` driver still loads; Screen is not using it. No panic line in that log. `VBoxDisplayService` is not running, so a window resize was not tried. The 60 Hz line in Screen is the placeholder timing in the driver, not a measured rate. Only the current mode is published. Not the daily image. The binaries are not in git.

The first copy of this driver was installed under `drivers/graphics/` (no `dev/`). The 20:42 GUI boot (`generated/vbox-video.log`) loaded only `.../dev/graphics/vesa` and had no `VBoxVideo:` line. After the move into `drivers/dev/graphics`, the 20:46 boot loaded the driver and mapped the framebuffer (`assuming memory type` for `0xe0000000`), and Screen still said `VESA driver (Generic VESA)`. The accelerant had been linked as a guest executable with hidden visibility, so `get_accelerant_hook` was not in the dynamic symbol table and `app_server` fell back to VESA. The hook is now default-visibility, and the link keeps it (`-Wl,--export-dynamic -Wl,-u,get_accelerant_hook`). That binary is 43632 bytes at `non-packaged/add-ons/accelerants/vboxvideo.accelerant`. Deskbar still lists `VBoxTray` on this boot.

### Throwaway additions boot in QEMU with no guest device

2026-10-30 20:21 Europe/Amsterdam. QEMU `pc`, TCG, `qemu64`, 2048 MB, 2 CPUs, std VGA, serial `generated/qemu-nodevice.log`. The disk was `generated/r5-os-vboxid-emptyout.raw`, a copy of the throwaway that already has `vboxguest`, `VBoxService`, and `VBoxTray`. KVM in this shell returned permission denied, so this was TCG. PCI in the log is `8086:1237`, `8086:7000`, `1234:1111` (display), `1af4:1000` (virtio-net), and `8086:2668` (HDA). No `80ee:cafe` and no `80ee:beef`. `vesa_init()` completed. `package_daemon` registered `/boot`. No panic line and no `vboxguest` load line. The guest tray log, mtime 20:22, ends with `tray start` and `init -102` (`VERR_FILE_NOT_FOUND`). That is `VbglR3Init` not finding `/dev/misc/vboxguest`, after the tray job had already waited for `app_server`. `vbox-service.log` stayed at 20:05: the service opens that file only after init succeeds. The screen was not watched, so Tracker and Deskbar were not seen. QEMU was killed from the host after the log had stopped growing; the guest did not shut itself down. The VirtualBox VM was not the disk under test.

### StyledEdit text reached Windows Notepad

2026-10-30 20:13 Europe/Amsterdam, GUI, throwaway `generated/r5-os-vboxid.vdi`. The user copied text in StyledEdit and pasted it into Windows Notepad. Deskbar listed `VBoxTray` next to Tracker. That entry is the running clipboard process, not a replicant. `VBoxTray.rdef` now sets `B_BACKGROUND_APP` so Deskbar skips it. The binary on this disk does not have that flag yet. Not the daily image.

### Throwaway VBoxControl no longer panics, and a 32 KB host paste is on disk

2026-10-30 19:55 Europe/Amsterdam, headless, `generated/r5-os-vboxid.vdi`, UART `generated/vbox-panicfix.log`. The 19:12 panic was `_mutex_lock()` with interrupts disabled inside `RTSemEventMultiCreateEx`, called from `vgdrvWaitAlloc` during an HGCM disconnect. Two Haiku IPRT mistakes in the VirtualBox tree outside git caused it. `RTSpinlockAcquire` stored the saved interrupt state before `acquire_spinlock`. The other CPU, including the ISR where `disable_interrupts()` returns 0, could overwrite that field, and release then left interrupts disabled for the next `malloc`. The state is now saved in a local, stored only after the lock is owned, and copied out before release. `RTSemEventMultiCreateEx` and `RTSemMutexCreate` also treated `create_sem` failure (`sem_id < B_OK`) as success, so a real semaphore was freed and the call returned `VERR_TOO_MANY_SEMAPHORES`. An interruptible HGCM wait then returned `VERR_INTERRUPTED` immediately. The driver sent `HGCMCancel2`, and the tray’s `MSG_CANCEL` completed a host message that was not in process. That is the `HGCMThread::MsgComplete` assert (`0x80000003`) about 50 ms after `New Clipboard API enabled`. The success test is now `sem_id >= B_OK`, matching the event and fast-mutex files.

This boot ran the `VBoxControl` probe. The guest set `R5Clip=ready` at 19:55:58. There is no panic line in the UART log and the kernel debugger did not open. The host cleared the clipboard with `Clipboard.Clear()` (`Set-Clipboard -Value ""` throws here). The guest file `/boot/home/vbox-clip-empty-in.txt` is 0 bytes, and the guest property recorded `empty-in bytes=0`. The host then placed 32768 bytes (`R5OS-LARGE-0000` through `R5OS-LARGE-2047`). After ACPI S5 (`VBox.log` `ACPI: Entering S5 power state` at 00:03:58, `showvminfo` `poweroff`) the image still had `/boot/home/vbox-clip-large-in.txt` at 32769 bytes: those 2048 lines, plus one trailing newline from `clipboard -p`. The same `VBox.log` has `New Clipboard API enabled` and no `Assertion Failed`. Headless, so no Windows dialog. The tray log still shows eight `wait -39` lines and then `stop -2909` (`VERR_HGCM_TOO_MANY_CLIENT_CALLS`). A second `tray start` in that log received `msg 3 formats 1`, which is the large paste. Not the daily image. The modules are not in git.

A later headless start the same evening (20:02 Europe/Amsterdam) put `R5OS-MARKER` on the Windows clipboard first. The guest recorded `empty-in bytes=12` (the marker plus `clipboard -p`’s newline). `clipboard -r` then left the Windows clipboard as `R5OS-MARKER` (length 11) at 20:03:50. The host service ignores an empty format report on purpose, so a guest clear does not wipe Windows. A rebuild that reports format 0 on a local clear was booted at 20:06; at 20:07:11 the host clipboard was still `R5OS-MARKER`. That direction is not shown. No `Assertion Failed` in that boot’s log either. `showvminfo` afterwards was `poweroff`.

### Throwaway desktop, mouse, resize, and guest shutdown

2026-10-30 19:16 Europe/Amsterdam, GUI, `generated/r5-os-vboxid.vdi`, `VBoxControl` probe replaced with `exit 0`. The user had already seen boot icons, sign-in, Tracker, and Deskbar on the previous start of this disk. On this start, movement, clicks, and scrolling worked. The pointer reached the edge of the guest screen and then moved on in Windows. The guest desktop did not follow a VirtualBox window resize, and shutdown from the guest produced no Windows error. `showvminfo` then said `powered off` since 18:16:33Z. `VBoxDisplayService` was not running, so the picture stays the VESA framebuffer. No second mouse was added. Not the daily image. The `VBoxControl` panic from 19:12 is not fixed.

### VBoxControl panics the throwaway after the desktop is up

2026-10-30 19:12 Europe/Amsterdam, GUI boot of `generated/r5-os-vboxid.vdi`. The user saw the boot icons, the sign-in screen, a successful sign-in, Tracker, and Deskbar. Then the kernel debugger opened. Thread `VBoxControl` on CPU 1. Panic: `_mutex_lock()` called with interrupts disabled. The stack runs from the syscall through `vgdrvHaikuIOCtl`, `VbglR3CommonIOCtl`, `vbglR3HGCMInternalDisconnect`, `vgdrvWaitAlloc`, and `RTSemEventCreateEx` into `RTMemAllocEx`. The probe that calls `VBoxControl` was replaced with `exit 0` on the next image so the desktop can be looked at. `VBoxTray` is still started. The panic is not fixed. Not the daily image.

### Throwaway guest can place 32 KB of text on the Windows clipboard

Headless boot of `generated/r5-os-vboxid.vdi`, 2026-10-30 18:49 Europe/Amsterdam, UART `generated/vbox-clip5.log`, this VM’s clipboard mode still bidirectional. The guest built 2048 lines `R5OS-LARGE-0000` through `R5OS-LARGE-2047` (32768 bytes) with `clipboard -i`. `Get-Clipboard -Raw` on the host returned that length, that first line, and that last line. `VBox.log` for that start (opened 17:49:34Z) still has the `HGCMThread::MsgComplete` assert at 00:00:27 from `VBoxSharedClipboard.DLL`. Headless did not show the Windows `0x80000003` dialog, and the transfer above happened after the assert. The log then records power off to `OFF` at 00:03:36. `showvminfo` afterwards said `aborted`. The probe’s paste file was not on the disk; it never called `sync`. `Set-Clipboard -Value ""` throws in this PowerShell, and the host clipboard was already empty, so an empty transfer is not shown. The host’s 32768-byte paste was only acknowledged (`R5Clip=large-in`). Product clipboard mode is still off. COM1 is still the shipped path. Not the daily image.

### Throwaway clipboard text works in both directions

`VBoxService` 7.2.22 has no Haiku clipboard service. `VBoxTray` normally installs a Deskbar replicant and exits; that replicant also starts the display service. For this test `ReadyToRun` keeps the process up, starts only `VBoxShClService`, and does not load the replicant. The first bidirectional boot on `generated/r5-os-vboxid.vdi` (serial `generated/vbox-clip2.log`) logged `connect 0` and then no text. The host log shows `VERR_CANCELLED` while reporting formats to the guest and `VERR_TIMEOUT` while reading from the guest. `VbglR3ClipboardGetHostMsgOld` returned `VERR_INTERRUPTED` (-39) and the service thread treated that as fatal. A host read was also posted to the looper and the thread waited again immediately. The thread now cancels and retries an interrupted wait, and it handles the host message before the next wait. That change is in the VirtualBox tree outside git.

The next boot (host clipboard log has no timeout line) wrote `/boot/home/vbox-clip-paste.txt` with `R5OS-CLIP-IN` between `PASTE-BEGIN` and `PASTE-END`. `clipboard -c R5OS-CLIP-OUT` then left that string on the Windows clipboard. The tray log shows `msg 2 formats 1` and `write 0`. UART was `generated/vbox-clip3.log`. Empty clipboard and a large paste were not tried. Clipboard mode on `scripts/run-vbox-r5.ps1` is still disabled. COM1 is still the shipped path. The binaries are not in git and not on the daily image. `VBox-GPL-3.0.txt` on this throwaway is `LICENSES/GPL-3.0-or-later.txt`.

Shutdown of that boot opened the debugger. Team `VBoxTray`, thread segment violation in `__dynamic_cast`, called from `BApplication::_WindowQuitLoop` during `Quit`. `VBoxTray` is built `-fno-rtti`. libbe `dynamic_cast`s every looper to `BWindow` on quit, and this `BApplication` had no typeinfo. The original `ReadyToRun` called `exit(0)`, so it never reached that walk. `VBoxTray_CXXFLAGS` now adds `-frtti` (the template still passes `-fno-rtti`; `-frtti` is last). The following boot entered ACPI S5 (`VBox.log`: `ACPI: Entering S5 power state`) about 45 seconds after start. The serial log has no segment violation. Earlier in that same boot, at about 30 seconds, `VirtualBoxVM.exe` raised `0x80000003` (breakpoint) on the `ShClipboard` thread. `VBox.log` shows `HGCMThread::MsgComplete` asserting `(pMsg->m_fu32Flags & HGCM_MSG_F_IN_PROCESS) != 0` at `HGCMThread.cpp:578`, from `VBoxSharedClipboard.DLL` after `Unknown guest function`, 20 ms after `New Clipboard API enabled`. The Windows dialog says the exception is at `0x00007FFF19CEB61E`, which is that log's `ExceptionAddress`. VirtualBox then reported the machine state as `aborted`.

### Guest version properties show up on the throwaway

`vminfo` writes were `VERR_ACCESS_DENIED` because Haiku user-memory locks always asked for a writable mapping (`B_READ_DEVICE`) and, when the caller passed no team, looked the address up in the kernel team. Read-only guest strings then fault with `B_PERMISSION_DENIED`, which IPRT prints as `VERR_ACCESS_DENIED`. `memobj-r0drv-haiku.c` in the VirtualBox tree outside git now locks `B_CURRENT_TEAM` for that case, asks for a writable mapping only when the access includes write, and repeats that team and those flags on unlock. That file is not in this git tree.

The first boots of that module panicked. Serial `generated/vbox-vminfo.log` (two starts) and `generated/vbox-vminfo2.log` (cold start) stop in `interrupts.cpp`: interrupts were enabled after the handlers for vector 20. The routing table maps PCI `0:4` (`80ee:cafe`) to GSI 20. On the cold start the driver line was printed and the panicked thread was `VBoxService`, already waiting. No `/VirtualBox/GuestAdd/Version` was written. `vgdrvHaikuISR` now calls `disable_interrupts()` before it returns.

The next start (about 16:35 Europe/Amsterdam, serial `generated/vbox-vminfo3.log`) loaded `drivers/dev/misc/vboxguest`, did not panic, and reached the first-login script. `VBoxManage guestproperty enumerate` shows `/VirtualBox/GuestAdd/Version` `7.2.22`, `Revision` `175245`, `VersionExt` `7.2.22`, and `/VirtualBox/GuestInfo/OS/Product` `Haiku` with release `R1~beta6+development` and version `r5-2026.1-dev Oct 26 2026 16:02`. `LoggedInUsers` was `0` at that sample. At 16:38 Europe/Amsterdam the screen showed ProcessController on the desktop: Tracker, Deskbar, Login, `vbox-probe.sh`, and `VBoxService` (`-f -v -v`). Clipboard mode stayed disabled. The modules and `VBoxService` are not in git and not on the daily image.

### VBoxService stays up on the throwaway and sets the guest clock

`VBoxService` 7.2.22 was already on `generated/r5-os-vboxid.vdi`. The first launch that wrote a log (about 15:40 Europe/Amsterdam) opened `/dev/misc/vboxguest` and exited immediately. Every ioctl came back as `VERR_INVALID_POINTER`. Haiku's `ioctl()` reads a `size_t` after the buffer pointer; the VirtualBox userspace call did not pass one. `vbglR3DoIOCtlRaw` in the VirtualBox tree outside git now passes the request size on Haiku. That change is not in this git tree.

The next boot (about 15:47 Europe/Amsterdam, serial `generated/vbox-svc3.log`) reached the first-login script with no panic. `/boot/home/vbox-service.log` says `All services started`. `timesync` set the guest clock from the host. `vminfo` connected and then every guest-property write returned `VERR_ACCESS_DENIED`, including `/VirtualBox/GuestAdd/Version`. `VBoxManage guestproperty enumerate` showed only host-written properties. The driver open used `VMMDEV_REQUESTOR_USERMODE` alone. It now also sets `VMMDEV_REQUESTOR_USR_ROOT` when `geteuid()` is 0. The boot after that rebuild (about 15:52 Europe/Amsterdam, serial `generated/vbox-svc4.log`) again reached the first-login script. The service log shows `timesync time set` at 14:52:07, 14:52:17 and 14:52:27 UTC and the same `VERR_ACCESS_DENIED` on property writes. The screen was not watched. Memory ballooning was disabled. Clipboard mode stayed disabled. The modules and `VBoxService` are not in git and not on the daily image.

### VirtualBox guest driver claims 80ee:cafe on a throwaway disk

The first throwaway that reached userspace (`generated/vbox-vboxsvc.log`, 2026-10-30) loaded `VBoxService` and then refused `drivers/dev/misc/vboxguest`: `could not resolve symbol 'VBoxGuest_RTLogLoggerEx'`. Haiku resolves driver imports before `init_hardware`, and that symbol existed only in the `generic/vboxguest` module, which is not loaded yet. A no-op definition was added in the VirtualBox 7.2.22 tree outside git (`VBoxGuest-haiku-stubs.c`) and `vboxdev` was relinked. The same link also rebuilt `vboxsf`, `vboxvideo`, the mouse filter, and the accelerant. Those were not installed. The stub does not print, so driver `LogRel` lines stay silent.

The replacement disk `generated/r5-os-vboxid.vdi` (UUID `3eab20a2-9599-4ac2-8353-0f1a436ce727`) was started about 15:27 Europe/Amsterdam with clipboard mode disabled and UART1 writing `generated/vbox-identify.log`. Serial shows PCI `80ee:beef` and `80ee:cafe`, then `loaded driver .../misc/vboxguest`. That message is printed only when `init_hardware` succeeds, and that function returns the `vboxguest` module init, which returns success only after the PCI attach. No `Symbol not found`, no `RTR0Init failed`, no panic. The log reaches the first-login script and then stays quiet while the VM keeps running. The screen was not watched. The version word was not printed. `VBoxService` has no line in this log. The modules are not in git and not on `r5-os.vdi` or `r5-os-loginfix.vdi`. The VM was left on this throwaway.

### Sign in lists root, and Tracker crashes on the desktop shelf

The GUI boot of `generated/r5-os-rocketfix.vdi` reached Sign in. The list showed `root` and `user`. That disk's `/etc/passwd` gives `root` home `/boot/home`, which is the same test Sign in uses for a person. The system account `root` is no longer listed. On sign-in its home is moved to `/boot/system/var/root` and the shadow password is locked (`!`). An administrator that is still uid 0 and named `user` stays on the list.

Signing in as `user` opened the debugger: Tracker thread, segment violation in `BShelf::_InitData`, called from `BDeskWindow::Init`. The desktop pose view was never created, and the shelf still called `AddFilter` on that null view. This disk already had `user` at uid 1001, so migration did not `chown` `/boot/home`. Login then sets that tree to mode `0700` while it is still owned by uid 0, and Tracker (uid 1001) cannot open `/boot/home/Desktop`. Migration now gives that tree to the account when the home directory is still owned by uid 0. If the pose view is still missing, Tracker logs the status to `/dev/dprintf` and returns instead of entering the debugger.

Jam AMD64 2026-10-30 14:55 Europe/Amsterdam: image built, no jam error line. The fresh image was then given the same test accounts as the rocket disk (`root` home `/boot/home`, `user` uid 1001, empty password, session file `user`). GUI start of `generated/r5-os-loginfix.vdi` the same afternoon: serial shows `package_daemon` registering `/boot` and `vesa: vesa_init() completed successfully!`, then `Running first login script ...`. No `Segment violation`, no `Tracker: desktop` line, no `vesa_uninit`. At 15:01 Europe/Amsterdam the screen showed Tracker on `/boot/home` (Desktop, Documents, and the other home folders), Deskbar, and About R5OS 2026.1-dev Build 10013. About reported Walter, two processors (AMD Ryzen 5 5625U), and 2048 MiB. The guest clock was 2:01 PM UTC. COM1 was the log file. The daily `r5-os.vdi` was not attached.

### Second boot stuck on the rocket icon

After the first sign-in, `/boot/system/settings/r5-desktop-session` contains the account name. On the next boot the registrar (still uid 0, still inside `ReadyToRun()`) built the MIME database and called `getpwnam()` to find that account's home. `getpwnam()` sends the question back to the registrar, which is not reading messages yet. The registrar never finishes startup, `package_daemon` never logs, and the splash stays on the rocket (`BOOT_SPLASH_STAGE_7_RUN_BOOT_SCRIPT`). CPU goes idle. Serial on that boot stops at the same slab line where the first boot printed `REG: Failed to open shadow passwd`.

`mime_user_settings_path()` now reads `/etc/passwd` itself. The first-login script `default_deskbar_items.sh` was CRLF, so its shebang was `/bin/sh\r` and the runtime loader could not open it (`needed by <NULL>`). `apply-login.py` writes that script with LF line endings. That script failure is what the first boot printed just before `vesa_uninit()` and a reset; it is not what keeps the next boot on the rocket.

Jam AMD64 2026-10-30 14:11 Europe/Amsterdam: `jam_exit=0`. The new image was given a `r5-desktop-session` of `user` and a passwd line `user` uid 1001, which is the state that deadlocked the previous disk. Cold start of `generated/r5-os-rocketfix.vdi` the same afternoon: serial shows `smp: booting 1 other cpu`, `package_daemon` registering `/boot`, and `vesa: vesa_init() completed successfully!`. The log then goes quiet at the audio driver and the guest CPU is idle. No `vesa_uninit`, no second boot loader, no `/bin/sh` error. The screen was not watched from here. COM1 is still the log file. The daily `r5-os.vdi` was not attached.

### Licensing policy

`docs/LICENSING.md` is the multi-license policy. New R5OS-owned files default to GPL-3.0-or-later when R5OS can license the whole file. Haiku headers stay as they are. GPL-2.0-only is not relicensed to GPL-3.0 and is not combined with GPL-3.0 in one work. `THIRD_PARTY_NOTICES.md` lists what has actually been identified. `LICENSES/` has the unmodified GPL-3.0 and MIT texts. The Haiku tree has not been audited file by file. About credits, REUSE lint, and a release SBOM are not built. VirtualBox 7.2.22 Haiku additions are GPL-3.0-only and are not in git or the image. Userspace may ship later as separate GPL-3.0 programs. Kernel modules stay out pending review of how far GPL-3.0 reaches into the kernel. `README.md` points at the policy, the notices, and `LICENSES/`.

### Boot loader no longer waits forever for a missing CPU

The BIOS boot loader’s `smp_boot_other_cpus()` waited, with no timeout, until the next CPU’s trampoline cleared a stack word. On this VirtualBox VM that wait often never finished, so the kernel never started and the splash icons stayed gray. Delivery-status waits had the same problem. Each CPU now gets three attempts. A delivery bit that stays set is reported and the startup sequence continues. If a CPU still does not answer within about a second, the loader sets `num_cpus` to the CPUs that did start and enters the kernel. Later CPUs are not started, so the kernel does not wait on a hole in the CPU list. The waits use a bounded `pause` loop. They do not call `spin()`, because that BIOS wait can fail to return. The source copy is `distro/boot/bios_ia32/smp.cpp`, installed by `scripts/apply-kernel-bugs.py`.

Jam AMD64 2026-10-30 13:16 Europe/Amsterdam: `jam_exit=0`. Cold start of that image (`generated/r5-os-smpfix.vdi`, not the daily VDI) at 13:18 Europe/Amsterdam: serial shows `smp: booting 1 other cpu`, then the kernel, `CPU 1`, and `scheduler_init: found 2 logical cpus`. The same boot reached the first-login script and then the boot loader started again (`vesa_uninit`). A second pass in that same run again entered the kernel with CPU 1. No `did not start` line, so the give-up path was not hit. The screen was not watched. The VM was put back on `generated/r5-os.vdi`, which still has the old loader. COM1 is the pipe again.

### Lock screen (build 10013)

Deskbar → Lock screen covers the session. Tracker and Deskbar stay running. Login does not call `StartSession` and does not clear the session file. Unlock checks the password of the name in the session file. Log out on that screen is the existing log-out path (apps quit, Sign in returns). An open preference grant is cleared, so those windows lock again while the screen is locked.

A keyboard shortcut was tried and then dropped. Ctrl+Shift+L is taken by Windows before VirtualBox sees it. Ctrl+Alt+L did not arrive either, including from the VirtualBox soft keyboard. The `r5_lock` input filter is no longer built. The shortcut is [#72](https://github.com/r5-operating-system/r5os/issues/72). A menu shortcut was not set: Deskbar shortcuts always add the command key.

Jam AMD64 2026-10-30 09:33 Europe/Amsterdam: `jam_exit=0` (Login, Deskbar, `r5_lock`, image).

VBox 2026-10-30 09:37 Europe/Amsterdam (guest 08:34, UTC): the cover, password, Unlock, Log out, Restart, and Shut down were on screen. The panel had no title tab. Ctrl+Shift+L did nothing. Control turns the `bytes` field into a control character, so the filter never saw the letter L. It now uses `raw_char`. The panel is a titled window, same look as Sign in, on the blue cover.

Jam AMD64 2026-10-30 09:43 Europe/Amsterdam: `jam_exit=0` (Login, `r5_lock`, image).

VBox 2026-10-30 09:45 Europe/Amsterdam (guest 08:44, UTC): the title tab is right. Ctrl+Shift+L still did nothing. On Windows that chord switches the keyboard layout before VirtualBox sees it. The filter now also accepts Ctrl+Alt+L (Alt is the Haiku command key). Ctrl+Shift+L stays for a machine that is not behind the Windows shortcut.

Jam AMD64 2026-10-30 09:54 Europe/Amsterdam: `jam_exit=0` (the `r5_lock` filter was rebuilt on its own, then the image).

VBox 2026-10-30 09:58 Europe/Amsterdam: Ctrl+Alt+L still did nothing, including from the VirtualBox soft keyboard. The chord is out of the source. Lock screen stays the leaf menu item. `apply-login.py` no longer builds `r5_lock`. Not jammed or booted after that drop. The image from 09:54 Europe/Amsterdam still contains the filter; it does not lock the screen because the chord never arrives.

### Machine settings and account checks (build 10012)

Printers, Repositories, and VirtualMemory use the same bottom-right lock as Network. Printer queues resolve to `/boot/system/settings/printers` for every account (`B_USER_PRINTERS_DIRECTORY`). An existing queue folder under `/boot/home/config/settings/printers` is copied once when the system folder is empty. Swap settings are written to `/boot/system/settings/kernel/drivers/virtual_memory`. The kernel reads that file and, if it is missing, the old per-account file. The repository list file moves to system settings. `package-repositories` is group `admin`, and world-writable only while a grant is open, same as network settings. Window positions for Printers and VirtualMemory stay in the signed-in account's settings.

A new account requires a password. Login refuses to delete the name in the session file (Login itself is uid 0, so `getuid()` did not mean the person at the screen). If `rm` of `/boot/home/users/<name>` fails, the reply says the account is gone and the files are not. Add, Disable, and Delete already send `error` 0 on success; that fix is in this image together with the checks above.

Jam AMD64 2026-10-29 23:48 Europe/Amsterdam: `jam_exit=0` (Login, Users, Printers, Repositories, VirtualMemory, kernel, libroot, image).

VBox 2026-10-30 Europe/Amsterdam: build 10012 confirmed on the running image.

Bijhouden in deze overlay-repo. Geen Haiku-hrev. Nieuwste eerst.

## 2026-10-29 (Europe/Amsterdam)

### Your account (build 10011)

Users & Accounts is a card: round picture (initials until you choose one), name, username, email, and Change password. A standard account sees only that card. An administrator, or Unlock, also sees the people list and Add / Disable / Delete. Sign in still lists everyone who can sign in.

Name and password go through Login (uid 0). The signed-in person must type the current password. An administrator setting someone else's password does not. Email and the picture live in that account's `config/settings/r5-account` (mode 0600). Username stays fixed.

Jam AMD64 2026-10-29 22:42 Europe/Amsterdam: `jam_exit=0` (Users, Login, image).

VBox 22:44 Europe/Amsterdam (guest 9:44 PM, UTC): as `user`, the card and Change password opened. The card background was white (`B_DOCUMENT_BACKGROUND_COLOR`) and the labels did not share one column.

The card now uses the normal panel color. Name, username, email, and account sit on one grid. Choose picture and Remove picture share one width under the avatar. Change password and Save sit on the same row. The people row shows the name and the account on two lines. Same build number (10011).

Jam AMD64 2026-10-29 22:51 Europe/Amsterdam: `jam_exit=0` (Users, image).

VBox 22:56 Europe/Amsterdam: the panel color is right, and the people list (name, then account) looks right. As `nicky` the window title was "Your account" but the people list was still there, and the lock blocked editing that account's own name, email, picture, and password. As `user`, Name and Email grew into tall boxes; the label sat in the middle of the row and the text sat at the top. `IsHidden()` before the window is shown follows the window, so the list was never actually hidden. A grid row beside the avatar took the spare height.

The people column is now a layout item, hidden after the window is shown, unless this account may manage people. The signed-in person's card stays editable while Locked. Name and Email stay one line, labels share the right edge, and the first row starts level with the top of the list. Rules for the next window are in `docs/STYLE.md`.

Jam AMD64 2026-10-29 23:09 Europe/Amsterdam: `jam_exit=0` (Users, image). Not yet seen in VBox.

VBox 23:12 Europe/Amsterdam: as `nicky`, Your account no longer showed the people list. Change password closed as if it had worked, and the password stayed the old one. Login's message switch never included profile get/set (`r5ah`, `r5af`), so the request was dropped. The reply had no `error` field and Users treated that as success. The same hole covered Save of name, email, and picture. Login now handles those messages, and a reply without `error` is a failure.

Jam AMD64 2026-10-29 23:19 Europe/Amsterdam: `jam_exit=0` (Login, Users, image). Not yet seen in VBox.

VBox 23:25 Europe/Amsterdam (guest 9:58 PM, UTC): as `user`, Users & Accounts showed the people list, a one-line Name and Email, and `nicky` as a standard account. As `nicky`, the own card worked, including a password change. Add account created the person and then reported "Sign in did not answer." Add, Disable, and Delete returned no `error` field on success, and the stricter reply check treated that as failure.

Success on those three requests now includes `error` 0. Login relinked 2026-10-29 23:28 Europe/Amsterdam. The image was not rebuilt, so the running VBox still shows the false alert.

### Log out name and Sign in after Restart (build 10010)

The Deskbar leaf item is `Log out <name>` for the signed-in account.

After the first Sign in, uid 0 is locked `root` with home `/boot/system`. `autologin` still `StartSession`s that uid-0 name (Login must stay uid 0). `/boot/system` is packagefs, so the user `launch_daemon` could not take the screen and Restart/Reset stayed on the boot splash. The session daemon now uses `/boot/system/var/root` when uid 0 has no writable home. Still not `StartSession` of the signed-in person.

Jam AMD64 2026-10-29 22:20 Europe/Amsterdam: `jam_exit=0` (launch_daemon, Deskbar, Login, image).

VBox 22:26 Europe/Amsterdam: after the first Sign in, Restart reached Sign in, not the splash. Log out, then Sign in as someone else. The preference lock was closed again after Log out.

### Locked machine settings (build 10009)

Network, Screen, Time, and Users & Accounts stay visible. An administrator (group `admin`, or the `/boot/home` account) changes them immediately. A standard account sees the same window with a lock. Unlock sends that administrator's name and password to Login, which is still uid 0. The preference app itself stays the signed-in user. The grant lasts 5 minutes and is dropped on Log out. It applies to that preference app only.

Time's clock and timezone go through Login, because the kernel allows those calls only for uid 0. Screen mode is refused in app_server unless the client is an administrator or holds a grant (`/boot/system/settings/r5-machine-unlock`). Network settings files are group `admin` mode `0664`. During a standard account's grant the directory is world-writable, because that account is not in `admin` and only one person is at the screen. Personal preflets are not locked.

Jam AMD64 2026-10-29 21:44 Europe/Amsterdam: `jam_exit=0` (Login, Users, Time, Screen, Network, app_server, image).

VBox `-ForceConvert` 21:45 Europe/Amsterdam: the VM powered on. Fresh disk, so the first desktop waits on `package_daemon`.

VBox 21:49 Europe/Amsterdam (guest clock 8:49 PM, UTC): Network showed Locked and Unlock at the top left. Add, Apply, and the other controls stayed active. The lock now sits on the bottom right of Network, Screen, Time, and Users. While it is locked, buttons, checkboxes, menus, and text fields in that window are disabled. Scrolling still works.

Jam AMD64 2026-10-29 22:02 Europe/Amsterdam: `jam_exit=0` (Users, Time, Screen, Network, image).

VBox 22:04 Europe/Amsterdam (guest clock 9:04 PM, UTC): signed in as standard account `nick` (uid 1002, `/boot/home/users/nick`). Network: lock at the bottom right, Revert / Disable / Renegotiate gray. Users: after Unlock, “Unlocked for a few minutes” and Lock at the bottom right, Add on. Network stayed Locked while Users was unlocked — the grant is per preference window.

VBox 22:06 Europe/Amsterdam (guest clock 9:06 PM, UTC): Screen and Time, still as `nick`, Locked at the bottom right. Screen: Revert and Apply gray, workspace +/− gray. Time: Revert gray. The date and analog clock still update.

### Sign in as that person (build 10008)

The session file is the account whose password just worked, not always the first administrator. `r5-desktop` already drops to that name before Tracker and Deskbar. A standard account’s home is `/boot/home/users/<name>` (`create_home` on sign-in). `user` still gets `/boot/home`. Log out deletes the session file.

This does **not** call `BLaunchRoster::StartSession`. That spawns another `launch_daemon <name>`, which reads `data/launch/user` and starts a second `app_server`. Removing autologin instead left the boot splash. Autologin stays. Desktop jobs stay off `initial_volumes_mounted`. One shared screen.

Trash is `$h/trash` for the signed-in account. Preferences are not hidden by role. Not a second graphical session.

Jam AMD64 2026-10-29 19:53 Europe/Amsterdam: `jam_exit=0` (Login, `r5-desktop`, What’s new, image). VBox `-ForceConvert` started.

VBox 19:55 Europe/Amsterdam (guest clock 6:55 PM, UTC): Sign in as `nicky` reached a blue desktop. Terminal `id` was `uid=1002(nicky) gid=100(users) groups=100(users)`. `ls /boot/home/Desktop` was permission denied. `ls` in `nicky`’s folder showed Desktop, Documents, and the rest. `echo $HOME` was still `/boot/home`, and the shell reported `sh: /boot/home/config/settings/profile: Permission denied`. The desktop showed the volume icon only: no Trash, Home, Quick Tour, or User Guide. Sign in as `user` afterwards: `uid=1001(user)`, `$HOME` `/boot/home`, `ls /boot/home/users/nicky` permission denied. A Deskbar crash dialog sat over Sign in (`/system/Deskbar`).

`/bin/sh` sources `SetupEnvironment`, which forced `HOME=/boot/home` for every account. Trash is `find_directory(B_TRASH_DIRECTORY)`, which was `/boot/trash` mode `0700` for the administrator, so Tracker drew no Trash pose. Home, Quick Tour, and User Guide are symlinks that the image only puts in `/boot/home/Desktop`. Those three are now created in each account’s Desktop. Trash is `$h/trash` (the old `/boot/trash` moves to `/boot/home/trash` once). Deskbar no longer calls through a missing settings file on quit.

Jam AMD64 2026-10-29 20:14 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 20:16 Europe/Amsterdam (guest clock 7:16 PM, UTC): Sign in as `nicky`. Terminal had no profile error. `echo $HOME` was `/boot/home/users/nicky`. `ls /boot/home/Desktop` was permission denied. Tracker titled `nicky` listed Desktop, Documents, Downloads, Music, Pictures, Videos, and config. The desktop showed R5OS, Home, Quick Tour, User Guide, and Trash. Deskbar listed Tracker and Terminal.

VBox 20:17 Europe/Amsterdam (guest clock 7:17 PM, UTC): Sign in as `user`. `id` was `uid=1001(user) gid=100(users) groups=100(users),103(admin)`. `ls /boot/home/users/nicky` was permission denied. That desktop also showed Home, Quick Tour, User Guide, and Trash. No Deskbar crash dialog on this pass.

Deskbar leaf-menu folders were yellow for `nicky` and blue-grey for `user`. Tracker reads `~/config/settings/mime_db` first. `user` had that database because registrar (uid 0) writes into `/boot/home`. `nicky` had none and used the system yellow folder icon. Sign in now copies `/boot/system/data/mime_db` into that account’s settings if missing, and puts the system directory icon on `application/x-vnd.be-directory` so every account gets the yellow folders. Registrar follows the session file instead of always `/boot/home`.

Jam AMD64 2026-10-29 20:45 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 20:47 Europe/Amsterdam (guest clock 7:47 PM, UTC): `nicky`’s leaf menu (Applications, Demos, Desktop applets, Preferences) was the yellow folder. `user`’s same four items were the blue-grey folder. `nicky`’s `config/settings/mime_db` was present (7:48 PM). Copying the directory type was not enough. Those menu rows are merged folders, type `application/x-vnd.haiku-virtual-directory`, whose icon is blue. A standard account often cannot create `/tmp/tracker/virtual-directories` (mode 0755, owned by whoever opened the menu first), so Tracker keeps the real system folder and its yellow icon. The administrator can, and then sees the blue virtual-directory icon. That type now uses the same yellow icon as `application/x-vnd.be-directory`. Sign-in copies both types into the account database again.

Jam AMD64 2026-10-29 21:13 Europe/Amsterdam: `jam_exit=0` (8116 targets). Optional translator headers were missing again; the image still built. VBox `-ForceConvert` started 21:16 Europe/Amsterdam.

VBox 21:16 Europe/Amsterdam (guest clock 8:16 PM, UTC): the leaf menu showed Applications, Demos, Desktop applets, and Preferences with the yellow folder. This was the fresh disk, so that desktop is the first account (`user`). `nicky` is not on a fresh image until Users & Accounts creates the account again.

### First administrator off uid 0 (build 10007)

Login (still uid 0) rewrites `/etc/passwd` so the `/boot/home` account is the first free uid ≥ 1000 (sshd keeps 1000), primary group `users`, member of `admin`. It `chown`s `/boot/home` except `/boot/home/users/<other>`. Desktop jobs start through `/system/apps/r5-desktop`, which drops to that uid before exec. Not `StartSession`. Sign in as a standard user still opens this administrator desktop.

Users & Accounts talks to Login for add/disable/delete (preflet euid is no longer 0). The `/boot/home` account cannot be deleted or disabled. Last-admin check stays.

Jam AMD64 2026-10-29 15:58 Europe/Amsterdam: `jam_exit=0` (Login, Users, `r5-desktop`, image).

VBox first boot: Sign in showed **General system error**. Login had rewritten `/etc/passwd` on disk; `getpwnam` still talks to the registrar, which had not changed uid, so migrate returned `B_ERROR`. That rewrite also left **no uid 0 account**. Restart then stuck on the black bootsplash. Registrar cannot change an existing uid (`B_BAD_VALUE`); useradd uses `B_REG_UPDATE_USER` + `add user`. Migrate now deletes `user` and adds it back at a free uid ≥ 1000, and adds a locked `root` uid 0 so boot still has a root account. Session file is `/tmp/r5-desktop-session`. Migrate runs only after a valid password, not when Sign in appears.

Jam AMD64 2026-10-29 16:20 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started a fresh VDI.

VBox after that Sign in: password accepted, then a **empty blue screen** (app_server, no Tracker/Deskbar). Target("desktop") returned OK but the wrapped jobs did not come up. Login now launches Tracker and Deskbar itself through `r5-desktop` (no libbe; session file under `/boot/system/settings`) and waits for Tracker before hiding Sign in. launch_daemon does not start those two as uid 0.

Jam AMD64 2026-10-29 16:29 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox Sign in still empty blue, a bit longer wait. Tracker registered (`IsRunning`) but its windows were on a **second app_server desktop** for uid 1001; the screen stays on uid 0 (Login). `AS_GET_DESKTOP` now reuses the existing screen until `StartSession`. Login starts Tracker/Deskbar with `load_image` (not `BRoster::Launch`, which would reuse one r5-desktop team) and quits the Sign in wallpaper window.

Jam AMD64 2026-10-29 16:36 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started. Shared app_server desktop after Sign in not confirmed yet.

VBox after that Sign in: desktop icons appeared (R5OS, home, Quick Tour, User Guide, Trash) at 15:38 Europe/Amsterdam. Deskbar listed **four `r5-desktop` teams**. The mouse cursor sat as a hand and did not move. Haiku `exec` keeps the team name of the helper, so Tracker, Deskbar, NetworkStatus and the clip/AirPlay tray all showed as `r5-desktop`. `r5-desktop` now `load_image`s the real binary and exits. launch_daemon jobs are not wrapped with it (a service whose team exits is restarted forever). Login still starts Tracker, Deskbar, NetworkStatus, `airplay_deskbar`, and `r5_vbox_clip` through the helper after Target("desktop"), and stops those launch jobs so Target does not also spawn uid-0 copies.

Jam AMD64 2026-10-29 16:49 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 16:51 Europe/Amsterdam (guest clock 3:51 PM, UTC): desktop icons, mouse, Deskbar names **Tracker / AboutSystem / Terminal** (not four `r5-desktop`). Terminal `id` was **`uid=0(root)`** `gid=0(root)` `groups=0(root),101(party)`. Migrate did add `root` at uid 0, but Tracker came from launch_daemon as uid 0. `GetJobs("desktop")` returns `B_NAME_NOT_FOUND` without a session daemon (`StartSession` is not used), so Login never disabled Be-TRAK/Be-TSKB. Target then starts Tracker as root; the helper’s second Tracker is a single-instance no-op. Login now stops those jobs by hardcoded name and waits until uid-0 Tracker is gone before `r5-desktop` starts the session copy.

Jam AMD64 2026-10-29 16:59 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 17:01 Europe/Amsterdam: Terminal `id` still `uid=0(root)`. `/system/var/log/syslog` had no `r5-desktop` / Login lines: the helper only syslog()s on error, exits in milliseconds, and does not call `openlog`. Target("desktop") was still starting Tracker as uid 0 *before* the helper, so the root copy won. Login now starts Tracker/Deskbar through `r5-desktop` first, refuses a uid-0 Tracker team, then Target. Session trace goes to `/tmp/r5-session.log` and `/system/var/log/r5-session.log`.

Jam AMD64 2026-10-29 17:07 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 17:14 Europe/Amsterdam (guest clock 4:09 PM, UTC): Terminal `id` is **`uid=1001(user)`** `gid=100(users)` `groups=100(users),103(admin)`. Deskbar shows Tracker and Terminal (not `r5-desktop`). Mouse works. Session log is `/tmp/r5-session.log` (lowercase), not next to syslog; `/system/var/log/` is packagefs and that copy often cannot be created. Isolation of another account’s home was not tested on this first-boot VDI (`nicky` is not an image account).

VBox 17:16: `/tmp/r5-session.log` shows Tracker team 256 and Deskbar team 258 at uid 1001, then NetworkStatus/AirPlay/clip, `sign-in done: No error`. Deskbar was missing ProcessController, PowerStatus, and the volume replicant: those are installed by `first-login` as uid 0 (`default_deskbar_items.sh`), and `BDeskbar::AddItem` does not land in a uid-1001 Deskbar. Login now starts ProcessController `-deskbar`, PowerStatus `--deskbar`, and `desklink --add-volume` through `r5-desktop` after Deskbar is up.

Jam AMD64 2026-10-29 17:21 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 17:24 Europe/Amsterdam: tray replicants looked right. `/boot/home` listed `config`, `Desktop`, `mail`, `users` (correct first-home layout; Documents/Pictures are not created for that account). Trash opened as `/boot/trash` (Haiku’s trash path). Log out did not return to Sign in: `StopTarget("desktop")` ran while Tracker/Deskbar were not launch_daemon teams, then **launch_daemon user** crashed. ProcessController showed **Your setting file could not be saved (Initialization failed)** on that teardown. Debugger attached to that uid-0 daemon and had no windows on the uid-1001 Deskbar. Logout now quits Tracker/Deskbar first, shows Sign in, then StopTarget. `/boot/trash` is chown’d to the session user so Tracker can treat it as trash.

Jam AMD64 2026-10-29 17:30 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 17:34 Europe/Amsterdam: Trash icon is correct. Log out reached Sign in slowly, showed **Damned! / Initialization failed**, then the next Sign in left the controls disabled (gray). ProcessController `-deskbar` still runs `ReadyToRun`, which opens a window; quitting that window saves `ProcessController Prefs` and the alert is `B_NO_INIT` when `config/settings` cannot be created. Logout then called `StopTarget("desktop")`, which took down the user launch_daemon, so the next `Target("desktop")` never replied and Sign in stayed disabled. Logout now only disables those jobs and quits Tracker/Deskbar (no `StopTarget`). Replicants are installed by `r5-tray` (`AddItem` only). `/boot/home` gets Documents, Downloads, Music, Pictures, Videos, and `config/settings` for the administrator too (the image only shipped Desktop/config/mail; extra accounts already had the full set).

Jam AMD64 2026-10-29 17:41 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started. Log out then Sign in again not confirmed yet.

VBox 17:43 Europe/Amsterdam (guest clock 4:43 PM, UTC): Documents, Downloads, Music, Pictures, and Videos are in `/boot/home`. Trash icon is correct. **launch_daemon user** still crashed (`autologin` → `StartSession("user")` while that account was uid 0; the daemon stays uid 0). Choosing Debug put **Debugger** in the Deskbar with **No windows**. Log out after confirm did nothing: `Stop`/`SetEnabled` wait for a reply from that daemon, and a team stopped in the debugger never replies, so Sign in was never shown.

Log out no longer talks to the launch daemon. It quits Tracker, Deskbar, and the session tray apps, then shows Sign in (`kill_team` if quit is ignored). Sign in does not call `Target("desktop")`. Jobs inside `target desktop` no longer use `on initial_volumes_mounted`, so that uid-0 daemon does not start Tracker beside `r5-desktop`. The Debugger team window is shown as soon as it exists (`Hide()` before the first `Show()` left the show level at 1, which Deskbar skips). `user-bootscript`, `dstcheck`, and `first-login` in that target do not run. Not a second account. Not StartSession.

Jam AMD64 2026-10-29 18:10 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 18:14 Europe/Amsterdam (guest clock 5:14 PM, UTC): **Log out** returned to Sign in. No ProcessController **Damned** / Initialization failed. No **launch_daemon user** crash dialog. **Restart** came back to the desktop. Debugger opened a **Teams** window (kernel_team, launch_daemon, Login, Tracker, Deskbar, Debugger; Deskbar listed Debugger with that window, not “No windows”). Team list also has **launch_daemon root** (autologin `StartSession` after migrate names uid 0 `root`). Attaching from a crash dialog was not in this shot (there was no crash). Extra-home isolation still untested.

VBox after that Sign in: `ls /boot/home/users/nick` as the administrator is **Permission denied**. Isolation of that extra home holds on this VDI (uid 1001 cannot list another person’s folder).

After Deskbar is up, Login starts `dstcheck`, `~/config/settings/boot/UserBootscript` if that file exists, and first-login `PostInstallScript` if `~/config/settings/first_login` exists. `default_deskbar_items.sh` does not launch ProcessController `-deskbar` (that was Damned). Volume and tray replicants stay `r5-tray` / `desklink`.

Jam AMD64 2026-10-29 18:26 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started. Boot stayed on the **R5OS splash**: removing `x-vnd.Haiku-autologin` meant no user `launch_daemon`, so `app_server` and Login (in `data/launch/user`) never started. Autologin is back. It still `StartSession`s `getpwuid(0)` (`user` on first boot, `root` after migrate). Desktop jobs stay off `initial_volumes_mounted` so that daemon does not start Tracker. Not StartSession as the product path.

Jam AMD64 2026-10-29 18:33 Europe/Amsterdam: `jam_exit=0`. VBox `-ForceConvert` started.

VBox 18:34 Europe/Amsterdam (guest clock 5:34 PM, UTC): boot left the splash, Sign in reached the desktop. Debugger **Teams** lists `launch_daemon`, **`launch_daemon user`**, `app_server`, Login, Tracker, Deskbar, Debugger (no crash dialog, not “No windows”). `launch_daemon user` is autologin `StartSession` of uid 0 while that account was still named `user`. Not `launch_daemon root` on this first-boot VDI. Isolation and second Sign in were not rechecked on this disk.

### First administrator off uid 0 (plan)

Documented in `docs/MULTIUSER.md` and `AGENTS.md`. Product people: administrator `user` at `/boot/home`, optional standard users under `/boot/home/users/<name>`. Test names such as `nicky` are VBox fixtures, not image accounts. Next code: unused uid ≥ 1000 (not sshd 1000), `chown` of the first home, desktop jobs as that uid, Users & Accounts via an admin helper. No new overlays. Not `StartSession`. Not implemented yet.

### Joysticks on the image

Deskbar → Preferences includes Joysticks (`SYSTEM_PREFERENCES`). Settings dir is `find_directory(B_USER_SETTINGS_DIRECTORY)/joysticks`. Without a game port the preflet should still open.

VBox 2026-10-29 15:26 Europe/Amsterdam: Joysticks was in Preferences. As `user`, `id` was uid 0 and `$HOME` was `/boot/home`. `su nicky` showed uid 1001, `HOME=/boot/home/users/nicky`, and that home listed `config Desktop Documents Downloads Music Pictures Videos`. `su nicky -c 'ls /boot/home/Desktop'` — permission denied. Sign in is still one session.

### Per-user settings audit

Appearance, Backgrounds, Deskbar, Tracker, and app_server desktop settings already call `find_directory(B_USER_* )`. For uid 0 that still maps to `/boot/home` (`get_user_home_path`). Extra accounts would get their own `config/settings` only after a real session switch. The AirPlay deskbar log no longer writes `/boot/home/airplay_deskbar.log`. Not a second desktop.

Bundled apps (second pass): Mail, Terminal, Screenshot, ShowImage, Clock, DeskCalc, HaikuDepot, People, ProcessController, Workspaces and most other image apps already use `find_directory`. MidiPlayer, Joysticks, and PoorMan now live as native copies under `distro/user-paths` (apply copies files; not a string patch). WebPositive stays the image `webpositive.hpkg`. Preflet split accepted: personal vs machine (Network, Screen, Time). No second desktop.

Jam AMD64 2026-10-29 15:01 Europe/Amsterdam: `jam_exit=0` with those MidiPlayer/Joysticks/PoorMan sources in the tree (`haiku.hpkg` rebuilt). VBox 15:12: MidiPlayer wrote `/boot/home/config/settings/MidiPlayerSettings` (0-byte file with attributes; Tracker cannot open it as a document). PoorMan `public_html` existed. Not a second desktop.

### Private home folders (build 10006)

`/boot/home` is `0711` so other accounts can reach `/boot/home/users/<name>` but not list the first account’s files. Names directly under `/boot/home` except `users` are `0700` (directories) or `0600` (files). Each extra home is `0700`. Login applies this before Sign in; creating an account does too.

The first account `user` is still uid 0. Mode bits do not stop that account from reading other homes. Sign in is still one shared session.

VBox 2026-10-29 14:30 Europe/Amsterdam: `ls -ld` showed `/boot/home` `drwx--x--x`, Desktop `drwx------`, `users` `drwxr-xr-x`. `su nicky -c 'ls /boot/home/Desktop'` — permission denied. `su nicky -c 'ls /boot/home/users/nicky'` listed that home. As uid 0 `user`, listing nicky’s home still worked.

### Log out (build 10005)

Deskbar leaf menu **Log out** (confirm). Login stays running after Sign in (hidden). Logout quits session apps, `StopTarget("desktop")` so Tracker/Deskbar are disabled instead of relaunched, then Sign in is shown again. Next Sign in `SetEnabled` on desktop jobs then `Target("desktop")`. Same uid/home as before. Not registrar `ShutDown`.

VBox 2026-10-29 13:46 Europe/Amsterdam: Login appeared in the Deskbar running-apps list (`B_BACKGROUND_APP` was missing). Log out crashed Login: `PrepareForSignIn` called `BTextControl::SetText` from the app looper (`Looper must be locked`). net_server also crashed; logout now skips `B_BACKGROUND_APP` and `/servers/` teams and locks the Sign in windows before Show/SetText.

VBox 2026-10-29 13:54 Europe/Amsterdam: Log out no longer crashed, but the screen was only the Login desktop wallpaper (blue, no Sign in card). Showing the hidden modal again left it behind/unlaid-out; `Activate()` on the desktop-feel window made that worse. Log out now rebuilds the Sign in window the same way as first boot.

VBox 2026-10-29 14:01 Europe/Amsterdam: Log out returned to Sign in. Login is not a Deskbar team. Same session after the next Sign in. Isolation is still not done.

VBox 2026-10-29 14:09 Europe/Amsterdam: after opening Installer from Applications, Log out showed FirstBootPrompt (Try R5OS). Installer `Quit()` relaunches that prompt when Deskbar is not running (live cancel-install path). Log out stops Deskbar first. Installer now skips that launch if Sign in is running.

### Sign-in screen (build 10004)

Haiku Login is the boot path instead of auto-starting Tracker/Deskbar. Native widgets: person in the middle (list hidden when there is only one), password under the name, Sign in, clock plus Restart/Shut down at the bottom. After a valid password, `BLaunchRoster().Target("desktop")` starts the existing user session. `StartSession` for another account is not used yet (second app_server). Empty password is allowed when shadow is empty. Disabled accounts (`!`) are omitted.

VBox 2026-10-29 12:54 Europe/Amsterdam: live image after Restart was a white empty screen (PrintScreen still opened Screenshot). Login used `kDesktopWindowLook` plus layout, so the card did not draw. It is a titled modal window again, with the Haiku desktop window behind it. "Try R5OS" now starts `login`, not `desktop`.

VBox 2026-10-29 13:01 Europe/Amsterdam: Sign in appeared as a yellow tab over a white empty client. The window had no layout, so `LoginView()` (nameless `BView`, frame 0) never got a size. The window now owns the layout and the card has no expanding glue.

VBox 2026-10-29 13:07 Europe/Amsterdam: the form showed `R5OS` / `user`. Sign in printed `Name not found`: password was accepted, then `BLaunchRoster().Start("desktop")` looked up a job named desktop (`B_NAME_NOT_FOUND`). FirstBootPrompt uses `Target("desktop")`; Login now does too. Welcome copy: “Welcome to R5OS” / “Please login with your credentials”.

VBox 2026-10-29 13:16 Europe/Amsterdam: Sign in reached the desktop. Restart powered the VM off: `reboot` stayed false on `kRebootAction`. Restart now calls `ShutDown(true, …)`. The gecos line `R5OS` above `user` is removed; Welcome is enough.

VBox 2026-10-29 13:22 Europe/Amsterdam: Restart works.

The login name `user` had disappeared with the gecos line. It is shown again as `pw_name` (not display name R5OS). Jam 13:26 Europe/Amsterdam; VBox `-ForceConvert` 13:27.

VBox 2026-10-29 13:27 Europe/Amsterdam: live Try, one account — Welcome, hint, **user**, Password, Sign in, Restart, Shut down. 13:28: with `nicky` added, the list shows `user` and `nicky`; the selected login stays above Password. Restart was already confirmed. Logout and isolation are still not done.

### Multi-user foundations (build 10002)

R5OS is still a single shared desktop (`user`, `/boot/home`, often UID 0). Haiku already has `passwd`/`shadow`, `useradd`, and `src/apps/login` (`StartSession`); none of that is the boot path. First step: document the model (`docs/MULTIUSER.md`), put **Users & Accounts** in Preferences as a **read-only** `getpwent` list, bump **build 10002**, and stop hardcoding `10001` in `wsl-install-branding.sh`. Extra homes will be `/boot/home/users/<name>`; the first account keeps `/boot/home`. Login, isolation, and account create/delete are not in this build.

VBox 2026-10-29: the preflet listed `user` and **sshd** (home under `/packages`). Only accounts whose home is `/boot/home` or `/boot/home/…` are shown. About showed Build 10002 but What’s new started at 10001: Jam did not rebuild `AboutSystem.rdef` when `r5_whatsnew.txt` changed. Copy now touches the rdef and the Jamfile depends on the notes file.

### Users & Accounts add/disable/delete (build 10003)

Add / Disable / Enable / Delete in the preflet. Haiku `useradd` starts UIDs at 1000 and skips taken ids (sshd is 1000, so the first extra person is usually 1001). New homes are `/boot/home/users/<name>` with Desktop/Documents/…. Administrators go in group `admin`. UID 0 `user` cannot be deleted or disabled; the last enabled administrator cannot be removed. Empty password uses `passwd -d` (not on argv). Non-empty uses `crypt` + registrar. Disable prefixes `!` on the shadow hash so Enable can restore it. Still one shared desktop. Login as the new person is out of scope.

VBox 2026-10-29, Europe/Amsterdam (five tests from `docs/MULTIUSER.md`):

1. Open Users & Accounts — `user` uid 0 `/boot/home` administrator (R5OS); `sshd` hidden.
2. Add a standard user — `nicky` uid 1001 `/boot/home/users/nicky`. Also `nicky2`/`nicky3` uid 1002/1003 administrators; Tracker showed the three folders.
3. Disable a non-admin — not captured in the screenshots.
4. Delete a non-admin — list left as `user` and `nicky3`.
5. UID 0 refuse delete/disable — Disable/Delete stay inactive unless a removable account is selected; `user` was not removed.

The intro line first made the window wider than the screen (`BStringView` + `B_AUTO_UPDATE_SIZE_LIMITS`). It now wraps. Add-account labels are still uneven. The preflet icon is the Haiku Login/Tracker people vector.

### Shutdown hung after IPv6 SLAAC

Guest shutdown stuck again, same class of hang as before DAD used `select()`. SLAAC now listens for extra RAs for the whole session, so `~SLAACClient` did `wait_for_thread` forever if `shutdown()` did not wake the raw ICMPv6 `select()`, or if an RA with RDNSS did `SendMessage(..., reply)` while net_server was already quitting. Teardown now shuts the socket, waits at most 2s, then `kill_thread`. Resolver updates are fire-and-forget. DHCPv6 uses the same stop path. Not VBox-tested yet.

VBox still hung after that: `r5_vbox_clip` blocked in `WaitForInput` on COM1 with `B_INFINITE_TIMEOUT`, then `~ClipApp` did `kill_thread` + unbounded `wait_for_thread` (a kernel wait often does not die). Close the port, poll 250ms, never wait forever. AirPlay tray was a **service** that kept pulsing `BDeskbar::AddItem`; that is a user **job** that `Quit()`s after install (PowerStatus). net_server workers no longer `wait_for_thread` after `kill_thread`.

### IPv6 default route and dual-stack DNS

SLAAC put a ULA on the NIC but the default route used the router’s `fe80::` **without** `sin6_scope_id`, so apps could not send off-link IPv6. The route now copies the RA source sockaddr and fills the interface index. Syslog: `default route via fe80:…%N` and `dad … unique`.

VBox syslog 2026-10-29: DAD unique and ULA assigned, but no `default route` line. An RA with prefix A=1/L=1 can still have Router Lifetime 0 (not a default router per RFC 4861). If that RA also offered a SLAAC `/64`, R5OS still uses the advertiser as default router and logs `RA lifetime 0`.

Several LAN hosts re-advertise the same ULA `/64` with lifetime 0. Each one used to replace the IPv6 default route. Only the first such advertiser (or a later RA with lifetime > 0) keeps the gateway.

`ping -6 ipv6.google.com` resolved AAAA (`2a00:1450:…`) but sent from `fe80::` (the first IPv6 address on the NIC). Google will not answer a link-local source. Outgoing IPv6 now prefers the ULA/GUA when the destination is off-link (RFC 6724).

Ping to the machine’s own ULA also lost all packets: `B_SOCKET_ADD_ALIAS` never installed the IPv6 `RTF_LOCAL` host route (IPv4 DHCP uses `SIOCSIFADDR` and does). Packets to `fdae:…` followed `::/0` off-link. Alias add now calls `AddDefaultRoutes`.

IPv6 route lookup masked the destination into a `sockaddr` (16 bytes). `ipv6_mask_address` writes a `sockaddr_in6` (28 bytes), so a `/64` never matched and everything used `::/0`. Lookup now uses `sockaddr_storage`.

After that, `route` showed the ULA with `HL`, but `ping` still used `fe80` as source: an IPv6 default route’s all-zero mask had `first_mask_bit` 0, same as a host route, so `::/0` matched first. All-zero IPv6 masks now rank as 128 (least specific), like IPv4.

VBox 2026-10-29 after that jam: `::/0` was last, but `ping -6` to the guest ULA still printed `fe80` and lost every packet. UDP `connect` binds the source to `route->interface_address` (`::/0` is still the fe80 alias). Self-ping then followed the gateway instead of `RTF_LOCAL`. Connect now uses the dest if it is local, otherwise a ULA/GUA; sending a packet to a local IPv6 address loops back; `SIOCADDRT` binds `::/0` to the ULA when one exists.

Next VBox: source was the ULA, still 0 replies. ICMPv6 echo copied IPv4 but checksummed the request instead of the reply and fell through without `break`. `ping -6` also discarded replies that lacked `IPV6_PKTINFO`/`HOPLIMIT` cmsg. Echo reply matches IPv4; ping counts replies without those cmsgs. Two `::/0` lines were the fe80 default plus a ULA default; remove now matches any default on the same NIC, and SLAAC adds `::/0` after the ULA.

VBox bridged 2026-10-29 11:07 Europe/Amsterdam: `ping -6 -c 3` to the guest ULA (`fdae:aeb4:a752:9ae4:a00:27ff:fe44:61dd`) — 3/3 received, 0% loss, source and dest both ULA. Internet IPv6 (Google) was not retested; ULA is still not a GUA.

RDNSS from an RA no longer replaces `resolv.conf` (that wiped IPv4 DHCP nameservers). Existing nameservers are kept and new ones are appended. Extra RAs still refresh the route and DNS.

Host DAD packet helpers: `scripts/test_ipv6_dad.cpp`. Outbound `ping`/`wget` over IPv6 was not run in this change. DHCPv6 IA_NA still needs a LAN with a DHCPv6 server. Wi-Fi + IPv6 on the Envy was not tested.

## 2026-10-28 (Europe/Amsterdam)

### About R5OS: build number and What's new

About shows `R5OS 2026.1-dev Build 10001`. A What's new tab sits next to Credits. Text comes from `distro/WHATSNEW` (no dates; heading `R5OS <version> Build <n> - Title`). Bump `distro/BUILD` when adding a section, not on every jam. Credits still auto-scroll; What's new does not.

The R5OS wordmark is drawn in the same box as Walter (`170x110`). The PNG stays 420px wide for the installer; About was showing it 1:1 and looked oversized.

### IPv6 SLAAC in net_server

On link-up, net_server assigns IPv6 link-local, SLAAC (RS/RA `/64`, default route, RDNSS), DAD before using an address, and DHCPv6 (IA_NA + DNS, or Information-Request). VirtualBox bridged LAN got a ULA via SLAAC.

DAD Neighbor Solicit used to fail with “Network is unreachable” and then **block** the second IPv6 address, so Network only showed `fe80::`. DAD stays RFC 4862 (NS from `::`, no SLLA) and fail-closed: send/socket errors do not assign the address. Only a real duplicate NA/NS also refuses it.

Network → NIC → IPv6 already has Mode Automatic / Static / Disabled. Automatic is labeled SLAAC/DHCPv6; Disabled is honored per family. Test: `docs/ipv6.md` (`grep -E 'slaac|dad|dhcpv6' /var/log/syslog`). A RA without A-flag `/64` cannot invent a ULA; DHCPv6 may still run.

IPv6 aliases were listed twice: IPv4 DHCP reconfigure started a second AutoconfigLooper, and `FindAddress` missed existing IPv6 slots. One looper per NIC; add address only if the `in6_addr` is not already present.

DAD follows RFC 4862: NS from `::` with no Source Link-Layer option. Haiku `IPV6_MULTICAST_IF` takes an interface `in6_addr`, not an ifindex, and still cannot send multicast without a unicast route. Socket/bind/setsockopt/send failures block assigning the address. `select()` is used instead of a blocking `recvfrom` so shutdown can finish. Host tests: `scripts/test_ipv6_dad.cpp`.

SLAAC must not DAD the link-local before it exists (`IPV6_MULTICAST_IF` needs an address on the NIC). That aborted SLAAC, so no ULA, ~10s DHCPv6 wait, and shutdown could stick in `select`. Link-local is added without DAD (NetServer already does); DAD stays on the SLAAC/DHCPv6 address. Destructor `shutdown()`s the socket so the thread can exit.

Haiku `IPV6_MULTICAST_IF` looked up the interface with an uninitialized `sockaddr_in6` (`sa_family` 0 → `EADDRNOTAVAIL`). After setting `sin6_family`/`sin6_len`, RS/DAD/DHCPv6 still logged `Network is unreachable`: IPv6 `get_route` has no unicast route for multicast. Kernel IPv6 multicast uses the interface `direct_route` (`get_device_route`) from `IPV6_MULTICAST_IF`, `SO_BINDTODEVICE`, or `sin6_scope_id`, then `ipv6_send_routed_data` (IPv6 header + checksum). Calling datalink `send_routed_data` directly skipped that and broke RS/DAD again (`ENETUNREACH`). Userspace SLAAC/DAD/DHCPv6 still bind the socket to the NIC. DAD stays fail-closed. Shutdown no longer hangs (`select` + socket `shutdown`).

A new VirtualBox VDI is a virgin disk: `package_daemon` first-boot on IDE often takes several minutes (QEMU virtio of an already-booted image is ~seconds). Resetting that boot leaves IPv6/packages half-done. Wait for the desktop. Syslog `ata 0-0 error: invalid target lun 2` … `lun 7` and `target device not present` is VirtualBox probing the empty IDE slave/secondary; a **Reset is ~5s with the same ATA lines**, so that probe is not the multi-minute first boot.

mDNS announces `_raop._tcp` / `_airplay._tcp` on IPv6 `ff02::fb` per NIC (`sin6_scope_id`). That does not make iPhone Control Center show an AirPlay 2 speaker (pairing/PTP still absent).

VirtualBox copies the raw image onto NTFS and uses a fixed VDI. The VDI is reused unless the raw image is newer (`-ForceConvert` rebuilds). Converting on every start made a virgin disk each time, so `package_daemon` ran first-boot processing and the guest looked hung until Reset. A **new** VDI first boot can take several minutes; a guest Restart is fast because packages are already processed. Do not Reset during first-boot.

VBox bridged LAN (2026-10-28, Europe/Amsterdam): after `ipv6_send_routed_data`, syslog `fdae:… via fe80:…`, PIO `A=1`, extra RA `already assigned`, `dhcpv6: no server`, Network shows `fe80::` and `fdae:aeb4:a752:9ae4:a00:27ff:fe44:61dd`. Not a DHCPv6-server LAN. No `mdns: IPv6 announce` error in the snippet. QEMU usernet was not used. DAD NS/NA was not packet-captured.

### VirtualBox text clipboard (no Guest Additions)

Host/guest copy-paste of Unicode text over COM1 (`\\.\pipe\R5OS-clip`). Guest `r5_vbox_clip` opens `pc_serial1` and quits if the port never appears. Drag-and-drop is still off: that is a Guest Additions protocol. Needs a jammed image with the overlay.

### VirtualBox bridged LAN (no Guest Additions)

`scripts/run-vbox-r5.ps1` boots the raw image as IDE + Intel PRO/1000 on a bridged NIC. No vboxsf, no auto-resize. USB stick: Rufus DD of the same image (`docs/vbox.md`).

### AGENTS.md vs roadmap

`AGENTS.md` is the short rule file (git, overlays, Deskbar/launch, QEMU limits). Product backlog (Hub, Store, remaining network items, arches) lives in `docs/ROADMAP.md` so agents do not implement named products during a focused fix.

### Wi-Fi: one screen, remember, Deskbar tray

NetworkStatus opens a Wi-Fi window (scan, password, connect) and the same from the tray menu. Successful joins are stored as persistent networks. After link loss (sleep), autoconfig may auto-join again (`fJoiningNetwork` is reset). NetworkStatus `--deskbar` starts with the desktop session. Tooltip shows SSID, “Connecting…”, or “No network”.

### AirPlay replicant Instantiate was stripped

Log: `instantiate_deskbar_item` OK, `AddItem` OK (id 999), maar `HasItem=0` en geen `AttachedToWindow`. Deskbar archiveert de view en maakt hem opnieuw via `Class::Instantiate`. Die functie stond inline in de class en zat niet in de binary (`nm` toonde alleen `instantiate_deskbar_item`). Out-of-line `Instantiate` + juiste `class`/`add_on` in het archive.

### AirPlay tray-debug

`airplay_deskbar` als launch **job** zonder `on`-event startte waarschijnlijk nooit — vandaar geen proces. Terug als **service** (blijft draaien). `airplay_server` probeert zelf `AddItem` op `/system/servers/airplay_deskbar`. Elke stap naar `/boot/home/airplay_deskbar.log`.

### AirPlay Deskbar-replicant (PowerStatus-pad)

Echte tray-replicant: `airplay_deskbar` exporteert `instantiate_deskbar_item`, belt `BDeskbar::AddItem` op de eigen binary, en stopt daarna. launch_daemon start hem als **job** (niet als service), anders komt hij na `Quit()` meteen weer op.

Waarom het eerder misging (niet de API):

1. `AddItem` op `airplay_server` — Deskbar laadt die binary in z’n eigen team (`load_add_on`). OpenSSL + Media Kit + globale player/sender horen daar niet.
2. Helper als **service** die na install `Quit()` deed — services worden herstart; vandaar het flikkeren in ProcessController.
3. Helper die bleef draaien — PowerStatus sluit af; de replicant blijft in Deskbar achter.
4. Zwevend venster als noodoplossing — zichtbaar, maar niet in de tray-shelf.

### AirPlay 1 ontvangen / zenden

`airplay_server` (achtergrond, `/system/servers`): RAOP/AirPlay 1, mDNS `_raop._tcp` / `_airplay._tcp`. AirPlay 2 alleen advertentie + `/info`. Sender: mixer-tap naar RAOP-speakers (QEMU-usernet ziet geen LAN-multicast).
