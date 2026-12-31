/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5 GPU interface, version 2.0. The calls are vendor-neutral.
 * AMD data lives only in the vendor block and in the command stream.
 * A new call is added at the end. Until the first release candidate a
 * call changes whenever that is the right fix, together with every caller
 * in this repository (docs/GPU-ARCHITECTURE.md); from then on, a shipped
 * call does not change.
 */

#ifndef R5_GPU_H
#define R5_GPU_H

#include <stdint.h>

/* 2 (15 Dec 2026, docs/design/GPU-SUBMIT-QUEUE.md): CS_SUBMIT queues the
 * job and returns a scheduler number at once. Every sequence a program
 * sees (CS_SUBMIT, FENCE_WAIT, syncobj points, sync files, BO marks, the
 * fence page) is a scheduler number, no longer a ring number. r5_gpu_cs
 * and r5_gpu_fence carry version 2; the kernel refuses version 1 with
 * B_MISMATCHED_VALUES. A library that reads another api_major in GET_INFO does
 * not use the device. */
#define R5_GPU_API_MAJOR 2u
/* 0: the calls of 1.1 (GET_SENSORS, GET_ACTIVITY, GET_CLIENTS). A reader
 * still tries those and treats an error as "not there". */
#define R5_GPU_API_MINOR 0u
/* The struct version of r5_gpu_cs and r5_gpu_fence since API 2. */
#define R5_GPU_SEQUENCE_VERSION 2u

/* Haiku Drivers.h: B_DEVICE_OP_CODES_END is 9999. The numbers below are
 * that value plus 0x5000, then one fixed number per call. Never reuse one. */
#define R5_GPU_OP_BASE 30479u

enum {
	R5_GPU_GET_INFO = R5_GPU_OP_BASE + 0,
	R5_GPU_READ_REG = R5_GPU_OP_BASE + 1,
	R5_GPU_CTX_CREATE = R5_GPU_OP_BASE + 2,
	R5_GPU_CTX_DESTROY = R5_GPU_OP_BASE + 3,
	R5_GPU_BO_CREATE = R5_GPU_OP_BASE + 4,
	R5_GPU_BO_FREE = R5_GPU_OP_BASE + 5,
	R5_GPU_BO_MAP = R5_GPU_OP_BASE + 6,
	R5_GPU_VA_MAP = R5_GPU_OP_BASE + 7,
	R5_GPU_VA_UNMAP = R5_GPU_OP_BASE + 8,
	R5_GPU_CS_SUBMIT = R5_GPU_OP_BASE + 9,
	R5_GPU_FENCE_WAIT = R5_GPU_OP_BASE + 10,
	R5_GPU_SYNCOBJ_CREATE = R5_GPU_OP_BASE + 11,
	R5_GPU_SYNCOBJ_DESTROY = R5_GPU_OP_BASE + 12,
	R5_GPU_SYNCOBJ_WAIT = R5_GPU_OP_BASE + 13,
	R5_GPU_SYNCOBJ_SIGNAL = R5_GPU_OP_BASE + 14,
	R5_GPU_SYNCOBJ_RESET = R5_GPU_OP_BASE + 15,
	R5_GPU_SYNCOBJ_QUERY = R5_GPU_OP_BASE + 16,
	R5_GPU_BO_EXPORT = R5_GPU_OP_BASE + 17,
	R5_GPU_BO_IMPORT = R5_GPU_OP_BASE + 18,
	R5_GPU_SYNCOBJ_WAIT_LIST = R5_GPU_OP_BASE + 19,
	R5_GPU_SYNCOBJ_TRANSFER = R5_GPU_OP_BASE + 20,
	R5_GPU_VA_REPLACE = R5_GPU_OP_BASE + 21,
	R5_GPU_VA_CLEAR = R5_GPU_OP_BASE + 22,
	R5_GPU_SELFTEST = R5_GPU_OP_BASE + 23,
	/* One packet type per step, before any other GPU client. Older
	 * callers never send this opcode. */
	R5_GPU_STAGE_P = R5_GPU_OP_BASE + 24,
	/* gpu_debug only. Switches the named GFX9 settings for the self-test. */
	R5_GPU_DEBUG_SWITCH = R5_GPU_OP_BASE + 25,
	/* R1 remap test. Older callers never send this opcode. */
	R5_GPU_STAGE_R1 = R5_GPU_OP_BASE + 26,
	/* Read-only register and setting print for the self-test. */
	R5_GPU_LOG_REGS = R5_GPU_OP_BASE + 27,
	/* Counts only. Older callers never send this opcode. */
	R5_GPU_GET_COUNTERS = R5_GPU_OP_BASE + 28,
	/* Ring fill. Logging only. Older callers never send this opcode. */
	R5_GPU_RING_FILL = R5_GPU_OP_BASE + 29,
	/* Interrupt counts. Logging only. Older callers never send this opcode. */
	R5_GPU_IH_COUNTS = R5_GPU_OP_BASE + 30,
	/* The framebuffer on screen. Only app_server. Older callers
	 * never send this opcode. */
	R5_GPU_SCANOUT_BO = R5_GPU_OP_BASE + 31,
	/* M11 step 3b: the exporter records its file's last submit on a
	 * shared buffer; the importer reads it. Older callers never send
	 * this opcode. */
	R5_GPU_BO_PRESENT_MARK = R5_GPU_OP_BASE + 32,
	/* Batched syncobj reset/signal/query in one ioctl. Older callers
	 * never send this opcode. */
	R5_GPU_SYNCOBJ_BATCH = R5_GPU_OP_BASE + 33,
	/* The fence page of this file: read-only, so a wait that is already
	 * decided needs no call (r5_gpu_fence_page below). Older callers
	 * never send this opcode; an older kernel returns B_UNSUPPORTED. */
	R5_GPU_FENCE_PAGE = R5_GPU_OP_BASE + 34,
	/* GPU sensors (docs/design/GPU-SENSORS.md, 13 Dec 2026): temperatures,
	 * clocks and load, as r5_gpu_sensors below. Answered on the render node
	 * and on the read-only sensor node /dev/sensors/gpu/<driver>/<n>.
	 * Older callers never send these opcodes; an older kernel returns an
	 * error, which a reader treats as "no sensors". */
	R5_GPU_GET_SENSORS = R5_GPU_OP_BASE + 35,
	/* Activity of the whole GPU: busy time per engine, memory in use
	 * (r5_gpu_activity below). */
	R5_GPU_GET_ACTIVITY = R5_GPU_OP_BASE + 36,
	/* One team that has the render node open, by cookie, like
	 * get_next_team_info() (r5_gpu_client below). */
	R5_GPU_GET_CLIENTS = R5_GPU_OP_BASE + 37,
	/* Sync files (step I3d): the sequence a syncobj point waits for,
	 * or a syncobj point that follows a sequence. Older callers
	 * never send this opcode; an older kernel returns B_UNSUPPORTED. */
	R5_GPU_SYNCOBJ_FENCE = R5_GPU_OP_BASE + 38,
	/* Which job of any file still uses a shared buffer (#5586,
	 * r5_gpu_bo_fence below). */
	R5_GPU_BO_FENCE = R5_GPU_OP_BASE + 39
};

#define R5_GPU_CAP_RENDER 1u
/* Set after the watchdog cancels the device. Older callers ignore it. */
#define R5_GPU_CAP_LOST 2u
/* This file's job caused the loss. Other files keep CAP_LOST only. */
#define R5_GPU_CAP_GUILTY 4u
/* M10: the four checks at boot passed ("radeon_hd: gpu available") and
 * the GPU was not turned off since. Programs use the GPU by default only
 * when this bit is set (Zink for OpenGL, RADV presenting). Older callers
 * ignore it. A caller may read only the first 32 bytes of GET_INFO. */
