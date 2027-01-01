/*
 * Copyright 2010, Stephan Aßmus <superstippi@gmx.de>.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef DURATION_VIEW_H
#define DURATION_VIEW_H


#include <String.h>
#include <StringView.h>


class DurationView : public BStringView {
public:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
								DurationView(const char* name, uint32 mode);
	virtual	void				Draw(BRect updateRect);
// SPDX-SnippetEnd

	// BStringView interface
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();

			bigtime_t			TimeDuration();

	// DurationView
			void				Update(bigtime_t position, bigtime_t duration);

			enum {
				kTimeElapsed = 0,
				kTimeToFinish,
				kDuration,

				kLastMode
			};

			void				SetMode(uint32 mode);
			uint32				Mode() const
									{ return fMode; }

			void				SetSymbolScale(float scale);

private:
			void				_Update();
			void				_GenerateString(bigtime_t duration);

private:
			uint32				fMode;
			bigtime_t			fPosition;
			bigtime_t			fDuration;
			bigtime_t			fDisplayDuration;
};


#endif	// DURATION_VIEW_H
