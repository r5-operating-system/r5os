/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * Version-neutral part of the DCN display track (docs/DISPLAY-DCN.md).
 *
 * - The version table: the radeon_hd device table (driver.cpp) gives each
 *   PCI ID its display version (RHD_DISPLAY_DCN, major, minor). This file
 *   maps that version to one dcn_ops; a later generation adds a row and its
 *   own dcnNN_*.cpp files, nothing else.
 * - The crash marker and the switch-off for this boot.
 * - The DCN lock. Only this file takes it. It is never held together with a
 *   GPU lock: no DCN path calls into the GFX9, GART or RADV code.
 * - The VBIOS gpio_pin_lut lookup (atomfirmware.h atom_gpio_pin_lut_v2_1, as
 *   bios_parser2.c get_gpio_i2c_info() and bios_parser_get_gpio_pin_info()
 *   read it) and the EDID helpers.
 */


#include "dcn_display.h"
#include <r5_display_outputs.h>

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <Debug.h>
#include <OS.h>
#include <FindDirectory.h>
#include <driver_settings.h>

#include "accelerant.h"
#include "accelerant_protos.h"
#include "bios.h"
#include "connector.h"
#include "edid.h"


#define DCNLOG(x...) _sPrintf("radeon_hd: dcn: " x)


struct dcn_version {
	uint8			major;
	uint8			minor;
	const dcn_ops*	ops;
};

// The one table from display version to code. The PCI IDs that have this
// version are in the radeon_hd device table, nowhere else.
static const dcn_version kDcnVersions[] = {
	{ 2, 1, &gDcn21Ops },
};


struct dcn_records {
	bool	hasI2c;
	uint8	i2cId;
	bool	hasHpd;
	uint8	hpdPin;
};

static dcn_records sRecords[ATOM_MAX_SUPPORTED_DEVICE];
static pthread_mutex_t sDcnLock = PTHREAD_MUTEX_INITIALIZER;
static bool sDcnOff = false;
static char sMarkerPath[B_PATH_NAME_LENGTH];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static char sStepPath[B_PATH_NAME_LENGTH];
	// round 8 step log, next to the marker (dcn_step())
static char sReportPath[B_PATH_NAME_LENGTH];
	// round 12: the boot test's report, next to the marker (dcn_report())
static char sReport[24576];
// Round 13: the access log (defined further down).
void dcn_access_log_start();
void dcn_access_log_flush();
void dcn_access_log_stop(const char* why);
static size_t sReportLength;
static bool sReportFull;
// SPDX-SnippetEnd
static uint64 sSettingsGeneration = 0;

// atomfirmware.h: master data table format 2, gpio_pin_lut is index 12
// (atom_master_list_of_data_tables_v2_1). gpio_general_populate() uses the
// same index.
static const int kGpioPinLutIndex = 12;
static const uint32 kPinBytes = 8;


void
dcn_note_i2c_record(uint32 connectorIndex, uint8 i2cId)
{
	if (connectorIndex >= ATOM_MAX_SUPPORTED_DEVICE)
		return;
	sRecords[connectorIndex].hasI2c = true;
	sRecords[connectorIndex].i2cId = i2cId;
}


void
dcn_note_hpd_record(uint32 connectorIndex, uint8 pinId)
{
	if (connectorIndex >= ATOM_MAX_SUPPORTED_DEVICE)
		return;
	sRecords[connectorIndex].hasHpd = true;
	sRecords[connectorIndex].hpdPin = pinId;
}


bool
dcn_vbios_pin_lookup(uint8 gpioId, uint32* regIndex, uint8* bitShift)
{
	uint16 size = 0;
	uint8 frev = 0;
	uint8 crev = 0;
	uint16 offset = 0;
	if (atom_parse_data_header(gAtomContext, kGpioPinLutIndex, &size, &frev,
			&crev, &offset) != B_OK)
		return false;
	// bios_parser2.c get_gpio_i2c_info() only knows content revision 1.
	if (crev != 1 || size < 4 + kPinBytes)
		return false;
	// The table must lie inside the VBIOS image
	// (bios_parser2.c GET_IMAGE checks against bios_size).
	uint32 romSize = gInfo->shared_info->rom_size;
	if (gAtomContext == NULL || gAtomContext->bios == NULL || romSize == 0
		|| (uint32)offset + (uint32)size > romSize)
		return false;

	const uint8* table = gAtomContext->bios + offset;
	uint32 count = (size - 4) / kPinBytes;
	for (uint32 i = 0; i < count; i++) {
		const uint8* pin = table + 4 + i * kPinBytes;
		if (pin[6] != gpioId)
			continue;
		*regIndex = (uint32)pin[0] | ((uint32)pin[1] << 8)
			| ((uint32)pin[2] << 16) | ((uint32)pin[3] << 24);
		*bitShift = pin[4];
		return true;
	}
	return false;
}


// Round 14c: a number from the radeon_hd settings ("dcn_plane_hold_ms").
uint32
dcn_setting_uint32(const char* name, uint32 defaultValue)
{
	uint32 value = defaultValue;
	void* settings = load_driver_settings("radeon_hd");
	if (settings != NULL) {
		const char* text = get_driver_parameter(settings, name, NULL, NULL);
		if (text != NULL)
			value = (uint32)strtoul(text, NULL, 0);
		unload_driver_settings(settings);
	}
	return value;
}


