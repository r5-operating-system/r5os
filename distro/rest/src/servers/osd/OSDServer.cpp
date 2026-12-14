/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include "OSDServer.h"

#include <OnScreenDisplay.h>

#include "LevelWindow.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <OS.h>
#include <String.h>

#include <r5_keyboard_light.h>


typedef void (*device_callback)(const char* path, void* context);


//!	Calls \a callback for every device below \a directory, one level of
//!	driver names deep (<directory>/<driver>/<n>).
static void
for_each_device(const char* directory, device_callback callback,
	void* context)
{
	DIR* drivers = opendir(directory);
	if (drivers == NULL)
		return;
	while (dirent* driver = readdir(drivers)) {
		if (strcmp(driver->d_name, ".") == 0
			|| strcmp(driver->d_name, "..") == 0) {
			continue;
		}
		BString folder;
		folder.SetToFormat("%s/%s", directory, driver->d_name);
		DIR* devices = opendir(folder.String());
		if (devices == NULL)
			continue;
		while (dirent* device = readdir(devices)) {
			if (strcmp(device->d_name, ".") == 0
				|| strcmp(device->d_name, "..") == 0) {
				continue;
			}
			BString path;
			path.SetToFormat("%s/%s", folder.String(), device->d_name);
			callback(path.String(), context);
		}
		closedir(devices);
	}
	closedir(drivers);
}


static void
start_keyboard_light_watcher(const char* path, void* context)
{
	char* copy = strdup(path);
	if (copy == NULL)
		return;
	thread_id thread = spawn_thread(
		(thread_func)context, "keyboard light", B_LOW_PRIORITY, copy);
	if (thread < 0 || resume_thread(thread) != B_OK)
		free(copy);
}


static void
write_microphone_light(const char* path, void* context)
{
	int fd = open(path, O_WRONLY);
	if (fd < 0)
		return;
	int32 on = *(bool*)context ? 1 : 0;
	write(fd, &on, sizeof(on));
	close(fd);
}
// SPDX-SnippetEnd


OSDServer::OSDServer(status_t& error)
	:
	BServer(kOSDServerSignature, true, &error),
	fLevelWindow(NULL)
{
}


void
OSDServer::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgShowLevel:
			// the message that started the server can come before
			// B_READY_TO_RUN, so the window is made when it is needed
			if (fLevelWindow == NULL) {
				fLevelWindow = new LevelWindow();
				// running, but hidden until there is a level to show
				fLevelWindow->Hide();
				fLevelWindow->Show();
			}
			fLevelWindow->PostMessage(message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (message->GetInt32("kind", B_OSD_VOLUME) == B_OSD_MICROPHONE)
				_SetMicrophoneLights(message->GetBool("muted", false));
// SPDX-SnippetEnd
			break;

		default:
			BServer::MessageReceived(message);
			break;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
OSDServer::ReadyToRun()
{
	// The keyboard light: the firmware changes it, the drivers report the
	// level (r5_keyboard_light.h). Their devices are there from the start.
	for_each_device(R5_KEYBOARD_LIGHT_DIRECTORY, start_keyboard_light_watcher,
		(void*)&_WatchKeyboardLight);
}


/*!	Reads one keyboard light device: the first read is the level now, each
	later one returns when the firmware changed it, and shows it.
*/
status_t
OSDServer::_WatchKeyboardLight(void* data)
{
	char* path = (char*)data;
	int fd = open(path, O_RDONLY);
	free(path);
	if (fd < 0)
		return B_ERROR;

	bool first = true;
	while (true) {
		r5_keyboard_light light;
		ssize_t bytes = read(fd, &light, sizeof(light));
		if (bytes == B_INTERRUPTED)
			continue;
		if (bytes != (ssize_t)sizeof(light) || light.maximum <= 0)
			break;
		if (first) {
			first = false;
			continue;
		}
		BMessage message(kMsgShowLevel);
		message.AddInt32("kind", B_OSD_KEYBOARD_LIGHT);
		message.AddFloat("level", (float)light.level / light.maximum);
		message.AddInt32("steps", light.maximum);
		be_app->PostMessage(&message);
	}
	close(fd);
	return B_OK;
}


/*!	The light in a microphone mute key that the firmware does not switch
	itself follows the input mute that setvolume shows.
*/
void
OSDServer::_SetMicrophoneLights(bool muted)
{
	for_each_device(R5_MICROPHONE_LIGHT_DIRECTORY, write_microphone_light,
		&muted);
}
// SPDX-SnippetEnd


//	#pragma mark -


int
main(int argc, char** argv)
{
	status_t error;
	OSDServer server(error);
	if (error != B_OK)
		return 1;

	server.Run();
	return 0;
}
