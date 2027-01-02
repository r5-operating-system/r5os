/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Sound outputs that are screens, over HDMI or DisplayPort. The contract with
	the graphics driver is in docs/HDMI-AUDIO.md.

	The codec that sends to the screens is a part of the graphics card. Each
	screen that takes sound is a device of its own, next to the one for the
	speakers, with its own stream. It is published while the screen is plugged
	in. The codec has power only while something plays, and forgets everything
	without it, so all of its settings are sent at each start.

	The sequence and the verbs are from the HD Audio specification 1.0a
	(section 7.3.3) and Intel's "Programmer's Reference Manual for the 2014-2015
	Intel Core Processors", volume 11, "Audio Programming Sequence".

	Locks, in this order: open_lock of the controller, which also guards the
	screens on it; sScreensLock for the list; verb_lock.
*/


#include "r5_hda_display.h"

#include <stdio.h>

#include <DisplayAudio.h>
#include <fs/devfs.h>
#include <kernel.h>
#include <util/AutoLock.h>

#include "driver.h"
#include "r5_hda_eld.h"
#include "r5_hda_screens.h"


#define LOG(a...)	dprintf("hda: screens: " a)


#define SCREEN_PATH_FORMAT	"audio/hmulti/hda/screen/%" B_PRIu32

// Bits of a vendor command of Intel's codecs: the third pin and converter.
#define VID_GET_INTEL_FEATURES		0xf8100
#define VID_SET_INTEL_FEATURES		0x78100
#define INTEL_FEATURE_ALL_PINS		0x01
// The codec's own node for it, where it has no node that says it is that
// (Haswell to Kaby Lake).
#define INTEL_VENDOR_NODE			0x08

#define INFOFRAME_BEST_EFFORT		0xc0

static const int32 kMaxGraphicsCards = 4;
static const uint32 kMaxOutputs = 16;
static const uint32 kMaxPublished = 16;
// 1 and 2 are the speakers and the microphone
static const uint32 kFirstStreamId = 3;
static const uint32 kFirstDescriptor = 1;
// A start that fails is tried again after 0.1 s, then 0.2 s and so on up to 5 s.
static const uint32 kMaxFailures = 10;
static const bigtime_t kFirstRetry = 100000;
static const bigtime_t kLastRetry = 5000000;


struct hda_screen {
	hda_screen*			next;
	int32				references;
	uint32				number;
	char				path[48];
	int32				card;
	uint32				output;
	hda_controller*		controller;
	hda_screen_offer	offer;
	bool				display_port;
	int32				opened;

	// under open_lock
	bool				gone;
	bool				quiet;
	bool				started;
		// has power, a stream and a place in the codec
	uint32				pin;
	uint32				converter;
		// places in hda_screens_codec
	uint32				descriptor;
	uint32				failures;
	bigtime_t			retry_time;
	hda_audio_group		group;
	hda_stream			stream;
};


static display_audio_module_info* sModule;
static int32 sSoundId = -1;
static sem_id sChangeSem = -1;
static thread_id sWorker = -1;
static int32 sQuit;
static mutex sScreensLock = MUTEX_INITIALIZER("hda screens");
static hda_screen* sScreens;
static uint32 sNextNumber;
// only for the worker
static hda_screen_place sPlaces[kMaxGraphicsCards][kMaxOutputs];


static void
put_screen(hda_screen* screen)
{
	if (atomic_add(&screen->references, -1) != 1)
		return;
	if (screen->stream.ready_sem > 0)
		delete_sem(screen->stream.ready_sem);
	free(screen->group.multi);
	free(screen);
}


static hda_bus_place
place_of(const hda_controller* controller)
{
	const pci_info& info = controller->pci_info;
	const hda_bus_place place
		= { info.vendor_id, info.bus, info.device, info.function };
	return place;
}


static hda_bus_place
place_of(const display_audio_card& card)
{
	const hda_bus_place place
		= { card.vendor, card.bus, card.slot, card.function };
	return place;
}


//	#pragma mark - codec


static status_t
send(hda_codec* codec, uint32 node, uint32 command, uint32 value)
{
	return hda_verb_write(codec, node, command, value);
}


static uint32
read(hda_codec* codec, uint32 node, uint32 command, uint32 value = 0)
{
	corb_t verb = MAKE_VERB(codec->addr, node, command, value);
	uint32 response = 0;
	return hda_send_verbs(codec, &verb, &response, 1) == B_OK ? response : 0;
}


//! Turns a part of the codec on and waits for it.
static void
turn_on(hda_codec* codec, uint32 node)
{
	send(codec, node, VID_SET_POWER_STATE, 0);
	for (int32 i = 0; i < 100; i++) {
		// (bits 4 to 7: the state it is in, 0 for on)
		if ((read(codec, node, VID_GET_POWER_STATE) & 0xf0) == 0)
			return;
		snooze(1000);
	}
	LOG("node %" B_PRIu32 " does not turn on\n", node);
}


