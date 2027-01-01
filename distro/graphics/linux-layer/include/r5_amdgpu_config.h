/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The choices that AMD's driver leaves to who builds it. Included before
 * everything else in every file of it. What is not named here is off: programs
 * that calculate through /dev/kfd (HSA_AMD), sound (DRM_AMD_ACP) and the camera
 * (DRM_AMD_ISP). scripts/linux-core.py has the same names for the list of files:
 * AMD's Makefiles leave a file out without a word when one is missing there.
 */
#ifndef R5_AMDGPU_CONFIG_H
#define R5_AMDGPU_CONFIG_H


/* memory can be written in bursts; without these two the driver never asks */
#define CONFIG_MTRR		1
#define CONFIG_X86_PAT	1

/* the screen, and the calculations with floating point that it needs */
#define CONFIG_DRM_AMD_DC		1
#define CONFIG_DRM_AMD_DC_FP	1
/* and that of the cards of before 2018, whose screen part is called DCE */
#define CONFIG_DRM_AMD_DC_DCE	1
#define CONFIG_DRM_AMD_DC_SI	1

/* the cards of before 2015: GCN 1 and GCN 2 */
#define CONFIG_DRM_AMDGPU_SI	1
#define CONFIG_DRM_AMDGPU_CIK	1

/*	Whether the computer has power from the wall. Nothing in R5's kernel knows it, and
	r5_system.h says that. amdgpu makes "no" of that, and gives a card the limits of
	a battery. A card on a board of its own is in a computer without one, so it hears
	"yes"; one in the processor keeps "not known". In a laptop with a separate card
	that is wrong while its plug is out. For the files that have the card as
	"adev"; the light behind a screen (amdgpu_dm_backlight.c) is of a laptop and keeps
	what it had. */
#ifdef R5_AMDGPU_POWER
#include <r5_system.h>
#undef power_supply_is_system_supplied
#define power_supply_is_system_supplied() \
	((adev->flags & AMD_IS_APU) != 0 ? -ENOSYS : 1)
#endif


#endif	/* R5_AMDGPU_CONFIG_H */
