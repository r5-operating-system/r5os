/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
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
 */


#include "MainWindow.h"

#include "MessageWindow.h"
#include "ReadingView.h"
#include "Sendan.h"
#include "SendanPrefs.h"

#include <Alert.h>
#include <Application.h>
#include <Beep.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <DateFormat.h>
#include <DateTimeFormat.h>
#include <Directory.h>
#include <Entry.h>
#include <Font.h>
#include <Messenger.h>
#include <Node.h>
#include <ObjectList.h>
#include <E-mail.h>
#include <File.h>
#include <FindDirectory.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <List.h>
#include <MailDaemon.h>
#include <MailSettings.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>
#include <NodeInfo.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <PrintJob.h>
#include <R5Icons.h>
#include <R5Storage.h>
#include <R5UI.h>
#include <UnicodeChar.h>
#include <Roster.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <SplitView.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TimeFormat.h>

#include <ChromeView.h>
#include <SourceListView.h>
#include <SummaryListView.h>
#include <TextField.h>
#include <TextView.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <BMCPrivate.h>
#include <MenuPrivate.h>
#include <mail_util.h>

#include <algorithm>
#include <ctype.h>
#include <math.h>
#include <new>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <vector>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindow"


using BAppearanceKit::BSourceListItem;
using BAppearanceKit::BSourceListView;
using BAppearanceKit::BSummaryListItem;
using BAppearanceKit::BSummaryListView;
using BAppearanceKit::BSummaryTitleView;


static const char* kSettingsName = "Sendan";
static const char* kUnreadId = "builtin:unread";
static const char* kAttachmentsId = "builtin:attachments";
static const bigtime_t kMarkReadDelay = 2000000;
static const bigtime_t kSearchDelay = 300000;

enum {
	kRelayList		= 0,
	kRelayCounter	= 1
};

enum {
	kColumnFrom		= 0,
	kColumnSubject	= 1,
	kColumnWhen		= 2
};

enum {
	kActionRead		= 0,
	kActionReply	= 1,
	kActionTrash	= 2
};


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


// Hands the live updates of one query to the window, so the window can
// tell the list's query from the unread count's.
class QueryRelay : public BHandler {
public:
	QueryRelay(MainWindow* window, int32 kind)
		:
		BHandler("query relay"),
		fWindow(window),
		fKind(kind)
	{
	}

	virtual void MessageReceived(BMessage* message)
	{
		// The loader's batches come this way too.
		if (message->what == B_QUERY_UPDATE)
			fWindow->QueryUpdate(fKind, message);
		else
			fWindow->MessageReceived(message);
	}

private:
	MainWindow*	fWindow;
	int32		fKind;
};


// The line at the bottom: the number of messages, like Tracker's count.
class StatusLine : public BStringView {
public:
	StatusLine()
		:
		BStringView("status", "")
	{
		BFont font(be_plain_font);
		font.SetSize(be_plain_font->Size() * 11 / 12);
		SetFont(&font);
		SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			ui_color(B_PANEL_TEXT_COLOR), 150));
		float u = unit();
		SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(20 * u) - 1));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(20 * u) - 1));
	}

	virtual void Draw(BRect updateRect)
	{
		BRect bounds = Bounds();
		SetLowColor(ViewColor());
		FillRect(bounds, B_SOLID_LOW);
		SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			B_DARKEN_2_TINT));
		StrokeLine(bounds.LeftTop(), bounds.RightTop());
		SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			ui_color(B_PANEL_TEXT_COLOR), 150));
		font_height height;
		GetFontHeight(&height);
		DrawString(Text(), BPoint(roundf(10 * unit()),
			roundf((bounds.top + 1 + bounds.bottom + height.ascent
				- height.descent) / 2)));
		(void)updateRect;
	}
};


// The order of the list, for BOutlineListView's sort functions, which take
// no argument.
static int32 sSortColumn = kColumnWhen;
static bool sSortAscending = false;


static int
compare_records(const MailRecord* first, const MailRecord* second)
{
	int result = 0;
	switch (sSortColumn) {
		case kColumnFrom:
			result = strcasecmp(first->from.String(), second->from.String());
			break;
		case kColumnSubject:
			result = strcasecmp(first->subject.String(),
				second->subject.String());
			break;
		default:
			break;
	}
	if (result == 0)
		result = first->when < second->when ? -1
			: first->when > second->when ? 1 : 0;
	return sSortAscending ? result : -result;
}


static bool
record_before(const MailRecord* first, const MailRecord* second)
{
	return compare_records(first, second) < 0;
}


// What groups a conversation: MAIL:thread, which libmail writes (the
// subject without "Re:" and the like), or the subject for an older message.
static BString
thread_key(const MailRecord* record)
{
	BString key(record->thread.Length() > 0 ? record->thread
		: record->subject);
	// Messages without a subject are not one conversation: libmail's
	// filter gives each of them the thread "No Subject" (code review W5).
	BString bare(key);
	bare.Trim();
	if (bare.IsEmpty() || bare == "No Subject") {
		BString own("\x01");
		own << record->node.device << ":" << record->node.node;
		return own;
	}
	for (bool again = true; again;) {
		again = false;
		key.Trim();
		const char* prefixes[] = {"re:", "fw:", "fwd:", "aw:", "wg:", NULL};
		for (int32 i = 0; prefixes[i] != NULL; i++) {
			if (key.IFindFirst(prefixes[i]) == 0) {
				key.Remove(0, strlen(prefixes[i]));
				again = true;
			}
		}
	}
	key.ToLower();
	return key;
}


// The rank of a folder in the column: Inbox, Drafts, Sent, Junk and Trash
// first, as the mockup shows them, then the rest by name.
int32
sendan_folder_rank(const char* name)
{
	const struct { const char* name; int32 rank; } known[] = {
		{"inbox", 0}, {"in", 0},
		{"drafts", 1}, {"draft", 1},
		{"sent", 2}, {"sent items", 2}, {"sent mail", 2}, {"sent messages", 2},
		{"junk", 3}, {"spam", 3}, {"junk e-mail", 3}, {"junk email", 3},
		{"trash", 4}, {"deleted items", 4}, {"deleted messages", 4},
		{"bin", 4},
		{NULL, 5}
	};
	for (int32 i = 0; known[i].name != NULL; i++) {
		if (strcasecmp(name, known[i].name) == 0)
			return known[i].rank;
	}
	return 5;
}


struct FolderEntry {
	BString		label;
	BString		leaf;
	BPath		path;
	int32		rank;
};


static bool
folder_before(const FolderEntry& first, const FolderEntry& second)
{
	if (first.rank != second.rank)
		return first.rank < second.rank;
	return strcasecmp(first.label.String(), second.label.String()) < 0;
}


static void
collect_folders(const BPath& root, const BString& prefix,
	std::vector<FolderEntry>& folders, int32 depth)
{
	BDirectory directory(root.Path());
	BEntry entry;
	while (depth < 8 && directory.GetNextEntry(&entry) == B_OK) {
		if (!entry.IsDirectory())
			continue;
		FolderEntry folder;
		entry.GetPath(&folder.path);
		folder.leaf = folder.path.Leaf();
		folder.label = prefix;
		folder.label << folder.leaf;
		folder.rank = prefix.Length() == 0
			? sendan_folder_rank(folder.leaf) : 5;
		folders.push_back(folder);
		BString inner(folder.label);
		inner << "/";
		collect_folders(folder.path, inner, folders, depth + 1);
	}
}


// #pragma mark - search


// A pattern for a BQuery that finds text anywhere in an attribute, upper or
// lower case alike, as Tracker's Find window builds one: each letter as
// [aA], the query's own characters escaped.
static BString
query_pattern(const BString& text)
{
	BString pattern("*");
	const char* next = text.String();
	while (*next != '\0') {
		const char* start = next;
		uint32 c = BUnicodeChar::FromUTF8(&next);
		if (next == start)
			break;
		if (c < 128 && isalpha(c)) {
			pattern << '[' << (char)tolower(c) << (char)toupper(c) << ']';
			continue;
		}
		// A letter outside ASCII as both its cases too, é as [éÉ] (code
		// review W14).
		uint32 lower = BUnicodeChar::ToLower(c);
		uint32 upper = BUnicodeChar::ToUpper(c);
		if (c >= 128 && lower != upper) {
			char buffer[8];
			char* end = buffer;
			pattern << '[';
			BUnicodeChar::ToUTF8(lower, &end);
			pattern.Append(buffer, end - buffer);
			end = buffer;
			BUnicodeChar::ToUTF8(upper, &end);
			pattern.Append(buffer, end - buffer);
			pattern << ']';
			continue;
		}
		if (c < 128 && strchr("*?[]\\\"'", c) != NULL)
			pattern << '\\';
		pattern.Append(start, next - start);
	}
	pattern << "*";
	return pattern;
}


// `text` in lower case, also outside ASCII, for "This folder".
static BString
fold_case(const BString& text)
{
	BString folded;
	const char* next = text.String();
	while (*next != '\0') {
		const char* start = next;
		uint32 c = BUnicodeChar::FromUTF8(&next);
		if (next == start)
			break;
		char buffer[8];
		char* end = buffer;
		BUnicodeChar::ToUTF8(BUnicodeChar::ToLower(c), &end);
		folded.Append(buffer, end - buffer);
	}
	return folded;
}


// Escape in the search field empties it.
static filter_result
search_key_filter(BMessage* message, BHandler** target, BMessageFilter* filter)
{
	(void)target;
	const char* bytes;
	if (message->FindString("bytes", &bytes) == B_OK && bytes[0] == B_ESCAPE
		&& filter->Looper() != NULL) {
		filter->Looper()->PostMessage(kMsgSearchClear);
		return B_SKIP_MESSAGE;
	}
	return B_DISPATCH_MESSAGE;
}


static bool
is_mail_file(const entry_ref& ref)
{
	BNode node(&ref);
	char type[B_MIME_TYPE_LENGTH] = "";
	if (node.InitCheck() != B_OK
		|| BNodeInfo(&node).GetType(type) != B_OK)
		return false;
	return strcmp(type, B_MAIL_TYPE) == 0
		|| strcmp(type, "text/x-partial-email") == 0;
}


