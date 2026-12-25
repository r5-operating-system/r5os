/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of one note.
 */


#include "NoteWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <DateFormat.h>
#include <DateTimeFormat.h>
#include <Dragger.h>
#include <Entry.h>
#include <File.h>
#include <FilePanel.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <TimeFormat.h>

#include <OverlayScrollView.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

#include <algorithm>

#include "DeskbarItem.h"
#include "NoteIndex.h"
#include "NoteRules.h"
#include "NoteText.h"
#include "NoteView.h"
#include "PaperViews.h"
#include "SideWindows.h"
#include "TakeNotes.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "NoteWindow"


using namespace BAppearanceKit;


enum {
	kMsgSave = 'tnsv',
	kMsgSaveAs = 'tnas',
	kMsgSaveTo = 'tnto',
		// from the panel: "directory", "name"
	kMsgTrash = 'tntr',
	kMsgPaperDot = 'tnpd',
		// "color": rgb_color
	kMsgOwnPaper = 'tnow',
	kMsgDefaultPaper = 'tndp',
	kMsgFace = 'tnfc',
		// "face": int32
	kMsgFamily = 'tnff',
		// "family": string
	kMsgSize = 'tnfs',
		// "size": float
	kMsgInk = 'tnfi',
		// "color": rgb_color
	kMsgBullets = 'tnbl',
	kMsgMore = 'tnmr',
	kMsgAlarm = 'tnal',
	kMsgTags = 'tntg',
	kMsgLink = 'tnln',
	kMsgOpenLink = 'tnol',
	kMsgDate = 'tndt',
	kMsgProgram = 'tnpr',
		// "signature": string
	kMsgLastNote = 'tnls',
	kMsgSaveError = 'tnse'
};


static const bigtime_t kSaveAfter = 1000000;
static const bigtime_t kSaveAgainAfter = 30000000;
	// when it failed

static const int kMostNames = 1000;


struct NamedColor {
	const char*	name;
	rgb_color	color;
};

static const NamedColor kInks[] = {
	{ B_TRANSLATE_MARK("Red"), { 198, 40, 40, 255 } },
	{ B_TRANSLATE_MARK("Green"), { 46, 125, 50, 255 } },
	{ B_TRANSLATE_MARK("Blue"), { 21, 82, 196, 255 } },
	{ B_TRANSLATE_MARK("Yellow"), { 254, 254, 92, 255 } }
};

static const char* const kPaperNames[] = {
	B_TRANSLATE_MARK("Yellow"),
	B_TRANSLATE_MARK("Orange"),
	B_TRANSLATE_MARK("Pink"),
	B_TRANSLATE_MARK("Green"),
	B_TRANSLATE_MARK("Blue"),
	B_TRANSLATE_MARK("White")
};


static BMessage*
color_message(uint32 what, rgb_color color)
{
	BMessage* message = new BMessage(what);
	message->AddColor("color", color);
	return message;
}


static bool
is_same_day(const struct tm& a, const struct tm& b)
{
	return a.tm_year == b.tm_year && a.tm_yday == b.tm_yday;
}


// "Today 17:30", "Tomorrow 08:00" or the date and the time.
static BString
alarm_text(time_t alarm)
{
	BString clock;
	BTimeFormat().Format(clock, alarm, B_SHORT_TIME_FORMAT);
	time_t now = time(NULL);
	struct tm day;
	struct tm today;
	localtime_r(&alarm, &day);
	localtime_r(&now, &today);
	struct tm next(today);
	next.tm_mday++;
	next.tm_hour = 12;
	next.tm_isdst = -1;
	mktime(&next);
	BString text;
	if (is_same_day(day, today))
		text = B_TRANSLATE("Today %time%");
	else if (is_same_day(day, next))
		text = B_TRANSLATE("Tomorrow %time%");
	else {
		BDateFormat().Format(text, alarm, B_MEDIUM_DATE_FORMAT);
		text << " %time%";
	}
	text.ReplaceFirst("%time%", clock);
	return text;
}


// #pragma mark - NoteBar


// The bar at the bottom. It is what the dragger in its corner drags.
class NoteBar : public BGroupView {
public:
	NoteBar()
		:
		BGroupView("bar", B_HORIZONTAL, 0)
	{
	}

	virtual status_t Archive(BMessage* archive, bool deep) const
	{
		return dynamic_cast<NoteWindow*>(Window())->MakeReplicant(archive);
	}
};


// #pragma mark - NoteWindow


