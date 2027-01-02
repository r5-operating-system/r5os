// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Sound over HDMI and DisplayPort without hardware: what an ELD says, the
// order of the channels, the infoframe, screens that come and go, also while
// they play, which pin and converter they get, and the module between the
// graphics driver and the HD Audio driver, with its real source.
// scripts/test-hda-screens.sh runs it. What a codec does with the commands, and
// whether it can be heard, only a computer with a screen shows.

#include <array>
#include <atomic>

#include <KernelExport.h>
#include <DisplayAudio.h>

#include "r5_hda_eld.h"
#include "r5_hda_screens.h"


extern module_info* modules[];

static int sFailures;

#define CHECK(ok) \
	do { \
		if (!(ok)) { \
			printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #ok); \
			sFailures++; \
		} \
	} while (false)


//	#pragma mark - ELD


struct eld_bytes {
	uint8	data[128];
	uint32	size;
};


static eld_bytes
make_eld(const char* name, bool displayPort,
	std::initializer_list<std::array<uint8, 3>> sounds)
{
	eld_bytes eld = {};
	const uint32 length = strlen(name);
	eld.data[0] = 2 << 3;
	eld.data[4] = (3 << 5) | length;
	eld.data[5] = (sounds.size() << 4) | (displayPort ? 1 << 2 : 0);
	memcpy(eld.data + 20, name, length);
	uint32 at = 20 + length;
	for (const std::array<uint8, 3>& sound : sounds) {
		memcpy(eld.data + at, sound.data(), 3);
		at += 3;
	}
	eld.size = (at + 3) & ~3u;
	eld.data[2] = (eld.size - 4) / 4;
	return eld;
}


static void
test_eld()
{
	hda_eld eld;
	// stereo PCM up to 48 kHz, 16, 20 and 24 bit, and six channels at 96 kHz
	eld_bytes bytes = make_eld("Living Room", false,
		{ { 0x09, 0x07, 0x07 }, { 0x0d, 0x1f, 0x01 } });
	CHECK(r5_hda_parse_eld(bytes.data, bytes.size, &eld));
	CHECK(strcmp(eld.name, "Living Room") == 0 && !eld.display_port);
	CHECK(eld.rates == (B_SR_32000 | B_SR_44100 | B_SR_48000 | B_SR_88200
		| B_SR_96000));
	CHECK(eld.formats == (B_FMT_16BIT | B_FMT_20BIT | B_FMT_24BIT));

	uint32 rates, formats;
	r5_hda_offer(eld, ~0u, B_FMT_16BIT | B_FMT_24BIT | B_FMT_32BIT, &rates,
		&formats);
	CHECK(rates == (B_SR_44100 | B_SR_48000));
	CHECK(formats == (B_FMT_16BIT | B_FMT_24BIT));
	CHECK(r5_hda_choose(rates, B_SR_44100) == B_SR_44100);
	CHECK(r5_hda_choose(rates, B_SR_192000) == B_SR_48000);
	CHECK(r5_hda_choose(rates, B_SR_44100 | B_SR_48000) == B_SR_48000);
	CHECK(r5_hda_choose(rates, 0) == B_SR_48000);
	CHECK(r5_hda_choose(0, B_SR_48000) == 0);

	// only AC-3: the three rates that each screen takes
	bytes = make_eld("", true, { { 0x15, 0x04, 0x50 } });
	CHECK(r5_hda_parse_eld(bytes.data, bytes.size, &eld));
	CHECK(eld.display_port && strcmp(eld.name, "DisplayPort") == 0);
	CHECK(eld.rates == (B_SR_32000 | B_SR_44100 | B_SR_48000)
		&& eld.formats == B_FMT_16BIT);

	// a name that is not text, one of only spaces, and the longest
	bytes = make_eld("  A\x01\x80 B  \n!", false, { { 0x09, 0x07, 0x01 } });
	CHECK(r5_hda_parse_eld(bytes.data, bytes.size, &eld));
	CHECK(strcmp(eld.name, "A B") == 0);
	bytes = make_eld("    ", false, { { 0x09, 0x07, 0x01 } });
	CHECK(r5_hda_parse_eld(bytes.data, bytes.size, &eld));
	CHECK(strcmp(eld.name, "HDMI") == 0);
	bytes = make_eld("1234567890123456", false, { { 0x09, 0x07, 0x01 } });
	CHECK(r5_hda_parse_eld(bytes.data, bytes.size, &eld));
	CHECK(strcmp(eld.name, "1234567890123456") == 0);

	// what is cut off, too long for itself, or of another version
	for (uint32 size = 0; size < 39; size++) {
		std::unique_ptr<uint8[]> exact(new uint8[size + 1]);
		memcpy(exact.get(), bytes.data, size);
		CHECK(!r5_hda_parse_eld(exact.get(), size, &eld));
	}
	eld_bytes wrong = bytes;
	wrong.data[4] = 17;
	CHECK(!r5_hda_parse_eld(wrong.data, sizeof(wrong.data), &eld));
	wrong = bytes;
	wrong.data[0] = 1 << 3;
	CHECK(!r5_hda_parse_eld(wrong.data, wrong.size, &eld));
	wrong = bytes;
	wrong.data[5] |= 2 << 2;
	CHECK(!r5_hda_parse_eld(wrong.data, wrong.size, &eld));
}