// #pragma mark - MessageList


// The message list: a message is dragged to a folder in the column, or to
// Tracker, as a file (B_SIMPLE_DATA with "refs").
class MessageList : public BSummaryListView {
public:
	MessageList()
		:
		BSummaryListView("messages")
	{
	}

protected:
	virtual bool InitiateDrag(BPoint where, int32 index, bool wasSelected)
	{
		(void)where;
		(void)wasSelected;
		BSummaryListItem* item = dynamic_cast<BSummaryListItem*>(
			ItemAt(index));
		if (item == NULL || item->Data() == NULL)
			return false;
		MailRecord* record = static_cast<MailRecord*>(item->Data());
		BMessage drag(B_SIMPLE_DATA);
		drag.AddRef("refs", &record->ref);
		BRect frame = ItemFrame(index);
		DragMessage(&drag, frame);
		return true;
	}
};


// #pragma mark - FolderColumn


// The folder column: a message dropped on a folder moves there. The folder
// under the mouse is outlined while a message is dragged over it.
class FolderColumn : public BSourceListView {
public:
	FolderColumn()
		:
		BSourceListView("sources"),
		fDropIndex(-1)
	{
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->WasDropped() && message->what == B_SIMPLE_DATA
			&& message->HasRef("refs")) {
			int32 index = _FolderAt(ConvertFromScreen(message->DropPoint()));
			_SetDropIndex(-1);
			BSourceListItem* item = index >= 0
				? dynamic_cast<BSourceListItem*>(ItemAt(index)) : NULL;
			if (item != NULL && Window() != NULL) {
				BMessage move(kMsgMoveTo);
				move.AddString("id", item->Id());
				entry_ref ref;
				for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK;
						i++)
					move.AddRef("refs", &ref);
				Window()->PostMessage(&move);
			}
			return;
		}
		BSourceListView::MessageReceived(message);
	}

	virtual void MouseMoved(BPoint where, uint32 transit,
		const BMessage* dragMessage)
	{
		int32 index = -1;
		if (dragMessage != NULL && dragMessage->what == B_SIMPLE_DATA
			&& transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW)
			index = _FolderAt(where);
		_SetDropIndex(index);
		BSourceListView::MouseMoved(where, transit, dragMessage);
	}

	virtual void Draw(BRect updateRect)
	{
		BSourceListView::Draw(updateRect);
		if (fDropIndex < 0)
			return;
		BRect frame = ItemFrame(fDropIndex).InsetByCopy(1, 1);
		SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
		SetPenSize(2);
		StrokeRect(frame);
		SetPenSize(1);
	}

private:
	int32 _FolderAt(BPoint where) const
	{
		int32 index = IndexOf(where);
		BSourceListItem* item = index >= 0
			? dynamic_cast<BSourceListItem*>(ItemAt(index)) : NULL;
		if (item == NULL || strncmp(item->Id(), "folder:", 7) != 0)
			return -1;
		return index;
	}

	void _SetDropIndex(int32 index)
	{
		if (index == fDropIndex)
			return;
		if (fDropIndex >= 0)
			Invalidate(ItemFrame(fDropIndex));
		fDropIndex = index;
		if (fDropIndex >= 0)
			Invalidate(ItemFrame(fDropIndex));
	}

	int32	fDropIndex;
};


// #pragma mark - SplitLines


// The columns' split view: a 1 pixel line between the columns, as the
// mockup's column borders, in place of the control look's grip.
class SplitLines : public BSplitView {
public:
	SplitLines()
		:
		BSplitView(B_HORIZONTAL, 0)
	{
		SetSplitterSize(1);
	}

protected:
	virtual void DrawSplitter(BRect frame, const BRect& updateRect,
		orientation direction, bool pressed)
	{
		(void)updateRect;
		(void)direction;
		(void)pressed;
		SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			B_DARKEN_2_TINT));
		FillRect(frame);
	}
};


// #pragma mark - MainWindow


MainWindow::MainWindow(const BMessage& settings)
	:
	BWindow(BRect(0, 0, 999, 699), B_TRANSLATE_SYSTEM_NAME("Sendan"),
		B_DOCUMENT_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS),
	fSource(NULL),
	fQuitAllowed(false),
	fLoader(NULL),
	fCounter(NULL),
	fGeneration(0),
	fLoading(false),
	fMailIcon(NULL),
	fClipMark(NULL),
	fFlagMark(NULL),
	fReadRunner(NULL),
	fSearchRunner(NULL)
{
	float u = unit();
	fSortColumn = settings.GetInt32("sort column", kColumnWhen);
	fSortAscending = settings.GetBool("sort ascending", false);
	fConversations = settings.GetBool("conversations", true);
	BMessage printSettings;
	if (settings.FindMessage("print", &printSettings) == B_OK)
		fPrintSettings = printSettings;

	fListRelay = new QueryRelay(this, kRelayList);
	fCounterRelay = new QueryRelay(this, kRelayCounter);
	AddHandler(fListRelay);
	AddHandler(fCounterRelay);
	fLoader = new MailLoader(BMessenger(fListRelay, this));
	fCounter = new UnreadCounter(BMessenger(fCounterRelay, this));

	float side = roundf(16 * u);
	fMailIcon = r5_mime_icon_bitmap(B_MAIL_TYPE, side);
	rgb_color quiet = mix_color(ui_color(B_LIST_BACKGROUND_COLOR),
		ui_color(B_LIST_ITEM_TEXT_COLOR), 150);
	fClipMark = r5_glyph_bitmap(R5_GLYPH_PAPERCLIP, side, quiet);
	fFlagMark = r5_glyph_bitmap(R5_GLYPH_FLAG, side,
		ui_color(B_FAILURE_COLOR));

	fMenuBar = static_cast<BAppearanceKit::BChromeMenuBar*>(_BuildMenu());
	_BuildToolBar();

	fSources = new FolderColumn;
	fSources->SetSelectionMessage(new BMessage(kMsgSourceSelected));
	fSources->SetExplicitPreferredSize(BSize(roundf(210 * u), B_SIZE_UNSET));
	fSources->SetExplicitMinSize(BSize(roundf(140 * u), B_SIZE_UNSET));

	fTitles = new BSummaryTitleView("titles", new BMessage(kMsgSort));
	fTitles->AddTitle(B_TRANSLATE("From"), roundf(156 * u));
	fTitles->AddTitle(B_TRANSLATE("Subject"));
	fTitles->AddTitle(B_TRANSLATE("When"), roundf(72 * u));
	fTitles->SetLeftInset(roundf(24 * u));
	fTitles->SetSort(fSortColumn, fSortAscending);

	fList = new MessageList;
	fList->SetSelectionMessage(new BMessage(kMsgMessageSelected));
	fList->SetInvocationMessage(new BMessage(kMsgOpenMessage));
	BBitmap* unreadIcon = sendan_mail_icon(kIconUnread, side);
	BBitmap* readIcon = sendan_mail_icon(kIconRead, side);
	BBitmap* replyIcon = sendan_mail_icon(kIconReply, side);
	BBitmap* trashIcon = sendan_mail_icon(kIconTrash, side);
	fList->AddHoverAction(new BMessage(kMsgHoverRead), unreadIcon,
		B_TRANSLATE("Mark as unread"), readIcon, B_TRANSLATE("Mark as read"));
	fList->AddHoverAction(new BMessage(kMsgHoverReply), replyIcon,
		B_TRANSLATE("Reply"));
	fList->AddHoverAction(new BMessage(kMsgHoverTrash), trashIcon,
		B_TRANSLATE("Move to Trash"));
	delete unreadIcon;
	delete readIcon;
	delete replyIcon;
	delete trashIcon;
	if (settings.GetInt32("layout", BAppearanceKit::B_SUMMARY_TWO_LINES)
			== BAppearanceKit::B_SUMMARY_COMPACT)
		fList->SetRowLayout(BAppearanceKit::B_SUMMARY_COMPACT);
	BScrollView* listScroll = new BScrollView("listScroll", fList, 0, false,
		true, B_NO_BORDER);
	// The search field above the list, in this folder or in all mail
	// (docs/design/MAIL.md, decisions of 10 Dec 2026).
	fSearch = new BAppearanceKit::BTextField("search",
		new BMessage(kMsgSearch));
	fSearch->SetPlaceholder(B_TRANSLATE("Search"));
	fSearch->SetModificationMessage(new BMessage(kMsgSearch));
	fSearch->TextView()->AddFilter(new BMessageFilter(B_KEY_DOWN,
		search_key_filter));
	BPopUpMenu* scopeMenu = new BPopUpMenu("search scope");
	BMenuItem* folderItem = new BMenuItem(B_TRANSLATE("This folder"),
		new BMessage(kMsgSearchScope));
	folderItem->SetMarked(true);
	scopeMenu->AddItem(folderItem);
	scopeMenu->AddItem(fSearchAllItem = new BMenuItem(B_TRANSLATE("All mail"),
		new BMessage(kMsgSearchScope)));
	fSearchScope = new BMenuField("search scope", NULL, scopeMenu);
	// One height for the field and the menu, both centred in the row (lead
	// review of the search row, 11 Dec 2026). The compact BTextField is the
	// height libr5ui gives a field beside a menu on a Settings page.
	// Both boxes are drawn by the control look's _DrawField() with the same
	// inset: the field's from its bounds less its focus ring minus one,
	// ring being floorf(2 * u + 0.5) (draw_field_frame(), FieldFrame.cpp),
	// the menu's from its menu bar's frame plus kVMargin
	// (BMenuField::_DrawMenuBar()). So the bar is as tall as the field less
	// both. The bar's height is the font's plus its
	// item margins (BMenu::_ComputeRowLayout()); the extra goes half above
	// and half below the label, so the label stays in the middle.
	fSearch->SetCompact(true);
	BMenuBar* scopeBar = fSearchScope->MenuBar();
	float ring = floorf(2 * u + 0.5f);
	float barHeight = fSearch->MinSize().height - 2 * (ring - 1)
		- 2 * kVMargin;
	float extra = barHeight - scopeBar->MinSize().height;
	if (extra > 0) {
		// BMenu's item margins are protected; Tracker (IconMenuItem.cpp)
		// and Deskbar (ExpandoMenuBar.cpp) reach them through MenuPrivate.
		BPrivate::MenuPrivate scopePrivate(scopeBar);
		float left, top, right, bottom;
		scopePrivate.GetItemMargins(&left, &top, &right, &bottom);
		scopePrivate.SetItemMargins(left, top + floorf(extra / 2), right,
			bottom + ceilf(extra / 2));
		// SetItemMargins() only sets the pad; the bar keeps the preferred
		// size MinSize() cached above until its layout is invalidated
		// (BMenu::LayoutInvalidated()). Without this the bar stayed at its
		// old height and the label moved down inside it.
		scopeBar->InvalidateLayout();
	}
	BAlignment centred(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_VERTICAL_CENTER);
	fSearch->SetExplicitAlignment(centred);
	fSearchScope->SetExplicitAlignment(
		BAlignment(B_ALIGN_RIGHT, B_ALIGN_VERTICAL_CENTER));
	// No inset at the sides: the field starts where the list starts and the
	// menu ends where the list ends.
	BGroupView* searchRow = new BGroupView(B_HORIZONTAL, roundf(6 * u));
	searchRow->GroupLayout()->SetInsets(0, roundf(5 * u), 0, roundf(5 * u));
	searchRow->AddChild(fSearch);
	searchRow->AddChild(fSearchScope);
	fSearchSource.kind = kSourceQuery;
	fSearchSource.id = "search:";
	fSearchSource.label = B_TRANSLATE("Search");

	BView* listColumn = new BView("listColumn", 0);
	BLayoutBuilder::Group<>(listColumn, B_VERTICAL, 0)
		.Add(searchRow)
		.Add(fTitles)
		.Add(listScroll);
	listColumn->SetExplicitPreferredSize(BSize(roundf(360 * u),
		B_SIZE_UNSET));
	listColumn->SetExplicitMinSize(BSize(roundf(220 * u), B_SIZE_UNSET));

	fReading = new ReadingView;
	fStatus = new StatusLine;

	// The columns start at the mockup's 210 and 360; BSplitLayout shares
	// the width by weight, so the weights are those widths.
	SplitLines* split = new SplitLines;
	split->AddChild(fSources, 210.0f);
	split->AddChild(listColumn, 360.0f);
	split->AddChild(fReading, 428.0f);
	// A drag moves a line; it does not fold a column away.
	split->SetCollapsible(false);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fMenuBar)
		.Add(fToolBar)
		.Add(split, 1.0f)
		.Add(fStatus);

	_ApplyLayoutTitles();
	sendan_apply_toolbar(fToolBar);

	BRect frame;
	if (settings.FindRect("frame", &frame) == B_OK) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
		MoveOnScreen(B_DO_NOT_RESIZE_TO_FIT);
	} else {
		ResizeTo(roundf(1000 * u) - 1, roundf(700 * u) - 1);
		CenterOnScreen();
	}

	fCounter->Start();
	_BuildSources();
	const char* source = settings.GetString("source", NULL);
	if (source == NULL || fSources->ItemForId(source) == NULL) {
		// The first folder of the first account: its Inbox.
		source = NULL;
		for (int32 i = 0; i < fSourceList.CountItems(); i++) {
			if (fSourceList.ItemAt(i)->kind == kSourceFolder) {
				source = fSourceList.ItemAt(i)->id.String();
				break;
			}
		}
	}
	if (source != NULL)
		_SelectSource(source);
	else
		fReading->ShowEmpty(B_TRANSLATE("There is no mail account yet. "
			"Add one with File \xE2\x96\xB8 Accounts" B_UTF8_ELLIPSIS));
	_UpdateActions();
}


