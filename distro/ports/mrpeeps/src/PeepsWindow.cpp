/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Mr. Peeps: groups, people and one of them.
 */


#include "PeepsWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <Collator.h>
#include <File.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <Locale.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <ScrollView.h>
#include <SplitView.h>
#include <TextView.h>
#include <TranslationUtils.h>
#include <Url.h>

#include <ChromeView.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <SourceListView.h>
#include <TextField.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <string.h>

#include <algorithm>
#include <map>

#include "MrPeeps.h"
#include "PersonPane.h"
#include "PersonPicture.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PeepsWindow"


using namespace BAppearanceKit;


enum {
	kMsgGroup = 'pwgr',
	kMsgSelected = 'pwsl',
	kMsgStep = 'pwst',
		// "by": int32
	kMsgSearch = 'pwse',
	kMsgFocusSearch = 'pwfs',
	kMsgMore = 'pwmo',
	kMsgPersonMenu = 'pwpm',
	kMsgLoaded = 'pwld',
	kMsgReload = 'pwrl',
	kMsgSave = 'pwsv',
	kMsgTrash = 'pwtr',
	kMsgChoosePhoto = 'pwcp',
	kMsgPastePhoto = 'pwpp',
	kMsgRemovePhoto = 'pwrp',
	kMsgOpenOne = 'pwoo',
		// "address": string
	kMsgExport = 'pwex',
	kMsgExportAll = 'pwea',
	kMsgExportTo = 'pwet',
	kMsgOpenFolder = 'pwof'
};

static const char* const kEveryoneId = "all";
static const char* const kNoGroupId = "none";
static const char* const kGroupPrefix = "group:";

static const bigtime_t kReloadDelay = 300000;
	// files come one by one
static const bigtime_t kSaveDelay = 1000000;
	// after the last letter


