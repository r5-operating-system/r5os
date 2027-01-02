<!-- SPDX-License-Identifier: MIT -->
# S0ix: the steps for one stick on both laptops

For round 3, second part (#4669, `docs/POWER.md` section 6). One stick, first the AMD laptop, then the Intel one. About five minutes each.

**What this stick can show, and what not.** No laptop sleeps with it, and that is right: R5 that was started from a USB disk stays awake ([#5941](https://github.com/r5-operating-system/r5os/issues/5941)), and so does a computer whose graphics driver cannot sleep yet (Intel; the AMD driver can since 27 Dec 2026, #6161, not tested on a computer). The check before a sleep looks at everything, though, and only then says no. So the stick shows:

- whether R5 finds the functions of the firmware, and which;
- on AMD whether the power controller is where R5 looks for it, and answers;
- on Intel whether the two counters can be read;
- the complete list of what keeps each laptop awake;
- that the computer goes on as normal after a refused sleep.

Because the stick shows no sleep, it is best to put it on a stick that is needed for something else.

## Before (the lead, not on the laptop)

Put this in `/boot/system/settings/kernel/drivers/sleep` on the image, owned by root:

```
s0ix true
```

Leave `automatic true` out: then the laptop never tries to sleep by itself. There is no notification then either; the reason is in the Terminal.

## On each laptop

| # | Do | See |
|---|---|---|
| 1 | Start from the stick and sign in | The desktop, as always |
| 2 | Open Terminal, type `r5sleep --wake 30`, press Enter, and the password when it asks | Within 10 seconds the line "r5sleep: stayed awake: ..." with a reason. The screen never goes black |
| 3 | Do step 2 once more | The same. (The second time the power controller is already known) |
| 4 | Move the mouse, type something, open a folder on the stick, play a sound | Everything works as before step 2 |
| 5 | Close the lid for 10 seconds and open it | The display goes off and on, as without this change |
| 6 | Shut down from the Deskbar menu | It switches off |

If the screen freezes in step 2 or 3: wait one minute, hold the power button for 10 seconds, and note which step it was. Do not go on with that laptop.

## After (the lead)

`scripts/read-stick-logs.py` after each laptop. In the syslog, with what the recordings of Linux say:

| Line | AMD laptop | Intel laptop |
|---|---|---|
| `sleep: AMD PMC: 1630 at ..., version ..., idle mask ...` | at `0xfdd10000`, version `0x404800`, a mask that is not 0 or `0xffffffff` (Linux: `0x80020e95`) | not there |
| `sleep: AMD PMC: log at ..., blocks ...` | an address below 4 GB (Linux: `0xcaed7a80`), blocks `0x73f` | not there |
| `sleep: counters of the firmware: ...` | not there | processor MSR `0x632`, chipset at `0xfe00193c`, 9580 per second |
| `sleep: cannot sleep: ...` | one line for each: the USB disk, the graphics card, and drivers such as `ccp_rng` and `rtsx` | the USB disk, and the graphics card only with R5's old Intel driver (`acpi_thinkpad`, `pch_i2c` and `pch_thermal` can sleep since 2 Jan 2027) |

`AMD PMC: nothing at ...` or `not used any more until the next start` means that the values are wrong for that computer: stop there, and compare with `docs/design/SLEEP-S0IX-DIFF.md`, section 3.

## Later, on R5 that is installed on the disk

Only when the graphics part of `docs/GRAPHICS.md` ("GPU and display around S0ix") is built. Then on each laptop: `r5sleep --wake 30`, the lid, the power button, and a key on a USB keyboard; five times each for the lid. The line `sleep: S0ix: rested ...` says how deep it was:

- **AMD:** the line says that nothing counts how deep it was. Look at `sleep: AMD PMC: log ...` instead: the number that is near the whole time in microseconds is the time in S0i3 (Linux: 10.57 of 11 seconds). Note the place before the colon in #6158. No such number means that the processor did not get there. Then do one more sleep in which something that does not wake comes by (touch the touchpad with the lid open), and see whether it got back.
- **Intel:** `together in it for N ms` near the whole time. `SLP_S0 not reached` is no error by itself: Linux did not reach it either after the lid and the power button on this laptop. By the clock it did.
