/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * One logical ring context on the render engine of a graphics version 9
 * GPU, built and submitted the way Linux 6.18 builds the context it uses to
 * record the default render state (__engines_record_defaults() in
 * gt/intel_gt.c):
 *   gt/intel_lrc.c         gen9_rcs_offsets, set_offsets(), __lrc_init_regs(),
 *                          lrc_update_regs(), lrc_descriptor(),
 *                          gen9_init_indirectctx_bb()
 *   gt/gen8_engine_cs.c    gen8_emit_flush_rcs(), gen8_emit_init_breadcrumb(),
 *                          gen8_emit_bb_start(), gen8_emit_fini_breadcrumb_rcs()
 *   gt/intel_workarounds.c intel_engine_emit_ctx_wa() with the Comet Lake
 *                          context workaround list
 *   gt/intel_renderstate.c render_state_setup() for the null state batch
 *   gt/intel_execlists_submission.c enable_execlists(), execlists_submit_
 *                          ports(), reset_csb_pointers(), process_csb()
 * One request runs: invalidate, initial breadcrumb, context workarounds,
 * the null render state, then R5's batch that writes 0xDEADBEEF, then the
 * final breadcrumb with a user interrupt.
 *
 * Step I2b adds the context of one render node file: the same register
 * state with that file's PML4, its own ring, and requests the way Linux
 * builds one for an execbuffer of ANV (i915_gem_execbuffer.c eb_request_add
 * -> emit_flush(EMIT_INVALIDATE), emit_bb_start() without
 * I915_DISPATCH_SECURE, so through the PPGTT and unprivileged, then
 * gen8_emit_fini_breadcrumb_rcs()).
 */


#include "intel_gpu.h"
#include "intel_gpu_null_state.h"
#include "intel_gpu_regs.h"

#include <string.h>


// The register offset table of gen9_rcs_offsets, in Linux's encoding:
// NOP(x) skips x dwords, LRI(count, flags) starts an MI_LOAD_REGISTER_IMM,
// REG(x) / REG16(x) give a register offset from the engine base.
#define NOP(x)				(0x80 | (x))
#define LRI(count, flags)	(((flags) << 6) | (count))
#define POSTED				0x1
#define REG(x)				((x) >> 2)
#define REG16(x)			(((x) >> 9) | 0x80), (((x) >> 2) & 0x7f)
#define END					0

static const uint8 kGen9RcsOffsets[] = {
	NOP(1),
	LRI(14, POSTED),
	REG16(0x244), REG(0x34), REG(0x30), REG(0x38), REG(0x3c), REG(0x168),
	REG(0x140), REG(0x110), REG(0x11c), REG(0x114), REG(0x118), REG(0x1c0),
	REG(0x1c4), REG(0x1c8),

	NOP(3),
	LRI(9, POSTED),
	REG16(0x3a8), REG16(0x28c), REG16(0x288), REG16(0x284), REG16(0x280),
	REG16(0x27c), REG16(0x278), REG16(0x274), REG16(0x270),

	NOP(13),
	LRI(1, 0),
	REG(0xc8),

	NOP(13),
	LRI(44, POSTED),
	REG(0x28), REG(0x9c), REG(0xc0), REG(0x178), REG(0x17c), REG16(0x358),
	REG(0x170), REG(0x150), REG(0x154), REG(0x158), REG16(0x41c),
	REG16(0x600), REG16(0x604), REG16(0x608), REG16(0x60c), REG16(0x610),
	REG16(0x614), REG16(0x618), REG16(0x61c), REG16(0x620), REG16(0x624),
	REG16(0x628), REG16(0x62c), REG16(0x630), REG16(0x634), REG16(0x638),
	REG16(0x63c), REG16(0x640), REG16(0x644), REG16(0x648), REG16(0x64c),
	REG16(0x650), REG16(0x654), REG16(0x658), REG16(0x65c), REG16(0x660),
	REG16(0x664), REG16(0x668), REG16(0x66c), REG16(0x670), REG16(0x674),
	REG16(0x678), REG16(0x67c),
	REG(0x68),

	END
};

#undef NOP
#undef LRI
#undef POSTED
#undef REG
#undef REG16
#undef END


// Context workarounds of Comet Lake, the list Linux's debugfs
// i915_wa_registers shows for rcs0 on the X1 (gen9_ctx_workarounds_init()
// and cfl_ctx_workarounds_init()): register, masked value.
static const uint32 kContextWorkarounds[][2] = {
	{ 0x2580, 0x00070004 },
	{ 0x7004, 0x00420042 },
	{ 0x7014, 0x21002100 },
	{ 0x7300, 0x80308030 },
	{ 0xe100, 0x00100010 },
	{ 0xe180, 0x20002000 },
	{ 0xe184, 0x00020002 },
	{ 0xe188, 0x00080000 },
	{ 0xe194, 0x01140114 },
	{ 0xe4f0, 0x81008100 },
};

static const uint32 kSeqno = 1;
static const uint32 kContextId = INTEL_GPU_KERNEL_CTX_ID;
	// execlists ccid of the first context, port 0 upper dword in the trace
static const uint32 kFirstFileContextId = INTEL_GPU_FIRST_FILE_CTX_ID;
	// I2b: the ccid of the file context in slot 0; slot n is 0x21 + n
static const uint32 kCsbInvalid = 0xffffffff;
	// reset_csb_pointers() / csb_read() sentinel for unread or consumed CSB

