/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * radeon_hd: the display through AMD Display Core (libr5display with the
 * AMD engine), opt-in with "display_core true" in the radeon_hd settings
 * (docs/DISPLAY-CORE.md). Off by default; with it off nothing here runs and
 * the firmware scanout stays as before.
 *
 * What it does on a DCN GPU: give the engine this accelerant's registers,
 * clock, log and AtomBIOS interpreter, start it, find the screens, and show
 * the boot frame buffer (the one the panel shows and app_server draws into)
 * on every connected screen. When the kernel's PSP pass loaded the DMCUB
 * firmware, the engine starts it and the VBIOS steps run there, as on
 * Linux; otherwise they run in the AtomBIOS interpreter.
 *
 * Safety: a marker file says "1" while a start runs and "0" after it. When a
 * start does not come back (the machine hung), the next start finds "1",
 * skips Display Core once and keeps the firmware scanout. For a test, the
 * one-shot file radeon_hd_display_core_once turns it on for one start only
 * (take_once_switch()). All three files are written in place (report()).
 */

#include "r5_display_core.h"

#include <Debug.h>
#include <FindDirectory.h>
#include <OS.h>
#include <driver_settings.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "accelerant.h"
#include "atom.h"

#include <R5Display.h>
#include <r5_gpu_checks.h>
#include <R5DisplayAmd.h>
#include <r5_display_outputs.h>


#define ERROR(x...) _sPrintf("radeon_hd: " x)

// DCN 2.1 display hub registers (byte offsets in the register BAR): the
// frame buffer window the firmware set up, and pipe 0's surface (the boot
// frame buffer the panel shows). dcn_2_1_0_offset.h, base 0x34c0.
static const uint32 kDcnVmFbLocationBase = 0x0e54c;
static const uint32 kDcnVmFbLocationTop = 0x0e550;
static const uint32 kDcnVmFbOffset = 0x0e554;
static const uint32 kHubp0SurfaceAddress = 0x0eb28;
static const uint32 kHubp0SurfaceAddressHigh = 0x0eb2c;
static const uint32 kHubp0SurfacePitch = 0x0eb1c;

static struct r5_display* sDisplay;
static bool sDebug;
static bool sUseDmub;
static bool sHardwareCursor;

// The report, the marker and the one-shot switch are written in place.
// BFS keeps creating, renaming and removing a file in its journal, which a
// forced power-off loses (stick 71: none of them reached the stick). Writes
// into blocks a file already has, followed by fsync, do reach it; the HDMI
// rounds' pre-filled report files survived hangs. A test stick therefore
// has these files planted (plant-display-core-stick.sh); without them they
// are created, which is fine when the machine stays up.
static bool settings_path(const char* name, char* path, size_t size);

static int sReport = -1;
static off_t sReportOffset;
static off_t sReportSize;		// planted size; 0: grows


static void
report(const char* format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	ERROR("display core: %s\n", line);
	if (sReport >= 0) {
		size_t length = strlen(line);
		line[length] = '\n';
		length++;
		if (sReportSize != 0 && sReportOffset + (off_t)length > sReportSize)
			return;
		if (pwrite(sReport, line, length, sReportOffset) == (ssize_t)length)
			sReportOffset += length;
		fsync(sReport);
	}
}


static int
open_in_place(const char* name, off_t* plantedSize)
{
	char path[B_PATH_NAME_LENGTH];
	*plantedSize = 0;
	if (!settings_path(name, path, sizeof(path)))
		return -1;
	int fd = open(path, O_RDWR);
	if (fd >= 0) {
		struct stat st;
		if (fstat(fd, &st) == 0)
			*plantedSize = st.st_size;
		return fd;
	}
	return open(path, O_RDWR | O_CREAT, 0644);
}


// Writes text at the start of a flag file, padded with spaces to its
// planted size, and syncs it.
static void
write_flag(int fd, const char* text, off_t size)
{
	char buffer[64];
	size_t length = strlen(text);
	if (size > (off_t)sizeof(buffer))
		size = sizeof(buffer);
	if ((off_t)length < size) {
		memset(buffer, ' ', size);
		memcpy(buffer, text, length);
		buffer[size - 1] = '\n';
		length = size;
	} else
		memcpy(buffer, text, length);
	pwrite(fd, buffer, length, 0);
	fsync(fd);
}


/*!	The computer's driver settings (home layout, 9 Dec 2026):
	/boot/system/settings/kernel/drivers. app_server is uid 0, and root's
	own settings are not these.
*/
static bool
settings_path(const char* name, char* path, size_t size)
{
	return snprintf(path, size, "/boot/system/settings/kernel/drivers/%s",
		name) < (int)size;
}


// #pragma mark - host services


static uint32
host_read32(void* cookie, uint32 byteOffset)
{
	return Read32(OUT, byteOffset);
}


static void
host_write32(void* cookie, uint32 byteOffset, uint32 value)
{
	Write32(OUT, byteOffset, value);
}


static uint64
host_now_ns(void* cookie)
{
	return (uint64)system_time() * 1000;
}


static void
host_delay_us(void* cookie, uint32 us)
{
	if (us >= 1000) {
		snooze(us);
		return;
	}
	bigtime_t end = system_time() + us;
	while (system_time() < end)
		;
}


static void
host_log(void* cookie, int level, const char* line)
{
	// Info and up, plus the DMUB lines at debug level: the firmware
	// commands ("dmub: cmd") and Display Core's DMCUB state dump after a
	// firmware error ("DMCUB STATE:" and its indented lines). Stick 72 had
	// a DMCUB error whose details were only at debug level.
	if (level <= R5_DISPLAY_LOG_INFO || strstr(line, "dmub") != NULL
		|| strstr(line, "DMCUB") != NULL || strncmp(line, "    ", 4) == 0)
		report("%s", line);
	else if (sDebug)
		ERROR("display core: %s\n", line);
}


static int
host_bios_execute(void* cookie, int index, uint32* params, int paramsSize)
{
	return atom_execute_table(gAtomContext, index, params) == B_OK ? 0 : -1;
}


static bool
host_bios_table_revision(void* cookie, int index, uint8* frev, uint8* crev)
{
	return atom_parse_cmd_header(gAtomContext, index, frev, crev) == B_OK;
}


// The DMUB windows live in the VRAM the kernel set aside after its GPU
// start (dmub_window_*), handed out front to back; nothing is freed while
// the engine runs.
static uint64 sDmubWindowUsed;


static int
host_gpu_alloc(void* cookie, uint64 size, uint64 alignment, uint64* gpuAddress,
	void** cpu)
{
	radeon_shared_info& info = *gInfo->shared_info;
	if (alignment < 4096)
		alignment = 4096;
	uint64 offset = (sDmubWindowUsed + alignment - 1) & ~(alignment - 1);
	if (info.dmub_window_bytes == 0 || size > info.dmub_window_bytes
		|| offset > info.dmub_window_bytes - size)
		return -1;
	uint8* address = radeon_vram_address(info.dmub_window_offset + offset,
		size);
	if (address == NULL)
		return -1;
	memset(address, 0, size);
	sDmubWindowUsed = offset + size;
	*gpuAddress = info.dmub_window_mc + offset;
	*cpu = address;
	return 0;
}


static void
host_gpu_free(void* cookie, uint64 gpuAddress, void* cpu)
{
}


static int
host_firmware_load(void* cookie, const char* name, const void** data,
	size_t* size)
{
	// The engine names files as Linux does ("amdgpu/<file>"); the
	// accelerant reads them from its amdgpu firmware folder.
	const char* file = strrchr(name, '/');
	file = file != NULL ? file + 1 : name;
	size_t bytes = 0;
	uint8* buffer = radeon_read_amdgpu_firmware(file, &bytes);
	if (buffer == NULL)
		return -1;
	*data = buffer;
	*size = bytes;
	return 0;
}


static void
host_firmware_release(void* cookie, const void* data)
{
	free((void*)data);
}


// #pragma mark -


/*
 * A one-shot test switch: the file radeon_hd_display_core_once next to the
 * settings, starting with "on", turns Display Core on for one start. It is
 * overwritten with "off" (in place, synced) before anything runs, so a test
 * that leaves the screens black costs one start: the next one is the
 * firmware scanout.
 */
static bool
take_once_switch()
{
	char path[B_PATH_NAME_LENGTH];
	if (!settings_path("radeon_hd_display_core_once", path, sizeof(path)))
		return false;
	int fd = open(path, O_RDWR);
	if (fd < 0)
		return false;
	char text[4] = {0};
	bool on = pread(fd, text, 3, 0) >= 2 && strncmp(text, "on", 2) == 0
		&& text[2] != 'f';
	if (on) {
		struct stat st;
		write_flag(fd, "off", fstat(fd, &st) == 0 ? st.st_size : 4);
	}
	close(fd);
	return on;
}


