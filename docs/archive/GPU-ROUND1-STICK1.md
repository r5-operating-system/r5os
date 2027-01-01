# GPU performance round 1, stick 1

Archived on 30 Dec 2026. The card of one test in December.

<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

One stick on the AMD reference machine (the release-supported GPU). It carries main
(P3 #5561, P4 #5562, P5 #5564), P1 #5559, P2 #5560, K14 #5565 and Bluetooth #5550,
built by the lead as one image with libdrm `2.4.134-5` and Mesa `26.3.2-8`.
P6 and A2/A3 go on stick 2. The rows are in `docs/design/GPU-PERF-ROUND-1.md`.

Five starts: A, B, R2, R3 and F. A bisect start is added only when B regresses.
On every start the owner opens Terminal after Sign in and types only `boot-next`.
It runs the load or `check` by itself, waits where a start needs it, saves the
lines, writes the next start's settings and restarts, or powers off after R3. On F
it names the one step by hand (Bluetooth) and ends with `stick done: unplug the
stick and give it to the lead`. Afterwards `scripts/read-stick-logs.py` copies
the syslog, `~/perf1` and `~/m10`.

## Before the stick (lead)

1. Build the anyboot from the merged tree, then run `scripts/plant-m10-stick.sh perf1`
   in WSL. It plants `gpu_debug true` and `r5_perf1_boot A` as the radeon_hd
   settings, plus the kernel syslog settings (time stamps, 4 MiB, 256 KiB buffer).
   The script reads both files back and stops on a difference.
2. For the G5 bench, plant the Godot template and the `g1` and `g5` folders in
   `~/godot`, as on stick 67. Without `~/godot/g5/run-g5.sh` the load leaves the
   bench out and says so.
3. Run `py scripts/check-pre-stick.py <image>`. Its paper part runs A, B, R2, R3,
   done and both runs of F in a sandbox (`BOOT_NEXT_YES=0`: no program, no wait,
   no restart). It checks the settings of every step and that `check` sees R2, R3
   and F as M10 boots 2, 3 and 1.
4. Write the stick with `py scripts/write-stick.py <image>`.

## The starts

The load, on A, B and a bisect start, about 10 minutes, with no hands. Every
program has a time limit, and its output goes to `~/perf1/<start>/`:
- after the drawing's warm-up line (at most 120 s), VulkanTeapot `--window --seconds 10`;
- `r5-wsi-window-test.sh GLTeapot`, a Zink window resized, minimised and closed;
- a Tracker window moved, then resized, by `hey`, 30 s each, judged by
  `m13-measure numbers` (frame interval, compose and draw; no input latency, since
  `hey` moves no cursor);
- the G5 bench, if planted;
- 60 s of idle desktop.

| Start | Name on the owner's card | Written by | radeon_hd settings | `boot-next` does | Then |
|---|---|---|---|---|---|
| A | 1 Old | planted | `gpu_debug true`, `r5_perf1_boot A` | the load | restarts into B |
| B | 2 New | `boot-next` | A plus `gfx9_vram_cached true`, `gfx9_flush_on_change true`, `gfx9_lean_submit true`, `gpu_lock_split true`, `gpu_sync_wake_exact true`, `gpu_retire_priority 20`; `r5_perf1_boot B` | the load | restarts into R2 |
| R2 | 3 GPU hang 1 | `boot-next` | `gpu_debug true`, `gpu_selftest true`, `gpu_hang_test 1`, `r5_perf1_boot R2`; `~/m10/next` 2 | `check`, which waits for the self-test and the hang test; output in `~/perf1/R2-check.txt` | restarts into R3 |
| R3 | 4 GPU hang 2 | `boot-next` | as R2 with `gpu_hang_test 2`; `~/m10/next` 3 | `check`; `~/perf1/R3-check.txt` | removes the file, powers off |
| F | 5 Cold start | power button | no file (every switch at its default) | `check` (`~/perf1/F-check.txt`), then the Bluetooth steps by hand; a second `boot-next` saves the lines and prints `stick done` | the owner unplugs the stick |
| bisect | (only if 2 New regressed) | `boot-next perf1 k1` (or `k3`, `k4`, `k5`, `k7`, `k12`) | A plus that one switch (`k5`: `gpu_retire_priority 20`) | the load | powers off |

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

**F, a cold start with every default**
- `check` passes as M10 boot 1, with `GFX9 scratch 0xdeadbeef`, `fence landed` and `k2_ib wb deadbeef` (K2 fence).

FAIL: `check` FAIL.

## Bluetooth (#5550)

No extra start: the `ready` line is in every start's syslog. On F, `boot-next`
prints steps 1 to 4 below after `check`; the owner does them, then types `boot-next`
once more.

| Step | Start | The owner does | Proof |
|---|---|---|---|
| 7 | every start | nothing | `mediatek_setup: MT7961 ready in … ms with BT_RAM_CODE_MT7961_1…_hdr.bin (flavor …)`, no `low power setting`, `scan enable read back 0x2`, `page scan activity: interval …, window …`, no `the radio's firmware stopped` |
| 1, 2 | F | pair the DualSense in Settings › Bluetooth; Forget it and pair again | `link key stored`, `br-edr hid ready`, `published joystick/bluetooth/0`, the second time with no `refused` line |
| 4 | F | let a phone browse the laptop's Bluetooth services | the phone lists the services |
| 5 | F | Forget the DualSense while it is connected | `bluetooth_hid: device gone` right away |
| 6 | F | pair again, turn the controller off (PS button about 10 s), press PS again | after `link down`: `scan enable 0x2 (page scan on, 0)` and `scan enable read back 0x2`, then `connection request from a paired device`, `link key request (paired before)`, and the controller works |

The owner needs the DualSense and a phone with Bluetooth at the desk. The G4 Bluetooth round of the #5550 checklist (`connect ok` with bus `05`, rumble) is not on this stick: it needs a hand at the controller during a Godot run.

Nothing else is on this stick (owner, 15 Dec 2026). Other open issues and merged pull
requests wait for a later stick; stick 67 already showed the Skia desktop, sound and
USB in and out.

## Afterwards

The lead reads the logs, records the results in `CHANGELOG.md` and in the round 1
table, and comments on #5550. Switches that passed on B become default on for
`0x15e7` only, in a follow-up commit (`GPU-PERF-ROUND-1.md`, "Stick plan").