//	#pragma mark - infoframe and channels


static void
test_frames()
{
	uint8 frame[kHdaInfoframeSize];
	r5_hda_infoframe(false, frame);
	uint8 sum = 0;
	for (uint8 byte : frame)
		sum += byte;
	// type, version, length, checksum, two channels, front left and right
	CHECK(frame[0] == 0x84 && frame[1] == 1 && frame[2] == 10);
	CHECK(sum == 0 && frame[3] == 0x70);
	CHECK(frame[4] == 1 && frame[5] == 0 && frame[7] == 0);

	r5_hda_infoframe(true, frame);
	CHECK(frame[0] == 0x84 && frame[1] == 0x1b && frame[2] == 0x44);
	CHECK(frame[3] == 1 && frame[4] == 0 && frame[6] == 0);

	static const uint8 kSlots[]
		= { 0x00, 0x11, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7 };
	for (uint32 slot = 0; slot < 8; slot++)
		CHECK(r5_hda_channel_slot(slot) == kSlots[slot]);
}


//	#pragma mark - screens that come and go


static hda_screen_report
report_of(bool connected, bool sends, uint32 changes, const eld_bytes& eld)
{
	hda_screen_report report = {};
	report.connected = connected;
	report.sends_sound = sends;
	report.changes = changes;
	if (sends) {
		report.eld_size = eld.size;
		memcpy(report.eld, eld.data, eld.size);
	}
	return report;
}


static void
test_places()
{
	const eld_bytes one = make_eld("One", false, { { 0x09, 0x07, 0x01 } });
	const eld_bytes two = make_eld("Two", false, { { 0x09, 0x07, 0x01 } });
	hda_screen_place place = {};
	const auto see = [&](bool connected, bool sends, uint32 changes,
			const eld_bytes& eld) {
		return place.Update(report_of(connected, sends, changes, eld));
	};

	CHECK(see(false, false, 0, one) == HDA_SCREEN_NOTHING);
	// plugged in, and a picture a little later
	CHECK(see(true, false, 0, one) == HDA_SCREEN_NOTHING);
	CHECK(see(true, true, 1, one) == HDA_SCREEN_APPEARS);
	CHECK(see(true, true, 1, one) == HDA_SCREEN_NOTHING);
	// another resolution: seen in between, and not
	CHECK(see(true, false, 2, one) == HDA_SCREEN_RESTS);
	CHECK(see(true, false, 2, one) == HDA_SCREEN_NOTHING);
	CHECK(see(true, true, 3, one) == HDA_SCREEN_RETURNS);
	CHECK(see(true, true, 5, one) == HDA_SCREEN_RESTARTS);
	// unplugged while it plays; the picture can still be on
	CHECK(see(false, true, 5, one) == HDA_SCREEN_GOES);
	CHECK(see(false, false, 6, one) == HDA_SCREEN_NOTHING);
	CHECK(see(true, true, 7, one) == HDA_SCREEN_APPEARS);
	// unplugged while it rests
	CHECK(see(true, false, 8, one) == HDA_SCREEN_RESTS);
	CHECK(see(false, false, 8, one) == HDA_SCREEN_GOES);
	// another one at the same place, with and without a rest
	CHECK(see(true, true, 9, one) == HDA_SCREEN_APPEARS);
	CHECK(see(true, true, 11, two) == HDA_SCREEN_IS_REPLACED);
	CHECK(see(true, false, 12, two) == HDA_SCREEN_RESTS);
	CHECK(see(true, true, 13, one) == HDA_SCREEN_IS_REPLACED);
	CHECK(see(false, false, 14, one) == HDA_SCREEN_GOES);
}


