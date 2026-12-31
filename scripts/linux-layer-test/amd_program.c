/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What Mesa asks of R5's side of AMD's driver, on every kind of card: memory in and
 * behind the window, one buffer at two addresses, a register, and a job.
 */


#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/slab.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "amd_card.h"
#include "amd_program.h"
#include "r5_amdgpu.h"
#include "test.h"


#define SMALL			(64ul << 10)
#define PLACE			0x200000000ull


static struct r5_core_bo*
buffer(struct r5_core_file* file, uint32_t domain, uint32_t flags, uint64_t bytes)
{
	struct r5_core_bo* bo = NULL;

	CHECK(kAmdgpuCore.bo_create(file, domain, &flags, bytes, &bo) == R5_CORE_OK);
	return bo;
}


static void
see(struct r5_core_bo* bo, bool ofCard)
{
	unsigned int value = 0x52354f53;
	int32_t area = -1;
	char* view;

	CHECK(kAmdgpuCore.bo_map(bo, &area) == R5_CORE_OK);
	if (area < 0)
		return;
	view = host_area_address(area);
	CHECK(host_fault(view) == 0 && host_fault(view + SMALL - 4) == 0);
	if (!ofCard) {
		CHECK(host_word(view, &value, true));
		value = 0;
		CHECK(host_word(view, &value, false) && value == 0x52354f53);
	}
	host_area_gone(view);
}


static void
at_address(struct r5_core_file* file, struct r5_core_bo* bo, uint64_t place,
	uint64_t bytes, uint32_t flags)
{
	struct r5_core_mapping mapping = {
		.va = place, .bytes = bytes, .bo = bo,
		.flags = R5_GPU_VA_READ | R5_GPU_VA_WRITE | R5_GPU_VA_EXEC | flags
	};

	CHECK(kAmdgpuCore.va_map(file, &mapping) == R5_CORE_OK);
}


static void
job(struct r5_core_file* file, uint32_t ring)
{
	r5_gpu_ib commands = { .gpu_va = PLACE, .dwords = 256 };
	struct r5_core_job job = { .ring = ring, .ib_count = 1, .ibs = &commands };
	struct r5_core_fence* fence = NULL;
	int i;

	CHECK(kAmdgpuCore.submit(file, &job, &fence) == R5_CORE_OK);
	if (fence == NULL)
		return;
	for (i = 0; i < 200 && kAmdgpuCore.fence_state(fence) == R5_CORE_RUNS; i++)
		msleep(10);
	CHECK(kAmdgpuCore.fence_state(fence) == R5_CORE_DONE);
	kAmdgpuCore.fence_put(fence);
}


/* amdgpu itself refuses this one, after it has begun with it: commands longer than a
 * card can take. */
static void
refused_job(struct r5_core_file* file)
{
	r5_gpu_ib commands = { .gpu_va = PLACE, .dwords = 0x3ffffff };
	struct r5_core_job job = { .ib_count = 1, .ibs = &commands };
	struct r5_core_fence* fence = NULL;

	CHECK(kAmdgpuCore.submit(file, &job, &fence) == R5_CORE_BAD_VALUE);
	CHECK(fence == NULL);
}


void
amd_program(struct r5_core_card* card)
{
	struct r5_core_facts* facts = kzalloc(sizeof(*facts), GFP_KERNEL);
	struct r5_core_file* file = NULL;
	struct r5_core_bo* small;
	struct r5_core_bo* large;
	struct r5_core_bo* shared;
	uint64_t window, all;
	uint32_t value = 0;

	kAmdgpuCore.facts(card, facts);
	window = facts->info.visible_vram_bytes;
	all = facts->info.vram_bytes;
	printk("program: device %#x, %llu MB, %llu MB of it in the window, addresses from "
		"%#llx to %#llx, %u rings\n", facts->info.device, all >> 20, window >> 20,
		facts->info.va_offset, facts->info.va_max, facts->engines.ring_count);
	/* 0 when all of it is there: always with the computer's own memory */
	CHECK(window < all && (window != 0) == (amd_card_window() != 0));
	CHECK(kAmdgpuCore.file_open(card, &file) == R5_CORE_OK);
	if (file == NULL)
		goto out;

	small = buffer(file, R5_GPU_DOMAIN_VRAM, R5_GPU_BO_CPU_ACCESS, SMALL);
	shared = buffer(file, R5_GPU_DOMAIN_GTT, R5_GPU_BO_WC, SMALL);
	/* more than the window, where the card has that much */
	large = buffer(file, R5_GPU_DOMAIN_VRAM, 0,
		window != 0 ? window + (64ull << 20) : 64ull << 20);
	see(small, true);
	see(shared, false);

	at_address(file, small, PLACE, SMALL, 0);
	/* RADV has every buffer twice on the oldest cards, and parts of one elsewhere */
	at_address(file, small, PLACE + 0x100000000ull, SMALL, 0);
	at_address(file, shared, PLACE + 0x10000000ull, SMALL, R5_GPU_VA_UNCACHED);
	at_address(file, large, PLACE + 0x40000000ull,
		window != 0 ? window + (64ull << 20) : 64ull << 20, 0);
	job(file, 0);
	/* nothing stays locked after it */
	refused_job(file);
	job(file, 0);

	/* GB_TILE_MODE0, which Mesa reads on the cards before Vega; and none that is not
	   on amdgpu's list */
	if (amd_card_asks_registers())
		CHECK(kAmdgpuCore.read_reg(card, 0x2644, ~0u, &value) == R5_CORE_OK);
	CHECK(kAmdgpuCore.read_reg(card, 0x2, ~0u, &value) == R5_CORE_BAD_VALUE);

	CHECK(kAmdgpuCore.va_clear(file, PLACE, 0x200000000ull) == R5_CORE_OK);
	job(file, 0);
	kAmdgpuCore.bo_put(large);
	kAmdgpuCore.bo_put(shared);
	kAmdgpuCore.bo_put(small);
	kAmdgpuCore.file_close(file);
	if (amd_card_has_screen())
		amd_debugger(card);
	amd_link();
out:
	kfree(facts);
}
