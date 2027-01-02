/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * A second screen of the desktop (docs/DISPLAY-CORE.md, step 4). See the
 * header. The mode helpers follow Haiku's own: the display_mode fields as
 * AccelerantHWInterface fills them, monitor_info as edid_decode() fills it.
 */


#include "R5OutputHWInterface.h"

#include <fcntl.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

#include <Autolock.h>
#include <FindDirectory.h>
#include <driver_settings.h>

#include <sys/stat.h>

#include <edid.h>

#include "AccelerantBuffer.h"
#include "HDRScreen.h"
#include "compose_period.h"
#include <r5_monitor_key.h>
#include "MallocBuffer.h"


// The computer's driver settings (home layout, 9 Dec 2026); app_server is
// uid 0, and root's own settings are not these. The multi_screen keys stay
// in radeon_hd's file, not the render node's driver: the extra screens are
// the radeon_hd accelerant's (Display Core), the only R5 display outputs
// so far. Where they go once a second vendor drives screens:
// docs/GPU-ARCHITECTURE.md, "Finding the render node".
static const char* kSettingsFile
	= "/boot/system/settings/kernel/drivers/radeon_hd";
static const uint32 kMinSize = 320;
static const uint32 kMaxSize = 8192;


/*!	The values after \a name on the last such line of the radeon_hd
	settings, into \a rest, separated by one space. With \a first, only a
	line whose first value is \a first counts, and \a rest gets the values
	after it. Haiku's parser reads the computer's file, kSettingsFile
	(reuse audit C1).
*/
static bool
r5_settings_line(const char* name, const char* first, char* rest,
	size_t restSize)
{
	void* handle = load_driver_settings("radeon_hd");
	if (handle == NULL)
		return false;
	const driver_settings* settings = get_driver_settings(handle);
	const driver_parameter* found = NULL;
	for (int i = 0; settings != NULL && i < settings->parameter_count; i++) {
		const driver_parameter& parameter = settings->parameters[i];
		if (strcmp(parameter.name, name) != 0)
			continue;
		if (first != NULL && (parameter.value_count < 1
				|| strcmp(parameter.values[0], first) != 0))
			continue;
		found = &parameter;
	}
	if (found != NULL) {
		rest[0] = '\0';
		for (int i = first != NULL ? 1 : 0; i < found->value_count; i++) {
			if (rest[0] != '\0')
				strlcat(rest, " ", restSize);
			strlcat(rest, found->values[i], restSize);
		}
	}
	unload_driver_settings(handle);
	return found != NULL;
}


/*!	On by default (owner, 1 Dec 2026, after the stick that passed):
	without further screens (no Display Core, nothing plugged in) there is
	one screen, as before. "multi_screen false" turns it off.
*/
bool
r5_multi_screen_enabled()
{
	void* handle = load_driver_settings("radeon_hd");
	if (handle == NULL)
		return true;
	bool enabled = get_driver_boolean_parameter(handle, "multi_screen", true,
		true);
	unload_driver_settings(handle);
	return enabled;
}


bool
r5_screen_hdr_stored(const char* key)
{
	char value[8];
	return r5_settings_line("screen_hdr", key, value, sizeof(value));
}


bool
r5_multi_screen_place(const char* key, int32* x, int32* y)
{
	if (key == NULL || key[0] == '\0' || x == NULL || y == NULL)
		return false;
	char value[64];
	if (!r5_settings_line("multi_screen_place", key, value, sizeof(value)))
		return false;
	int px = 0;
	int py = 0;
	// Relative to the main screen, on any side (owner, 30 Nov 2026).
	int limit = (int)kMaxSize * 4;
	if (sscanf(value, "%d %d", &px, &py) != 2 || px < -limit || py < -limit
		|| px > limit || py > limit)
		return false;
	*x = px;
	*y = py;
	return true;
}


/*!	The monitor key of the main screen the Display page chose
	("multi_screen_main <key>"); false when none was chosen.
*/
bool
r5_multi_screen_main(char* key, size_t size)
{
	if (key == NULL || size == 0)
		return false;
	key[0] = '\0';
	char value[96];
	if (!r5_settings_line("multi_screen_main", NULL, value, sizeof(value)))
		return false;
	size_t length = strcspn(value, " \t\r\n");
	if (length == 0 || length >= size)
		return false;
	memcpy(key, value, length);
	key[length] = '\0';
	return true;
}