#define R5_GPU_CAP_AVAILABLE 8u
/* M13: the device is release-supported for R5 (the r5Level of its table
 * row) and "gpu false" is not set. Set only together with
 * R5_GPU_CAP_AVAILABLE. app_server turns on its tested GPU paths by
 * default only when both bits are set. Older callers ignore it. */
#define R5_GPU_CAP_RELEASE 16u

static inline int
r5_gpu_query_guilty(uint32_t caps)
{
	return (caps & R5_GPU_CAP_LOST) != 0 && (caps & R5_GPU_CAP_GUILTY) != 0;
}

/* Stage P. status is R5_GPU_P_OK, TIMEOUT, PRIV, SKIP or ROOM.
 * first_fail is the 1-based step, or 0 when every step landed.
 * name is the step. ROOM means the packet was not written. */
/* Grown with the extra stage P steps. An older caller fails the
 * size check. The opcode number is unchanged. */
#define R5_GPU_P_STEPS 33u
#define R5_GPU_P_OK 0u
#define R5_GPU_P_TIMEOUT 1u
#define R5_GPU_P_PRIV 2u
#define R5_GPU_P_SKIP 3u
#define R5_GPU_P_ROOM 4u

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	count;
	uint32_t	first_fail;
	uint32_t	status[R5_GPU_P_STEPS];
	char		name[R5_GPU_P_STEPS][24];
} r5_gpu_stage_p;

#define R5_GPU_DOMAIN_VRAM 1u
#define R5_GPU_DOMAIN_GTT 2u
/* AMDGPU_GEM_DOMAIN_OA. No memory: counters inside an AMD card (GFX 11), one for
 * each page of the size that is asked for. A driver without them refuses it. */
#define R5_GPU_DOMAIN_OA 4u

/* AMDGPU_GEM_CREATE_NO_CPU_ACCESS, bit 1. No program looks into this VRAM,
 * so it may be where the processor cannot see it. BO_MAP of it may fail. The
 * kernel clears the flag when it puts all VRAM where the processor sees it. */
#define R5_GPU_BO_NO_CPU 2u

/* AMDGPU_GEM_CREATE_CPU_GTT_USWC, bit 2. On a release-supported GPU the
 * kernel makes that GTT area write-combined unless gfx9_wc_gtt is false.
 * Every other GPU stays cached unless the setting is true. The GPU page
 * stays snooped. If the direct map cannot be changed, the flag is cleared
 * and the page stays cached. */
#define R5_GPU_BO_WC 4u
/* AMDGPU_GEM_CREATE_VRAM_CLEARED, bit 3. User VRAM is cleared on every
 * allocation, including a span a previous owner freed. */
#define R5_GPU_BO_VRAM_CLEARED 8u
/* AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED: the program is going to look into it.
 * Only a card where the computer sees a part of its memory (visible_vram_bytes)
 * does something with it; without it such a buffer moves at the first look. */
#define R5_GPU_BO_CPU_ACCESS 16u

#define R5_GPU_VA_READ 1u
#define R5_GPU_VA_WRITE 2u
#define R5_GPU_VA_EXEC 4u
/* Linux AMDGPU_VM_PAGE_PRT. Handle 0 is valid only with this flag. */
#define R5_GPU_VA_PRT 8u
/* memory_type says how the card keeps this memory in its caches, as a number
 * of the card's own table (Intel's PAT index). Only a driver whose vendor
 * block says memory_types takes it. Without the flag the driver chooses. */
#define R5_GPU_VA_MEMORY_TYPE 16u
/* AMDGPU_VM_MTYPE_UC: the card does not keep it in its own cache. A driver that
 * does not do that gives the memory all the same. */
#define R5_GPU_VA_UNCACHED 32u

/* v6.18 amdgpu_vm.h:175
 *   #define AMDGPU_VA_RESERVED_TRAP_SIZE (2ULL << 12)
 * amdgpu_kms.c:968 is high_va_max = AMDGPU_GMC_HOLE_END | vm_size,
 * and vm_size subtracts AMDGPU_VA_RESERVED_TOP (trap 8 KiB + seq64
 * 2 MiB + CSA 2 MiB = 0x402000). That is 0xffffffffffbfe000.
 * v6.12.60 has the same trap define. Mainline
 * 31b8de5e55666f26ea7ece5f412b83eab3f56dbb changes it to
 * (1ULL << 16); stable 4487571ef17a30d274600b3bd6965f497a881299
 * is that change in v6.18.60. This value stays the v6.18 one,
 * which GET_INFO reported on stick 28. */
#define R5_GPU_VA_OFFSET 0x10000ull
#define R5_GPU_VA_MAX 0x800000000000ull
#define R5_GPU_HIGH_VA_OFFSET 0xffff800000000000ull
#define R5_GPU_HIGH_VA_MAX 0xffffffffffbfe000ull

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	api_major;
	uint32_t	api_minor;
	uint32_t	vendor;
	uint32_t	device;
	uint32_t	revision;
	uint32_t	capabilities;
	uint64_t	vram_bytes;
	uint64_t	gtt_bytes;
	uint64_t	va_offset;
	uint64_t	va_max;
	uint64_t	high_va_offset;
	uint64_t	high_va_max;
	uint64_t	timestamp_hz;
	uint32_t	vendor_block_size;
	uint32_t	vendor_block_version;
	uint32_t	bus;
	uint32_t	dev;
	uint32_t	func;
	uint32_t	subsystem_vendor;
	uint32_t	subsystem_device;
	/* Live buffer bytes. */
	uint64_t	vram_usage;
	uint64_t	visible_vram_usage;
	uint64_t	gtt_usage;
	/* The part of vram_bytes that the computer sees, for a card that shows its
	 * memory through a small window; 0: all of it. */
	uint64_t	visible_vram_bytes;
} r5_gpu_info;
/* GET_INFO writes r5_gpu_info, then the vendor block of vendor_block_size
 * bytes, then r5_gpu_engine_table (below, "Rings and video formats"), as far
 * as the caller's buffer goes. */

/* AMDGPU_FAMILY_RV from libdrm amdgpu_drm.h. The vendor block below is that
 * header's drm_amdgpu_info_device, plus the firmware and HW_IP queries. */
#define R5_AMDGPU_FAMILY_RV 142u
#define R5_AMDGPU_IDS_FLAGS_FUSION 1u

#define R5_AMDGPU_HW_IP_GFX 0u
#define R5_AMDGPU_HW_IP_COMPUTE 1u
#define R5_AMDGPU_HW_IP_COUNT 10u
#define R5_AMDGPU_FW_COUNT 32u

/* Layout matches struct drm_amdgpu_info_device in libdrm 2.4.124, up to
 * csa_alignment. libdrm 2.4.134 adds userq_ip_mask after it, which the
 * library leaves 0 (no user queues). */
