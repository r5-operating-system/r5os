/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
/*
 * The Deskbar item "Play on": what a TV plays (BCastPlayer, docs/design/
 * CHROMECAST.md), and the AirPlay speaker that gets the sound of this computer.
 */
#include "AirPlayLog.h"
#include <R5Icons.h>
#include <R5UI.h>
#include "AirPlayMessages.h"

#include <Application.h>
#include <Archivable.h>
#include <CastKit.h>
#include <Catalog.h>
#include <Deskbar.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <String.h>
#include <View.h>

#include <image.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <arpa/inet.h>
#include <unistd.h>

#include <r5_mdns.h>

#include <new>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AirPlay: Deskbar item"


static status_t
our_image(image_info& image)
{
	int32 cookie = 0;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &image) == B_OK) {
		if ((char*)our_image >= (char*)image.text
			&& (char*)our_image <= (char*)image.text + image.text_size)
			return B_OK;
	}
	return B_ERROR;
}


enum {
	kMsgMenuOpened		= 'poMo',	// "menu" (BMessenger)
	kMsgSpeakersFound	= 'poSp',	// "name", "host", "port" and "ipv4" of each
	kMsgTVPlay			= 'poPl',
	kMsgTVPause			= 'poPa',
	kMsgTVStop			= 'poSt'
};

// What was found is new enough for this long.
static const bigtime_t kSearchAgain = 10000000;
static const int32 kMaxLabelLength = 48;


/*!	The name of a part of the menu: bold, and not to be chosen. */
class HeadingItem : public BMenuItem {
public:
	HeadingItem(const char* label)
		:
		BMenuItem(label, NULL)
	{
		SetEnabled(false);
	}

protected:
	virtual void GetContentSize(float* width, float* height)
	{
		BMenuItem::GetContentSize(width, height);
		if (width != NULL)
			*width = ceilf(be_bold_font->StringWidth(Label()));
	}

	virtual void DrawContent()
	{
		BMenu* menu = Menu();
		BFont font;
		menu->GetFont(&font);
		font_height metrics;
		font.GetHeight(&metrics);
		menu->MovePenBy(0, ceilf(metrics.ascent));
		menu->SetFont(be_bold_font);
		menu->SetHighColor(ui_color(B_MENU_ITEM_TEXT_COLOR));
		menu->DrawString(Label());
		menu->SetFont(&font);
	}
};


/*!	What plays on the TV, and where the sound of this computer goes. */
class PlayOnMenu : public BPopUpMenu {
public:
	PlayOnMenu(const BMessenger& owner, const BMessage& speakers,
			bool searching)
		:
		BPopUpMenu("play on", false, false),
		fOwner(owner),
		fServer(kAirPlaySignature),
		fHint(NULL),
		fSpeakerCount(0)
	{
		_AddTV();

		BMessage status;
		BMessage request(kMsgAirPlayGetStatus);
		if (fServer.IsValid() && fServer.SendMessage(&request, &status, 300000,
				300000) == B_OK) {
			fCurrent = status.GetString("host", "");
		}

		AddItem(new HeadingItem(
			B_TRANSLATE("Play this computer's sound on")));
		BMenuItem* item = new BMenuItem(B_TRANSLATE("This computer"),
			new BMessage(kMsgAirPlayStopSend));
		item->SetTarget(fServer);
		item->SetMarked(fCurrent.IsEmpty());
		AddItem(item);
		fHint = new BMenuItem(B_TRANSLATE("Searching" B_UTF8_ELLIPSIS), NULL);
		fHint->SetEnabled(false);
		AddItem(fHint);
		AddSeparatorItem();
		item = new BMenuItem(
			B_TRANSLATE("AirPlay can play on this computer"), NULL);
		item->SetEnabled(false);
		AddItem(item);

		_AddSpeakers(speakers, !searching);
	}

	virtual void AttachedToWindow()
	{
		BPopUpMenu::AttachedToWindow();
		BMessage opened(kMsgMenuOpened);
		opened.AddMessenger("menu", BMessenger(this));
		fOwner.SendMessage(&opened, (BHandler*)NULL, 0);
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == kMsgSpeakersFound)
			_AddSpeakers(*message, true);
		else
			BPopUpMenu::MessageReceived(message);
	}

