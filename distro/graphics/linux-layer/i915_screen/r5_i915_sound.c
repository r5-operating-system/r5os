/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The other side of i915's sound (display/intel_audio.c): what the sound driver
 * asks of the card, for R5's driver (r5_i915.h). In Linux i915 puts its part on a
 * list, and the sound driver binds to it. Here i915 is bound as soon as it is on
 * the list, and IntelScreen.cpp passes the calls on.
 *
 * An output has the number of i915's port. i915 has one picture with sound for
 * each of them, except for screens behind a hub of DisplayPort, which share one.
 * Those have no sound yet; the log says so.
 */


#include <drm/drm_connector.h>
#include <drm/intel/i915_component.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "display/intel_display_core.h"
#include "display/intel_display_types.h"
#include "i915_drv.h"

#include "r5_i915.h"


static void sound_changed(void* cookie, int port, int pipe);

static const struct drm_audio_component_audio_ops kOwnPart = {
	.pin_eld_notify = sound_changed,
};

static struct i915_audio_component sSound = {
	.base.audio_ops = &kOwnPart,
};
static const struct component_ops* sBound;
/* who hears of a change; i915 can hold any of its locks then */
static DEFINE_MUTEX(sHookLock);
static void (*sHook)(void* cookie);
static void* sHookCookie;
static atomic_t sChanges[MAX_PORTS];
/* i915 counts who uses the power, and wants back what it gave */
static DEFINE_MUTEX(sPowerLock);
static int sPowerCount;
static unsigned long sPower;


int
r5_i915_sound_add(struct device* device, const struct component_ops* part)
{
	int status;

	if (sBound != NULL)
		return -EBUSY;
	status = part->bind(device, NULL, &sSound);
	if (status == 0)
		sBound = part;
	return status;
}


void
r5_i915_sound_remove(struct device* device, const struct component_ops* part)
{
	if (sBound == NULL || sBound != part)
		return;
	part->unbind(device, NULL, &sSound);
	sBound = NULL;
}


static void
sound_changed(void* cookie, int port, int pipe)
{
	if (pipe >= 0) {
		lx_haiku_log("i915: this screen is behind a hub of DisplayPort, or uses "
			"its fastest link: no sound there yet\n");
	}
	if (port >= 0 && port < MAX_PORTS)
		atomic_inc(&sChanges[port]);
	r5_i915_sound_look();
}


void
r5_i915_sound_look(void)
{
	mutex_lock(&sHookLock);
	if (sHook != NULL)
		sHook(sHookCookie);
	mutex_unlock(&sHookLock);
}


int
r5_i915_sound_outputs(void)
{
	return sBound != NULL ? MAX_PORTS : 0;
}


void
r5_i915_sound_tell(void (*hook)(void* cookie), void* cookie)
{
	lx_task_enter_wait();
	mutex_lock(&sHookLock);
	sHook = hook;
	sHookCookie = cookie;
	mutex_unlock(&sHookLock);
}


void
r5_i915_sound_power(int on)
{
	lx_task_enter_wait();
	mutex_lock(&sPowerLock);
	if (on) {
		if (sPowerCount++ == 0)
			sPower = sSound.base.ops->get_power(sSound.base.dev);
	} else if (--sPowerCount == 0)
		sSound.base.ops->put_power(sSound.base.dev, sPower);
	mutex_unlock(&sPowerLock);
}


void
r5_i915_sound_wake_codec(int on)
{
	lx_task_enter_wait();
	mutex_lock(&sPowerLock);
	sSound.base.ops->codec_wake_override(sSound.base.dev, on != 0);
	mutex_unlock(&sPowerLock);
}


int
r5_i915_sound_set_rate(unsigned int output, unsigned int rate)
{
	int status;

	if (output >= MAX_PORTS)
		return R5_CORE_FAILED;
	lx_task_enter_wait();
	mutex_lock(&sPowerLock);
	status = sSound.base.ops->sync_audio_rate(sSound.base.dev, output, -1, rate);
	mutex_unlock(&sPowerLock);
	return status == 0 ? R5_CORE_OK : R5_CORE_FAILED;
}


/* whether a screen is plugged into that port, with or without a picture */
static bool
is_connected(struct intel_display* display, unsigned int port)
{
	struct drm_connector_list_iter all;
	struct intel_connector* connector;
	bool found = false;

	drm_connector_list_iter_begin(display->drm, &all);
	for_each_intel_connector_iter(connector, &all) {
		const struct intel_encoder* encoder = intel_attached_encoder(connector);

		if (encoder != NULL && encoder->port == port
			&& READ_ONCE(connector->base.status) == connector_status_connected)
			found = true;
	}
	drm_connector_list_iter_end(&all);
	return found;
}


void
r5_i915_sound_get(unsigned int output, struct r5_i915_sound* _sound)
{
	struct intel_display* display;
	bool on = false;
	int bytes;

	memset(_sound, 0, sizeof(*_sound));
	if (output >= MAX_PORTS || sBound == NULL)
		return;
	lx_task_enter_wait();
	display = to_intel_display(sSound.base.dev);
	/* first: what changes after this is looked at again */
	_sound->changes = atomic_read(&sChanges[output]);
	_sound->connected = is_connected(display, output);
	bytes = sSound.base.ops->get_eld(sSound.base.dev, output, -1, &on,
		_sound->eld, sizeof(_sound->eld));
	_sound->on = on && bytes > 0;
	if (_sound->on)
		_sound->bytes = min_t(int, bytes, sizeof(_sound->eld));
}
