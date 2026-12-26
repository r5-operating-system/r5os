/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The kernel says in English why the computer did not go to sleep, with the
 * name of the driver or the disk in it. This finds the sentence that a person
 * reads, and that name. It only compares text, so that
 * scripts/test-sleep-order.sh can try it with the kernel's own sentences.
 */
#ifndef SLEEP_REASON_H
#define SLEEP_REASON_H


#include <string.h>

#include <SupportDefs.h>


#ifndef B_TRANSLATE_MARK
#	define B_TRANSLATE_MARK(text) text
#endif


struct sleep_reason {
	const char*	kernel;
		// "%n" is a name to show, "%x" something to leave out
	const char*	text;
		// "%name%" is the name
};


// In this order: the first that fits. The first two are of a wake that failed
// (sleep_off_text()).
static const sleep_reason kSleepReasons[] = {
	{ "the computer did not wake up the last time; an administrator has to "
		"turn sleep on again",
		B_TRANSLATE_MARK("The computer did not wake up the last time. An "
			"administrator can turn sleep on again on the Power page in "
			"Settings.") },
	{ "after the last sleep %x, so the computer restarted; an administrator "
		"has to turn sleep on again",
		B_TRANSLATE_MARK("There was no picture after the last sleep, so the "
			"computer restarted. An administrator can turn sleep on again on "
			"the Power page in Settings.") },
	{ "R5 was started from a USB disk",
		B_TRANSLATE_MARK("R5 was started from a USB disk.") },
	{ "the virtual memory is on the disk \"%n\"",
		B_TRANSLATE_MARK("The virtual memory is on the disk \"%name%\".") },
	{ "a virtual machine is open",
		B_TRANSLATE_MARK("A virtual machine is open.") },
	{ "a USB device is being added or removed",
		B_TRANSLATE_MARK("A device is being added or removed.") },
	{ "a device is being added or removed",
		B_TRANSLATE_MARK("A device is being added or removed.") },
	{ "a device was added meanwhile",
		B_TRANSLATE_MARK("A device is being added or removed.") },
	{ "the USB device \"%n\" is a disk and something else, which cannot sleep "
		"(driver %x)",
		B_TRANSLATE_MARK("\"%name%\" cannot sleep.") },
	{ "the USB device \"%n\" cannot sleep (driver %x)",
		B_TRANSLATE_MARK("\"%name%\" cannot sleep.") },
	{ "the graphics card %x has no driver that can sleep%x",
		B_TRANSLATE_MARK("The graphics card cannot sleep.") },
	{ "the device %x has no driver that can sleep: %n",
		B_TRANSLATE_MARK("The driver %name% cannot sleep.") },
	{ "the device %x has no driver that can sleep",
		B_TRANSLATE_MARK("A device in this computer has no driver that can "
			"sleep.") },
	{ "the driver %n cannot sleep",
		B_TRANSLATE_MARK("The driver %name% cannot sleep.") },
	{ "the IOMMU is on and cannot sleep yet",
		B_TRANSLATE_MARK("The IOMMU is on and cannot sleep yet.") },
	{ "the disk \"%n\" could not be written: %x",
		B_TRANSLATE_MARK("The disk \"%name%\" could not be written.") },
	{ "the disk \"%n\" did not finish writing",
		B_TRANSLATE_MARK("The disk \"%name%\" did not finish writing.") },
	{ "the thread %x did not stop",
		B_TRANSLATE_MARK("A program did not stop in time.") },
	{ "the program of a network share or an archive (%x) is still busy",
		B_TRANSLATE_MARK("A network share or an archive is still busy.") },
	{ "there is not enough free memory",
		B_TRANSLATE_MARK("There is not enough free memory.") },
	{ "the screens do not turn off",
		B_TRANSLATE_MARK("The screens do not turn off.") },
	{ "the processor did not go to sleep: %x",
		B_TRANSLATE_MARK("The processor did not go to sleep.") },
	{ "%n did not go to sleep: %x",
		B_TRANSLATE_MARK("The driver %name% did not go to sleep.") }
};


/*!	Whether \a text fits \a pattern. "%n" goes to \a name. A name ends where the
	text goes on as the pattern does; at the end of the pattern it takes the rest.
*/
static inline bool
sleep_reason_fits(const char* pattern, const char* text, char* name,
	size_t size)
{
	name[0] = '\0';
	while (*pattern != '\0') {
		if (pattern[0] != '%') {
			if (*pattern++ != *text++)
				return false;
			continue;
		}
		const bool wanted = pattern[1] == 'n';
		pattern += 2;
		size_t length = strcspn(pattern, "%");
		const char* end = text + strlen(text);
		if (length > 0) {
			// the literal after the name
			while (text + length <= end && strncmp(text, pattern, length) != 0) {
				if (wanted && size > 1) {
					*name++ = *text;
					*name = '\0';
					size--;
				}
				text++;
			}
			if (text + length > end)
				return false;
			continue;
		}
		if (wanted)
			strlcpy(name, text, size);
		text = end;
	}
	return text[0] == '\0';
}


/*!	The sentence for the kernel's \a reason, to be translated, or NULL when it is
	one that this list does not know. \a name is what "%name%" stands for.
*/
static inline const char*
sleep_reason_text(const char* reason, char* name, size_t size)
{
	for (size_t i = 0; i < sizeof(kSleepReasons) / sizeof(kSleepReasons[0]);
			i++) {
		if (sleep_reason_fits(kSleepReasons[i].kernel, reason, name, size))
			return kSleepReasons[i].text;
	}
	return NULL;
}


/*!	The sentence for "Sleep is off" after a wake that failed. Any other reason,
	for example that the settings turn sleep off as well: the general one.
*/
static inline const char*
sleep_off_text(const char* reason)
{
	char name[128];
	return sleep_reason_fits(kSleepReasons[1].kernel, reason, name,
		sizeof(name)) ? kSleepReasons[1].text : kSleepReasons[0].text;
}


#endif	// SLEEP_REASON_H
