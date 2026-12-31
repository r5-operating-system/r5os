/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

// Which devices input_server tells its add-ons about: the real
// distro/rest/src/servers/input/DeviceFolders.h, on folders made here in the
// form of /dev/input.

#include "DeviceFolders.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>


static int sChecks = 0;
static int sFailed = 0;


#define CHECK(condition) \
	do { \
		sChecks++; \
		if (!(condition)) { \
			sFailed++; \
			printf("FAIL line %d: %s\n", __LINE__, #condition); \
		} \
	} while (false)


static bool
make_file(const std::string& path)
{
	int fd = open(path.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0600);
	return fd >= 0 && close(fd) == 0;
}


// The changes as text: "+path" for a new device, "-path" for one that went.
static std::string
look(DeviceFolders& folders, size_t strip, bool expectComplete = true)
{
	std::vector<DeviceFolders::Change> changes;
	const bool complete = folders.Look(changes);
	CHECK(complete == expectComplete);

	std::string text;
	for (size_t i = 0; i < changes.size(); i++) {
		const DeviceFolders::Change& change = changes[i];
		CHECK(change.path.compare(0, change.folder.size() + 1,
			change.folder + "/") == 0);
		if (change.added) {
			// What an add-on makes an entry_ref of.
			struct stat st;
			const size_t slash = change.path.rfind('/');
			CHECK(stat(change.path.substr(0, slash).c_str(), &st) == 0
				&& st.st_ino == change.device.directory
				&& st.st_dev == change.device.device);
			CHECK(lstat(change.path.c_str(), &st) == 0
				&& st.st_ino == change.device.node
				&& st.st_dev == change.device.nodeDevice);
		}
		if (!text.empty())
			text += " ";
		text += (change.added ? "+" : "-") + change.path.substr(strip);
	}
	return text;
}


int
main()
{
	const char* temporary = getenv("TMPDIR");
	std::string base = std::string(temporary != NULL ? temporary : "/tmp")
		+ "/r5-input-devices-XXXXXX";
	if (mkdtemp(&base[0]) == NULL)
		return 1;
	const size_t strip = base.size() + 1;
	const std::string mouse = base + "/mouse";
	const std::string keyboard = base + "/keyboard";
	const std::string tablet = base + "/tablet";
	CHECK(mkdir(mouse.c_str(), 0700) == 0);
	CHECK(mkdir((mouse + "/usb").c_str(), 0700) == 0);
	CHECK(mkdir(keyboard.c_str(), 0700) == 0);
	CHECK(make_file(mouse + "/usb/0"));

	// What is there at the start is not news: the add-on finds it itself.
	// The folder for tablets does not exist yet.
	DeviceFolders folders;
	CHECK(folders.Watch(mouse.c_str()));
	CHECK(folders.Watch(keyboard.c_str()));
	CHECK(folders.Watch(tablet.c_str()));
	CHECK(look(folders, strip) == "");

	// A mouse and a keyboard are connected; each is told once, however often
	// somebody says that there is something to see.
	CHECK(make_file(mouse + "/usb/1"));
	CHECK(mkdir((keyboard + "/usb").c_str(), 0700) == 0);
	CHECK(make_file(keyboard + "/usb/0"));
	CHECK(look(folders, strip) == "+keyboard/usb/0 +mouse/usb/1");
	CHECK(look(folders, strip) == "");
	CHECK(look(folders, strip) == "");

	// The first tablet makes its folder.
	CHECK(mkdir(tablet.c_str(), 0700) == 0);
	CHECK(look(folders, strip) == "");
	CHECK(make_file(tablet + "/0"));
	CHECK(look(folders, strip) == "+tablet/0");

	// Pulled out, and the folder with it.
	CHECK(unlink((keyboard + "/usb/0").c_str()) == 0);
	CHECK(look(folders, strip) == "-keyboard/usb/0");
	CHECK(look(folders, strip) == "");
	CHECK(unlink((tablet + "/0").c_str()) == 0);
	CHECK(rmdir(tablet.c_str()) == 0);
	CHECK(look(folders, strip) == "-tablet/0");

	// Pulled out and connected again before the look: another node under the
	// same name (here by a rename, so that the host cannot reuse the number).
	CHECK(make_file(base + "/other"));
	CHECK(rename((base + "/other").c_str(), (mouse + "/usb/1").c_str()) == 0);
	CHECK(look(folders, strip) == "-mouse/usb/1 +mouse/usb/1");
	CHECK(look(folders, strip) == "");

	// Connected and pulled out again before the look.
	CHECK(make_file(mouse + "/usb/2"));
	CHECK(unlink((mouse + "/usb/2").c_str()) == 0);
	CHECK(look(folders, strip) == "");

	// A folder that cannot be read says nothing about its devices; the others
	// are still looked at, and the next look finds what came. Root reads
	// every folder, so there is nothing to see for it.
	if (geteuid() != 0) {
		CHECK(chmod((mouse + "/usb").c_str(), 0) == 0);
		CHECK(make_file(keyboard + "/usb/1"));
		CHECK(look(folders, strip, false) == "+keyboard/usb/1");
		CHECK(chmod((mouse + "/usb").c_str(), 0700) == 0);
		CHECK(make_file(mouse + "/usb/3"));
		CHECK(look(folders, strip) == "+mouse/usb/3");
		CHECK(unlink((mouse + "/usb/3").c_str()) == 0);
		CHECK(unlink((keyboard + "/usb/1").c_str()) == 0);
		CHECK(look(folders, strip) == "-keyboard/usb/1 -mouse/usb/3");
	}

	// Nobody watches the mice any more.
	folders.Forget(mouse.c_str());
	CHECK(unlink((mouse + "/usb/0").c_str()) == 0);
	CHECK(unlink((mouse + "/usb/1").c_str()) == 0);
	CHECK(look(folders, strip) == "");

	CHECK(rmdir((mouse + "/usb").c_str()) == 0);
	CHECK(rmdir(mouse.c_str()) == 0);
	CHECK(rmdir((keyboard + "/usb").c_str()) == 0);
	CHECK(rmdir(keyboard.c_str()) == 0);
	CHECK(rmdir(base.c_str()) == 0);

	if (sFailed != 0) {
		printf("%d of %d checks failed\n", sFailed, sChecks);
		return 1;
	}
	printf("ok input devices %d checks\n", sChecks);
	return 0;
}
