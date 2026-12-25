/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Pogger: feeds, articles and the text.
 */


#include "PoggerWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <Directory.h>
#include <File.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <ScrollView.h>
#include <SplitView.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TextView.h>

#include <ChromeView.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <SourceListView.h>
#include <SummaryListView.h>
#include <TextField.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <string.h>

#include <type_traits>

#include "DeskbarItem.h"
#include "ReadingPane.h"
#include "SideWindows.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PoggerWindow"


using namespace BAppearanceKit;


enum {
	kMsgSource = 'pwsr',
	kMsgSelected = 'pwsl',
	kMsgOpenPage = 'pwop',
	kMsgToggleRead = 'pwtr',
	kMsgTrash = 'pwth',
		// of what is selected; a menu puts an "index" of its own in there
	kMsgHoverRead = 'pwhr',
	kMsgHoverTrash = 'pwht',
		// "index": int32, the row
	kMsgCopyAddress = 'pwca',
	kMsgSearch = 'pwse',
	kMsgFocusSearch = 'pwfs',
	kMsgLoaded = 'pwld',
	kMsgReload = 'pwrl',
	kMsgMore = 'pwmo',
	kMsgArticleMenu = 'pwam',
	kMsgFeedMenu = 'pwfm',
	kMsgEditFeed = 'pwef',
	kMsgRemoveFeed = 'pwrf',
	kMsgRemoveAnswer = 'pwra',
	kMsgMarkAll = 'pwma',
	kMsgOpenFolder = 'pwof'
};

static const char* const kAllId = "all";
static const char* const kUnreadId = "unread";
static const char* const kFeedPrefix = "feed:";

static const bigtime_t kReloadDelay = 300000;
	// files come one by one


// A list that shows a menu for the row under the right mouse button.
template<class List>
class MenuList : public List {
public:
	MenuList(const char* name, uint32 what)
		:
		List(name),
		fWhat(what)
	{
	}

	virtual void MouseDown(BPoint where)
	{
		const BMessage* const message = this->Window()->CurrentMessage();
		if (message == NULL || (message->GetInt32("buttons", 0)
				& B_SECONDARY_MOUSE_BUTTON) == 0) {
			List::MouseDown(where);
			return;
		}
		const int32 index = this->IndexOf(where);
		if (index < 0)
			return;
		if constexpr (std::is_same_v<List, BSourceListView>) {
			if (static_cast<BSourceListItem*>(this->ItemAt(index))->Kind()
					!= B_SOURCE_LIST_ROW) {
				return;
			}
		}
		this->Select(index);
		BMessage menu(fWhat);
		menu.AddPoint("where", this->ConvertToScreen(where));
		this->Window()->PostMessage(&menu);
	}

private:
	uint32 fWhat;
};


// The line between two columns, as in Sendan.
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
		SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			B_DARKEN_2_TINT));
		FillRect(frame);
	}
};


// Delete moves an article to the Trash, Escape empties the search field.
static filter_result
list_key(BMessage* message, BHandler** target, BMessageFilter* filter)
{
	const char* const bytes = message->GetString("bytes", "");
	if (bytes[0] != B_DELETE && bytes[0] != B_BACKSPACE)
		return B_DISPATCH_MESSAGE;
	filter->Looper()->PostMessage(kMsgTrash);
	return B_SKIP_MESSAGE;
}


static filter_result
search_key(BMessage* message, BHandler** target, BMessageFilter* filter)
{
	if (message->GetString("bytes", "")[0] != B_ESCAPE)
		return B_DISPATCH_MESSAGE;
	BTextView* const text = dynamic_cast<BTextView*>(*target);
	if (text == NULL || text->TextLength() == 0)
		return B_DISPATCH_MESSAGE;
	text->SelectAll();
	text->Delete();
	return B_SKIP_MESSAGE;
}


// #pragma mark - the thread that reads the folder


struct LoadJob {
	BMessenger	window;
	BString		folder;
	int32		generation;
};


static status_t
load_thread(void* data)
{
	LoadJob* const job = static_cast<LoadJob*>(data);
	std::vector<Article>* const articles = new std::vector<Article>;
	load_articles(job->folder, *articles);
	BMessage loaded(kMsgLoaded);
	loaded.AddPointer("articles", articles);
	loaded.AddInt32("generation", job->generation);
	if (job->window.SendMessage(&loaded) != B_OK)
		delete articles;
	delete job;
	return B_OK;
}