typedef struct {
	uint32_t	device_id;
	uint32_t	chip_rev;
	uint32_t	external_rev;
	uint32_t	pci_rev;
	uint32_t	family;
	uint32_t	num_shader_engines;
	uint32_t	num_shader_arrays_per_engine;
	uint32_t	gpu_counter_freq;
	uint64_t	max_engine_clock;
	uint64_t	max_memory_clock;
	uint32_t	cu_active_number;
	uint32_t	cu_ao_mask;
	uint32_t	cu_bitmap[4][4];
	uint32_t	enabled_rb_pipes_mask;
	uint32_t	num_rb_pipes;
	uint32_t	num_hw_gfx_contexts;
	uint32_t	pcie_gen;
	uint64_t	ids_flags;
	uint64_t	virtual_address_offset;
	uint64_t	virtual_address_max;
	uint32_t	virtual_address_alignment;
	uint32_t	pte_fragment_size;
	uint32_t	gart_page_size;
	uint32_t	ce_ram_size;
	uint32_t	vram_type;
	uint32_t	vram_bit_width;
	uint32_t	vce_harvest_config;
	uint32_t	gc_double_offchip_lds_buf;
	uint64_t	prim_buf_gpu_addr;
	uint64_t	pos_buf_gpu_addr;
	uint64_t	cntl_sb_buf_gpu_addr;
	uint64_t	param_buf_gpu_addr;
	uint32_t	prim_buf_size;
	uint32_t	pos_buf_size;
	uint32_t	cntl_sb_buf_size;
	uint32_t	param_buf_size;
	uint32_t	wave_front_size;
	uint32_t	num_shader_visible_vgprs;
	uint32_t	num_cu_per_sh;
	uint32_t	num_tcc_blocks;
	uint32_t	gs_vgt_table_depth;
	uint32_t	gs_prim_buffer_depth;
	uint32_t	max_gs_waves_per_vgt;
	uint32_t	pcie_num_lanes;
	uint32_t	cu_ao_bitmap[4][4];
	uint64_t	high_va_offset;
	uint64_t	high_va_max;
	uint32_t	pa_sc_tile_steering_override;
	uint64_t	tcc_disabled_mask;
	uint64_t	min_engine_clock;
	uint64_t	min_memory_clock;
	uint32_t	tcp_cache_size;
	uint32_t	num_sqc_per_wgp;
	uint32_t	sqc_data_cache_size;
	uint32_t	sqc_inst_cache_size;
	uint32_t	gl1c_cache_size;
	uint32_t	gl2c_cache_size;
	uint64_t	mall_size;
	uint32_t	enabled_rb_pipes_mask_hi;
	uint32_t	shadow_size;
	uint32_t	shadow_alignment;
	uint32_t	csa_size;
	uint32_t	csa_alignment;
} r5_amdgpu_info_device;

typedef struct {
	uint32_t	ver;
	uint32_t	feature;
} r5_amdgpu_info_firmware;

typedef struct {
	uint32_t	hw_ip_version_major;
	uint32_t	hw_ip_version_minor;
	uint64_t	capabilities_flags;
	uint32_t	ib_start_alignment;
	uint32_t	ib_size_alignment;
	uint32_t	available_rings;
	uint32_t	ip_discovery_version;
} r5_amdgpu_info_hw_ip;

typedef struct {
	uint32_t			size;
	uint32_t			version;
	r5_amdgpu_info_device		device;
	r5_amdgpu_info_firmware		firmware[R5_AMDGPU_FW_COUNT];
	r5_amdgpu_info_hw_ip		hw_ip[R5_AMDGPU_HW_IP_COUNT];
} r5_gpu_amd_info;

/* external_rev uses the NBIO strap rev, the same source as
 * nbio_v7_0_get_rev_id. Renoir adds 0x91. Barcelo, Cezanne and
 * Green Sardine add 0xa1. The PCI revision is not an input. */
static inline uint32_t
r5_amd_external_rev(uint32_t device, uint32_t strapRev)
{
	if (device == 0x15e7u || device == 0x1638u)
		return strapRev + 0xa1u;
	if (device == 0x1636u || device == 0x164cu)
		return strapRev + 0x91u;
	return strapRev;
}

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	offset;
	uint32_t	value;
	/* drm_amdgpu_info's read_mmr_reg.instance: which of the engines of the card.
	 * Only the driver with AMD's own core looks at it. */
	uint32_t	instance;
	uint32_t	_pad;
} r5_gpu_read_reg;

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	context;
} r5_gpu_ctx;

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	domain;
	uint32_t	flags;
	uint64_t	bytes;
	uint32_t	handle;
	int32_t		area;
} r5_gpu_bo;

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	context;
	uint32_t	handle;
	uint64_t	gpu_va;
	uint64_t	bo_offset;
	uint64_t	map_bytes;
	uint32_t	flags;
	uint32_t	memory_type;	/* with R5_GPU_VA_MEMORY_TYPE */
} r5_gpu_va;
/* VA_UNMAP with gpu_va, bo_offset and map_bytes 0 takes the buffer away from
 * every address it has. */

typedef struct {
	uint64_t	gpu_va;
	uint32_t	dwords;
	uint32_t	flags;
} r5_gpu_ib;

/* A binary syncobj follows the latest submit. Signalled means submitted
 * is greater than 0 and point has caught up. submitted 0 means it was
 * reset or never submitted. A job stores its own sequence, and submitted
 * rises at submit time. point rises at retire. R5_GPU_CS_SYNC_BINARY
 * marks that wait or signal.
 *
 * API 2: version is R5_GPU_SEQUENCE_VERSION. sequence (out) is the job's
 * scheduler number, handed out in order for the whole device. The job may
 * still wait in its file's queue for its waits or for ring room; a job
 * that fails there is done, its signal points are set, and its file is
 * lost (CS_SUBMIT and FENCE_WAIT then return ECANCELED). */
#define R5_GPU_CS_SYNC_BINARY 1u

typedef struct {
	uint32_t	handle;
	uint32_t	flags;
	uint64_t	point;
} r5_gpu_cs_sync;

/* ring: 0, or another usable ring of r5_gpu_engine_table. Every indirect
 * buffer of the job goes to that ring. Jobs on two rings run next to each
 * other, also those of one file; only sync objects give an order. */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	context;
	uint32_t	ring;
	uint32_t	ib_count;
	uint32_t	wait_count;
	uint32_t	signal_count;
	uint32_t	flags;
	uint64_t	ibs;
	uint64_t	waits;
	uint64_t	signals;
	uint64_t	sequence;
} r5_gpu_cs;

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint64_t	sequence;	/* a scheduler number; done when that job
					 * retired or ended */
	uint64_t	timeout_us;
} r5_gpu_fence;

#define R5_GPU_SYNCOBJ_SIGNALED 1u
#define R5_GPU_SYNCOBJ_BINARY 2u

/* One wait covers the whole list. ALL waits for every handle. Without it
 * the first finished handle is enough and first_signaled is its index.
 * AVAILABLE waits for the submitted point, not the finished point.
 * BINARY waits until the point is greater than 0. FOR_SUBMIT blocks
 * until the point has been submitted. Without it an unsubmitted point
 * returns B_BAD_VALUE, which is EINVAL, as Linux drm_syncobj_array_wait
 * does. A timeout is only for a point that was submitted. */
#define R5_GPU_WAIT_ALL 1u
#define R5_GPU_WAIT_AVAILABLE 2u
#define R5_GPU_WAIT_BINARY 4u
#define R5_GPU_WAIT_FOR_SUBMIT 8u

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	count;
	uint32_t	flags;
	uint64_t	handles;
	uint64_t	points;
	uint64_t	timeout_us;
	uint32_t	first_signaled;
	uint32_t	_pad;
} r5_gpu_syncobj_wait;

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	handle;
	uint32_t	flags;
	uint64_t	point;
	uint64_t	timeout_us;
} r5_gpu_syncobj;

/* dst follows src. src_point 0 is the binary fence: reached when that
 * syncobj is signalled. dst_point 0 attaches dst as binary, with the
 * job sequence. flags must be 0. */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	src_handle;
	uint32_t	dst_handle;
	uint64_t	src_point;
	uint64_t	dst_point;
	uint32_t	flags;
	uint32_t	_pad;
} r5_gpu_syncobj_transfer;

/* which is a bit per setting. on is 0 or 1 for every bit that is set.
 * Bit 7 (gfx9_vmid_per_file) stays refused here. The boot setting of
 * that name builds a root per open file. It defaults off.
 * Bit 8 (gfx9_ce_meta) is a boot setting: the CSA is mapped only then. */
