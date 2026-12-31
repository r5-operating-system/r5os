/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the Haiku header.
 */
#pragma once
#include "SupportDefs.h"
class BNetworkDevice {
public:
	BNetworkDevice(const char*) {}
	uint32 Index() const { return 1; }
};
