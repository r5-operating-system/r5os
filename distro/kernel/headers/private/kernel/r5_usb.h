/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What drivers of R5 ask the USB stack for a sleep (docs/POWER.md, section 6),
 * through the existing usb_ioctl() of the USB module (v3), as R5USBSpeed.h
 * does. The module structure is unchanged; a stack without these requests
 * returns B_DEV_INVALID_IOCTL.
 */
#ifndef _KERNEL_R5_USB_H
#define _KERNEL_R5_USB_H


#include <OS.h>


#define R5_USB_IOCTL_ADD_AGAIN		'R5AA'
	// In: the usb_device. It is taken away as if it was pulled out, and then
	// found as a new one. Returns at once; the explore thread does the rest.
#define R5_USB_IOCTL_PRODUCT_NAME	'R5PN'
	// In: the usb_device. Out: its name for a person, as a string. Without a
	// name it is the vendor and product ID.

#define R5_USB_NAME_LENGTH			64


/*!	The length of a string descriptor in a buffer of size bytes, as the
	descriptor itself says it; 0 when it is none. The length that a request
	returns does not say what the device sent: over xHCI it is what was asked
	for, and behind the descriptor is what was in the buffer before.
*/
static inline size_t
r5_usb_string_length(const uint8* descriptor, size_t size)
{
	if (size < 2 || descriptor[0] < 2
		|| descriptor[1] != 0x03 /* USB_DESCRIPTOR_STRING */)
		return 0;
	return descriptor[0] < size ? descriptor[0] : size;
}


/*!	Makes text (UTF-8) of a string descriptor: two bytes, then UTF-16, little
	endian. Leaves out what would spoil a line of text, and spaces at the end.
	Returns the length.
*/
static inline size_t
r5_usb_string_to_text(const uint8* descriptor, size_t length, char* text,
	size_t size)
{
	size_t used = 0;
	size_t end = 0;
	size_t i;

	if (size == 0)
		return 0;
	for (i = 2; i + 1 < length; i += 2) {
		uint32 c = descriptor[i] | ((uint32)descriptor[i + 1] << 8);
		size_t bytes = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;

		if (c == 0)
			break;
		if (c < 0x20 || c == '"' || (c >= 0x7f && c < 0xa0)
			|| (c >= 0xd800 && c < 0xe000) || (c == ' ' && used == 0))
			continue;
		if (used + bytes >= size)
			break;

		if (bytes == 1)
			text[used++] = (char)c;
		else if (bytes == 2) {
			text[used++] = (char)(0xc0 | (c >> 6));
			text[used++] = (char)(0x80 | (c & 0x3f));
		} else {
			text[used++] = (char)(0xe0 | (c >> 12));
			text[used++] = (char)(0x80 | ((c >> 6) & 0x3f));
			text[used++] = (char)(0x80 | (c & 0x3f));
		}
		if (c != ' ')
			end = used;
	}
	text[end] = '\0';
	return end;
}


#endif	/* _KERNEL_R5_USB_H */
