<!-- SPDX-License-Identifier: MIT -->
# Recording how Linux plays a video

Step A0 of `docs/design/VIDEO-DECODE.md` ([#6265](https://github.com/r5-operating-system/r5os/issues/6265)), section 5. The same stick can later do step I0 on the Intel computer. The script is the step `video` of `scripts/hw-trace/capture-laptop.sh`.

## The card

About 15 minutes for each computer. You type nothing. One stick does for both computers: each gets a directory of its own.

1. Charge the computer to at least half.
2. Start it from the stick. The start menu goes on by itself after 10 seconds.
3. Take the charger out when the screen asks for it. Without it the recording also shows how much power a video takes.
4. Leave it alone. The screen goes dark a few times for about half a minute and comes back.
5. The computer turns itself off when the recording is complete. Then take the stick out.

If the screen stays dark for more than three minutes, or if nothing new appears on it for ten minutes, hold the power button for 10 seconds and start from the stick again. It leaves out the part where it stopped and does the rest. When it cannot go on, it says so and stays on; take a photo of that screen.

`scripts/hw-trace/stick-start.sh` does this. It remembers each start in `R5TRACE:/start-<amd|intel>-video.txt`, and reads from `last-save.txt` in the directory of the start before how far that one came:

| Last save | Left out in the next start |
|---|---|
| none, `inventory` or `video, before 2-first` | `notrace` |
| `video, before 3-sleep` | `nosuspend noplaysleep` |
| `video, before 4-after-sleep` | `nosuspend` |
| `video trace`, `video files, ...` | `notrace nofiles` |
| `video speed`, `video streams, ...` | `notrace nofiles nostreams` |
| `video, before the sleep while playing` | AMD: `notrace nofiles nostreams noplaysleep`. Intel: nothing more to do |
| `video, before direct` | nothing more to do |

The start menu also has the two recordings of `docs/design/SLEEP-LINUX-CAPTURE.md`: "R5: record sleep, registers" and "R5: record sleep, with lid and buttons". Those need a person at the computer.

## For the lead: making the stick

In WSL, from a worktree, with the ISO of 1 Dec 2026 (kernel 7.3.6, for which the probes were checked):

```
bash scripts/hw-trace/make-video-tests.sh ~/r5os/video-tests
bash scripts/hw-trace/make-video-tests.sh --check ~/r5os/video-tests
bash scripts/hw-trace/make-laptop-stick.sh <live.iso> <out.img> ~/r5os/video-tests
```

Packages that were fetched before for the same ISO can be used again with `PKGS=<directory>`. The stick is read back with `py scripts/read-stick-logs.py --trace <file>`, and `mcopy -s -i <file> ::out-laptop-<amd|intel>-<n> .` in WSL.

The first two need an FFmpeg with libx264, libx265 and libvpx (`FFMPEG=` names one). The one in Arch's own package does. The stick gets a data partition of 3 GB instead of 512 MB. The packages come with their signatures, and the live system checks them.

`scripts/hw-trace/test-capture-video.sh` is the dry run: the real script in the unpacked live system, with the hardware replaced, also when a part fails.

## What is recorded

Everything is in `out-laptop-<amd|intel>-<n>/video/`. `parts.txt` is the short list: one line per part, and what failed.

| Part | Contents | Word to leave it out |
|---|---|---|
| `1-load` | Every register (`.mmio.zst`) while the driver loads, the commands to the PSP and the messages to the power controller (`.events.txt`) | `notrace` (all four) |
| `2-first` | The same for one H.264 video, from idle to the engine off again. The contents of the video rings, the chip's own table (`ip_discovery.txt`, `amdgpu_discovery.txt`) | |
| `3-sleep` | The same around a sleep of 20 seconds, with the power controller | `nosuspend` |
| `4-after-sleep` | The same video again | |
| `files` | All ten videos, each picture compared with the processor's; `vulkaninfo`, `vainfo` | `nofiles` |
| `speed` | The five 4K videos on the graphics card and on the processor, as fast as possible and at normal speed, with the power and processor time every half second | |
| `streams` | Ten pictures of each format: what the driver asks of the kernel, and the commands for the engine | `nostreams` |
| `playsleep` | A sleep while a video plays. Late, because it can go wrong | `noplaysleep` |
| `direct` | AMD only, last: the driver is loaded again without DPG and without static power gating, and plays the first video. Registers in `5-direct` | `nodirect` |

The script saves to the stick after each part, and in `files` and `streams` after each video.

**Settings of the driver.** The script loads the driver itself: on AMD with the settings Linux uses, on Intel with `enable_guc=2`.

**The first try on AMD (28 Dec 2026).** With `pg_mask=0xffff7fff` (no DPG) the driver gave up: `vcn_v2_0_start` wrote every register, but `UVD_SOFT_RESET` stayed at `0xffffffff` and `UVD_STATUS` at 4, ten times in a row. The picture was gone from then on. Two things follow from it:

- The start with DPG is in a register recording after all. The driver writes the table for the PSP through the memory window, and mmiotrace sees that. The recording of 25 Dec has it: 33 registers with their values, from 410.633106 s in `gpu/1-probe`.
- With DPG off but static power gating on, Linux powers two of the ten parts of the engine (`UVD_PGFSM_CONFIG` = 0xaaaa5). The part `direct` tries it with both off (`pg_mask=0xffff3fff`), so that all ten are powered. Whether that is the reason is not proven until that part has run.

A driver that gives up now ends the recording at once, and the computer turns itself off.

**The second try on AMD (28 Dec 2026).** With Linux's own settings the engine starts. The recording has the start at load, the first video, a sleep and the start after it, with no lines lost. The table for the PSP is in it twice, at 84.2036 s (`1-load`) and 149.6030 s (`3-sleep`). Nine of the ten videos give the same pictures as the processor. `h265-10bit-1080p.mp4` did not start, because the kernel could not make a thread for ffmpeg (a warning in `vmap_small_pages_range_noflush`); the cause was not looked into. Its command stream was recorded later in the same run.

The recording stopped in `playsleep`, the sleep while a video plays. Nothing after that was saved, so it is not known where it stopped, and `direct` did not run.

## Limits

- mmiotrace turns the other processors off. In the first four parts the order of the registers is right and the times are not. The parts after that run with all processors.
- The end of mmiotrace in this kernel can leave damage in other drivers (`docs/design/SLEEP-LINUX-CAPTURE.md`, "The first start"). The last sleep comes after it. If that sleep goes wrong, that says nothing about video.
- Messages to the power controller have Linux's own number in `events.txt`. The number that the hardware gets is in the register file.
- The time between the chip's interrupts is only right in the later parts.
