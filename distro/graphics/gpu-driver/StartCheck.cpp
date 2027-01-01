/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "StartCheck.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <KernelExport.h>

#include <r5_start_mark.h>


static const char* const kBoot = "boot ";
static const char* const kWhy = "why ";


static status_t
remove_file(const char* path)
{
	return unlink(path) == 0 || errno == ENOENT ? B_OK : errno;
}


// #pragma mark -


StartCheck::StartCheck(const char* driver, const char* folder, uint16 vendor,
	uint16 device,
	const char* const* firmware, int32 firmwareCount, const char* maker,
	const char* version, int64 boot, const char* next)
	:
	fDriver(driver),
	fVendor(vendor),
	fDevice(device),
	fFirmware(firmware),
	fFirmwareCount(firmwareCount),
	fMaker(maker),
	fVersion(version),
	fBoot(boot),
	fBegan(false),
	fLastTry(false),
	fOnce(false),
	fWrong(false),
	fHangs(false),
	fChecking(false),
	fNoLink(false),
	fStandsStill(false),
	fButton(false),
	fLooked(false),
	fHasScreen(false),
	fHasPanel(false),
	fNoScreen(false),
	fWorked(false)
{
	snprintf(fTryFile, sizeof(fTryFile), "%s%s_start_try", folder, driver);
	snprintf(fOffFile, sizeof(fOffFile), "%s%s_screen_start", folder, driver);
	fNextFile[0] = '\0';
	if (next != NULL)
		snprintf(fNextFile, sizeof(fNextFile), "%s%s_start_try", folder, next);
	fText[0] = '\0';
}


status_t
StartCheck::Begin(bool once)
{
	static_assert(sizeof(fText) == R5_START_MARK_SIZE, "one size for a mark");
	r5_start_mark_text(fText, fVersion, fVendor, fDevice, fFirmware, fFirmwareCount,
		fMaker);

	int64 boot = 0;
	char why[128];
	const bool tried = _ReadTry(boot, why, sizeof(why));
	if (r5_start_mark_is_there(fOffFile, fText)) {
		dprintf("%s: start check: the maker's driver stays off for this card: %s. A "
			"new version of R5 or of the firmware is tried again\n", fDriver,
			tried && why[0] != '\0' ? why
				: "two starts in a row did not get to a good end");
		return B_NOT_ALLOWED;
	}

	// The kernel can load a driver more than once; that is still the same start.
	fLastTry = tried && boot != fBoot;
	fOnce = once;
	status_t status = B_OK;
	if (fLastTry) {
		dprintf("%s: start check: the last start did not get to a good end%s%s. This "
			"is the last try\n", fDriver, why[0] != '\0' ? ": " : "", why);
	}
	if (fOnce)
		dprintf("%s: start check: the settings ask for this one start\n", fDriver);
	if (fLastTry || fOnce)
		status = r5_start_mark_write(fOffFile, fText);
	else
		remove_file(fOffFile);
	if (status == B_OK)
		status = _WriteTry(NULL);
	if (status != B_OK) {
		dprintf("%s: start check: %s cannot be written: %s\n", fDriver, fTryFile,
			strerror(status));
		remove_file(fOffFile);
		return status;
	}
	if (fLastTry)
		_CountForNext(true);
	fBegan = true;
	return B_OK;
}


void
StartCheck::Forget()
{
	remove_file(fTryFile);
	remove_file(fOffFile);
	fBegan = false;
}


void
StartCheck::NothingTouched()
{
	if (!fBegan)
		return;
	if (fLastTry)
		_CountForNext(false);
	if (fOnce) {
		remove_file(fTryFile);
		fBegan = false;
	} else
		Forget();
}


/*!	A screen that got a mode. "moves": the card counts pictures. */
void
StartCheck::Picture(bool moves)
{
	fStandsStill = !moves;
}


/*!	The built-in panel says whether it receives the signal. A later mode can work
	where the first did not.
*/
void
StartCheck::Link(bool works)
{
	if (!fBegan || works == !fNoLink)
		return;
	fNoLink = !works;
	if (!works) {
		_Off("the built-in panel does not receive the signal");
		if (fLastTry && !fWrong && !fHangs)
			_CountForNext(false);
		return;
	}
	dprintf("%s: start check: the built-in panel receives the signal now\n", fDriver);
	if (fWrong)
		return;
	if (fLastTry)
		_CountForNext(true);
	else if (!fOnce)
		remove_file(fOffFile);
	_NoteReason(NULL);
}


void
StartCheck::Looked(bool hasScreen, bool builtIn)
{
	fLooked = true;
	if (hasScreen) {
		fHasScreen = true;
		fNoScreen = false;
	} else if (builtIn)
		fHasPanel = true;
}


/*!	A built-in panel that is not found is something else than no screen, and has to
	wait for the end like the rest.
*/
void
StartCheck::ScreensClosed()
{
	if (fLooked)
		fNoScreen = !fHasScreen && !fHasPanel;
	fLooked = fHasScreen = fHasPanel = false;
	_PassWithoutScreen();
}


void
StartCheck::CheckBegins()
{
	fChecking = true;
}


void
StartCheck::CardRenders()
{
	fChecking = false;
	dprintf("%s: start check: the card renders right\n", fDriver);
	fWorked = true;
	_PassWithoutScreen();
}


void
StartCheck::WrongPicture()
{
	fChecking = false;
	fWrong = true;
	_Off("the card rendered a wrong picture");
}


