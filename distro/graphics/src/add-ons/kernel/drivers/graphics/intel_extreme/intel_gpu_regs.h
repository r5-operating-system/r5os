/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * Gen 9 render engine registers and commands for the Intel render backend
 * (docs/design/INTEL-GPU-PLAN.md, step I1b). These are facts: offsets, bits
 * and command encodings read in Linux 6.18 i915, whose files used here all
 * carry "SPDX-License-Identifier: MIT" (Copyright Intel Corporation):
 * gt/intel_engine_regs.h, gt/intel_gt_regs.h, gt/intel_gpu_commands.h,
 * gt/intel_lrc.h, gt/intel_lrc_reg.h, gt/intel_engine.h, i915_reg.h.
 * The X1 trace of 11 Dec 2026 (generated/trace-x1-gpu-1, local) confirms
 * every register written here; docs/GRAPHICS.md, "Intel fence on Gen 9",
 * has the comparison.
 */
#ifndef INTEL_GPU_REGS_H
#define INTEL_GPU_REGS_H


#include <SupportDefs.h>


// Masked registers: the upper 16 bits say which lower bits a write changes.
#define INTEL_MASKED_ENABLE(bits)	(((bits) << 16) | (bits))
#define INTEL_MASKED_DISABLE(bits)	((bits) << 16)

// Engine MMIO bases (gt/intel_engine_cs.c, intel_engines[]).
#define INTEL_RENDER_RING_BASE		0x02000
#define INTEL_BLT_RING_BASE			0x22000
#define INTEL_BSD_RING_BASE			0x12000
#define INTEL_VEBOX_RING_BASE		0x1a000

// Per engine (gt/intel_engine_regs.h)
#define INTEL_RING_TAIL(base)			((base) + 0x30)
#define INTEL_RING_HEAD(base)			((base) + 0x34)
#define INTEL_RING_START(base)			((base) + 0x38)
#define INTEL_RING_CTL(base)			((base) + 0x3c)
#define INTEL_RING_IPEHR(base)			((base) + 0x68)
#define INTEL_RING_INSTDONE(base)		((base) + 0x6c)
#define INTEL_RING_ACTHD(base)			((base) + 0x74)
#define INTEL_RING_HWS_PGA(base)		((base) + 0x80)
#define INTEL_RING_NOPID(base)			((base) + 0x94)
#define INTEL_RING_HWSTAM(base)			((base) + 0x98)
#define INTEL_RING_MI_MODE(base)		((base) + 0x9c)
#define		INTEL_MODE_IDLE					(1 << 9)
#define		INTEL_STOP_RING					(1 << 8)
#define INTEL_RING_IMR(base)			((base) + 0xa8)
#define INTEL_RING_EIR(base)			((base) + 0xb0)
#define INTEL_RING_EMR(base)			((base) + 0xb4)
#define INTEL_RING_ESR(base)			((base) + 0xb8)
#define		INTEL_ERROR_INSTRUCTION			(1 << 0)
#define INTEL_RING_RESET_CTL(base)		((base) + 0xd0)
#define		INTEL_RESET_CTL_CAT_ERROR		(1 << 2)
#define		INTEL_RESET_CTL_READY_TO_RESET	(1 << 1)
#define		INTEL_RESET_CTL_REQUEST_RESET	(1 << 0)
#define INTEL_RING_ELSP(base)			((base) + 0x230)
#define INTEL_RING_EXECLIST_STATUS_LO(base)	((base) + 0x234)
#define INTEL_RING_EXECLIST_STATUS_HI(base)	((base) + 0x238)
#define INTEL_RING_MODE_GEN7(base)		((base) + 0x29c)
#define		INTEL_GFX_RUN_LIST_ENABLE		(1 << 15)
#define INTEL_RING_CONTEXT_STATUS_PTR(base)	((base) + 0x3a0)
#define INTEL_RING_FORCE_TO_NONPRIV(base, i)	((base) + 0x4d0 + (i) * 4)
#define		INTEL_NONPRIV_ACCESS_RD			(1 << 28)
#define		INTEL_NONPRIV_RANGE_4			(1 << 0)
#define INTEL_NONPRIV_SLOTS				12
#define INTEL_RING_CTX_TIMESTAMP(base)	((base) + 0x3a8)
// Intel A (13 Dec 2026): the rest of i915's error capture
// (gt/intel_engine_regs.h, Linux 6.18)
#define INTEL_RING_ACTHD_UDW(base)		((base) + 0x5c)
#define INTEL_RING_DMA_FADD_UDW(base)	((base) + 0x60)
#define INTEL_RING_INSTPS(base)			((base) + 0x70)
#define INTEL_RING_DMA_FADD(base)		((base) + 0x78)
#define INTEL_RING_BBSTATE(base)		((base) + 0x110)
#define INTEL_RING_BBADDR(base)			((base) + 0x140)
#define INTEL_RING_BBADDR_UDW(base)		((base) + 0x168)
#define INTEL_GEN8_RING_PDP_LDW(base, n)	((base) + 0x270 + (n) * 8)
#define INTEL_GEN8_RING_PDP_UDW(base, n)	((base) + 0x270 + (n) * 8 + 4)
#define INTEL_ERROR_GEN6				0x040a0
#define INTEL_DONE_REG					0x040b0
#define INTEL_GEN7_SC_INSTDONE			0x07100