NoteWindow::NoteWindow(const char* path, BPoint offset, status_t* _status)
	:
	BWindow(BRect(0, 0, 309, 309), "", B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS),
	fText(NULL),
	fLabels(NULL),
	fBar(NULL),
	fDragger(NULL),
	fBold(NULL),
	fHasFile(false),
	fFollows(path == NULL),
	fRang(0),
	fChanged(false),
	fSaveError(B_OK),
	fSaveRunner(NULL),
	fSavePanel(NULL),
	fCloseWhenSaved(false),
	fDiscard(false)
{
	_Build();
	ResizeTo(px(310) - 1, px(310) - 1);
	NoteData data;
	data.color = NoteIndex::Default().PaperColor();
	status_t status = B_OK;
	if (path != NULL) {
		fPath = path;
		status = read_note(path, &data, &fMarks);
		if (status == B_OK) {
			fHasFile = true;
			fKnownMarks = fMarks;
			fText->SetNote(data);
			_Watch();
		}
	}
	_SetPaper(data.color);
	if (fMarks.frame.IsValid()) {
		ResizeTo(fMarks.frame.Width(), fMarks.frame.Height());
		if (fMarks.frame.LeftTop() != B_ORIGIN)
			MoveTo(fMarks.frame.LeftTop());
		else
			MoveTo(offset);
	} else
		MoveTo(offset);
	MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
	if (status == B_OK && fHasFile && fMarks.alarm != 0) {
		// The file can come from another computer or from a backup.
		NoteIndex::Default().SetAlarm(fPath, BPath(fPath).Leaf(),
			fMarks.alarm);
	}

	_AddShortcuts();
	_UpdateTitle();
	_UpdateLabels();
	_UpdateBar();
	fText->StartWatching(this, B_RICH_TEXT_CHANGED);
	fText->MakeFocus(true);
	if (_status != NULL)
		*_status = status;
}


NoteWindow::~NoteWindow()
{
	stop_watching(this);
	delete fSaveRunner;
	delete fSavePanel;
}


void
NoteWindow::_Build()
{
	fText = new NoteText("note");
	BOverlayScrollView* scroll = new BOverlayScrollView("scroll", fText, 0,
		false, true, B_NO_BORDER);
	fLabels = new LabelsView();

	fBar = new NoteBar();
	fBar->SetFlags(fBar->Flags() | B_WILL_DRAW);
	PaperButton* add = new PaperButton("new", kGlyphPlus,
		new BMessage(kMsgNewNote));
	add->SetToolTip(B_TRANSLATE("New note"));
	fButtons.push_back(add);
	for (int32 i = 0; i < kPaperColorCount; i++) {
		PaperButton* dot = new PaperButton("paper", kPaperColors[i],
			color_message(kMsgPaperDot, kPaperColors[i]));
		dot->SetToolTip(B_TRANSLATE_NOCOLLECT(kPaperNames[i]));
		fDots.push_back(dot);
		fButtons.push_back(dot);
	}
	BMessage* bold = new BMessage(kMsgFace);
	bold->AddInt32("face", B_BOLD_FACE);
	fBold = new PaperButton("bold", kGlyphBold, bold);
	fBold->SetToolTip(B_TRANSLATE("Bold"));
	fButtons.push_back(fBold);
	PaperButton* bell = new PaperButton("alarm", kGlyphBell,
		new BMessage(kMsgAlarm));
	bell->SetToolTip(B_TRANSLATE("Alarm"));
	fButtons.push_back(bell);
	PaperButton* more = new PaperButton("more", kGlyphMore,
		new BMessage(kMsgMore));
	more->SetToolTip(B_TRANSLATE("More"));
	fButtons.push_back(more);

	BLayoutBuilder::Group<> bar(fBar);
	bar.SetInsets(px(6), px(4), px(10), px(4));
	bar.Add(add);
	for (size_t i = 0; i < fDots.size(); i++)
		bar.Add(fDots[i]);
	bar.AddGlue();
	bar.Add(fBold).Add(bell).Add(more);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(scroll, 1)
		.Add(fLabels, 0)
		.Add(fBar, 0);

	// The last thing in the bar. It is only there while the Deskbar shows
	// the replicants.
	fDragger = new BDragger(BRect(0, 0, 7, 7), fBar, B_FOLLOW_NONE);
	fDragger->SetExplicitSize(BSize(7, 7));
	fDragger->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT,
		B_ALIGN_BOTTOM));
	fBar->AddChild(fDragger);
}


void
NoteWindow::_AddShortcuts()
{
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNewNote));
	AddShortcut('O', B_COMMAND_KEY, new BMessage(kMsgOpenPanel));
	AddShortcut('S', B_COMMAND_KEY, new BMessage(kMsgSave));
	AddShortcut('S', B_COMMAND_KEY | B_SHIFT_KEY, new BMessage(kMsgSaveAs));
	AddShortcut('T', B_COMMAND_KEY, new BMessage(kMsgTrash));
	AddShortcut('L', B_COMMAND_KEY, new BMessage(kMsgAlarm));
	AddShortcut('K', B_COMMAND_KEY, new BMessage(kMsgLink));
	AddShortcut('M', B_COMMAND_KEY, new BMessage(kMsgMore));
	const struct {
		uint32	key;
		int32	face;
	} kFaces[] = { { 'B', B_BOLD_FACE }, { 'I', B_ITALIC_FACE },
		{ 'U', B_UNDERSCORE_FACE } };
	for (size_t i = 0; i < sizeof(kFaces) / sizeof(kFaces[0]); i++) {
		BMessage* message = new BMessage(kMsgFace);
		message->AddInt32("face", kFaces[i].face);
		AddShortcut(kFaces[i].key, B_COMMAND_KEY, message);
	}
}


