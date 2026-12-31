/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A BStringView that puts a long text on more lines, so all of it can be
 * read. A name of a file or folder has no place where a line has to end:
 * after a space or a slash when there is one, else anywhere.
 */
#ifndef WRAPPED_STRING_VIEW_H
#define WRAPPED_STRING_VIEW_H


#include <String.h>
#include <StringView.h>


class WrappedStringView : public BStringView {
public:
								WrappedStringView(const char* name,
									const char* text);

	virtual	void				FrameResized(float width, float height);

			// These hide the ones of BStringView, which has the lines.
			void				SetText(const char* text);
			const char*			Text() const { return fWhole; }

private:
			void				_Wrap(float width);

			BString				fWhole;
			float				fWidth;
};


#endif	// WRAPPED_STRING_VIEW_H
