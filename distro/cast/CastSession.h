/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_CAST_SESSION_H
#define R5_CAST_SESSION_H


#include <CastKit.h>
#include <Locker.h>
#include <Message.h>
#include <Messenger.h>
#include <ObjectList.h>
#include <String.h>

#include "CastFileServer.h"


class CastSocket;


// What the TV has to play.
struct CastFile {
								CastFile();
								~CastFile();

			int					file;		// closed by the destructor
			BString				type;
			BString				title;
			bigtime_t			position;
			int32				session;
};


// Sent to the owner when GetStatus() has something new. It carries nothing, so
// it does not matter who sends it.
static const uint32 kMsgSessionChanged = 'csCh';


// One connection with one TV (docs/design/CHROMECAST.md, "How A works"). A
// thread of its own does all the work. The other calls only leave a request for
// it, so they return at once, from any thread.
class CastSession {
public:
								CastSession(const BCastKit::BCastDevice& device,
									const std::string& picture,
									const BMessenger& owner);
	// Ends the thread, and waits for it.
								~CastSession();

			status_t			Start(CastFile* file);

			const BCastKit::BCastDevice& Device() const;

	// Both take the file.
			void				Load(CastFile* file);
			void				Post(uint32 what);
			void				Post(BMessage* request);

	// Ends it: the TV stops, and goes back to its own screen.
			void				Stop();
	// The thread is done.
			bool				IsGone();
	// The connection works, so another file can follow.
			bool				CanLoad();

			void				GetStatus(BMessage* status);

private:
	enum step {
		kStepLaunch,		// waits for the player on the TV
		kStepPicture,		// waits for the pebble
		kStepShow,			// the pebble is there
		kStepLoad,			// waits for the film
		kStepFilm,			// the film is there
		kStepDone			// over; waits for another file
	};

	static	status_t			_ThreadEntry(void* self);
			void				_Run();
			status_t			_Connect();
			void				_Talk();
			void				_Hang();
			void				_CheckTime();

			void				_HandleRequests();
			void				_HandleRequest(BMessage* request);
			bool				_Receive();
			void				_HandleMessage(const char* source,
									const char* space, const char* text);
			void				_HandleReceiverStatus(const BMessage& message);
			void				_HandleMediaStatus(const BMessage& message);
			void				_HandleMediaEntry(const BMessage& entry,
									int32 requestID);
			void				_HandleLoadFailed(int32 requestID,
									bool cancelled);

			void				_SendPicture();
			void				_SendFile();
			void				_SendMediaCommand(const char* type,
									bigtime_t position = -1);
			void				_SendSimple(const char* destination,
									const char* space, const char* type,
									int32 requestID = 0);
			void				_Send(const char* destination,
									const char* space, const BString& text);

			void				_SetState(BCastKit::cast_state state,
									BCastKit::cast_failure failure
										= BCastKit::B_CAST_NO_FAILURE);
			void				_SetPosition(bigtime_t position);
			void				_Changed();
			bigtime_t			_Position() const;

			BCastKit::BCastDevice fDevice;
			std::string			fPicture;
			BMessenger			fOwner;
			thread_id			fThread;
			int32				fStopping;
			int32				fGone;

	// Only the thread uses these.
			CastSocket*			fSocket;
			CastFileServer		fFiles;
			std::string			fReceived;
			CastFile*			fFile;
			step				fStep;
			bigtime_t			fStepEnd;
			bigtime_t			fLastHeard;
			bigtime_t			fLastPing;
			int32				fRequestID;
			int32				fLoadRequest;
			int32				fVolumeRequest;
			bigtime_t			fVolumeEnd;
			BString				fTransport;
			BString				fReceiverSession;
			bool				fPictureShown;
			int32				fPictureMedia;
			int32				fMedia;
			bool				fLost;

	// fLock guards these.
			BLocker				fLock;
			BObjectList<BMessage, true> fRequests;
			CastFile*			fNextFile;
			int32				fSessionID;
			bool				fIsPicture;
			BCastKit::cast_state fState;
			BCastKit::cast_failure fFailure;
			bigtime_t			fPosition;
			bigtime_t			fPositionAt;
			bigtime_t			fDuration;
			float				fVolume;
			bool				fMuted;
			bool				fVolumeKnown;
			BString				fTitle;
};


#endif	// R5_CAST_SESSION_H