// gen9_init_indirectctx_bb()'s size, for every context image
static uint32 sIndirectSize = 0;


static uint32*
emit_pipe_control(uint32* cs, uint32 flags, uint32 offset)
{
	// gen8_emit_pipe_control()
	cs[0] = INTEL_GFX_OP_PIPE_CONTROL(6);
	cs[1] = flags;
	cs[2] = offset;
	cs[3] = 0;
	cs[4] = 0;
	cs[5] = 0;
	return cs + 6;
}


static uint32*
emit_flush_rcs(uint32* cs, bool flush, bool invalidate)
{
	// gen8_emit_flush_rcs()
	uint32 flags = INTEL_PIPE_CONTROL_CS_STALL;
	if (flush) {
		flags |= INTEL_PIPE_CONTROL_RENDER_TARGET_CACHE_FLUSH
			| INTEL_PIPE_CONTROL_DEPTH_CACHE_FLUSH
			| INTEL_PIPE_CONTROL_DC_FLUSH_ENABLE
			| INTEL_PIPE_CONTROL_FLUSH_ENABLE;
	}
	if (invalidate) {
		flags |= INTEL_PIPE_CONTROL_TLB_INVALIDATE
			| INTEL_PIPE_CONTROL_INSTRUCTION_CACHE_INVALIDATE
			| INTEL_PIPE_CONTROL_TEXTURE_CACHE_INVALIDATE
			| INTEL_PIPE_CONTROL_VF_CACHE_INVALIDATE
			| INTEL_PIPE_CONTROL_CONST_CACHE_INVALIDATE
			| INTEL_PIPE_CONTROL_STATE_CACHE_INVALIDATE
			| INTEL_PIPE_CONTROL_QW_WRITE
			| INTEL_PIPE_CONTROL_STORE_DATA_INDEX;
		// graphics version 9: a null PIPE_CONTROL before the VF invalidate
		cs = emit_pipe_control(cs, 0, 0);
	}
	return emit_pipe_control(cs, flags, INTEL_LRC_PPHWSP_SCRATCH_ADDR);
}


static uint32*
emit_bb_start_ppgtt(uint32* cs, uint64 address)
{
	// gen8_emit_bb_start() without I915_DISPATCH_SECURE: BIT(8), through
	// the context's PPGTT, unprivileged
	*cs++ = INTEL_MI_ARB_ON_OFF | INTEL_MI_ARB_ENABLE;
	*cs++ = INTEL_MI_BATCH_BUFFER_START_GEN8 | INTEL_MI_BATCH_PPGTT;
	*cs++ = (uint32)address;
	*cs++ = (uint32)(address >> 32);
	*cs++ = INTEL_MI_ARB_ON_OFF | INTEL_MI_ARB_DISABLE;
	*cs++ = INTEL_MI_NOOP;
	return cs;
}


static uint32*
emit_fini_breadcrumb(uint32* cs, uint32 address, uint64 value,
	uint32 preemptAddress)
{
	// gen8_emit_fini_breadcrumb_rcs()
	cs = emit_pipe_control(cs, INTEL_PIPE_CONTROL_CS_STALL
		| INTEL_PIPE_CONTROL_TLB_INVALIDATE
		| INTEL_PIPE_CONTROL_RENDER_TARGET_CACHE_FLUSH
		| INTEL_PIPE_CONTROL_DEPTH_CACHE_FLUSH
		| INTEL_PIPE_CONTROL_DC_FLUSH_ENABLE, 0);
	// gen8_emit_ggtt_write_rcs()
	*cs++ = INTEL_GFX_OP_PIPE_CONTROL(6);
	*cs++ = INTEL_PIPE_CONTROL_FLUSH_ENABLE | INTEL_PIPE_CONTROL_CS_STALL
		| INTEL_PIPE_CONTROL_GLOBAL_GTT_IVB | INTEL_PIPE_CONTROL_QW_WRITE;
	*cs++ = address;
	*cs++ = 0;
	*cs++ = (uint32)value;
	*cs++ = (uint32)(value >> 32);
	// gen8_emit_fini_breadcrumb_tail()
	*cs++ = INTEL_MI_USER_INTERRUPT;
	*cs++ = INTEL_MI_ARB_ON_OFF | INTEL_MI_ARB_ENABLE;
	// emit_preempt_busywait()
	*cs++ = INTEL_MI_ARB_CHECK;
	*cs++ = INTEL_MI_SEMAPHORE_WAIT | INTEL_MI_SEMAPHORE_GLOBAL_GTT
		| INTEL_MI_SEMAPHORE_POLL | INTEL_MI_SEMAPHORE_SAD_EQ_SDD;
	*cs++ = 0;
	*cs++ = preemptAddress;
	*cs++ = 0;
	*cs++ = INTEL_MI_NOOP;
	return cs;
}


// Intel A (13 Dec 2026): gen8_emit_init_breadcrumb(), between the
// invalidate and the first batch, as Linux emits it for every request of a
// timeline with an initial breadcrumb (all of them on execlists). The word
// tells a hang dump whether the engine got into the user payload, and the
// MI_ARB_CHECK is the arbitration point before it.
static uint32*
emit_init_breadcrumb(uint32* cs, uint32 address, uint32 value)
{
	*cs++ = INTEL_MI_STORE_DWORD_IMM_GEN4 | INTEL_MI_USE_GGTT;
	*cs++ = address;
	*cs++ = 0;
	*cs++ = value;
	*cs++ = INTEL_MI_NOOP;
	*cs++ = INTEL_MI_ARB_CHECK;
	return cs;
}


