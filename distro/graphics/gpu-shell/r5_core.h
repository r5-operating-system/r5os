/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What R5's shell asks of the core of a graphics driver
 * (docs/design/GPU-LINUX-CORE.md, section 7). Only plain types: the shell knows
 * nothing of the core's own, and the core nothing of Haiku's.
 */
#ifndef R5_CORE_H
#define R5_CORE_H


#include <stdint.h>

#include "r5_gpu.h"


#ifdef __cplusplus
extern "C" {
#endif


struct r5_core_card;
struct r5_core_file;	/* one address space, with one context */
struct r5_core_bo;		/* counted by the core; the shell has one reference */
struct r5_core_fence;	/* the same */

/* what a call answers */
#define R5_CORE_OK				0
#define R5_CORE_NO_MEMORY		1
#define R5_CORE_BAD_VALUE		2
#define R5_CORE_BUSY			3	/* no room now; ask again later */
#define R5_CORE_NOT_SUPPORTED	4
#define R5_CORE_LOST			5	/* this file, or the card */
#define R5_CORE_FAILED			6

/* how a job stands */
#define R5_CORE_RUNS		0
#define R5_CORE_DONE		1
/* done without a result: its own fault, or that of another */
#define R5_CORE_GUILTY		2
#define R5_CORE_INNOCENT	3

/*	A piece of a buffer at an address. "bo" is NULL for memory without contents
	(R5_GPU_VA_PRT). */
struct r5_core_mapping {
	uint64_t			va;
	uint64_t			bytes;
	uint64_t			offset;
	struct r5_core_bo*	bo;
	uint32_t			flags;		/* R5_GPU_VA_* */
	uint32_t			memory_type;	/* with R5_GPU_VA_MEMORY_TYPE */
	void*				shell;		/* not for the core */
};

struct r5_core_job {
	uint32_t			ring;
	uint32_t			ib_count;
	const r5_gpu_ib*	ibs;
	/*	Everything the file has at an address now, in order. Only for a core that
		has no va_map(). */
	uint32_t			mapping_count;
	const struct r5_core_mapping*	mappings;
	/*	The job starts after these. They stay the shell's. */
	uint32_t			wait_count;
	struct r5_core_fence* const*	waits;
};

/* what does not change while the driver runs */
struct r5_core_facts {
	/*	The shell fills in what is about a file or about now: size, version, api_*,
		capabilities, gtt_bytes and the *_usage. */
	r5_gpu_info			info;
	const void*			vendor_block;	/* info.vendor_block_size bytes */
	/* ring 0 is the one for 3D; the shell sets R5_GPU_RING_USABLE */
	r5_gpu_engine_table	engines;
	char				name[64];
	/*	1: a file has a buffer at one address and all of it, and the commands of a
		job are in one buffer. The shell refuses anything else before the core
		hears of it. */
	uint32_t			whole_buffers;
	/*	1: the same part of a buffer may be at more than one address. Mesa does that
		on every AMD card but those of GFX 9. */
	uint32_t			more_addresses;
	uint32_t			max_ibs;		/* in one job; 0: as many as R5 takes */
	/*	How many numbers there are for the type of memory. 0: a program cannot
		choose one. */
	uint32_t			memory_types;
};

/* a picture for a screen, 32 bits for a pixel */
struct r5_core_picture {
	uint32_t			width;
	uint32_t			height;
	uint32_t			bytes_per_row;
	uint32_t			number;		/* the screens know it by this one */
	uint64_t			bytes;
	uint32_t			format;		/* R5_SCREEN_FORMAT_*, r5_screen_calls.h */
};

/*	A call may sleep, unless its line says otherwise. The shell holds the lock of
	the card, unless its line says otherwise, so none may wait for a job. An entry
	that says "or NULL" may be missing. */
struct r5_core_ops {
	/*	The maker's own name of its driver, "i915" or "amdgpu". Programs show it. */
	const char*	name;

	void	(*facts)(struct r5_core_card* card, struct r5_core_facts* facts);
	/*	True once the card is gone for good: then no fence comes any more. */
	int		(*lost)(struct r5_core_card* card);

	/*	The thread that calls is going to make other calls, and may be new to the
		core. R5_CORE_NO_MEMORY: it may make none now. Without the lock. Or
		NULL. */
	int		(*enter)(struct r5_core_card* card);

	/*	Without the lock. */
	int		(*file_open)(struct r5_core_card* card, struct r5_core_file** _file);
	/*	Jobs that run may go on. Without the lock. */
	void	(*file_close)(struct r5_core_file* file);
	/*	After a job of this file was the guilty one: a new context, or it stays
		R5_CORE_LOST. Jobs of the context before may still run. */
	int		(*file_renew)(struct r5_core_file* file);
	/*	The last file is closed that this team opened, or used after fork(). Until
		this returns no call of that team comes. Without the lock. Or NULL. */
	void	(*team_gone)(struct r5_core_card* card, int32_t team);

	/*	Zeros, always: the memory may have been another program's. The flags are
		R5_GPU_BO_*; the core takes off what it does not do. Without the lock. */
	int		(*bo_create)(struct r5_core_file* file, uint32_t domain,
				uint32_t* flags, uint64_t bytes, struct r5_core_bo** _bo);
	/*	The core keeps the memory until the jobs that use it are done. */
	void	(*bo_put)(struct r5_core_bo* bo);
	/*	Shows all of it in the team that calls. *_area is Haiku's number of the
		area. */
	int		(*bo_map)(struct r5_core_bo* bo, int32_t* _area);

	/*	Both, or both NULL: then every job brings the list, and there is no
		R5_GPU_VA_PRT. A mapping of a buffer comes where nothing is, or where
		memory without contents was. va_clear() leaves nothing between its two
		addresses, and may cut memory without contents, never a buffer. */
	int		(*va_map)(struct r5_core_file* file,
				const struct r5_core_mapping* mapping);
	int		(*va_clear)(struct r5_core_file* file, uint64_t va, uint64_t bytes);

	/*	R5_CORE_BUSY leaves nothing behind. It says that the ring is full, or that
		another job of the file still has an address that this one needs. When
		nothing of the ring or the file runs and it still says so after 100 ms, the
		file is lost. */
	int		(*submit)(struct r5_core_file* file, const struct r5_core_job* job,
				struct r5_core_fence** _fence);
	/*	1 while the ring takes jobs. Not asked for ring 0. NULL: always. */
	int		(*ring_usable)(struct r5_core_card* card, uint32_t ring);

	/*	R5_CORE_RUNS and so on. Does not sleep. */
	int		(*fence_state)(struct r5_core_fence* fence);
	/*	Calls the hook once when the job is done, also when that was already so.
		Any thread, any lock, interrupts off. */
	void	(*fence_hook)(struct r5_core_fence* fence, void (*hook)(void* cookie),
				void* cookie);
	/*	A program is going to wait for it. Or NULL. */
	void	(*fence_hurry)(struct r5_core_fence* fence);
	/*	After this the hook is not called any more, and does not run. */
	void	(*fence_put)(struct r5_core_fence* fence);

	/*	Without the lock, all three. Or NULL. */
	int		(*read_reg)(struct r5_core_card* card, uint32_t offset,
				uint32_t instance, uint32_t* _value);
	void	(*read_sensors)(struct r5_core_card* card, r5_gpu_sensors* sensors);
	/*	May add the firmware's own figure to an engine. */
	void	(*read_activity)(struct r5_core_card* card,
				r5_gpu_activity* activity);

	/*	A buffer that a screen can show, for app_server. With "own" it is the one
		app_server already has from the screens, and the core fills in the size.
		Without, it is a new one of the size in "picture", with zeros. Without the
		lock. Or NULL: the core has no screens. */
	int		(*scanout)(struct r5_core_file* file, int own,
				struct r5_core_picture* picture, struct r5_core_bo** _bo);
};


#ifdef __cplusplus
}
#endif


#endif	/* R5_CORE_H */
