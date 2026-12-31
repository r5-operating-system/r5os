/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up card under R5's shell, with the layer's own threads and fences, as
 * the core of a real driver has them (r5_core.h). Each ring is a queue of work
 * that does one job at a time. A job really does something: it changes a word
 * of a buffer, so the result says in which order all jobs ran.
 */


#include <linux/dma-fence.h>
#include <linux/kref.h>
#include <linux/slab.h>
#include <linux/workqueue.h>

#include "shell_card.h"
#include "test.h"

#define RINGS		2
#define ROOM		6		/* jobs that a ring takes */
#define MAX_WAITS	64
#define TEAMS		256

uint64_t gShellCardVram = 64ull << 20;

struct r5_core_card {
	struct workqueue_struct* ring[RINGS];
	atomic_t jobs[RINGS];
	spinlock_t lock;
	u64 context;
	atomic64_t number;
	atomic_t files, buffers, fences;
	atomic_t teamsGone;
	atomic_t opened;
	atomic_t ofTeam[TEAMS];		/* open files */
	bool refuses;
	bool lost;
	bool rests;
};

struct r5_core_bo {
	struct kref ref;
	struct r5_core_card* card;
	void* memory;
	int area;
};

struct r5_core_file {
	struct kref ref;
	struct r5_core_card* card;
	int team;
	struct r5_core_bo* page[CARD_PAGES];
	u32 offset[CARD_PAGES];
	bool lost;
};

struct r5_core_fence {
	struct dma_fence fence;
	struct dma_fence_cb callback;
	void (*hook)(void* cookie);
	void* cookie;
	struct work_struct work;
	struct r5_core_file* file;
	u32 ring;
	u32 count;
	u64 command[8];
	u32 waitCount;
	struct dma_fence* waits[MAX_WAITS];
	/* what the file had when it gave the job */
	struct r5_core_bo* page[CARD_PAGES];
	u32 offset[CARD_PAGES];
};

static struct r5_core_card sCard;


static void
called(void)
{
	CHECK(!READ_ONCE(sCard.rests));
}


/* #pragma mark - buffers and files */


static void
bo_free(struct kref* ref)
{
	struct r5_core_bo* bo = container_of(ref, struct r5_core_bo, ref);

	shell_free_memory(bo->area);
	atomic_dec(&bo->card->buffers);
	kfree(bo);
}


static void
bo_drop(struct r5_core_bo* bo)
{
	if (bo != NULL)
		kref_put(&bo->ref, bo_free);
}


static void
file_free(struct kref* ref)
{
	struct r5_core_file* file = container_of(ref, struct r5_core_file, ref);

	atomic_dec(&file->card->files);
	kfree(file);
}


static int
card_open(struct r5_core_card* card, struct r5_core_file** _file)
{
	struct r5_core_file* file;

	called();
	/* now and then there is no room */
	if (atomic_inc_return(&card->opened) % 64 == 63 && card->refuses)
		return R5_CORE_NO_MEMORY;
	file = kzalloc(sizeof(*file), GFP_KERNEL);
	if (file == NULL)
		return R5_CORE_NO_MEMORY;
	kref_init(&file->ref);
	file->card = card;
	file->team = shell_team();
	atomic_inc(&card->ofTeam[file->team % TEAMS]);
	atomic_inc(&card->files);
	*_file = file;
	return R5_CORE_OK;
}


static void
card_close(struct r5_core_file* file)
{
	int i;

	called();
	for (i = 0; i < CARD_PAGES; i++)
		bo_drop(file->page[i]);
	atomic_dec(&file->card->ofTeam[file->team % TEAMS]);
	kref_put(&file->ref, file_free);
}


static int
card_renew(struct r5_core_file* file)
{
	WRITE_ONCE(file->lost, false);
	return R5_CORE_OK;
}


static void
card_team_gone(struct r5_core_card* card, int32_t team)
{
	/* It has nothing, and nothing comes before this returns. */
	CHECK(atomic_read(&card->ofTeam[team % TEAMS]) == 0);
	if (card->refuses)
		usleep_range(20, 40);
	CHECK(atomic_read(&card->ofTeam[team % TEAMS]) == 0);
	atomic_inc(&card->teamsGone);
}


static int
card_bo_create(struct r5_core_file* file, uint32_t domain, uint32_t* flags,
	uint64_t bytes, struct r5_core_bo** _bo)
{
	struct r5_core_bo* bo = kzalloc(sizeof(*bo), GFP_KERNEL);

	called();
	if (bo == NULL)
		return R5_CORE_NO_MEMORY;
	kref_init(&bo->ref);
	bo->card = file->card;
	bo->area = shell_new_memory(bytes, &bo->memory);
	atomic_inc(&bo->card->buffers);
	*_bo = bo;
	return R5_CORE_OK;
}