static uint32*
emit_bb_start(uint32* cs, uint32 address)
{
	// gen8_emit_bb_start() with I915_DISPATCH_SECURE: global GTT,
	// privileged
	*cs++ = INTEL_MI_ARB_ON_OFF | INTEL_MI_ARB_ENABLE;
	*cs++ = INTEL_MI_BATCH_BUFFER_START_GEN8;
	*cs++ = address;
	*cs++ = 0;
	*cs++ = INTEL_MI_ARB_ON_OFF | INTEL_MI_ARB_DISABLE;
	*cs++ = INTEL_MI_NOOP;
	return cs;
}


static void
build_indirect_context(intel_gpu& gpu, uint32& _size)
{
	// gen9_init_indirectctx_bb()
	uint32* start = intel_gpu_page(gpu, INTEL_GPU_PAGE_WA_CTX);
	uint32* cs = start;
	const uint32 scratch = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_SCRATCH)
		+ INTEL_GT_SCRATCH_FIELD_COHERENTL3_WA;

	*cs++ = INTEL_MI_ARB_ON_OFF | INTEL_MI_ARB_DISABLE;

	// gen8_emit_flush_coherentl3_wa()
	*cs++ = INTEL_MI_STORE_REGISTER_MEM_GEN8 | INTEL_MI_SRM_LRM_GLOBAL_GTT;
	*cs++ = INTEL_GEN8_L3SQCREG4;
	*cs++ = scratch;
	*cs++ = 0;
	*cs++ = INTEL_MI_LOAD_REGISTER_IMM(1);
	*cs++ = INTEL_GEN8_L3SQCREG4;
	*cs++ = 0x40400000 | INTEL_GEN8_LQSC_FLUSH_COHERENT_LINES;
	cs = emit_pipe_control(cs, INTEL_PIPE_CONTROL_CS_STALL
		| INTEL_PIPE_CONTROL_DC_FLUSH_ENABLE, 0);
	*cs++ = INTEL_MI_LOAD_REGISTER_MEM_GEN8 | INTEL_MI_SRM_LRM_GLOBAL_GTT;
	*cs++ = INTEL_GEN8_L3SQCREG4;
	*cs++ = scratch;
	*cs++ = 0;

	cs = emit_pipe_control(cs, INTEL_PIPE_CONTROL_FLUSH_L3
		| INTEL_PIPE_CONTROL_STORE_DATA_INDEX | INTEL_PIPE_CONTROL_CS_STALL
		| INTEL_PIPE_CONTROL_QW_WRITE, INTEL_LRC_PPHWSP_SCRATCH_ADDR);

	// emit_lri()
	*cs++ = INTEL_MI_LOAD_REGISTER_IMM(3);
	*cs++ = INTEL_COMMON_SLICE_CHICKEN2;
	*cs++ = INTEL_MASKED_DISABLE(
		INTEL_GEN9_DISABLE_GATHER_AT_SET_SHADER_COMMON_SLICE);
	*cs++ = INTEL_FF_SLICE_CHICKEN;
	*cs++ = INTEL_MASKED_ENABLE(INTEL_FF_SLICE_CHICKEN_CL_PROVOKING_VERTEX_FIX);
	*cs++ = INTEL_3D_CHICKEN3;
	*cs++ = INTEL_MASKED_ENABLE(INTEL_3D_CHICKEN_SF_PROVOKING_VERTEX_FIX);
	*cs++ = INTEL_MI_NOOP;

	*cs++ = INTEL_MI_ARB_ON_OFF | INTEL_MI_ARB_ENABLE;

	while (((cs - start) * 4) % INTEL_CACHELINE_BYTES != 0)
		*cs++ = INTEL_MI_NOOP;

	_size = (cs - start) * 4;
}


static void
build_batches(intel_gpu& gpu)
{
	// render_state_setup(): relocations add the batch's GGTT address and
	// fill the 64-bit upper half; then pad to a cacheline
	uint32* nullState = intel_gpu_page(gpu, INTEL_GPU_PAGE_NULL_STATE);
	const uint32 nullBase = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_NULL_STATE);
	uint32 reloc = 0;
	uint32 i = 0;
	const uint32 items = B_COUNT_OF(kIntelGen9NullStateBatch);
	while (i < items) {
		uint32 value = kIntelGen9NullStateBatch[i];
		if (i * 4 == kIntelGen9NullStateRelocs[reloc]) {
			uint64 address = (uint64)value + nullBase;
			nullState[i++] = (uint32)address;
			value = (uint32)(address >> 32);
			reloc++;
		}
		nullState[i++] = value;
	}
	while (i % (INTEL_CACHELINE_BYTES / 4) != 0)
		nullState[i++] = INTEL_MI_NOOP;
	if (kIntelGen9NullStateRelocs[reloc] != 0xffffffff)
		INTEL_GPU_LOG("null state: only %" B_PRIu32 " relocations\n", reloc);

	// R5's test batch: one dword into the target page, then the end
	uint32* batch = intel_gpu_page(gpu, INTEL_GPU_PAGE_BATCH);
	batch[0] = INTEL_MI_STORE_DWORD_IMM_GEN4 | INTEL_MI_USE_GGTT;
	batch[1] = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_TARGET);
	batch[2] = 0;
	batch[3] = 0xdeadbeef;
	batch[4] = INTEL_MI_BATCH_BUFFER_END;
	batch[5] = INTEL_MI_NOOP;
}


