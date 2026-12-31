/*
 * InfoWin.cpp - Media Player for the Haiku Operating System
 *
 * Copyright (C) 2006 Marcus Overhagen <marcus@overhagen.de>
 * Copyright 2015 Axel Dörfler <axeld@pinc-software.de>
 *
 * Released under the terms of the MIT license.
 */


#include "InfoWin.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Autolock.h>
// SPDX-SnippetEnd
#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Debug.h>
#include <LayoutBuilder.h>
#include <MediaDefs.h>
#include <Mime.h>
#include <Screen.h>
#include <String.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TextView.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Card.h>
#include <Path.h>
#include <R5Icons.h>
// SPDX-SnippetEnd

#include "Controller.h"
#include "ControllerObserver.h"
#include "LocationStringView.h"
#include "PlaylistItem.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "CoverLoader.h"
#include "DurationToString.h"
#include "FilePlaylistItem.h"
#include "NowPlayingView.h"
#include "TransportButton.h"
#include "WrappedStringView.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#define MIN_WIDTH 470
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaPlayer-InfoWin"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The cover of the song, or else the icon of the file. */
class PictureView : public BView {
public:
	PictureView()
		:
		BView("picture", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE
			| B_TRANSPARENT_BACKGROUND),
		fCover(NULL),
		fPicture(NULL)
	{
		const float side = player_pixels(48);
		SetExplicitSize(BSize(side - 1, side - 1));
		_MakePicture();
	}

	virtual ~PictureView()
	{
		delete fCover;
		delete fPicture;
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		if (fPicture == NULL)
			return;
		SetDrawingMode(B_OP_ALPHA);
		DrawBitmap(fPicture, BPoint(0, 0));
	}

	virtual void MessageReceived(BMessage* message)
	{
		// The corners of the cover follow the theme.
		if (message->what == B_COLORS_UPDATED)
			_MakePicture();
		BView::MessageReceived(message);
	}

	void SetTo(const char* path, const char* type)
	{
		fPath = path;
		fType = type;
		SetCover(NULL);
	}

	// Takes over the bitmap.
	void SetCover(BBitmap* cover)
	{
		delete fCover;
		fCover = cover;
		_MakePicture();
	}

private:
	void _MakePicture()
	{
		const float side = player_pixels(48);
		delete fPicture;
		fPicture = NULL;
		if (fCover != NULL)
			fPicture = make_cover_picture(fCover, side);
		if (fPicture == NULL && !fPath.IsEmpty())
			fPicture = r5_file_icon_bitmap(fPath, side);
		if (fPicture == NULL && !fType.IsEmpty())
			fPicture = r5_mime_icon_bitmap(fType, side);
		if (fPicture == NULL)
			fPicture = r5_mime_icon_bitmap(B_FILE_MIME_TYPE, side);
		Invalidate();
	}

	BString		fPath;
	BString		fType;
	BBitmap*	fCover;
	BBitmap*	fPicture;
};
// SPDX-SnippetEnd


// #pragma mark -


