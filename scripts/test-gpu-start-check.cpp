/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the decision whether the maker's driver may use a card (StartCheck).
 * Each "Start" is one start of the computer. When it goes out of scope without an
 * end, that computer was switched off, or it froze.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string>

#include "../distro/graphics/gpu-driver/StartCheck.cpp"

#include <r5_start_calls.h>


#define CHECK(what) \
	do { \
		if (!(what)) { \
			fprintf(stderr, "fail line %d: %s\n%s", __LINE__, #what, sLog); \
			exit(1); \
		} \
	} while (false)


static std::string sFolder;
static std::string sFirmware;
static const char* sFolders[1];
static const char* sVersion = "r5-10200";
static uint16 sDevice = 0x15e7;
static int64 sBoot = 1000;


static std::string
file(const char* name)
{
	return sFolder + "card_" + name;
}


static bool
is_there(const char* name)
{
	return access(file(name).c_str(), F_OK) == 0;
}


static bool
is_clean()
{
	return !is_there("start_try") && !is_there("screen_start");
}


static void
fresh()
{
	unlink(file("start_try").c_str());
	unlink(file("screen_start").c_str());
	sVersion = "r5-10200";
	sDevice = 0x15e7;
}


struct Start : StartCheck {
	Start(bool newBoot = true, bool once = false, const char* driver = "card",
			const char* next = NULL)
		:
		StartCheck(driver, sFolder.c_str(), 0x1002, sDevice, sFolders, 1, "maker", sVersion,
			newBoot ? ++sBoot : sBoot, next)
	{
		sLog[0] = '\0';
		status = Begin(once);
	}

	// as on a card that is well
	void Good()
	{
		Picture(true);
		Link(true);
		CheckBegins();
		CardRenders();
	}

	status_t	status;
};


static void
test_good_card()
{
	fresh();
	{
		Start start;
		CHECK(start.status == B_OK && is_there("start_try"));
		CHECK(!is_there("screen_start"));
		start.Good();
		CHECK(!start.IsCardOff() && !start.IsOver());
		start.TimeIsUp();
		CHECK(start.IsOver() && is_clean());
		// later news changes nothing
		start.PowerButton();
		start.Link(false);
		start.EndsInOrder();
		CHECK(is_clean());
	}
	for (int i = 0; i < 5; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.Good();
		start.Person();
		CHECK(is_clean());
	}
	// a restart, an update, an empty battery: soon after the start, many times
	for (int i = 0; i < 5; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.Good();
		start.EndsInOrder();
		CHECK(is_clean());
	}
	// before the test picture, too
	for (int i = 0; i < 3; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.EndsInOrder();
		CHECK(is_clean());
	}
}


static void
test_good_card_with_bad_luck()
{
	// one power cut
	fresh();
	{
		Start start;
	}
	CHECK(is_there("start_try") && !is_there("screen_start"));
	{
		Start start;
		CHECK(start.status == B_OK && is_there("screen_start"));
		start.Good();
		start.TimeIsUp();
		CHECK(is_clean());
	}
	// one now and then, with a good start in between
	for (int i = 0; i < 4; i++) {
		{
			Start start;
			CHECK(start.status == B_OK && !is_there("screen_start"));
		}
		Start start;
		CHECK(start.status == B_OK);
		start.Good();
		start.EndsInOrder();
	}
	// signs in quickly, and pulls the plug each time
	for (int i = 0; i < 4; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.Good();
		start.Person();
	}
	// the driver is loaded again in the same start
	{
		Start start;
	}
	for (int i = 0; i < 3; i++) {
		Start start(false);
		CHECK(start.status == B_OK && !is_there("screen_start"));
	}
	// The card had not been touched.
	fresh();
	for (int i = 0; i < 3; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.NothingTouched();
		CHECK(is_clean());
	}
	// the check itself could not be done
	for (int i = 0; i < 3; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.CheckBegins();
		start.NotChecked();
		CHECK(!start.IsCardOff());
		start.TimeIsUp();
		CHECK(is_clean());
	}
	// a mark that is not whole
	FILE* half = fopen(file("start_try").c_str(), "w");
	fputs("R5 r5-10", half);
	fclose(half);
	Start start;
	CHECK(start.status == B_OK && !is_there("screen_start"));
}


static void
test_crashes()
{
	fresh();
	{
		Start start;
	}
	{
		Start start;
		CHECK(start.status == B_OK);
		CHECK(strstr(sLog, "last try") != NULL);
	}
	for (int i = 0; i < 3; i++) {
		Start start;
		CHECK(start.status == B_NOT_ALLOWED && start.IsOver());
		CHECK(strstr(sLog, "stays off") != NULL);
		start.EndsInOrder();
		start.TimeIsUp();
	}
	// a new version of R5 has two tries again
	sVersion = "r5-10201";
	{
		Start start;
		CHECK(start.status == B_OK && !is_there("screen_start"));
	}
	{
		Start start;
		CHECK(start.status == B_OK);
	}
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
	}
	// so has new firmware
	FILE* added = fopen((sFirmware + "maker/new.bin").c_str(), "w");
	fputs("new", added);
	fclose(added);
	{
		Start start;
		CHECK(start.status == B_OK && !is_there("screen_start"));
	}
	{
		Start start;
	}
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
		// and somebody who turns it off and on
		start.Forget();
		CHECK(is_clean());
	}
	Start start;
	CHECK(start.status == B_OK);
}