// #pragma mark - PoggerWindow


PoggerWindow::PoggerWindow()
	:
	BWindow(BRect(0, 0, 10, 10), "Pogger", B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_QUIT_ON_WINDOW_CLOSE),
	fSource(kAllId),
	fShown(-1),
	fGeneration(0),
	fLoaded(false),
	fReloadRunner(NULL),
	fCall(this)
{
	fSettings.Load();
	_BuildToolBar();

	fSources = new MenuList<BSourceListView>("feeds", kMsgFeedMenu);
	fSources->SetSelectionMessage(new BMessage(kMsgSource));
	BScrollView* sourceScroll = new BScrollView("feeds scroll", fSources, 0,
		false, true, B_NO_BORDER);
	sourceScroll->SetExplicitMinSize(BSize(px(130), B_SIZE_UNSET));

	fList = new MenuList<BSummaryListView>("articles", kMsgArticleMenu);
	fList->SetSelectionMessage(new BMessage(kMsgSelected));
	fList->SetInvocationMessage(new BMessage(kMsgOpenPage));
	fList->AddFilter(new BMessageFilter(B_KEY_DOWN, list_key));
	const float side = fList->IconSize();
	// The list keeps these pictures, so a gray that also shows after a change
	// between light and dark.
	const rgb_color ink = { 128, 128, 128, 255 };
	BBitmap* unread = r5_glyph_bitmap(R5_GLYPH_MAIL, side, ink);
	BBitmap* read = r5_glyph_bitmap(R5_GLYPH_CIRCLE, side, ink);
	BBitmap* trash = r5_icon_bitmap(R5_ICON_TRASH, side);
	fList->AddHoverAction(new BMessage(kMsgHoverRead), unread,
		B_TRANSLATE("Mark as unread"), read, B_TRANSLATE("Mark as read"));
	fList->AddHoverAction(new BMessage(kMsgHoverTrash), trash,
		B_TRANSLATE("Move to Trash"));
	delete unread;
	delete read;
	delete trash;
	BScrollView* listScroll = new BScrollView("articles scroll", fList, 0,
		false, true, B_NO_BORDER);
	listScroll->SetExplicitMinSize(BSize(px(180), B_SIZE_UNSET));

	fReading = new ReadingPane(new BMessage(kMsgOpenPage),
		new BMessage(kMsgAddFeed));

	SplitLines* split = new SplitLines;
	split->AddChild(sourceScroll, 170.0f);
	split->AddChild(listScroll, 270.0f);
	split->AddChild(fReading, 420.0f);
	split->SetCollapsible(false);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fToolBar)
		.Add(split, 1.0f);

	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgAddFeed));
	AddShortcut('R', B_COMMAND_KEY, new BMessage(kMsgUpdate));
	AddShortcut('F', B_COMMAND_KEY, new BMessage(kMsgFocusSearch));
	AddShortcut('U', B_COMMAND_KEY, new BMessage(kMsgToggleRead));
	AddShortcut(',', B_COMMAND_KEY, new BMessage(kMsgSettings));

	_RestoreFrame();
	create_directory(fSettings.folder, 0755);
	_LoadFeeds();
	_LoadArticles();
	_Watch();
	fList->MakeFocus(true);
}


PoggerWindow::~PoggerWindow()
{
	delete fReloadRunner;
	stop_watching(this);
}


void
PoggerWindow::_BuildToolBar()
{
	fToolBar = new BChromeView("toolbar", B_HORIZONTAL, px(4),
		B_CHROME_EDGE_BOTTOM);
	fToolBar->GroupLayout()->SetInsets(px(8), px(5), px(8), px(5));
	fAddButton = new BToolButton("add", B_TRANSLATE("Add feed"),
		new BMessage(kMsgAddFeed));
	fUpdateButton = new BToolButton("update", B_TRANSLATE("Update"),
		new BMessage(kMsgUpdate));
	fUpdateButton->SetToolTip(B_TRANSLATE("Look for new articles"));
	fStatus = new BStringView("status", "");
	fStatus->SetTruncation(B_TRUNCATE_END);
	fStatus->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fSearch = new BTextField("search");
	fSearch->SetPlaceholder(B_TRANSLATE("Search"));
	fSearch->SetModificationMessage(new BMessage(kMsgSearch));
	fSearch->SetCompact(true);
	fSearch->SetExplicitMinSize(BSize(px(170), B_SIZE_UNSET));
	fSearch->SetExplicitMaxSize(BSize(px(170), B_SIZE_UNSET));
	fSearch->TextView()->AddFilter(new BMessageFilter(B_KEY_DOWN,
		search_key));
	fMoreButton = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	fMoreButton->SetToolTip(B_TRANSLATE("More"));
	BLayoutBuilder::Group<>(fToolBar->GroupLayout())
		.Add(fAddButton)
		.Add(fUpdateButton)
		.Add(fStatus, 1.0f)
		.Add(fSearch)
		.Add(fMoreButton);
	_UpdateIcons();
}


