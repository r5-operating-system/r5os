/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The kinds of cards that the made-up AMD card can be: which parts the chip has,
 * and where the registers are that the card has to know. Each kind has a file of
 * its own, because AMD's register lists have the same names with other numbers.
 */
#ifndef AMD_KIND_H
#define AMD_KIND_H


#include <stdbool.h>
#include <stdint.h>


/* a part of the chip, as in the table of the parts (discovery.h of amdgpu) */
struct amd_part {
	uint16_t part;
	uint8_t number;
	uint8_t version[3];
	uint32_t place[6];
};

/* a hub: who translates the addresses for the card */
struct amd_hub {
	uint32_t memory, offset;		/* where video memory is; five in a row */
	uint32_t base, start, end;		/* the first table */
	uint32_t ask, answer, free;		/* a flush, for each of 18 users */
};

struct amd_copier {
	uint32_t control, base, report_high, report_low, doorbell;
	uint32_t write;					/* or a register in place of a doorbell */
};

struct amd_mes_command {
	uint32_t number;
	uint64_t report, value;			/* what is written where when it is done */
	bool adds, draws;
	uint64_t description;			/* of the queue */
	uint32_t doorbell, pipe, queue;
};

struct amd_kind {
	const char* name;
	uint32_t id, revision;
	bool own_memory;				/* or the part of a processor */
	bool old;						/* before Vega */
	bool calls_inside;				/* its interrupts go through its own table */
	bool short_copies;				/* the second kind of copy engine */
	bool first_copies;				/* the first kind, with other packets */
	bool registers_in_2;			/* the third window of the bus has the registers */
	uint64_t memory_size, window_size;
	uint32_t registers_size;
	const struct amd_part* parts;	/* ends with part 0; NULL: Linux knows them */
	int engines;					/* shader engines for the table, 0: not in it */
	bool video;						/* the card plays the part of the video engine */
	int warnings;					/* of the driver at a start */
	int leaves;						/* blocks that the driver never frees */
	uint16_t wires[2], pins;		/* for the names of the screens, and their plugs */
	uint16_t screens_clock;			/* in 10 kHz; 0: the 100 MHz of a card */
	uint16_t pins_lower;			/* how much lower those are than in the BIOS */
	uint32_t power_runs;			/* where the older power firmware says that it runs */
	bool no_clocks;					/* the driver leaves the clocks as they are */
	bool new_power;					/* a processor since 2024: other messages */
	unsigned int leave_out;			/* blocks of the driver that do not start */

	/* registers, in words from the start */
	uint32_t select;				/* whose registers are seen */
	uint32_t queue;					/* the first of a queue */
	uint32_t draw_control, draw_base, draw_base_high, draw_doorbell,
		draw_write;
	struct {
		uint32_t control, base, write;
	} more_draws[2];				/* rings that calculate, without a doorbell */
	uint32_t safe_mode;
	uint32_t clock;
	uint32_t far_window;			/* another way to registers far away, or 0 */
	struct amd_hub graphics, memory;
	struct amd_copier copiers[4];
	uint32_t ih_control, ih_base, ih_base_high, ih_write, ih_report_high, ih_report_low;
	uint8_t copy_clients[4], copy_source;	/* who an interrupt is from */
	uint8_t copy_pages;				/* the sender of the third and fourth copier */
	uint8_t copy_source_2;			/* the second engine, when it has a number of its own */
	uint32_t queue_calls;			/* the register for an interrupt of KIQ */
	uint32_t security, power;		/* message 0 of both */
	uint32_t power_table;			/* the number of its table in the firmware */
	const char* power_file;			/* or the power firmware gives it itself */
	uint32_t power_place, power_size;
	uint32_t power_clocks;			/* how much higher its messages for clocks are */
	uint32_t power_version;			/* which driver the power firmware is made for */
	uint32_t screen_control, screen_state, screen_write, screen_read, screen_word,
		screen_answer;
	uint32_t power_gates[32];		/* parts of the screens that go on and off */
	uint32_t readers[8];			/* of the picture: they always have nothing to do */
	struct {
		uint32_t place, value;
	} first[24];					/* what is there from the start */
	struct {
		uint32_t place, value;
	} always[8];					/* what stays there */
	/* MES: what a command says; false for one that the card does not know */
	bool (*mes)(const void* frame, struct amd_mes_command* command);
};

extern struct amd_kind kAmdRenoir, kAmdRaven, kAmdVerde, kAmdBonaire, kAmdPolaris, kAmdVega10,
	kAmdNavi10, kAmdNavi21, kAmdNavi31, kAmdStrix, kAmdNavi48;

