/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M11 step 3b: sharing a GPU buffer with app_server (docs/APP-SERVER-
 * COMPOSITOR.md, "Zero-copy design"). The export number, the rights
 * check, the expiry, the slot limits and the reference count. Pure
 * functions, so the host test (scripts/test-r5-share.cpp) covers every
 * case. The kernel (r5_gpu_core.cpp) calls them under the GPU lock.
 */

#ifndef R5_SHARE_H
#define R5_SHARE_H

#include <stdint.h>
#include <string.h>

#include "r5_gpu.h"

/* Starting values (decision 15b). The stick measures the real ones. */
#define R5_SHARE_EXPORTS_PER_FILE 32u
#define R5_SHARE_LIFE_US 5000000ll
#define R5_SHARE_MAX_BO 1024u
#define R5_SHARE_MAX_FILE_BO 512u
#define R5_SHARE_RESERVE 64u

#define R5_SHARE_BYTES 16u
/* The largest window image app_server imports: it refuses a larger one
 * before it makes any Vulkan buffer for it. The kernel's largest buffer
 * (max_bo_bytes below) is at least this; since 16 Dec 2026 it is the
 * GTT a file may hold, on every vendor (r5_gpu_core.cpp). */
#define R5_SHARE_MAX_IMAGE_BYTES (64ull * 1024ull * 1024ull)

/* One pending export. backing is an index into the kernel's backing
 * table; the record holds one reference on it. */
typedef struct {
	int			live;
	uint8_t		token[R5_SHARE_BYTES];
	uint32_t	backing;
	int32_t		team;
	int64_t		made;
	uint32_t	target;
} r5_share_export;

enum {
	R5_SHARE_OK = 0,
	R5_SHARE_CALLER = 1,	/* not app_server */
	R5_SHARE_TEAM = 2,		/* not the team pinned at export */
	R5_SHARE_TOKEN = 3,		/* no such number, or already imported */
	R5_SHARE_EXPIRED = 4,	/* older than R5_SHARE_LIFE_US */
	R5_SHARE_LOST = 5,		/* the exporting file lost its context */
	R5_SHARE_LIMIT = 6,		/* R5_SHARE_EXPORTS_PER_FILE pending */
	R5_SHARE_TARGET = 7,	/* a target, team or flag version 1 refuses */
	R5_SHARE_FILE = 8,		/* this file holds R5_SHARE_MAX_FILE_BO */
	R5_SHARE_SYSTEM = 9,	/* every slot is taken */
	R5_SHARE_RESERVE_LEFT = 10	/* only app_server's reserve is left */
};


/* The word that the refusal line carries (BO_IMPORT <why>). */
static inline const char*
r5_share_reason(int reason)
{
	switch (reason) {
		case R5_SHARE_OK: return "ok";
		case R5_SHARE_CALLER: return "caller";
		case R5_SHARE_TEAM: return "team";
		case R5_SHARE_TOKEN: return "token";
		case R5_SHARE_EXPIRED: return "expired";
		case R5_SHARE_LOST: return "lost";
		case R5_SHARE_LIMIT: return "limit";
		case R5_SHARE_TARGET: return "target";
		case R5_SHARE_FILE: return "handles";
		case R5_SHARE_SYSTEM: return "slots";
		case R5_SHARE_RESERVE_LEFT: return "reserve";
	}
	return "unknown";
}


/* The export number. The low half is the counter times an odd constant:
 * a bijection, so two counters never give the same number, and numbers
 * that follow each other are not consecutive. The high half is two
 * values of secure_random_value(). The counter starts at 1 and only goes
 * up, so no number is ever given out twice. Not a secret: the rights
 * check below is the boundary. */
static inline void
r5_share_make_token(uint64_t counter, uint32_t random0, uint32_t random1,
	uint8_t token[R5_SHARE_BYTES])
{
	uint64_t low = counter * 0x9e3779b97f4a7c15ull;
	uint64_t high = ((uint64_t)random0 << 32) | (uint64_t)random1;
	for (uint32_t i = 0; i < 8; i++) {
		token[i] = (uint8_t)(low >> (i * 8));
		token[8 + i] = (uint8_t)(high >> (i * 8));
	}
}


/* Younger than five seconds is still valid. */
static inline int
r5_share_expired(int64_t now, int64_t made)
{
	return now - made >= R5_SHARE_LIFE_US;
}