// Intel A: the MMIO TLB invalidate of the render engine (gt/intel_tlb.c
// mmio_invalidate_full(), gen8_regs[RENDER_CLASS]); the trace writes it
// with GEN8_BTCR after the record-defaults contexts ran
#define INTEL_GEN8_RTCR					0x04260
#define		INTEL_GEN8_RTCR_INVALIDATE		(1 << 0)

// Intel A: WAC6entrylatency:cfl (intel_clock_gating.c
// cfl_init_clock_gating()); the trace writes 0x400000ff
#define INTEL_FBC_LLC_READ_CTRL			0x09044
#define		INTEL_FBC_LLC_FULLY_OPEN		(1 << 30)

// Intel A: gen9_rc6_enable() writes it after the engines' RING_MAX_IDLE
// (gt/uc/intel_guc_reg.h); trace 0x0c3e4 = 0xa
#define INTEL_GUC_MAX_IDLE_COUNT		0x0c3e4

// GT error registers (gt/intel_gt_regs.h, i915_reg.h)
#define INTEL_PGTBL_ER					0x02024
#define INTEL_IPEIR_I965				0x02064
#define INTEL_GEN8_RING_FAULT_REG		0x04094
#define		INTEL_RING_FAULT_VALID			(1 << 0)

// Forcewake, graphics version 9 (gt/intel_gt_regs.h, intel_uncore.c)
#define INTEL_FORCEWAKE_RENDER_GEN9		0x0a278
#define INTEL_FORCEWAKE_ACK_RENDER_GEN9	0x00d84
#define INTEL_FORCEWAKE_GT_GEN9			0x0a188
#define INTEL_FORCEWAKE_ACK_GT_GEN9		0x130044
#define INTEL_FORCEWAKE_MEDIA_GEN9		0x0a270
#define INTEL_FORCEWAKE_ACK_MEDIA_GEN9	0x00d88
#define		INTEL_FORCEWAKE_KERNEL			(1 << 0)
#define		INTEL_FORCEWAKE_KERNEL_FALLBACK	(1 << 15)
#define		INTEL_FORCEWAKE_RESET			INTEL_MASKED_DISABLE(0xffff)

// Reset (gt/intel_gt_regs.h)
#define INTEL_GEN6_GDRST				0x0941c
#define		INTEL_GRDOM_FULL				(1 << 0)
#define		INTEL_GEN9_GRDOM_GUC			(1 << 5)

// Private PAT (gt/intel_gt_regs.h, gt/intel_gtt.c bdw_setup_private_ppat())
#define INTEL_GEN8_PRIVATE_PAT_LO		0x040e0
#define INTEL_GEN8_PRIVATE_PAT_HI		0x040e4

