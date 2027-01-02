/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Connects the sound part of graphics cards with the HD Audio driver.
	See DisplayAudio.h and docs/HDMI-AUDIO.md.

	Each card and each sound driver has a place with a lock. A call to one of its
	hooks holds that lock for reading, so that it cannot go away in the middle.
	"changed" can come while the graphics driver holds locks of its own that
	another hook of it is waiting for. That is why no lock of a card is held or
	wanted there, and a sound driver has a second lock that is only for it.
*/


#include <DisplayAudio.h>

#include <string.h>

#include <KernelExport.h>
#include <lock.h>
#include <util/AutoLock.h>


#define TRACE_ALWAYS(a...)	dprintf("display_audio: " a)


static const int32 kMaxCards = 4;
static const int32 kMaxSounds = 2;


struct card_place {
	rw_lock						lock;
	bool						used;
	bool						awake;
	display_audio_card			card;
	display_audio_card_hooks	hooks;
	void*						cookie;
};

struct sound_place {
	rw_lock						lock;
	// for "changed" alone; the other one comes first
	rw_lock						changedLock;
	bool						used;
	display_audio_sound_hooks	hooks;
	void*						cookie;
};


static card_place sCards[kMaxCards];
static sound_place sSounds[kMaxSounds];


template<typename Function>
static void
for_each_sound(Function function)
{
	for (int32 i = 0; i < kMaxSounds; i++) {
		ReadLocker locker(sSounds[i].lock);
		if (sSounds[i].used)
			function(sSounds[i]);
	}
}


static card_place*
place_of(int32 id)
{
	return id >= 0 && id < kMaxCards ? &sCards[id] : NULL;
}


//	#pragma mark - for the graphics driver


static void
output_changed(int32 id)
{
	for (int32 i = 0; i < kMaxSounds; i++) {
		ReadLocker locker(sSounds[i].changedLock);
		if (sSounds[i].used)
			sSounds[i].hooks.changed(sSounds[i].cookie, id);
	}
}


static status_t
register_card(const display_audio_card* card,
	const display_audio_card_hooks* hooks, void* cookie, int32* _id)
{
	if (card == NULL || hooks == NULL || _id == NULL
		|| card->size < sizeof(*card) || hooks->size < sizeof(*hooks)
		|| hooks->get_power == NULL || hooks->put_power == NULL
		|| hooks->get_output == NULL) {
		return B_BAD_VALUE;
	}

	for (int32 i = 0; i < kMaxCards; i++) {
		WriteLocker locker(sCards[i].lock);
		if (sCards[i].used)
			continue;
		sCards[i].card = *card;
		sCards[i].card.name[sizeof(card->name) - 1] = '\0';
		sCards[i].hooks = *hooks;
		sCards[i].cookie = cookie;
		sCards[i].awake = true;
		sCards[i].used = true;
		*_id = i;
		locker.Unlock();

		TRACE_ALWAYS("%s, %04x:%04x at %02x:%02x.%x, can send sound to screens\n",
			card->name, card->vendor, card->device, card->bus, card->slot,
			card->function);
		output_changed(i);
		return B_OK;
	}
	return B_NO_MEMORY;
}


static void
card_sleeps(int32 id)
{
	card_place* place = place_of(id);
	if (place == NULL)
		return;
	{
		// (waits for the hooks that run)
		WriteLocker locker(place->lock);
		place->awake = false;
	}
	for_each_sound([id](sound_place& sound) {
		sound.hooks.card_sleeps(sound.cookie, id);
	});
}


static void
card_wakes(int32 id)
{
	card_place* place = place_of(id);
	if (place == NULL)
		return;
	{
		WriteLocker locker(place->lock);
		place->awake = place->used;
	}
	for_each_sound([id](sound_place& sound) {
		sound.hooks.card_wakes(sound.cookie, id);
	});
}


static void
unregister_card(int32 id)
{
	card_place* place = place_of(id);
	if (place == NULL)
		return;
	card_sleeps(id);
	{
		WriteLocker locker(place->lock);
		place->used = false;
	}
	output_changed(id);
}


//	#pragma mark - for the HD Audio driver