bigtime_t
r5_multi_screen_settings_time()
{
	struct stat st;
	if (stat(kSettingsFile, &st) != 0)
		return 0;
	return (bigtime_t)st.st_mtim.tv_sec * 1000000
		+ st.st_mtim.tv_nsec / 1000;
}


bool
r5_multi_screen_test_output(uint32* width, uint32* height)
{
	char value[64];
	if (!r5_settings_line("multi_screen_test_output", NULL, value,
			sizeof(value)))
		return false;
	unsigned w = 0;
	unsigned h = 0;
	if (sscanf(value, "%ux%u", &w, &h) != 2 || w < kMinSize || h < kMinSize
		|| w > kMaxSize || h > kMaxSize) {
		syslog(LOG_INFO, "app_server: multi_screen_test_output %s is not"
			" <width>x<height> between %u and %u\n", value, kMinSize, kMaxSize);
		return false;
	}
	*width = w;
	*height = h;
	return true;
}


// Round 11: what a hardware screen reports while its head is off (not
// started yet, unplugged, or a start that failed). Its pixel clock is 0,
// so it never equals a mode of the monitor, and Haiku's Screen::SetMode(),
// which skips the interface when the new mode equals the current one,
// always reaches SetMode() here for a start and for a stop.
static void
r5_head_off_mode(display_mode* mode)
{
	memset(mode, 0, sizeof(*mode));
	mode->virtual_width = 1920;
	mode->virtual_height = 1080;
	mode->timing.h_display = 1920;
	mode->timing.v_display = 1080;
	mode->space = B_RGB32;
}


// #pragma mark -


R5OutputHWInterface::R5OutputHWInterface(uint32 width, uint32 height,
	const char* name)
	:
	HWInterface(),
	fFront(NULL),
	fScreenID(-1),
	fDumpThread(-1),
	fPictures(true),
	fQuitSem(-1),
	fHardware(false),
	fIndex(0),
	fGetOutput(NULL),
	fGetHDR(NULL),
	fSetOutputMode(NULL),
	fSetHDR(NULL),
	fSetHDRWhite(NULL),
	fOutputOff(NULL),
	fGeneration(NULL),
	fLastGeneration(0),
	fSettingsTime(0),
	fPlace(),
	fHardwareFront(NULL),
	fRetiredFront(NULL),
	fActive(false),
	fPollThread(-1)
{
	memset(&fInfo, 0, sizeof(fInfo));
	memset(&fMode, 0, sizeof(fMode));
	memset(&fScanout, 0, sizeof(fScanout));
	fScanout.area = -1;
	fScanGeneration = 1;
	fFlip = NULL;
	fFlipPending = NULL;
	fMode.virtual_width = width;
	fMode.virtual_height = height;
	fMode.space = B_RGB32;
	fMode.timing.h_display = width;
	fMode.timing.v_display = height;
	// A 60 Hz frame for anyone who computes the refresh rate.
	fMode.timing.h_total = width + 160;
	fMode.timing.v_total = height + 45;
	fMode.timing.pixel_clock = (uint32)((uint64)fMode.timing.h_total
		* fMode.timing.v_total * 60 / 1000);
	fMode.timing.h_sync_start = width + 48;
	fMode.timing.h_sync_end = width + 80;
	fMode.timing.v_sync_start = height + 3;
	fMode.timing.v_sync_end = height + 8;
	strlcpy(fName, name, sizeof(fName));
}


