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


/*!	The file is whole on the disk after this, or not there: the next thing may stop
	the computer.
*/
static status_t
write_file(const char* path, const char* text)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0)
		return errno;
	ssize_t length = strlen(text);
	errno = B_OK;
	status_t status = B_OK;
	if (write(fd, text, length) != length)
		status = errno != B_OK ? errno : B_IO_ERROR;
	else if (fsync(fd) != 0)
		status = errno;
	close(fd);
	if (status != B_OK)
		unlink(path);
	return status;
}


static status_t
remove_file(const char* path)
{
	return unlink(path) == 0 || errno == ENOENT ? B_OK : errno;
}


// #pragma mark -


StartCheck::StartCheck(const char* driver, const char* folder,
	const char* const* firmware, int32 firmwareCount, const char* maker,
	const char* version, int64 boot)
	:
	fDriver(driver),
	fFirmware(firmware),
	fFirmwareCount(firmwareCount),
	fMaker(maker),
	fVersion(version),
	fBoot(boot),
	fBegan(false),
	fLastTry(false),
	fWrong(false),
	fHangs(false),
	fChecking(false),
	fNoLink(false),
	fStandsStill(false),
	fButton(false),
	fLooked(false),
	fHasScreen(false),
	fHasPanel(false)
{
	snprintf(fTryFile, sizeof(fTryFile), "%s%s_start_try", folder, driver);
	snprintf(fOffFile, sizeof(fOffFile), "%s%s_screen_start", folder, driver);
	fText[0] = '\0';
}


status_t
StartCheck::Begin()
{
	static_assert(sizeof(fText) == R5_START_MARK_SIZE, "one size for a mark");
	r5_start_mark_text(fText, fVersion, fFirmware, fFirmwareCount, fMaker);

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
	status_t status = B_OK;
	if (fLastTry) {
		dprintf("%s: start check: the last start did not get to a good end%s%s. This "
			"is the last try\n", fDriver, why[0] != '\0' ? ": " : "", why);
		status = write_file(fOffFile, fText);
	} else
		remove_file(fOffFile);
	if (status == B_OK)
		status = _WriteTry(NULL);
	if (status != B_OK) {
		dprintf("%s: start check: %s cannot be written: %s\n", fDriver, fTryFile,
			strerror(status));
		remove_file(fOffFile);
		return status;
	}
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
	if (fBegan)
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
		return;
	}
	dprintf("%s: start check: the built-in panel receives the signal now\n", fDriver);
	if (fWrong)
		return;
	if (!fLastTry)
		remove_file(fOffFile);
	_NoteReason(NULL);
}


void
StartCheck::Looked(bool hasScreen, bool builtIn)
{
	fLooked = true;
	if (hasScreen)
		fHasScreen = true;
	else if (builtIn)
		fHasPanel = true;
}


/*!	The core runs and there is no screen: that is a good start. Nobody can see what
	happens then, so the computer is switched off with the button. A built-in panel
	that is not found is something else, and has to wait for the end like the rest.
*/
void
StartCheck::ScreensClosed()
{
	const bool none = fLooked && !fHasScreen && !fHasPanel;
	fLooked = fHasScreen = fHasPanel = false;
	if (none && fBegan && !fWrong && !fHangs && !fChecking)
		_Pass("the core runs and no screen is connected");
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
	if (fBegan)
		_NoteReason("the card did not finish the test picture");
}


void
StartCheck::NotChecked()
{
	fChecking = false;
	dprintf("%s: start check: the test picture could not be made, which says "
		"nothing about the card\n", fDriver);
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
	if (fButton) {
		dprintf("%s: start check: not passed: switched off with the button soon "
			"after the start\n", fDriver);
		_NoteReason("switched off with the button soon after the start");
		return;
	}
	_Pass("the computer goes off in order");
}


// #pragma mark -


void
StartCheck::_Pass(const char* why)
{
	status_t status = remove_file(fTryFile);
	// Always both, or a good card stays off.
	status_t offStatus = remove_file(fOffFile);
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
	status_t status = write_file(fOffFile, fText);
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


status_t
StartCheck::_WriteTry(const char* why)
{
	char text[R5_START_MARK_SIZE + 192];
	snprintf(text, sizeof(text), "%s%s%" B_PRId64 "\n%s%s%s", fText, kBoot, fBoot,
		why != NULL ? kWhy : "", why != NULL ? why : "", why != NULL ? "\n" : "");
	return write_file(fTryFile, text);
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