#define R5_GPU_SWITCH_INV_RANGE 1u
#define R5_GPU_SWITCH_HUB_LINUX 2u
#define R5_GPU_SWITCH_VMIDS 4u
#define R5_GPU_SWITCH_FLUSH_FENCE 8u
#define R5_GPU_SWITCH_COND_EXEC 16u
#define R5_GPU_SWITCH_GDS 32u
#define R5_GPU_SWITCH_DEFERRED 64u
#define R5_GPU_SWITCH_VMID_PER_FILE 128u
#define R5_GPU_SWITCH_CE_META 256u

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	which;
	uint32_t	on;
} r5_gpu_debug_switch;

/* which is R5_GPU_R1_AB (the writes and the fence) or R5_GPU_R1_C
 * (the indirect-buffer fetch). R1c can stop the command processor, so
 * the self-test runs it after the teapots. */
#define R5_GPU_R1_AB 1u
#define R5_GPU_R1_C 2u

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	which;
	uint32_t	_pad;
	/* This round's pages. y is the next page. A later round uses
	 * another pair, so a leftover translation cannot write a page
	 * this round has freed. */
	uint64_t	x;
	uint64_t	y;
	/* Filled by the kernel from the R1a readback. old_word is the
	 * page that was mapped first. new_word is the page mapped after. */
	uint32_t	old_word;
	uint32_t	new_word;
} r5_gpu_stage_r1;


/* R1a passes when the first page still holds the first write and the
 * page mapped afterwards holds the second write. */
static inline int
r5_gpu_r1_ab_pass(uint32_t old_word, uint32_t new_word)
{
	return old_word == 0x11111111u && new_word == 0x22222222u;
}

/* The kernel fills line and dprints it. The caller writes the file. */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	length;
	char		line[480];
} r5_gpu_log_regs;

/* The render node is published only when these three steps are on.
 * Without them the node does not exist, so RADV stays quiet. */
static inline int
r5_gpu_node_on(int kernel, int irq, int gart)
{
	return kernel && irq && gart;
}

/* MC_VM_FB_OFFSET is in 16 MiB units. On an APU that value, shifted,
 * is the system physical address of the carveout. Linux gmc_v9_0_mc_init
 * uses it as aper_base. The low 24 bits of the register are the field. */
static inline uint64_t
r5_gpu_carveout_base(uint32_t fbOffset)
{
	return (uint64_t)(fbOffset & 0x00ffffffu) << 24;
}

/* Live objects. The *_space fields are this open file. The others are
 * the whole device. trees and tree_pages are the per-file page tables. */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	bo_count;
	uint32_t	bo_count_space;
	uint32_t	pt_pages;
	uint32_t	pt_pages_space;
	uint32_t	vmids;
	uint32_t	vmids_space;
	uint32_t	trees;
	uint32_t	trees_space;
	uint32_t	tree_pages;
	uint32_t	tree_pages_space;
} r5_gpu_counters;

/* How full the 1024-dword ring has been. waits is how often a submit
 * found no room and waited. max_fill is the highest used dword count.
 * dwords is the ring length. This call does not change the ring. */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	waits;
	uint32_t	max_fill;
	uint32_t	dwords;
} r5_gpu_ring_fill;

/* One line at the end of the graphics self-test. msi is interrupts
 * delivered, early is visits that saw an empty ring, eop is end-of-pipe
 * entries, wake is retire wakes. This call does not change the ring. */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	msi;
	uint32_t	early;
	uint32_t	eop;
	uint32_t	wake;
} r5_gpu_ih_counts;

/* R5_GPU_SCANOUT_BO: a buffer the display can show, mapped read and write
 * into the caller's context 1. The kernel allows the call only when the
 * calling team's executable, from the team info, is app_server. Anyone
 * else gets B_NOT_ALLOWED. One struct for the picture on screen and a new
 * buffer (15 Dec 2026, page flip and one scanout buffer per screen); size
 * is sizeof(r5_gpu_scanout). which picks the buffer:
 *
 * R5_GPU_SCANOUT_MAIN: the picture on screen, the frame buffer the driver
 * already shows, borrowed. width, height, bytes_per_row and format are
 * out.
 * R5_GPU_SCANOUT_NEW: a new buffer in VRAM, cleared, owned by the calling
 * file like a BO_CREATE buffer (BO_FREE gives it back) and counted in the
 * file's VRAM, or in its shared memory on a GPU without VRAM. width, height,
 * bytes_per_row and format are in; bytes_per_row is at least width * 4 and a
 * multiple of
 * R5_GPU_SCANOUT_PITCH_ALIGN, and the buffer is at most
 * R5_GPU_SCANOUT_MAX_BYTES. R5's own driver refuses it without VRAM. format is
 * B_RGB32 (0 means the same), or R5_GPU_SCANOUT_RGB10 for a screen in HDR, which
 * only a maker's own driver knows.
 *
 * Out for both: handle, gpu_va, bytes, and display_offset, the offset in
 * the VRAM window that the graphics driver's display engine reads (the
 * accelerant adds its frame buffer base). With a maker's own driver
 * (amd_gpu) it is a number that only its accelerant knows. The kernel only hands
 * out the
 * buffer; showing it (a page flip at the next vertical blank) is the
 * accelerant's. A buffer that is on screen must be replaced on screen
 * before BO_FREE. flags is 0. */
#define R5_GPU_SCANOUT_MAIN 0u
#define R5_GPU_SCANOUT_NEW 1u
#define R5_GPU_SCANOUT_PITCH_ALIGN 256u	/* 64 pixels of linear rows */
#define R5_GPU_SCANOUT_MAX_BYTES (64u * 1024u * 1024u)
/* 32 bits for a pixel: 10 for red, the lowest, 10 for green, 10 for blue, 2 unused.
 * Not B_RGB30, which has blue there. */
#define R5_GPU_SCANOUT_RGB10 0x52350001u
typedef struct {
	uint32_t	size;
	uint32_t	which;		/* in: R5_GPU_SCANOUT_MAIN or _NEW */
	uint32_t	handle;		/* out */
	uint32_t	width;		/* in (NEW) or out (MAIN) */
	uint32_t	height;
	uint32_t	bytes_per_row;
	uint32_t	format;		/* B_RGB32 or R5_GPU_SCANOUT_RGB10 */
	uint32_t	flags;		/* in: 0 */
	uint64_t	gpu_va;		/* out */
	uint64_t	bytes;		/* out */
	uint64_t	display_offset;	/* out */
} r5_gpu_scanout;

/* M11 step 3b: sharing a buffer with app_server (docs/APP-SERVER-
 * COMPOSITOR.md, "Zero-copy design"). The token is an export number,
 * unique and never reused, in an opaque field: callers only copy it.
 * The kernel pins the exporting team at export. An import succeeds only
 * for app_server, for the team app_server names (ClientTeam() of the
 * connection), once, and within 5 s. Version 1 knows one target. */
#define R5_GPU_SHARE_TOKEN_BYTES 16u	/* opaque, 128 bits */
#define R5_GPU_SHARE_COMPOSITOR 1u	/* the only target in version 1 */
#define R5_GPU_SHARE_TEAM 2u		/* one named team; refused in version 1 */

/* R5_GPU_BO_EXPORT (+ 17) */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	handle;		/* in: a buffer of the calling file */
	uint32_t	target;		/* in: R5_GPU_SHARE_COMPOSITOR */
	int32_t		target_team;	/* in: for R5_GPU_SHARE_TEAM; 0 now */
	uint32_t	flags;		/* in: 0 */
	uint64_t	bytes;		/* out: the real size */
	uint8_t		token[R5_GPU_SHARE_TOKEN_BYTES];	/* out */
} r5_gpu_bo_export;