// Round 10: a display head of the accelerant that drives the main screen
// (r5_display_outputs.h). The mode until the monitor tells more is the one
// the head can drive (1920x1080@60); it is only a placeholder while nothing
// is plugged in, and the screen is then not part of the desktop.
R5OutputHWInterface::R5OutputHWInterface(HWInterface* main, uint32 index)
	:
	HWInterface(),
	fFront(NULL),
	fScreenID(-1),
	fDumpThread(-1),
	fPictures(true),
	fQuitSem(-1),
	fHardware(true),
	fIndex(index),
	fGetOutput(NULL),
	fGetHDR(NULL),
	fSetOutputMode(NULL),
	fSetHDR(NULL),
	fSetHDRWhite(NULL),
	fOutputOff(NULL),
	fGeneration(NULL),
	fLastGeneration(0),
	fSettingsTime(0),
	fPlace(),
	fHardwareFront(NULL),
	fRetiredFront(NULL),
	fActive(false),
	fPollThread(-1)
{
	memset(&fInfo, 0, sizeof(fInfo));
	memset(&fMode, 0, sizeof(fMode));
	memset(&fScanout, 0, sizeof(fScanout));
	fScanout.area = -1;
	fScanGeneration = 1;
	fFlip = NULL;
	fFlipPending = NULL;
	if (main != NULL) {
		fFlip = (r5_display_flip_hook)main->R5AccelerantHook(R5_DISPLAY_FLIP);
		fFlipPending = (r5_display_flip_pending_hook)main->R5AccelerantHook(
			R5_DISPLAY_FLIP_PENDING);
		fGetHDR = (r5_get_display_hdr_hook)main->R5AccelerantHook(
			R5_GET_DISPLAY_HDR);
		fSetHDR = (r5_set_display_hdr_hook)main->R5AccelerantHook(
			R5_SET_DISPLAY_HDR);
		fSetHDRWhite = (r5_set_display_hdr_white_hook)main->R5AccelerantHook(
			R5_SET_DISPLAY_HDR_WHITE);
		fGetOutput = (r5_get_display_output_hook)main->R5AccelerantHook(
			R5_GET_DISPLAY_OUTPUT);
		fSetOutputMode = (r5_set_display_output_mode_hook)
			main->R5AccelerantHook(R5_SET_DISPLAY_OUTPUT_MODE);
		fOutputOff = (r5_display_output_off_hook)main->R5AccelerantHook(
			R5_DISPLAY_OUTPUT_OFF);
		fGeneration = (r5_display_outputs_generation_hook)
			main->R5AccelerantHook(R5_DISPLAY_OUTPUTS_GENERATION);
	}
	snprintf(fName, sizeof(fName), "Output %" B_PRIu32, index + 1);
	// Round 11: the head is off until SetMode() starts it (r5_head_off_mode()).
	r5_head_off_mode(&fMode);
}


R5OutputHWInterface::~R5OutputHWInterface()
{
	Shutdown();
	HDRScreen::Stop(this);
	if (fHardware && fActive && fOutputOff != NULL)
		fOutputOff(fIndex);
	delete fHardwareFront;
	delete fRetiredFront;
	// A3: the head is off; the compositor's imports keep their own
	// reference until it imports again
	GPUCopy::FreeScanout(&fScanout);
	_FreeRetiredScanouts();
	delete fFront;
}


bool
R5OutputHWInterface::R5Scanout(GPUCopy::Scanout* scanout,
	uint32* generation) const
{
	BAutolock infoLocker(fInfoLock);
	*generation = fScanGeneration;
	if (!fActive || fScanout.handle == 0)
		return false;
	*scanout = fScanout;
	return true;
}


bool
R5OutputHWInterface::R5ExportScanout(uint32 generation, uint8 token[16]) const
{
	BAutolock infoLocker(fInfoLock);
	return fActive && fScanGeneration == generation
		&& GPUCopy::ExportScanout(fScanout, token);
}


void
R5OutputHWInterface::_FreeRetiredScanouts()
{
	for (size_t i = 0; i < fRetiredScanouts.size(); i++)
		GPUCopy::FreeScanout(&fRetiredScanouts[i]);
	fRetiredScanouts.clear();
}


bool
R5OutputHWInterface::_ReadInfo()
{
	if (fGetOutput == NULL)
		return false;
	r5_display_output_info info;
	if (fGetOutput(fIndex, &info) != B_OK)
		return false;
	BAutolock _(fInfoLock);
	fInfo = info;
	strlcpy(fName, info.connector, sizeof(fName));
	// Round 11: fMode is what the head shows, set only by SetMode(). Round
	// 10 set it to the monitor's mode here, so the first SetMode() with that
	// mode was skipped by Screen::SetMode() and the head never started.
	return true;
}


/*!	Whether the accelerant still shows what SetMode() last put there. Not with
	_ReadInfo(): _Poll() has to see a cable that was pulled out itself.
*/
bool
R5OutputHWInterface::_StillShown() const
{
	r5_display_output_info info;
	return fActive && fGetOutput != NULL && fGetOutput(fIndex, &info) == B_OK
		&& info.connected && info.active;
}


