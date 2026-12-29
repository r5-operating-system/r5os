/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_ASM_CPU_DEVICE_ID_H
#define R5_ASM_CPU_DEVICE_ID_H


/*	Intel's processors of family 6 by their model: Intel's manual, volume 4,
	table 2-1. */
#define INTEL_TIGERLAKE_L	0x8c
#define INTEL_TIGERLAKE		0x8d
#define INTEL_KABYLAKE_L	0x8e
#define INTEL_ALDERLAKE		0x97
#define INTEL_ALDERLAKE_L	0x9a
#define INTEL_KABYLAKE		0x9e
#define INTEL_COMETLAKE		0xa5
#define INTEL_ROCKETLAKE	0xa7
#define INTEL_RAPTORLAKE	0xb7
#define INTEL_RAPTORLAKE_P	0xba
#define INTEL_RAPTORLAKE_S	0xbf
/* the model in such a name; the family is always 6 here */
#define VFM_MODEL(number)	(number)


#endif	/* R5_ASM_CPU_DEVICE_ID_H */