/* R5_GPU_BO_IMPORT (+ 18) */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint8_t		token[R5_GPU_SHARE_TOKEN_BYTES];	/* in */
	int32_t		client_team;	/* in: ServerApp::ClientTeam() */
	uint32_t	flags;		/* in: 0 */
	uint32_t	handle;		/* out: a new handle in the calling file */
	uint32_t	domain;		/* out: R5_GPU_DOMAIN_* */
	uint32_t	bo_flags;	/* out: the flags of BO_CREATE */
	uint32_t	_pad;
	uint64_t	bytes;		/* out: the real size */
} r5_gpu_bo_import;

/* R5_GPU_BO_PRESENT_MARK (+ 32) */
#define R5_GPU_MARK_SET 1u	/* exporter: record the last submit on ring 0 */
#define R5_GPU_MARK_GET 2u	/* importer: read what was recorded */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	handle;		/* in: the caller's own handle */
	uint32_t	op;		/* in: SET or GET */
	/* out: the scheduler number recorded, 0 for none. Only ring 0
	 * counts, the graphics ring: a job on another ring is work for a
	 * later picture, or ring 0's job waited for it. */
	uint64_t	sequence;
} r5_gpu_bo_mark;


/* R5_GPU_SYNCOBJ_BATCH (+ 33) */
#define R5_GPU_SYNCOBJ_OP_RESET 1u
#define R5_GPU_SYNCOBJ_OP_SIGNAL 2u
#define R5_GPU_SYNCOBJ_OP_QUERY 3u
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	op;
	uint32_t	flags;
	uint32_t	count;
	uint32_t	_pad;
	uint64_t	handles;
	uint64_t	points;
} r5_gpu_syncobj_batch;


/* R5_GPU_FENCE_PAGE (+ 34): the fence page (docs/GPU-ARCHITECTURE.md,
 * "Fence page").
 *
 * One area per team, mapped read-only in that team (B_KERNEL_AREA: the
 * program can neither write, unprotect nor delete it). It holds a block
 * of R5_GPU_FENCE_BLOCK_BYTES for each open file of that team and nothing
 * else: no other team's file, no kernel address, no global ring number.
 * A fork child shares the parent's whole area through its copy of the
 * mapping, also the blocks of files the parent opens after the fork; the
 * child already holds a copy of the parent's memory, so that is no other
 * team's data. FENCE_PAGE from the child is B_NOT_ALLOWED for a file the
 * parent mapped.
 * The kernel writes a block under the GPU lock, each time it releases
 * that lock after the file's syncobjs or jobs changed, so the block is
 * the state every call of that moment would see. A reader takes seq
 * before and after; an odd or changed seq means "read again".
 *
 * The block is only a shortcut. A reader asks the kernel when GONE or
 * CLOSED is set, when generation is not the one R5_GPU_FENCE_PAGE gave,
 * when a handle is not LIVE, or when the answer depends on a job that is
 * still in the ring (r5_gpu_fence_wait_one says UNKNOWN). A closed file's
 * block is not unmapped while the team lives; its next owner has a new
 * generation. The area goes when the team ends. */
#define R5_GPU_FENCE_MAGIC 0x45434e46u	/* "FNCE" */
#define R5_GPU_FENCE_VERSION 1u
#define R5_GPU_FENCE_BLOCK_BYTES 4096u
#define R5_GPU_FENCE_SLOTS 128u		/* the kernel's syncobjs per file */

/* Block flags. GONE: the device or this file's context is lost, a reset
 * runs or the GPU is off; every answer comes from the kernel. CLOSED: the
 * file was closed; this block has no owner. */
#define R5_GPU_FENCE_GONE 1u
#define R5_GPU_FENCE_CLOSED 2u

/* Slot flags. LIVE: the handle exists. PENDING: a job that the kernel
 * has not retired yet lists this syncobj. */
#define R5_GPU_FENCE_SLOT_LIVE 1u
#define R5_GPU_FENCE_SLOT_PENDING 2u

typedef struct {
	uint64_t	point;		/* the syncobj's point: rises at retire */
	uint64_t	submitted;	/* the highest point submitted */
	uint32_t	flags;		/* R5_GPU_FENCE_SLOT_* */
	uint32_t	_pad;
} r5_gpu_fence_slot;

typedef struct {
	uint32_t	magic;		/* R5_GPU_FENCE_MAGIC */
	uint32_t	version;	/* R5_GPU_FENCE_VERSION */
	uint32_t	seq;		/* odd while the kernel writes */
	uint32_t	flags;		/* R5_GPU_FENCE_GONE, R5_GPU_FENCE_CLOSED */
	uint32_t	generation;	/* new for each file that gets the block */
	uint32_t	slot_count;	/* R5_GPU_FENCE_SLOTS; handle n is slot n - 1 */
	/* The highest scheduler number of this file's own jobs that the
	 * kernel has retired. Every job of this file up to it is done, on
	 * every ring: when a later job on another ring is done first, this
	 * stops before the oldest job that still runs. */
	uint64_t	retired;
	uint8_t		_reserved[32];
	r5_gpu_fence_slot	slot[R5_GPU_FENCE_SLOTS];
} r5_gpu_fence_page;

typedef struct {
	uint32_t	size;
	uint32_t	version;
	int32_t		area;		/* out: the team's area, read-only */
	uint32_t	offset;		/* out: this file's block in that area */
	uint32_t	generation;	/* out: the block's generation now */
	uint32_t	_pad;
} r5_gpu_fence_page_map;

/* The answer for one syncobj from a block, the same rule as the kernel's
 * SYNCOBJ_WAIT_LIST (gpu_list_ready, gpu_list_submitted). UNKNOWN means
 * "ask the kernel": an error case, or a binary syncobj that a job still
 * in the ring lists (the kernel looks at the ring's fence for that). */
#define R5_GPU_FENCE_UNKNOWN (-1)
#define R5_GPU_FENCE_NOT_READY 0
#define R5_GPU_FENCE_READY 1

/* The kernel refuses the list before it looks at any result: a handle
 * that does not exist, or (without FOR_SUBMIT) a point never submitted.
 * Those are EINVAL, so the block leaves them to the kernel. */
static inline int
r5_gpu_fence_wait_checked(const r5_gpu_fence_slot* slot, uint64_t target,
	uint32_t waitFlags)
{
	int submitted;
	if ((slot->flags & R5_GPU_FENCE_SLOT_LIVE) == 0)
		return 0;
	if ((waitFlags & R5_GPU_WAIT_FOR_SUBMIT) != 0)
		return 1;
	if ((waitFlags & R5_GPU_WAIT_BINARY) != 0 || target == 0)
		submitted = slot->submitted > 0;
	else
		submitted = slot->submitted >= target;
	return submitted;
}

/* One handle that passed the check above. */
static inline int
r5_gpu_fence_wait_one(const r5_gpu_fence_slot* slot, uint64_t target,
	uint32_t waitFlags)
{
	int binary = (waitFlags & R5_GPU_WAIT_BINARY) != 0 || target == 0;
	if ((waitFlags & R5_GPU_WAIT_AVAILABLE) != 0) {
		/* The submitted point, never blocked by a job. */
		if (binary)
			return slot->submitted > 0 ? R5_GPU_FENCE_READY
				: R5_GPU_FENCE_NOT_READY;
		return slot->submitted >= target ? R5_GPU_FENCE_READY
			: R5_GPU_FENCE_NOT_READY;
	}
	if (binary) {
		if (slot->submitted == 0 || slot->point < slot->submitted)
			return R5_GPU_FENCE_NOT_READY;
		/* point caught up, but a job that is still in the ring lists
		 * this syncobj: the kernel decides with the ring's fence. */
		if ((slot->flags & R5_GPU_FENCE_SLOT_PENDING) != 0)
			return R5_GPU_FENCE_UNKNOWN;
		return R5_GPU_FENCE_READY;
	}
	/* A timeline point at or past the target is never blocked. */
	return slot->point >= target ? R5_GPU_FENCE_READY
		: R5_GPU_FENCE_NOT_READY;
}

