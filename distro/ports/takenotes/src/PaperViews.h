/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The buttons and labels that lie on the coloured paper of a note.
 */
#ifndef PAPER_VIEWS_H
#define PAPER_VIEWS_H


#include <Control.h>
#include <String.h>

#include <vector>


enum paper_glyph {
	kGlyphNone = 0,
	kGlyphPlus,
	kGlyphMore,
	kGlyphBold,
	kGlyphBell,
	kGlyphTag
};

void		draw_paper_glyph(BView* view, paper_glyph glyph, BRect frame,
				rgb_color ink);


// A flat button: a glyph, or a dot in a colour. BToolButton and BColorDots
// take their colours from the theme, so in the dark mode they would be white
// on yellow paper. This one takes them from the paper.
class PaperButton : public BControl {
public:
								PaperButton(const char* name,
									paper_glyph glyph, BMessage* message);
								PaperButton(const char* name, rgb_color dot,
									BMessage* message);

			void				SetPaper(rgb_color paper);
			rgb_color			Dot() const { return fDot; }

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				WindowActivated(bool active);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			paper_glyph			fGlyph;
			rgb_color			fDot;
			rgb_color			fPaper;
			bool				fHover;
			bool				fPressed;
};


struct PaperLabel {
	paper_glyph	glyph;
	BString		text;
	uint32		what;
		// sent to the window after a click, 0 for none
	bool		warning;
};


// The round labels under the text: the alarm, the tags, and a warning when
// the note cannot be saved. They go on to a next line when they do not fit.
class LabelsView : public BView {
public:
								LabelsView();

			void				SetLabels(
									const std::vector<PaperLabel>& labels);
			void				SetPaper(rgb_color paper);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				FrameResized(float width, float height);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	bool				HasHeightForWidth();
	virtual	void				GetHeightForWidth(float width, float* min,
									float* max, float* preferred);

private:
			// The frames for this width; returns the height.
			float				_Place(float width,
									std::vector<BRect>& frames) const;

			std::vector<PaperLabel> fLabels;
			rgb_color			fPaper;
};


#endif	// PAPER_VIEWS_H
