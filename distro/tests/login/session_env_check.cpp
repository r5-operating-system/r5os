/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * session_env_check: the environment of a program that Tracker or Deskbar
 * starts (GitHub #5530). Not part of the image.
 *
 *   session_env_check tracker   asks Tracker to open this program, as a
 *                               double-click does (B_REFS_RECEIVED, opened
 *                               with TrackerLaunch() in Tracker's team)
 *   session_env_check deskbar   the same through Deskbar, as an item of
 *                               the Deskbar menu does (TBarApp::
 *                               RefsReceived(), TrackerLaunch() in
 *                               Deskbar's team)
 *   session_env_check           (no argument) the started copy: writes its
 *                               parent team and its name, uid, the
 *                               account's home, PATH, LIBRARY_PATH,
 *                               ADDON_PATH, HOME, LC_MESSAGES,
 *                               XDG_CONFIG_HOME, finddir's settings folder
 *                               and whether execvp("true") finds /bin/true,
 *                               to /tmp/session_env_check.<uid>, and quits
 *
 * Both launches end in BRoster::Launch(), which hands the launcher's own
 * environ to the new team (Roster.cpp, _LaunchApp()), the same call as a
 * launch by signature. The asking copy prints the team it asked, waits up
 * to 30 s for the file, prints it and one line "PASS" or "FAIL <why>"; the
 * exit status is 0 on PASS. PASS needs the values of SetupEnvironment, not
 * only some PATH: PATH holds /boot/system/apps and
 * <home>/config/non-packaged/bin, LIBRARY_PATH holds
 * <home>/config/non-packaged/lib (<home> is the account's own, from
 * getpwuid()), XDG_CONFIG_HOME is finddir's settings folder, and the parent
 * team is the one asked. When no copy wrote, it lists the running copies.
 *
 * Build (scripts/build-stability-tests.sh):
 *   g++ -o session_env_check session_env_check.cpp -lbe
 * Guest script: scripts/session-env-guest.sh.
 */


#include <Entry.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <Path.h>
#include <String.h>
#include <image.h>

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>


static void
result_path(char* path, size_t size)
{
	snprintf(path, size, "/tmp/session_env_check.%d", (int)getuid());
}


static const char*
value_of(const char* name)
{
	const char* value = getenv(name);
	return value != NULL ? value : "(unset)";
}


// The copy that Tracker or Deskbar started.
static int
report()
{
	BString launcher("(unknown)");
	team_info info;
	if (get_team_info(getppid(), &info) == B_OK)
		launcher = info.args;
	struct passwd* pwd = getpwuid(getuid());
	BString accountHome(pwd != NULL && pwd->pw_dir != NULL
		? pwd->pw_dir : "(unknown)");
	BPath settings;
	BString settingsFolder("(unknown)");
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &settings) == B_OK)
		settingsFolder = settings.Path();

	// The failure of #5530: a bare name needs PATH.
	BString lookup;
	pid_t child = fork();
	if (child == 0) {
		const char* args[] = { "true", NULL };
		execvp(args[0], (char* const*)args);
		_exit(127);
	}
	int status = 0;
	if (child < 0)
		lookup.SetToFormat("fork failed: %s", strerror(errno));
	else if (waitpid(child, &status, 0) < 0)
		lookup.SetToFormat("waitpid failed: %s", strerror(errno));
	else if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
		lookup = "ok";
	else
		lookup.SetToFormat("failed (status %d)", status);

	char path[64];
	result_path(path, sizeof(path));
	BString temporary(path);
	temporary << ".part";
	FILE* file = fopen(temporary.String(), "w");
	if (file == NULL)
		return 1;
	fprintf(file, "parent_team=%d\n", (int)getppid());
	fprintf(file, "launcher=%s\n", launcher.String());
	fprintf(file, "uid=%d\n", (int)getuid());
	fprintf(file, "account_home=%s\n", accountHome.String());
	fprintf(file, "HOME=%s\n", value_of("HOME"));
	fprintf(file, "PATH=%s\n", value_of("PATH"));
	fprintf(file, "LIBRARY_PATH=%s\n", value_of("LIBRARY_PATH"));
	fprintf(file, "ADDON_PATH=%s\n", value_of("ADDON_PATH"));
	fprintf(file, "LC_MESSAGES=%s\n", value_of("LC_MESSAGES"));
	fprintf(file, "XDG_CONFIG_HOME=%s\n", value_of("XDG_CONFIG_HOME"));
	fprintf(file, "finddir_settings=%s\n", settingsFolder.String());
	fprintf(file, "execvp_true=%s\n", lookup.String());
	fclose(file);
	return rename(temporary.String(), path) == 0 ? 0 : 1;
}


static bool
read_field(const BString& text, const char* name, BString& value)
{
	BString key(name);
	key << "=";
	int32 start = text.StartsWith(key) ? 0 : text.FindFirst(BString("\n") << key);
	if (start < 0)
		return false;
	if (start > 0)
		start++;
	start += key.Length();
	int32 end = text.FindFirst('\n', start);
	if (end < 0)
		end = text.Length();
	text.CopyInto(value, start, end - start);
	return true;
}


static bool
has_component(const BString& list, const BString& component)
{
	BString padded(":");
	padded << list << ":";
	BString needle(":");
	needle << component << ":";
	return padded.FindFirst(needle) >= 0;
}


static void
list_running_copies()
{
	int32 cookie = 0;
	team_info info;
	int count = 0;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (strstr(info.args, "session_env_check") != NULL) {
			printf("running: team %d uid %d: %s\n", (int)info.team,
				(int)info.uid, info.args);
			count++;
		}
	}
	printf("running copies of session_env_check: %d\n", count);
}


