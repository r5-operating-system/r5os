/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LEVEL_VIEW_H
#define LEVEL_VIEW_H


#include <String.h>
#include <View.h>

#include <OnScreenDisplay.h>


class BBitmap;


/*!	The level on the screen, as the owner approved it on 14 Dec 2026
	(docs/design/AIROS-G6-KEYS.md, "Level on the screen"): the icon, the
	bar and the value in one row. It follows the notifications' look
	(NotificationStyle): the R5 card and glass, or Haiku's panel and status
	bar while the controls are Haiku's own. It replaces air/OS's LevelView,
	whose meter and drawn icons R5 does not use.
*/
class LevelView : public BView {
public:
								LevelView();
	virtual						~LevelView();

			void				SetLevel(const BMessage* message);
			void				StyleChanged();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				GetPreferredSize(float* _width,
									float* _height);

private:
			const char*			_IconName() const;
			void				_UpdateIcon();
			float				_ValueWidth() const;

private:
			osd_level_kind		fKind;
			float				fLevel;
			bool				fMuted;
			int32				fSteps;
			BString				fValue;
			BString				fIconName;
			BBitmap*			fIcon;
};


#endif	// LEVEL_VIEW_H
