/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Sound over HDMI and DisplayPort: gives Intel's own part for it (r5_i915.h) to the
	module between a graphics card and the HD Audio driver (DisplayAudio.h).
*/


#include "IntelSound.h"

#include <string.h>

#include <KernelExport.h>

#include <DisplayAudio.h>

#include "r5_drm_screen.h"
#include "r5_i915.h"


static display_audio_module_info* sModule;
static int32 sId = -1;


static void
sound_changed(void* /*cookie*/)
{
	sModule->output_changed(sId);
}


static status_t
get_power(void* /*cookie*/)
{
	r5_i915_sound_power(1);
	return B_OK;
}


static void
put_power(void* /*cookie*/)
{
	r5_i915_sound_power(0);
}


static void
wake_codec(void* /*cookie*/, bool on)
{
	r5_i915_sound_wake_codec(on ? 1 : 0);
}


static status_t
get_output(void* /*cookie*/, uint32 output, display_audio_output* _output)
{
	r5_i915_sound sound;
	r5_i915_sound_get(output, &sound);
	_output->connected = sound.connected != 0;
	_output->sends_sound = sound.on != 0;
	_output->changes = sound.changes;
	_output->eld_size = sound.bytes;
	memcpy(_output->eld, sound.eld, sound.bytes);
	return B_OK;
}


static status_t
set_rate(void* /*cookie*/, uint32 output, uint32 rate)
{
	return r5_i915_sound_set_rate(output, rate) == R5_CORE_OK ? B_OK : B_ERROR;
}


static const display_audio_card_hooks kHooks = {
	sizeof(display_audio_card_hooks),
	get_power,
	put_power,
	wake_codec,
	get_output,
	set_rate
};


void
intel_sound_start(const gpu_driver_card& card)
{
	const int outputs = r5_i915_sound_outputs();
	if (outputs == 0) {
		dprintf("%s: this card has no sound for screens\n", kMaker.name);
		return;
	}

	status_t status = get_module(DISPLAY_AUDIO_MODULE_NAME,
		(module_info**)&sModule);
	if (status == B_OK) {
		display_audio_card info;
		memset(&info, 0, sizeof(info));
		info.size = sizeof(info);
		info.vendor = card.vendor;
		info.device = card.device;
		info.bus = card.bus;
		info.slot = card.slot;
		info.function = card.function;
		info.output_count = outputs;
		strlcpy(info.name, kMaker.name, sizeof(info.name));
		status = sModule->register_card(&info, &kHooks, NULL, &sId);
		if (status != B_OK)
			put_module(DISPLAY_AUDIO_MODULE_NAME);
	}
	if (status != B_OK) {
		sModule = NULL;
		dprintf("%s: no sound for screens: %s\n", kMaker.name, strerror(status));
		return;
	}
	r5_i915_sound_tell(sound_changed, NULL);
	r5_drm_screen_tell(r5_i915_sound_look);
	// what changed before this
	sModule->output_changed(sId);
}


void
intel_sound_stop()
{
	if (sModule == NULL)
		return;
	r5_drm_screen_tell(NULL);
	r5_i915_sound_tell(NULL, NULL);
	sModule->unregister_card(sId);
	put_module(DISPLAY_AUDIO_MODULE_NAME);
	sModule = NULL;
	sId = -1;
}


void
intel_sound_sleep()
{
	if (sModule != NULL)
		sModule->card_sleeps(sId);
}


void
intel_sound_wake()
{
	if (sModule != NULL)
		sModule->card_wakes(sId);
}
