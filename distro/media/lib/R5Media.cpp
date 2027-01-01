/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5media.so (R5Media.h, docs/LIBR5.md "Media calls"). The device calls
 * are the ones R5's Media used in its own window (MediaWindow::_FindNodes(),
 * SettingsView::_GetNode(), MediaWindow::_ShowDefaults()); the surround
 * calls are the ones from its Audio settings (MediaViews.cpp). They moved
 * here for the Sound page and the Deskbar speaker (issue #5679).
 */


#include "R5Media.h"

#include <AdminLock.h>
#include <FindDirectory.h>
#include <MediaDefs.h>
#include <MediaRoster.h>
#include <Message.h>
#include <Path.h>
#include <Roster.h>
#include <String.h>

#include <DataExchange.h>
#include <ServerInterface.h>

#include <string.h>
#include <sys/stat.h>


// media_addon_server, where the system mixer runs (B_MEDIA_ADDON_SERVER_
// SIGNATURE in Haiku's private MediaMisc.h).
static const char* kAddonServerSignature = "application/x-vnd.Be.addon-host";

// The mixer reads only the first line of this file (MixerCore.cpp,
// read_virtual_surround_enabled()), so the file is that one line.
static const char* kSurroundFile = "virtual_surround";
static const char* kSurroundKeys[] = { "virtual_surround" };


static bool
same_device(const dormant_node_info& a, const dormant_node_info& b)
{
	return a.addon == b.addon && a.flavor_id == b.flavor_id;
}


static void
add_devices(BMediaRoster* roster, media_type type, uint64 kind,
	BMessage* devices)
{
	// An output plays, so it is a BBufferConsumer with an input format; an
	// input records, so it is a BBufferProducer with an output format.
	dormant_node_info infos[64];
	int32 count = B_COUNT_OF(infos);
	media_format format;
	format.type = type;
	media_format* inputFormat = kind == B_PHYSICAL_OUTPUT ? &format : NULL;
	media_format* outputFormat = kind == B_PHYSICAL_INPUT ? &format : NULL;
	if (roster->GetDormantNodes(infos, &count, inputFormat, outputFormat,
			NULL, kind) != B_OK) {
		return;
	}

	for (int32 i = 0; i < count; i++) {
		bool known = false;
		const void* data;
		ssize_t size;
		for (int32 j = 0; devices->FindData("device", B_RAW_TYPE, j, &data,
				&size) == B_OK; j++) {
			if (size == sizeof(dormant_node_info)
				&& same_device(*(const dormant_node_info*)data, infos[i])) {
				known = true;
				break;
			}
		}
		if (known)
			continue;
		devices->AddData("device", B_RAW_TYPE, &infos[i],
			sizeof(dormant_node_info));
		devices->AddString("name", infos[i].name);
	}
}


status_t
r5_media_get_audio_devices(uint64 kind, BMessage* devices)
{
	if (devices == NULL
		|| (kind != B_PHYSICAL_OUTPUT && kind != B_PHYSICAL_INPUT)) {
		return B_BAD_VALUE;
	}
	devices->MakeEmpty();

	status_t status;
	BMediaRoster* roster = BMediaRoster::Roster(&status);
	if (roster == NULL)
		return status != B_OK ? status : B_MEDIA_SYSTEM_FAILURE;

	add_devices(roster, B_MEDIA_RAW_AUDIO, kind, devices);
	add_devices(roster, B_MEDIA_ENCODED_AUDIO, kind, devices);
	return B_OK;
}


status_t
r5_media_get_default_audio_device(uint64 kind, dormant_node_info* info)
{
	if (info == NULL
		|| (kind != B_PHYSICAL_OUTPUT && kind != B_PHYSICAL_INPUT)) {
		return B_BAD_VALUE;
	}

	status_t status;
	BMediaRoster* roster = BMediaRoster::Roster(&status);
	if (roster == NULL)
		return status != B_OK ? status : B_MEDIA_SYSTEM_FAILURE;

	// Each Get*() takes a node reference, which is given back here.
	media_node node;
	status = kind == B_PHYSICAL_OUTPUT
		? roster->GetAudioOutput(&node) : roster->GetAudioInput(&node);
	if (status != B_OK)
		return status;
	status = roster->GetDormantNodeFor(node, info);
	roster->ReleaseNode(node);
	return status;
}


status_t
r5_media_set_default_audio_device(uint64 kind, const dormant_node_info& info)
{
	if (kind != B_PHYSICAL_OUTPUT && kind != B_PHYSICAL_INPUT)
		return B_BAD_VALUE;

	status_t status;
	BMediaRoster* roster = BMediaRoster::Roster(&status);
	if (roster == NULL)
		return status != B_OK ? status : B_MEDIA_SYSTEM_FAILURE;

	// A device that appeared after the media services started may have no
	// node yet. One made here is kept, as SetAudioOutput() with a
	// dormant_node_info does: releasing it would delete the new default.
	media_node node;
	media_node_id nodeID;
	int32 instanceCount = 1;
	bool release = false;
	status = roster->GetInstancesFor(info.addon, info.flavor_id, &nodeID,
		&instanceCount);
	if (status != B_OK || instanceCount == 0) {
		status = roster->InstantiateDormantNode(info, &node,
			B_FLAVOR_IS_GLOBAL);
	} else {
		status = roster->GetNodeFor(nodeID, &node);
		release = status == B_OK;
	}
	if (status != B_OK)
		return status;

	status = kind == B_PHYSICAL_OUTPUT
		? roster->SetAudioOutput(node) : roster->SetAudioInput(node);
	if (release)
		roster->ReleaseNode(node);
	return status;
}


bool
r5_media_virtual_surround()
{
	BString value;
	return r5_driver_settings_read(kSurroundFile, kSurroundKeys[0], value)
			== B_OK
		&& value == "on";
}


status_t
r5_media_set_virtual_surround(bool enabled, BString& error)
{
	BString lines(enabled ? "virtual_surround on\n" : "virtual_surround off\n");
	status_t status;
	if (r5_driver_settings_writable()) {
		status = r5_driver_settings_write(kSurroundFile, kSurroundKeys,
			B_COUNT_OF(kSurroundKeys), lines.String(), true);
		if (status != B_OK)
			error = strerror(status);
	} else {
		status = r5_admin_set_driver_setting(kSurroundFile, kSurroundKeys,
			B_COUNT_OF(kSurroundKeys), lines.String(), true, error);
	}
	return status;
}


status_t
r5_media_get_running_virtual_surround(bool* enabled)
{
	if (enabled == NULL)
		return B_BAD_VALUE;

	app_info appInfo;
	if (be_roster->GetAppInfo(kAddonServerSignature, &appInfo) != B_OK)
		return B_NAME_NOT_FOUND;
	team_info teamInfo;
	if (get_team_info(appInfo.team, &teamInfo) != B_OK)
		return B_NAME_NOT_FOUND;

	// The mixer read the file when media_addon_server started it. A file
	// written later may hold another value.
	BPath path;
	if (find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path) == B_OK
		&& path.Append("kernel/drivers") == B_OK
		&& path.Append(kSurroundFile) == B_OK) {
		struct stat st;
		if (stat(path.Path(), &st) == 0) {
			bigtime_t bootTime = real_time_clock_usecs() - system_time();
			bigtime_t modified = (bigtime_t)st.st_mtim.tv_sec * 1000000
				+ st.st_mtim.tv_nsec / 1000;
			if (modified - bootTime > teamInfo.start_time)
				return B_BUSY;
		}
	}

	*enabled = r5_media_virtual_surround();
	return B_OK;
}


