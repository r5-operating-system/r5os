/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5media.so: the sound devices and the settings of the system mixer
 * that more than one program shows (docs/LIBR5.md, "Media calls"). The
 * Sound page of Settings, the Deskbar speaker (desklink) and Media use
 * these calls, so a device is listed, read and chosen in one way only.
 * New calls are added at the end; a call that shipped does not change.
 */
#ifndef _R5_MEDIA_H
#define _R5_MEDIA_H


#include <MediaAddOn.h>
#include <SupportDefs.h>


class BMessage;
class BString;


// The audio devices of one kind: B_PHYSICAL_OUTPUT (they play) or
// B_PHYSICAL_INPUT (they record), raw and encoded, each once. Each device is
// a "device" field (B_RAW_TYPE, a dormant_node_info) with its "name"
// (a string) at the same index. The message is emptied first.
status_t r5_media_get_audio_devices(uint64 kind, BMessage* devices);

// The device the media server uses now for that kind. Reading it does not
// choose it again.
status_t r5_media_get_default_audio_device(uint64 kind,
	dormant_node_info* info);

// Makes info the device the media server uses for that kind. A node made
// here for a device that had none is kept, as BMediaRoster's
// SetAudioOutput(dormant_node_info) does; a node that was already running
// is released after the change.
status_t r5_media_set_default_audio_device(uint64 kind,
	const dormant_node_info& info);

// Virtual surround for headphones: the line "virtual_surround on" in the
// computer's driver settings file virtual_surround, which the system mixer
// reads when it starts (docs/VIRTUAL-SURROUND.md).
bool r5_media_virtual_surround();

// Writes it: directly when this program may, else through Login, which
// checks the administrator grant. error says why it failed.
status_t r5_media_set_virtual_surround(bool enabled, BString& error);

// The value the running mixer started with. B_BUSY when the file was
// written after the media services started, so that value is not known;
// B_NAME_NOT_FOUND when the media services are not running.
status_t r5_media_get_running_virtual_surround(bool* enabled);

// Restarts the media services, as Media's "Restart media services":
// shutdown_media_server() stops them, and launch_daemon starts the media
// server again, which sends B_MEDIA_SERVER_STARTED. It blocks for some
// seconds: call it from a thread of its own.
status_t r5_media_restart_services();

// Added 23 Dec 2026 (issue #5687): the equalizer between the system mixer
// and the audio output, one setting for the computer that the media server
// keeps and connects, also after a restart and with another output.
struct r5_media_equalizer {
	bool		on;
	bool		bypass;
	float		gain;			// dB, -8 to 8
	float		bands[10];		// dB, -16 to 16: 31, 62, 125, ... 16000 Hz
	// Only read. When it is on and not active, status says why the sound
	// does not go through it, or is B_OK while the server connects it.
	bool		active;
	status_t	status;
};

status_t r5_media_get_equalizer(r5_media_equalizer* equalizer);

// Returns before the server has connected it: active and status say how it
// went. B_NOT_ALLOWED when the caller is not the person on screen or an
// administrator, as for the default devices.
status_t r5_media_set_equalizer(const r5_media_equalizer& equalizer);

// Added 30 Dec 2026: a film that a program decodes now with the Media Kit. A
// film that is paused is not one, and neither is a thumbnail.
struct r5_media_video_decoder {
	team_id		team;
	bool		hardware;		// the graphics card decodes it
	int32		width;
	int32		height;
	char		format[32];		// "H.264"
};

// The films of all programs. `count` is the room in `decoders` and becomes how
// many there are; 16 is always enough. It waits for the media server, so do not
// call it from the thread of a window.
status_t r5_media_get_video_decoders(r5_media_video_decoder* decoders,
	int32* count);


#endif	// _R5_MEDIA_H
