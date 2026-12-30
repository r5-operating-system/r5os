/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "pci_card_name.h"

#include <stdio.h>
#include <string.h>

// Both headers are made for C, and put what they define in the file that takes them.
// This file needs only one of their functions.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
namespace {
#include "graphics_pcihdr.h"
#include <pci-utils.h>
}
#pragma GCC diagnostic pop


/*!	The list has "Navi 33 [Radeon RX 7600/7600 XT/7600M XT]": the chip, and between
	brackets the name on the box. Many cards can have one number; when they do not all
	fit, the first ones stay.
*/
bool
pci_card_name(uint16 vendor, uint16 device, char name[kCardNameSize])
{
	name[0] = '\0';
	const char* text;
	const char* subsystem;
	get_device_info(vendor, device, 0, 0, &text, &subsystem);
	if (text == NULL)
		return false;

	size_t length = strlen(text);
	const char* open = strrchr(text, '[');
	const char* close = open != NULL ? strchr(open, ']') : NULL;
	if (close != NULL && close > open + 1) {
		text = open + 1;
		length = close - text;
	}
	const char* maker = vendor == 0x8086 ? "Intel" : "AMD";
	bool hasMaker = strncmp(text, maker, strlen(maker)) == 0
		|| strncmp(text, "Radeon", strlen("Radeon")) == 0;

	char whole[256];
	int written = snprintf(whole, sizeof(whole), "%s%s%.*s", hasMaker ? "" : maker,
		hasMaker ? "" : " ", (int)length, text);
	length = written < (int)sizeof(whole) ? written : sizeof(whole) - 1;
	if (length >= kCardNameSize) {
		length = kCardNameSize - 1;
		char mark = memchr(whole, '/', length + 1) != NULL ? '/' : ' ';
		while (length > 0 && whole[length] != mark)
			length--;
		while (length > 0 && whole[length - 1] == ' ')
			length--;
	}
	memcpy(name, whole, length);
	name[length] = '\0';
	return length > 0;
}