private:
	void _AddTV()
	{
		BCastKit::BCastPlayer player;
		BCastKit::BCastStatus status;
		if (player.GetStatus(&status, 300000) != B_OK || !status.IsActive())
			return;
		BString name(status.DeviceName());
		AddItem(new HeadingItem(name.TruncateChars(kMaxLabelLength)));
		BString title(status.Title());
		title.TruncateChars(kMaxLabelLength);
		if (!status.IsPicture() && status.Position() > 0) {
			char time[64];
			const int32 seconds = (int32)(status.Position() / 1000000);
			snprintf(time, sizeof(time), ", %" B_PRId32 ":%02" B_PRId32 ":%02"
				B_PRId32, seconds / 3600, seconds / 60 % 60, seconds % 60);
			title << time;
		}
		BMenuItem* item = new BMenuItem(title, NULL);
		item->SetEnabled(false);
		AddItem(item);

		const bool paused = status.State() == BCastKit::B_CAST_PAUSED;
		if (!status.IsPicture()) {
			item = paused
				? new BMenuItem(B_TRANSLATE("Play"), new BMessage(kMsgTVPlay))
				: new BMenuItem(B_TRANSLATE("Pause"),
					new BMessage(kMsgTVPause));
			item->SetTarget(fOwner);
			AddItem(item);
		}
		item = new BMenuItem(B_TRANSLATE("Stop"), new BMessage(kMsgTVStop));
		item->SetTarget(fOwner);
		AddItem(item);
		AddSeparatorItem();
	}

	/*!	Adds the speakers that are not there yet, under the others: nothing
		moves under the mouse.
	*/
	void _AddSpeakers(const BMessage& speakers, bool done)
	{
		const char* name;
		const char* host;
		for (int32 i = 0; speakers.FindString("name", i, &name) == B_OK
				&& speakers.FindString("host", i, &host) == B_OK; i++) {
			bool known = false;
			for (int32 j = 0; j < CountItems() && !known; j++) {
				const BMessage* message = ItemAt(j)->Message();
				known = message != NULL && strcmp(message->GetString("host",
					""), host) == 0;
			}
			if (known)
				continue;
			BString label(B_TRANSLATE("%speaker% (AirPlay)"));
			BString shortName(name);
			label.ReplaceFirst("%speaker%",
				shortName.TruncateChars(kMaxLabelLength));
			BMessage* message = new BMessage(kMsgAirPlayPlayTo);
			message->AddString("host", host);
			message->AddInt32("port", speakers.GetInt32("port", i, 0));
			message->AddInt32("ipv4", speakers.GetInt32("ipv4", i, 0));
			BMenuItem* item = new BMenuItem(label, message);
			item->SetTarget(fServer);
			item->SetMarked(fCurrent == host);
			// Above the hint, or above the line of the last part.
			AddItem(item, fHint != NULL ? IndexOf(fHint) : CountItems() - 2);
			fSpeakerCount++;
		}
		if (!done || fHint == NULL)
			return;
		if (fSpeakerCount == 0)
			fHint->SetLabel(B_TRANSLATE("No AirPlay speakers found"));
		else {
			RemoveItem(fHint);
			delete fHint;
			fHint = NULL;
		}
	}

			BMessenger			fOwner;
			BMessenger			fServer;
			BString				fCurrent;
			BMenuItem*			fHint;
			int32				fSpeakerCount;
};


class AirPlayReplicant : public BView {
public:
	AirPlayReplicant(BRect frame)
		:
		BView(frame, kAirPlayDeskbarItem, B_FOLLOW_NONE, B_WILL_DRAW),
		fSearch(-1),
		fLastSearch(-kSearchAgain)
	{
	}

	AirPlayReplicant(BMessage* archive)
		:
		BView(archive),
		fSearch(-1),
		fLastSearch(-kSearchAgain)
	{
	}

	virtual ~AirPlayReplicant()
	{
		// Its code goes with this add-on. It takes a second at most.
		if (fSearch >= 0) {
			status_t result;
			wait_for_thread(fSearch, &result);
		}
	}

	static BArchivable* Instantiate(BMessage* archive);

