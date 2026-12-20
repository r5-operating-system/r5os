/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DiagnosticsView.h"

#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MediaRoster.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <ParameterWeb.h>
#include <R5Media.h>
#include <SoundPlayer.h>
#include <String.h>
#include <StringView.h>

#include <math.h>
#include <new>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Diagnostics"


static const uint32 kMsgRestart = 'dgRs';
static const uint32 kMsgRestartDone = 'dgRd';
static const uint32 kMsgTone = 'dgTn';
static const uint32 kMsgStopTone = 'dgSt';
static const uint32 kMsgRefresh = 'dgRf';

// The counter the R5 multi_audio node keeps (MultiAudioNode.cpp,
// PARAMETER_ID_DROPOUTS): a hidden parameter.
static const int32 kDropoutsParameter = 3;

static const bigtime_t kRefreshInterval = 1000000;

// The test tone, as on the Sound page: 0.3 s of 440 Hz.
static const float kToneFrequency = 440.0f;
static const float kToneSeconds = 0.3f;


DiagnosticsView::DiagnosticsView()
	:
	MediaPage("diagnostics"),
	fRefreshRunner(NULL),
	fStopRunner(NULL),
	fTonePlayer(NULL),
	fToneFrame(0),
	fRestartThread(-1)
{
	fState = new BStringView("state", "");
	fDropouts = new BStringView("dropouts", "");
	fLatency = new BStringView("latency", "");
	fToneNote = new BStringView("toneNote", B_TRANSLATE("A short 440 Hz "
		"tone through the system mixer to the output."));
	fRestartButton = new BButton("restart",
		B_TRANSLATE("Restart Media Server"), new BMessage(kMsgRestart));
	fToneButton = new BButton("tone", B_TRANSLATE("Test Tone"),
		new BMessage(kMsgTone));

	BBox* engineBox = new BBox("engine");
	engineBox->SetLabel(B_TRANSLATE("Media server"));
	BGroupView* engine = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(engine)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fState)
			.AddGlue()
			.Add(fRestartButton)
			.End()
		.Add(new BStringView("restartNote", B_TRANSLATE("Restarting stops "
			"all sound for a few seconds. Programs that play may need to "
			"start playing again.")));
	engineBox->AddChild(engine);

	BBox* outputBox = new BBox("output");
	outputBox->SetLabel(B_TRANSLATE("Output"));
	BGroupView* output = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(output)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fToneNote)
			.AddGlue()
			.Add(fToneButton)
			.End()
		.Add(fDropouts)
		.Add(fLatency)
		.Add(new BStringView("latencyNote", B_TRANSLATE("The latency is "
			"what the media server reports, not a measurement.")));
	outputBox->AddChild(output);

	BLayoutBuilder::Group<>(this)
		.SetInsets(0)
		.Add(engineBox)
		.Add(outputBox)
		.AddGlue();
}


DiagnosticsView::~DiagnosticsView()
{
	delete fRefreshRunner;
	_StopTone();
}


void
DiagnosticsView::AttachedToWindow()
{
	MediaPage::AttachedToWindow();
	fRestartButton->SetTarget(this);
	fToneButton->SetTarget(this);
	_Refresh();
}


void
DiagnosticsView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRestart:
		{
			if (fRestartThread >= 0)
				break;
			// The thread only holds a messenger, so a closed window is no
			// danger to it.
			BMessenger* messenger = new(std::nothrow) BMessenger(this);
			if (messenger == NULL)
				break;
			fRestartThread = spawn_thread(&DiagnosticsView::_RestartThread,
				"restart media server", B_NORMAL_PRIORITY, messenger);
			if (fRestartThread < 0) {
				delete messenger;
				break;
			}
			_StopTone();
			resume_thread(fRestartThread);
			_Refresh();
			break;
		}
		case kMsgRestartDone:
			fRestartThread = -1;
			_Refresh();
			break;
		case kMsgTone:
			_PlayTone();
			break;
		case kMsgStopTone:
			_StopTone();
			break;
		case kMsgRefresh:
			_Refresh();
			break;

		default:
			MediaPage::MessageReceived(message);
			break;
	}
}


void
DiagnosticsView::Shown()
{
	_Refresh();
	delete fRefreshRunner;
	BMessage refresh(kMsgRefresh);
	fRefreshRunner = new BMessageRunner(BMessenger(this), &refresh,
		kRefreshInterval);
}


void
DiagnosticsView::Hidden()
{
	delete fRefreshRunner;
	fRefreshRunner = NULL;
	_StopTone();
}


void
DiagnosticsView::MediaServicesChanged(bool running)
{
	if (!running)
		_StopTone();
	_Refresh();
}


/*static*/ status_t
DiagnosticsView::_RestartThread(void* data)
{
	BMessenger* messenger = (BMessenger*)data;
	r5_media_restart_services();
	messenger->SendMessage(kMsgRestartDone);
	delete messenger;
	return B_OK;
}