/* fills in the registers of the kind that KIND= in the environment names */
struct amd_kind* amd_kind_get(void);
/* makes the video BIOS in an ACPI table one of this kind of card (amd_bios.c) */
void amd_bios_fit(void* table, uint32_t size, uint32_t room, const struct amd_kind* kind);
/* the older tables in its place (amd_bios_old.c) */
void amd_bios_old(uint8_t* bios, const struct amd_kind* kind);
void amd_navi10_registers(struct amd_kind* kind);
void amd_strix_registers(struct amd_kind* kind);
void amd_navi21_registers(struct amd_kind* kind);
void amd_navi31_registers(struct amd_kind* kind);
void amd_navi48_registers(struct amd_kind* kind);


static inline uint32_t
amd_place(const struct amd_part* parts, int part, int segment, uint32_t offset)
{
	while (parts->part != 0 && parts->part != part)
		parts++;
	return parts->place[segment] + offset;
}


/* the numbers of the parts (soc15_hw_ip.h) */
enum {
	PART_MP1 = 1, PART_THM = 3, PART_SMUIO = 4, PART_CLK = 6, PART_GC = 11,
	PART_VCN = 12, PART_MMHUB = 34, PART_ATHUB = 35, PART_OSSSYS = 40, PART_HDP = 41,
	PART_SDMA0 = 42, PART_SDMA1 = 43, PART_DF = 46, PART_SDMA2 = 68, PART_SDMA3 = 69,
	PART_LSDMA = 91, PART_NBIF = 108, PART_UMC = 150, PART_MP0 = 255, PART_DMU = 271
};

/* a register of AMD's lists: its name, and which part of the chip has it */
#define AT(part, name) amd_place(kParts, part, name##_BASE_IDX, name)

/* what is the same in all kinds, with the names of one of them:
   P is mm or reg, G and M are what the hubs have in front of their names */
