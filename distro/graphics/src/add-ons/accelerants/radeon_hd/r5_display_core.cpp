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
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "accelerant.h"
#include "atom.h"

#include <R5Display.h>
#include <R5DisplayAmd.h>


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


static bool
settings_path(const char* name, char* path, size_t size)
{
	// Room for "/kernel/drivers/" and the file name.
	char directory[B_PATH_NAME_LENGTH - 64];
	if (find_directory(B_USER_SETTINGS_DIRECTORY, -1, false, directory,
			sizeof(directory)) != B_OK)
		return false;
	return snprintf(path, size, "%s/kernel/drivers/%s", directory, name)
		< (int)size;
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
	bool wanted = false;
	void* settings = load_driver_settings("radeon_hd");
	if (settings != NULL) {
		wanted = get_driver_boolean_parameter(settings, "display_core", false,
			true);
		sDebug = get_driver_boolean_parameter(settings, "display_core_debug",
			false, true);
		sUseDmub = get_driver_boolean_parameter(settings, "display_core_dmub",
			false, true);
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
	device.videoBiosSize = gInfo->rom != NULL ? gInfo->rom[2] * 512 : 0;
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
		if (r5_display_detect(sDisplay, i, &connector) != 0
			|| !connector.connected)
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

	if (marker >= 0) {
		write_flag(marker, "0", markerSize);
		close(marker);
	}
	return status == 0 ? B_OK : B_ERROR;
}