// GT workarounds (gt/intel_gt_regs.h, i915_reg.h)
#define INTEL_GEN8_MCR_SELECTOR			0x00fdc
#define		INTEL_GEN8_MCR_SLICE(s)			(((s) & 3) << 26)
#define		INTEL_GEN8_MCR_SUBSLICE(ss)		(((ss) & 3) << 24)
#define INTEL_GAM_ECOCHK				0x04090
#define		INTEL_BDW_DISABLE_HDC_INVALIDATION	(1 << 25)
#define INTEL_GEN9_GAMT_ECO_REG_RW_IA	0x04ab0
#define		INTEL_GAMT_ECO_ENABLE_IN_PLACE_DECOMPRESS	(1 << 18)
#define INTEL_MMCD_MISC_CTRL			0x04ddc
#define		INTEL_MMCD_PCLA					(1u << 31)
#define		INTEL_MMCD_HOTSPOT_EN			(1 << 27)
#define INTEL_GEN7_UCGCTL4				0x0940c
#define		INTEL_GEN8_EU_GAUNIT_CLOCK_GATE_DISABLE	(1 << 14)
#define INTEL_GEN8_L3_LRA_1_GPGPU		0x04dd4
#define		INTEL_GEN9_L3_LRA_1_GPGPU_DEFAULT_VALUE_SKL	0x67f1427f
#define INTEL_GEN8_GAMW_ECO_DEV_RW_IA	0x04080
#define		INTEL_GAMW_ECO_ENABLE_64K_IPS_FIELD	0xf
#define INTEL_HSW_GTT_CACHE_EN			0x04024
#define		INTEL_GTT_CACHE_EN_ALL			0xf0007fff

// Render engine workarounds (gt/intel_gt_regs.h, rcs_engine_wa_init())
#define INTEL_GEN9_CSFE_CHICKEN1_RCS	0x020d4
#define		INTEL_GEN9_PREEMPT_GPGPU_SYNC_SWITCH_DISABLE	(1 << 2)
#define INTEL_GEN7_FF_SLICE_CS_CHICKEN1	0x020e0
#define		INTEL_GEN9_FFSC_PERCTX_PREEMPT_CTRL	(1 << 14)
#define INTEL_GEN8_GARBCNTL				0x0b004
#define		INTEL_GEN9_GAPS_TSV_CREDIT_DISABLE	(1 << 7)
#define INTEL_GEN9_SCRATCH_LNCF1		0x0b008
#define		INTEL_GEN9_LNCF_NONIA_COHERENT_ATOMICS_ENABLE	(1 << 0)
#define INTEL_GEN8_L3SQCREG4			0x0b118
#define		INTEL_GEN8_LQSC_FLUSH_COHERENT_LINES	(1 << 21)
#define		INTEL_GEN8_LQSQ_NONIA_COHERENT_ATOMICS_ENABLE	(1 << 22)
#define INTEL_GEN9_SCRATCH1				0x0b11c
#define		INTEL_GEN9_LBS_SLA_RETRY_TIMER_DECREMENT_ENABLE	(1 << 2)
#define		INTEL_EVICTION_PERF_FIX_ENABLE	(1 << 8)

// Registers named by the whitelist and the context workarounds
#define INTEL_GEN9_CTX_PREEMPT_REG		0x02248
#define INTEL_GEN8_CS_CHICKEN1			0x02580
#define INTEL_COMMON_SLICE_CHICKEN2		0x07014
#define		INTEL_GEN9_DISABLE_GATHER_AT_SET_SHADER_COMMON_SLICE	(1 << 12)
#define INTEL_GEN8_HDC_CHICKEN1			0x07304
#define INTEL_PS_INVOCATION_COUNT		0x02348
#define INTEL_FF_SLICE_CHICKEN			0x02088
#define		INTEL_FF_SLICE_CHICKEN_CL_PROVOKING_VERTEX_FIX	(1 << 1)
#define INTEL_3D_CHICKEN3				0x02090
#define		INTEL_3D_CHICKEN_SF_PROVOKING_VERTEX_FIX	(1 << 12)

// MOCS (gt/intel_gt_regs.h, gt/intel_mocs.c)
#define INTEL_GEN9_GFX_MOCS(i)			(0x0c800 + (i) * 4)
#define INTEL_GEN9_MFX0_MOCS(i)			(0x0c900 + (i) * 4)
#define INTEL_GEN9_VEBOX_MOCS(i)		(0x0cb00 + (i) * 4)
#define INTEL_GEN9_BLT_MOCS(i)			(0x0cc00 + (i) * 4)
#define INTEL_GEN9_LNCFCMOCS(i)			(0x0b020 + (i) * 4)
#define INTEL_GEN9_NUM_MOCS_ENTRIES		64

// Fuses (gt/intel_gt_regs.h, gen9_sseu_info_init())
#define INTEL_GEN8_FUSE2				0x09120
#define		INTEL_GEN8_F2_S_ENA_SHIFT		25
#define		INTEL_GEN8_F2_S_ENA_MASK		(0x7 << 25)
#define		INTEL_GEN9_F2_SS_DIS_SHIFT		20
#define		INTEL_GEN9_F2_SS_DIS_MASK		(0xf << 20)
#define INTEL_GEN9_EU_DISABLE(slice)	(0x09134 + (slice) * 4)
#define INTEL_GEN9_MAX_SLICES			3
#define INTEL_GEN9_MAX_SUBSLICES		4
#define INTEL_GEN9_MAX_EUS_PER_SUBSLICE	8

