# One list of AMD's umr

`dcn_4_1_0.reg` is `database/ip/dcn_4_1_0.reg` of umr, the tool with which AMD looks at its cards: https://gitlab.freedesktop.org/tomstdenis/umr, commit `5ff3c0504af20355c07e36c50a5c8ba3d11b6b47` (25 May 2025, the last one that changed this file). Unmodified. MIT, Copyright 2017 Advanced Micro Devices, Inc.; the text is in `LICENSE`. sha256 `8d80af10794dafccc1f358d55e21da904a09d57587e9c6f54d1484312f80c353`.

It names the registers of DCN 4.1, the screen part of AMD's cards of 2025, and the bits in them. Linux has the same as `dcn_4_1_0_sh_mask.h`, but that file has no licence text, in Linux 7.3.11 and in the trees where it was looked for on 29 Dec 2026 (Linux's `master`, AMD's `amd-staging-drm-next` and ROCm's kernel). So it is not opened and not used. `scripts/linux-core.py registers` writes the header from umr's list when the driver is built.

**Checked:** the same script makes from umr's `dcn_3_2_1.reg` exactly the 48,984 names and values of Linux's `dcn_3_2_1_sh_mask.h`, which is MIT.

Only the build of `docs/design/GPU-LINUX-CORE.md` uses it. No image has it.
