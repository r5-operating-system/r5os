/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "MediaAppWindow.h"

#include <AdminLock.h>
#include <Application.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MediaRoster.h>
#include <R5Icons.h>
#include <Resources.h>

#include <string.h>

#include "AudioDevicesView.h"
#include "ChannelEQView.h"
#include "DiagnosticsView.h"
#include "MediaPage.h"
#include "MidiSettingsView.h"
#include "MixerView.h"
#include "RoutingView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Media window"


namespace {


// Today's SoundFont choice, unchanged, until the MIDI step (#5680 step 3).
class MidiPage : public MediaPage {
public:
	MidiPage()
		:
		MediaPage("midi")
	{
		BLayoutBuilder::Group<>(this)
			.Add(new MidiSettingsView());
	}
};


}	// namespace


MediaAppWindow::MediaAppWindow()
	:
	BSettingsWindow(B_TRANSLATE_SYSTEM_NAME("Media"),
		B_TRANSLATE_SYSTEM_NAME("Media")),
	fPageCount(0),
	fCurrent(NULL)
{
	_AddPage("devices", B_TRANSLATE("Audio Devices"),
		B_TRANSLATE("Inputs, outputs and how each device runs"),
		new AudioDevicesView());
	_AddPage("routing", B_TRANSLATE("Routing"),
		B_TRANSLATE("Patch any output to any input"),
		new RoutingView());
	_AddPage("mixer", B_TRANSLATE("Mixer"),
		B_TRANSLATE("One channel strip per source, with level meters"),
		new MixerView());
	_AddPage("eq", B_TRANSLATE("Channel EQ"),
		B_TRANSLATE("10-band graphic EQ on an output"),
		new ChannelEQView());
	_AddPage("midi", B_TRANSLATE("MIDI"),
		B_TRANSLATE("The SoundFont the built-in synthesizer plays"),
		new MidiPage());
	_AddPage("diagnostics", B_TRANSLATE("Diagnostics"),
		B_TRANSLATE("When audio drops out or stops"),
		new DiagnosticsView());

	// The window of the mockup and of Settings: 1030 by 610 pixels at any
	// font size, as Settings (docs/design/mockup-media-app.html). A page
	// that needs more height makes the window taller (BSettingsWindow).
	ResizeTo(1030, 610);
	CenterOnScreen();

	// The bottom row is the lock, Revert and Defaults, as in Settings. The
	// Engine Buffer, Headphone Surround and USB layout menus stay gray
	// until it is open.
	SetLockShown(true);

	_WatchServer();
	PageSelected(CurrentPage());
}


MediaAppWindow::~MediaAppWindow()
{
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster != NULL) {
		roster->StopWatching(BMessenger(this), B_MEDIA_SERVER_STARTED);
		roster->StopWatching(BMessenger(this), B_MEDIA_SERVER_QUIT);
	}
}


bool
MediaAppWindow::QuitRequested()
{
	PrepareToQuit();
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


void
MediaAppWindow::PrepareToQuit()
{
	if (fCurrent != NULL)
		fCurrent->Hidden();
}


void
MediaAppWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_MEDIA_SERVER_STARTED:
		case B_MEDIA_SERVER_QUIT:
		{
			bool running = message->what == B_MEDIA_SERVER_STARTED;
			if (running)
				_WatchServer();
			for (int32 i = 0; i < fPageCount; i++)
				fPages[i]->MediaServicesChanged(running);
			_UpdateButtons();
			break;
		}
		case kMsgAdminLockChanged:
		{
			// The window reads the lock first.
			BSettingsWindow::MessageReceived(message);
			bool unlocked = IsUnlocked();
			for (int32 i = 0; i < fPageCount; i++)
				fPages[i]->LockChanged(unlocked);
			break;
		}

		default:
			BSettingsWindow::MessageReceived(message);
			break;
	}
}


void
MediaAppWindow::Revert()
{
	if (fCurrent != NULL && fCurrent->CanRevert())
		fCurrent->Revert();
}


void
MediaAppWindow::Defaults()
{
	if (fCurrent != NULL && fCurrent->HasDefaults())
		fCurrent->Defaults();
}


void
MediaAppWindow::PageSelected(const char* id)
{
	MediaPage* page = _PageFor(id);
	if (page == fCurrent)
		return;
	if (fCurrent != NULL)
		fCurrent->Hidden();
	fCurrent = page;
	if (fCurrent != NULL)
		fCurrent->Shown();
	_UpdateButtons();
}


BBitmap*
MediaAppWindow::PageIcon(const char* id, float side)
{
	// Haiku's own icons, kept in Media's resources (MediaPageIcons.rdef),
	// drawn at the size shown. No preferences wrench.
	struct page_icon {
		const char* page;
		const char* icon;
	};
	const page_icon icons[] = {
		{ "devices", "Misc_Speaker_Box" },
		{ "routing", "App_Cortex" },
		{ "mixer", "Prefs_Media" },
		{ "eq", "App_Pulse" },
		{ "midi", "App_MidiPlayer" },
		{ "diagnostics", "Server_Debug" },
	};
	const char* name = NULL;
	for (uint32 i = 0; i < B_COUNT_OF(icons); i++) {
		if (strcmp(id, icons[i].page) == 0)
			name = icons[i].icon;
	}
	BResources* resources = BApplication::AppResources();
	if (name == NULL || resources == NULL)
		return BSettingsWindow::PageIcon(id, side);
	size_t size = 0;
	const void* data = resources->LoadResource('VICN', name, &size);
	if (data == NULL)
		return BSettingsWindow::PageIcon(id, side);
	return r5_vector_icon_bitmap((const uint8*)data, size, side);
}


void
MediaAppWindow::_AddPage(const char* id, const char* label,
	const char* description, MediaPage* page)
{
	if (fPageCount >= (int32)B_COUNT_OF(fPages)) {
		delete page;
		return;
	}
	fPages[fPageCount] = page;
	fPageIDs[fPageCount] = id;
	fPageCount++;
	AddPage(id, label, description, page);
}


MediaPage*
MediaAppWindow::_PageFor(const char* id) const
{
	if (id == NULL)
		return NULL;
	for (int32 i = 0; i < fPageCount; i++) {
		if (strcmp(fPageIDs[i], id) == 0)
			return fPages[i];
	}
	return NULL;
}


void
MediaAppWindow::_UpdateButtons()
{
	SetRevertEnabled(fCurrent != NULL && fCurrent->CanRevert());
	SetDefaultsEnabled(fCurrent != NULL && fCurrent->HasDefaults());
}


void
MediaAppWindow::_WatchServer()
{
	// media_server keeps the watch; a restarted server has lost it.
	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return;
	BMessenger messenger(this);
	roster->StopWatching(messenger, B_MEDIA_SERVER_STARTED);
	roster->StopWatching(messenger, B_MEDIA_SERVER_QUIT);
	roster->StartWatching(messenger, B_MEDIA_SERVER_STARTED);
	roster->StartWatching(messenger, B_MEDIA_SERVER_QUIT);
}
