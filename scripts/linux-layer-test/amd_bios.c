/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The test has the video BIOS of one computer. For another kind of card it gets
 * that card's number, and the tables that a card with memory of its own has: which
 * memory it is, and which of the power tables in AMD's firmware is its own.
 */


#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* a word of the kernel for the compiler */
#define __counted_by(count)
#include <atomfirmware.h>

#include "amd_kind.h"


/* where the new tables go: behind the BIOS, which counts with 16 bits */
#define PLACE			0xf000
#define BIOS_SIZE		0x10000
#define BOARD_SIZE		1024

/* the place in the BIOS that says where a table is */
#define TABLE_OF(name) ((uint16_t*)list \
	+ offsetof(struct atom_master_list_of_data_tables_v2_1, name) / 2)


static uint16_t
half(const uint8_t* at)
{
	return at[0] | at[1] << 8;
}


/* acpi_pre_atom.h: a header of 36 bytes, a UUID, the place of the first image; an
   image has where the card is, whose it is (12), and its size (24) */
void
amd_bios_fit(void* table, uint32_t size, uint32_t room, const struct amd_kind* kind)
{
	uint8_t* image = (uint8_t*)table + *(uint32_t*)((uint8_t*)table + 52);
	uint8_t* bios = image + 28;
	uint8_t* list = bios + half(bios + half(bios + 0x48) + 32) + 4;
	struct atom_firmware_info_v3_4* firmware = (void*)(bios + PLACE);
	struct atom_vram_info_header_v2_5* memory = (void*)(firmware + 1);
	struct atom_vram_info_header_v3_0* memory3 = (void*)(firmware + 1);
	struct atom_common_table_header* board = (void*)(memory3 + 1);
	struct atom_display_controller_info_v4_5* screens
		= (void*)((uint8_t*)board + BOARD_SIZE);
	struct atom_umc_info_v4_0* controller = (void*)(screens + 1);
	struct display_object_info_table_v1_4* paths;
	struct atom_gpio_pin_lut_v2_1* pins;
	int i;
	uint16_t* place = TABLE_OF(firmwareinfo);

	if (bios + 0x40 > (uint8_t*)table + size || bios + BIOS_SIZE > (uint8_t*)table + room
		|| *(uint32_t*)(image + 24) > PLACE) {
		fprintf(stderr, "the video BIOS does not fit\n");
		exit(1);
	}
	*(uint16_t*)(image + 14) = kind->id;
	if (!kind->own_memory)
		return;

	if (kind->old) {
		*(uint32_t*)(image + 24) = BIOS_SIZE;
		bios[2] = BIOS_SIZE / 512;
		*(uint32_t*)((uint8_t*)table + 4) = bios + BIOS_SIZE - (uint8_t*)table;
		amd_bios_old(bios, kind);
		return;
	}

	/* a screen on a cable in place of the lid, and none on the fifth wire */
	paths = (void*)(bios + *TABLE_OF(displayobjectinfo));
	for (i = 0; i < paths->number_of_path; i++) {
		if (paths->display_path[i].display_objid == 0x3114)
			paths->display_path[i].display_objid = 0x3313;
		if (paths->display_path[i].encoderobjid == 0x2121)
			paths->display_path[i].encoderobjid = 0x2120;
	}
	pins = (void*)(bios + *TABLE_OF(gpio_pin_lut));
	for (i = 0; i < (int)((pins->table_header.structuresize - sizeof(pins->table_header))
			/ sizeof(pins->gpio_pin[0])); i++)
		pins->gpio_pin[i].data_a_reg_index -= kind->pins_lower;

	*(uint32_t*)(image + 24) = BIOS_SIZE;
	bios[2] = BIOS_SIZE / 512;
	*(uint32_t*)((uint8_t*)table + 4) = bios + BIOS_SIZE - (uint8_t*)table;
	memcpy(firmware, bios + *place, half(bios + *place));
	firmware->table_header.structuresize = sizeof(*firmware);
	firmware->table_header.format_revision = 3;
	firmware->table_header.content_revision = 4;
	firmware->pplib_pptable_id = kind->power_table;
	firmware->fw_reserved_size_in_kb = 0;
	*place = PLACE;

	*TABLE_OF(vram_info) = (uint8_t*)memory - bios;
	if (kind->mes == NULL) {
		memory->table_header.structuresize = sizeof(*memory);
		memory->table_header.format_revision = 2;
		memory->table_header.content_revision = 5;
		memory->vram_module_num = 1;
		memory->vram_module[0].vram_module_size = sizeof(memory->vram_module[0]);
		memory->vram_module[0].memory_type = ATOM_DGPU_VRAM_TYPE_GDDR6;
		memory->vram_module[0].channel_num = 16;
		memory->vram_module[0].channel_width = 4;
	} else {
		memory3->table_header.structuresize = sizeof(*memory3);
		memory3->table_header.format_revision = 3;
		memory3->table_header.content_revision = 0;
		memory3->vram_module_num = 1;
		memory3->memory_type = ATOM_DGPU_VRAM_TYPE_GDDR6;
		memory3->channel_num = 16;
		memory3->channel_width = 4;
	}
	/* how the board is wired, for the power firmware: nothing on it */
	board->structuresize = BOARD_SIZE;
	board->format_revision = 4;
	board->content_revision = 5;
	*TABLE_OF(smc_dpm_info) = (uint8_t*)board - bios;

	/* the clocks of the screens, as in the old table; 4.4 is the start of 4.5 */
	memcpy(screens, bios + *TABLE_OF(dce_info), half(bios + *TABLE_OF(dce_info)));
	screens->table_header.structuresize = sizeof(*screens);
	screens->table_header.format_revision = 4;
	screens->table_header.content_revision = kind->mes == NULL ? 4 : 5;
	screens->dce_refclk_10khz = kind->screens_clock != 0 ? kind->screens_clock : 10000;
	screens->dpphy_refclk_10khz = 10000;
	screens->i2c_engine_refclk_10khz = 5000;
	screens->dispclk_pll_vco_freq = 430000;
	screens->dc_golden_table_offset = 0;
	*TABLE_OF(dce_info) = (uint8_t*)screens - bios;

	controller->table_header.structuresize = sizeof(*controller);
	controller->table_header.format_revision = 4;
	controller->table_header.content_revision = 0;
	controller->vram_type = ATOM_DGPU_VRAM_TYPE_GDDR6;
	controller->channel_num = 16;
	controller->channel_width = 4;
	*TABLE_OF(umc_info) = (uint8_t*)controller - bios;
	if ((uint8_t*)(controller + 1) > bios + BIOS_SIZE)
		abort();
}