// The register state of one context (lrc_init_state(), I1b), with pml4 in
// PDP0. context is the kernel-only view of its PPHWSP page; the register
// state is the page after it. The ring registers are the caller's.
// I3c: with a default image (Linux's engine->default_state) the context
// starts as a copy of it and its saved state is restored on the first run;
// without one (the kernel context that records it) restore is inhibited.
static void
init_context_image(intel_gpu& gpu, uint32* context, phys_addr_t pml4Address,
	const uint32* defaultImage)
{
	const uint32 base = INTEL_RENDER_RING_BASE;
	const bool inhibit = defaultImage == NULL;

	// lrc_init_state(): the default image, or nothing; then clear the
	// PPHWSP (__lrc_init_regs() clears the register page when inhibited)
	if (inhibit)
		memset(context, 0, INTEL_GEN9_LR_CONTEXT_RENDER_PAGES * B_PAGE_SIZE);
	else {
		memcpy(context, defaultImage,
			INTEL_GEN9_LR_CONTEXT_RENDER_PAGES * B_PAGE_SIZE);
		memset(context, 0, B_PAGE_SIZE);
	}
	uint32* regs = context + B_PAGE_SIZE / 4;

	// set_offsets(..., close = inhibit): the LRI headers and register
	// offsets; the values stay those of the default image
	const uint8* data = kGen9RcsOffsets;
	uint32* r = regs;
	while (*data != 0) {
		if ((*data & 0x80) != 0) {
			r += *data++ & 0x7f;
			continue;
		}
		uint8 count = *data & 0x3f;
		uint8 flags = *data >> 6;
		data++;
		*r = INTEL_MI_LOAD_REGISTER_IMM(count);
		if ((flags & 1) != 0)
			*r |= INTEL_MI_LRI_FORCE_POSTED;
		r++;
		do {
			uint32 offset = 0;
			uint8 v;
			do {
				v = *data++;
				offset <<= 7;
				offset |= v & 0x7f;
			} while ((v & 0x80) != 0);
			r[0] = base + (offset << 2);
			r += 2;
		} while (--count != 0);
	}
	if (inhibit)
		*r = INTEL_MI_BATCH_BUFFER_END;

	// init_common_regs(): restore inhibited only without a default image
	regs[INTEL_CTX_CONTEXT_CONTROL]
		= INTEL_MASKED_ENABLE(INTEL_CTX_CTRL_INHIBIT_SYN_CTX_SWITCH)
		| INTEL_MASKED_DISABLE(INTEL_CTX_CTRL_ENGINE_CTX_RESTORE_INHIBIT)
		| (inhibit ? INTEL_CTX_CTRL_ENGINE_CTX_RESTORE_INHIBIT : 0)
		| INTEL_MASKED_DISABLE(INTEL_CTX_CTRL_ENGINE_CTX_SAVE_INHIBIT
			| INTEL_CTX_CTRL_RS_CTX_ENABLE);
	regs[INTEL_CTX_TIMESTAMP] = 0;
	regs[INTEL_GEN9_CTX_BB_OFFSET + 1] = 0;

	// init_ppgtt_regs(): 4-level, PML4 in PDP0
	const uint64 pml4 = pml4Address;
	regs[INTEL_CTX_PDP0_UDW] = (uint32)(pml4 >> 32);
	regs[INTEL_CTX_PDP0_LDW] = (uint32)pml4;

	// init_wa_bb_regs() -> lrc_setup_indirect_ctx(); one indirect context
	// batch for every context, as Linux's engine->wa_ctx
	regs[INTEL_GEN9_CTX_INDIRECT_PTR + 1]
		= intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_WA_CTX)
			| (sIndirectSize / INTEL_CACHELINE_BYTES);
	regs[INTEL_GEN9_CTX_INDIRECT_OFFSET + 1]
		= INTEL_GEN9_CTX_RCS_INDIRECT_CTX_OFFSET_DEFAULT << 6;

	// __reset_stop_ring()
	regs[INTEL_GEN9_CTX_RING_MI_MODE + 1] &= ~INTEL_STOP_RING;
	regs[INTEL_GEN9_CTX_RING_MI_MODE + 1] |= INTEL_STOP_RING << 16;
}


void
intel_gpu_build_context(intel_gpu& gpu)
{
	build_indirect_context(gpu, sIndirectSize);
	// The kernel context always starts inhibited: it is the one whose image
	// becomes the default (__engines_record_defaults()).
	init_context_image(gpu, intel_gpu_page(gpu, INTEL_GPU_PAGE_CONTEXT),
		intel_gpu_physical(gpu, INTEL_GPU_PAGE_PPGTT), NULL);
	build_batches(gpu);
}


