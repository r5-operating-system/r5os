/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The tables that a video BIOS has for the cards before Vega: they are of another
 * kind (AMD's atombios.h). There are two plugs, DisplayPort and HDMI, and nothing of
 * what the BIOS can do by itself, so nothing here ever changes a card.
 */


#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* a word of the kernel for the compiler */
#define __counted_by(count)
#include <atom-types.h>
#include <atombios.h>
#include <asic_reg/dce/dce_11_2_d.h>

#include "amd_kind.h"


/* where the parts are, behind the BIOS */
enum {
	LISTS = 0xf000, FIRMWARE = 0xf200, WIRES = 0xf300, PINS = 0xf4f0, PLUGS = 0xf500,
	SHADERS = 0xf800
};

/* which wires a plug has for the name of its screen */
static const uint16_t kFirstWire[2] = { mmDC_GPIO_DDC1_MASK, mmDC_GPIO_DDC2_MASK };


static void
head(ATOM_COMMON_TABLE_HEADER* header, uint16_t size, int kind, int version)
{
	header->usStructureSize = size;
	header->ucTableFormatRevision = kind;
	header->ucTableContentRevision = version;
}


/* the plugs (ids of ObjectID.h), or the parts that feed them */
static void
objects(uint8_t* table, uint16_t place, const uint16_t* ids, const uint16_t* others,
	int plugs)
{
	uint8_t* list = table + place;
	int i;

	list[0] = 2;
	for (i = 0; i < 2; i++) {
		ATOM_OBJECT* object = (ATOM_OBJECT*)(list + 4) + i;
		uint8_t* links = list + 0x20 + i * 0x40;
		uint8_t* records = links + 0x10;

		object->usObjectID = ids[i];
		object->usSrcDstTableOffset = links - table;
		object->usRecordOffset = records - table;
		/* what is before it, and what is behind it: a number, and the ids */
		if (plugs) {
			links[0] = 1;
			memcpy(links + 1, &others[i], 2);
			/* its wires (I2C), and how it says that a screen is there (HPD) */
			records[0] = ATOM_I2C_RECORD_TYPE;
			records[1] = 4;
			records[2] = 0x90 | i;
			records[4] = ATOM_HPD_INT_RECORD_TYPE;
			records[5] = 4;
			records[6] = i + 1;
			/* which screen it is: ATOM_DEVICE_DFP1_SUPPORT, ATOM_DEVICE_DFP2_SUPPORT */
			records[8] = ATOM_CONNECTOR_DEVICE_TAG_RECORD_TYPE;
			records[9] = 12;
			records[10] = 1;
			*(uint16_t*)(records + 16) = i == 0
				? ATOM_DEVICE_DFP1_SUPPORT : ATOM_DEVICE_DFP2_SUPPORT;
			records += 20;
		} else {
			links[1] = 1;
			memcpy(links + 2, &others[i], 2);
		}
		records[0] = 0xff;
	}
}


void
amd_bios_old(uint8_t* bios)
{
	static const uint16_t kPlugs[2] = { 0x3113, 0x310c }, kFeeds[2] = { 0x211e, 0x221e };
	ATOM_ROM_HEADER* rom = (void*)(bios + *(uint16_t*)(bios + 0x48));
	ATOM_MASTER_DATA_TABLE* data = (void*)(bios + LISTS);
	ATOM_MASTER_COMMAND_TABLE* commands = (void*)(bios + LISTS + 0x100);
	ATOM_FIRMWARE_INFO_V2_2* firmware = (void*)(bios + FIRMWARE);
	ATOM_GPIO_I2C_INFO* wires = (void*)(bios + WIRES);
	ATOM_GPIO_PIN_LUT* pins = (void*)(bios + PINS);
	ATOM_OBJECT_HEADER_V3* plugs = (void*)(bios + PLUGS);
	ATOM_GFX_INFO_V2_1* shaders = (void*)(bios + SHADERS);
	int i;

	rom->sHeader.ucTableFormatRevision = 1;
	rom->sHeader.ucTableContentRevision = 1;
	rom->usMasterCommandTableOffset = LISTS + 0x100;
	rom->usMasterDataTableOffset = LISTS;
	head(&data->sHeader, sizeof(*data), 1, 1);
	head(&commands->sHeader, sizeof(*commands), 1, 1);
	data->ListOfDataTables.FirmwareInfo = FIRMWARE;
	data->ListOfDataTables.GPIO_I2C_Info = WIRES;
	data->ListOfDataTables.GPIO_Pin_LUT = PINS;
	data->ListOfDataTables.Object_Header = PLUGS;
	data->ListOfDataTables.IndirectIOAccess = PINS - 0x10;
	data->ListOfDataTables.GFX_Info = SHADERS;

	/* four engines with nine units each */
	head(&shaders->asHeader, sizeof(*shaders), 2, 1);
	shaders->max_shader_engines = 4;
	shaders->max_tile_pipes = 8;
	shaders->max_cu_per_sh = 9;
	shaders->max_sh_per_se = 1;
	shaders->max_backends_per_se = 2;
	shaders->max_texture_channel_caches = 8;

	head(&firmware->sHeader, sizeof(*firmware), 2, 2);
	firmware->ulDefaultEngineClock = 30000;
	firmware->ulDefaultMemoryClock = 30000;
	firmware->ulGPUPLL_OutputFreq = 400000;
	firmware->ulDefaultDispEngineClkFreq = 62500;
	firmware->ulMinPixelClockPLL_Output = 300000;
	firmware->ulMaxPixelClockPLL_Output = 600000;
	firmware->usMinPixelClockPLL_Input = 100;
	firmware->usMaxPixelClockPLL_Input = 1350;
	firmware->usCoreReferenceClock = 10000;
	firmware->usMemoryReferenceClock = 10000;
	firmware->usUniphyDPModeExtClkFreq = 10000;

	head(&wires->sHeader, sizeof(*wires), 1, 1);
	for (i = 0; i < 2; i++) {
		ATOM_GPIO_I2C_ASSIGMENT* wire = &wires->asGPIO_Info[i];
		wire->usClkMaskRegisterIndex = wire->usDataMaskRegisterIndex = kFirstWire[i];
		wire->usClkA_RegisterIndex = wire->usDataA_RegisterIndex = kFirstWire[i] + 1;
		wire->usClkEnRegisterIndex = wire->usDataEnRegisterIndex = kFirstWire[i] + 2;
		wire->usClkY_RegisterIndex = wire->usDataY_RegisterIndex = kFirstWire[i] + 3;
		wire->sucI2cId.ucAccess = 0x90 | i;
		wire->ucDataMaskShift = wire->ucDataA_Shift = 8;
		wire->ucDataEnShift = wire->ucDataY_Shift = 8;
	}

	head(&pins->sHeader, sizeof(pins->sHeader) + 3 * sizeof(pins->asGPIO_Pin[0]), 1, 1);
	for (i = 0; i < 2; i++) {
		pins->asGPIO_Pin[i].usGpioPin_AIndex = mmDC_GPIO_HPD_A;
		pins->asGPIO_Pin[i].ucGpioPinBitShift = i * 8;
		pins->asGPIO_Pin[i].ucGPIO_ID = i + 1;
	}

	head(&plugs->sHeader, 0x200, 1, 3);
	plugs->usConnectorObjectTableOffset = 0x40;
	plugs->usEncoderObjectTableOffset = 0x100;
	objects((uint8_t*)plugs, 0x40, kPlugs, kFeeds, 1);
	objects((uint8_t*)plugs, 0x100, kFeeds, kPlugs, 0);
}