static bool
display_core_wanted()
{
	// On by default on a release-supported GPU (owner, 1 Dec 2026, after
	// the multi-monitor stick passed), as the GFX9 stages went default
	// there; "display_core false" turns it off. Every other GPU stays
	// opt-in. The crash marker still skips it once after a failed start.
	bool wanted = gInfo->shared_info->r5_level == R5_GPU_LEVEL_RELEASE;
	void* settings = load_driver_settings("radeon_hd");
	if (settings != NULL) {
		wanted = get_driver_boolean_parameter(settings, "display_core", wanted,
			true);
		sDebug = get_driver_boolean_parameter(settings, "display_core_debug",
			false, true);
		sUseDmub = get_driver_boolean_parameter(settings, "display_core_dmub",
			false, true);
		// #5609: the pointer drawn by the display hardware. Off by default
		// until a stick passes.
		sHardwareCursor = get_driver_boolean_parameter(settings,
			"hardware_cursor", false, true);
		// M10: "gpu false" turns off every GPU path, this one too.
		if (!get_driver_boolean_parameter(settings, "gpu", true, true)) {
			unload_driver_settings(settings);
			return false;
		}
		unload_driver_settings(settings);
	}
	// The one-shot switch is taken (removed) only when the GPU may be used.
	if (take_once_switch())
		wanted = true;
	return wanted;
}


// #pragma mark - Further screens


/*
 * The extended desktop (docs/DISPLAY-CORE.md, "Extended desktop"): every
 * connector except the main screen's is an output app_server can use as a
 * further screen (r5_display_outputs.h, R5_* accelerant hooks). The main
 * screen is the panel (or, without one, the first screen of the boot
 * commit) and keeps showing the boot frame buffer app_server draws into.
 *
 * At boot every connected screen shows the boot frame buffer (a mirror).
 * When app_server starts an output it gets a buffer of its own in VRAM and
 * one commit shows the main screen and every started output; Display Core
 * then only changes the plane of a screen whose timing stayed the same
 * (the box test, BOX_EXTENDED: no link training for the panel).
 *
 * Hot plug: R5 has no display interrupt, so a thread reads the hot-plug
 * pins (r5_display_hpd()) every 500 ms, as Linux falls back to polling,
 * and detects a connector again (EDID) only when its pin changed. A
 * screen that went away is taken out of the commit at once; app_server
 * sees the generation change and asks again.
 */
struct core_output {
	uint32				connector;
	uint32				type;
	bool				connected;
	bool				active;		// app_server's buffer on it
	bool				mirrored;	// the boot frame buffer on it
	uint32				hpdTries;
	uint32				edidSize;
	uint8				edid[512];
	uint32				modeCount;
	r5_display_mode		modes[R5_DISPLAY_OUTPUT_MAX_MODES];
	r5_display_mode		mode;
	uint8*				cpu;
	uint64				bufferBytes;
	r5_display_buffer	buffer;
	// The address of this output's own buffer (cpu); buffer.gpuAddress
	// differs from it while app_server shows a GPU buffer there (flip_hook)
	uint64				ownAddress;
	bool				flipLogged;
	// Where app_server put this output on the desktop (the hardware
	// pointer, R5_DISPLAY_CURSOR_PLACES); placed false: no pointer on it
	bool				placed;
	int32				left;
	int32				top;
};

static const uint32 kMaxOutputs = 4;
static core_output sOutputs[kMaxOutputs];
static uint32 sOutputCount;
static r5_display_connector_info sBootConnectors[8];
static uint32 sBootConnectorCount;
static bool sHaveMain;
static r5_display_output sMain;
static uint64 sMainOwnAddress;
static bool sMainFlipLogged;
static uint64 sFbStart;
static bool sOutputsReady;
static pthread_mutex_t sOutputLock = PTHREAD_MUTEX_INITIALIZER;
static int32 sOutputGeneration = 1;
static thread_id sOutputPollThread = -1;
static sem_id sOutputPollSem = -1;
static int32 sDisplayStop = 0;
// The screens are off for a sleep (display_sleep_hook()); sOutputLock held
static bool sDisplayAsleep = false;
// The screens are off by B_SET_DPMS_MODE (dpms_set_hook()), and the engine runs
// on; sOutputLock held
static bool sDisplayDark = false;


//!	What a hook changes now comes on the screens later. sOutputLock is held.
static inline bool
screens_are_off()
{
	return sDisplayAsleep || sDisplayDark;
}


static void cursor_program_locked();
static void outputs_unlock();


static void
output_note_connector(const r5_display_connector_info& connector)
{
	if (sBootConnectorCount < B_COUNT_OF(sBootConnectors))
		sBootConnectors[sBootConnectorCount++] = connector;
}


// The marker (see r5_display_core_start()) also covers a later commit: a
// commit that hangs the machine makes the next start skip Display Core.
static void
output_marker(bool running)
{
	off_t size = 0;
	int marker = open_in_place("radeon_hd_display_core_marker", &size);
	if (marker < 0)
		return;
	write_flag(marker, running ? "1" : "0", size);
	close(marker);
}


static void
output_take_edid(core_output& output, const r5_display_connector_info& info)
{
	output.connected = info.connected && info.edidSize >= 128;
	output.edidSize = output.connected ? info.edidSize : 0;
	memcpy(output.edid, info.edid, output.edidSize);
	output.modeCount = 0;
	if (!output.connected)
		return;
	r5_display_mode modes[16];
	uint32 count = r5_display_edid_modes(output.edid, output.edidSize, modes,
		B_COUNT_OF(modes));
	for (uint32 i = 0; i < count
			&& output.modeCount < R5_DISPLAY_OUTPUT_MAX_MODES; i++) {
		// app_server's screens are progressive.
		if ((modes[i].flags & R5_DISPLAY_MODE_INTERLACED) != 0)
			continue;
		output.modes[output.modeCount++] = modes[i];
	}
}


static void
output_display_mode(const r5_display_mode& m, display_mode* mode)
{
	memset(mode, 0, sizeof(*mode));
	mode->timing.pixel_clock = m.pixelClockKHz;
	mode->timing.h_display = m.hActive;
	mode->timing.h_sync_start = m.hActive + m.hFrontPorch;
	mode->timing.h_sync_end = m.hActive + m.hFrontPorch + m.hSync;
	mode->timing.h_total = m.hTotal;
	mode->timing.v_display = m.vActive;
	mode->timing.v_sync_start = m.vActive + m.vFrontPorch;
	mode->timing.v_sync_end = m.vActive + m.vFrontPorch + m.vSync;
	mode->timing.v_total = m.vTotal;
	mode->timing.flags
		= ((m.flags & R5_DISPLAY_MODE_HSYNC_POSITIVE) != 0
			? B_POSITIVE_HSYNC : 0)
		| ((m.flags & R5_DISPLAY_MODE_VSYNC_POSITIVE) != 0
			? B_POSITIVE_VSYNC : 0);
	mode->space = B_RGB32;
	mode->virtual_width = m.hActive;
	mode->virtual_height = m.vActive;
	mode->flags = B_8_BIT_DAC;
}


// Shows the main screen and every output that is started or mirrored, or the
// main screen alone. Called with sOutputLock held.
static int
outputs_commit(bool mainOnly = false)
{
	if (screens_are_off())
		return 0;
		// it comes on the screens when they are on again
	r5_display_output list[1 + kMaxOutputs];
	uint32 count = 0;
	if (sHaveMain)
		list[count++] = sMain;
	for (uint32 i = 0; i < sOutputCount && !mainOnly; i++) {
		const core_output& output = sOutputs[i];
		if (!output.connected || (!output.active && !output.mirrored))
			continue;
		r5_display_output& entry = list[count++];
		entry.connector = output.connector;
		entry.mode = output.mode;
		entry.buffer = output.buffer;
	}
	output_marker(true);
	int status = r5_display_commit(sDisplay, list, count);
	output_marker(false);
	report("commit of %" B_PRIu32 " screens: %s", count,
		status == 0 ? "done" : "FAILED");
	// A commit makes new streams without a pointer; Linux sets the cursor
	// of every CRTC again after a modeset (amdgpu_dm_atomic_commit_tail()).
	cursor_program_locked();
	return status;
}