void
intel_gpu_record_default(intel_gpu& gpu)
{
	// __engines_record_defaults(): the image the kernel context saved after
	// the context workarounds and the null render state ran (the engine is
	// idle, so the save is complete). Recorded once; Linux keeps
	// engine->default_state across resets too.
	if (gpu.default_image != NULL)
		return;
	const size_t bytes = INTEL_GEN9_LR_CONTEXT_RENDER_PAGES * B_PAGE_SIZE;
	void* image = NULL;
	area_id area = create_area("intel gpu default context", &image,
		B_ANY_KERNEL_ADDRESS, bytes, B_FULL_LOCK,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	if (area < B_OK) {
		INTEL_GPU_LOG("default context: no memory (%s), contexts start "
			"inhibited\n", strerror(area));
		return;
	}
	memcpy(image, intel_gpu_page(gpu, INTEL_GPU_PAGE_CONTEXT), bytes);
	gpu.default_area = area;
	gpu.default_image = (uint32*)image;
	const uint32* regs = gpu.default_image + B_PAGE_SIZE / 4;
	INTEL_GPU_LOG("default context: recorded, CONTEXT_CONTROL 0x%08" B_PRIx32
		", R_PWR_CLK_STATE 0x%08" B_PRIx32 "\n", regs[INTEL_CTX_CONTEXT_CONTROL],
		regs[INTEL_CTX_R_PWR_CLK_STATE]);
}


void
intel_gpu_build_ring(intel_gpu& gpu)
{
	uint32* ring = intel_gpu_page(gpu, INTEL_GPU_PAGE_RING);
	memset(ring, 0, INTEL_GPU_RING_PAGES * B_PAGE_SIZE);
	uint32* cs = ring;

	const uint32 hwsp = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_HWSP);
	const uint32 seqnoAddress = hwsp + INTEL_GEM_HWS_SEQNO * 4;
	const uint32 preemptAddress = hwsp + INTEL_GEM_HWS_PREEMPT * 4;

	// execlists_request_alloc(): invalidate before the request
	cs = emit_flush_rcs(cs, false, true);

	// gen8_emit_init_breadcrumb()
	*cs++ = INTEL_MI_STORE_DWORD_IMM_GEN4 | INTEL_MI_USE_GGTT;
	*cs++ = seqnoAddress;
	*cs++ = 0;
	*cs++ = kSeqno - 1;
	*cs++ = INTEL_MI_NOOP;
	*cs++ = INTEL_MI_ARB_CHECK;

	// intel_engine_emit_ctx_wa(): barrier, LRI of the list, barrier
	cs = emit_flush_rcs(cs, true, true);
	*cs++ = INTEL_MI_LOAD_REGISTER_IMM(B_COUNT_OF(kContextWorkarounds));
	for (size_t i = 0; i < B_COUNT_OF(kContextWorkarounds); i++) {
		*cs++ = kContextWorkarounds[i][0];
		*cs++ = kContextWorkarounds[i][1];
	}
	*cs++ = INTEL_MI_NOOP;
	cs = emit_flush_rcs(cs, true, true);

	// intel_renderstate_emit(): the null state batch (no aux batch on a
	// part without pooled EUs)
	cs = emit_bb_start(cs, intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_NULL_STATE));

	// R5's test batch, started the same way
	cs = emit_bb_start(cs, intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_BATCH));

	// gen8_emit_fini_breadcrumb_rcs()
	cs = emit_pipe_control(cs, INTEL_PIPE_CONTROL_CS_STALL
		| INTEL_PIPE_CONTROL_TLB_INVALIDATE
		| INTEL_PIPE_CONTROL_RENDER_TARGET_CACHE_FLUSH
		| INTEL_PIPE_CONTROL_DEPTH_CACHE_FLUSH
		| INTEL_PIPE_CONTROL_DC_FLUSH_ENABLE, 0);
	// gen8_emit_ggtt_write_rcs()
	*cs++ = INTEL_GFX_OP_PIPE_CONTROL(6);
	*cs++ = INTEL_PIPE_CONTROL_FLUSH_ENABLE | INTEL_PIPE_CONTROL_CS_STALL
		| INTEL_PIPE_CONTROL_GLOBAL_GTT_IVB | INTEL_PIPE_CONTROL_QW_WRITE;
	*cs++ = seqnoAddress;
	*cs++ = 0;
	*cs++ = kSeqno;
	*cs++ = 0;
	// gen8_emit_fini_breadcrumb_tail()
	*cs++ = INTEL_MI_USER_INTERRUPT;
	*cs++ = INTEL_MI_ARB_ON_OFF | INTEL_MI_ARB_ENABLE;
	// emit_preempt_busywait()
	*cs++ = INTEL_MI_ARB_CHECK;
	*cs++ = INTEL_MI_SEMAPHORE_WAIT | INTEL_MI_SEMAPHORE_GLOBAL_GTT
		| INTEL_MI_SEMAPHORE_POLL | INTEL_MI_SEMAPHORE_SAD_EQ_SDD;
	*cs++ = 0;
	*cs++ = preemptAddress;
	*cs++ = 0;
	*cs++ = INTEL_MI_NOOP;
	gpu.ring_tail = (cs - ring) * 4;
	// gen8_emit_wa_tail()
	*cs++ = INTEL_MI_ARB_CHECK;
	*cs++ = INTEL_MI_NOOP;

	gpu.seqno = kSeqno;
	// the requests of intel_gpu_kernel_switch() follow the wa tail
	gpu.kernel_emit = (cs - ring) * 4;

	// lrc_update_regs()
	uint32* regs = intel_gpu_page(gpu, INTEL_GPU_PAGE_CONTEXT + 1);
	regs[INTEL_CTX_RING_START] = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_RING);
	regs[INTEL_CTX_RING_HEAD] = 0;
	regs[INTEL_CTX_RING_TAIL] = gpu.ring_tail;
	regs[INTEL_CTX_RING_CTL]
		= INTEL_RING_CTL_SIZE(INTEL_GPU_RING_PAGES * B_PAGE_SIZE)
			| INTEL_RING_VALID;
	regs[INTEL_CTX_R_PWR_CLK_STATE] = gpu.rpcs;
}