static status_t
register_sound(const display_audio_sound_hooks* hooks, void* cookie, int32* _id)
{
	if (hooks == NULL || _id == NULL || hooks->size < sizeof(*hooks)
		|| hooks->changed == NULL || hooks->card_sleeps == NULL
		|| hooks->card_wakes == NULL) {
		return B_BAD_VALUE;
	}

	for (int32 i = 0; i < kMaxSounds; i++) {
		WriteLocker locker(sSounds[i].lock);
		WriteLocker changedLocker(sSounds[i].changedLock);
		if (sSounds[i].used)
			continue;
		sSounds[i].hooks = *hooks;
		sSounds[i].cookie = cookie;
		sSounds[i].used = true;
		*_id = i;
		return B_OK;
	}
	return B_NO_MEMORY;
}


static void
unregister_sound(int32 id)
{
	if (id < 0 || id >= kMaxSounds)
		return;
	WriteLocker locker(sSounds[id].lock);
	WriteLocker changedLocker(sSounds[id].changedLock);
	sSounds[id].used = false;
}


static status_t
get_next_card(int32* _id, display_audio_card* _card)
{
	for (int32 i = *_id < 0 ? 0 : *_id + 1; i < kMaxCards; i++) {
		ReadLocker locker(sCards[i].lock);
		if (!sCards[i].used)
			continue;
		*_id = i;
		*_card = sCards[i].card;
		return B_OK;
	}
	return B_ENTRY_NOT_FOUND;
}


/*!	Calls \a function with the place of the card, if it is there and awake. */
template<typename Function>
static status_t
with_card(int32 id, Function function)
{
	card_place* place = place_of(id);
	if (place == NULL)
		return B_BAD_VALUE;
	ReadLocker locker(place->lock);
	if (!place->used)
		return B_ENTRY_NOT_FOUND;
	return place->awake ? function(*place) : B_DEV_NOT_READY;
}


static status_t
get_power(int32 id)
{
	return with_card(id, [](card_place& place) {
		return place.hooks.get_power(place.cookie);
	});
}


static void
put_power(int32 id)
{
	// (also while it goes to sleep)
	card_place* place = place_of(id);
	if (place == NULL)
		return;
	ReadLocker locker(place->lock);
	if (place->used)
		place->hooks.put_power(place->cookie);
}


static status_t
wake_codec(int32 id, bool on)
{
	return with_card(id, [on](card_place& place) {
		if (place.hooks.wake_codec != NULL)
			place.hooks.wake_codec(place.cookie, on);
		return B_OK;
	});
}


static status_t
get_output(int32 id, uint32 output, display_audio_output* _output)
{
	card_place* place = place_of(id);
	if (place == NULL || _output == NULL || _output->size < sizeof(*_output))
		return B_BAD_VALUE;
	ReadLocker locker(place->lock);
	if (!place->used || output >= place->card.output_count)
		return B_ENTRY_NOT_FOUND;

	memset(_output, 0, sizeof(*_output));
	_output->size = sizeof(*_output);
	status_t status = place->hooks.get_output(place->cookie, output, _output);
	if (status == B_OK && _output->eld_size > sizeof(_output->eld))
		return B_BAD_DATA;
	return status;
}


static status_t
set_rate(int32 id, uint32 output, uint32 rate)
{
	return with_card(id, [=](card_place& place) {
		return place.hooks.set_rate != NULL
			? place.hooks.set_rate(place.cookie, output, rate) : B_OK;
	});
}


//	#pragma mark - module


static status_t
std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
			for (int32 i = 0; i < kMaxCards; i++)
				rw_lock_init(&sCards[i].lock, "display audio card");
			for (int32 i = 0; i < kMaxSounds; i++) {
				rw_lock_init(&sSounds[i].lock, "display audio sound");
				rw_lock_init(&sSounds[i].changedLock, "display audio changed");
			}
			return B_OK;

		case B_MODULE_UNINIT:
			for (int32 i = 0; i < kMaxCards; i++)
				rw_lock_destroy(&sCards[i].lock);
			for (int32 i = 0; i < kMaxSounds; i++) {
				rw_lock_destroy(&sSounds[i].changedLock);
				rw_lock_destroy(&sSounds[i].lock);
			}
			return B_OK;
	}
	return B_ERROR;
}


static display_audio_module_info sDisplayAudioModule = {
	{
		DISPLAY_AUDIO_MODULE_NAME,
		0,
		std_ops
	},

	register_card,
	unregister_card,
	output_changed,
	card_sleeps,
	card_wakes,

	register_sound,
	unregister_sound,
	get_next_card,
	get_power,
	put_power,
	wake_codec,
	get_output,
	set_rate,
};


module_info* modules[] = {
	(module_info*)&sDisplayAudioModule,
	NULL
};