status_t
r5_media_restart_services()
{
	return shutdown_media_server();
}


status_t
r5_media_get_equalizer(r5_media_equalizer* equalizer)
{
	if (equalizer == NULL)
		return B_BAD_VALUE;

	server_get_equalizer_request request;
	server_get_equalizer_reply reply;
	status_t status = BPrivate::media::dataexchange::QueryServer(
		SERVER_GET_EQUALIZER, &request, sizeof(request), &reply,
		sizeof(reply));
	if (status != B_OK)
		return status;

	equalizer->on = reply.values.on;
	equalizer->bypass = reply.values.bypass;
	equalizer->gain = reply.values.gain;
	for (size_t i = 0; i < B_COUNT_OF(equalizer->bands); i++)
		equalizer->bands[i] = reply.values.bands[i];
	equalizer->active = reply.active;
	equalizer->status = reply.status;
	return B_OK;
}


status_t
r5_media_set_equalizer(const r5_media_equalizer& equalizer)
{
	server_set_equalizer_request request;
	server_set_equalizer_reply reply;
	request.values.on = equalizer.on;
	request.values.bypass = equalizer.bypass;
	request.values.gain = equalizer.gain;
	for (size_t i = 0; i < B_COUNT_OF(equalizer.bands); i++)
		request.values.bands[i] = equalizer.bands[i];
	return BPrivate::media::dataexchange::QueryServer(SERVER_SET_EQUALIZER,
		&request, sizeof(request), &reply, sizeof(reply));
}


status_t
r5_media_get_video_decoders(r5_media_video_decoder* decoders, int32* count)
{
	if (decoders == NULL || count == NULL || *count < 0)
		return B_BAD_VALUE;

	server_get_video_decoders_request request;
	server_get_video_decoders_reply reply;
	status_t status = BPrivate::media::dataexchange::QueryServer(
		SERVER_GET_VIDEO_DECODERS, &request, sizeof(request), &reply,
		sizeof(reply));
	if (status != B_OK)
		return status;

	*count = min_c(*count, reply.count);
	for (int32 i = 0; i < *count; i++) {
		const server_video_decoder& decoder = reply.decoders[i];
		decoders[i].team = decoder.team;
		decoders[i].hardware = decoder.hardware;
		decoders[i].width = decoder.width;
		decoders[i].height = decoder.height;
		strlcpy(decoders[i].format, decoder.format,
			sizeof(decoders[i].format));
	}
	return B_OK;
}