static void
read_inputs(hda_codec* codec, hda_screen_pin& pin)
{
	const uint32 length
		= read(codec, pin.node, VID_GET_PARAMETER, PID_CONNECTION_LIST_LENGTH);
	const uint32 perEntry = (length & 0x80) != 0 ? 2 : 4;
	const uint32 bits = 32 / perEntry;
	const uint32 count = length & 0x7f;
	pin.input_count = 0;
	uint32 entries = 0;
	for (uint32 i = 0; i < count; i++) {
		if (i % perEntry == 0) {
			entries = read(codec, pin.node, VID_GET_CONNECTION_LIST_ENTRY, i);
		}
		const uint32 entry = (entries >> ((i % perEntry) * bits))
			& ((1u << bits) - 1);
		const uint32 range = 1u << (bits - 1);
		const uint32 last = entry & ~range;
		uint32 first = last;
		// (the top bit: all from the one before it up to this one)
		if ((entry & range) != 0 && pin.input_count > 0)
			first = pin.inputs[pin.input_count - 1] + 1;
		for (uint32 node = first; node <= last
				&& pin.input_count < kMaxScreenConverters; node++) {
			pin.inputs[pin.input_count++] = node;
		}
	}
}


/*!	Intel's codec shows only a part of itself until it is told to. It forgets
	that without power.
*/
static void
show_all_pins(hda_codec* codec, bool log)
{
	hda_screens_codec& parts = *codec->screens;
	const uint32 before
		= read(codec, parts.vendor_node, VID_GET_INTEL_FEATURES);
	uint32 after = before;
	if ((before & INTEL_FEATURE_ALL_PINS) == 0) {
		send(codec, parts.vendor_node, VID_SET_INTEL_FEATURES,
			(before & 0xff) | INTEL_FEATURE_ALL_PINS);
		after = read(codec, parts.vendor_node, VID_GET_INTEL_FEATURES);
	}
	if (log) {
		LOG("command 781h to node %" B_PRIu32 "%s: it was %#" B_PRIx32
			" and is %#" B_PRIx32 "\n", parts.vendor_node,
			parts.found_vendor_node ? "" : " (not in the list)", before, after);
	}
}


static uint32
widget_type(hda_codec* codec, uint32 node)
{
	return (read(codec, node, VID_GET_PARAMETER, PID_AUDIO_WIDGET_CAP)
		& AUDIO_CAP_TYPE_MASK) >> AUDIO_CAP_TYPE_SHIFT;
}


//! Finds the converters and the pins of the codec, which has power.
static status_t
read_parts(hda_codec* codec)
{
	hda_screens_codec& parts = *codec->screens;
	turn_on(codec, parts.group_node);

	uint32 nodes
		= read(codec, parts.group_node, VID_GET_PARAMETER, PID_SUB_NODE_COUNT);
	parts.vendor_node = INTEL_VENDOR_NODE;
	parts.found_vendor_node = false;
	for (uint32 i = 0; i < SUB_NODE_COUNT_TOTAL(nodes); i++) {
		const uint32 node = SUB_NODE_COUNT_START(nodes) + i;
		if (widget_type(codec, node) == WT_VENDOR_DEFINED) {
			parts.vendor_node = node;
			parts.found_vendor_node = true;
			break;
		}
	}
	show_all_pins(codec, true);

	nodes = read(codec, parts.group_node, VID_GET_PARAMETER,
		PID_SUB_NODE_COUNT);
	parts.pin_count = parts.converter_count = 0;
	for (uint32 i = 0; i < SUB_NODE_COUNT_TOTAL(nodes); i++) {
		const uint32 node = SUB_NODE_COUNT_START(nodes) + i;
		const uint32 capabilities
			= read(codec, node, VID_GET_PARAMETER, PID_AUDIO_WIDGET_CAP);
		const uint32 type = (capabilities & AUDIO_CAP_TYPE_MASK)
			>> AUDIO_CAP_TYPE_SHIFT;

		if (type == WT_AUDIO_OUTPUT && (capabilities & AUDIO_CAP_DIGITAL) != 0
			&& parts.converter_count < kMaxScreenConverters) {
			const uint32 place = parts.converter_count++;
			parts.converters[place] = node;
			status_t status = hda_get_stream_support(codec,
				(capabilities & AUDIO_CAP_FORMAT_OVERRIDE) != 0
					? node : parts.group_node,
				&parts.formats[place], &parts.rates[place]);
			if (status != B_OK) {
				LOG("converter %" B_PRIu32 " does not say what it plays: %s\n",
					node, strerror(status));
				return status;
			}
			LOG("converter %" B_PRIu32 ": capabilities %#" B_PRIx32 ", formats "
				"%#" B_PRIx32 ", rates %#" B_PRIx32 "\n", node, capabilities,
				parts.formats[place], parts.rates[place]);
		} else if (type == WT_PIN_COMPLEX && parts.pin_count < kMaxScreenPins) {
			const uint32 pinCapabilities
				= read(codec, node, VID_GET_PARAMETER, PID_PIN_CAP);
			if (!PIN_CAP_IS_HDMI(pinCapabilities)
				&& !PIN_CAP_IS_DP(pinCapabilities)) {
				continue;
			}
			hda_screen_pin& pin = parts.pins[parts.pin_count++];
			memset(&pin, 0, sizeof(pin));
			pin.node = node;
			read_inputs(codec, pin);
			LOG("pin %" B_PRIu32 ": capabilities %#" B_PRIx32 ", can use %"
				B_PRIu32 " converters, the first is %" B_PRIu32 ", configured "
				"as %#" B_PRIx32 "\n", node, pinCapabilities, pin.input_count,
				pin.input_count > 0 ? pin.inputs[0] : 0,
				read(codec, node, VID_GET_CONFIGURATION_DEFAULT));
		}
	}
	if (parts.pin_count == 0 || parts.converter_count == 0) {
		LOG("codec %u has %" B_PRIu32 " pins and %" B_PRIu32 " converters\n",
			codec->addr, parts.pin_count, parts.converter_count);
		return B_DEV_NOT_READY;
	}
	parts.known = true;
	return B_OK;
}