// The symbols have the colour of the text beside them.
void
PoggerWindow::_UpdateIcons()
{
	const float side = px(16);
	const rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	const struct {
		BControl*	control;
		r5_glyph	glyph;
	} kSymbols[] = { { fAddButton, R5_GLYPH_PLUS },
		{ fUpdateButton, R5_GLYPH_RELOAD }, { fSearch, R5_GLYPH_SEARCH } };
	for (size_t i = 0; i < B_COUNT_OF(kSymbols); i++) {
		BBitmap* symbol = r5_glyph_bitmap(kSymbols[i].glyph, side, ink);
		kSymbols[i].control->SetIcon(symbol, B_CREATE_DISABLED_ICON_BITMAPS);
		delete symbol;
	}
}


static BString
frame_file()
{
	BString path;
	if (settings_folder(&path) == B_OK)
		path << "/Window";
	return path;
}


void
PoggerWindow::_RestoreFrame()
{
	BFile file(frame_file(), B_READ_ONLY);
	BMessage saved;
	BRect frame;
	if (file.InitCheck() == B_OK && saved.Unflatten(&file) == B_OK
		&& saved.FindRect("frame", &frame) == B_OK && frame.IsValid()) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
		MoveOnScreen();
	} else {
		ResizeTo(px(860), px(560));
		CenterOnScreen();
	}
}


void
PoggerWindow::_SaveFrame()
{
	BMessage saved;
	saved.AddRect("frame", Frame());
	BMallocIO flat;
	if (saved.Flatten(&flat) == B_OK)
		r5_replace_file(frame_file(), flat.Buffer(), flat.BufferLength());
}


void
PoggerWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		set_window_glass(this, true);
		set_chrome_glass(fToolBar, true);
		Unlock();
	}
}


bool
PoggerWindow::QuitRequested()
{
	_SaveFrame();
	return true;
}


void
PoggerWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	BWindow::DispatchMessage(message, handler);
	if (message->what == B_COLORS_UPDATED && handler == this)
		_UpdateIcons();
}