/* The whole list, the same order as the kernel. READY sets *first: 0 for
 * ALL, the first ready index otherwise. NOT_READY means the kernel would
 * wait, or time out at timeout 0. UNKNOWN: ask the kernel. */
static inline int
r5_gpu_fence_wait_list(const r5_gpu_fence_slot* slots, const uint64_t* points,
	uint32_t count, uint32_t waitFlags, uint32_t* first)
{
	uint32_t i;
	int unknown = 0;
	if (count == 0 || count > R5_GPU_FENCE_SLOTS)
		return R5_GPU_FENCE_UNKNOWN;
	for (i = 0; i < count; i++) {
		if (!r5_gpu_fence_wait_checked(&slots[i], points != 0 ? points[i] : 0,
				waitFlags))
			return R5_GPU_FENCE_UNKNOWN;
	}
	for (i = 0; i < count; i++) {
		int one = r5_gpu_fence_wait_one(&slots[i],
			points != 0 ? points[i] : 0, waitFlags);
		if ((waitFlags & R5_GPU_WAIT_ALL) == 0) {
			/* The first ready handle ends the kernel's scan. An earlier
			 * undecided one may be the first. */
			if (one == R5_GPU_FENCE_UNKNOWN)
				return R5_GPU_FENCE_UNKNOWN;
			if (one == R5_GPU_FENCE_READY) {
				*first = i;
				return R5_GPU_FENCE_READY;
			}
		} else {
			/* One handle that is not ready is enough to wait. */
			if (one == R5_GPU_FENCE_NOT_READY)
				return R5_GPU_FENCE_NOT_READY;
			if (one == R5_GPU_FENCE_UNKNOWN)
				unknown = 1;
		}
	}
	if ((waitFlags & R5_GPU_WAIT_ALL) == 0)
		return R5_GPU_FENCE_NOT_READY;
	if (unknown)
		return R5_GPU_FENCE_UNKNOWN;
	*first = 0;
	return R5_GPU_FENCE_READY;
}


static inline int
r5_gpu_counters_match(const r5_gpu_counters* before,
	const r5_gpu_counters* after)
{
	if (before == 0 || after == 0)
		return 0;
	return before->bo_count == after->bo_count
		&& before->bo_count_space == after->bo_count_space
		&& before->pt_pages == after->pt_pages
		&& before->pt_pages_space == after->pt_pages_space
		&& before->vmids == after->vmids
		&& before->vmids_space == after->vmids_space
		&& before->trees == after->trees
		&& before->trees_space == after->trees_space
		&& before->tree_pages == after->tree_pages
		&& before->tree_pages_space == after->tree_pages_space;
}


/* Intel (docs/design/INTEL-GPU-PLAN.md, step I3a). Added 11 Dec 2026, at
 * the end, nothing above changes.
 *
 * GET_INFO's vendor block when r5_gpu_info.vendor is R5_GPU_VENDOR_INTEL:
 * r5_gpu_intel_info, vendor_block_version R5_GPU_INTEL_INFO_VERSION. The
 * kernel fills it from the hardware (the fuse registers, as i915 reads them)
 * and its device table; the R5 DRM library builds i915's GETPARAM and QUERY
 * answers from it. The CS timestamp frequency is r5_gpu_info.timestamp_hz,
 * the system memory r5_gpu_info.gtt_bytes and gtt_usage; they are not
 * repeated here.
 *
 * The engines are those the kernel submits to. An engine's ring is the
 * CS_SUBMIT ring field for it. The render engine is ring 0. R5's own driver
 * has only that one. Intel's driver as a core also gives the video engines,
 * from ring 1 on, for a card that has video on in r5_gpu_maker.h, or
 * when the settings say "gpu_maker_video true". */
#define R5_GPU_VENDOR_INTEL 0x8086u
#define R5_GPU_INTEL_INFO_VERSION 1u

#define R5_GPU_INTEL_MAX_SLICES 8u
#define R5_GPU_INTEL_MAX_SUBSLICES 8u	/* per slice */
#define R5_GPU_INTEL_MAX_ENGINES 8u

/* i915's engine classes (enum drm_i915_gem_engine_class). */
#define R5_GPU_INTEL_ENGINE_RENDER 0u
#define R5_GPU_INTEL_ENGINE_COPY 1u
#define R5_GPU_INTEL_ENGINE_VIDEO 2u
#define R5_GPU_INTEL_ENGINE_VIDEO_ENHANCE 3u
#define R5_GPU_INTEL_ENGINE_COMPUTE 4u

/* The render engine's ring in CS_SUBMIT. */
#define R5_GPU_INTEL_RING_RENDER 0u

/* platform: the kernel's device table row. 0 is a device the table does
 * not name. */
#define R5_GPU_INTEL_PLATFORM_COMETLAKE 1u
#define R5_GPU_INTEL_PLATFORM_BROADWELL 2u
#define R5_GPU_INTEL_PLATFORM_SKYLAKE 3u
#define R5_GPU_INTEL_PLATFORM_BROXTON 4u
#define R5_GPU_INTEL_PLATFORM_KABYLAKE 5u
#define R5_GPU_INTEL_PLATFORM_GEMINILAKE 6u
#define R5_GPU_INTEL_PLATFORM_COFFEELAKE 7u
#define R5_GPU_INTEL_PLATFORM_ICELAKE 8u
#define R5_GPU_INTEL_PLATFORM_ELKHARTLAKE 9u
#define R5_GPU_INTEL_PLATFORM_JASPERLAKE 10u
#define R5_GPU_INTEL_PLATFORM_TIGERLAKE 11u
#define R5_GPU_INTEL_PLATFORM_ROCKETLAKE 12u
#define R5_GPU_INTEL_PLATFORM_ALDERLAKE_S 13u	/* and Raptor Lake S */
#define R5_GPU_INTEL_PLATFORM_ALDERLAKE_P 14u	/* and Raptor Lake P and U */
#define R5_GPU_INTEL_PLATFORM_LUNARLAKE 15u
#define R5_GPU_INTEL_PLATFORM_BATTLEMAGE 16u	/* Arc B */
#define R5_GPU_INTEL_PLATFORM_METEORLAKE 17u	/* and Arrow Lake */
#define R5_GPU_INTEL_PLATFORM_ALCHEMIST 18u	/* Arc A */

/* flags */
#define R5_GPU_INTEL_HAS_LLC 1u		/* the GPU shares the CPU's last-level cache */

/* mocs_version: the MOCS table the kernel programmed before the first
 * batch. 1 is i915's skl_mocs_table for every Gen 9 big core, unused
 * places filled with entry 1 (step T of the plan). */
#define R5_GPU_INTEL_MOCS_GEN9 1u
/* The other tables of i915 (get_mocs_settings()). 0: the chip has none. */
#define R5_GPU_INTEL_MOCS_GEN9_LP 2u	/* Broxton, Gemini Lake */
#define R5_GPU_INTEL_MOCS_GEN11 3u
#define R5_GPU_INTEL_MOCS_TIGERLAKE 4u	/* and Rocket Lake */
#define R5_GPU_INTEL_MOCS_GEN12 5u
#define R5_GPU_INTEL_MOCS_METEORLAKE 6u	/* and Arrow Lake */