static void
warn(const char* text, status_t status = B_OK)
{
	BString whole(text);
	if (status != B_OK)
		whole << "\n\n" << strerror(status);
	BAlert* alert = new BAlert("Mr. Peeps", whole, B_TRANSLATE("OK"), NULL,
		NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


// The people. The right mouse button shows a menu.
class PeopleList : public BListView {
public:
	PeopleList()
		:
		BListView("people", B_SINGLE_SELECTION_LIST,
			B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE)
	{
	}

	virtual void MouseDown(BPoint where)
	{
		const BMessage* const message = Window()->CurrentMessage();
		if (message == NULL || (message->GetInt32("buttons", 0)
				& B_SECONDARY_MOUSE_BUTTON) == 0) {
			BListView::MouseDown(where);
			return;
		}
		const int32 index = IndexOf(where);
		if (index < 0)
			return;
		Select(index);
		BMessage menu(kMsgPersonMenu);
		menu.AddPoint("where", ConvertToScreen(where));
		Window()->PostMessage(&menu);
	}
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
	BMessenger				window;
	BString					folder;
	std::vector<entry_ref>	elsewhere;
	int32					generation;
};


struct ByName {
	BCollator collator;

	bool operator()(const Person& one, const Person& other) const
	{
		const std::string first = one.Name();
		const std::string second = other.Name();
		const int order = collator.Compare(first.c_str(), second.c_str());
		return order != 0 ? order < 0 : one.node < other.node;
	}
};


static status_t
load_thread(void* data)
{
	LoadJob* const job = static_cast<LoadJob*>(data);
	std::vector<Person>* const people = new std::vector<Person>;
	load_people(job->folder, *people);
	for (size_t i = 0; i < job->elsewhere.size(); i++) {
		Person person;
		if (person.Load(job->elsewhere[i]) == B_OK)
			people->push_back(person);
	}
	ByName byName;
	BLocale::Default()->GetCollator(&byName.collator);
	std::sort(people->begin(), people->end(), byName);
	BMessage loaded(kMsgLoaded);
	loaded.AddPointer("people", people);
	loaded.AddInt32("generation", job->generation);
	if (job->window.SendMessage(&loaded) != B_OK)
		delete people;
	delete job;
	return B_OK;
}


// #pragma mark - PeepsWindow


PeepsWindow::PeepsWindow()
	:
	BWindow(BRect(0, 0, 10, 10), "Mr. Peeps", B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_QUIT_ON_WINDOW_CLOSE),
	fHasPerson(false),
	fEditing(false),
	fCannotSave(false),
	fGroup(kEveryoneId),
	fGeneration(0),
	fLoaded(false),
	fReloadRunner(NULL),
	fSaveRunner(NULL),
	fSavePanel(NULL),
	fPhotoPanel(NULL)
{
	_BuildToolBar();

	fGroups = new BSourceListView("groups");
	fGroups->SetSelectionMessage(new BMessage(kMsgGroup));
	BScrollView* groupScroll = new BScrollView("groups scroll", fGroups, 0,
		false, true, B_NO_BORDER);
	groupScroll->SetExplicitMinSize(BSize(px(120), px(120)));
	groupScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		B_SIZE_UNLIMITED));

	fList = new PeopleList;
	fList->SetSelectionMessage(new BMessage(kMsgSelected));
	fList->SetInvocationMessage(new BMessage(kMsgEdit));
	fList->AddFilter(new BMessageFilter(B_KEY_DOWN, list_key));
	BScrollView* listScroll = new BScrollView("people scroll", fList, 0,
		false, true, B_NO_BORDER);
	listScroll->SetExplicitMinSize(BSize(px(150), px(120)));
	listScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));

	fPane = new PersonPane;

	SplitLines* split = new SplitLines;
	split->AddChild(groupScroll, 140.0f);
	split->AddChild(listScroll, 200.0f);
	split->AddChild(fPane, 380.0f);
	split->SetCollapsible(false);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fToolBar)
		.Add(split, 1.0f);

	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNew));
	AddShortcut('E', B_COMMAND_KEY, new BMessage(kMsgEdit));
	AddShortcut('F', B_COMMAND_KEY, new BMessage(kMsgFocusSearch));
	BMessage step(kMsgStep);
	step.AddInt32("by", 1);
	AddShortcut(B_DOWN_ARROW, B_COMMAND_KEY, new BMessage(step));
	step.ReplaceInt32("by", -1);
	AddShortcut(B_UP_ARROW, B_COMMAND_KEY, new BMessage(step));

	_RestoreFrame();
	const status_t status = people_folder(&fFolder);
	if (status != B_OK)
		warn(B_TRANSLATE("The folder with people cannot be opened."), status);
	node_ref node;
	if (BNode(fFolder).GetNodeRef(&node) == B_OK) {
		// Another program can change the fields, too.
		watch_node(&node, B_WATCH_DIRECTORY | B_WATCH_ATTR | B_WATCH_CHILDREN,
			this);
	}
	_ShowGroups();
	_ShowPerson();
	_Load();
	fList->MakeFocus(true);
}


PeepsWindow::~PeepsWindow()
{
	delete fReloadRunner;
	delete fSaveRunner;
	delete fSavePanel;
	delete fPhotoPanel;
	stop_watching(this);
}


void
PeepsWindow::_BuildToolBar()
{
	fToolBar = new BChromeView("toolbar", B_HORIZONTAL, px(4),
		B_CHROME_EDGE_BOTTOM);
	fToolBar->GroupLayout()->SetInsets(px(8), px(5), px(8), px(5));
	fNewButton = new BToolButton("new", B_TRANSLATE("New person"),
		new BMessage(kMsgNew));
	fSearch = new BTextField("search");
	fSearch->SetPlaceholder(B_TRANSLATE("Search"));
	fSearch->SetModificationMessage(new BMessage(kMsgSearch));
	fSearch->SetCompact(true);
	fSearch->SetExplicitSize(BSize(px(170), B_SIZE_UNSET));
	fSearch->TextView()->AddFilter(new BMessageFilter(B_KEY_DOWN,
		search_key));
	fMoreButton = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	fMoreButton->SetToolTip(B_TRANSLATE("More"));
	BLayoutBuilder::Group<>(fToolBar->GroupLayout())
		.Add(fNewButton)
		.AddGlue()
		.Add(fSearch)
		.Add(fMoreButton);
	_UpdateIcons();
}