MainWindow::~MainWindow()
{
	delete fReadRunner;
	delete fSearchRunner;
	fLoader->Stop();
	delete fLoader;
	delete fCounter;
	stop_watching(this);
	RemoveHandler(fListRelay);
	RemoveHandler(fCounterRelay);
	delete fListRelay;
	delete fCounterRelay;
	_DeleteItems();
	for (std::map<node_ref, MailRecord*>::iterator it = fRecords.begin();
			it != fRecords.end(); it++)
		delete it->second;
	delete fMailIcon;
	delete fClipMark;
	delete fFlagMark;
}


BMenuBar*
MainWindow::_BuildMenu()
{
	// Haiku Mail's menus (MailWindow.cpp), with what reading needs.
	BMenuBar* menuBar = new BAppearanceKit::BChromeMenuBar("menu");
	BMenuItem* item;

	BMenu* menu = new BMenu(B_TRANSLATE("File"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("New message"),
		new BMessage(kMsgNew), 'N'));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Check for mail"),
		new BMessage(kMsgCheckMail), 'M'));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Accounts" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAccounts)));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Page setup" B_UTF8_ELLIPSIS),
		new BMessage(kMsgPageSetup)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Print" B_UTF8_ELLIPSIS),
		new BMessage(kMsgPrint), 'P'));
	menu->AddSeparatorItem();
	menu->AddItem(item = new BMenuItem(B_TRANSLATE("Settings" B_UTF8_ELLIPSIS),
		new BMessage(kMsgSettings), ','));
	item->SetTarget(be_app);
	menu->AddItem(new BMenuItem(B_TRANSLATE("About Sendan"),
		new BMessage(B_ABOUT_REQUESTED)));
	menu->AddItem(item = new BMenuItem(B_TRANSLATE("Quit"),
		new BMessage(B_QUIT_REQUESTED), 'Q'));
	menu->ItemAt(menu->CountItems() - 2)->SetTarget(be_app);
	menuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Edit"));
	menu->AddItem(item = new BMenuItem(B_TRANSLATE("Copy"),
		new BMessage(B_COPY), 'C'));
	item->SetTarget(NULL, this);
	menu->AddItem(item = new BMenuItem(B_TRANSLATE("Select all"),
		new BMessage(B_SELECT_ALL), 'A'));
	item->SetTarget(NULL, this);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Search"),
		new BMessage(kMsgFocusSearch), 'F'));
	menuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("View"));
	menu->AddItem(fRoomyItem = new BMenuItem(B_TRANSLATE("Roomy"),
		new BMessage(kMsgRoomy)));
	menu->AddItem(fCompactItem = new BMenuItem(B_TRANSLATE("Compact"),
		new BMessage(kMsgCompact)));
	menu->AddSeparatorItem();
	menu->AddItem(fConversationsItem = new BMenuItem(
		B_TRANSLATE("Conversations"), new BMessage(kMsgConversations)));
	menuBar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Message"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Reply"),
		new BMessage(kMsgReply), 'R'));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Reply to all"),
		new BMessage(kMsgReplyAll), 'R', B_SHIFT_KEY));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Forward"),
		new BMessage(kMsgForward), 'J'));
	menu->AddSeparatorItem();
	menu->AddItem(fMarkReadItem = new BMenuItem(B_TRANSLATE("Mark as read"),
		new BMessage(kMsgMarkRead)));
	menu->AddItem(fMarkUnreadItem = new BMenuItem(
		B_TRANSLATE("Mark as unread"), new BMessage(kMsgMarkUnread), 'U'));
	menu->AddItem(fFlagItem = new BMenuItem(B_TRANSLATE("Flag"),
		new BMessage(kMsgFlag), 'G'));
	menu->AddSeparatorItem();
	// The folders of the message's account (MenusBeginning()).
	fMoveMenu = new BMenu(B_TRANSLATE("Move to"));
	menu->AddItem(fMoveMenu);
	menu->AddItem(fJunkItem = new BMenuItem(B_TRANSLATE("Mark as junk"),
		new BMessage(kMsgJunk), 'J', B_SHIFT_KEY));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Move to Trash"),
		new BMessage(kMsgTrash), 'T'));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Next message"),
		new BMessage(kMsgNext), B_DOWN_ARROW));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Previous message"),
		new BMessage(kMsgPrevious), B_UP_ARROW));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Open in a new window"),
		new BMessage(kMsgOpenMessage), 'O'));
	menuBar->AddItem(menu);

	fQueriesMenu = new BMenu(B_TRANSLATE("Queries"));
	menuBar->AddItem(fQueriesMenu);
	return menuBar;
}


void
MainWindow::_BuildToolBar()
{
	// Haiku Mail's toolbar for a message that was received
	// (TMailWindow::BuildToolBar()), its icons and its labels.
	// Built from libr5ui's chrome so it can be glass: BToolBar's flat
	// buttons fill their background and would cover the blur.
	float u = unit();
	float side = be_control_look->ComposeIconSize(22).Width() + 1;
	fToolBar = new BAppearanceKit::BChromeView("toolbar", B_HORIZONTAL,
		roundf(2 * u), BAppearanceKit::B_CHROME_EDGE_BOTTOM);
	fToolBar->GroupLayout()->SetInsets(roundf(6 * u), roundf(3 * u),
		roundf(6 * u), roundf(3 * u));
	struct {
		uint32		command;
		int32		icon;
		const char*	label;
		const char*	tip;
	} actions[] = {
		{kMsgNew, kIconNew, B_TRANSLATE("New"),
			B_TRANSLATE("Write a new message")},
		{0, 0, NULL, NULL},
		{kMsgReply, kIconReply, B_TRANSLATE("Reply"),
			B_TRANSLATE("Reply to the sender")},
		{kMsgForward, kIconForward, B_TRANSLATE("Forward"),
			B_TRANSLATE("Forward the message")},
		{kMsgPrint, kIconPrint, B_TRANSLATE("Print"),
			B_TRANSLATE("Print the message")},
		{kMsgTrash, kIconTrash, B_TRANSLATE("Trash"),
			B_TRANSLATE("Move the message to the Trash")},
		{0, 0, NULL, NULL},
		{kMsgNext, kIconNext, B_TRANSLATE("Next"),
			B_TRANSLATE("Go to the next message")},
		{kMsgMarkUnread, kIconUnread, B_TRANSLATE("Unread"),
			B_TRANSLATE("Mark as unread")},
		{kMsgPrevious, kIconPrevious, B_TRANSLATE("Previous"),
			B_TRANSLATE("Go to the previous message")}
	};
	for (size_t i = 0; i < sizeof(actions) / sizeof(actions[0]); i++) {
		if (actions[i].command == 0) {
			fToolBar->AddChild(new BAppearanceKit::BToolSeparator);
			continue;
		}
		_AddToolButton(actions[i].command, actions[i].icon,
			actions[i].label, actions[i].tip, side);
	}
	// The read button takes the place of Unread on an unread message, as
	// in Haiku Mail.
	_AddToolButton(kMsgMarkRead, kIconRead, B_TRANSLATE("Read"),
		B_TRANSLATE("Mark as read"), side);
	fToolBar->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
}


