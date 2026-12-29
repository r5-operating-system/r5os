/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * "There is no screen", for the core of AMD's driver. radeon_hd and R5's Display
 * Core keep the screens; see docs/design/GPU-LINUX-CORE.md, step L5. What the
 * core asks of its screen half, of the files that show things in sysfs, and of
 * the helpers of DRM for a screen, is answered here. It is built in the folder
 * of amdgpu's own files.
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
#include "amdgpu_display.h"
#include "amdgpu_i2c.h"
#include "amdgpu_mode.h"
#include "amdgpu_pm.h"
#include "amdgpu_vkms.h"
#include "../amdxcp/amdgpu_xcp_drv.h"
#include "atombios_encoders.h"
#include "dce_v10_0.h"


/* #pragma mark - the block of a card that has the screens */


static int
no_block(struct amdgpu_ip_block* block)
{
	return 0;
}


/*	The core starts and stops every block in its list. It is this one for a card
	whose screen is not a real one, and for the cards that would have the screen
	code of before Display Core. */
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
NO_SCREEN_BLOCK(dce_v10_0_ip_block, 10, 0);
NO_SCREEN_BLOCK(dce_v10_1_ip_block, 10, 1);


/*	The core calls this before the card is registered, so no program has seen the
	card with a screen. The lists are empty and the locks work, because the core
	looks at both when the card sleeps. */
int
drmm_mode_config_init(struct drm_device* device)
{
	struct drm_mode_config* config = &device->mode_config;

	device->driver_features &= ~(DRIVER_MODESET | DRIVER_ATOMIC);

	mutex_init(&config->mutex);
	mutex_init(&config->idr_mutex);
	mutex_init(&config->fb_lock);
	mutex_init(&config->blob_lock);
	spin_lock_init(&config->connector_list_lock);
	INIT_LIST_HEAD(&config->fb_list);
	INIT_LIST_HEAD(&config->connector_list);
	INIT_LIST_HEAD(&config->encoder_list);
	INIT_LIST_HEAD(&config->plane_list);
	INIT_LIST_HEAD(&config->colorop_list);
	INIT_LIST_HEAD(&config->crtc_list);
	INIT_LIST_HEAD(&config->property_list);
	INIT_LIST_HEAD(&config->privobj_list);
	INIT_LIST_HEAD(&config->property_blob_list);
	return 0;
}


/*	Where memory for a screen may be. Without a screen it is the answer that
	amdgpu gives without Display Core: only the card's own memory. */
uint32_t
amdgpu_display_supported_domains(struct amdgpu_device* card, uint64_t flags)
{
	return AMDGPU_GEM_DOMAIN_VRAM;
}


int
amdgpu_display_crtc_idx_to_irq_type(struct amdgpu_device* card, int index)
{
	return AMDGPU_CRTC_IRQ_NONE;
}


int
amdgpu_display_get_crtc_scanoutpos(struct drm_device* device, unsigned int pipe,
	unsigned int flags, int* _vertical, int* _horizontal, ktime_t* _start,
	ktime_t* _end, const struct drm_display_mode* mode)
{
	return 0;
}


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


/* #pragma mark - DRM's helpers for a screen */


void
drm_atomic_helper_shutdown(struct drm_device* device)
{
}


int
drm_helper_force_disable_all(struct drm_device* device)
{
	return 0;
}


void
drm_helper_resume_force_mode(struct drm_device* device)
{
}


bool
drm_helper_hpd_irq_event(struct drm_device* device)
{
	return false;
}


void
drm_kms_helper_hotplug_event(struct drm_device* device)
{
}


void
drm_connector_list_iter_begin(struct drm_device* device,
	struct drm_connector_list_iter* place)
{
}


struct drm_connector*
drm_connector_list_iter_next(struct drm_connector_list_iter* place)
{
	return NULL;
}


void
drm_connector_list_iter_end(struct drm_connector_list_iter* place)
{
}


u64
drm_crtc_vblank_count(struct drm_crtc* crtc)
{
	return 0;
}


int
drm_mode_vrefresh(const struct drm_display_mode* mode)
{
	return 0;
}


const struct drm_format_info*
drm_format_info(u32 format)
{
	return NULL;
}


/* nobody else can want what does not exist */
int
drm_modeset_lock(struct drm_modeset_lock* lock,
	struct drm_modeset_acquire_ctx* context)
{
	return 0;
}


void
drm_modeset_unlock(struct drm_modeset_lock* lock)
{
}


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
