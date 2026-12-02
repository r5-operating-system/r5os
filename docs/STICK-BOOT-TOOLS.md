<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5OS Contributors -->
# Stick boot tools

The scripts in `distro/graphics/boot/` (`check`, `check.sh`, `boot-next`, `boot2.sh`, `check-user`, `m8-run`, `m8-boot2`, `m8-show`, `m11-vulkan`, `m11-scroll`, `m12-measure`, `m12-scenario`, `m13-measure`) are the tools a test stick runs on the hardware. `radeon_hd` in the same folder is the boot 1 settings file, not a tool.

## Where they come from

The image installs them from source, like the rest of R5:

1. `scripts/apply-overlay.sh` copies every file of `distro/graphics/boot/` except `radeon_hd` to `data/r5_boot_tools/` in the Haiku tree, with LF line ends and mode 0755.
2. `distro/UserBuildConfig` adds them with Haiku's `AddFilesToHaikuImage system non-packaged bin`, so they land in `/boot/system/non-packaged/bin`.
3. `scripts/check-pre-stick.py` reads them back from that folder of the image and compares each with the committed file (sha256, and the executable bit). A mismatch stops the stick.

A new tool gets a line in the `r5BootTools` list in `distro/UserBuildConfig` and in `SCRIPTS` in `scripts/check-pre-stick.py`.

## The old copies in mesa_radv

Until 2 Dec 2026 the tools reached the image only inside the pinned `mesa_radv-25.3.6-14` package, packed by `distro/mesa/pack-radv.py`. A change on `main` stayed out of the stick until Mesa was packed again. That package still carries those old copies in `/boot/system/bin`. They do no harm: Haiku's `PATH` (`SetupEnvironment`) puts `/boot/system/non-packaged/bin` before `/bin`, so typing `check` or `boot-next` runs the image copy. Call the tools by name, not as `/boot/system/bin/<tool>`. `pack-radv.py` no longer packs them, so the next Mesa package drops the old copies.