/* huc: the small processor for video. H.265 needs it. */
#define R5_GPU_INTEL_HUC_OFF 0u		/* the driver did not ask for it */
#define R5_GPU_INTEL_HUC_RUNS 1u
#define R5_GPU_INTEL_HUC_FAILED 2u	/* no firmware, or it does not start */

typedef struct {
	uint16_t	engine_class;		/* R5_GPU_INTEL_ENGINE_* */
	uint16_t	engine_instance;
	uint32_t	ring;			/* CS_SUBMIT ring */
} r5_gpu_intel_engine;

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	device_id;		/* PCI device */
	uint32_t	revision;		/* PCI revision */
	uint32_t	graphics_ver;		/* times ten: Gen 9 is 90, 12.70 is 127 */
	uint32_t	platform;		/* R5_GPU_INTEL_PLATFORM_* */
	uint32_t	flags;			/* R5_GPU_INTEL_HAS_* */
	uint32_t	mocs_version;		/* R5_GPU_INTEL_MOCS_* */
	/* Topology, as i915's sseu: the most the platform can have, and what
	 * the fuses left on. eu_mask is one bit per EU. */
	uint32_t	max_slices;
	uint32_t	max_subslices;		/* per slice */
	uint32_t	max_eus_per_subslice;
	uint32_t	eu_total;
	uint32_t	slice_mask;
	uint32_t	subslice_mask[R5_GPU_INTEL_MAX_SLICES];
	uint16_t	eu_mask[R5_GPU_INTEL_MAX_SLICES][R5_GPU_INTEL_MAX_SUBSLICES];
	/* The per-file address space (1 << 48; 1 << 36 on Elkhart Lake and
	 * Jasper Lake) and the global GTT (i915's GET_APERTURE). */
	uint64_t	ppgtt_bytes;
	uint64_t	ggtt_bytes;
	uint32_t	engine_count;
	uint32_t	huc;			/* R5_GPU_INTEL_HUC_* */
	r5_gpu_intel_engine	engine[R5_GPU_INTEL_MAX_ENGINES];
} r5_gpu_intel_info;

/* The cards of Intel's driver xe, graphics 20 and later (30 Dec 2026,
 * docs/design/GPU-LINUX-CORE.md, section 18): vendor_block_version is
 * R5_GPU_INTEL_XE_INFO_VERSION, and the block is r5_gpu_intel_xe_info with a
 * table of table_bytes after it. It begins with r5_gpu_intel_info, whose
 * version is the same. The masks have one bit for each part that the card has;
 * eu_mask is about every such part. */
#define R5_GPU_INTEL_XE_INFO_VERSION 2u

/* flags */
#define R5_GPU_INTEL_XE_HAS_L3_MASK 1u	/* l3_mask is known */
#define R5_GPU_INTEL_XE_EU_SIMD16 2u	/* a bit of eu_mask is a wide unit */

typedef struct {
	r5_gpu_intel_info	common;
	uint32_t	flags;			/* R5_GPU_INTEL_XE_* */
	uint32_t	graphics_major;		/* what the card itself says it is */
	uint32_t	graphics_minor;
	uint32_t	graphics_revision;
	uint32_t	va_bits;		/* of an address on the card */
	uint32_t	min_alignment;		/* of the size of a buffer, in bytes */
	uint32_t	memory_types;		/* numbers for r5_gpu_va.memory_type */
	uint32_t	submission_version[3];	/* of the card's own program for jobs */
	uint64_t	visible_vram_bytes;	/* what the processor sees of its memory */
	uint32_t	geometry_mask[4];
	uint32_t	compute_mask[4];
	uint32_t	l3_mask[2];
	uint32_t	eu_mask[2];
	uint32_t	_pad;
	uint32_t	table_bytes;		/* Intel's table about the chip */
} r5_gpu_intel_xe_info;

/* READ_REG on Intel: the render engine's timestamp, low and high half
 * (i915's RING_TIMESTAMP and RING_TIMESTAMP_UDW of RENDER_RING_BASE). The
 * kernel's Intel allow-list has these two; the library reads them as i915's
 * I915_REG_READ_8B_WA does: high, low, high. */
#define R5_GPU_INTEL_REG_TIMESTAMP 0x2358u
#define R5_GPU_INTEL_REG_TIMESTAMP_HI 0x235cu

/* GPU sensors, activity and clients (docs/design/GPU-SENSORS.md, 13 Dec
 * 2026). Vendor-neutral: each backend fills what its card has and leaves
 * the rest out. A kind or engine number never changes; new ones are added
 * at the end. */

/* Sensor kinds. The unit follows from the kind. */
#define R5_GPU_SENSOR_TEMP_EDGE 1u		/* milli-degree Celsius */
#define R5_GPU_SENSOR_TEMP_JUNCTION 2u	/* milli-degree Celsius, hottest */
#define R5_GPU_SENSOR_TEMP_MEMORY 3u	/* milli-degree Celsius */
#define R5_GPU_SENSOR_CLOCK_GFX 4u		/* kHz, current */
#define R5_GPU_SENSOR_CLOCK_MEMORY 5u	/* kHz, current */
#define R5_GPU_SENSOR_LOAD_GFX 6u		/* per mille, the firmware's figure */
#define R5_GPU_SENSOR_POWER 7u			/* milliwatt (not filled yet) */
#define R5_GPU_SENSOR_FAN 8u			/* rpm (not filled yet) */

/* Why the GPU is slower than it could be, grouped as Linux's
 * smu_cmn_get_indep_throttler_status() groups the firmware bits. */
#define R5_GPU_THROTTLE_THERMAL 1u
#define R5_GPU_THROTTLE_POWER 2u
#define R5_GPU_THROTTLE_CURRENT 4u
#define R5_GPU_THROTTLE_OTHER 8u

#define R5_GPU_SENSOR_MAX 16u
#define R5_GPU_SENSORS_VERSION 1u

typedef struct {
	uint32_t	kind;		/* R5_GPU_SENSOR_* */
	uint32_t	flags;		/* 0 */
	int64_t		value;		/* the kind's unit */
} r5_gpu_sensor;

/* R5_GPU_GET_SENSORS. The caller fills size and version. A sensor the
 * card does not have is left out; count 0 is a valid answer. */
typedef struct {
	uint32_t	size;
	uint32_t	version;	/* R5_GPU_SENSORS_VERSION */
	uint32_t	count;		/* out */
	uint32_t	throttle;	/* out: R5_GPU_THROTTLE_*, 0 none or unknown */
	uint64_t	time;		/* out: system_time() of the reading */
	uint8_t		_reserved[32];
	r5_gpu_sensor	sensor[R5_GPU_SENSOR_MAX];
} r5_gpu_sensors;

/* Engine classes. */
#define R5_GPU_ENGINE_3D 1u
#define R5_GPU_ENGINE_COMPUTE 2u
#define R5_GPU_ENGINE_COPY 3u
#define R5_GPU_ENGINE_VIDEO_DEC 4u
#define R5_GPU_ENGINE_VIDEO_ENC 5u
#define R5_GPU_ENGINE_MAX 8u

/* busy_ns is measured by the R5 GPU core from its own jobs. */
#define R5_GPU_ACTIVITY_MEASURED 1u
/* percent_x100 is the firmware's own figure. */
#define R5_GPU_ACTIVITY_FIRMWARE 2u

#define R5_GPU_ACTIVITY_VERSION 1u

typedef struct {
	uint32_t	engine;		/* R5_GPU_ENGINE_* */
	uint32_t	flags;		/* R5_GPU_ACTIVITY_* */
	uint64_t	busy_ns;	/* rises only; 0 at driver start */
	int32_t		percent_x100;	/* firmware figure, -1 when none */
	uint32_t	_pad;
} r5_gpu_engine_activity;

