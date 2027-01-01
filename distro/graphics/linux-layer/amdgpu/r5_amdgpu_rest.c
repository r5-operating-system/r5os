/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the core of AMD's driver asks for and R5 leaves out: the screen code of
 * before Display Core, the files that show things in sysfs, a card as several
 * ones, and programs inside the kernel. It is built in the folder of amdgpu's own
 * files.
 */


#include <drm/drm_atomic_helper.h>
#include <drm/drm_client.h>
#include <drm/drm_connector.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_drv.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_mode_config.h>
#include <drm/drm_modes.h>
#include <drm/drm_modeset_lock.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_vblank.h>

#include "amdgpu.h"
#include "amdgpu_connectors.h"
#include "amdgpu_display.h"
#include "amdgpu_i2c.h"
#include "amdgpu_mode.h"
#include "amdgpu_pm.h"
#include "amdgpu_vkms.h"
#include "../amdxcp/amdgpu_xcp_drv.h"
#include "atombios_encoders.h"
#include "dce_v10_0.h"
#include "dce_v6_0.h"
#include "dce_v8_0.h"


/* #pragma mark - the screens of a card without Display Core */


static int
no_block(struct amdgpu_ip_block* block)
{
	return 0;
}


/*	The core starts and stops every block in its list. It is this one for a card
	without a screen, and for the cards of before Display Core. */
static const struct amd_ip_funcs kNoScreen = {
	.name = "no_screen",
	.sw_init = no_block,
	.sw_fini = no_block,
	.hw_init = no_block,
	.hw_fini = no_block
};

#define NO_SCREEN_BLOCK(block, first, second) \
	const struct amdgpu_ip_block_version block = { \
		.type = AMD_IP_BLOCK_TYPE_DCE, \
		.major = (first), \
		.minor = (second), \
		.rev = 0, \
		.funcs = &kNoScreen \
	}

NO_SCREEN_BLOCK(amdgpu_vkms_ip_block, 1, 0);
NO_SCREEN_BLOCK(dce_v6_0_ip_block, 6, 0);
NO_SCREEN_BLOCK(dce_v6_4_ip_block, 6, 4);
NO_SCREEN_BLOCK(dce_v8_1_ip_block, 8, 1);
NO_SCREEN_BLOCK(dce_v8_2_ip_block, 8, 2);
NO_SCREEN_BLOCK(dce_v8_3_ip_block, 8, 3);
NO_SCREEN_BLOCK(dce_v8_5_ip_block, 8, 5);
NO_SCREEN_BLOCK(dce_v10_0_ip_block, 10, 0);
NO_SCREEN_BLOCK(dce_v10_1_ip_block, 10, 1);


void
amdgpu_link_encoder_connector(struct drm_device* device)
{
}


/* #pragma mark - the wires to a screen */


struct amdgpu_i2c_chan*
amdgpu_i2c_create(struct drm_device* device,
	const struct amdgpu_i2c_bus_rec* place, const char* name)
{
	return NULL;
}


struct amdgpu_i2c_chan*
amdgpu_i2c_lookup(struct amdgpu_device* card,
	const struct amdgpu_i2c_bus_rec* place)
{
	return NULL;
}


void
amdgpu_i2c_init(struct amdgpu_device* card)
{
}


void
amdgpu_i2c_fini(struct amdgpu_device* card)
{
}


void
amdgpu_i2c_router_select_ddc_port(const struct amdgpu_connector* connector)
{
}


struct drm_connector*
amdgpu_get_connector_for_encoder(struct drm_encoder* encoder)
{
	return NULL;
}


void
amdgpu_connector_hotplug(struct drm_connector* connector)
{
}


/* a screen that is memory; Display Core then goes on without it */
int
amdgpu_dm_wb_connector_init(struct amdgpu_display_manager* manager,
	struct amdgpu_dm_wb_connector* connector, uint32_t link)
{
	return -EOPNOTSUPP;
}


/* #pragma mark - power, as text files show it */

/* the names of PP_SMC_POWER_PROFILE_*, in the order of that enum */
const char* const amdgpu_pp_profile_name[] = {
	"default",
	"3d full screen",
	"power saving",
	"video",
	"vr",
	"compute",
	"custom",
	"3d window",
	"capped",
	"uncapped"
};
static_assert(ARRAY_SIZE(amdgpu_pp_profile_name) == PP_SMC_POWER_PROFILE_COUNT);


int
amdgpu_pm_sysfs_init(struct amdgpu_device* card)
{
	return 0;
}


void
amdgpu_pm_sysfs_fini(struct amdgpu_device* card)
{
}


/* #pragma mark - one card as several, on servers */


/* "no more of them"; the core goes on with the card as one */
int
amdgpu_xcp_drm_dev_alloc(struct drm_device** _device)
{
	return -ENOSPC;
}


void
amdgpu_xcp_drm_dev_free(struct drm_device* device)
{
}


void
amdgpu_xcp_drv_release(void)
{
}


/* #pragma mark - programs in the kernel */


/*	A program inside the kernel that uses the card: amdgpu makes one for
	/dev/kfd, which is not built in. */
int
drm_client_init(struct drm_device* device, struct drm_client_dev* client,
	const char* name, const struct drm_client_funcs* functions)
{
	return -EOPNOTSUPP;
}


void
drm_client_register(struct drm_client_dev* client)
{
}


void
drm_client_release(struct drm_client_dev* client)
{
}
