/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Cast Kit in libr5media.so: play a film, a song or a picture on a TV in
 * the home network (docs/LIBR5.md, "Cast Kit"; docs/design/CHROMECAST.md).
 *
 * The TV fetches the file itself. cast_server hands it out, as the person who
 * is signed in, and only while the TV plays it. One TV at a time plays for one
 * person.
 */
#ifndef _CAST_KIT_H
#define _CAST_KIT_H


#include <Entry.h>
#include <Messenger.h>
#include <ObjectList.h>
#include <String.h>


class BInvoker;
class BMessage;
class BWindow;


// The kind that a TV knows this file by ("video/mp4"). B_NOT_SUPPORTED when no
// TV plays such a file. B_OK is no promise: what is inside the file may still
// be something that this TV does not know.
status_t r5_cast_get_type(const entry_ref& ref, BString* type);


namespace BCastKit {


class BCastDevice {
public:
								BCastDevice();
	explicit					BCastDevice(const BMessage& archive);
	virtual						~BCastDevice();

			status_t			InitCheck() const;
			status_t			Archive(BMessage* archive) const;

			// Stays the same when the name or the address changes.
			const char*			ID() const;
			// "Living room TV", as people named it.
			const char*			Name() const;
			// "Chromecast Ultra"
			const char*			Model() const;
			const char*			Address() const;
			uint16				Port() const;
			// False: it only has sound.
			bool				HasDisplay() const;

			void				SetTo(const char* id, const char* name,
									const char* model, const char* address,
									uint16 port, bool hasDisplay);

private:
	virtual	void				_ReservedCastDevice1();
	virtual	void				_ReservedCastDevice2();

			BString				fID;
			BString				fName;
			BString				fModel;
			BString				fAddress;
			uint16				fPort;
			bool				fHasDisplay;
			uint32				_reserved[2];
};


// Finds the devices in the home network.
class BCastRoster {
public:
								BCastRoster();
	virtual						~BCastRoster();

			// Asks the network, and waits "timeout" for the answers: call it
			// from a thread of its own. A device that was found before and is
			// silent now stays, for a device may miss a question.
			status_t			Update(bigtime_t timeout = 1500000);

			int32				CountDevices() const;
			// Alphabetical by name.
			const BCastDevice*	DeviceAt(int32 index) const;

private:
	virtual	void				_ReservedCastRoster1();
	virtual	void				_ReservedCastRoster2();

								BCastRoster(const BCastRoster&);
			BCastRoster&		operator=(const BCastRoster&);

			void				_Add(const BCastDevice& device);

			BObjectList<BCastDevice, true> fDevices;
			uint32				_reserved[2];
};


enum cast_state {
	B_CAST_STOPPED		= 0,	// by a person, here or at the TV
	B_CAST_CONNECTING	= 1,
	B_CAST_LOADING		= 2,	// the TV fetches it, or waits for more
	B_CAST_PLAYING		= 3,
	B_CAST_PAUSED		= 4,
	B_CAST_FINISHED		= 5,	// played to the end
	B_CAST_FAILED		= 6		// Failure() says why
};

enum cast_failure {
	B_CAST_NO_FAILURE	= 0,
	B_CAST_UNREACHABLE	= 1,	// no connection, or not any more
	B_CAST_NOT_PLAYABLE	= 2,	// the TV can't play this file
	B_CAST_TAKEN		= 3		// something else plays on the TV now
};


// What the TV plays. A program that watches gets it as a message with this
// "what", at each change and once a second while the TV plays.
const uint32 B_CAST_STATUS_CHANGED = 'r5Cs';


class BCastStatus {
public:
								BCastStatus();
	explicit					BCastStatus(const BMessage& message);
	virtual						~BCastStatus();

			// The number that BCastPlayer::Load() gave. Another number:
			// another program or window has the TV now.
			int32				Session() const;
			cast_state			State() const;
			cast_failure		Failure() const;
			// Connecting, loading, playing or paused.
			bool				IsActive() const;

