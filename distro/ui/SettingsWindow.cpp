/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 * The frame of Aomi's settings window (distro/apps/aomi/AomiSettings.cpp,
 * Nov 2026), moved here when Writan became its second user
 * (docs/design/WRITAN.md, round 1 decisions).
 */


#include "SettingsWindow.h"

#include <AdminLock.h>
#include <AppFileInfo.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <File.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <Roster.h>
#include <ScrollView.h>
#include <String.h>

#include <PageHeader.h>
#include <R5Icons.h>
#include <Sidebar.h>
#include <SidebarItem.h>

#include <math.h>
#include <new>
#include <vector>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5ui: Settings window"


namespace BAppearanceKit {


static const uint32 kMsgPage = 'r5Sp';
static const uint32 kMsgRevert = 'r5Sr';
static const uint32 kMsgDefaults = 'r5Sd';
static const uint32 kMsgLock = 'r5Sl';
static const uint32 kMsgLockTick = 'r5St';

// A grant runs out on its own; the lock shows that within 2 s, as Settings.
static const bigtime_t kLockTickInterval = 2000000;


struct PageEntry {
	BString		id;
	BString		label;
	BString		description;
};


struct BSettingsWindow::Data {
	std::vector<PageEntry>	pages;
	int32					current;
	BSidebar*				list;
	BPageHeader*			header;
	BCardLayout*			cards;
	BButton*				revert;
	BButton*				defaults;
	BButton*				lock;
	BMessageRunner*			lockRunner;
	bool					unlocked;
	float					lockHeight;
};


//! The window's unit: the plain font at 13 is 1 (Aomi's window, R5 Settings).
static float
unit()
{
	return be_plain_font->Size() / 13.0f;
}


BSettingsWindow::BSettingsWindow(const char* title, const char* eyebrow)
	:
	BWindow(BRect(0, 0, 799, 519), title, B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fData(new(std::nothrow) Data)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	if (fData == NULL)
		return;
	fData->current = -1;
	float u = unit();

	fData->list = new BSidebar("pages");
	fData->list->SetSelectionMessage(new BMessage(kMsgPage));
	BScrollView* scroll = new BScrollView("pages-scroll", fData->list, 0,
		false, false, B_PLAIN_BORDER);
	scroll->SetViewUIColor(B_LIST_BACKGROUND_COLOR);
	scroll->SetExplicitMinSize(BSize(200, 160));
	scroll->SetExplicitMaxSize(BSize(200, B_SIZE_UNLIMITED));

	fData->header = new BPageHeader("heading");
	fData->header->SetEyebrow(eyebrow);

	BView* deck = new BView("deck", 0);
	fData->cards = new BCardLayout();
	deck->SetLayout(fData->cards);
	deck->SetExplicitMinSize(BSize(u * 520, u * 300));

	fData->revert = new BButton("revert", B_TRANSLATE("Revert"),
		new BMessage(kMsgRevert));
	fData->defaults = new BButton("defaults", B_TRANSLATE("Defaults"),
		new BMessage(kMsgDefaults));
	// The lock is as high as Revert and Defaults, and a little wider than
	// high (Settings: 38 by 34 units).
	fData->lock = new BButton("lock", NULL, new BMessage(kMsgLock));
	fData->lockRunner = NULL;
	fData->unlocked = false;
	fData->lockHeight = ceilf(fData->revert->PreferredSize().Height());
	r5_button_set_lock(fData->lock, true, fData->lockHeight);
	BSize lockSize(ceilf(fData->lockHeight * 38 / 34), fData->lockHeight);
	fData->lock->SetExplicitMinSize(lockSize);
	fData->lock->SetExplicitMaxSize(lockSize);
	fData->lock->SetExplicitPreferredSize(lockSize);
	fData->lock->SetToolTip(B_TRANSLATE("Unlock"));
	fData->lock->Hide();

	BLayoutBuilder::Group<>(this, B_VERTICAL, u * 12)
		.SetInsets(u * 12)
		.AddGroup(B_HORIZONTAL, u * 14, 1)
			.Add(scroll)
			.AddGroup(B_VERTICAL, u * 12, 1)
				.Add(fData->header)
				.Add(deck, 1)
				.AddGroup(B_HORIZONTAL, u * 6, 0)
					.Add(fData->lock)
					.AddGlue()
					.Add(fData->revert)
					.Add(fData->defaults)
					.End()
				.End()
			.End();

	ResizeTo(floorf(u * 900), floorf(u * 580));
	CenterOnScreen();
}


BSettingsWindow::~BSettingsWindow()
{
	if (fData != NULL)
		delete fData->lockRunner;
	delete fData;
}


status_t
BSettingsWindow::AddPage(const char* id, const char* label,
	const char* description, BView* page)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (id == NULL || label == NULL || page == NULL)
		return B_BAD_VALUE;
	for (size_t i = 0; i < fData->pages.size(); i++) {
		if (fData->pages[i].id == id)
			return B_NAME_IN_USE;
	}
	PageEntry entry;
	entry.id = id;
	entry.label = label;
	entry.description = description != NULL ? description : "";
	fData->pages.push_back(entry);

	BBitmap* icon = PageIcon(id, floorf(unit() * 24));
	fData->list->AddItem(new BSidebarItem(label, id, icon));
	delete icon;
	fData->cards->AddView(page);
	if (fData->current < 0)
		_ShowPage(0);
	return B_OK;
}