void
NoteWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgNewNote:
		case kMsgOpenPanel:
		case kMsgOpenPath:
		case kMsgShowInDeskbar:
		case kMsgAbout:
			be_app->PostMessage(message);
			break;

		case B_OBSERVER_NOTICE_CHANGE:
			if (message->GetInt32(B_OBSERVE_WHAT_CHANGE, 0)
					== (int32)B_RICH_TEXT_CHANGED) {
				if (message->GetBool("modified", true))
					_Changed();
				_UpdateBar();
			}
			break;

		case kMsgSave:
			delete fSaveRunner;
			fSaveRunner = NULL;
			_Save();
			break;
		case kMsgSaveAs:
			_ShowSavePanel();
			break;
		case kMsgSaveTo:
			_SaveAs(message);
			break;
		case B_CANCEL:
			fCloseWhenSaved = false;
			break;
		case kMsgSaveError:
			_Warn(B_TRANSLATE("This note is not saved."), fSaveError);
			break;
		case kMsgTrash:
			_MoveToTrash();
			break;
		case B_NODE_MONITOR:
			if (message->GetInt32("opcode", 0) == B_ATTR_CHANGED)
				_TakeOverMarks();
			else
				_FileMoved(*message);
			break;

		case kMsgPaperDot:
		case kMsgSetPaper:
			_SetPaper(message->GetColor("color", fText->Paper()));
			_Changed();
			break;
		case kMsgOwnPaper:
		case kMsgAlarm:
		case kMsgTags:
		case kMsgLink:
			_OpenSide(message->what);
			break;
		case kMsgDefaultPaper:
			NoteIndex::Default().SetPaperColor(fText->Paper());
			break;

		case kMsgFace:
		{
			const uint16 face = (uint16)message->GetInt32("face", 0);
			rich_text_format format;
			fText->GetFormat(&format);
			fText->SetTextFace(face, (format.face & face) == 0);
			_UpdateBar();
			fText->MakeFocus(true);
			break;
		}
		case kMsgFamily:
			fText->SetTextFamily(message->GetString("family", ""));
			break;
		case kMsgSize:
			fText->SetTextSize(message->GetFloat("size", 12));
			break;
		case kMsgInk:
			fText->SetTextColor(message->GetColor("color",
				ink_for(fText->Paper())));
			break;
		case kMsgBullets:
		{
			int32 start;
			int32 end;
			fText->GetSelection(&start, &end);
			fText->SetList(fText->ListAt(start) == B_RICH_TEXT_BULLETS
				? B_RICH_TEXT_NO_LIST : B_RICH_TEXT_BULLETS);
			break;
		}

		case B_UNDO:
		case B_CUT:
		case B_COPY:
		case B_PASTE:
		case B_SELECT_ALL:
			// from the menu; the keys go to the text by themselves
			PostMessage(message->what, fText);
			break;

		case kMsgMore:
		{
			BRect frame = fButtons.back()->Bounds();
			_ShowMenu(fButtons.back()->ConvertToScreen(frame.LeftBottom()));
			break;
		}
		case kMsgMenuAt:
			_ShowMenu(message->GetPoint("where", Frame().LeftTop()));
			break;

		case kMsgSetAlarm:
			_SetAlarm(message->GetInt64("alarm", 0));
			break;
		case kMsgRang:
			_TakeOverMarks();
			fRang = message->GetInt64("alarm", 0);
			if (fMarks.alarm <= fRang) {
				fMarks.alarm = 0;
				// The window was just made, and put the alarm back.
				NoteIndex::Default().SetAlarm(fPath, BPath(fPath).Leaf(), 0);
				_WriteMarks();
			}
			_UpdateLabels();
			break;
		case kMsgSetTags:
		{
			_TakeOverMarks();
			int32 tag;
			int32 changed = 0;
			while (message->FindInt32("index", changed, &tag) == B_OK) {
				if (tag >= 0 && tag < kTagCount)
					fMarks.tags[tag] = message->GetString("tag", changed, "");
				changed++;
			}
			if (changed > 0) {
				_UpdateLabels();
				_Changed();
			}
			break;
		}
		case kMsgSetLink:
			if (fText->SetLink(message->GetString("address", "")) != B_OK) {
				_Warn(B_TRANSLATE("First select the words that have to "
					"become a link."), B_OK);
			}
			break;
		case kMsgOpenLink:
			_OpenLink();
			break;
		case kMsgDate:
			_InsertDate();
			break;
		case kMsgProgram:
		{
			const char* signature = message->GetString("signature", "");
			fChanged = true;
			if (_Save() != B_OK || !fHasFile)
				break;
			NoteIndex& index = NoteIndex::Default();
			const bool belongs = !index.BelongsTo(fPath, signature);
			status_t status = index.SetProgram(fPath, BPath(fPath).Leaf(),
				signature, belongs);
			if (status == B_OK && belongs)
				status = put_in_deskbar();
			if (status != B_OK) {
				_Warn(B_TRANSLATE("The Deskbar cannot show this note."),
					status);
			}
			break;
		}
		case kMsgLastNote:
			NoteIndex::Default().SetOpensLastNote(
				!NoteIndex::Default().OpensLastNote());
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
NoteWindow::WindowActivated(bool active)
{
	BWindow::WindowActivated(active);
	if (active)
		_UpdateLabels();
			// "Today" can have become another day
	else if (fChanged)
		PostMessage(kMsgSave);
}