// The symbols have the colour of the text beside them.
void
PeepsWindow::_UpdateIcons()
{
	const rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	BBitmap* const plus = r5_glyph_bitmap(R5_GLYPH_PLUS, px(16), ink);
	fNewButton->SetIcon(plus, B_CREATE_DISABLED_ICON_BITMAPS);
	delete plus;
	BBitmap* const glass = r5_glyph_bitmap(R5_GLYPH_SEARCH, px(16), ink);
	fSearch->SetIcon(glass, B_CREATE_DISABLED_ICON_BITMAPS);
	delete glass;
}


static BString
frame_file()
{
	BPath folder;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &folder, true) != B_OK
		|| folder.Append("MrPeeps") != B_OK
		|| create_directory(folder.Path(), 0755) != B_OK) {
		return "";
	}
	BString path(folder.Path());
	path << "/Window";
	return path;
}


void
PeepsWindow::_RestoreFrame()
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
		ResizeTo(px(740), px(560));
		CenterOnScreen();
	}
}


void
PeepsWindow::_SaveFrame()
{
	BMessage saved;
	saved.AddRect("frame", Frame());
	BMallocIO flat;
	if (saved.Flatten(&flat) == B_OK)
		r5_replace_file(frame_file(), flat.Buffer(), flat.BufferLength());
}


void
PeepsWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		set_window_glass(this, true);
		set_chrome_glass(fToolBar, true);
		Unlock();
	}
}


bool
PeepsWindow::QuitRequested()
{
	if (fEditing)
		_SaveForm(true);
	_SaveFrame();
	return true;
}


void
PeepsWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	BWindow::DispatchMessage(message, handler);
	if (message->what == B_COLORS_UPDATED && handler == this) {
		_UpdateIcons();
		if (!fEditing)
			_ShowPerson();
	} else if (message->what == B_KEY_DOWN && fEditing
		&& message->GetString("bytes", "")[0] == B_TAB) {
		fPane->ShowFocus();
	}
}