void
intel_gpu_engine_start(intel_gpu& gpu)
{
	const uint32 base = INTEL_RENDER_RING_BASE;
	uint32* hwsp = intel_gpu_page(gpu, INTEL_GPU_PAGE_HWSP);

	// The status page: CSB entries invalid, write pointer at the reset
	// value (reset_csb_pointers()), seqno slot not yet written, the
	// preemption semaphore released.
	memset(hwsp, 0, B_PAGE_SIZE);
	for (uint32 i = 0; i < INTEL_GEN8_CSB_ENTRIES * 2; i++)
		hwsp[INTEL_HWS_CSB_BUF0_INDEX + i] = kCsbInvalid;
	hwsp[INTEL_HWS_CSB_WRITE_INDEX] = INTEL_GEN8_CSB_ENTRIES - 1;
	gpu.csb_head = INTEL_GEN8_CSB_ENTRIES - 1;
	hwsp[INTEL_GEM_HWS_SEQNO] = 0xffffffff;
	hwsp[INTEL_GEM_HWS_PREEMPT] = 0;
	__sync_synchronize();

	// The order of the trace (execlists_resume()): interrupt mask, status
	// page write mask, execlists on, ring running, status page address,
	// then the error interrupt.
	intel_gpu_arm_user_interrupt(gpu, false);
	intel_gpu_write(gpu, INTEL_RING_HWSTAM(base), ~0u);
	intel_gpu_write(gpu, INTEL_RING_MODE_GEN7(base),
		INTEL_MASKED_ENABLE(INTEL_GFX_RUN_LIST_ENABLE));
	intel_gpu_write(gpu, INTEL_RING_MI_MODE(base),
		INTEL_MASKED_DISABLE(INTEL_STOP_RING));
	intel_gpu_write(gpu, INTEL_RING_HWS_PGA(base),
		intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_HWSP));
	intel_gpu_read(gpu, INTEL_RING_HWS_PGA(base));

	// enable_error_interrupt()
	intel_gpu_write(gpu, INTEL_RING_EMR(base), ~0u);
	intel_gpu_write(gpu, INTEL_RING_EIR(base), ~0u);
	atomic_set(&gpu.cs_error, 0);
	uint32 esr = intel_gpu_read(gpu, INTEL_RING_ESR(base));
	if (esr != 0)
		INTEL_GPU_LOG("rcs0: ESR 0x%08" B_PRIx32 " before start\n", esr);
	intel_gpu_write(gpu, INTEL_RING_EMR(base), ~INTEL_ERROR_INSTRUCTION);

	gpu.engine_started = true;
}


void
intel_gpu_submit(intel_gpu& gpu)
{
	const uint32 base = INTEL_RENDER_RING_BASE;

	// lrc_descriptor() | CTX_DESC_FORCE_RESTORE. Intel A (13 Dec 2026):
	// high priority, as Linux gives its kernel context (the trace submits
	// descriptor ..._fffe651d, bit 10); a file context stays normal.
	uint32 descriptor = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_CONTEXT)
		| INTEL_GEN8_CTX_VALID
		| INTEL_LEGACY_64B_CONTEXT << INTEL_GEN8_CTX_ADDRESSING_MODE_SHIFT
		| INTEL_GEN8_CTX_PRIVILEGE
		| INTEL_GEN8_CTX_FORCE_RESTORE
		| INTEL_GEN12_CTX_PRIORITY_HIGH;
	INTEL_GPU_LOG("ELSP: context 0x%08" B_PRIx32 "_%08" B_PRIx32 ", ring tail 0x%"
		B_PRIx32 "\n", kContextId, descriptor, gpu.ring_tail);

	// every CPU write to the pages must be visible before the GPU starts
	__sync_synchronize();
	intel_gpu_read(gpu, INTEL_RING_HWS_PGA(base));

	intel_gpu_arm_user_interrupt(gpu, true);

	// execlists_submit_ports(): port 1 (empty), then port 0, upper first
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), 0);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), 0);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), kContextId);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), descriptor);
}


