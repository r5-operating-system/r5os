/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The question when a file is already there (docs/design/TRACKER-2027.md,
 * section 3c).
 */


#include "ConflictAlert.h"

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <DateTimeFormat.h>
#include <Directory.h>
#include <IconUtils.h>
#include <LayoutBuilder.h>
#include <Locale.h>
#include <Path.h>
#include <Screen.h>
#include <String.h>
#include <StringFormat.h>
#include <StringView.h>

#include <R5Icons.h>
#include "StatusWindow.h"
#include <StringForSize.h>

#include <string.h>
#include <sys/stat.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ConflictAlert"


namespace BPrivate {


static const uint32 kAnswer = 'R5ca';
static const float kPictureSide = 48;


// The stripe at the left with the warning icon, as BAlert draws it.
class ConflictStripeView : public BView {
public:
	ConflictStripeView()
		:
		BView("stripe", B_WILL_DRAW),
		fIcon(NULL)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		float width = 5 * be_control_look->DefaultLabelSpacing();
		SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
		SetExplicitMaxSize(BSize(width, B_SIZE_UNLIMITED));

		fIcon = new(std::nothrow) BBitmap(BRect(BPoint(0, 0),
			be_control_look->ComposeIconSize(32)), 0, B_RGBA32);
		if (fIcon != NULL && (fIcon->InitCheck() != B_OK
				|| BIconUtils::GetSystemIcon("dialog-warning", fIcon)
					!= B_OK)) {
			delete fIcon;
			fIcon = NULL;
		}
	}

	virtual ~ConflictStripeView()
	{
		delete fIcon;
	}

	virtual void Draw(BRect updateRect)
	{
		BRect stripe = Bounds();
		stripe.right = 5 * be_control_look->DefaultLabelSpacing() - 1;
		SetHighColor(tint_color(ViewColor(), B_DARKEN_1_TINT));
		FillRect(stripe);
		if (fIcon != NULL) {
			float spacing = be_control_look->DefaultLabelSpacing();
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			DrawBitmap(fIcon, BPoint(stripe.right - fIcon->Bounds().Width()
				- spacing / 2, 2 * spacing));
			SetDrawingMode(B_OP_COPY);
		}
	}

private:
	BBitmap*	fIcon;
};


// The picture of one file: its thumbnail, or its icon.
class ConflictPictureView : public BView {
public:
	ConflictPictureView(const char* path)
		:
		BView("picture", B_WILL_DRAW),
		fPicture(NULL)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		float side = be_control_look->ComposeIconSize(kPictureSide).Width()
			+ 1;
		SetExplicitSize(BSize(side - 1, side - 1));
		fPicture = r5_file_thumbnail_bitmap(path, side);
		if (fPicture == NULL)
			fPicture = r5_file_icon_bitmap(path, side);
	}

	virtual ~ConflictPictureView()
	{
		delete fPicture;
	}

	virtual void Draw(BRect updateRect)
	{
		if (fPicture == NULL)
			return;
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(fPicture, BPoint(0, 0));
	}

private:
	BBitmap*	fPicture;
};


static BString
folder_name(const BEntry& entry)
{
	BEntry parent;
	char name[B_FILE_NAME_LENGTH];
	if (entry.GetParent(&parent) == B_OK && parent.GetName(name) == B_OK)
		return BString(name);
	return BString();
}


static BString
file_details(const struct stat& st)
{
	char size[128];
	string_for_size((double)st.st_size, size, sizeof(size));
	BString when;
	BDateTimeFormat().Format(when, st.st_mtime, B_MEDIUM_DATE_FORMAT,
		B_SHORT_TIME_FORMAT);
	BString details(size);
	details << " \xC2\xB7 " << when;
	return details;
}


// One file: picture, where it is, size and date, and "Newer" on the newer.
static BView*
file_row(const BEntry& entry, const char* where, bool newer)
{
	BPath path;
	entry.GetPath(&path);
	struct stat st;
	if (entry.GetStat(&st) != B_OK)
		memset(&st, 0, sizeof(st));

	BStringView* place = new BStringView("where", where);
	place->SetFont(be_bold_font);
	BStringView* details = new BStringView("details",
		file_details(st).String());

	BView* row = new BView("file", 0);
	BLayoutBuilder::Group<>(row, B_HORIZONTAL)
		.Add(new ConflictPictureView(path.Path()))
		.AddGroup(B_VERTICAL, 0)
			.AddGroup(B_HORIZONTAL)
				.Add(place)
				.Add(new BStringView("newer", newer ? B_TRANSLATE("Newer") : ""))
				.AddGlue()
				.End()
			.Add(details)
			.AddGlue()
			.End()
		.End();
	return row;
}


