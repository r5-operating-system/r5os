/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * A second (third, ...) screen of the desktop (docs/DISPLAY-CORE.md, step 4).
 *
 * It is a HWInterface so that ScreenManager, Screen and VirtualScreen treat
 * it as Haiku intends a screen to be treated: its own id, mode, frame and
 * monitor info. It does not draw by itself. The main screen's interface owns
 * the one drawing buffer of the whole desktop and copies into this
 * interface's front buffer (HWInterface::R5SetOutputs()).
 *
 * The kinds of output:
 * - the test output (`multi_screen_test_output <w>x<h>`): its front buffer
 *   is memory; it writes a PPM of what it shows to
 *   /tmp/r5-screen-<id>.ppm, so a QEMU run can check it;
 * - a display head of the GPU (round 10): its front buffer is the buffer
 *   the head scans out (DCN step 3), from the accelerant's
 *   r5_display_outputs.h hooks. It follows hot plug: a poll of the
 *   accelerant's generation every 500 ms hands a change to
 *   HWInterface::_NotifyScreenChanged(), Haiku's ScreenChanged path.
 */
#ifndef R5_OUTPUT_HW_INTERFACE_H
#define R5_OUTPUT_HW_INTERFACE_H


#include "GPUCopy.h"
#include "HWInterface.h"

#include <r5_display_outputs.h>
#include <Locker.h>

#include <vector>


class AccelerantBuffer;
class MallocBuffer;


class R5OutputHWInterface : public HWInterface {
public:
								R5OutputHWInterface(uint32 width,
									uint32 height, const char* name);
	virtual						~R5OutputHWInterface();

	virtual	status_t			Initialize();
	virtual	status_t			Shutdown();

	virtual	status_t			SetMode(const display_mode& mode);
	virtual	void				GetMode(display_mode* mode);

	virtual status_t			GetDeviceInfo(accelerant_device_info* info);
	virtual status_t			GetModeList(display_mode** _modeList,
									uint32* _count);
	virtual status_t			GetPixelClockLimits(display_mode* mode,
									uint32* _low, uint32* _high);
	virtual status_t			GetTimingConstraints(
									display_timing_constraints* constraints);
	virtual status_t			ProposeMode(display_mode* candidate,
									const display_mode* low,
									const display_mode* high);
	virtual status_t			GetPreferredMode(display_mode* mode);
	virtual status_t			GetMonitorInfo(monitor_info* info);

	virtual sem_id				RetraceSemaphore();
	virtual status_t			WaitForRetrace(
									bigtime_t timeout = B_INFINITE_TIMEOUT);

	virtual status_t			SetDPMSMode(uint32 state);
	virtual uint32				DPMSMode();
	virtual uint32				DPMSCapabilities();

	virtual status_t			SetBrightness(float brightness);
	virtual status_t			GetBrightness(float* brightness);

	virtual	RenderingBuffer*	FrontBuffer() const;
	virtual	RenderingBuffer*	BackBuffer() const;
	virtual	bool				IsDoubleBuffered() const;

			void				SetScreenID(int32 id) { fScreenID = id; }
			// #3003: the screen of a computer without one, no test output
			void				SetNoPictures() { fPictures = false; }

	// Round 10: a display head of the accelerant of the main interface.
								R5OutputHWInterface(HWInterface* main,
									uint32 index);
	virtual	bool				R5IsConnected() const;
	virtual	void				R5MonitorKey(char* key, size_t size) const;
	virtual	int32				R5BuiltIn() const;
	virtual	status_t			R5GetHDR(r5_display_hdr_info* info) const;
	virtual	status_t			R5StartHDR(float white, port_id desktop);
	// Whether app_server's own buffer is on this screen, which R5StartHDR()
	// needs. SetMode() makes it when HDR is wanted.
			bool				R5HasScanout() const;
	// #5609: for the hardware pointer's place on this screen
	virtual	int32				R5HeadIndex() const
									{ return fHardware ? (int32)fIndex : -1; }
			bool				IsHardware() const { return fHardware; }
	// GPU performance round 1, A3 (gpu_multi_scanout): the GPU buffer this
	// head shows and app_server draws into, and a number that changes with
	// it. False when the head shows the accelerant's own buffer.
			bool				R5Scanout(GPUCopy::Scanout* scanout,
									uint32* generation) const;
	// #5633, 17: a token of that buffer, while it is still the one of
	// generation.
			bool				R5ExportScanout(uint32 generation,
									uint8 token[16]) const;

private:
	static	status_t			_DumpThread(void* data);
			void				_Dump();
	static	status_t			_PollThread(void* data);
			void				_Poll();
			void				_FreeRetiredScanouts();
			bool				_ReadInfo();
			bool				_ReadPlace();
			bool				_StillShown() const;
			bool				_IsListed(const display_mode& mode) const;


			MallocBuffer*		fFront;
			display_mode		fMode;
			char				fName[48];
			int32				fScreenID;
			thread_id			fDumpThread;
			bool				fPictures;
			sem_id				fQuitSem;
			bool				fHardware;
			uint32				fIndex;
			r5_get_display_output_hook fGetOutput;
			r5_get_display_hdr_hook fGetHDR;
			r5_set_display_output_mode_hook fSetOutputMode;
			r5_set_display_hdr_hook fSetHDR;
			r5_set_display_hdr_white_hook fSetHDRWhite;
			r5_display_output_off_hook fOutputOff;
			r5_display_outputs_generation_hook fGeneration;
			r5_display_output_info fInfo;
	mutable	BLocker				fInfoLock;
				// fInfo: the poll thread writes it, the Desktop reads it
			uint32				fLastGeneration;
			bigtime_t			fSettingsTime;
			struct place_setting {
				bool			placed;
				int32			x;
				int32			y;
				char			main[64];
			};
			place_setting		fPlace;
			AccelerantBuffer*	fHardwareFront;
			AccelerantBuffer*	fRetiredFront;
				// round 11: the front before the last mode change, freed one
				// change later (the main interface may still hold it until
				// VirtualScreen::UpdateFrame() runs)
			// A3: the GPU buffer under fHardwareFront (handle 0: the
			// accelerant's own buffer), and the ones before it. #5633, 17:
			// those go one mode change later, and only once the display
			// reads the buffer that took their place.
			GPUCopy::Scanout	fScanout;
			std::vector<GPUCopy::Scanout> fRetiredScanouts;
			uint32				fScanGeneration;
			r5_display_flip_hook fFlip;
			r5_display_flip_pending_hook fFlipPending;
			bool				fActive;
			thread_id			fPollThread;
};


// The step 4 switches, from /boot/system/settings/kernel/drivers/radeon_hd (the
// file the compositor and boot-next use).
bool r5_multi_screen_enabled();
bool r5_multi_screen_test_output(uint32* width, uint32* height);
// Round 10: where the user put the screen of monitor key on the Display
// page, relative to the main screen's top left (multi_screen_place <key>
// <x> <y>); false when it was never placed.
bool r5_multi_screen_place(const char* key, int32* x, int32* y);
// The monitor key of the chosen main screen (multi_screen_main).
bool r5_multi_screen_main(char* key, size_t size);
// Whether Settings, Display switched HDR on for the screen of that monitor key
// (screen_hdr <key>).
bool r5_screen_hdr_stored(const char* key);
// Round 10: the settings file's change time, so a new placement is seen.
bigtime_t r5_multi_screen_settings_time();


#endif	// R5_OUTPUT_HW_INTERFACE_H