static status_t
outputs_poll_thread(void*)
{
	while (atomic_get(&sDisplayStop) == 0) {
		if (sOutputPollSem >= 0) {
			acquire_sem_etc(sOutputPollSem, 1, B_RELATIVE_TIMEOUT, 500000);
		} else {
			snooze(500000);
		}
		if (atomic_get(&sDisplayStop) != 0)
			break;
		pthread_mutex_lock(&sOutputLock);
		for (uint32 i = 0; i < sOutputCount && !sDisplayAsleep; i++) {
			core_output& output = sOutputs[i];
			int hpd = r5_display_hpd(sDisplay, output.connector);
			if (hpd < 0 || (hpd == 1) == output.connected) {
				output.hpdTries = 0;
				continue;
			}
			// A pin that stays high without an EDID (a cable half in) is
			// read again every 500 ms for 5 s, then every 5 s.
			output.hpdTries++;
			if (output.hpdTries > 10 && output.hpdTries % 10 != 0)
				continue;
			r5_display_connector_info info;
			if (r5_display_detect(sDisplay, output.connector, &info) != 0)
				continue;
			bool wasShown = output.active || output.mirrored;
			output_take_edid(output, info);
			if (hpd == 1 && !output.connected)
				continue;
			report("connector %" B_PRIu32 ": %s", output.connector,
				output.connected ? "plugged in" : "unplugged");
			if (!output.connected) {
				output.active = false;
				output.mirrored = false;
				if (wasShown)
					outputs_commit();
			}
			output.hpdTries = 0;
			atomic_add(&sOutputGeneration, 1);
		}
		outputs_unlock();
	}
	return B_OK;
}


// After the boot commit: the main screen, the further outputs, and the
// check that a VRAM offset of radeon_vram_alloc() is where the display
// reads it (the boot frame buffer is at the reserved offset).
static void
outputs_after_boot(const r5_display_output* shown, uint32 count,
	uint64 fbStart, uint64 bootSurface)
{
	radeon_shared_info& info = *gInfo->shared_info;
	sFbStart = fbStart;
	if (fbStart + info.vram_reserved_offset != bootSurface) {
		report("further screens off: the boot frame buffer 0x%" B_PRIx64
			" is not at the reserved VRAM offset 0x%" B_PRIx64 " from 0x%"
			B_PRIx64, bootSurface, info.vram_reserved_offset, fbStart);
		return;
	}

	for (uint32 i = 0; i < count && !sHaveMain; i++) {
		for (uint32 j = 0; j < sBootConnectorCount; j++) {
			if (sBootConnectors[j].index == shown[i].connector
				&& sBootConnectors[j].type == R5_DISPLAY_CONNECTOR_EDP) {
				sMain = shown[i];
				sHaveMain = true;
			}
		}
	}
	if (!sHaveMain && count > 0) {
		sMain = shown[0];
		sHaveMain = true;
	}
	sMainOwnAddress = sMain.buffer.gpuAddress;

	// The main screen's monitor is the one Display Core read, not the
	// firmware's VESA EDID (which may be another screen's): app_server and
	// the Display page remember a screen by its key from this EDID
	// (r5_monitor_key.h), for its place and for the main screen choice.
	for (uint32 j = 0; j < sBootConnectorCount && sHaveMain; j++) {
		const r5_display_connector_info& connector = sBootConnectors[j];
		if (connector.index != sMain.connector || connector.edidSize < 128
			|| gDisplay[0] == NULL)
			continue;
		edid_decode(&gDisplay[0]->edidData, (const edid1_raw*)connector.edid);
		info.has_edid = true;
		report("main screen EDID from connector %" B_PRIu32 ": %.3s %04x",
			connector.index, gDisplay[0]->edidData.vendor.manufacturer,
			(unsigned)gDisplay[0]->edidData.vendor.prod_id);
	}

	for (uint32 j = 0; j < sBootConnectorCount; j++) {
		const r5_display_connector_info& connector = sBootConnectors[j];
		if ((sHaveMain && connector.index == sMain.connector)
			|| sOutputCount >= kMaxOutputs)
			continue;
		core_output& output = sOutputs[sOutputCount++];
		memset(&output, 0, sizeof(output));
		output.connector = connector.index;
		output.type = connector.type;
		output_take_edid(output, connector);
		for (uint32 i = 0; i < count; i++) {
			if (shown[i].connector == connector.index) {
				output.mirrored = true;
				output.mode = shown[i].mode;
				output.buffer = shown[i].buffer;
				output.ownAddress = shown[i].buffer.gpuAddress;
			}
		}
		report("output %" B_PRIu32 ": connector %" B_PRIu32 " type %" B_PRIu32
			", %s, %" B_PRIu32 " modes", sOutputCount - 1, output.connector,
			output.type, output.connected ? "connected" : "empty",
			output.modeCount);
	}
	sOutputsReady = true;

	if (sOutputCount > 0) {
		atomic_set(&sDisplayStop, 0);
		sOutputPollSem = create_sem(0, "display core hot plug");
		sOutputPollThread = spawn_thread(outputs_poll_thread,
			"display core hot plug", B_LOW_PRIORITY, NULL);
		if (sOutputPollThread >= 0)
			resume_thread(sOutputPollThread);
	}
}


static uint32
output_count_hook()
{
	return sOutputCount;
}


static status_t
get_output_hook(uint32 index, r5_display_output_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sOutputLock);
	if (index >= sOutputCount) {
		outputs_unlock();
		return B_BAD_INDEX;
	}
	const core_output& output = sOutputs[index];
	memset(info, 0, sizeof(*info));
	info->index = index;
	const char* kind = "Unknown";
	switch (output.type) {
		case R5_DISPLAY_CONNECTOR_HDMI: kind = "HDMI-A"; break;
		case R5_DISPLAY_CONNECTOR_DP: kind = "DP"; break;
		case R5_DISPLAY_CONNECTOR_EDP: kind = "eDP"; break;
		case R5_DISPLAY_CONNECTOR_DVI: kind = "DVI-D"; break;
		case R5_DISPLAY_CONNECTOR_VGA: kind = "VGA"; break;
	}
	// Numbered per kind, as Linux names connectors (HDMI-A-1, DP-1, DP-2).
	uint32 number = 1;
	for (uint32 i = 0; i < index; i++) {
		if (sOutputs[i].type == output.type)
			number++;
	}
	snprintf(info->connector, sizeof(info->connector), "%s-%" B_PRIu32, kind,
		number);
	info->connected = output.connected;
	info->active = output.active;
	info->hasEdid = output.connected;
	if (info->hasEdid)
		edid_decode(&info->edid, (const edid1_raw*)output.edid);
	for (uint32 i = 0; i < output.modeCount; i++)
		output_display_mode(output.modes[i], &info->modes[i]);
	info->modeCount = output.modeCount;
	outputs_unlock();
	return B_OK;
}


// The fields app_server compares (R5OutputHWInterface::_IsListed()), so a
// mode it accepts is one this accelerant accepts.
static bool
same_timing(const display_mode& a, const display_mode& b)
{
	return a.timing.pixel_clock == b.timing.pixel_clock
		&& a.timing.h_display == b.timing.h_display
		&& a.timing.h_total == b.timing.h_total
		&& a.timing.v_display == b.timing.v_display
		&& a.timing.v_total == b.timing.v_total;
}


static status_t
set_output_mode_hook(uint32 index, const display_mode* mode,
	r5_display_output_buffer* buffer)
{
	if (mode == NULL || buffer == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sOutputLock);
	if (index >= sOutputCount || !sOutputs[index].connected) {
		outputs_unlock();
		return B_NOT_ALLOWED;
	}
	core_output& output = sOutputs[index];
	const r5_display_mode* wanted = NULL;
	for (uint32 i = 0; i < output.modeCount && wanted == NULL; i++) {
		display_mode listed;
		output_display_mode(output.modes[i], &listed);
		if (same_timing(listed, *mode))
			wanted = &output.modes[i];
	}
	if (wanted == NULL) {
		outputs_unlock();
		return B_BAD_VALUE;
	}

	// The scanout reads linear rows of a multiple of 64 pixels.
	uint32 width = wanted->hActive;
	uint32 height = wanted->vActive;
	uint32 bytesPerRow = ((width + 63) & ~63u) * 4;
	uint64 bytes = (uint64)bytesPerRow * height;
	// VRAM from the pool is not given back; the buffer of an output is
	// kept for a later mode of the same size or smaller.
	if (output.cpu == NULL || output.bufferBytes < bytes) {
		uint64 offset = 0;
		uint8* cpu = NULL;
		status_t status = radeon_vram_alloc(bytes, 64 * 1024, &offset, &cpu);
		if (status != B_OK || cpu == NULL) {
			report("output %" B_PRIu32 ": no VRAM for %" B_PRIu64 " bytes",
				index, bytes);
			outputs_unlock();
			return B_NO_MEMORY;
		}
		output.cpu = cpu;
		output.bufferBytes = bytes;
		output.ownAddress = sFbStart + offset;
	}
	memset(output.cpu, 0, bytes);
	// A new mode shows the output's own buffer again (flip_hook).
	output.buffer.gpuAddress = output.ownAddress;

	core_output previous = output;
	output.mode = *wanted;
	output.buffer.width = width;
	output.buffer.height = height;
	output.buffer.bytesPerRow = bytesPerRow;
	output.buffer.format = R5_DISPLAY_FORMAT_XRGB8888;
	output.active = true;
	output.mirrored = false;
	report("output %" B_PRIu32 ": %ux%u, %" B_PRIu32 " kHz, buffer 0x%"
		B_PRIx64, index, width, height, wanted->pixelClockKHz,
		output.buffer.gpuAddress);
	status_t status = B_OK;
	if (outputs_commit() != 0) {
		// Back to what was shown before.
		output.mode = previous.mode;
		output.buffer = previous.buffer;
		output.active = previous.active;
		output.mirrored = previous.mirrored;
		outputs_commit();
		status = B_ERROR;
	} else {
		buffer->bits = output.cpu;
		buffer->bytesPerRow = bytesPerRow;
		buffer->width = width;
		buffer->height = height;
		buffer->space = B_RGB32;
	}
	atomic_add(&sOutputGeneration, 1);
	outputs_unlock();
	return status;
}