void
PeepsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgGroup:
		{
			const char* const id = fGroups->SelectedId();
			if (id == NULL || fGroup == id)
				break;
			fGroup = id;
			_ShowPeople();
			break;
		}
		case kMsgSelected:
			_SelectionChanged();
			break;
		case kMsgStep:
			_Step(message->GetInt32("by", 1));
			break;
		case kMsgSearch:
			_ShowPeople();
			break;
		case kMsgFocusSearch:
			fSearch->MakeFocus(true);
			break;
		case kMsgLoaded:
			_Loaded(*message);
			break;
		case B_NODE_MONITOR:
			_FolderChanged();
			break;
		case kMsgReload:
			delete fReloadRunner;
			fReloadRunner = NULL;
			_Load();
			break;
		case kMsgNew:
			_New();
			break;
		case kMsgEdit:
			_Edit();
			break;
		case kMsgFormChanged:
		{
			if (!fEditing)
				break;
			const BMessage save(kMsgSave);
			delete fSaveRunner;
			fSaveRunner = new BMessageRunner(BMessenger(this), &save,
				kSaveDelay, 1);
			break;
		}
		case kMsgSave:
			delete fSaveRunner;
			fSaveRunner = NULL;
			if (fEditing && !fCannotSave)
				_SaveForm(false);
			break;
		case kMsgEditDone:
			_FinishEdit();
			break;
		case kMsgTrash:
			_Trash();
			break;
		case kMsgMail:
			_OpenAddress(true);
			break;
		case kMsgWeb:
			_OpenAddress(false);
			break;
		case kMsgOpenOne:
			_OpenOne(message->GetString("address", ""));
			break;
		case kMsgPhotoFile:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) == B_OK)
				_LoadPhoto(ref);
			break;
		}
		case kMsgChoosePhoto:
		{
			if (fPhotoPanel == NULL) {
				BMessage chosen(kMsgPhotoFile);
				BMessenger target(this);
				fPhotoPanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
					B_FILE_NODE, false, &chosen);
			}
			fPhotoPanel->Show();
			break;
		}
		case kMsgPastePhoto:
			_PastePhoto();
			break;
		case kMsgRemovePhoto:
			_SetPhoto(NULL);
			break;
		case kMsgExport:
			_ShowSavePanel(false);
			break;
		case kMsgExportAll:
			_ShowSavePanel(true);
			break;
		case kMsgExportTo:
			_Export(*message);
			break;
		case kMsgOpenFolder:
		{
			entry_ref ref;
			if (get_ref_for_path(fFolder, &ref) == B_OK)
				be_roster->Launch(&ref);
			break;
		}
		case kMsgMore:
			_ShowMenu(false, fMoreButton->ConvertToScreen(
				fMoreButton->Bounds().LeftBottom()));
			break;
		case kMsgPersonMenu:
			_ShowMenu(true, message->GetPoint("where", B_ORIGIN));
			break;
		case kMsgAbout:
			be_app->PostMessage(kMsgAbout);
			break;
		case B_REFS_RECEIVED:
		{
			// a person that somebody opened in Tracker
			entry_ref ref;
			Person person;
			if (message->FindRef("refs", &ref) != B_OK
				|| person.Load(ref) != B_OK) {
				break;
			}
			if (fEditing)
				_FinishEdit();
			node_ref folder;
			if (BNode(fFolder).GetNodeRef(&folder) != B_OK
				|| ref.directory != folder.node
				|| ref.device != folder.device) {
				fElsewhere.push_back(ref);
			}
			fOpenFirst = ref;
			fGroup = kEveryoneId;
			fGroups->SelectId(fGroup);
			fSearch->SetText("");
			_Load();
			break;
		}
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


// #pragma mark - the lists


void
PeepsWindow::_Load()
{
	LoadJob* const job = new LoadJob;
	job->window = BMessenger(this);
	job->folder = fFolder;
	job->elsewhere = fElsewhere;
	job->generation = ++fGeneration;
	const thread_id thread = spawn_thread(load_thread, "read people",
		B_NORMAL_PRIORITY, job);
	if (thread < 0 || resume_thread(thread) != B_OK)
		delete job;
}


void
PeepsWindow::_Loaded(const BMessage& message)
{
	void* pointer = NULL;
	if (message.FindPointer("people", &pointer) != B_OK)
		return;
	std::vector<Person>* const people
		= static_cast<std::vector<Person>*>(pointer);
	if (message.GetInt32("generation", 0) == fGeneration) {
		fPeople.swap(*people);
		fLoaded = true;
		_ShowGroups();
		_ShowPeople();
	}
	delete people;
}


void
PeepsWindow::_FolderChanged()
{
	if (fReloadRunner != NULL)
		return;
	const BMessage reload(kMsgReload);
	fReloadRunner = new BMessageRunner(BMessenger(this), &reload,
		kReloadDelay, 1);
}


