/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display_amd: starts DMUB, the display firmware (DMCUB), through
 * Display Core's own DMUB service (dmub/src/dmub_srv.c).
 *
 * The order is the one AMD documents in its DMUB service: create the
 * service, size the memory regions from the firmware, give it GPU memory,
 * reset, copy the firmware data and the video BIOS into their windows,
 * hardware init, wait for the auto load. On Green Sardine the firmware
 * code itself is loaded by the PSP (R5's GPU start does that, as Linux
 * does); this file never loads it through the back door.
 */
#include "r5_amd.h"

#include "core_types.h"
#include "abm.h"
#include "dmcu.h"
#include "dc_dmub_srv.h"
#include "dmub/dmub_srv.h"

/* struct common_firmware_header plus dmcub_firmware_header_v1_0 */
#define R5_FW_UCODE_VERSION			16
#define R5_FW_UCODE_ARRAY_OFFSET	24
#define R5_FW_DMCUB_INST_CONST		32
#define R5_FW_DMCUB_BSS_DATA		36
#define R5_FW_DMCUB_HEADER_SIZE		40
#define R5_PSP_HEADER_BYTES			256

#define R5_DMUB_FIRMWARE "amdgpu/green_sardine_dmcub.bin"


static uint32_t
fw_u32(const void *data, size_t offset)
{
	const uint8_t *p = (const uint8_t *)data + offset;
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}


static uint32_t
r5_dmub_reg_read(void *ctx, uint32_t address)
{
	struct r5_amd *amd = ctx;
	return amd->host.read32(amd->host.cookie, address * 4);
}


static void
r5_dmub_reg_write(void *ctx, uint32_t address, uint32_t value)
{
	struct r5_amd *amd = ctx;
	amd->host.write32(amd->host.cookie, address * 4, value);
}