// Context power clock state (gt/intel_engine_regs.h)
#define		INTEL_GEN8_RPCS_ENABLE			(1u << 31)
#define		INTEL_GEN8_RPCS_EU_MAX_SHIFT	4
#define		INTEL_GEN8_RPCS_EU_MIN_SHIFT	0

// GT interrupts (gt/intel_gt_regs.h, i915_reg.h)
#define INTEL_GEN8_MASTER_IRQ			0x44200
#define		INTEL_GEN8_GT_RCS_IRQ			(1 << 0)
#define		INTEL_GEN8_GT_BCS_IRQ			(1 << 1)
#define		INTEL_GEN8_GT_VCS0_IRQ			(1 << 2)
#define		INTEL_GEN8_GT_VCS1_IRQ			(1 << 3)
#define		INTEL_GEN8_GT_PM_IRQ			(1 << 4)
#define		INTEL_GEN8_GT_GUC_IRQ			(1 << 5)
#define		INTEL_GEN8_GT_VECS_IRQ			(1 << 6)
#define INTEL_GEN8_GT_ISR(bank)			(0x44300 + 0x10 * (bank))
#define INTEL_GEN8_GT_IMR(bank)			(0x44304 + 0x10 * (bank))
#define INTEL_GEN8_GT_IIR(bank)			(0x44308 + 0x10 * (bank))
#define INTEL_GEN8_GT_IER(bank)			(0x4430c + 0x10 * (bank))
#define INTEL_GEN8_GT_BANKS				4
#define		INTEL_GT_RENDER_USER_INTERRUPT	(1 << 0)
#define		INTEL_GT_CS_MASTER_ERROR_INTERRUPT	(1 << 3)
#define		INTEL_GT_CONTEXT_SWITCH_INTERRUPT	(1 << 8)
#define		INTEL_GT_WAIT_SEMAPHORE_INTERRUPT	(1 << 11)
#define		INTEL_GEN8_RCS_IRQ_SHIFT		0
#define		INTEL_GEN8_BCS_IRQ_SHIFT		16
#define		INTEL_GEN8_VCS0_IRQ_SHIFT		0
#define		INTEL_GEN8_VCS1_IRQ_SHIFT		16
#define		INTEL_GEN8_VECS_IRQ_SHIFT		0

// Hardware status page (gt/intel_engine.h); indexes in dwords
#define INTEL_HWS_CSB_BUF0_INDEX		0x10
#define INTEL_HWS_CSB_WRITE_INDEX		0x1f
#define INTEL_GEN8_CSB_ENTRIES			6
#define INTEL_GEM_HWS_PREEMPT			0x32
#define INTEL_GEM_HWS_SEQNO				0x40
#define INTEL_GEM_HWS_SCRATCH			0x80

// Context status buffer (gt/intel_execlists_submission.c, intel_lrc.h)
#define INTEL_CTX_STATUS_IDLE_ACTIVE	(1 << 0)
#define INTEL_CTX_STATUS_PREEMPTED		(1 << 1)
#define INTEL_CTX_STATUS_ELEMENT_SWITCH	(1 << 2)
#define INTEL_CTX_STATUS_ACTIVE_IDLE	(1 << 3)
#define INTEL_CTX_STATUS_COMPLETE		(1 << 4)

// Logical ring context (gt/intel_lrc.h, gt/intel_lrc_reg.h, gt/intel_lrc.c)
#define INTEL_LRC_PPHWSP_SCRATCH_ADDR	(0x34 * 4)
#define INTEL_GEN9_LR_CONTEXT_RENDER_PAGES	22
#define INTEL_GEN8_CTX_VALID			(1 << 0)
#define INTEL_GEN8_CTX_FORCE_RESTORE	(1 << 2)
#define INTEL_GEN8_CTX_ADDRESSING_MODE_SHIFT	3
#define INTEL_LEGACY_64B_CONTEXT		3
#define INTEL_GEN8_CTX_PRIVILEGE		(1 << 8)
#define INTEL_GEN12_CTX_PRIORITY_NORMAL	(1 << 9)
	// GEN12_CTX_PRIORITY_MASK bits 10:9; Linux 6.18 sets it on every
	// render engine (I915_ENGINE_HAS_EU_PRIORITY), Gen 9 too