void
PeepsWindow::_ShowGroups()
{
	std::map<std::string, int32> counts;
	int32 without = 0;
	for (size_t i = 0; i < fPeople.size(); i++) {
		const std::vector<std::string> groups = split_groups(
			fPeople[i].values[field_index("META:group")]);
		for (size_t j = 0; j < groups.size(); j++)
			counts[groups[j]]++;
		if (groups.empty())
			without++;
	}

	std::vector<BListItem*> old;
	for (int32 i = 0; i < fGroups->FullListCountItems(); i++)
		old.push_back(fGroups->FullListItemAt(i));
	fGroups->MakeEmpty();
	for (size_t i = 0; i < old.size(); i++)
		delete old[i];

	BSourceListItem* item = new BSourceListItem(B_TRANSLATE("Everyone"),
		kEveryoneId);
	item->SetCount(fPeople.empty() ? -1 : (int32)fPeople.size());
	fGroups->AddItem(item);
	if (!counts.empty()) {
		fGroups->AddItem(new BSourceListItem(B_TRANSLATE("Groups"), "groups",
			NULL, B_SOURCE_LIST_HEADING));
		std::map<std::string, int32>::const_iterator group;
		for (group = counts.begin(); group != counts.end(); group++) {
			BString id(kGroupPrefix);
			id << group->first.c_str();
			item = new BSourceListItem(group->first.c_str(), id);
			item->SetCount(group->second);
			fGroups->AddItem(item);
		}
		if (without > 0) {
			item = new BSourceListItem(B_TRANSLATE("No group"), kNoGroupId);
			item->SetCount(without);
			fGroups->AddItem(item);
		}
	}
	if (!fGroups->SelectId(fGroup) && fLoaded) {
		fGroup = kEveryoneId;
		fGroups->SelectId(fGroup);
	}
}


bool
PeepsWindow::_IsShown(const Person& person) const
{
	if (fGroup != kEveryoneId) {
		const std::vector<std::string> groups = split_groups(
			person.values[field_index("META:group")]);
		if (fGroup == kNoGroupId) {
			if (!groups.empty())
				return false;
		} else {
			BString wanted(fGroup);
			wanted.Remove(0, strlen(kGroupPrefix));
			if (std::find(groups.begin(), groups.end(), wanted.String())
					== groups.end()) {
				return false;
			}
		}
	}
	return matches(person.values, fSearch->Text());
}


void
PeepsWindow::_ShowPeople()
{
	// The list says nothing while it is made again.
	fList->SetSelectionMessage(NULL);
	BList old;
	for (int32 i = 0; i < fList->CountItems(); i++)
		old.AddItem(fList->ItemAt(i));
	fList->MakeEmpty();
	for (int32 i = 0; i < old.CountItems(); i++)
		delete static_cast<BListItem*>(old.ItemAt(i));

	BList items;
	int32 selected = -1;
	for (size_t i = 0; i < fPeople.size(); i++) {
		if (!_IsShown(fPeople[i]))
			continue;
		if (fOpenFirst.name != NULL ? fPeople[i].ref == fOpenFirst
				: fHasPerson && !fPerson.IsNew()
					&& fPeople[i].node == fPerson.node
					&& fPeople[i].ref.device == fPerson.ref.device) {
			selected = items.CountItems();
		}
		std::string name = fPeople[i].Name();
		if (name.empty())
			name = B_TRANSLATE("No name");
		items.AddItem(new PersonItem(name.c_str(), (int32)i));
	}
	fList->AddList(&items);
	if (selected >= 0) {
		fList->Select(selected);
		fList->ScrollToSelection();
	}
	fList->SetSelectionMessage(new BMessage(kMsgSelected));
	if (fLoaded)
		fOpenFirst = entry_ref();
	if (!fEditing)
		_SelectionChanged();
}


// Alt and an arrow: the next person, wherever the focus is.
void
PeepsWindow::_Step(int32 by)
{
	const int32 count = fList->CountItems();
	if (count == 0)
		return;
	const int32 now = fList->CurrentSelection();
	const int32 next = now < 0 ? 0
		: std::max((int32)0, std::min(count - 1, now + by));
	if (next == now)
		return;
	fList->Select(next);
	fList->ScrollToSelection();
}


// #pragma mark - one person