InfoWin::InfoWin(BPoint leftTop, Controller* controller)
	:
	BWindow(BRect(leftTop.x, leftTop.y, leftTop.x + MIN_WIDTH - 1,
		leftTop.y + 300), B_TRANSLATE("File info"), B_TITLED_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS | B_NOT_ZOOMABLE),
	fController(controller),
	fControllerObserver(new ControllerObserver(this,
		OBSERVE_FILE_CHANGES | OBSERVE_TRACK_CHANGES | OBSERVE_STAT_CHANGES))
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fPictureView = new PictureView;

	fFilenameView = new WrappedStringView("filename", "");
	fFilenameView->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
	fFilenameView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BFont nameFont(be_bold_font);
	nameFont.SetSize(be_plain_font->Size() * 1.17f);
	fFilenameView->SetFont(&nameFont);
	fKindView = _CreateInfo("kind");
	// SPDX-SnippetEnd

	// Create info views

	BStringView* containerLabel = _CreateLabel("containerLabel",
		B_TRANSLATE("Container"));
	fContainerInfo = _CreateInfo("container");

	fVideoSeparator = _CreateSeparator();
	fVideoLabel = _CreateLabel("videoLabel", B_TRANSLATE("Video"));
	fVideoFormatInfo = _CreateInfo("videoFormat");
	fVideoConfigInfo = _CreateInfo("videoConfig");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHDRInfo = _CreateInfo("hdr");
	fHDRInfo->SetText(B_TRANSLATE("HDR, shown as an ordinary picture"));
	// SPDX-SnippetEnd
	fDisplayModeLabel = _CreateLabel("displayModeLabel",
		B_TRANSLATE("Display mode"));
	fDisplayModeInfo = _CreateInfo("displayMode");

	fAudioSeparator = _CreateSeparator();
	fAudioLabel = _CreateLabel("audioLabel", B_TRANSLATE("Audio"));
	fAudioFormatInfo = _CreateInfo("audioFormat");
	fAudioConfigInfo = _CreateInfo("audioConfig");

	BStringView* durationLabel = _CreateLabel("durationLabel",
		B_TRANSLATE("Duration"));
	fDurationInfo = _CreateInfo("duration");

	BStringView* locationLabel = _CreateLabel("locationLabel",
		B_TRANSLATE("Location"));
	fLocationInfo = _CreateInfoLocation("location");

	fCopyrightSeparator = _CreateSeparator();
	fCopyrightLabel = _CreateLabel("copyrightLabel", B_TRANSLATE("Copyright"));
	fCopyrightInfo = _CreateInfo("copyright");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The name with its picture on a card, and everything else under it.
	BAppearanceKit::BCard* card = new BAppearanceKit::BCard("card",
		BAppearanceKit::B_CARD_DOCUMENT, B_HORIZONTAL);
	const float space = player_pixels(12);
	BGroupLayout* cardLayout = static_cast<BGroupLayout*>(card->GetLayout());
	cardLayout->SetInsets(space);
	cardLayout->SetSpacing(space);
	BLayoutBuilder::Group<>(cardLayout)
		.Add(fPictureView, 0)
		.AddGroup(B_VERTICAL, 0, 1)
			.AddGlue()
			.Add(fFilenameView)
			.Add(fKindView)
			.AddGlue()
			.End();

	BLayoutBuilder::Group<>(this, B_VERTICAL, space)
		.SetInsets(space)
		.Add(card)
		.AddGrid(space, player_pixels(3))
			.Add(containerLabel, 0, 0)
			.Add(fContainerInfo, 1, 0)
			.Add(fVideoSeparator, 0, 1)
			.Add(fVideoLabel, 0, 2)
			.Add(fVideoFormatInfo, 1, 2)
			.Add(fVideoConfigInfo, 1, 3)
			.Add(fHDRInfo, 1, 4)
			.Add(fDisplayModeLabel, 0, 5)
			.Add(fDisplayModeInfo, 1, 5)
			.Add(fAudioSeparator, 0, 6)
			.Add(fAudioLabel, 0, 7)
			.Add(fAudioFormatInfo, 1, 7)
			.Add(fAudioConfigInfo, 1, 8)
			.Add(_CreateSeparator(), 0, 9)
			.Add(durationLabel, 0, 10)
			.Add(fDurationInfo, 1, 10)
			.Add(_CreateSeparator(), 0, 11)
			.Add(locationLabel, 0, 12)
			.Add(fLocationInfo, 1, 12)
			.Add(fCopyrightSeparator, 0, 13)
			.Add(fCopyrightLabel, 0, 14)
			.Add(fCopyrightInfo, 1, 14)
			.SetColumnWeight(0, 0)
			.SetColumnWeight(1, 1)
			.End()
		.AddGlue();
	GetLayout()->SetExplicitMinSize(
		BSize(player_pixels(MIN_WIDTH), B_SIZE_UNSET));
	// SPDX-SnippetEnd

	fController->AddListener(fControllerObserver);
	Update();

	UpdateSizeLimits();

	// Move window on screen if needed
	BScreen screen(this);
	if (screen.Frame().bottom < Frame().bottom)
		MoveBy(0, screen.Frame().bottom - Frame().bottom);
	if (screen.Frame().right < Frame().right)
		MoveBy(0, screen.Frame().right - Frame().right);

	Show();
}