static bool
answers(hda_codec* codec)
{
	return read(codec, 0, VID_GET_PARAMETER, PID_VENDOR_ID)
		== (((uint32)codec->vendor_id << 16) | codec->product_id);
}


static hda_codec*
find_codec(hda_controller* controller)
{
	for (uint32 i = 0; i < HDA_MAX_CODECS; i++) {
		if (controller->codecs[i] != NULL
			&& controller->codecs[i]->screens != NULL) {
			return controller->codecs[i];
		}
	}
	return NULL;
}


/*!	The codec for the screens of this controller, which runs; the card has
	power. One that had none has to report itself first. The caller holds
	open_lock.
*/
static status_t
wake_codec(hda_controller* controller, int32 card, hda_codec** _codec)
{
	hda_codec* codec = find_codec(controller);
	if (codec == NULL || !answers(codec)) {
		sModule->wake_codec(card, true);
		uint16 reported = 0;
		for (int32 i = 0; i < 50 && reported == 0; i++) {
			snooze(2000);
			reported = controller->Read16(HDAC_STATE_STATUS);
		}
		sModule->wake_codec(card, false);
		LOG("the codec did not answer; reported after that: %#x\n", reported);
		controller->Write16(HDAC_STATE_STATUS, reported);
		for (uint32 i = 0; i < HDA_MAX_CODECS && codec == NULL; i++) {
			if ((reported & (1 << i)) != 0 && controller->codecs[i] == NULL)
				hda_codec_new(controller, i);
		}
		codec = find_codec(controller);
		if (codec == NULL || !answers(codec))
			return B_DEV_NOT_READY;
	}
	if (!codec->screens->known) {
		status_t status = read_parts(codec);
		if (status != B_OK)
			return status;
	}
	*_codec = codec;
	return B_OK;
}


//	#pragma mark - playing


/*!	The caller holds open_lock, and the codec has power. */
static void
silence_converter(hda_codec* codec, uint32 converter, uint32 pin)
{
	send(codec, converter, VID_SET_CONVERTER_STREAM_CHANNEL, 0);
	send(codec, pin, VID_SET_DATA_ISLAND_PACKET_INDEX, 0);
	send(codec, pin, VID_SET_DATA_ISLAND_PACKET_XMITCTRL, 0);
	send(codec, converter, VID_SET_DIGITAL_CONVERTER_CONTROL1, 0);
	send(codec, pin, VID_SET_PIN_WIDGET_CONTROL, 0);
}


static void
set_controller_stream(hda_screen* screen, hda_stream* stream)
{
	hda_controller* controller = screen->controller;
	InterruptsSpinLocker locker(controller->interrupt_lock);
	controller->streams[controller->num_input_streams + screen->descriptor]
		= stream;
}


/*!	Lets the program that waits for a buffer go on, also one that starts to wait
	only after this. What it finds then is that the screen does not play. The
	next start takes away what nobody waited for.
*/
static void
release_waiting(hda_screen* screen)
{
	int32 count;
	if (get_sem_count(screen->stream.ready_sem, &count) == B_OK && count <= 0)
		release_sem_etc(screen->stream.ready_sem, 1 - count, 0);
}


//! The caller holds open_lock.
static void
stop_screen(hda_screen* screen)
{
	if (!screen->started)
		return;
	hda_controller* controller = screen->controller;
	bool stopped = true;
	if (atomic_get(&controller->power) == HDA_AWAKE) {
		if (hda_stream_halt(&screen->stream) != B_OK) {
			// The controller may still read them, and this place is lost until it
			// is set up again.
			LOG("\"%s\" does not stop\n", screen->offer.name);
			hda_stream_leave_buffers(&screen->stream);
			stopped = false;
		}
		hda_codec* codec = screen->group.codec;
		hda_screens_codec& parts = *codec->screens;
		const uint32 converter = parts.converters[screen->converter];
		const uint32 pin = parts.pins[screen->pin].node;
		silence_converter(codec, converter, pin);
		send(codec, converter, VID_SET_POWER_STATE, 3);
		send(codec, pin, VID_SET_POWER_STATE, 3);
	}
	screen->stream.running = false;
	set_controller_stream(screen, NULL);
	screen->group.codec->screens->pins[screen->pin].used = false;
	screen->group.codec->screens->used_converters
		&= ~(1u << screen->converter);
	if (stopped)
		controller->used_descriptors &= ~(1u << screen->descriptor);
	screen->started = false;
	sModule->put_power(screen->card);
	release_waiting(screen);
}