/* The live record with this number, or -1. */
static inline int
r5_share_find(const r5_share_export* table, uint32_t count,
	const uint8_t token[R5_SHARE_BYTES])
{
	for (uint32_t i = 0; i < count; i++) {
		if (table[i].live
			&& memcmp(table[i].token, token, R5_SHARE_BYTES) == 0)
			return (int)i;
	}
	return -1;
}


/* The number of live records of one file. */
static inline uint32_t
r5_share_pending(const r5_share_export* table, uint32_t count)
{
	uint32_t pending = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (table[i].live)
			pending++;
	}
	return pending;
}


/* BO_EXPORT. Version 1 knows only the compositor as target. */
static inline int
r5_share_check_export(uint32_t target, uint32_t compositor, int32_t targetTeam,
	uint32_t flags, uint32_t pending)
{
	if (target != compositor || targetTeam != 0 || flags != 0)
		return R5_SHARE_TARGET;
	if (pending >= R5_SHARE_EXPORTS_PER_FILE)
		return R5_SHARE_LIMIT;
	return R5_SHARE_OK;
}


/* BO_IMPORT. record is the live record with the number, or NULL.
 * clientTeam is ServerApp::ClientTeam() of the connection the number
 * came on, passed by app_server. */
static inline int
r5_share_check_import(int callerIsAppServer, uint32_t flags,
	const r5_share_export* record, int32_t clientTeam, int64_t now,
	int exporterLost)
{
	if (!callerIsAppServer)
		return R5_SHARE_CALLER;
	if (flags != 0)
		return R5_SHARE_TARGET;
	if (record == NULL || !record->live)
		return R5_SHARE_TOKEN;
	if (r5_share_expired(now, record->made))
		return R5_SHARE_EXPIRED;
	if (record->team != clientTeam)
		return R5_SHARE_TEAM;
	if (exporterLost)
		return R5_SHARE_LOST;
	return R5_SHARE_OK;
}


/* One more buffer slot. live is the number of live slots in the system,
 * handles the number this file holds. The last R5_SHARE_RESERVE slots
 * are only for app_server. */
static inline int
r5_share_slot_check(uint32_t live, uint32_t handles, int callerIsAppServer)
{
	if (handles >= R5_SHARE_MAX_FILE_BO)
		return R5_SHARE_FILE;
	if (live >= R5_SHARE_MAX_BO)
		return R5_SHARE_SYSTEM;
	if (!callerIsAppServer && live >= R5_SHARE_MAX_BO - R5_SHARE_RESERVE)
		return R5_SHARE_RESERVE_LEFT;
	return R5_SHARE_OK;
}


/* Whether args, the args of a team_info, name app_server. Roster resolves
 * /system to /boot/system. Only half of the check: see below. */
static inline int
r5_share_app_server_path(const char* args)
{
	static const char* const kPaths[] = {
		"/system/servers/app_server",
		"/boot/system/servers/app_server"
	};
	for (uint32_t i = 0; i < sizeof(kPaths) / sizeof(kPaths[0]); i++) {
		size_t length = strlen(kPaths[i]);
		if (strncmp(args, kPaths[i], length) == 0
			&& (args[length] == '\0' || args[length] == ' '))
			return 1;
	}
	return 0;
}


/* Only app_server may import, and take the scanout. The path in the team
 * info is argv[0], which any program chooses with execv, so it is only
 * the second check: the calling team must also run with effective uid 0.
 * (Found in M11 step 3b; R5_GPU_SCANOUT_BO had the same hole since M8.) */
static inline int
r5_share_compositor_caller(uint32_t effectiveUid, const char* args)
{
	return effectiveUid == 0 && r5_share_app_server_path(args);
}


/* The error each refusal returns, so the host test checks it. The kernel
 * turns these into B_NOT_ALLOWED, B_BAD_VALUE, B_NO_MEMORY and
 * ECANCELED. */
enum {
	R5_SHARE_E_OK = 0,
	R5_SHARE_E_NOT_ALLOWED = 1,
	R5_SHARE_E_BAD_VALUE = 2,
	R5_SHARE_E_NO_MEMORY = 3,
	R5_SHARE_E_CANCELED = 4
};