bool
NoteWindow::QuitRequested()
{
	if (!fDiscard) {
		const status_t status = _Save();
		if (status != B_OK) {
			Activate();
			BString text(B_TRANSLATE("This note is not saved: %error%."));
			text.ReplaceFirst("%error%", strerror(status));
			BAlert* alert = new BAlert("TakeNotes", text,
				B_TRANSLATE("Cancel"), B_TRANSLATE("Close without saving"),
				B_TRANSLATE("Save as" B_UTF8_ELLIPSIS), B_WIDTH_AS_USUAL,
				B_OFFSET_SPACING, B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			const int32 answer = alert->Go();
			if (answer != 1) {
				if (answer == 2) {
					fCloseWhenSaved = true;
					_ShowSavePanel();
				}
				return false;
			}
		} else if (fHasFile && fMarks.frame != Frame()) {
			_TakeOverMarks();
			fMarks.frame = Frame();
			_WriteMarks();
		}
	}
	if (fHasFile && !fDiscard)
		NoteIndex::Default().SetLastNote(fPath);
	fSide.SendMessage(B_QUIT_REQUESTED);
	BMessage closed(kMsgNoteClosed);
	closed.AddPointer("window", this);
	be_app->PostMessage(&closed);
	return true;
}


// #pragma mark - the look


void
NoteWindow::_SetPaper(rgb_color paper)
{
	paper.alpha = 255;
	fText->SetPaper(paper);
	fLabels->SetPaper(paper);
	fBar->SetViewColor(shade(paper, 0.07f));
	fBar->SetLowColor(fBar->ViewColor());
	fDragger->SetViewColor(fBar->ViewColor());
	fBar->Invalidate();
	fDragger->Invalidate();
	for (size_t i = 0; i < fButtons.size(); i++)
		fButtons[i]->SetPaper(paper);
	for (size_t i = 0; i < fDots.size(); i++) {
		fDots[i]->SetValue(same_color(fDots[i]->Dot(), paper)
			? B_CONTROL_ON : B_CONTROL_OFF);
	}
}


void
NoteWindow::_UpdateBar()
{
	rich_text_format format;
	fText->GetFormat(&format);
	const int32 value = (format.face & B_BOLD_FACE) != 0 ? B_CONTROL_ON
		: B_CONTROL_OFF;
	if (fBold->Value() != value)
		fBold->SetValue(value);
}


void
NoteWindow::_UpdateLabels()
{
	std::vector<PaperLabel> labels;
	if (fSaveError != B_OK) {
		labels.push_back({ kGlyphNone, B_TRANSLATE("Not saved"),
			kMsgSaveError, true });
	}
	if (fRang != 0) {
		labels.push_back({ kGlyphBell, alarm_text(fRang), kMsgAlarm, true });
	}
	if (fMarks.alarm != 0) {
		labels.push_back({ kGlyphBell, alarm_text(fMarks.alarm), kMsgAlarm,
			false });
	}
	for (int32 i = 0; i < kTagCount; i++) {
		if (fMarks.tags[i].Length() > 0) {
			labels.push_back({ kGlyphTag, fMarks.tags[i], kMsgTags,
				false });
		}
	}
	fLabels->SetLabels(labels);
	const bool hide = labels.empty();
	if (hide != fLabels->IsHidden(fLabels)) {
		if (hide)
			fLabels->Hide();
		else
			fLabels->Show();
	}
}


void
NoteWindow::_UpdateTitle()
{
	SetTitle(fHasFile ? BPath(fPath).Leaf() : B_TRANSLATE("New note"));
}


// #pragma mark - the file


void
NoteWindow::_Changed()
{
	fChanged = true;
	if (fSaveRunner != NULL)
		return;
	const BMessage save(kMsgSave);
	fSaveRunner = new BMessageRunner(BMessenger(this), &save,
		fSaveError == B_OK ? kSaveAfter : kSaveAgainAfter, 1);
}


bool
NoteWindow::_IsOurFile() const
{
	node_ref node;
	return fHasFile && BNode(fPath).GetNodeRef(&node) == B_OK
		&& node == fNode;
}


status_t
NoteWindow::_Save()
{
	if (!fChanged)
		return B_OK;
	bool empty = fText->TextLength() == 0 && fMarks.alarm == 0;
	for (int32 i = 0; i < kTagCount; i++)
		empty = empty && fMarks.tags[i].Length() == 0;
	if (!fHasFile && empty) {
		// nothing to keep
		fChanged = false;
		return B_OK;
	}
	NoteData data;
	data.color = fText->Paper();
	status_t status = fText->GetContent(&data.content);
	const bool hadFile = _IsOurFile();
	_TakeOverMarks();
	if (status == B_OK) {
		BString wanted;
		if (fFollows)
			wanted = note_name(fText->Text()).c_str();
		status = _NameFile(wanted);
	}
	fMarks.frame = Frame();
	if (status == B_OK)
		status = write_note(fPath, data, fMarks);
	if (status == B_OK) {
		fHasFile = true;
		fChanged = false;
		_ReadKnownMarks();
		_Watch();
	} else if (!hadFile && _IsOurFile()) {
		// the empty file that kept the name
		BEntry(fPath).Remove();
		fHasFile = false;
	}
	if (status != fSaveError) {
		fSaveError = status;
		_UpdateLabels();
	}
	if (status != B_OK && fSaveRunner == NULL)
		_Changed();
	_UpdateTitle();
	return status;
}


/*!	Makes sure that fPath is a file this window may write: the file it has,
	with the name of the first line when it follows that, or a new one.
*/
status_t
NoteWindow::_NameFile(const BString& wanted)
{
	BString name(wanted);
	if (name.Length() == 0)
		name = fFollowed;
	if (name.Length() == 0)
		name = B_TRANSLATE("Note");

	if (_IsOurFile()) {
		if (!fFollows || name == fFollowed)
			return B_OK;
		// The note keeps its old name when it cannot get the new one.
		BEntry entry(fPath);
		BPath folder;
		if (BPath(fPath).GetParent(&folder) != B_OK)
			return B_OK;
		for (int number = 1; number < kMostNames; number++) {
			const BPath path(folder.Path(),
				numbered_name(name.String(), number).c_str());
			if (path == BPath(fPath)) {
				fFollowed = name;
				break;
			}
			const status_t status = entry.Rename(path.Leaf());
			if (status == B_OK) {
				fFollowed = name;
				_MovedTo(path.Path());
				break;
			}
			if (status != B_FILE_EXISTS)
				break;
		}
		return B_OK;
	}

	// There is no file yet, or it is gone, or another one has its name. In
	// all three cases a new file, and never one over somebody else's.
	BPath folder;
	status_t status = B_ENTRY_NOT_FOUND;
	if (fPath.Length() > 0 && BPath(fPath).GetParent(&folder) == B_OK
		&& BEntry(folder.Path()).Exists()) {
		status = B_OK;
		if (!fFollows)
			name = BPath(fPath).Leaf();
	} else
		status = notes_folder(&folder, true);
	if (status != B_OK)
		return status;
	for (int number = 1; number < kMostNames; number++) {
		const BPath path(folder.Path(),
			numbered_name(name.String(), number).c_str());
		BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE
			| B_FAIL_IF_EXISTS);
		status = file.InitCheck();
		if (status == B_FILE_EXISTS)
			continue;
		if (status != B_OK)
			return status;
		fFollowed = name;
		if (fPath.Length() > 0)
			_MovedTo(path.Path());
		else
			fPath = path.Path();
		fHasFile = true;
		return file.GetNodeRef(&fNode);
	}
	return status;
}