bool
R5OutputHWInterface::_IsListed(const display_mode& mode) const
{
	BAutolock _(fInfoLock);
	for (uint32 i = 0; i < fInfo.modeCount; i++) {
		const display_mode& listed = fInfo.modes[i];
		if (listed.virtual_width == mode.virtual_width
			&& listed.virtual_height == mode.virtual_height
			&& listed.timing.pixel_clock == mode.timing.pixel_clock
			&& listed.timing.h_total == mode.timing.h_total
			&& listed.timing.v_total == mode.timing.v_total)
			return true;
	}
	return false;
}


bool
R5OutputHWInterface::R5IsConnected() const
{
	if (!fHardware)
		return true;
	BAutolock _(fInfoLock);
	return fActive && fInfo.connected;
}


// air/OS DisplayLayout::MakeKey() keys a monitor by its EDID identity, so a
// place on the Display page comes back with that monitor (after a restart,
// or on another port). The same here: vendor, product, serial.
void
R5OutputHWInterface::R5MonitorKey(char* key, size_t size) const
{
	if (size == 0)
		return;
	// From the same monitor_info the Display page reads with
	// BScreen::GetMonitorInfo() (r5_monitor_key.h).
	monitor_info info;
	if (const_cast<R5OutputHWInterface*>(this)->GetMonitorInfo(&info) == B_OK)
		r5_monitor_key(&info, key, size);
	else
		key[0] = 0;
}


int32
R5OutputHWInterface::R5BuiltIn() const
{
	if (!fHardware)
		return -1;
	// "eDP-1": the panel, when it is not the main screen of the accelerant
	return strncmp(fName, "eDP", 3) == 0 ? 1 : 0;
}


status_t
R5OutputHWInterface::R5GetHDR(r5_display_hdr_info* info) const
{
	return fGetHDR != NULL ? fGetHDR(fIndex, info) : B_NOT_SUPPORTED;
}


bool
R5OutputHWInterface::R5HasScanout() const
{
	BAutolock _(fInfoLock);
	return fActive && fScanout.handle != 0;
}


status_t
R5OutputHWInterface::R5StartHDR(float white, port_id desktop)
{
	HDRScreen::Setup setup = {};
	{
		BAutolock _(fInfoLock);
		if (!fActive || fScanout.handle == 0)
			return B_NOT_SUPPORTED;
		if (!GPUCopy::ExportScanout(fScanout, setup.source))
			return B_ERROR;
		setup.output = fIndex;
		setup.width = fScanout.width;
		setup.height = fScanout.height;
		setup.bytesPerRow = fScanout.bytesPerRow;
		setup.period = compose_period(fMode.timing.pixel_clock,
			fMode.timing.h_total, fMode.timing.v_total);
		setup.ordinary = fScanout.displayOffset;
	}
	setup.setHDR = fSetHDR;
	setup.setWhite = fSetHDRWhite;
	setup.flip = fFlip;
	setup.flipPending = fFlipPending;
	return HDRScreen::Start(this, setup, white, desktop);
}


// Round 10: hot plug. The accelerant bumps its generation when an output
// is plugged in, unplugged, started or stopped; the placement on the
// Display page is in the settings file. Either one hands this screen to
// ScreenManager (_NotifyScreenChanged()), whose owner, the Desktop, then
// sets the preferred mode again, which starts or stops the head here.
status_t
R5OutputHWInterface::_PollThread(void* data)
{
	R5OutputHWInterface* self = (R5OutputHWInterface*)data;
	while (acquire_sem_etc(self->fQuitSem, 1, B_RELATIVE_TIMEOUT, 500000)
			== B_TIMED_OUT)
		self->_Poll();
	return B_OK;
}


/*!	What the Display page stored about places: that of this screen, and which one is
	the main screen. Whether it is another than before.
*/
bool
R5OutputHWInterface::_ReadPlace()
{
	char key[64];
	R5MonitorKey(key, sizeof(key));
	place_setting now;
	memset(&now, 0, sizeof(now));
	now.placed = r5_multi_screen_place(key, &now.x, &now.y);
	r5_multi_screen_main(now.main, sizeof(now.main));
	const bool changed = now.placed != fPlace.placed || now.x != fPlace.x
		|| now.y != fPlace.y || strcmp(now.main, fPlace.main) != 0;
	fPlace = now;
	return changed;
}


