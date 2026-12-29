/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-check: the checks before anything is written (docs/design/
	WINDOWS-SETUP.md, section 2). It only reads; the window shows one line
	per check with a tick (ok), a question (ask) or a cross (stop).

	r5-check <drive letter> <bytes the medium uses> [<bytes to come>]

	The bytes to come are the download's: they go to the Windows volume before
	it shrinks, so R5 can't get that space.

	One line per check: "CHECK <name> <ok|ask|wait|stop> <what to tell>"
	(wait: Windows is still decrypting, R5_DECRYPTED_PERCENT says how far),
	then R5_NEEDED_MIB and R5_MOST_MIB, and for the window's disk bar
	R5_DISK_MIB, R5_WINDOWS_MIB and R5_WINDOWS_FREE_MIB. Exit 0 without a
	stop, 1 with one (a wait counts), 2 on a wrong call.
*/


#ifndef _WIN32_WINNT
#	define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "Firmware.h"
#include "R5InstallLayout.h"
#include "RoomSpace.h"
#include "StorageSession.h"


// File-local, also the types: R5Setup.exe links every tool into one program
// (app/Tools.cpp), where two tools' types of the same name must not meet.
namespace {


static const int64_t kMiB = 1024LL * 1024;
static const int64_t kGiB = 1024LL * kMiB;
// R5's loader is a few MB (section 2).
static const uint64_t kEspFreeNeeded = 8ULL * 1024 * 1024;
// What NTFS itself writes for a few large files, and what Windows writes
// meanwhile.
static const int64_t kDownloadMargin = 64 * kMiB;
static const uint16_t kMachineAmd64 = 0x8664;
static const uint32_t kFullyDecrypted = 0;
static const uint32_t kDecryptionInProgress = 3;
static const uint32_t kProtectionOff = 0;
static const uint32_t kProtectionOn = 1;

static int sStops = 0;


static void
report(const char* name, const char* result, const std::string& text)
{
	if (strcmp(result, "stop") == 0 || strcmp(result, "wait") == 0)
		sStops++;
	printf("CHECK %s %s %s\n", name, result, text.c_str());
}


static std::string
lower(std::string text)
{
	for (size_t i = 0; i < text.size(); i++)
		text[i] = (char)tolower((unsigned char)text[i]);
	if (!text.empty() && text[text.size() - 1] != '\\')
		text += '\\';
	return text;
}


static std::string
gigabytes(int64_t bytes)
{
	char text[32];
	snprintf(text, sizeof(text), "%lld GB", (long long)(bytes / kGiB));
	return text;
}


typedef BOOL (WINAPI *IsWow64Process2Hook)(HANDLE process,
	USHORT* processMachine, USHORT* nativeMachine);


static void
check_uefi()
{
	FIRMWARE_TYPE type = FirmwareTypeUnknown;
	bool uefi = GetFirmwareType(&type) && type == FirmwareTypeUefi;
	USHORT process = 0;
	USHORT native = kMachineAmd64;
	HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
	IsWow64Process2Hook isWow64Process2 = kernel != NULL
		? (IsWow64Process2Hook)(void*)GetProcAddress(kernel,
			"IsWow64Process2")
		: NULL;
	if (isWow64Process2 != NULL)
		isWow64Process2(GetCurrentProcess(), &process, &native);
	if (native != kMachineAmd64) {
		report("uefi", "stop", "R5 needs a 64-bit Intel or AMD processor.");
		return;
	}
	if (!uefi) {
		report("uefi", "stop", "R5 needs a PC that starts with UEFI.");
		return;
	}
	report("uefi", "ok", "64-bit, starts with UEFI");
}


static void
check_disk(StorageSession& storage, char letter, RoomSpace& space,
	bool& haveSpace)
{
	std::string error;
	haveSpace = r5_room_space(storage, letter, space, error) == 0;
	if (!haveSpace) {
		report("disk", "stop", "R5 can't be installed on this disk: "
			+ error + ".");
		return;
	}
	DiskInfo disk;
	PartitionInfo esp;
	std::string volume;
	if (r5_find_esp(storage, letter, disk, esp, volume, error) != 0) {
		report("disk", "stop", "R5 can't be installed on this disk: "
			+ error + ".");
		return;
	}
	std::string other;
	if (r5_esp_has_other_system(volume, other)) {
		report("disk", "stop", "This disk also starts another system (EFI\\"
			+ other + "). R5 can only be installed next to Windows.");
		return;
	}
	ULARGE_INTEGER freeBytes;
	std::wstring path(volume.begin(), volume.end());
	if (!GetDiskFreeSpaceExW(path.c_str(), &freeBytes, NULL, NULL)
		|| freeBytes.QuadPart < kEspFreeNeeded) {
		report("disk", "stop", "The EFI system partition has less than 8 MB "
			"free.");
		return;
	}
	char text[128];
	snprintf(text, sizeof(text), "disk %u, GPT, internal; EFI system "
		"partition %llu MB free", space.disk.number,
		(unsigned long long)(freeBytes.QuadPart / kMiB));
	report("disk", "ok", text);
}


static void
check_encryption(const RoomSpace& space, bool haveSpace)
{
	StorageSession encryption(StorageSession::kEncryptionNamespace);
	if (encryption.NamespaceMissing()) {
		// Windows without BitLocker has no such namespace.
		report("bitlocker", "ok", "no BitLocker on this Windows ("
			+ encryption.LastError() + ")");
		return;
	}
	std::vector<EncryptableVolume> volumes;
	if (encryption.InitCheck() != 0
		|| encryption.GetEncryptableVolumes(volumes) != 0) {
		report("bitlocker", "stop", "Windows doesn't say whether the disk is "
			"encrypted (" + encryption.LastError() + ").");
		return;
	}
	if (!haveSpace) {
		report("bitlocker", "stop", "The disk is not known.");
		return;
	}
	// The Windows volume has to be among the answers: without it nothing is
	// known about the volume that shrinks.
	std::vector<std::string> windowsPaths;
	for (size_t j = 0; j < space.windows.accessPaths.size(); j++)
		windowsPaths.push_back(lower(space.windows.accessPaths[j]));
	bool windowsSeen = false;
	std::vector<std::string> paths;
	for (size_t i = 0; i < space.partitions.size(); i++) {
		for (size_t j = 0; j < space.partitions[i].accessPaths.size(); j++)
			paths.push_back(lower(space.partitions[i].accessPaths[j]));
	}
	int counted = 0;
	for (size_t i = 0; i < volumes.size(); i++) {
		std::string id = lower(volumes[i].deviceID);
		std::string letter = lower(volumes[i].driveLetter);
		bool onDisk = false;
		for (size_t j = 0; j < paths.size(); j++) {
			if (paths[j] == id || (letter.size() > 1 && paths[j] == letter))
				onDisk = true;
		}
		if (!onDisk)
			continue;
		counted++;
		for (size_t j = 0; j < windowsPaths.size(); j++) {
			if (windowsPaths[j] == id
				|| (letter.size() > 1 && windowsPaths[j] == letter)) {
				windowsSeen = true;
			}
		}
		if (volumes[i].conversionStatus == kDecryptionInProgress) {
			char text[96];
			snprintf(text, sizeof(text), "Windows is still decrypting "
				"(%u %%).", 100 - volumes[i].encryptionPercentage);
			printf("R5_DECRYPTED_PERCENT=%u\n",
				100 - volumes[i].encryptionPercentage);
			report("bitlocker", "wait", text);
			return;
		}
		if (volumes[i].conversionStatus != kFullyDecrypted
			|| volumes[i].protectionStatus == kProtectionOn) {
			report("bitlocker", "stop", "This disk is encrypted. Turn off "
				"device encryption (Settings > Privacy & security > Device "
				"encryption) or BitLocker (Control Panel > BitLocker Drive "
				"Encryption > Turn off BitLocker), keep the PC on the "
				"charger, and start R5 Setup again afterwards.");
			return;
		}
		if (volumes[i].protectionStatus != kProtectionOff) {
			// 2: Windows does not know, a locked volume for one.
			report("bitlocker", "stop", "Windows doesn't say whether the "
				"disk is protected by BitLocker.");
			return;
		}
	}
	if (!windowsSeen) {
		report("bitlocker", "stop", "Windows doesn't say whether its own "
			"volume is encrypted.");
		return;
	}
	char text[64];
	snprintf(text, sizeof(text), "not encrypted (%d volumes)", counted);
	report("bitlocker", "ok", text);
}


static void
check_secure_boot()
{
	r5_firmware_enable_privilege();
	int state = r5_firmware_secure_boot();
	if (state == 1) {
		report("secureboot", "stop", "R5 can't start while Secure Boot is "
			"on. Restart your PC, open its firmware settings (often F2, F10 "
			"or Del while it starts) and turn Secure Boot off. Then start R5 "
			"Setup again. Windows keeps working with Secure Boot off.");
	} else if (state == 0)
		report("secureboot", "ok", "off");
	else {
		report("secureboot", "stop", "The firmware doesn't say whether "
			"Secure Boot is on.");
	}
}


static void
check_fast_startup()
{
	DWORD value = 0;
	DWORD size = sizeof(value);
	if (RegGetValueW(HKEY_LOCAL_MACHINE,
			L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Power",
			L"HiberbootEnabled", RRF_RT_REG_DWORD, NULL, &value, &size)
				== ERROR_SUCCESS
		&& value != 0) {
		report("faststartup", "ask", "Fast Startup is on. Turn it off, so "
			"Windows' disk is not left half in use when R5 starts.");
		return;
	}
	report("faststartup", "ok", "off");
}


static void
check_health(StorageSession& storage, char letter, const RoomSpace& space,
	bool haveSpace)
{
	static const char* kProblem = "Windows reports a problem with this disk. "
		"Back up your files and let Windows repair it first.";
	if (!haveSpace || space.disk.healthStatus != 0) {
		report("health", "stop", kProblem);
		return;
	}
	uint32_t output = 1;
	if (storage.ScanVolume(letter, output) != 0 || output != 0) {
		report("health", "stop", kProblem);
		return;
	}
	report("health", "ok", "the disk is healthy, the scan of the Windows "
		"volume found no errors");
}


static void
check_space(const RoomSpace& space, bool haveSpace, int64_t mediumUsed,
	int64_t toCome, int64_t freeBytes)
{
	if (toCome > 0)
		toCome += kDownloadMargin;
	int64_t needed = r5_install_minimum_next_to_windows(mediumUsed);
	int64_t most = haveSpace ? r5_room_most(space, toCome) : 0;
	printf("R5_NEEDED_MIB=%lld\nR5_MOST_MIB=%lld\n",
		(long long)(needed / kMiB), (long long)(most / kMiB));
	if (haveSpace) {
		printf("R5_DISK_MIB=%lld\nR5_WINDOWS_MIB=%lld\n",
			(long long)(space.disk.size / kMiB),
			(long long)(space.windows.size / kMiB));
	}
	if (freeBytes >= 0 && freeBytes < toCome) {
		report("space", "stop", "Windows needs " + gigabytes(toCome + kGiB - 1)
			+ " of free space for the download, and has "
			+ gigabytes(freeBytes) + ". Free up disk space and try again.");
		return;
	}
	if (most < needed) {
		report("space", "stop", "Windows can give R5 at most "
			+ gigabytes(most) + "; R5 needs " + gigabytes(needed + kGiB - 1)
			+ ". Windows can't move some of its files, or the disk is "
			"nearly full.");
		return;
	}
	report("space", "ok", "Windows can give R5 up to " + gigabytes(most));
}


static void
check_power()
{
	SYSTEM_POWER_STATUS status;
	// 128: no battery, a desktop PC.
	if (GetSystemPowerStatus(&status) && status.ACLineStatus != 1
		&& status.BatteryFlag != 128) {
		report("power", "ask", "Connect the charger. Writing R5 takes about "
			"15 minutes.");
		return;
	}
	report("power", "ok", "on the charger, or no battery");
}


static void
check_update()
{
	// Windows Update's own key, and the one of the servicing stack, which
	// also installs features and updates from a file. Each exists only while
	// a restart is needed.
	static const wchar_t* const kKeys[] = {
		L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WindowsUpdate\\"
			L"Auto Update\\RebootRequired",
		L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\"
			L"Component Based Servicing\\RebootPending"
	};
	for (size_t i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); i++) {
		HKEY key;
		if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kKeys[i], 0, KEY_READ, &key)
				== ERROR_SUCCESS) {
			RegCloseKey(key);
			report("update", "stop", "Windows has an update waiting. Restart "
				"Windows first, then start R5 Setup again.");
			return;
		}
	}
	report("update", "ok", "no update waiting for a restart");
}


}	// namespace