	virtual status_t Archive(BMessage* archive, bool deep = true) const
	{
		status_t err = BView::Archive(archive, deep);
		if (err != B_OK)
			return err;
		archive->RemoveName("class");
		err = archive->AddString("class", "AirPlayReplicant");
		if (err == B_OK) {
			archive->RemoveName("add_on");
			err = archive->AddString("add_on", kAirPlayTraySignature);
		}
		return err;
	}

	virtual void AttachedToWindow()
	{
		r5_airplay_log("replicant", "AttachedToWindow frame %.0fx%.0f",
			Bounds().Width() + 1, Bounds().Height() + 1);
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		fTrayLook = r5_deskbar_tray_look();
		SetToolTip(B_TRANSLATE("Play on"));
		BView::AttachedToWindow();
	}

	virtual void Draw(BRect)
	{
		// Default (R5) Deskbar: the AirPlay line symbol in the tray's one
		// colour (docs/ICONS.md, "Tray symbols"); the blue "A" otherwise
		if (fTrayLook.style == R5_TRAY_STYLE_SYMBOLS) {
			r5_glyph_draw(this, R5_GLYPH_AIRPLAY, Bounds(),
				fTrayLook.color);
			return;
		}
		BRect r = Bounds();
		SetHighColor(0, 140, 210);
		r5_fill_ellipse(this, r.InsetByCopy(1, 1));
		SetHighColor(255, 255, 255);
		BFont font(be_bold_font);
		float size = r.Height() - 6;
		if (size < 9)
			size = 9;
		font.SetSize(size);
		SetFont(&font);
		const char* label = "A";
		float w = StringWidth(label);
		font_height fh;
		GetFontHeight(&fh);
		DrawString(label, BPoint((r.Width() - w) / 2,
			(r.Height() + fh.ascent - fh.descent) / 2));
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == R5_DESKBAR_TRAY_STYLE_CHANGED) {
			r5_tray_look_update(&fTrayLook, message);
			Invalidate();
			return;
		}
		switch (message->what) {
			case kMsgMenuOpened:
				if (message->FindMessenger("menu", &fMenu) == B_OK
					&& fSearch < 0) {
					// The search was done before the menu was there.
					fSpeakers.what = kMsgSpeakersFound;
					fMenu.SendMessage(&fSpeakers, (BHandler*)NULL, 0);
				}
				break;
			case kMsgSpeakersFound:
			{
				status_t result;
				wait_for_thread(fSearch, &result);
				fSearch = -1;
				fLastSearch = system_time();
				fSpeakers = *message;
				if (fMenu.IsValid())
					fMenu.SendMessage(&fSpeakers, (BHandler*)NULL, 0);
				break;
			}
			case kMsgTVPlay:
				BCastKit::BCastPlayer().Play();
				break;
			case kMsgTVPause:
				BCastKit::BCastPlayer().Pause();
				break;
			case kMsgTVStop:
				BCastKit::BCastPlayer().Stop();
				break;
			default:
				BView::MessageReceived(message);
				break;
		}
	}

	virtual void MouseDown(BPoint where)
	{
		// The menu opens at once, with what was found before. What the search
		// finds comes into the open menu.
		const bool search = fSearch < 0
			&& system_time() - fLastSearch > kSearchAgain;
		PlayOnMenu* menu = new PlayOnMenu(BMessenger(this), fSpeakers,
			search || fSearch >= 0);
		menu->SetAsyncAutoDestruct(true);
		if (search)
			_Search();
		ConvertToScreen(&where);
		menu->Go(where, true, true, true);
	}

private:
			void				_Search();
	static	status_t			_SearchThread(void* view);

	// the tray look, its own copy (external review, 23 Nov 2026)
	struct r5_tray_look	fTrayLook;

			// what the last search found, and the menu that is open
			BMessage			fSpeakers;
			BMessenger			fMenu;
			thread_id			fSearch;
			bigtime_t			fLastSearch;
};


void
AirPlayReplicant::_Search()
{
	fSearch = spawn_thread(&_SearchThread, "search speakers", B_NORMAL_PRIORITY,
		new BMessenger(this));
	if (fSearch >= 0)
		resume_thread(fSearch);
}


