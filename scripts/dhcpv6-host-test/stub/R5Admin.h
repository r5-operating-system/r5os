/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the R5 header.
 */
#pragma once
#include "Message.h"
#include "SupportDefs.h"
inline status_t r5_admin_mark_local(BMessage*) { return B_OK; }