void
NoteWindow::_Watch()
{
	stop_watching(this);
	if (BNode(fPath).GetNodeRef(&fNode) == B_OK)
		watch_node(&fNode, B_WATCH_NAME | B_WATCH_ATTR, this);
}


/*!	Tracker can change the tags of an open note, and another program its
	alarm. Called when that happens, and before each write, because the
	message about a change can still be on its way. It writes nothing, and
	finds no difference after this window's own writes.
*/
void
NoteWindow::_TakeOverMarks()
{
	if (!_IsOurFile())
		return;
	BNode node(fPath);
	if (node.InitCheck() != B_OK)
		return;
	NoteMarks found;
	read_marks(node, &found);
	bool changed = false;
	for (int32 i = 0; i < kTagCount; i++) {
		changed = take_over(fMarks.tags[i], fKnownMarks.tags[i],
			found.tags[i]) || changed;
	}
	if (take_over(fMarks.alarm, fKnownMarks.alarm, found.alarm)) {
		changed = true;
		// The Deskbar item rings from the index, not from the file.
		status_t status = NoteIndex::Default().SetAlarm(fPath,
			BPath(fPath).Leaf(), fMarks.alarm);
		if (status == B_OK && fMarks.alarm != 0)
			status = put_in_deskbar();
		if (status != B_OK && fMarks.alarm != 0) {
			_Warn(B_TRANSLATE("This alarm will not ring: TakeNotes cannot "
				"use the Deskbar or its settings."), status);
		}
	}
	if (changed)
		_UpdateLabels();
}


/*!	After a write. Reads the file again, because a disk without attributes
	keeps none of it, and that is not a change by somebody else.
*/
void
NoteWindow::_ReadKnownMarks()
{
	fKnownMarks = NoteMarks();
	BNode node(fPath);
	if (node.InitCheck() == B_OK)
		read_marks(node, &fKnownMarks);
}


status_t
NoteWindow::_WriteMarks()
{
	if (!_IsOurFile())
		return B_ENTRY_NOT_FOUND;
	BNode node(fPath);
	const status_t status = write_marks(node, fMarks);
	_ReadKnownMarks();
	return status;
}


void
NoteWindow::_MovedTo(const char* path)
{
	const BString from(fPath);
	fPath = path;
	NoteIndex::Default().Moved(from, fPath, BPath(fPath).Leaf());
	_UpdateTitle();
}