static void
test_parts()
{
	// three pins that can each use three converters, as Intel's have
	hda_screen_pin pins[3] = {};
	const uint32 converters[] = { 2, 3, 4 };
	for (uint32 i = 0; i < 3; i++) {
		pins[i].node = 5 + i;
		pins[i].input_count = 3;
		memcpy(pins[i].inputs, converters, sizeof(converters));
	}
	bool sure;
	const auto choose = [&](uint32 output, uint32 rank) {
		return r5_hda_choose_pin(pins, 3, output, rank, &sure);
	};
	// the codec of the manual. Nobody is seen: by the order, and a guess
	CHECK(choose(1, 0) == 0 && !sure);
	CHECK(choose(3, 0) == 2 && !sure);
	CHECK(choose(0, 0) == -1);
	CHECK(choose(4, 0) == -1);
	// two are seen, each on its own pin; then one of them plays
	pins[0].present = pins[2].present = true;
	CHECK(choose(1, 0) == 0 && sure);
	CHECK(choose(3, 1) == 2 && sure);
	pins[0].used = true;
	CHECK(choose(3, 1) == 2 && sure);
	// its own pin is taken: what is left is a guess; nothing is left
	CHECK(choose(1, 0) == 2 && !sure);
	pins[2].used = true;
	CHECK(choose(2, 1) == -1);
	// never a pin without a screen while another has one
	pins[0].used = pins[2].used = false;
	for (uint32 output = 0; output < 9; output++) {
		const int32 pin = choose(output, 0);
		CHECK(pin >= 0 && pins[pin].present);
	}

	// A newer one, where output 0 can be a screen and the numbers have holes.
	pins[0].node = 4;
	pins[1].node = 6;
	pins[2].node = 8;
	CHECK(choose(0, 0) == 0 && !sure);
	CHECK(choose(7, 1) == 2 && !sure);
	pins[0].used = true;
	CHECK(choose(7, 1) == 2 && sure);
	pins[0].used = pins[0].present = false;
	// one screen: wherever it is seen
	for (uint32 output = 0; output < 9; output++)
		CHECK(choose(output, 0) == 2 && sure);
	pins[2].present = false;
	CHECK(choose(3, 0) == -1);

	uint32 input = 9;
	CHECK(r5_hda_choose_converter(pins[0], converters, 3, 0, &input) == 0
		&& input == 0);
	CHECK(r5_hda_choose_converter(pins[0], converters, 3, 1, &input) == 1
		&& input == 1);
	CHECK(r5_hda_choose_converter(pins[0], converters, 3, 7, &input) == -1);
	pins[0].input_count = 1;
	CHECK(r5_hda_choose_converter(pins[0], converters, 3, 1, &input) == -1);

	const hda_bus_place intel = { 0x8086, 0, 2, 0 };
	const hda_bus_place intelSound = { 0x8086, 0, 0x1f, 3 };
	const hda_bus_place card = { 0x1002, 3, 0, 0 };
	const hda_bus_place cardSound = { 0x1002, 3, 0, 1 };
	CHECK(r5_hda_belongs_to(intelSound, intel));
	CHECK(r5_hda_belongs_to(cardSound, card));
	CHECK(!r5_hda_belongs_to(intelSound, card));
	CHECK(!r5_hda_belongs_to(cardSound, intel));

	char name[32] = "1234567890123456789012345678901";
	int asked = 0;
	r5_hda_unique_name(name, [&](const char*) { return asked++ < 2; });
	CHECK(strcmp(name, "12345678901234567890123456789 3") == 0);
	strcpy(name, "Screen");
	r5_hda_unique_name(name, [](const char* other) {
		return strcmp(other, "Screen") == 0;
	});
	CHECK(strcmp(name, "Screen 2") == 0);
}


//	#pragma mark - the module, with a card and a sound driver that are played


struct played_card {
	std::atomic<int>	power{0};
	std::atomic<bool>	runs{true};
		// a hook may only come then, except two
	std::atomic<int>	wrong{0};
	std::atomic<bool>	connected{false};
};

static status_t
card_get_power(void* cookie)
{
	played_card* card = (played_card*)cookie;
	if (!card->runs)
		card->wrong++;
	card->power++;
	return B_OK;
}

static void
card_put_power(void* cookie)
{
	((played_card*)cookie)->power--;
}

static status_t
card_get_output(void* cookie, uint32 output, display_audio_output* _output)
{
	_output->connected = output == 1 && ((played_card*)cookie)->connected;
	return B_OK;
}

static status_t
card_set_rate(void* cookie, uint32, uint32)
{
	played_card* card = (played_card*)cookie;
	if (!card->runs)
		card->wrong++;
	return B_OK;
}

