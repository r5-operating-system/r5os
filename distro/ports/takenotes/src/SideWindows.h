/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small windows of a note: alarm, tags, link and colour.
 */
#ifndef SIDE_WINDOWS_H
#define SIDE_WINDOWS_H


#include <Messenger.h>
#include <String.h>
#include <Window.h>


class DateTimeView;

namespace BAppearanceKit {
	class BChromeView;
	class BColorPicker;
	class BTextField;
}


enum {
	kMsgSetAlarm = 'tnsa',
		// "alarm": int64, 0 for none
	kMsgSetTags = 'tnst',
		// "tag": string, three times
	kMsgSetLink = 'tnsl',
		// "address": string, "" for none
	kMsgSetPaper = 'tnsp'
		// "color": rgb_color
};


// Sits in front of its note, on glass.
class SideWindow : public BWindow {
public:
								SideWindow(BWindow* note, const char* title);

	virtual	void				Show();

protected:
			BAppearanceKit::BChromeView* Content() const
									{ return fContent; }
			void				Tell(BMessage& message);
			void				Place();
				// when the window is laid out

private:
			BAppearanceKit::BChromeView* fContent;
			BMessenger			fNote;
			BRect				fNoteFrame;
};


class AlarmWindow : public SideWindow {
public:
								AlarmWindow(BWindow* note, int64 alarm);
	virtual	void				MessageReceived(BMessage* message);

private:
			DateTimeView*		fWhen;
};


class TagsWindow : public SideWindow {
public:
								TagsWindow(BWindow* note,
									const BString* tags);
	virtual	void				MessageReceived(BMessage* message);

private:
			BAppearanceKit::BTextField* fTags[3];
			BString				fShown[3];
};


class LinkWindow : public SideWindow {
public:
								LinkWindow(BWindow* note,
									const char* address);
	virtual	void				MessageReceived(BMessage* message);

private:
			BAppearanceKit::BTextField* fAddress;
};


class ColorWindow : public SideWindow {
public:
								ColorWindow(BWindow* note, rgb_color color);
	virtual	void				MessageReceived(BMessage* message);

private:
			BAppearanceKit::BColorPicker* fPicker;
};


#endif	// SIDE_WINDOWS_H