InfoWin::~InfoWin()
{
	fController->RemoveListener(fControllerObserver);
	delete fControllerObserver;
}


void
InfoWin::MessageReceived(BMessage* msg)
{
	switch (msg->what) {
		case MSG_CONTROLLER_FILE_FINISHED:
			break;
		case MSG_CONTROLLER_FILE_CHANGED:
			Update(INFO_ALL);
			break;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case MSG_COVER_LOADED:
			_CoverLoaded(msg);
			break;
		// SPDX-SnippetEnd
		case MSG_CONTROLLER_VIDEO_TRACK_CHANGED:
			Update(INFO_VIDEO | INFO_STATS);
			break;
		case MSG_CONTROLLER_AUDIO_TRACK_CHANGED:
			Update(INFO_AUDIO | INFO_STATS);
			break;
		case MSG_CONTROLLER_VIDEO_STATS_CHANGED:
		case MSG_CONTROLLER_AUDIO_STATS_CHANGED:
			Update(INFO_STATS);
			break;
		default:
			BWindow::MessageReceived(msg);
			break;
	}
}


bool
InfoWin::QuitRequested()
{
	Hide();
	return false;
}


void
InfoWin::Pulse()
{
	if (IsHidden())
		return;
	Update(INFO_STATS);
}


// #pragma mark -


void
InfoWin::Update(uint32 which)
{
	if (!fController->Lock())
		return;

	if ((which & INFO_FILE) != 0)
		_UpdateFile();

	// video track format information
	if ((which & INFO_VIDEO) != 0)
		_UpdateVideo();

	// audio track format information
	if ((which & INFO_AUDIO) != 0)
		_UpdateAudio();

	// statistics
	if ((which & INFO_STATS) != 0) {
		_UpdateDuration();
		// TODO: demux/video/audio/... perfs (Kb/info)
	}

	if ((which & INFO_TRANSPORT) != 0) {
		// Transport protocol info (file, http, rtsp, ...)
	}

	if ((which & INFO_COPYRIGHT)!=0)
		_UpdateCopyright();

	fController->Unlock();
}


void
InfoWin::_UpdateFile()
{
	if (fController->HasFile()) {
		const PlaylistItem* item = fController->Item();
		media_file_format fileFormat;
		status_t status = fController->GetFileFormatInfo(&fileFormat);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status == B_OK)
			fContainerInfo->SetText(fileFormat.pretty_name);
		else
			fContainerInfo->SetText(strerror(status));
		const FilePlaylistItem* file
			= dynamic_cast<const FilePlaylistItem*>(item);
		BPath path;
		if (file != NULL)
			path.SetTo(&file->Ref());
		fPictureView->SetTo(path.Path(),
			status == B_OK ? fileFormat.mime_type : NULL);
		if (file != NULL && fController->VideoTrackCount() == 0)
			load_cover(file->Ref(), &file->ImageRef(), BMessenger(this));
		// SPDX-SnippetEnd

		BString info;
		if (fController->GetLocation(&info) != B_OK)
			info = B_TRANSLATE("<unknown>");
		fLocationInfo->SetText(info.String());
		fLocationInfo->SetToolTip(info.String());
		fLocationInfo->CheckAndSetStyleForLink();

		if (fController->GetName(&info) != B_OK || info.IsEmpty())
			info = B_TRANSLATE("<unnamed media>");
		fFilenameView->SetText(info.String());
		fFilenameView->SetToolTip(info.String());
	} else {
		fFilenameView->SetText(B_TRANSLATE("<no media>"));
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fPictureView->SetTo(NULL, NULL);
		// SPDX-SnippetEnd
		fContainerInfo->SetText("-");
		fLocationInfo->SetText("-");
		fLocationInfo->CheckAndSetStyleForLink();
	}
}


