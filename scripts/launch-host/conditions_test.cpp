// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Reads launch files with launch_daemon's own SettingsParser.cpp and tests the
// jobs' conditions with its Conditions.cpp (issue #5668). Every path is looked
// up below a folder of the test. Start: scripts/test-launch-conditions.sh
//
//   conditions_test <r5-time> <folder>

#include <stdio.h>
#include <string.h>

#include <File.h>
#include <Message.h>
#include <String.h>

#include "Conditions.h"
#include "NetworkWatcher.h"
#include "SettingsParser.h"
#include "Utility.h"


static const char* const kSettings
	= "/boot/system/settings/networktime settings";

static const char* sFolder;
static bool sNetwork = true;
static int sFailures = 0;


bool NetworkWatcher::NetworkAvailable(bool) { return sNetwork; }
bool Utility::IsReadOnlyVolume(const char*) { return false; }


BString
Utility::TranslatePath(const char* path)
{
	BString result(path);
	if (path != NULL)
		result.Prepend(sFolder);
	return result;
}


struct Context : ConditionContext {
	virtual bool IsSafeMode() const { return false; }
	virtual bool BootVolumeIsReadOnly() const { return false; }
};


static void
check(const BMessage& jobs, bool expect, const char* what)
{
	Context context;
	BMessage job;
	BMessage conditions;
	if (jobs.FindMessage("job", &job) != B_OK
		|| job.FindMessage("if", &conditions) != B_OK) {
		printf("FAIL %s: no conditions\n", what);
		sFailures++;
		return;
	}
	Condition* condition = Conditions::FromMessage(conditions);
	if (condition->Test(context) == expect)
		printf("PASS %s\n", what);
	else {
		printf("FAIL %s: %s\n", what, condition->ToString().String());
		sFailures++;
	}
	delete condition;
}


static void
check_text(const char* conditions, bool expect)
{
	BString text;
	text << "job test {\n\tlaunch /bin/true\n\t" << conditions << "\n}\n";
	BMessage jobs;
	SettingsParser parser;
	parser.Parse(text.String(), jobs);
	BString what(conditions);
	what.ReplaceAll("\n", " ");
	what.ReplaceAll("\t", "");
	check(jobs, expect, what.String());
}


static void
write_file(const char* path, const BMessage* message, const char* text = "")
{
	BFile file(Utility::TranslatePath(path).String(),
		B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status == B_OK && message != NULL)
		status = message->Flatten(&file);
	else if (status == B_OK)
		file.Write(text, strlen(text));
	if (status != B_OK) {
		printf("FAIL cannot write %s\n", path);
		sFailures++;
	}
}


int
main(int, char** argv)
{
	sFolder = argv[2];

	BMessage jobs;
	SettingsParser parser;
	if (parser.ParseFile(argv[1], jobs) != B_OK) {
		printf("FAIL cannot read %s\n", argv[1]);
		return 1;
	}

	// The job of r5-time, in the order in which things happen.
	check(jobs, true, "update-time, no settings yet");

	BMessage settings;		// as Time writes it
	settings.AddString("server", "pool.ntp.org");
	settings.AddInt32("default server", 0);
	settings.AddBool("synchronize at boot", true);
	settings.AddBool("try all servers", true);
	write_file(kSettings, &settings);
	check(jobs, true, "update-time, automatic time on");
	sNetwork = false;
	check(jobs, false, "update-time, automatic time on, no network");
	sNetwork = true;

	settings.ReplaceBool("synchronize at boot", false);
	write_file(kSettings, &settings);
	check(jobs, false, "update-time, automatic time off");
	write_file(kSettings, NULL);
	check(jobs, false, "update-time, an empty settings file");

	// The same condition in every place where it can be written.
	settings.ReplaceBool("synchronize at boot", true);
	write_file("/on", &settings);
	write_file("/text", NULL, "color blue\nlight\n");
	check_text("if setting /on \"synchronize at boot\"", true);
	check_text("if not setting /on \"synchronize at boot\"", false);
	check_text("if {\n\tsetting /on \"synchronize at boot\"\n}", true);
	check_text("if {\n\tnot setting /on \"synchronize at boot\"\n}", false);
	check_text("if {\n\tnot {\n\tsetting /on \"synchronize at boot\"\n}\n}",
		false);
	check_text("if {\n\tsetting /on \"synchronize at boot\" false\n}", false);
	check_text("if {\n\tsetting /on server pool.ntp.org\n}", true);
	check_text("if {\n\tsetting /on server other\n}", false);
	check_text("if {\n\tsetting /text light\n}", true);
	check_text("if {\n\tsetting /text dark\n}", false);
	check_text("if {\n\tsetting /text\n}", false);
	// all files, as after "if"
	check_text("if file_exists /on /missing", false);
	check_text("if {\n\tor {\n\tfile_exists /on /missing\n}\n}", false);
	check_text("if {\n\tor {\n\tfile_exists /on\n\tfile_exists /missing\n}\n}",
		true);
	check_text("if {\n\tfile_exists /on /text\n}", true);

	return sFailures == 0 ? 0 : 1;
}
