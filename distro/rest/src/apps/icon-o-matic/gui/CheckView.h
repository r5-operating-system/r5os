/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Check panel: the icon measured against the icon view rule while it is
 * drawn (docs/ICONS.md, "The icon view"). It only advises.
 */
#ifndef CHECK_VIEW_H
#define CHECK_VIEW_H


#include <View.h>

#include "Icon.h"
#include "IconCheck.h"


class BStringView;
class CheckMarkView;


class CheckView : public BView, public IconListener {
public:
								CheckView(const char* name);
	virtual						~CheckView();

	// BView interface
	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				Show();

	// IconListener interface
	virtual	void				AreaInvalidated(const BRect& area);

	// CheckView
			void				SetIcon(Icon* icon);

private:
			enum {
				ROW_OUTLINE = 0,
				ROW_SHADOW,
				ROW_STRENGTH,
				ROW_PURE,
				ROW_AXES,
				ROW_SIZE,

				ROW_COUNT
			};

			void				_CheckSoon();
			void				_Check();
			void				_SetRow(int32 row, icon_check_mark mark,
									const char* value);
			void				_SetPercent(int32 row, icon_check_mark mark,
									float share);

			Icon*				fIcon;
			bool				fCheckPending;
			CheckMarkView*		fMarks[ROW_COUNT];
			BStringView*		fValues[ROW_COUNT];
};


#endif	// CHECK_VIEW_H