void
PeepsWindow::_SelectionChanged()
{
	const PersonItem* const item = static_cast<PersonItem*>(
		fList->ItemAt(fList->CurrentSelection()));
	if (fEditing) {
		// Somebody chose another one: this one is done.
		const bool other = item != NULL
			&& (fPerson.IsNew()
				|| fPeople[item->Person()].node != fPerson.node);
		if (!other)
			return;
		const Person next = fPeople[item->Person()];
		if (!_SaveForm(true))
			return;
		fEditing = false;
		fPerson = next;
		fHasPerson = true;
		_ShowPerson();
		return;
	}
	if (item == NULL) {
		if (fHasPerson || fPeople.empty() || fList->CountItems() == 0) {
			fHasPerson = false;
			fPerson = Person();
		}
		_ShowPerson();
		return;
	}
	const Person& chosen = fPeople[item->Person()];
	const bool same = fHasPerson && chosen.node == fPerson.node
		&& chosen.modified == fPerson.modified
		&& chosen.values == fPerson.values;
	fPerson = chosen;
	fHasPerson = true;
	if (!same)
		_ShowPerson();
}


void
PeepsWindow::_ShowPerson()
{
	if (fHasPerson) {
		BBitmap* const picture = fPerson.IsNew()
			? NULL : read_picture(fPerson.ref);
		if (fEditing)
			fPane->ShowForm(fPerson.values, picture);
		else
			fPane->ShowCard(fPerson.values, picture);
	} else if (!fLoaded)
		fPane->ShowEmpty("", false);
	else if (fList->CountItems() > 0)
		fPane->ShowEmpty(B_TRANSLATE("Choose a person"), false);
	else if (fSearch->Text()[0] != '\0')
		fPane->ShowEmpty(B_TRANSLATE("Nobody found"), false);
	else
		fPane->ShowEmpty(B_TRANSLATE("There is nobody here yet"), true);
}


void
PeepsWindow::_New()
{
	if (fEditing && !_SaveForm(true))
		return;
	fPerson = Person();
	fHasPerson = true;
	fEditing = true;
	fCannotSave = false;
	fList->DeselectAll();
	_ShowPerson();
	if (fGroup.StartsWith(kGroupPrefix)) {
		// Somebody new in this group.
		BString group(fGroup);
		group.Remove(0, strlen(kGroupPrefix));
		PersonValues values(kPersonFieldCount);
		values[field_index("META:group")] = group.String();
		fPane->ShowForm(values, NULL);
	}
}


void
PeepsWindow::_Edit()
{
	if (!fHasPerson || fEditing)
		return;
	fEditing = true;
	fCannotSave = false;
	_ShowPerson();
}


/*!	Saves what is in the form. False when that failed: then the form stays,
	so that nothing is lost.
*/
bool
PeepsWindow::_SaveForm(bool finished)
{
	delete fSaveRunner;
	fSaveRunner = NULL;
	PersonValues values = fPane->FormValues();
	if (fPerson.IsNew()) {
		// Only the group that was filled in for them is nobody yet.
		PersonValues typed = values;
		typed[field_index("META:group")] = "";
		if (typed == PersonValues(kPersonFieldCount))
			return true;
	}
	if (finished) {
		// Every other program looks at this one.
		std::string& name = values[field_index("META:name")];
		if (name.empty())
			name = shown_name(values);
	}
	if (!fPerson.IsNew() && values == fPerson.values)
		return true;
	const status_t status = fPerson.Save(values, fFolder);
	// What a thread reads now can be from before this.
	fGeneration++;
	_FolderChanged();
	fCannotSave = status != B_OK;
	if (status != B_OK) {
		warn(B_TRANSLATE("This person cannot be saved."), status);
		return false;
	}
	return true;
}


void
PeepsWindow::_FinishEdit()
{
	if (!fEditing || !_SaveForm(true))
		return;
	fEditing = false;
	if (fPerson.IsNew()) {
		// nothing was filled in
		fHasPerson = false;
		_SelectionChanged();
	} else
		_ShowPerson();
	fList->MakeFocus(true);
}


