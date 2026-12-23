// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The host's locale.h, with the LC_LAST of Haiku's.
#include_next <locale.h>
#ifndef LC_LAST
#	define LC_LAST LC_ALL
#endif
