/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What r5-screen-test asks of the card (r5_screen_test.h, issue #5649): the checksum
 * of what a screen really reads, and what the registers and tables hold. Only in a
 * driver for a test stick.
 */
#ifdef R5_SCREEN_TEST


#include <drm/drm_framebuffer.h>
#include <drm/drm_vblank.h>
#include <linux/delay.h>

#include "display/intel_cursor_regs.h"
#include "display/intel_de.h"
#include "display/intel_display_core.h"
#include "display/intel_display_power.h"
#include "display/intel_display_regs.h"
#include "display/intel_display_types.h"
#include "display/intel_fb.h"
#include "display/intel_fbc_regs.h"
#include "display/intel_pipe_crc_regs.h"
#include "display/intel_psr_regs.h"
#include "display/skl_universal_plane_regs.h"
#include "gem/i915_gem_context.h"
#include "gem/i915_gem_object.h"
#include "gt/gen8_ppgtt.h"
#include "gt/intel_context.h"
#include "gt/intel_engine_regs.h"
#include "gt/intel_gpu_commands.h"
#include "gt/intel_gt.h"
#include "gt/intel_gt_regs.h"
#include "gt/intel_gtt.h"
#include "gt/intel_migrate.h"
#include "gt/intel_ring.h"
#include "i915_drv.h"
#include "i915_request.h"
#include "i915_vma.h"

#include "r5_core.h"
#include "r5_drm_core.h"
#include "r5_drm_screen.h"
#include "r5_i915.h"
#include "r5_screen_test.h"


#define MOCS_ENTRIES	64
#define L3_WORDS		(MOCS_ENTRIES / 2)
#define ALL_WORDS		(MOCS_ENTRIES + L3_WORDS)
/* the first ones say nothing: display_pipe_crc_irq_handler() leaves out two */
#define CRC_SKIPS		3
#define CRC_STEADY		3
#define CRC_MOST		20

/*	The entries that the test may change, and what i915 has there (skl_mocs_table in
	gt/intel_mocs.c). 62 only shares a register with 63. What was there is not
	read by the processor: it gets the L3 part from one chosen part of the card
	(mcr_range() in gt/intel_workarounds.c), and on 30 Dec 2026 that was not what the
	card had. The card itself reads all of them, and so each change is checked. */
static const struct {
	u32 index;
	u32 control;
	u32 l3;
} kEntries[] = {
	{ I915_MOCS_UNCACHED, 0x09, 0x10 },
	{ I915_MOCS_PTE, 0x30, 0x30 },
	{ 62, 0x30, 0x30 },
	{ 63, 0x37, 0x10 }
};
/* the whole table with the changes; only these entries are filled in */
static u32 sWanted[ALL_WORDS];
static bool sIsChanged;


struct text {
	char* to;
	size_t size;
	size_t used;
};


static void __printf(2, 3)
add(struct text* text, const char* format, ...)
{
	va_list list;

	va_start(list, format);
	text->used += vscnprintf(text->to + text->used, text->size - text->used,
		format, list);
	va_end(list);
}


/* #pragma mark - the checksum */


/*	As intel_crtc_set_crc_source() starts it, but read after each frame, because R5
	does not take that interrupt. It runs before the picture comes, so that what is
	wrong for one frame is seen too. */
static int
take_crc(struct r5_drm_screen* screen, uint32_t connector,
	struct drm_i915_private* i915, struct intel_crtc* pipe,
	struct r5_screen_test* test)
{
	struct intel_display* display = i915->display;
	const enum intel_display_power_domain domain = POWER_DOMAIN_PIPE(pipe->pipe);
	struct ref_tracker* power;
	bool isThere = test->buffer == 0;
	u32 same = 0;
	u32 turn;
	int status = 0;

	power = intel_display_power_get_if_enabled(display, domain);
	if (power == NULL)
		return -EIO;
	intel_de_write(display, PIPE_CRC_CTL(display, pipe->pipe), PIPE_CRC_ENABLE
		| (test->source == R5_SCREEN_TEST_OF_PLANE
			? PIPE_CRC_SOURCE_PLANE_1_SKL : PIPE_CRC_SOURCE_DMUX_SKL));
	intel_de_posting_read(display, PIPE_CRC_CTL(display, pipe->pipe));
	test->frames = 0;
	for (turn = 0; turn < CRC_SKIPS + CRC_MOST && same < CRC_STEADY; turn++) {
		u32 now;

		if (turn == CRC_SKIPS && !isThere && r5_drm_screen_flip(screen, connector,
				test->buffer) != R5_CORE_OK) {
			status = -EINVAL;
			break;
		}
		/* without frames the register would be "steady" */
		status = drm_crtc_wait_one_vblank(&pipe->base);
		if (status != 0)
			break;
		if (turn < CRC_SKIPS)
			continue;
		if (!isThere) {
			/* this number is still of the picture before it */
			isThere = r5_drm_screen_flip_pending(screen, connector) == 0;
			continue;
		}
		now = intel_de_read(display, PIPE_CRC_RES_HSW(pipe->pipe));
		if (test->frames++ == 0)
			test->first = now;
		same = same != 0 && now == test->crc ? same + 1 : 1;
		test->crc = now;
	}
	if (status == 0 && test->frames == 0)
		status = -ETIMEDOUT;
	test->is_steady = same == CRC_STEADY;
	intel_de_write(display, PIPE_CRC_CTL(display, pipe->pipe), 0);
	intel_de_posting_read(display, PIPE_CRC_CTL(display, pipe->pipe));
	intel_display_power_put(display, domain, power);
	return status;
}


/* #pragma mark - the memory of a picture */


static int
write_back(struct drm_i915_gem_object* object)
{
	int status = i915_gem_object_lock(object, NULL);

	if (status != 0)
		return status;
	status = i915_gem_object_pin_pages(object);
	if (status == 0) {
		drm_clflush_sg(object->mm.pages);
		i915_gem_object_unpin_pages(object);
	}
	i915_gem_object_unlock(object);
	return status;
}


/*	Intel's own copy between two pieces of memory, on the engine that only copies. */
static int
blit(struct drm_i915_private* i915, struct drm_i915_gem_object* from,
	struct drm_i915_gem_object* to)
{
	struct intel_context* context = to_gt(i915)->migrate.context;
	struct i915_request* job = NULL;
	int status;

	if (context == NULL)
		return -EOPNOTSUPP;
	if (from->base.size != to->base.size)
		return -EINVAL;
	/* R5 keeps the pages of both as long as they are there (make_buffer()) */
	status = intel_context_pin(context);
	if (status != 0)
		return status;
	status = intel_context_migrate_copy(context, NULL, from->mm.pages->sgl,
		from->pat_index, false, to->mm.pages->sgl, to->pat_index, false, &job);
	if (job != NULL) {
		if (status == 0 && i915_request_wait(job, 0, HZ) < 0)
			status = -ETIMEDOUT;
		if (status == 0)
			status = job->fence.error;
		i915_request_put(job);
	}
	intel_context_unpin(context);
	return status;
}


struct entry_of {
	u64 address;
	u64 entry;
};


static void
read_entry(struct i915_address_space* vm, struct i915_page_table* table, void* data)
{
	struct entry_of* asked = data;
	const u64* entries = px_vaddr(table);

	asked->entry = entries[(asked->address >> 12) & 511];
}


/*	The number of the way to the caches in the private PAT that an entry chooses. */
static u32
pat_of(u64 entry)
{
	return ((entry & BIT_ULL(3)) != 0 ? 1 : 0)
		| ((entry & BIT_ULL(4)) != 0 ? 2 : 0)
		| ((entry & BIT_ULL(7)) != 0 ? 4 : 0);
}


static void
look_at_memory(struct drm_i915_private* i915, struct drm_framebuffer* picture,
	struct text* text)
{
	struct drm_i915_gem_object* object = to_intel_bo(picture->obj[0]);
	struct i915_vma* place;

	add(text, "picture %ux%u, %u bytes per row, modifier %llx\n", picture->width,
		picture->height, picture->pitches[0], picture->modifier);
	add(text, "its memory: cache level %u, coherent %u, dirty %u, writer %x\n",
		object->pat_index, object->cache_coherent, object->cache_dirty,
		object->write_domain);
	if (i915_gem_object_lock(object, NULL) != 0)
		return;
	spin_lock(&object->vma.lock);
	list_for_each_entry(place, &object->vma.list, obj_link) {
		struct entry_of asked = {};
		const u64 last = place->node.size - I915_GTT_PAGE_SIZE;

		if (i915_vma_is_ggtt(place)) {
			const u64 __iomem* entries = to_gt(i915)->ggtt->gsm;

			if (!i915_vma_is_bound(place, I915_VMA_GLOBAL_BIND))
				continue;
			asked.entry = readq(entries + (place->node.start >> 12));
			add(text, "  the screen's table, at %llx: %016llx\n",
				place->node.start, asked.entry);
			continue;
		}
		if (!i915_vma_is_bound(place, I915_VMA_LOCAL_BIND))
			continue;
		asked.address = place->node.start;
		place->vm->foreach(place->vm, asked.address, I915_GTT_PAGE_SIZE,
			read_entry, &asked);
		add(text, "  a program's table, at %llx: %016llx, PAT %u",
			asked.address, asked.entry, pat_of(asked.entry));
		asked.address += last;
		place->vm->foreach(place->vm, asked.address, I915_GTT_PAGE_SIZE,
			read_entry, &asked);
		add(text, ", the last page %016llx, PAT %u\n", asked.entry,
			pat_of(asked.entry));
	}
	spin_unlock(&object->vma.lock);
	i915_gem_object_unlock(object);
}


/* #pragma mark - MOCS */


static i915_reg_t
mocs_register(u32 word)
{
	return word < MOCS_ENTRIES ? GEN9_GFX_MOCS(word)
		: GEN9_LNCFCMOCS(word - MOCS_ENTRIES);
}


/*	In a job of that context, because a context can have its own copy of these
	registers. First it writes the entries of the test, when it "writes"; then it reads
	all of them. "seen" is where the card puts them. */
static int
use_context(struct intel_context* context, struct i915_vma* seen, bool writes,
	const u32* values)
{
	struct i915_request* job = intel_context_create_request(context);
	const u32 count = 2 * ARRAY_SIZE(kEntries);
	u32 word, i;
	u32* commands;
	int status = 0;

	if (IS_ERR(job))
		return PTR_ERR(job);
	if (writes) {
		status = job->engine->emit_flush(job, EMIT_FLUSH);
		if (status == 0) {
			commands = intel_ring_begin(job, 2 * count + 2);
			status = PTR_ERR_OR_ZERO(commands);
		}
		if (status == 0) {
			*commands++ = MI_LOAD_REGISTER_IMM(count);
			for (i = 0; i < ARRAY_SIZE(kEntries); i++) {
				const u32 index = kEntries[i].index;

				*commands++ = i915_mmio_reg_offset(GEN9_GFX_MOCS(index));
				*commands++ = values[index];
				*commands++ = i915_mmio_reg_offset(GEN9_LNCFCMOCS(index / 2));
				*commands++ = values[MOCS_ENTRIES + index / 2];
			}
			*commands++ = MI_NOOP;
			intel_ring_advance(job, commands);
			status = job->engine->emit_flush(job, EMIT_INVALIDATE);
		}
	}
	for (word = 0; word < ALL_WORDS && status == 0; word += 16) {
		commands = intel_ring_begin(job, 16 * 4);
		status = PTR_ERR_OR_ZERO(commands);
		for (i = word; i < word + 16 && status == 0; i++) {
			*commands++ = MI_STORE_REGISTER_MEM_GEN8 | MI_SRM_LRM_GLOBAL_GTT;
			*commands++ = i915_mmio_reg_offset(mocs_register(i));
			*commands++ = i915_ggtt_offset(seen) + i * sizeof(u32);
			*commands++ = 0;
		}
		if (status == 0)
			intel_ring_advance(job, commands);
	}
	i915_request_get(job);
	if (status != 0)
		i915_request_set_error_once(job, status);
	i915_request_add(job);
	if (status == 0 && i915_request_wait(job, 0, HZ) < 0)
		status = -ETIMEDOUT;
	if (status == 0)
		status = job->fence.error;
	i915_request_put(job);
	return status;
}


/*	Whether the card has the entries of the test as they have to be. */
static bool
has_entries(const u32* now, const u32* values, struct text* text)
{
	bool isRight = true;
	u32 i;

	for (i = 0; i < ARRAY_SIZE(kEntries); i++) {
		const u32 index = kEntries[i].index;
		const u32 pair = MOCS_ENTRIES + index / 2;

		if (now[index] == values[index] && now[pair] == values[pair])
			continue;
		add(text, "MOCS entry %u: %08x, L3 pair %08x; it has to be %08x and %08x\n",
			index, now[index], now[pair], values[index], values[pair]);
		isRight = false;
	}
	return isRight;
}


static struct intel_context*
context_for_3d(struct i915_gem_context* context)
{
	struct i915_gem_engines_iter all;
	struct intel_context* found = NULL;
	struct intel_context* one;

	for_each_gem_engine(one, i915_gem_context_lock_engines(context), all) {
		/* one that never ran gets the table that the card began with */
		if (one->engine->class == RENDER_CLASS
				&& test_bit(CONTEXT_ALLOC_BIT, &one->flags)) {
			found = intel_context_get(one);
			break;
		}
	}
	i915_gem_context_unlock_engines(context);
	return found;
}


/*	For every program that renders: changes the entries when it "writes", compares them
	when "values" is not NULL, and says which table it has then. One whose job
	fails counts, because it may still have another table; but not a program that the
	card stopped, which never runs again. */
static int
use_all_contexts(struct drm_i915_private* i915, const u32* values, bool writes,
	struct text* text)
{
	struct i915_gem_context* context;
	struct i915_gem_context* next;
	struct i915_vma* seen;
	u32* now;
	u32* first;
	u32 count = 0, differ = 0, i;
	bool isBusy = false;
	bool hasFirst = false;
	bool isOther = false;
	int status = 0;

	seen = __vm_create_scratch_for_read_pinned(&to_gt(i915)->ggtt->vm, PAGE_SIZE);
	if (IS_ERR(seen))
		return PTR_ERR(seen);
	now = i915_gem_object_pin_map_unlocked(seen->obj, I915_MAP_WB);
	first = kcalloc(ALL_WORDS, sizeof(u32), GFP_KERNEL);
	if (IS_ERR(now) || first == NULL) {
		status = -ENOMEM;
		goto out;
	}

	spin_lock(&i915->gem.contexts.lock);
	list_for_each_entry_safe(context, next, &i915->gem.contexts.list, link) {
		struct intel_context* own;
		int answer;

		if (!kref_get_unless_zero(&context->ref))
			continue;
		spin_unlock(&i915->gem.contexts.lock);
		own = i915_gem_context_is_closed(context) ? NULL
			: context_for_3d(context);
		if (own != NULL && !intel_context_is_schedulable(own)) {
			intel_context_put(own);
			own = NULL;
		}
		if (own != NULL) {
			memset(now, 0, ALL_WORDS * sizeof(u32));
			answer = use_context(own, seen, writes, values);
			intel_context_put(own);
			if (status == 0)
				status = answer;
			if (answer == 0 && values != NULL)
				isOther |= !has_entries(now, values, text);
			isBusy |= answer == -ETIMEDOUT;
			if (answer != 0)
				add(text, "MOCS of program %u: %d\n", count, answer);
			else if (!hasFirst) {
				memcpy(first, now, ALL_WORDS * sizeof(u32));
				hasFirst = true;
			} else if (memcmp(first, now, ALL_WORDS * sizeof(u32)) != 0)
				differ++;
			count++;
		}
		spin_lock(&i915->gem.contexts.lock);
		list_safe_reset_next(context, next, link);
		i915_gem_context_put(context);
	}
	spin_unlock(&i915->gem.contexts.lock);
	/* not -EIO, that is a card that was reset */
	if (status == 0 && values != NULL && (isOther || !hasFirst))
		status = -ENXIO;

	add(text, "MOCS, as %u programs have it, %u of them another than this:", count,
		differ);
	for (i = 0; i < ALL_WORDS; i++) {
		if (i == MOCS_ENTRIES)
			add(text, "\nL3 part, two entries in each:");
		add(text, "%s%08x", i % 8 == 0 ? "\n  " : " ", first[i]);
	}
	add(text, "\n");
out:
	kfree(first);
	/* a job that is late still writes there, so that memory stays */
	if (isBusy)
		return status;
	if (!IS_ERR(now))
		i915_gem_object_unpin_map(seen->obj);
	i915_vma_unpin_and_release(&seen, 0);
	return status;
}


/*	The registers themselves, and the copy in each context. */
static int
write_entries(struct drm_i915_private* i915, const u32* values, struct text* text)
{
	struct intel_uncore* uncore = &i915->uncore;
	u32 i;

	/* the card goes on when this takes too long: then only a frame is odd */
	intel_gt_wait_for_idle(to_gt(i915), HZ / 5);
	for (i = 0; i < ARRAY_SIZE(kEntries); i++) {
		const u32 index = kEntries[i].index;

		intel_uncore_write(uncore, GEN9_GFX_MOCS(index), values[index]);
		intel_uncore_write(uncore, GEN9_LNCFCMOCS(index / 2),
			values[MOCS_ENTRIES + index / 2]);
	}
	return use_all_contexts(i915, values, true, text);
}


static u32
with_half(u32 pair, u32 index, u32 half)
{
	return index % 2 == 0 ? (pair & 0xffff0000) | half
		: (pair & 0xffff) | half << 16;
}


static void
set_entry(u32* values, u32 index, u32 control, u32 l3)
{
	u32* pair = &values[MOCS_ENTRIES + index / 2];

	values[index] = control;
	*pair = with_half(*pair, index, l3 & 0xffff);
}


/*	One entry more is changed; "test" NULL: all back. -ENXIO: the card does not have
	the table that it should have, and "text" says where. */
static int
change_mocs(struct drm_i915_private* i915, const struct r5_screen_test* test,
	struct text* text)
{
	u32 before[ALL_WORDS] = {};
	bool isKnown = false;
	int status;
	u32 i;

	for (i = 0; i < ARRAY_SIZE(kEntries); i++) {
		set_entry(before, kEntries[i].index, kEntries[i].control, kEntries[i].l3);
		isKnown |= test != NULL && test->index == kEntries[i].index;
	}
	if (test == NULL) {
		if (!sIsChanged)
			return 0;
		status = write_entries(i915, before, text);
		sIsChanged = status != 0;
		return status;
	}
	if (!isKnown)
		return -EINVAL;
	if (!sIsChanged) {
		/* a card with another table could not get its own back */
		status = use_all_contexts(i915, before, false, text);
		if (status != 0)
			return status;
		text->used = 0;
		memcpy(sWanted, before, sizeof(sWanted));
		sIsChanged = true;
	}
	set_entry(sWanted, test->index, test->control, test->l3);
	return write_entries(i915, sWanted, text);
}


/* #pragma mark - the registers of the screen */


static void
look_at_screen(struct drm_i915_private* i915, struct intel_crtc* pipe,
	struct text* text)
{
	struct intel_display* display = i915->display;
	const struct intel_crtc_state* state = to_intel_crtc_state(pipe->base.state);
	const enum transcoder wire = state->cpu_transcoder;
	const enum pipe which = pipe->pipe;
	const enum intel_display_power_domain domain = POWER_DOMAIN_PIPE(which);
	struct ref_tracker* power;

	add(text, "PAT %08x %08x\n",
		intel_uncore_read(&i915->uncore, GEN8_PRIVATE_PAT_LO),
		intel_uncore_read(&i915->uncore, GEN8_PRIVATE_PAT_HI));
	power = intel_display_power_get_if_enabled(display, domain);
	if (power == NULL) {
		add(text, "the pipe is off\n");
		return;
	}
	add(text, "plane: CTL %08x STRIDE %08x SIZE %08x OFFSET %08x SURF %08x "
			"SURFLIVE %08x BUF_CFG %08x WM0 %08x\n",
		intel_de_read(display, PLANE_CTL(which, PLANE_1)),
		intel_de_read(display, PLANE_STRIDE(which, PLANE_1)),
		intel_de_read(display, PLANE_SIZE(which, PLANE_1)),
		intel_de_read(display, PLANE_OFFSET(which, PLANE_1)),
		intel_de_read(display, PLANE_SURF(which, PLANE_1)),
		intel_de_read(display, PLANE_SURFLIVE(which, PLANE_1)),
		intel_de_read(display, PLANE_BUF_CFG(which, PLANE_1)),
		intel_de_read(display, PLANE_WM(which, PLANE_1, 0)));
	add(text, "pointer: CTL %08x, pipe %c: MISC %08x\n",
		intel_de_read(display, CURCNTR(display, which)), pipe_name(which),
		intel_de_read(display, PIPE_MISC(which)));
	add(text, "FBC: CONTROL %08x STATUS %08x\n",
		intel_de_read(display, ILK_DPFC_CONTROL(INTEL_FBC_A)),
		intel_de_read(display, ILK_DPFC_STATUS(INTEL_FBC_A)));
	add(text, "PSR: CTL %08x STATUS %08x, PSR2 CTL %08x\n",
		intel_de_read(display, EDP_PSR_CTL(display, wire)),
		intel_de_read(display, EDP_PSR_STATUS(display, wire)),
		intel_de_read(display, EDP_PSR2_CTL(display, wire)));
	add(text, "underruns: %s, ISR %08x\n",
		pipe->cpu_fifo_underrun_disabled ? "SEEN since the last mode" : "none",
		intel_de_read(display, GEN8_DE_PIPE_ISR(which)));
	intel_display_power_put(display, domain, power);
}


/* #pragma mark - for ScreenTest.cpp */


int
r5_i915_measure(struct r5_drm_screen* screen, uint32_t connector, uint32_t op,
	struct r5_screen_test* test)
{
	struct text text = { test->text, sizeof(test->text), 0 };
	struct drm_framebuffer* picture = NULL;
	struct drm_framebuffer* from = NULL;
	struct drm_i915_private* i915;
	struct drm_crtc* pipe;
	intel_wakeref_t awake;
	int status;

	if (r5_drm_screen_look(screen, connector, test->buffer, &pipe, &picture)
			!= R5_CORE_OK)
		return R5_CORE_BAD_VALUE;
	i915 = to_i915(pipe->dev);
	/* the registers of another version are elsewhere, or mean something else */
	if (GRAPHICS_VER(i915) != 9 || intel_gt_is_wedged(to_gt(i915))) {
		drm_framebuffer_put(picture);
		return R5_CORE_NOT_SUPPORTED;
	}
	test->text[0] = '\0';
	awake = intel_runtime_pm_get(&i915->runtime_pm);
	switch (op) {
		case R5_SCREEN_TEST_CRC:
			status = take_crc(screen, connector, i915, to_intel_crtc(pipe), test);
			break;
		case R5_SCREEN_TEST_WRITE_BACK:
			status = write_back(to_intel_bo(picture->obj[0]));
			break;
		case R5_SCREEN_TEST_BLIT:
			status = -EINVAL;
			if (test->from != 0 && r5_drm_screen_look(screen, connector,
					test->from, &pipe, &from) == R5_CORE_OK) {
				status = blit(i915, to_intel_bo(from->obj[0]),
					to_intel_bo(picture->obj[0]));
				drm_framebuffer_put(from);
			}
			break;
		case R5_SCREEN_TEST_MOCS:
			status = change_mocs(i915, test, &text);
			break;
		case R5_SCREEN_TEST_MOCS_BACK:
			status = change_mocs(i915, NULL, &text);
			break;
		case R5_SCREEN_TEST_LOOK:
			look_at_memory(i915, picture, &text);
			look_at_screen(i915, to_intel_crtc(pipe), &text);
			status = use_all_contexts(i915, NULL, false, &text);
			break;
		default:
			status = -EINVAL;
			break;
	}
	intel_runtime_pm_put(&i915->runtime_pm, awake);
	drm_framebuffer_put(picture);
	return r5_drm_answer(status);
}


#endif	/* R5_SCREEN_TEST */