static void
test_older_mark()
{
	// what AMD's driver, or intel_extreme's reader, has always used
	fresh();
	char text[R5_START_MARK_SIZE];
	r5_start_mark_text(text, sVersion, 0x1002, sDevice, sFolders, 1, "maker");
	FILE* mark = fopen(file("screen_start").c_str(), "w");
	fputs(text, mark);
	fclose(mark);
	CHECK(r5_start_mark_is_there(file("screen_start").c_str(), text));
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
	}
	fresh();
	{
		Start start;
	}
	Start start;
	CHECK(r5_start_mark_is_there(file("screen_start").c_str(), text));
}


/*	The disk goes to another computer, or a bad card is replaced. */
static void
test_mark_of_another_card()
{
	fresh();
	for (int i = 0; i < 2; i++) {
		Start start;
		CHECK(start.status == B_OK);
	}
	sDevice = 0x744c;
	for (int i = 0; i < 2; i++) {
		// two tries of its own
		Start start;
		CHECK(start.status == B_OK);
	}
	Start start;
	CHECK(start.status == B_NOT_ALLOWED);
	fresh();
}


static void
test_wrong_pixels()
{
	fresh();
	{
		Start start;
		start.Picture(true);
		start.CheckBegins();
		start.WrongPicture();
		CHECK(start.IsCardOff() && is_there("screen_start"));
		// nothing takes proof back
		start.Link(false);
		start.Link(true);
		start.Person();
		start.TimeIsUp();
		start.EndsInOrder();
		CHECK(is_there("screen_start"));
	}
	Start start;
	CHECK(start.status == B_NOT_ALLOWED);
	CHECK(strstr(sLog, "stays off") != NULL);
}


static void
test_hang()
{
	fresh();
	{
		Start start;
		start.CheckBegins();
		start.CardHangs();
		CHECK(start.IsCardOff() && !is_there("screen_start"));
		// The processor renders now, so this says nothing about the card.
		start.Person();
		start.TimeIsUp();
		start.EndsInOrder();
		CHECK(is_there("start_try"));
	}
	{
		Start start;
		CHECK(start.status == B_OK);
		CHECK(strstr(sLog, "did not finish") != NULL);
		start.CheckBegins();
		start.CardHangs();
	}
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
		CHECK(strstr(sLog, "did not finish") != NULL);
	}
	// a hang of app_server or the kernel: no answer at all
	fresh();
	{
		Start start;
		start.CheckBegins();
		start.TimeIsUp();
		CHECK(!start.IsOver() && is_there("start_try"));
	}
	// one hang and then a good start
	Start start;
	CHECK(start.status == B_OK);
	start.Good();
	start.TimeIsUp();
	CHECK(is_clean());
}