void
DiagnosticsView::_Refresh()
{
	bool running = BMediaRoster::IsRunning();
	if (fRestartThread >= 0)
		fState->SetText(B_TRANSLATE("Restarting…"));
	else if (running)
		fState->SetText(B_TRANSLATE("Running"));
	else
		fState->SetText(B_TRANSLATE("Not running"));
	fRestartButton->SetEnabled(fRestartThread < 0);
	fToneButton->SetEnabled(running && fRestartThread < 0);

	BString dropouts(B_TRANSLATE("Dropouts since start: unknown"));
	BString latency(B_TRANSLATE("Output latency: unknown"));
	BMediaRoster* roster = running && fRestartThread < 0
		? BMediaRoster::Roster() : NULL;
	media_node node;
	if (roster != NULL && roster->GetAudioOutput(&node) == B_OK) {
		BParameterWeb* web = NULL;
		if (roster->GetParameterWebFor(node, &web) == B_OK) {
			for (int32 i = 0; i < web->CountParameters(); i++) {
				BParameter* parameter = web->ParameterAt(i);
				if (parameter->ID() != kDropoutsParameter
					|| parameter->Type() != BParameter::B_CONTINUOUS_PARAMETER)
					continue;
				float value = 0.0f;
				size_t size = sizeof(value);
				bigtime_t when;
				if (parameter->GetValue(&value, &size, &when) == B_OK) {
					dropouts.SetToFormat(
						B_TRANSLATE("Dropouts since start: %" B_PRId64),
						(int64)value);
				}
				break;
			}
			delete web;
		}
		roster->ReleaseNode(node);
	}
	if (roster != NULL && roster->GetAudioMixer(&node) == B_OK) {
		bigtime_t value;
		if (roster->GetLatencyFor(node, &value) == B_OK) {
			latency.SetToFormat(B_TRANSLATE("Output latency: %.1f ms"),
				value / 1000.0);
		}
		roster->ReleaseNode(node);
	}
	fDropouts->SetText(dropouts);
	fLatency->SetText(latency);
}


/*!	Runs in the sound player's thread: kToneSeconds of a sine, faded in and
	out over 10 ms so it does not click, then silence.
*/
/*static*/ void
DiagnosticsView::_ToneHook(void* cookie, void* buffer, size_t size,
	const media_raw_audio_format& format)
{
	DiagnosticsView* view = (DiagnosticsView*)cookie;
	memset(buffer, 0, size);
	if (format.format != media_raw_audio_format::B_AUDIO_FLOAT)
		return;

	uint32 channels = format.channel_count > 0 ? format.channel_count : 1;
	float rate = format.frame_rate > 0 ? format.frame_rate : 48000.0f;
	int64 length = (int64)(kToneSeconds * rate);
	int64 fade = (int64)(0.01f * rate);
	float* samples = (float*)buffer;
	size_t frames = size / (sizeof(float) * channels);
	for (size_t i = 0; i < frames; i++, view->fToneFrame++) {
		int64 frame = view->fToneFrame;
		if (frame >= length)
			break;
		float level = 0.3f;
		if (frame < fade)
			level *= (float)frame / fade;
		else if (length - frame < fade)
			level *= (float)(length - frame) / fade;
		float value = level * sinf(2.0f * (float)M_PI * kToneFrequency
			* frame / rate);
		for (uint32 channel = 0; channel < channels; channel++)
			samples[i * channels + channel] = value;
	}
}


void
DiagnosticsView::_PlayTone()
{
	_StopTone();
	media_raw_audio_format format = media_raw_audio_format::wildcard;
	format.frame_rate = 48000.0f;
	format.channel_count = 2;
	format.format = media_raw_audio_format::B_AUDIO_FLOAT;
	format.byte_order = B_MEDIA_HOST_ENDIAN;
	fToneFrame = 0;
	fTonePlayer = new(std::nothrow) BSoundPlayer(&format,
		"Media test tone", &_ToneHook, NULL, this);
	if (fTonePlayer == NULL || fTonePlayer->InitCheck() != B_OK) {
		delete fTonePlayer;
		fTonePlayer = NULL;
		return;
	}
	fTonePlayer->SetHasData(true);
	fTonePlayer->Start();

	// The player is stopped from here, never from its own thread.
	BMessage stop(kMsgStopTone);
	fStopRunner = new BMessageRunner(BMessenger(this), &stop,
		(bigtime_t)((kToneSeconds + 0.3f) * 1000000), 1);
}


void
DiagnosticsView::_StopTone()
{
	delete fStopRunner;
	fStopRunner = NULL;
	if (fTonePlayer != NULL) {
		fTonePlayer->Stop();
		delete fTonePlayer;
		fTonePlayer = NULL;
	}
}
