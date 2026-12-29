/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What Information and Display both say about the graphics card.
 */
#ifndef R5_SETTINGS_GRAPHICS_CARD_NAME_H
#define R5_SETTINGS_GRAPHICS_CARD_NAME_H


#include <String.h>


// The card of the main screen, empty when its driver does not say.
BString		graphics_card_name();


#endif	// R5_SETTINGS_GRAPHICS_CARD_NAME_H