/*!	Gives the screen a pin and a converter. The pins are looked at each time:
	which one a screen has can differ from one plugging to the next.
*/
static status_t
choose_parts(hda_screen* screen, uint32* _input)
{
	hda_codec* codec = screen->group.codec;
	hda_screens_codec& parts = *codec->screens;

	for (uint32 i = 0; i < parts.pin_count; i++) {
		hda_screen_pin& pin = parts.pins[i];
		const uint32 sense = read(codec, pin.node, VID_GET_PINSENSE);
		pin.present = (sense & PIN_SENSE_PRESENCE_DETECT) != 0;
		LOG("pin %" B_PRIu32 ": sense %#" B_PRIx32 ", screen %s, ELD %s%s\n",
			pin.node, sense, pin.present ? "yes" : "no",
			(sense & PIN_SENSE_ELD_VALID) != 0 ? "yes" : "no",
			pin.used ? ", plays already" : "");
	}

	uint32 rank = 0;
	{
		MutexLocker locker(sScreensLock);
		for (hda_screen* other = sScreens; other != NULL; other = other->next) {
			if (other->card == screen->card && other->output < screen->output
				&& !other->quiet) {
				rank++;
			}
		}
	}
	bool sure;
	const int32 pin = r5_hda_choose_pin(parts.pins, parts.pin_count,
		screen->output, rank, &sure);
	if (pin < 0) {
		LOG("no pin for output %" B_PRIu32 "\n", screen->output);
		return B_BUSY;
	}
	if (!sure) {
		LOG("pin %" B_PRIu32 " for output %" B_PRIu32 " is a guess: the codec "
			"does not tell which one it is\n", parts.pins[pin].node,
			screen->output);
	}
	const int32 converter = r5_hda_choose_converter(parts.pins[pin],
		parts.converters, parts.converter_count, parts.used_converters, _input);
	if (converter < 0) {
		LOG("no converter for pin %" B_PRIu32 "\n", parts.pins[pin].node);
		return B_BUSY;
	}
	screen->pin = pin;
	screen->converter = converter;
	return B_OK;
}


//! Everything that the codec has to know, in the order of Intel's manual.
static status_t
program_codec(hda_screen* screen, uint32 input)
{
	hda_codec* codec = screen->group.codec;
	hda_screens_codec& parts = *codec->screens;
	const uint32 pin = parts.pins[screen->pin].node;
	const uint32 converter = parts.converters[screen->converter];

	turn_on(codec, converter);
	turn_on(codec, pin);
	silence_converter(codec, converter, pin);

	// A pin that nobody uses can have the same converter.
	for (uint32 i = 0; i < parts.pin_count; i++) {
		if (!parts.pins[i].used && i != screen->pin) {
			send(codec, parts.pins[i].node, VID_SET_PIN_WIDGET_CONTROL, 0);
		}
	}

	if (parts.pins[screen->pin].input_count > 1)
		send(codec, pin, VID_SET_CONNECTION_SELECT, input);
	if ((read(codec, pin, VID_GET_PARAMETER, PID_AUDIO_WIDGET_CAP)
			& AUDIO_CAP_OUTPUT_AMPLIFIER) != 0) {
		send(codec, pin, VID_SET_AMPLIFIER_GAIN_MUTE, AMP_SET_OUTPUT
			| AMP_SET_LEFT_CHANNEL | AMP_SET_RIGHT_CHANNEL);
	}

	send(codec, converter, VID_SET_CONVERTER_FORMAT, screen->stream.format);
	send(codec, converter, VID_SET_CONVERTER_CHANNEL_COUNT, 2 - 1);
	send(codec, converter, VID_SET_CONVERTER_STREAM_CHANNEL,
		screen->stream.id << 4);

	uint8 frame[kHdaInfoframeSize];
	r5_hda_infoframe(screen->display_port, frame);
	for (uint32 i = 0; i < sizeof(frame); i++) {
		send(codec, pin, VID_SET_DATA_ISLAND_PACKET_INDEX, i);
		send(codec, pin, VID_SET_DATA_ISLAND_PACKET_DATA, frame[i]);
	}
	send(codec, pin, VID_SET_DATA_ISLAND_PACKET_INDEX, 0);
	send(codec, pin, VID_SET_DATA_ISLAND_PACKET_XMITCTRL,
		INFOFRAME_BEST_EFFORT);
	for (uint32 slot = 0; slot < 8; slot++) {
		send(codec, pin, VID_SET_ASP_CHANNEL_MAPPING,
			r5_hda_channel_slot(slot));
	}

	send(codec, converter, VID_SET_DIGITAL_CONVERTER_CONTROL1,
		DIGITAL_CONVERTER_DIGEN);
	// (the last one says whether it still answers)
	return send(codec, pin, VID_SET_PIN_WIDGET_CONTROL, PIN_ENABLE_OUTPUT);
}