			// In microseconds. Duration() is 0 when it is not known.
			bigtime_t			Position() const;
			bigtime_t			Duration() const;
			// 0 to 1
			float				Volume() const;
			bool				IsMuted() const;

			const char*			DeviceName() const;
			const char*			Title() const;
			// False until the TV has told its volume.
			bool				HasVolume() const;
			// A picture has no position and no pause.
			bool				IsPicture() const;

private:
	virtual	void				_ReservedCastStatus1();
	virtual	void				_ReservedCastStatus2();

			int32				fSession;
			cast_state			fState;
			cast_failure		fFailure;
			bigtime_t			fPosition;
			bigtime_t			fDuration;
			float				fVolume;
			bool				fMuted;
			BString				fDeviceName;
			BString				fTitle;
			bool				fIsPicture;
			bool				fHasVolume;
			uint32				_reserved[2];
};


// The TV as a player, in the shape of BSoundPlayer: Load() it, and then
// control it. An object holds nothing of its own, so any program of this person
// can make one, to show or stop what another program started.
// Load() and GetStatus() wait for cast_server. The others only send, and the
// new status comes to who watches.
class BCastPlayer {
public:
								BCastPlayer();
	virtual						~BCastPlayer();

			// Plays the file from "position". cast_server starts when it does
			// not run. B_NOT_SUPPORTED: see r5_cast_get_type(). B_OK says that
			// it is on its way; whether it plays comes as a status.
			status_t			Load(const BCastDevice& device,
									const entry_ref& ref,
									bigtime_t position = 0,
									int32* _session = NULL);

			status_t			Play();
			status_t			Pause();
			status_t			SeekTo(bigtime_t position);
			status_t			SetVolume(float volume);
			status_t			SetMuted(bool muted);
			status_t			Stop();

			// B_NAME_NOT_FOUND: no TV plays. "timeout" is for each of the two
			// questions that this takes; a menu gives a short one.
			status_t			GetStatus(BCastStatus* status,
									bigtime_t timeout = 3000000);

			// The target gets B_CAST_STATUS_CHANGED until cast_server quits,
			// which it does some seconds after the TV is done.
			status_t			StartWatching(const BMessenger& target);
			status_t			StopWatching(const BMessenger& target);

private:
	virtual	void				_ReservedCastPlayer1();
	virtual	void				_ReservedCastPlayer2();

								BCastPlayer(const BCastPlayer&);
			BCastPlayer&		operator=(const BCastPlayer&);

			status_t			_Post(BMessage& request);
			status_t			_Call(BMessage& request, BMessage& reply,
									bigtime_t timeout);

			uint32				_reserved[4];
};


// The window "Play on", in the shape of BAlert: a person chooses where a file
// plays. It searches while it is open.
// The answer has "status" (int32): B_OK, or B_CANCELED when the window was
// closed. With B_OK there is "device" (BMessage, for BCastDevice), or no
// "device" for this computer.
// The caller owns the request, also after Go(BInvoker*). The destructor closes
// the window, and no message comes after that.
class BCastRequest {
public:
			// "currentDevice" is the ID() of the device that plays now, or
			// NULL for this computer.
								BCastRequest(const entry_ref& ref,
									const char* currentDevice = NULL);
								~BCastRequest();

			status_t			InitCheck() const;

			// Waits for the answer. Not from the thread of a window.
			status_t			Go(BMessage* answer = NULL);
			// Returns at once. The request takes the invoker in every case; it
			// is deleted at once when this fails (B_BUSY: the window is open
			// already, and comes to the front).
			status_t			Go(BInvoker* invoker);

			// Opens over this window, not in the middle of the screen.
			void				SetParent(BWindow* parent);
			void				Cancel();

private:
								BCastRequest(const BCastRequest&);
			BCastRequest&		operator=(const BCastRequest&);

			entry_ref			fRef;
			BString				fCurrent;
			BRect				fParent;
			BMessenger			fWindow;
			thread_id			fThread;
			uint32				_reserved[4];
};


} // namespace BCastKit


#endif	// _CAST_KIT_H