// X1 stick 2 (16 Dec 2026): Linux parks the GT only after every engine ran
// a request on the kernel context (gt/intel_engine_pm.c
// switch_to_kernel_context(); in the X1 trace the ELSP writes with ccid
// 0x20 at 133.548085 to .548375, then RC6 at .548382). The engine's last
// context is then one the kernel never frees, and RC6 saves no file
// context. The request is an empty one, as Linux's: the invalidate of
// execlists_request_alloc(), then the breadcrumb (gen8_emit_fini_
// breadcrumb_rcs()) into the status page's seqno, then the wa tail. It
// goes after the fence request in the kernel context's ring and wraps as a
// file context's ring does.
uint32
intel_gpu_kernel_switch(intel_gpu& gpu)
{
	const uint32 base = INTEL_RENDER_RING_BASE;
	const uint32 ringBytes = INTEL_GPU_RING_PAGES * B_PAGE_SIZE;
	uint32* ring = intel_gpu_page(gpu, INTEL_GPU_PAGE_RING);
	// invalidate (12), breadcrumb (20), wa tail (2)
	const uint32 bytes = (12 + 20 + 2) * 4;
	if (gpu.kernel_emit + bytes > ringBytes) {
		for (uint32 at = gpu.kernel_emit; at < ringBytes; at += 4)
			ring[at / 4] = INTEL_MI_NOOP;
		gpu.kernel_emit = 0;
	}

	uint32* start = ring + gpu.kernel_emit / 4;
	uint32* cs = start;
	cs = emit_flush_rcs(cs, false, true);
	const uint32 hwsp = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_HWSP);
	const uint32 seqno = ++gpu.seqno;
	cs = emit_fini_breadcrumb(cs, hwsp + INTEL_GEM_HWS_SEQNO * 4, seqno,
		hwsp + INTEL_GEM_HWS_PREEMPT * 4);
	const uint32 tail = gpu.kernel_emit + (cs - start) * 4;
	// gen8_emit_wa_tail()
	*cs++ = INTEL_MI_ARB_CHECK;
	*cs++ = INTEL_MI_NOOP;
	gpu.kernel_emit += (cs - start) * 4;
	if (gpu.kernel_emit == ringBytes)
		gpu.kernel_emit = 0;

	// execlists_update_context(): the tail into the image
	uint32* regs = intel_gpu_page(gpu, INTEL_GPU_PAGE_CONTEXT + 1);
	regs[INTEL_CTX_RING_TAIL] = tail;

	// As intel_gpu_submit(): high priority, and a full restore, because the
	// engine holds a file context (the trace's descriptor ..._fffe651d)
	uint32 descriptor = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_CONTEXT)
		| INTEL_GEN8_CTX_VALID
		| INTEL_LEGACY_64B_CONTEXT << INTEL_GEN8_CTX_ADDRESSING_MODE_SHIFT
		| INTEL_GEN8_CTX_PRIVILEGE
		| INTEL_GEN8_CTX_FORCE_RESTORE
		| INTEL_GEN12_CTX_PRIORITY_HIGH;

	__sync_synchronize();
	intel_gpu_read(gpu, INTEL_RING_HWS_PGA(base));

	intel_gpu_write(gpu, INTEL_RING_ELSP(base), 0);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), 0);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), kContextId);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), descriptor);
	return seqno;
}


uint32
intel_gpu_csb_events(intel_gpu& gpu, uint32* _entries, bool log,
	uint32* _lastStatus, uint32* _lastId)
{
	// process_csb(): from the last read entry to the write pointer. Like
	// Linux 7.3 on the X1 (the trace), the read pointer register is only
	// written by the reset, never here.
	volatile uint32* hwsp = intel_gpu_page(gpu, INTEL_GPU_PAGE_HWSP);
	uint32 write = hwsp[INTEL_HWS_CSB_WRITE_INDEX] & 0x7;
	// process_csb(): rmb() so speculative CSB[] reads cannot precede csb_write
	asm volatile("lfence" ::: "memory");
	uint32 head = gpu.csb_head;
	uint32 events = 0;
	uint32 entries = 0;
	uint32 last = 0;
	uint32 lastId = 0;
	if (write < INTEL_GEN8_CSB_ENTRIES && head < INTEL_GEN8_CSB_ENTRIES) {
		static bool sLoggedStaleCsb = false;
		uint32 steps = 0;
		while (head != write && steps < INTEL_GEN8_CSB_ENTRIES) {
			steps++;
			head = (head + 1) % INTEL_GEN8_CSB_ENTRIES;
			uint32 index = INTEL_HWS_CSB_BUF0_INDEX + head * 2;
			uint32 status = hwsp[index];
			uint32 id = hwsp[index + 1];
			if (status == kCsbInvalid && id == kCsbInvalid) {
				// csb_read() (gt/intel_execlists_submission.c): re-read for
				// up to 10 us in case the GPU write is not visible yet.
				bigtime_t deadline = system_time() + 10;
				do {
					asm volatile("lfence" ::: "memory");
					status = hwsp[index];
					id = hwsp[index + 1];
					if (status != kCsbInvalid || id != kCsbInvalid)
						break;
					spin(1);
				} while (system_time() < deadline);
			}
			if (status == kCsbInvalid && id == kCsbInvalid) {
				if (!sLoggedStaleCsb) {
					sLoggedStaleCsb = true;
					INTEL_GPU_LOG("CSB[%" B_PRIu32 "]: stale entry (0x%08"
						B_PRIx32 ")\n", head, kCsbInvalid);
				}
				continue;
			}
			// csb_read(): mark the entry consumed so a stale reuse can be
			// spotted. Gen 9 BC has LLC (HWSP is WB coherent), so no
			// cache-line clflush is needed.
			hwsp[index] = kCsbInvalid;
			hwsp[index + 1] = kCsbInvalid;
			if (log) {
				INTEL_GPU_LOG("CSB[%" B_PRIu32 "]: status 0x%08" B_PRIx32
					" context 0x%08" B_PRIx32 "\n", head, status, id);
			}
			events |= status;
			last = status;
			lastId = id;
			entries++;
		}
		gpu.csb_head = head;
	}
	if (_entries != NULL)
		*_entries = entries;
	if (_lastStatus != NULL)
		*_lastStatus = last;
	if (_lastId != NULL)
		*_lastId = lastId;
	return events;
}


// #pragma mark - I2b: the context of one render node file