/*!	Not proof: a card can hang once. */
void
StartCheck::CardHangs()
{
	fChecking = false;
	fHangs = true;
	dprintf("%s: start check: the card did not finish the test picture. The "
		"processor renders until the next start\n", fDriver);
	if (fBegan) {
		_NoteReason("the card did not finish the test picture");
		if (fLastTry)
			_CountForNext(true);
	}
}


void
StartCheck::NotChecked()
{
	fChecking = false;
	dprintf("%s: start check: the test picture could not be made, which says "
		"nothing about the card\n", fDriver);
}


void
StartCheck::Desktop()
{
	fWorked = true;
	_PassWithoutScreen();
}


/*!	Nobody signs in on a dark screen. */
void
StartCheck::Person()
{
	if (!fBegan || fWrong || fHangs)
		return;
	fStandsStill = false;
	Link(true);
	_Pass("somebody signed in");
}


void
StartCheck::PowerButton()
{
	fButton = true;
}


void
StartCheck::TimeIsUp()
{
	if (!fBegan || fWrong || fHangs || fNoLink)
		return;
	if (fChecking || fStandsStill) {
		dprintf("%s: start check: not passed: %s\n", fDriver, fChecking
			? "the test picture is not done" : "the screen stands still");
		return;
	}
	_Pass("nothing went wrong");
}


/*!	The computer restarts or goes off, or the kernel does not need the driver. */
void
StartCheck::EndsInOrder()
{
	if (!fBegan || fWrong || fHangs || fNoLink || fChecking)
		return;
	// Without a screen the button is the only way.
	if (fButton && !fNoScreen) {
		dprintf("%s: start check: not passed: switched off with the button soon "
			"after the start\n", fDriver);
		_NoteReason("switched off with the button soon after the start");
		return;
	}
	_Pass("the computer goes off in order");
}


// #pragma mark -


/*!	The core runs and there is no screen: that is a good start. Nobody can see what
	happens then, so the computer is switched off with the button. But app_server
	gives the screens back before it asks the card for the test picture, and a card
	that freezes the computer in that picture must have its mark still.
*/
void
StartCheck::_PassWithoutScreen()
{
	if (fNoScreen && fWorked && fBegan && !fWrong && !fHangs && !fNoLink
		&& !fChecking)
		_Pass("the core runs and no screen is connected");
}


void
StartCheck::_Pass(const char* why)
{
	status_t status = remove_file(fTryFile);
	if (fLastTry)
		_CountForNext(false);
	// Always both, or a good card stays off.
	status_t offStatus = fOnce ? B_OK : remove_file(fOffFile);
	if (status == B_OK)
		status = offStatus;
	fBegan = false;
	dprintf("%s: start check: passed, %s%s%s\n", fDriver, why,
		status != B_OK ? "; its mark cannot be removed: " : "",
		status != B_OK ? strerror(status) : "");
}


void
StartCheck::_Off(const char* why)
{
	dprintf("%s: start check: %s. The maker's driver is off for this card from the "
		"next start on, until R5 or the firmware has another version\n", fDriver,
		why);
	status_t status = r5_start_mark_write(fOffFile, fText);
	if (status != B_OK) {
		dprintf("%s: start check: %s cannot be written: %s\n", fDriver, fOffFile,
			strerror(status));
	}
	_NoteReason(why);
}


/*!	For the log of the next start. */
void
StartCheck::_NoteReason(const char* why)
{
	_WriteTry(why);
}


/*!	In the file of the next driver this start is the one before its own. */
void
StartCheck::_CountForNext(bool count)
{
	if (fNextFile[0] == '\0')
		return;
	if (!count) {
		remove_file(fNextFile);
		return;
	}
	char text[R5_START_MARK_SIZE + 192];
	snprintf(text, sizeof(text), "%s%s%" B_PRId64 "\n%sthe screens with the same core "
		"failed twice\n", fText, kBoot, fBoot, kWhy);
	r5_start_mark_write(fNextFile, text);
}


status_t
StartCheck::_WriteTry(const char* why)
{
	char text[R5_START_MARK_SIZE + 192];
	snprintf(text, sizeof(text), "%s%s%" B_PRId64 "\n%s%s%s", fText, kBoot, fBoot,
		why != NULL ? kWhy : "", why != NULL ? why : "", why != NULL ? "\n" : "");
	return r5_start_mark_write(fTryFile, text);
}


/*!	Whether a start with these versions did not pass. A file that is not whole
	counts as none.
*/
bool
StartCheck::_ReadTry(int64& _boot, char* why, size_t size) const
{
	why[0] = '\0';
	int fd = open(fTryFile, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return false;
	char there[R5_START_MARK_SIZE + 192];
	ssize_t length = read(fd, there, sizeof(there) - 1);
	close(fd);
	if (length <= 0)
		return false;
	there[length] = '\0';

	const size_t textLength = strlen(fText);
	if (strncmp(there, fText, textLength) != 0)
		return false;
	char* line = there + textLength;
	char* end = strchr(line, '\n');
	if (end == NULL || strncmp(line, kBoot, strlen(kBoot)) != 0)
		return false;
	_boot = strtoll(line + strlen(kBoot), NULL, 10);
	line = end + 1;
	end = strchr(line, '\n');
	if (end != NULL && strncmp(line, kWhy, strlen(kWhy)) == 0) {
		*end = '\0';
		strlcpy(why, line + strlen(kWhy), size);
	}
	return true;
}
