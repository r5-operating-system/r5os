/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the Haiku header.
 */
#pragma once
#include <netinet/in.h>
#include "SupportDefs.h"
#include <atomic>
#include <string.h>
inline status_t r5_ipv6_dad_until(const char*, uint32, const uint8*, const in6_addr&, const std::atomic<int32>*) { return B_OK; }
inline bool r5_ipv6_has_address(const char*, const in6_addr&) { return false; }
inline status_t r5_ipv6_link_local(const char*, in6_addr& out) { memset(&out, 0, sizeof(out)); return B_OK; }