static inline int
r5_share_error(int reason)
{
	switch (reason) {
		case R5_SHARE_OK:
			return R5_SHARE_E_OK;
		case R5_SHARE_CALLER:
		case R5_SHARE_TEAM:
			return R5_SHARE_E_NOT_ALLOWED;
		case R5_SHARE_LIMIT:
		case R5_SHARE_FILE:
		case R5_SHARE_SYSTEM:
		case R5_SHARE_RESERVE_LEFT:
			return R5_SHARE_E_NO_MEMORY;
		case R5_SHARE_LOST:
			return R5_SHARE_E_CANCELED;
	}
	/* token, expired, target */
	return R5_SHARE_E_BAD_VALUE;
}


/* app_server: a "free again" semaphore must belong to the team of the
 * connection the message came on. release_sem_etc does not check it. */
static inline int
r5_share_sem_ok(int32_t semTeam, int32_t clientTeam)
{
	return semTeam >= 0 && semTeam == clientTeam;
}


/* The <n> of "<driver>: buffer limit <n> reached, team <id>" (the vendor
 * driver's name, radeon_hd on AMD). */
static inline uint32_t
r5_share_limit_of(int reason)
{
	if (reason == R5_SHARE_FILE)
		return R5_SHARE_MAX_FILE_BO;
	if (reason == R5_SHARE_RESERVE_LEFT)
		return R5_SHARE_MAX_BO - R5_SHARE_RESERVE;
	return R5_SHARE_MAX_BO;
}


/* The reference count of a backing: each live slot (a parked one too)
 * and each pending export. Drop returns 1 for the last reference, the
 * one that frees the memory. A count of 0 is never dropped again. */
static inline void
r5_share_ref_hold(uint32_t* refs)
{
	(*refs)++;
}


static inline int
r5_share_ref_drop(uint32_t* refs)
{
	if (*refs == 0)
		return 0;
	(*refs)--;
	return *refs == 0;
}


/* app_server believes the kernel: the size from BO_IMPORT against the
 * width, height and pitch from the program's message. Four bytes per
 * pixel (the formats the copy path accepts). */
static inline int
r5_share_size_ok(uint32_t width, uint32_t height, uint32_t pitch,
	uint64_t bytes)
{
	if (width == 0 || height == 0 || pitch == 0)
		return 0;
	if ((uint64_t)pitch < (uint64_t)width * 4ull)
		return 0;
	return (uint64_t)pitch * (uint64_t)height <= bytes;
}


/* #6444: memory is the limit of a program, not a number of buffers. The
 * numbers of R5_SHARE_MAX_BO and R5_SHARE_MAX_FILE_BO above are what a card
 * starts with, and what stays when the size of the memory is unknown.
 * r5_share_limits_for() gives the real ones. The share cap for app_server's
 * imports stays R5_SHARE_MAX_IMAGE_BYTES. */
typedef struct {
	uint32_t	max_bo;			/* slots in the system */
	uint32_t	max_file_bo;	/* handles of one open file */
	uint32_t	reserve;		/* the last slots, only for app_server */
	uint32_t	_pad;
	uint64_t	max_bo_bytes;	/* the largest buffer */
} r5_share_limits;

/* What a buffer costs the kernel, whatever its size: its slot, its areas and
 * its page tables. The same as in the shell of a maker's driver (kBufferCost,
 * gpu-shell/Shell.h), with the same reasons. */
#define R5_SHARE_BUFFER_COST 8192ull

/* The part of the memory for GPU buffers that is only for app_server; with
 * less than 4 GB in the computer a quarter of all (kDesktopPart, the same). */
#define R5_SHARE_DESKTOP_PART (1024ull * 1024ull * 1024ull)

/* The most slots, on a computer with 256 GB or more. */
#define R5_SHARE_MAX_BO_LIMIT 1048576u


static inline void
r5_share_limits_default(r5_share_limits* limits)
{
	limits->max_bo = R5_SHARE_MAX_BO;
	limits->max_file_bo = R5_SHARE_MAX_FILE_BO;
	limits->reserve = R5_SHARE_RESERVE;
	limits->_pad = 0;
	limits->max_bo_bytes = R5_SHARE_MAX_IMAGE_BYTES;
}


/* The memory of the computer that all GPU buffers together may lock: half, as
 * Linux keeps TTM (v6.18 ttm_device.c, ttm_global_init(), num_pages /= 2). */
static inline uint64_t
r5_share_memory_limit(uint64_t memory)
{
	return memory / 2;
}


