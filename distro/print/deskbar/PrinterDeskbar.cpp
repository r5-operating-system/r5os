/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * printer_deskbar: the printer in Deskbar while there are print jobs
 * (issue #4725, as Windows shows its printer in the notification area).
 * print_server adds this small add-on to Deskbar when a job arrives and
 * takes it out when the last one is gone; Deskbar never loads print_server
 * itself. A click opens the Printers page in Settings. In the Default (R5)
 * Deskbar style it draws the tray's line symbol (R5_GLYPH_PRINTER), in
 * Classic (Haiku) Haiku's own printer icon (docs/ICONS.md, "Tray symbols").
 */


#include <Application.h>
#include <Archivable.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <String.h>
#include <StringFormat.h>
#include <View.h>

#include <algorithm>
#include <math.h>

#include <R5Icons.h>
#include <R5UI.h>
#include <pr_server.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PrinterDeskbar"


static const char* kItemName = "R5PrintingItem";
static const char* kAddOnSignature = "application/x-vnd.R5OS-printer-deskbar";
static const uint32 kMsgPoll = 'pdPl';
static const bigtime_t kPollInterval = 2000000;


//! The print jobs in all printer folders: the documents still to print.
static int32
count_print_jobs()
{
	BPath path;
	if (find_directory(B_USER_PRINTERS_DIRECTORY, &path) != B_OK)
		return 0;
	int32 count = 0;
	BDirectory printers(path.Path());
	BEntry printer;
	while (printers.GetNextEntry(&printer) == B_OK) {
		BDirectory folder(&printer);
		if (folder.InitCheck() != B_OK)
			continue;
		BEntry job;
		while (folder.GetNextEntry(&job) == B_OK) {
			BNode node(&job);
			char type[B_MIME_TYPE_LENGTH];
			if (BNodeInfo(&node).GetType(type) == B_OK
				&& strcmp(type, PSRV_SPOOL_FILETYPE) == 0) {
				count++;
			}
		}
	}
	return count;
}


class PrintingReplicant : public BView {
public:
	PrintingReplicant(BRect frame)
		:
		BView(frame, kItemName, B_FOLLOW_NONE,
			B_WILL_DRAW | B_TRANSPARENT_BACKGROUND)
	{
		_Init();
	}

	PrintingReplicant(BMessage* archive)
		:
		BView(archive)
	{
		_Init();
	}

	virtual ~PrintingReplicant()
	{
		delete fRunner;
		delete fPicture;
	}

	static BArchivable* Instantiate(BMessage* archive);

	virtual status_t Archive(BMessage* archive, bool deep = true) const
	{
		status_t status = BView::Archive(archive, deep);
		if (status != B_OK)
			return status;
		// BView::Archive() writes class=BView first (AGENTS.md).
		archive->RemoveName("class");
		status = archive->AddString("class", "PrintingReplicant");
		if (status == B_OK) {
			archive->RemoveName("add_on");
			status = archive->AddString("add_on", kAddOnSignature);
		}
		return status;
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		fTrayLook = r5_deskbar_tray_look();
		SetViewColor(B_TRANSPARENT_COLOR);
		BMessage poll(kMsgPoll);
		fRunner = new BMessageRunner(BMessenger(this), &poll, kPollInterval);
		_Poll();
	}

	virtual void DetachedFromWindow()
	{
		delete fRunner;
		fRunner = NULL;
		BView::DetachedFromWindow();
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		BRect frame = Bounds().InsetByCopy(1, 1);
		float side = floorf(std::min(frame.Width(), frame.Height())) + 1;
		bool symbols = fTrayLook.style == R5_TRAY_STYLE_SYMBOLS;
		rgb_color color = symbols ? fTrayLook.color
			: ui_color(B_PANEL_TEXT_COLOR);
		if (fPicture == NULL || fPictureSide != side
			|| fPictureSymbols != symbols || fPictureColor != color) {
			delete fPicture;
			// Default (R5): the tray's line symbol in its one colour;
			// Classic (Haiku): Haiku's printer icon, as every tray item
			// draws its own icon there.
			fPicture = symbols
				? r5_glyph_bitmap(R5_GLYPH_PRINTER, side, color)
				: r5_mime_icon_bitmap(PSRV_PRINTER_FILETYPE, side);
			fPictureSide = side;
			fPictureSymbols = symbols;
			fPictureColor = color;
		}
		if (fPicture == NULL)
			return;
		PushState();
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		BRect bounds = Bounds();
		BRect pictureBounds = fPicture->Bounds();
		DrawBitmap(fPicture, BPoint(
			floorf(bounds.left + (bounds.Width() - pictureBounds.Width()) / 2),
			floorf(bounds.top
				+ (bounds.Height() - pictureBounds.Height()) / 2)));
		PopState();
	}

	virtual void MouseDown(BPoint where)
	{
		(void)where;
		r5_settings_open_page("printers");
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgPoll:
				_Poll();
				break;

			case R5_DESKBAR_TRAY_STYLE_CHANGED:
				r5_tray_look_update(&fTrayLook, message);
				Invalidate();
				break;

			default:
				BView::MessageReceived(message);
				break;
		}
	}

private:
	void _Init()
	{
		fRunner = NULL;
		fPicture = NULL;
		fPictureSide = 0;
		fPictureSymbols = false;
		fPictureColor = make_color(0, 0, 0);
		fCount = -1;
		fTrayLook = r5_deskbar_tray_look();
	}

	void _Poll()
	{
		int32 count = count_print_jobs();
		if (count == fCount)
			return;
		fCount = count;
		static BStringFormat format(B_TRANSLATE("{0, plural,"
			"=0{No documents to print}"
			"=1{Printing 1 document}"
			"other{Printing # documents}}"));
		BString text;
		format.Format(text, count);
		SetToolTip(text.String());
	}

	BMessageRunner*		fRunner;
	BBitmap*			fPicture;
	float				fPictureSide;
	bool				fPictureSymbols;
	rgb_color			fPictureColor;
	int32				fCount;
	struct r5_tray_look	fTrayLook;
};


_EXPORT BArchivable*
PrintingReplicant::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "PrintingReplicant"))
		return NULL;
	return new PrintingReplicant(archive);
}


extern "C" _EXPORT BView*
instantiate_deskbar_item(float maxWidth, float maxHeight)
{
	(void)maxWidth;
	(void)&PrintingReplicant::Instantiate;
	return new PrintingReplicant(BRect(0, 0, maxHeight - 1, maxHeight - 1));
}


int
main()
{
	// print_server adds and removes the item; started by hand, this only
	// says so.
	BApplication application(kAddOnSignature);
	return 0;
}