static void
test_no_link()
{
	fresh();
	{
		Start start;
		start.Good();
		start.Link(false);
		CHECK(!start.IsCardOff() && is_there("screen_start"));
		start.TimeIsUp();
		start.EndsInOrder();
		CHECK(is_there("screen_start"));
	}
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
		CHECK(strstr(sLog, "does not receive") != NULL);
	}
	// the second mode works
	fresh();
	{
		Start start;
		start.Link(false);
		start.Link(true);
		CHECK(!is_there("screen_start") && is_there("start_try"));
		start.TimeIsUp();
		CHECK(is_clean());
	}
	// taken back in a last try: it stays one
	{
		Start start;
	}
	{
		Start start;
		start.Link(false);
		start.Link(true);
		CHECK(is_there("screen_start"));
	}
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
	}
	// somebody signs in all the same
	fresh();
	Start start;
	start.Link(false);
	start.Picture(false);
	start.Person();
	CHECK(is_clean());
}


static void
test_dark_panel()
{
	// The card says that all is well. Somebody presses the button, twice.
	fresh();
	{
		Start start;
		start.Good();
		start.PowerButton();
		start.EndsInOrder();
		CHECK(is_there("start_try") && !is_there("screen_start"));
	}
	{
		Start start;
		CHECK(start.status == B_OK);
		start.Good();
		start.PowerButton();
		start.EndsInOrder();
	}
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
		CHECK(strstr(sLog, "with the button") != NULL);
	}
	// after a sign in the button says nothing
	fresh();
	for (int i = 0; i < 3; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.Good();
		start.Person();
		start.PowerButton();
		start.EndsInOrder();
		CHECK(is_clean());
	}
	// a screen that counts no pictures does not pass by itself
	Start start;
	start.Picture(false);
	start.TimeIsUp();
	CHECK(!start.IsOver());
	start.Picture(true);
	start.TimeIsUp();
	CHECK(start.IsOver() && is_clean());
}


static void
test_no_monitor()
{
	// Looks at three connectors, finds none, and gives the screens back.
	fresh();
	for (int i = 0; i < 4; i++) {
		Start start;
		CHECK(start.status == B_OK && !is_there("screen_start"));
		for (int j = 0; j < 3; j++)
			start.Looked(false, false);
		start.ScreensClosed();
		// the test picture is still to come
		CHECK(!start.IsOver() && is_there("start_try"));
		start.CheckBegins();
		CHECK(!start.IsOver());
		start.CardRenders();
		CHECK(start.IsOver() && is_clean());
		// and then the plug, each time
	}
	// The processor or the other card renders: nobody asks this one. In any order.
	for (int i = 0; i < 4; i++) {
		Start start;
		CHECK(start.status == B_OK && !is_there("screen_start"));
		start.Looked(false, false);
		if (i % 2 == 0)
			start.Desktop();
		CHECK(!start.IsOver());
		start.ScreensClosed();
		if (i % 2 != 0)
			start.Desktop();
		CHECK(start.IsOver() && is_clean());
	}
	// the picture could not be made, and the card goes on with the desktop
	{
		Start start;
		start.Looked(false, false);
		start.ScreensClosed();
		start.CheckBegins();
		start.NotChecked();
		CHECK(!start.IsOver());
		start.Desktop();
		CHECK(is_clean());
	}
	// the button, before anybody said who renders
	for (int i = 0; i < 3; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.Looked(false, false);
		start.ScreensClosed();
		start.PowerButton();
		start.EndsInOrder();
		CHECK(is_clean());
	}
	// a monitor in the next start: checked like any other
	{
		Start start;
		CHECK(start.status == B_OK);
		start.Looked(false, false);
		start.Looked(true, false);
		start.ScreensClosed();
		CHECK(!start.IsOver() && is_there("start_try"));
		start.Good();
		start.TimeIsUp();
		CHECK(is_clean());
	}
	// nobody asked for a screen: app_server has the one of another card
	{
		Start start;
		start.ScreensClosed();
		CHECK(!start.IsOver());
		start.TimeIsUp();
		CHECK(is_clean());
	}
	{
		Start start;
		start.EndsInOrder();
		CHECK(is_clean());
	}
	// a built-in panel that is not found is no good start by itself
	{
		Start start;
		start.Looked(false, true);
		start.Looked(false, false);
		start.ScreensClosed();
		CHECK(!start.IsOver() && is_there("start_try"));
	}
	{
		Start start;
		CHECK(start.status == B_OK && is_there("screen_start"));
		start.Looked(false, false);
		start.ScreensClosed();
		start.Desktop();
		CHECK(is_clean());
	}
	// a screen that comes later is checked like any other
	{
		Start start;
		start.Looked(false, false);
		start.ScreensClosed();
		start.Looked(true, false);
		start.Good();
		start.Desktop();
		CHECK(!start.IsOver());
		start.TimeIsUp();
		CHECK(is_clean());
	}
	// no screen does not make a wrong picture right
	Start start;
	start.CheckBegins();
	start.WrongPicture();
	start.Looked(false, false);
	start.ScreensClosed();
	CHECK(is_there("screen_start"));
}