void
R5OutputHWInterface::_Poll()
{
	bool changed = false;
	if (fGeneration != NULL) {
		uint32 generation = fGeneration();
		if (generation != fLastGeneration) {
			fLastGeneration = generation;
			// The driver may have ended HDR on a screen where nothing changes, and
			// only its next flip finds out.
			if (HDRScreen::Any())
				HDRScreen::DamageAll();
			// Together with SetMode(), or a head that it starts right now
			// would seem to be off.
			BAutolock infoLocker(fInfoLock);
			bool wasConnected = fInfo.connected;
			bool read = _ReadInfo();
			if (read && wasConnected != fInfo.connected) {
				syslog(LOG_INFO, "app_server: screen %s %s\n", fName,
					fInfo.connected ? "plugged in" : "unplugged");
				changed = true;
			} else if (read && fActive && !fInfo.active) {
				// The accelerant turned it off by itself: after a sleep only
				// the main screen came back (R5_DISPLAY_SLEEP). The desktop
				// starts the head once more, or goes on without this screen;
				// off mode, or Screen::SetMode() would skip it.
				syslog(LOG_INFO, "app_server: screen %s went off\n", fName);
				fActive = false;
				r5_head_off_mode(&fMode);
				changed = true;
			}
		}
	}
	bigtime_t settingsTime = r5_multi_screen_settings_time();
	if (settingsTime != fSettingsTime) {
		// The file has more than places: HDR of one screen is stored there too, and
		// that is no reason to set the mode of this one again.
		fSettingsTime = settingsTime;
		changed |= _ReadPlace();
	}
	// Haiku's own path for a screen that changed: the ScreenChangeListener
	// ScreenManager put on this interface -> ScreenManager::ScreenChanged()
	// -> Desktop::ScreenChanged(), which sets the preferred mode again.
	if (changed)
		_NotifyScreenChanged();
}


status_t
R5OutputHWInterface::Initialize()
{
	status_t status = HWInterface::Initialize();
	if (status != B_OK)
		return status;
	if (fHardware) {
		if (fGetOutput == NULL || fSetOutputMode == NULL || fOutputOff == NULL
			|| fGeneration == NULL)
			return B_NOT_SUPPORTED;
		fLastGeneration = fGeneration();
		fSettingsTime = r5_multi_screen_settings_time();
		_ReadInfo();
		_ReadPlace();
		fQuitSem = create_sem(0, "r5 output poll");
		if (fQuitSem >= 0) {
			fPollThread = spawn_thread(&_PollThread, "r5 output hot plug",
				B_LOW_PRIORITY, this);
			if (fPollThread >= 0)
				resume_thread(fPollThread);
		}
		syslog(LOG_INFO, "app_server: screen output %s: %s, %" B_PRIu32
			" mode(s)\n", fName, fInfo.connected ? "connected"
				: "not connected", fInfo.modeCount);
		return B_OK;
	}
	fSettingsTime = r5_multi_screen_settings_time();
	_ReadPlace();
	fFront = new(std::nothrow) MallocBuffer(fMode.virtual_width,
		fMode.virtual_height);
	if (fFront == NULL || fFront->InitCheck() != B_OK)
		return B_NO_MEMORY;
	memset(fFront->Bits(), 0, fFront->BitsLength());

	fQuitSem = create_sem(0, "r5 output dump");
	if (fQuitSem >= 0) {
		fDumpThread = spawn_thread(&_DumpThread, "r5 output dump",
			B_LOW_PRIORITY, this);
		if (fDumpThread >= 0)
			resume_thread(fDumpThread);
	}
	syslog(LOG_INFO, "app_server: screen output \"%s\" %" B_PRIu32 "x%"
		B_PRIu32 "\n", fName, (uint32)fMode.virtual_width,
		(uint32)fMode.virtual_height);
	return B_OK;
}


status_t
R5OutputHWInterface::Shutdown()
{
	if (fQuitSem >= 0) {
		delete_sem(fQuitSem);
		fQuitSem = -1;
		status_t result;
		if (fDumpThread >= 0) {
			wait_for_thread(fDumpThread, &result);
			fDumpThread = -1;
		}
		if (fPollThread >= 0) {
			wait_for_thread(fPollThread, &result);
			fPollThread = -1;
		}
	}
	return B_OK;
}