void
MainWindow::_AddToolButton(uint32 command, int32 iconId, const char* label,
	const char* tip, float side)
{
	BAppearanceKit::BToolButton* button = new BAppearanceKit::BToolButton(
		label, label, new BMessage(command));
	BBitmap* icon = sendan_mail_icon(iconId, side);
	button->SetIcon(icon, B_CREATE_DISABLED_ICON_BITMAPS);
	delete icon;
	button->SetToolTip(tip);
	fToolBar->AddChild(button);
	fToolButtons[command] = button;
}


void
MainWindow::_SetActionEnabled(uint32 command, bool enabled)
{
	std::map<uint32, BAppearanceKit::BToolButton*>::iterator found
		= fToolButtons.find(command);
	if (found != fToolButtons.end())
		found->second->SetEnabled(enabled);
}


void
MainWindow::_SetActionVisible(uint32 command, bool visible)
{
	std::map<uint32, BAppearanceKit::BToolButton*>::iterator found
		= fToolButtons.find(command);
	if (found == fToolButtons.end())
		return;
	// Show() and Hide() nest; only change what is not as wanted.
	BView* button = found->second;
	if (visible && button->IsHidden(button))
		button->Show();
	else if (!visible && !button->IsHidden(button))
		button->Hide();
}


void
MainWindow::_ApplyLayoutTitles()
{
	float u = unit();
	if (fList->RowLayout() == BAppearanceKit::B_SUMMARY_COMPACT) {
		float title, summary, detail;
		fList->GetColumnWidths(fList->Bounds().Width() + 1, &title, &summary,
			&detail);
		fTitles->SetLeftInset(roundf(22 * u));
		fTitles->SetTitleWidth(kColumnFrom, title);
		fTitles->SetTitleWidth(kColumnWhen, detail);
	} else {
		fTitles->SetLeftInset(roundf(24 * u));
		fTitles->SetTitleWidth(kColumnFrom, roundf(156 * u));
		fTitles->SetTitleWidth(kColumnWhen, roundf(72 * u));
	}
}


void
MainWindow::_SetRowLayout(int32 layout)
{
	fList->SetRowLayout((BAppearanceKit::summary_list_layout)layout);
	_ApplyLayoutTitles();
	fList->ScrollToSelection();
}


void
MainWindow::_BuildSources()
{
	// RemoveItem() would leave a group's rows undeleted: empty the list,
	// then delete every row.
	BList rows;
	for (int32 i = 0; i < fSources->FullListCountItems(); i++)
		rows.AddItem(fSources->FullListItemAt(i));
	fSources->MakeEmpty();
	for (int32 i = 0; i < rows.CountItems(); i++)
		delete static_cast<BListItem*>(rows.ItemAt(i));
	MailSource* current = fSource;
	BString currentId(current != NULL ? current->id : BString());
	bool searching = current == &fSearchSource;
	fSource = NULL;
	fSourceList.MakeEmpty();
	stop_watching(this);
	fAccountRoots.clear();
	float side = fSources->IconSize();

	BMailAccounts accounts;
	for (int32 index = 0; index < accounts.CountAccounts(); index++) {
		BMailAccountSettings* account = accounts.AccountAt(index);
		if (account == NULL || !account->HasInbound())
			continue;
		// Where the inbound add-on keeps the folders: its "destination",
		// or mail/<account> in the home folder (IMAP's and POP3's
		// Settings::Destination()).
		// A folder stored while the administrator's home was /boot/home is
		// in the person's own home now, as the add-ons read it.
		BPath root;
		BString destination;
		if (account->InboundSettings().FindString("destination",
				&destination) == B_OK && !destination.IsEmpty()) {
			r5_update_old_home_path(destination);
			root.SetTo(destination.String());
		} else if (find_directory(B_USER_DIRECTORY, &root) == B_OK) {
			root.Append("mail");
			root.Append(account->Name());
		}
		BString groupId;
		groupId << "account:" << account->AccountID();
		BSourceListItem* group = new BSourceListItem(account->Name(),
			groupId, NULL, BAppearanceKit::B_SOURCE_LIST_GROUP);
		fSources->AddItem(group);

		node_ref rootNode;
		if (BNode(root.Path()).GetNodeRef(&rootNode) == B_OK) {
			fAccountRoots.insert(rootNode);
			watch_node(&rootNode, B_WATCH_DIRECTORY, this);
		}
		std::vector<FolderEntry> folders;
		collect_folders(root, BString(), folders, 0);
		std::sort(folders.begin(), folders.end(), folder_before);
		for (size_t i = 0; i < folders.size(); i++) {
			const FolderEntry& folder = folders[i];
			MailSource* source = new MailSource;
			source->kind = kSourceFolder;
			source->id << "folder:" << folder.path.Path();
			source->label = folder.label;
			source->account = account->AccountID();
			source->rank = folder.rank;
			get_ref_for_path(folder.path.Path(), &source->folder);
			BNode(folder.path.Path()).GetNodeRef(&source->folderNode);
			source->attachmentsOnly = false;
			fSourceList.AddItem(source);

			BBitmap* icon = NULL;
			switch (folder.rank) {
				case 0:
					icon = r5_icon_bitmap(R5_ICON_MAIL_FOLDER, side);
					break;
				case 1:
					icon = r5_mime_icon_bitmap("text/x-vnd.Be-MailDraft",
						side);
					break;
				case 3:
					icon = sendan_mail_icon(kIconJunk, side);
					break;
				case 4:
					icon = r5_icon_bitmap(R5_ICON_TRASH, side);
					break;
				default:
					icon = r5_file_icon_bitmap(folder.path.Path(), side);
					break;
			}
			// IMAP names the first folder INBOX; show it as people say it.
			BString label(folder.label);
			if (folder.rank == 0)
				label = B_TRANSLATE("Inbox");
			fSources->AddUnder(new BSourceListItem(label, source->id, icon),
				group);
			delete icon;
		}
	}

	BString heading(B_TRANSLATE("Queries"));
	heading.ToUpper();
	fSources->AddItem(new BSourceListItem(heading, "queries", NULL,
		BAppearanceKit::B_SOURCE_LIST_HEADING));
	BBitmap* queryIcon = r5_icon_bitmap(R5_ICON_QUERY_FOLDER, side);
	MailSource* unread = new MailSource;
	unread->kind = kSourceQuery;
	unread->id = kUnreadId;
	unread->label = B_TRANSLATE("Unread mail");
	unread->predicate << B_MAIL_ATTR_READ << "==0";
	unread->attachmentsOnly = false;
	fSourceList.AddItem(unread);
	MailSource* attachments = new MailSource;
	attachments->kind = kSourceQuery;
	attachments->id = kAttachmentsId;
	attachments->label = B_TRANSLATE("With attachments");
	attachments->predicate << B_MAIL_ATTR_WHEN << ">=0";
	attachments->attachmentsOnly = true;
	fSourceList.AddItem(attachments);
	BObjectList<MailSource, true> saved(8);
	sendan_saved_queries(saved);
	while (MailSource* source = saved.RemoveItemAt(0))
		fSourceList.AddItem(source);
	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		MailSource* source = fSourceList.ItemAt(i);
		if (source->kind != kSourceQuery)
			continue;
		fSources->AddItem(new BSourceListItem(source->label, source->id,
			queryIcon));
	}
	delete queryIcon;

	BPath queries;
	if (sendan_queries_directory(&queries) == B_OK
		&& BNode(queries.Path()).GetNodeRef(&fQueriesFolder) == B_OK)
		watch_node(&fQueriesFolder, B_WATCH_DIRECTORY, this);
	if (fWatchedFolder.node >= 0)
		watch_node(&fWatchedFolder, B_WATCH_DIRECTORY, this);

	// Unread mail in Junk, in Trash and in the Tracker's Trash is not
	// counted as waiting (code review W3).
	std::set<node_ref> leftOut;
	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		MailSource* source = fSourceList.ItemAt(i);
		if (source->kind == kSourceFolder
			&& (source->rank == 3 || source->rank == 4))
			leftOut.insert(source->folderNode);
	}
	BPath trash;
	node_ref trashNode;
	if (find_directory(B_TRASH_DIRECTORY, &trash) == B_OK
		&& BNode(trash.Path()).GetNodeRef(&trashNode) == B_OK)
		leftOut.insert(trashNode);
	fCounter->SetLeftOut(leftOut);

	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		if (fSourceList.ItemAt(i)->id == currentId)
			fSource = fSourceList.ItemAt(i);
	}
	if (searching)
		fSource = &fSearchSource;
	else if (fSource != NULL)
		fSources->SelectId(fSource->id);
	_UpdateCounts();
	_RebuildQueriesMenu();
}