void
NoteWindow::_FileMoved(const BMessage& message)
{
	const node_ref node(message.GetInt32("device", -1),
		message.GetInt64("node", -1));
	if (!fHasFile || node != fNode)
		return;
			// also when a save put a new file in the place of the old one
	const int32 opcode = message.GetInt32("opcode", 0);
	if (opcode == B_ENTRY_REMOVED && !_IsOurFile()) {
		// The text stays here. The next change makes a file again.
		fHasFile = false;
		return;
	}
	if (opcode != B_ENTRY_MOVED)
		return;
	entry_ref ref;
	const char* name;
	ref.device = node.device;
	if (message.FindInt64("to directory", &ref.directory) != B_OK
		|| message.FindString("name", &name) != B_OK) {
		return;
	}
	ref.set_name(name);
	const BPath path(&ref);
	node_ref there;
	if (path.InitCheck() != B_OK || fPath == path.Path()
		|| BNode(&ref).GetNodeRef(&there) != B_OK || there != fNode) {
		// our own new name, or already moved on
		return;
	}
	fFollows = false;
	if (is_in_trash(path.Path())) {
		NoteIndex::Default().Remove(fPath);
		fPath = path.Path();
		_Save();
		fDiscard = true;
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	_MovedTo(path.Path());
}


void
NoteWindow::_ShowSavePanel()
{
	if (fSavePanel == NULL) {
		BMessenger target(this);
		BMessage save(kMsgSaveTo);
		fSavePanel = new BFilePanel(B_SAVE_PANEL, &target, NULL, 0, false,
			&save);
		BPath folder;
		if (notes_folder(&folder, false) == B_OK)
			fSavePanel->SetPanelDirectory(folder.Path());
	}
	std::string name = note_name(fText->Text());
	if (fHasFile)
		name = BPath(fPath).Leaf();
	fSavePanel->SetSaveText(name.c_str());
	fSavePanel->Show();
}


void
NoteWindow::_SaveAs(BMessage* message)
{
	entry_ref ref;
	const char* name;
	if (message->FindRef("directory", &ref) != B_OK
		|| message->FindString("name", &name) != B_OK) {
		return;
	}
	BPath path(&ref);
	if (path.Append(name) != B_OK)
		return;
	NoteData data;
	data.color = fText->Paper();
	status_t status = fText->GetContent(&data.content);
	_TakeOverMarks();
	NoteMarks marks(fMarks);
	marks.frame = Frame();
	if (status == B_OK && fPath != path.Path()) {
		// The alarm stays with the first note, or it would ring twice.
		if (fHasFile)
			marks.alarm = 0;
	}
	if (status == B_OK)
		status = write_note(path.Path(), data, marks);
	if (status != B_OK) {
		fCloseWhenSaved = false;
		_Warn(B_TRANSLATE("This note is not saved."), status);
		return;
	}
	// What was typed belongs in the first file too.
	if (fHasFile && fPath != path.Path())
		_Save();
	fPath = path.Path();
	fHasFile = true;
	fFollows = false;
	fMarks = marks;
	_ReadKnownMarks();
	fChanged = false;
	fSaveError = B_OK;
	if (fMarks.alarm != 0) {
		NoteIndex::Default().SetAlarm(fPath, BPath(fPath).Leaf(),
			fMarks.alarm);
	}
	_Watch();
	_UpdateTitle();
	_UpdateLabels();
	if (fCloseWhenSaved)
		PostMessage(B_QUIT_REQUESTED);
}


void
NoteWindow::_MoveToTrash()
{
	if (!fHasFile && !fChanged) {
		fDiscard = true;
		PostMessage(B_QUIT_REQUESTED);
		return;
	}
	// What was typed last goes along, so it is there when the note comes
	// back out of the Trash.
	status_t status = _Save();
	if (status == B_OK && fHasFile) {
		const BString path(fPath);
		stop_watching(this);
		status = move_to_trash(path);
		if (status == B_OK)
			NoteIndex::Default().Remove(path);
		else
			_Watch();
	}
	if (status != B_OK) {
		_Warn(B_TRANSLATE("This note cannot go to the Trash."), status);
		return;
	}
	fDiscard = true;
	PostMessage(B_QUIT_REQUESTED);
}


status_t
NoteWindow::MakeReplicant(BMessage* archive)
{
	fChanged = true;
	const status_t status = _Save();
	if (status != B_OK)
		return status;
	NoteData data;
	data.color = fText->Paper();
	fText->GetContent(&data.content);
	return NoteView::MakeArchive(archive, fPath, data, Bounds());
}


// #pragma mark - what the menu does


void
NoteWindow::_SetAlarm(int64 alarm)
{
	_TakeOverMarks();
	fMarks.alarm = alarm;
	fRang = 0;
	fChanged = true;
	status_t status = _Save();
	if (status == B_OK && fHasFile) {
		status = NoteIndex::Default().SetAlarm(fPath, BPath(fPath).Leaf(),
			alarm);
	}
	if (status == B_OK && alarm != 0)
		status = put_in_deskbar();
	if (status != B_OK && alarm != 0) {
		_Warn(B_TRANSLATE("This alarm will not ring: TakeNotes cannot use "
			"the Deskbar or its settings."), status);
	}
	_UpdateLabels();
}


void
NoteWindow::_OpenSide(uint32 what)
{
	fSide.SendMessage(B_QUIT_REQUESTED);
	BWindow* side;
	switch (what) {
		case kMsgAlarm:
			side = new AlarmWindow(this, fMarks.alarm);
			break;
		case kMsgTags:
			side = new TagsWindow(this, fMarks.tags);
			break;
		case kMsgLink:
		{
			int32 start;
			int32 end;
			fText->GetSelection(&start, &end);
			const char* link = fText->LinkAt(start);
			side = new LinkWindow(this, link != NULL ? link : "");
			break;
		}
		default:
			side = new ColorWindow(this, fText->Paper());
			break;
	}
	fSide = BMessenger(side);
	side->Show();
}


void
NoteWindow::_OpenLink()
{
	int32 start;
	int32 end;
	fText->GetSelection(&start, &end);
	const char* link = fText->LinkAt(start);
	const std::string address = link != NULL && is_safe_address(link)
		? std::string(link) : find_address(fText->Text(), start, end);
	if (address.empty()) {
		_Warn(B_TRANSLATE("There is no web or e-mail address here."), B_OK);
		return;
	}
	// To the program for this kind of address, as an argument and without a
	// shell.
	BString type("application/x-vnd.Be.URL.");
	type << address.substr(0, address.find(':')).c_str();
	type.ToLower();
	const char* arguments[] = { address.c_str(), NULL };
	const status_t status = be_roster->Launch(type, 1, arguments);
	if (status != B_OK && status != B_ALREADY_RUNNING)
		_Warn(B_TRANSLATE("No program can open this address."), status);
}


void
NoteWindow::_InsertDate()
{
	BString text;
	BDateTimeFormat().Format(text, time(NULL), B_LONG_DATE_FORMAT,
		B_SHORT_TIME_FORMAT);
	int32 start;
	int32 end;
	fText->GetSelection(&start, &end);
	if (end > start)
		fText->Delete();
	fText->Insert(text);
	_Changed();
}


void
NoteWindow::_Warn(const char* text, status_t error)
{
	BString message(text);
	if (error != B_OK)
		message << "\n\n" << strerror(error);
	BAlert* alert = new BAlert("TakeNotes", message, B_TRANSLATE("OK"), NULL,
		NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


// #pragma mark - the menu


BMenu*
NoteWindow::_FontMenu()
{
	rich_text_format format;
	fText->GetFormat(&format);
	BMenu* menu = new BMenu(B_TRANSLATE("Font"));
	const int32 count = count_font_families();
	for (int32 i = 0; i < count; i++) {
		font_family family;
		if (get_font_family(i, &family) != B_OK)
			continue;
		BMessage* message = new BMessage(kMsgFamily);
		message->AddString("family", family);
		BMenuItem* item = new BMenuItem(family, message);
		item->SetMarked(strcmp(family, format.family) == 0);
		menu->AddItem(item);
	}
	return menu;
}


BMenu*
NoteWindow::_ProgramMenu()
{
	BMenu* menu = new BMenu(B_TRANSLATE("Belongs to a program"));
	BList teams;
	be_roster->GetAppList(&teams);
	std::vector<std::pair<BString, BString> > programs;
	for (int32 i = 0; i < teams.CountItems(); i++) {
		app_info info;
		if (be_roster->GetRunningAppInfo((team_id)(addr_t)teams.ItemAt(i),
				&info) != B_OK
			|| info.signature[0] == '\0'
			|| (info.flags & B_BACKGROUND_APP) != 0
			|| strcasecmp(info.signature, kSignature) == 0) {
			continue;
		}
		programs.push_back(std::make_pair(BString(info.ref.name),
			BString(info.signature)));
	}
	// also those that do not run now, or there is no way to undo it
	const std::vector<IndexedNote> notes = NoteIndex::Default().Notes();
	for (size_t i = 0; i < notes.size(); i++) {
		if (!fHasFile || notes[i].path != fPath)
			continue;
		for (int32 j = 0; j < notes[i].programs.CountStrings(); j++) {
			const BString signature(notes[i].programs.StringAt(j));
			entry_ref ref;
			programs.push_back(std::make_pair(
				be_roster->FindApp(signature, &ref) == B_OK
					? BString(ref.name) : signature, signature));
		}
	}
	std::sort(programs.begin(), programs.end());
	programs.erase(std::unique(programs.begin(), programs.end()),
		programs.end());
	for (size_t i = 0; i < programs.size(); i++) {
		BMessage* message = new BMessage(kMsgProgram);
		message->AddString("signature", programs[i].second);
		BMenuItem* item = new BMenuItem(programs[i].first, message);
		item->SetMarked(fHasFile && NoteIndex::Default().BelongsTo(fPath,
			programs[i].second));
		menu->AddItem(item);
	}
	return menu;
}


void
NoteWindow::_FillMenu(BMenu* menu)
{
	int32 start;
	int32 end;
	fText->GetSelection(&start, &end);
	rich_text_format format;
	fText->GetFormat(&format);
	const rgb_color ink = ink_for(fText->Paper());

	const auto add = [](BMenu* to, const char* label, BMessage* message,
			char key = 0, uint32 modifiers = 0, bool marked = false) {
		BMenuItem* item = new BMenuItem(label, message, key, modifiers);
		item->SetMarked(marked);
		to->AddItem(item);
		return item;
	};

	add(menu, B_TRANSLATE("New note"), new BMessage(kMsgNewNote), 'N');
	BMenu* recent = new BMenu(B_TRANSLATE("Notes"));
	const int32 notes = add_recent_notes(recent);
	menu->AddItem(recent);
	recent->Superitem()->SetEnabled(notes > 0);
	add(menu, B_TRANSLATE("Open" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOpenPanel), 'O');
	add(menu, B_TRANSLATE("Save as" B_UTF8_ELLIPSIS),
		new BMessage(kMsgSaveAs), 'S', B_SHIFT_KEY);
	add(menu, B_TRANSLATE("Move to Trash"), new BMessage(kMsgTrash), 'T');
	menu->AddSeparatorItem();

	BMenu* edit = new BMenu(B_TRANSLATE("Edit"));
	bool redo;
	const undo_state undo = fText->UndoState(&redo);
	add(edit, redo ? B_TRANSLATE("Redo") : B_TRANSLATE("Undo"),
		new BMessage(B_UNDO), 'Z')->SetEnabled(undo != B_UNDO_UNAVAILABLE);
	edit->AddSeparatorItem();
	add(edit, B_TRANSLATE("Cut"), new BMessage(B_CUT), 'X')
		->SetEnabled(end > start);
	add(edit, B_TRANSLATE("Copy"), new BMessage(B_COPY), 'C')
		->SetEnabled(end > start);
	add(edit, B_TRANSLATE("Paste"), new BMessage(B_PASTE), 'V')
		->SetEnabled(fText->AcceptsPaste(be_clipboard));
	add(edit, B_TRANSLATE("Select all"), new BMessage(B_SELECT_ALL), 'A');
	menu->AddItem(edit);

	menu->AddItem(_FontMenu());
	BMenu* sizes = new BMenu(B_TRANSLATE("Size"));
	static const int kSizes[] = { 9, 10, 11, 12, 14, 18, 24, 36, 48, 72 };
	for (size_t i = 0; i < sizeof(kSizes) / sizeof(kSizes[0]); i++) {
		BMessage* message = new BMessage(kMsgSize);
		message->AddFloat("size", kSizes[i]);
		BString label;
		label << kSizes[i];
		add(sizes, label, message, 0, 0, (int)format.size == kSizes[i]);
	}
	menu->AddItem(sizes);
	BMenu* style = new BMenu(B_TRANSLATE("Style"));
	const struct {
		const char*	name;
		uint16		face;
		char		key;
	} kFaces[] = { { B_TRANSLATE("Bold"), B_BOLD_FACE, 'B' },
		{ B_TRANSLATE("Italic"), B_ITALIC_FACE, 'I' },
		{ B_TRANSLATE("Underline"), B_UNDERSCORE_FACE, 'U' } };
	for (size_t i = 0; i < sizeof(kFaces) / sizeof(kFaces[0]); i++) {
		BMessage* message = new BMessage(kMsgFace);
		message->AddInt32("face", kFaces[i].face);
		add(style, kFaces[i].name, message, kFaces[i].key, 0,
			(format.face & kFaces[i].face) != 0);
	}
	style->AddSeparatorItem();
	add(style, B_TRANSLATE("Bulleted list"), new BMessage(kMsgBullets), 0, 0,
		format.list == B_RICH_TEXT_BULLETS);
	menu->AddItem(style);
	BMenu* inks = new BMenu(B_TRANSLATE("Text color"));
	add(inks, B_TRANSLATE("Normal"), color_message(kMsgInk, ink), 0, 0,
		same_color(format.color, ink));
	for (size_t i = 0; i < sizeof(kInks) / sizeof(kInks[0]); i++) {
		add(inks, B_TRANSLATE_NOCOLLECT(kInks[i].name),
			color_message(kMsgInk, kInks[i].color), 0, 0,
			same_color(format.color, kInks[i].color));
	}
	menu->AddItem(inks);
	add(menu, B_TRANSLATE("Insert date and time"), new BMessage(kMsgDate));
	add(menu, B_TRANSLATE("Link" B_UTF8_ELLIPSIS), new BMessage(kMsgLink),
		'K');
	add(menu, B_TRANSLATE("Open link"), new BMessage(kMsgOpenLink))
		->SetEnabled(fText->LinkAt(start) != NULL
			|| !find_address(fText->Text(), start, end).empty());
	menu->AddSeparatorItem();

	add(menu, B_TRANSLATE("Alarm" B_UTF8_ELLIPSIS), new BMessage(kMsgAlarm),
		'L');
	add(menu, B_TRANSLATE("Tags" B_UTF8_ELLIPSIS), new BMessage(kMsgTags));
	BMenu* programs = _ProgramMenu();
	menu->AddItem(programs);
	programs->Superitem()->SetEnabled(fHasFile || fText->TextLength() > 0);
	add(menu, B_TRANSLATE("Note color" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOwnPaper));
	add(menu, B_TRANSLATE("Use this color for new notes"),
		new BMessage(kMsgDefaultPaper), 0, 0,
		same_color(NoteIndex::Default().PaperColor(), fText->Paper()));
	menu->AddSeparatorItem();

	add(menu, B_TRANSLATE("Start with the last note"),
		new BMessage(kMsgLastNote), 0, 0,
		NoteIndex::Default().OpensLastNote());
	add(menu, B_TRANSLATE("Show in the Deskbar"),
		new BMessage(kMsgShowInDeskbar), 0, 0, is_in_deskbar());
	add(menu, B_TRANSLATE("About TakeNotes" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAbout));
	menu->AddSeparatorItem();
	add(menu, B_TRANSLATE("Close"), new BMessage(B_QUIT_REQUESTED), 'W');
	add(menu, B_TRANSLATE("Quit"), new BMessage(B_QUIT_REQUESTED), 'Q')
		->SetTarget(be_app);

	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item->Submenu() != NULL)
			item->Submenu()->SetTargetForItems(this);
		else if (i != menu->CountItems() - 1)
			item->SetTarget(this);
	}
}


void
NoteWindow::_ShowMenu(BPoint where)
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	menu->SetAsyncAutoDestruct(true);
	_FillMenu(menu);
	menu->Go(where, true, true, true);
}
