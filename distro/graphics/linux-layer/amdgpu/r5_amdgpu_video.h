/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The lists of what a job for video may have in it. r5_amdgpu_video.c has the
 * reason; the test on a PC checks the lists alone as well.
 */
#ifndef R5_AMDGPU_VIDEO_H
#define R5_AMDGPU_VIDEO_H


#include <linux/types.h>


/* what Mesa fills up with, twice for one write (radv_amdgpu_cs.c) */
#define MESA_NOTHING	0x81ff

/* Mesa, ac_vcn.h and ac_vcn_dec.h */
#define ENGINE_INFO		0x30000001
#define SIGNATURE		0x30000002
#define DECODE_BUFFER	0x00000001
#define WRITE_MEMORY	0x33000001
#define TIMESTAMP		0x31000001
#define ENGINE_COMMON	1
#define ENGINE_DECODE	3


struct r5_amdgpu_registers {
	u32 data0, data1, data2, command, control, nothing;
};

/*	As the engine itself names them; Mesa, ac_vcn_dec.c, and "internal" in amdgpu's
	vcn_v2_0.c, vcn_v2_5.c and vcn_v3_0.c. */
static const struct r5_amdgpu_registers kVcn2 = {
	0x504, 0x505, 0x54c, 0x503, 0x506, 0x53f
};
static const struct r5_amdgpu_registers kVcn25 = {
	0x10, 0x11, 0x68, 0x0f, 0x26d, 0x29
};


/* Mesa's RDECODE_CMD_*, without the one for films with copy protection. */
static inline bool
is_command(u32 value)
{
	/* bit 31 makes it one of the kernel's (VCN_DEC_KMD_CMD) */
	if ((value & 1) != 0)
		return false;
	switch (value >> 1) {
		case 0x000:		/* the message */
		case 0x001:		/* the pictures that others are made from */
		case 0x002:		/* the new picture */
		case 0x003:		/* the answer */
		case 0x004:		/* chances */
		case 0x005:		/* the session */
		case 0x100:		/* the film */
		case 0x204:		/* scaling lists */
		case 0x206:		/* the context */
		case 0x800:		/* write a word at an address of the program */
			return true;
	}
	return false;
}


/* The place of the first word that is not allowed, or "count". */
static inline u32
check_registers(const struct r5_amdgpu_registers* registers, const u32* words,
	u32 count)
{
	u32 i;

	for (i = 0; i + 1 < count; i += 2) {
		const u32 value = words[i + 1];

		/* a header with more than a register has another kind or a count */
		if (words[i] == registers->data0 || words[i] == registers->data1
			|| words[i] == registers->data2 || words[i] == registers->nothing)
			continue;
		if (words[i] == registers->command && is_command(value))
			continue;
		if (words[i] == registers->control && value == 1)
			continue;
		if (words[i] == MESA_NOTHING && value == MESA_NOTHING)
			continue;
		return i;
	}
	return i;
}


/*	Packages of an engine come after its ENGINE_INFO, which also says how many bytes
	they are together. A package that only one of the two counts knows is refused. */
static inline u32
check_packages(const u32* words, u32 count)
{
	u32 engine = 0;
	u32 end = 0;
	u32 at = 0;

	while (at < count) {
		u32 size;
		bool good;

		if (count - at < 2)
			return at;
		size = words[at] / 4;
		if (words[at] % 4 != 0 || size < 2 || size > count - at)
			return at;
		switch (words[at + 1]) {
			case ENGINE_INFO:
				good = at == end && size == 4 && words[at + 3] % 4 == 0
					&& words[at + 3] / 4 > size
					&& words[at + 3] / 4 <= count - at
					&& (words[at + 2] == ENGINE_COMMON
						|| words[at + 2] == ENGINE_DECODE);
				if (good) {
					engine = words[at + 2];
					end = at + words[at + 3] / 4;
				}
				break;
			case SIGNATURE:
				good = at == end && size == 4;
				end += size;
				break;
			case DECODE_BUFFER:
				good = engine == ENGINE_DECODE && size == 2 + 33;
				break;
			case WRITE_MEMORY:
				good = engine == ENGINE_COMMON && size == 2 + 3;
				break;
			case TIMESTAMP:
				good = engine == ENGINE_COMMON && size == 2 + 2;
				break;
			default:
				good = false;
		}
		if (!good || at + size > end)
			return at;
		at += size;
	}
	return at == end ? at : 0;
}


#endif	/* R5_AMDGPU_VIDEO_H */