void
MainWindow::_RebuildQueriesMenu()
{
	while (BMenuItem* item = fQueriesMenu->RemoveItem((int32)0))
		delete item;
	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		MailSource* source = fSourceList.ItemAt(i);
		if (source->kind != kSourceQuery)
			continue;
		BMessage* message = new BMessage(kMsgSourceSelected);
		message->AddString("id", source->id);
		fQueriesMenu->AddItem(new BMenuItem(source->label, message));
	}
	fQueriesMenu->AddSeparatorItem();
	fQueriesMenu->AddItem(new BMenuItem(
		B_TRANSLATE("Edit queries" B_UTF8_ELLIPSIS),
		new BMessage(kMsgEditQueries)));
}


void
MainWindow::_UpdateCounts()
{
	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		MailSource* source = fSourceList.ItemAt(i);
		BSourceListItem* item = fSources->ItemForId(source->id);
		if (item == NULL)
			continue;
		int32 count = -1;
		if (source->kind == kSourceFolder)
			count = fCounter->CountIn(source->folderNode);
		else if (source->id == kUnreadId)
			count = fCounter->Total();
		item->SetCount(count > 0 ? count : -1);
		item->SetEmphasized(count > 0);
	}
	_UpdateStatus();
}


void
MainWindow::_SelectSource(const char* id)
{
	MailSource* source = NULL;
	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		if (fSourceList.ItemAt(i)->id == id)
			source = fSourceList.ItemAt(i);
	}
	if (source == NULL)
		return;
	fSources->SelectId(id);
	_ShowSource(source);
}


void
MainWindow::_ShowSource(MailSource* source)
{
	fSource = source;

	if (fWatchedFolder.node >= 0) {
		watch_node(&fWatchedFolder, B_STOP_WATCHING, this);
		fWatchedFolder = node_ref();
	}
	_DeleteItems();
	for (std::map<node_ref, MailRecord*>::iterator it = fRecords.begin();
			it != fRecords.end(); it++)
		delete it->second;
	fRecords.clear();
	fReading->ShowEmpty(B_TRANSLATE("No message selected"));

	BString title(B_TRANSLATE_SYSTEM_NAME("Sendan"));
	BSourceListItem* row = fSources->ItemForId(source->id);
	title << " - " << (source->kind == kSourceFolder && row != NULL
		? row->Label() : source->label.String());
	SetTitle(title);

	if (source->kind == kSourceFolder) {
		fWatchedFolder = source->folderNode;
		watch_node(&fWatchedFolder, B_WATCH_DIRECTORY, this);
	}
	fLoading = true;
	fGeneration = fLoader->Load(*source);
	_UpdateStatus();
	_UpdateActions();
}


void
MainWindow::_DeleteItems()
{
	BList items;
	for (int32 i = 0; i < fList->FullListCountItems(); i++)
		items.AddItem(fList->FullListItemAt(i));
	fList->MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete static_cast<BListItem*>(items.ItemAt(i));
}


BSummaryListItem*
MainWindow::_MakeItem(MailRecord* record)
{
	BSummaryListItem* item = new BSummaryListItem(record->from,
		record->subject.Length() > 0 ? record->subject.String()
			: B_TRANSLATE("(No subject)"),
		_WhenText(record->when), fMailIcon);
	item->SetData(record);
	// The search marks what it found (decision 26).
	if (!fFilter.IsEmpty())
		item->SetMatch(fFilter.String());
	item->SetEmphasized(record->IsUnread());
	item->SetIconDimmed(!record->IsUnread());
	const BBitmap* marks[2];
	int32 count = 0;
	if (record->attachment && fClipMark != NULL)
		marks[count++] = fClipMark;
	if (record->IsFlagged() && fFlagMark != NULL)
		marks[count++] = fFlagMark;
	item->SetMarks(marks, count);
	return item;
}


void
MainWindow::_FillList()
{
	MailRecord* selected = _SelectedRecord();
	std::set<BString> expanded;
	for (int32 i = 0; i < fList->FullListCountItems(); i++) {
		BListItem* item = fList->FullListItemAt(i);
		if (item->OutlineLevel() == 0 && item->IsExpanded()
			&& fList->CountItemsUnder(item, true) > 0) {
			MailRecord* record = static_cast<MailRecord*>(
				static_cast<BSummaryListItem*>(item)->Data());
			expanded.insert(thread_key(record));
		}
	}
	_DeleteItems();

	std::vector<MailRecord*> records;
	for (std::map<node_ref, MailRecord*>::iterator it = fRecords.begin();
			it != fRecords.end(); it++) {
		if (_MatchesFilter(it->second))
			records.push_back(it->second);
	}
	sSortColumn = fSortColumn;
	sSortAscending = fSortAscending;
	std::stable_sort(records.begin(), records.end(), record_before);

	BSummaryListItem* selectedItem = NULL;
	if (fConversations) {
		// The first message of a conversation in the sort order heads it;
		// the others follow under it, the newest first.
		std::map<BString, std::vector<MailRecord*> > groups;
		std::vector<BString> order;
		for (size_t i = 0; i < records.size(); i++) {
			BString key = thread_key(records[i]);
			if (groups.find(key) == groups.end())
				order.push_back(key);
			groups[key].push_back(records[i]);
		}
		for (size_t i = 0; i < order.size(); i++) {
			std::vector<MailRecord*>& group = groups[order[i]];
			BSummaryListItem* head = _MakeItem(group[0]);
			fList->AddItem(head);
			if (group[0] == selected)
				selectedItem = head;
			if (group.size() < 2)
				continue;
			std::vector<MailRecord*> rest(group.begin() + 1, group.end());
			std::stable_sort(rest.begin(), rest.end(),
				[](const MailRecord* a, const MailRecord* b) {
					return a->when > b->when;
				});
			int32 unread = group[0]->IsUnread() ? 1 : 0;
			for (size_t j = 0; j < rest.size(); j++) {
				BSummaryListItem* child = _MakeItem(rest[j]);
				fList->AddUnder(child, head);
				if (rest[j]->IsUnread())
					unread++;
				if (rest[j] == selected)
					selectedItem = child;
			}
			// The number of messages on a folded conversation (code review
			// W5).
			head->SetCount(group.size());
			// A conversation with something new is bold as a whole.
			head->SetEmphasized(unread > 0);
			if (expanded.find(order[i]) == expanded.end()
				&& (selectedItem == NULL
					|| fList->Superitem(selectedItem) != head))
				fList->Collapse(head);
		}
	} else {
		for (size_t i = 0; i < records.size(); i++) {
			BSummaryListItem* item = _MakeItem(records[i]);
			fList->AddItem(item);
			if (records[i] == selected)
				selectedItem = item;
		}
	}
	if (selectedItem != NULL) {
		// Without the selection message: the reading pane shows it already.
		BMessage* message = new BMessage(*fList->SelectionMessage());
		fList->SetSelectionMessage(NULL);
		fList->Select(fList->IndexOf(selectedItem));
		fList->SetSelectionMessage(message);
	}
	_UpdateStatus();
	_UpdateActions();
}


void
MainWindow::_AddRecords(const BMessage* batch)
{
	type_code type;
	int32 count = 0;
	if (batch->GetInfo("ref", &type, &count) != B_OK)
		count = 0;
	for (int32 i = 0; i < count; i++) {
		MailRecord* record = new MailRecord;
		if (record->ReadFrom(batch, i) != B_OK) {
			delete record;
			continue;
		}
		std::map<node_ref, MailRecord*>::iterator found
			= fRecords.find(record->node);
		if (found != fRecords.end()) {
			*found->second = *record;
			delete record;
		} else
			fRecords[record->node] = record;
	}
}


void
MainWindow::_UpdateItem(MailRecord* record)
{
	for (int32 i = 0; i < fList->FullListCountItems(); i++) {
		BSummaryListItem* item = dynamic_cast<BSummaryListItem*>(
			fList->FullListItemAt(i));
		if (item == NULL || item->Data() != record)
			continue;
		item->SetTitle(record->from);
		item->SetSummary(record->subject.Length() > 0
			? record->subject.String() : B_TRANSLATE("(No subject)"));
		item->SetDetail(_WhenText(record->when));
		bool emphasized = record->IsUnread();
		for (int32 j = 0; j < fList->CountItemsUnder(item, true); j++) {
			BSummaryListItem* child = static_cast<BSummaryListItem*>(
				fList->ItemUnderAt(item, true, j));
			if (static_cast<MailRecord*>(child->Data())->IsUnread())
				emphasized = true;
		}
		item->SetEmphasized(emphasized);
		item->SetIconDimmed(!record->IsUnread());
		const BBitmap* marks[2];
		int32 count = 0;
		if (record->attachment && fClipMark != NULL)
			marks[count++] = fClipMark;
		if (record->IsFlagged() && fFlagMark != NULL)
			marks[count++] = fFlagMark;
		item->SetMarks(marks, count);
		BListItem* head = fList->Superitem(item);
		if (head != NULL) {
			// The head of the conversation is bold while any is unread.
			bool unread = static_cast<MailRecord*>(
				static_cast<BSummaryListItem*>(head)->Data())->IsUnread();
			for (int32 j = 0; j < fList->CountItemsUnder(head, true); j++) {
				BSummaryListItem* child = static_cast<BSummaryListItem*>(
					fList->ItemUnderAt(head, true, j));
				if (static_cast<MailRecord*>(child->Data())->IsUnread())
					unread = true;
			}
			static_cast<BSummaryListItem*>(head)->SetEmphasized(unread);
		}
		break;
	}
	_UpdateStatus();
	_UpdateActions();
}


void
MainWindow::_RemoveRecord(const node_ref& node)
{
	std::map<node_ref, MailRecord*>::iterator found = fRecords.find(node);
	if (found == fRecords.end())
		return;
	MailRecord* record = found->second;
	bool shown = fReading->HasMessage() && fReading->Ref() == record->ref;
	// A message that left "Unread mail" because it was read here: the next
	// one is not opened by itself, or it would be marked read too, and
	// the next, until the list is empty (code review W2).
	bool readHere = fSource != NULL && fSource->id == kUnreadId
		&& !record->IsUnread();
	int32 index = fList->CurrentSelection();
	fRecords.erase(found);
	// The list points at the record: take the items away first.
	_FillList();
	delete record;
	if (shown) {
		// The next message takes the place of the one that went, as in
		// Haiku Mail after Move to Trash.
		int32 count = fList->CountItems();
		if (readHere) {
			delete fReadRunner;
			fReadRunner = NULL;
			fList->DeselectAll();
			fReading->ShowEmpty(B_TRANSLATE("No message selected"));
		} else if (count > 0) {
			fList->Select(std::min(index, count - 1));
			fList->ScrollToSelection();
		} else
			fReading->ShowEmpty(B_TRANSLATE("No message selected"));
	}
}


