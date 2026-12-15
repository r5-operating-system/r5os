# GPU performance round 1, stick 1

<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

One stick on the AMD reference machine (the release-supported GPU). It carries main
(P3 #5561, P4 #5562, P5 #5564), P1 #5559, P2 #5560, K14 #5565 and Bluetooth #5550,
built by the lead as one image with libdrm `2.4.134-5` and Mesa `26.3.2-8`.
P6 and A2/A3 go on stick 2. The rows are in `docs/design/GPU-PERF-ROUND-1.md`.

Six starts: A, B, R2, R3, E and F. A bisect start is added only when B regresses.
Only `boot-next` changes the settings, and `check` runs only where the table says
so. After F, `scripts/read-stick-logs.py` copies the syslog, `~/perf1`
(the round 1 lines `boot-next` saved from each start) and `~/m10`.

## Before the stick (lead)

1. Build the anyboot from the merged tree, then run `scripts/plant-m10-stick.sh perf1`
   in WSL. It plants `gpu_debug true` and `r5_perf1_boot A` as the radeon_hd
   settings, plus the kernel syslog settings (time stamps, 4 MiB, 256 KiB buffer).
   The script reads both files back and stops on a difference.
2. Run `py scripts/check-pre-stick.py <image>`. Its paper part runs the order
   A, B, R2, R3, E, done in a sandbox, checks the settings of every step, and checks
   that `check` sees R2 and R3 as M10 boots 2 and 3.
3. Write the stick with `py scripts/write-stick.py <image>`.

## The starts

The same load runs on A and B; call it "the load":
- VulkanTeapot `--window --seconds 10`;
- the G5 bench for 60 s;
- m13-measure: drag, resize and scroll;
- a Zink window (GLTeapot) for 10 s;
- VulkanTeapot `--mailbox --seconds 10` and `--immediate --seconds 10` (no v-sync, #5552);
- 60 s of idle desktop.

| Start | Written by | radeon_hd settings | The owner does | Then |
|---|---|---|---|---|
| A | planted | `gpu_debug true`, `r5_perf1_boot A` | the load | `boot-next` |
| B | `boot-next` | A plus `gfx9_vram_cached true`, `gfx9_flush_on_change true`, `gfx9_lean_submit true`, `gpu_lock_split true`, `gpu_sync_wake_exact true`, `gpu_retire_priority 20`; `r5_perf1_boot B` | the load | `boot-next` |
| R2 | `boot-next` | `gpu_debug true`, `gpu_selftest true`, `gpu_hang_test 1`, `r5_perf1_boot R2`; `~/m10/next` 2 | wait for the self-test and the hang test, then `check` | `boot-next` |
| R3 | `boot-next` | as R2 with `gpu_hang_test 2`; `~/m10/next` 3 | `check` | `boot-next` (a restart) |
| E | `boot-next` | `gpu_debug true`, `gfx9_wc_gtt false`, `r5_perf1_boot E` | `r5_wc_gtt` in Terminal, then 60 s of desktop | `boot-next`, answer `y` to "power off?" |
| F | power button | no file (every switch at its default) | `check`, then the hardware checks below | `read-stick-logs.py` |
| bisect | `boot-next perf1 k1` (or `k3`, `k4`, `k5`, `k7`, `k12`) | A plus that one switch (`k5`: `gpu_retire_priority 20`) | the load | only when B regressed |

What runs with no switch, on every start:
- K6: the 8 KiB ring.
- K9: the slot counts.
- K10: one fence per mapping.
- K14: the submit queue.
- P2: bitmap uploads, scratch surfaces, the retrace semaphore.
- P4 and P5: the library and Mesa changes, at their defaults.

K11 is Intel only, so on this machine it shows only that AMD still flushes.

## What proves each start, and what is a FAIL

Lines start with `radeon_hd:` unless they say otherwise. "10 s" lines come every 10 s
under `gpu_debug`.

**A, the numbers before**
- `10 s user jobs … vm flush F skip 0 submit us avg … lean 0 on_change 0` (P1)
- `10 s retire wakes … late us avg … max … priority 10` (K5)
- `10 s syncwait wakes … spurious … exact 0` (K12)
- `10 s gpu lock … hold us … wait us … split 0` (K7)
- `10 s bo_create … release_parked …, … live … parked` (K9)
- `10 s va_map … us per MiB` (K10)
- `10 s cs_submit … batches flushed` (K11 on AMD)
- `10 s submit direct <n> queued <n> failed 0 queue depth max <n> queue to ring us avg … max …` (K14)
- `ring waits … of 2048` (K6)
- `display core: retrace: 10 s …` (I4)
- The VulkanTeapot and G5 FPS, and the m13-measure p50/p95.

FAIL on A: `queued job … failed`, `speaks interface`, `vm fault`, `gpu lost`, a GPU
program that falls back to software, or a picture fault in the load (P2: a video or
a page that shows an old frame, a smear after a resize).

**B, the switches on**
- `perf round 1 vram mtype nc, vm flush on change` and `k1 vram pte … mtype 0` (K1, K3).
- `10 s user jobs … skip S` with S much larger than A's F, `lean 1 on_change 1` and `submit us avg` below A's (K3, K4).
- `retire wakes … priority 20` with `late us` below A's (K5).
- `exact 1` with `spurious` near 0 (K12).
- `split 1` with `hold us` below A's (K7).
- FPS and p95 at least A's.

FAIL on B: anything that fails A, `r5-draw-compare` not clean, or FPS or p95 clearly
worse than A. A FAIL on B means bisect starts, one per switch, from the lines of B.

**R2 and R3, the M10 contract with the 8 KiB ring (K6)**
- `check` passes as M10 boot 2, then as M10 boot 3.
- `GFX9 scratch 0xdeadbeef`, `fence landed` and `k2_ib wb deadbeef` before the hang.
- On R2: `gpu hang ring`, `gpu reset mode2 ok`, `gpu selftest after reset ok`, and scratch and fence again after the reset.
- On R3: the second hang turns the GPU off, as M10 boot 3 says.
- K14 during the hang: queued jobs of the hung file end as `queued job … failed: …` or with the lost file. There is no hang in another program and no stuck `FENCE_WAIT`.

FAIL: `check` FAIL on either start. A FAIL here means the K6 commit is reverted.

**E, write-combined GTT off (#4547)**
- The settings file is written by `boot-next` through the administrator prompt; the issue's "permission denied" came from a hand edit.
- `r5_wc_gtt PASS` in Terminal.
- `10 s submits … bo creates … (gtt …, vram …, wc 0)`.
- No `vm fault`, no `gpu lost`.

FAIL: any of these missing.

The restart from R3 into E checks the shutdown stop: `shutdown gpu stop reboot, psp ring
stop ok` on the serial line if one is attached, no caps lock blinking, and `GFX9
scratch 0xdeadbeef` and `fence landed` on E.

**F, power off and a cold start with every default**
- The power off from E: no caps lock blinking.
- On F: `check` passes as M10 boot 1, with `GFX9 scratch 0xdeadbeef`, `fence landed` and `k2_ib wb deadbeef` (K2 fence).
- `10 s submit direct … failed 0` while the desktop runs.

FAIL: caps lock blinking after the restart or the power off, or `check` FAIL.

## Hardware checks in the same starts

These are the checks for merged pull requests and open issues that this machine can show,
in the starts above, with no extra start. Stick 67 (`generated/boot-5625u-67`, main
`a3b366e6bd`, 15 Dec) already showed some of them, and those stay out:
- the Skia desktop of #5485, through a 10-minute G7 run, with `r5-draw-compare` on B
  as the drawing check here;
- sound (the G3 tone played);
- USB in and out (the DualSense was unplugged and plugged in again: `port 1: device
  removed`, `new device connected`);
- `acpi_video`, `wmi_hp` and `osd_server` starting.

Stick 67 had no Wi-Fi link, no key press, no lid or charger event and no restart.

| Check | Start | The owner does | Proof |
|---|---|---|---|
| #5466 restart | R3 to E | answers `y` to `boot-next` | in the syslog before E: `shutdown: reboot requested by thread …`, `shutdown: syncing`, a `shutdown: hook N (…)` line per hook, `shutdown: resetting`; no `did not finish` line; no caps lock blinking; scratch and fence on E |
| #5466 power off | E to F | answers `y` to "power off?" | before F: `shutdown: power off requested by thread …` … `shutdown: powering off`; the machine is off with no caps lock blinking; F starts with scratch and fence |
| #4547 write-combined GTT off | E | `r5_wc_gtt` in Terminal | see E above |
| #5552, #5547 frame time without v-sync | A and B, in the load | `VulkanTeapot --mailbox --seconds 10` and `--immediate --seconds 10` | the window title shows more than 120 fps (stick 67: mailbox held at 120); `app_server: shared overtaken back at once <n> after wait <n> …` with `at once` the largest; `r5 wsi: acquire waits … (no v-sync, wake any, 3 images)` with an average well under 16 ms; FIFO (`--window`) still 60 fps |
| #5497 keys and the level on screen | F | brightness down and up, the microphone key, the keyboard light key, volume down, up and mute | each key shows the level at the bottom of the screen; the brightness and the keyboard light change; the level follows R5 and Dark mode. The keys log nothing, so this is what the owner sees |
| #5460 charger and lid events | F | pull the charger, plug it back, close the lid for 5 s and open it | `acpi_ac: status 0`, then `acpi_ac: status 1`; after the lid the desktop still answers and a second charger pull still logs. The lid itself logs nothing |
| #5459, #5475 USB mouse | F | plug in a USB mouse, move it, unplug it, plug it back | `usb hub …: port …: new device connected`, `device removed`, connected again; the pointer moves both times |
| #5458, #5478 Wi-Fi | F | join the phone's hotspot in Settings › Network, open a page in WebPositive, start a large `wget`, turn the hotspot off, wait 1 min, turn it on | `/dev/net/mt7922wifi/0: link up`, an address from DHCP, the page loads; after the hotspot goes away `link down`, and `wget` ends with an error instead of hanging; after it comes back R5 joins again without retyping the password |
| #5505, #5451, #5456 exFAT | F | on an exFAT USB stick: `cp -a` a folder of a few files (one over 100 MB) to it, unmount, mount, `cmp` each file with the original; then pull the stick while it is mounted | `cmp` prints nothing (the files are equal, not zeros); after the pull the stick can be unmounted, and there is no hang or KDL |
| #5550 Bluetooth, step 7 | every start | nothing | `mediatek_setup: MT7961 ready in … ms with BT_RAM_CODE_MT7961_1…_hdr.bin (flavor …)`, no `low power setting`, `scan enable read back 0x2`, `page scan activity: interval …, window …`, no `the radio's firmware stopped` |
| #5550 steps 1 to 3 | F | pair the DualSense in Settings › Bluetooth; Forget it and pair again; run the G4 Bluetooth round | `link key stored`, `br-edr hid ready`, `published joystick/bluetooth/0`, the second time with no `refused` line; `connect ok` with bus `05`; rumble felt |
| #5550 step 4 | F | let a phone browse the laptop's Bluetooth services | the phone lists the services |
| #5550 step 5 | F | Forget the DualSense while it is connected | `bluetooth_hid: device gone` right away |
| #5550 step 6 | F | pair again, turn the controller off (PS button about 10 s), press PS again | after `link down`: `scan enable 0x2 (page scan on, 0)` and `scan enable read back 0x2`, then `connection request from a paired device`, `link key request (paired before)`, and the controller works |
| #5550 LE | F | pair a BLE mouse and move it | the pairing ends without a failure, and the pointer moves |

Not on this stick:
- #4537 and #4535 are closed and already shown.
- #4775, #4583, #4665, #5246 and #4523 have no fix in this build, or are not hardware checks.
- #5450 is the X1.
- The QEMU-only steps of these pull requests are the lead's QEMU run.

What the owner needs at the desk:
- the DualSense, a phone with Bluetooth and a hotspot, a BLE mouse;
- a USB mouse;
- an exFAT USB stick. The folder to copy is made on the R5 disk first, with one file over 100 MB, so `cmp` has the original.

## Afterwards

The lead reads the logs, records the results in `CHANGELOG.md` and in the round 1
table, and comments on each issue. Switches that passed on B become default on for
`0x15e7` only, in a follow-up commit (`GPU-PERF-ROUND-1.md`, "Stick plan").