void
PeepsWindow::_Trash()
{
	if (!fHasPerson)
		return;
	if (!fPerson.IsNew()) {
		if (fEditing && !_SaveForm(true))
			return;
		const status_t status = move_to_trash(fPerson.ref);
		if (status != B_OK) {
			warn(B_TRANSLATE("This person cannot go to the Trash."), status);
			return;
		}
	}
	fEditing = false;
	fHasPerson = false;
	delete fSaveRunner;
	fSaveRunner = NULL;
	// The next one takes the place.
	const int32 index = fList->CurrentSelection();
	const PersonItem* next = static_cast<PersonItem*>(
		fList->ItemAt(index + 1));
	if (next == NULL && index > 0)
		next = static_cast<PersonItem*>(fList->ItemAt(index - 1));
	const ino_t gone = fPerson.node;
	fPerson = Person();
	if (index >= 0 && next != NULL) {
		fPerson = fPeople[next->Person()];
		fHasPerson = true;
	}
	for (size_t i = 0; gone != -1 && i < fPeople.size(); i++) {
		if (fPeople[i].node == gone) {
			fPeople.erase(fPeople.begin() + i);
			break;
		}
	}
	fGeneration++;
	_FolderChanged();
	_ShowGroups();
	_ShowPeople();
	_ShowPerson();
}


void
PeepsWindow::_SetPhoto(BBitmap* picture)
{
	if (!fHasPerson)
		return;
	if (fPerson.IsNew()) {
		// The picture is in the file, so there has to be one.
		if (!_SaveForm(false))
			return;
		if (fPerson.IsNew()) {
			warn(B_TRANSLATE("Fill in a name first."));
			return;
		}
	}
	const status_t status = write_picture(fPerson.ref, picture);
	if (status != B_OK)
		warn(B_TRANSLATE("The picture cannot be saved."), status);
	if (fEditing) {
		const PersonValues values = fPane->FormValues();
		fPane->ShowForm(values, read_picture(fPerson.ref));
	} else
		_ShowPerson();
	_FolderChanged();
}


void
PeepsWindow::_LoadPhoto(const entry_ref& ref)
{
	BBitmap* const picture = BTranslationUtils::GetBitmap(&ref);
	if (picture == NULL) {
		warn(B_TRANSLATE("This file is not a picture that R5 can read."));
		return;
	}
	_SetPhoto(picture);
	delete picture;
}


void
PeepsWindow::_PastePhoto()
{
	BBitmap* picture = NULL;
	if (be_clipboard->Lock()) {
		BMessage archive;
		if (be_clipboard->Data()->FindMessage("image/bitmap", &archive)
				== B_OK) {
			picture = new BBitmap(&archive);
		}
		be_clipboard->Unlock();
	}
	if (picture != NULL && picture->InitCheck() == B_OK)
		_SetPhoto(picture);
	else
		warn(B_TRANSLATE("There is no picture to paste."));
	delete picture;
}


// #pragma mark - mail and web


void
PeepsWindow::_OpenOne(const char* address)
{
	if (BUrl(address, true).OpenWithPreferredApplication(true) != B_OK)
		warn(B_TRANSLATE("No program can open this address."));
}


void
PeepsWindow::_OpenAddress(bool mail)
{
	std::vector<std::string> shown;
	std::vector<std::string> addresses;
	for (int i = 0; i < kPersonFieldCount; i++) {
		if (kPersonFields[i].kind != (mail ? kMail : kWeb))
			continue;
		const std::string& value = fPerson.values[i];
		const std::string address = !mail ? web_page(value)
			: is_mail_address(value) ? "mailto:" + value : "";
		if (address.empty())
			continue;
		shown.push_back(value);
		addresses.push_back(address);
	}
	if (addresses.empty())
		return;
	if (addresses.size() == 1) {
		_OpenOne(addresses[0].c_str());
		return;
	}
	BPopUpMenu* menu = new BPopUpMenu("addresses", false, false);
	menu->SetAsyncAutoDestruct(true);
	for (size_t i = 0; i < addresses.size(); i++) {
		BMessage* const open = new BMessage(kMsgOpenOne);
		open->AddString("address", addresses[i].c_str());
		menu->AddItem(new BMenuItem(shown[i].c_str(), open));
	}
	menu->SetTargetForItems(this);
	BPoint where;
	uint32 buttons;
	fPane->GetMouse(&where, &buttons, false);
	menu->Go(fPane->ConvertToScreen(where), true, true, true);
}


