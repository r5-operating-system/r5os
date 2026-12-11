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
static const uint32 kContextId = 0x20;
	// execlists ccid of the first context, port 0 upper dword in the trace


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


void
intel_gpu_build_context(intel_gpu& gpu)
{
	const uint32 base = INTEL_RENDER_RING_BASE;

	// lrc_init_state(): clear the PPHWSP and the register state page
	memset(intel_gpu_page(gpu, INTEL_GPU_PAGE_CONTEXT), 0,
		INTEL_GEN9_LR_CONTEXT_RENDER_PAGES * B_PAGE_SIZE);
	uint32* regs = intel_gpu_page(gpu, INTEL_GPU_PAGE_CONTEXT + 1);

	// set_offsets(..., close = true)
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
	*r = INTEL_MI_BATCH_BUFFER_END;

	// init_common_regs(), restore inhibited for the first run
	regs[INTEL_CTX_CONTEXT_CONTROL]
		= INTEL_MASKED_ENABLE(INTEL_CTX_CTRL_INHIBIT_SYN_CTX_SWITCH)
		| INTEL_MASKED_DISABLE(INTEL_CTX_CTRL_ENGINE_CTX_RESTORE_INHIBIT)
		| INTEL_CTX_CTRL_ENGINE_CTX_RESTORE_INHIBIT
		| INTEL_MASKED_DISABLE(INTEL_CTX_CTRL_ENGINE_CTX_SAVE_INHIBIT
			| INTEL_CTX_CTRL_RS_CTX_ENABLE);
	regs[INTEL_CTX_TIMESTAMP] = 0;
	regs[INTEL_GEN9_CTX_BB_OFFSET + 1] = 0;

	// init_ppgtt_regs(): 4-level, PML4 in PDP0
	const uint64 pml4 = intel_gpu_physical(gpu, INTEL_GPU_PAGE_PPGTT);
	regs[INTEL_CTX_PDP0_UDW] = (uint32)(pml4 >> 32);
	regs[INTEL_CTX_PDP0_LDW] = (uint32)pml4;

	// init_wa_bb_regs() -> lrc_setup_indirect_ctx()
	uint32 indirectSize;
	build_indirect_context(gpu, indirectSize);
	regs[INTEL_GEN9_CTX_INDIRECT_PTR + 1]
		= intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_WA_CTX)
			| (indirectSize / INTEL_CACHELINE_BYTES);
	regs[INTEL_GEN9_CTX_INDIRECT_OFFSET + 1]
		= INTEL_GEN9_CTX_RCS_INDIRECT_CTX_OFFSET_DEFAULT << 6;

	// __reset_stop_ring()
	regs[INTEL_GEN9_CTX_RING_MI_MODE + 1] &= ~INTEL_STOP_RING;
	regs[INTEL_GEN9_CTX_RING_MI_MODE + 1] |= INTEL_STOP_RING << 16;

	build_batches(gpu);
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
		hwsp[INTEL_HWS_CSB_BUF0_INDEX + i] = 0xffffffff;
	hwsp[INTEL_HWS_CSB_WRITE_INDEX] = INTEL_GEN8_CSB_ENTRIES - 1;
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

	// lrc_descriptor() | CTX_DESC_FORCE_RESTORE, normal priority
	uint32 descriptor = intel_gpu_ggtt(gpu, INTEL_GPU_PAGE_CONTEXT)
		| INTEL_GEN8_CTX_VALID
		| INTEL_LEGACY_64B_CONTEXT << INTEL_GEN8_CTX_ADDRESSING_MODE_SHIFT
		| INTEL_GEN8_CTX_PRIVILEGE
		| INTEL_GEN8_CTX_FORCE_RESTORE
		| INTEL_GEN12_CTX_PRIORITY_NORMAL;
	INTEL_GPU_LOG("ELSP: context 0x%08" B_PRIx32 "_%08" B_PRIx32 ", ring tail 0x%"
		B_PRIx32 "\n", kContextId, descriptor, gpu.ring_tail);

	// every CPU write through the write-combined aperture must have landed
	__sync_synchronize();
	intel_gpu_read(gpu, INTEL_RING_HWS_PGA(base));

	intel_gpu_arm_user_interrupt(gpu, true);

	// execlists_submit_ports(): port 1 (empty), then port 0, upper first
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), 0);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), 0);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), kContextId);
	intel_gpu_write(gpu, INTEL_RING_ELSP(base), descriptor);
}


uint32
intel_gpu_csb_events(intel_gpu& gpu, uint32* _entries)
{
	// process_csb(): from the last read entry to the write pointer
	volatile uint32* hwsp = intel_gpu_page(gpu, INTEL_GPU_PAGE_HWSP);
	uint32 write = hwsp[INTEL_HWS_CSB_WRITE_INDEX] & 0x7;
	uint32 head = INTEL_GEN8_CSB_ENTRIES - 1;
	uint32 events = 0;
	uint32 entries = 0;
	if (write < INTEL_GEN8_CSB_ENTRIES) {
		while (head != write && entries < INTEL_GEN8_CSB_ENTRIES) {
			head = (head + 1) % INTEL_GEN8_CSB_ENTRIES;
			uint32 status = hwsp[INTEL_HWS_CSB_BUF0_INDEX + head * 2];
			uint32 id = hwsp[INTEL_HWS_CSB_BUF0_INDEX + head * 2 + 1];
			INTEL_GPU_LOG("CSB[%" B_PRIu32 "]: status 0x%08" B_PRIx32
				" context 0x%08" B_PRIx32 "\n", head, status, id);
			events |= status;
			entries++;
		}
	}
	if (_entries != NULL)
		*_entries = entries;
	return events;
}