bool
dcn_setting(const char* name, bool defaultValue)
{
	bool value = defaultValue;
	void* settings = load_driver_settings("radeon_hd");
	if (settings != NULL) {
		value = get_driver_boolean_parameter(settings, name, defaultValue,
			true);
		unload_driver_settings(settings);
	}
	return value;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
dcn_lock()
{
	pthread_mutex_lock(&sDcnLock);
}


void
dcn_unlock()
{
	pthread_mutex_unlock(&sDcnLock);
}
// SPDX-SnippetEnd


void
dcn_switch_off(const char* why)
{
	if (!sDcnOff)
		DCNLOG("off for this boot: %s; the panel stays on the firmware "
			"picture\n", why);
	sDcnOff = true;
}


bool
dcn_is_off()
{
	return sDcnOff;
}


// The crash marker -----------------------------------------------------------


// The settings generation: a change of either radeon_hd settings file (the
// stick's boot-next writes one) gives DCN one new try.
static uint64
dcn_settings_generation()
{
	uint64 generation = 0;
	const directory_which dirs[] = {
		B_USER_SETTINGS_DIRECTORY, B_SYSTEM_SETTINGS_DIRECTORY
	};
	for (size_t i = 0; i < B_COUNT_OF(dirs); i++) {
		char path[B_PATH_NAME_LENGTH];
		if (find_directory(dirs[i], -1, false, path, sizeof(path)) != B_OK)
			continue;
		strlcat(path, "/kernel/drivers/radeon_hd", sizeof(path));
		struct stat st;
		if (stat(path, &st) == 0)
			generation += (uint64)st.st_mtim.tv_sec * 1000003ull
				+ (uint64)st.st_mtim.tv_nsec + (uint64)st.st_size;
	}
	return generation;
}


static bool
dcn_marker_write(const char* text)
{
	int fd = open(sMarkerPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return false;
	ssize_t length = (ssize_t)strlen(text);
	bool ok = write(fd, text, length) == length;
	// The marker must be on the disk before the step runs.
	ok = fsync(fd) == 0 && ok;
	close(fd);
	// Round 13: fsync() alone is not enough. BFS's fsync is
	// Inode::Sync(), file_cache_sync(): the file's data only. The new size
	// and blocks of a truncated or appended file stay in the BFS journal,
	// and the USB stick's own cache is not flushed, until the next journal
	// flush. sync() commits the journal of every volume and sends
	// B_FLUSH_DRIVE_CACHE (vfs.cpp, Journal.cpp). Without it, stick 67 and
	// 68 kept older steps and reports after a hang.
	sync();
	return ok;
}


// Returns false when DCN must stay off this boot.
static bool
dcn_marker_start()
{
	sSettingsGeneration = dcn_settings_generation();

	// Leaves room for the file name in sMarkerPath.
	char dir[B_PATH_NAME_LENGTH - 32];
	if (find_directory(B_SYSTEM_SETTINGS_DIRECTORY, -1, false, dir,
			sizeof(dir)) != B_OK || access(dir, W_OK) != 0) {
		if (find_directory(B_USER_SETTINGS_DIRECTORY, -1, true, dir,
				sizeof(dir)) != B_OK) {
			dcn_switch_off("no directory for the crash marker");
			return false;
		}
	}
	snprintf(sMarkerPath, sizeof(sMarkerPath), "%s/radeon_hd_dcn_marker",
		dir);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Round 8: the steps of the last head start, then a new log.
	snprintf(sStepPath, sizeof(sStepPath), "%s/radeon_hd_dcn_steps", dir);
	FILE* steps = fopen(sStepPath, "r");
	if (steps != NULL) {
		char line[96];
		while (fgets(line, sizeof(line), steps) != NULL)
			DCNLOG("last start step: %s", line);
		fclose(steps);
		unlink(sStepPath);
	}
	// Round 12: the boot test's report of the last start, kept as .prev
	// for boot-next and read-stick-logs.py.
	snprintf(sReportPath, sizeof(sReportPath), "%s/radeon_hd_dcn_report",
		dir);
	FILE* report = fopen(sReportPath, "r");
	if (report != NULL) {
		char line[256];
		while (fgets(line, sizeof(line), report) != NULL)
			DCNLOG("last report: %s", line);
		fclose(report);
		char previous[B_PATH_NAME_LENGTH];
		snprintf(previous, sizeof(previous), "%s.prev", sReportPath);
		rename(sReportPath, previous);
	}
// SPDX-SnippetEnd

	FILE* file = fopen(sMarkerPath, "r");
	if (file == NULL)
		return true;
	char state[16] = "";
	char step[32] = "";
	unsigned long long generation = 0;
	int fields = fscanf(file, "%15s %31s %llu", state, step, &generation);
	fclose(file);
	if (fields != 3) {
		unlink(sMarkerPath);
		return true;
	}

	if (generation != sSettingsGeneration) {
		DCNLOG("marker \"%s %s\" is from older settings, DCN tries again\n",
			state, step);
		unlink(sMarkerPath);
		return true;
	}
	if (strcmp(state, "armed") == 0) {
		DCNLOG("the last start did not finish step %s (crash or hang)\n",
			step);
		char text[96];
		snprintf(text, sizeof(text), "failed %s %llu\n", step, generation);
		dcn_marker_write(text);
	} else
		DCNLOG("step %s failed before with these settings\n", step);
	dcn_switch_off("crash marker; change the radeon_hd settings to try again");
	return false;
}


bool
dcn_marker_arm(const char* step)
{
	char text[96];
	snprintf(text, sizeof(text), "armed %s %llu\n", step,
		(unsigned long long)sSettingsGeneration);
	if (dcn_marker_write(text))
		return true;
	// Without the marker on the disk a crash in this step could repeat at
	// every start: the step does not run.
	dcn_switch_off("the crash marker could not be written");
	return false;
}


// Round 14c: set by dcn_guard_trip(); the "failed" marker it wrote must
// survive the dcn_marker_clear() after the head start.
static bool sMarkerKeep = false;


void
dcn_marker_clear()
{
	if (sMarkerKeep)
		return;
	unlink(sMarkerPath);
	// Round 13: a removed marker must stay removed after a power-off too.
	sync();
}


// Round 14c (stick 70): a guard trip left nothing on the disk, so every
// start repeated it and the panel stayed black. Now the marker says
// "failed guard-<step>" with the settings generation: the next start with
// the same settings switches DCN off (dcn_marker_start()), the panel keeps
// the firmware picture and the desktop comes up; changed settings (the next
// boot-next step) try again.
void
dcn_guard_trip(const char* step)
{
	// One word for the marker's "%15s %31s %llu" (dcn_marker_start()).
	char word[25];
	strlcpy(word, step, sizeof(word));
	for (char* c = word; *c != 0; c++) {
		if (*c == ' ' || *c == '(' || *c == ')')
			*c = '-';
	}
	char text[96];
	snprintf(text, sizeof(text), "failed guard-%s %llu\n", word,
		(unsigned long long)sSettingsGeneration);
	dcn_marker_write(text);
	sMarkerKeep = true;
	dcn_switch_off("the panel guard tripped");
}


// Round 14: a record file next to the marker (the state dump), filled with
// empty lines and committed with sync(), so later lines written in place
// with pwrite() change only data, which BFS's fsync() writes (no journal
// entry is needed for them). Returns the open descriptor or -1.
int
dcn_record_create(const char* name, size_t bytes)
{
	if (sMarkerPath[0] == 0)
		return -1;
	const char* slash = strrchr(sMarkerPath, '/');
	size_t dirLength = slash != NULL ? (size_t)(slash - sMarkerPath) : 0;
	char path[B_PATH_NAME_LENGTH];
	snprintf(path, sizeof(path), "%.*s/%s", (int)dirLength, sMarkerPath, name);
	int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return -1;
	char block[4096];
	memset(block, '\n', sizeof(block));
	for (size_t done = 0; done < bytes;) {
		size_t chunk = bytes - done < sizeof(block) ? bytes - done
			: sizeof(block);
		if (write(fd, block, chunk) != (ssize_t)chunk) {
			close(fd);
			return -1;
		}
		done += chunk;
	}
	fsync(fd);
	sync();
	return fd;
}


// Round 8 (docs/DISPLAY-DCN.md, "A freeze is named"): a step inside a
// marker. The marker is rewritten with a step counter, and the step is
// appended to radeon_hd_dcn_steps, both fsynced before the step runs, so a
// freeze in the middle of the head start names the last step on the next
// start. The step log of the last start is printed by dcn_marker_start().
static int32 sStepCount;


void
dcn_step(const char* step)
{
	sStepCount++;
	char name[32];
	// The marker reads at most 31 characters of the step name.
	snprintf(name, sizeof(name), "head-%02" B_PRId32 "-%s", sStepCount, step);
	// Round 13: the step line first, then the marker; the marker's sync()
	// puts both on the disk before the step runs.
	if (sStepPath[0] != 0) {
		int fd = open(sStepPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
		if (fd >= 0) {
			char line[96];
			int length = snprintf(line, sizeof(line), "%" B_PRId64 " %s\n",
				system_time(), name);
			if (length > 0 && write(fd, line, length) == length)
				fsync(fd);
			close(fd);
		}
	}
	// Round 13: the access log so far, synced with the marker below.
	dcn_access_log_flush();
	char text[96];
	snprintf(text, sizeof(text), "armed %s %llu\n", name,
		(unsigned long long)sSettingsGeneration);
	dcn_marker_write(text);
}


// After the head starts, the marker stays armed as "settle-head" for
// kSettleTime, so a black screen or freeze shortly after the head start is
// still named on the next start.
static const bigtime_t kSettleTime = 10000000;


static status_t
dcn_settle_thread(void*)
{
	snooze(kSettleTime);
	pthread_mutex_lock(&sDcnLock);
	FILE* file = fopen(sMarkerPath, "r");
	char state[16] = "";
	char step[32] = "";
	if (file != NULL) {
		if (fscanf(file, "%15s %31s", state, step) != 2)
			step[0] = 0;
		fclose(file);
	}
	if (strcmp(step, "settle-head") == 0) {
		unlink(sMarkerPath);
		DCNLOG("settle-head: 10 s after the head start, marker cleared\n");
	}
	pthread_mutex_unlock(&sDcnLock);
	return B_OK;
}


static void
dcn_settle_start()
{
	if (!dcn_marker_arm("settle-head"))
		return;
	thread_id thread = spawn_thread(dcn_settle_thread, "dcn settle",
		B_LOW_PRIORITY, NULL);
	if (thread < 0 || resume_thread(thread) != B_OK) {
		// Without the thread the marker would stay: clear it now.
		dcn_marker_clear();
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Round 11: for a DCN thread outside the probe (the DP hotplug watch) that
// armed and cleared a marker of its own: the "settle-head" marker of a
// head started less than 10 s ago would be gone, so it is armed again.
void
dcn_settle_rearm()
{
	dcn_settle_start();
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Round 12 (docs/DISPLAY-DCN.md, round 12): the boot test's report. Stick
// 67 lost every "boot test:" line: the syslog tail and the step log's last
// appends did not survive the power-off after a hang, the marker (rewritten
// whole and fsynced) did. The report is written the same way: the whole
// file again, fsynced, at every line. The next start prints it ("last
// report:") and keeps it as radeon_hd_dcn_report.prev.
void
dcn_report_reset()
{
	sReportLength = 0;
	sReportFull = false;
	sReport[0] = 0;
	if (sReportPath[0] != 0)
		unlink(sReportPath);
}


void
dcn_report(const char* format, ...)
{
	char line[320];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	DCNLOG("report: %s\n", line);
	size_t length = strlen(line);
	// The last 1 KiB is kept for the boot test's own lines (its CRCs and
	// result), so a long comparison can never push the verdict out.
	bool verdict = strncmp(line, "boot test:", 10) == 0;
	size_t limit = sizeof(sReport) - (verdict ? 0 : 1024);
	if (sReportLength + length + 2 > limit) {
		if (!sReportFull)
			DCNLOG("report full: further lines only in the syslog\n");
		sReportFull = true;
		return;
	}
	memcpy(sReport + sReportLength, line, length);
	sReportLength += length;
	sReport[sReportLength++] = '\n';
	sReport[sReportLength] = 0;
	if (sReportPath[0] == 0)
		return;
	int fd = open(sReportPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return;
	if (write(fd, sReport, sReportLength) == (ssize_t)sReportLength)
		fsync(fd);
	close(fd);
	// Round 13: see dcn_marker_write(); fsync() keeps only the data.
	sync();
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Round 13 (docs/DISPLAY-DCN.md, "The access log"): with "dcn_access_log
// true" every register access of the accelerant (_read32/_write32 in
// accelerant.h: DCN, the VBIOS SMU mailbox, MMHUB/GC reads, the DMUB
// registers, the VBIOS interpreter) from the probe until the first head is
// on is kept in memory and written to radeon_hd_dcn_access next to the
// marker, in mmiotrace's format, so scripts/dcn21-diff-linux.py compares
// it with Linux's trace: "R|W 4 <seconds> 31 0x<0xd0500000 + offset>
// 0x<value> 0x0 0" (0xd0500000 is the register BAR's address in Linux's
// trace; R5's own address differs and does not matter). Flushed and synced
// at every step and at the end, so a hang keeps everything up to the step
// it hung in. Accesses of the kernel driver (PSP, GFX, NBIO) are not in it.
struct r5_access {
	bigtime_t	time;
	uint32		offset;
	uint32		value;
	int32		state;	// 0 empty, 1 read, 2 write
};

volatile int32 gR5AccessLogOn = 0;
static r5_access* sAccess;
static int32 sAccessCount;
static int32 sAccessFlushed;
static const int32 kAccessMax = 262144;
static char sAccessPath[B_PATH_NAME_LENGTH];


void
r5_access_log(uint32 offset, uint32 value, bool write)
{
	r5_access* log = sAccess;
	if (log == NULL)
		return;
	int32 index = atomic_add(&sAccessCount, 1);
	if (index >= kAccessMax)
		return;
	log[index].time = system_time();
	log[index].offset = offset;
	log[index].value = value;
	atomic_set(&log[index].state, write ? 2 : 1);
}


void
dcn_access_log_start()
{
	if (sAccess != NULL || !dcn_setting("dcn_access_log", false)
			|| sMarkerPath[0] == 0)
		return;
	sAccess = (r5_access*)calloc(kAccessMax, sizeof(r5_access));
	if (sAccess == NULL) {
		DCNLOG("access log: no memory\n");
		return;
	}
	const char* slash = strrchr(sMarkerPath, '/');
	size_t dirLength = slash != NULL ? (size_t)(slash - sMarkerPath) : 0;
	snprintf(sAccessPath, sizeof(sAccessPath), "%.*s/radeon_hd_dcn_access",
		(int)dirLength, sMarkerPath);
	unlink(sAccessPath);
	sAccessFlushed = 0;
	atomic_set((int32*)&gR5AccessLogOn, 1);
	DCNLOG("access log: on, %s\n", sAccessPath);
}


// Appends the finished entries; the caller syncs (dcn_step does).
void
dcn_access_log_flush()
{
	if (sAccess == NULL)
		return;
	int32 count = atomic_get(&sAccessCount);
	if (count > kAccessMax)
		count = kAccessMax;
	int fd = open(sAccessPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
	if (fd < 0)
		return;
	char block[8192];
	size_t used = 0;
	int32 i = sAccessFlushed;
	for (; i < count; i++) {
		const r5_access& a = sAccess[i];
		if (atomic_get((int32*)&a.state) == 0)
			break;
		if (used > sizeof(block) - 96) {
			write(fd, block, used);
			used = 0;
		}
		used += snprintf(block + used, sizeof(block) - used,
			"%c 4 %" B_PRId64 ".%06" B_PRId64 " 31 0x%08" B_PRIx32 " 0x%"
			B_PRIx32 " 0x0 0\n", a.state == 2 ? 'W' : 'R', a.time / 1000000,
			a.time % 1000000, 0xd0500000u + a.offset, a.value);
	}
	if (used > 0)
		write(fd, block, used);
	fsync(fd);
	close(fd);
	sAccessFlushed = i;
}


void
dcn_access_log_stop(const char* why)
{
	if (sAccess == NULL || gR5AccessLogOn == 0)
		return;
	atomic_set((int32*)&gR5AccessLogOn, 0);
	dcn_access_log_flush();
	int32 count = atomic_get(&sAccessCount);
	DCNLOG("access log: off (%s), %" B_PRId32 " accesses%s\n", why, count,
		count > kAccessMax ? ", the rest not kept" : "");
	sync();
}
// SPDX-SnippetEnd


// EDID ---------------------------------------------------------------------


bool
dcn_timing_from_edid(const edid1_info* edid, uint32 maxKHz,
	dcn_timing* timing)
{
	for (int i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; i++) {
		const edid1_detailed_monitor* monitor = &edid->detailed_monitor[i];
		if (monitor->monitor_desc_type != EDID1_IS_DETAILED_TIMING)
			continue;
		const edid1_detailed_timing& t = monitor->data.detailed_timing;
		uint32 khz = (uint32)t.pixel_clock * 10;
		if (khz == 0 || t.interlaced || khz > maxKHz || t.h_active == 0
			|| t.v_active == 0 || t.h_sync_width == 0 || t.v_sync_width == 0) {
			DCNLOG("edid timing %ux%u %" B_PRIu32 " kHz%s skipped (limit %"
				B_PRIu32 " kHz, progressive)\n", (unsigned)t.h_active,
				(unsigned)t.v_active, khz, t.interlaced ? " interlaced" : "",
				maxKHz);
			continue;
		}
		timing->pixelKHz = khz;
		timing->hActive = t.h_active;
		timing->hTotal = (uint32)t.h_active + t.h_blank;
		timing->hFrontPorch = t.h_sync_off;
		timing->hSync = t.h_sync_width;
		timing->vActive = t.v_active;
		timing->vTotal = (uint32)t.v_active + t.v_blank;
		// apply_front_porch_workaround() (dcn10_optc.c): progressive needs
		// at least one front porch line.
		timing->vFrontPorch = t.v_sync_off > 0 ? t.v_sync_off : 1;
		timing->vSync = t.v_sync_width;
		// create_display_modes.cpp: digital separate sync (3), misc bit 0
		// is the horizontal and bit 1 the vertical polarity.
		timing->hPositive = t.sync == 3 && (t.misc & 1) != 0;
		timing->vPositive = t.sync == 3 && (t.misc & 2) != 0;
		if (timing->hFrontPorch + timing->hSync >= t.h_blank
			|| timing->vFrontPorch + timing->vSync >= t.v_blank
			|| timing->hTotal > 0x7fff || timing->vTotal > 0x7fff) {
			DCNLOG("edid timing %" B_PRIu32 "x%" B_PRIu32 " is out of range\n",
				timing->hActive, timing->vActive);
			continue;
		}
		return true;
	}
	return false;
}


static void
dcn_log_edid(uint32 id, const edid1_info* edid)
{
	char name[EDID1_EXTRA_STRING_LEN + 1] = "";
	const edid1_detailed_timing* timing = NULL;
	for (int i = 0; i < EDID1_NUM_DETAILED_MONITOR_DESC; i++) {
		const edid1_detailed_monitor* monitor = &edid->detailed_monitor[i];
		if (monitor->monitor_desc_type == EDID1_MONITOR_NAME && name[0] == 0) {
			memcpy(name, monitor->data.monitor_name, EDID1_EXTRA_STRING_LEN);
			name[EDID1_EXTRA_STRING_LEN] = 0;
			for (int c = 0; name[c] != 0; c++) {
				if (name[c] == '\n') {
					name[c] = 0;
					break;
				}
			}
			for (int c = (int)strlen(name) - 1; c >= 0 && name[c] == ' '; c--)
				name[c] = 0;
			// Printable ASCII only in the syslog.
			for (int c = 0; name[c] != 0; c++) {
				if (name[c] < 0x20 || name[c] > 0x7e)
					name[c] = '?';
			}
		} else if (monitor->monitor_desc_type == EDID1_IS_DETAILED_TIMING
			&& timing == NULL) {
			timing = &monitor->data.detailed_timing;
		}
	}

	_sPrintf("radeon_hd: dcn hdmi: connector %" B_PRIu32 " monitor \"%s\""
		" vendor %.3s product 0x%04x edid %u.%u\n", id,
		name[0] != 0 ? name : "?", edid->vendor.manufacturer,
		(unsigned)edid->vendor.prod_id, (unsigned)edid->version.version,
		(unsigned)edid->version.revision);

	if (timing == NULL || timing->pixel_clock == 0) {
		_sPrintf("radeon_hd: dcn hdmi: connector %" B_PRIu32
			" preferred mode none\n", id);
		return;
	}
	uint64 hTotal = (uint64)timing->h_active + timing->h_blank;
	uint64 vTotal = (uint64)timing->v_active + timing->v_blank;
	uint64 pixelHz = (uint64)timing->pixel_clock * 10000;
	uint64 centiHz = hTotal * vTotal > 0 ? pixelHz * 100 / (hTotal * vTotal) : 0;
	_sPrintf("radeon_hd: dcn hdmi: connector %" B_PRIu32 " preferred mode %ux%u"
		"%s %" B_PRIu64 ".%02" B_PRIu64 " Hz pixel clock %" B_PRIu32 " kHz\n",
		id, (unsigned)timing->h_active, (unsigned)timing->v_active,
		timing->interlaced ? "i" : "", centiHz / 100, centiHz % 100,
		(uint32)timing->pixel_clock * 10);
}


// The probe ----------------------------------------------------------------


static const dcn_ops*
dcn_find_ops()
{
	radeon_shared_info& info = *gInfo->shared_info;
	for (size_t i = 0; i < B_COUNT_OF(kDcnVersions); i++) {
		if (kDcnVersions[i].major == info.displayMajor
			&& kDcnVersions[i].minor == info.displayMinor)
			return kDcnVersions[i].ops;
	}
	return NULL;
}


// Round 10 (docs/DISPLAY-DCN.md, "Round 10: the desktop on the second
// screen"): the outputs app_server can use as further screens
// (r5_display_outputs.h). One per HDMI/DVI connector. "connected" follows
// the HPD pin: a 500 ms poll (Linux drm_kms_helper_poll() is the fallback
// for connectors without an HPD interrupt; R5 has no display interrupt
// handler) reads the EDID again on a rising edge and bumps the generation.
// Only modes the head can drive are listed: the plane of rounds 9 and 10 is
// the trace's 1920x1080@60 (dcn21_plane_1080p60.h), so a monitor lists that
// mode when its EDID has it, else no mode (and app_server leaves it out).
struct dcn_output {
	uint32						connector;
	dcn_connector_state			state;
	edid1_info					edid;
	bool						connected;
	bool						active;
	display_mode				mode;
	r5_display_output_buffer	buffer;
};

static const uint32 kMaxOutputs = 4;
static dcn_output sOutputs[kMaxOutputs];
static uint32 sOutputCount = 0;
static int32 sOutputGeneration = 1;
static const dcn_ops* sOps = NULL;
static thread_id sPollThread = -1;


static void
dcn_output_add(uint32 connector, const dcn_connector_state& state,
	const edid1_info& edid)
{
	if (sOutputCount >= kMaxOutputs)
		return;
	dcn_output& output = sOutputs[sOutputCount++];
	memset(&output, 0, sizeof(output));
	output.connector = connector;
	output.state = state;
	output.edid = edid;
	output.connected = state.edidFound && state.hpdHigh;
}


// The display_mode of an EDID detailed timing (the timing that
// dcn_timing_from_edid() hands the head), B_RGB32.
static void
dcn_mode_from_timing(const dcn_timing& t, display_mode* mode)
{
	memset(mode, 0, sizeof(*mode));
	mode->timing.pixel_clock = t.pixelKHz;
	mode->timing.h_display = t.hActive;
	mode->timing.h_sync_start = t.hActive + t.hFrontPorch;
	mode->timing.h_sync_end = t.hActive + t.hFrontPorch + t.hSync;
	mode->timing.h_total = t.hTotal;
	mode->timing.v_display = t.vActive;
	mode->timing.v_sync_start = t.vActive + t.vFrontPorch;
	mode->timing.v_sync_end = t.vActive + t.vFrontPorch + t.vSync;
	mode->timing.v_total = t.vTotal;
	mode->timing.flags = (t.hPositive ? B_POSITIVE_HSYNC : 0)
		| (t.vPositive ? B_POSITIVE_VSYNC : 0);
	mode->space = B_RGB32;
	mode->virtual_width = t.hActive;
	mode->virtual_height = t.vActive;
	mode->flags = B_8_BIT_DAC;
}


// The head drives the trace mode (see above); the EDID must offer it.
static bool
dcn_output_mode(const dcn_output& output, display_mode* mode)
{
	if (!output.connected)
		return false;
	dcn_timing t;
	if (!dcn_timing_from_edid(&output.edid, 600000, &t))
		return false;
	if (t.pixelKHz != 148500 || t.hActive != 1920 || t.vActive != 1080
		|| t.hTotal != 2200 || t.vTotal != 1125)
		return false;
	dcn_mode_from_timing(t, mode);
	return true;
}


void dcn_display_probe();


static uint32
dcn_output_count()
{
	// The probe runs once per accelerant; app_server may ask before the
	// first mode set has run it.
	dcn_display_probe();
	return sOutputCount;
}


static status_t
dcn_get_output(uint32 index, r5_display_output_info* info)
{
	if (info == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sDcnLock);
	if (index >= sOutputCount) {
		pthread_mutex_unlock(&sDcnLock);
		return B_BAD_INDEX;
	}
	const dcn_output& output = sOutputs[index];
	memset(info, 0, sizeof(*info));
	info->index = index;
	connector_info* connector = gConnector[output.connector];
	uint32 type = connector != NULL ? connector->type : 0;
	snprintf(info->connector, sizeof(info->connector), "%s-%" B_PRIu32,
		type == VIDEO_CONNECTOR_DVID || type == VIDEO_CONNECTOR_DVII
			? "DVI-D" : "HDMI-A", index + 1);
	info->connected = output.connected;
	info->active = output.active;
	info->hasEdid = output.connected && output.state.edidFound;
	if (info->hasEdid)
		info->edid = output.edid;
	display_mode mode;
	if (dcn_output_mode(output, &mode)) {
		info->modes[0] = mode;
		info->modeCount = 1;
	}
	pthread_mutex_unlock(&sDcnLock);
	return B_OK;
}


static bool
dcn_same_timing(const display_mode& a, const display_mode& b)
{
	return a.timing.pixel_clock == b.timing.pixel_clock
		&& a.timing.h_display == b.timing.h_display
		&& a.timing.v_display == b.timing.v_display
		&& a.timing.h_total == b.timing.h_total
		&& a.timing.v_total == b.timing.v_total;
}


static status_t
dcn_set_output_mode(uint32 index, const display_mode* mode,
	r5_display_output_buffer* buffer)
{
	if (mode == NULL || buffer == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sDcnLock);
	status_t status = B_OK;
	display_mode supported;
	if (index >= sOutputCount || sOps == NULL || dcn_is_off())
		status = B_NOT_ALLOWED;
	else if (!dcn_output_mode(sOutputs[index], &supported)
		|| !dcn_same_timing(supported, *mode))
		status = B_BAD_VALUE;
	else if (!dcn_marker_arm("head"))
		status = B_ERROR;
	else {
		dcn_output& output = sOutputs[index];
		status = sOps->head_start(&output.state, &output.edid,
			&output.buffer);
		dcn_access_log_stop(status == B_OK ? "app_server's head is on"
			: "app_server's head did not start");
		dcn_marker_clear();
		if (status == B_OK) {
			output.active = true;
			output.mode = supported;
			*buffer = output.buffer;
			atomic_add(&sOutputGeneration, 1);
			dcn_settle_start();
		} else
			dcn_switch_off("the second screen did not start");
	}
	pthread_mutex_unlock(&sDcnLock);
	DCNLOG("output %" B_PRIu32 " set mode: %s\n", index, strerror(status));
	return status;
}


static status_t
dcn_output_off(uint32 index)
{
	pthread_mutex_lock(&sDcnLock);
	status_t status = B_OK;
	if (index >= sOutputCount || sOps == NULL)
		status = B_BAD_INDEX;
	else if (sOutputs[index].active) {
		if (dcn_marker_arm("head-stop")) {
			sOps->head_stop();
			dcn_marker_clear();
		}
		sOutputs[index].active = false;
		atomic_add(&sOutputGeneration, 1);
	}
	pthread_mutex_unlock(&sDcnLock);
	DCNLOG("output %" B_PRIu32 " off: %s\n", index, strerror(status));
	return status;
}


static uint32
dcn_outputs_generation()
{
	return (uint32)atomic_get(&sOutputGeneration);
}


// The HPD poll. On a rising edge the connector is probed again (EDID); on a
// falling edge the output is disconnected. app_server then starts the head
// or stops it (R5_DISPLAY_OUTPUT_OFF).
static status_t
dcn_output_poll_thread(void*)
{
	while (true) {
		snooze(500000);
		pthread_mutex_lock(&sDcnLock);
		for (uint32 i = 0; i < sOutputCount && !dcn_is_off(); i++) {
			dcn_output& output = sOutputs[i];
			bool high = sOps->read_hpd(&output.state);
			if (high == output.connected)
				continue;
			if (high) {
				const dcn_records& records = sRecords[output.connector];
				edid1_info edid;
				memset(&edid, 0, sizeof(edid));
				dcn_connector_state state;
				memset(&state, 0, sizeof(state));
				if (sOps->probe_connector(output.connector, records.hasI2c,
						records.i2cId, records.hasHpd, records.hpdPin, &state,
						&edid) != B_OK || !state.edidFound) {
					// No EDID yet (a cable half in): the next poll tries again.
					continue;
				}
				output.state = state;
				output.edid = edid;
				output.connected = true;
				dcn_log_edid(output.connector, &edid);
			} else
				output.connected = false;
			atomic_add(&sOutputGeneration, 1);
			DCNLOG("output %" B_PRIu32 " hot plug: %s\n", i,
				output.connected ? "connected" : "disconnected");
		}
		pthread_mutex_unlock(&sDcnLock);
	}
	return B_OK;
}


static void
dcn_output_poll_start()
{
	if (sPollThread >= 0)
		return;
	sPollThread = spawn_thread(dcn_output_poll_thread, "dcn hot plug",
		B_LOW_PRIORITY, NULL);
	if (sPollThread >= 0)
		resume_thread(sPollThread);
	DCNLOG("hot plug poll: %s\n", sPollThread >= 0 ? "every 500 ms"
		: "could not start");
}


void*
dcn_display_output_hook(uint32 feature)
{
	switch (feature) {
		case R5_DISPLAY_OUTPUT_COUNT:
			return (void*)dcn_output_count;
		case R5_GET_DISPLAY_OUTPUT:
			return (void*)dcn_get_output;
		case R5_SET_DISPLAY_OUTPUT_MODE:
			return (void*)dcn_set_output_mode;
		case R5_DISPLAY_OUTPUT_OFF:
			return (void*)dcn_output_off;
		case R5_DISPLAY_OUTPUTS_GENERATION:
			return (void*)dcn_outputs_generation;
	}
	return NULL;
}


static void
dcn_probe_locked()
{
	const dcn_ops* ops = dcn_find_ops();
	if (ops == NULL) {
		DCNLOG("no code for DCN %u.%u, skipped\n",
			(unsigned)gInfo->shared_info->displayMajor,
			(unsigned)gInfo->shared_info->displayMinor);
		return;
	}
	if (!dcn_setting("dcn_hdmi_probe", true)) {
		DCNLOG("off (dcn_hdmi_probe false)\n");
		return;
	}
	if (!dcn_marker_start())
		return;
	// Round 13: the access log, from here to the first head being on.
	dcn_access_log_start();

	DCNLOG("%s\n", ops->name);

	// At most one diagnostic path per boot, named in the settings. The
	// marker names it on the disk before it runs, so a path that hangs the
	// machine is reported by the next start and not run again.
	char path[32] = "";
	void* settings = load_driver_settings("radeon_hd");
	if (settings != NULL) {
		const char* value = get_driver_parameter(settings, "dcn_probe_path",
			NULL, NULL);
		if (value != NULL)
			strlcpy(path, value, sizeof(path));
		unload_driver_settings(settings);
	}
	if (path[0] != 0) {
		char step[48];
		snprintf(step, sizeof(step), "path-%s", path);
		DCNLOG("dcn_probe_path %s: arming the marker, then the access\n",
			path);
		if (!dcn_marker_arm(step))
			return;
		ops->probe_path(path);
		dcn_marker_clear();
	}
	// Opt-in PSP DMUB load (docs/DISPLAY-DCN.md, rounds 5-6): off by default.
	// Armed behind the fsynced crash marker path-psp-dmub before asking the
	// kernel ioctl RADEON_R5_LOAD_DMUB to send GFX_FW_TYPE_DMUB (51) on the
	// already-live PSP GPCOM ring, so a hang never loops in the kernel.
	if (dcn_setting("dcn_psp_dmub", false)) {
		bool strip = dcn_setting("dcn_psp_dmub_strip", false);
		DCNLOG("dcn_psp_dmub: arming marker path-psp-dmub, requesting kernel"
			" PSP DMUB load (strip=%d)\n", strip ? 1 : 0);
		if (!dcn_marker_arm("path-psp-dmub"))
			return;
		radeon_r5_load_dmub req;
		memset(&req, 0, sizeof(req));
		req.magic = RADEON_PRIVATE_DATA_MAGIC;
		req.flags = strip ? 1u : 0u;
		int rc = ioctl(gInfo->device, RADEON_R5_LOAD_DMUB, &req, sizeof(req));
		int err = rc == 0 ? B_OK : errno;
		dcn_marker_clear();
		DCNLOG("dcn_psp_dmub: ioctl rc=%d (%s) ver=0x%08" B_PRIx32
			" psp_status=0x%" B_PRIx32 " fence=0x%" B_PRIx32
			" already=%" B_PRIu32 " flags=0x%" B_PRIx32 "\n",
			rc, strerror(err), req.version, req.psp_status, req.fence_seen,
			req.already_run, req.flags);
	}
	// Check register access BEFORE log_pipes(): each non-answering DCN read
	// takes ~139 ms on the 5625U, so running log_pipes() first added ~9.5 s
	// of timeouts per boot. No DCN register is written before the registers
	// are known to answer (stick 1 of PR 4712).
	if (!dcn_marker_arm("pipes"))
		return;
	char why[128] = "";
	status_t access = ops->check_access(why, sizeof(why));
	if (access != B_OK) {
		dcn_marker_clear();
		DCNLOG("registers do not answer: %s\n", why);
		dcn_switch_off("the display registers do not answer");
		return;
	}
	DCNLOG("registers answer: %s\n", why);
	if (ops->dmub_hw_init != NULL)
		ops->dmub_hw_init();
	ops->log_pipes();
	dcn_marker_clear();

	bool started = false;
	bool dpStarted = false;
	bool dpProbed = false;
	uint32 found = 0;
	uint32 dpFound = 0;
	for (uint32 id = 0; id < ATOM_MAX_SUPPORTED_DEVICE && !dcn_is_off(); id++) {
		connector_info* connector = gConnector[id];
		if (connector == NULL || !connector->valid)
			continue;
		uint32 type = connector->type;
		const dcn_records& records = sRecords[id];
		if (type == VIDEO_CONNECTOR_DP) {
			dpFound++;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// DisplayPort over USB-C (dcn21_dp.cpp), every step opt-in.
			if (ops->dp_probe == NULL || !dcn_setting("dcn_dp_aux", false)) {
				DCNLOG("connector %" B_PRIu32 ": DP (hpd %s 0x%x, i2c/aux %s"
					" 0x%x; dcn_dp_aux false)\n", id,
					records.hasHpd ? "yes" : "no", records.hpdPin,
					records.hasI2c ? "yes" : "no", records.i2cId);
				continue;
			}
			if (!dcn_marker_arm("dp-probe"))
				break;
			status_t dpStatus = ops->dp_probe(id, records.hasI2c,
				records.i2cId, records.hasHpd, records.hpdPin);
			dcn_marker_clear();
			dpProbed = true;
			if (dpStatus == B_IO_ERROR) {
				dcn_switch_off("the DP probe lost the registers");
				break;
			}
			if (dpStatus != B_OK || dpStarted
				|| !dcn_setting("dcn_dp_modeset", false))
				continue;
			dpStarted = true;
			if (!dcn_marker_arm("dp-head"))
				break;
			dpStatus = ops->dp_start(id);
			dcn_marker_clear();
			DCNLOG("connector %" B_PRIu32 ": DP head %s\n", id,
				strerror(dpStatus));
			if (dpStatus != B_OK && dpStatus != B_DEV_NOT_READY && dpStatus != B_NOT_SUPPORTED
				&& dpStatus != B_BUSY && dpStatus != B_NOT_ALLOWED)
				dcn_switch_off("the DP head did not start");
			// SPDX-SnippetEnd
			continue;
		}
		if (type != VIDEO_CONNECTOR_HDMIA && type != VIDEO_CONNECTOR_HDMIB
			&& type != VIDEO_CONNECTOR_DVID && type != VIDEO_CONNECTOR_DVII)
			continue;
		found++;

		dcn_connector_state state;
		edid1_info edid;
		memset(&state, 0, sizeof(state));
		memset(&edid, 0, sizeof(edid));
		if (!dcn_marker_arm("hotplug"))
			break;
		status_t status = ops->probe_connector(id, records.hasI2c,
			records.i2cId, records.hasHpd, records.hpdPin, &state, &edid);
		dcn_marker_clear();
		if (status != B_OK) {
			dcn_switch_off("hotplug probe failed");
			break;
		}
		// Round 10: every HDMI/DVI connector is an output for app_server,
		// also while nothing is plugged in (hot plug).
		dcn_output_add(id, state, edid);
		if (!state.edidFound)
			continue;
		dcn_log_edid(id, &edid);

		// With multi_screen app_server starts the head (as its second
		// screen); dcn_hdmi_modeset alone is the boot test of rounds 2-9.
		if (started || !dcn_setting("dcn_hdmi_modeset", false)
			|| dcn_setting("multi_screen", false))
			continue;
		started = true;
		if (!dcn_marker_arm("head"))
			break;
		status = ops->head_start(&state, &edid, NULL);
		dcn_access_log_stop(status == B_OK ? "the head is on"
			: "the head did not start");
		dcn_marker_clear();
		if (status != B_OK)
			dcn_switch_off("the HDMI head did not start");
		else
			dcn_settle_start();
	}
	sOps = ops;
	if (sOutputCount > 0 && dcn_setting("multi_screen", false)
		&& !dcn_is_off())
		dcn_output_poll_start();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (dpFound != 0 && !dcn_is_off() && ops->dp_watch_start != NULL
		&& dcn_setting("dcn_dp_aux", false)
		&& dcn_setting("dcn_dp_hpd_watch", false))
		ops->dp_watch_start();
	// A DP probe after the HDMI start replaced its settle-head marker, and
	// a DP head needs one of its own: arm it again.
	if (dpProbed && (started || dpStarted) && !dcn_is_off())
		dcn_settle_start();
	// SPDX-SnippetEnd
	if (found == 0 && dpFound == 0)
		DCNLOG("no HDMI, DVI or DP connector in the VBIOS\n");
	else if (found == 0)
		DCNLOG("no HDMI or DVI connector in the VBIOS (%" B_PRIu32
			" DP connector(s) logged)\n", dpFound);
}


void
dcn_display_probe()
{
	static bool sDone = false;
	pthread_mutex_lock(&sDcnLock);
	if (!sDone) {
		sDone = true;
		// The time the display track adds to the accelerant's start (the
		// crash marker's fsync on a USB stick is most of it).
		bigtime_t start = system_time();
		dcn_probe_locked();
		DCNLOG("probe took %" B_PRId64 " us\n", system_time() - start);
	}
	pthread_mutex_unlock(&sDcnLock);
}
