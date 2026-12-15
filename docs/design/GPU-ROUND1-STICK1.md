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
- 60 s of idle desktop.

| Start | Written by | radeon_hd settings | The owner does | Then |
|---|---|---|---|---|
| A | planted | `gpu_debug true`, `r5_perf1_boot A` | the load | `boot-next` |
| B | `boot-next` | A plus `gfx9_vram_cached true`, `gfx9_flush_on_change true`, `gfx9_lean_submit true`, `gpu_lock_split true`, `gpu_sync_wake_exact true`, `gpu_retire_priority 20`; `r5_perf1_boot B` | the load | `boot-next` |
| R2 | `boot-next` | `gpu_debug true`, `gpu_selftest true`, `gpu_hang_test 1`, `r5_perf1_boot R2`; `~/m10/next` 2 | wait for the self-test and the hang test, then `check` | `boot-next` |
| R3 | `boot-next` | as R2 with `gpu_hang_test 2`; `~/m10/next` 3 | `check` | `boot-next` (a restart) |
| E | `boot-next` | `gpu_debug true`, `gfx9_wc_gtt false`, `r5_perf1_boot E` | `r5_wc_gtt` in Terminal, then 60 s of desktop | `boot-next`, answer `y` to "power off?" |
| F | power button | no file (every switch at its default) | `check`, then the hardware issues below | `read-stick-logs.py` |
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

## Hardware issues in the same starts

All of these are on F, after `check`, unless the table says otherwise. No extra start.

| Issue | Start | The owner does | Proof line or result |
|---|---|---|---|
| #4547 write-combined GTT off | E | `r5_wc_gtt` in Terminal | See E above |
| #5550 Bluetooth, step 7 | every start | nothing | `mediatek_setup: MT7961 ready in … ms with BT_RAM_CODE_MT7961_1…_hdr.bin (flavor …)`, no `low power setting`, `scan enable read back 0x2`, `page scan activity: interval …, window …`, no `the radio's firmware stopped` |
| #5550 steps 1 to 3 | F | pair the DualSense in Settings › Bluetooth; Forget it and pair again; run the G4 Bluetooth round | `link key stored`, `br-edr hid ready`, `published joystick/bluetooth/0`, the second time with no `refused` line; `connect ok` with bus `05`; rumble felt |
| #5550 step 4 | F | let a phone browse the laptop's Bluetooth services | the phone lists the services |
| #5550 step 5 | F | Forget the DualSense while it is connected | `bluetooth_hid: device gone` right away |
| #5550 step 6 | F | pair again, turn the controller off (PS button about 10 s), press PS again | after `link down`: `scan enable 0x2 (page scan on, 0)` and `scan enable read back 0x2`, then `connection request from a paired device`, `link key request (paired before)`, and the controller works |
| #4535 BLE mouse (and #5550 LE) | F | pair a BLE mouse and move it | `bluetooth_server` pairing lines with no failure at the first link step; the pointer moves |
| #4537 LE features | F (any start with Bluetooth on) | nothing | `bluetooth_server: hci0 le features 0x…: 2M …, coded …, extended adv …, periodic adv …, CIS central …, CIS peripheral …, ISO broadcaster …, synchronized receiver …` |
| #4583 About R5 tab strip | F | open About R5 in R5 Modern Light, then in Dark; switch between What's new, Credits and Licenses | frosted glass behind the tabs, no white or grey bar, no ghosting (screenshots) |
| #4775 touch screen | F | tap the screen five times, then drag a finger | no fix is on main, so this only records the controller: the `i2c_hid` lines and `publish device: … input/tablet/i2c/…`, and whether the pointer moves |

Left out:
- #4523 is closed.
- #5450 needs the X1 touchpad. The reference machine's touchpad is noted only as working or not on each start.
- #4665 (HDMI audio) has no code yet and needs a screen with speakers.
- #5246 (lock hint) has no fix to check.
- The Safe mode part of #4583 needs a start from the boot menu, which this stick doesn't have.

## Afterwards

The lead reads the logs, records the results in `CHANGELOG.md` and in the round 1
table, and comments on each issue. Switches that passed on B become default on for
`0x15e7` only, in a follow-up commit (`GPU-PERF-ROUND-1.md`, "Stick plan").