#define INTEL_GEN12_CTX_PRIORITY_HIGH	(2 << 9)
#define INTEL_GEN11_SW_CTX_ID_SHIFT		37
#define INTEL_CTX_CTRL_ENGINE_CTX_RESTORE_INHIBIT	(1 << 0)
#define INTEL_CTX_CTRL_RS_CTX_ENABLE	(1 << 1)
#define INTEL_CTX_CTRL_ENGINE_CTX_SAVE_INHIBIT	(1 << 2)
#define INTEL_CTX_CTRL_INHIBIT_SYN_CTX_SWITCH	(1 << 3)
#define INTEL_CTX_CONTEXT_CONTROL		(0x02 + 1)
#define INTEL_CTX_RING_HEAD				(0x04 + 1)
#define INTEL_CTX_RING_TAIL				(0x06 + 1)
#define INTEL_CTX_RING_START			(0x08 + 1)
#define INTEL_CTX_RING_CTL				(0x0a + 1)
#define INTEL_CTX_TIMESTAMP				(0x22 + 1)
#define INTEL_CTX_PDP0_UDW				(0x30 + 1)
#define INTEL_CTX_PDP0_LDW				(0x32 + 1)
#define INTEL_CTX_R_PWR_CLK_STATE		(0x42 + 1)
#define INTEL_GEN9_CTX_RING_MI_MODE		0x54
#define INTEL_GEN9_CTX_BB_OFFSET		0x64
#define INTEL_GEN9_CTX_WA_BB_PER_CTX	0x18
#define INTEL_GEN9_CTX_INDIRECT_PTR		(INTEL_GEN9_CTX_WA_BB_PER_CTX + 2)
#define INTEL_GEN9_CTX_INDIRECT_OFFSET	(INTEL_GEN9_CTX_INDIRECT_PTR + 2)
#define INTEL_GEN9_CTX_RCS_INDIRECT_CTX_OFFSET_DEFAULT	0x26
#define INTEL_RING_CTL_SIZE(bytes)		((bytes) - B_PAGE_SIZE)
#define INTEL_RING_VALID				0x1
#define INTEL_CACHELINE_BYTES			64

// Commands (gt/intel_gpu_commands.h)
#define INTEL_MI_INSTR(opcode, flags)	(((opcode) << 23) | (flags))
#define INTEL_MI_NOOP					INTEL_MI_INSTR(0x00, 0)
#define INTEL_MI_USER_INTERRUPT			INTEL_MI_INSTR(0x02, 0)
#define INTEL_MI_ARB_CHECK				INTEL_MI_INSTR(0x05, 0)
#define INTEL_MI_ARB_ON_OFF				INTEL_MI_INSTR(0x08, 0)
#define		INTEL_MI_ARB_ENABLE				(1 << 0)
#define		INTEL_MI_ARB_DISABLE			(0 << 0)
#define INTEL_MI_BATCH_BUFFER_END		INTEL_MI_INSTR(0x0a, 0)
#define INTEL_MI_SEMAPHORE_WAIT			INTEL_MI_INSTR(0x1c, 2)
#define		INTEL_MI_SEMAPHORE_GLOBAL_GTT	(1 << 22)
#define		INTEL_MI_SEMAPHORE_POLL			(1 << 15)
#define		INTEL_MI_SEMAPHORE_SAD_EQ_SDD	(4 << 12)
#define INTEL_MI_STORE_DWORD_IMM_GEN4	INTEL_MI_INSTR(0x20, 2)
#define		INTEL_MI_USE_GGTT				(1 << 22)
#define INTEL_MI_LOAD_REGISTER_IMM(n)	INTEL_MI_INSTR(0x22, 2 * (n) - 1)
#define		INTEL_MI_LRI_FORCE_POSTED		(1 << 12)
#define INTEL_MI_STORE_REGISTER_MEM_GEN8	INTEL_MI_INSTR(0x24, 2)
#define INTEL_MI_LOAD_REGISTER_MEM_GEN8	INTEL_MI_INSTR(0x29, 2)
#define		INTEL_MI_SRM_LRM_GLOBAL_GTT		(1 << 22)
#define INTEL_MI_BATCH_BUFFER_START_GEN8	INTEL_MI_INSTR(0x31, 1)
#define		INTEL_MI_BATCH_PPGTT			(1 << 8)
#define INTEL_GFX_OP_PIPE_CONTROL(len)	((0x3 << 29) | (0x3 << 27) | (0x2 << 24) \
	| ((len) - 2))