int
r5_amd_dmub_create(struct r5_amd *amd)
{
	if (amd->host.firmware_load == NULL
		|| amd->host.firmware_load(amd->host.cookie, R5_DMUB_FIRMWARE,
			&amd->dmubFirmware, &amd->dmubFirmwareSize) != 0
		|| amd->dmubFirmware == NULL
		|| amd->dmubFirmwareSize < R5_FW_DMCUB_HEADER_SIZE) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "dmub: no %s", R5_DMUB_FIRMWARE);
		return -ENOENT;
	}

	const uint8_t *fw = amd->dmubFirmware;
	uint32_t version = fw_u32(fw, R5_FW_UCODE_VERSION);
	uint32_t arrayOffset = fw_u32(fw, R5_FW_UCODE_ARRAY_OFFSET);
	uint32_t instConstBytes = fw_u32(fw, R5_FW_DMCUB_INST_CONST);
	uint32_t bssDataBytes = fw_u32(fw, R5_FW_DMCUB_BSS_DATA);
	if ((uint64_t)arrayOffset + instConstBytes + bssDataBytes
			> amd->dmubFirmwareSize
		|| instConstBytes < R5_PSP_HEADER_BYTES) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "dmub: %s is damaged",
			R5_DMUB_FIRMWARE);
		return -EINVAL;
	}

	amd->dmub = kzalloc(sizeof(*amd->dmub), GFP_KERNEL);
	if (amd->dmub == NULL)
		return -ENOMEM;

	struct dmub_srv_create_params create = {0};
	create.user_ctx = amd;
	create.funcs.reg_read = r5_dmub_reg_read;
	create.funcs.reg_write = r5_dmub_reg_write;
	create.asic = DMUB_ASIC_DCN21;
	if (dmub_srv_create(amd->dmub, &create) != DMUB_STATUS_OK) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "dmub: service not created");
		return -EINVAL;
	}

	struct dmub_srv_fw_meta_info_params meta = {0};
	meta.inst_const_size = instConstBytes - R5_PSP_HEADER_BYTES;
	meta.bss_data_size = bssDataBytes;
	meta.fw_inst_const = fw + arrayOffset + R5_PSP_HEADER_BYTES;
	meta.fw_bss_data = bssDataBytes ? fw + arrayOffset + instConstBytes : NULL;
	struct dmub_fw_meta_info fwInfo;
	enum dmub_status metaStatus = dmub_srv_get_fw_meta_info_from_raw_fw(&meta,
		&fwInfo);

	static enum dmub_window_memory_type memoryType[DMUB_WINDOW_TOTAL];
	for (int i = 0; i < DMUB_WINDOW_TOTAL; i++)
		memoryType[i] = DMUB_WINDOW_MEMORY_TYPE_FB;

	struct dmub_srv_region_params regionParams = {0};
	regionParams.inst_const_size = meta.inst_const_size;
	regionParams.bss_data_size = meta.bss_data_size;
	regionParams.vbios_size = (uint32_t)amd->device.videoBiosSize;
	regionParams.fw_bss_data = meta.fw_bss_data;
	regionParams.fw_inst_const = meta.fw_inst_const;
	regionParams.window_memory_type = memoryType;
	regionParams.fw_info = metaStatus == DMUB_STATUS_OK ? &fwInfo : NULL;

	struct dmub_srv_region_info regionInfo;
	if (dmub_srv_calc_region_info(amd->dmub, &regionParams, &regionInfo)
			!= DMUB_STATUS_OK) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "dmub: regions not sized");
		return -EINVAL;
	}

	if (amd->host.gpu_alloc == NULL
		|| amd->host.gpu_alloc(amd->host.cookie, regionInfo.fb_size, 4096,
			&amd->dmubGpu, &amd->dmubCpu) != 0) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR,
			"dmub: no %u bytes of GPU memory for the windows",
			regionInfo.fb_size);
		return -ENOMEM;
	}

	amd->dmubFbInfo = kzalloc(sizeof(*amd->dmubFbInfo), GFP_KERNEL);
	if (amd->dmubFbInfo == NULL)
		return -ENOMEM;
	struct dmub_srv_memory_params memoryParams = {0};
	memoryParams.cpu_fb_addr = amd->dmubCpu;
	memoryParams.gpu_fb_addr = amd->dmubGpu;
	memoryParams.region_info = &regionInfo;
	memoryParams.window_memory_type = memoryType;
	if (dmub_srv_calc_mem_info(amd->dmub, &memoryParams, amd->dmubFbInfo)
			!= DMUB_STATUS_OK) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "dmub: windows not placed");
		return -EINVAL;
	}
	amd->dmubInstConstSize = meta.inst_const_size;

	r5_amd_log(amd, R5_DISPLAY_LOG_INFO,
		"dmub: firmware 0x%08x, %u bytes of windows at 0x%llx", version,
		regionInfo.fb_size, (unsigned long long)amd->dmubGpu);
	return 0;
}