static const display_audio_card_hooks kCardHooks = {
	sizeof(display_audio_card_hooks), card_get_power, card_put_power, NULL,
	card_get_output, card_set_rate
};


struct played_sound {
	display_audio_module_info*	module;
	std::mutex					lock;
	bool						plays = false;
	std::atomic<int>			changes{0};
	std::atomic<int>			wakes{0};
};

static void
sound_changed(void* cookie, int32)
{
	((played_sound*)cookie)->changes++;
}

static void
sound_card_sleeps(void* cookie, int32 card)
{
	played_sound* sound = (played_sound*)cookie;
	std::lock_guard<std::mutex> locker(sound->lock);
	if (sound->plays)
		sound->module->put_power(card);
	sound->plays = false;
}

static void
sound_card_wakes(void* cookie, int32)
{
	((played_sound*)cookie)->wakes++;
}

static const display_audio_sound_hooks kSoundHooks = {
	sizeof(display_audio_sound_hooks), sound_changed, sound_card_sleeps,
	sound_card_wakes
};


static void
test_module()
{
	display_audio_module_info* module = (display_audio_module_info*)modules[0];
	CHECK(strcmp(module->info.name, DISPLAY_AUDIO_MODULE_NAME) == 0);
	CHECK(module->info.std_ops(B_MODULE_INIT) == B_OK);

	played_card card;
	played_sound sound;
	sound.module = module;
	display_audio_card info = {};
	info.size = sizeof(info);
	info.vendor = 0x8086;
	info.output_count = 9;
	int32 cardId, soundId;
	display_audio_card_hooks noPower = kCardHooks;
	noPower.get_power = NULL;
	CHECK(module->register_card(&info, &noPower, &card, &cardId) != B_OK);

	// either one can come first
	CHECK(module->register_card(&info, &kCardHooks, &card, &cardId) == B_OK);
	CHECK(module->register_sound(&kSoundHooks, &sound, &soundId) == B_OK);
	int32 id = -1;
	display_audio_card found;
	CHECK(module->get_next_card(&id, &found) == B_OK && id == cardId
		&& found.vendor == 0x8086);
	CHECK(module->get_next_card(&id, &found) == B_ENTRY_NOT_FOUND);

	display_audio_output output = {};
	output.size = sizeof(output);
	CHECK(module->get_output(cardId, 9, &output) != B_OK);
	card.connected = true;
	module->output_changed(cardId);
	CHECK(sound.changes == 1);
	CHECK(module->get_output(cardId, 1, &output) == B_OK && output.connected);
	CHECK(module->wake_codec(cardId, true) == B_OK);

	// one thread plays, one plugs, and the card sleeps and wakes in between
	std::atomic<bool> done(false);
	std::thread player([&] {
		while (!done) {
			std::lock_guard<std::mutex> locker(sound.lock);
			if (!sound.plays)
				sound.plays = module->get_power(cardId) == B_OK;
			if (sound.plays)
				module->set_rate(cardId, 1, 48000);
		}
	});
	std::thread plugger([&] {
		while (!done) {
			card.connected = !card.connected;
			module->output_changed(cardId);
			display_audio_output seen = {};
			seen.size = sizeof(seen);
			module->get_output(cardId, 1, &seen);
		}
	});
	for (int i = 0; i < 200; i++) {
		snooze(200);
		module->card_sleeps(cardId);
		CHECK(card.power == 0);
		card.runs = false;
		CHECK(module->get_power(cardId) == B_DEV_NOT_READY);
		CHECK(module->get_output(cardId, 1, &output) == B_OK);
		snooze(50);
		card.runs = true;
		module->card_wakes(cardId);
	}
	CHECK(sound.wakes == 200);
	module->unregister_card(cardId);
	card.runs = false;
	snooze(1000);
	done = true;
	player.join();
	plugger.join();
	CHECK(card.wrong == 0 && card.power == 0);
	CHECK(module->get_power(cardId) == B_ENTRY_NOT_FOUND);
	module->put_power(cardId);
	CHECK(card.power == 0);
	module->unregister_sound(soundId);
	module->output_changed(cardId);
	CHECK(module->info.std_ops(B_MODULE_UNINIT) == B_OK);
}


int
main()
{
	test_eld();
	test_frames();
	test_places();
	test_parts();
	test_module();
	printf("%s sound over HDMI and DisplayPort\n",
		sFailures == 0 ? "PASS" : "FAIL");
	return sFailures == 0 ? 0 : 1;
}
