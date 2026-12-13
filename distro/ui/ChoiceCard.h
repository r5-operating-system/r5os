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
#ifndef _CHOICE_CARD_H
#define _CHOICE_CARD_H


#include <Control.h>
#include <Size.h>
#include <String.h>


class BBitmap;


namespace BAppearanceKit {


/*!	A card that is one choice of several, shaped like BRadioButton: the
	cards that share a parent form one group, and turning one on turns the
	others off. The label is the card's title; a summary, an icon, the
	radio marker, one tag beside the title and a usage bar are optional.
	SetEnabled(false) draws the card gray and it cannot be chosen.
	docs/LIBR5.md, "Choice cards"; docs/APPEARANCE-KIT.md.
*/
class BChoiceCard : public BControl {
public:
								BChoiceCard(const char* name,
									const char* title,
									const char* summary = NULL,
									BMessage* message = NULL);
								BChoiceCard(BMessage* archive);
	virtual						~BChoiceCard();

	static	BArchivable*		Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

			void				SetSummary(const char* summary);
			const char*			Summary() const;
			// The BControl call, as BButton's: BControl keeps the icon and
			// its gray copy; the card draws it 1:1 at the left.
	virtual	status_t			SetIcon(const BBitmap* icon, uint32 flags = 0);
			void				SetShowsMarker(bool marker);
			bool				ShowsMarker() const;
			void				SetTag(const char* tag);
			const char*			Tag() const;
			void				SetUsage(float systemFraction,
									float usedFraction);
			void				ClearUsage();

	virtual	void				SetValue(int32 value);
	virtual	void				SetLabel(const char* label);
	virtual	void				SetEnabled(bool enabled);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				FrameResized(float width, float height);
	virtual	void				GetPreferredSize(float* width, float* height);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	bool				HasHeightForWidth();
	virtual	void				GetHeightForWidth(float width, float* min,
									float* max, float* preferred);

			// A tall card of a choice between a few large options (the
			// welcome screen's Try R5 and Install R5): the icon 1:1 in the
			// middle, the title centred under it, the marker in its own
			// corner; no tag or usage bar. Added 7 Dec 2026. Since 8 Dec
			// 2026 (the recovery app) a "\n" in the title breaks it into
			// two lines, and a summary is drawn centred under the title;
			// a card without a summary looks as before.
			void				SetIconAbove(bool above);
			bool				IconAbove() const;

			// A picture across the top of the card (the Theme page's
			// themes): the bitmap is copied and scaled to the card's width,
			// keeping its shape; the title and the summary sit left under
			// it, one line each. NULL turns it off. It wins over the icon,
			// the marker, SetIconAbove(), the tag and the usage bar.
			// Added 9 Dec 2026.
			void				SetPicture(const BBitmap* picture);
			const BBitmap*		Picture() const;

			// A small round delete badge in the top right corner: a click
			// on it, or Delete on the focused card, sends this message to
			// the target instead of choosing the card. The card owns the
			// message, as SetMessage(); NULL removes the badge.
			// CornerFrame() is where it is drawn, or an invalid BRect.
			// Added 9 Dec 2026.
			void				SetCornerAction(BMessage* message);
			BMessage*			CornerAction() const;
			BRect				CornerFrame() const;

			// A dashed border instead of the solid one (4 on, 3 off; the
			// corners solid), for a card that adds something rather than
			// being one of the choices: the Theme page's "Save as theme…".
			// The chosen and focus rings stay solid. Added 9 Dec 2026.
			void				SetDashedBorder(bool dashed);
			bool				DashedBorder() const;

			// A card of BCardStrip (BCardStrip::AddCard(), the Wallpaper
			// page): the picture of SetPicture() kept in shape at the left
			// in a box of pictureSize, the title bold and the summary in
			// the small font beside it, one line each; chosen, it is filled
			// lightly with the accent and ringed in it, in the keyboard
			// navigation color while it or its parent has the focus. It is
			// drawn by the same routine as an item of BCardStrip, so the
			// two look the same. An empty size turns it off. It wins over
			// the other layouts. Added 13 Dec 2026 (#4996).
			void				SetPictureBeside(BSize pictureSize);
			BSize				PictureBeside() const;

private:
			struct Data;

			void				_Init();
			float				_HeightFor(float width);
			void				_Choose();

	virtual	void				_ReservedChoiceCard1();
	virtual	void				_ReservedChoiceCard2();
	virtual	void				_ReservedChoiceCard3();
	virtual	void				_ReservedChoiceCard4();

								BChoiceCard(const BChoiceCard&);
			BChoiceCard&		operator=(const BChoiceCard&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _CHOICE_CARD_H