#define		INTEL_PIPE_CONTROL_FLUSH_L3			(1 << 27)
#define		INTEL_PIPE_CONTROL_GLOBAL_GTT_IVB	(1 << 24)
#define		INTEL_PIPE_CONTROL_STORE_DATA_INDEX	(1 << 21)
#define		INTEL_PIPE_CONTROL_CS_STALL			(1 << 20)
#define		INTEL_PIPE_CONTROL_TLB_INVALIDATE	(1 << 18)
#define		INTEL_PIPE_CONTROL_QW_WRITE			(1 << 14)
#define		INTEL_PIPE_CONTROL_RENDER_TARGET_CACHE_FLUSH	(1 << 12)
#define		INTEL_PIPE_CONTROL_INSTRUCTION_CACHE_INVALIDATE	(1 << 11)
#define		INTEL_PIPE_CONTROL_TEXTURE_CACHE_INVALIDATE	(1 << 10)
#define		INTEL_PIPE_CONTROL_FLUSH_ENABLE		(1 << 7)
#define		INTEL_PIPE_CONTROL_DC_FLUSH_ENABLE	(1 << 5)
#define		INTEL_PIPE_CONTROL_VF_CACHE_INVALIDATE	(1 << 4)
#define		INTEL_PIPE_CONTROL_CONST_CACHE_INVALIDATE	(1 << 3)
#define		INTEL_PIPE_CONTROL_STATE_CACHE_INVALIDATE	(1 << 2)
#define		INTEL_PIPE_CONTROL_DEPTH_CACHE_FLUSH	(1 << 0)

// gt/intel_gt_types.h
#define INTEL_GT_SCRATCH_FIELD_COHERENTL3_WA	256

// PPGTT entries (gt/intel_gtt.h)
#define INTEL_GEN8_PAGE_PRESENT			(1 << 0)
#define INTEL_GEN8_PAGE_RW				(1 << 1)
#define INTEL_GEN8_PTES_PER_PAGE		512
// I2b: the private PAT index in a PPGTT entry (gt/intel_gtt.h). PDEs of
// real tables use PPAT_CACHED_PDE (index 0), the scratch chain
// PPAT_UNCACHED, data pages PPAT_CACHED (index 4, WB in LLC and eLLC).
#define INTEL_PPAT_CACHED_PDE			0
#define INTEL_PPAT_UNCACHED				((1 << 3) | (1 << 4))
#define INTEL_PPAT_CACHED				(1 << 7)
#define INTEL_GEN8_PTE_ADDRESS_MASK		0x0000fffffffff000ull

// I2b: GPU faults and the CS timestamp clock (gt/intel_gt_regs.h)
#define INTEL_GEN8_FAULT_TLB_DATA0		0x04b10
#define INTEL_GEN8_FAULT_TLB_DATA1		0x04b14
#define INTEL_CTC_MODE					0x0a26c
#define		INTEL_CTC_SOURCE_PARAMETER_MASK	(1 << 0)
#define		INTEL_CTC_SOURCE_DIVIDE_LOGIC	(1 << 0)
#define		INTEL_CTC_SHIFT_PARAMETER_SHIFT	1
#define		INTEL_CTC_SHIFT_PARAMETER_MASK	(0x3 << 1)
#define INTEL_GEN9_TIMESTAMP_OVERRIDE	0x44074
#define		INTEL_GEN9_TS_US_COUNTER_DIVIDER_MASK	0x3ff
#define		INTEL_GEN9_TS_US_COUNTER_DENOMINATOR_SHIFT	12
#define		INTEL_GEN9_TS_US_COUNTER_DENOMINATOR_MASK	(0xf << 12)
#define INTEL_RING_TIMESTAMP(base)		((base) + 0x358)
#define INTEL_RING_TIMESTAMP_UDW(base)	((base) + 0x35c)

// I5: RC6 and power gating off at shutdown (intel_rc6_disable(),
// gt/intel_rc6.c); the trace writes both 0 first at load, too.
#define INTEL_GEN6_RC_CONTROL			0x0a090
#define INTEL_GEN9_PG_ENABLE			0x0a210
#define		INTEL_GEN9_RENDER_PG_ENABLE		(1 << 0)
#define		INTEL_GEN9_MEDIA_PG_ENABLE		(1 << 1)