//! The caller holds open_lock.
static status_t
start_screen(hda_screen* screen)
{
	if (screen->started)
		return B_OK;
	hda_controller* controller = screen->controller;
	if (screen->gone || screen->quiet
		|| atomic_get(&controller->power) != HDA_AWAKE) {
		return B_DEV_NOT_READY;
	}
	if (screen->stream.buffer_area < 0)
		return B_NO_INIT;

	uint32 descriptor = kFirstDescriptor;
	while ((controller->used_descriptors & (1u << descriptor)) != 0)
		descriptor++;
	if (descriptor >= controller->num_output_streams
		|| controller->num_input_streams + descriptor >= HDA_MAX_STREAMS
		|| kFirstStreamId + descriptor - kFirstDescriptor > 15) {
		return B_BUSY;
	}

	status_t status = sModule->get_power(screen->card);
	if (status != B_OK)
		return status;

	uint32 input = 0;
	hda_codec* codec;
	status = wake_codec(controller, screen->card, &codec);
	if (status == B_OK) {
		screen->group.codec = codec;
		turn_on(codec, codec->screens->group_node);
		show_all_pins(codec, false);
		status = choose_parts(screen, &input);
	}
	if (status != B_OK) {
		sModule->put_power(screen->card);
		return status;
	}

	hda_stream& stream = screen->stream;
	screen->descriptor = descriptor;
	stream.id = kFirstStreamId + descriptor - kFirstDescriptor;
	stream.offset = (controller->num_input_streams + descriptor)
		* HDAC_STREAM_SIZE;
	stream.buffer_cycle = 0;
	stream.incorrect_position_count = 0;
	controller->used_descriptors |= 1u << descriptor;
	hda_screens_codec& parts = *codec->screens;
	parts.pins[screen->pin].used = true;
	parts.used_converters |= 1u << screen->converter;
	screen->started = true;
	set_controller_stream(screen, &stream);

	status = hda_stream_prepare(&stream);
	if (status == B_OK)
		status = program_codec(screen, input);
	if (status == B_OK) {
		status = sModule->set_rate(screen->card, screen->output, stream.rate);
		if (status == B_ERROR) {
			// It keeps the clock that the card works out by itself.
			LOG("the card did not take the rate\n");
			status = B_OK;
		}
	}
	if (status == B_OK) {
		while (acquire_sem_etc(stream.ready_sem, 1, B_RELATIVE_TIMEOUT, 0)
				== B_OK) {
		}
		status = hda_stream_start(controller, &stream);
	}
	LOG("\"%s\", output %" B_PRIu32 ": pin %" B_PRIu32 ", converter %" B_PRIu32
		", stream %" B_PRIu32 ", %" B_PRIu32 " Hz, %" B_PRIu32 " bit, %s: %s\n",
		screen->offer.name, screen->output, parts.pins[screen->pin].node,
		parts.converters[screen->converter], stream.id, stream.rate, stream.bps,
		screen->display_port ? "DisplayPort" : "HDMI", strerror(status));
	if (status != B_OK)
		stop_screen(screen);
	return status;
}


//! Something is different now: a start can work that failed before.
static void
forget_failures(hda_screen* screen)
{
	screen->failures = 0;
	screen->retry_time = 0;
}


/*!	Media asks 50 times a second. One that fails gets more time in between, and
	then waits until something changes. The caller holds open_lock.
*/
static status_t
try_to_start(hda_screen* screen)
{
	if (!screen->started && (screen->failures >= kMaxFailures
			|| system_time() < screen->retry_time)) {
		return B_DEV_NOT_READY;
	}
	const bool resting = screen->gone || screen->quiet
		|| atomic_get(&screen->controller->power) != HDA_AWAKE;
	status_t status = start_screen(screen);
	if (status == B_OK) {
		forget_failures(screen);
	} else if (!resting) {
		const bigtime_t wait = kFirstRetry << screen->failures;
		screen->retry_time = system_time()
			+ (wait < kLastRetry ? wait : kLastRetry);
		if (++screen->failures == kMaxFailures) {
			LOG("\"%s\" does not start: %s. Not tried again until something "
				"changes\n", screen->offer.name, strerror(status));
		}
	}
	return status;
}


//! As buffer_exchange() of the speakers, with a screen that can go away.
static status_t
exchange(hda_screen* screen, multi_buffer_info* data)
{
	multi_buffer_info info;
	if (!IS_USER_ADDRESS(data)
		|| user_memcpy(&info, data, sizeof(info)) != B_OK) {
		return B_BAD_ADDRESS;
	}

	hda_stream& stream = screen->stream;
	{
		MutexLocker locker(screen->controller->open_lock);
		status_t status = try_to_start(screen);
		if (status != B_OK)
			return status;
	}

	status_t status = acquire_sem_etc(stream.ready_sem, 1, B_CAN_INTERRUPT, 0);
	if (status != B_OK)
		return status;

	{
		InterruptsSpinLocker locker(stream.lock);
		if (!stream.running)
			return B_DEV_NOT_READY;
		info.playback_buffer_cycle = stream.buffer_cycle % stream.num_buffers;
		info.played_real_time = stream.real_time;
		info.played_frames_count = stream.frames_count;
	}
	return user_memcpy(data, &info, sizeof(info)) == B_OK
		? B_OK : B_BAD_ADDRESS;
}


//	#pragma mark - device hooks


static status_t
screen_open(const char* name, uint32 flags, void** _cookie)
{
	hda_screen* screen;
	{
		MutexLocker locker(sScreensLock);
		screen = sScreens;
		while (screen != NULL && strcmp(screen->path, name) != 0)
			screen = screen->next;
		if (screen == NULL)
			return B_ENTRY_NOT_FOUND;
		if (atomic_get_and_set(&screen->opened, 1) != 0)
			return B_BUSY;
		atomic_add(&screen->references, 1);
	}

	hda_controller* controller = screen->controller;
	{
		MutexLocker locker(controller->open_lock);
		status_t status = screen->gone
			? B_DEV_NOT_READY : hda_hw_use(controller);
		if (status != B_OK) {
			locker.Unlock();
			atomic_set(&screen->opened, 0);
			put_screen(screen);
			return status;
		}
	}
	get_settings_from_file();
	*_cookie = screen;
	return B_OK;
}