static status_t
output_off_hook(uint32 index)
{
	pthread_mutex_lock(&sOutputLock);
	if (index >= sOutputCount) {
		outputs_unlock();
		return B_BAD_INDEX;
	}
	core_output& output = sOutputs[index];
	if (output.active || output.mirrored) {
		output.active = false;
		output.mirrored = false;
		report("output %" B_PRIu32 ": off", index);
		outputs_commit();
		atomic_add(&sOutputGeneration, 1);
	}
	outputs_unlock();
	return B_OK;
}


static uint32
outputs_generation_hook()
{
	return (uint32)atomic_get(&sOutputGeneration);
}


// #pragma mark - Page flip


/*
 * GPU performance round 1, A2 and A3 (docs/GPU-ARCHITECTURE.md, "Scanout
 * buffers and page flip"): app_server shows a GPU buffer of its own
 * (R5_GPU_SCANOUT_BO, R5_GPU_SCANOUT_NEW) on a screen, at the next
 * vertical blank.
 * As Linux's amdgpu_dm_commit_planes() for a flip that is not async: only
 * the plane address changes (dc_update_planes_and_stream with flip_addr,
 * flip_immediate false, a fast update), so DCN latches it at the next
 * blank (DCSURF_FLIP_CONTROL SURFACE_FLIP_TYPE 0). Linux waits out the
 * blank before its target vblank because a flip carries a target; here the
 * caller flips only after the GPU finished the buffer, so the first blank
 * that latches it is the right one. R5 has no flip interrupt: the caller
 * polls flip_pending_hook (hubp_is_flip_pending).
 *
 * The flipped address is kept in the commit list, so a commit for another
 * screen (hot plug) keeps showing it; a mode change of the screen puts its
 * own buffer back.
 */
static r5_display_buffer*
flip_screen(uint32 index, uint32* connector, uint64* ownAddress,
	bool** logged)
{
	if (index == R5_DISPLAY_MAIN_SCREEN) {
		if (!sHaveMain)
			return NULL;
		*connector = sMain.connector;
		*ownAddress = sMainOwnAddress;
		*logged = &sMainFlipLogged;
		return &(sMain.buffer);
	}
	if (index >= sOutputCount || !sOutputs[index].connected
		|| !sOutputs[index].active)
		return NULL;
	*connector = sOutputs[index].connector;
	*ownAddress = sOutputs[index].ownAddress;
	*logged = &sOutputs[index].flipLogged;
	return &(sOutputs[index].buffer);
}


static status_t
flip_hook(uint32 index, uint64 displayOffset, uint32 width, uint32 height,
	uint32 bytesPerRow)
{
	radeon_shared_info& info = *gInfo->shared_info;
	pthread_mutex_lock(&sOutputLock);
	uint32 connector = 0;
	uint64 ownAddress = 0;
	bool* logged = NULL;
	r5_display_buffer* shown = flip_screen(index, &connector, &ownAddress,
		&logged);
	if (shown == NULL) {
		outputs_unlock();
		return B_BAD_INDEX;
	}
	uint64 address = ownAddress;
	if (displayOffset != R5_DISPLAY_FLIP_OWN
		&& index == R5_DISPLAY_MAIN_SCREEN) {
		// A screen that mirrors the main screen reads the boot frame buffer
		// too; it would get every second frame.
		for (uint32 i = 0; i < sOutputCount; i++) {
			if (!sOutputs[i].mirrored)
				continue;
			if (!*logged) {
				*logged = true;
				report("flip: screen %" B_PRId32 " refused, output %" B_PRIu32
					" mirrors it", (int32)index, i);
			}
			outputs_unlock();
			return B_NOT_ALLOWED;
		}
	}
	if (displayOffset != R5_DISPLAY_FLIP_OWN) {
		// Only the address changes: the plane keeps its size and pitch.
		uint64 bytes = (uint64)bytesPerRow * height;
		if (width != shown->width || height != shown->height
			|| bytesPerRow != shown->bytesPerRow || (displayOffset & 255) != 0
			|| displayOffset > info.vram_window_bytes
			|| bytes > info.vram_window_bytes - displayOffset) {
			if (!*logged) {
				*logged = true;
				report("flip: screen %" B_PRId32 " refused %" B_PRIu32 "x%"
					B_PRIu32 " pitch %" B_PRIu32 " at +0x%" B_PRIx64
					", the screen is %" B_PRIu32 "x%" B_PRIu32 " pitch %"
					B_PRIu32, (int32)index, width, height, bytesPerRow,
					displayOffset, shown->width, shown->height,
					shown->bytesPerRow);
			}
			outputs_unlock();
			return B_BAD_VALUE;
		}
		address = sFbStart + displayOffset;
	}
	r5_display_buffer wanted = *shown;
	wanted.gpuAddress = address;
	if (screens_are_off()) {
		shown->gpuAddress = address;
		outputs_unlock();
		return B_OK;
	}
	int status = r5_display_flip(sDisplay, connector, &wanted);
	if (status == 0)
		shown->gpuAddress = address;
	if (status != 0 || !*logged) {
		*logged = true;
		report("flip: screen %" B_PRId32 " connector %" B_PRIu32 " to 0x%"
			B_PRIx64 "%s: %s", (int32)index, connector, address,
			address == ownAddress ? " (own)" : "",
			status == 0 ? "done" : "FAILED");
	}
	outputs_unlock();
	return status == 0 ? B_OK : B_ERROR;
}


static int32
flip_pending_hook(uint32 index)
{
	pthread_mutex_lock(&sOutputLock);
	uint32 connector = 0;
	uint64 ownAddress = 0;
	bool* logged = NULL;
	int32 pending = B_BAD_INDEX;
	if (screens_are_off()) {
		pending = 0;
			// no screen reads a buffer now
	} else if (flip_screen(index, &connector, &ownAddress, &logged) != NULL) {
		pending = r5_display_flip_pending(sDisplay, connector);
		if (pending < 0)
			pending = B_ERROR;
	}
	outputs_unlock();
	return pending;
}


// #pragma mark - Hardware pointer


/*
 * The mouse pointer drawn by the display hardware (#5609), on with
 * "hardware_cursor true" in the radeon_hd settings. Linux 7.2.11 is the
 * reference: amdgpu_dm_plane_handle_cursor_update() gives Display Core a
 * VRAM buffer of linear ARGB8888 with premultiplied alpha, its pitch equal
 * to its width and 64, 128 or 256 pixels (dm_check_cursor_fb()), at most
 * max_cursor_size (256 on DCN 2.1), and the image's top left in the
 * screen's own pixels. Linux gives every new image a new buffer and lets
 * the old one go only after the display has moved off it; here three
 * buffers of the largest size take turns, and a buffer is written again
 * only a full frame after the display stopped reading it.
 *
 * app_server's cursor pixels are already premultiplied (CursorManager and
 * _AdoptDragBitmap() premultiply, and its software cursor blends them that
 * way), so they go to the display as they are; B_RGB32 is opaque.
 *
 * Haiku hands over the pointer's point and its hot spot; the top left is
 * the point less the hot spot less the screen's place on the desktop. The
 * pointer is set on the main screen and on every output app_server placed
 * (R5_DISPLAY_CURSOR_PLACES); an output that mirrors the boot frame buffer
 * shows it where the main screen does.
 *
 * Every DC call holds sOutputLock, as Linux holds dc_lock. A move or a
 * show never waits for it: a commit (link training on a hot plug) can hold
 * it for long while app_server holds its screen lock. The move is kept and
 * set by whoever lets go of the lock next (outputs_unlock()).
 */
static const uint32 kCursorMaxSide = 256;
static const int32 kCursorBuffers = 3;
static uint8* sCursorCpu[kCursorBuffers];
static uint64 sCursorGpu[kCursorBuffers];
static bigtime_t sCursorLeft[kCursorBuffers];	// when the display left it
static int32 sCursorShown = -1;		// the buffer of the image, -1: none
static uint32 sCursorSide;			// that image's width, height and pitch
static int32 sCursorHotX;
static int32 sCursorHotY;
static int32 sCursorX;				// the pointer's point on the desktop
static int32 sCursorY;
static int32 sCursorVisible;
static int32 sCursorPending;		// a move or show waits for the lock
static int32 sMainLeft;
static int32 sMainTop;
static uint32 sCursorRefused;		// one report per refusal, not per move