void
MainWindow::QueryUpdate(int32 relay, BMessage* message)
{
	int32 opcode = message->GetInt32("opcode", -1);
	node_ref node;
	node.device = message->GetInt32("device", -1);
	node.node = message->GetInt64("node", -1);

	if (relay == kRelayCounter) {
		if (fCounter->Update(message))
			_UpdateCounts();
		// A message in the list became read or unread elsewhere (another
		// window, Tracker, the server): read it again.
		std::map<node_ref, MailRecord*>::iterator found
			= fRecords.find(node);
		if (found != fRecords.end()) {
			found->second->Load(found->second->ref);
			_UpdateItem(found->second);
		}
		return;
	}

	if (fSource == NULL || fSource->kind != kSourceQuery)
		return;
	if (opcode == B_ENTRY_REMOVED) {
		_RemoveRecord(node);
		return;
	}
	if (opcode != B_ENTRY_CREATED)
		return;
	entry_ref ref(node.device, message->GetInt64("directory", -1),
		message->GetString("name", ""));
	MailRecord* record = new MailRecord;
	if (record->Load(ref) != B_OK
		|| (fSource->attachmentsOnly && !record->attachment)) {
		delete record;
		return;
	}
	std::map<node_ref, MailRecord*>::iterator found
		= fRecords.find(record->node);
	if (found != fRecords.end()) {
		*found->second = *record;
		delete record;
	} else
		fRecords[record->node] = record;
	_FillList();
}


void
MainWindow::_FolderChanged(BMessage* message)
{
	int32 opcode = message->GetInt32("opcode", -1);
	node_ref node;
	node.device = message->GetInt32("device", -1);
	node.node = message->GetInt64("node", -1);
	node_ref from, to;
	from.device = to.device = node.device;
	if (opcode == B_ENTRY_MOVED) {
		from.node = message->GetInt64("from directory", -1);
		to.node = message->GetInt64("to directory", -1);
	} else
		from.node = to.node = message->GetInt64("directory", -1);
	// A move inside the disk does not reach the unread query (code review
	// W3).
	if (opcode == B_ENTRY_MOVED && from != to && fCounter->Moved(node, to))
		_UpdateCounts();

	if (from == fQueriesFolder || to == fQueriesFolder
		|| fAccountRoots.find(from) != fAccountRoots.end()
		|| fAccountRoots.find(to) != fAccountRoots.end()) {
		// A saved query, or a folder of an account, came or went.
		BMessage rebuild(kMsgSavedQueries);
		PostMessage(&rebuild);
	}
	if (fSource == NULL || fSource->kind != kSourceFolder)
		return;
	bool leaves = from == fWatchedFolder && to != fWatchedFolder;
	bool arrives = to == fWatchedFolder
		&& (opcode == B_ENTRY_CREATED || from != fWatchedFolder);
	if (opcode == B_ENTRY_REMOVED || leaves) {
		_RemoveRecord(node);
		return;
	}
	if (!arrives && opcode != B_ENTRY_MOVED)
		return;
	if (opcode == B_ENTRY_MOVED && !arrives) {
		// Renamed inside the folder: the ref changes.
		std::map<node_ref, MailRecord*>::iterator found
			= fRecords.find(node);
		if (found != fRecords.end()) {
			found->second->ref = entry_ref(node.device, to.node,
				message->GetString("name", ""));
		}
		return;
	}
	entry_ref ref(node.device, to.node, message->GetString("name", ""));
	MailRecord* record = new MailRecord;
	if (record->Load(ref) != B_OK) {
		delete record;
		return;
	}
	std::map<node_ref, MailRecord*>::iterator found
		= fRecords.find(record->node);
	if (found != fRecords.end()) {
		*found->second = *record;
		delete record;
	} else
		fRecords[record->node] = record;
	_FillList();
}


void
MainWindow::_UpdateStatus()
{
	int32 unread = 0;
	for (std::map<node_ref, MailRecord*>::iterator it = fRecords.begin();
			it != fRecords.end(); it++) {
		if (it->second->IsUnread())
			unread++;
	}
	BString text;
	if (!fFilter.IsEmpty()) {
		int32 found = 0;
		for (std::map<node_ref, MailRecord*>::iterator it = fRecords.begin();
				it != fRecords.end(); it++) {
			if (_MatchesFilter(it->second))
				found++;
		}
		static BStringFormat foundFormat(B_TRANSLATE("{0, plural, "
			"one{# message found} other{# messages found}}"));
		foundFormat.Format(text, found);
		if (fLoading)
			text << " " << B_TRANSLATE("(loading" B_UTF8_ELLIPSIS ")");
		fStatus->SetText(text);
		fStatus->Invalidate();
		return;
	}
	static BStringFormat messages(B_TRANSLATE("{0, plural, "
		"one{# message} other{# messages}}"));
	messages.Format(text, (int32)fRecords.size());
	if (unread > 0) {
		BString part;
		static BStringFormat unreadFormat(B_TRANSLATE("{0, plural, "
			"other{# unread}}"));
		unreadFormat.Format(part, unread);
		text << ", " << part;
	}
	if (fLoading)
		text << " " << B_TRANSLATE("(loading" B_UTF8_ELLIPSIS ")");
	fStatus->SetText(text);
	fStatus->Invalidate();
}


void
MainWindow::_UpdateActions()
{
	MailRecord* record = _SelectedRecord();
	bool has = record != NULL;
	_SetActionEnabled(kMsgNew, true);
	_SetActionEnabled(kMsgReply, has);
	_SetActionEnabled(kMsgForward, has);
	_SetActionEnabled(kMsgPrint, has);
	_SetActionEnabled(kMsgTrash, has);
	_SetActionEnabled(kMsgNext, fList->CountItems() > 0);
	_SetActionEnabled(kMsgPrevious, fList->CountItems() > 0);
	bool unread = has && record->IsUnread();
	_SetActionVisible(kMsgMarkRead, unread);
	_SetActionVisible(kMsgMarkUnread, !unread);
	_SetActionEnabled(kMsgMarkUnread, has);
	_SetActionEnabled(kMsgMarkRead, has);
}


void
MainWindow::MenusBeginning()
{
	MailRecord* record = _SelectedRecord();
	bool has = record != NULL;
	BMenuBar* menuBar = KeyMenuBar();
	for (int32 i = 0; i < menuBar->CountItems(); i++) {
		BMenu* menu = menuBar->SubmenuAt(i);
		for (int32 j = 0; menu != NULL && j < menu->CountItems(); j++) {
			BMenuItem* item = menu->ItemAt(j);
			BMessage* message = item->Message();
			if (message == NULL)
				continue;
			switch (message->what) {
				case kMsgReply:
				case kMsgReplyAll:
				case kMsgForward:
				case kMsgPrint:
				case kMsgTrash:
				case kMsgOpenMessage:
					item->SetEnabled(has);
					break;
				case kMsgNext:
				case kMsgPrevious:
					item->SetEnabled(fList->CountItems() > 0);
					break;
				default:
					break;
			}
		}
	}
	fMarkReadItem->SetEnabled(has && record->IsUnread());
	fMarkUnreadItem->SetEnabled(has && !record->IsUnread());
	fFlagItem->SetEnabled(has);
	fFlagItem->SetMarked(has && record->IsFlagged());
	_FillMoveMenu(has ? record : NULL);
	bool compact = fList->RowLayout() == BAppearanceKit::B_SUMMARY_COMPACT;
	fRoomyItem->SetMarked(!compact);
	fCompactItem->SetMarked(compact);
	fConversationsItem->SetMarked(fConversations);
	BWindow::MenusBeginning();
}


MailRecord*
MainWindow::_RecordAt(int32 index) const
{
	BSummaryListItem* item = dynamic_cast<BSummaryListItem*>(
		fList->ItemAt(index));
	return item != NULL ? static_cast<MailRecord*>(item->Data()) : NULL;
}


MailRecord*
MainWindow::_SelectedRecord() const
{
	return _RecordAt(fList->CurrentSelection());
}


void
MainWindow::_ShowSelection()
{
	delete fReadRunner;
	fReadRunner = NULL;
	MailRecord* record = _SelectedRecord();
	if (record == NULL) {
		fReading->ShowEmpty(B_TRANSLATE("No message selected"));
		_UpdateActions();
		return;
	}
	fReading->ShowMessage(record->ref);
	int32 markRead = sendan_prefs().markRead;
	if (record->IsUnread() && markRead == kMarkReadAtOnce)
		_MarkRead(record, B_READ);
	else if (record->IsUnread() && markRead == kMarkReadAfterDelay) {
		// Read after two seconds on the message, so going down the list
		// with the arrow keys does not mark everything read.
		BMessage message(kMsgMarkReadLater);
		message.AddRef("ref", &record->ref);
		fReadRunner = new BMessageRunner(BMessenger(this), &message,
			kMarkReadDelay, 1);
	}
	_UpdateActions();
}


void
MainWindow::_MarkRead(MailRecord* record, read_flags flag)
{
	if (record == NULL)
		return;
	// As Haiku Mail's TMailWindow::MarkMessageRead(): write the attribute
	// at once, and tell the daemon, which tells the server.
	BNode node(&record->ref);
	if (node.InitCheck() != B_OK)
		return;
	write_read_attr(node, flag);
	BMailDaemon().MarkAsRead(record->account, record->ref, flag);
	// A read receipt set to "Always send" goes now (code review P5).
	if (flag == B_READ)
		fReading->MessageRead(record->ref);
	record->Load(record->ref);
	_UpdateItem(record);
}