void
InfoWin::_UpdateVideo()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool visible = fController->VideoTrackCount() > 0;
	BMessage metaData;
	const bool hdr = visible
		&& fController->GetVideoMetaData(fController->CurrentVideoTrack(),
			&metaData) == B_OK
		&& metaData.GetBool("hdr", false);
	// SPDX-SnippetEnd
	if (visible) {
		BString info;
		media_format format;
		media_raw_video_format videoFormat = {};
		status_t status = fController->GetEncodedVideoFormat(&format);
		if (status != B_OK) {
			info << "(" << strerror(status) << ")\n";
		} else if (format.type == B_MEDIA_ENCODED_VIDEO) {
			videoFormat = format.u.encoded_video.output;
			media_codec_info mci;
			status = fController->GetVideoCodecInfo(&mci);
			if (status != B_OK) {
				if (format.user_data_type == B_CODEC_TYPE_INFO) {
					info << (char *)format.user_data << " "
						<< B_TRANSLATE("(not supported)");
				} else
					info = strerror(status);
			} else
				info << mci.pretty_name; //<< "(" << mci.short_name << ")";
		} else if (format.type == B_MEDIA_RAW_VIDEO) {
			videoFormat = format.u.raw_video;
			info << B_TRANSLATE("raw video");
		} else
			info << B_TRANSLATE("unknown format");

		fVideoFormatInfo->SetText(info.String());

		info.SetToFormat(B_TRANSLATE_COMMENT("%" B_PRIu32 " × %" B_PRIu32,
			"The '×' is the Unicode multiplication sign U+00D7"),
			format.Width(), format.Height());

		// encoded has output as 1st field...
		char fpsString[20];
		snprintf(fpsString, sizeof(fpsString), B_TRANSLATE("%.3f fps"),
			videoFormat.field_rate);
		info << ", " << fpsString;

		fVideoConfigInfo->SetText(info.String());

		if (fController->IsOverlayActive())
			fDisplayModeInfo->SetText(B_TRANSLATE("Overlay"));
		else
			fDisplayModeInfo->SetText(B_TRANSLATE("DrawBitmap"));
	}

	fVideoSeparator->SetVisible(visible);
	_SetVisible(fVideoLabel, visible);
	_SetVisible(fVideoFormatInfo, visible);
	_SetVisible(fVideoConfigInfo, visible);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_SetVisible(fHDRInfo, hdr);
	// SPDX-SnippetEnd
	_SetVisible(fDisplayModeLabel, visible);
	_SetVisible(fDisplayModeInfo, visible);
}


void
InfoWin::_UpdateAudio()
{
	bool visible = fController->AudioTrackCount() > 0;
	if (visible) {
		BString info;
		media_format format;
		media_raw_audio_format audioFormat = {};

		status_t status = fController->GetEncodedAudioFormat(&format);
		if (status != B_OK) {
			info << "(" << strerror(status) << ")\n";
		} else if (format.type == B_MEDIA_ENCODED_AUDIO) {
			audioFormat = format.u.encoded_audio.output;
			media_codec_info mci;
			status = fController->GetAudioCodecInfo(&mci);
			if (status != B_OK) {
				if (format.user_data_type == B_CODEC_TYPE_INFO) {
					info << (char *)format.user_data << " "
						<< B_TRANSLATE("(not supported)");
				} else
					info = strerror(status);
			} else
				info = mci.pretty_name;
		} else if (format.type == B_MEDIA_RAW_AUDIO) {
			audioFormat = format.u.raw_audio;
			info = B_TRANSLATE("raw audio");
		} else
			info = B_TRANSLATE("unknown format");

		fAudioFormatInfo->SetText(info.String());

		int bitsPerSample = 8 * (audioFormat.format & media_raw_audio_format::B_AUDIO_SIZE_MASK);
		uint32 channelCount = audioFormat.channel_count;
		float sr = audioFormat.frame_rate;

		info.Truncate(0);

		if (bitsPerSample > 0) {
			char bitString[20];
			snprintf(bitString, sizeof(bitString), B_TRANSLATE("%d Bit"),
				bitsPerSample);
			info << bitString << " ";
		}

		static BStringFormat channelFormat(B_TRANSLATE(
			"{0, plural, =1{Mono} =2{Stereo} other{# Channels}}"));
		channelFormat.Format(info, channelCount);

		info << ", ";
		if (sr > 0.0) {
			char rateString[20];
			snprintf(rateString, sizeof(rateString),
				B_TRANSLATE("%.3f kHz"), sr / 1000);
			info << rateString;
		} else {
			BString rateString = B_TRANSLATE("%d kHz");
			rateString.ReplaceFirst("%d", "??");
			info << rateString;
		}
		if (format.type == B_MEDIA_ENCODED_AUDIO) {
			float br = format.u.encoded_audio.bit_rate;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Bits, of which a thousand are a kilobit.
			if (br > 0.0) {
				char string[32];
				snprintf(string, sizeof(string), B_TRANSLATE("%d kb/s"),
					(int)roundf(br / 1000));
				info << ", " << string;
			}
			// SPDX-SnippetEnd
		}

		fAudioConfigInfo->SetText(info.String());
	}

	fAudioSeparator->SetVisible(visible);
	_SetVisible(fAudioLabel, visible);
	_SetVisible(fAudioFormatInfo, visible);
	_SetVisible(fAudioConfigInfo, visible);
}