/*!	Sets the pointer on one screen; sOutputLock is held. False when the
	screen refused the image.
*/
static bool
cursor_program_on(uint32 connector, int32 left, int32 top, bool visible)
{
	r5_display_cursor_state cursor;
	memset(&cursor, 0, sizeof(cursor));
	if (sCursorShown >= 0) {
		cursor.gpuAddress = sCursorGpu[sCursorShown];
		cursor.width = sCursorSide;
		cursor.height = sCursorSide;
		cursor.bytesPerRow = sCursorSide * 4;
	}
	cursor.x = atomic_get(&sCursorX) - sCursorHotX - left;
	cursor.y = atomic_get(&sCursorY) - sCursorHotY - top;
	cursor.visible = visible && atomic_get(&sCursorVisible) != 0
		&& sCursorShown >= 0;
	return r5_display_cursor(sDisplay, connector, &cursor) == 0;
}


//!	Sets the pointer on every screen that shows something; sOutputLock held.
static void
cursor_program_locked()
{
	atomic_set(&sCursorPending, 0);
	if (!sHardwareCursor || sDisplay == NULL || !sHaveMain
		|| sCursorShown < 0 || screens_are_off())
		return;
	bool ok = cursor_program_on(sMain.connector, sMainLeft, sMainTop, true);
	for (uint32 i = 0; i < sOutputCount; i++) {
		const core_output& output = sOutputs[i];
		if (!output.connected || (!output.active && !output.mirrored))
			continue;
		if (output.mirrored) {
			ok &= cursor_program_on(output.connector, sMainLeft, sMainTop,
				true);
		} else {
			ok &= cursor_program_on(output.connector, output.left, output.top,
				output.placed);
		}
	}
	if (!ok && sCursorRefused++ == 0)
		report("cursor: a screen refused the hardware pointer");
}


/*!	Lets go of sOutputLock, after setting a move or a show that came while
	it was held. A move that comes between the check and the unlock is set
	here too, unless another thread holds the lock by then; that one sets it.
*/
static void
outputs_unlock()
{
	while (true) {
		if (atomic_get(&sCursorPending) != 0)
			cursor_program_locked();
		pthread_mutex_unlock(&sOutputLock);
		if (atomic_get(&sCursorPending) == 0
			|| pthread_mutex_trylock(&sOutputLock) != 0)
			return;
	}
}


//!	The longest frame of the screens that show something; sOutputLock held.
static bigtime_t
cursor_frame_locked()
{
	bigtime_t longest = 16667;
	const r5_display_mode* modes[1 + kMaxOutputs];
	uint32 count = 0;
	if (sHaveMain)
		modes[count++] = &sMain.mode;
	for (uint32 i = 0; i < sOutputCount; i++) {
		if (sOutputs[i].connected
			&& (sOutputs[i].active || sOutputs[i].mirrored))
			modes[count++] = &sOutputs[i].mode;
	}
	for (uint32 i = 0; i < count; i++) {
		const r5_display_mode& mode = *modes[i];
		if (mode.pixelClockKHz == 0)
			continue;
		bigtime_t frame = (bigtime_t)mode.hTotal * mode.vTotal * 1000
			/ mode.pixelClockKHz;
		if (frame > longest)
			longest = frame;
	}
	return longest;
}


static status_t
cursor_buffers_locked()
{
	if (sCursorCpu[0] != NULL)
		return B_OK;
	// A page, as amdgpu's buffers; the display reads them through the frame
	// buffer window (sFbStart), like the outputs' buffers.
	uint64 bytes = kCursorMaxSide * kCursorMaxSide * 4;
	for (int32 i = 0; i < kCursorBuffers; i++) {
		uint64 offset = 0;
		uint8* cpu = NULL;
		if (radeon_vram_alloc(bytes, 4096, &offset, &cpu) != B_OK
			|| cpu == NULL) {
			report("cursor: no VRAM for the pointer (%" B_PRIu64 " bytes)",
				bytes);
			for (int32 j = 0; j < kCursorBuffers; j++)
				sCursorCpu[j] = NULL;
			return B_NO_MEMORY;
		}
		sCursorCpu[i] = cpu;
		sCursorGpu[i] = sFbStart + offset;
		sCursorLeft[i] = 0;
	}
	report("cursor: hardware pointer, buffers at 0x%" B_PRIx64 ", 0x%"
		B_PRIx64 " and 0x%" B_PRIx64 ", at most %" B_PRIu32 " pixels",
		sCursorGpu[0], sCursorGpu[1], sCursorGpu[2],
		r5_display_cursor_max(sDisplay));
	return B_OK;
}


/*!	Shows an image of width x height 32-bit premultiplied pixels. alpha
	false: every pixel is opaque (B_RGB32).
*/
static status_t
cursor_set_image(uint16 width, uint16 height, uint16 hotX, uint16 hotY,
	const uint8* bits, uint32 bytesPerRow, bool alpha)
{
	uint32 max = r5_display_cursor_max(sDisplay);
	if (max > kCursorMaxSide)
		max = kCursorMaxSide;
	if (width == 0 || height == 0 || width > max || height > max
		|| bits == NULL)
		return B_BAD_VALUE;
	uint32 side = 64;
	while (side < width || side < height)
		side *= 2;

	pthread_mutex_lock(&sOutputLock);
	status_t status = cursor_buffers_locked();
	if (status != B_OK) {
		outputs_unlock();
		return status;
	}
	// The buffer the display left longest ago; it is written only a whole
	// frame after that, so the display reads no half-written image.
	int32 next = -1;
	for (int32 i = 0; i < kCursorBuffers; i++) {
		if (i != sCursorShown && (next < 0 || sCursorLeft[i] < sCursorLeft[next]))
			next = i;
	}
	bigtime_t ready = sCursorLeft[next] + cursor_frame_locked() + 1000;
	bigtime_t now = system_time();
	if (sCursorLeft[next] != 0 && now < ready)
		snooze(ready - now);

	uint32* target = (uint32*)sCursorCpu[next];
	memset(target, 0, (size_t)side * side * 4);
	for (uint32 y = 0; y < height; y++) {
		const uint32* source = (const uint32*)(bits + (size_t)y * bytesPerRow);
		uint32* row = target + (size_t)y * side;
		// B_RGBA32 is B, G, R, A in memory, as ARGB8888
		for (uint32 x = 0; x < width; x++)
			row[x] = alpha ? source[x] : (source[x] | 0xff000000);
	}
	int32 previous = sCursorShown;
	sCursorShown = next;
	sCursorSide = side;
	sCursorHotX = hotX;
	sCursorHotY = hotY;
	sCursorRefused = 0;
	cursor_program_locked();
	if (previous >= 0)
		sCursorLeft[previous] = system_time();
	if (sCursorRefused != 0) {
		// The pointer goes off on every screen; app_server draws it then.
		int32 visible = atomic_get(&sCursorVisible);
		atomic_set(&sCursorVisible, 0);
		cursor_program_locked();
		atomic_set(&sCursorVisible, visible);
		sCursorLeft[next] = system_time();
		sCursorShown = -1;
		status = B_ERROR;
	}
	outputs_unlock();
	return status;
}


static status_t
set_cursor_bitmap_hook(uint16 width, uint16 height, uint16 hotX, uint16 hotY,
	color_space space, uint16 bytesPerRow, const uint8* bits)
{
	if (space != B_RGBA32 && space != B_RGB32)
		return B_BAD_VALUE;
	if (bytesPerRow < (uint32)width * 4)
		return B_BAD_VALUE;
	return cursor_set_image(width, height, hotX, hotY, bits, bytesPerRow,
		space == B_RGBA32);
}


/*!	A BeOS cursor as two masks of one bit per pixel (AccelerantHWInterface
	makes them from the BeOS data: XOR is the colour bit, AND the inverse of
	the mask bit). AND 0 XOR 0 is white, 0 1 black; with AND 1 the BeOS mask
	bit is 0, which the Be Book calls transparent, whatever the colour bit.
*/
static status_t
set_cursor_shape_hook(uint16 width, uint16 height, uint16 hotX, uint16 hotY,
	const uint8* andMask, const uint8* xorMask)
{
	if (width == 0 || height == 0 || width > 64 || height > 64
		|| andMask == NULL || xorMask == NULL)
		return B_BAD_VALUE;
	uint32 maskBytesPerRow = (width + 7) / 8;
	uint32 image[64 * 64];
	for (uint32 y = 0; y < height; y++) {
		for (uint32 x = 0; x < width; x++) {
			uint32 byte = y * maskBytesPerRow + x / 8;
			uint8 bit = 0x80 >> (x % 8);
			bool andBit = (andMask[byte] & bit) != 0;
			bool xorBit = (xorMask[byte] & bit) != 0;
			uint32 pixel = 0;
			if (!andBit)
				pixel = xorBit ? 0xff000000 : 0xffffffff;
			image[y * width + x] = pixel;
		}
	}
	return cursor_set_image(width, height, hotX, hotY, (const uint8*)image,
		(uint32)width * 4, true);
}


