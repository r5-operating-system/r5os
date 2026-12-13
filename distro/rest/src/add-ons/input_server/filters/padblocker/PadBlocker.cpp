/*
 * R5 Operating System modifications in this file are MIT. They are wrapped
 * in SPDX-Snippet markers. The notice below still covers the original work.
 */
/*
 Touchpad sensitivity filter
 Most windows/mac/etc laptops have a sensitivity filter/mechanism
 which protects the user from accidently rubbing the
 touchpad while typing and thus deleting text or moving
 the cursor to a new insertion point. I've been grousing
 about this to myself for months, and finally decided to
 write something for BeOS which other people might benefit
 from.

 Just an input_server add_on. I wrote it in < hour. Works on
 my inspiron 3500, but I imagine it would work fine on any BeOS
 machine. Not that desktops would benefit. Compiled under 4.5.2

 Do what you want with it. Enjoy.

 --Shamyl Zakariya
 --March 22 2000
 --zakariya@earthlink.net

 Note:
 reads Touchpad_settings file in home/config/settings .
 padblocker_threshold value represents the delay between the last
 B_KEY_UP message and when the filter will allow
 a B_MOUSE_DOWN message. Eg, if less than _threshold has
 transpired between a B_KEY_DOWN and a B_MOUSE_DOWN, the mouse
 down event will be skipped, cast into oblivion.

 Kudos to the people at Be for making this kind of thing
 so damnably easy to do. Bravo!

 And a hearty thanks to Magnus Landahl for his superb
 debug console, without which I wouldn't have ever known if
 this damn thing worked at all.

*/


#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <input/touchpad_settings.h>
#include <Debug.h>
#include <List.h>
#include <Message.h>
#include <OS.h>
#include <StorageKit.h>

#include <add-ons/input_server/InputServerDevice.h>
#include <add-ons/input_server/InputServerFilter.h>

#if DEBUG
#	define LOG(text...) PRINT((text))
#else
#	define LOG(text...)
#endif

//#define Z_DEBUG 1


#if Z_DEBUG
#include <BeDC.h>
#endif

extern "C" _EXPORT BInputServerFilter* instantiate_input_filter();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// input_server's (InputServer.cpp, #5195): the pad blocker threshold of
// the person on screen in milliseconds, else uid 0's; 0 is off. It follows
// the person and the Input preference without a restart.
extern "C" int32 _r5_input_server_padblocker_threshold();
// SPDX-SnippetEnd


class PadBlocker : public BInputServerFilter
{
	public:
		PadBlocker();
		virtual ~PadBlocker();
		virtual	filter_result Filter(BMessage *message, BList *outList);

	private:
		bigtime_t 			_lastKeyUp; //timestamp of last B_KEY_DOWN
		bigtime_t 			_threshold;
		status_t			GetSettingsPath(BPath& path);
};


status_t
PadBlocker::GetSettingsPath(BPath &path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status < B_OK)
		return status;

	return path.Append(TOUCHPAD_SETTINGS_FILE);
}


PadBlocker::PadBlocker()
{
	_lastKeyUp = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The threshold is read at every touchpad click from input_server: the
	// one of the person on screen (#5195), not uid 0's file at start.
	_threshold = 0;
// SPDX-SnippetEnd
}


PadBlocker::~PadBlocker()
{
}


filter_result PadBlocker::Filter(BMessage *message, BList *outList)
{
	filter_result res = B_DISPATCH_MESSAGE;

	switch (message->what)
	{
		case B_KEY_UP: case B_KEY_DOWN:
		{
			if (!message->HasInt32("be:key_repeat"))
				_lastKeyUp = system_time();	//update timestamp
			break;
		}

		case B_MOUSE_DOWN:
		{
			int32 device;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			_threshold = (bigtime_t)_r5_input_server_padblocker_threshold()
				* 1000;
// SPDX-SnippetEnd
			// do nothing if disabled
			if (_threshold == 0)
				break;

			// only block touchpad devices
			if (message->FindInt32("be:device_subtype", &device) != B_OK
				|| device != B_TOUCHPAD_POINTING_DEVICE)
				break;

			bigtime_t now = system_time();
			// if less than the threshold has passed, tell input server
			// to ignore this message
			if ((now - _lastKeyUp) < _threshold) res = B_SKIP_MESSAGE;
			break;
		}

		default:
		{
			//we don't want to mess with anybody else
			break;
		}
	}

	#if Z_DEBUG
	if (res == B_SKIP_MESSAGE)
	{
		BeDC dc("PadBlocker");
		dc.SendMessage("Skipping mouse down event");
	}
	#endif

	return (res);
}


//*************************************************************************
//Exported instantiator

BInputServerFilter* instantiate_input_filter()
{
	return new (std::nothrow) PadBlocker();
}
