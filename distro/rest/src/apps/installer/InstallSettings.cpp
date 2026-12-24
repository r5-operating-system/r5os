/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "InstallSettings.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>
#include <R5Admin.h>
#include <String.h>

// Haiku's private BCopyEngine (headers/private/storage), not the
// installer's own "CopyEngine.h".
#include <CopyEngine.h>

#include "InstallLog.h"


// The what of Time's network time settings (NetworkTimeView.h,
// kMsgNetworkTimeSettings).
static const uint32 kNetworkTimeSettings = 'ntst';


/*!	One file with its attributes (the keymap's name is an attribute of
	Key_map), through Haiku's BCopyEngine. A file already at \a targetPath
	is replaced; a missing folder on the way is made.
*/
status_t
r5_copy_file(const char* sourcePath, const char* targetPath)
{
	BPath targetFile(targetPath);
	BPath parent;
	if (targetFile.GetParent(&parent) == B_OK)
		create_directory(parent.Path(), 0755);
	return BPrivate::BCopyEngine(BPrivate::BCopyEngine::UNLINK_DESTINATION)
		.CopyEntry(sourcePath, targetPath);
}


/*!	Language, keyboard and Wi-Fi come along (answer R2.4). The installer
	runs as root, so these are root's own: what the welcome screen wrote.
*/
status_t
r5_carry_settings(const BPath& targetDirectory, const char* login)
{
	BPath settings;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &settings);
	if (status != B_OK)
		return status;

	static const char* const kUserFiles[] = { "Locale settings", "Key_map" };
	for (size_t i = 0; i < sizeof(kUserFiles) / sizeof(kUserFiles[0]); i++) {
		BPath source(settings.Path(), kUserFiles[i]);
		struct stat st;
		if (stat(source.Path(), &st) != 0) {
			install_log("Settings: no %s to carry", kUserFiles[i]);
			continue;
		}
		// Home layout (9 Dec 2026): the new person's home (sudo_server
		// gave home/users/user their name) and root's home, which the Sign
		// in screen reads before anyone signs in.
		BString personSettings("home/users/");
		personSettings << login << "/config/settings";
		const char* const kTargets[] = {
			personSettings.String(),
			"system/var/root/config/settings",
		};
		for (size_t j = 0; j < sizeof(kTargets) / sizeof(kTargets[0]); j++) {
			BPath target(targetDirectory.Path(), kTargets[j]);
			create_directory(target.Path(), 0755);
			struct stat folder;
			bool haveFolder = lstat(target.Path(), &folder) == 0;
			target.Append(kUserFiles[i]);
			status = r5_copy_file(source.Path(), target.Path());
			install_log("Settings: %s to %s: %s", kUserFiles[i], kTargets[j],
				strerror(status));
			if (status != B_OK)
				return status;
			// The file belongs to whoever owns the folder, so the person
			// can change their language later.
			if (haveFolder)
				lchown(target.Path(), folder.st_uid, folder.st_gid);
		}
	}

	// net_server's networks, with the Wi-Fi password as it is stored today
	// (docs/VPN-KIT.md). A machine file: the medium's copy, when the copy
	// did not take it.
	BPath networks;
	status = find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &networks);
	if (status == B_OK)
		status = networks.Append("network/wireless_networks");
	if (status != B_OK)
		return status;
	BPath targetNetworks(targetDirectory.Path(),
		"system/settings/network/wireless_networks");
	struct stat st;
	if (stat(networks.Path(), &st) == 0
		&& stat(targetNetworks.Path(), &st) != 0) {
		status = r5_copy_file(networks.Path(), targetNetworks.Path());
		install_log("Settings: Wi-Fi networks: %s", strerror(status));
		if (status != B_OK)
			return status;
		// The saved Wi-Fi passwords are root's alone (accounts and
		// privilege audit P10).
		if (chmod(targetNetworks.Path(), 0600) != 0
			|| chown(targetNetworks.Path(), 0, 0) != 0) {
			install_log("Settings: Wi-Fi networks: %s", strerror(errno));
			return errno;
		}
	}
	return B_OK;
}


// Writes one settings file in \a folder; it belongs to the owner of the
// folder, as the files r5_carry_settings() copies.
static status_t
write_settings_file(const BPath& folder, const char* name, const void* data,
	size_t size)
{
	struct stat folderStat;
	bool haveFolder = lstat(folder.Path(), &folderStat) == 0;
	BPath path(folder.Path(), name);
	BFile file(path.Path(), B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	ssize_t written = file.Write(data, size);
	if (written < 0)
		return written;
	if ((size_t)written != size)
		return B_IO_ERROR;
	file.Unset();
	chmod(path.Path(), 0644);
	if (haveFolder)
		lchown(path.Path(), folderStat.st_uid, folderStat.st_gid);
	return B_OK;
}


/*!	Reads the settings file \a path of the volume at \a root into \a buffer.
	That volume is not trusted (installer and recovery audit A4): no link is
	followed, and only a small regular file is read. Returns the bytes read,
	or an error.
*/
static ssize_t
read_volume_settings(const BPath& root, const char* path, void* buffer,
	size_t size)
{
	int fd = r5_admin_open_nofollow(root.Path(), path, O_RDONLY);
	if (fd < 0)
		return errno;
	struct stat st;
	ssize_t length = B_BAD_DATA;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)
		&& st.st_size <= (off_t)size) {
		length = read(fd, buffer, size);
		if (length < 0)
			length = errno;
	}
	close(fd);
	return length;
}


