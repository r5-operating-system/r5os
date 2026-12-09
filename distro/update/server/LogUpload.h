/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The logs of a start, sent to the test channel's server
 * (docs/design/X1-TEST-UPDATER.md, "Collecting results"). Only the test
 * channel sends anything.
 */
#ifndef LOG_UPLOAD_H
#define LOG_UPLOAD_H


#include <String.h>
#include <SupportDefs.h>

#include <R5Security.h>


class ChannelClient;


struct LogKey {
			uint8				secretKey[R5_ED25519_SECRET_KEY_SIZE];
			uint8				publicKey[R5_ED25519_PUBLIC_KEY_SIZE];
};


// This computer's own log key, made on first use and kept by uid 0 only.
status_t	load_log_key(LogKey& key, bool create);
void		wipe_log_key(LogKey& key);

// Collects the files of log-files.inc, the output of listdev, ifconfig,
// uname -a and sysinfo, and "info" as r5-update.txt into one zip, signs it
// with the log key and sends it with POST /logs.
status_t	upload_logs(ChannelClient& client, const LogKey& key,
				const BString& info, BString& error);


#endif	// LOG_UPLOAD_H