#define COMMON_REGISTERS(kind, P, G, M) \
	(kind)->select = AT(PART_GC, P##GRBM_GFX_CNTL); \
	(kind)->queue = AT(PART_GC, P##CP_HQD_ACTIVE) - 7; \
	(kind)->safe_mode = AT(PART_GC, P##RLC_SAFE_MODE); \
	(kind)->queue_calls = AT(PART_GC, P##CPC_INT_STATUS); \
	(kind)->graphics = (struct amd_hub){ \
		AT(PART_GC, P##G##MC_VM_FB_LOCATION_BASE), \
		AT(PART_GC, P##G##MC_VM_FB_OFFSET), \
		AT(PART_GC, P##G##VM_CONTEXT0_PAGE_TABLE_BASE_ADDR_LO32), \
		AT(PART_GC, P##G##VM_CONTEXT0_PAGE_TABLE_START_ADDR_LO32), \
		AT(PART_GC, P##G##VM_CONTEXT0_PAGE_TABLE_END_ADDR_LO32), \
		AT(PART_GC, P##G##VM_INVALIDATE_ENG0_REQ), \
		AT(PART_GC, P##G##VM_INVALIDATE_ENG0_ACK), \
		AT(PART_GC, P##G##VM_INVALIDATE_ENG0_SEM) }; \
	(kind)->memory = (struct amd_hub){ \
		AT(PART_MMHUB, P##M##MC_VM_FB_LOCATION_BASE), \
		AT(PART_MMHUB, P##M##MC_VM_FB_OFFSET), \
		AT(PART_MMHUB, P##M##VM_CONTEXT0_PAGE_TABLE_BASE_ADDR_LO32), \
		AT(PART_MMHUB, P##M##VM_CONTEXT0_PAGE_TABLE_START_ADDR_LO32), \
		AT(PART_MMHUB, P##M##VM_CONTEXT0_PAGE_TABLE_END_ADDR_LO32), \
		AT(PART_MMHUB, P##M##VM_INVALIDATE_ENG0_REQ), \
		AT(PART_MMHUB, P##M##VM_INVALIDATE_ENG0_ACK), \
		AT(PART_MMHUB, P##M##VM_INVALIDATE_ENG0_SEM) }; \
	(kind)->ih_control = AT(PART_OSSSYS, P##IH_RB_CNTL); \
	(kind)->ih_base = AT(PART_OSSSYS, P##IH_RB_BASE); \
	(kind)->ih_base_high = AT(PART_OSSSYS, P##IH_RB_BASE_HI); \
	(kind)->ih_write = AT(PART_OSSSYS, P##IH_RB_WPTR); \
	(kind)->ih_report_high = AT(PART_OSSSYS, P##IH_RB_WPTR_ADDR_HI); \
	(kind)->ih_report_low = AT(PART_OSSSYS, P##IH_RB_WPTR_ADDR_LO)

/* the processor of the screens, from DCN 3.0 on */
#define SCREEN_REGISTERS(kind, P) \
	(kind)->screen_control = AT(PART_DMU, P##DMCUB_CNTL); \
	(kind)->screen_state = AT(PART_DMU, P##DMCUB_SCRATCH0); \
	(kind)->screen_write = AT(PART_DMU, P##DMCUB_INBOX1_WPTR); \
	(kind)->screen_read = AT(PART_DMU, P##DMCUB_INBOX1_RPTR); \
	(kind)->screen_word = AT(PART_DMU, P##DMCUB_GPINT_DATAIN1); \
	(kind)->screen_answer = AT(PART_DMU, P##DMCUB_SCRATCH7); \
	/* that processor is there; the clock of the screens runs; how the picture lies */ \
	(kind)->first[0].place = AT(PART_DMU, P##CC_DC_PIPE_DIS); \
	(kind)->first[0].value = 1 << 16; \
	(kind)->first[1].place = AT(PART_DMU, P##DCHUBBUB_GLOBAL_TIMER_CNTL); \
	(kind)->first[1].value = 1 << 12 | 2; \
	(kind)->first[2].place = AT(PART_GC, P##GB_ADDR_CONFIG); \
	(kind)->first[2].value = 0x545; \
	(kind)->readers[0] = AT(PART_DMU, P##HUBP0_DCHUBP_CNTL); \
	(kind)->readers[1] = AT(PART_DMU, P##HUBP1_DCHUBP_CNTL); \
	(kind)->readers[2] = AT(PART_DMU, P##HUBP2_DCHUBP_CNTL); \
	(kind)->readers[3] = AT(PART_DMU, P##HUBP3_DCHUBP_CNTL)


/* what the kinds before Vega share: registers with the same names in AMD's lists.
   NOWHERE is where nothing is, for what they do not have */
#define NOWHERE		0xff00
#define OLD_KIND \
	.own_memory = true, \
	.old = true, \
	.memory_size = 4ull << 30, \
	.window_size = 256ull << 20, \
	.registers_size = 512 << 10, \
	/* without video (UVD, VCE) */ \
	.leave_out = 1 << 7 | 1 << 8, \
	.no_clocks = true, \
	.copy_source = 224, \
	.security = 0x16040, \
	.power = 0x16240, \
	.select = mmSRBM_GFX_CNTL, \
	.queue = mmCP_HQD_ACTIVE - 7, \
	.queue_calls = mmCPC_INT_STATUS, \
	.draw_control = mmCP_RB0_CNTL, \
	.draw_base = mmCP_RB0_BASE, \
	.draw_base_high = mmCP_RB0_BASE_HI, \
	.clock = mmRLC_GPU_CLOCK_COUNT_LSB, \
	/* a flush is asked in one place, and nobody waits for it there */ \
	.graphics = { NOWHERE, NOWHERE + 5, mmVM_CONTEXT0_PAGE_TABLE_BASE_ADDR, \
		mmVM_CONTEXT0_PAGE_TABLE_START_ADDR, mmVM_CONTEXT0_PAGE_TABLE_END_ADDR, \
		NOWHERE + 0x10, NOWHERE + 0x10, NOWHERE + 0x10 }, \
	.memory = { NOWHERE, NOWHERE + 5, NOWHERE + 6, NOWHERE + 6, NOWHERE + 6, \
		NOWHERE + 0x10, NOWHERE + 0x10, NOWHERE + 0x10 }, \
	.ih_control = mmIH_RB_CNTL, \
	.ih_base = mmIH_RB_BASE, \
	.ih_base_high = NOWHERE + 6, \
	.ih_write = mmIH_RB_WPTR, \
	.ih_report_high = mmIH_RB_WPTR_ADDR_HI, \
	.ih_report_low = mmIH_RB_WPTR_ADDR_LO, \
	.first = { \
		{ mmCONFIG_MEMSIZE, 4096 }, \
		{ mmBIOS_SCRATCH_7, 0x200 }, \
		{ mmMC_VM_FB_LOCATION, 0x80ff8000 }, \
		/* no window to the computer's memory without a table */ \
		{ NOWHERE + 3, 1 } \
	}


#endif /* AMD_KIND_H */
