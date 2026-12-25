/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * BWebContentView backed by libr5servo.so loaded via dlopen().
 * If libr5servo.so is missing or fails to start, draws a clear error message.
 *
 * Servo runs once per process on its own engine thread (ServoEngine in
 * ServoContentView.cpp); every window of the process shares it. A view
 * talks to it with messages and draws the frames it gets back.
 */
#ifndef AOMI_SERVO_CONTENT_VIEW_H
#define AOMI_SERVO_CONTENT_VIEW_H


#include "WebContentView.h"

#include <Message.h>


struct ServoTab;
class PageOverlayBar;


status_t						aomi_servo_start();
// After the last window closed: Servo writes its profile and stops.
void							aomi_servo_shutdown();
bool							aomi_servo_available();
const char*						aomi_servo_error();
const char*						aomi_servo_gl_info();
const char*						aomi_servo_last_protocol();
// The versions libr5servo.so was built with; "unknown" for a library older
// than r5servo 0.9.0-1, or before aomi_servo_start().
enum {
	AOMI_ENGINE_SERVO			= 0,
	AOMI_ENGINE_SPIDERMONKEY	= 1,
	AOMI_ENGINE_WEBRENDER		= 2
};
const char*						aomi_servo_engine_version(int32 part);
void							aomi_log_add(const char* line);
// Since 13 Dec 2026. The content blocker's rules for every page of this
// process (lists in the Adblock Plus syntax, one after the other); NULL
// turns it off. Any thread. The number of rules used, below 0 when the
// library cannot block.
int32							aomi_servo_set_content_filter(
									const char* rules);
// The person's own scripts ("source" strings, run at the start of every page
// loaded afterwards); an empty message removes them. Any thread.
void							aomi_servo_set_user_scripts(
									const BMessage& sources);
BString							aomi_log_dump_text();
void							aomi_log_dump_json(BString* out);


class BServoContentView : public BWebContentView {
public:
								// adoptTab: an engine Servo made for a page
								// (window.open()); NULL for a new tab.
								BServoContentView(const char* name,
									BWebSession* session,
									void* adoptTab = NULL);
	virtual						~BServoContentView();

	virtual	void				AttachedToWindow();
	virtual	void				Show();
	virtual	void				Hide();
	virtual	void				WindowActivated(bool active);
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MakeFocus(bool focused);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				KeyUp(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);

	virtual	status_t			LoadURL(const char* url);
	virtual	status_t			LoadHTML(const char* html,
									const char* baseURL);
	virtual	status_t			Reload(bool bypassCache);
	virtual	status_t			StopLoading();
	virtual	status_t			GoBack();
	virtual	status_t			GoForward();
	virtual	status_t			GetBackList(BMessage* items);
	virtual	status_t			GetForwardList(BMessage* items);
	virtual	status_t			URL(BString* url) const;
	virtual	status_t			Title(BString* title) const;
	virtual	status_t			SetZoom(float factor, bool textOnly);
	virtual	status_t			Find(const char* text, bool forward,
									bool matchCase);
	virtual	status_t			SavePage(const char* path);
	virtual	status_t			ViewSource();
	virtual	status_t			Print();
	virtual	status_t			Protocol(BString* protocol) const;
	virtual	status_t			Cancel(int32 id);
	virtual	status_t			Open(int32 id);
	virtual	status_t			ShowInTracker(int32 id);
	virtual	status_t			SetColorScheme(bool dark);
	virtual	status_t			SetScale(float scale);
	virtual	status_t			AnswerControl(int64 control, bool accept);
	virtual	status_t			UpdateScreen();
	virtual	status_t			GetScreenshot(BBitmap** bitmap);
	virtual	status_t			GetConsole(BMessage* lines);

private:
			void				_ApplyLook();
			int32				_ToPixels(float length) const;
			BRect				_ToPixels(BRect rect) const;
			void				_SendSize();
			void				_ScaleChanged();
			status_t			_Start(const char* document, bool isHTML);
			void				_Call(int32 op, const char* text = NULL,
									float value = 0, bool on = false,
									int32 width = 0, int32 height = 0);
			void				_Input(const BMessage* event, BPoint where);
			void				_OnScroll(const char* text);
			void				_ScrollBarMoved();
			void				_EndScrollBarDrag();
			void				_OnEvent(BMessage* event);
			void				_AskControl(int32 kind, const char* text,
									BPoint where, int64 control);
			status_t			_Report(uint32 what, const char* url,
									const char* text, float progress,
									int32 a, int32 b, int32 c);
			status_t			_FillHistory(BMessage* items,
									bool forward) const;
	static	ServoTab*			_TabIn(BView* view,
									const BServoContentView* except);

			ServoTab*			fTab;
			bool				fAdopted;
			BString				fError;
			BString				fProtocol;
			BString				fCurrentURL;
			BString				fCurrentTitle;
			bool				fLoading;
			// Diagnostics (R5_SERVO_DEBUG): first frame and first draw.
			bool				fSawFrame;
			bool				fSawDraw;
			BPoint				fLastMouse;
			bool				fHasPending;
			bool				fPendingHTML;
			BString				fPendingDocument;
			bool				fDark;
			float				fScale;
			// Screen pixels in one pixel of the view (Scale in Settings):
			// Servo works in screen pixels, the view in its own.
			float				fPixels;
			// The page's console lines (GetConsole()), the newest last.
			BMessage			fConsole;
			int32				fConsoleCount;
			// Servo draws no scroll bars (servo/servo#41341). These float
			// over the page and follow R5_EV_SCROLL (r5servo 0.9.0-5); an
			// older library sends none, so they are never drawn.
			PageOverlayBar*		fVScroll;
			PageOverlayBar*		fHScroll;

	friend class PageOverlayBar;
};


#endif