static status_t
screen_close(void* cookie)
{
	hda_screen* screen = (hda_screen*)cookie;
	MutexLocker locker(screen->controller->open_lock);
	stop_screen(screen);
	release_waiting(screen);
	return B_OK;
}


static status_t
screen_free(void* cookie)
{
	hda_screen* screen = (hda_screen*)cookie;
	{
		MutexLocker locker(screen->controller->open_lock);
		stop_screen(screen);
		hda_stream_free_buffers(&screen->stream);
		screen->group.codec = NULL;
		hda_hw_unuse(screen->controller);
	}
	atomic_set(&screen->opened, 0);
	put_screen(screen);
	return B_OK;
}


static status_t
screen_control(void* cookie, uint32 op, void* arg, size_t length)
{
	hda_screen* screen = (hda_screen*)cookie;
	if (op == B_MULTI_BUFFER_EXCHANGE)
		return exchange(screen, (multi_buffer_info*)arg);

	MutexLocker locker(screen->controller->open_lock);
	switch (op) {
		case B_MULTI_BUFFER_FORCE_STOP:
			stop_screen(screen);
			return B_OK;

		case B_MULTI_SET_GLOBAL_FORMAT:
		case B_MULTI_GET_BUFFERS:
			stop_screen(screen);
			forget_failures(screen);
			break;
	}
	return multi_audio_group_control(&screen->group, op, arg, length);
}


static status_t
screen_read(void* cookie, off_t position, void* buffer, size_t* _length)
{
	*_length = 0;
	return B_IO_ERROR;
}


static status_t
screen_write(void* cookie, off_t position, const void* buffer, size_t* _length)
{
	*_length = 0;
	return B_IO_ERROR;
}


static device_hooks sScreenHooks = {
	screen_open,
	screen_close,
	screen_free,
	screen_control,
	screen_read,
	screen_write
};


//	#pragma mark - screens that come and go


/*!	Looks for the controller that sends to this card, and for what its codec
	can play.
*/
static hda_controller*
find_controller(int32 card, const display_audio_card& info, uint32* _rates,
	uint32* _formats)
{
	for (uint32 i = 0; i < gNumCards; i++) {
		hda_controller* controller = &gCards[i];
		if (!r5_hda_belongs_to(place_of(controller), place_of(info)))
			continue;

		MutexLocker locker(controller->open_lock);
		if (hda_hw_use(controller) != B_OK)
			continue;
		hda_codec* codec = NULL;
		status_t status = B_DEV_NOT_READY;
		if (atomic_get(&controller->power) == HDA_AWAKE)
			status = sModule->get_power(card);
		if (status == B_OK) {
			status = wake_codec(controller, card, &codec);
			if (status == B_OK) {
				*_rates = codec->screens->rates[0];
				*_formats = codec->screens->formats[0];
			}
			sModule->put_power(card);
		}
		hda_hw_unuse(controller);
		if (status == B_OK)
			return controller;
		LOG("controller %" B_PRIu32 " has no codec for \"%s\": %s\n", i,
			info.name, strerror(status));
	}
	return NULL;
}


static status_t
add_screen(int32 card, const display_audio_card& info, uint32 output,
	const hda_eld& eld)
{
	uint32 rates, formats;
	hda_controller* controller = find_controller(card, info, &rates, &formats);
	if (controller == NULL)
		return B_DEV_NOT_READY;

	hda_screen* screen = (hda_screen*)calloc(1, sizeof(hda_screen));
	if (screen == NULL)
		return B_NO_MEMORY;
	screen->references = 1;
	screen->card = card;
	screen->output = output;
	screen->controller = controller;
	screen->display_port = eld.display_port;
	strlcpy(screen->offer.name, eld.name, sizeof(screen->offer.name));
	r5_hda_offer(eld, rates, formats, &screen->offer.rates,
		&screen->offer.formats);
	screen->group.playback_stream = &screen->stream;
	screen->group.offer = &screen->offer;
	screen->group.multi = (hda_multi*)calloc(1, sizeof(hda_multi));
	hda_stream& stream = screen->stream;
	stream.type = STREAM_PLAYBACK;
	stream.controller = controller;
	stream.buffer_area = B_ERROR;
	stream.buffer_descriptors_area = B_ERROR;
	stream.use_dma_position = true;
	stream.num_channels = 2;
	stream.ready_sem = create_sem(0, "hda screen buffer");
	B_INITIALIZE_SPINLOCK(&stream.lock);
	if (screen->group.multi == NULL || stream.ready_sem < 0) {
		put_screen(screen);
		return B_NO_MEMORY;
	}
	screen->group.multi->group = &screen->group;
	stream.sample_rate = r5_hda_choose(screen->offer.rates, 0);
	stream.sample_format = r5_hda_choose(screen->offer.formats, 0);
	if (stream.sample_rate == 0 || stream.sample_format == 0) {
		LOG("\"%s\" and the codec have no sound in common\n", eld.name);
		put_screen(screen);
		return B_NOT_SUPPORTED;
	}

	MutexLocker locker(sScreensLock);
	r5_hda_unique_name(screen->offer.name, [](const char* name) {
		if (strcmp(name, "HD Audio") == 0)
			return true;
		for (hda_screen* other = sScreens; other != NULL; other = other->next) {
			if (strcmp(other->offer.name, name) == 0)
				return true;
		}
		return false;
	});
	// A number is not used twice: a program can still have the old device open.
	screen->number = sNextNumber++;
	snprintf(screen->path, sizeof(screen->path), SCREEN_PATH_FORMAT,
		screen->number);
	screen->next = sScreens;
	sScreens = screen;
	LOG("output %" B_PRIu32 " of \"%s\" is a screen with sound over %s: %s, "
		"rates %#" B_PRIx32 ", formats %#" B_PRIx32 "\n", output, info.name,
		eld.display_port ? "DisplayPort" : "HDMI", screen->path,
		screen->offer.rates, screen->offer.formats);
	return B_OK;
}


