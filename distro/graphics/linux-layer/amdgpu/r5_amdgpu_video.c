/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a program may send to the engine that decodes video
 * (docs/design/VIDEO-DECODE.md, section 3).
 *
 * On VCN 2 and 3 the commands are a list of writes to registers. One of those
 * registers takes a command, and the kernel's own ring uses the same register with
 * a command that writes any register of the card. amdgpu leaves the difference to
 * the engine. Here only what Mesa sends goes through: five registers, "nothing",
 * and the commands that name a buffer. On VCN 4 and 5 the commands are packages,
 * and there is a list of those.
 *
 * A program can still write to its buffer after a check. So the card does not run
 * the program's buffer but a copy, at an address that no program can map and that
 * the card may only read.
 */


#include <drm/drm_print.h>
#include <drm/gpu_scheduler.h>

#include "amdgpu.h"
#include "amdgpu_cs.h"
#include "amdgpu_object.h"
#include "amdgpu_vcn.h"
#include "amdgpu_vm.h"

#include "r5_amdgpu_card.h"
#include "r5_amdgpu_video.h"


/*	The copies of the last jobs of a file. RADV needs less than 100 words for a
	picture, so the commands of 40 pictures fit in one job. */
#define PLACES			8
#define PLACE_BYTES		(16u << 10)
#define COMMANDS_BYTES	(PLACES * PLACE_BYTES)
/* where a piece of commands may start, as amdgpu says it (HW_IP_INFO) */
#define PIECE_ALIGN		256

struct r5_amdgpu_commands {
	struct r5_core_bo* bo;
	/* of the job whose commands are in that place */
	struct dma_fence* last[PLACES];
	u32 next;
	bool taken;
};


/* #pragma mark - the card */


bool
r5_amdgpu_video_known(struct r5_core_card* card, u32 kind)
{
	const u32 version = amdgpu_ip_version(card->amd, VCN_HWIP, 0);
	const struct r5_amdgpu_registers* registers = NULL;
	const struct amdgpu_vcn_inst* engine;
	u32 first = 0;

	/* of two engines the first may be turned off for good */
	while (first + 1 < card->amd->vcn.num_vcn_inst
		&& (card->amd->vcn.harvest_config & (1u << first)) != 0)
		first++;
	engine = &card->amd->vcn.inst[first];
	if (kind == AMDGPU_HW_IP_VCN_DEC && version >= IP_VERSION(2, 0, 0)
		&& version < IP_VERSION(4, 0, 0)) {
		registers = version < IP_VERSION(2, 5, 0) ? &kVcn2 : &kVcn25;
		if (engine->internal.data0 != registers->data0
			|| engine->internal.data1 != registers->data1
			|| engine->internal.cmd != registers->command
			|| engine->internal.nop != registers->nothing)
			registers = NULL;
	}
	if (registers == NULL && (kind != AMDGPU_HW_IP_VCN_ENC
			|| version < IP_VERSION(4, 0, 0) || version >= IP_VERSION(6, 0, 0)
			|| !engine->using_unified_queue)) {
		drm_info(adev_to_drm(card->amd), "r5: no video, nothing checks the jobs "
			"for this engine (%#x)\n", version);
		return false;
	}
	card->videoRegisters = registers;
	/* the end of what programs can map */
	card->block.device.virtual_address_max -= COMMANDS_BYTES;
	card->videoCommands = card->block.device.virtual_address_max;
	return true;
}


/* #pragma mark - files */


int
r5_amdgpu_video_open(struct r5_core_file* file)
{
	struct r5_core_mapping place = {
		.va = file->card->videoCommands,
		.bytes = COMMANDS_BYTES,
		.flags = R5_GPU_VA_READ,
	};
	struct r5_amdgpu_commands* commands;
	uint32_t flags = 0;
	int status;

	if (file->card->videoCommands == 0)
		return R5_CORE_OK;
	commands = kzalloc_obj(*commands);
	if (commands == NULL)
		return R5_CORE_NO_MEMORY;
	status = kAmdgpuCore.bo_create(file, R5_GPU_DOMAIN_GTT, &flags,
		COMMANDS_BYTES, &commands->bo);
	if (status != R5_CORE_OK) {
		kfree(commands);
		return status;
	}
	file->commands = commands;
	place.bo = commands->bo;
	status = kAmdgpuCore.va_map(file, &place);
	if (status != R5_CORE_OK)
		r5_amdgpu_video_close(file);
	return status;
}


/*	Jobs may still run. amdgpu takes the address away after them, and keeps the
	memory until then. */