/* a screen that shows 128 x 32, in a buffer of its own */
static int
card_scanout(struct r5_core_file* file, int own, struct r5_core_picture* picture,
	struct r5_core_bo** _bo)
{
	u32 flags = 0;

	if (own != 0) {
		picture->width = 128;
		picture->height = 32;
		picture->bytes_per_row = 512;
		picture->bytes = 4 * PAGE_SIZE;
	}
	if (picture->width == 100)
		return R5_CORE_NO_MEMORY;
	picture->number = 7 + own;
	return card_bo_create(file, R5_GPU_DOMAIN_VRAM, &flags, picture->bytes, _bo);
}


static void
card_bo_put(struct r5_core_bo* bo)
{
	called();
	bo_drop(bo);
}


static int
card_bo_map(struct r5_core_bo* bo, int32_t* _area)
{
	*_area = shell_show_memory(bo->area);
	return R5_CORE_OK;
}


static int
card_va_clear(struct r5_core_file* file, uint64_t va, uint64_t bytes)
{
	u64 page = (va - CARD_VA) / PAGE_SIZE;
	u64 end = page + bytes / PAGE_SIZE;

	for (; page < end; page++) {
		bo_drop(file->page[page]);
		file->page[page] = NULL;
	}
	return R5_CORE_OK;
}


static int
card_va_map(struct r5_core_file* file, const struct r5_core_mapping* mapping)
{
	u64 page = (mapping->va - CARD_VA) / PAGE_SIZE;
	u64 i;

	for (i = 0; i < mapping->bytes / PAGE_SIZE; i++) {
		CHECK(file->page[page + i] == NULL);
		if (mapping->bo == NULL)
			continue;
		kref_get(&mapping->bo->ref);
		file->page[page + i] = mapping->bo;
		file->offset[page + i] = mapping->offset + i * PAGE_SIZE;
	}
	return R5_CORE_OK;
}


/* #pragma mark - jobs */


static const char*
job_name(struct dma_fence* fence)
{
	return "r5shell";
}


static void
job_free(struct dma_fence* fence)
{
	struct r5_core_fence* job = container_of(fence, struct r5_core_fence,
		fence);

	atomic_dec(&job->file->card->fences);
	kref_put(&job->file->ref, file_free);
	kfree_rcu(job, fence.rcu);
}


static const struct dma_fence_ops kJobFence = {
	.get_driver_name = job_name,
	.get_timeline_name = job_name,
	.release = job_free,
};


/* Where the card finds this address. */
static void*
job_place(struct r5_core_fence* job, u64 va)
{
	u64 page = (va - CARD_VA) / PAGE_SIZE;

	CHECK(va >= CARD_VA && page < CARD_PAGES && job->page[page] != NULL);
	return (char*)job->page[page]->memory + job->offset[page] + va % PAGE_SIZE;
}


static void
job_work(struct work_struct* work)
{
	struct r5_core_fence* job = container_of(work, struct r5_core_fence, work);
	struct r5_core_card* card = job->file->card;
	unsigned long flags;
	int error = 0;
	u32 i;

	for (i = 0; i < job->waitCount; i++) {
		dma_fence_wait(job->waits[i], false);
		dma_fence_put(job->waits[i]);
	}
	if (READ_ONCE(card->lost) || READ_ONCE(job->file->lost))
		error = -ECANCELED;
	for (i = 0; i < job->count && error == 0; i++) {
		struct card_command* command = job_place(job, job->command[i]);
		u32* target;

		if (command->what == CARD_HANG) {
			/* only this file is lost, but at once */
			WRITE_ONCE(job->file->lost, true);
			error = -ETIME;
			break;
		}
		if (command->sleep != 0)
			usleep_range(command->sleep, command->sleep + 50);
		target = job_place(job, command->target);
		*target = *target * 3 + command->number;
	}
	for (i = 0; i < CARD_PAGES; i++)
		bo_drop(job->page[i]);

	atomic_dec(&card->jobs[job->ring]);
	spin_lock_irqsave(&card->lock, flags);
	if (error != 0)
		dma_fence_set_error(&job->fence, error);
	dma_fence_signal_locked(&job->fence);
	spin_unlock_irqrestore(&card->lock, flags);
	dma_fence_put(&job->fence);
}


static int
card_submit(struct r5_core_file* file, const struct r5_core_job* in,
	struct r5_core_fence** _fence)
{
	struct r5_core_card* card = file->card;
	struct r5_core_fence* job;
	u32 i;

