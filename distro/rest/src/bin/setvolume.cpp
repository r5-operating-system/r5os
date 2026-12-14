/*
 * Copyright 2005, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include <Application.h>
#include <MediaRoster.h>
#include <ParameterWeb.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// air/OS: the volume on screen
#include <OnScreenDisplay.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <strings.h>
#include <syslog.h>

#include <List.h>
// SPDX-SnippetEnd


extern const char *__progname;
static const char *sProgramName = __progname;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The first change a media node refused. The nodes refuse a change from a
// person whose desktop is not shown (B_NOT_ALLOWED): setvolume then says
// so, and does not print or show a state that did not happen.
static status_t sChangeStatus = B_OK;


static void
changeValue(BParameter* parameter, const void* value, size_t size)
{
	status_t status = parameter->SetValue(value, size, system_time());
	if (status != B_OK && sChangeStatus == B_OK)
		sChangeStatus = status;
}


static int
changeFailed()
{
	if (sChangeStatus == B_OK)
		return 0;
	fprintf(stderr, "%s: cannot change the sound: %s%s\n", sProgramName,
		strerror(sChangeStatus), sChangeStatus == B_NOT_ALLOWED
			? " (only the desktop on screen can change it)" : "");
	return 1;
}
// SPDX-SnippetEnd


// without parameters to get the actual mute status
int
handleMute(BParameter *muteParameter, int mute = 2, bool toggle = false) {
	int32 muted = 0;
	bigtime_t lastChange = 0;
	size_t size = sizeof(int32);
	muteParameter->GetValue(&muted, &size, &lastChange);
	if (toggle)
		mute = 1 - muted;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (muted != mute && mute < 2)
		changeValue(muteParameter, &mute, sizeof(int32));
// SPDX-SnippetEnd
	return muted;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// shows the volume on screen, as the volume keys change it
static void
showVolume(BContinuousParameter* gain, BParameter* muteParameter)
{
	float volume;
	bigtime_t when;
	size_t size = sizeof(volume);
	if (gain->GetValue(&volume, &size, &when) != B_OK)
		return;

	int32 muted = 0;
	size = sizeof(muted);
	if (muteParameter != NULL)
		muteParameter->GetValue(&muted, &size, &when);

	float range = gain->MaxValue() - gain->MinValue();

	BMessage message(kMsgShowLevel);
	message.AddInt32("kind", B_OSD_VOLUME);
	message.AddFloat("level",
		range > 0 ? (volume - gain->MinValue()) / range : 0);
	message.AddBool("muted", muted != 0);
	message.AddFloat("gain", volume);
	show_osd_level(message);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// After -m, -u or -t: the state the mixer has now, printed and shown alike
// (the level and the text never disagree), or the error if it refused.
static int
finishMuteChange(BContinuousParameter* gain, BParameter* muteParameter)
{
	if (changeFailed())
		return 1;
	showVolume(gain, muteParameter);
	int muted = handleMute(muteParameter);
	// For the QEMU check of the mute state (14 Dec 2026); goes once it
	// passed. showVolume() sent the same read.
	syslog(LOG_INFO, "setvolume: volume level sent, mute read back %d",
		muted);
	printf("%s\n", muted != 0 ? "Muted" : "Unmuted");
	return 0;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Collects the mute switches of \a group and the groups in it. */
static void
collectMutes(BParameterGroup* group, BList& mutes)
{
	for (int32 i = 0; i < group->CountParameters(); i++) {
		BParameter* parameter = group->ParameterAt(i);
		if (parameter != NULL && strcmp(parameter->Kind(), B_MUTE) == 0)
			mutes.AddItem(parameter);
	}
	for (int32 i = 0; i < group->CountGroups(); i++)
		collectMutes(group->GroupAt(i), mutes);
}