// #pragma mark - vCard


void
PeepsWindow::_ShowSavePanel(bool everyone)
{
	if (fEditing)
		_FinishEdit();
	if (!everyone && !fHasPerson)
		return;
	if (fSavePanel == NULL) {
		BMessenger target(this);
		fSavePanel = new BFilePanel(B_SAVE_PANEL, &target);
	}
	BMessage save(kMsgExportTo);
	BString name(B_TRANSLATE("People"));
	if (!everyone) {
		name = file_name_for(fPerson.Name()).c_str();
		save.AddRef("person", &fPerson.ref);
	}
	name << ".vcf";
	fSavePanel->SetMessage(&save);
	fSavePanel->SetSaveText(name);
	fSavePanel->Show();
}


void
PeepsWindow::_Export(const BMessage& message)
{
	entry_ref folder;
	const char* name;
	if (message.FindRef("directory", &folder) != B_OK
		|| message.FindString("name", &name) != B_OK) {
		return;
	}
	std::string text;
	entry_ref ref;
	if (message.FindRef("person", &ref) == B_OK) {
		Person person;
		const status_t status = person.Load(ref);
		if (status != B_OK) {
			warn(B_TRANSLATE("This person cannot be read."), status);
			return;
		}
		text = vcard_text(person.values);
	} else {
		// everyone who is in the list now
		for (int32 i = 0; i < fList->CountItems(); i++) {
			text += vcard_text(fPeople[static_cast<PersonItem*>(
				fList->ItemAt(i))->Person()].values);
		}
	}
	BPath path(&folder);
	status_t status = path.Append(name);
	if (status == B_OK) {
		status = r5_replace_file_typed(path.Path(), text.data(), text.size(),
			"text/x-vCard");
	}
	if (status != B_OK)
		warn(B_TRANSLATE("The file cannot be saved."), status);
}


// #pragma mark - the menu


void
PeepsWindow::_ShowMenu(bool ofPerson, BPoint where)
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	menu->SetAsyncAutoDestruct(true);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Edit"), new BMessage(kMsgEdit),
		'E'));
	menu->AddItem(new BMenuItem(
		B_TRANSLATE("Choose picture" B_UTF8_ELLIPSIS),
		new BMessage(kMsgChoosePhoto)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Paste picture"),
		new BMessage(kMsgPastePhoto)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Remove picture"),
		new BMessage(kMsgRemovePhoto)));
	menu->AddItem(new BMenuItem(
		B_TRANSLATE("Save as vCard" B_UTF8_ELLIPSIS),
		new BMessage(kMsgExport)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Move to Trash"),
		new BMessage(kMsgTrash)));
	for (int32 i = 0; i < menu->CountItems(); i++)
		menu->ItemAt(i)->SetEnabled(fHasPerson);
	menu->ItemAt(0)->SetEnabled(fHasPerson && !fEditing);
	if (!ofPerson) {
		menu->AddSeparatorItem();
		BMenuItem* const all = new BMenuItem(
			B_TRANSLATE("Save this list as vCard" B_UTF8_ELLIPSIS),
			new BMessage(kMsgExportAll));
		all->SetEnabled(fList->CountItems() > 0);
		menu->AddItem(all);
		menu->AddItem(new BMenuItem(B_TRANSLATE("Open the people folder"),
			new BMessage(kMsgOpenFolder)));
		menu->AddItem(new BMenuItem(
			B_TRANSLATE("About Mr. Peeps" B_UTF8_ELLIPSIS),
			new BMessage(kMsgAbout)));
	}
	menu->SetTargetForItems(this);
	menu->Go(where, true, true, true);
}