/*!	The screen on this output, with a reference. Only the worker takes one out
	of the list.
*/
static hda_screen*
get_screen(int32 card, uint32 output)
{
	MutexLocker locker(sScreensLock);
	for (hda_screen* screen = sScreens; screen != NULL; screen = screen->next) {
		if (screen->card == card && screen->output == output) {
			atomic_add(&screen->references, 1);
			return screen;
		}
	}
	return NULL;
}


static void
set_quiet(int32 card, uint32 output, bool quiet)
{
	hda_screen* screen = get_screen(card, output);
	if (screen == NULL)
		return;
	{
		MutexLocker locker(screen->controller->open_lock);
		// (also when it comes back: what played before is not connected now)
		stop_screen(screen);
		forget_failures(screen);
		screen->quiet = quiet;
	}
	put_screen(screen);
}


static void
remove_screen(int32 card, uint32 output)
{
	hda_screen* screen = get_screen(card, output);
	if (screen == NULL)
		return;
	{
		MutexLocker locker(screen->controller->open_lock);
		screen->gone = true;
		stop_screen(screen);
	}
	{
		MutexLocker locker(sScreensLock);
		hda_screen** link = &sScreens;
		while (*link != screen)
			link = &(*link)->next;
		*link = screen->next;
	}
	LOG("the screen on output %" B_PRIu32 " is gone: %s\n", output,
		screen->path);
	put_screen(screen);
	// the one of the list
	put_screen(screen);
}


/*!	Returns whether devices came or went. \a _again is set for a screen that could
	not be added now.
*/
static bool
look_at_output(int32 card, const display_audio_card* info, uint32 output,
	bool* _again)
{
	hda_screen_report report;
	memset(&report, 0, sizeof(report));
	hda_eld eld = {};
	display_audio_output state;
	memset(&state, 0, sizeof(state));
	state.size = sizeof(state);
	if (info != NULL && output < info->output_count
		&& sModule->get_output(card, output, &state) == B_OK) {
		report.connected = state.connected;
		report.changes = state.changes;
		if (state.sends_sound) {
			report.sends_sound = r5_hda_parse_eld(state.eld, state.eld_size,
				&eld);
			report.eld_size = state.eld_size;
			memcpy(report.eld, state.eld, state.eld_size);
			if (!report.sends_sound) {
				LOG("output %" B_PRIu32 ": an ELD of %u bytes that says no "
					"sound\n", output, state.eld_size);
			}
		}
	}

	hda_screen_place& place = sPlaces[card][output];
	switch (place.Update(report)) {
		case HDA_SCREEN_NOTHING:
			return false;

		case HDA_SCREEN_IS_REPLACED:
			remove_screen(card, output);
			// supposed to fall through
		case HDA_SCREEN_APPEARS:
		{
			status_t status = add_screen(card, *info, output, eld);
			if (status != B_OK) {
				place.state = HDA_SCREEN_ABSENT;
				if (status != B_NOT_SUPPORTED)
					*_again = true;
			}
			return true;
		}

		case HDA_SCREEN_RESTS:
			set_quiet(card, output, true);
			return false;

		case HDA_SCREEN_RETURNS:
		case HDA_SCREEN_RESTARTS:
			set_quiet(card, output, false);
			return false;

		case HDA_SCREEN_GOES:
			remove_screen(card, output);
			return true;
	}
	return false;
}


static status_t
worker(void* /*data*/)
{
	bool again = false;
	uint32 retries = 0;
	while (atomic_get(&sQuit) == 0) {
		// After a change, a screen that cannot be added gets five more tries.
		const bool retry = again && retries < 5;
		status_t status = acquire_sem_etc(sChangeSem, 1,
			retry ? B_RELATIVE_TIMEOUT : 0, 1000000);
		if (status == B_OK)
			retries = 0;
		else if (retry && status == B_TIMED_OUT)
			retries++;
		else if (status != B_INTERRUPTED)
			break;
		if (atomic_get(&sQuit) != 0)
			break;
		again = false;
		// What changed before this is seen now.
		while (acquire_sem_etc(sChangeSem, 1, B_RELATIVE_TIMEOUT, 0) == B_OK) {
		}

		display_audio_card infos[kMaxGraphicsCards];
		bool there[kMaxGraphicsCards] = {};
		display_audio_card info;
		for (int32 id = -1; sModule->get_next_card(&id, &info) == B_OK;) {
			if (id < kMaxGraphicsCards) {
				infos[id] = info;
				there[id] = true;
			}
		}

		bool changed = false;
		for (int32 card = 0; card < kMaxGraphicsCards; card++) {
			for (uint32 output = 0; output < kMaxOutputs; output++) {
				if (look_at_output(card, there[card] ? &infos[card] : NULL,
						output, &again)) {
					changed = true;
				}
			}
		}
		// (no lock is held: it asks for the list)
		if (changed)
			devfs_rescan_driver("hda");
	}
	return B_OK;
}