static void
move_cursor_hook(uint16 x, uint16 y)
{
	atomic_set(&sCursorX, x);
	atomic_set(&sCursorY, y);
	atomic_set(&sCursorPending, 1);
	if (pthread_mutex_trylock(&sOutputLock) == 0)
		outputs_unlock();
}


static void
show_cursor_hook(bool visible)
{
	atomic_set(&sCursorVisible, visible ? 1 : 0);
	atomic_set(&sCursorPending, 1);
	if (pthread_mutex_trylock(&sOutputLock) == 0)
		outputs_unlock();
}


static status_t
cursor_places_hook(int32 mainLeft, int32 mainTop,
	const r5_display_cursor_place* places, uint32 count)
{
	if (count > 0 && places == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sOutputLock);
	sMainLeft = mainLeft;
	sMainTop = mainTop;
	for (uint32 i = 0; i < sOutputCount; i++)
		sOutputs[i].placed = false;
	status_t status = B_OK;
	for (uint32 i = 0; i < count; i++) {
		if (places[i].index >= sOutputCount) {
			status = B_BAD_INDEX;
			continue;
		}
		core_output& output = sOutputs[places[i].index];
		output.placed = true;
		output.left = places[i].left;
		output.top = places[i].top;
	}
	report("cursor: main screen at %" B_PRId32 ",%" B_PRId32 ", %" B_PRIu32
		" further screens placed", mainLeft, mainTop, count);
	cursor_program_locked();
	outputs_unlock();
	return status;
}


// #pragma mark - Retrace


/*
 * The retrace semaphore (B_ACCELERANT_RETRACE_SEMAPHORE): BScreen's
 * WaitForRetrace(), the compositor's paced frame and Vulkan's FIFO present
 * wait on it. radeon_hd has no display interrupt, so a thread reads where
 * the main screen is being scanned out (r5_display_scanout_position(),
 * Display Core's dc_stream_get_scanoutpos()), sleeps until its vertical
 * blank starts, and wakes the threads that wait at that moment, as
 * intel_extreme's release_vblank_sem() does from its interrupt. Without a
 * position it wakes them once per refresh by the clock. "display_retrace
 * false" in the radeon_hd settings turns it off; WaitForRetrace() then
 * reports B_UNSUPPORTED as before and the waiters pace by the clock.
 */
static sem_id sRetraceSem = -1;
static thread_id sRetraceThread = -1;
static uint32 sRetraceConnector;
static bigtime_t sRetraceFallback = 16667;
// GPU performance round 1, I4: with gpu_debug, how late the wake comes after
// the blank starts and how often the thread runs per frame, every 10 s. It
// decides whether the display interrupt is worth its own design.
static bool sRetraceStats = false;


static void
retrace_wake_waiters()
{
	int32 count = 0;
	if (get_sem_count(sRetraceSem, &count) == B_OK && count < 0)
		release_sem_etc(sRetraceSem, -count, 0);
}


static status_t
retrace_thread(void*)
{
	bigtime_t lastWake = 0;
	bool reported = false;
	bigtime_t statSince = system_time();
	uint32 statFrames = 0;
	uint32 statLoops = 0;
	uint32 statMissed = 0;
	bigtime_t statLate = 0;
	bigtime_t statLateMax = 0;
	while (atomic_get(&sDisplayStop) == 0) {
		r5_display_scanout where;
		pthread_mutex_lock(&sOutputLock);
		int status = r5_display_scanout_position(sDisplay, sRetraceConnector,
			&where);
		outputs_unlock();
		bigtime_t now = system_time();
		if (status != 0 || where.vTotal == 0 || where.hTotal == 0
			|| where.pixelClockKHz == 0 || where.vBlankStart >= where.vTotal) {
			if (!reported) {
				reported = true;
				report("retrace: no scanout position, paced by the clock");
			}
			snooze(sRetraceFallback);
			lastWake = system_time();
			retrace_wake_waiters();
			continue;
		}
		if (!reported) {
			reported = true;
			report("retrace: line %" B_PRIu32 " of %" B_PRIu32 ", blank %"
				B_PRIu32 "-%" B_PRIu32 ", %" B_PRIu32 " kHz", where.vPosition,
				where.vTotal, where.vBlankStart, where.vBlankEnd,
				where.pixelClockKHz);
		}
		double lineUs = (double)where.hTotal * 1000.0
			/ (double)where.pixelClockKHz;
		bigtime_t frameUs = (bigtime_t)(lineUs * where.vTotal);
		uint32 line = where.vPosition % where.vTotal;
		bool inBlank = where.vBlankStart > where.vBlankEnd
			? line >= where.vBlankStart || line < where.vBlankEnd
			: line >= where.vBlankStart && line < where.vBlankEnd;
		// Once per blank. A wake that came too late for the blank still
		// counts once a frame has passed, so no refresh is left out.
		statLoops++;
		if ((inBlank && now - lastWake > frameUs / 2)
			|| now - lastWake > frameUs + frameUs / 4) {
			lastWake = now;
			retrace_wake_waiters();
			if (sRetraceStats) {
				// lines already scanned in the blank, as time
				uint32 into = inBlank
					? (line + where.vTotal - where.vBlankStart) % where.vTotal
					: 0;
				bigtime_t late = inBlank ? (bigtime_t)(into * lineUs) : frameUs;
				statFrames++;
				statLate += late;
				if (late > statLateMax)
					statLateMax = late;
				if (!inBlank)
					statMissed++;
			}
		}
		if (sRetraceStats && now - statSince >= 10000000) {
			if (statFrames > 0) {
				report("retrace: 10 s frames %" B_PRIu32 " loops/frame %"
					B_PRIu32 ".%" B_PRIu32 " late us avg %" B_PRId64 " max %"
					B_PRId64 " by clock %" B_PRIu32, statFrames,
					statLoops / statFrames, (statLoops * 10 / statFrames) % 10,
					statLate / statFrames, statLateMax, statMissed);
			}
			statSince = now;
			statFrames = statLoops = statMissed = 0;
			statLate = statLateMax = 0;
		}
		uint32 lines = (where.vBlankStart + where.vTotal - line)
			% where.vTotal;
		if (lines == 0)
			lines = where.vTotal;
		bigtime_t sleep = (bigtime_t)(lines * lineUs);
		// Wake a little early and read the line again; snooze() can be
		// late by a scheduler tick.
		if (sleep > 1500)
			sleep -= 1000;
		snooze(sleep > 50 ? sleep : 50);
	}
	return B_OK;
}


static sem_id
retrace_semaphore_hook()
{
	return sRetraceSem;
}


static void
retrace_start(const r5_display_output* shown, uint32 count)
{
	void* settings = load_driver_settings("radeon_hd");
	bool wanted = true;
	if (settings != NULL) {
		wanted = get_driver_boolean_parameter(settings, "display_retrace",
			true, true);
		sRetraceStats = get_driver_boolean_parameter(settings, "gpu_debug",
			false, true);
		unload_driver_settings(settings);
	}
	if (!wanted || count == 0) {
		report("retrace: off");
		return;
	}
	// The panel when there is one, as for the main screen; else the first.
	uint32 pick = 0;
	for (uint32 i = 0; i < count; i++) {
		for (uint32 j = 0; j < sBootConnectorCount; j++) {
			if (sBootConnectors[j].index == shown[i].connector
				&& sBootConnectors[j].type == R5_DISPLAY_CONNECTOR_EDP) {
				pick = i;
				i = count;
				break;
			}
		}
	}
	const r5_display_mode& mode = shown[pick].mode;
	if (mode.pixelClockKHz != 0 && mode.hTotal != 0 && mode.vTotal != 0) {
		sRetraceFallback = (bigtime_t)((double)mode.hTotal * mode.vTotal
			* 1000.0 / mode.pixelClockKHz);
	}
	sRetraceConnector = shown[pick].connector;
	sRetraceSem = create_sem(0, "radeon_hd retrace");
	if (sRetraceSem < 0)
		return;
	sRetraceThread = spawn_thread(retrace_thread, "radeon_hd retrace",
		B_URGENT_DISPLAY_PRIORITY, NULL);
	if (sRetraceThread < 0) {
		delete_sem(sRetraceSem);
		sRetraceSem = -1;
		return;
	}
	resume_thread(sRetraceThread);
	report("retrace: connector %" B_PRIu32, sRetraceConnector);
}


// #pragma mark - Screens off and on