void
PoggerWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSource:
		{
			const char* const id = fSources->SelectedId();
			if (id == NULL || fSource == id)
				break;
			fSource = id;
			fKeep.clear();
			_ShowArticles();
			break;
		}
		case kMsgSelected:
			_ShowSelection();
			break;
		case kMsgOpenPage:
			_OpenInBrowser();
			break;
		case kMsgToggleRead:
			_ToggleRead(fList->CurrentSelection());
			break;
		case kMsgHoverRead:
			_ToggleRead(message->GetInt32("index", -1));
			break;
		case kMsgTrash:
			_Trash(fList->CurrentSelection());
			break;
		case kMsgHoverTrash:
			_Trash(message->GetInt32("index", -1));
			break;
		case kMsgCopyAddress:
		{
			const Article* const article = _SelectedArticle();
			if (article == NULL || !be_clipboard->Lock())
				break;
			be_clipboard->Clear();
			be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE,
				article->address.String(), article->address.Length());
			be_clipboard->Commit();
			be_clipboard->Unlock();
			break;
		}
		case kMsgSearch:
			fKeep.clear();
			_ShowArticles();
			break;
		case kMsgFocusSearch:
			fSearch->MakeFocus(true);
			break;
		case kMsgLoaded:
			_ArticlesLoaded(*message);
			break;
		case B_NODE_MONITOR:
			_FolderChanged();
			break;
		case kMsgReload:
			delete fReloadRunner;
			fReloadRunner = NULL;
			_LoadFeeds();
			_LoadArticles();
			break;
		case kMsgMore:
			_ShowMenu();
			break;
		case kMsgArticleMenu:
			_ShowArticleMenu(message->GetPoint("where", B_ORIGIN));
			break;
		case kMsgFeedMenu:
			_ShowMenu();
			break;
		case kMsgAddFeed:
			_ShowSide(new AddFeedWindow(this,
				message->GetString("address", "")));
			break;
		case kMsgFeedAdded:
			_LoadFeeds();
			_LoadArticles();
			if (fSettings.interval != 0)
				show_in_deskbar(true);
			break;
		case kMsgEditFeed:
			if (_SelectedFeed() != NULL)
				_ShowSide(new EditFeedWindow(this, *_SelectedFeed()));
			break;
		case kMsgFeedChanged:
			_ChangeFeed(*message);
			break;
		case kMsgRemoveFeed:
			_AskRemoveFeed();
			break;
		case kMsgRemoveAnswer:
			_RemoveFeed(*message);
			break;
		case kMsgMarkAll:
			_MarkAllRead();
			break;
		case kMsgOpenFolder:
		{
			create_directory(fSettings.folder, 0755);
			entry_ref ref;
			if (get_ref_for_path(fSettings.folder, &ref) == B_OK)
				be_roster->Launch(&ref);
			break;
		}
		case kMsgUpdate:
			_Update();
			break;
		case kMsgProgress:
		{
			BString text(B_TRANSLATE("%name% (%number% of %total%)"));
			BString number;
			number << message->GetInt32("number", 0);
			BString total;
			total << message->GetInt32("total", 0);
			text.ReplaceFirst("%number%", number);
			text.ReplaceFirst("%total%", total);
			text.ReplaceFirst("%name%", message->GetString("name", ""));
			fStatus->SetText(text);
			break;
		}
		case kMsgDone:
			_UpdateDone(*message);
			break;
		case kMsgCheckUpdater:
			if (fCall.IsGone())
				_UpdateDone(BMessage(kMsgDone));
			break;
		case kMsgSettings:
			_ShowSide(new SettingsWindow(this));
			break;
		case kMsgSettingsChanged:
		{
			const BString folder(fSettings.folder);
			fSettings.Load();
			show_in_deskbar(fSettings.interval != 0 && !fFeeds.empty());
			if (folder != fSettings.folder) {
				create_directory(fSettings.folder, 0755);
				_Watch();
				_LoadArticles();
			}
			break;
		}
		case kMsgAbout:
			be_app->PostMessage(kMsgAbout);
			break;
		case B_REFS_RECEIVED:
		{
			// an article or a feed that somebody opened in Tracker
			entry_ref ref;
			if (message->FindRef("refs", &ref) != B_OK)
				break;
			Subscription feed;
			Article article;
			if (article.Load(ref) == B_OK) {
				fOpenFirst = ref;
				_SelectSource(kAllId);
				if (fLoaded)
					_LoadArticles();
			} else if (feed.Load(ref) == B_OK) {
				BString id(kFeedPrefix);
				id << feed.name;
				_SelectSource(id);
			}
			break;
		}
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


// #pragma mark - feeds


static BString
feed_id(const Subscription& feed)
{
	BString id(kFeedPrefix);
	id << feed.name;
	return id;
}


void
PoggerWindow::_LoadFeeds()
{
	load_subscriptions(fFeeds);
	_ShowFeeds();
}


void
PoggerWindow::_ShowFeeds()
{
	std::vector<BListItem*> old;
	for (int32 i = 0; i < fSources->FullListCountItems(); i++)
		old.push_back(fSources->FullListItemAt(i));
	fSources->MakeEmpty();
	for (size_t i = 0; i < old.size(); i++)
		delete old[i];

	fSources->AddItem(new BSourceListItem(B_TRANSLATE("All"), kAllId));
	fSources->AddItem(new BSourceListItem(B_TRANSLATE("Unread"), kUnreadId));
	if (!fFeeds.empty()) {
		fSources->AddItem(new BSourceListItem(B_TRANSLATE("Feeds"), "feeds",
			NULL, B_SOURCE_LIST_HEADING));
	}
	for (size_t i = 0; i < fFeeds.size(); i++) {
		fSources->AddItem(new BSourceListItem(fFeeds[i].name,
			feed_id(fFeeds[i])));
	}
	if (!fSources->SelectId(fSource)) {
		fSource = kAllId;
		fSources->SelectId(fSource);
		_ShowArticles();
	}
	_UpdateCounts();
	fUpdateButton->SetEnabled(!fFeeds.empty() && !fCall.IsBusy());
}