/*!	The time zone and clock of the R5 at \a root, as the location step of an
	install gives them to r5_set_clock(). Nothing when that R5 has no zone.
*/
void
r5_read_clock(const BPath& root, BMessage& choices)
{
	char data[4096];
	ssize_t length = read_volume_settings(root,
		"system/var/root/config/settings/Time settings", data, sizeof(data));
	BMessage settings;
	const char* zone;
	if (length <= 0 || settings.Unflatten(data, (size_t)length) != B_OK
		|| settings.FindString("timezone", &zone) != B_OK) {
		return;
	}
	choices.AddString("timezone", zone);

	length = read_volume_settings(root,
		"system/var/root/config/settings/RTC_time_settings", data,
		sizeof(data));
	choices.AddBool("hardware clock local",
		length >= 5 && strncmp(data, "local", 5) == 0);

	length = read_volume_settings(root,
		"system/settings/networktime settings", data, sizeof(data));
	BMessage network;
	bool automatic = true;
	if (length > 0 && network.Unflatten(data, (size_t)length) == B_OK)
		automatic = network.GetBool("synchronize at boot", true);
	choices.AddBool("time automatically", automatic);
}


/*!	The location step (issue #5222): the time zone, whether the hardware
	clock keeps local time or UTC, and whether the time is set automatically.
	At start, launch_daemon's InitRealTimeClockJob reads "Time settings" and
	"RTC_time_settings" from root's settings, the copy of Sign in; Time
	reads the person's own copy. The system job update-time (data/launch/
	r5-time) reads system/settings/networktime settings and runs when it
	says "synchronize at boot" or does not exist. Without a "timezone" in
	\a choices (Recovery's Erase, when the old R5 had none) nothing is
	written.
*/
status_t
r5_set_clock(const BPath& targetDirectory, const BMessage& choices)
{
	const char* zone = choices.GetString("timezone", NULL);
	if (zone == NULL || zone[0] == '\0')
		return B_OK;

	// The file the Locale Kit writes (LocaleRosterData::_SaveTimeSettings()).
	BMessage timeSettings;
	timeSettings.AddString("timezone", zone);
	BMallocIO zoneData;
	status_t status = timeSettings.Flatten(&zoneData);
	if (status != B_OK)
		return status;
	// Local time only next to Windows (owner, 10 Dec 2026), UTC otherwise.
	const char* clock = choices.GetBool("hardware clock local", false)
		? "local" : "gmt";

	BString personSettings("home/users/");
	personSettings << choices.GetString("login", "") << "/config/settings";
	const char* const kTargets[] = {
		personSettings.String(),
		"system/var/root/config/settings",
	};
	for (size_t i = 0; i < sizeof(kTargets) / sizeof(kTargets[0]); i++) {
		BPath folder(targetDirectory.Path(), kTargets[i]);
		create_directory(folder.Path(), 0755);
		status = write_settings_file(folder, "Time settings",
			zoneData.Buffer(), zoneData.BufferLength());
		if (status == B_OK) {
			status = write_settings_file(folder, "RTC_time_settings", clock,
				strlen(clock));
		}
		install_log("Clock: %s, hardware clock %s, to %s: %s", zone, clock,
			kTargets[i], strerror(status));
		if (status != B_OK)
			return status;
	}

	// Set the time automatically. The file is the computer's; one that
	// came along with the copy keeps its servers.
	bool automatic = choices.GetBool("time automatically", true);
	BPath networkTime(targetDirectory.Path(), "system/settings");
	BMessage settings;
	BFile old(BPath(networkTime.Path(), "networktime settings").Path(),
		B_READ_ONLY);
	bool haveFile = old.InitCheck() == B_OK && settings.Unflatten(&old) == B_OK
		&& settings.what == kNetworkTimeSettings;
	old.Unset();
	if (!haveFile && automatic) {
		// No file: update-time runs, Time's default.
		install_log("Clock: set the time automatically");
		return B_OK;
	}
	if (!haveFile) {
		// Time's defaults (Settings::ResetToDefaults() in the Time
		// preference's NetworkTimeView.cpp), so its Network time tab shows
		// the usual servers.
		settings.MakeEmpty();
		settings.what = kNetworkTimeSettings;
		settings.AddString("server", "pool.ntp.org");
		settings.AddString("server", "de.pool.ntp.org");
		settings.AddString("server", "time.nist.gov");
		settings.AddInt32("default server", 0);
		settings.AddBool("try all servers", true);
	}
	settings.RemoveName("synchronize at boot");
	settings.AddBool("synchronize at boot", automatic);
	BMallocIO data;
	status = settings.Flatten(&data);
	if (status == B_OK) {
		create_directory(networkTime.Path(), 0755);
		status = write_settings_file(networkTime, "networktime settings",
			data.Buffer(), data.BufferLength());
	}
	install_log("Clock: set the time automatically %s: %s",
		automatic ? "on" : "off", strerror(status));
	return status;
}