void
intel_gpu_vm_context(intel_gpu& gpu, intel_gpu_vm& vm)
{
	uint32* context = (uint32*)vm.ctx_cpu;
	init_context_image(gpu, context, vm.pml4, gpu.default_image);

	uint32* ring = context + INTEL_GPU_CTX_IMAGE_PAGES * B_PAGE_SIZE / 4;
	memset(ring, 0, INTEL_GPU_CTX_RING_PAGES * B_PAGE_SIZE);

	// lrc_update_regs() for an empty ring
	uint32* regs = context + B_PAGE_SIZE / 4;
	regs[INTEL_CTX_RING_START]
		= vm.ctx_ggtt + INTEL_GPU_CTX_IMAGE_PAGES * B_PAGE_SIZE;
	regs[INTEL_CTX_RING_HEAD] = 0;
	regs[INTEL_CTX_RING_TAIL] = 0;
	regs[INTEL_CTX_RING_CTL]
		= INTEL_RING_CTL_SIZE(INTEL_GPU_CTX_RING_PAGES * B_PAGE_SIZE)
			| INTEL_RING_VALID;
	regs[INTEL_CTX_R_PWR_CLK_STATE] = gpu.rpcs;

	vm.emit = 0;
	vm.tail = 0;
	vm.submitted_seq = 0;
	vm.pending_bytes = 0;
	vm.force_restore = true;
}


uint32
intel_gpu_request_dwords(uint32 batches)
{
	// invalidate (12), initial breadcrumb (6), batches (6 each),
	// breadcrumb (20), wa tail (2)
	return 12 + 6 + 6 * batches + 20 + 2;
}


uint32
intel_gpu_vm_request(intel_gpu& gpu, intel_gpu_vm& vm,
	const uint64* batches, uint32 count, uint64 sequence)
{
	const uint32 ringBytes = INTEL_GPU_CTX_RING_PAGES * B_PAGE_SIZE;
	uint32* ring = (uint32*)(vm.ctx_cpu
		+ INTEL_GPU_CTX_IMAGE_PAGES * B_PAGE_SIZE);
	const uint32 bytes = intel_gpu_request_dwords(count) * 4;
	uint32 pad = 0;

	// intel_ring_begin(): a request does not wrap; the rest of the ring
	// becomes MI_NOOP and the request starts at 0
	if (vm.emit + bytes > ringBytes) {
		pad = ringBytes - vm.emit;
		for (uint32 at = vm.emit; at < ringBytes; at += 4)
			ring[at / 4] = INTEL_MI_NOOP;
		vm.emit = 0;
	}

	uint32* start = ring + vm.emit / 4;
	uint32* cs = start;
	cs = emit_flush_rcs(cs, false, true);
	const uint32 fences = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_FENCES);
	cs = emit_init_breadcrumb(cs,
		fences + INTEL_GPU_STARTED_OFFSET + vm.slot * 8, (uint32)sequence);
	for (uint32 i = 0; i < count; i++)
		cs = emit_bb_start_ppgtt(cs, batches[i]);
	const uint32 hwsp = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_HWSP);
	cs = emit_fini_breadcrumb(cs,
		fences + vm.slot * 8, sequence,
		hwsp + INTEL_GEM_HWS_PREEMPT * 4);
	vm.tail = vm.emit + (cs - start) * 4;
	// gen8_emit_wa_tail(): past the tail, so a later submit never points
	// the tail at the head
	*cs++ = INTEL_MI_ARB_CHECK;
	*cs++ = INTEL_MI_NOOP;
	uint32 written = (uint32)(cs - start) * 4;
	vm.emit += written;
	if (vm.emit == ringBytes)
		vm.emit = 0;
	vm.last_seq = sequence;
	return pad + written;
}


void
intel_gpu_vm_submit(intel_gpu& gpu, intel_gpu_vm& vm)
{
	const uint32 base = INTEL_RENDER_RING_BASE;

	// Review of boot i7d: the PTEs written since the last flush leave the
	// CPU cache before the engine may walk them
	intel_gpu_vm_flush_pending(vm);

	// execlists_update_context(): the tail into the image
	uint32* regs = (uint32*)(vm.ctx_cpu + B_PAGE_SIZE);
	const uint32 previous = regs[INTEL_CTX_RING_TAIL];
	regs[INTEL_CTX_RING_TAIL] = vm.tail;
	// Intel A (13 Dec 2026), WaIdleLiteRestore: a tail that does not move
	// forward (the ring wrapped, or the same tail again) forces a full
	// restore, as execlists_update_context() does when
	// intel_ring_direction(ring, tail, prev) <= 0
	if (vm.tail <= previous)
		vm.force_restore = true;

	// lrc_descriptor(); CTX_DESC_FORCE_RESTORE on the first submit after
	// the image was (re)built and when the tail did not move forward
	uint32 descriptor = vm.ctx_ggtt
		| INTEL_GEN8_CTX_VALID
		| INTEL_LEGACY_64B_CONTEXT << INTEL_GEN8_CTX_ADDRESSING_MODE_SHIFT
		| INTEL_GEN8_CTX_PRIVILEGE
		| INTEL_GEN12_CTX_PRIORITY_NORMAL;
	if (vm.force_restore)
		descriptor |= INTEL_GEN8_CTX_FORCE_RESTORE;
	vm.force_restore = false;

	// every CPU write to the ring and the image before the GPU starts
	__sync_synchronize();
	intel_gpu_read(gpu, INTEL_RING_HWS_PGA(base));

	// execlists_submit_ports(): port 1 (empty), then port 0, upper first
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), 0);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), 0);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), kFirstFileContextId + vm.slot);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), descriptor);
}