void
r5_amdgpu_video_close(struct r5_core_file* file)
{
	struct r5_amdgpu_commands* commands = file->commands;
	u32 i;

	if (commands == NULL)
		return;
	file->commands = NULL;
	kAmdgpuCore.bo_put(commands->bo);
	for (i = 0; i < PLACES; i++)
		dma_fence_put(commands->last[i]);
	kfree(commands);
}


/* #pragma mark - jobs */


/*	Where a card has two engines, only the first one decodes every format, and
	amdgpu would wait for the jobs before to go there. */
void
r5_amdgpu_video_engine(struct r5_core_file* file, u32 kind,
	struct drm_sched_entity* entity)
{
	drm_sched_entity_modify_sched(entity,
		file->card->amd->gpu_sched[kind][AMDGPU_RING_PRIO_DEFAULT].sched, 1);
}


/* Takes the commands of one piece, and says how many bytes of the place it needs. */
static int
take_piece(struct r5_core_file* file, struct amdgpu_cs_parser* parser,
	struct amdgpu_ib* piece, u8* place, u64 address, u32 room)
{
	struct amdgpu_device* adev = file->card->amd;
	struct amdgpu_bo_va_mapping* mapping;
	const u64 from = piece->gpu_addr & AMDGPU_GMC_HOLE_MASK;
	const u32 count = piece->length_dw;
	struct amdgpu_bo* bo;
	u32* words = (u32*)place;
	void* source;
	int status;
	u32 good;

	/* one word more: amdgpu's own look at packages stops at a zero */
	if (count == 0 || count >= room / 4)
		return -EINVAL;
	status = amdgpu_cs_find_mapping(parser, from, &bo, &mapping);
	if (status != 0)
		return status;
	/* a program can name the place of the copies too, and has nothing there */
	if (bo == gem_to_amdgpu_bo(file->commands->bo->own.object) || from % 4 != 0
		|| from + count * 4 > (mapping->last + 1) * AMDGPU_GPU_PAGE_SIZE)
		return -EINVAL;
	status = amdgpu_bo_kmap(bo, &source);
	if (status != 0)
		return status;
	memcpy(words, (u8*)source + mapping->offset
		+ (from - mapping->start * AMDGPU_GPU_PAGE_SIZE), count * 4);
	amdgpu_bo_kunmap(bo);
	words[count] = 0;

	/* only the copy counts from here on */
	good = file->card->videoRegisters != NULL
		? check_registers(file->card->videoRegisters, words, count)
		: check_packages(words, count);
	if (good != count) {
		drm_err_ratelimited(adev_to_drm(adev), "r5: a job for video is refused: "
			"word %u of %u is %#x\n", good, count, words[good]);
		return -EINVAL;
	}
	piece->gpu_addr = address;
	return ALIGN((count + 1) * 4, PIECE_ALIGN);
}


/*	The buffers of the file are locked for this job already. The caller has the
	card's lock. */
int
r5_amdgpu_video_take(struct r5_core_file* file, struct amdgpu_cs_parser* parser)
{
	struct r5_amdgpu_commands* commands = file->commands;
	struct amdgpu_job* job = parser->gang_leader;
	const u32 start = commands->next * PLACE_BYTES;
	struct dma_fence* last = commands->last[commands->next];
	struct amdgpu_bo* bo = gem_to_amdgpu_bo(commands->bo->own.object);
	int status = 0;
	void* memory;
	u32 used = 0;
	u32 i;

	commands->taken = false;
	if (last != NULL && !dma_fence_is_signaled(last))
		return -EBUSY;
	status = amdgpu_bo_kmap(bo, &memory);
	if (status != 0)
		return status;
	for (i = 0; i < job->num_ibs; i++) {
		status = take_piece(file, parser, &job->ibs[i], (u8*)memory + start + used,
			file->card->videoCommands + start + used, PLACE_BYTES - used);
		if (status < 0)
			break;
		used += status;
		status = 0;
	}
	amdgpu_bo_kunmap(bo);
	commands->taken = status == 0;
	return status;
}


/* The job is on its way: its copy stays until it is done. */
void
r5_amdgpu_video_sent(struct r5_core_file* file, struct dma_fence* fence)
{
	struct r5_amdgpu_commands* commands = file->commands;

	if (commands == NULL || !commands->taken)
		return;
	commands->taken = false;
	dma_fence_put(commands->last[commands->next]);
	commands->last[commands->next] = dma_fence_get(fence);
	commands->next = (commands->next + 1) % PLACES;
}
