/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A screen in HDR (docs/design/HDR.md). app_server renders its ordinary picture as
 * always. For each screen in HDR a thread here turns what changed in it into what
 * the screen wants, in a buffer of its own, and has the display show that one.
 *
 * Without a screen in HDR there is nothing here but one number, Any().
 */
#ifndef HDR_SCREEN_H
#define HDR_SCREEN_H


#include <OS.h>
#include <Region.h>

#include <r5_display_outputs.h>


class HWInterface;


class HDRScreen {
public:
	// What the screen's interface knows of it.
	struct Setup {
		uint32						output;		// or R5_DISPLAY_MAIN_OUTPUT
		uint32						width;
		uint32						height;
		uint32						bytesPerRow;
		bigtime_t					period;		// of a refresh, 0: not known
		uint8						source[16];	// export of the ordinary picture
		uint64						ordinary;	// and its displayOffset
		r5_set_display_hdr_hook		setHDR;
		r5_set_display_hdr_white_hook setWhite;
		r5_display_flip_hook		flip;
		r5_display_flip_pending_hook flipPending;
	};

	// ordinary white without a choice of the person (BT.2408), in cd/m2, and the
	// least that Settings offers
	enum {
		kDefaultWhite = 203,
		kLeastWhite = 100
	};

	//	#pragma mark - the switch

	// Whether HDR can be switched on for this screen: the driver and the screen can,
	// and the settings of the graphics driver do not say gpu_hdr_desktop false.
	static	bool				CanSwitch(const HWInterface* screen,
									r5_display_hdr_info* light = NULL);
	// Only what the screen says of its light; no settings are read.
	static	void				GetLight(const HWInterface* screen,
									r5_display_hdr_info& light);
	// Whether it is to be on: what was last asked, or else the computer's settings.
	static	bool				Wanted(const HWInterface* screen);
	// The switch in Settings; it stays until app_server ends.
	static	void				Ask(const HWInterface* screen, bool on);

	//	#pragma mark - the screen, all windows locked

	// In HDR when this returns B_OK. "desktop" hears AS_R5_HDR_ENDED when it ended by
	// itself.
	static	status_t			Start(const HWInterface* screen,
									const Setup& setup, float white,
									port_id desktop);
	// An ordinary picture again. Nothing happens without a screen in HDR. An error: the
	// display would not go back, also not after some tries.
	static	status_t			Stop(const HWInterface* screen);
	static	bool				Exists(const HWInterface* screen);
	// Not one that ended by itself.
	static	bool				IsOn(const HWInterface* screen);
	static	void				Update(const HWInterface* screen, float white,
									port_id desktop);
	// Where programs write into the ordinary picture themselves (BDirectWindow).
	static	void				SetDirect(const HWInterface* screen,
									const BRegion& region);

	//	#pragma mark - what changed; any thread

	static	bool				Any()
									{ return atomic_get(&sCount) != 0; }
	// The ordinary picture of this screen changed there, in its own pixels.
	static	void				Damage(const HWInterface* screen, int32 left,
									int32 top, int32 right, int32 bottom);
	static	void				DamageAll();

private:
	struct Card;

								HDRScreen(const HWInterface* screen,
									const Setup& setup, float white,
									port_id desktop);
								~HDRScreen();

			status_t			_Start();
			status_t			_Quit();
			status_t			_Back();
			bool				_MakePicture(int32 index);
			bool				_Convert(int32 index, const BRegion& region,
									float white);
			bool				_WaitShown();
	static	status_t			_Entry(void* data);
			void				_Loop();
			void				_Works();
			void				_Failed(const char* why);
			status_t			_Show(bool hdr, uint32* depth);
			void				_Wake();

	static	HDRScreen*			_Find(const HWInterface* screen);

	static	int32				sCount;

			const HWInterface*	fScreen;
			char				fKey[64];	// of its monitor
			Setup				fSetup;
			Card*				fCard;
			thread_id			fThread;
			sem_id				fWakeSem;
			bool				fQuit;
			int32				fShown;		// which picture, 0 or 1
			BRegion				fMissed;	// what the hidden one does not have yet
			bigtime_t			fStarted;
			bool				fShows;		// the display may have a picture of this
			bool				fWorks;		// for 30 seconds
			bool				fMarked;	// counted in the file for the start

			// under the lock of the list
			BRegion				fDamage;
			BRegion				fDirect;
			float				fWhite;
			port_id				fDesktop;
			bool				fWaking;
			bool				fEnded;
};


#endif	// HDR_SCREEN_H