int
main(int argc, char** argv)
{
	if ((argc != 3 && argc != 4) || !isalpha((unsigned char)argv[1][0])) {
		fprintf(stderr, "Usage: %s <drive letter> <bytes the medium uses> "
			"[<bytes to come>]\n", argv[0]);
		return 2;
	}
	char letter = (char)toupper((unsigned char)argv[1][0]);
	int64_t mediumUsed = strtoll(argv[2], NULL, 10);
	int64_t toCome = argc == 4 ? strtoll(argv[3], NULL, 10) : 0;
	if (mediumUsed <= 0 || toCome < 0) {
		fprintf(stderr, "the medium's size is not a number\n");
		return 2;
	}

	StorageSession storage;
	if (storage.InitCheck() != 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return 1;
	}
	RoomSpace space;
	bool haveSpace = false;
	check_uefi();
	check_disk(storage, letter, space, haveSpace);
	check_encryption(space, haveSpace);
	check_secure_boot();
	check_fast_startup();
	check_health(storage, letter, space, haveSpace);
	char root[] = { letter, ':', '\\', '\0' };
	ULARGE_INTEGER available;
	int64_t freeBytes = -1;
	if (GetDiskFreeSpaceExA(root, &available, NULL, NULL)) {
		freeBytes = (int64_t)available.QuadPart;
		printf("R5_WINDOWS_FREE_MIB=%lld\n", (long long)(freeBytes / kMiB));
	}
	check_space(space, haveSpace, mediumUsed, toCome, freeBytes);
	check_power();
	check_update();
	return sStops > 0 ? 1 : 0;
}