void
PoggerWindow::_UpdateCounts()
{
	std::map<BString, int32> unread;
	int32 total = 0;
	for (size_t i = 0; i < fArticles.size(); i++) {
		if (fArticles[i].unread) {
			unread[fArticles[i].source]++;
			total++;
		}
	}
	for (int32 i = 0; i < fSources->FullListCountItems(); i++) {
		BSourceListItem* const item = static_cast<BSourceListItem*>(
			fSources->FullListItemAt(i));
		if (item->Kind() != B_SOURCE_LIST_ROW)
			continue;
		const BString id(item->Id());
		int32 count = total;
		if (id == kAllId)
			count = (int32)fArticles.size();
		else if (id != kUnreadId)
			count = unread[item->Label()];
		item->SetCount(count > 0 ? count : -1);
		item->SetEmphasized(id != kAllId && count > 0);
	}
}


void
PoggerWindow::_SelectSource(const char* id)
{
	if (fSource == id || !fSources->SelectId(id))
		return;
	fSource = id;
	fKeep.clear();
	_ShowArticles();
}


const Subscription*
PoggerWindow::_SelectedFeed() const
{
	std::vector<Subscription>::const_iterator feed = fFeeds.begin();
	while (feed != fFeeds.end() && feed_id(*feed) != fSource)
		feed++;
	return feed != fFeeds.end() ? &*feed : NULL;
}


void
PoggerWindow::_ChangeFeed(const BMessage& message)
{
	entry_ref ref;
	if (message.FindRef("ref", &ref) != B_OK)
		return;
	const BString name(message.GetString("name", ""));
	for (size_t i = 0; i < fFeeds.size(); i++) {
		// The name says which feed an article is from.
		if (fFeeds[i].ref != ref && fFeeds[i].name == name) {
			warn(B_TRANSLATE("Another feed has this name already."));
			return;
		}
	}
	for (size_t i = 0; i < fFeeds.size(); i++) {
		if (fFeeds[i].ref != ref)
			continue;
		const BString before(fFeeds[i].name);
		const bool selected = feed_id(fFeeds[i]) == fSource;
		const status_t status = fFeeds[i].Change(name,
			message.GetString("address", ""));
		if (status != B_OK) {
			BString text(B_TRANSLATE("The feed cannot be changed."));
			text << "\n\n" << strerror(status);
			warn(text);
			break;
		}
		// The articles go along with the new name.
		for (size_t j = 0; before != name && j < fArticles.size(); j++) {
			if (fArticles[j].source == before
				&& set_source(fArticles[j].ref, name) == B_OK) {
				fArticles[j].source = name;
			}
		}
		if (selected)
			fSource = feed_id(fFeeds[i]);
		break;
	}
	_LoadFeeds();
	_ShowArticles();
}


