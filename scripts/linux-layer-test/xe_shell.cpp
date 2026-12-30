/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Programs on R5's shell, with Intel's own driver for its newest cards behind it
 * and the made-up card of xe_card.c behind that. The programs are those of
 * shell.cpp and their commands those of i915_programs.h: they are the same on these
 * cards.
 */


#define SHELL_I915
#include "shell.cpp"

extern "C" {
#include "r5_xe.h"
#include "xe_card.h"

/* xe.c */
void xe_shell(int seconds, int lose);
}


/* What a program sees of a buffer is also an area of this test. */
static int
map_buffer(r5_core_bo* bo, int32_t* _area)
{
	int32_t area = -1;
	int status = kXeCore.bo_map(bo, &area);
	if (status != R5_CORE_OK)
		return status;
	host_pages* pages = (host_pages*)calloc(1, sizeof(host_pages));
	pages->base = host_area_address(area);
	pages->gone = host_area_gone;
	pthread_mutex_lock(&gHostAreaLock);
	*_area = host_area_add(tHostTeam, 0, pages);
	pthread_mutex_unlock(&gHostAreaLock);
	return R5_CORE_OK;
}


static void
team_gone(r5_core_card* card, int32_t team)
{
	atomic_add(&gTeamsGone, 1);
	kXeCore.team_gone(card, team);
}


int
i915_teams_gone(void)
{
	return atomic_get_and_set(&gTeamsGone, 0);
}


/* What the shell says of the card, and parts of a buffer at two places, which i915
 * does not have. */
static void
test_places()
{
	const uint64 va = CARD_VA + 20 * B_PAGE_SIZE;
	R5Shell::Settings settings = { "made up", true, false, false, true, true };
	gCard = new Card(shell_card_start(), CARD_OPS, settings);
	CHECK(gCard->Init() == B_OK);
	be_team(20);
	Program a;
	memset(&a, 0, sizeof(a));
	CHECK(a.Start());
	r5_gpu_info info = make<r5_gpu_info>();
	CHECK(a.Call(R5_GPU_GET_INFO, &info, sizeof(info)) == B_OK);
	CHECK(info.vendor == 0x8086);
	CHECK(info.device == (xe_card_has_memory() ? 0xe20b : 0x64a0));

	r5_gpu_bo bo = make<r5_gpu_bo>();
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = 2 * B_PAGE_SIZE;
	CHECK(a.Call(R5_GPU_BO_CREATE, &bo, sizeof(bo)) == B_OK);
	CHECK(a.Call(R5_GPU_BO_MAP, &bo, sizeof(bo)) == B_OK);
	uint32* words = (uint32*)seen(bo.area, a.team);
	// the second page first, and the first one after it
	for (uint32 i = 0; i < 2; i++) {
		r5_gpu_va in = make<r5_gpu_va>();
		in.context = 1;
		in.handle = bo.handle;
		in.gpu_va = va + i * B_PAGE_SIZE;
		in.bo_offset = (1 - i) * B_PAGE_SIZE;
		in.map_bytes = B_PAGE_SIZE;
		CHECK(a.Call(R5_GPU_VA_MAP, &in, sizeof(in)) == B_OK);
	}
	put_word(words, 5);
	put_word(words + B_PAGE_SIZE / 4, 7);
	put_command(a.command, 0, CARD_COUNT, 1, va, 0);
	put_command(a.command, 1, CARD_COUNT, 2, va + B_PAGE_SIZE, 0);
	CHECK(a.Sync(R5_GPU_SYNCOBJ_SIGNAL, 1, 1) == B_OK);
	CHECK(a.Submit(0, 0, 1, 2) == B_OK);
	CHECK(a.Submit(0, 1, 2, 3) == B_OK);
	CHECK(a.Sync(R5_GPU_SYNCOBJ_WAIT, 1, 3, 20000000) == B_OK);
	CHECK(get_word(words + B_PAGE_SIZE / 4) == 22);
	CHECK(get_word(words) == 17);
	CHECK(a.Call(R5_GPU_BO_FREE, &bo, sizeof(bo)) == B_OK);
	CHECK(a.Chain(false));
	a.Stop();
	host_team_ends(a.team);
	delete gCard;
	gCard = NULL;
	shell_card_end();
	CHECK(host_areas_left() == 0);
}


void
xe_shell(int seconds, int lose)
{
	gI915Ops = kXeCore;
	gI915Ops.bo_map = map_buffer;
	gI915Ops.team_gone = team_gone;
	if (lose) {
		run_programs(500000, true);
		return;
	}
	test_places();
	run_openers();
	run_programs(seconds * 1000000, false);
}