ConflictAlert::ConflictAlert(const BEntry& incoming, const BEntry& existing,
	int32 moreConflicts)
	:
	BWindow(BRect(0, 0, 100, 100), B_TRANSLATE("File already there"),
		B_MODAL_WINDOW, B_NOT_RESIZABLE | B_NOT_ZOOMABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fForAll(NULL),
	fAnswerSem(-1),
	fAnswer(kConflictStop),
	fAnswerForAll(false)
{
	char name[B_FILE_NAME_LENGTH] = "";
	incoming.GetName(name);
	BString title(B_TRANSLATE("'%name' is already in %folder."));
	title.ReplaceFirst("%name", name);
	title.ReplaceFirst("%folder", folder_name(existing));
	BStringView* question = new BStringView("question", title.String());
	question->SetFont(be_bold_font);

	time_t incomingTime = 0;
	time_t existingTime = 0;
	incoming.GetModificationTime(&incomingTime);
	existing.GetModificationTime(&existingTime);

	BString from(B_TRANSLATE("From %folder"));
	from.ReplaceFirst("%folder", folder_name(incoming));
	BString in(B_TRANSLATE("In %folder"));
	in.ReplaceFirst("%folder", folder_name(existing));

	if (moreConflicts != 0) {
		// a negative count: inside a merged folder, the number is not known
		// not static: BStringFormat has no lock, and ICU sets up its
		// plural rules on first use; several threads share a static
		BStringFormat format(B_TRANSLATE("{0, plural,"
			"one{Do the same for the other file}"
			"other{Do the same for the other # files}}"));
		BString label;
		if (moreConflicts > 0)
			format.Format(label, moreConflicts);
		else
			label = B_TRANSLATE("Do the same for the other files");
		// off: "for all" is a choice, never what Enter does by itself
		// (#4931, A2)
		fForAll = new BCheckBox("forAll", label.String(), NULL);
	}

	BMessage* stop = new BMessage(kAnswer);
	stop->AddInt32("answer", kConflictStop);
	BMessage* skip = new BMessage(kAnswer);
	skip->AddInt32("answer", kConflictSkip);
	BMessage* keepBoth = new BMessage(kAnswer);
	keepBoth->AddInt32("answer", kConflictKeepBoth);
	BMessage* replace = new BMessage(kAnswer);
	replace->AddInt32("answer", kConflictReplace);
	BButton* replaceButton = new BButton("replace", B_TRANSLATE("Replace"),
		replace);
	BButton* keepBothButton = new BButton("keepBoth",
		B_TRANSLATE("Keep both"), keepBoth);

	float spacing = be_control_look->DefaultItemSpacing();
	BGroupLayout* text;
	BLayoutBuilder::Group<>(this, B_HORIZONTAL, 0)
		.Add(new ConflictStripeView())
		.AddGroup(B_VERTICAL, spacing)
			.GetLayout(&text)
			.SetInsets(spacing)
			.Add(question)
			.Add(file_row(existing, in.String(), existingTime > incomingTime))
			.Add(file_row(incoming, from.String(), incomingTime > existingTime))
			.AddGroup(B_HORIZONTAL)
				.Add(new BButton("stop", B_TRANSLATE("Stop"), stop))
				.AddGlue()
				.Add(new BButton("skip", B_TRANSLATE("Skip"), skip))
				.Add(keepBothButton)
				.Add(replaceButton)
				.End()
			.End()
		.End();
	if (fForAll != NULL)
		text->AddView(3, fForAll);

	// Enter keeps both files: nothing is lost by pressing it (#4931, A2)
	SetDefaultButton(keepBothButton);
	// the layout knows the size only now; centre after it
	ResizeToPreferred();
	CenterOnScreen();
}


ConflictAlert::~ConflictAlert()
{
	if (fAnswerSem >= 0)
		delete_sem(fAnswerSem);
}


conflict_answer
ConflictAlert::Go(bool* _forAll)
{
	fAnswerSem = create_sem(0, "conflict answer");
	if (fAnswerSem < 0) {
		Quit();
		return kConflictStop;
	}
	sem_id answerSem = fAnswerSem;

	// When called from a window thread, keep that window drawn, as BAlert
	// does.
	BWindow* caller = dynamic_cast<BWindow*>(
		BLooper::LooperForThread(find_thread(NULL)));
	Show();

	// A copy that is stopped while the question is open (Tracker quits, the
	// person logs out) answers Stop by itself (#4931, A22).
	bool canceled = false;
	status_t status;
	do {
		if (caller != NULL)
			caller->UpdateIfNeeded();
		status = acquire_sem_etc(answerSem, 1, B_RELATIVE_TIMEOUT, 100000);
		if (status == B_TIMED_OUT && gStatusWindow != NULL
			&& gStatusWindow->CheckCanceled(find_thread(NULL))) {
			canceled = true;
			break;
		}
	} while (status == B_TIMED_OUT || status == B_INTERRUPTED);

	conflict_answer answer = canceled ? kConflictStop : fAnswer;
	if (_forAll != NULL)
		*_forAll = fAnswerForAll;
	// the window owns the semaphore; quitting deletes both
	if (Lock())
		Quit();
	return answer;
}


void
ConflictAlert::MessageReceived(BMessage* message)
{
	if (message->what == kAnswer) {
		int32 answer;
		if (message->FindInt32("answer", &answer) == B_OK)
			_Answer((conflict_answer)answer);
		return;
	}
	BWindow::MessageReceived(message);
}


bool
ConflictAlert::QuitRequested()
{
	// Esc or the close box: Stop
	_Answer(kConflictStop);
	return false;
}


void
ConflictAlert::_Answer(conflict_answer answer)
{
	fAnswer = answer;
	fAnswerForAll = fForAll != NULL && fForAll->Value() == B_CONTROL_ON
		&& answer != kConflictStop;
	Hide();
	if (fAnswerSem >= 0)
		release_sem(fAnswerSem);
}


} // namespace BPrivate