/* The last part of r5_share_memory_limit(), only for app_server: then the
 * program that asks for too much is refused, and not the desktop. */
static inline uint64_t
r5_share_desktop_part(uint64_t memory)
{
	return memory / 4 < R5_SHARE_DESKTOP_PART
		? memory / 4 : R5_SHARE_DESKTOP_PART;
}


/* The limits of a computer with this much memory. All buffers may cost the
 * kernel 1/32 of it, and a quarter of the slots is only for app_server. */
static inline void
r5_share_limits_for(r5_share_limits* limits, uint64_t memory)
{
	uint64_t slots = memory / 32 / R5_SHARE_BUFFER_COST;
	r5_share_limits_default(limits);
	if (slots > R5_SHARE_MAX_BO_LIMIT)
		slots = R5_SHARE_MAX_BO_LIMIT;
	if (slots > R5_SHARE_MAX_BO) {
		limits->max_bo = (uint32_t)slots;
		limits->reserve = limits->max_bo / 4;
		limits->max_file_bo = limits->max_bo - limits->reserve;
	}
	if (r5_share_memory_limit(memory) > limits->max_bo_bytes)
		limits->max_bo_bytes = r5_share_memory_limit(memory);
}


/* 1 when limits can be used: the reserve below the slots, a
 * file below the slots minus the reserve, and a buffer of at least one
 * page and at least the share cap (so every image app_server imports can
 * be made). Otherwise the kernel keeps the defaults. */
static inline int
r5_share_limits_ok(const r5_share_limits* limits)
{
	if (limits->max_bo == 0 || limits->max_bo > R5_SHARE_MAX_BO_LIMIT)
		return 0;
	if (limits->reserve == 0 || limits->reserve >= limits->max_bo)
		return 0;
	if (limits->max_file_bo == 0
		|| limits->max_file_bo > limits->max_bo - limits->reserve)
		return 0;
	if (limits->max_bo_bytes < R5_SHARE_MAX_IMAGE_BYTES)
		return 0;
	return 1;
}


/* r5_share_slot_check with other limits. */
static inline int
r5_share_slot_check_in(const r5_share_limits* limits, uint32_t live,
	uint32_t handles, int callerIsAppServer)
{
	if (handles >= limits->max_file_bo)
		return R5_SHARE_FILE;
	if (live >= limits->max_bo)
		return R5_SHARE_SYSTEM;
	if (!callerIsAppServer && live >= limits->max_bo - limits->reserve)
		return R5_SHARE_RESERVE_LEFT;
	return R5_SHARE_OK;
}


/* r5_share_limit_of with other limits. */
static inline uint32_t
r5_share_limit_of_in(const r5_share_limits* limits, int reason)
{
	if (reason == R5_SHARE_FILE)
		return limits->max_file_bo;
	if (reason == R5_SHARE_RESERVE_LEFT)
		return limits->max_bo - limits->reserve;
	return limits->max_bo;
}


#ifdef __cplusplus

/* What a present mark says now. */
enum r5_mark_state {
	R5_MARK_GONE,		/* it cannot be read: the image went */
	R5_MARK_NONE,		/* nothing was ever marked on it */
	R5_MARK_WAITING,	/* a job on the image still runs */
	R5_MARK_PASSED		/* every job on it is done */
};


/* Whether the image behind a present mark is done. The program can present
 * the image again during a wait. So the mark is read again after each wait,
 * until it gives a number that was waited for: then none is left.
 * read(uint64_t*) is 0 when it gave a number; wait(uint64_t) is true when
 * that job is done. *_sequence is the last number read. */
template<typename Read, typename Wait>
static inline r5_mark_state
r5_mark_wait(Read read, Wait wait, uint64_t* _sequence)
{
	uint64_t done[R5_GPU_RING_MAX];
	*_sequence = 0;
	for (uint32_t count = 0; count <= R5_GPU_RING_MAX; count++) {
		if (read(_sequence) != 0)
			return R5_MARK_GONE;
		if (*_sequence == 0)
			return R5_MARK_NONE;
		for (uint32_t i = 0; i < count; i++) {
			if (done[i] == *_sequence)
				return R5_MARK_PASSED;
		}
		if (count == R5_GPU_RING_MAX || !wait(*_sequence))
			break;
		done[count] = *_sequence;
	}
	return R5_MARK_WAITING;
}


#endif

#endif