/* R5_GPU_GET_ACTIVITY. Load is the rise of busy_ns between two readings
 * over the time between them. Only engines the core submits to, or that
 * have a firmware figure, are listed. */
typedef struct {
	uint32_t	size;
	uint32_t	version;	/* R5_GPU_ACTIVITY_VERSION */
	uint32_t	engine_count;	/* out */
	uint32_t	capabilities;	/* out: R5_GPU_CAP_* as GET_INFO */
	uint32_t	vendor;		/* out: PCI vendor */
	uint32_t	device;		/* out: PCI device */
	uint64_t	time;		/* out: system_time() of the reading */
	uint64_t	vram_total;	/* out: bytes */
	uint64_t	vram_used;
	uint64_t	shared_total;	/* out: GART the GPU may use, bytes */
	uint64_t	shared_used;
	char		name[64];	/* out: the card, from the device table */
	/* out: the maker's driver that draws, "i915" or "amdgpu"; empty when
	 * R5's own driver draws. Since 29 Dec 2026; reserved and 0 before. */
	char		driver[32];
	r5_gpu_engine_activity	engine[R5_GPU_ENGINE_MAX];
} r5_gpu_activity;

#define R5_GPU_CLIENT_VERSION 1u

/* R5_GPU_GET_CLIENTS. Start with cookie 0. Each call returns the next team
 * that has the render node open and moves cookie on; B_BAD_VALUE when there
 * is none left, as get_next_team_info(). busy_ns adds up the team's own
 * jobs. A buffer counts for the team that made it. */
typedef struct {
	uint32_t	size;
	uint32_t	version;	/* R5_GPU_CLIENT_VERSION */
	int32_t		cookie;		/* in and out */
	int32_t		team;		/* out */
	uint32_t	uid;		/* out */
	uint32_t	files;		/* out: open files of the render node */
	uint64_t	busy_ns[R5_GPU_ENGINE_MAX];	/* index = engine - 1 */
	uint64_t	vram_bytes;
	uint64_t	shared_bytes;
	uint8_t		_reserved[32];
} r5_gpu_client;

/* R5_GPU_SYNCOBJ_FENCE (+ 38), added 13 Dec 2026 (step I3d of
 * docs/design/INTEL-GPU-PLAN.md). A sync file of the R5 DRM library is a
 * scheduler number of one device (API 2): done when that job retired or
 * ended. The numbers belong to the device, not to a file, so any file of
 * that device can wait for one (R5_GPU_FENCE_WAIT).
 *
 * GET: sequence is the scheduler number after which the syncobj handle at
 * point (0: a binary syncobj) is signalled, 0 when it is signalled now.
 * An unknown handle is B_ENTRY_NOT_FOUND; a point that no job and no
 * signal has reached yet (a binary syncobj without a fence, a timeline
 * point not submitted) is B_BAD_VALUE, as Linux's
 * drm_syncobj_export_sync_file() returns EINVAL.
 *
 * SET: the syncobj handle at point (0: binary) is signalled when job
 * sequence is done. A sequence of 0, or one already done, signals it
 * now; a number never handed out is B_BAD_VALUE. As SYNCOBJ_TRANSFER,
 * the point joins the job with that sequence, so a binary syncobj that a
 * later job also lists still follows that later job. flags is 0. */
#define R5_GPU_SYNC_FENCE_GET 1u
#define R5_GPU_SYNC_FENCE_SET 2u
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	op;			/* R5_GPU_SYNC_FENCE_GET or _SET */
	uint32_t	handle;		/* in: the caller's own syncobj */
	uint64_t	point;		/* in: 0 for a binary syncobj */
	uint64_t	sequence;	/* GET out, SET in: a scheduler number; 0 is done */
	uint32_t	flags;		/* in: 0 */
	uint32_t	_pad;
} r5_gpu_syncobj_fence;


/* R5_GPU_BO_FENCE (+ 39), added 23 Dec 2026 (#5586): the jobs of every file
 * that use a buffer more than one file has. What Linux keeps in the
 * buffer's dma_resv, for the few buffers that are shared.
 *
 * SET: the caller's own job sequence uses the count buffers in handles.
 * The library calls it right after CS_SUBMIT, before the program hears
 * that its batch was submitted. A job that is done already is B_OK.
 *
 * GET: sequence (out) is the highest scheduler number, at most up_to, of a
 * job not done yet that uses handles[0]; 0 when there is none. Jobs from
 * before the buffer's last BO_EXPORT count through the exporter's last job
 * at that moment. up_to 0 means "now", and the kernel writes the number it
 * took back, so a caller waits for what it found with FENCE_WAIT and asks
 * again with the same up_to until sequence is 0: files finish out of order,
 * and work submitted after the first GET is not waited for.
 *
 * A caller that never sends SET (the AMD front end) changes nothing. */
#define R5_GPU_BO_FENCE_SET 1u
#define R5_GPU_BO_FENCE_GET 2u
#define R5_GPU_BO_FENCE_HANDLES 16u
typedef struct {
	uint32_t	size;
	uint32_t	version;	/* 1 */
	uint32_t	op;			/* R5_GPU_BO_FENCE_SET or _GET */
	uint32_t	count;		/* in: handles used; GET: 1 */
	uint64_t	sequence;	/* SET in, GET out: a scheduler number */
	uint64_t	up_to;		/* GET in and out; SET: 0 */
	uint32_t	handles[R5_GPU_BO_FENCE_HANDLES];	/* the caller's own */
} r5_gpu_bo_fence;

/* Rings and video formats (docs/design/VIDEO-DECODE.md, step A2). The last
 * part of GET_INFO's answer, at sizeof(r5_gpu_info) + vendor_block_size.
 * After the vendor block, so that r5_gpu_info and the vendor blocks keep
 * their places. size 0: the driver has no table; then ring 0, the 3D ring,
 * is the only one, and there are no video formats. */
#define R5_GPU_ENGINE_INFO_VERSION 1u
#define R5_GPU_RING_MAX 4u
#define R5_GPU_VIDEO_FORMAT_MAX 16u

/* flags of a ring */
#define R5_GPU_RING_USABLE 1u	/* CS_SUBMIT takes jobs for it now */

typedef struct {
	uint32_t	engine;		/* R5_GPU_ENGINE_* */
	uint32_t	ring;		/* the number for CS_SUBMIT */
	uint32_t	flags;		/* R5_GPU_RING_* */
	/* What CS_SUBMIT asks of an indirect buffer, in bytes. */
	uint32_t	address_align;
	uint32_t	size_align;
	uint32_t	_pad;
} r5_gpu_ring;

#define R5_GPU_VIDEO_H264 1u
#define R5_GPU_VIDEO_H265 2u
#define R5_GPU_VIDEO_VP9 3u
#define R5_GPU_VIDEO_AV1 4u

/* bits: bit n is set when the engine takes n + 1 bits per sample, so
 * these two are 8 and 10 bits. */
#define R5_GPU_VIDEO_8BIT (1u << 7)
#define R5_GPU_VIDEO_10BIT (1u << 9)

typedef struct {
	uint32_t	codec;		/* R5_GPU_VIDEO_* */
	uint32_t	engine;		/* R5_GPU_ENGINE_VIDEO_DEC or _ENC */
	uint32_t	bits;
	uint32_t	max_width;
	uint32_t	max_height;
	/* As the codec's standard writes it (H.264 5.2 is 52, H.265 6.2 is
	 * 186). 0: the driver names none. */
	uint32_t	max_level;
} r5_gpu_video_format;

typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	ring_count;
	uint32_t	format_count;
	r5_gpu_ring		ring[R5_GPU_RING_MAX];
	r5_gpu_video_format	format[R5_GPU_VIDEO_FORMAT_MAX];
} r5_gpu_engine_table;

#endif