/*static*/ status_t
AirPlayReplicant::_SearchThread(void* _owner)
{
	BMessenger* owner = (BMessenger*)_owner;
	BMessage found(kMsgSpeakersFound);
	r5_mdns_service* services
		= new(std::nothrow) r5_mdns_service[R5_MDNS_MAX_SERVICES];
	const int count = services != NULL ? r5_mdns_browse("_raop._tcp.local",
		services, R5_MDNS_MAX_SERVICES, 900) : 0;
	char self[128];
	if (gethostname(self, sizeof(self)) != 0)
		strlcpy(self, "r5os", sizeof(self));
	for (int i = 0; i < count; i++) {
		const r5_mdns_service& service = services[i];
		if (service.port == 0 || service.addr.s_addr == 0
			|| strcasestr(service.name, self) != NULL) {
			continue;
		}
		const char* at = strchr(service.name, '@');
		found.AddString("name", at != NULL ? at + 1 : service.name);
		char host[INET_ADDRSTRLEN];
		inet_ntop(AF_INET, &service.addr, host, sizeof(host));
		found.AddString("host", host);
		found.AddInt32("port", service.port);
		found.AddInt32("ipv4", (int32)ntohl(service.addr.s_addr));
	}
	delete[] services;
	owner->SendMessage(&found);
	delete owner;
	return B_OK;
}


_EXPORT BArchivable*
AirPlayReplicant::Instantiate(BMessage* archive)
{
	r5_airplay_log("replicant", "Instantiate");
	if (!validate_instantiation(archive, "AirPlayReplicant"))
		return NULL;
	return new AirPlayReplicant(archive);
}


extern "C" _EXPORT BView*
instantiate_deskbar_item(float /*maxWidth*/, float maxHeight)
{
	r5_airplay_log("replicant", "instantiate_deskbar_item height %.0f",
		maxHeight);
	(void)&AirPlayReplicant::Instantiate;
	return new AirPlayReplicant(BRect(0, 0, maxHeight - 1, maxHeight - 1));
}


status_t
r5_install_airplay_deskbar()
{
	BDeskbar deskbar;
	bool running = deskbar.IsRunning();
	bool has = running && deskbar.HasItem(kAirPlayDeskbarItem);
	r5_airplay_log("install", "deskbar running=%d has=%d count=%ld",
		running, has, running ? (long)deskbar.CountItems() : -1L);
	if (!running)
		return B_ERROR;
	if (has)
		return B_OK;

	BPath path;
	status_t err = find_directory(B_SYSTEM_SERVERS_DIRECTORY, &path);
	if (err == B_OK)
		err = path.Append("airplay_deskbar");

	BEntry entry;
	if (err == B_OK)
		err = entry.SetTo(path.Path());
	if (err != B_OK || !entry.Exists()) {
		image_info info;
		err = our_image(info);
		if (err == B_OK) {
			path.SetTo(info.name);
			err = entry.SetTo(path.Path());
		}
	}

	r5_airplay_log("install", "addon path %s exists=%d err=%s",
		path.Path() != NULL ? path.Path() : "(null)",
		entry.Exists(), strerror(err));
	if (err != B_OK)
		return err;

	entry_ref ref;
	err = entry.GetRef(&ref);
	if (err != B_OK) {
		r5_airplay_log("install", "GetRef %s", strerror(err));
		return err;
	}

	int32 id = -1;
	err = deskbar.AddItem(&ref, &id);
	r5_airplay_log("install", "AddItem -> %s (id %ld) has=%d",
		strerror(err), (long)id, deskbar.HasItem(kAirPlayDeskbarItem));
	return err;
}


class AirPlayTrayApp : public BApplication {
public:
	AirPlayTrayApp()
		:
		BApplication(kAirPlayTraySignature),
		fTries(0)
	{
	}

	virtual void ReadyToRun()
	{
		r5_airplay_log("tray", "ReadyToRun");
		SetPulseRate(1000000);
		_TryInstall();
	}

	virtual void Pulse()
	{
		_TryInstall();
	}

private:
			void				_TryInstall()
			{
				if (r5_install_airplay_deskbar() == B_OK || ++fTries >= 30)
					Quit();
			}

			int32				fTries;
};


int
main()
{
	r5_airplay_log("tray", "main");
	AirPlayTrayApp app;
	app.Run();
	r5_airplay_log("tray", "main exit");
	return 0;
}