/*!	The screens are given back, and then the card freezes the computer in the test
	picture: this must not come back at every start.
*/
static void
test_no_monitor_and_a_freeze()
{
	fresh();
	for (int i = 0; i < 2; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.Looked(false, false);
		start.ScreensClosed();
		start.CheckBegins();
		CHECK(!start.IsOver() && is_there("start_try"));
	}
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
	}
	// only the card hangs
	fresh();
	for (int i = 0; i < 2; i++) {
		Start start;
		CHECK(start.status == B_OK);
		start.Looked(false, false);
		start.ScreensClosed();
		start.CheckBegins();
		start.CardHangs();
		start.Desktop();
		start.EndsInOrder();
		CHECK(start.IsCardOff() && is_there("start_try"));
	}
	{
		Start start;
		CHECK(start.status == B_NOT_ALLOWED);
	}
	// or renders wrong
	fresh();
	Start start;
	start.Looked(false, false);
	start.ScreensClosed();
	start.CheckBegins();
	start.WrongPicture();
	start.Desktop();
	CHECK(start.IsCardOff() && is_there("screen_start"));
}


/*	The settings ask for one start: whatever comes of it, the next one leaves the card
	alone, until somebody removes the files. */
static void
test_only_once()
{
	for (int how = 0; how < 7; how++) {
		fresh();
		{
			Start start(true, true);
			CHECK(start.status == B_OK && is_there("screen_start"));
			start.Picture(true);
			if (how == 1)
				start.Person();
			else if (how == 2)
				start.TimeIsUp();
			else if (how == 3)
				start.EndsInOrder();
			else if (how == 4)
				start.NothingTouched();
			else if (how == 5) {
				start.Link(false);
				start.Link(true);
			} else if (how == 6) {
				start.Looked(false, false);
				start.ScreensClosed();
				start.CardRenders();
			}
			CHECK(start.IsOver() == (how != 0 && how != 5));
			CHECK(is_there("screen_start"));
			CHECK(is_there("start_try") == !start.IsOver());
		}
		{
			// the same start of the computer
			Start again(false, true);
			CHECK(again.status == B_NOT_ALLOWED);
		}
		Start next(true, how % 2 == 0);
		CHECK(next.status == B_NOT_ALLOWED && is_there("screen_start"));
	}
	fresh();
	Start start;
	CHECK(start.status == B_OK && !is_there("screen_start"));
}


static void
test_two_cards()
{
	const r5_start_news first = { R5_START_WRONG_PICTURE, 0, 0x1002, 0x15e7 };
	CHECK(r5_start_is_about(&first, 0x1002, 0x15e7));
	CHECK(!r5_start_is_about(&first, 0x1002, 0x744c));
	CHECK(!r5_start_is_about(&first, 0x8086, 0x15e7));
	const r5_start_news all = { R5_START_POWER_BUTTON, 0, 0, 0 };
	CHECK(r5_start_is_about(&all, 0x1002, 0x744c));
	CHECK(r5_start_is_about(&all, 0x8086, 0x9b41));
}


