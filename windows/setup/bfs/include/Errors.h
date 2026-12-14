/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_WIN_ERRORS_H
#define R5_WIN_ERRORS_H

/*!	Windows does not tell Errors.h from errors.h, and MinGW has an errors.h
	of its own (DirectShow), found before Haiku's headers. This one stands
	in front of both and reads Haiku's build Errors.h.
*/

#include "../../../../haiku/headers/build/os/support/Errors.h"

#endif	// R5_WIN_ERRORS_H