/*!	The microphone mute key (docs/design/AIROS-G6-KEYS.md, difference 7):
	toggles every mute switch in the "Input" group of the audio input's
	parameter web (the HD Audio driver's recording side) and shows the
	state on screen.
*/
static int
toggleMicrophone(BMediaRoster* roster)
{
	media_node input;
	status_t status = roster->GetAudioInput(&input);
	if (status != B_OK) {
		fprintf(stderr, "%s: no audio input: %s\n", sProgramName,
			strerror(status));
		return 1;
	}

	BParameterWeb* web;
	status = roster->GetParameterWebFor(input, &web);
	roster->ReleaseNode(input);
	if (status != B_OK) {
		fprintf(stderr, "%s: cannot get parameter web for audio input: %s\n",
			sProgramName, strerror(status));
		return 1;
	}

	BList mutes;
	for (int32 i = 0; i < web->CountGroups(); i++) {
		BParameterGroup* group = web->GroupAt(i);
		if (group != NULL && strcasecmp(group->Name(), "Input") == 0)
			collectMutes(group, mutes);
	}
	if (mutes.IsEmpty()) {
		fprintf(stderr, "%s: the audio input has no mute switch\n",
			sProgramName);
		delete web;
		return 1;
	}

	BParameter* first = (BParameter*)mutes.ItemAt(0);
	int32 muted = 0;
	bigtime_t when;
	size_t size = sizeof(muted);
	status = first->GetValue(&muted, &size, &when);
	if (status != B_OK) {
		fprintf(stderr, "%s: cannot read the microphone mute: %s\n",
			sProgramName, strerror(status));
		delete web;
		return 1;
	}
	int32 mute = muted != 0 ? 0 : 1;
	for (int32 i = 0; i < mutes.CountItems(); i++)
		changeValue((BParameter*)mutes.ItemAt(i), &mute, sizeof(mute));
	if (changeFailed()) {
		delete web;
		return 1;
	}

	// The state the driver has now, for the text and the level alike: a
	// switch that did not take shows as it is.
	size = sizeof(mute);
	status = first->GetValue(&mute, &size, &when);
	delete web;
	if (status != B_OK) {
		fprintf(stderr, "%s: cannot read the microphone mute: %s\n",
			sProgramName, strerror(status));
		return 1;
	}

	BMessage message(kMsgShowLevel);
	message.AddInt32("kind", B_OSD_MICROPHONE);
	message.AddFloat("level", 0);
	message.AddBool("muted", mute != 0);
	status = show_osd_level(message);
	// For the QEMU check of the mute state (14 Dec 2026); goes once it
	// passed.
	syslog(LOG_INFO, "setvolume: sent kind %d muted %d: %s",
		(int)B_OSD_MICROPHONE, (int)(mute != 0), strerror(status));

	printf("Microphone %s\n", mute != 0 ? "muted" : "unmuted");
	return 0;
}
// SPDX-SnippetEnd