// I6: RPS, RC6 and the PCODE mailbox (gt/intel_gt_regs.h, i915_reg.h,
// Linux 6.18); the values written are in intel_gpu_power.cpp
#define INTEL_GEN6_RPNSWREQ				0x0a008
#define INTEL_GEN6_RC_VIDEO_FREQ		0x0a00c
#define INTEL_GEN6_RP_INTERRUPT_LIMITS	0x0a014
#define INTEL_GEN6_RPSTAT1				0x0a01c
#define		INTEL_GEN9_CAGF_SHIFT			23
#define		INTEL_GEN9_CAGF_MASK			(0x1ff << 23)
#define INTEL_GEN6_RP_CONTROL			0x0a024
#define		INTEL_GEN6_RP_MEDIA_TURBO		(1 << 11)
#define		INTEL_GEN6_RP_MEDIA_HW_NORMAL_MODE	(2 << 9)
#define		INTEL_GEN6_RP_MEDIA_IS_GFX		(1 << 8)
#define		INTEL_GEN6_RP_ENABLE			(1 << 7)
#define		INTEL_GEN6_RP_UP_BUSY_AVG		(2 << 3)
#define		INTEL_GEN6_RP_DOWN_IDLE_AVG		(2 << 0)
#define INTEL_GEN6_RP_UP_THRESHOLD		0x0a02c
#define INTEL_GEN6_RP_DOWN_THRESHOLD	0x0a030
#define INTEL_GEN6_RP_UP_EI				0x0a068
#define INTEL_GEN6_RP_DOWN_EI			0x0a06c
#define INTEL_GEN6_RP_IDLE_HYSTERSIS	0x0a070
#define		INTEL_GEN6_RC_CTL_RC6_ENABLE	(1 << 18)
#define INTEL_GEN6_RC_STATE				0x0a094
#define		INTEL_RC_SW_TARGET_STATE_SHIFT	16
#define INTEL_GEN6_RC6_WAKE_RATE_LIMIT	0x0a09c
#define INTEL_GEN6_RC_EVALUATION_INTERVAL	0x0a0a8
#define INTEL_GEN6_RC_IDLE_HYSTERSIS	0x0a0ac
#define INTEL_GEN6_RC_SLEEP				0x0a0b0
#define INTEL_GEN6_RC6_THRESHOLD		0x0a0b8
#define INTEL_GEN9_MEDIA_PG_IDLE_HYSTERESIS		0x0a0c4
#define INTEL_GEN9_RENDER_PG_IDLE_HYSTERESIS	0x0a0c8
#define INTEL_GEN6_PMINTRMSK			0x0a168
#define		INTEL_GEN8_PMINTR_DISABLE_REDIRECT_TO_GUC	(1u << 31)
#define INTEL_RING_MAX_IDLE(base)		((base) + 0x54)
// PM interrupts, GT bank 2 (GEN6_PM_RP_*)
#define		INTEL_GEN6_PM_RP_DOWN_THRESHOLD	(1 << 4)
#define		INTEL_GEN6_PM_RP_UP_THRESHOLD	(1 << 5)
// X1 stick 2 (16 Dec 2026): the power context check of
// NEEDS_RC6_CTX_CORRUPTION_WA (gt/intel_rc6.c pctx_corrupted()); 0 means
// the RC6 power context is corrupt. 0x0fc004c3 on the X1 (trace, 133.548380)
#define INTEL_GEN8_RC6_CTX_INFO			0x08504
#define INTEL_GEN6_GT_GFX_RC6			0x138108
#define INTEL_GEN6_PCODE_MAILBOX		0x138124
#define		INTEL_GEN6_PCODE_READY			(1u << 31)
#define		INTEL_GEN6_PCODE_ERROR_MASK		0xff
#define		INTEL_GEN6_PCODE_WRITE_MIN_FREQ_TABLE	0x8
#define		INTEL_HSW_PCODE_DYNAMIC_DUTY_CYCLE_CONTROL	0x1a
#define INTEL_GEN6_PCODE_DATA			0x138128
#define INTEL_GEN6_PCODE_DATA1			0x13812c
#define INTEL_GEN6_RP_STATE_CAP			0x145998


#endif	// INTEL_GPU_REGS_H