status_t
R5OutputHWInterface::SetMode(const display_mode& mode)
{
	// A new mode, and a screen that goes, has an ordinary picture. Before the lock:
	// the thread of HDR asks this screen for its monitor.
	HDRScreen::Stop(this);
	const bool hdr = fHardware && HDRScreen::Wanted(this);
	BAutolock infoLocker(fInfoLock);
	if (fHardware) {
		// Round 10: unplugged, or a mode the head cannot drive: the head
		// goes off and the screen leaves the desktop (R5IsConnected()).
		if (!fInfo.connected || !_IsListed(mode)) {
			bool wasActive = fActive;
			// A mode of nobody's list leaves a screen on that works. The off
			// mode has no clock (r5_head_off_mode()).
			if (fInfo.connected && fActive && mode.timing.pixel_clock != 0
				&& _IsListed(fMode))
				return B_BAD_VALUE;
			if (fActive)
				fOutputOff(fIndex);
			fActive = false;
			r5_head_off_mode(&fMode);
			if (wasActive) {
				syslog(LOG_INFO, "app_server: screen %s: off (%s)\n", fName,
					fInfo.connected ? "mode not offered" : "unplugged");
			}
			if (fInfo.connected && !_IsListed(mode))
				return B_BAD_VALUE;
			_NotifyFrameBufferChanged();
			return B_OK;
		}
		// #5633, 17: before the mode set, which queues its own change: 1
		// while the display still reads the buffer before the last flip
		bool landed = fRetiredScanouts.empty() || fFlipPending == NULL
			|| fFlipPending(fIndex) != 1;
		r5_display_output_buffer buffer;
		memset(&buffer, 0, sizeof(buffer));
		status_t status = fSetOutputMode(fIndex, &mode, &buffer);
		if (status != B_OK && _StillShown()) {
			// Refused, and the old picture stays: so do fMode, the buffers
			// and the place on the desktop. Retired scanouts wait for the
			// next mode.
			syslog(LOG_INFO, "app_server: screen %s: mode not set: %s, the old "
				"one stays\n", fName, strerror(status));
			return status;
		}
		if (status != B_OK || buffer.bits == NULL) {
			fActive = false;
			r5_head_off_mode(&fMode);
			syslog(LOG_INFO, "app_server: screen %s: mode not set: %s\n",
				fName, strerror(status));
			_NotifyFrameBufferChanged();
			return status != B_OK ? status : B_ERROR;
		}
		fMode = mode;
		frame_buffer_config config;
		memset(&config, 0, sizeof(config));
		config.frame_buffer = buffer.bits;
		config.bytes_per_row = buffer.bytesPerRow;
		// GPU performance round 1, A3 (gpu_multi_scanout, off by default):
		// the head shows a GPU buffer of app_server's (R5_GPU_SCANOUT_BO,
		// R5_GPU_SCANOUT_NEW) instead of the accelerant's, so the compositor
		// copies
		// into it on the GPU. Its CPU mapping is this screen's front, so the
		// software cursor and a CPU copy land on what is shown.
		GPUCopy::Scanout scan;
		memset(&scan, 0, sizeof(scan));
		scan.area = -1;
		// HDR is converted from such a buffer (HDRScreen.h).
		if ((GPUCopy::MultiScanoutWanted() || hdr) && fFlip != NULL
			&& GPUCopy::NewScanout(buffer.width, buffer.height,
				buffer.bytesPerRow, true, &scan, false, hdr)) {
			status_t flipped = fFlip(fIndex, scan.displayOffset, buffer.width,
				buffer.height, buffer.bytesPerRow);
			syslog(LOG_INFO, "app_server: screen %s: gpu scanout buffer "
				"+0x%" B_PRIx64 ": %s\n", fName, scan.displayOffset,
				strerror(flipped));
			if (flipped == B_OK)
				config.frame_buffer = scan.bits;
			else
				GPUCopy::FreeScanout(&scan);
		}
		if (landed)
			_FreeRetiredScanouts();
		if (fScanout.handle != 0)
			fRetiredScanouts.push_back(fScanout);
		fScanout = scan;
		fScanGeneration++;
		delete fRetiredFront;
		fRetiredFront = fHardwareFront;
		fHardwareFront = new(std::nothrow) AccelerantBuffer(fMode, config);
		fActive = fHardwareFront != NULL;
		if (!fActive)
			r5_head_off_mode(&fMode);
		syslog(LOG_INFO, "app_server: screen %s: %" B_PRIu32 "x%" B_PRIu32
			" on, buffer %p, %" B_PRIu32 " bytes per row\n", fName,
			buffer.width, buffer.height, buffer.bits, buffer.bytesPerRow);
		_NotifyFrameBufferChanged();
		return fActive ? B_OK : B_NO_MEMORY;
	}
	// The test output has one mode, the size it was made with.
	if (mode.virtual_width != fMode.virtual_width
		|| mode.virtual_height != fMode.virtual_height)
		return B_BAD_VALUE;
	_NotifyFrameBufferChanged();
	return B_OK;
}


