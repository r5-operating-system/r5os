<!-- SPDX-License-Identifier: MIT -->
# Hardware bring-up: reference first, whole diff, one round

This page is for anyone, human or AI agent, who writes or fixes an R5 driver on real hardware: display, GPU, audio, Wi-Fi, input, and so on. The short rule is in `AGENTS.md` ("Hardware and driver work").

## Why

In Nov 2026 the HDMI work (PR #4712) took eight USB sticks on the test hardware. Each stick tested one guess: an address, a PSP variant, a clock. Then one Linux boot was traced on the same hardware, and a single full comparison of our HDMI path against it found **16 differences at once** (`generated/hdmi-handover/round-9-lead-review.md`). One of them, an old Haiku register read, had kept the display block closed through six of those sticks. With one guess per stick, those 16 differences would have been 16 more sticks.

A hardware test round costs an evening. A trace costs one boot.

## The method

1. **Capture the reference on the same hardware.** Boot a Linux live image with the driver blacklisted. Read the relevant registers before the driver loads, record an mmiotrace while it loads, read them again, and keep dmesg and the debugfs state. See "Capture" below. Later, the hardware report stick (issue #4713) does this for anyone.
2. **Decode the whole path.** Name every register access (`mmio-decode.py`), rebuild every firmware command (`dmub-commands.py` for AMD DMUB), and decode values per field (`reg-fields.py`). Work out the order of the calls from the trace, together with the Linux source that made them.
3. **Compare the whole R5 path against it,** step by step: every write, every value, the order, every firmware command and its parameters, and what Linux does at init that we skip. Write the complete list of differences, ranked, each with the trace line and the R5 file and line.
4. **Fix all of them in one change.** A difference that is deliberate is explained in the driver's doc. Do not stop at the first finding.
5. **Then test on hardware,** with read-back logging of the values that matter, so a failure names itself.

When two sessions work on the same driver, both make their own complete diff, and the lead compares the two lists.

## Limits

- **Clean room:** never trace, dump or read the Linux code of a driver that R5 writes clean-room. The current case is the CS35L41 speaker amplifier (`cs35l41`, `cs_dsp`).
- **Open drivers only:** trace amdgpu, i915/xe, nouveau and the like. Do not trace proprietary drivers, such as NVIDIA's.
- **Licences:** Linux register headers (`asic_reg/*_offset.h`, `*_sh_mask.h`) are MIT (AMD); they are fetched for decoding and are not copied into R5 code. The values found in a trace are facts about the hardware; the code that uses them follows the normal R5 licensing rules (`AGENTS.md`, "Licensing").
- **Privacy:** a trace from the project's own test hardware stays in the repository's `generated/` area. A report from someone else's hardware goes through the hardware report stick, which removes serial numbers (issue #4713).
- **Owner override:** the owner can decide to test a single guess on hardware without a full diff. When the owner says so, follow that, and note it in the handover.

## Capture (AMD GPU example)

`scripts/hw-trace/capture-trace.sh` is the script used for the HDMI work. The stick was the Arch Linux ISO with an extra boot entry (`modprobe.blacklist=amdgpu`) and a FAT data partition labelled `R5TRACE` holding the script. The stick is written with `scripts/write-stick.py` like every other stick. On the hardware:

```
mount /dev/disk/by-label/R5TRACE /mnt && bash /mnt/trace.sh
```

The Arch kernel has `CONFIG_MMIOTRACE=y`. mmiotrace runs with one CPU online and writes the trace through `trace_pipe`. The per-CPU buffer is kept at 64 MiB so the live system does not run out of memory. The HDMI trace was 5.3 million lines (228 MB).

Windows does not give the `R5TRACE` partition a drive letter (the stick is an ISO hybrid). Copy it raw with elevated Python (read only), then extract the files with `mcopy` in WSL.

## State dump

The mmiotrace only shows what the CPU writes. What the SMU and the DMCUB firmware set in the display block only shows up in the state. `scripts/hw-trace/capture-state.sh` (planted as `state.sh`, with `state-dump.py` and `dcn21-regs-state.txt` as `regs-state.txt`) runs under Linux with amdgpu showing its picture:

- it first saves amdgpu's own view (DTN log, DMUB firmware state, pm and firmware info, DRM state, dmesg), each file synced at once;
- it then reads the register list made by `state-regs.py` (the same list R5's dump uses), only the blocks that are powered and clocked: pipes whose power domains and HUBP/DPP clocks are on, OTGs that run, the connected links, DSC with its domain on, and the global blocks;
- writeback, audio endpoints, VGA and unknown blocks are never read;
- every skipped block is logged with its reason;
- before each read the register goes into `progress-<n>.txt`, and after it the line goes into the output, both fsynced. After a hard lock the next run names the register and skips its block (`--skip-block`, `--skip-offset` by hand);
- `--via debugfs` reads through amdgpu's own `amdgpu_regs`.

The first version (30 Nov 2026) read every instance of every block and hard-locked the machine: a read of a power-gated or unclocked block stalls the bus. The second version read 3580 registers twice without a hang (`generated/hdmi-research/linux-state/`).

R5 reads the same list with the same gating in the radeon_hd accelerant (`dcn_state_dump true`; `docs/DISPLAY-DCN.md`, round 14) into `radeon_hd_dcn_state_before` and `_after` next to the crash marker. Those files hold fixed lines `0x<offset> 0x<value>`, a line `0x<offset> reading` for a read that never finished, and `# ` notes.

The tools for the comparison:

- `scripts/hw-trace/state-diff.py <regs-state.txt> <linux-state.txt> <r5-state>`: every register, grouped by block: values that differ, counters and status bits that move by themselves (listed apart), read only by Linux, read only by R5. A Linux state as the second file compares two Linux runs.
- `scripts/hw-trace/access-to-state.py <radeon_hd_dcn_access> <out>`: R5's access log as a state file (the last value R5 wrote or read at each offset, up to the first all-ones read), for boots without a state dump. A value R5 wrote is what R5 programmed, not what the hardware holds afterwards; status bits in it mean nothing.
- `scripts/hw-trace/state-vs-trace.py <regs-state.txt> <linux-state.txt> <trace.txt>`: Linux's state against amdgpu's own last write of each register. A difference was made by something else (the DMCUB firmware, the SMU, the hardware's status bits), so it can never reach R5 through a replay of the trace.

## Decode

The headers come from the Linux tag the trace was made with, for example v6.12:
`drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_2_1_0_offset.h` and `dcn_2_1_0_sh_mask.h`.

```
# every named DCN register access; BAR from the trace's MAP lines,
# bases from IP discovery (DMU, DCN 2.1)
scripts/hw-trace/mmio-decode.py --trace trace.txt \
    --offsets dcn_2_1_0_offset.h --bases 0x12,0xC0,0x34C0,0x9000,0x2403C00 \
    --bar 0xd0500000 --writes-only > dcn-writes.txt

# every DMUB inbox command (VBIOS tables that Linux runs in the DMCUB)
scripts/hw-trace/dmub-commands.py --trace trace.txt --bar 0xd0500000 \
    --wptr 0x19d00 --ring 0x82fecb100

# fields of a value
scripts/hw-trace/reg-fields.py dcn_2_1_0_sh_mask.h DIG1_DIG_BE_CNTL=0x10030200
```

The register BAR is the `MAP` line whose map id has the most `R 4` accesses. The inbox ring address is the address of a command's first byte, written just before a `DMCUB_INBOX1_WPTR` write, minus (`wptr` - `0x40`).

## The first use

- **Data:** `generated/hdmi-logs/round-7-linux/` (before and after values, dmesg) and `generated/linux-live/out/trace.txt`.
- **Results:** `generated/hdmi-handover/round-7.md` (the cause of the closed display block, an old `CONFIG_MEMSIZE` read; fixed in #4714) and `round-9-lead-review.md` (the 16 differences in the HDMI enable path).