	called();
	if (READ_ONCE(file->lost) || READ_ONCE(card->lost))
		return R5_CORE_LOST;
	if (atomic_read(&card->jobs[in->ring]) >= ROOM)
		return R5_CORE_BUSY;
	CHECK(in->wait_count <= MAX_WAITS && in->ib_count <= 8
		&& in->mapping_count == 0);
	job = kzalloc(sizeof(*job), GFP_KERNEL);
	if (job == NULL)
		return R5_CORE_NO_MEMORY;
	kref_get(&file->ref);
	job->file = file;
	job->ring = in->ring;
	job->count = in->ib_count;
	for (i = 0; i < in->ib_count; i++)
		job->command[i] = in->ibs[i].gpu_va;
	job->waitCount = in->wait_count;
	for (i = 0; i < in->wait_count; i++)
		job->waits[i] = dma_fence_get(&in->waits[i]->fence);
	for (i = 0; i < CARD_PAGES; i++) {
		job->page[i] = file->page[i];
		job->offset[i] = file->offset[i];
		if (job->page[i] != NULL)
			kref_get(&job->page[i]->ref);
	}
	dma_fence_init(&job->fence, &kJobFence, &card->lock, card->context,
		atomic64_inc_return(&card->number));
	atomic_inc(&card->fences);
	atomic_inc(&card->jobs[in->ring]);
	/* one for the shell, one for the card */
	dma_fence_get(&job->fence);
	INIT_WORK(&job->work, job_work);
	queue_work(card->ring[in->ring], &job->work);
	*_fence = job;
	return R5_CORE_OK;
}


static int
card_state(struct r5_core_fence* job)
{
	int status = dma_fence_get_status(&job->fence);

	called();
	if (status == 0)
		return R5_CORE_RUNS;
	if (status > 0)
		return R5_CORE_DONE;
	return status == -ETIME ? R5_CORE_GUILTY : R5_CORE_INNOCENT;
}


static void
job_callback(struct dma_fence* fence, struct dma_fence_cb* callback)
{
	struct r5_core_fence* job = container_of(callback, struct r5_core_fence,
		callback);

	job->hook(job->cookie);
}


static void
card_hook(struct r5_core_fence* job, void (*hook)(void*), void* cookie)
{
	job->hook = hook;
	job->cookie = cookie;
	if (dma_fence_add_callback(&job->fence, &job->callback, job_callback) != 0)
		hook(cookie);
}


static void
card_fence_put(struct r5_core_fence* job)
{
	if (job->hook != NULL)
		dma_fence_remove_callback(&job->fence, &job->callback);
	dma_fence_put(&job->fence);
}


/* #pragma mark - the card */


static void
card_facts(struct r5_core_card* card, struct r5_core_facts* facts)
{
	int i;

	facts->info.vendor = 0x1234;
	facts->info.vram_bytes = gShellCardVram;
	facts->info.va_offset = CARD_VA;
	facts->info.va_max = CARD_VA + CARD_PAGES * PAGE_SIZE;
	facts->engines.ring_count = RINGS;
	for (i = 0; i < RINGS; i++) {
		facts->engines.ring[i].ring = i;
		facts->engines.ring[i].engine = i == 0
			? R5_GPU_ENGINE_3D : R5_GPU_ENGINE_COMPUTE;
	}
	strscpy(facts->name, "made up", sizeof(facts->name));
}


static int
card_lost(struct r5_core_card* card)
{
	called();
	return READ_ONCE(card->lost);
}


const struct r5_core_ops kShellCard = {
	.facts = card_facts,
	.lost = card_lost,
	.file_open = card_open,
	.file_close = card_close,
	.file_renew = card_renew,
	.team_gone = card_team_gone,
	.bo_create = card_bo_create,
	.scanout = card_scanout,
	.bo_put = card_bo_put,
	.bo_map = card_bo_map,
	.va_map = card_va_map,
	.va_clear = card_va_clear,
	.submit = card_submit,
	.fence_state = card_state,
	.fence_hook = card_hook,
	.fence_put = card_fence_put,
};


struct r5_core_card*
shell_card_start(void)
{
	memset(&sCard, 0, sizeof(sCard));
	spin_lock_init(&sCard.lock);
	sCard.context = dma_fence_context_alloc(1);
	sCard.ring[0] = alloc_ordered_workqueue("shell 0", 0);
	sCard.ring[1] = alloc_ordered_workqueue("shell 1", 0);
	return &sCard;
}


/* From now on some programs cannot open it. */
void
shell_card_refuse(void)
{
	sCard.refuses = true;
}


void
shell_card_lose(void)
{
	WRITE_ONCE(sCard.lost, true);
}


void
shell_card_rest(bool rests)
{
	WRITE_ONCE(sCard.rests, rests);
}


/* Nothing may be left of any program. */
int
shell_card_end(void)
{
	destroy_workqueue(sCard.ring[0]);
	destroy_workqueue(sCard.ring[1]);
	rcu_barrier();
	CHECK(atomic_read(&sCard.files) == 0);
	CHECK(atomic_read(&sCard.buffers) == 0);
	CHECK(atomic_read(&sCard.fences) == 0);
	return atomic_read(&sCard.teamsGone);
}