//	#pragma mark - what the graphics driver says


static void
something_changed(void* /*cookie*/, int32 /*card*/)
{
	release_sem_etc(sChangeSem, 1, B_DO_NOT_RESCHEDULE);
}


//! Stops what plays on the \a card, or with -1 on any.
static void
stop_screens(hda_controller* controller, int32 card)
{
	MutexLocker locker(sScreensLock);
	for (hda_screen* screen = sScreens; screen != NULL; screen = screen->next) {
		if (screen->controller == controller
			&& (card < 0 || screen->card == card)) {
			stop_screen(screen);
			forget_failures(screen);
		}
	}
}


static void
card_sleeps(void* /*cookie*/, int32 card)
{
	for (uint32 i = 0; i < gNumCards; i++) {
		MutexLocker locker(gCards[i].open_lock);
		stop_screens(&gCards[i], card);
	}
}


static void
card_wakes(void* /*cookie*/, int32 /*card*/)
{
	hda_display_look();
}


static const display_audio_sound_hooks kSoundHooks = {
	sizeof(display_audio_sound_hooks),
	something_changed,
	card_sleeps,
	card_wakes
};


//	#pragma mark - for the rest of the driver


void
hda_display_init()
{
	if (get_module(DISPLAY_AUDIO_MODULE_NAME, (module_info**)&sModule)
			!= B_OK) {
		sModule = NULL;
		LOG("no %s\n", DISPLAY_AUDIO_MODULE_NAME);
		return;
	}
	atomic_set(&sQuit, 0);
	sChangeSem = create_sem(1, "hda screens changed");
	sWorker = sChangeSem < 0 ? sChangeSem : spawn_kernel_thread(&worker,
		"hda screens", B_NORMAL_PRIORITY, NULL);
	if (sWorker < 0 || sModule->register_sound(&kSoundHooks, NULL, &sSoundId)
			!= B_OK) {
		LOG("cannot look for screens\n");
		hda_display_uninit();
		return;
	}
	resume_thread(sWorker);
}


/*!	Not reached while the driver runs: it stays in memory (r5_driver_stays).
	The worker could be waiting for the lock that the caller holds.
*/
void
hda_display_uninit()
{
	if (sModule == NULL)
		return;
	if (sSoundId >= 0)
		sModule->unregister_sound(sSoundId);
	sSoundId = -1;
	atomic_set(&sQuit, 1);
	if (sChangeSem >= 0)
		delete_sem(sChangeSem);
	sChangeSem = -1;
	if (sWorker >= 0) {
		status_t result;
		wait_for_thread(sWorker, &result);
	}
	sWorker = -1;
	put_module(DISPLAY_AUDIO_MODULE_NAME);
	sModule = NULL;
}


uint32
hda_display_publish(const char** list, uint32 space)
{
	// The caller copies them before it asks again.
	static char sPaths[kMaxPublished][sizeof(hda_screen::path)];

	MutexLocker locker(sScreensLock);
	uint32 count = 0;
	for (hda_screen* screen = sScreens; screen != NULL && count < space
			&& count < kMaxPublished; screen = screen->next) {
		strcpy(sPaths[count], screen->path);
		list[count] = sPaths[count];
		count++;
	}
	return count;
}


device_hooks*
hda_display_find_device(const char* name)
{
	static const char kPrefix[] = "audio/hmulti/hda/screen/";
	return strncmp(name, kPrefix, sizeof(kPrefix) - 1) == 0
		? &sScreenHooks : NULL;
}


static int32
card_of(hda_controller* controller)
{
	if (sModule == NULL)
		return -1;
	display_audio_card info;
	for (int32 id = -1; sModule->get_next_card(&id, &info) == B_OK;) {
		if (r5_hda_belongs_to(place_of(controller), place_of(info)))
			return id;
	}
	return -1;
}


bool
hda_display_has_card(hda_controller* controller)
{
	return card_of(controller) >= 0;
}


bool
hda_display_is_codec(const hda_codec* codec)
{
	// Intel makes no other codecs.
	return sModule != NULL && codec->vendor_id == 0x8086;
}


int32
hda_display_hold(hda_controller* controller)
{
	const int32 card = card_of(controller);
	if (card < 0 || sModule->get_power(card) != B_OK)
		return -1;
	sModule->wake_codec(card, true);
	return card;
}


void
hda_display_release(int32 card)
{
	if (card < 0)
		return;
	sModule->wake_codec(card, false);
	sModule->put_power(card);
}


void
hda_display_suspend(hda_controller* controller)
{
	stop_screens(controller, -1);
}


void
hda_display_look()
{
	if (sChangeSem >= 0)
		release_sem_etc(sChangeSem, 1, B_DO_NOT_RESCHEDULE);
}