static int
display_power(bool on)
{
	bigtime_t start = system_time();
	output_marker(true);
	int status = r5_display_power(sDisplay, on);
	output_marker(false);
	report("sleep: screens %s: %s, %" B_PRId64 " ms", on ? "on" : "off",
		status == 0 ? "done" : "FAILED", (system_time() - start) / 1000);
	return status;
}


/*!	Another screen may be why a commit fails, for example a monitor that was
	changed while the screens were off: the main screen alone. The others are then off;
	app_server sees that and starts each of them once more
	(R5OutputHWInterface::_Poll()). sOutputLock is held.
*/
static int
commit_main_alone()
{
	uint32 others = 0;
	for (uint32 i = 0; i < sOutputCount; i++) {
		if (sOutputs[i].connected && (sOutputs[i].active || sOutputs[i].mirrored))
			others++;
	}
	if (!sHaveMain || others == 0)
		return -1;
	report("screens on: the main screen alone, without %" B_PRIu32 " other(s)",
		others);
	int status = outputs_commit(true);
	if (status != 0)
		return status;
	for (uint32 i = 0; i < sOutputCount; i++) {
		sOutputs[i].active = false;
		sOutputs[i].mirrored = false;
	}
	atomic_add(&sOutputGeneration, 1);
	return 0;
}


/*!	The screens on again as they were, after a sleep with the engine first
	("engine"). It is tried twice, and then with the main screen alone: without a
	picture the computer is of no use to anybody. sOutputLock is held.
*/
static int
screens_back(bool engine)
{
	int status = -1;
	bool ready = !engine;
	for (int32 i = 0; i < 2 && status != 0; i++) {
		if (engine)
			ready = display_power(true) == 0;
		if (ready)
			status = outputs_commit();
	}
	if (status != 0 && ready)
		status = commit_main_alone();
	return status;
}


/*!	All screens off for a sleep, or on again (r5_display_outputs.h), also when
	they were off by dpms_set_hook() before: the power service sees by the
	picture whether the computer can be used. When they do not come on, they
	count as asleep: the other hooks leave an engine alone that does not run, and
	the next call for the screens tries it again.
*/
static status_t
display_sleep_hook(bool sleep)
{
	pthread_mutex_lock(&sOutputLock);
	status_t result = B_OK;
	bool back = !sleep && sDisplayAsleep;
	if (sleep && !sDisplayAsleep) {
		if (display_power(false) == 0)
			sDisplayAsleep = true;
		else {
			result = B_ERROR;
			back = true;
		}
	}
	if (back) {
		sDisplayAsleep = false;
		sDisplayDark = false;
			// or outputs_commit() does nothing
		if (screens_back(true) != 0) {
			sDisplayAsleep = true;
			result = B_DEV_NOT_READY;
		}
	}
	outputs_unlock();
	return result;
}


/*!	B_SET_DPMS_MODE: the screens go off without a sleep, by the timer or the lid.
	As Linux 7.2.11 does it (amdgpu_dm: a commit of 0 streams, and on again a
	commit of the same streams; docs/DISPLAY-CORE.md, "Only the screens off"):
	that turns off the backlight and the power of the panel too, and the engine
	runs on. A panel or monitor has one kind of off here, so B_DPMS_STAND_BY and
	B_DPMS_SUSPEND are that one.
*/
static status_t
dpms_set_hook(uint32 mode)
{
	bool dark = mode != B_DPMS_ON;
	status_t result = B_OK;
	pthread_mutex_lock(&sOutputLock);
	if (!sDisplayAsleep && dark != sDisplayDark) {
		// During a sleep: they are off, and come on with the wake.
		bigtime_t start = system_time();
		int status;
		if (dark) {
			output_marker(true);
			status = r5_display_commit(sDisplay, NULL, 0);
			output_marker(false);
			sDisplayDark = status == 0;
			if (status != 0)
				screens_back(false);
		} else {
			sDisplayDark = false;
				// or outputs_commit() does nothing
			status = screens_back(false);
			sDisplayDark = status != 0;
		}
		if (status != 0)
			result = B_ERROR;
		report("screens %s: %s, %" B_PRId64 " ms", dark ? "off" : "on",
			status == 0 ? "done" : "FAILED", (system_time() - start) / 1000);
	}
	outputs_unlock();
	return result;
}


static uint32
dpms_mode_hook()
{
	pthread_mutex_lock(&sOutputLock);
	uint32 mode = screens_are_off() ? B_DPMS_OFF : B_DPMS_ON;
	outputs_unlock();
	return mode;
}


static int32
main_built_in_hook()
{
	for (uint32 i = 0; i < sBootConnectorCount; i++) {
		if (sBootConnectors[i].index == sMain.connector)
			return sBootConnectors[i].type == R5_DISPLAY_CONNECTOR_EDP ? 1 : 0;
	}
	return 0;
}


bool
r5_display_core_runs()
{
	return sHaveMain;
}


void*
r5_display_core_output_hook(uint32 feature)
{
	// The retrace semaphore needs only the main screen's commit.
	if (feature == B_ACCELERANT_RETRACE_SEMAPHORE)
		return sRetraceSem >= 0 ? (void*)retrace_semaphore_hook : NULL;
	// The flip of the main screen needs only that commit too.
	if (feature == R5_DISPLAY_FLIP)
		return sHaveMain ? (void*)flip_hook : NULL;
	if (feature == R5_DISPLAY_FLIP_PENDING)
		return sHaveMain ? (void*)flip_pending_hook : NULL;
	if (feature == R5_DISPLAY_SLEEP)
		return sHaveMain ? (void*)display_sleep_hook : NULL;
	if (feature == B_SET_DPMS_MODE)
		return sHaveMain ? (void*)dpms_set_hook : NULL;
	if (feature == B_DPMS_MODE)
		return sHaveMain ? (void*)dpms_mode_hook : NULL;
	if (feature == R5_DISPLAY_MAIN_BUILT_IN) {
		return sHaveMain && sBootConnectorCount > 0
			? (void*)main_built_in_hook : NULL;
	}
	// Without Display Core (or when the VRAM check failed) there are no
	// further outputs and app_server keeps one screen.
	if (!sOutputsReady)
		return NULL;
	// #5609: the hardware pointer needs the VRAM check too (its buffers are
	// read through the frame buffer window) and an engine that has one.
	if (sHardwareCursor && sHaveMain && r5_display_cursor_max(sDisplay) > 0) {
		switch (feature) {
			case B_SET_CURSOR_SHAPE:
				return (void*)set_cursor_shape_hook;
			case B_SET_CURSOR_BITMAP:
				return (void*)set_cursor_bitmap_hook;
			case B_MOVE_CURSOR:
				return (void*)move_cursor_hook;
			case B_SHOW_CURSOR:
				return (void*)show_cursor_hook;
			case R5_DISPLAY_CURSOR_PLACES:
				return (void*)cursor_places_hook;
		}
	}
	switch (feature) {
		case R5_DISPLAY_OUTPUT_COUNT:
			return (void*)output_count_hook;
		case R5_GET_DISPLAY_OUTPUT:
			return (void*)get_output_hook;
		case R5_SET_DISPLAY_OUTPUT_MODE:
			return (void*)set_output_mode_hook;
		case R5_DISPLAY_OUTPUT_OFF:
			return (void*)output_off_hook;
		case R5_DISPLAY_OUTPUTS_GENERATION:
			return (void*)outputs_generation_hook;
	}
	return NULL;
}