int32
BSettingsWindow::CountPages() const
{
	return fData != NULL ? (int32)fData->pages.size() : 0;
}


status_t
BSettingsWindow::SelectPage(const char* id)
{
	if (fData == NULL || id == NULL)
		return B_BAD_VALUE;
	for (size_t i = 0; i < fData->pages.size(); i++) {
		if (fData->pages[i].id == id) {
			_ShowPage((int32)i);
			return B_OK;
		}
	}
	return B_NAME_NOT_FOUND;
}


const char*
BSettingsWindow::CurrentPage() const
{
	if (fData == NULL || fData->current < 0)
		return NULL;
	return fData->pages[fData->current].id.String();
}


void
BSettingsWindow::SetRevertEnabled(bool enabled)
{
	if (fData != NULL)
		fData->revert->SetEnabled(enabled);
}


void
BSettingsWindow::SetDefaultsEnabled(bool enabled)
{
	if (fData != NULL)
		fData->defaults->SetEnabled(enabled);
}


void
BSettingsWindow::SetLockShown(bool shown)
{
	if (fData == NULL || shown == !fData->lock->IsHidden(fData->lock))
		return;
	if (shown) {
		fData->lock->Show();
		_ReloadLock(false);
		BMessage tick(kMsgLockTick);
		fData->lockRunner = new BMessageRunner(BMessenger(this), &tick,
			kLockTickInterval);
	} else {
		fData->lock->Hide();
		delete fData->lockRunner;
		fData->lockRunner = NULL;
	}
}


bool
BSettingsWindow::IsUnlocked() const
{
	return fData != NULL && fData->unlocked;
}


void
BSettingsWindow::_ReloadLock(bool notify)
{
	bool administrator = false;
	bool unlocked = false;
	r5_admin_query(administrator, unlocked);
	bool changed = unlocked != fData->unlocked;
	fData->unlocked = unlocked;
	r5_button_set_lock(fData->lock, !unlocked, fData->lockHeight);
	fData->lock->SetToolTip(unlocked ? B_TRANSLATE("Lock")
		: B_TRANSLATE("Unlock"));
	// The prompt sends kMsgAdminLockChanged itself; a change found here is
	// sent the same way, so the subclass hears of both.
	if (changed && notify)
		PostMessage(kMsgAdminLockChanged);
}


void
BSettingsWindow::_ShowPage(int32 index)
{
	if (index < 0 || index >= CountPages())
		return;
	bool changed = index != fData->current;
	fData->current = index;
	const PageEntry& entry = fData->pages[index];
	fData->cards->SetVisibleItem(index);
	fData->header->SetTitle(entry.label.String());
	fData->header->SetSubtitle(entry.description.String());
	// The heading's icon square is 48 units (docs/LIBR5.md).
	BBitmap* icon = PageIcon(entry.id.String(), floorf(unit() * 48));
	fData->header->SetIcon(icon);
	delete icon;
	if (fData->list->CurrentSelection() != index) {
		BMessage* message = fData->list->SelectionMessage() != NULL
			? new BMessage(*fData->list->SelectionMessage()) : NULL;
		fData->list->SetSelectionMessage(NULL);
		fData->list->Select(index);
		fData->list->SetSelectionMessage(message);
	}
	if (changed)
		PageSelected(entry.id.String());
}


void
BSettingsWindow::MessageReceived(BMessage* message)
{
	if (fData == NULL) {
		BWindow::MessageReceived(message);
		return;
	}
	switch (message->what) {
		case kMsgPage:
			_ShowPage(fData->list->CurrentSelection());
			break;
		case kMsgRevert:
			Revert();
			break;
		case kMsgDefaults:
			Defaults();
			break;
		case kMsgLock:
			// An open lock closes at once; a closed one asks (Yes or No on
			// Sign in's screen), which sends kMsgAdminLockChanged.
			if (fData->unlocked) {
				r5_admin_relock();
				_ReloadLock(true);
			} else
				r5_admin_prompt_unlock(BMessenger(this));
			break;
		case kMsgLockTick:
			if (!fData->lock->IsHidden(fData->lock))
				_ReloadLock(true);
			break;
		case kMsgAdminLockChanged:
			_ReloadLock(false);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
BSettingsWindow::Revert()
{
}


void
BSettingsWindow::Defaults()
{
}


void
BSettingsWindow::PageSelected(const char* id)
{
}


BBitmap*
BSettingsWindow::PageIcon(const char* id, float side)
{
	app_info info;
	if (be_app == NULL || be_app->GetAppInfo(&info) != B_OK)
		return NULL;
	BFile file(&info.ref, B_READ_ONLY);
	BAppFileInfo appInfo(&file);
	uint8* data = NULL;
	size_t size = 0;
	if (appInfo.GetIcon(&data, &size) != B_OK)
		return NULL;
	BBitmap* icon = r5_vector_icon_bitmap(data, size, side);
	delete[] data;
	return icon;
}


void BSettingsWindow::_ReservedSettingsWindow1() {}
void BSettingsWindow::_ReservedSettingsWindow2() {}
void BSettingsWindow::_ReservedSettingsWindow3() {}
void BSettingsWindow::_ReservedSettingsWindow4() {}


}	// namespace BAppearanceKit