void
MainWindow::_ToggleFlag(MailRecord* record)
{
	if (record == NULL)
		return;
	// MAIL:status "Starred" is the flag; the IMAP add-on keeps it in step
	// with the server's \Flagged (docs/design/MAIL.md, the feature table).
	BNode node(&record->ref);
	if (node.InitCheck() != B_OK)
		return;
	BString status;
	if (record->IsFlagged())
		status = record->IsUnread() ? "New" : "Read";
	else
		status = "Starred";
	node.WriteAttrString(B_MAIL_ATTR_STATUS, &status);
	record->Load(record->ref);
	_UpdateItem(record);
}


void
MainWindow::_Trash(MailRecord* record)
{
	if (record == NULL)
		return;
	// Haiku Mail asks Tracker, which keeps where the file came from so
	// Restore puts it back.
	BMessenger tracker("application/x-vnd.Be-TRAK");
	if (!tracker.IsValid()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Move to Trash"),
			B_TRANSLATE("Tracker is not running, so the message cannot be "
				"moved to the Trash."), B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return;
	}
	BMessage message('Ttrs');
	message.AddRef("refs", &record->ref);
	tracker.SendMessage(&message);
}


void
MainWindow::_Step(int32 step, bool unreadOnly)
{
	int32 count = fList->CountItems();
	if (count == 0)
		return;
	int32 index = fList->CurrentSelection();
	if (index < 0)
		index = step > 0 ? -1 : count;
	for (index += step; index >= 0 && index < count; index += step) {
		MailRecord* record = _RecordAt(index);
		if (!unreadOnly || (record != NULL && record->IsUnread()))
			break;
	}
	if (index < 0 || index >= count)
		return;
	fList->Select(index);
	fList->ScrollToSelection();
}


// #pragma mark - search, move and junk


void
MainWindow::_Search()
{
	// docs/design/MAIL.md, decision 26: "This folder" filters the messages
	// already loaded; "All mail" is a live query on the MAIL: attributes.
	BString text(fSearch->Text());
	text.Trim();
	bool all = fSearchAllItem->IsMarked();
	bool searching = fSource == &fSearchSource;
	fFilter = text;
	if (text.IsEmpty() || !all) {
		if (searching) {
			// Back to the folder or query from before the search.
			MailSource* back = NULL;
			for (int32 i = 0; i < fSourceList.CountItems(); i++) {
				if (fSourceList.ItemAt(i)->id == fSearchReturnId)
					back = fSourceList.ItemAt(i);
			}
			if (back == NULL) {
				for (int32 i = 0; i < fSourceList.CountItems(); i++) {
					if (fSourceList.ItemAt(i)->kind == kSourceFolder) {
						back = fSourceList.ItemAt(i);
						break;
					}
				}
			}
			fSource = NULL;
			if (back != NULL)
				_SelectSource(back->id.String());
			return;
		}
		_FillList();
		return;
	}

	if (!searching && fSource != NULL)
		fSearchReturnId = fSource->id;
	BString pattern = query_pattern(text);
	const char* attributes[] = { B_MAIL_ATTR_SUBJECT, B_MAIL_ATTR_NAME,
		B_MAIL_ATTR_FROM, B_MAIL_ATTR_TO };
	fSearchSource.predicate = "";
	for (size_t i = 0; i < sizeof(attributes) / sizeof(attributes[0]); i++) {
		if (i > 0)
			fSearchSource.predicate << "||";
		fSearchSource.predicate << "(" << attributes[i] << "==\"" << pattern
			<< "\")";
	}
	fSearchSource.label = B_TRANSLATE("Search");
	fSources->DeselectAll();
	_ShowSource(&fSearchSource);
}


bool
MainWindow::_MatchesFilter(const MailRecord* record) const
{
	// The query of "All mail" found them already.
	if (fFilter.IsEmpty() || fSource == &fSearchSource)
		return true;
	BString filter = fold_case(fFilter);
	return fold_case(record->subject).FindFirst(filter) >= 0
		|| fold_case(record->from).FindFirst(filter) >= 0
		|| fold_case(record->address).FindFirst(filter) >= 0
		|| fold_case(record->to).FindFirst(filter) >= 0;
}


MailSource*
MainWindow::_FolderSourceFor(const node_ref& folder) const
{
	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		MailSource* source = fSourceList.ItemAt(i);
		if (source->kind == kSourceFolder && source->folderNode == folder)
			return source;
	}
	return NULL;
}


MailSource*
MainWindow::_FolderSource(int32 account, int32 rank) const
{
	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		MailSource* source = fSourceList.ItemAt(i);
		if (source->kind == kSourceFolder && source->account == account
			&& source->rank == rank)
			return source;
	}
	return NULL;
}


int32
MainWindow::_AccountOf(const MailRecord* record) const
{
	// The folder the file is in says the account; a message found by a
	// query in a folder Sendan does not show keeps its MAIL:account_id.
	node_ref folder;
	folder.device = record->ref.device;
	folder.node = record->ref.directory;
	MailSource* source = _FolderSourceFor(folder);
	return source != NULL ? source->account : record->account;
}


void
MainWindow::_FillMoveMenu(const MailRecord* record)
{
	// Message > Move to: the folders of the message's account, the one it
	// is in grayed (decision 27).
	while (BMenuItem* item = fMoveMenu->RemoveItem((int32)0))
		delete item;
	fJunkItem->SetLabel(B_TRANSLATE("Mark as junk"));
	fJunkItem->SetEnabled(false);
	fMoveMenu->SetEnabled(false);
	if (record == NULL)
		return;
	int32 account = _AccountOf(record);
	node_ref folder;
	folder.device = record->ref.device;
	folder.node = record->ref.directory;
	MailSource* here = _FolderSourceFor(folder);
	for (int32 i = 0; i < fSourceList.CountItems(); i++) {
		MailSource* source = fSourceList.ItemAt(i);
		if (source->kind != kSourceFolder || source->account != account)
			continue;
		BMessage* message = new BMessage(kMsgMoveTo);
		message->AddString("id", source->id);
		BSourceListItem* row = fSources->ItemForId(source->id);
		BMenuItem* item = new BMenuItem(row != NULL ? row->Label()
			: source->label.String(), message);
		item->SetEnabled(source != here);
		fMoveMenu->AddItem(item);
	}
	fMoveMenu->SetEnabled(fMoveMenu->CountItems() > 0);
	bool inJunk = here != NULL && here->rank == 3;
	if (inJunk)
		fJunkItem->SetLabel(B_TRANSLATE("Not junk"));
	fJunkItem->SetEnabled(_FolderSource(account, inJunk ? 0 : 3) != NULL);
}


void
MainWindow::_MoveTo(const entry_ref& ref, const MailSource* folder)
{
	// A move inside one account; the IMAP add-on sees the file go from one
	// of its folders to another and moves it on the server too
	// (IMAPProtocol::HandleNodeMessage()). Another account's folder, or a
	// file from outside the accounts, is refused: that add-on would keep
	// the message on its server as a copy.
	if (folder == NULL || folder->kind != kSourceFolder || !is_mail_file(ref))
		return;
	node_ref from;
	from.device = ref.device;
	from.node = ref.directory;
	if (from == folder->folderNode)
		return;
	MailSource* source = _FolderSourceFor(from);
	if (source == NULL || source->account != folder->account) {
		beep();
		return;
	}
	BEntry entry(&ref);
	BDirectory target(&folder->folder);
	if (entry.InitCheck() != B_OK || target.InitCheck() != B_OK)
		return;
	status_t status = entry.MoveTo(&target);
	for (int32 number = 2; status == B_FILE_EXISTS && number < 100;
			number++) {
		BString name(ref.name);
		name << " " << number;
		status = entry.MoveTo(&target, name.String());
	}
	node_ref moved;
	if (status == B_OK && entry.GetNodeRef(&moved) == B_OK
		&& fCounter->Moved(moved, folder->folderNode))
		_UpdateCounts();
	if (status != B_OK) {
		BString text(B_TRANSLATE("The message could not be moved to %folder%."));
		BSourceListItem* row = fSources->ItemForId(folder->id);
		text.ReplaceFirst("%folder%", row != NULL ? row->Label()
			: folder->label.String());
		BAlert* alert = new BAlert(B_TRANSLATE("Move to"), text,
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
	}
}


void
MainWindow::_Junk(MailRecord* record)
{
	// Mark as junk moves to the account's Junk folder; inside Junk it is
	// Not junk, which moves back to the Inbox (decision 27).
	if (record == NULL)
		return;
	node_ref folder;
	folder.device = record->ref.device;
	folder.node = record->ref.directory;
	MailSource* here = _FolderSourceFor(folder);
	bool inJunk = here != NULL && here->rank == 3;
	MailSource* target = _FolderSource(_AccountOf(record), inJunk ? 0 : 3);
	if (target == NULL) {
		BAlert* alert = new BAlert(B_TRANSLATE("Mark as junk"),
			B_TRANSLATE("This account has no Junk folder."),
			B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return;
	}
	entry_ref ref = record->ref;
	_MoveTo(ref, target);
}


BString
MainWindow::_WhenText(time_t when) const
{
	// Today the time, yesterday "Yesterday", this week the day, before
	// that the date (the mockup's list).
	BString text;
	if (when <= 0)
		return text;
	time_t now = time(NULL);
	struct tm today, then;
	localtime_r(&now, &today);
	localtime_r(&when, &then);
	today.tm_hour = today.tm_min = today.tm_sec = 0;
	today.tm_isdst = -1;
	time_t midnight = mktime(&today);
	if (when >= midnight) {
		BTimeFormat().Format(text, when, B_SHORT_TIME_FORMAT);
		return text;
	}
	// Days by the calendar, not by 24 hours: a day with a clock change
	// has 23 or 25 (code review W15).
	struct tm day = today;
	day.tm_mday -= 1;
	day.tm_isdst = -1;
	if (when >= mktime(&day))
		return B_TRANSLATE("Yesterday");
	day = today;
	day.tm_mday -= 6;
	day.tm_isdst = -1;
	BDateFormat format;
	if (when >= mktime(&day)) {
		format.SetDateFormat(B_SHORT_DATE_FORMAT, "EEE");
		format.Format(text, when, B_SHORT_DATE_FORMAT);
		return text;
	}
	format.SetDateFormat(B_SHORT_DATE_FORMAT,
		then.tm_year == today.tm_year ? "d MMM" : "d MMM yyyy");
	format.Format(text, when, B_SHORT_DATE_FORMAT);
	return text;
}


void
MainWindow::_SaveSettings()
{
	BMessage settings;
	settings.AddRect("frame", Frame());
	settings.AddInt32("layout", fList->RowLayout());
	settings.AddBool("conversations", fConversations);
	settings.AddInt32("sort column", fSortColumn);
	settings.AddBool("sort ascending", fSortAscending);
	if (fSource == &fSearchSource)
		settings.AddString("source", fSearchReturnId);
	else if (fSource != NULL)
		settings.AddString("source", fSource->id);
	if (!fPrintSettings.IsEmpty())
		settings.AddMessage("print", &fPrintSettings);
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append(kSettingsName) != B_OK)
		return;
	// Written beside it and renamed over it: a crash or a full disk keeps
	// the old file (code review L12, R2).
	BMallocIO flat;
	if (settings.Flatten(&flat) == B_OK)
		r5_replace_file(path.Path(), flat.Buffer(), flat.BufferLength());
}


void
MainWindow::_UpdateGlass()
{
	// Glass behind the menu bar and the toolbar, while the frosted effect
	// is on; the folder column, the list and the reading pane stay opaque
	// (docs/design/MAIL.md, decision 16; code review W9). Without the
	// effect each is the panel.
	BAppearanceKit::set_window_glass(this, true);
	BAppearanceKit::set_chrome_glass(fMenuBar, true);
	BAppearanceKit::set_chrome_glass(fToolBar, true);
}


void
MainWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		_UpdateGlass();
		Unlock();
	}
}