static void
test_full_disk()
{
	fresh();
	// Everything can be opened, and nothing can be written.
	CHECK(symlink("/dev/full", file("start_try").c_str()) == 0);
	{
		Start start;
		CHECK(start.status == ENOSPC && start.IsOver());
		CHECK(strstr(sLog, "cannot be written") != NULL);
		CHECK(!is_there("screen_start"));
	}
	// There is room again: nothing counts against the card.
	{
		Start start;
		CHECK(start.status == B_OK && !is_there("screen_start"));
	}
	// After a start that was cut off the count stays as it was.
	CHECK(symlink("/dev/full", file("screen_start").c_str()) == 0);
	{
		Start start;
		CHECK(start.status == ENOSPC);
		CHECK(is_there("start_try") && !is_there("screen_start"));
	}
	Start start;
	CHECK(start.status == B_OK && is_there("screen_start"));
	start.Good();
	start.TimeIsUp();
	CHECK(is_clean());
}


/*!	intel_gpu_screen and intel_gpu: "screens" gets the card first, "card" after it. */
static void
test_next_driver()
{
	const std::string mark = sFolder + "screens_screen_start";
	const std::string tried = sFolder + "screens_start_try";
	for (int screenOnly = 0; screenOnly < 2; screenOnly++) {
		fresh();
		unlink(mark.c_str());
		unlink(tried.c_str());
		{
			Start start(true, false, "screens", "card");
			CHECK(start.status == B_OK && is_clean());
		}
		{
			Start start(true, false, "screens", "card");
			CHECK(start.status == B_OK && is_there("start_try"));
			if (screenOnly != 0)
				start.Link(false);
			CHECK(is_there("start_try") == (screenOnly == 0));
		}
		CHECK(Start(true, false, "screens", "card").status == B_NOT_ALLOWED);
		{
			// freezes too
			Start start;
			CHECK(start.status == B_OK);
			CHECK(is_there("screen_start") == (screenOnly == 0));
		}
		CHECK((Start().status == B_NOT_ALLOWED) == (screenOnly == 0));
	}

	// the engines are well after all: then they are as good as new
	fresh();
	unlink(mark.c_str());
	unlink(tried.c_str());
	for (int i = 0; i < 2; i++)
		Start start(true, false, "screens", "card");
	{
		Start start;
		start.Good();
		start.TimeIsUp();
		CHECK(is_clean());
	}
	for (int i = 0; i < 2; i++)
		CHECK(Start().status == B_OK);
	CHECK(Start().status == B_NOT_ALLOWED);

	// the second start of the screens is a good one
	fresh();
	unlink(mark.c_str());
	unlink(tried.c_str());
	{
		Start start(true, false, "screens", "card");
	}
	{
		Start start(true, false, "screens", "card");
		CHECK(is_there("start_try"));
		start.Good();
		start.TimeIsUp();
	}
	CHECK(is_clean() && access(mark.c_str(), F_OK) != 0);
}


static void
test_no_place_to_write()
{
	const std::string folder = sFolder;
	sFolder += "not there/";
	{
		Start start;
		CHECK(start.status != B_OK && start.status != B_NOT_ALLOWED);
		CHECK(start.IsOver());
		// the driver may go on without a mark
		start.Good();
		start.TimeIsUp();
		start.EndsInOrder();
	}
	sFolder = folder;
}


int
main()
{
	char folder[] = "/tmp/r5-start-check-XXXXXX";
	CHECK(mkdtemp(folder) != NULL);
	sFolder = std::string(folder) + "/";
	sFirmware = sFolder + "firmware/";
	CHECK(mkdir(sFirmware.c_str(), 0755) == 0);
	CHECK(mkdir((sFirmware + "maker").c_str(), 0755) == 0);
	sFolders[0] = sFirmware.c_str();

	test_good_card();
	test_good_card_with_bad_luck();
	test_crashes();
	test_older_mark();
	test_mark_of_another_card();
	test_wrong_pixels();
	test_hang();
	test_no_link();
	test_dark_panel();
	test_no_monitor();
	test_no_monitor_and_a_freeze();
	test_only_once();
	test_two_cards();
	test_full_disk();
	test_next_driver();
	test_no_place_to_write();

	fresh();
	unlink((sFirmware + "maker/new.bin").c_str());
	rmdir((sFirmware + "maker").c_str());
	rmdir(sFirmware.c_str());
	rmdir(folder);
	puts("gpu start check ok");
	return 0;
}
