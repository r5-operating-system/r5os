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
#ifndef _R5_RICH_TEXT_VIEW_H
#define _R5_RICH_TEXT_VIEW_H


#include <TextView.h>


class BBitmap;
class BString;


namespace BAppearanceKit {


// What a BRichTextView sends to its watchers (BHandler::StartWatching())
// when its text, its selection or the look at the caret changes. The
// notice has "modified" (bool): true when the text or its look changed,
// false when only the selection moved. A BFormatBar watches it; a window
// can watch it to know the text changed.
enum {
	B_RICH_TEXT_CHANGED		= 'rtCh'
};


enum rich_text_list {
	B_RICH_TEXT_NO_LIST		= 0,
	B_RICH_TEXT_BULLETS		= 1,
	B_RICH_TEXT_NUMBERS		= 2
};


// The look at the caret, or at the start of the selection.
struct rich_text_format {
	font_family		family;
	uint16			face;			// B_BOLD_FACE, B_ITALIC_FACE,
									// B_UNDERSCORE_FACE, or B_REGULAR_FACE
	float			size;			// points
	rgb_color		color;
	rgb_color		highlight;		// alpha 0: none
	int32			list;			// rich_text_list of the paragraph
	alignment		align;			// B_ALIGN_LEFT, _CENTER or _RIGHT
	bool			link;			// in a link
	uint32			_reserved[4];
};


// A BTextView for formatted text that a program sends as e-mail or as a
// chat message: bold, italic, underline, font, size and colour (the
// runs of BTextView), a highlight behind the text, links, bulleted and
// numbered lists, the alignment, and the wavy line under misspelt words
// (the Spelling Kit). GetHTML() and GetPlainText() give the text to send;
// GetContent() and SetContent() keep it as it is, for a draft.
//
// A list item is a paragraph that starts with its label and a tab
// ("•\t" or "3.\t"), so it stays a list through undo, cut and paste.
// Return in a list item starts the next item; Return in an empty item
// ends the list. Undo is BTextView's: one step, which Undo again redoes;
// it starts over after a list is made or ended.
//
// A picture sits in the text as characters of its own: spaces whose run
// is as high as the picture and, together, as wide, so it moves and wraps
// with the text and goes with Backspace or Delete like a character. The
// view draws the picture over them. GetHTML() gives it as <img> with the
// source the program chose (a cid: address in a mail).
//
// The alignment is that of the whole text: BTextView lays out every line
// with one alignment.
class BRichTextView : public BTextView {
public:
								BRichTextView(const char* name,
									uint32 flags = B_WILL_DRAW
										| B_PULSE_NEEDED | B_FRAME_EVENTS);
								BRichTextView(BMessage* archive);
	virtual						~BRichTextView();

	static	BArchivable*		Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

			// On the selection; with no selection, on what is typed next.
			void				SetTextFace(uint16 face, bool on);
			void				SetTextFamily(const char* family);
			void				SetTextSize(float size);
			void				SetTextColor(rgb_color color);
			// Alpha 0 removes the highlight.
			void				SetTextHighlight(rgb_color color);

			// A link on the selection; NULL or "" removes the links in it.
			// With no selection, the link under the caret. B_BAD_VALUE
			// when there is nothing to put it on.
			status_t			SetLink(const char* url);
			// The URL of the link at `offset`, or NULL.
			const char*			LinkAt(int32 offset) const;
			// The start and end of the link at `offset`; false when none.
			bool				GetLinkRange(int32 offset, int32* start,
									int32* end) const;

			// The paragraphs of the selection.
			void				SetList(rich_text_list list);
			rich_text_list		ListAt(int32 offset) const;

			void				SetTextAlignment(alignment align);

			void				GetFormat(rich_text_format* format) const;

			// A whole HTML document in UTF-8, for the text/html part of a
			// message. The fonts, sizes and colours that are the view's
			// own (SetStylable() defaults) are left to the reader.
			status_t			GetHTML(BString* html) const;
			// The text for the text/plain part: lists with their labels,
			// a link as its text and then its URL in angle brackets.
			status_t			GetPlainText(BString* text) const;

			// Everything: the text, the runs, the highlights, the links
			// and the alignment, to keep a draft and open it again.
			status_t			GetContent(BMessage* content) const;
			status_t			SetContent(const BMessage* content);

			// The wavy line under misspelt words, in `language` (BCP 47;
			// NULL for the system language). Off by default.
			status_t			SetSpellChecking(bool on,
									const char* language = NULL);
			bool				IsSpellChecking() const;

			// A picture at the caret, in place of the selection. The view
			// keeps its own copy, no wider than the text. `source` is what
			// the HTML gives as the address of the picture; `name` is its
			// text in the plain text and in the HTML's alt.
			status_t			InsertImage(const BBitmap* picture,
									const char* source,
									const char* name = NULL);
			// The pictures in the text now, in order. A picture asked for
			// is a copy, as large as it is shown, which the caller deletes.
			int32				CountImages() const;
			status_t			GetImageAt(int32 index, BString* source,
									BString* name = NULL,
									BBitmap** _picture = NULL) const;

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				Select(int32 startOffset, int32 endOffset);
	virtual	bool				CanEndLine(int32 offset);
	virtual	void				Copy(BClipboard* clipboard);
	virtual	void				Paste(BClipboard* clipboard);
	virtual	void				GetDragParameters(BMessage* drag,
									BBitmap** bitmap, BPoint* point,
									BHandler** handler);

protected:
	virtual	void				InsertText(const char* text, int32 length,
									int32 offset,
									const text_run_array* runs);
	virtual	void				DeleteText(int32 fromOffset, int32 toOffset);

private:
			struct Data;

			void				_Init();
			void				_Changed(bool modified = true);
			int32				_ParagraphStart(int32 offset) const;
			int32				_ParagraphEnd(int32 offset) const;
			int32				_LabelLength(int32 paragraph,
									rich_text_list* list = NULL,
									int32* number = NULL) const;
			bool				_ShowSpellingMenu(BPoint where);
			void				_DrawSpelling(BRect updateRect);
			void				_DrawHighlights(BRect updateRect);
			void				_DrawImages(BRect updateRect);
			int32				_ImageAt(int32 offset) const;
			int32				_FindImage(int32 from, int32* start,
									int32* end) const;
			bool				_ImageGroup(int32 offset, int32* start,
									int32* end) const;
			void				_PlainLook(int32 offset, BFont* font,
									rgb_color* color) const;
			void				_KeepImages(int32 start, int32 end,
									BMessage* kept) const;
			void				_RestoreImages(const BMessage* kept);
			void				_CheckImages(int32 start, int32 end);
			// Whether the plain text and its runs leave something out.
			bool				_IsRich(int32 start, int32 end) const;
			void				_AddClipData(BMessage* clip, int32 start,
									int32 end) const;
			status_t			_ReadRichText(const BMessage* clip,
									BString* text, text_run_array** runs);
			status_t			_AddImages(BMessage* message, int32 from,
									int32 to) const;
			void				_TakeImages(const BMessage* message,
									text_run_array* runs);
			void				_ResetUndo();

	virtual	void				_ReservedRichTextView1();
	virtual	void				_ReservedRichTextView2();
	virtual	void				_ReservedRichTextView3();
	virtual	void				_ReservedRichTextView4();

								BRichTextView(const BRichTextView&);
			BRichTextView&		operator=(const BRichTextView&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_RICH_TEXT_VIEW_H