bool
MainWindow::QuitRequested()
{
	// Sendan asks its other windows first: a message with unsaved text may
	// say Cancel, and Sendan then stays as it is, this window too (code
	// review W15, SendanApp::QuitRequested()).
	if (!fQuitAllowed) {
		be_app->PostMessage(B_QUIT_REQUESTED);
		return false;
	}
	_SaveSettings();
	return true;
}


void
MainWindow::AllowQuit()
{
	fQuitAllowed = true;
}


void
MainWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSourceSelected:
		{
			const char* id = message->GetString("id", NULL);
			if (id == NULL)
				id = fSources->SelectedId();
			if (id == NULL || (fSource != NULL && fSource->id == id))
				break;
			// Another folder or query ends a search.
			if (!fFilter.IsEmpty()) {
				fFilter = "";
				fSearch->SetText("");
			}
			_SelectSource(id);
			break;
		}
		case kMsgSearch:
		{
			// "All mail" starts a query of the whole disk: it waits until
			// the typing pauses (code review W14).
			delete fSearchRunner;
			fSearchRunner = NULL;
			BString text(fSearch->Text());
			text.Trim();
			if (fSearchAllItem->IsMarked() && !text.IsEmpty()) {
				BMessage later(kMsgSearchScope);
				fSearchRunner = new BMessageRunner(BMessenger(this), &later,
					kSearchDelay, 1);
				if (fSearchRunner->InitCheck() == B_OK)
					break;
				delete fSearchRunner;
				fSearchRunner = NULL;
			}
			_Search();
			break;
		}
		case kMsgSearchScope:
			delete fSearchRunner;
			fSearchRunner = NULL;
			_Search();
			break;
		case kMsgSearchClear:
			fSearch->SetText("");
			_Search();
			break;
		case kMsgFocusSearch:
			// From the menu, the shortcut, or the application (hey Sendan
			// 'Sfsr'): typed text goes only to the active window.
			Activate();
			fSearch->MakeFocus(true);
			fSearch->TextView()->SelectAll();
			if (message->IsSourceWaiting()) {
				// The answer hey prints, as for a scripting request: the
				// window got the request and the field has the focus.
				BMessage reply(B_REPLY);
				reply.AddBool("result", fSearch->TextView()->IsFocus());
				reply.AddInt32("error", B_OK);
				message->SendReply(&reply);
			}
			break;
		case kMsgMoveTo:
		{
			MailSource* folder = NULL;
			const char* id = message->GetString("id", "");
			for (int32 i = 0; i < fSourceList.CountItems(); i++) {
				if (fSourceList.ItemAt(i)->kind == kSourceFolder
					&& fSourceList.ItemAt(i)->id == id)
					folder = fSourceList.ItemAt(i);
			}
			if (folder == NULL)
				break;
			entry_ref ref;
			if (message->FindRef("refs", &ref) != B_OK) {
				MailRecord* record = _SelectedRecord();
				if (record != NULL)
					_MoveTo(record->ref, folder);
				break;
			}
			for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
				_MoveTo(ref, folder);
			break;
		}
		case kMsgJunk:
			_Junk(_SelectedRecord());
			break;
		case kMsgLoaded:
			if (message->GetInt32("generation", -1) != fGeneration)
				break;
			_AddRecords(message);
			if (message->GetBool("done", false))
				fLoading = false;
			// Fill the list after the first batch, so a large folder
			// shows at once, and at the end.
			if (!fLoading || fList->FullListCountItems() == 0)
				_FillList();
			else
				_UpdateStatus();
			break;
		case kMsgSavedQueries:
			_BuildSources();
			break;
		case B_NODE_MONITOR:
			_FolderChanged(message);
			break;

		case kMsgMessageSelected:
			_ShowSelection();
			break;
		case kMsgMarkReadLater:
		{
			entry_ref ref;
			MailRecord* record = _SelectedRecord();
			if (message->FindRef("ref", &ref) == B_OK && record != NULL
				&& record->ref == ref && record->IsUnread())
				_MarkRead(record, B_READ);
			break;
		}
		case kMsgOpenMessage:
		{
			// The application opens a draft to go on with, other mail to
			// read (SendanApp.cpp).
			MailRecord* record = _SelectedRecord();
			if (record != NULL) {
				BMessage open(B_REFS_RECEIVED);
				open.AddRef("refs", &record->ref);
				be_app->PostMessage(&open);
			}
			break;
		}
		case kMsgNew:
			be_app->PostMessage(kMsgNew);
			break;
		case kMsgReply:
		case kMsgReplyAll:
		case kMsgForward:
		case kMsgHoverReply:
		{
			MailRecord* record = message->what == kMsgHoverReply
				? _RecordAt(message->GetInt32("index", -1))
				: _SelectedRecord();
			if (record == NULL)
				break;
			BMessage compose(message->what == kMsgHoverReply ? kMsgReply
				: message->what);
			compose.AddRef("ref", &record->ref);
			be_app->PostMessage(&compose);
			break;
		}
		case kMsgPrefsChanged:
			fReading->PrefsChanged();
			sendan_apply_toolbar(fToolBar);
			break;
		case kMsgSort:
			fSortColumn = message->GetInt32("column", kColumnWhen);
			fSortAscending = message->GetBool("ascending", false);
			_FillList();
			fList->ScrollToSelection();
			break;

		case kMsgHoverRead:
		case kMsgHoverTrash:
		{
			MailRecord* record = _RecordAt(message->GetInt32("index", -1));
			if (record == NULL)
				break;
			if (message->what == kMsgHoverTrash)
				_Trash(record);
			else
				_MarkRead(record, record->IsUnread() ? B_READ : B_UNREAD);
			break;
		}
		case kMsgMarkRead:
			_MarkRead(_SelectedRecord(), B_READ);
			break;
		case kMsgMarkUnread:
			delete fReadRunner;
			fReadRunner = NULL;
			_MarkRead(_SelectedRecord(), B_UNREAD);
			break;
		case kMsgFlag:
			_ToggleFlag(_SelectedRecord());
			break;
		case kMsgTrash:
			_Trash(_SelectedRecord());
			break;
		case kMsgNext:
			_Step(1, false);
			break;
		case kMsgPrevious:
			_Step(-1, false);
			break;

		case kMsgPrint:
			// With the page setup (code review W12).
			fReading->Print(&fPrintSettings);
			break;
		case kMsgPageSetup:
		{
			BPrintJob job(B_TRANSLATE_SYSTEM_NAME("Sendan"));
			if (!fPrintSettings.IsEmpty())
				job.SetSettings(new BMessage(fPrintSettings));
			if (job.ConfigPage() == B_OK && job.Settings() != NULL)
				fPrintSettings = *job.Settings();
			break;
		}
		case kMsgCheckMail:
			BMailDaemon().CheckAndSendQueuedMail();
			break;
		case kMsgAccounts:
			// Accounts are in Settings, Online accounts (docs/design/MAIL.md).
			r5_settings_open_page("online");
			break;
		case kMsgEditQueries:
		{
			BPath path;
			if (sendan_queries_directory(&path) != B_OK)
				break;
			create_directory(path.Path(), 0700);
			entry_ref ref;
			if (get_ref_for_path(path.Path(), &ref) == B_OK) {
				BMessage open(B_REFS_RECEIVED);
				open.AddRef("refs", &ref);
				BMessenger("application/x-vnd.Be-TRAK").SendMessage(&open);
			}
			break;
		}
		case kMsgRoomy:
			_SetRowLayout(BAppearanceKit::B_SUMMARY_TWO_LINES);
			break;
		case kMsgCompact:
			_SetRowLayout(BAppearanceKit::B_SUMMARY_COMPACT);
			break;
		case kMsgConversations:
			fConversations = !fConversations;
			_FillList();
			fList->ScrollToSelection();
			break;

		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			// The chrome redraws as glass or as the panel.
			PostMessage(message, fMenuBar);
			PostMessage(message, fToolBar);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}