void
PoggerWindow::_AskRemoveFeed()
{
	const Subscription* const feed = _SelectedFeed();
	if (feed == NULL)
		return;
	BString text(B_TRANSLATE("Remove \"%name%\"?\n\nYou can keep its "
		"articles, or move them to the Trash."));
	text.ReplaceFirst("%name%", feed->name);
	BAlert* alert = new BAlert("Pogger", text, B_TRANSLATE("Cancel"),
		B_TRANSLATE("Move to Trash"), B_TRANSLATE("Keep articles"),
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	BMessage* answer = new BMessage(kMsgRemoveAnswer);
	answer->AddRef("ref", &feed->ref);
	answer->AddString("name", feed->name);
	alert->Go(new BInvoker(answer, this));
}


void
PoggerWindow::_RemoveFeed(const BMessage& message)
{
	const int32 which = message.GetInt32("which", 0);
	entry_ref ref;
	if (which == 0 || message.FindRef("ref", &ref) != B_OK)
		return;
	status_t status = BEntry(&ref).Remove();
	const BString name(message.GetString("name", ""));
	for (size_t i = 0; status == B_OK && which == 1 && i < fArticles.size();
			i++) {
		if (fArticles[i].source == name)
			status = move_to_trash(fArticles[i].ref);
	}
	if (status != B_OK) {
		BString text(B_TRANSLATE("The feed cannot be removed."));
		text << "\n\n" << strerror(status);
		warn(text);
	}
	_LoadFeeds();
	_LoadArticles();
	if (fFeeds.empty())
		show_in_deskbar(false);
}


// #pragma mark - articles


void
PoggerWindow::_LoadArticles()
{
	LoadJob* const job = new LoadJob;
	job->window = BMessenger(this);
	job->folder = fSettings.folder;
	job->generation = ++fGeneration;
	const thread_id thread = spawn_thread(load_thread, "read articles",
		B_NORMAL_PRIORITY, job);
	if (thread < 0 || resume_thread(thread) != B_OK)
		delete job;
}


void
PoggerWindow::_ArticlesLoaded(const BMessage& message)
{
	void* pointer = NULL;
	if (message.FindPointer("articles", &pointer) != B_OK)
		return;
	std::vector<Article>* const articles
		= static_cast<std::vector<Article>*>(pointer);
	if (message.GetInt32("generation", 0) == fGeneration) {
		fArticles.swap(*articles);
		fLoaded = true;
		_UpdateCounts();
		_ShowArticles();
	}
	delete articles;
}


bool
PoggerWindow::_IsShown(const Article& article) const
{
	if (fSource == kUnreadId) {
		if (!article.unread && fKeep.count(article.node) == 0)
			return false;
	} else if (fSource != kAllId) {
		BString id(kFeedPrefix);
		id << article.source;
		if (fSource != id)
			return false;
	}
	const char* const words = fSearch->Text();
	return words[0] == '\0' || article.Matches(words);
}


Article*
PoggerWindow::_ArticleAt(int32 index)
{
	const BSummaryListItem* const item = static_cast<BSummaryListItem*>(
		fList->ItemAt(index));
	return item != NULL ? static_cast<Article*>(item->Data()) : NULL;
}


Article*
PoggerWindow::_SelectedArticle()
{
	return _ArticleAt(fList->CurrentSelection());
}


void
PoggerWindow::_ShowArticles()
{
	// The list says nothing while it is made again.
	fList->SetSelectionMessage(NULL);
	std::vector<BListItem*> old;
	for (int32 i = 0; i < fList->FullListCountItems(); i++)
		old.push_back(fList->FullListItemAt(i));
	fList->MakeEmpty();
	for (size_t i = 0; i < old.size(); i++)
		delete old[i];

	BList items;
	int32 selected = -1;
	for (size_t i = 0; i < fArticles.size(); i++) {
		Article& article = fArticles[i];
		if (!_IsShown(article))
			continue;
		BSummaryListItem* const item = new BSummaryListItem(article.title,
			article.source, when_text(article.when));
		item->SetEmphasized(article.unread);
		item->SetMatch(fSearch->Text());
		item->SetData(&article);
		if (fOpenFirst.name != NULL ? article.ref == fOpenFirst
				: article.node == fShown) {
			selected = items.CountItems();
		}
		items.AddItem(item);
	}
	fList->AddList(&items);
	fList->SetSelectionMessage(new BMessage(kMsgSelected));
	if (selected >= 0) {
		fList->Select(selected);
		fList->ScrollToSelection();
		fOpenFirst = entry_ref();
		_ShowSelection();
		return;
	}
	_ShowEmpty();
	Article elsewhere;
	if (fLoaded && fOpenFirst.name != NULL
		&& elsewhere.Load(fOpenFirst) == B_OK) {
		// not in the folder of the settings
		fReading->ShowArticle(elsewhere);
	}
	if (fLoaded)
		fOpenFirst = entry_ref();
}


void
PoggerWindow::_ShowEmpty()
{
	fShown = -1;
	if (!fLoaded)
		fReading->ShowEmpty("", false);
	else if (fList->CountItems() > 0)
		fReading->ShowEmpty(B_TRANSLATE("Choose an article to read"), false);
	else if (fSearch->Text()[0] != '\0')
		fReading->ShowEmpty(B_TRANSLATE("Nothing found"), false);
	else if (fFeeds.empty())
		fReading->ShowEmpty(B_TRANSLATE("There are no feeds yet"), true);
	else if (fSource == kUnreadId)
		fReading->ShowEmpty(B_TRANSLATE("You have read everything"), false);
	else
		fReading->ShowEmpty(B_TRANSLATE("There are no articles"), false);
}


void
PoggerWindow::_ShowSelection()
{
	const int32 index = fList->CurrentSelection();
	Article* const article = _ArticleAt(index);
	if (article == NULL) {
		_ShowEmpty();
		return;
	}
	if (article->node == fShown)
		return;
	fShown = article->node;
	fReading->ShowArticle(*article);
	if (article->unread)
		_SetUnread(*article, false, index);
}


void
PoggerWindow::_SetUnread(Article& article, bool unread, int32 index)
{
	if (set_unread(article.ref, unread) != B_OK)
		return;
	article.unread = unread;
	fKeep.insert(article.node);
	BSummaryListItem* const item = static_cast<BSummaryListItem*>(
		fList->ItemAt(index));
	if (item != NULL) {
		item->SetEmphasized(unread);
		fList->InvalidateItem(index);
	}
	_UpdateCounts();
}


void
PoggerWindow::_ToggleRead(int32 index)
{
	Article* const article = _ArticleAt(index);
	if (article != NULL)
		_SetUnread(*article, !article->unread, index);
}


void
PoggerWindow::_MarkAllRead()
{
	for (int32 i = 0; i < fList->CountItems(); i++) {
		Article* const article = _ArticleAt(i);
		if (article != NULL && article->unread
			&& set_unread(article->ref, false) == B_OK) {
			article->unread = false;
		}
	}
	fKeep.clear();
	_UpdateCounts();
	_ShowArticles();
}


void
PoggerWindow::_Trash(int32 index)
{
	const Article* const article = _ArticleAt(index);
	if (article == NULL)
		return;
	const status_t status = move_to_trash(article->ref);
	if (status != B_OK) {
		BString text(B_TRANSLATE("The article cannot go to the Trash."));
		text << "\n\n" << strerror(status);
		warn(text);
		return;
	}
	// The next one takes its place, also in the reading pane.
	const ino_t gone = article->node;
	const bool wasShown = gone == fShown;
	const Article* next = _ArticleAt(index + 1);
	if (next == NULL)
		next = _ArticleAt(index - 1);
	const ino_t nextNode = next != NULL ? next->node : -1;
	for (size_t i = 0; i < fArticles.size(); i++) {
		if (fArticles[i].node == gone) {
			fArticles.erase(fArticles.begin() + i);
			break;
		}
	}
	if (wasShown)
		fShown = nextNode;
	_UpdateCounts();
	_ShowArticles();
	const Article* const shown = _SelectedArticle();
	if (wasShown && shown != NULL) {
		fShown = -1;
		_ShowSelection();
	}
}


void
PoggerWindow::_OpenInBrowser()
{
	if (open_web_page(fReading->Address()) != B_OK)
		warn(B_TRANSLATE("This article has no web page that can be opened."));
}


// #pragma mark - updating


void
PoggerWindow::_Update()
{
	if (fCall.IsBusy() || fFeeds.empty())
		return;
	BMessage update(kMsgUpdate);
	const status_t status = fCall.Start(update);
	if (status != B_OK) {
		BString text(B_TRANSLATE("The feeds cannot be updated."));
		text << "\n\n" << strerror(status);
		warn(text);
		return;
	}
	fUpdateButton->SetEnabled(false);
	fStatus->SetText(B_TRANSLATE("Updating" B_UTF8_ELLIPSIS));
}


void
PoggerWindow::_UpdateDone(const BMessage& message)
{
	fCall.Finished();
	fUpdateButton->SetEnabled(!fFeeds.empty());
	const int32 added = message.GetInt32("added", 0);
	BString text;
	type_code type;
	int32 failed = 0;
	if (message.GetInfo("failed", &type, &failed) == B_OK && failed > 0) {
		if (failed == 1) {
			text = B_TRANSLATE("%name% could not be updated.");
			text.ReplaceFirst("%name%", message.GetString("failed", ""));
		} else {
			static BStringFormat format(B_TRANSLATE("{0, plural,"
				"other{# feeds could not be updated.}}"));
			format.Format(text, failed);
		}
		BString names;
		for (int32 i = 0; i < failed; i++) {
			if (i > 0)
				names << "\n";
			names << message.GetString("failed", i, "");
		}
		fStatus->SetToolTip(names);
	} else {
		fStatus->SetToolTip((const char*)NULL);
		if (added > 0) {
			static BStringFormat format(B_TRANSLATE("{0, plural,"
				"one{One new article}other{# new articles}}"));
			format.Format(text, added);
		} else
			text = B_TRANSLATE("Nothing new");
	}
	fStatus->SetText(text);
	_LoadArticles();
}


void
PoggerWindow::_Watch()
{
	stop_watching(this);
	BString feeds;
	node_ref node;
	if (BNode(fSettings.folder).GetNodeRef(&node) == B_OK)
		watch_node(&node, B_WATCH_DIRECTORY, this);
	if (subscriptions_folder(&feeds) == B_OK
		&& BNode(feeds).GetNodeRef(&node) == B_OK) {
		watch_node(&node, B_WATCH_DIRECTORY, this);
	}
}


void
PoggerWindow::_FolderChanged()
{
	if (fReloadRunner != NULL)
		return;
	const BMessage reload(kMsgReload);
	fReloadRunner = new BMessageRunner(BMessenger(this), &reload,
		kReloadDelay, 1);
}


// #pragma mark - menus and windows


void
PoggerWindow::_ShowMenu()
{
	const BMessage* const message = CurrentMessage();
	const bool underButton = message == NULL || message->what == kMsgMore;
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	menu->SetAsyncAutoDestruct(true);
	const bool isFeed = _SelectedFeed() != NULL;
	BMenuItem* item = new BMenuItem(B_TRANSLATE("Mark all as read"),
		new BMessage(kMsgMarkAll));
	menu->AddItem(item);
	item = new BMenuItem(B_TRANSLATE("Edit feed" B_UTF8_ELLIPSIS),
		new BMessage(kMsgEditFeed));
	item->SetEnabled(isFeed);
	menu->AddItem(item);
	item = new BMenuItem(B_TRANSLATE("Remove feed" B_UTF8_ELLIPSIS),
		new BMessage(kMsgRemoveFeed));
	item->SetEnabled(isFeed);
	menu->AddItem(item);
	if (underButton) {
		menu->AddSeparatorItem();
		menu->AddItem(new BMenuItem(B_TRANSLATE("Open the articles folder"),
			new BMessage(kMsgOpenFolder)));
		menu->AddItem(new BMenuItem(B_TRANSLATE("Settings" B_UTF8_ELLIPSIS),
			new BMessage(kMsgSettings), ','));
		menu->AddItem(new BMenuItem(
			B_TRANSLATE("About Pogger" B_UTF8_ELLIPSIS),
			new BMessage(kMsgAbout)));
	}
	menu->SetTargetForItems(this);
	BPoint where = fMoreButton->ConvertToScreen(
		fMoreButton->Bounds().LeftBottom());
	if (!underButton)
		where = message->GetPoint("where", where);
	menu->Go(where, true, true, true);
}


void
PoggerWindow::_ShowArticleMenu(BPoint where)
{
	const Article* const article = _SelectedArticle();
	if (article == NULL)
		return;
	BPopUpMenu* menu = new BPopUpMenu("article", false, false);
	menu->SetAsyncAutoDestruct(true);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Open in browser"),
		new BMessage(kMsgOpenPage)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Copy address"),
		new BMessage(kMsgCopyAddress)));
	const bool hasPage = !article->address.IsEmpty();
	menu->ItemAt(0)->SetEnabled(hasPage);
	menu->ItemAt(1)->SetEnabled(hasPage);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(article->unread
			? B_TRANSLATE("Mark as read") : B_TRANSLATE("Mark as unread"),
		new BMessage(kMsgToggleRead), 'U'));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Move to Trash"),
		new BMessage(kMsgTrash)));
	menu->SetTargetForItems(this);
	menu->Go(where, true, true, true);
}


// One of each kind: a second one takes the place of the first.
void
PoggerWindow::_ShowSide(BWindow* window)
{
	for (int32 i = 0; i < be_app->CountWindows(); i++) {
		BWindow* const other = be_app->WindowAt(i);
		if (other != NULL && other != window && other != this
			&& strcmp(other->Title(), window->Title()) == 0) {
			other->PostMessage(B_QUIT_REQUESTED);
		}
	}
	window->Show();
}