void
R5OutputHWInterface::GetMode(display_mode* mode)
{
	if (mode != NULL)
		*mode = fMode;
}


status_t
R5OutputHWInterface::GetDeviceInfo(accelerant_device_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;
	memset(info, 0, sizeof(*info));
	info->version = B_ACCELERANT_VERSION;
	strlcpy(info->name, fName, sizeof(info->name));
	strlcpy(info->chipset, fHardware ? "R5 display head" : "R5 output",
		sizeof(info->chipset));
	strlcpy(info->serial_no, "0", sizeof(info->serial_no));
	info->memory = fMode.virtual_width * fMode.virtual_height * 4;
	return B_OK;
}


status_t
R5OutputHWInterface::GetModeList(display_mode** _modeList, uint32* _count)
{
	if (_modeList == NULL || _count == NULL)
		return B_BAD_VALUE;
	// Callers delete[] the list, as AccelerantHWInterface's.
	BAutolock _(fInfoLock);
	uint32 count = fHardware ? fInfo.modeCount : 1;
	if (fHardware && count == 0)
		count = 1;
		// the placeholder, so the screen keeps a mode while unplugged
	display_mode* list = new(std::nothrow) display_mode[count];
	if (list == NULL)
		return B_NO_MEMORY;
	if (fHardware && fInfo.modeCount > 0)
		memcpy(list, fInfo.modes, sizeof(display_mode) * fInfo.modeCount);
	else
		*list = fMode;
	*_modeList = list;
	*_count = count;
	return B_OK;
}


status_t
R5OutputHWInterface::GetPixelClockLimits(display_mode* mode, uint32* _low,
	uint32* _high)
{
	if (_low == NULL || _high == NULL)
		return B_BAD_VALUE;
	*_low = fMode.timing.pixel_clock;
	*_high = fMode.timing.pixel_clock;
	return B_OK;
}


status_t
R5OutputHWInterface::GetTimingConstraints(
	display_timing_constraints* constraints)
{
	return B_NOT_SUPPORTED;
}


status_t
R5OutputHWInterface::ProposeMode(display_mode* candidate,
	const display_mode* low, const display_mode* high)
{
	if (candidate == NULL)
		return B_BAD_VALUE;
	BAutolock _(fInfoLock);
	if (fHardware && fInfo.modeCount > 0) {
		if (_IsListed(*candidate))
			return B_OK;
		*candidate = fInfo.modes[0];
		return B_BAD_VALUE;
	}
	*candidate = fMode;
	return B_OK;
}


status_t
R5OutputHWInterface::GetPreferredMode(display_mode* mode)
{
	if (mode == NULL)
		return B_BAD_VALUE;
	BAutolock _(fInfoLock);
	if (fHardware && fInfo.connected && fInfo.modeCount > 0)
		*mode = fInfo.modes[0];
	else if (fHardware) {
		// Round 11: unplugged: the head goes off (SetMode() with this mode;
		// it differs from the mode of a running head).
		r5_head_off_mode(mode);
	} else
		*mode = fMode;
	return B_OK;
}


status_t
R5OutputHWInterface::GetMonitorInfo(monitor_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;
	memset(info, 0, sizeof(*info));
	if (fHardware) {
		BAutolock _(fInfoLock);
		// The same fields AccelerantHWInterface::GetMonitorInfo() takes
		// from the EDID.
		if (!fInfo.hasEdid)
			return B_ERROR;
		const edid1_info& edid = fInfo.edid;
		strlcpy(info->vendor, edid.vendor.manufacturer, sizeof(info->vendor));
		if (edid.vendor.serial != 0) {
			snprintf(info->serial_number, sizeof(info->serial_number),
				"%" B_PRIu32, edid.vendor.serial);
		}
		info->product_id = edid.vendor.prod_id;
		info->produced.week = edid.vendor.week;
		info->produced.year = edid.vendor.year;
		info->width = edid.display.h_size;
		info->height = edid.display.v_size;
		for (int32 i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; i++) {
			const edid1_detailed_monitor& monitor = edid.detailed_monitor[i];
			if (monitor.monitor_desc_type == EDID1_SERIAL_NUMBER) {
				strlcpy(info->serial_number, monitor.data.serial_number,
					sizeof(info->serial_number));
			} else if (monitor.monitor_desc_type == EDID1_MONITOR_NAME) {
				strlcpy(info->name, monitor.data.monitor_name,
					sizeof(info->name));
			}
		}
		return B_OK;
	}
	strlcpy(info->vendor, "R5", sizeof(info->vendor));
	strlcpy(info->name, fName, sizeof(info->name));
	strlcpy(info->serial_number, "1", sizeof(info->serial_number));
	return B_OK;
}


