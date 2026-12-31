<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5OS Contributors -->
# Stick boot tools

The scripts in `distro/graphics/boot/` (`check`, `check.sh`, `boot-next`, `boot2.sh`, `check-user`, `m8-run`, `m8-boot2`, `m8-show`, `m11-vulkan`, `m11-scroll`, `m12-measure`, `m12-scenario`, `m13-measure`, `gpu-profile`, `p6-measure`) are the tools a test stick runs on the hardware. `radeon_hd` in the same folder is the boot 1 settings file, not a tool. `gpu-profile.launch` is the boot job that starts `gpu-profile` (X1 boot 54): `distro/UserBuildConfig` installs it in `/boot/system/non-packaged/data/launch`, where the system launch_daemon reads it; `gpu-profile` returns at once unless the `intel_extreme` settings say `intel_profile true`. `p6-measure` is the load and the checks of one start of GPU performance round 1, stick 2 (#5567, #5570, #5573, #5578): `boot-next` runs it on every start of `boot-next p6` (`plant-m10-stick.sh p6` plants the first start). It moves and resizes the Tracker window with `hey`, on the first start also VulkanTeapot, GLTeapot and Godot G5, and writes `~/p6/<start>/numbers.txt` and `checks.txt`.

`plant-m10-stick.sh amd` is the stick with AMD's own driver, and `amd-next` its command: which driver runs, its log, the change between the two drivers, `amd-next flips` for a desktop that the card renders, and `amd-next video` for the engine that decodes video (`docs/design/gpu-linux-core/AMD-START.md`, "The stick").

`plant-m10-stick.sh amd-default` (with `PLAY=FOLDER`) is the stick that asks whether that driver can be on by default. It puts no driver and no switch on the stick, only the command `amd-check`: two starts, the same command in both, with a second screen, the brightness, the screens off and on, and `play-test`. `r5-effects-test screens-off [seconds]` turns the screens off and on for it. Since `amd_gpu` is on by default on `0x15e7`, `amd-next r5` has no way back on that card; `amd` and `amd-flips` are for other cards. `plant-m10-stick.sh amd-hdr` is the same stick with `gpu_hdr_desktop true`, for `amd-check hdr`: two starts with the second screen plugged in, another size on that screen, and HDR on the built-in one, which has to come back after the restart.

`film-test` compares films decoded by the graphics card with those of the processor, `play-test` plays films in MediaPlayer (both for `docs/design/VIDEO-DECODE.md`), and `gpu-check` is the stick that asks whether a maker's own driver can be on by default: it hangs the card, and looks at the restart and the power off. The comment at the top of each script says how it is used.

`plant-m10-stick.sh hang` has `intel-next` too. Intel's own driver has the screen on that stick, as in every R5; `intel-next extreme` gives one start to `intel_extreme` to compare, and in one of `intel-next cpu` the processor renders. With the driver for a test on the stick (`OWN_COPY=intel_gpu_screen INTEL_GPU_SCREEN=FILE`) there are two more. With `intel-next streaks` the job `r5-screen-test.launch` runs `r5-screen-test` in that start, which measures by itself where streaks on the panel come from (#5649). With `intel-next sleep` the same job lets only the card sleep and wake up, four times. See `distro/graphics/gpu-driver/README.md`, "Intel, with the screen". `check-pre-stick.py` runs it on paper.

## Where they come from

The image installs them from source, like the rest of R5:

1. `scripts/apply-overlay.sh` copies every file of `distro/graphics/boot/` except `radeon_hd` to `data/r5_boot_tools/` in the Haiku tree, with LF line ends and mode 0755.
2. `distro/UserBuildConfig` adds them with Haiku's `AddFilesToHaikuImage system non-packaged bin`, so they land in `/boot/system/non-packaged/bin`.
3. `scripts/check-pre-stick.py` reads them back from that folder of the image and compares each with the committed file (sha256, and the executable bit). A mismatch stops the stick.

A new tool gets a line in the `r5BootTools` list in `distro/UserBuildConfig` and in `SCRIPTS` in `scripts/check-pre-stick.py`.

## Writing the driver settings

Since the home layout of 9 Dec 2026 the driver settings are the computer's: `/boot/system/settings/kernel/drivers`, which only root writes. `boot-next`, `boot2.sh`, `m8-boot2`, `iommu-next` and `wifi-next` (`distro/wifi/stick/`) write a file there with `drv_put` and remove one with `drv_rm`. As root they write it themselves. As an administrator they call `r5-machine-file` (`distro/login/MachineFileTool.cpp`), which asks the administrator prompt on Sign in's screen and sends the whole file to Login (`kMsgAdminWriteMachineFile`). Login takes only `kernel/drivers/` with `radeon_hd`, `radeon_hd_display_core_once`, `kernel`, `mt7922wifi`, `cs35l41` and `intel_extreme` (`boot-next intel`, the Intel I1a stick). A stick tool that writes another file there needs that name added to `distro/users/MachineFiles.h` first; otherwise the administrator gets "operation not allowed". The marks that a graphics driver keeps of its own starts (`radeon_hd_*_start`, `intel_extreme_*_start_try` and so on) need no name in that list: Login removes them for an administrator and never writes them. `r5-machine-file --remove` takes more than one file for one Yes. `check-pre-stick.py` runs `intel-next` and `amd-next` as somebody who is not root, with that same rule. `check` changes `radeon_hd` halfway a measurement for the copy-path run; a prompt then would switch to Sign in, so that run needs `sudo check` and is skipped otherwise.

## The old copies in mesa_radv

Until 2 Dec 2026 the tools reached the image only inside the pinned `mesa_radv-25.3.6-14` package, packed by `distro/mesa/pack-radv.py` (gone since). A change on `main` stayed out of the stick until Mesa was packed again. That package still carries those old copies in `/boot/system/bin`. They do no harm: Haiku's `PATH` (`SetupEnvironment`) puts `/boot/system/non-packaged/bin` before `/bin`, so typing `check` or `boot-next` runs the image copy. Call the tools by name, not as `/boot/system/bin/<tool>`. `pack-radv.py` no longer packed them. Mesa 26.3.2 (`mesa_radv-26.3.2-1`, #5248) is packed new by `scripts/build-gpu-packages.py` and has no `bin/` at all.
