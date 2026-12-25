/*
 * Copyright 2003-2026, Haiku. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval
 *		François Revol
 *		Marcus Overhagen
 *		Jonas Sundström
 *		Axel Dörfler, axeld@pinc-software.de.
 *		Stephan Aßmus <superstippi@gmx.de>
 *		Puck Meerburg, puck@puckipedia.nl
 *		John Scipione, jscipione@gmail.com
 */


/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */


//! Volume control, and media shortcuts in Deskbar


#include <new>
#include <stdio.h>

#include <Alert.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <IconUtils.h>
#include <MenuItem.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Resources.h>
#include <Roster.h>
#include <String.h>
#include <StringView.h>
#include <TextView.h>
#include <ToolTip.h>
#include <ToolTipManager.h>

#include "desklink.h"
#include "MixerControl.h"
#include "VolumeControl.h"
#include "VolumeWindow.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Icons.h>
#include <R5UI.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Media.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaReplicant"


static const uint32 kMsgOpenMediaSettings = 'mese';

static const char* kReplicantName = "MediaReplicant";
	// R5 name needed: the Sound page of Settings adds and removes the
	// replicant by this name ("Show volume in the Deskbar")

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The output devices in the menu (issue #5679): a click makes one the
// default output, with the call the Sound page uses (libr5media). It runs
// in a thread of its own, so a slow media server does not stop the Deskbar.
static const uint32 kMsgSetOutput = 'dlSo';
static const uint32 kMsgOpenSoundSettings = 'dlSs';


static status_t
set_default_output(void* data)
{
	dormant_node_info* info = (dormant_node_info*)data;
	r5_media_set_default_audio_device(B_PHYSICAL_OUTPUT, *info);
	delete info;
	return B_OK;
}
// SPDX-SnippetEnd


class VolumeToolTip : public BTextToolTip {
public:
	VolumeToolTip(int32 which = VOLUME_USE_MIXER)
		:
		BTextToolTip(""),
		fWhich(which),
		fMuteMessage(B_TRANSLATE("Muted"))
	{
	}

	virtual ~VolumeToolTip()
	{
	}

	void SetWhich(int32 which)
	{
		fWhich = which;
	}

	void SetMuteMessage(const char* message)
	{
		fMuteMessage = (message == NULL ? "" : message);
	}

	void Update(MixerControl* control)
	{
		if (control == NULL)
			return;

		BTextView* view = dynamic_cast<BTextView*>(View());
		if (view == NULL)
			return;

		if (!Lock())
			return;

		if (control->IsMuted()) {
			view->SetText(fMuteMessage.String());
		} else {
			BString text;
			text.SetToFormat(B_TRANSLATE("%g dB"), control->Volume());
			view->SetText(text.String());
		}

		Unlock();
	}

private:
	int32			fWhich;
	BString			fMuteMessage;
};


class MediaReplicant : public BView {
public:
							MediaReplicant(BRect frame, const char* name,
								uint32 resizeMask = B_FOLLOW_ALL,
								uint32 flags = B_WILL_DRAW | B_NAVIGABLE
									| B_PULSE_NEEDED);
							MediaReplicant(BMessage* archive);

	virtual					~MediaReplicant();

	// archiving overrides
	static	MediaReplicant*	Instantiate(BMessage* data);
	virtual	status_t		Archive(BMessage* data, bool deep = true) const;

	// BView overrides
	virtual void			AttachedToWindow();
	virtual void			MouseDown(BPoint point);
	virtual void			Draw(BRect updateRect);
	virtual void			MessageReceived(BMessage* message);

private:
			status_t		_LaunchByPath(const char* path);
			status_t		_LaunchBySignature(const char* signature);
			void			_Launch(const char* prettyName,
								const char* signature, directory_which base,
								const char* fileName);
			void			_Init();
			BBitmap*		_LoadIcon(BResources& resources, const char* name);

			status_t		_DisconnectMixer();
			status_t		_ConnectMixer();

			MixerControl*	fMixerControl;
			BBitmap*		fIcon;
			BBitmap*		fMutedIcon;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// the tray look, its own copy (external review, 23 Nov 2026)
			struct r5_tray_look	fTrayLook;
// SPDX-SnippetEnd
};


//	#pragma mark -


MediaReplicant::MediaReplicant(BRect frame, const char* name, uint32 resizeMask, uint32 flags)
	:
	BView(frame, name, resizeMask, flags),
	fMixerControl(NULL),
	fIcon(NULL),
	fMutedIcon(NULL)
{
	_Init();
}


MediaReplicant::MediaReplicant(BMessage* message)
	:
	BView(message),
	fMixerControl(NULL),
	fIcon(NULL),
	fMutedIcon(NULL)
{
	_Init();
}


MediaReplicant::~MediaReplicant()
{
	delete fIcon;
	delete fMutedIcon;

	_DisconnectMixer();
}


MediaReplicant*
MediaReplicant::Instantiate(BMessage* data)
{
	if (!validate_instantiation(data, kReplicantName))
		return NULL;

	return new(std::nothrow) MediaReplicant(data);
}


status_t
MediaReplicant::Archive(BMessage* data, bool deep) const
{
	status_t status = BView::Archive(data, deep);
	if (status < B_OK)
		return status;

	return data->AddString("add_on", kAppSignature);
}


void
MediaReplicant::AttachedToWindow()
{
	AdoptParentColors();
	SetDrawingMode(B_OP_OVER);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fTrayLook = r5_deskbar_tray_look();
// SPDX-SnippetEnd

	_ConnectMixer();

	BView::AttachedToWindow();
}


void
MediaReplicant::Draw(BRect rect)
{
	bool isMuted = false;
	if (fMixerControl != NULL && fMixerControl->IsConnected())
		isMuted = fMixerControl->IsMuted();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Default (R5) Deskbar: the speaker as a line symbol in the tray's one
	// colour, a cross when muted (docs/ICONS.md, "Tray symbols")
	if (fTrayLook.style == R5_TRAY_STYLE_SYMBOLS) {
		r5_glyph_draw(this, isMuted ? R5_GLYPH_VOLUME_OFF : R5_GLYPH_VOLUME,
			Bounds(), fTrayLook.color);
		return;
	}
// SPDX-SnippetEnd
	DrawBitmap(isMuted ? fMutedIcon : fIcon);
}


void
MediaReplicant::MouseDown(BPoint where)
{
	if (Looper() == NULL || Looper()->CurrentMessage() == NULL)
		return;

	uint32 buttons;
	if (Looper()->CurrentMessage()->FindInt32("buttons", (int32*)&buttons) != B_OK)
		buttons = 0;

	BPoint whereScreen;
	if (Looper()->CurrentMessage()->FindPoint("screen_where", &whereScreen) != B_OK)
		whereScreen = ConvertToScreen(where);

	if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
		BPopUpMenu* menu = new BPopUpMenu("", false, false);
		menu->SetFont(be_plain_font);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The output devices, the current one ticked (issue #5679).
		BMessage devices;
		dormant_node_info current;
		bool hasCurrent = r5_media_get_default_audio_device(
			B_PHYSICAL_OUTPUT, &current) == B_OK;
		int32 deviceCount = 0;
		if (r5_media_get_audio_devices(B_PHYSICAL_OUTPUT, &devices) == B_OK) {
			const void* data;
			ssize_t size;
			for (int32 i = 0; devices.FindData("device", B_RAW_TYPE, i, &data,
					&size) == B_OK; i++) {
				if (size != sizeof(dormant_node_info))
					continue;
				const dormant_node_info* info
					= (const dormant_node_info*)data;
				BMessage* message = new BMessage(kMsgSetOutput);
				message->AddData("device", B_RAW_TYPE, info, size);
				BMenuItem* device = new BMenuItem(info->name, message);
				device->SetMarked(hasCurrent && info->addon == current.addon
					&& info->flavor_id == current.flavor_id);
				menu->AddItem(device);
				deviceCount++;
			}
		}
		if (deviceCount == 0) {
			BMenuItem* none = new BMenuItem(B_TRANSLATE("No sound output"),
				NULL);
			none->SetEnabled(false);
			menu->AddItem(none);
		}

		menu->AddSeparatorItem();

		BMenuItem* item;

		item = new BMenuItem(B_TRANSLATE("Mute"), new BMessage(kMsgToggleMute));
		if (fMixerControl != NULL)
			item->SetMarked(fMixerControl->IsMuted());
		menu->AddItem(item);

		item = new BMenuItem(B_TRANSLATE("Beep"), new BMessage(kMsgToggleBeep));
		if (fMixerControl != NULL)
			item->SetMarked(fMixerControl->Beep());
		menu->AddItem(item);

		menu->AddSeparatorItem();

		menu->AddItem(new BMenuItem(
			B_TRANSLATE("Sound settings" B_UTF8_ELLIPSIS),
			new BMessage(kMsgOpenSoundSettings)));
		menu->AddItem(new BMenuItem(B_TRANSLATE("Media" B_UTF8_ELLIPSIS),
			new BMessage(kMsgOpenMediaSettings)));
// SPDX-SnippetEnd

		menu->SetTargetForItems(this);
		BRect menuFrame(whereScreen - BPoint(4, 4), whereScreen + BPoint(4, 4));
		menu->Go(whereScreen, true, false, menuFrame, true);
	} else if ((buttons & B_TERTIARY_MOUSE_BUTTON) != 0) {
		if (fMixerControl != NULL)
			fMixerControl->SetMuted(!fMixerControl->IsMuted());

		VolumeToolTip* tip = dynamic_cast<VolumeToolTip*>(ToolTip());
		if (tip != NULL && fMixerControl != NULL) {
			tip->Update(fMixerControl);
			ShowToolTip(tip);
		}
	} else {
		BRect windowFrame(whereScreen, BSize(207, 19));
		VolumeWindow* window = new VolumeWindow(windowFrame);
		window->Show();
	}

	BView::MouseDown(where);
}


void
MediaReplicant::MessageReceived(BMessage* message)
{
	switch (message->what) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case R5_DESKBAR_TRAY_STYLE_CHANGED:
			// its own copy (external review, 23 Nov 2026)
			r5_tray_look_update(&fTrayLook, message);
			Invalidate();
			break;

// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgOpenMediaSettings:
			// Media is an application since issue #5679; the signature
			// finds it, the path is only the fallback.
			_Launch("Media", "application/x-vnd.Haiku-Media",
				B_SYSTEM_APPS_DIRECTORY, "Media");
			break;

		case kMsgOpenSoundSettings:
			r5_settings_open_page("sound");
			break;

		case kMsgSetOutput:
		{
			const void* data;
			ssize_t size;
			if (message->FindData("device", B_RAW_TYPE, &data, &size) != B_OK
				|| size != sizeof(dormant_node_info)) {
				break;
			}
			dormant_node_info* info = new(std::nothrow) dormant_node_info(
				*(const dormant_node_info*)data);
			if (info == NULL)
				break;
			thread_id thread = spawn_thread(&set_default_output,
				"set default output", B_NORMAL_PRIORITY, info);
			if (thread < 0 || resume_thread(thread) != B_OK) {
				// A thread that never ran is killed, so it cannot start
				// later with the info deleted here.
				if (thread >= 0)
					kill_thread(thread);
				delete info;
			}
			break;
		}
// SPDX-SnippetEnd

		case kMsgToggleBeep:
		{
			if (fMixerControl == NULL)
				break;

			BMenuItem* item;
			if (message->FindPointer("source", (void**)&item) != B_OK)
				break;

			if (!item->IsEnabled())
				break;

			item->SetMarked(!item->IsMarked());
			fMixerControl->SetBeep(item->IsMarked());
			break;
		}

		case kMsgToggleMute:
		{
			if (fMixerControl == NULL)
				break;

			BMenuItem* item;
			if (message->FindPointer("source", (void**)&item) != B_OK)
				break;

			if (!item->IsEnabled())
				break;

			item->SetMarked(!item->IsMarked());
			fMixerControl->SetMuted(item->IsMarked());
			break;
		}

		case B_MOUSE_WHEEL_CHANGED:
		{
			float deltaY;
			if (message->FindFloat("be:wheel_delta_y", &deltaY) == B_OK
				&& deltaY != 0 && fMixerControl != NULL) {
				fMixerControl->ChangeVolumeBy(deltaY < 0 ? 6 : -6);

				VolumeToolTip* tip = dynamic_cast<VolumeToolTip*>(ToolTip());
				if (tip != NULL) {
					tip->Update(fMixerControl);
					ShowToolTip(tip);
				}
			}
			break;
		}

		case B_MEDIA_NEW_PARAMETER_VALUE:
		{
			if (fMixerControl != NULL && !fMixerControl->IsConnected())
				return;

			VolumeToolTip* tip = dynamic_cast<VolumeToolTip*>(ToolTip());
			if (tip != NULL)
				tip->Update(fMixerControl);

			Invalidate();
			break;
		}

		case B_MEDIA_SERVER_STARTED:
			_ConnectMixer();
			break;

		case B_MEDIA_SERVER_QUIT:
			_DisconnectMixer();
			break;

		case B_MEDIA_NODE_CREATED:
		{
			// It's not enough to wait for B_MEDIA_SERVER_STARTED message, as
			// the mixer will still be getting loaded by the media server
			media_node mixerNode;
			media_node_id mixerNodeID;
			BMediaRoster* roster = BMediaRoster::CurrentRoster();
			if (roster != NULL
				&& message->FindInt32("media_node_id", &mixerNodeID) == B_OK
				&& roster->GetNodeFor(mixerNodeID, &mixerNode) == B_OK) {
				if (mixerNode.kind == B_SYSTEM_MIXER)
					_ConnectMixer();

				roster->ReleaseNode(mixerNode);
				Invalidate();
			}
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case B_SCREEN_CHANGED:
			// sharp for the scale the desktop has now
			_Init();
			Invalidate();
			BView::MessageReceived(message);
			break;
// SPDX-SnippetEnd

		default:
			BView::MessageReceived(message);
			break;
	}
}


status_t
MediaReplicant::_LaunchByPath(const char* path)
{
	entry_ref ref;
	status_t status = get_ref_for_path(path, &ref);
	if (status != B_OK)
		return status;

	status = be_roster->Launch(&ref);
	if (status != B_ALREADY_RUNNING)
		return status;

	// The application runs already, bring it to front

	app_info appInfo;
	status = be_roster->GetAppInfo(&ref, &appInfo);
	if (status != B_OK)
		return status;

	return be_roster->ActivateApp(appInfo.team);
}


status_t
MediaReplicant::_LaunchBySignature(const char* signature)
{
	status_t status = be_roster->Launch(signature);
	if (status != B_ALREADY_RUNNING)
		return status;

	// The application runs already, bring it to front

	app_info appInfo;
	status = be_roster->GetAppInfo(signature, &appInfo);
	if (status != B_OK)
		return status;

	return be_roster->ActivateApp(appInfo.team);
}


void
MediaReplicant::_Launch(const char* prettyName, const char* signature,
	directory_which base, const char* fileName)
{
	BPath path;
	status_t status = find_directory(base, &path);
	if (status == B_OK)
		path.Append(fileName);

	// launch the application
	if (_LaunchBySignature(signature) != B_OK
		&& _LaunchByPath(path.Path()) != B_OK) {
		BString message = B_TRANSLATE("Couldn't launch ");
		message << prettyName;

		BAlert* alert = new BAlert(
			B_TRANSLATE_COMMENT("desklink", "Title of an alert box"), 
			message.String(), B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go();
	}
}


void
MediaReplicant::_Init()
{
	image_info info;
	if (our_image(info) == B_OK) {
		BFile file(info.name, B_READ_ONLY);
		if (file.InitCheck() == B_OK) {
			BResources resources(&file);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			delete fIcon;
			delete fMutedIcon;
// SPDX-SnippetEnd
			fIcon = _LoadIcon(resources, "SpeakerBox");
			fMutedIcon = _LoadIcon(resources, "SpeakerBoxMuted");
		}
	}
}


BBitmap*
MediaReplicant::_LoadIcon(BResources& resources, const char* name)
{
	size_t size;
	const void* data = resources.LoadResource(B_VECTOR_ICON_TYPE, name, &size);
	if (data == NULL)
		return NULL;

	// Scale tray icon
	BBitmap* icon = new BBitmap(Bounds(), B_RGBA32);
	if (icon->InitCheck() != B_OK
		|| BIconUtils::GetVectorIcon((const uint8*)data, size, icon) != B_OK) {
		delete icon;
		return NULL;
	}

	return icon;
}


status_t
MediaReplicant::_DisconnectMixer()
{
	BMediaRoster* roster = BMediaRoster::CurrentRoster();
	if (roster == NULL)
		return B_ERROR;

	roster->StopWatching(this, B_MEDIA_SERVER_STARTED);
	roster->StopWatching(this, B_MEDIA_SERVER_QUIT);
	roster->StopWatching(this, B_MEDIA_NODE_CREATED);

	if (fMixerControl == NULL)
		return B_OK;

	if (fMixerControl->MuteNode() != media_node::null)
		roster->StopWatching(this, fMixerControl->MuteNode(), B_MEDIA_NEW_PARAMETER_VALUE);

	delete fMixerControl;
	fMixerControl = NULL;

	return B_OK;
}


status_t
MediaReplicant::_ConnectMixer()
{
	_DisconnectMixer();

	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return B_ERROR;

	roster->StartWatching(this, B_MEDIA_SERVER_STARTED);
	roster->StartWatching(this, B_MEDIA_SERVER_QUIT);
	roster->StartWatching(this, B_MEDIA_NODE_CREATED);

	fMixerControl = new(std::nothrow) MixerControl();
	if (fMixerControl == NULL)
		return B_NO_MEMORY;

	const char* errorString = NULL;
	float volume = 0.0f;
	fMixerControl->Connect(&volume, &errorString);

	if (errorString != NULL && *errorString != '\0') {
		SetToolTip(errorString);
		delete fMixerControl;
		fMixerControl = NULL;
		return B_ERROR;
	}

	VolumeToolTip* tip = new VolumeToolTip(fMixerControl->VolumeWhich());
	SetToolTip(tip);
	tip->Update(fMixerControl);

	if (fMixerControl->MuteNode() != media_node::null)
		roster->StartWatching(this, fMixerControl->MuteNode(), B_MEDIA_NEW_PARAMETER_VALUE);

	return B_OK;
}


//	#pragma mark -


extern "C" BView*
instantiate_deskbar_item(float maxWidth, float maxHeight)
{
	return new MediaReplicant(BRect(0, 0, maxHeight - 1, maxHeight - 1),
		kReplicantName);
}