int
r5_amd_dmub_start(struct r5_amd *amd)
{
	struct dmub_srv *dmub = amd->dmub;
	struct dmub_srv_fb_info *fbInfo = amd->dmubFbInfo;
	if (dmub == NULL || fbInfo == NULL)
		return -EINVAL;

	bool supported = false;
	if (dmub_srv_has_hw_support(dmub, &supported) != DMUB_STATUS_OK
		|| !supported) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "dmub: no DMCUB on this GPU");
		return -ENODEV;
	}

	if (dmub_srv_hw_reset(dmub) != DMUB_STATUS_OK)
		r5_amd_log(amd, R5_DISPLAY_LOG_WARN, "dmub: reset failed");

	const uint8_t *fw = amd->dmubFirmware;
	uint32_t arrayOffset = fw_u32(fw, R5_FW_UCODE_ARRAY_OFFSET);
	uint32_t instConstBytes = fw_u32(fw, R5_FW_DMCUB_INST_CONST);
	uint32_t bssDataBytes = fw_u32(fw, R5_FW_DMCUB_BSS_DATA);

	/* The code window is filled by the PSP. Data, BIOS and the cleared
	 * windows are the driver's. */
	if (bssDataBytes != 0) {
		memcpy(fbInfo->fb[DMUB_WINDOW_2_BSS_DATA].cpu_addr,
			fw + arrayOffset + instConstBytes, bssDataBytes);
	}
	memcpy(fbInfo->fb[DMUB_WINDOW_3_VBIOS].cpu_addr, amd->device.videoBios,
		amd->device.videoBiosSize);
	memset(fbInfo->fb[DMUB_WINDOW_4_MAILBOX].cpu_addr, 0,
		fbInfo->fb[DMUB_WINDOW_4_MAILBOX].size);
	memset(fbInfo->fb[DMUB_WINDOW_5_TRACEBUFF].cpu_addr, 0,
		fbInfo->fb[DMUB_WINDOW_5_TRACEBUFF].size);
	memset(fbInfo->fb[DMUB_WINDOW_6_FW_STATE].cpu_addr, 0,
		fbInfo->fb[DMUB_WINDOW_6_FW_STATE].size);
	if (fbInfo->fb[DMUB_WINDOW_SHARED_STATE].cpu_addr != NULL) {
		memset(fbInfo->fb[DMUB_WINDOW_SHARED_STATE].cpu_addr, 0,
			fbInfo->fb[DMUB_WINDOW_SHARED_STATE].size);
	}

	struct dmub_srv_hw_params hw = {0};
	hw.soc_fb_info.fb_base = amd->device.fbStart;
	hw.soc_fb_info.fb_offset = amd->device.fbPhysical;
	hw.load_inst_const = false;
	struct dmcu *dmcu = amd->dc->res_pool->dmcu;
	if (dmcu != NULL)
		hw.psp_version = dmcu->psp_version;
	for (uint32_t i = 0; i < fbInfo->num_fb; i++)
		hw.fb[i] = &fbInfo->fb[i];

	enum dmub_status status = dmub_srv_hw_init(dmub, &hw);
	if (status != DMUB_STATUS_OK) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "dmub: hardware init failed (%d)",
			status);
		return -EIO;
	}
	status = dmub_srv_wait_for_auto_load(dmub, 100000);
	if (status != DMUB_STATUS_OK) {
		r5_amd_log(amd, R5_DISPLAY_LOG_WARN,
			"dmub: the firmware did not report its auto load (%d)", status);
	}

	struct abm *abm = amd->dc->res_pool->abm;
	if (dmcu != NULL && abm != NULL) {
		dmcu->funcs->dmcu_init(dmcu);
		abm->dmcu_is_running = dmcu->funcs->is_dmcu_initialized(dmcu);
	}

	if (amd->dc->ctx->dmub_srv == NULL)
		amd->dc->ctx->dmub_srv = dc_dmub_srv_create(amd->dc, dmub);
	if (amd->dc->ctx->dmub_srv == NULL) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "dmub: no Display Core service");
		return -ENOMEM;
	}
	r5_amd_log(amd, R5_DISPLAY_LOG_INFO, "dmub: hardware initialized");
	return 0;
}


void
r5_amd_dmub_destroy(struct r5_amd *amd)
{
	if (amd->dc != NULL && amd->dc->ctx->dmub_srv != NULL)
		dc_dmub_srv_destroy(&amd->dc->ctx->dmub_srv);
	if (amd->dmub != NULL)
		dmub_srv_destroy(amd->dmub);
	kfree(amd->dmub);
	amd->dmub = NULL;
	kfree(amd->dmubFbInfo);
	amd->dmubFbInfo = NULL;
	if (amd->dmubCpu != NULL && amd->host.gpu_free != NULL)
		amd->host.gpu_free(amd->host.cookie, amd->dmubGpu, amd->dmubCpu);
	amd->dmubCpu = NULL;
	if (amd->dmubFirmware != NULL && amd->host.firmware_release != NULL)
		amd->host.firmware_release(amd->host.cookie, amd->dmubFirmware);
	amd->dmubFirmware = NULL;
}