status_t
r5_display_core_start()
{
	radeon_shared_info& info = *gInfo->shared_info;
	if (radeon_hd_uses_dce(info.chipsetID) || !display_core_wanted())
		return B_OK;

	sReport = open_in_place("radeon_hd_display_core_report", &sReportSize);
	sReportOffset = 0;
	if (sReport >= 0 && sReportSize == 0)
		ftruncate(sReport, 0);

	// The marker says "1" while a start runs and "0" when it came back.
	off_t markerSize = 0;
	int marker = open_in_place("radeon_hd_display_core_marker", &markerSize);
	if (marker >= 0) {
		char state = 0;
		if (pread(marker, &state, 1, 0) == 1 && state == '1') {
			write_flag(marker, "0", markerSize);
			close(marker);
			report("the last start did not finish; Display Core is skipped this"
				" once, the firmware scanout stays");
			return B_OK;
		}
		write_flag(marker, "1", markerSize);
	}

	// The frame buffer window and the boot frame buffer, as the firmware
	// left them.
	uint64 fbStart = (uint64)(Read32(OUT, kDcnVmFbLocationBase) & 0xffffff)
		<< 24;
	uint64 fbEnd = ((uint64)(Read32(OUT, kDcnVmFbLocationTop) & 0xffffff)
		<< 24) | 0xffffff;
	uint64 fbPhysical = (uint64)(Read32(OUT, kDcnVmFbOffset) & 0xffffff) << 24;
	uint64 surface = ((uint64)Read32(OUT, kHubp0SurfaceAddressHigh) << 32)
		| Read32(OUT, kHubp0SurfaceAddress);
	// The row length comes from the kernel's frame buffer details. Stick
	// 72: the firmware's DCSURF_SURFACE_PITCH read 0x780; plus 1 gave 1921
	// pixels and Display Core refused the plane ("Pitch support failed
	// validation"). The register is only the fallback.
	uint32 pitchRegister = Read32(OUT, kHubp0SurfacePitch) & 0x3fff;
	uint32 pitchPixels = info.bytes_per_row != 0 ? info.bytes_per_row / 4
		: pitchRegister;
	report("start: %04" B_PRIx32 " rev 0x%02" B_PRIx32 ", fb 0x%" B_PRIx64
		"-0x%" B_PRIx64 " at 0x%" B_PRIx64 ", boot surface 0x%" B_PRIx64
		" pitch %" B_PRIu32 " (bytes per row %" B_PRIu32 ", register 0x%"
		B_PRIx32 ")", info.pciID, info.pciRev, fbStart, fbEnd, fbPhysical,
		surface, pitchPixels, info.bytes_per_row, pitchRegister);

	r5_display_host host;
	memset(&host, 0, sizeof(host));
	host.size = sizeof(host);
	host.read32 = host_read32;
	host.write32 = host_write32;
	host.now_ns = host_now_ns;
	host.delay_us = host_delay_us;
	host.log = host_log;
	host.bios_execute = host_bios_execute;
	host.bios_table_revision = host_bios_table_revision;
	// The DMCUB runs when the kernel's PSP pass loaded it
	// (dcn_psp_dmub_first) and set VRAM aside for its windows; then the
	// VBIOS steps go to the firmware, as on Linux. Otherwise they go to the
	// AtomBIOS interpreter.
	report("dmcub: psp loaded %" B_PRIu32 ", version 0x%08" B_PRIx32
		", status 0x%" B_PRIx32 ", window %" B_PRIu64 " bytes at 0x%" B_PRIx64
		", used by the engine: %s", info.dmub_psp_loaded, info.dmub_fw_version,
		info.dmub_psp_status, info.dmub_window_bytes, info.dmub_window_mc,
		sUseDmub ? "yes" : "no (display_core_dmub false)");
	// Where the PSP put the DMCUB code: it programs code windows 0 and 1
	// itself (Linux skips its own copy then, amdgpu_dm.c). On Linux CW0 is
	// 0x8_2fb00000 and CW1 follows it. These lines show whether R5's PSP
	// pass did the same, before anything else touches the DMCUB. Byte
	// offsets from Linux 7.2.11's state of this GPU.
	{
		static const struct { const char* name; uint32 offset; } kCw[] = {
			{ "cw0 base", 0x19c3c }, { "cw0 top", 0x19c5c },
			{ "cw0 offset", 0x19c7c }, { "cw0 offset high", 0x19c80 },
			{ "cw1 base", 0x19c40 }, { "cw1 top", 0x19c60 },
			{ "cw1 offset", 0x19c84 }, { "cw1 offset high", 0x19c88 },
		};
		for (size_t i = 0; i < sizeof(kCw) / sizeof(kCw[0]); i++) {
			report("dmcub: %s 0x%08" B_PRIx32, kCw[i].name,
				Read32(OUT, kCw[i].offset));
		}
	}
	// Stick 72: with the DMUB service on, a firmware command failed during
	// the commit ("DMCUB error"); stick 71, without it, brought the HDMI
	// link up. Until that error is understood the engine runs without DMUB
	// unless the settings say "display_core_dmub true".
	if (sUseDmub && info.dmub_psp_loaded != 0 && info.dmub_window_bytes != 0) {
		host.firmware_load = host_firmware_load;
		host.firmware_release = host_firmware_release;
		host.gpu_alloc = host_gpu_alloc;
		host.gpu_free = host_gpu_free;
	}
	// No read_edid: the engine reads EDID over its own DDC and AUX.

	r5_display_device device;
	memset(&device, 0, sizeof(device));
	device.vendor = 0x1002;
	device.device = info.pciID;
	device.revision = info.pciRev;
	device.videoBios = gInfo->rom;
	uint32 biosSize = (gInfo->rom != NULL && info.rom_size >= 3)
		? (uint32)gInfo->rom[2] * 512u : 0;
	if (biosSize > info.rom_size)
		biosSize = info.rom_size;
	device.videoBiosSize = biosSize;
	device.fbStart = fbStart;
	device.fbEnd = fbEnd;
	device.fbPhysical = fbPhysical;
	// AGP off (bottom above top), no GART for scanout: the frame buffer is
	// in VRAM, reached through the system aperture as the firmware does.
	device.agpStart = 0xffffff000000ull;
	device.agpEnd = 0;
	device.memoryWidth = 64;
	device.scanoutFromSystemMemory = false;

	report("step: open (dc_create)");
	r5_display_register_engine(&r5_display_engine_amd);
	sDisplay = r5_display_open(&host, &device);
	if (sDisplay == NULL) {
		report("no engine for this GPU, or it did not open");
		if (marker >= 0) {
			write_flag(marker, "0", markerSize);
			close(marker);
		}
		return B_ERROR;
	}
	report("engine %s", r5_display_engine_name(sDisplay));

	report("step: hardware start (DMUB off, dc_hardware_init, system context)");
	if (r5_display_start(sDisplay) != 0) {
		report("start failed");
		if (marker >= 0) {
			write_flag(marker, "0", markerSize);
			close(marker);
		}
		return B_ERROR;
	}

	r5_display_output outputs[4];
	uint32 count = 0;
	uint32 connectors = r5_display_connector_count(sDisplay);
	// The boot frame buffer is as wide as its pitch and as high as the
	// panel's mode (the firmware sets the panel's native mode). Without a
	// panel, 1080 lines.
	uint32 bootWidth = pitchPixels;
	uint32 bootHeight = 0;
	for (uint32 i = 0; i < connectors && count < 4; i++) {
		r5_display_connector_info connector;
		if (r5_display_detect(sDisplay, i, &connector) != 0)
			continue;
		output_note_connector(connector);
		if (!connector.connected)
			continue;
		r5_display_mode mode;
		if (!r5_display_edid_preferred_mode(connector.edid,
				connector.edidSize, &mode)) {
			report("connector %" B_PRIu32 ": no preferred mode in its EDID", i);
			continue;
		}
		report("connector %" B_PRIu32 " type %" B_PRIu32 ": %ux%u, %"
			B_PRIu32 " kHz", i, connector.type, mode.hActive, mode.vActive,
			mode.pixelClockKHz);
		if (connector.type == R5_DISPLAY_CONNECTOR_EDP && bootHeight == 0)
			bootHeight = mode.vActive;
		r5_display_output& output = outputs[count++];
		output.connector = i;
		output.mode = mode;
		output.buffer.gpuAddress = surface;
		output.buffer.bytesPerRow = pitchPixels * 4;
		output.buffer.format = R5_DISPLAY_FORMAT_XRGB8888;
	}
	if (bootHeight == 0)
		bootHeight = 1080;
	// Every screen shows the boot frame buffer, never more of memory than
	// that buffer: a larger mode shows it in its top left corner.
	for (uint32 i = 0; i < count; i++) {
		r5_display_output& output = outputs[i];
		output.buffer.width = output.mode.hActive < bootWidth
			? output.mode.hActive : bootWidth;
		output.buffer.height = output.mode.vActive < bootHeight
			? output.mode.vActive : bootHeight;
	}
	report("boot frame buffer %" B_PRIu32 "x%" B_PRIu32 " at 0x%" B_PRIx64,
		bootWidth, bootHeight, surface);

	report("step: commit (streams, then planes)");
	int status = count > 0 ? r5_display_commit(sDisplay, outputs, count) : -1;
	report("commit of %" B_PRIu32 " screens: %s", count,
		status == 0 ? "done" : "FAILED");
	if (status == 0) {
		outputs_after_boot(outputs, count, fbStart, surface);
		retrace_start(outputs, count);
	}

	if (marker >= 0) {
		write_flag(marker, "0", markerSize);
		close(marker);
	}
	return status == 0 ? B_OK : B_ERROR;
}


void
r5_display_core_uninit()
{
	atomic_set(&sDisplayStop, 1);
	if (sOutputPollSem >= 0) {
		delete_sem(sOutputPollSem);
		sOutputPollSem = -1;
	}
	status_t ignored = B_OK;
	if (sOutputPollThread >= 0) {
		wait_for_thread(sOutputPollThread, &ignored);
		sOutputPollThread = -1;
	}
	if (sRetraceThread >= 0) {
		wait_for_thread(sRetraceThread, &ignored);
		sRetraceThread = -1;
	}
	if (sRetraceSem >= 0) {
		delete_sem(sRetraceSem);
		sRetraceSem = -1;
	}
	atomic_set(&sDisplayStop, 0);
}