static int
ask(const char* which)
{
	const char* signature;
	const char* expected;
	if (strcmp(which, "tracker") == 0) {
		signature = "application/x-vnd.Be-TRAK";
		expected = "Tracker";
	} else if (strcmp(which, "deskbar") == 0) {
		signature = "application/x-vnd.Be-TSKB";
		expected = "Deskbar";
	} else {
		fprintf(stderr, "usage: session_env_check [tracker|deskbar]\n");
		return 2;
	}

	image_info image;
	int32 cookie = 0;
	entry_ref ref;
	bool found = false;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &image) == B_OK) {
		if (image.type == B_APP_IMAGE) {
			found = get_ref_for_path(image.name, &ref) == B_OK;
			break;
		}
	}
	if (!found) {
		printf("FAIL %s: own path not found\n", which);
		return 1;
	}

	char path[64];
	result_path(path, sizeof(path));
	unlink(path);

	BMessenger messenger(signature);
	if (!messenger.IsValid()) {
		printf("FAIL %s: %s is not running\n", which, expected);
		return 1;
	}
	team_id asked = messenger.Team();
	team_info askedInfo;
	if (get_team_info(asked, &askedInfo) == B_OK) {
		printf("asked: team %d uid %d: %s\n", (int)asked, (int)askedInfo.uid,
			askedInfo.args);
	}
	printf("program: %s\n", image.name);
	BMessage refs(B_REFS_RECEIVED);
	refs.AddRef("refs", &ref);
	status_t status = messenger.SendMessage(&refs);
	if (status != B_OK) {
		printf("FAIL %s: send to %s: %s\n", which, expected, strerror(status));
		return 1;
	}

	BString text;
	for (int i = 0; i < 150; i++) {
		FILE* file = fopen(path, "r");
		if (file != NULL) {
			char line[4096];
			while (fgets(line, sizeof(line), file) != NULL)
				text << line;
			fclose(file);
			break;
		}
		snooze(200000);
	}
	if (text.IsEmpty()) {
		list_running_copies();
		printf("FAIL %s: the started copy wrote nothing in 30 s (%s did not "
			"start it, or it could not write %s)\n", which, expected, path);
		return 1;
	}
	printf("%s", text.String());

	BString parentTeam, launcher, accountHome, pathValue, libraryPath,
		addonPath, lookup, xdgConfig, settingsFolder;
	read_field(text, "parent_team", parentTeam);
	read_field(text, "launcher", launcher);
	read_field(text, "account_home", accountHome);
	read_field(text, "XDG_CONFIG_HOME", xdgConfig);
	read_field(text, "finddir_settings", settingsFolder);
	read_field(text, "PATH", pathValue);
	read_field(text, "LIBRARY_PATH", libraryPath);
	read_field(text, "ADDON_PATH", addonPath);
	read_field(text, "execvp_true", lookup);

	BString why;
	BString askedTeam;
	askedTeam << (int32)asked;
	if (parentTeam != askedTeam) {
		why << " parent team " << parentTeam << " is not " << expected
			<< " (team " << askedTeam << ");";
	}
	if (launcher.FindFirst(expected) < 0)
		why << " launcher is not " << expected << ";";
	struct passwd* pwd = getpwuid(getuid());
	if (pwd == NULL || accountHome != pwd->pw_dir)
		why << " account home " << accountHome << " is not this account's;";
	BString personBin(accountHome);
	personBin << "/config/non-packaged/bin";
	BString personLib(accountHome);
	personLib << "/config/non-packaged/lib";
	if (!has_component(pathValue, "/boot/system/apps"))
		why << " PATH has no /boot/system/apps;";
	if (!has_component(pathValue, personBin))
		why << " PATH has no " << personBin << ";";
	if (!has_component(libraryPath, personLib))
		why << " LIBRARY_PATH has no " << personLib << ";";
	if (addonPath == "(unset)")
		why << " ADDON_PATH unset;";
	if (xdgConfig != settingsFolder) {
		why << " XDG_CONFIG_HOME " << xdgConfig << " is not "
			<< settingsFolder << ";";
	}
	if (lookup != "ok")
		why << " execvp(\"true\") " << lookup << ";";
	if (why.IsEmpty()) {
		printf("PASS %s\n", which);
		return 0;
	}
	printf("FAIL %s:%s\n", which, why.String());
	return 1;
}


int
main(int argc, char** argv)
{
	if (argc < 2)
		return report();
	return ask(argv[1]);
}
