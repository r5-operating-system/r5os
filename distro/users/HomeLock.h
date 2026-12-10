/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * R5OS home modes. Other accounts must not read private files.
 */
#ifndef R5_HOME_LOCK_H
#define R5_HOME_LOCK_H


#include <SupportDefs.h>


status_t lock_private_homes();
// Accounts and privilege audit P7 (9 Dec 2026): /tmp keeps its sticky bit,
// so nobody removes or replaces another account's file there.
status_t ensure_temp_sticky();


#endif