void
InfoWin::_UpdateDuration()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_UpdateKind();
	// SPDX-SnippetEnd
	if (!fController->HasFile()) {
		fDurationInfo->SetText("-");
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	char text[64];
	duration_to_string(fController->TimeDuration() / 1000000, text,
		sizeof(text));
	fDurationInfo->SetText(text);
	// SPDX-SnippetEnd
}


void
InfoWin::_UpdateCopyright()
{
	BString info;

	bool visible = fController->HasFile()
		&& fController->GetCopyright(&info) == B_OK && !info.IsEmpty();
	if (visible)
		fCopyrightInfo->SetText(info.String());

	fCopyrightSeparator->SetVisible(visible);
	_SetVisible(fCopyrightLabel, visible);
	_SetVisible(fCopyrightInfo, visible);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The line under the name: what it is, and how long. */
void
InfoWin::_UpdateKind()
{
	BString kind;
	if (fController->HasFile()) {
		if (fController->VideoTrackCount() > 0)
			kind = B_TRANSLATE("Video");
		else if (fController->AudioTrackCount() > 0)
			kind = B_TRANSLATE("Audio");
		const bigtime_t duration = fController->TimeDuration();
		if (duration > 0) {
			char text[64];
			duration_to_string(duration / 1000000, text, sizeof(text));
			if (!kind.IsEmpty())
				kind << " \xc2\xb7 ";
			kind << text;
		}
	}
	fKindView->SetText(kind);
}


void
InfoWin::_CoverLoaded(BMessage* message)
{
	entry_ref ref;
	BMessage archive;
	if (message->FindRef("ref", &ref) != B_OK
		|| message->FindMessage("cover", &archive) != B_OK) {
		return;
	}
	// Another song may be open by now.
	{
		BAutolock _(fController);
		const FilePlaylistItem* file = fController->HasFile()
			? dynamic_cast<const FilePlaylistItem*>(fController->Item())
			: NULL;
		if (file == NULL || file->Ref() != ref
			|| fController->VideoTrackCount() > 0) {
			return;
		}
	}
	BBitmap* cover = new BBitmap(&archive);
	if (cover->InitCheck() == B_OK)
		fPictureView->SetCover(cover);
	else
		delete cover;
}
// SPDX-SnippetEnd


// #pragma mark -


BStringView*
InfoWin::_CreateLabel(const char* name, const char* label)
{
	BStringView* view = new BStringView(name, label);
	view->SetAlignment(B_ALIGN_RIGHT);

	return view;
}


BStringView*
InfoWin::_CreateInfo(const char* name)
{
	BStringView* view = new BStringView(name, "");
	view->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	view->SetTruncation(B_TRUNCATE_SMART);

	return view;
}


LocationStringView*
InfoWin::_CreateInfoLocation(const char* name)
{
	LocationStringView* view = new LocationStringView(name, "");
	view->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	view->SetTruncation(B_TRUNCATE_SMART);

	return view;
}


BLayoutItem*
InfoWin::_CreateSeparator()
{
	return BSpaceLayoutItem::CreateVerticalStrut(
		be_control_look->ComposeSpacing(B_USE_HALF_ITEM_SPACING));
}


void
InfoWin::_SetVisible(BView* view, bool visible)
{
	bool hidden = view->IsHidden(view);
	if (hidden && visible)
		view->Show();
	else if (!hidden && !visible)
		view->Hide();
}
