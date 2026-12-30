/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The light behind a built-in panel. A driver of Linux gives it to the class
 * "backlight", which shows it in sysfs. Here R5's part of the driver asks for it by
 * the connector. Written from how the MIT files of amdgpu use it.
 */


#include <linux/device.h>
#include <linux/err.h>
#include <linux/mutex.h>

#include <drm/drm_connector.h>

#include "r5_drm_core.h"
#include "r5_drm_screen.h"


/* Not for a function of a driver that itself registers: DRM registers with the lock
 * of a connector. "update_status" takes locks of the driver, and in i915 also
 * connection_mutex: call r5_drm_light() without that one. */
static DEFINE_MUTEX(sLights);
static LIST_HEAD(sAll);


struct backlight_device*
backlight_device_register(const char* name, struct device* parent, void* data,
	const struct backlight_ops* ops, const struct backlight_properties* props)
{
	struct backlight_device* light = kzalloc(sizeof(*light), GFP_KERNEL);

	if (light == NULL)
		return ERR_PTR(-ENOMEM);
	light->props = *props;
	light->ops = ops;
	light->lx_data = data;
	light->lx_parent = parent;
	mutex_lock(&sLights);
	list_add_tail(&light->lx_of_all, &sAll);
	mutex_unlock(&sLights);
	return light;
}


void
backlight_device_unregister(struct backlight_device* light)
{
	if (IS_ERR_OR_NULL(light))
		return;
	mutex_lock(&sLights);
	list_del(&light->lx_of_all);
	mutex_unlock(&sLights);
	kfree(light);
}


int
r5_drm_light(struct drm_connector* connector, struct r5_screen_brightness* asked,
	int sets)
{
	struct backlight_device* light;
	int answer = R5_CORE_NOT_SUPPORTED;

	mutex_lock(&sLights);
	list_for_each_entry(light, &sAll, lx_of_all) {
		int level;

		if (connector->kdev == NULL || light->lx_parent != connector->kdev
				|| light->props.max_brightness <= 0)
			continue;
		if (sets != 0) {
			if (asked->level > (u32)light->props.max_brightness) {
				answer = R5_CORE_BAD_VALUE;
				break;
			}
			light->props.brightness = asked->level;
			light->lx_is_set = true;
			answer = r5_drm_answer(light->ops->update_status(light));
			break;
		}
		/* what was asked for, or else what the firmware left. The card itself says
		 * something in between while the light changes. */
		level = light->lx_is_set || light->ops->get_brightness == NULL
			? light->props.brightness : light->ops->get_brightness(light);
		asked->max = light->props.max_brightness;
		asked->level = clamp(level, 0, light->props.max_brightness);
		answer = R5_CORE_OK;
		break;
	}
	mutex_unlock(&sLights);
	return answer;
}
