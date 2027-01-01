/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * rich_text_pictures_test: a picture in a BRichTextView through
 * GetContent() and SetContent() (a draft of Sendan), and through Copy and
 * Paste to another view. Run it on a desktop; it shows no window and exits
 * 0 when every line says ok.
 */


#include <stdio.h>
#include <string.h>

#include <Application.h>
#include <Bitmap.h>
#include <Clipboard.h>
#include <Message.h>
#include <String.h>
#include <Window.h>

#include <RichTextView.h>


using BAppearanceKit::BRichTextView;


static int sFailed = 0;


static void
check(bool passed, const char* what)
{
	printf("%s: %s\n", passed ? "ok" : "FAILED", what);
	if (!passed)
		sFailed++;
}


static void
check_view(BRichTextView* view, const char* plain, const char* what)
{
	BString text;
	BString source;
	view->GetPlainText(&text);
	bool same = view->CountImages() == 1 && text == plain
		&& view->GetImageAt(0, &source) == B_OK && source == "cid:red";
	check(same, what);
	if (!same) {
		printf("  pictures %" B_PRId32 ", text \"%s\"\n", view->CountImages(),
			text.String());
	}
}


int
main()
{
	BApplication app("application/x-vnd.R5-rich-text-pictures-test");
	BWindow* window = new BWindow(BRect(50, 50, 450, 350), "test",
		B_TITLED_WINDOW, 0);
	BRichTextView* first = new BRichTextView("first");
	BRichTextView* second = new BRichTextView("second");
	window->AddChild(first);
	window->AddChild(second);

	window->Lock();
	first->ResizeTo(400, 300);
	second->ResizeTo(400, 300);
	BBitmap picture(BRect(0, 0, 39, 19), B_RGB32);
	memset(picture.Bits(), 0x80, picture.BitsLength());
	first->Insert("before ");
	check(first->InsertImage(&picture, "cid:red", "red.png") == B_OK,
		"insert");
	first->Insert(" after");
	first->Select(0, 6);
	first->SetTextFace(B_BOLD_FACE, true);
	const char* kPlain = "before [red.png] after";
	check_view(first, kPlain, "the first view");

	BMessage content;
	check(first->GetContent(&content) == B_OK, "get the content");
	check(second->SetContent(&content) == B_OK, "set the content");
	check_view(second, kPlain, "a draft opened again");
	BFont font;
	second->GetFontAndColor(0, &font);
	check((font.Face() & B_BOLD_FACE) != 0, "bold is still bold");

	BMessage again;
	second->GetContent(&again);
	first->SetContent(&again);
	check_view(first, kPlain, "saved and opened a second time");

	// A draft from before 23 Dec 2026: every run has alpha 255. The runs
	// start after 12 bytes, are 148 long, and have the alpha at 145.
	const void* data;
	ssize_t size;
	if (content.FindData("runs", B_RAW_TYPE, &data, &size) == B_OK) {
		BString copy;
		char* bytes = copy.LockBuffer(size);
		memcpy(bytes, data, size);
		int32 marked = 0;
		for (ssize_t at = 12 + 145; at < size; at += 148) {
			if ((uint8)bytes[at] != 255)
				marked++;
			bytes[at] = (char)255;
		}
		check(marked == 1, "one run names the picture");
		content.ReplaceData("runs", B_RAW_TYPE, bytes, size);
	}
	second->SetContent(&content);
	check_view(second, kPlain, "an older draft");

	BClipboard clipboard("x-vnd.R5-rich-text-pictures-test", true);
	first->SelectAll();
	first->Copy(&clipboard);
	second->SetText("");
	second->Paste(&clipboard);
	check_view(second, kPlain, "copied to another view");

	window->Quit();
	return sFailed == 0 ? 0 : 1;
}
