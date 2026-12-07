/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the Haiku header.
 */
#pragma once
#include "Message.h"
#include "OS.h"
class AutoconfigClient {
public:
	AutoconfigClient(const char*, BMessenger target, const char* device) : fTarget(target), fDevice(device) {}
	virtual ~AutoconfigClient() {}
	virtual status_t Start() { return B_OK; }
	const char* Device() const { return fDevice; }
	BMessenger& Target() { return fTarget; }
	void LockLooper() {}
	void UnlockLooper() {}
private:
	BMessenger fTarget; const char* fDevice;
};
