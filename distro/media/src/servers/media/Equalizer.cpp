/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The EQ is Haiku's "Equalizer (10 Band)" media add-on, which passes on the
 * sound card's own sample format in R5 (issue #5680). The way it goes between
 * the mixer and the card, and out again, was in Media's Channel EQ page; it
 * is here so that the setting belongs to the computer and survives a restart
 * and another output (issue #5687, owner, 23 Dec 2026).
 */


#include "Equalizer.h"

#include <Autolock.h>
#include <DataIO.h>
#include <MediaAddOn.h>
#include <MediaRoster.h>
#include <Message.h>
#include <ParameterWeb.h>
#include <R5Admin.h>
#include <TimeSource.h>

#include <math.h>
#include <string.h>
#include <syslog.h>

#include <algorithm>


// The add-on's flavor, its parameters and their ranges (EqualizerAddOn.cpp,
// EqualizerNode.cpp).
static const char* kEqualizerName = "Equalizer (10 Band)";
static const int32 kParameterGain = 101;
static const int32 kParameterBypass = 103;
static const int32 kParameterBands = 300;
static const float kGainRange = 8.0f;
static const float kBandRange = 16.0f;

// In uid 0's home, next to the chosen devices (DefaultManager.cpp).
static const char* kSettingsPath = "config/settings/Media/MEqualizer";
static const size_t kSettingsMaxSize = 16 * 1024;


static float
limited(float value, float range)
{
	if (!isfinite(value))
		return 0.0f;
	return std::min(std::max(value, -range), range);
}


static void
limit_values(Equalizer::Values& values)
{
	values.gain = limited(values.gain, kGainRange);
	for (int32 i = 0; i < kEqualizerBands; i++)
		values.bands[i] = limited(values.bands[i], kBandRange);
}


Equalizer::Equalizer()
	:
	fLock("equalizer"),
	fChanged(false),
	fActive(false),
	fStatus(B_OK),
	fNode(media_node::null)
{
	fValues.on = false;
	fValues.bypass = false;
	fValues.gain = 0.0f;
	for (int32 i = 0; i < kEqualizerBands; i++)
		fValues.bands[i] = 0.0f;
}


void
Equalizer::Load()
{
	BMallocIO file;
	BMessage settings;
	if (r5_admin_read_home_file(NULL, kSettingsPath, file, kSettingsMaxSize)
			!= B_OK
		|| settings.Unflatten(&file) != B_OK) {
		return;
	}

	BAutolock _(fLock);
	fValues.on = settings.GetBool("on", false);
	fValues.bypass = settings.GetBool("bypass", false);
	fValues.gain = settings.GetFloat("gain", 0.0f);
	for (int32 i = 0; i < kEqualizerBands; i++)
		fValues.bands[i] = settings.GetFloat("band", i, 0.0f);
	limit_values(fValues);
}


void
Equalizer::Save()
{
	Values values;
	{
		BAutolock _(fLock);
		if (!fChanged)
			return;
		fChanged = false;
		values = fValues;
	}

	BMessage settings;
	settings.AddBool("on", values.on);
	settings.AddBool("bypass", values.bypass);
	settings.AddFloat("gain", values.gain);
	for (int32 i = 0; i < kEqualizerBands; i++)
		settings.AddFloat("band", values.bands[i]);

	BMallocIO file;
	status_t status = settings.Flatten(&file);
	if (status == B_OK) {
		status = r5_admin_replace_home_file(NULL, kSettingsPath,
			file.Buffer(), file.BufferLength(), 0644);
	}
	if (status != B_OK) {
		syslog(LOG_WARNING, "media_server: the equalizer settings were not "
			"saved: %s\n", strerror(status));
	}
}


void
Equalizer::Set(const Values& values)
{
	BAutolock _(fLock);
	// What failed before is tried again when it is switched on again, not for
	// every slider: a try interrupts the sound.
	if (values.on != fValues.on)
		fStatus = B_OK;
	fValues = values;
	limit_values(fValues);
	fChanged = true;
}


void
Equalizer::Get(Values& values, bool& active, status_t& status)
{
	BAutolock _(fLock);
	values = fValues;
	active = fActive;
	status = fStatus;
}


// #pragma mark - the chain


status_t
Equalizer::Update(BMediaRoster* roster, media_output& output,
	media_input& input)
{
	Values values;
	bool active;
	status_t failed;
	Get(values, active, failed);

	status_t status = B_OK;
	if (values.on && !active) {
		// Once for each output: a card that does not take it keeps its
		// sound.
		if (failed != B_OK && failed != B_NAME_NOT_FOUND)
			return B_OK;
		status = _Insert(roster, output, input);
		Get(values, active, failed);
	} else if (!values.on && active)
		return _Remove(roster, output, input);

	if (active)
		_Apply(roster, values);
	return status;
}


bool
Equalizer::Disconnect(BMediaRoster* roster)
{
	bool active;
	{
		BAutolock _(fLock);
		active = fActive;
		fActive = false;
		fStatus = B_OK;
	}
	if (active)
		_Unlink(roster);
	return active;
}


status_t
Equalizer::_FindNode(BMediaRoster* roster, media_node* node)
{
	dormant_node_info info;
	int32 count = 1;
	status_t status = roster->GetDormantNodes(&info, &count, NULL, NULL,
		kEqualizerName);
	if (status != B_OK)
		return status;
	if (count < 1)
		return B_NAME_NOT_FOUND;

	// One that is not in use is used again, so that no more of them stay in
	// media_addon_server than needed.
	media_node_id ids[8];
	int32 instances = B_COUNT_OF(ids);
	if (roster->GetInstancesFor(info.addon, info.flavor_id, ids, &instances)
			== B_OK) {
		for (int32 i = 0; i < instances; i++) {
			media_node candidate;
			if (roster->GetNodeFor(ids[i], &candidate) != B_OK)
				continue;
			media_input input;
			int32 free = 0;
			if (roster->GetFreeInputsFor(candidate, &input, 1, &free,
					B_MEDIA_RAW_AUDIO) == B_OK && free > 0) {
				*node = candidate;
				return B_OK;
			}
			roster->ReleaseNode(candidate);
		}
	}
	return roster->InstantiateDormantNode(info, node, B_FLAVOR_IS_GLOBAL);
}


status_t
Equalizer::_Insert(BMediaRoster* roster, media_output& output,
	media_input& input)
{
	media_node node;
	status_t status = _FindNode(roster, &node);
	if (status != B_OK) {
		_SetStatus(status);
		return B_OK;
	}

	media_input equalizerInput;
	media_output equalizerOutput;
	int32 freeInputs = 0;
	int32 freeOutputs = 0;
	roster->GetFreeInputsFor(node, &equalizerInput, 1, &freeInputs,
		B_MEDIA_RAW_AUDIO);
	roster->GetFreeOutputsFor(node, &equalizerOutput, 1, &freeOutputs,
		B_MEDIA_RAW_AUDIO);
	if (freeInputs < 1 || freeOutputs < 1) {
		roster->ReleaseNode(node);
		_SetStatus(B_BUSY);
		return B_OK;
	}

	// The EQ runs on the clock of the mixer, which is the card's.
	BTimeSource* timeSource = roster->MakeTimeSourceFor(output.node);
	if (timeSource != NULL)
		roster->SetTimeSourceFor(node.node, timeSource->ID());

	media_format format = input.format;
	status = roster->Disconnect(output, input);
	if (status == B_OK) {
		status = roster->Connect(output.source, equalizerInput.destination,
			&format, &fFromMixer, &fToEqualizer);
		if (status == B_OK) {
			status = roster->Connect(equalizerOutput.source,
				input.destination, &format, &fFromEqualizer, &fToCard);
			if (status != B_OK)
				roster->Disconnect(fFromMixer, fToEqualizer);
		}
	}

	status_t result = B_OK;
	if (status == B_OK) {
		fNode = node;
		if (timeSource != NULL)
			roster->StartNode(node, timeSource->Now());
		BAutolock _(fLock);
		fActive = true;
		fStatus = B_OK;
	} else {
		roster->ReleaseNode(node);
		_SetStatus(status);
		// The mixer plays to the card again, as before.
		result = _ConnectDirect(roster, output, input);
	}
	if (timeSource != NULL)
		timeSource->Release();
	syslog(LOG_NOTICE, "media_server: equalizer before output node %" B_PRId32
		": %s\n", input.node.node, strerror(status));
	return result;
}


status_t
Equalizer::_Remove(BMediaRoster* roster, media_output& output,
	media_input& input)
{
	{
		BAutolock _(fLock);
		fActive = false;
		fStatus = B_OK;
	}
	input = fToCard;
	_Unlink(roster);
	status_t status = _ConnectDirect(roster, output, input);
	syslog(LOG_NOTICE, "media_server: equalizer off, mixer to output node %"
		B_PRId32 ": %s\n", input.node.node, strerror(status));
	return status;
}


//!	The mixer, whose one output is free, to \a input, in its own format.
status_t
Equalizer::_ConnectDirect(BMediaRoster* roster, media_output& output,
	media_input& input)
{
	media_output freeOutput;
	int32 count = 0;
	status_t status = roster->GetFreeOutputsFor(output.node, &freeOutput, 1,
		&count, B_MEDIA_RAW_AUDIO);
	if (status == B_OK && count < 1)
		status = B_ERROR;
	if (status != B_OK)
		return status;

	media_format format = input.format;
	media_output newOutput;
	media_input newInput;
	status = roster->Connect(freeOutput.source, input.destination, &format,
		&newOutput, &newInput);
	if (status == B_OK) {
		output = newOutput;
		input = newInput;
	}
	return status;
}


void
Equalizer::_Unlink(BMediaRoster* roster)
{
	// The card may be gone: the roster tells the EQ even then.
	roster->Disconnect(fFromEqualizer, fToCard);
	roster->Disconnect(fFromMixer, fToEqualizer);
	roster->StopNode(fNode, 0, true);
	roster->ReleaseNode(fNode);
	fNode = media_node::null;
}


void
Equalizer::_Apply(BMediaRoster* roster, const Values& values)
{
	BParameterWeb* web = NULL;
	if (roster->GetParameterWebFor(fNode, &web) != B_OK)
		return;
	for (int32 i = 0; i < web->CountParameters(); i++) {
		BParameter* parameter = web->ParameterAt(i);
		int32 id = parameter->ID();
		if (id == kParameterGain)
			parameter->SetValue(&values.gain, sizeof(float), -1);
		else if (id == kParameterBypass) {
			int32 bypass = values.bypass ? 1 : 0;
			parameter->SetValue(&bypass, sizeof(bypass), -1);
		} else if (id >= kParameterBands
			&& id < kParameterBands + kEqualizerBands) {
			parameter->SetValue(&values.bands[id - kParameterBands],
				sizeof(float), -1);
		}
	}
	delete web;
}


void
Equalizer::_SetStatus(status_t status)
{
	BAutolock _(fLock);
	fStatus = status;
}