int
main(int argc, char **argv)
{
	BApplication app("application/x-vnd.haiku.setvolume");

	BMediaRoster *roster = BMediaRoster::Roster();
	if (roster == NULL) {
		fprintf(stderr, "%s: media roster not available\n", sProgramName);
		return 1;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (argc > 1 && (strcmp(argv[1], "-M") == 0
			|| strcmp(argv[1], "--togglemic") == 0)) {
		return toggleMicrophone(roster);
	}
// SPDX-SnippetEnd

	media_node mixer;
	status_t status = roster->GetAudioMixer(&mixer);
	if (status != B_OK) {
		fprintf(stderr, "%s: cannot get audio mixer: %s\n", sProgramName, strerror(status));
		return 1;
	}

	BParameterWeb *web;
	status = roster->GetParameterWebFor(mixer, &web);

	roster->ReleaseNode(mixer);
		// the web is all we need :-)

	if (status != B_OK) {
		fprintf(stderr, "%s: cannot get parameter web for audio mixer: %s\n",
			sProgramName, strerror(status));
		return 1;
	}

	BContinuousParameter *gain = NULL;
	BParameter *mute = NULL;

	BParameter *parameter;
	for (int32 index = 0; (parameter = web->ParameterAt(index)) != NULL; index++) {
		// assume the mute preceeding master gain control
		if (!strcmp(parameter->Kind(), B_MUTE))
			mute = parameter;

		if (!strcmp(parameter->Kind(), B_MASTER_GAIN)) {
			gain = dynamic_cast<BContinuousParameter *>(parameter);
			break;
		}
	}

	if (gain == NULL) {
		fprintf(stderr, "%s: could not found master gain!\n", sProgramName);
		delete web;
		return 1;
	}

	float volume = 0.0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
	bool stepped = false;
// SPDX-SnippetEnd

	if (argc > 1) {
		if (strcmp(argv[1], "-m") == 0 || strcmp(argv[1], "--mute") == 0) {
			handleMute(mute, 1);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			return finishMuteChange(gain, mute);
// SPDX-SnippetEnd
		} else if (strcmp(argv[1], "-u") == 0 || strcmp(argv[1], "--unmute") == 0) {
			handleMute(mute, 0);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			return finishMuteChange(gain, mute);
// SPDX-SnippetEnd
		} else if (strcmp(argv[1], "-t") == 0 || strcmp(argv[1], "--togglemute") == 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			handleMute(mute, 0, true);
			return finishMuteChange(gain, mute);
// SPDX-SnippetEnd
		} else {
			if (strcmp(argv[1], "-i") == 0 || strcmp(argv[1], "-d") == 0
				|| strcmp(argv[1], "--increase") == 0 || strcmp(argv[1], "--decrease") == 0) {
				bigtime_t when;
				size_t size = sizeof(volume);
				gain->GetValue(&volume, &size, &when);
				size_t step = 3;
				if (argc > 2)
					step = atoi(argv[2]);
				if (strcmp(argv[1], "-i") == 0 || strcmp(argv[1], "--increase") == 0) {
					// make sure it's unmuted
					int muted = handleMute(mute, 0);
					if (muted == 0 || volume <= gain->MinValue())
						volume += step;
				} else if (handleMute(mute) == 0) {
					// not already muted
					volume -= step;
					// make sure it's muted
					if (volume <= gain->MinValue())
						handleMute(mute, 1);
				}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
				stepped = true;
// SPDX-SnippetEnd
			} else {
				char *end;
				volume = strtod(argv[1], &end);
				if (end == argv[1]) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					fprintf(stderr,
						"Usage: %s <volume> | [options]\n"
						"Sets the system volume to the specified value in dB.\n"
						"Alternatively there are these options:\n"
						"  -m  --mute\n"
						"  -u  --unmute\n"
						"  -t  --togglemute\ttoggles muting\n"
						"  -i  --increase x\tincreases volume by x dB\n"
						"  -d  --decrease x\tdecreases volume by x dB\n"
						"\t\t\tx defaults to 3 if not supplied\n"
						"  -M  --togglemic\ttoggles muting of the microphone\n"
						"The options show the new state on screen, too.\n",
						sProgramName);
// SPDX-SnippetEnd
					exit(1);
				}
			}

			// make sure our parameter is in range
			if (volume > gain->MaxValue())
				volume = gain->MaxValue();
			else if (volume < gain->MinValue())
				volume = gain->MinValue();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			changeValue(gain, &volume, sizeof(volume));
			if (changeFailed()) {
				delete web;
				return 1;
			}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
			if (stepped)
				showVolume(gain, mute);
// SPDX-SnippetEnd
		}
	}
	bigtime_t when;
	size_t size = sizeof(volume);
	gain->GetValue(&volume, &size, &when);

	printf("Current volume: %g (min = %g, max = %g)\n", volume, gain->MinValue(), gain->MaxValue());

	delete web;
	return 0;
}

