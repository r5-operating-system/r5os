/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A note that somebody dragged to the desktop.
 */


#include "NoteView.h"

#include <Dragger.h>
#include <Entry.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <Roster.h>
#include <Window.h>

#include <string.h>

#include "NoteFile.h"
#include "NoteText.h"
#include "TakeNotes.h"


static const float kDraggerSize = 7;


class NoteView::Text : public NoteText {
public:
	Text(NoteView* owner)
		:
		NoteText("text"),
		fOwner(owner)
	{
		MakeEditable(false);
		MakeSelectable(false);
	}

	virtual void MouseDown(BPoint where)
	{
		BMessage* message = Window()->CurrentMessage();
		if (fOwner->fPath.Length() == 0 || message == NULL
			|| message->GetInt32("clicks", 1) != 2) {
			return;
		}
		BMessage open(kMsgOpenPath);
		open.AddString("path", fOwner->fPath);
		be_roster->Launch(kSignature, &open);
	}

private:
	NoteView*	fOwner;
};


NoteView::NoteView(BMessage* archive)
	:
	// Not BView(archive): that makes the views again that TakeNotes 1.5 had
	// in this one.
	BView(archive->GetRect("_frame", BRect(0, 0, 249, 249)), "TakeNotes",
		B_FOLLOW_NONE, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fPath(archive->GetString("note:path", ""))
{
	NoteData data;
	data.color = archive->GetColor("note:color", kPaperColors[0]);
	if (archive->FindMessage("note:content", &data.content) != B_OK) {
		// from TakeNotes 1.5
		read_old_archive(*archive, &data);
	}
	fText = new Text(this);
	const BRect bounds = Bounds();
	fText->SetResizingMode(B_FOLLOW_ALL);
	fText->MoveTo(1, 1);
	fText->ResizeTo(bounds.Width() - 2, bounds.Height() - kDraggerSize - 1);
	AddChild(fText);
	fText->SetNote(data);
	BRect corner(bounds);
	corner.left = corner.right - kDraggerSize;
	corner.top = corner.bottom - kDraggerSize;
	AddChild(new BDragger(corner, this,
		B_FOLLOW_RIGHT | B_FOLLOW_BOTTOM));
}


NoteView::~NoteView()
{
}


BArchivable*
NoteView::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "NoteView"))
		return NULL;
	return new NoteView(archive);
}


status_t
NoteView::Archive(BMessage* archive, bool deep) const
{
	// The children are made again, so they are not in it.
	status_t status = BView::Archive(archive, false);
	if (status != B_OK)
		return status;
	NoteData data;
	data.color = fText->Paper();
	status = fText->GetContent(&data.content);
	if (status != B_OK)
		return status;
	return MakeArchive(archive, fPath, data, Frame());
}


status_t
NoteView::MakeArchive(BMessage* archive, const char* path,
	const NoteData& data, BRect frame)
{
	// BView::Archive() of another view may have been first.
	archive->RemoveName("class");
	archive->RemoveName("add_on");
	archive->RemoveName("_frame");
	archive->RemoveName("_resize_mode");
	status_t status = archive->AddString("class", "NoteView");
	if (status == B_OK)
		status = archive->AddString("add_on", kSignature);
	if (status == B_OK)
		status = archive->AddRect("_frame", frame);
	if (status == B_OK)
		status = archive->AddString("note:path", path);
	if (status == B_OK)
		status = archive->AddColor("note:color", data.color);
	if (status == B_OK)
		status = archive->AddMessage("note:content", &data.content);
	return status;
}


void
NoteView::AttachedToWindow()
{
	BView::AttachedToWindow();
	const rgb_color paper = fText->Paper();
	SetViewColor(paper);
	SetLowColor(paper);
	_Load();
}


void
NoteView::DetachedFromWindow()
{
	stop_watching(this);
	BView::DetachedFromWindow();
}


void
NoteView::Draw(BRect updateRect)
{
	SetHighColor(shade(fText->Paper(), 0.25f));
	StrokeRect(Bounds());
}


void
NoteView::MessageReceived(BMessage* message)
{
	if (message->what != B_NODE_MONITOR) {
		BView::MessageReceived(message);
		return;
	}
	const node_ref node(message->GetInt32("device", -1),
		message->GetInt64("node", -1));
	if (node != fNode)
		return;
	const int32 opcode = message->GetInt32("opcode", 0);
	if (opcode == B_ENTRY_MOVED) {
		const char* name;
		entry_ref ref;
		ref.device = node.device;
		if (message->FindInt64("to directory", &ref.directory) == B_OK
			&& message->FindString("name", &name) == B_OK) {
			ref.set_name(name);
			const BPath path(&ref);
			if (path.InitCheck() == B_OK)
				fPath = path.Path();
		}
	} else if (opcode == B_ENTRY_REMOVED) {
		// Saving puts a new file in its place. When the note is gone, the
		// text stays as it was.
		_Load();
	}
}


void
NoteView::_Load()
{
	if (fPath.Length() == 0)
		return;
	NoteData data;
	if (read_note(fPath, &data, NULL) != B_OK)
		return;
	fText->SetNote(data);
	SetViewColor(data.color);
	SetLowColor(data.color);
	Invalidate();
	_Watch();
}


void
NoteView::_Watch()
{
	stop_watching(this);
	if (BNode(fPath).GetNodeRef(&fNode) == B_OK)
		watch_node(&fNode, B_WATCH_NAME, this);
}
