/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The choices that AMD's driver leaves to who builds it. Included before
 * everything else in every file of it. What is not named here is off: programs
 * that calculate through /dev/kfd (HSA_AMD),
 * sound (DRM_AMD_ACP), the camera (DRM_AMD_ISP), and the cards from before 2015
 * (DRM_AMDGPU_SI and _CIK).
 */
#ifndef R5_AMDGPU_CONFIG_H
#define R5_AMDGPU_CONFIG_H


/* memory can be written in bursts; without these two the driver never asks */
#define CONFIG_MTRR		1
#define CONFIG_X86_PAT	1

/* the screen, and the calculations with floating point that it needs */
#define CONFIG_DRM_AMD_DC		1
#define CONFIG_DRM_AMD_DC_FP	1


#endif	/* R5_AMDGPU_CONFIG_H */