sem_id
R5OutputHWInterface::RetraceSemaphore()
{
	return B_NOT_SUPPORTED;
}


status_t
R5OutputHWInterface::WaitForRetrace(bigtime_t timeout)
{
	return B_NOT_SUPPORTED;
}


status_t
R5OutputHWInterface::SetDPMSMode(uint32 state)
{
	return B_NOT_SUPPORTED;
}


uint32
R5OutputHWInterface::DPMSMode()
{
	return B_DPMS_ON;
}


uint32
R5OutputHWInterface::DPMSCapabilities()
{
	return 0;
}


status_t
R5OutputHWInterface::SetBrightness(float brightness)
{
	return B_NOT_SUPPORTED;
}


status_t
R5OutputHWInterface::GetBrightness(float* brightness)
{
	return B_NOT_SUPPORTED;
}


RenderingBuffer*
R5OutputHWInterface::FrontBuffer() const
{
	if (fHardware)
		return fActive ? fHardwareFront : NULL;
	return fFront;
}


RenderingBuffer*
R5OutputHWInterface::BackBuffer() const
{
	return NULL;
}


bool
R5OutputHWInterface::IsDoubleBuffered() const
{
	return false;
}


// #pragma mark - the test dump


status_t
R5OutputHWInterface::_DumpThread(void* data)
{
	R5OutputHWInterface* self = (R5OutputHWInterface*)data;
	// 20 s, 40 s, 60 s after the start, then every minute: enough to see
	// the first desktop and later changes, little disk work.
	// Every 500 ms it also looks at the settings file, as a hardware
	// screen does (_Poll()), so a place or main screen chosen on the
	// Display page reaches the desktop in QEMU too.
	bigtime_t delay = 20000000;
	bigtime_t next = system_time() + delay;
	int32 dumps = 0;
	while (acquire_sem_etc(self->fQuitSem, 1, B_RELATIVE_TIMEOUT, 500000)
			== B_TIMED_OUT) {
		self->_Poll();
		if (!self->fPictures || system_time() < next)
			continue;
		self->_Dump();
		if (++dumps >= 3)
			delay = 60000000;
		next = system_time() + delay;
	}
	return B_OK;
}


void
R5OutputHWInterface::_Dump()
{
	if (fFront == NULL)
		return;
	char path[64];
	snprintf(path, sizeof(path), "/tmp/r5-screen-%" B_PRId32 ".ppm",
		fScreenID);
	char temporary[72];
	snprintf(temporary, sizeof(temporary), "%s.new", path);
	// Accounts and privilege audit, P7's mistake elsewhere: app_server is
	// uid 0 and /tmp is everybody's. A link put at the temporary name took
	// the write to any file. Remove the name, make it new, never follow.
	unlink(temporary);
	int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW
		| O_CLOEXEC, 0600);
	if (fd < 0)
		return;
	FILE* file = fdopen(fd, "wb");
	if (file == NULL) {
		close(fd);
		unlink(temporary);
		return;
	}
	uint32 width = fFront->Width();
	uint32 height = fFront->Height();
	fprintf(file, "P6\n%" B_PRIu32 " %" B_PRIu32 "\n255\n", width, height);
	uint8* row = new(std::nothrow) uint8[width * 3];
	bool ok = row != NULL;
	// A torn frame is fine for a test picture; the copy takes no lock.
	for (uint32 y = 0; ok && y < height; y++) {
		const uint8* src = (const uint8*)fFront->Bits()
			+ y * fFront->BytesPerRow();
		for (uint32 x = 0; x < width; x++) {
			row[x * 3 + 0] = src[x * 4 + 2];
			row[x * 3 + 1] = src[x * 4 + 1];
			row[x * 3 + 2] = src[x * 4 + 0];
		}
		ok = fwrite(row, 1, width * 3, file) == width * 3;
	}
	delete[] row;
	fclose(file);
	if (ok)
		rename(temporary, path);
	else
		unlink(temporary);
}
